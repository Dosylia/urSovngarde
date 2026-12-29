"""Tests for regress.py: how a sweep's results are judged against each script's earlier ones.

Run: python Tools/VR/test_regress.py
"""
import contextlib
import io
import json
import os
import shutil
import sys
import tempfile
import unittest

import psutil

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import regress  # noqa: E402


def row(script, verdict, time, modlist='Fus_new', build='main@v1.9.83-80-gaaaaaaa1-dirty.1', **more):
    """A history row as live-check writes it, with only what the report reads."""
    return dict(script=script, verdict=verdict, time=time, modlist=modlist, build=build, **more)


class Words(unittest.TestCase):
    def test_modlist_is_named_alike_on_every_pc(self):
        """FUS's folder is FUS_NEW on one PC and Fus_new on another; both are FUS."""
        self.assertEqual(regress.modlist_of({'modlist': 'FUS_NEW'}), 'FUS')
        self.assertEqual(regress.modlist_of({'modlist': 'Fus_new'}), 'FUS')
        self.assertEqual(regress.modlist_of({'modlist': 'MGO'}), 'MGO')

    def test_a_pass_on_the_second_run_is_unreliable(self):
        """A failed run and then a pass is not a pass."""
        self.assertEqual(regress.verdict_now(['failed', 'ok']), 'unreliable')
        self.assertEqual(regress.verdict_now(['failed', 'failed']), 'failed')
        self.assertEqual(regress.verdict_now(['ok']), 'ok')
        self.assertEqual(regress.verdict_now([]), 'not run')

    def test_an_invalid_run_does_not_spoil_a_pass(self):
        """An INVALID run proves nothing either way, so the other runs decide."""
        self.assertEqual(regress.verdict_now(['invalid', 'ok']), 'ok')
        self.assertEqual(regress.verdict_now(['invalid', 'failed']), 'failed')
        self.assertEqual(regress.verdict_now(['invalid', 'invalid']), 'invalid')

    def test_commit_is_read_from_the_build(self):
        """The commit in a build's version, dirty or not."""
        self.assertEqual(regress.commit_of('main@v1.9.83-65-g347e056a-dirty.526ef46'), '347e056a')
        self.assertIsNone(regress.commit_of('dev'))

    def test_the_version_is_the_same_for_client_and_bot(self):
        """The history's build and the bot's own answer name one version; an unknown build names none."""
        self.assertEqual(regress.version_of('main@v1.9.83-65-g347e056a-dirty.526ef46'), regress.version_of('STBot v1.9.83-65-g347e056a-dirty.526ef46 protocol 8e297a1c'))
        self.assertEqual(regress.version_of('main@v1.9.84'), 'v1.9.84')
        self.assertIsNone(regress.version_of('unknown (no such file)'))
        self.assertIsNone(regress.version_of(None))


