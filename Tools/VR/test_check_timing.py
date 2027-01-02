"""Tests for check_timing.py, and for how live-check.py asks a check that can come late and ends a wait early.

Run: python Tools/VR/test_check_timing.py
"""
import contextlib
import importlib.util
import io
import os
import sys
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import check_timing  # noqa: E402

GATE = 'gate.txt'
HOLD = ['log DO go on', 'listen gate.txt']


def held(*lines):
    """What add_holds makes of these script lines, as a list."""
    return check_timing.add_holds('\n'.join(lines) + '\n', GATE).splitlines()


class CanComeLateTest(unittest.TestCase):
    def test_what_happened_or_became_so_can_come_late(self):
        for check in ('logged Trade: done', 'server logged Death', 'atleast 2 Spawn', 'npc equipped 12EB7', 'npc fights copy', 'ref 1A2B open', 'ref 1A2B 3d',
                      'copy gone', 'menu open MapMenu', 'moved body atleast 30', 'papyrus Quest IsObjectiveCompleted 29940 n:101 is true', 'game inworld'):
            self.assertTrue(check_timing.can_come_late(check), check)

    def test_what_must_not_happen_or_is_watched_cannot(self):
        for check in ('absent Crash', 'fewer 3 Spawn', 'smooth all', 'placed fights none', 'npc gait walking 9', 'copy feet still 3', 'ref 1A2B 3d steady 5', 'copy health 80',
                      'desync all', 'told door 1A2B open', 'papyrus Actor IsDead copy is false', 'papyrus Actor GetActorValue copy is 0', 'player mark', 'moved body atmost 5'):
            self.assertFalse(check_timing.can_come_late(check), check)


class AddHoldsTest(unittest.TestCase):
    def test_a_wait_in_front_of_checks_that_can_come_late_is_settled(self):
        self.assertEqual(held('equip 1 npc', 'wait 6', 'log CHECK npc equipped 1', '# why', 'log CHECK npc unequipped 2', 'log done', 'stop'),
                         ['equip 1 npc', 'log DO settle 6 npc equipped 1 ;; npc unequipped 2', 'listen gate.txt', 'log CHECK npc equipped 1', '# why', 'log CHECK npc unequipped 2', 'log done', 'stop'])

    def test_a_wait_keeps_its_length_when_something_must_not_happen_in_it(self):
        lines = ['wait 10', 'log CHECK logged Death', 'log CHECK absent Crash', 'log done']
        self.assertEqual(held(*lines), lines)

    def test_a_wait_keeps_its_length_when_it_covers_something_lasting(self):
        lines = ['log DO record fall npc 8', 'npclife dead', 'wait 9', 'log CHECK logged Death', 'log done']
        self.assertEqual(held(*lines), lines)
        # A lasting line before an earlier wait was covered by that one.
        self.assertIn('log DO settle 5 logged Death', held('log DO look 90 500', 'wait 4', 'npclife dead', 'wait 5', 'log CHECK logged Death'))

    def test_a_short_wait_and_one_with_nothing_asked_stay(self):
        lines = ['wait 2', 'log CHECK logged Death', 'log done', 'wait 9', 'stop']
        self.assertEqual(held(*lines)[:2], lines[:2])
        self.assertIn('wait 9', held(*lines))

    def test_a_wait_that_looks_for_a_crash_keeps_its_length(self):
        for lines in (['wait 9', 'log CHECK game alive', 'log done'], ['wait 60', 'log CHECK logged Inventory repair', 'log CHECK game alive', 'log done']):
            self.assertEqual(held(*lines), lines)

    def test_a_wait_keeps_its_length_when_the_log_is_watched_further_down(self):
        later = 'wait 8\nlog CHECK npc exists\nsay hello\n%slog CHECK %s The game crashed\nstop\n'
        for watch in ('absent', 'server absent', 'bot absent', 'fewer 3'):
            self.assertNotIn(check_timing.SETTLE, check_timing.add_holds(later % ('', watch), 'gate'))
        self.assertIn(check_timing.SETTLE, check_timing.add_holds(later % ('log DO logmark\n', 'absent'), 'gate'))

    def test_a_wait_in_front_of_the_bots_own_check_keeps_its_length(self):
        lines = ['wait 4', 'log CHECK logged A', 'expect activations == 0', 'log CHECK logged B', 'log done']
        self.assertNotIn('settle', '\n'.join(held(*lines)))

    def test_the_bot_is_not_held_for_checks_that_look_at_its_replay(self):
        under = ['wait 2', 'log DO sleep 4', 'log DO papyrus ObjectReference GetAngleZ 14', 'log REQUIRE view copy', 'replay me 3', 'stop']
        self.assertEqual(held(*under), under)
        # Without a sleep the checks are about what was before the replay.
        self.assertIn(HOLD[1], held('wait 2', 'log REQUIRE copy 3d', 'replay me 3', 'stop'))
        # A sleep of a part that the bot has since gone on from says nothing about this one.
        self.assertIn(HOLD[1], held('log DO sleep 4', 'wait 2', 'log REQUIRE copy 3d', 'replay me 3', 'stop'))

    def test_what_is_so_before_a_wait_that_keeps_its_length_is_noted(self):
        lines = ['wait 10', 'log CHECK ref 1 closed', 'log CHECK logged A', 'log CHECK absent Door', 'log done']
        self.assertEqual(held(*lines), ['log DO note ref 1 closed'] + lines)
        self.assertEqual(check_timing.read_note('DO note ref 1 closed ;; copy 3d'), ['ref 1 closed', 'copy 3d'])

    def test_what_is_so_must_hold_past_the_mods_own_corrections(self):
        self.assertGreater(check_timing.holds_for(['logged A', 'npc equipped 1']), 3)
        self.assertLess(check_timing.holds_for(['logged A', 'server logged B', 'atleast 2 C']), 1)

    def test_the_bot_stands_still_until_a_group_of_checks_is_judged(self):
        self.assertEqual(held('log CHECK absent A', 'log CHECK absent B', 'npclife dead'), ['log CHECK absent A', 'log CHECK absent B'] + HOLD + ['npclife dead'])

    def test_the_bot_is_not_held_at_the_end_or_beside_a_check_that_watches_it(self):
        for lines in (['log CHECK absent A', 'log done', 'stop'], ['log CHECK npc gait walking 5', 'npcmove 10 0']):
            self.assertEqual(held(*lines), lines)

    def test_what_the_bot_says_names_the_line_as_it_was_written(self):
        text = check_timing.add_holds('log CHECK absent A\nwait 5\nlog CHECK logged B\nwait 5\nlog CHECK copy 3d\nlog CHECK absent A\nhit other\n', GATE)
        number = text.splitlines().index('hit other') + 1
        self.assertEqual(check_timing.name_source_lines(text, 'Line %d: nobody to hit' % number), 'Line 7: nobody to hit')

    def test_a_settle_line_is_read_back(self):
        line = held('wait 4.5', 'log CHECK logged A | B', 'log CHECK copy 3d')[0]
        self.assertEqual(check_timing.read_settle(line[len('log '):]), (4.5, ['logged A | B', 'copy 3d']))


