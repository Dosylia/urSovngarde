"""Eight players on one server, which is as many as it takes, without a game: eight bots.

    python Tools/VR/crowd-check.py                    every scenario, side by side, about a minute
    python Tools/VR/crowd-check.py rejoin             one of them
    python Tools/VR/crowd-check.py --bad-network      on bad connections: 100 ms late, 5 % lost, 5 % out of order

together   All walk apart and take damage. Each must see the other seven where they stand, with their health, and a ninth player is refused.
handover   One brings an NPC and crashes; then whoever gets the NPC leaves. It must go to one player at a time until one is left.
rejoin     Seven leave at once and join again at once, then all eight. Nobody may see a player or an NPC twice, or miss one.

A bot has no game: this tests the server and the protocol, not what a headset shows. live-crowd-eight.txt does that on the rig.
The bad connection is on what the bots send, not on what the server sends them.
Each scenario has a server of its own, on a free port, in build/.../release/crowd/<scenario>, with every bot's script and log.
"""
import argparse
import ctypes
import math
import os
import re
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from ctypes import wintypes

import bot_server
import crowd_reports
from bot_server import bot_log, start_bot, wait_for

PLAYERS = 8
# Far enough apart that no two are taken for each other, near enough that all are in range of each other.
WALK_UNITS = 1500
JOIN_LIMIT = 40
# The eight must still be there when the ninth asks.
REFUSAL_LIMIT = 8
SCENARIO_LIMIT = 110
MOST_SERVER_CPU = 50
MOST_FAULTS_SHOWN = 12
BAD_NETWORK = {'STBOT_FAKE_LAG_MS': '100', 'STBOT_FAKE_LOSS_PCT': '5', 'STBOT_FAKE_REORDER_PCT': '5'}


class Invalid(Exception):
    """The scenario could not be set up, so it says nothing about the server."""


def values_of(number):
    """
    What tells the bots apart: each walks in its own direction and takes its own damage.

    @param number The bot's number, from 1.
    @return The values for crowd_reports.fill_in.
    """
    angle = 2 * math.pi * number / PLAYERS
    damage = 5 * number
    return {'number': number, 'east': round(WALK_UNITS * math.cos(angle)), 'north': round(WALK_UNITS * math.sin(angle)), 'damage': damage, 'health': 100 - damage}


def cpu_seconds(process):
    """
    The processor time a program has used so far.

    @param process The program, started by this one.
    @return Seconds of one core.
    """
    times = [wintypes.FILETIME() for _ in range(4)]
    ctypes.windll.kernel32.GetProcessTimes(wintypes.HANDLE(int(process._handle)), *[ctypes.byref(t) for t in times])
    return sum((t.dwHighDateTime << 32 | t.dwLowDateTime) / 1e7 for t in times[2:])


