"""An unattended play session of two real games: the player's game plays a route of what players do together, the rig's game leads and follows it.

    powershell -File Tools/VR/headless.ps1 up -WithPlayer -Rehearsal     both games, nobody in the headset; the rig's game connects first and leads
    python Tools/VR/autoplay.py [--steps start,walk,...] [--rounds N]     the route (all steps by default), about 10 minutes a round
    python Tools/VR/autoplay.py compare <earlier run> [...] <later run>   what the later run found that none of the earlier did, step by step
    powershell -File Tools/VR/headless.ps1 down

The player's game joins the party as player 2 does in play, so its copies of the leader's NPCs are watched: what players report wrong most.
The rig's game follows it as play-together.py follows a person, and the same watchers run: the scanner of two-games-bugs.py, and every
warning, error and ownership event of both games and the server. Each is kept under the step it happened in.
Results: build/autoplay/<time>/ with feed.txt, findings.txt, steps.json and summary.txt.
Runs on a build before a change and one after it, compared, show what the change broke: failed checks, findings, warnings and errors new in a step.
Two runs of one build differ by chance too (a stutter, a slow load): the more earlier runs, the less of that is told as new.
It only drives a game nobody plays: a run with a person in the headset (up -WithPlayer without -Rehearsal) is refused.
"""
import argparse
import collections
import importlib.util
import json
import math
import os
import re
import sys
import time

import psutil

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import play  # noqa: E402
from pcfolders import client_dir  # noqa: E402

ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
OUT = os.path.join(ROOT, 'build', 'autoplay')
# Riverwood's map marker: a reference every game holds, so a MoveTo to it is no console travel to a cell.
RIVERWOOD = '162A4'
ITEM_BASE = '0x00012EB7'
SAVE_NAME = 'STAutoplay'
# How far a game may draw the other player from where that player is: the copy plays a quarter second behind, and the rig's player may be on its way.
SEEN_WITHIN = 300
# After a shared rest, how far a copy may stand from its player, and for how many of the 20 s watched it may stand farther (T-334: 270 units for 14 s).
CAUGHT_UP_WITHIN = 150
OFF_AT_MOST_SECONDS = 4
# A count of a line kind this many times the earlier run's, and at least this many, is worth reading too.
MORE_TIMES, MORE_AT_LEAST = 3, 10
REPEATS = re.compile(r'^(\d+) more in the last minute: (\S+) (.*)$')
# A number, decimal or not, a form id, or a hex id with no digit in it ("item A").
KIND_NUMBER = re.compile(r'-?\b(?:0x)?[0-9A-Fa-f]*\d[0-9A-Fa-f]*(?:\.\d+)?\b|\b[0-9A-F]{1,8}\b')
# What is said in parentheses names an action, a module or a place: the same kind of line either way.
PARENTHESES = re.compile(r'\([^()]*\)')
# A line of a game or the server that tells of something going wrong, as summarise() writes its kind.
PROBLEM = re.compile(r'^\S+ (?:WARNING|ERROR|CRITICAL) ')
# What a game writes about an actor it runs that the server does not know, so no other game sees what it does.
# A repeat the feed sums up has its ids as #.
UNKNOWN_TO_SERVER = re.compile(r'Health change of (\S+) .*has no server id and none is pending|server id not found for form id (\S+)')


