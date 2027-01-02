"""Every check the scripts ask is one live-check.py knows, so a misspelt one is found without starting the game."""
import contextlib
import glob
import importlib.util
import io
import os
import re
import types
import unittest
import urllib.error

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPTS = os.path.join(HERE, '..', '..', 'Code', 'bot', 'scripts', 'live-*.txt')
_ASKS = re.compile(r'^\s*log (?:CHECK|REQUIRE) (.+?)\s*$')


class NoGame(Exception):
    """What every question to the game ends in here."""


class QuickClock:
    """A clock that only goes on when something waits, so a check that watches the game for a while takes no time."""

    def __init__(self):
        self.now = 0.0

    def time(self):
        """The time now, a little later with each look, so that a loop that only looks ends too."""
        self.now += 0.01
        return self.now

    monotonic = time

    def sleep(self, seconds):
        """Go on by that long."""
        self.now += seconds


def no_game(*args, **kwargs):
    """Stand in for everything that asks the game."""
    raise NoGame()


def load_live_check():
    """
    Load live-check.py, which has a dash in its name.

    @return The module, with the game out of its reach.
    """
    spec = importlib.util.spec_from_file_location('live_check_offline', os.path.join(HERE, 'live-check.py'))
    live = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(live)
    for name in ('tool', 'papyrus', 'papyrus_global', 'position', 'body_pose', 'session_lines', 'node_xy'):
        setattr(live, name, no_game)
    live.urllib = types.SimpleNamespace(request=types.SimpleNamespace(urlopen=no_game, Request=no_game), error=urllib.error)
    live.time = QuickClock()
    live.Run.page = no_game
    live.form_of_server_id = lambda server_id: '1'
    live.is_in_save_load = lambda *args: False
    return live


class KnownChecks(unittest.TestCase):
    def test_every_check_of_every_script_is_known(self):
        live = load_live_check()
        unknown = []
        for path in sorted(glob.glob(SCRIPTS)):
            with open(path, encoding='utf-8') as script:
                asked = [match.group(1) for match in map(_ASKS.match, script) if match]
            for check in asked:
                run = live.Run('test')
                run.bot_id = run.npc_id = run.placed = '1'
                with contextlib.redirect_stdout(io.StringIO()):
                    run.check(check)
                if any(live.NO_SUCH_CHECK in reason for reason in run.invalid):
                    unknown.append('%s: %s' % (os.path.basename(path), check))
        self.assertEqual(unknown, [])


if __name__ == '__main__':
    unittest.main()