class Crowd:
    """A server of its own with eight bots on it, for one scenario."""

    def __init__(self, folder, env):
        """
        Start the server.

        @param folder The scenario's folder, for the server, the scripts and the logs.
        @param env The environment of every bot, which carries the bad connection.
        """
        self.folder = folder
        self.env = env
        self.bots = {}
        self.notes = []
        self.server, self.address = bot_server.start_own_server(folder)

    def start(self, number, script):
        """
        Start one bot with its own copy of a script.

        @param number The bot's number, from 1.
        @param script The script in Code/bot/scripts, without ".txt".
        """
        with open(os.path.join(bot_server.ROOT, 'Code', 'bot', 'scripts', script + '.txt'), encoding='utf-8') as f:
            text = crowd_reports.fill_in(f.read(), number, PLAYERS, values_of)
        own = os.path.join(self.folder, 'bot-%d.txt' % number)
        with open(own, 'w', encoding='utf-8') as f:
            f.write(text)
        self.bots[number] = start_bot(own, 'Crowd%d' % number, self.log_path(number), '--standalone', '--host-timeout', '2', '--x', '0', '--y', '0',
                                      '--max-runtime', str(SCENARIO_LIMIT), server=self.address, env=self.env)

    def fill(self, script, first=None):
        """
        Bring in all eight, one after the other: a player's number, character and player id are then the same number.

        @param script The script of every bot.
        @param first The script of the first one, when it has its own.
        """
        for number in range(1, PLAYERS + 1):
            self.start(number, first if first and number == 1 else script)
            if not wait_for('player %d to join' % number, JOIN_LIMIT, lambda: 'In the world: our character is' in self.log(number)):
                raise Invalid('player %d did not join' % number)
            joined = re.search(r'our character is ([0-9A-F]+) .*player id (\d+)', self.log(number))
            if not joined or (int(joined.group(1), 16), int(joined.group(2))) != (number, number):
                raise Invalid('player %d is not character and player %d on this server' % (number, number))

    def log_path(self, number):
        """The log file of a bot, by its number."""
        return os.path.join(self.folder, 'bot-%d.log' % number)

    def log(self, number):
        """What a bot wrote so far, by its number."""
        return bot_log(self.log_path(number))

    def wait_for_ends(self, numbers):
        """
        Wait until these bots have ended their scripts.

        @param numbers The bots.
        @return The faults: a bot that did not end, or whose own checks failed.
        """
        wait_for('the bots to end', SCENARIO_LIMIT, lambda: all(self.bots[n].poll() is not None for n in numbers))
        faults = []
        for number in numbers:
            failed = re.findall(r'\[script\] (FAILED .*)', self.log(number))
            if failed or self.bots[number].poll() != 0 or '[script] done' not in self.log(number):
                faults.append('player %d: %s' % (number, '; '.join(failed) or 'did not finish (exit code %s)' % self.bots[number].poll()))
        return faults

    def reports(self, which):
        """
        One report of each of the eight.

        @param which Which of a bot's reports: 0 is its first.
        @return The reports by the bot's number, and the faults: the bots without that report.
        """
        read = {number: crowd_reports.read_reports(self.log(number)) for number in range(1, PLAYERS + 1)}
        faults = ['player %d wrote no report %d' % (number, which + 1) for number, found in read.items() if len(found) <= which]
        return {number: found[which] for number, found in read.items() if len(found) > which}, faults

    def server_faults(self):
        """What the server itself says went wrong: it stopped, or it logged an error."""
        faults = ['the server stopped with exit code %s' % self.server.poll()] if self.server.poll() is not None else []
        said = bot_log(os.path.join(self.folder, 'logs', 'STServerOut.log')).splitlines()
        return faults + ['the server logged: ' + line[line.index('[error]'):] for line in said if '[error]' in line]

    def end(self):
        """Stop every bot and the server of this scenario."""
        for process in list(self.bots.values()) + [self.server]:
            if process.poll() is None:
                process.kill()
                process.wait()


def together(crowd):
    """
    All eight walk apart and take damage, and a ninth player asks to join.

    @param crowd The server and its bots.
    @return The faults in words.
    """
    crowd.fill('crowd-together')
    used, since = cpu_seconds(crowd.server), time.time()
    ninth = PLAYERS + 1
    crowd.start(ninth, 'crowd-handover')
    refused = wait_for('the ninth player to be refused', REFUSAL_LIMIT, lambda: 'Refused: server full' in crowd.log(ninth))
    faults = [] if refused else ['a ninth player was not refused']
    faults += crowd.wait_for_ends(range(1, ninth))
    cpu = 100 * (cpu_seconds(crowd.server) - used) / (time.time() - since)
    crowd.notes.append('the server used %.1f %% of one core' % cpu)
    if cpu > MOST_SERVER_CPU:
        faults.append('the server used %.0f %% of one core' % cpu)
    reports, missing = crowd.reports(0)
    return faults + missing + (crowd_reports.player_faults(reports) if not missing else [])


