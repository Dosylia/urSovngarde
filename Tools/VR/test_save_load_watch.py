"""Tests for loading a save and waiting for its end (save_load_watch.py), and how live-check.py settles a check that met a DevBench timeout.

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
TEST_LIMIT = 1.5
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


class FakeGameMenus:
    """
    The menus of a game a save is loaded in, as DevBench's tools see them.
    As in the game, a save with missing mods brings the question only with the journal or the main menu open, and the main menu without.
    """

    def __init__(self, open_menus, mods_missing, after_load=('Loading Menu',)):
        self.open_menus = list(open_menus)
        self.mods_missing = mods_missing
        self.after_load = list(after_load)
        self.calls = []

    def tool(self, name, body):
        """Answer one DevBench call and note it."""
        action = body['action']
        if action != 'list':
            self.calls.append((name, action))
        if (name, action) == ('menu', 'open'):
            self.open_menus.append(body['name'])
        elif (name, action) == ('menu', 'accept'):
            self.open_menus = ['Loading Menu']
        elif name == 'game':
            can_ask = 'Journal Menu' in self.open_menus or 'Main Menu' in self.open_menus
            self.open_menus = (['MessageBoxMenu'] if can_ask else ['Main Menu']) if self.mods_missing else self.after_load
            return {'name': body.get('name', 'newest')}
        return {'openMenus': self.open_menus}


class LoadSaveTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.fake = FakeDevBench()
        save_load_watch.QUESTION_LIMIT = TEST_LIMIT
        save_load_watch.GIVEN_UP_LIMIT = TEST_POLL
        save_load_watch.MENU_POLL = TEST_POLL

    @classmethod
    def tearDownClass(cls):
        cls.fake.close()

    def load(self, game, name):
        """Load a save in a fake game whose health says it is in the world."""
        self.fake.answer('postLoadGame')
        return save_load_watch.load_save(game.tool, self.fake.health, name)

    def test_a_save_with_missing_mods_is_loaded_from_the_journal_with_a_yes(self):
        game = FakeGameMenus(['HUD Menu'], mods_missing=True)
        self.assertEqual(self.load(game, 'Save1'), ('Save1', True))
        self.assertEqual(game.calls, [('menu', 'open'), ('game', 'load'), ('menu', 'accept')])
        self.assertEqual(game.open_menus, ['Loading Menu'])

    def test_a_save_with_all_its_mods_is_loaded_without_a_question(self):
        game = FakeGameMenus(['HUD Menu'], mods_missing=False)
        self.assertEqual(self.load(game, ''), ('newest', False))
        self.assertEqual(game.calls, [('menu', 'open'), ('game', 'loadLast')])

    def test_the_journal_is_not_opened_again_when_a_script_has_it_open(self):
        game = FakeGameMenus(['HUD Menu', 'Journal Menu'], mods_missing=False)
        self.load(game, 'Save1')
        self.assertEqual(game.calls, [('game', 'load')])

    def test_a_load_that_does_not_begin_is_an_error_and_closes_the_journal(self):
        game = FakeGameMenus(['HUD Menu'], mods_missing=False, after_load=['HUD Menu', 'Journal Menu'])
        with self.assertRaisesRegex(RuntimeError, 'did not begin'):
            self.load(game, 'Save1')
        self.assertEqual(game.calls[-1], ('menu', 'close'))

    def test_a_load_that_ends_at_the_main_menu_is_an_error(self):
        game = FakeGameMenus(['HUD Menu'], mods_missing=False, after_load=['Loading Menu', 'Main Menu'])
        with self.assertRaisesRegex(RuntimeError, 'main menu'):
            self.load(game, 'Save1')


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
