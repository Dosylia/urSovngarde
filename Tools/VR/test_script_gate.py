"""Tests for script_gate.py: the lines a "wait until" becomes.

Run: python Tools/VR/test_script_gate.py
"""
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import script_gate  # noqa: E402


class AddGates(unittest.TestCase):
    def test_a_wait_until_line_holds_the_bot_for_the_check(self):
        """A wait until line holds the bot for the check."""
        self.assertEqual(script_gate.add_gates('wait until 10 copy exists\r\nlog done\r\n'),
                         'log DO until 10 copy exists\nlisten live-gate.txt\nlog done\n')

    def test_a_plain_wait_stays(self):
        """A plain wait stays."""
        self.assertEqual(script_gate.add_gates('wait 10\nwaitfor inworld 5\n'), 'wait 10\nwaitfor inworld 5\n')

    def test_a_check_with_spaces_is_kept_whole(self):
        """A check with spaces is kept whole."""
        self.assertIn('log DO until 5 logged Referee: watching copy\n', script_gate.add_gates('wait until 5 logged Referee: watching copy\n'))


if __name__ == '__main__':
    unittest.main()
