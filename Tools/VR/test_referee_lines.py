"""Tests for referee_lines.py: what the client referee reported, and what a script's header allows.

Run: python Tools/VR/test_referee_lines.py
"""
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import referee_lines  # noqa: E402

LINES = [
    '[2026-12-18 10:00:00.000] [info] [tid 1]  Referee: watching copy FF001BB1',
    '[2026-12-18 10:00:05.000] [warning] [tid 1]  Referee: copy FF001BB1 broke hands: 61.00 (limit 18.00)',
    '[2026-12-18 10:00:06.000] [info] [tid 1]  Referee: copy FF001BB1 keeps hands again: 0.40',
    '[2026-12-18 10:00:09.000] [warning] [tid 1]  Referee: copy FF001BB1 broke hands: 40.00 (limit 18.00)',
    '[2026-12-18 10:00:10.000] [warning] [tid 1]  Referee: copy FF001BB1 broke spell-hand: 31.00 (limit 20.00)',
]


class Referee(unittest.TestCase):
    def test_each_broken_rule_is_named_once_with_its_first_reading(self):
        """Each broken rule is named once with its first reading."""
        self.assertEqual(referee_lines.breaks_in(LINES),
                         {'hands': ('FF001BB1', '61.00 (limit 18.00)'), 'spell-hand': ('FF001BB1', '31.00 (limit 20.00)')})

    def test_a_mend_is_not_a_break(self):
        """A mend is not a break."""
        self.assertEqual(referee_lines.breaks_in(LINES[:1] + LINES[2:3]), {})

    def test_the_watched_copies(self):
        """The watched copies."""
        self.assertEqual(referee_lines.watched_in(LINES), {'FF001BB1'})

    def test_a_rule_still_broken_in_a_summary_counts(self):
        """A rule still broken in a summary counts."""
        summary = '[..] Referee: copy FF001BB1 judged at 600 frame ends, worst: intact 120.00; hands not measured; broken now: hands weapon-missing'
        self.assertEqual(referee_lines.breaks_in([summary]),
                         {'hands': ('FF001BB1', 'broken since before'), 'weapon-missing': ('FF001BB1', 'broken since before')})
        self.assertEqual(referee_lines.watched_in([summary]), {'FF001BB1'})

    def test_a_dead_body_breaks_rules_too_but_is_no_copy_played_back_to(self):
        """A dead body breaks rules too but is no copy played back to."""
        lines = ['Referee: watching body FF000A10', 'Referee: body FF000A10 broke intact: 900.00 (limit 500.00)']
        self.assertEqual(referee_lines.breaks_in(lines), {'intact': ('FF000A10', '900.00 (limit 500.00)')})
        self.assertEqual(referee_lines.watched_in(lines), {'FF000A10'})
        judged = ['Referee: body FF000A10 judged at 600 frame ends, worst: intact 90.00; broken now: nothing']
        self.assertTrue(referee_lines.nothing_judged('replay me 2\n', judged))

    def test_a_clean_summary_breaks_nothing(self):
        """A clean summary breaks nothing."""
        self.assertEqual(referee_lines.breaks_in(['Referee: copy FF001BB1 judged at 600 frame ends, worst: intact 120.00; broken now: nothing']), {})

    def test_a_header_allows_rules(self):
        """A header allows rules."""
        self.assertEqual(referee_lines.read_allowed_rules('# referee allows: hands, spell-hand\nlog x\n'), {'hands', 'spell-hand'})

    def test_a_header_names_the_rules_it_tests(self):
        """A header names the rules it tests."""
        self.assertEqual(referee_lines.read_proving_rules('# referee proves: weapon-missing weapon-state\n'), {'weapon-missing', 'weapon-state'})
        self.assertEqual(referee_lines.read_proving_rules('# referee allows: hands\n'), set())

    def test_a_command_line_is_never_read_as_a_header(self):
        """A command line is never read as a header."""
        self.assertEqual(referee_lines.read_allowed_rules('log referee allows: hands\n'), set())

    def test_a_copy_played_back_to_and_never_judged_is_not_trusted(self):
        """A copy played back to and never judged is not trusted."""
        self.assertTrue(referee_lines.nothing_judged('log a\nreplay me 2\n', []))
        # A copy glimpsed for a moment has no summary line.
        self.assertTrue(referee_lines.nothing_judged('replay me 2\n', LINES[:1]))
        self.assertTrue(referee_lines.nothing_judged('replay me 2\n', ['Referee: copy FF001BB1 judged at 2 frame ends, worst: broken now: nothing']))

    def test_a_judged_copy_an_npc_replay_and_an_allowed_script_are_trusted(self):
        """A judged copy an npc replay and an allowed script are trusted."""
        self.assertFalse(referee_lines.nothing_judged('replay me 2\n', ['Referee: copy FF001BB1 judged at 120 frame ends, worst: intact 1.00; broken now: nothing']))
        self.assertFalse(referee_lines.nothing_judged('replay npc\n', []))
        self.assertFalse(referee_lines.nothing_judged('# referee allows: unwatched\nreplay me\n', []))


if __name__ == '__main__':
    unittest.main()
