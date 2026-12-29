"""Tests for crowd_reports.py: a bot's own copy of a shared script, and the judging of what eight bots saw.

Run: python Tools/VR/test_crowd_reports.py
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import crowd_reports  # noqa: E402

PLACES = {1: (0.0, 0.0, 0.0), 2: (500.0, 0.0, 0.0), 3: (0.0, 500.0, 0.0)}


def reports_that_agree():
    """Three players who see each other where they stand, and two NPCs, both run by player 1."""
    return {number: {'me': place, 'players': [other for n, other in PLACES.items() if n != number],
                     'npcs': dict.fromkeys(('9', 'A'), 'ours' if number == 1 else 'theirs')} for number, place in PLACES.items()}


def told(*changes):
    """A bot's log with these changes of owner, as pairs of epoch and player."""
    return '\n'.join("[12:00:00.000] [info] Actor 9 is now player %d's at epoch %d -- not us" % (owner, epoch) for epoch, owner in changes)


class FillIn(unittest.TestCase):
    def test_own_and_others_values(self):
        """A bot gets its own values, and a line about the others once for each of them."""
        script = crowd_reports.fill_in('damage {damage}\nexpect health {other_number} == {other_health}', 2, 3,
                                       lambda n: {'number': n, 'damage': n * 10, 'health': 100 - n * 10})
        self.assertEqual(script, 'damage 20\nexpect health 1 == 90\nexpect health 3 == 70\n')


class ReadReports(unittest.TestCase):
    def test_two_blocks(self):
        """Each block is read on its own; a block without its end does not count."""
        log = ('x [report] actor 9 ref none alive ours at 1 2 3 health 100\nx [report] player 1 2 -3\nx [report] me 4 5 6\nx [report] end\n'
               'x [report] me 7 8 9\nx [report] end\nx [report] player 1 1 1\n')
        self.assertEqual(crowd_reports.read_reports(log), [{'me': (4, 5, 6), 'players': [(1, 2, -3)], 'npcs': {'9': 'ours'}},
                                                           {'me': (7, 8, 9), 'players': [], 'npcs': {}}])


class PlayerFaults(unittest.TestCase):
    def test_agreement(self):
        """Players who see each other where they stand have no faults."""
        self.assertEqual(crowd_reports.player_faults(reports_that_agree()), [])

    def test_one_missing_one_elsewhere_and_a_ghost(self):
        """A player not seen, one seen in the wrong place, and one too many are each a fault."""
        reports = reports_that_agree()
        reports[1]['players'].remove(PLACES[3])
        reports[2]['players'] = [PLACES[1], (0.0, 540.0, 0.0)]
        reports[3]['players'].append(PLACES[1])
        self.assertEqual(crowd_reports.player_faults(reports), ['player 1 does not see player 3 where they stand', 'player 2 does not see player 3 where they stand',
                                                                'player 2 sees 1 more than there are', 'player 3 sees 1 more than there are'])


class NpcFaults(unittest.TestCase):
    def test_agreement(self):
        """NPCs all know, each run by one player, have no faults."""
        self.assertEqual(crowd_reports.npc_faults(reports_that_agree(), 2), [])

    def test_wrong_count_unknown_and_owners(self):
        """A wrong count, an NPC a player does not know, one with two owners and one with none are each a fault."""
        reports = reports_that_agree()
        reports[2]['npcs'] = {'9': 'ours'}
        reports[1]['npcs']['A'] = 'theirs'
        self.assertEqual(crowd_reports.npc_faults(reports, 3), ['2 NPCs known, 3 expected', 'NPC 9 is run by 2 players', 'NPC A is not known to player 2',
                                                                'NPC A is run by 0 players'])


class HandoverFaults(unittest.TestCase):
    def test_from_player_to_player(self):
        """An NPC that goes to one player after another, known to all still there, has no faults."""
        logs = {1: '', 2: told((2, 3), (3, 2)), 3: told((2, 3))}
        self.assertEqual(crowd_reports.handover_faults(logs, 1), ([1, 3, 2], []))

    def test_faults(self):
        """Two owners at once, an owner who had left, a player not told, and a player it never came to are each a fault."""
        self.assertEqual(crowd_reports.handover_faults({1: '', 2: told((2, 2)), 3: told((2, 3))}, 1)[1],
                         ['at epoch 2 the players name the owners [2, 3]', 'the NPC never came to player 2, 3'])
        self.assertEqual(crowd_reports.handover_faults({1: '', 2: told((2, 1))}, 1)[1], ['at epoch 2 the NPC went to player 1, who had left', 'the NPC never came to player 2'])
        self.assertEqual(crowd_reports.handover_faults({1: '', 2: told((2, 2)), 3: told((3, 3))}, 1)[1], ['player 3 was never told of epoch 2'])


if __name__ == '__main__':
    unittest.main()
