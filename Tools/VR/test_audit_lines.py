"""Tests of audit_lines.py: what a test prints of the sync audit."""
import unittest

from audit_lines import audit_found, audit_text

LOG = """[2027-01-02 05:57:31.158] [info] [tid 1]  Audit: differs kind=npc-double tick=1 actor 2 and actor 5: the same NPC
[2027-01-02 05:57:32.158] [info] [tid 1]  Audit: differs kind=npc-double tick=2 actor 2 and actor 9: the same NPC
[2027-01-02 05:59:14.449] [info] [tid 1]  Audit: missed kind=action tick=3 actor A detail E4: seen by player 20 'One', not by player 23 'Bot'
[2027-01-02 05:59:15.449] [info] [tid 1]  Audit: missed kind=hit tick=4 actor A on actor B: seen by player 1 'One', not by player 2 'Two', the game that decides it
[2027-01-02 05:59:16.449] [info] [tid 1]  Audit: minute tick=5 kind=npc-held compared=3 agreed=3
"""


class AuditLines(unittest.TestCase):
    def test_differences_and_misses_are_counted_by_kind(self):
        found = audit_found(LOG)
        self.assertEqual(audit_text(found), 'differs npc-double 2, missed hit 1')
        self.assertTrue(found['differs npc-double'][1].startswith('tick=1 '))

    def test_what_only_a_bot_missed_is_left_out(self):
        self.assertNotIn('missed action', audit_found(LOG))

    def test_what_a_game_missed_with_a_bot_is_counted(self):
        line = "Audit: missed kind=action tick=3 actor A detail E4: seen by player 20 'One', not by "
        for missed_by in ("player 23 'Bot', player 1 'Real'", "player 1 'Real', player 23 'Bot'", "player 23 'Bot', player 24 'Bot2', player 1 'Real'"):
            self.assertIn('missed action', audit_found(line + missed_by), missed_by)
        self.assertEqual(audit_found(line + "player 23 'Bot', player 24 'Bot2'"), {})

    def test_a_quiet_log_says_nothing(self):
        self.assertEqual(audit_text(audit_found('')), 'nothing')


if __name__ == '__main__':
    unittest.main()
