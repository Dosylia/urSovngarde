"""Tests of left_behind.py: which characters a script's bot leaves in the player's game."""
import unittest

from left_behind import left_behind


MADE = '[info]  Spawn Actor: %s, and NPC %s'


class LeftBehind(unittest.TestCase):
    def test_a_bots_npc_taken_over_is_named_once(self):
        lines = [MADE % ('FF001213', 'Bear'), MADE % ('FF001215', 'Lydia the Second'),
                 '[info]  Gained ownership of actor 300003 (form FF001213) at epoch 2',
                 '[info]  TakeoverDiag: NPC FF001213 3 s after the gain',
                 '[info]  Gained ownership of actor 300003 (form FF001213) at epoch 4',
                 '[info]  Gained ownership of actor 300004 (form FF001215) at epoch 2']
        self.assertEqual(left_behind(lines), {'FF001213': 'Bear', 'FF001215': 'Lydia the Second'})
        self.assertEqual(left_behind(lines, since=5), {'FF001215': 'Lydia the Second'})

    def test_one_taken_away_is_not_left_and_neither_is_the_next_with_its_id(self):
        taken_over = '[info]  Gained ownership of actor 300003 (form FF001213) at epoch 2'
        for gone in ('[info]  Deleted actor FF001213', '[info]  Temporary Remote Deleted FF001213: it waited out the limit'):
            self.assertEqual(left_behind([MADE % ('FF001213', 'Bear'), taken_over, gone]), {})
        self.assertEqual(left_behind([MADE % ('FF001213', 'Bear'), taken_over, MADE % ('FF001213', 'Wolf')]), {})
        self.assertEqual(left_behind([MADE % ('FF001213', 'Bear'), taken_over, MADE % ('FF001213', 'Wolf'), taken_over]), {'FF001213': 'Wolf'})

    def test_the_games_own_npc_coming_back_stays(self):
        self.assertEqual(left_behind(['Gained ownership of actor 1A (form 1A67F) at epoch 3', 'Gained ownership of actor 1A (form 0) at epoch 3']), {})


if __name__ == '__main__':
    unittest.main()
