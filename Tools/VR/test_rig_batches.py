"""Tests for rig_batches.py: the game sessions of a run, and the second run of a script.

Run: python Tools/VR/test_rig_batches.py
"""
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import rig_batches  # noqa: E402


class AreaLoads(unittest.TestCase):
    def test_save_loads_and_console_travel_count(self):
        """Save loads and console travel count."""
        script = 'log DO load last\r\nlog DO console coc WhiterunBanneredMare\r\nlog DO console cow Tamriel 34 -9\r\nlog DO console player.moveto 44E13\r\n'
        self.assertEqual(rig_batches.area_loads(script), 4)

    def test_other_actions_and_comments_do_not_count(self):
        """Other actions and comments do not count."""
        script = '# log DO load last\nlog DO console player.kill\nlog DO papyrus ObjectReference MoveTo 14 copy\nlog DO logmark\n'
        self.assertEqual(rig_batches.area_loads(script), 0)


class SplitIntoSessions(unittest.TestCase):
    def test_scripts_without_loads_share_a_session(self):
        """Scripts without loads share a session, up to the script limit."""
        names = ['a', 'b', 'c', 'd', 'e']
        sessions = rig_batches.split_into_sessions(names, dict.fromkeys(names, 0), most_loads=6, most_scripts=4)
        self.assertEqual(sessions, [['a', 'b', 'c', 'd'], ['e']])

    def test_a_session_ends_before_its_loads_pass_the_limit(self):
        """A session ends before its loads pass the limit, and the order is kept."""
        loads = {'a': 4, 'b': 0, 'c': 2, 'd': 2, 'e': 0}
        sessions = rig_batches.split_into_sessions(list(loads), loads, most_loads=6, most_scripts=20)
        self.assertEqual(sessions, [['a', 'b', 'c'], ['d', 'e']])

    def test_a_script_over_the_limit_still_runs(self):
        """A script with more loads than the limit still runs, alone."""
        loads = {'a': 0, 'b': 9, 'c': 0}
        self.assertEqual(rig_batches.split_into_sessions(list(loads), loads, most_loads=6), [['a'], ['b'], ['c']])

    def test_a_script_that_leaves_the_player_away_ends_its_session(self):
        """A script that leaves the player away is the last of its session."""
        loads = {'a': 0, 'b': 0, 'c': 0}
        self.assertEqual(rig_batches.split_into_sessions(list(loads), loads, {'b'}), [['a', 'b'], ['c']])

    def test_a_script_that_needs_a_fresh_game_starts_its_session(self):
        """A script that needs a fresh game is the first of its session, and the next may follow it."""
        loads = {'a': 0, 'b': 0, 'c': 0}
        self.assertEqual(rig_batches.split_into_sessions(list(loads), loads, (), {'b'}), [['a'], ['b', 'c']])
        self.assertEqual(rig_batches.split_into_sessions(list(loads), loads, (), {'a'}), [['a', 'b', 'c']])


class NeedsAFreshGame(unittest.TestCase):
    def test_headers_that_say_so_are_found(self):
        """The ways script headers say it are found."""
        self.assertTrue(rig_batches.needs_a_fresh_game("# The game keeps a Ralof it gained: run this in a fresh game.\n"))
        self.assertTrue(rig_batches.needs_a_fresh_game("# It needs a fresh game (headless.ps1 up), as live-standin-takeover does.\n"))
        self.assertTrue(rig_batches.needs_a_fresh_game("# Run this script after a fresh `headless.ps1 up`, which loads the save again.\n"))

    def test_a_script_line_is_not_a_header(self):
        """A line the script logs is not its header."""
        self.assertFalse(rig_batches.needs_a_fresh_game("log -- the character creation menu first, as it opened in a fresh game\n"))


