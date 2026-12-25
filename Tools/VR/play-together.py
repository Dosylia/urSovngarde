"""Plays beside a player in the headset: the rig's game leads the party and follows the player, and both games are watched for sync faults.

    powershell -File Tools/VR/headless.ps1 up -WithPlayer     the player's game waits at the main menu while the rig's starts and connects first
    python Tools/VR/play-together.py [--mortal]              follows and watches until a game is gone; Ctrl+C stops it
    powershell -File Tools/VR/headless.ps1 down              quits the rig's game once the player has quit theirs

The rig's player holds its headset still, faces the player's character, and walks to it when it is more than about 4 m away.
More than about 40 m away, or stuck, it is moved next to the player. After the player went through a door it takes the same door;
after any other trip it is moved there by the load door nearest the player, since load doors are in every game's memory.
Its sound is off, since it would play in the player's headset too, and it cannot die unless --mortal.

Everything printed also goes to build/play-together/<time>/feed.txt:
  - from both games' logs and the server's: warnings and errors (known noise left out, a repeat counted once a minute),
    ownership, takeovers, deaths, connections, stalls and crashes;
  - the player's frame times every 30 s, since a second game shares the graphics card;
  - the findings of two-games-bugs.py's scanner, which looks at the player's game less often than its own tests do (findings.txt);
  - every minute where both players are and the free memory, with a picture of what the rig's game shows.
The player marks a moment by opening their journal: both games' NPCs and a picture go to marks.txt.
"""
import argparse
import glob
import importlib.util
import json
import math
import os
import re
import sys
import tempfile
import threading
import time
import urllib.error

import psutil

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import play  # noqa: E402
from pcfolders import client_dir  # noqa: E402

ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
STATE_FILE = os.path.join(tempfile.gettempdir(), 'st-headless-state.json')
SERVER_LOG = os.path.join(ROOT, 'build', 'windows', 'x64', 'release', 'logs', 'STServerOut.log')
# Game units, about 70 to a metre: the rig walks beyond the first, is moved beyond the second, and is put this far from the player.
WALK_FROM, MOVE_FROM, BESIDE = 300, 2800, 150
# Closer than this the rig stands in the player (both came through the same door) and steps back.
TOO_CLOSE = 60
# Looks without the player's character before the rig travels to them, and seconds after a trip for it to appear.
UNSEEN_STEPS, ARRIVAL_GRACE = 5, 15
# The base of every map marker (Skyrim.esm, MapMarker): its references are in every game's memory, wherever its player is.
MAP_MARKER = '0x00000010'
# Outdoors, a landmark this near the player is one of their place.
LANDMARK_REACH = 10000
# A door this close to where the rig last saw the player is the one they took.
DOOR_TAKEN = 350
# The scanner looks at both games this often, and reads this many objects a look: each look asks the player's game too.
SCAN_PERIOD, SCAN_OBJECTS = 3.0, 4
PICTURES_KEPT = 30
# The game's master sound category (Skyrim.esm, "$Master").
MASTER_SOUND = '0x000EB803'
LOW_MEMORY_GB = 1.5

LINE = re.compile(r'^\[(?P<when>[\d-]+ [\d:.]+)\] \[(?P<level>\w+)\] \[tid \d+\]\s+(?P<text>.*)$')
# Known noise (CLAUDE.md, "Logs"), each frame of a stall's or crash's stack, the creature names BehaviorVar::Patch lists one a line, and diagnostics too frequent to read live.
NOISE = re.compile(r'MagicService::OnInterruptCastEvent|Mod update took|^\[rsp\+|^r[a-z]x |BehaviorVar|behavior replacers|^[A-Z][A-Za-z]+$'
                   r'|misspelled variable|Hook .* not installed|Address id \d+ differs|RenderPassWatch')
CLIENT_EVENTS = re.compile(r'Connected: the server accepted|Disconnected from server|Gained ownership|Transferring ownership|Takeover:|Handoff:|Ghost:|Presence: removing'
                           r'|Death sync|SpawnDeathDiag|QuestHold|LeaderClaim|ActionFlood|Exit:|CrashPlace|crash occurred|Revive|Trade:|Voice: microphone on'
                           r'|Stall:|Stutter:|FreezeWatchdog')
SERVER_EVENTS = re.compile(r'Transferred ownership|Handoff:|New player|Connection ended|Revive:|Trade:|PartyService|Plugins differ')
PERF = re.compile(r'Perf last 30 s: \d+ frames, avg ([\d.]+) ms \((\d+) fps\), p95 ([\d.]+) ms, p99 ([\d.]+) ms, (\d+) frames over 50 ms')
# A number, an id or a coordinate with its sign: lines that differ only in these are one kind.
NUMBER = re.compile(r'-?\b(0x)?[0-9A-Fa-f]*\d[0-9A-Fa-f]*\b')


