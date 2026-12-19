"""Tests for random_play.py: the scripts it writes.

Run: python Tools/VR/test_random_play.py
"""
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import random_play  # noqa: E402
import referee_lines  # noqa: E402


class RandomPlay(unittest.TestCase):
    def test_a_seed_always_writes_the_same_script(self):
        """A seed always writes the same script."""
        self.assertEqual(random_play.write_script(7), random_play.write_script(7))
        self.assertNotEqual(random_play.write_script(7), random_play.write_script(8))

    def test_every_round_plays_the_player_back_and_checks_the_copy_was_posed(self):
        """Every round plays the player back and checks the copy was posed."""
        script = random_play.write_script(3, 5)
        self.assertEqual(script.count('\nreplay me '), 5)
        self.assertEqual(script.count('hands -- owner'), 5)
        # A hand lift is always taken back before the next round.
        lifts = [line for line in script.splitlines() if line.startswith('handlift ')]
        self.assertEqual(len(lifts) % 2, 0)
        self.assertEqual(lifts[1::2], ['handlift 0'] * (len(lifts) // 2))
        self.assertTrue(referee_lines.nothing_judged(script, []))
        self.assertEqual(referee_lines.read_allowed_rules(script), set())


if __name__ == '__main__':
    unittest.main()