def load_play_together():
    """play-together.py as a module: its follower, feed and scanner are this run's too.

    @return The module.
    """
    spec = importlib.util.spec_from_file_location('play_together', os.path.join(HERE, 'play-together.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


pt = load_play_together()


class Run:
    """The two games, the watchers, and what each step saw."""

    def __init__(self, state, out):
        root = os.path.dirname(os.path.dirname(state['profileDir']))
        play.FUS_ROOTS.insert(0, root)
        self.state, self.out = state, out
        self.bugs = pt.load_two_games_bugs(os.path.join(client_dir(root), 'logs'))
        self.say_line = pt.Say(os.path.join(out, 'feed.txt'))
        self.step = 'setup'
        self.lines = []
        self.you, self.rig = self.bugs.Game('you', 8921, 1), self.bugs.Game('rig', 8922, 2)
        self.scanner = self.follower = self.feed = None
        self.spawned = []
        self.checks = []

    def say(self, label, text):
        """Prints a line, keeps it in feed.txt and under the running step.

        @param label Who it is about: you, rig, server, sync, step.
        @param text The line.
        """
        self.say_line(label, text)
        self.lines.append({'step': self.step, 'label': label, 'text': text})

    def check(self, what, ok, text):
        """Records what a step verified itself, and says it.

        @param what A short name, the same in every run.
        @param ok Whether it held.
        @param text What was measured.
        """
        self.checks.append({'step': self.step, 'what': what, 'ok': bool(ok), 'text': text})
        self.say('check', '%s %s: %s' % ('ok' if ok else 'FAILED', what, text))

    def games_alive(self):
        """Whether both games' processes still run.

        @return True when both do.
        """
        return psutil.pid_exists(self.state['playerPid']) and psutil.pid_exists(self.state['rigPid'])

    def start(self):
        """Prepares both players and starts the feed, the scanner and the follower."""
        if not self.you.p.alive() or not self.rig.p.alive():
            raise SystemExit("A game does not answer: the player's on 8921 %s, the rig's on 8922 %s." % (bool(self.you.p.alive()), bool(self.rig.p.alive())))
        name = self.you.view()['name']
        pt.prepare_rig(self.rig, False, self.say)
        self.you.start_body()
        self.you.tough()
        self.feed = pt.Feed([('you', pt.Tail(self.you.log_path), pt.CLIENT_EVENTS), ('rig', pt.Tail(self.rig.log_path), pt.CLIENT_EVENTS),
                             ('server', pt.Tail(pt.SERVER_LOG), pt.SERVER_EVENTS)], self.say)
        self.scanner = pt.make_scanner(self.bugs, self.you, self.rig, self.out, self.say, [])
        self.follower = pt.Follower(self.you, self.rig, name, self.say)
        for thread in (self.feed, self.scanner, self.follower):
            thread.start()

    def stop(self):
        """Stops the watchers and lets go of both virtual bodies."""
        for thread in (self.feed, self.scanner, self.follower):
            if thread:
                thread.done = True
        for game in (self.you, self.rig):
            if game.body:
                game.body.finish()

    def trip(self, act, seconds=150):
        """Does something that may take the player elsewhere, and waits until it has: its loading screen started and ended, or the player moved far.

        A loading screen starts a moment after the command, so a game with none up yet has not arrived anywhere.
        @param act What starts the trip.
        @param seconds How long to wait for the end at most.
        @return True when a loading screen came or the player is elsewhere.
        """
        before, at, offset = pt.place(self.you), self.you.p.position(), self.you.log_size()
        act()
        started = time.time()
        moved = False
        while time.time() - started < 25 and not moved:
            time.sleep(1)
            try:
                moved = bool(self.you.lines_since(offset, 'Menu queued: Loading Menu')) or pt.place(self.you) != before or math.dist(self.you.p.position(), at) > 2000
            except Exception:
                # A game inside a load answers nothing.
                moved = True
        end = time.time() + seconds
        while time.time() < end:
            try:
                if 'Loading Menu' not in self.you.p.tool('menu', {'action': 'list'}, 5).get('openMenus', []):
                    break
            except Exception:
                pass
            time.sleep(2)
        time.sleep(4)
        try:
            self.you.room = self.you.p.heading()
        except Exception:
            pass
        return moved

    def together(self, seconds=150):
        """Waits until the rig's player has followed the player here.

        @param seconds How long to wait at most.
        @return True when it did in time.
        """
        end = time.time() + seconds
        while time.time() < end:
            try:
                if self.follower.near_player():
                    return True
            except Exception:
                pass
            time.sleep(3)
        self.say('step', 'the rig did not reach the player in %d s' % seconds)
        return False

    def check_players_seen(self):
        """Checks, with the rig's player beside the player, that each game draws the other player where that player is."""
        if not self.together(60):
            return
        for what, gap in self.copy_gaps().items():
            text = 'no drawn copy of the other player' if gap is None else 'the copy %.0f units from where that player is' % gap
            self.check(what, gap is not None and gap < SEEN_WITHIN, text)

    def copy_gaps(self):
        """How far each game draws the other player from where that player is.

        @return A dict like {'you-draws-rig': 40.0}; None for a game that draws no copy.
        """
        views = {game.label: game.view() for game in (self.you, self.rig)}
        gaps = {}
        for me, other in ((self.you, self.rig), (self.rig, self.you)):
            mine, theirs = views[me.label], views[other.label]
            copy = pt.player_copy(mine, theirs['name'])
            gaps['%s-draws-%s' % (me.label, other.label)] = math.dist(copy['pos'], theirs['at']) if copy and theirs['at'] else None
        return gaps

    def npcs_near(self, reach):
        """The living NPCs the player's game draws near its player, nearest first.

        @param reach Game units.
        @return Actors of Game.view().
        """
        view = self.you.view()
        return sorted((a for a in view['actors'] if a['alive'] and a['has3d'] and a['name'] != view['name'] and math.dist(a['pos'], view['at']) < reach),
                      key=lambda a: math.dist(a['pos'], view['at']))

    def look_around(self, seconds):
        """Looks at the NPCs near the player in turn, as a player in a town does.

        @param seconds How long.
        """
        end = time.time() + seconds
        while time.time() < end:
            people = self.npcs_near(1500)[:6]
            for person in people or [None]:
                if person:
                    self.you.look_at(person['pos'])
                time.sleep(5)
                if time.time() >= end:
                    return

    def doors_here(self):
        """The doors of the player's place, nearest first: a game lists the doors of every place it holds, so indoors only its cell's count, outdoors only those near.

        @return Door references of DevBench.
        """
        here, where = self.you.p.position(), pt.place(self.you)
        doors = [d for d in pt.teleport_doors(self.you)
                 if ((d.get('cell') or {}).get('formId') == where[1] if where[0] == 'cell' else math.dist(d['position'], here) < 4000)]
        return sorted(doors, key=lambda d: math.dist(d['position'], here))

    def through_door(self, door):
        """Moves the player to a door and opens it, and waits out the trip it may start.

        @param door A door reference of DevBench.
        @return Whether the player is in another place now.
        """
        start = pt.place(self.you)
        self.you.papyrus('ObjectReference', 'MoveTo', '0x14', [{'form': door['formId']}, 0.0, 0.0, 0.0, True])
        time.sleep(3)

        def open_it():
            try:
                self.you.papyrus('ObjectReference', 'Activate', door['formId'], [{'form': '0x14'}, False])
            except OSError:
                # A loading screen holds the answer.
                pass
        self.trip(open_it)
        return pt.place(self.you) != start

    def leave_by_door(self, tries=8):
        """Out of the place by its doors, nearest first, until one leads elsewhere: DevBench does not tell a load door from a room's.

        @param tries How many doors to try.
        @return The door that led out, or None.
        """
        for door in self.doors_here()[:tries]:
            if self.through_door(door):
                return door
        return None


def step_start(r):
    """To Riverwood at noon, and the rig after the player."""
    r.trip(lambda: r.you.p.console('player.moveto %s' % RIVERWOOD))
    r.you.p.console('set gamehour to 12')
    r.check('rig-followed', r.together(), "the rig's player came to Riverwood after the player")


def step_walk(r):
    """A walk round a square of 500 units, the rig following."""
    at = r.you.p.position()
    for dx, dy in ((500, 0), (500, 500), (0, 500), (0, 0)):
        r.bugs.walk_to(r.you, (at[0] + dx, at[1] + dy, at[2]), reach=120, seconds=20)
    time.sleep(3)


def step_townsfolk(r):
    """Standing among the town's NPCs for a minute, looking at them."""
    r.look_around(60)


def step_fight(r):
    """Two bandits and a mage placed by the player's game, which the leader's game claims as it comes near; the survivors are killed after 45 s."""
    r.spawned = []
    for base in (r.bugs.BANDIT_MELEE, r.bugs.BANDIT_MELEE, r.bugs.MAGE):
        form = r.you.spawn(base)
        if form:
            r.spawned.append(form)
    r.say('step', 'placed %s' % r.spawned)
    end = time.time() + 45
    while time.time() < end:
        enemies = [a for a in r.npcs_near(2000) if a['form'] in r.spawned]
        if enemies:
            r.you.look_at(enemies[0]['pos'])
        time.sleep(3)
    for form in r.spawned:
        actor = r.you.actor(form)
        if actor and actor['alive']:
            r.you.papyrus('Actor', 'Kill', form, [{'form': '0x14'}])
    time.sleep(8)


def step_loot(r):
    """Takes everything from the fight's bodies."""
    for form in r.spawned:
        actor = r.you.actor(form)
        if actor and not actor['alive']:
            r.you.look_at(actor['pos'])
            r.you.papyrus('ObjectReference', 'RemoveAllItems', form, [{'form': '0x14'}, False, False])
            time.sleep(3)
    time.sleep(5)


def items_near(game, at, reach=600):
    """The dropped items of ITEM_BASE a game holds near a place.

    @param game The game.
    @param at The place.
    @param reach Game units.
    @return Their references.
    """
    refs = game.p.tool('inspect', {'kind': 'refs', 'radius': 0, 'limit': 5000}).get('refs', [])
    return [ref for ref in refs if (ref.get('base') or {}).get('formId') == ITEM_BASE and math.dist(ref['position'], at) < reach]


def step_drops(r):
    """Three items dropped a step apart, then picked up again; the rig's game must show them, then show them gone."""
    start = r.you.p.position()
    # Such an item may lie here already, in both games.
    there_before = len(items_near(r.you, start, 1200)), len(items_near(r.rig, start, 1200))
    r.you.p.console('player.additem %s 3' % ITEM_BASE[2:])
    time.sleep(1)
    for i in range(3):
        r.you.p.console('player.drop %s 1' % ITEM_BASE[2:])
        time.sleep(3)
        r.you.p.hold_key('d', 600)
        time.sleep(1)
    time.sleep(4)
    mine, theirs = items_near(r.you, start, 1200), items_near(r.rig, start, 1200)
    new_mine, new_theirs = len(mine) - there_before[0], len(theirs) - there_before[1]
    r.check('drops-seen', new_mine == new_theirs == 3, "of the 3 dropped, the player's game holds %d, the rig's %d" % (new_mine, new_theirs))
    here = r.you.p.position()
    for ref in sorted(mine, key=lambda ref: math.dist(ref['position'], here))[:3]:
        r.you.papyrus('ObjectReference', 'Activate', ref['formId'], [{'form': '0x14'}, False])
        time.sleep(2)
    time.sleep(5)
    left_mine, left_theirs = len(items_near(r.you, start, 1200)), len(items_near(r.rig, start, 1200))
    r.check('pickups-seen', left_mine == there_before[0] and left_theirs == there_before[1],
            "after picking up the 3, the player's game holds %d (%d before the drops), the rig's %d (%d before)" % (left_mine, there_before[0], left_theirs, there_before[1]))


def step_inn(r):
    """Into the Sleeping Giant Inn, out by its door, back in by the same door and out again, a while among its people each time."""
    r.trip(lambda: r.you.p.console('coc RiverwoodSleepingGiantInn'))
    r.together()
    r.look_around(30)
    for leg in ('out', 'in', 'out again'):
        # Just outside, the nearest door is the one the player came out of.
        door = r.leave_by_door() if leg != 'in' else next((d for d in r.doors_here()[:1] if r.through_door(d)), None)
        r.check('inn-door-' + leg.replace(' ', '-'), door is not None, 'through %s' % (('%s %s' % (pt.landmark_name(door), door['formId'])) if door else 'no door that led elsewhere'))
        r.check('rig-followed-' + leg.replace(' ', '-'), r.together(), "the rig's player followed")
        r.look_around(20)


def step_save_load(r):
    """A save and its load while connected: the player's character leaves the leader's game and comes back."""
    r.you.p.console('save %s' % SAVE_NAME)
    time.sleep(6)

    def load():
        try:
            r.you.p.tool('game', {'action': 'load', 'name': SAVE_NAME}, 60)
        except OSError:
            pass
    r.check('loaded', r.trip(load), 'the save %s loaded while connected' % SAVE_NAME)
    r.check('rig-followed', r.together(), "the rig's player is with the player after the load")
    time.sleep(10)


def step_sleep(r):
    """A shared rest from the Sleep/Wait menu, the player's game asking and the rig's agreeing; then how soon each game draws the other player where it is (T-334)."""
    if not r.together():
        raise RuntimeError("the rig's player is not with the player")
    marks = {game.label: game.log_size() for game in (r.you, r.rig)}
    for game in (r.you, r.rig):
        game.p.tool('menu', {'action': 'open', 'name': 'Sleep/Wait Menu'})
        time.sleep(2)
        game.p.hold_key('e', 200)
        time.sleep(3)

    def logged(pattern, seconds):
        """Whether both games wrote a line matching the pattern since the step began, waiting at most this long."""
        end = time.time() + seconds
        while time.time() < end:
            if all(game.lines_since(marks[game.label], pattern) for game in (r.you, r.rig)):
                return True
            time.sleep(1)
        return False
    r.check('sleep-agreed', logged('SleepVote: everyone confirmed', 30), 'both games logged that everyone confirmed')
    r.check('sleep-ended', logged('SleepVote: .*the clock follows the server again', 90), 'both games rested and follow the server clock again')
    off = collections.Counter()
    for _ in range(20):
        for what, gap in r.copy_gaps().items():
            off[what] += gap is None or gap > CAUGHT_UP_WITHIN
        time.sleep(1)
    for what in ('you-draws-rig', 'rig-draws-you'):
        r.check('%s-after-sleep' % what, off[what] <= OFF_AT_MOST_SECONDS, 'the copy stood more than %d units off, or was not drawn, at %d of 20 s after the rest' % (CAUGHT_UP_WITHIN, off[what]))


def step_whiterun(r):
    """To Whiterun's Bannered Mare, out into the town by its door, a walk and a look among the townsfolk."""
    r.trip(lambda: r.you.p.console('coc WhiterunBanneredMare'))
    r.together()
    r.look_around(20)
    door = r.leave_by_door()
    r.check('mare-door-out', door is not None, 'through %s' % (('%s %s' % (pt.landmark_name(door), door['formId'])) if door else 'no door of the first 8 led out'))
    r.check('rig-followed', r.together(), "the rig's player followed into the town")
    step_walk(r)
    r.look_around(40)


STEPS = [('start', step_start), ('walk', step_walk), ('townsfolk', step_townsfolk), ('fight', step_fight), ('loot', step_loot), ('drops', step_drops),
         ('inn', step_inn), ('sleep', step_sleep), ('save-load', step_save_load), ('whiterun', step_whiterun)]


def unknown_to_server(lines, step):
    """The actors a game ran in a step that the server did not know of, by the game's lines about them.

    @param lines The run's lines (Run.lines).
    @param step The step's name.
    @return Sorted "you 13482"-like names: the game's label and the actor's form id.
    """
    found = set()
    for line in lines:
        match = UNKNOWN_TO_SERVER.search(line['text']) if line['step'] == step else None
        if match:
            game = line['label'] if line['label'] in ('you', 'rig') else line['text'].split(' more in the last minute: ')[-1].split(' ')[0]
            found.add('%s %s' % (game, match.group(1) or match.group(2)))
    return sorted(found)


def kind_of(text):
    """A line or finding with its numbers, ids, places and what it says in parentheses taken out: lines that differ only in those are one kind.

    @param text The line.
    @return The kind.
    """
    return PARENTHESES.sub('(..)', KIND_NUMBER.sub('#', text))[:200]


def summarise(r, steps):
    """What each step saw, by kind: the scanner's findings and the feed's warnings, errors and events.

    @param r The run.
    @param steps The steps run, each {'name', 'start', 'end', 'error'}.
    @return The steps with 'findings' and 'lines', {kind: count}.
    """
    for step in steps:
        step['findings'] = collections.Counter(kind_of(f['key']) for f in r.scanner.found if f['test'] == step['name'])
        lines = collections.Counter()
        for line in r.lines:
            if line['step'] != step['name'] or line['label'] in ('step', 'status', 'sync', 'start', 'end', 'check'):
                continue
            repeat = REPEATS.match(line['text'])
            if line['label'] == 'feed' and repeat:
                lines[kind_of('%s %s' % (repeat.group(2), repeat.group(3)))] += int(repeat.group(1))
            elif line['label'] in ('you', 'rig', 'server') and not line['text'].startswith('frames of the last'):
                lines[kind_of('%s %s' % (line['label'], line['text']))] += 1
        step['lines'] = lines
        step['checks'] = [c for c in r.checks if c['step'] == step['name']]
    return steps


def write_results(out, steps, build, gone):
    """Writes steps.json and summary.txt.

    @param out The run's folder.
    @param steps summarise()'s answer.
    @param build The player's game's build.
    @param gone A text when a game went away during the run, else None.
    """
    with open(os.path.join(out, 'steps.json'), 'w', encoding='utf-8') as f:
        json.dump({'build': build, 'gone': gone, 'steps': steps}, f, indent=1)
    text = ['Autoplay %s, build %s%s' % (os.path.basename(out), build, '; ' + gone if gone else ''), '']
    for step in steps:
        failed = sum(1 for c in step['checks'] if not c['ok'])
        text.append('%s (%.0f s)%s: %d findings, %d checks failed, %d log lines of note' % (step['name'], step['end'] - step['start'], ', FAILED: ' + step['error'] if step['error'] else '',
                                                                                         sum(step['findings'].values()), failed, sum(step['lines'].values())))
        for c in step['checks']:
            text.append('  check %s %s: %s' % ('ok    ' if c['ok'] else 'FAILED', c['what'], c['text']))
        for kind, count in step['findings'].most_common(8):
            text.append('  finding x%d  %s' % (count, kind))
        for kind, count in step['lines'].most_common(12):
            text.append('  log x%-4d %s' % (count, kind[:170]))
    with open(os.path.join(out, 'summary.txt'), 'w', encoding='utf-8') as f:
        f.write('\n'.join(text) + '\n')
    print('\n'.join(text))


def compare(earlier, later):
    """Prints, step by step, what the later run had that none of the earlier did: failed checks and steps, findings, warnings and errors; and events grown a lot.

    Normal events (ownership, takeovers) are told only when they grew: their kinds come and go between two runs of one build.
    @param earlier The earlier runs' folders, the baseline: several runs of one build tell chance from change.
    @param later The later run's folder.
    @return The exit code: 1 when something is new.
    """
    def read(folder):
        """A run's steps.json, its kinds made again as kind_of() makes them now, for runs written by an older one."""
        with open(os.path.join(folder, 'steps.json'), encoding='utf-8') as f:
            run = json.load(f)
        for step in run['steps']:
            for what in ('findings', 'lines'):
                kinds = collections.Counter()
                for kind, count in step[what].items():
                    kinds[kind_of(kind)] += count
                step[what] = kinds
        return run
    baseline, b = [read(folder) for folder in earlier], read(later)
    print('Earlier: %s\nLater:   %s, build %s%s\n' % (', '.join('%s (%s)' % (folder, run['build']) for folder, run in zip(earlier, baseline)), later, b['build'],
                                                     ('\nLATER RUN: ' + b['gone']) if b.get('gone') else ''))
    new = 0
    for step in b['steps']:
        olds = [s for run in baseline for s in run['steps'] if s['name'] == step['name']]
        out = []
        if step['error'] and not any(old['error'] for old in olds):
            out.append('  the step failed: %s' % step['error'])
        failed_before = {c['what'] for old in olds for c in old.get('checks', []) if not c['ok']}
        for c in step.get('checks', []):
            if not c['ok'] and c['what'] not in failed_before:
                out.append('  check FAILED %s: %s' % (c['what'], c['text']))
        for what, word in (('findings', 'finding'), ('lines', 'log line')):
            for kind, count in sorted(step[what].items(), key=lambda kv: -kv[1]):
                was = max((old[what].get(kind, 0) for old in olds), default=0)
                problem = what == 'findings' or PROBLEM.match(kind)
                if not was and problem:
                    out.append('  new %s x%d  %s' % (word, count, kind[:170]))
                elif count >= MORE_AT_LEAST and count >= MORE_TIMES * max(was, 1 if problem else MORE_AT_LEAST):
                    out.append('  more %s x%d (was %d)  %s' % (word, count, was, kind[:170]))
        if out:
            new += 1
            print(step['name'])
            print('\n'.join(out))
    if not new:
        print('Nothing new in any step.')
    return 1 if new else 0


def main():
    """Plays the route, or compares two runs.

    @return The exit code.
    """
    if sys.argv[1:2] == ['compare']:
        if len(sys.argv) < 4:
            print(__doc__.strip())
            return 2
        return compare(sys.argv[2:-1], sys.argv[-1])
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--steps', default=','.join(name for name, _ in STEPS), help='the steps to play, in order, comma-separated')
    parser.add_argument('--rounds', type=int, default=1, help='plays the route this many times; the steps of round n are named <step>-<n>')
    args = parser.parse_args()
    chosen = args.steps.split(',')
    unknown = [s for s in chosen if s not in dict(STEPS)]
    if unknown:
        print('Unknown steps: %s; there are %s' % (', '.join(unknown), ', '.join(name for name, _ in STEPS)))
        return 2

    state = pt.run_state()
    if not state.get('rehearsal'):
        print("A person plays the player's game (up -WithPlayer without -Rehearsal): autoplay drives only a game nobody plays.")
        return 2
    out = os.path.join(OUT, time.strftime('%Y%m%d-%H%M%S'))
    os.makedirs(out)
    r = Run(state, out)
    r.start()
    build = r.you.build()
    r.say('start', 'autoplay of %s on build %s; results in %s' % (', '.join(chosen), build, out))
    steps, gone = [], None
    route = [(name, name if args.rounds == 1 else '%s-%d' % (name, n + 1)) for n in range(args.rounds) for name in chosen]
    try:
        for name, label in route:
            if not r.games_alive():
                gone = "the player's game has gone" if not psutil.pid_exists(state['playerPid']) else "the rig's game has gone"
                r.say('end', gone.upper())
                break
            r.step = r.scanner.test = label
            step = {'name': label, 'start': time.time(), 'error': None}
            r.say('step', '%s: %s' % (label, dict(STEPS)[name].__doc__.split('\n')[0]))
            try:
                dict(STEPS)[name](r)
            except Exception as e:
                step['error'] = '%s: %s' % (type(e).__name__, str(e)[:150])
                r.say('step', '%s FAILED: %s' % (label, step['error']))
            try:
                r.check_players_seen()
            except Exception as e:
                r.say('step', 'players not checked: %s: %s' % (type(e).__name__, str(e)[:150]))
            unknown = unknown_to_server(r.lines, label)
            r.check('npcs-known', not unknown, 'run unknown to the server: %s' % ', '.join(unknown) if unknown else 'every actor either game ran was known to the server')
            step['end'] = time.time()
            steps.append(step)
        if not gone and not r.games_alive():
            gone = 'a game went away in the last step'
        # The last lines of the logs and the scanner's last looks belong to the last step.
        time.sleep(5)
    finally:
        r.stop()
    write_results(out, summarise(r, steps), build, gone)
    return 0


if __name__ == '__main__':
    sys.exit(main())