class Say:
    """One line on the screen and in feed.txt, from any thread."""

    def __init__(self, path):
        self.path = path
        self.lock = threading.Lock()

    def __call__(self, label, text):
        """Prints one line with the time and who it is about, and appends it to feed.txt."""
        line = '%s [%s] %s' % (time.strftime('%H:%M:%S'), label, text)
        with self.lock:
            print(line, flush=True)
            with open(self.path, 'a', encoding='utf-8') as f:
                f.write(line + '\n')


class Tail:
    """The whole lines a log gained since the last call; a log the game started anew (its 5 MB turn) is read from its start."""

    def __init__(self, path):
        self.path = path
        self.offset = os.path.getsize(path) if os.path.exists(path) else 0

    def new_lines(self):
        """The whole lines written since the last call; an unfinished last line waits for the next."""
        try:
            if os.path.getsize(self.path) < self.offset:
                self.offset = 0
            with open(self.path, 'rb') as f:
                f.seek(self.offset)
                data = f.read()
        except OSError:
            return []
        end = data.rfind(b'\n') + 1
        self.offset += end
        return data[:end].decode('utf-8', 'replace').splitlines()


class Feed(threading.Thread):
    """What a person watching wants from the logs: warnings, errors and the chosen events, each kind once a minute with a count of its repeats."""

    def __init__(self, sources, say):
        super().__init__(daemon=True)
        self.sources = sources
        self.say = say
        self.said = {}
        self.repeats = {}
        self.counted_at = time.time()
        self.done = False

    def take(self, label, line, events):
        """Shows a log line if it matters: the player's frame times, warnings, errors and the chosen events, each kind once a minute."""
        m = LINE.match(line)
        if not m:
            return
        level, text = m.group('level'), m.group('text').strip()
        perf = PERF.search(text)
        if perf:
            if label == 'you':
                self.say('you', 'frames of the last 30 s: avg %s ms (%s fps), p95 %s ms, p99 %s ms, %s over 50 ms' % perf.groups())
            return
        if NOISE.search(text) or (level == 'info' and not events.search(text)):
            return
        key = '%s %s' % (label, NUMBER.sub('#', text if level == 'info' else '%s %s' % (level.upper(), text)))
        if time.time() - self.said.get(key, 0) < 60:
            self.repeats[key] = self.repeats.get(key, 0) + 1
            return
        self.said[key] = time.time()
        self.say(label, text if level == 'info' else '%s %s' % (level.upper(), text))

    def run(self):
        """Reads every log once a second, and once a minute says how often each kind came again."""
        while not self.done:
            for label, tail, events in self.sources:
                for line in tail.new_lines():
                    self.take(label, line, events)
            if time.time() - self.counted_at >= 60:
                for key, count in sorted(self.repeats.items()):
                    self.say('feed', '%d more in the last minute: %s' % (count, key))
                self.repeats.clear()
                self.counted_at = time.time()
            time.sleep(1.0)


