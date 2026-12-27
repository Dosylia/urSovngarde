"""Tests for journey_steps.py: a failure carries the step it happened in.

Run: python Tools/VR/test_journey_steps.py
"""
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import journey_steps  # noqa: E402


class StepNames(unittest.TestCase):
    def setUp(self):
        """Take the run through the steps the tests ask about."""
        self.steps = journey_steps.Steps()
        self.steps.note('-- step: walk', 1, 0, 100)
        self.steps.note('-- a note, not a step', 2, 0, 150)
        self.steps.note('-- step: sword', 3, 1, 200)

    def test_each_failed_result_is_named_for_its_step(self):
        """Each failed result is named for its step."""
        results = [(False, 'start', ''), (False, 'slide below 20', ''), (True, 'copy 3d', ''), (False, 'hands within 80', '')]
        self.assertEqual([line for _, line, _ in self.steps.named_results(results)],
                         ['start', 'slide below 20 [step: walk]', 'copy 3d', 'hands within 80 [step: sword]'])

    def test_an_invalid_reason_is_named_for_its_step(self):
        """An invalid reason is named for its step."""
        self.assertEqual(self.steps.named_invalid(['no copy', 'no sword']), ['no copy [step: walk]', 'no sword [step: sword]'])

    def test_a_client_line_is_named_for_the_step_that_was_running(self):
        """A client line is named for the step that was running."""
        self.assertEqual(self.steps.named_at_line('hands', 99), 'hands')
        self.assertEqual(self.steps.named_at_line('hands', 100), 'hands [step: walk]')
        self.assertEqual(self.steps.named_at_line('hands', 500), 'hands [step: sword]')


if __name__ == '__main__':
    unittest.main()