class LeavesThePlayerAway(unittest.TestCase):
    def test_headers_that_say_so_are_found(self):
        """Headers saying the script leaves the player away are found."""
        self.assertTrue(rig_batches.leaves_the_player_away("# Boss.\n# It leaves the player inside Bleak Falls Barrow: run it alone.\n"))
        self.assertTrue(rig_batches.leaves_the_player_away("# Leaves the player in the inn: run it after the other trade scripts.\n"))

    def test_a_mention_of_another_script_is_not(self):
        """A header naming another script that leaves the player away is not one."""
        self.assertFalse(rig_batches.leaves_the_player_away("# the script before this one (live-teleport-far) leaves the player at the far end.\n"))
        self.assertFalse(rig_batches.leaves_the_player_away("log -- given up, so the test leaves the player standing\n"))

    def test_a_last_move_elsewhere_leaves_the_player_away(self):
        """A save load or a travel as the script's last move leaves the player away; a move back to the start does not."""
        self.assertTrue(rig_batches.leaves_the_player_away("log DO console showracemenu\nlog DO load last\nwait 30\nlog CHECK game alive\n"))
        self.assertTrue(rig_batches.leaves_the_player_away("log DO console coc RiverwoodSleepingGiantInn\nlog DO console player.moveto A2C94\n"))
        self.assertFalse(rig_batches.leaves_the_player_away("log DO console cow WhiterunWorld 5 -3\nlog DO papyrus ObjectReference MoveTo 14 4AFD9 f:-32 f:-911 f:262 b:false\n"))
        self.assertFalse(rig_batches.leaves_the_player_away("log DO load last\nwait 30\nlog DO console cow Tamriel 34 -9\n"))
        self.assertFalse(rig_batches.leaves_the_player_away("log DO console player.moveto 92D04\nwait 8\n"))
        self.assertFalse(rig_batches.leaves_the_player_away("log DO console tgm\nlog DO papyrus ObjectReference MoveTo FF000D3B 14\n"))

    def test_a_move_beside_the_copy_or_a_few_steps_is_no_trip(self):
        """A MoveTo next to the bot's copy or from the player's own place stays; one to a placed reference elsewhere leaves."""
        self.assertFalse(rig_batches.leaves_the_player_away("log DO papyrus ObjectReference MoveTo 14 copy f:50 f:0 f:0 b:false\n"))
        self.assertFalse(rig_batches.leaves_the_player_away("log DO papyrus ObjectReference MoveTo 14 14 f:1500 f:0 f:0 b:false\n"))
        self.assertTrue(rig_batches.leaves_the_player_away("log DO papyrus ObjectReference MoveTo 14 9B0A5 f:60 f:0 f:0 b:false\n"))


class SecondRun(unittest.TestCase):
    def test_only_a_run_that_did_not_pass_is_repeated(self):
        """Only a run that did not pass is repeated."""
        self.assertTrue(rig_batches.needs_second_run('failed', False, False, False))
        self.assertTrue(rig_batches.needs_second_run('invalid', False, False, False))
        self.assertFalse(rig_batches.needs_second_run('ok', False, False, False))

    def test_red_runs_known_reds_and_crashes_are_not_repeated(self):
        """Red runs, known reds and crashed games are not repeated."""
        self.assertFalse(rig_batches.needs_second_run('failed', True, False, False))
        self.assertFalse(rig_batches.needs_second_run('failed', False, True, False))
        self.assertFalse(rig_batches.needs_second_run('failed', False, False, True))

    def test_passing_the_second_time_is_not_a_pass(self):
        """Passing the second time is not a pass."""
        kind, note = rig_batches.after_second_run('FAILED: copy 3d', 'ok', 'ok')
        self.assertEqual(kind, 'unreliable')
        self.assertIn('FAILED: copy 3d', note)

    def test_failing_twice_keeps_the_second_verdict(self):
        """Failing twice keeps the second verdict."""
        self.assertEqual(rig_batches.after_second_run('FAILED: a', 'failed', 'FAILED: b'), ('failed', 'FAILED: b (the first run too: FAILED: a)'))


if __name__ == '__main__':
    unittest.main()
