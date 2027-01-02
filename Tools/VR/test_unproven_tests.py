"""Tests of unproven_tests.py: which live scripts are said to prove nothing."""
import os
import tempfile
import unittest

import unproven_tests as u

PLAIN = 'log a script\nstop\n'
GUARDS_A_FIX = '#   python Tools\\VR\\live-check.py --expect-fail live-x     on a build without the fix: must be RED\n' + PLAIN


class WhatIsMissing(unittest.TestCase):
    def test_a_script_nobody_ran(self):
        self.assertEqual(u.what_is_missing(PLAIN, []), u.NEVER_RUN)

    def test_a_script_that_never_passed(self):
        self.assertEqual(u.what_is_missing(PLAIN, ['invalid', 'failed', 'red']), u.NEVER_OK)

    def test_a_script_whose_newest_runs_gave_no_answer(self):
        self.assertEqual(u.what_is_missing(PLAIN, ['ok'] + ['invalid'] * u.NEWEST_RUNS), u.NO_ANSWER)
        self.assertIsNone(u.what_is_missing(PLAIN, ['ok'] + ['invalid'] * (u.NEWEST_RUNS - 1)))

    def test_a_failure_is_an_answer(self):
        self.assertIsNone(u.what_is_missing(PLAIN, ['ok', 'invalid', 'invalid', 'invalid', 'failed']))

    def test_a_script_that_guards_a_fix_must_have_been_red(self):
        self.assertEqual(u.what_is_missing(GUARDS_A_FIX, ['ok', 'not red', 'failed']), u.NEVER_RED)
        self.assertIsNone(u.what_is_missing(GUARDS_A_FIX, ['red', 'ok']))

    def test_a_script_with_no_fix_to_guard_need_not_have_been_red(self):
        self.assertIsNone(u.what_is_missing(PLAIN, ['ok']))


class Unproven(unittest.TestCase):
    def test_runs_of_scripts_that_are_gone_are_left_out(self):
        found = u.unproven({'live-a': PLAIN}, [{'script': 'live-old', 'verdict': 'invalid'}, {'script': 'live-a', 'verdict': 'ok'}])
        self.assertEqual(sum(map(len, found.values())), 0)

    def test_each_script_is_named_once_under_what_is_missing(self):
        found = u.unproven({'live-a': PLAIN, 'live-b': GUARDS_A_FIX}, [{'script': 'live-b', 'verdict': 'ok'}])
        self.assertEqual((found[u.NEVER_RUN], found[u.NEVER_RED]), (['live-a'], ['live-b']))
        self.assertEqual(u.explain(found, 2)[0].split(' live')[0], '2 of 2')

    def test_a_line_cut_off_in_the_history_is_skipped(self):
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, 'live.jsonl')
            with open(path, 'w', encoding='utf-8') as history:
                history.write('{"script": "live-a", "verdict": "ok"}\n{"script": "live-a", "ver')
            self.assertEqual(len(u.read_history(path)), 1)


if __name__ == '__main__':
    unittest.main()