def load_two_games_bugs(logs):
    """two-games-bugs.py as a module, reading the logs of this run's install."""
    spec = importlib.util.spec_from_file_location('two_games_bugs', os.path.join(HERE, 'two-games-bugs.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    module.LOGS = logs
    module.OBJECT_CALLS_A_ROUND = SCAN_OBJECTS
    return module


def place(game):
    """Where a game's player is: the worldspace outdoors, the cell indoors."""
    scene = game.p.tool('inspect', {'kind': 'scene'})
    worldspace = scene.get('worldspace') or {}
    if worldspace:
        return 'worldspace', worldspace.get('formId') or worldspace.get('editorId')
    cell = scene.get('cell') or {}
    return 'cell', cell.get('formId') or cell.get('editorId')


def player_copy(view, name):
    """The other player's character in a game's view: drawn, with that name, the nearest one."""
    found = [a for a in view['actors'] if a['name'] == name and a['has3d']]
    return min(found, key=lambda a: math.dist(a['pos'], view['at']), default=None) if view['at'] else None


def landmark_name(ref):
    """What the feed calls a door or a map marker: its own name, its base's, or "the map marker" (markers have none)."""
    if (ref.get('base') or {}).get('formId') == MAP_MARKER:
        return 'the map marker'
    return ref.get('name') or (ref.get('base') or {}).get('name') or '?'


def teleport_doors(game):
    """The doors a game has loaded, with where each stands; DevBench does not tell a load door from another."""
    return game.p.tool('inspect', {'kind': 'refs', 'formType': 'Door', 'radius': 0, 'limit': 500}).get('refs', [])


def landmarks_near(game, at, where):
    """References by a game's player that every game keeps in memory wherever its player is, nearest first:
    map markers, then doors (a load door is always in memory, another door only where it is loaded).
    A game lists every reference it holds, of other places too: indoors only those of the player's cell count, outdoors only those near."""
    def here(ref):
        """Whether a reference is of the player's place."""
        if where[0] == 'cell':
            return (ref.get('cell') or {}).get('formId') == where[1]
        return math.dist(ref['position'], at) < LANDMARK_REACH
    statics = game.p.tool('inspect', {'kind': 'refs', 'formType': 'Static', 'radius': 0, 'limit': 20000}).get('refs', [])
    markers = [r for r in statics if (r.get('base') or {}).get('formId') == MAP_MARKER and here(r)]
    doors = [r for r in teleport_doors(game) if here(r)]
    by_distance = lambda r: math.dist(r['position'], at)
    return sorted(markers, key=by_distance)[:2] + sorted(doors, key=by_distance)[:6]


class Follower(threading.Thread):
    """Keeps the rig's player near the player's character, and facing it."""

    def __init__(self, you, rig, name, say):
        super().__init__(daemon=True)
        self.you, self.rig, self.name, self.say = you, rig, name, say
        self.last_seen = None
        self.stuck = 0
        self.unseen = 0
        self.doing = 'starting'
        self.gap = None
        self.done = False

    def run(self):
        """Takes a step after the player every second until stopped."""
        while not self.done:
            try:
                self.step()
            except Exception as e:
                # A game inside a load answers nothing: tried again a moment later.
                self.doing = 'waiting (%s)' % type(e).__name__
                time.sleep(3)
            time.sleep(1.0)

    def step(self):
        """One decision: travel after the player, move next to them, walk to them, or stand facing them."""
        if place(self.rig) != place(self.you):
            self.travel()
            return
        view = self.rig.view()
        copy = player_copy(view, self.name)
        if not copy:
            # Just after a load the character comes a moment later; for longer, the player is too far for the rig's game to have them loaded.
            self.unseen += 1
            self.doing = "waiting for the player's character to appear"
            if self.unseen >= UNSEEN_STEPS:
                self.travel()
            return
        self.unseen = 0
        self.last_seen = copy['pos']
        self.gap = math.dist(view['at'], copy['pos'])
        if self.gap > MOVE_FROM or self.stuck >= 2:
            self.move_beside(copy, view['at'])
        elif self.gap > WALK_FROM:
            self.doing = 'walking'
            self.walk_to(copy['pos'])
        else:
            self.doing = 'standing by'
            self.stuck = 0
            self.rig.look_at(copy['pos'])
            if self.gap < TOO_CLOSE:
                time.sleep(0.4)
                self.rig.p.hold_key('s', 800)

    def walk_to(self, where):
        """A few steps towards the player; two in a row that move the rig nowhere count as stuck."""
        start = self.rig.p.position()
        self.rig.look_at(where)
        time.sleep(0.4)
        self.rig.p.hold_key('w', 1500)
        time.sleep(1.8)
        self.stuck = self.stuck + 1 if math.dist(self.rig.p.position(), start) < 60 else 0

    def move_beside(self, copy, rig_at):
        """Next to the player's character, on the side the rig comes from."""
        dx, dy = rig_at[0] - copy['pos'][0], rig_at[1] - copy['pos'][1]
        length = math.hypot(dx, dy) or 1.0
        self.rig.papyrus('ObjectReference', 'MoveTo', '0x14', [{'form': copy['form']}, dx / length * BESIDE, dy / length * BESIDE, 0.0, False])
        self.say('rig', 'moved next to the player (%.0f units away%s)' % (self.gap, ', stuck' if self.stuck >= 2 else ''))
        self.stuck = 0
        self.doing = 'moved'
        self.settle()

    def travel(self):
        """After the player: through the door they were at when they left, else by a landmark near them."""
        self.doing, self.gap, self.unseen = 'following the player elsewhere', None, 0
        seen, self.last_seen = self.last_seen, None
        if seen and place(self.rig) != place(self.you):
            door = min(teleport_doors(self.rig), key=lambda d: math.dist(d['position'], seen), default=None)
            if door and math.dist(door['position'], seen) < DOOR_TAKEN and self.trip('Activate', door['formId'], [{'form': '0x14'}, False]):
                if self.arrived():
                    self.say('rig', 'took the door the player took: %s %s' % (landmark_name(door), door['formId']))
                    return
                self.say('rig', 'the door the player was at, %s %s, led elsewhere' % (landmark_name(door), door['formId']))
        you_at = self.you.p.position()
        for landmark in landmarks_near(self.you, you_at, place(self.you)):
            offset = [you_at[i] - landmark['position'][i] for i in range(3)]
            if not self.trip('MoveTo', '0x14', [{'form': landmark['formId']}, offset[0] + BESIDE, offset[1], offset[2] + 20.0, False]):
                continue
            if self.arrived():
                self.say('rig', 'moved to the player by %s %s' % (landmark_name(landmark), landmark['formId']))
                return
        self.say('rig', 'cannot follow: no landmark near the player that its game knows; trying again in 20 s')
        time.sleep(20)

    def trip(self, function, form, args):
        """A Papyrus call that may take the rig's player elsewhere; False when its game refused it.
        A loading screen holds DevBench's answer, so a timeout says nothing: arrived() tells whether the trip happened."""
        try:
            self.rig.papyrus('ObjectReference', function, form, args)
        except urllib.error.HTTPError as e:
            return e.code == 504
        except OSError:
            pass
        return True

    def near_player(self):
        """Whether the rig's player is in the player's place and its game draws the player's character within MOVE_FROM."""
        view = self.rig.view()
        copy = player_copy(view, self.name)
        return place(self.rig) == place(self.you) and bool(copy) and math.dist(copy['pos'], view['at']) < MOVE_FROM

    def arrived(self, seconds=120):
        """Waits out the rig's trip: whether it ended near the player.
        Once no loading screen is up, the player's character has a few seconds to appear; then the trip went somewhere else, or nowhere."""
        start = quiet_since = time.time()
        while time.time() - start < seconds:
            time.sleep(2)
            try:
                loading = 'Loading Menu' in self.rig.p.tool('menu', {'action': 'list'}).get('openMenus', [])
                near = not loading and self.near_player()
            except Exception:
                # A game inside a load answers nothing.
                loading, near = True, False
            if near:
                self.settle()
                return True
            if loading:
                quiet_since = time.time()
            elif time.time() - quiet_since > ARRIVAL_GRACE:
                return False
        return False

    def settle(self):
        """After a trip the room may face elsewhere: the head goes straight, and the room's heading is read again."""
        time.sleep(2)
        self.rig.body.yaw = self.rig.body.hand_yaw = 0.0
        time.sleep(1.2)
        self.rig.room = self.rig.p.heading()


def make_scanner(bugs, you, rig, out, say, shots):
    """two-games-bugs.py's scanner, its findings printed here too."""

    class Scanner(bugs.Scanner):
        """two-games-bugs.py's scanner, writing through the feed."""

        def write(self, text):
            """Shows a finding in the feed and keeps it in findings.txt."""
            say('sync', text)
            with self.lock, open(self.path, 'a', encoding='utf-8') as f:
                f.write('%s %s\n' % (time.strftime('%H:%M:%S'), text))

    scanner = Scanner(you, rig, os.path.join(out, 'findings.txt'), shots)
    scanner.period = SCAN_PERIOD
    return scanner


def prepare_rig(rig, mortal, say):
    """The rig's player stands still with its head up, makes no sound, and cannot die unless mortal."""
    rig.start_body()
    if not mortal and 'ON' not in rig.p.console_answer('tgm').upper():
        rig.p.console_answer('tgm')
    muted = False
    try:
        rig.papyrus('SoundCategory', 'Mute', MASTER_SOUND)
        muted = True
    except Exception as e:
        say('rig', "COULD NOT MUTE the rig's game (%s): its sound plays in the player's headset too" % e)
    say('rig', 'ready: %s, %s' % ('muted' if muted else 'NOT muted', 'cannot die' if not mortal else 'can die'))


def picture(game, name, out, where=None):
    """A picture of what the game shows, or of a place from a free camera; its file, or None."""
    try:
        target = os.path.join(out, name + '.png')
        return game.p.shot_of(name, where, target) if where else game.p.shot(name, target)
    except Exception:
        return None


def drop_old_pictures(out):
    """Keeps only the newest PICTURES_KEPT minute pictures."""
    for old in sorted(glob.glob(os.path.join(out, 'minute-*.png')))[:-PICTURES_KEPT]:
        os.remove(old)


def near(view, reach=3000):
    """The NPCs of a view within reach of its player, short."""
    at = view['at'] or (0, 0, 0)
    return [{'form': a['form'], 'name': a['name'], 'alive': a['alive'], 'pos': [round(v) for v in a['pos']]} for a in view['actors'] if math.dist(a['pos'], at) < reach]


def mark(you, rig, out, say):
    """The player's journal opened: both games' NPCs near them and a picture of the rig's view, for what they will tell."""
    stamp = time.strftime('%H%M%S')
    mine, theirs = you.view(), rig.view()
    shot = picture(rig, 'mark-' + stamp, out)
    with open(os.path.join(out, 'marks.txt'), 'a', encoding='utf-8') as f:
        f.write(json.dumps({'time': time.strftime('%H:%M:%S'), 'you': {'at': mine['at'], 'npcs': near(mine)}, 'rig': {'at': theirs['at'], 'npcs': near(theirs)}, 'picture': shot}) + '\n')
    say('mark', "the player marked a moment: %d NPCs near them in their game, %d in the rig's; picture %s" % (len(near(mine)), len(near(theirs)), shot))


def status(you, follower, say):
    """The minute's line: where the player is, what the rig does and how far away it is, and the free memory."""
    memory = psutil.virtual_memory().available / 2 ** 30
    try:
        at = you.p.position()
        where = '%s %s at (%.0f, %.0f, %.0f)' % (*place(you), *at)
    except Exception:
        where = 'not answering'
    say('status', "player: %s; rig: %s, %s units away; free memory %.1f GB%s" % (
        where, follower.doing, '?' if follower.gap is None else '%.0f' % follower.gap, memory, '  LOW: the games may stall' if memory < LOW_MEMORY_GB else ''))


def run_state():
    """headless.ps1's state of this run: the profile, and the two games' processes."""
    try:
        with open(STATE_FILE, encoding='utf-8-sig', errors='replace') as f:
            state = json.load(f)
    except (OSError, ValueError):
        state = {}
    if not state.get('withPlayer') or not state.get('rigPid'):
        raise SystemExit('No run with a player is up: start one with headless.ps1 up -WithPlayer.')
    return state



def main():
    """Follows and watches until a game has gone or Ctrl+C."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--mortal', action='store_true', help="the rig's player can be hurt and go down")
    args = parser.parse_args()

    state = run_state()
    root = os.path.dirname(os.path.dirname(state['profileDir']))
    logs = os.path.join(client_dir(root), 'logs')
    play.FUS_ROOTS.insert(0, root)
    bugs = load_two_games_bugs(logs)
    out = os.path.join(ROOT, 'build', 'play-together', time.strftime('%Y%m%d-%H%M%S'))
    os.makedirs(out, exist_ok=True)
    say = Say(os.path.join(out, 'feed.txt'))

    you, rig = bugs.Game('you', 8921, 1), bugs.Game('rig', 8922, 2)
    if not you.p.alive() or not rig.p.alive():
        raise SystemExit("A game does not answer: the player's on 8921 %s, the rig's on 8922 %s." % (bool(you.p.alive()), bool(rig.p.alive())))
    name = you.view()['name']
    say('start', "following %s in %s; results in %s" % (name, os.path.basename(state['profileDir']), out))
    prepare_rig(rig, args.mortal, say)

    feed = Feed([('you', Tail(you.log_path), CLIENT_EVENTS), ('rig', Tail(rig.log_path), CLIENT_EVENTS), ('server', Tail(SERVER_LOG), SERVER_EVENTS)], say)
    shots = []
    scanner = make_scanner(bugs, you, rig, out, say, shots)
    follower = Follower(you, rig, name, say)
    for thread in (feed, scanner, follower):
        thread.start()

    journal_open = False
    minute = time.time()
    try:
        while psutil.pid_exists(state['playerPid']) and psutil.pid_exists(state['rigPid']):
            time.sleep(1.0)
            try:
                menus = you.p.tool('menu', {'action': 'list'}).get('openMenus', [])
            except Exception:
                menus = []
            if 'Journal Menu' in menus and not journal_open:
                mark(you, rig, out, say)
            journal_open = 'Journal Menu' in menus
            while shots:
                key, where = shots.pop(0)
                picture(rig, 'finding-%s-%s' % (time.strftime('%H%M%S'), re.sub(r'\W+', '_', key)[:40]), out, where)
            if time.time() - minute >= 60:
                minute = time.time()
                status(you, follower, say)
                picture(rig, 'minute-' + time.strftime('%H%M%S'), out)
                drop_old_pictures(out)
        say('end', "the player's game has gone" if not psutil.pid_exists(state['playerPid']) else "THE RIG'S GAME HAS GONE")
    except KeyboardInterrupt:
        say('end', 'stopped')
    finally:
        for thread in (feed, scanner, follower):
            thread.done = True
        rig.body.finish()


if __name__ == '__main__':
    main()
