"""Tests for the save-load wait (save_load_watch.py) and how live-check.py settles a check that met a DevBench timeout.

A fake DevBench on a local port answers the health with a chosen lifecycle event and every tool with a timeout (504).
Run: python Tools/VR/test_save_load_watch.py
"""
import importlib.util
import json
import os
import sys
import threading
import unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import save_load_watch  # noqa: E402

# Short waits, so a test of a load that never ends takes under a second.
TEST_LIMIT = 0.4
TEST_POLL = 0.05


class FakeDevBench:
    """
    A DevBench that answers its health with the events of a list, one per question, and the last one after that.
    Every tool question gets a 504, as when the game's main thread does not answer.
    """

    def __init__(self):
        self.lifecycles = ['postLoadGame']
        self.asked = 0
        fake = self

        class Handler(BaseHTTPRequestHandler):
            def do_GET(self):
                event = fake.lifecycles[min(fake.asked, len(fake.lifecycles) - 1)]
                fake.asked += 1
                body = json.dumps({'ok': True, 'frame': fake.asked, 'lastLifecycle': event}).encode()
                self.send_response(200)
                self.send_header('Content-Length', str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def do_POST(self):
                self.rfile.read(int(self.headers.get('Content-Length', 0)))
                self.send_response(504)
                self.send_header('Content-Length', '0')
                self.end_headers()

            def log_message(self, *args):
                pass

        self.server = ThreadingHTTPServer(('127.0.0.1', 0), Handler)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        base = 'http://127.0.0.1:%d/api/' % self.server.server_address[1]
        self.health = base + 'health'
        self.tool = base + 'tool/'

    def answer(self, *lifecycles):
        """Answer the next health questions with these events, the last one from then on."""
        self.lifecycles = list(lifecycles)
        self.asked = 0

    def close(self):
        self.server.shutdown()
        self.server.server_close()


def load_live_check():
    spec = importlib.util.spec_from_file_location('live_check', os.path.join(HERE, 'live-check.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class SaveLoadWaitTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.fake = FakeDevBench()
        save_load_watch.SAVE_LOAD_POLL = TEST_POLL

    @classmethod
    def tearDownClass(cls):
        cls.fake.close()

    def test_a_load_that_never_ends_is_waited_for_until_the_limit(self):
        self.fake.answer('preLoadGame')
        self.assertFalse(save_load_watch.wait_for_save_load_end(self.fake.health, TEST_LIMIT))

    def test_a_load_that_ends_within_the_limit_ends_the_wait(self):
        self.fake.answer('preLoadGame', 'preLoadGame', 'postLoadGame')
        self.assertTrue(save_load_watch.wait_for_save_load_end(self.fake.health, TEST_LIMIT))

    def test_a_game_that_does_not_answer_is_not_inside_a_load(self):
        self.assertIsNone(save_load_watch.last_lifecycle('http://127.0.0.1:9/api/health'))
        self.assertFalse(save_load_watch.is_in_save_load('http://127.0.0.1:9/api/health'))


class SettleCheckTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.fake = FakeDevBench()
        save_load_watch.SAVE_LOAD_POLL = TEST_POLL
        cls.live = load_live_check()
        cls.live.HEALTH = cls.fake.health
        cls.live.DEVBENCH = cls.fake.tool
        cls.live.SAVE_LOAD_LIMIT = TEST_LIMIT

    @classmethod
    def tearDownClass(cls):
        cls.fake.close()

    def setUp(self):
        self.run_ = self.live.Run('test')

    def ask_game_inworld(self, require=False):
        # "game inworld" reads the health, then asks a tool, which the fake answers with a 504.
        self.run_.check('game inworld', require)

    def test_a_check_is_asked_again_once_the_load_ends_and_stays_invalid_on_a_second_timeout(self):
        # The check's own health question, the load test, two waits inside the load, then the load has ended.
        self.fake.answer('preLoadGame', 'preLoadGame', 'preLoadGame', 'preLoadGame', 'postLoadGame')
        self.ask_game_inworld()
        self.assertEqual(self.run_.results, [])
        self.assertEqual(len(self.run_.invalid), 1)
        self.assertFalse(self.run_.stuck_in_save_load)

    def test_a_load_past_the_limit_fails_the_check_and_marks_the_game_stuck(self):
        self.fake.answer('preLoadGame')
        self.ask_game_inworld()
        self.assertEqual(self.run_.invalid, [])
        self.assertEqual([(ok, text) for ok, text, _ in self.run_.results], [(False, self.live.STUCK_IN_SAVE_LOAD + 'game inworld')])
        self.assertTrue(self.run_.stuck_in_save_load)

    def test_a_require_line_fails_rather_than_invalid_when_the_game_stays_in_a_load(self):
        self.fake.answer('preLoadGame')
        self.ask_game_inworld(require=True)
        self.assertEqual(self.run_.invalid, [])
        self.assertEqual(len(self.run_.results), 1)

    def test_a_second_check_in_the_same_stuck_load_fails_without_waiting(self):
        self.run_.stuck_in_save_load = True
        self.fake.answer('preLoadGame', 'preLoadGame', 'postLoadGame')
        self.ask_game_inworld()
        # Only the check's own health question and the load test were asked: no wait.
        self.assertEqual(self.fake.asked, 2)
        self.assertEqual(len(self.run_.results), 1)

    def test_the_stuck_mark_is_cleared_once_the_game_is_out_of_the_load(self):
        self.run_.stuck_in_save_load = True
        self.fake.answer('postLoadGame')
        self.ask_game_inworld()
        self.assertFalse(self.run_.stuck_in_save_load)
        self.assertEqual(len(self.run_.invalid), 1)

    def test_a_new_normal_load_after_a_stuck_one_is_waited_for_again(self):
        self.run_.stuck_in_save_load = True
        # The stuck load ended: a check outside any load clears the mark.
        self.fake.answer('postLoadGame')
        self.ask_game_inworld()
        # A new load that ends in time: the check is asked again rather than failed.
        self.fake.answer('preLoadGame', 'preLoadGame', 'preLoadGame', 'postLoadGame')
        self.ask_game_inworld()
        self.assertEqual(self.run_.results, [])
        self.assertEqual(len(self.run_.invalid), 2)


class VerdictTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.live = load_live_check()

    def verdict_of(self, results, expect_fail):
        run = self.live.Run('test')
        return self.live.verdict(run, results, expect_fail)[0]

    def test_a_stuck_load_fails_a_normal_run(self):
        stuck = [(False, self.live.STUCK_IN_SAVE_LOAD + 'game inworld', 'stayed')]
        self.assertEqual(self.verdict_of(stuck, False), 'failed')

    def test_a_stuck_load_is_never_red_evidence(self):
        stuck = [(False, self.live.STUCK_IN_SAVE_LOAD + 'game inworld', 'stayed'), (False, 'npc alive', 'dead')]
        self.assertEqual(self.verdict_of(stuck, True), 'invalid')

    def test_a_failed_check_alone_is_still_red(self):
        self.assertEqual(self.verdict_of([(False, 'npc alive', 'dead')], True), 'red')


if __name__ == '__main__':
    unittest.main()
