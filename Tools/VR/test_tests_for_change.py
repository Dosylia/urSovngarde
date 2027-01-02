"""Tests of tests_for_change.py: which live scripts a change is run with."""
import importlib.util
import os
import unittest

import tests_for_change as t

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPTS = os.path.join(HERE, '..', '..', 'Code', 'bot', 'scripts')


def default_set():
    """The default set of live-check.py."""
    spec = importlib.util.spec_from_file_location('live_check', os.path.join(HERE, 'live-check.py'))
    live = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(live)
    return live.ALL


class TestsForChange(unittest.TestCase):
    def test_every_script_named_exists(self):
        named = set(t.BASICS) | {name for _, _, tests in t.AREAS for name in tests.split()}
        self.assertEqual([name for name in sorted(named) if not os.path.isfile(os.path.join(SCRIPTS, name + '.txt'))], [])

    def test_every_default_script_belongs_to_an_area(self):
        in_areas = {name for _, _, tests in t.AREAS for name in tests.split()} | set(t.BASICS)
        self.assertEqual([name for name in default_set() if name not in in_areas], [])

    def test_a_change_to_what_npcs_wear_runs_the_players_hands_too(self):
        tests, areas, unknown = t.tests_for(['Code/client/Services/Generic/NpcEquipmentCheck.cpp'], default_set())
        for name in ('live-equip', 'live-offhand-bow', 'live-npc-shield-away'):
            self.assertIn(name, tests)
        self.assertEqual((areas[0][0], unknown), ('what characters wear and hold', []))

    def test_the_last_script_of_the_default_set_stays_last(self):
        tests, _, _ = t.tests_for(['Code/server/Services/ObjectService.cpp'], default_set())
        self.assertEqual(tests[-1], default_set()[-1])

    def test_a_file_no_area_knows_is_named(self):
        _, _, unknown = t.tests_for(['Code/client/CrashHandler.cpp', 'Code/client/xmake.lua', 'README.md'], default_set())
        self.assertEqual(unknown, ['Code/client/CrashHandler.cpp'])

    def test_an_edited_script_runs_and_a_change_of_tools_alone_runs_nothing_else(self):
        self.assertEqual(t.tests_for(['Code/bot/scripts/live-body-judged.txt', 'Tools/VR/live-check.py'], default_set())[0], ['live-body-judged'])


if __name__ == '__main__':
    unittest.main()
