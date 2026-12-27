"""Tests for autoplay.py: what each step saw, by kind, and two runs compared.

Run: python Tools/VR/test_autoplay.py
"""
import io
import json
import os
import shutil
import sys
import tempfile
import unittest
from contextlib import redirect_stdout

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import autoplay  # noqa: E402


class FakeScanner:
    def __init__(self, found):
        self.found = found


class FakeRun:
    def __init__(self, lines, found, checks=()):
        self.lines, self.scanner, self.checks = lines, FakeScanner(found), list(checks)


def steps_of(lines, found):
    """summarise() over a run that saw these lines and findings in a step "fight"."""
    return autoplay.summarise(FakeRun(lines, found), [{'name': 'fight', 'start': 0.0, 'end': 10.0, 'error': None}])


class UnknownToServer(unittest.TestCase):
    def test_actors_a_game_runs_unknown_to_the_server_are_named(self):
        """The health and dialogue lines name the actor and its game; a summed-up repeat names its game; other steps do not count."""
        lines = [{'step': 'fight', 'label': 'you', 'text': "WARNING Health change of 13482 ('Alvor', base 13475) not sent: it has no server id and none is pending; 1 change(s)"},
                 {'step': 'fight', 'label': 'you', 'text': 'ERROR CharacterService::OnDialogueEvent: server id not found for form id 1348A'},
                 {'step': 'fight', 'label': 'feed', 'text': '4 more in the last minute: rig ERROR CharacterService::OnSubtitleEvent: server id not found for form id #'},
                 {'step': 'walk', 'label': 'rig', 'text': 'ERROR CharacterService::OnDialogueEvent: server id not found for form id 1A2B'},
                 {'step': 'fight', 'label': 'you', 'text': 'Health change of 14 sent'}]
        self.assertEqual(autoplay.unknown_to_server(lines, 'fight'), ['rig #', 'you 13482', 'you 1348A'])


class Summarise(unittest.TestCase):
    def test_lines_differing_in_numbers_are_one_kind(self):
        """Two lines about different NPCs at different places count as one kind, twice."""
        steps = steps_of([{'step': 'fight', 'label': 'you', 'text': 'WARNING Takeover: actor 1A2B refused at 120 units'},
                          {'step': 'fight', 'label': 'you', 'text': 'WARNING Takeover: actor FF0C refused at 98 units'}], [])
        self.assertEqual(dict(steps[0]['lines']), {'you WARNING Takeover: actor # refused at # units': 2})

    def test_decimals_hex_ids_and_parentheses_make_no_new_kind(self):
        """A position with or without decimals, an id of letters only and an action's name do not make another kind."""
        steps = steps_of([{'step': 'fight', 'label': 'rig', 'text': 'Transferring ownership at (12.5, -3, 4.75), item A, action (IdleStop)'},
                          {'step': 'fight', 'label': 'rig', 'text': 'Transferring ownership at (1, 2, 3), item 4B, action (TurnLeft)'}], [])
        self.assertEqual(len(steps[0]['lines']), 1)

    def test_repeats_the_feed_folded_are_counted(self):
        """The feed's "N more in the last minute" adds N to the kind it names."""
        steps = steps_of([{'step': 'fight', 'label': 'feed', 'text': '7 more in the last minute: rig ERROR Death sync: no copy of #'}], [])
        self.assertEqual(dict(steps[0]['lines']), {'rig ERROR Death sync: no copy of #': 7})

    def test_other_steps_and_status_lines_are_left_out(self):
        """A line of another step, the player's frame times and the status line belong to no kind here."""
        steps = steps_of([{'step': 'walk', 'label': 'you', 'text': 'ERROR something'},
                          {'step': 'fight', 'label': 'you', 'text': 'frames of the last 30 s: avg 7 ms'},
                          {'step': 'fight', 'label': 'status', 'text': 'player: here'}],
                         [{'test': 'fight', 'key': 'life Bandit 0x000F62D7'}, {'test': 'walk', 'key': 'place Wolf 0x1'}])
        self.assertEqual(dict(steps[0]['lines']), {})
        self.assertEqual(dict(steps[0]['findings']), {'life Bandit #': 1})