class RunLogged(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.mkdtemp()

    def tearDown(self):
        shutil.rmtree(self.folder)

    def test_a_step_given_up_takes_its_programs_with_it(self):
        """A live-check that ran too long is stopped with the bot it started."""
        child_file = os.path.join(self.folder, 'child.txt')
        parent = ("import subprocess, sys, time; child = subprocess.Popen([sys.executable, '-c', 'import time; time.sleep(60)']);"
                  "open(sys.argv[1], 'w').write(str(child.pid)); time.sleep(60)")
        code = regress.run_logged(self.folder, 'step.txt', [sys.executable, '-c', parent, child_file], timeout=3, stop_children=True)
        self.assertEqual(code, -1)
        with open(child_file) as f:
            self.assertFalse(psutil.pid_exists(int(f.read())))

    def test_a_step_that_ends_gives_its_exit_code(self):
        """A step that ends in time gives its own exit code."""
        self.assertEqual(regress.run_logged(self.folder, 'step.txt', [sys.executable, '-c', 'raise SystemExit(3)'], timeout=30), 3)


class Ranking(unittest.TestCase):
    # Every script tests the shared file; one tests the file of its own.
    CHANGES = {'live-a': {'shared.cpp': 2, 'own.cpp': 1}, 'live-b': {'shared.cpp': 2}, 'live-c': {'shared.cpp': 2}}

    def test_a_file_few_scripts_test_says_more(self):
        """A commit in the script's own file comes before one in a file every script tests."""
        saved = regress.git
        regress.git = lambda *args: '@@@aaa big\ndiff --git a/shared.cpp b/shared.cpp\n@@@bbb small\ndiff --git a/own.cpp b/own.cpp\n'
        try:
            lines = regress.suspects('live-a', 'since', 'until', {**self.CHANGES, **{'live-%d' % i: {'shared.cpp': 2} for i in range(40)}})
        finally:
            regress.git = saved
        self.assertIn('bbb small', lines[1])
        self.assertIn('aaa big', lines[2])


class LastDecisive(unittest.TestCase):
    def test_latest_by_time_on_the_same_modlist(self):
        """The latest ok or failed row of the modlist, whatever order the files came in."""
        rows = [row('a', 'ok', '2026-12-20 10:00:00'), row('a', 'failed', '2026-12-21 10:00:00', modlist='MGO'), row('a', 'failed', '2026-12-19 10:00:00')]
        self.assertEqual(regress.last_decisive(rows, 'a', '2026-12-24', 'FUS')['time'], '2026-12-20 10:00:00')
        self.assertEqual(regress.last_decisive(rows, 'a', '2026-12-24', None)['modlist'], 'MGO')

    def test_invalid_and_expected_failures_are_left_out(self):
        """An invalid run judges nothing, and a red run on purpose is no failure."""
        rows = [row('a', 'ok', '2026-12-20 10:00:00'), row('a', 'invalid', '2026-12-21 10:00:00'), row('a', 'failed', '2026-12-22 10:00:00', expect_fail=True)]
        self.assertEqual(regress.last_decisive(rows, 'a', '2026-12-24', 'FUS')['verdict'], 'ok')


class Report(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.mkdtemp()
        self.saved = regress.HERE_HISTORY, regress.SHARED_HISTORY, regress.change_map, regress.suspects
        regress.HERE_HISTORY = os.path.join(self.folder, 'here.jsonl')
        regress.SHARED_HISTORY = os.path.join(self.folder, 'shared.jsonl')
        regress.change_map = lambda: {}
        regress.suspects = lambda *args: ['suspects']

    def tearDown(self):
        regress.HERE_HISTORY, regress.SHARED_HISTORY, regress.change_map, regress.suspects = self.saved
        shutil.rmtree(self.folder)

    def write(self, name, rows):
        with open(os.path.join(self.folder, name), 'w', encoding='utf-8') as f:
            f.write(''.join(json.dumps(r) + '\n' for r in rows))

    def test_each_result_is_judged_against_its_own_past(self):
        """A pass here that now fails is a regression; MGO's failure is not FUS's past; another PC's pass is a class of its own."""
        start = '2026-12-24 11:00:00'
        self.write('here.jsonl', [
            row('live-was-ok', 'ok', '2026-12-20 10:00:00'),
            row('live-was-red', 'failed', '2026-12-20 10:00:00'),
            row('live-only-mgo', 'ok', '2026-12-20 10:00:00', modlist='MGO'),
            row('live-was-ok', 'failed', '2026-12-24 11:10:00'), row('live-was-ok', 'failed', '2026-12-24 11:11:00'),
            row('live-was-red', 'ok', '2026-12-24 11:12:00'),
            row('live-only-mgo', 'failed', '2026-12-24 11:13:00'), row('live-only-mgo', 'failed', '2026-12-24 11:14:00'),
            row('live-flaky', 'failed', '2026-12-24 11:15:00'), row('live-flaky', 'ok', '2026-12-24 11:16:00'),
            row('live-other-pc', 'failed', '2026-12-24 11:17:00'), row('live-other-pc', 'failed', '2026-12-24 11:18:00'),
        ])
        self.write('shared.jsonl', [row('live-other-pc', 'ok', '2026-12-18 10:00:00', modlist='FUS_NEW')])
        scripts = ['live-was-ok', 'live-was-red', 'live-only-mgo', 'live-flaky', 'live-other-pc', 'live-never']
        with open(os.path.join(self.folder, 'sweep.json'), 'w', encoding='utf-8') as f:
            json.dump({'started': start, 'build': 'b', 'head': 'h', 'scripts': scripts, 'sessions': []}, f)
        text, classes, _ = regress.write_report(self.folder)
        self.assertEqual([script for script, _ in classes['REGRESSED']], ['live-was-ok'])
        sections = {}
        for line in text.splitlines():
            if line and not line.startswith(' ') and '(' in line:
                current = line.rsplit(' (', 1)[0]
            elif line.startswith('  live-'):
                sections.setdefault(current, []).append(line.split()[0])
        self.assertEqual(sections['REGRESSED'], ['live-was-ok'])
        self.assertEqual(sections[regress.OK_ELSEWHERE], ['live-other-pc'])
        self.assertEqual(sections['FIXED'], ['live-was-red'])
        self.assertEqual(sections['FAILING, NO EARLIER RESULT'], ['live-only-mgo'])
        self.assertEqual(sections['UNRELIABLE'], ['live-flaky'])
        self.assertEqual(sections['NO VERDICT (not run)'], ['live-never'])
        self.assertIn('suspects', text)

    def test_a_script_run_again_counts_only_its_new_results(self):
        """Results of a script before it was asked to run again (the script before left the game elsewhere) neither count nor make it unreliable."""
        self.write('here.jsonl', [row('live-spoiled', 'ok', '2026-12-20 10:00:00'),
                                  row('live-spoiled', 'failed', '2026-12-24 11:10:00'), row('live-spoiled', 'failed', '2026-12-24 11:11:00'),
                                  row('live-spoiled', 'ok', '2026-12-24 12:10:00')])
        self.write('shared.jsonl', [])
        state = {'started': '2026-12-24 11:00:00', 'again': {'live-spoiled': '2026-12-24 12:00:00'}, 'build': 'b', 'head': 'h', 'scripts': ['live-spoiled'], 'sessions': []}
        self.assertEqual(regress.sweep_results(state), {'live-spoiled': ['ok']})
        with open(os.path.join(self.folder, 'sweep.json'), 'w', encoding='utf-8') as f:
            json.dump(state, f)
        text, _, _ = regress.write_report(self.folder)
        self.assertIn('OK (1)', text)
        self.assertNotIn('UNRELIABLE', text)

    def judged(self, rows, stopped=None):
        """The exit code of a sweep of live-a with these results after an earlier pass."""
        self.write('here.jsonl', [row('live-a', 'ok', '2026-12-20 10:00:00')] + rows)
        self.write('shared.jsonl', [])
        state = {'started': '2026-12-24 11:00:00', 'build': 'b', 'head': 'h', 'scripts': ['live-a'], 'sessions': []}
        if stopped:
            state['stopped'] = stopped
        with open(os.path.join(self.folder, 'sweep.json'), 'w', encoding='utf-8') as f:
            json.dump(state, f)
        with contextlib.redirect_stdout(io.StringIO()):
            return regress.finish(self.folder)

    def test_the_exit_code_tells_whether_a_change_broke_something(self):
        """0 for a pass, 1 for a regression or a script that never ran, 2 for a sweep that was stopped."""
        self.assertEqual(self.judged([row('live-a', 'ok', '2026-12-24 11:10:00')]), 0)
        self.assertEqual(self.judged([row('live-a', 'failed', '2026-12-24 11:10:00'), row('live-a', 'failed', '2026-12-24 11:11:00')]), 1)
        self.assertEqual(self.judged([]), 1)
        self.assertEqual(self.judged([row('live-a', 'ok', '2026-12-24 11:10:00')], stopped='asked to stop'), 2)

    def test_a_game_of_another_build_is_noticed(self):
        """A session whose game ran an older build than the bot's names that build; the same build, or none in the log, does not."""
        state = {'build': 'STBot v1.9.83-81-gbbbbbbb2 protocol 8e297a1c', 'sessions': [{'start': '2026-12-24 11:00:00', 'scripts': ['live-a']}]}
        self.write('here.jsonl', [row('live-a', 'ok', '2026-12-20 10:00:00'), row('live-a', 'ok', '2026-12-24 11:10:00')])
        self.assertEqual(regress.other_build_ran(state), 'v1.9.83-80-gaaaaaaa1-dirty.1')
        self.write('here.jsonl', [row('live-a', 'ok', '2026-12-24 11:10:00', build='main@v1.9.83-81-gbbbbbbb2'), row('live-a', 'not run', '2026-12-24 11:12:00', build=None)])
        self.assertIsNone(regress.other_build_ran(state))


if __name__ == '__main__':
    unittest.main()