class AskTest(unittest.TestCase):
    """How a Run asks, with the game's answer replaced by a moment from which each check holds."""

    @classmethod
    def setUpClass(cls):
        spec = importlib.util.spec_from_file_location('live_check', os.path.join(HERE, 'live-check.py'))
        cls.live = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(cls.live)
        cls.live.ASK_AGAIN = 0.01
        cls.live.checked_game_pid = lambda: 1

    def setUp(self):
        self.run_ = self.live.Run('test')
        self.started = time.time()
        self.holds_from = {}
        self.let_go = []
        self.run_.let_bot_go_on = lambda: self.let_go.append(time.time() - self.started)
        for name, value in (('LATE_LIMIT', 0.3), ('LATE_IN_ALL', 60), ('HAPPENED_HOLDS_FOR', 0.05), ('STATE_HOLDS_FOR', 0.15)):
            self.addCleanup(setattr, check_timing, name, getattr(check_timing, name))
            setattr(check_timing, name, value)

        def check(text, require=False, retried=False):
            ok = time.time() - self.started >= self.holds_from.get(text, 99)
            print('asked', text)
            if require and not ok:
                self.run_.invalid.append(text)
            elif not require:
                self.run_.results.append((ok, text, ''))

        self.run_.check = check

    def quietly(self, method, *args, **kwargs):
        """Call one of the run's methods and keep what it prints."""
        said = io.StringIO()
        with contextlib.redirect_stdout(said):
            method(*args, **kwargs)
        return said.getvalue()

    def test_a_late_check_passes_once_and_is_noted(self):
        self.holds_from = {'logged A': 0.1}
        said = self.quietly(self.run_.judge, 'logged A')
        self.assertEqual(self.run_.results, [(True, 'logged A', '')])
        self.assertEqual([text for text, _ in self.run_.late], ['logged A'])
        self.assertEqual(said.count('asked logged A'), 1)

    def test_a_late_state_that_is_put_back_is_no_pass(self):
        answers = iter([False, True, False])
        self.run_.check = lambda text, require=False: self.run_.results.append((next(answers, False), text, ''))
        self.quietly(self.run_.judge, 'npc righthand 13985')
        self.assertEqual(self.run_.results, [(False, 'npc righthand 13985', '')])
        self.assertEqual(self.run_.late, [])

    def test_a_late_state_that_stays_passes(self):
        self.holds_from = {'npc righthand 13985': 0.1}
        self.quietly(self.run_.judge, 'npc righthand 13985')
        self.assertEqual(self.run_.results, [(True, 'npc righthand 13985', '')])
        self.assertGreaterEqual(time.time() - self.started, 0.25)

    def test_a_pass_says_which_check_came_late(self):
        self.run_.late = [('logged A', 5.2)]
        self.assertEqual(self.live.verdict(self.run_, [(True, 'logged A', '')], False), ('ok', 'ok (late: logged A after 5.2 s)'))

    def test_a_check_that_holds_at_once_takes_nothing_from_the_time_to_ask_again(self):
        self.holds_from = {'logged A': 0}
        self.quietly(self.run_.judge, 'logged A')
        self.assertEqual(self.run_.late_spent, 0)

    def test_a_check_that_came_late_takes_nothing_from_the_time_to_ask_again(self):
        self.holds_from = {'logged A': 0.1}
        self.quietly(self.run_.judge, 'logged A')
        self.assertEqual([ok for ok, _, _ in self.run_.results], [True])
        self.assertEqual(self.run_.late_spent, 0)

    def test_a_check_nobody_knows_makes_the_run_invalid(self):
        del self.run_.check
        self.addCleanup(setattr, self.live, 'papyrus', self.live.papyrus)
        self.live.papyrus = lambda *args: True
        for check in ('ref 37057 rihgthand 13986', 'copi exists'):
            self.quietly(self.run_.check, check)
        self.assertEqual(len(self.run_.invalid), 2, self.run_.invalid)

    def test_what_an_actor_of_the_games_own_holds_can_be_asked(self):
        del self.run_.check
        self.addCleanup(setattr, self.live, 'papyrus', self.live.papyrus)
        self.live.papyrus = lambda script, function, form, args: {'formId': '0x13986'} if (function, form) == ('GetEquippedWeapon', '37057') else None
        self.quietly(self.run_.check, 'ref 37057 righthand 13986')
        self.assertEqual([ok for ok, _, _ in self.run_.results], [True])

    def test_a_check_that_never_holds_fails_once(self):
        self.quietly(self.run_.judge, 'logged A')
        self.quietly(self.run_.judge, 'logged B', require=True)
        self.assertEqual((self.run_.results, self.run_.invalid, self.run_.late), ([(False, 'logged A', '')], ['logged B'], []))

    def test_a_script_that_fails_many_checks_does_not_ask_them_all_again(self):
        check_timing.LATE_IN_ALL = 0.25
        self.quietly(self.run_.judge, 'logged A')
        started = time.time()
        self.quietly(self.run_.judge, 'logged B')
        self.assertLess(time.time() - started, 0.1)
        self.assertEqual([ok for ok, _, _ in self.run_.results], [False, False])

    def test_a_game_that_is_gone_is_not_asked_again(self):
        self.addCleanup(setattr, self.live, 'checked_game_pid', self.live.checked_game_pid)
        self.live.checked_game_pid = lambda: None
        started = time.time()
        self.quietly(self.run_.judge, 'logged A')
        self.assertLess(time.time() - started, 0.1)

    def test_a_wait_does_not_end_on_what_is_put_back(self):
        # It comes to hold, is put back a moment later, and never holds again.
        self.run_.check = lambda text, require=False, retried=False: self.run_.results.append((0.05 <= time.time() - self.started < 0.12, text, ''))
        self.quietly(self.run_.settle, 0.5, ['npc unequipped 1'], self.started)
        self.assertGreaterEqual(self.let_go[0], 0.49)
        self.assertEqual(self.run_.saved, 0)

    def test_what_must_not_happen_is_asked_once(self):
        self.holds_from = {'absent A': 0.1}
        self.quietly(self.run_.judge, 'absent A')
        self.assertEqual(self.run_.results, [(False, 'absent A', '')])

    def test_a_check_that_held_before_its_wait_and_no_longer_does_fails_at_once(self):
        self.run_.held_before = {'ref 1 closed'}
        self.holds_from = {'ref 1 closed': 0.1}
        self.quietly(self.run_.judge, 'ref 1 closed')
        self.assertEqual(self.run_.results, [(False, 'ref 1 closed', '')])

    def test_a_wait_ends_once_everything_behind_it_came_to_hold(self):
        self.holds_from = {'logged A': 0.1, 'copy 3d': 0}
        self.quietly(self.run_.settle, 5, ['logged A', 'copy 3d'], self.started)
        self.assertLess(self.let_go[0], 1)
        self.assertGreater(self.run_.saved, 4)

    def test_a_wait_keeps_its_length_when_all_of_it_held_from_the_start(self):
        self.holds_from = {'copy 3d': 0}
        self.quietly(self.run_.settle, 0.4, ['copy 3d'], self.started)
        self.assertGreaterEqual(self.let_go[0], 0.39)
        self.assertEqual(self.run_.saved, 0)

    def test_a_busy_driver_does_not_wait_longer(self):
        self.quietly(self.run_.settle, 0.4, ['logged A'], self.started - 0.3)
        self.assertLess(self.let_go[0], 0.3)


if __name__ == '__main__':
    unittest.main()