class Compare(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.mkdtemp()

    def tearDown(self):
        shutil.rmtree(self.folder)

    def run_of(self, name, findings, lines, error=None, checks=()):
        folder = os.path.join(self.folder, name)
        os.makedirs(folder)
        with open(os.path.join(folder, 'steps.json'), 'w', encoding='utf-8') as f:
            json.dump({'build': name, 'gone': None, 'steps': [{'name': 'fight', 'start': 0, 'end': 1, 'error': error, 'findings': findings, 'lines': lines, 'checks': list(checks)}]}, f)
        return folder

    def compared(self, earlier, later):
        out = io.StringIO()
        with redirect_stdout(out):
            code = autoplay.compare(earlier if isinstance(earlier, list) else [earlier], later)
        return code, out.getvalue()

    def test_new_kinds_and_big_growth_are_shown(self):
        """A kind the earlier run never had, and one ten times as frequent, are shown; a small change is not."""
        earlier = self.run_of('a', {'life Bandit #': 1}, {'you WARNING x': 2, 'rig ERROR y': 5})
        later = self.run_of('b', {'life Bandit #': 1, 'place Mage #': 1}, {'you WARNING x': 3, 'rig ERROR y': 50})
        code, text = self.compared(earlier, later)
        self.assertEqual(code, 1)
        self.assertIn('new finding x1  place Mage #', text)
        self.assertIn('more log line x50 (was 5)  rig ERROR y', text)
        self.assertNotIn('you WARNING x', text)

    def test_a_new_event_kind_is_not_told_but_a_new_warning_is(self):
        """Events come and go between runs of one build; a warning the earlier runs never had is told."""
        earlier = self.run_of('a', {}, {'rig Takeover: x': 3})
        later = self.run_of('b', {}, {'rig Takeover: x': 4, 'rig Gained ownership of #': 2, 'you WARNING Silence: #': 1})
        code, text = self.compared(earlier, later)
        self.assertIn('new log line x1  you WARNING Silence', text)
        self.assertNotIn('Gained ownership', text)

    def test_a_kind_any_earlier_run_had_is_not_new(self):
        """With two earlier runs, a warning seen in either is chance, not change."""
        first = self.run_of('a', {}, {'you WARNING Stutter: #': 1})
        second = self.run_of('c', {}, {'rig WARNING Silence: #': 1})
        later = self.run_of('b', {}, {'you WARNING Stutter: #': 1, 'rig WARNING Silence: #': 1})
        self.assertEqual(self.compared([first, second], later)[0], 0)

    def test_the_same_run_twice_has_nothing_new(self):
        """A run compared with one like it says so, with exit code 0."""
        earlier = self.run_of('a', {'life Bandit #': 1}, {'you WARNING x': 2})
        later = self.run_of('b', {'life Bandit #': 1}, {'you WARNING x': 2})
        self.assertEqual(self.compared(earlier, later), (0, self.compared(earlier, later)[1]))
        self.assertIn('Nothing new', self.compared(earlier, later)[1])

    def test_a_step_that_now_fails_is_shown(self):
        """A step that failed only in the later run is shown."""
        code, text = self.compared(self.run_of('a', {}, {}), self.run_of('b', {}, {}, error='TimeoutError: no answer'))
        self.assertEqual(code, 1)
        self.assertIn('the step failed: TimeoutError', text)

    def test_a_check_that_held_before_and_fails_now_is_shown(self):
        """A check the earlier run passed and the later failed is shown; one that failed in both is not new."""
        held = {'what': 'drops-seen', 'ok': True, 'text': 'rig 3'}
        lost = {'what': 'drops-seen', 'ok': False, 'text': 'rig 0'}
        always = {'what': 'mare-door-out', 'ok': False, 'text': 'no door'}
        code, text = self.compared(self.run_of('a', {}, {}, checks=[held, always]), self.run_of('b', {}, {}, checks=[lost, always]))
        self.assertEqual(code, 1)
        self.assertIn('check FAILED drops-seen: rig 0', text)
        self.assertNotIn('mare-door-out', text)

    def test_a_failed_check_the_earlier_runs_did_not_have_is_shown(self):
        """A check added since the earlier runs, failing now, is told."""
        held = {'what': 'drops-seen', 'ok': True, 'text': 'rig 3'}
        added = {'what': 'npcs-known', 'ok': False, 'text': 'run unknown to the server: you 13482'}
        code, text = self.compared(self.run_of('a', {}, {}, checks=[held]), self.run_of('b', {}, {}, checks=[held, added]))
        self.assertEqual(code, 1)
        self.assertIn('check FAILED npcs-known', text)


if __name__ == '__main__':
    unittest.main()
