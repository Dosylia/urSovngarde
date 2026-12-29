"""Tests for perf_lines.py: the client's half-minute performance lines.

Run: python Tools/VR/test_perf_lines.py
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import perf_lines  # noqa: E402

LINE = ('[2026-12-29 15:13:11.667] [info] [tid 1]  Perf last 30 s: 2756 frames, avg 10.9 ms (92 fps), p95 11.6 ms, p99 13.2 ms, 2 frames over 50 ms; '
        'mod update avg 0.27 ms, max 10.8 ms, longest frame 1889 ms%s, audit 0.01 ms/frame (2756 calls, longest 0.6 ms); pause counter 0, 1 menus open')


class ReadPerf(unittest.TestCase):
    def test_bodies_count_for_the_mod(self):
        """The time for other players' bodies is added to the mod's own update, and is nothing when there are none."""
        lines = [LINE % '', 'something else', LINE % ', VR pose 0.50 ms/frame (2756 calls, longest 1.1 ms)']
        first = {'fps': 92, 'p95': 11.6, 'longest': 1889.0, 'slow': 2, 'mod': 0.27}
        self.assertEqual(perf_lines.read_perf(lines), [first, dict(first, mod=0.77)])


if __name__ == '__main__':
    unittest.main()