def handover(crowd):
    """
    The first player crashes with an NPC, and everyone it then goes to leaves.

    @param crowd The server and its bots.
    @return The faults in words.
    """
    crowd.fill('crowd-handover', first='crowd-handover-first')
    if not wait_for('the NPC', JOIN_LIMIT, lambda: 'the NPC is here' in crowd.log(1)):
        raise Invalid('the first player never got its NPC')
    crowd.bots[1].kill()
    faults = crowd.wait_for_ends(range(2, PLAYERS + 1))
    order, wrong = crowd_reports.handover_faults({number: crowd.log(number) for number in crowd.bots}, 1)
    crowd.notes.append('the NPC went from player to player: ' + ', '.join(map(str, order)))
    for left_before, number in enumerate(order[1:], 1):
        seen = [len(report['players']) for report in crowd_reports.read_reports(crowd.log(number))]
        if seen != [PLAYERS - 1 - left_before]:
            wrong.append('player %d saw %s others when %d were left' % (number, seen, PLAYERS - 1 - left_before))
    return faults + wrong


def rejoin(crowd):
    """
    Seven players leave and join again at once, then all eight.

    @param crowd The server and its bots.
    @return The faults in words.
    """
    crowd.fill('crowd-rejoin', first='crowd-rejoin-first')
    faults = crowd.wait_for_ends(crowd.bots)
    for which, (after, npcs) in enumerate((('seven rejoined', PLAYERS), ('all eight rejoined', 0))):
        reports, missing = crowd.reports(which)
        found = missing or crowd_reports.player_faults(reports) + crowd_reports.npc_faults(reports, npcs)
        faults += ['after %s: %s' % (after, fault) for fault in found]
    return faults


SCENARIOS = {'together': together, 'handover': handover, 'rejoin': rejoin}


def run_scenario(name, bad_network):
    """
    Run one scenario on a server of its own and print its verdict.

    @param name The scenario.
    @param bad_network True for bots on bad connections.
    @return True when it passed.
    """
    started = time.time()
    title = name + (' on bad connections' if bad_network else '')
    folder = os.path.join(bot_server.RELEASE, 'crowd', title.replace(' ', '-'))
    crowd = Crowd(folder, dict(os.environ, **(BAD_NETWORK if bad_network else {})))
    try:
        faults = SCENARIOS[name](crowd)
        faults += crowd.server_faults()
        verdict = 'FAIL' if faults else 'PASS'
    except Invalid as why:
        faults, verdict = [str(why)], 'INVALID'
    finally:
        crowd.end()
    shown = faults[:MOST_FAULTS_SHOWN] + (['and %d more' % (len(faults) - MOST_FAULTS_SHOWN)] if len(faults) > MOST_FAULTS_SHOWN else [])
    print('\n'.join(['%s  %s (%.0f s)' % (verdict, title, time.time() - started)] + ['   ' + line for line in crowd.notes + shown]), flush=True)
    return verdict == 'PASS'


def main():
    """
    Run the scenarios the command line names.

    @return 0 when all passed, 1 when one did not, 2 when nothing was started.
    """
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('scenarios', nargs='*', help='together, handover, rejoin; all three when none is named')
    parser.add_argument('--bad-network', action='store_true', help='100 ms late, 5 %% lost, 5 %% out of order')
    args = parser.parse_args()
    unknown = [name for name in args.scenarios if name not in SCENARIOS]
    if unknown:
        parser.error('no scenario ' + ', '.join(unknown))
    if bot_server.game_is_running():
        print('The game is running, and 24 bots beside it would slow it down. Not started.')
        return 2
    names = args.scenarios or list(SCENARIOS)
    with ThreadPoolExecutor(len(names)) as pool:
        passed = list(pool.map(lambda name: run_scenario(name, args.bad_network), names))
    return 0 if all(passed) else 1


if __name__ == '__main__':
    sys.exit(main())
