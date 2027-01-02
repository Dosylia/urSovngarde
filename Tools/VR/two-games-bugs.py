"""Two real clients against what players reported, with a scanner comparing both games all the time.

    powershell -File Tools/VR/headless.ps1 up -AutoConnect -Twin [-ServerAddress <address:port> -ServerPassword <password>]
    python Tools/VR/two-games-bugs.py [--until HH:MM] [test ...]

It brings up the second game if it is not there. It detects only: each test writes what it measured, and the scanner writes what the two games disagree on.
Results: build/desync/two-games-bugs/, with results.json, findings and pictures. Exit code 5 means the first game is gone and the rig has to come up again.
"""
import argparse
import concurrent.futures
import ctypes
import importlib.util
import json
import math
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import play  # noqa: E402
from audit_lines import audit_found, audit_text  # noqa: E402
from pcfolders import client_dir, fus_root  # noqa: E402

ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
OUT = os.path.join(ROOT, 'build', 'desync', 'two-games-bugs')
LOGS = next((p for p in (os.path.join(client_dir(fus_root()), 'logs'), r'C:\Fus\tools\urSovngarde\logs', r'E:\FUS\tools\Skyrim Together VR\logs') if os.path.isdir(p)), None)
ASK_FILE = os.path.join(tempfile.gettempdir(), 'two-games-second')
SESSION_START = 'Skyrim Together client, build'
ANCHOR_LOG = os.path.join(tempfile.gettempdir(), 'two-games-anchor.log')
OLD_ORC, BANDIT_MELEE, BANDIT_TANK, MAGE = '62128', 'F62D7', 'F62D9', '753CB'
# A bandit by the rig's start, alive in both its saves.
MISTWATCH_BANDIT = '0x000C00F8'
# Tolfdir, a reference of the save (not a base to place), who stands in the College when not moved: a game keeps the same actor for him across a reconnect.
TOLFDIR = '0x0001C1A1'
ITEM = '12EB7'
FIREBOLT, SPARKS = '12FD0', '2DD2A'
MISTWATCH, WINDHELM = 'Tamriel 34 -9', 'Tamriel 33 6'
# How long a test waits for both games to answer: two MGO games on 32 GB stalled 90 s on a load into Windhelm.
ANSWER_WAIT = 240
NEAR = 3000
# What a script or a cutscene opens, locks, breaks, moves, shows or hides.
OBJECT_TYPES = {'DOOR': 'door', 'ACTI': 'activator', 'FURN': 'furniture', 'MSTT': 'movable'}
# DevBench answers about 25 Papyrus calls a second, and the tests need most of them.
OBJECT_CALLS_A_ROUND = 12
OBJECT_APART = 50
# The tower wall the dragon breaks at Helgen: open state 0 and destruction stage -1, broken or whole. This piece of it ends 383 units away.
BREAKING_PIECES = {'0x0006CF46': 'Chunk06'}


def load_module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def log(*args):
    line = ' '.join(str(a) for a in args)
    print(time.strftime('%H:%M:%S'), line, flush=True)


class Game:
    def __init__(self, label, port, index):
        self.label, self.index = label, index
        self.p = play.Player(port)
        self.log_path = os.path.join(LOGS, 'tp_client.log' if index == 1 else 'tp_client_instance_%d.log' % index)
        self.body = None
        self.room = 0.0
        self.pid = None
        self.sids = {}
        self.offset = 0
        self.without = set()

    def start_body(self):
        self.body = play.Body(self.p)
        self.body.start()
        time.sleep(1.2)
        self.room = self.p.heading()

    def view(self):
        refs = self.p.actors()
        me = next((r for r in refs if r['formId'] == play.PLAYER_FORM), None)
        out = []
        for r in refs:
            if r['formId'] == play.PLAYER_FORM:
                continue
            a = r.get('actor', {})
            out.append({'form': r['formId'], 'name': r.get('name') or '?', 'pos': r['position'], 'alive': bool(a.get('alive')), 'hp': a.get('health', 0.0), 'has3d': bool(a.get('loaded3D'))})
        return {'at': me['position'] if me else None, 'name': me.get('name') if me else None, 'actors': out}

    def me(self):
        return self.p.tool('inspect', {'kind': 'player'})['actorValues']

    def health(self):
        return self.me()['health']['current']

    def copies(self):
        v = self.view()
        return [a for a in v['actors'] if a['name'] == v['name']]

    def look_at(self, where):
        me = self.p.position()
        self.body.face(self.room, math.degrees(math.atan2(where[0] - me[0], where[1] - me[1])) % 360)

    def aim_at(self, where):
        me = self.p.position()
        self.look_at(where)
        flat = math.hypot(where[0] - me[0], where[1] - me[1])
        self.body.hand_yaw = self.body.yaw + play.SPELL_LEFT
        self.body.pitch = math.atan2((where[2] + 60) - (me[2] + 84), flat) + play.SPELL_UP

    def rest_aim(self):
        self.body.cast = False
        self.body.hand_yaw = self.body.yaw
        self.body.pitch = 0.0

    def papyrus(self, script, function, form=None, args=None):
        """What a Papyrus function answers in this game, on that form or, with none, a global one. Raises when the game refuses the call."""
        body = {'action': 'call', 'script': script, 'function': function}
        if form:
            body['self'] = {'form': form}
        if args:
            body['args'] = args
        return self.p.tool('papyrus', body).get('returned')

    def objects(self, radius, also=()):
        """The placed objects of OBJECT_TYPES within that distance of the player, by form id, and any reference whose form is in also.
        Temporary references have another id in each game, and DynDOLOD's stand for what is far away: both are left out."""
        found = {}
        for ref in self.p.tool('inspect', {'kind': 'refs', 'radius': radius, 'limit': 20000}).get('refs', []):
            base = ref.get('base') or {}
            name = ref.get('editorId') or base.get('editorId') or base.get('name') or '?'
            if ref['formId'].startswith('0xFF') or 'DynDOLOD' in name or base.get('formType') not in OBJECT_TYPES and ref['formId'] not in also:
                continue
            found[ref['formId']] = {'form': ref['formId'], 'kind': OBJECT_TYPES.get(base.get('formType'), str(base.get('formType')).lower()), 'name': name, 'base': base.get('formId'), 'pos': ref['position']}
        return found

    def object_state(self, thing):
        """What this game shows of an object from objects(): hidden, its place, and as far as it has them: open, how far destroyed, locked, and where its moving piece is."""
        form, kind = thing['form'], thing['kind']
        state = {'hidden': self.papyrus('ObjectReference', 'IsDisabled', form), 'pos': thing['pos']}
        if state['hidden'] or kind not in OBJECT_TYPES.values():
            return state
        for what, function, nothing in (('open', 'GetOpenState', 0), ('destroyed', 'GetCurrentDestructionStage', -1)):
            if (what, thing['base']) not in self.without:
                state[what] = self.papyrus('ObjectReference', function, form)
                # The same for every object of this base: not asked again, as each answer costs a frame.
                if state[what] == nothing and self.is_drawn(form):
                    self.without.add((what, thing['base']))
        if kind == 'door':
            state['locked'] = self.papyrus('ObjectReference', 'IsLocked', form)
        piece = BREAKING_PIECES.get(thing['base'])
        if piece:
            state['piece'] = [self.papyrus('NetImmerse', 'GetNodeWorldPosition' + axis, None, [{'form': form}, piece, False]) for axis in 'XYZ']
        return state

    def is_drawn(self, form):
        return self.papyrus('ObjectReference', 'Is3DLoaded', form)

    def set_ai(self, on):
        answer = self.p.console_answer('tcai')
        if ('is On' in answer) != on:
            self.p.console_answer('tcai')

    def tough(self):
        self.p.console('player.setav health 5000')
        self.p.console('player.setav magicka 3000')
        self.p.console('player.restoreav health 100000')
        self.p.console('player.restoreav magicka 100000')

    def normal(self, health=240, magicka=200):
        self.p.console('player.setav health %d' % health)
        self.p.console('player.setav magicka %d' % magicka)
        self.p.console('player.restoreav health 100000')

    def spawn(self, base):
        before = {a['form'] for a in self.view()['actors']}
        self.p.console('player.placeatme %s 1' % base)
        end = time.time() + 6
        while time.time() < end:
            new = {a['form'] for a in self.view()['actors']} - before
            if new:
                return sorted(new)[0]
            time.sleep(0.3)
        return None

    def kill(self, form):
        self.p.tool('papyrus', {'action': 'call', 'script': 'Actor', 'function': 'Kill', 'self': {'form': form}, 'args': [None]})

    def actor(self, form):
        return next((a for a in self.view()['actors'] if a['form'] == form), None)

    def read_log(self):
        """The new part of this game's log since the last call, and the server ids it names. The first time, and when the game started a new file, the whole session."""
        try:
            size = os.path.getsize(self.log_path)
            if size < self.offset or not self.offset:
                text, self.offset = self.session_log(), size
            else:
                with open(self.log_path, 'r', encoding='utf-8', errors='replace') as f:
                    f.seek(self.offset)
                    text = f.read()
                    self.offset = f.tell()
        except OSError:
            return ''
        for m in re.finditer(r'New entity remotely managed, form id: ([0-9A-Fa-f]+), server id: ([0-9A-Fa-f]+)|Entity: local actor ([0-9A-Fa-f]+) has server id ([0-9A-Fa-f]+)', text):
            form, sid = (m.group(1), m.group(2)) if m.group(1) else (m.group(3), m.group(4))
            self.sids[sid.upper()] = '0x' + form.upper().zfill(8)
        for m in re.finditer(r'CharacterSpawnRequest, server id: ([0-9A-Fa-f]+), form id: ([0-9A-Fa-f]+)', text):
            self.sids[m.group(1).upper()] = '0x' + m.group(2).upper().zfill(8)
        return text

    def lines_since(self, offset, pattern):
        with open(self.log_path, 'r', encoding='utf-8', errors='replace') as f:
            f.seek(offset)
            return [line.rstrip() for line in f if re.search(pattern, line)]

    def log_size(self):
        return os.path.getsize(self.log_path)

    def session_log(self):
        """This session's log so far. The game starts a new file at 5 MB, so its beginning may be in an older one."""
        text = ''
        for path in [self.log_path] + ['%s.%d.log' % (self.log_path[:-len('.log')], older) for older in (1, 2, 3)]:
            if os.path.exists(path):
                with open(path, 'r', encoding='utf-8', errors='replace') as f:
                    text = f.read() + text
            start = text.rfind(SESSION_START)
            if start >= 0:
                return text[start:]
        return text

    def build(self):
        """The client build this game runs, from its log."""
        first = self.session_log().split('\n', 1)[0]
        return first[len(SESSION_START):].strip() if first.startswith(SESSION_START) else None

    def connected(self):
        session = self.session_log()
        return session.rfind('Connected: the server accepted') > session.rfind('Disconnected from server')


# GetOpenState: opening counts as open and closing as closed; 0 is an object that does not open.
OPEN_STATES = {1: 'open', 2: 'open', 3: 'closed', 4: 'closed'}


def object_differences(one, two):
    """What the two games show differently of one object, as {what: text}, from each game's Game.object_state."""
    if one['hidden'] != two['hidden']:
        return {'shown': 'hidden in the %s game only' % ('first' if one['hidden'] else 'second')}
    if one['hidden']:
        return {}
    found = {}
    doors = OPEN_STATES.get(one.get('open')), OPEN_STATES.get(two.get('open'))
    if None not in doors and doors[0] != doors[1]:
        found['open'] = '%s in the first game, %s in the second' % doors
    for what in ('destroyed', 'locked'):
        if what in one and what in two and one[what] != two[what]:
            found[what] = '%s: first %s, second %s' % (what, one[what], two[what])
    for what, text in (('pos', 'the object'), ('piece', 'its moving piece')):
        if what in one and what in two and math.dist(one[what], two[what]) > OBJECT_APART:
            found[what] = '%s is %.0f units apart: first %s, second %s' % (text, math.dist(one[what], two[what]), [round(v) for v in one[what]], [round(v) for v in two[what]])
    return found


class Scanner(threading.Thread):
    """Compares both games once a second, by form for placed objects and actors and by server id for the rest, near a player only."""

    def __init__(self, a, b, findings_path, shots):
        super().__init__(daemon=True)
        self.a, self.b = a, b
        self.path = findings_path
        self.shots = shots
        self.paused = False
        self.done = False
        self.open = {}
        self.found = []
        self.test = '-'
        self.lock = threading.Lock()
        self.both = concurrent.futures.ThreadPoolExecutor(2)
        self.switched = frozenset()     # references of other kinds to compare too: those a script can switch on or off
        self.objects = {}
        self.objects_listed = 0.0
        self.objects_to_read = []
        self.failed = {}
        # Seconds between two looks.
        self.period = 1.0

    def note(self, key, holding, need, text, where=None):
        now = time.time()
        if not holding:
            state = self.open.pop(key, None)
            if state and state.get('said'):
                self.write('ended after %.0f s (worst %s): %s' % (now - state['since'], state.get('worst'), key))
            return
        state = self.open.setdefault(key, {'since': now})
        state['worst'] = text
        if not state.get('said') and now - state['since'] >= need:
            state['said'] = True
            self.write('FINDING %s: %s' % (key, text))
            self.found.append({'test': self.test, 'time': time.strftime('%H:%M:%S'), 'key': key, 'text': text})
            if where is not None:
                self.shots.append((key, where))

    def write(self, text):
        log('  [scanner]', self.test, text)
        with self.lock, open(self.path, 'a', encoding='utf-8') as f:
            f.write('%s %s %s\n' % (time.strftime('%H:%M:%S'), self.test, text))

    def key_of(self, game, form):
        """The same name for this actor in both games: its form when placed, its server id when temporary."""
        if not form.startswith('0xFF'):
            return form
        return next(('sid' + sid for sid, f in game.sids.items() if f == form), None)

    def scan(self):
        for g in (self.a, self.b):
            g.read_log()
        va, vb = self.a.view(), self.b.view()
        if not va['at'] or not vb['at']:
            return
        for me, other, label in ((va, vb, self.a.label), (vb, va, self.b.label)):
            drawn = [c for c in me['actors'] if c['name'] == me['name'] and c['has3d']]
            self.note('player-drawn-twice-in-%s' % label, len(drawn) > 1, 2, '%s draws the other player %d times: %s' % (label, len(drawn), [c['form'] for c in drawn]), drawn[0]['pos'] if drawn else None)
        keyed_a = {self.key_of(self.a, x['form']): x for x in va['actors'] if x['name'] != va['name']}
        keyed_b = {self.key_of(self.b, x['form']): x for x in vb['actors'] if x['name'] != vb['name']}
        for key in set(keyed_a) & set(keyed_b):
            if key is None:
                continue
            x, y = keyed_a[key], keyed_b[key]
            near = min(math.dist(x['pos'], va['at']), math.dist(y['pos'], vb['at'])) < NEAR
            name = '%s %s' % (x['name'], key)
            self.note('life %s' % name, near and x['alive'] != y['alive'], 5, 'dead in one game, alive in the other: first %s, second %s, %d units from the nearer player' % (
                'alive' if x['alive'] else 'dead', 'alive' if y['alive'] else 'dead', min(math.dist(x['pos'], va['at']), math.dist(y['pos'], vb['at']))), x['pos'])
            gap = math.dist(x['pos'], y['pos'])
            limit = 150 if not x['alive'] and not y['alive'] else 300
            # One switched off, or not loaded, in a game is not seen there: where it is says nothing.
            self.note('place %s' % name, near and gap > limit and x['has3d'] and y['has3d'], 5, '%.0f units apart: first %s, second %s, %s' % (gap, [round(v) for v in x['pos']], [round(v) for v in y['pos']], 'dead' if not x['alive'] else 'alive'), x['pos'])
        for me, there, label in ((va, vb, self.a.label), (vb, va, self.b.label)):
            bodies = [x for x in me['actors'] if not x['alive'] and x['has3d'] and x['name'] != me['name'] and math.dist(x['pos'], me['at']) < NEAR]
            elsewhere = [y for y in there['actors'] if not y['alive'] and y['has3d']]
            for i, x in enumerate(bodies):
                twins = [y for y in bodies[i + 1:] if y['name'] == x['name'] and math.dist(x['pos'], y['pos']) < 300]
                others = [y for y in elsewhere if y['name'] == x['name'] and math.dist(x['pos'], y['pos']) < 600]
                self.note('more-bodies %s %s %s' % (label, x['name'], x['form']), len(twins) + 1 > len(others) and bool(twins), 5, '%s draws %d bodies of %s within 300 units, the other game %d: %s' % (
                    label, 1 + len(twins), x['name'], len(others), [x['form']] + [y['form'] for y in twins]), x['pos'])
                self.note('below %s %s %s' % (label, x['name'], x['form']), me['at'][2] - x['pos'][2] > 700 and math.dist(x['pos'][:2], me['at'][:2]) < 500, 5, '%s: body of %s %.0f units below the player, right under it' % (label, x['name'], me['at'][2] - x['pos'][2]), x['pos'])

    def in_both(self, read, things=(None, None)):
        """What read(game, thing) answers in the first game and in the second, asked at the same time. A game busy with a scene may not answer at once: it is asked three times."""
        def patiently(game, thing):
            for tries_left in (2, 1, 0):
                try:
                    return read(game, thing)
                except OSError as e:
                    if not tries_left or getattr(e, 'code', 504) != 504:
                        raise
                    time.sleep(2)
        return list(self.both.map(patiently, (self.a, self.b), things))

    def list_objects(self, radius=NEAR):
        """The placed objects within that distance of both players, by form id: what each game's Game.objects says of it."""
        here, there = self.in_both(lambda game, _: game.objects(radius, self.switched))
        return {form: (here[form], there[form]) for form in here.keys() & there.keys()}

    def read_object(self, things):
        """One object of list_objects read in both games: (what they show differently, how many calls each game answered).
        An object not drawn in one of them is no difference there: that game has not loaded it."""
        states = self.in_both(Game.object_state, things)
        found, calls = object_differences(*states), max(len(state) for state in states)
        if found and 'shown' not in found and not all(self.in_both(lambda game, thing: game.is_drawn(thing['form']), things)):
            found = {}
        return found, calls

    def scan_objects(self):
        """Reads a few objects in both games: those that differed last time first, then the next ones in turn."""
        if time.time() - self.objects_listed > 5:
            self.objects = self.list_objects()
            self.objects_listed = time.time()
        suspects = [form for form in (key.split()[-1] for key in self.open if key.startswith('object ')) if form in self.objects]
        self.objects_to_read = [form for form in self.objects_to_read if form in self.objects] or sorted(self.objects)
        calls = 0
        for form in list(dict.fromkeys(suspects + self.objects_to_read)):
            if calls >= OBJECT_CALLS_A_ROUND:
                break
            things = self.objects[form]
            found, answered = self.read_object(things)
            calls += answered
            if form in self.objects_to_read:
                self.objects_to_read.remove(form)
            for what in ('shown', 'open', 'destroyed', 'locked', 'pos', 'piece'):
                self.note('object %s %s' % (what, form), what in found, 5, '%s %s: %s' % (things[0]['kind'], things[0]['name'], found.get(what)), things[0]['pos'])

    def compare_objects(self, radius=NEAR, settle=5):
        """Every object near both players, read in both games now; what still differs settle seconds later is returned, one entry per difference, and how many were compared."""
        everything = self.list_objects(radius)
        def differing(forms, listed):
            return {form: found for form in forms for found, _ in [self.read_object(listed[form])] if found}
        first = differing(everything, everything)
        if not first:
            return [], len(everything)
        time.sleep(settle)
        again = self.list_objects(radius)
        still = differing([form for form in first if form in again], again)
        return [{'form': form, 'kind': again[form][0]['kind'], 'name': again[form][0]['name'], 'what': what, 'text': text, 'pos': again[form][0]['pos']}
                for form, found in still.items() for what, text in found.items() if what in first[form]], len(everything)

    def run(self):
        while not self.done:
            if not self.paused:
                for look in (self.scan, self.scan_objects):
                    try:
                        look()
                    except Exception as e:
                        # A game inside a load answers nothing: looked at again a second later.
                        self.failed[look.__name__] = '%s: %s' % (type(e).__name__, e)
            time.sleep(self.period)


class Run:
    def __init__(self, a, b, scanner):
        self.a, self.b, self.scanner = a, b, scanner
        self.results = []
        self.shots_taken = 0

    def picture(self, game, name, where=None):
        if self.shots_taken >= 200:
            return None
        self.shots_taken += 1
        path = os.path.join(OUT, '%s-%s-%s.png' % (time.strftime('%H%M%S'), name, game.label))
        try:
            return game.p.shot_of(name, where, path) if where is not None else game.p.shot(name, path)
        except Exception as e:
            log('  no picture', name, type(e).__name__)
            return None

    def picture_of_finding(self, key, where):
        """That place in both games, with the scanner still meanwhile: the paths of the pictures that were taken."""
        self.scanner.paused = True
        safe = re.sub(r'[^A-Za-z0-9]+', '-', key)[:50]
        taken = [self.picture(game, 'finding-' + safe, where) for game in (self.a, self.b)]
        self.scanner.paused = False
        return [path for path in taken if path]

    def wait_for_load(self, limit=120):
        """Waits until neither game shows a loading screen any more; a game inside a load may not answer at all."""
        end = time.time() + limit
        time.sleep(4)
        while time.time() < end:
            try:
                if all('Loading Menu' not in g.p.tool('menu', {'action': 'list'}).get('openMenus', []) for g in (self.a, self.b)):
                    break
            except OSError:
                pass
            time.sleep(2)
        time.sleep(8)

    def both_at(self, travel=None, gap=300):
        """Both games at one place, the second player a little to the side, each player facing the other."""
        if travel:
            for g in (self.a, self.b):
                g.p.console('cow ' + travel)
            self.wait_for_load()
        at = self.a.p.position()
        self.b.p.console('player.setpos x %.0f' % (at[0] + gap))
        self.b.p.console('player.setpos y %.0f' % at[1])
        self.b.p.console('player.setpos z %.0f' % (at[2] + 30))
        time.sleep(4)
        self.a.look_at(self.b.p.position())
        self.b.look_at(self.a.p.position())
        time.sleep(1)


def walk_to(game, where, reach=120, seconds=20):
    end = time.time() + seconds
    while time.time() < end:
        me = game.p.position()
        if math.dist(me[:2], where[:2]) <= reach:
            return True
        game.look_at(where)
        time.sleep(0.4)
        game.p.hold_key('w', 700)
        time.sleep(0.8)
    return False


def measured_setup(g, health=2000, magicka=3000):
    """No regeneration, so that what a spell takes stays visible in the numbers."""
    g.p.console('player.setav healrate 0')
    g.p.console('player.setav magickarate 0')
    g.p.console('player.setav combathealthregenmult 0')
    g.p.console('player.setav health %d' % health)
    g.p.console('player.setav magicka %d' % magicka)
    g.p.console('player.restoreav health 100000')
    g.p.console('player.restoreav magicka 100000')


def measured_end(g):
    g.p.console('player.setav healrate 0.7')
    g.p.console('player.setav magickarate 3')
    g.p.console('player.setav combathealthregenmult 0.7')


def hand_cast(caster, where, seconds, pulses=None):
    """Casts with the hands at a place: held for a concentration spell, in pulses for one that charges and is released."""
    caster.aim_at(where)
    time.sleep(0.8)
    if pulses:
        for _ in range(pulses):
            caster.body.cast = True
            time.sleep(1.2)
            caster.body.cast = False
            time.sleep(0.8)
    else:
        caster.body.cast = True
        time.sleep(seconds)
    caster.rest_aim()
    time.sleep(1.5)


def t_spells(r, n):
    """7:57 the spells do no damage. Sparks held and Firebolt charged, from the hands and fired by the game, on the other player and on NPCs of either game, with regeneration off."""
    for g in (r.a, r.b):
        g.set_ai(False)
        measured_setup(g)
    r.both_at(gap=230)
    for caster, target in ((r.a, r.b), (r.b, r.a)):
        copy = next((c for c in caster.copies() if c['has3d']), None)
        if not copy:
            n.append('%s has no copy of the other player' % caster.label)
            continue
        for spell, label, seconds, pulses in ((SPARKS, 'Sparks held 6 s', 6, None), (FIREBOLT, 'Firebolt charged 3 times', 0, 3)):
            caster.p.console('player.equipspell %s left' % spell)
            caster.p.console('player.equipspell %s right' % spell)
            time.sleep(1)
            offset, target_log = caster.log_size(), target.log_size()
            before, magicka = target.health(), caster.me()['magicka']['current']
            hand_cast(caster, copy['pos'], seconds, pulses)
            if pulses is None:
                r.picture(target, 'spell-pvp-target-view', None)
            n.append('%s on the other player, %s from the hands, %.0f units: %.0f magicka; target health %.1f to %.1f; lines %s' % (
                caster.label, label, math.dist(caster.p.position(), copy['pos']), magicka - caster.me()['magicka']['current'], before, target.health(),
                [x[-115:] for x in target.lines_since(target_log, 'PvP:')[-2:]]))
            before = target.health()
            for _ in range(3):
                caster.p.tool('papyrus', {'action': 'call', 'script': 'Spell', 'function': 'Cast', 'self': {'form': '0x' + spell}, 'args': [{'form': '0x14'}, {'form': copy['form']}]})
                time.sleep(1)
            time.sleep(2)
            n.append('    the same fired 3 times by the game: target health %.1f to %.1f' % (before, target.health()))
    for owner, other in ((r.a, r.b), (r.b, r.a)):
        for spell, label, seconds, pulses in ((SPARKS, 'Sparks held 6 s', 6, None), (FIREBOLT, 'Firebolt charged 3 times', 0, 3)):
            form = owner.spawn(BANDIT_TANK)
            if not form:
                n.append('%s could not place an NPC' % owner.label)
                continue
            time.sleep(4)
            owner.read_log()
            other.read_log()
            sid = next((s for s, f in owner.sids.items() if f == form), None)
            there = other.sids.get(sid) if sid else None
            at = owner.actor(form)['pos']
            # The NPC stands where the test can reach it from both players.
            mid = [(a + b) / 2 for a, b in zip(owner.p.position(), other.p.position())]
            owner.p.tool('papyrus', {'action': 'call', 'script': 'ObjectReference', 'function': 'SetPosition', 'self': {'form': form}, 'args': [mid[0], mid[1], at[2]]})
            time.sleep(2)
            for caster, fid in ((owner, form), (other, there)):
                npc = caster.actor(fid) if fid else None
                now = owner.actor(form)
                if not npc or not now or not now['alive']:
                    n.append('%s has no living NPC to cast at (%s)' % (caster.label, sid))
                    continue
                caster.p.console('player.equipspell %s left' % spell)
                caster.p.console('player.equipspell %s right' % spell)
                time.sleep(1)
                start, magicka = now['hp'], caster.me()['magicka']['current']
                hand_cast(caster, npc['pos'], seconds, pulses)
                after = owner.actor(form)
                seen = other.actor(there) if there else None
                n.append('%s on the NPC of %s, %s from the hands, %.0f units: %.0f magicka; health at the owner %.1f to %s, on the other side %s' % (
                    caster.label, owner.label, label, math.dist(caster.p.position(), npc['pos']), magicka - caster.me()['magicka']['current'], start, after and round(after['hp'], 1), seen and round(seen['hp'], 1)))
                if after and after['alive']:
                    before = after['hp']
                    for _ in range(3):
                        caster.p.tool('papyrus', {'action': 'call', 'script': 'Spell', 'function': 'Cast', 'self': {'form': '0x' + spell}, 'args': [{'form': '0x14'}, {'form': fid}]})
                        time.sleep(1)
                    time.sleep(2)
                    after = owner.actor(form)
                    n.append('    the same fired 3 times by the game: at the owner %.1f to %s' % (before, after and round(after['hp'], 1)))
            owner.kill(form)
            time.sleep(1)
    for g in (r.a, r.b):
        g.p.console('player.equipspell %s left' % SPARKS)
        g.p.console('player.equipspell %s right' % SPARKS)
        measured_end(g)
        g.set_ai(True)


def spell_on_own_npc(caster, label, n, r):
    """A new NPC of this game in front of the player, at a reach Sparks has; Sparks and Firebolt swept across it from the hands, then fired by the game."""
    for spell, name in ((SPARKS, 'Sparks'), (FIREBOLT, 'Firebolt')):
        form = caster.spawn(BANDIT_TANK)
        if not form:
            n.append('%s %s: no NPC' % (label, name))
            continue
        time.sleep(2)
        me, npc = caster.p.position(), caster.actor(form)
        heading = math.radians(caster.room)
        at = (me[0] + 200 * math.sin(heading), me[1] + 200 * math.cos(heading), npc['pos'][2])
        caster.p.tool('papyrus', {'action': 'call', 'script': 'ObjectReference', 'function': 'SetPosition', 'self': {'form': form}, 'args': list(at)})
        time.sleep(2)
        caster.p.console('player.equipspell %s left' % spell)
        caster.p.console('player.equipspell %s right' % spell)
        time.sleep(1)
        npc = caster.actor(form)
        start, magicka = npc['hp'], caster.me()['magicka']['current']
        caster.aim_at(npc['pos'])
        time.sleep(0.8)
        base_yaw, base_pitch = caster.body.hand_yaw, caster.body.pitch
        shot = False
        for offset in (-30, -20, -10, 0, 10, 20, 30, 20, 10, 0, -10, -20, -30):
            caster.body.hand_yaw = base_yaw + math.radians(offset)
            for tilt in (-10, 0, 10):
                caster.body.pitch = base_pitch + math.radians(tilt)
                caster.body.cast = True
                time.sleep(0.7 if spell == SPARKS else 1.2)
                if spell != SPARKS:
                    caster.body.cast = False
                    time.sleep(0.3)
                if not shot and offset == 0:
                    shot = True
                    r.picture(caster, 'baseline-%s-%s' % (label.replace(' ', '-'), name), None)
        caster.rest_aim()
        time.sleep(1.5)
        after = caster.actor(form)
        hands = after['hp'] if after else None
        n.append('%s, %s swept from the hands, %.0f units: %.0f magicka; NPC health %.1f to %s' % (label, name, math.dist(caster.p.position(), npc['pos']), magicka - caster.me()['magicka']['current'], start, hands))
        if after and after['alive']:
            before = after['hp']
            for _ in range(3):
                caster.p.tool('papyrus', {'action': 'call', 'script': 'Spell', 'function': 'Cast', 'self': {'form': '0x' + spell}, 'args': [{'form': '0x14'}, {'form': form}]})
                time.sleep(1)
            time.sleep(2)
            after = caster.actor(form)
            n.append('    the same fired 3 times by the game: %.1f to %s' % (before, after and round(after['hp'], 1)))
        caster.kill(form)
        time.sleep(1)


def t_spells_baseline(r, n):
    """Do spells from the hands hurt at all on this rig? The same cast online and with the game off the server: damage only offline is the reported bug, none in both is the rig's aim."""
    for caster, other in ((r.a, r.b),):
        caster.set_ai(False)
        measured_setup(caster)
        spell_on_own_npc(caster, caster.label + ' online', n, r)
        toggle_connection(caster, other)
        time.sleep(6)
        n.append('%s connected: %s (should be False), %s connected: %s' % (caster.label, caster.connected(), other.label, other.connected()))
        if not caster.connected():
            measured_setup(caster)
            spell_on_own_npc(caster, caster.label + ' offline', n, r)
        toggle_connection(caster, other)
        end = time.time() + 40
        while time.time() < end and not caster.connected():
            time.sleep(1)
        n.append('%s back on the server: %s' % (caster.label, caster.connected()))
        time.sleep(5)
        caster.p.console('player.equipspell %s left' % SPARKS)
        caster.p.console('player.equipspell %s right' % SPARKS)
        measured_end(caster)
        caster.set_ai(True)


def t_respawn(r, n):
    """8:00 on a respawn the body flickers and the head is gone for a few seconds. One player goes down and respawns; the other watches its copy closely."""
    r.both_at(gap=250)
    for dying, watcher in ((r.b, r.a),):
        dying.normal()
        watcher.tough()
        time.sleep(2)
        copy = next((c for c in watcher.copies() if c['has3d']), None)
        if not copy:
            n.append('%s has no copy of the other player' % watcher.label)
            continue
        where = copy['pos']
        watcher.look_at(where)
        offset = dying.log_size()
        dying.kill('0x00000014')
        started = time.time()
        history, ups = [], False
        last = None
        pictures = 0
        while time.time() - started < 100:
            drawn = [(c['form'], c['has3d'], c['alive']) for c in watcher.copies()]
            if drawn != last:
                history.append((round(time.time() - started, 1), drawn))
                last = drawn
            lines = dying.lines_since(offset, 'PlayerService: respawning player|PlayerService: .*up again')
            if lines and not ups:
                ups = time.time()
                history.append((round(ups - started, 1), 'log: ' + lines[-1][-90:]))
            if ups and pictures < 8 and time.time() - ups > pictures * 0.5:
                drawn_now = [c for c in watcher.copies() if c['has3d']] or watcher.copies()
                if drawn_now:
                    r.picture(watcher, 'respawn-copy-%d' % pictures, drawn_now[-1]['pos'])
                pictures += 1
            if ups and time.time() - ups > 15:
                break
            time.sleep(0.15)
        n.append('%s went down; what %s drew of it (seconds, [form, 3D, alive]): %s' % (dying.label, watcher.label, history[:24]))
        n.append('  changes: %d; log: %s' % (len(history), [x[-100:] for x in dying.lines_since(offset, 'PlayerService:')[-5:]]))
        dying.normal()
        time.sleep(5)
    r.a.tough()
    r.b.tough()


def t_corpse(r, n):
    """8:02 a body: the first death location differs, and when the other player comes close it disappears. Dragging itself needs hands, so this kills and walks up."""
    for g in (r.a, r.b):
        g.tough()
        g.set_ai(False)
    r.both_at(gap=500)
    for owner, other in ((r.a, r.b), (r.b, r.a)):
        form = owner.spawn(MAGE)
        if not form:
            n.append('%s could not place an NPC' % owner.label)
            continue
        time.sleep(4)
        owner.read_log()
        other.read_log()
        sid = next((s for s, f in owner.sids.items() if f == form), None)
        there = other.sids.get(sid) if sid else None
        owner.kill(form)
        time.sleep(6)
        body = owner.actor(form)
        copy = other.actor(there) if there else None
        if not body:
            n.append('%s: its own body is gone' % owner.label)
            continue
        n.append('%s killed its NPC %s: copy in %s %s; apart at first: %s' % (owner.label, sid, other.label, there, round(math.dist(body['pos'], copy['pos'])) if copy else 'no copy'))
        if not there:
            continue
        lost = {owner.label: 0, other.label: 0}
        closest = 99999
        walker = threading.Thread(target=walk_to, args=(other, body['pos'], 60, 15), daemon=True)
        walker.start()
        for _ in range(45):
            x, y = owner.actor(form), other.actor(there)
            lost[owner.label] += 0 if x and x['has3d'] else 1
            lost[other.label] += 0 if y and y['has3d'] else 1
            if y:
                closest = min(closest, math.dist(other.p.position(), y['pos']))
            time.sleep(0.4)
        walker.join(1)
        x, y = owner.actor(form), other.actor(there)
        n.append('%s walks up to that body, down to %.0f units: looks with no body: %s; apart now %s' % (other.label, closest, lost, round(math.dist(x['pos'], y['pos'])) if x and y else 'gone'))
        if x:
            r.picture(other, 'corpse-near', x['pos'])
    for g in (r.a, r.b):
        g.set_ai(True)


def t_drops(r, n):
    """8:06 dropped items were not visible for the other player, maybe because it was in a paused menu."""
    for g in (r.a, r.b):
        g.tough()
        g.set_ai(False)
    r.both_at(gap=300)
    for dropper, seer in ((r.a, r.b), (r.b, r.a)):
        dropper.p.console('player.additem %s 12' % ITEM)
        time.sleep(1)
        placed = lambda start: len(seer.lines_since(start, 'DroppedItem: placed'))
        for i in range(3):
            start = seer.log_size()
            dropper.p.console('player.drop %s 1' % ITEM)
            time.sleep(4)
            n.append('%s drops an item (%d): %d placed in %s; %s' % (dropper.label, i + 1, placed(start), seer.label, [x[-110:] for x in seer.lines_since(start, 'DroppedItem:')[-2:]]))
            dropper.p.console('player.setpos x %.0f' % (dropper.p.position()[0] + 400 * (1 if i % 2 else -1)))
            time.sleep(1.5)
        start = seer.log_size()
        seer.p.tool('menu', {'action': 'open', 'name': 'Journal Menu'})
        time.sleep(1.5)
        dropper.p.console('player.drop %s 1' % ITEM)
        time.sleep(5)
        during = placed(start)
        seer.p.tool('menu', {'action': 'close', 'name': 'Journal Menu'})
        time.sleep(6)
        n.append('dropped while %s is in a paused menu: %d placed during, %d after it closed; %s' % (seer.label, during, placed(start), [x[-110:] for x in seer.lines_since(start, 'DroppedItem:')[-2:]]))
        r.picture(seer, 'drop-seen', dropper.p.position())
    for g in (r.a, r.b):
        g.set_ai(True)


def anim_of(game, form):
    return {'sneak': game.papyrus('Actor', 'IsSneaking', form), 'swim': game.papyrus('Actor', 'IsSwimming', form), 'run': game.papyrus('Actor', 'IsRunning', form),
            'drawn': game.papyrus('Actor', 'IsWeaponDrawn', form), 'speed': game.papyrus('ObjectReference', 'GetAnimationVariableFloat', form, ['Speed'])}


def t_npc_animation(r, n):
    """8:09 to 8:14: at Windhelm an NPC moves as if frozen on one side, a guard slides or crouches, Durak swims on snow. Every living NPC near both players, compared for minutes."""
    for g in (r.a, r.b):
        g.tough()
        g.set_ai(True)
    r.both_at(WINDHELM, gap=200)
    table = {}
    samples = {}
    end = time.time() + 300
    round_no = 0
    left = None
    began = time.time()
    while time.time() < end:
        round_no += 1
        if left is None and time.time() - began > 90:
            left = r.b.p.position()
            n.append('%s the second player leaves, so the first owns what is here' % time.strftime('%H:%M:%S'))
            r.b.p.console('cow ' + MISTWATCH)
            time.sleep(20)
            r.b.p.console('cow ' + WINDHELM)
            time.sleep(20)
            n.append('%s the second player is back' % time.strftime('%H:%M:%S'))
        if left is not None and left is not False and time.time() - began > 190:
            left = False
            n.append('%s the first player leaves, so the second owns what is here' % time.strftime('%H:%M:%S'))
            r.a.p.console('cow ' + MISTWATCH)
            time.sleep(20)
            r.a.p.console('cow ' + WINDHELM)
            time.sleep(20)
            n.append('%s the first player is back' % time.strftime('%H:%M:%S'))
        for g in (r.a, r.b):
            g.read_log()
        va, vb = r.a.view(), r.b.view()
        placed = {x['form']: x for x in va['actors'] if x['alive'] and x['has3d'] and not x['form'].startswith('0xFF') and x['name'] != va['name'] and math.dist(x['pos'], va['at']) < 2500}
        other = {x['form']: x for x in vb['actors'] if x['has3d']}
        common = sorted((f for f in placed if f in other), key=lambda f: math.dist(placed[f]['pos'], va['at']))[:6]
        states = {}

        def sample(game, into):
            for f in common:
                try:
                    into[f] = (anim_of(game, f), time.time())
                except Exception:
                    pass
        from_a, from_b = {}, {}
        threads = [threading.Thread(target=sample, args=(r.a, from_a)), threading.Thread(target=sample, args=(r.b, from_b))]
        for t in threads:
            t.start()
        for t in threads:
            t.join(30)
        va2, vb2 = r.a.view(), r.b.view()
        after_a = {x['form']: x for x in va2['actors']}
        after_b = {x['form']: x for x in vb2['actors']}
        for f in common:
            if f not in from_a or f not in from_b or f not in after_a or f not in after_b:
                continue
            x, y = from_a[f][0], from_b[f][0]
            name = placed[f]['name']
            entry = table.setdefault(f, {'name': name, 'samples': 0, 'sneak': 0, 'swim': 0, 'run': 0, 'drawn': 0, 'speed': 0, 'slide_first': 0, 'slide_second': 0})
            entry['samples'] += 1
            for key in ('sneak', 'swim', 'run', 'drawn'):
                if x[key] != y[key]:
                    entry[key] += 1
            speed_x, speed_y = x['speed'] or 0.0, y['speed'] or 0.0
            if abs(speed_x - speed_y) > 60:
                entry['speed'] += 1
            moved_a = math.dist(after_a[f]['pos'], placed[f]['pos'])
            moved_b = math.dist(after_b[f]['pos'], other[f]['pos'])
            if moved_a > 80 and speed_x < 5:
                entry['slide_first'] += 1
            if moved_b > 80 and speed_y < 5:
                entry['slide_second'] += 1
            odd = x['sneak'] != y['sneak'] or x['swim'] != y['swim'] or abs(speed_x - speed_y) > 120
            if odd and samples.get(f, 0) < 2:
                samples[f] = samples.get(f, 0) + 1
                n.append('%s %s (%s): first %s, second %s' % (time.strftime('%H:%M:%S'), name, f, x, y))
                r.picture(r.a, 'anim-%s-%d' % (f[2:], samples[f]), after_a[f]['pos'])
                r.picture(r.b, 'anim-%s-%d' % (f[2:], samples[f]), after_b[f]['pos'])
        if round_no % 4 == 0:
            walker = r.a if round_no % 8 == 0 else r.b
            walker.body.yaw = walker.body.hand_yaw = (walker.body.yaw + math.pi / 2)
            walker.p.hold_key('w', 3000)
        time.sleep(1)
    for f, e in sorted(table.items(), key=lambda kv: -sum(kv[1][k] for k in ('sneak', 'swim', 'speed', 'slide_first', 'slide_second'))):
        n.append('%s %s: %d samples; differs: sneak %d, swim %d, run %d, drawn %d, speed by over 60: %d; moved with no walk: first %d, second %d' % (
            e['name'], f, e['samples'], e['sneak'], e['swim'], e['run'], e['drawn'], e['speed'], e['slide_first'], e['slide_second']))
    for g in (r.a, r.b):
        lines = g.lines_since(max(0, g.log_size() - 3000000), 'ActionFlood')
        n.append('%s: %d ActionFlood lines in the log tail' % (g.label, len(lines)))


def nearest_door(game):
    refs = game.p.tool('inspect', {'kind': 'refs', 'formType': 'Door', 'radius': 0, 'limit': 200}).get('refs', [])
    me = game.p.position()
    refs = [x for x in refs if x.get('door', {}).get('teleport', True)]
    return sorted(refs, key=lambda x: math.dist(x['position'], me))


def t_door(r, n):
    """8:11 the other player goes inside: its copy stays until its load ended, and later a copy of its follower appears stuck in the door."""
    for g in (r.a, r.b):
        g.tough()
    r.both_at(WINDHELM, gap=200)
    for goer, watcher in ((r.b, r.a), (r.a, r.b)):
        doors = nearest_door(goer)
        n.append('%s: %d doors, nearest %s' % (goer.label, len(doors), [(d.get('formId'), d.get('name'), round(math.dist(d['position'], goer.p.position()))) for d in doors[:3]]))
        goer.p.console('prid A2C94')
        goer.p.console('moveto player')
        goer.p.console('setplayerteammate 1')
        try:
            answer = goer.p.tool('papyrus', {'action': 'call', 'script': 'DialogueFollowerScript', 'function': 'SetFollower', 'self': {'form': '0x000750BA'}, 'args': [{'form': '0x000A2C94'}]})
            n.append('follower set: %s' % str(answer)[:90])
        except Exception as e:
            n.append('follower not set: %s' % type(e).__name__)
        time.sleep(6)
        if doors:
            d = doors[0]['position']
            for axis, value in zip('xyz', (d[0], d[1] - 90, d[2] + 10)):
                goer.p.console('player.setpos %s %.0f' % (axis, value))
            time.sleep(6)
            watcher.look_at(goer.p.position())
        offset = watcher.log_size()
        if doors:
            goer.p.tool('papyrus', {'action': 'call', 'script': 'ObjectReference', 'function': 'Activate', 'self': {'form': doors[0]['formId']}, 'args': [{'form': '0x14'}, False]})
        started = time.time()
        time.sleep(2.5)
        if not doors or 'Loading Menu' not in goer.p.tool('menu', {'action': 'list'}, 3).get('openMenus', []):
            n.append('the door did not load; console travel instead')
            goer.p.console('coc CandlehearthHall')
        load_seen, copy_gone, follower_seen = None, None, []
        while time.time() - started < 45:
            try:
                loading = 'Loading Menu' in goer.p.tool('menu', {'action': 'list'}, 3).get('openMenus', [])
            except Exception:
                loading = True
            if loading and load_seen is None:
                load_seen = time.time() - started
            drawn = [c for c in watcher.copies() if c['has3d']]
            if not drawn and copy_gone is None:
                copy_gone = time.time() - started
            lydia = [(x['form'], [round(v) for v in x['pos']]) for x in watcher.view()['actors'] if x['name'] == 'Lydia' and x['has3d']]
            if lydia and (not follower_seen or follower_seen[-1][1] != lydia):
                follower_seen.append((round(time.time() - started, 1), lydia))
            time.sleep(0.3)
        n.append('%s through a door: loading screen after %s s, its copy gone in %s after %s s; Lydia there over 45 s: %s' % (
            goer.label, load_seen and round(load_seen, 1), watcher.label, copy_gone and round(copy_gone, 1), follower_seen[:8]))
        n.append('  %s' % [x[-130:] for x in watcher.lines_since(offset, 'CellRange|Actor removed.*FF|CopyDiag|Lydia')[:6]])
        r.picture(watcher, 'door-after', None)
        goer.p.console('prid A2C94')
        goer.p.console('setplayerteammate 0')
        for g in (goer,):
            g.p.console('cow ' + WINDHELM)
        time.sleep(25)
        r.both_at(None, gap=200)


def wait_answering(games, seconds=None):
    """Waits until every game's DevBench answers with no task queued: a game stalled by a long load or by paging times out every call, and a test started then fails at once.
    Returns the seconds it waited, or None when a game never answered."""
    seconds = seconds or ANSWER_WAIT
    started = time.time()
    while time.time() - started < seconds:
        states = [g.p.alive() for g in games]
        if all(s and s.get('ok') and not s.get('pendingTasks') for s in states):
            return round(time.time() - started)
        time.sleep(2)
    return None


def suspended(pid, seconds, during):
    """Stops a game for a moment, so that a key pressed for the other one does not reach it."""
    handle = ctypes.windll.kernel32.OpenProcess(0x0800, False, pid)
    ctypes.windll.ntdll.NtSuspendProcess(handle)
    try:
        during()
        time.sleep(seconds)
    finally:
        ctypes.windll.ntdll.NtResumeProcess(handle)
        ctypes.windll.kernel32.CloseHandle(handle)


def press_f6():
    ctypes.windll.user32.keybd_event(0x75, 0, 0, 0)
    time.sleep(0.3)
    ctypes.windll.user32.keybd_event(0x75, 0, 2, 0)


def toggle_connection(game, other):
    """F6 reaches both games, so the other one is stopped while it is pressed."""
    suspended(other.pid, 0.6, press_f6)


def t_reconnect_body(r, n):
    """8:16 after a reconnect the dead Old Orc was there twice, and one fell through the floor. An Old Orc killed by one game; first the other player leaves and rejoins, then the owner itself."""
    for g in (r.a, r.b):
        g.tough()
        g.set_ai(False)
    r.both_at(gap=300)
    for owner, leaver in ((r.a, r.b), (r.b, r.a), (r.a, r.a), (r.b, r.b)):
        stayer = r.b if leaver is r.a else r.a
        form = owner.spawn(OLD_ORC)
        if not form:
            n.append('%s could not place an Old Orc' % owner.label)
            continue
        time.sleep(4)
        owner.kill(form)
        time.sleep(7)
        body = owner.actor(form)
        if not body:
            n.append('%s: its Old Orc body is not found' % owner.label)
            continue

        def bodies(game):
            return sorted((round(x['pos'][2] - body['pos'][2]), round(math.dist(x['pos'][:2], body['pos'][:2])), x['form'], x['has3d']) for x in game.view()['actors'] if x['name'] == 'Old Orc' and not x['alive'] and math.dist(x['pos'][:2], body['pos'][:2]) < 150)
        n.append('%s owns the body %s, %s leaves. Before: %s %s; %s %s' % (owner.label, form, leaver.label, stayer.label, bodies(stayer), leaver.label, bodies(leaver)))
        toggle_connection(leaver, stayer)
        time.sleep(7)
        n.append('  after the key: %s connected %s, %s connected %s' % (leaver.label, leaver.connected(), stayer.label, stayer.connected()))
        if not stayer.connected():
            n.append('  the key also reached %s; it is connected again' % stayer.label)
            toggle_connection(stayer, leaver)
            time.sleep(10)
        toggle_connection(leaver, stayer)
        end = time.time() + 40
        while time.time() < end and not leaver.connected():
            time.sleep(1)
        n.append('  %s back: %s' % (leaver.label, leaver.connected()))
        time.sleep(4)
        for wait in (0, 5, 10, 20, 30):
            time.sleep(wait)
            n.append('  rejoin +%d s: %s %s; %s %s' % (wait, stayer.label, bodies(stayer), leaver.label, bodies(leaver)))
            if wait == 5:
                r.picture(leaver, 'rejoin-body', body['pos'])
                r.picture(stayer, 'rejoin-body', body['pos'])
    for g in (r.a, r.b):
        g.set_ai(True)


def t_brawl(r, n):
    """Overall: both players fight NPCs of both games at once, while the scanner compares."""
    for g in (r.a, r.b):
        g.tough()
        g.set_ai(True)
    r.both_at(gap=300)
    made = []
    for g in (r.a, r.b):
        for base in (BANDIT_MELEE, BANDIT_MELEE, MAGE):
            f = g.spawn(base)
            if f:
                made.append((g, f))
    end = time.time() + 120
    while time.time() < end:
        for g in (r.a, r.b):
            v = g.view()
            enemies = sorted((x for x in v['actors'] if x['alive'] and x['has3d'] and x['name'] != v['name']), key=lambda x: math.dist(x['pos'], v['at']))
            if enemies:
                g.aim_at(enemies[0]['pos'])
                g.body.cast = True
        time.sleep(5)
    for g in (r.a, r.b):
        g.rest_aim()
    time.sleep(2)
    for g, f in made:
        x = g.actor(f)
        n.append('%s NPC %s: %s, %s' % (g.label, f, x and x['name'], x and ('alive %.0f' % x['hp'] if x['alive'] else 'dead')))
        if x and x['alive']:
            g.kill(f)
    time.sleep(5)


def t_walk_away(r, n):
    """2026-11-05 bandit camps: the game that runs placed NPCs leaves their range while the other player stays with them; does the staying game keep them and take them over?
    The server's `Presence: removing actor` lines say whether it dropped any the staying game still had loaded."""
    for g in (r.a, r.b):
        g.tough()
        g.set_ai(False)
    r.both_at(WINDHELM, gap=200)
    for leaver, stayer in ((r.a, r.b), (r.b, r.a)):
        time.sleep(10)
        v = stayer.view()
        near = {x['form']: x for x in v['actors'] if x['has3d'] and not x['form'].startswith('0xFF') and x['name'] != v['name'] and math.dist(x['pos'], v['at']) < 3000}
        offset = stayer.log_size()
        n.append('%s %s leaves four cells east; %s stays with %d placed NPCs: %s' % (time.strftime('%H:%M:%S'), leaver.label, stayer.label, len(near), ', '.join(sorted(x['name'] for x in near.values())[:10])))
        leaver.p.console('cow Tamriel 37 6')
        for elapsed in (15, 30, 45):
            time.sleep(15)
            now = {x['form']: x for x in stayer.view()['actors']}
            kept = [f for f in near if f in now and now[f]['has3d']]
            gained = len(stayer.lines_since(offset, 'Gained ownership of actor'))
            n.append('    +%ds: %s still draws %d of %d; it took over %d actors so far' % (elapsed, stayer.label, len(kept), len(near), gained))
        n.append('%s %s comes back' % (time.strftime('%H:%M:%S'), leaver.label))
        r.both_at(WINDHELM, gap=200)
        time.sleep(10)
        va = {x['form']: x for x in r.a.view()['actors']}
        vb = {x['form']: x for x in r.b.view()['actors']}
        apart = [(near[f]['name'], math.dist(va[f]['pos'], vb[f]['pos'])) for f in near if f in va and f in vb and va[f]['has3d'] and vb[f]['has3d']]
        missing = [near[f]['name'] for f in near if not (f in va and va[f]['has3d'] and f in vb and vb[f]['has3d'])]
        n.append('    back: %d of %d in both games, %d of them over 200 units apart (%s); not drawn in one game: %s' % (
            len(apart), len(near), sum(1 for _, d in apart if d > 200), ', '.join('%s %.0f' % x for x in apart if x[1] > 200)[:300], ', '.join(missing)[:300]))


def t_copy_health(r, n):
    """2026-12-20 drift: a copy's health lowered in its own game stayed under its owner's for over a minute, as the owner sends an NPC's health only when its own changes.
    The first game places an NPC; the second takes 30 off its copy; 8 s later the copy must be within 10 of its owner's health again. The note says PASS or FAIL."""
    for g in (r.a, r.b):
        g.tough()
        g.set_ai(False)
    r.both_at(gap=250)
    known = ids_known(r)
    form = r.a.spawn(MAGE)
    time.sleep(8)
    sid, there = copy_in_other(r, form, known) if form else (None, None)
    if not there:
        n.append('NOT RUN: the first game placed %s, and the second has no copy of it' % form)
    else:
        r.b.p.tool('papyrus', {'action': 'call', 'script': 'Actor', 'function': 'DamageActorValue', 'self': {'form': there}, 'args': ['Health', 30.0]})
        lowered = r.b.actor(there)
        time.sleep(8)
        owner, copy = r.a.actor(form), r.b.actor(there)
        if not owner or not copy:
            n.append('NOT RUN: the NPC or its copy is gone (owner %s, copy %s)' % (bool(owner), bool(copy)))
        else:
            gap = abs(owner['hp'] - copy['hp'])
            n.append('%s: 8 s after the copy lost 30 in the second game (it read %.0f then), the owner has %.0f and the copy %.0f' % (
                'PASS' if gap <= 10 else 'FAIL', lowered['hp'] if lowered else -1, owner['hp'], copy['hp']))
    for g in (r.a, r.b):
        g.set_ai(True)


RIG_SERVER_LOG = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'build', 'windows', 'x64', 'release', 'logs', 'STServerOut.log')


RIG_SERVER_INI = os.path.join(os.path.dirname(RIG_SERVER_LOG), '..', 'config', 'STServer.ini')


def server_compares():
    """Whether the rig's server compares the two games (bEnableSyncAudit, set by headless.ps1): when off it logs no difference, and a check that wants none would pass without looking."""
    try:
        with open(RIG_SERVER_INI, encoding='utf-8-sig', errors='replace') as f:
            return bool(re.search(r'(?mi)^bEnableSyncAudit\s*=\s*(true|1)\b', f.read()))
    except OSError:
        return False


def server_log_from(offset):
    """The rig server's log written since a byte offset, and the offset of its end; empty when it cannot be read."""
    try:
        with open(RIG_SERVER_LOG, 'rb') as f:
            f.seek(offset)
            text = f.read().decode('utf-8', 'replace')
        return text, offset + len(text.encode('utf-8'))
    except OSError:
        return '', offset


def wait_for_server(offset, patterns, limit):
    """The rig server's log since a byte offset, as soon as every pattern is in it, and the offset of its end; after the limit, whatever is there."""
    end = time.time() + limit
    while True:
        text, end_offset = server_log_from(offset)
        if all(re.search(p, text) for p in patterns) or time.time() > end:
            return text, end_offset
        time.sleep(1)


def minute_pattern(kind, what='compared'):
    """A server minute line of that kind that counted something."""
    return r'Audit: minute tick=\d+ kind=%s .*\b%s=[1-9]' % (kind, what)


def t_audit(r, n):
    """2026-12-22, the sync audit's first step: a quiet minute of two games must open no difference, and an NPC the second game hides must be named missing there.
    The first game places an NPC; after a quiet minute the server's log must hold no "Audit: differs" line, and its minute lines must show reports compared.
    Then the second game disables its copy; within 15 s the server must open an npc-missing difference for that NPC in the second game.
    The note says PASS or FAIL for each, and lists every difference the quiet minute opened."""
    for g in (r.a, r.b):
        g.tough()
        g.set_ai(False)
    _, before = server_log_from(0)
    r.both_at(gap=250)
    known = ids_known(r)
    form = r.a.spawn(MAGE)
    time.sleep(8)
    sid, there = copy_in_other(r, form, known) if form else (None, None)
    if not there:
        n.append('NOT RUN: the first game placed %s, and the second has no copy of it' % form)
    else:
        _, offset = server_log_from(0)
        time.sleep(70)
        quiet, offset = server_log_from(offset)
        since_start, _ = server_log_from(before)
        # A difference still open in the quiet minute counts, whenever it opened: the minute lines say how many are open.
        opened = [line.split('Audit: ', 1)[1][:220] for line in since_start.splitlines() if 'Audit: differs' in line]
        minutes = [line.split('Audit: ', 1)[1] for line in quiet.splitlines() if 'Audit: minute' in line]
        compared = [line for line in minutes if re.search(r'compared=[1-9]', line)]
        still_open = [line for line in minutes if re.search(r'opennow=[1-9]', line)]
        n.append('%s: the quiet minute had %d kind(s) with differences open, %d opened since the NPC was placed; %d minute line(s) compared something' % (
            'PASS' if not still_open and compared else 'FAIL', len(still_open), len(opened), len(compared)))
        for line in opened:
            n.append('   opened: ' + line)
        for line in minutes:
            n.append('   minute: ' + line)
        r.b.p.tool('papyrus', {'action': 'call', 'script': 'ObjectReference', 'function': 'Disable', 'self': {'form': there}, 'args': [False]})
        time.sleep(15)
        planted, _ = server_log_from(offset)
        missing = [line.split('Audit: ', 1)[1][:220] for line in planted.splitlines() if 'Audit: differs kind=npc-missing' in line and ('actor %s ' % sid) in line]
        n.append('%s: hiding the copy in the second game was named missing there (%d line(s))' % ('PASS' if missing else 'FAIL', len(missing)))
        for line in missing:
            n.append('   after the plant: ' + line)
        r.b.p.tool('papyrus', {'action': 'call', 'script': 'ObjectReference', 'function': 'Enable', 'self': {'form': there}, 'args': [False]})
    for g in (r.a, r.b):
        g.set_ai(True)


NPC_KINDS = ('npc-legs', 'npc-posture', 'npc-mount', 'npc-knock', 'npc-worn', 'npc-held', 'npc-weapon-shown', 'npc-dressed')


def t_audit_npcs(r, n):
    """2026-12-22, the sync audit's second step: what an NPC shows (legs, pelvis, horse, knock, armour, hands), read in each game, compared with its owner's.
    The first game places a bandit; a quiet minute must open no difference of these kinds, and their minute lines must show the bandit compared.
    Then the second game starts its copy's walk animation on the spot, and after that pushes it down: legs and knock must be named there within 15 s each.
    A copy's armour and weapon cannot be planted: the mod puts its gear back and refuses its draw (tried 2026-12-22)."""
    for g in (r.a, r.b):
        g.tough()
        g.set_ai(False)
    _, before = server_log_from(0)
    r.both_at(gap=250)
    known = ids_known(r)
    form = r.a.spawn(BANDIT_MELEE)
    time.sleep(8)
    sid, there = copy_in_other(r, form, known) if form else (None, None)
    if not there:
        n.append('NOT RUN: the first game placed %s, and the second has no copy of it' % form)
    else:
        _, offset = server_log_from(0)
        time.sleep(70)
        quiet, offset = server_log_from(offset)
        since_start, _ = server_log_from(before)
        kinds = '|'.join(NPC_KINDS)
        opened = [line.split('Audit: ', 1)[1][:260] for line in since_start.splitlines() if re.search(r'Audit: differs kind=(%s) ' % kinds, line)]
        minutes = [line.split('Audit: ', 1)[1] for line in quiet.splitlines() if re.search(r'Audit: minute tick=\d+ kind=(%s) ' % kinds, line)]
        compared = sorted({re.search(r'kind=([\w-]+)', line).group(1) for line in minutes if re.search(r'compared=[1-9]', line)})
        n.append('%s: the quiet minute opened %d difference(s) of what NPCs show; kinds compared: %s' % ('PASS' if not opened and compared else 'FAIL', len(opened), ', '.join(compared) or 'none'))
        for line in opened:
            n.append('   opened: ' + line)
        for line in minutes:
            n.append('   minute: ' + line)

        # The walk first: a copy that lies down cannot walk.
        r.b.papyrus('Debug', 'SendAnimationEvent', None, [{'form': there}, 'moveStart'])
        swing = feet_swing(r.b, there, 2)
        wait_for_server(offset, [r'Audit: differs kind=npc-legs tick=\d+ actor %s ' % sid], 15)
        r.b.papyrus('ObjectReference', 'PushActorAway', '0x00000014', [{'form': there}, 10.0])
        planted, _ = wait_for_server(offset, [r'Audit: differs kind=npc-knock tick=\d+ actor %s ' % sid], 15)
        named = {}
        for line in planted.splitlines():
            m = re.search(r'Audit: differs kind=(%s) tick=\d+ actor %s ' % (kinds, sid), line)
            if m:
                named.setdefault(m.group(1), line.split('Audit: ', 1)[1][:260])
        for kind in ('npc-legs', 'npc-knock'):
            if kind == 'npc-legs' and kind not in named and (swing is None or swing < 25):
                n.append('NOT RUN: the copy did not walk when told to (its feet swing %s units; walking is 25 and up)' % ('?' if swing is None else round(swing)))
                continue
            n.append('%s: %s named after the plant in the second game' % ('PASS' if kind in named else 'FAIL', kind))
        for line in named.values():
            n.append('   after the plant: ' + line)
    for g in (r.a, r.b):
        g.set_ai(True)


FIGHT_KINDS = ('action', 'hit', 'projectile', 'death')


def t_audit_fights(r, n):
    """2026-12-23, the sync audit's third step: a fight's attacks, hits, projectiles and death, seen in each game, matched across them.
    The first game places a hostile bandit beside both players, its AI on; for a minute it fights them, and the server's minute lines must show its attacks matched.
    Missed and refused events are listed: they may be real (an attack a copy would not play, a hit the deciding game never saw).
    Then the first game kills it: its death must be seen in both games."""
    # Lots of health, not god mode: a player in god mode takes no hit at all in its own game, which decides an NPC's blow on it.
    for g in (r.a, r.b):
        g.tough()
    r.both_at(gap=150)
    _, before = server_log_from(0)
    known = ids_known(r)
    form = r.a.spawn(BANDIT_MELEE)
    time.sleep(8)
    sid, there = copy_in_other(r, form, known) if form else (None, None)
    if not there:
        n.append('NOT RUN: the first game placed %s, and the second has no copy of it' % form)
    else:
        time.sleep(65)
        fight, offset = server_log_from(before)
        kinds = '|'.join(FIGHT_KINDS)
        minutes = [line.split('Audit: ', 1)[1] for line in fight.splitlines() if re.search(r'Audit: minute tick=\d+ kind=(%s) ' % kinds, line)]
        matched = {re.search(r'kind=([\w-]+)', line).group(1) for line in minutes if re.search(r' events=[1-9]', line)}
        problems = [line.split('Audit: ', 1)[1][:260] for line in fight.splitlines() if re.search(r'Audit: (missed|refused) kind=(%s) ' % kinds, line)]
        # An attack its copy refused counts as an event too, so those done in both games are counted.
        actions = [tuple(int(re.search(r' %s=(\d+)' % word, line).group(1)) for word in ('events', 'missed', 'refused')) for line in minutes if 'kind=action ' in line]
        done = sum(events - missed - refused for events, missed, refused in actions)
        total = sum(events for events, _, _ in actions)
        n.append('%s: at least nine in ten of the fight\'s attacks were done in both games (%d of %d); kinds with events: %s' % (
            'PASS' if done > 0 and done >= 0.9 * total else 'FAIL', done, total, ', '.join(sorted(matched)) or 'none'))
        n.append('INFO: %d missed or refused fight event line(s), the first ones below' % len(problems))
        for line in problems[:12]:
            n.append('   ' + line)
        for line in minutes:
            n.append('   minute: ' + line)
        # Killed by the first game's player: DevBench refuses an empty killer.
        r.a.papyrus('Actor', 'Kill', form, [{'form': '0x00000014'}])
        time.sleep(16)
        after, _ = server_log_from(offset)
        missed_death = [line for line in after.splitlines() if re.search(r'Audit: missed kind=death tick=\d+ actor %s ' % sid, line)]
        death_lines = [line for line in after.splitlines() if re.search(r'Audit: minute tick=\d+ kind=death .* events=[1-9]', line)]
        n.append('%s: its death was seen in both games (%d miss line(s); %d death minute line(s) since)' % ('PASS' if not missed_death else 'FAIL', len(missed_death), len(death_lines)))
        for line in missed_death:
            n.append('   ' + line.split('Audit: ', 1)[1][:260])
    for g in (r.a, r.b):
        g.normal()


LONG_BOW, IRON_ARROW = '0003B562', '0001397D'
# How far to the first player's side the bandit stands, in game units.
IMPACT_TARGET_SIDE = 300


def impact_lines(log):
    """The server's impact minute lines and its impact difference and miss lines, each without its lead."""
    minutes = [line.split('Audit: ', 1)[1] for line in log.splitlines() if re.search(r'Audit: minute tick=\d+ kind=impact ', line)]
    problems = [line.split('Audit: ', 1)[1][:400] for line in log.splitlines() if re.search(r'Audit: (differs|missed) kind=impact ', line)]
    return minutes, problems


def t_audit_impacts(r, n):
    """2026-12-23, the sync audit's step 3b: where a spell lands in its caster's game and in the other game.
    The first game places a bandit three metres to the first player's side, so neither player stands in the other's line of fire, its combat AI off in both games.
    Each game's player casts Firebolt at it three times, and the first player shoots three arrows at it; the server must match the impacts across the games and measure how far apart they were.
    Then the planted case: the second game's copy of the bandit is switched off and the first game casts again, so the second game's bolt flies on past where the copy stood.
    That impact must be named as differing or missed. (Moving the copy plants nothing: the mod puts it back where its owner has it within a frame.)"""
    for g in (r.a, r.b):
        g.tough()
    r.both_at(gap=150)
    known = ids_known(r)
    form = r.a.spawn(BANDIT_TANK)
    me = r.a.p.position()
    # The second player stands along x from the first, so the bandit goes along y: no player stands in a line of fire.
    target_at = (me[0], me[1] + IMPACT_TARGET_SIDE, me[2])
    if form:
        r.a.papyrus('ObjectReference', 'SetPosition', form, list(target_at))
        # Nine hits must not kill it before the planted case.
        r.a.papyrus('Actor', 'SetActorValue', form, ['Health', 20000.0])
        r.a.papyrus('Actor', 'RestoreActorValue', form, ['Health', 20000.0])
    time.sleep(8)
    sid, there = copy_in_other(r, form, known) if form else (None, None)
    if not there:
        n.append('NOT RUN: the first game placed %s, and the second has no copy of it' % form)
        return
    for g in (r.a, r.b):
        g.set_ai(False)
    _, before = server_log_from(0)
    for caster, target in ((r.a, form), (r.b, there)):
        for _ in range(3):
            caster.papyrus('Spell', 'Cast', '0x' + FIREBOLT, [{'form': '0x00000014'}, {'form': target}])
            time.sleep(2)
    # Arrows fly the way the shooter faces.
    r.a.p.console('player.additem %s 20' % IRON_ARROW)
    r.a.look_at(target_at)
    time.sleep(1)
    for _ in range(3):
        r.a.papyrus('Weapon', 'Fire', '0x' + LONG_BOW, [{'form': '0x00000014'}, {'form': '0x' + IRON_ARROW}])
        time.sleep(2)
    # Two report marks and the 5 s window, then the minute line.
    time.sleep(70)
    log, offset = server_log_from(before)
    minutes, problems = impact_lines(log)
    matched = [line for line in minutes if re.search(r' events=[1-9]', line) and re.search(r' compared=[1-9]', line)]
    n.append('%s: the bolts\' impacts were matched across the games and measured (%d minute line(s) with impacts)' % ('PASS' if matched else 'FAIL', len(matched)))
    for line in minutes:
        n.append('   minute: ' + line)
    n.append('INFO: %d impact difference or miss line(s) without a plant' % len(problems))
    for line in problems[:8]:
        n.append('   ' + line)

    copy = r.b.actor(there)
    if not copy:
        n.append('NOT RUN: the planted case; the second game no longer shows the copy')
    else:
        r.b.papyrus('ObjectReference', 'Disable', there, [False])
        time.sleep(0.5)
        r.a.papyrus('Spell', 'Cast', '0x' + FIREBOLT, [{'form': '0x00000014'}, {'form': form}])
        time.sleep(4)
        r.b.papyrus('ObjectReference', 'Enable', there, [False])
        time.sleep(8)
        planted, _ = server_log_from(offset)
        _, planted_problems = impact_lines(planted)
        n.append('%s: the impact beside the moved copy was named (%d line(s))' % ('PASS' if planted_problems else 'FAIL', len(planted_problems)))
        for line in planted_problems[:4]:
            n.append('   ' + line)
    for g in (r.a, r.b):
        g.set_ai(True)
        g.normal()


def ids_known(r):
    """The server ids the first game's log has named so far, for copy_in_other."""
    r.a.read_log()
    return set(r.a.sids)


def copy_in_other(r, form, known, seconds=10):
    """The server id of an actor just placed in the first game, and its copy's form id in the second game, waited for that long; None for each not found.
    known holds the server ids from before it was placed (ids_known): the game gives a removed actor's form id to a new one, so an old server id can name another actor."""
    end = time.time() + seconds
    while True:
        r.a.read_log()
        r.b.read_log()
        sid = next((s for s, f in r.a.sids.items() if f == form and s not in known), None)
        there = r.b.sids.get(sid) if sid else None
        if there or time.time() > end:
            return sid, there
        time.sleep(0.3)


def draw_state(game, form):
    """What that actor's weapon and animation graph say in this game: drawn, then the graph's own words for being armed, equipping and attacking; None for one the game cannot say."""
    def ask(kind, name):
        try:
            return game.papyrus('ObjectReference', 'GetAnimationVariable' + kind, form, [name])
        except Exception:
            return None
    try:
        drawn = game.papyrus('Actor', 'IsWeaponDrawn', form)
    except Exception:
        drawn = None
    return {'drawn': drawn, 'hand': ask('Int', 'iRightHandType'), 'state': ask('Int', 'iState'), 'equipping': ask('Bool', 'IsEquipping'), 'unequipping': ask('Bool', 'IsUnequipping'),
            'attacking': ask('Bool', 'IsAttacking')}


# The rig's start, outdoors by Mistwatch (headless.ps1).
START_CELL = 'Tamriel 34 -9'


def watch_fight(r, n, form, known, seconds, before, label):
    """Reads a bandit's drawn state and graph beside its copy's for that long, then notes whether the second game took its actions and showed its weapon where its owner has it.
    form is the bandit in the first game and known the server ids from before it was placed; before is where the server's log stood when the fight, or the copy, began."""
    there, sid, seen, last = None, None, [], None
    started = time.time()
    urge = 0.0
    while time.time() - started < seconds:
        # A bandit that loses its target puts its weapon away, and there is no fight to judge.
        if time.time() > urge:
            urge = time.time() + 3
            r.a.papyrus('Actor', 'StartCombat', form, [{'form': play.PLAYER_FORM}])
        if not there:
            sid, there = copy_in_other(r, form, known, 0)
        states = (draw_state(r.a, form), draw_state(r.b, there) if there else None)
        if states != last:
            seen.append((round(time.time() - started, 1),) + states)
            last = states
        time.sleep(0.3)
    attacks = sum(1 for (_, was, _), (_, owner, _) in zip(seen, seen[1:]) if owner['attacking'] and not was['attacking'])
    if not there or attacks < 2:
        n.append('NOT RUN: %s: %s' % (label, 'it attacked only %d time(s) in its owner\'s game' % attacks if there else 'the second game has no copy of %s (server id %s)' % (form, sid)))
        for when, owner, copy in seen[:14]:
            n.append('   %5.1f  %s  |  %s' % (when, owner, copy))
        return
    log, _ = server_log_from(before)
    who = r'actor %s\b' % sid
    refused = [line for line in log.splitlines() if re.search(r'Audit: refused kind=action .*%s' % who, line)]
    held = [line.split('Audit: ', 1)[1][:260] for line in log.splitlines() if re.search(r'Audit: (differs|agrees again|still differed) kind=npc-held .*%s' % who, line)]
    copy_id = there[-8:].lstrip('0x').upper()
    # A copy made while its owner fights draws its weapon for its first two seconds, and refuses the blows that come meanwhile (3 measured, 1.0 to 2.1 s after it was made).
    allowed = 4 if label.endswith('out') else 2
    n.append('%s: %s: the second game refused %d of the bandit\'s attacks and staggers in %d s (at most %d)' % ('PASS' if len(refused) <= allowed else 'FAIL', label, len(refused), seconds, allowed))
    n.append('%s: %s: the bandit\'s weapon was held alike in both games (%d difference line(s))' % ('PASS' if server_compares() and not held else 'FAIL', label, len(held)))
    for line in held[:4] + [x[-230:] for x in r.b.lines_since(0, 'Weapon of copy %s|NpcHitDiag: .*%s' % (copy_id, copy_id))[-5:]]:
        n.append('   ' + line)
    n.append('   seconds, its owner\'s game, the copy:')
    for when, owner, copy in seen[:14]:
        n.append('   %5.1f  %s  |  %s' % (when, ' '.join('%s=%s' % x for x in owner.items()), ' '.join('%s=%s' % x for x in (copy or {}).items())))


def t_npc_draw(r, n):
    """2026-12-25, two findings of the audit with one cause: an NPC's copy refused its owner's attacks, and showed its weapon in its sheath while its owner had it in the hand.
    A copy that arrived sheathed and played its owner's draw right after was sheathed again two seconds after it arrived, by the state it came with.
    First a hostile bandit is placed between both players, so its copy arrives sheathed and it draws at once; then a second one fights the first player while the second game is offline,
    and that game connects again mid-fight, so its copy arrives with the weapon out.
    Each time the second game must take the bandit's attacks and show its weapon in its hand. The note says PASS or FAIL for each, and lists how both games' states went."""
    for g in (r.a, r.b):
        g.tough()
    inside = any('Exterior' not in str((g.papyrus('ObjectReference', 'GetParentCell', '0x14') or {}).get('editorId')) for g in (r.a, r.b))
    r.both_at(START_CELL if inside else None, gap=150)
    for label in ('it draws as its copy arrives', 'its copy arrives with the weapon out'):
        offline = label.endswith('out')
        if offline:
            toggle_connection(r.b, r.a)
            time.sleep(3)
        _, before = server_log_from(0)
        known = ids_known(r)
        form = r.a.spawn(BANDIT_MELEE)
        if not form:
            n.append('NOT RUN: %s: the first game could not place a bandit' % label)
            continue
        r.a.papyrus('Actor', 'StartCombat', form, [{'form': play.PLAYER_FORM}])
        if offline:
            time.sleep(6)
            toggle_connection(r.b, r.a)
            time.sleep(4)
        watch_fight(r, n, form, known, 22, before, label)
        r.a.papyrus('Actor', 'Kill', form, [{'form': '0x00000014'}])


# Body slots by their mask, and three iron pieces to put on.
WORN_SLOTS = (('body', 0x4), ('hands', 0x8), ('feet', 0x80), ('head', 0x2), ('circlet', 0x1000), ('shield', 0x200))
IRON_PIECES = ('0x00012E49', '0x00012E46', '0x00012E4B')


def worn_by(game, form):
    """What that actor wears in this game, by slot: the armour's form id, none left out."""
    out = {}
    for slot, mask in WORN_SLOTS:
        piece = game.papyrus('Actor', 'GetWornForm', form, [mask])
        if isinstance(piece, dict) and piece.get('formId'):
            out[slot] = piece['formId']
    return out


def t_dead_gear(r, n):
    """2026-12-20 16:34, play: Lokir's body lay naked in the other game after his owner's game changed his gear once he was dead.
    The first game places a bandit, kills it, and puts three iron pieces on the body in one go, as the intro did; then a living one gets the same.
    Four seconds later both games must say it wears the same. The note says PASS or FAIL for each, with what each game says, and a picture of the copy."""
    for g in (r.a, r.b):
        g.tough()
        g.set_ai(False)
    r.both_at(gap=150)
    for label, dead in (('a dead one', True), ('a living one', False)):
        known = ids_known(r)
        form = r.a.spawn(BANDIT_MELEE)
        sid, there = copy_in_other(r, form, known) if form else (None, None)
        if not there:
            n.append('NOT RUN: %s: the second game has no copy of %s' % (label, form))
            continue
        time.sleep(2)
        if dead:
            r.a.papyrus('Actor', 'Kill', form, [{'form': '0x00000014'}])
            time.sleep(4)
        before = (worn_by(r.a, form), worn_by(r.b, there))
        _, dressed = server_log_from(0)
        for piece in IRON_PIECES:
            r.a.papyrus('ObjectReference', 'AddItem', form, [{'form': piece}, 1, True])
        with concurrent.futures.ThreadPoolExecutor(3) as pool:
            list(pool.map(lambda piece: r.a.papyrus('Actor', 'EquipItem', form, [{'form': piece}, False, True]), IRON_PIECES))
        time.sleep(4)
        owner, copy = worn_by(r.a, form), worn_by(r.b, there)
        time.sleep(6)
        shown = [line.split('Audit: ', 1)[1][:260] for line in server_log_from(dressed)[0].splitlines() if re.search(r'Audit: (differs|agrees again|still differed) kind=npc-dressed .*actor %s\b' % sid, line)]
        n.append('%s: %s: the models on its body are the same in both games (%d difference line(s))' % ('PASS' if server_compares() and not shown else 'FAIL', label, len(shown)))
        for line in shown[:4]:
            n.append('   ' + line)
        n.append('%s: %s: both games say it wears the same after three pieces were put on it' % ('PASS' if owner == copy and owner else 'FAIL', label))
        n.append('   before: its owner\'s %s, the copy %s' % before)
        n.append('   after:  its owner\'s %s, the copy %s' % (owner, copy))
        r.b.look_at(r.b.actor(there)['pos'] if r.b.actor(there) else r.b.p.position())
        time.sleep(1)
        r.picture(r.b, 'dead-gear-%s' % ('dead' if dead else 'living'), None)
        r.a.papyrus('ObjectReference', 'Disable', form, [False])
    for g in (r.a, r.b):
        g.set_ai(True)


# The two-handed weapon of the finding.
TWO_HANDED = '0x00013980'
WEAPON_NODES = ('WEAPON', 'WeaponSword', 'WeaponDagger', 'WeaponAxe', 'WeaponMace', 'WeaponBack', 'WeaponBow')


def weapon_shown(game, form):
    """Where that actor's right-hand weapon is drawn in this game: the weapon, whether its 3D exists on the body, and the hand or sheath node it is nearest to with the distance."""
    weapon = game.papyrus('Actor', 'GetEquippedWeapon', form, [False])
    weapon_id = weapon.get('formId') if isinstance(weapon, dict) else None
    if not weapon_id:
        return {'weapon': None}
    def at(node):
        got = [game.papyrus('NetImmerse', 'GetNodeWorldPosition' + axis, None, [{'form': form}, node, False]) for axis in 'XYZ']
        return got if any(got) else None
    name = 'Weapon  (%s)' % weapon_id[2:].upper()
    out = {'weapon': weapon_id, 'has3d': bool(game.papyrus('NetImmerse', 'HasNode', None, [{'form': form}, name, False]))}
    where = at(name)
    nodes = [(node, at(node)) for node in WEAPON_NODES]
    near = sorted((round(math.dist(where, spot), 1), node) for node, spot in nodes if where and spot)
    out['near'] = near[0] if near else None
    return out


def settled_weapon(game, form):
    """weapon_shown, read again up to three times until the weapon is within 5 units of a node: the places are read one by one, and a body that moves meanwhile reads as a gap."""
    for _ in range(3):
        shown = weapon_shown(game, form)
        if (shown.get('near') or [0])[0] <= 5:
            break
        time.sleep(0.5)
    return shown


def hold_drawn(game, form, drawn):
    """Have that game's own actor take its weapon out and keep it out, or put it away; True once its game says so, within 6 s. Out of a fight only an alerted actor keeps its weapon out."""
    game.papyrus('Actor', 'SetAlert', form, [drawn])
    for _ in range(6):
        game.papyrus('Actor', 'DrawWeapon' if drawn else 'SheatheWeapon', form)
        time.sleep(1)
        if bool(game.papyrus('Actor', 'IsWeaponDrawn', form)) == drawn:
            return True
    return False


def t_npc_sheathe(r, n):
    """2026-12-25, an audit finding: an NPC that puts its weapon away showed it neither in the hand nor in a sheath on its copy, for as long as it was watched.
    The first game places a bandit with its combat off, has it draw, then sheathe; then five times more with the second game connecting again while the weapon is out: that failed about one time in two.
    After each step both games are asked whether the weapon's 3D is on the body and which hand or sheath node it hangs at. The note says PASS or FAIL for each step, and NOT RUN when the bandit's own game did not have it out, or away."""
    for g in (r.a, r.b):
        g.tough()
        g.set_ai(False)
    r.both_at(gap=150)
    known = ids_known(r)
    form = r.a.spawn(BANDIT_MELEE)
    if not form:
        n.append('NOT RUN: the first game could not place a bandit')
        return
    r.a.papyrus('ObjectReference', 'AddItem', form, [{'form': TWO_HANDED}, 1, True])
    for label, reconnect, weapon in [('a two-handed weapon, its copy there all along', False, TWO_HANDED)] + [('a two-handed weapon, its copy made while it was out, time %d' % i, True, TWO_HANDED) for i in range(1, 6)]:
        r.a.papyrus('Actor', 'EquipItem', form, [{'form': weapon}, True, True])
        time.sleep(1)
        if not hold_drawn(r.a, form, True):
            n.append('NOT RUN: %s: the bandit did not draw in its own game' % label)
            continue
        if reconnect:
            toggle_connection(r.b, r.a)
            time.sleep(2)
            toggle_connection(r.b, r.a)
            time.sleep(3)
        time.sleep(3)
        _, there = copy_in_other(r, form, known)
        if not there:
            n.append('NOT RUN: %s: the second game has no copy' % label)
            continue
        for step in ('drawn', 'put away'):
            if step == 'put away' and not hold_drawn(r.a, form, False):
                n.append('NOT RUN: %s, %s: the bandit kept it out in its own game' % (label, step))
                continue
            time.sleep(3)
            owner, copy = settled_weapon(r.a, form), settled_weapon(r.b, there)
            in_hand = (owner.get('near') or [0, None])[1] == 'WEAPON'
            if in_hand != (step == 'drawn'):
                n.append('NOT RUN: %s, %s: in its own game the weapon is %s' % (label, step, owner))
                continue
            alike = owner.get('has3d') == copy.get('has3d') and (owner.get('near') or [0, None])[1] == (copy.get('near') or [0, None])[1]
            n.append('%s: %s, %s: the weapon hangs at the same place in both games (its owner\'s %s; the copy %s; drawn %s and %s)' % (
                'PASS' if alike else 'FAIL', label, step, owner, copy, r.a.papyrus('Actor', 'IsWeaponDrawn', form), r.b.papyrus('Actor', 'IsWeaponDrawn', there)))
            if not alike:
                r.b.look_at(r.b.actor(there)['pos'])
                time.sleep(1)
                r.picture(r.b, 'npc-sheathe-%s' % step.replace(' ', '-'), None)
    r.a.papyrus('Actor', 'Kill', form, [{'form': '0x00000014'}])
    for g in (r.a, r.b):
        g.set_ai(True)


BODY_KINDS = ('body-neck', 'body-hands', 'body-hips', 'body-feet')


def t_audit_bodies(r, n):
    """2026-12-25, the sync audit's sixth step: where each player's neck, hands and hips are, against where the other game drew them at the same moment.
    Both players stand and turn their hands for 12 s, then the first walks to and fro past the second for 20 s: the server must compare neck, hands and hips of both, and lists how far apart they were.
    The feet are compared when a body-tracking plugin runs, as in the rig's profile, and counted as on purpose without one, the copy then walking by itself.
    The neck is compared and not the head: a player's own game pulls the head into the neck, 1.8 units over it against 7.4 on the copy (measured 2026-12-25).
    The note says PASS or FAIL for each, and lists every joint that differed."""
    for g in (r.a, r.b):
        g.tough()
    r.both_at(gap=200)
    # Until a test holds the headsets up they lie dead, so the minute under way still holds other bodies: this test counts the one after it.
    _, before = server_log_from(0)
    _, before = wait_for_server(before, [minute_pattern('body-hands')], 65)
    for hand, pitch in ((-40, 20), (30, -25), (0, 40), (45, 0)):
        for g in (r.a, r.b):
            g.body.hand_yaw = g.body.yaw + math.radians(hand)
            g.body.pitch = math.radians(pitch)
        time.sleep(3)
    here, there = r.a.p.position(), r.b.p.position()
    beyond = (here[0], here[1] + 600)
    end = time.time() + 20
    while time.time() < end:
        for where in (beyond, here):
            walk_to(r.a, where, seconds=max(1, min(10, end - time.time())))
    log, offset = wait_for_server(before, [minute_pattern(k) for k in BODY_KINDS[:3]], 70)
    minutes, problems = world_lines(log, BODY_KINDS)
    compared = {re.search(r'kind=([\w-]+)', line).group(1) for line in minutes if re.search(r' (agreed|differed)=[1-9]', line)}
    n.append('%s: neck, hands and hips were compared (kinds compared: %s)' % ('PASS' if set(BODY_KINDS[:3]) <= compared else 'FAIL', ', '.join(sorted(compared)) or 'none'))
    feet = [line for line in minutes if 'kind=body-feet' in line and re.search(r' (agreed|onpurpose)=[1-9]', line)]
    n.append('%s: the feet were compared, or counted as on purpose' % ('PASS' if feet else 'FAIL'))
    apart = {re.search(r'kind=([\w-]+)', line).group(1): int(re.search(r'apartavgcm=(\d+)', line).group(1)) for line in minutes if 'apartavgcm' in line}
    n.append('%s: on average no joint was drawn more than 5 cm off (%s)' % ('PASS' if apart and max(apart.values()) <= 5 else 'FAIL', ', '.join('%s %d cm' % x for x in sorted(apart.items())) or 'none measured'))
    for line in minutes:
        n.append('   minute: ' + line)
    n.append('INFO: %d joint difference line(s) without a plant' % len(problems))
    for line in problems[:10]:
        n.append('   ' + line)


# Steel for the first player and iron for the second, so a copy in the other's clothes would show.
PLAYER_OUTFITS = (('13952', '13951', '13954', '13955'), ('12E49', '12E4B', '12E46', '12E4D'))
PLAYER_WEAPONS = (('0x13989', '0x1397E'), ('0x12EB7', '0x1397E'))
PLAYER_KINDS = ('player-shown', 'player-down', 'player-look', 'player-worn', 'player-dressed', 'player-held', 'player-grip', 'player-health')


def arm_player(game, clothes, hands):
    """Dress this game's player in those clothes, put a weapon in its right hand and one in its left, and have it draw."""
    for item in ['0x' + piece for piece in clothes] + list(hands):
        game.papyrus('ObjectReference', 'AddItem', '0x14', [{'form': item}, 1, True])
    for piece in clothes:
        game.papyrus('Actor', 'EquipItem', '0x14', [{'form': '0x' + piece}, False, True])
    # EquipItemEx takes the hand: 1 right, 2 left.
    for item, hand in zip(hands, (1, 2)):
        game.papyrus('Actor', 'EquipItemEx', '0x14', [{'form': item}, hand, False, True])
    game.papyrus('Actor', 'DrawWeapon', '0x14')


def t_audit_players(r, n):
    """2027-01-02, the sync audit's players: whether each game shows the other player, in its clothes, with its weapons in its hands, of its race, and up.
    Both players put on armour and draw a weapon in each hand, and then put them away; over two minutes the server must compare every kind and name no difference.
    Then the second game hides its copy of the first player: it must be named as not seen there.
    The note says PASS or FAIL for each."""
    for g in (r.a, r.b):
        g.tough()
    r.both_at(gap=200)
    for g, clothes, hands in zip((r.a, r.b), PLAYER_OUTFITS, PLAYER_WEAPONS):
        arm_player(g, clothes, hands)
    time.sleep(12)
    _, before = server_log_from(0)
    log, offset = wait_for_server(before, [minute_pattern(kind) for kind in PLAYER_KINDS], 70)
    for g in (r.a, r.b):
        g.papyrus('Actor', 'SheatheWeapon', '0x14')
    later, offset = wait_for_server(offset, [minute_pattern(kind) for kind in PLAYER_KINDS], 70)
    minutes, problems = world_lines(log + later, PLAYER_KINDS)
    compared = {re.search(r'kind=([\w-]+)', line).group(1) for line in minutes if re.search(r' agreed=[1-9]', line)}
    n.append('%s: every kind was compared and agreed (%s)' % ('PASS' if compared == set(PLAYER_KINDS) else 'FAIL', ', '.join(sorted(compared)) or 'none'))
    n.append('%s: nothing differed while nothing was planted (%d)' % ('FAIL' if problems else 'PASS', len(problems)))
    for line in problems + minutes:
        n.append('   ' + line)
    copies = r.b.copies()
    if not copies:
        n.append('NOT RUN: the second game has no copy of the first player to hide')
        return
    r.b.papyrus('ObjectReference', 'Disable', copies[0]['form'], [False])
    log, _ = wait_for_server(offset, [r'Audit: differs kind=player-shown .*should be seen there and is not'], 25)
    n.append('%s: the player hidden in the second game was named as not seen there' % ('PASS' if 'differs kind=player-shown' in log else 'FAIL'))
    r.b.papyrus('ObjectReference', 'Enable', copies[0]['form'], [False])


PELVIS = 'NPC Pelvis [Pelv]'
# How much more a dying copy's pelvis may rise than its owner's, and how far its body may lie from its owner's; AuditRules::kBodyLiesUnits.
DEATH_RISES, BODY_LIES = 60, 128


def pelvis_at(game, form):
    """Where that actor's pelvis is drawn in this game, or None when it has no body there."""
    at = [game.papyrus('NetImmerse', 'GetNodeWorldPosition' + axis, None, [{'form': form}, PELVIS, False]) for axis in 'XYZ']
    return at if all(isinstance(v, (int, float)) for v in at) and any(at) else None


def pelvis_height(game, form):
    """How high that actor's pelvis is drawn in this game, or None when it has no body there."""
    z = game.papyrus('NetImmerse', 'GetNodeWorldPositionZ', None, [{'form': form}, PELVIS, False])
    return z if isinstance(z, (int, float)) and z else None


def t_dead_bodies(r, n):
    """2026-12-25 evening: draugr killed by one player flew off, or fell through the floor, in the other player's game.
    The first game places six bandits and mages and kills them one after the other, their copies standing in the second game.
    For 2 s after its death each copy's pelvis must not rise 60 units more than its owner's does.
    A body its owner's game throws up is followed there by its copy, so what each rose is noted for both.
    A copy that settled elsewhere than its owner's body is put right only once the player no longer sees it (PlaceCorpse).
    So the second player steps back and turns away, and 5 s later each body must lie within 128 units of its owner's.
    The server must have compared the bodies, and named none when none lay elsewhere. The note says PASS or FAIL for each."""
    for g in (r.a, r.b):
        g.tough()
    r.both_at(gap=250)
    for g in (r.a, r.b):
        g.set_ai(True)
    _, before = server_log_from(0)
    known = ids_known(r)
    placed = [f for f in (r.a.spawn(MAGE if i % 2 else BANDIT_TANK) for i in range(6)) if f]
    pairs = [(f, copy_in_other(r, f, known)[1]) for f in placed]
    time.sleep(4)
    rises, unread = [], 0

    def how_far_apart():
        places = [(pelvis_at(r.a, form), pelvis_at(r.b, there) if there else None) for form, there in pairs]
        return [round(math.dist(here, copy)) if here and copy else None for here, copy in places]
    for form, there in pairs:
        both = [(r.b, there), (r.a, form)]
        stood = [pelvis_height(g, f) if f else None for g, f in both]
        if None in stood:
            unread += 1
            continue
        r.a.papyrus('Actor', 'Kill', form, [{'form': '0x00000014'}])
        highest, end = list(stood), time.time() + 2
        while time.time() < end:
            highest = [max(high, pelvis_height(g, f) or high) for high, (g, f) in zip(highest, both)]
        rises.append(tuple(round(high - low) for high, low in zip(highest, stood)))
    time.sleep(4)
    seen = how_far_apart()
    r.both_at(gap=700)
    me, other = r.b.p.position(), r.a.p.position()
    r.b.look_at([2 * mine - theirs for mine, theirs in zip(me, other)])
    time.sleep(5)
    apart = [far for far in how_far_apart() if far is not None]
    n.append('%s: no dying copy was thrown up over its owner\'s body (the most each rose, copy and owner: %s units)' % (
        'PASS' if len(rises) >= 4 and max(copy - own for copy, own in rises) <= DEATH_RISES else 'FAIL', rises))
    n.append('%s: each body lies where its owner\'s does once the player has looked away (units apart: %s; %s while it was watched; %d deaths could not be read)' % (
        'PASS' if len(apart) >= 4 and max(apart) <= BODY_LIES else 'FAIL', apart, seen, unread))
    log, _ = wait_for_server(before, [minute_pattern('npc-body')], 65)
    minutes, problems = world_lines(log, ('npc-body',))
    # One that lies elsewhere while it is watched is rightly named; one named with none elsewhere is a false alarm.
    elsewhere = [far for far in seen if far and far > BODY_LIES]
    n.append('%s: the server compared the bodies, and named %d elsewhere (%d lay elsewhere while watched)' % (
        'PASS' if any(re.search(r' compared=[1-9]', line) for line in minutes) and (elsewhere or not problems) else 'FAIL', len(problems), len(elsewhere)))
    for line in problems + minutes:
        n.append('   ' + line)
    for form in placed:
        r.a.papyrus('ObjectReference', 'Disable', form, [False])


# Two places with leveled NPCs, by the door the players come in at: Volunruud's draugr and Treva's Watch's bandits.
CLEARED_ROOMS = {'Volunruud': '0x00020320', 'Treva\'s Watch': '0x00047783'}
# A body's pelvis higher than this over its place is one that stands; CharacterService::LayDownStandingBodies.
STANDING_HEIGHT = 50


def body_there(game, form, owners):
    """What is wrong with that body in this game, against its pelvis in its owner's game; an empty text when it lies there dead."""
    actor, at = game.actor(form), pelvis_at(game, form)
    if not actor or not at:
        return 'not there'
    if actor['alive']:
        return 'alive'
    if at[2] - actor['pos'][2] > STANDING_HEIGHT:
        return 'stands'
    return '' if owners and math.dist(at, owners) <= BODY_LIES else 'lies %s units away' % (round(math.dist(at, owners)) if owners else '?')


def t_cleared_room(r, n):
    """2026-12-26: the second player comes into a room the first has cleared; its own game has the same leveled NPCs alive, often of another kind.
    Each must be dead there, lie down, and lie within 128 units of its owner's body.
    None may be built again for its owner's kind: that is for the living, and a body switched off for it vanishes and can come back standing."""
    for g in (r.a, r.b):
        g.tough()
    for place, door in CLEARED_ROOMS.items():
        bring_to(r.a, door)
        r.wait_for_load()
        room = r.a.view()
        bodies = [x['form'] for x in room['actors'] if x['alive'] and x['has3d'] and not x['form'].startswith('0xFF') and math.dist(x['pos'], room['at']) < 2500]
        for form in bodies:
            r.a.papyrus('Actor', 'Kill', form, [{'form': '0x00000014'}])
        time.sleep(5)
        # Not read_log, which the scanner reads from too.
        before = len(r.b.session_log())
        bring_to(r.b, door)
        r.wait_for_load()
        time.sleep(4)
        wrong = {form: what for form in bodies for what in [body_there(r.b, form, pelvis_at(r.a, form))] if what}
        n.append('%s: %s, the bodies the first player left are dead and lie the same in the second game (%d bodies; wrong: %s)' % (
            'PASS' if len(bodies) >= 4 and not wrong else 'FAIL', place, len(bodies), wrong or 'none'))
        text = r.b.session_log()[before:]
        rebuilt = [form for form in bodies if 'Queued leveled NPC reconciliation for actor %X,' % int(form, 16) in text]
        n.append('%s: %s, no body was built again for its owner\'s kind (%d were: %s)' % ('PASS' if not rebuilt else 'FAIL', place, len(rebuilt), rebuilt))
        n.append('   the second game killed %d, %d of them with no 3D, and laid down %d that stood' % (
            len(re.findall('set dead by its owner', text)), len(re.findall('set dead by its owner .*with no 3D', text)), len(re.findall('BodyStand: dead .* stands', text))))


# Saarthal's second pillar puzzle: the use of the first pillar is passed on from each to the next, half a second later.
SAARTHAL_LEVER, SAARTHAL_PILLARS = '0x000F13B0', ('0x000725B9', '0x000725B8', '0x000725B7', '0x000725B6')
# Reachwater Rock: the claw opens the first lock, and that one the three doors behind it. The rings, and where each is right.
REACHWATER_LOCKS = ('0x000ED404', '0x000ED41A', '0x000ED422', '0x000ED42A')
REACHWATER_RINGS, REACHWATER_CLAW = {'0x000ED401': 2, '0x000ED402': 2, '0x000ED403': 3}, '0x000ED417'
# Bleak Falls Barrow: the pillars and where each is right, the lever, its gate, and a marker beside them.
BLEAK_MARKER, BLEAK_LEVER, BLEAK_GATE = '0x0003E728', '0x000AA8C3', '0x0003B9F1'
BLEAK_PILLARS = {'0x000AA8CB': 3, '0x000AA8CC': 2, '0x000AA8CD': 2}


def script_state(game, script, form):
    """The state that object's script is in there, in lower case; a pillar's or a ring's position as its number alone."""
    return str(game.papyrus(script, 'GetState', form)).lower().replace('position0', '')


def when_same(r, read, right, limit):
    """What read gives for each game, waited for until it is right in both, that long at most, and how many seconds it took."""
    start = time.time()
    while True:
        states = [read(g) for g in (r.a, r.b)]
        if all(right(s) for s in states) or time.time() - start > limit:
            return states, round(time.time() - start)
        time.sleep(0.5)


def bring_to(game, form, y=0.0, x=0.0):
    """That game's player to that object; the loading screen, if any, is not waited for."""
    try:
        game.papyrus('ObjectReference', 'MoveTo', '0x14', [{'form': form}, float(x), float(y), 0.0, False])
    except urllib.error.HTTPError as error:
        # The game answers only after its loading screen.
        if error.code != 504:
            raise


def bring_both_to(r, form, y=0.0):
    """Both players to that object, and the 12 s in which their games find the pieces of a puzzle there."""
    for g in (r.a, r.b):
        bring_to(g, form, y)
    r.wait_for_load()
    time.sleep(4)


def turn_to(game, script, form, position):
    """That game's player uses the pillar or ring until it stands at that position."""
    end = time.time() + 20
    while time.time() < end:
        state = script_state(game, script, form)
        if state == str(position):
            return
        if state != 'busy':
            game.papyrus('ObjectReference', 'Activate', form, [{'form': '0x14'}, False])
            time.sleep(0.4)
        time.sleep(0.2)


def t_puzzles(r, n):
    """2026-12-25 evening: a pillar combination and the temple's claw door stood differently in the two games.
    Saarthal, where one use turns four pillars: each must have turned once, in both games, and stay so for 12 s; the first build that kept puzzles the same turned three back for a minute.
    Reachwater Rock, where one claw opens four locks: all must be open in both games.
    Bleak Falls: the first player solves the pillars and pulls the lever, and its gate must move in both games.
    Then the second game alone turns each pillar away, and must turn them back; its own player's lever must then still move the gate in both games.
    A pillar's script loses count when two turn at the same instant, and the lever then moves nothing (2026-12-26).
    Then the first game alone moves that gate, and the server must name it; one that the second game moves is told on, as it told of it last. The note says PASS or FAIL for each."""
    for g in (r.a, r.b):
        g.tough()

    def pillars(g):
        return [script_state(g, 'defaultPuzzlePillarNoFurn', p) for p in SAARTHAL_PILLARS]
    bring_both_to(r, SAARTHAL_LEVER)
    start, _ = when_same(r, pillars, lambda s: 'busy' not in s, 10)
    turned = [str(int(s) % 3 + 1) if s.isdigit() else s for s in start[0]]
    r.a.papyrus('ObjectReference', 'Activate', SAARTHAL_PILLARS[0], [{'form': '0x14'}, False])
    _, took = when_same(r, pillars, lambda s: s == turned, 12)
    time.sleep(12)
    states = [pillars(g) for g in (r.a, r.b)]
    n.append('%s: Saarthal, one use turned each of the four pillars once in both games (from %s; first %s, second %s; right after %d s)' % (
        'PASS' if start[0] == start[1] and states == [turned, turned] else 'FAIL', start, states[0], states[1], took))

    def locks(g):
        return [script_state(g, 'HallofStoriesKeyholeScript', k) for k in REACHWATER_LOCKS]
    bring_both_to(r, REACHWATER_LOCKS[0], -150.0)
    for ring, position in REACHWATER_RINGS.items():
        turn_to(r.a, 'HallofStoriesDiskScript', ring, position)
    when_same(r, lambda g: [script_state(g, 'HallofStoriesDiskScript', x) for x in REACHWATER_RINGS], lambda s: s == [str(p) for p in REACHWATER_RINGS.values()], 10)
    r.a.papyrus('ObjectReference', 'AddItem', '0x14', [{'form': REACHWATER_CLAW}, 1, True])
    r.a.papyrus('ObjectReference', 'Activate', REACHWATER_LOCKS[0], [{'form': '0x14'}, False])
    states, took = when_same(r, locks, lambda s: s == ['done'] * 4, 30)
    n.append('%s: Reachwater Rock, the claw opened all four locks in both games (first %s, second %s; after %d s)' % (
        'PASS' if states == [['done'] * 4] * 2 else 'FAIL', states[0], states[1], took))

    def gate(g):
        return g.papyrus('ObjectReference', 'GetOpenState', BLEAK_GATE)
    bring_both_to(r, BLEAK_MARKER)
    for pillar, position in BLEAK_PILLARS.items():
        turn_to(r.a, 'defaultPuzzlePillarScript', pillar, position)
    time.sleep(3)

    def pull_lever(g, whose):
        # In a round after the first the gate may stand open at the start, and the lever shuts it.
        before = gate(g)
        g.papyrus('ObjectReference', 'Activate', BLEAK_LEVER, [{'form': '0x14'}, False])
        states, took = when_same(r, gate, lambda s: s != before and s in (1, 3), 20)
        n.append('%s: Bleak Falls, the %s player\'s lever moved the gate in both games (open state from %s, 1 is open and 3 shut: %s; after %d s)' % (
            'PASS' if states[0] == states[1] != before else 'FAIL', whose, before, states, took))
    pull_lever(r.a, 'first')

    def bleak_pillars(g):
        return [script_state(g, 'defaultPuzzlePillarScript', p) for p in BLEAK_PILLARS]
    solved = [str(p) for p in BLEAK_PILLARS.values()]
    # Used by no player, so in the second game only.
    for pillar in BLEAK_PILLARS:
        r.b.papyrus('ObjectReference', 'Activate', pillar, [{'form': BLEAK_MARKER}, False])
        time.sleep(1.2)
    away = bleak_pillars(r.b)
    states, took = when_same(r, bleak_pillars, lambda s: s == solved, 30)
    n.append('%s: the pillars the second game alone turned to %s came back (first %s, second %s; after %d s)' % (
        'PASS' if away != solved and states == [solved, solved] else 'FAIL', away, states[0], states[1], took))
    time.sleep(3)
    pull_lever(r.b, 'second')

    # Used by no player, so in the first game only; the second game's word on it is given time to arrive.
    time.sleep(5)
    _, offset = server_log_from(0)
    r.a.papyrus('ObjectReference', 'Activate', BLEAK_GATE, [{'form': BLEAK_MARKER}, False])
    log, _ = wait_for_server(offset, [r'Audit: differs kind=puzzle-piece'], 30)
    _, problems = world_lines(log, ('puzzle-piece',))
    n.append('%s: the gate the first game alone moved was named (%d line(s))' % ('PASS' if problems else 'FAIL', len(problems)))
    for line in problems[:3]:
        n.append('   ' + line)


def door_change(one, two):
    """How differently the symbols of the two outer rings look in two pictures of t_rings: 0 for the same, about 1 for others.
    It is 1 less the correlation of the blurred pictures, which a torch's flicker does not change."""
    import numpy
    from PIL import Image, ImageFilter
    symbols = []
    for path in (one, two):
        picture = Image.open(path).convert('L').resize((1024, 1024)).filter(ImageFilter.GaussianBlur(4))
        # Above the heads of the players, who stand before the door.
        symbols.append(numpy.asarray(picture.crop((400, 150, 640, 275)), dtype=float).ravel())
    return 1.0 - float(numpy.corrcoef(*symbols)[0, 1])


def t_rings(r, n):
    """2026-12-27: with Interactive Activators VR the rings of a claw door that one player turned did not turn for the other player.
    Reachwater Rock: the first player turns each ring once, and the second game's picture of the door must change by more than its torches do.
    Each ring must then stand still on a symbol: after two more turns the door must look as it did at first.
    Then a ring is left between two positions in the second game, as a hand can leave it: it must still come to where the first player turns it."""
    for g in (r.a, r.b):
        g.tough()
    script = 'HallofStoriesDiskScript'

    def rings(g):
        return [script_state(g, script, x) for x in REACHWATER_RINGS]
    bring_both_to(r, REACHWATER_LOCKS[0], -150.0)
    # The rings are found and set straight within ten seconds after the door has loaded.
    time.sleep(12)
    door = [r.b.papyrus('ObjectReference', 'GetPosition' + axis, REACHWATER_LOCKS[0]) for axis in 'XYZ']
    door[2] -= 60.0

    def picture(name):
        # A capture is refused now and then; the door stands still, so it is simply taken again.
        return r.picture(r.b, name, door) or r.picture(r.b, name, door)
    before = [picture('rings-before-%d' % i) for i in (1, 2)]
    start = rings(r.a)

    def turn_all(states):
        for ring, state in zip(REACHWATER_RINGS, states):
            turn_to(r.a, script, ring, int(state) % 3 + 1)
        return [str(int(s) % 3 + 1) for s in states]
    turned = turn_all(start)
    states, took = when_same(r, rings, lambda s: s == turned, 20)
    n.append('%s: the second game\'s rings follow the first player\'s (from %s; first %s, second %s; after %d s)' % ('PASS' if states == [turned, turned] else 'FAIL', start, states[0], states[1], took))
    # A ring takes a while to get there: pictures until two in a row look the same.
    start_at, after, still = time.time(), picture('rings-after-0'), False
    while after and not still and time.time() - start_at < 40:
        time.sleep(3)
        last, after = after, picture('rings-after-%d' % (time.time() - start_at))
        still = bool(after) and door_change(last, after) < 0.02
    if all(before) and after:
        torches, change = door_change(*before), door_change(before[1], after)
        n.append('%s: the second game shows the rings turned (its picture changed by %.2f, and by %.2f with nothing turned; %s %d s after the turn)' % (
            'PASS' if still and change > 2 * torches + 0.05 else 'FAIL', change, torches, 'they stood still' if still else 'they still moved', time.time() - start_at))
    else:
        n.append('FAIL: no pictures of the door')

    for _ in (2, 3):
        turned = turn_all(turned)
        when_same(r, rings, lambda s: s == turned, 20)
        # A ring takes two seconds, and the service looks four times a second.
        time.sleep(5)
    again = picture('rings-again')
    if all(before) and again:
        change = door_change(before[1], again)
        n.append('%s: after three turns of each ring the door looks as at first in the second game (changed by %.2f)' % ('PASS' if turned == start and change < 0.15 else 'FAIL', change))
    else:
        n.append('FAIL: no picture of the door after three turns')

    ring = next(iter(REACHWATER_RINGS))
    r.b.papyrus(script, 'GotoState', ring, ['busy'])
    time.sleep(1)
    goal = str(int(turned[0]) % 3 + 1)
    turn_to(r.a, script, ring, int(goal))
    states, took = when_same(r, lambda g: script_state(g, script, ring), lambda s: s == goal, 40)
    n.append('%s: a ring left between two positions in the second game came to where the first player turned it (%s wanted; first %s, second %s; after %d s)' % (
        'PASS' if states == [goal, goal] else 'FAIL', goal, states[0], states[1], took))


# Inns with laid tables, by a marker or a person's bed in them.
INNS = ('WhiterunBanneredMare', 'RiverwoodSleepingGiantInn', 'SolitudeWinkingSkeever')
LOOSE_TYPES = ('MISC', 'ALCH', 'INGR', 'BOOK')
# The objects of one table lie within this distance of each other.
TABLE = 90
# Where a player may stand by it, x and y from its middle, the first spot that holds them.
NEXT_TO_TABLE = ((0, 70), (0, -70), (70, 0), (-70, 0))
FAR_FROM_TABLE = ((0, 300), (0, -300), (300, 0), (-300, 0))
# Two players on different sides of it, both near enough to watch its things (400 units) and neither within 150 of them.
ACROSS_TABLE = (((200, 0), (0, 200), (140, 140), (140, -140)), ((0, -200), (-200, 0), (-140, -140), (-140, 140)))
# An explosion that pushes what lies around it and hurts nobody (dunCGfakeForceBallTowerA). KnockAreaEffect moves nothing that lies still.
PUSH = '0x000E490C'


def loose_things(game, radius):
    """The placed loose things near that game's player that are not switched off: where each is, by form id."""
    refs = game.p.tool('inspect', {'kind': 'refs', 'radius': radius, 'limit': 20000}).get('refs', [])
    return {x['formId']: x['position'] for x in refs if not x['formId'].startswith('0xFF') and (x.get('base') or {}).get('formType') in LOOSE_TYPES}


def stand_by(game, form, spots):
    """That game's player to the first of these spots (x, y from the object) that holds them; None when none does.
    A spot inside a wall does not: the game puts the player back at the room's entrance."""
    for x, y in spots:
        bring_to(game, form, y, x)
        time.sleep(4)
        wanted = [game.papyrus('ObjectReference', 'GetPosition' + axis, form) + off for axis, off in (('X', x), ('Y', y))]
        stands = [game.papyrus('ObjectReference', 'GetPosition' + axis, '0x14') for axis in 'XY']
        if math.dist(wanted, stands) < 60:
            return x, y
    return None


def moved_at_once(log):
    """The lines of this part of a game's log that say many objects began to move at once."""
    return re.findall(r'WorldObject: \d+ objects began moving at once.*', log)


def go_to_laid_table(r, n, first_spots, second_spots):
    """Both players to the table of an inn with the most loose things on it, each at the first of these spots that holds them, and the wait until what lies there counts as settled.
    The inn and the thing in the middle of the table; None when no inn has such a table that both players can stand by, which the note says."""
    for g in (r.a, r.b):
        g.tough()
    for inn in INNS:
        for g in (r.a, r.b):
            g.p.console('coc ' + inn)
        r.wait_for_load()
        things = loose_things(r.a, 3000)
        tables = {form: [x for x, at in things.items() if math.dist(at, middle) < TABLE] for form, middle in things.items()}
        middle = max(tables, key=lambda form: len(tables[form]), default=None)
        if not middle or len(tables[middle]) < 8:
            continue
        stands = [stand_by(g, middle, spots) for g, spots in ((r.a, first_spots), (r.b, second_spots))]
        n.append('   %s: from the middle of the table the first player stands at %s, the second at %s' % (inn, *stands))
        if all(stands):
            break
    else:
        n.append('FAIL: no table with eight loose things found that both players can stand by')
        return None
    # Longer than an object is watched before it counts as settled.
    time.sleep(8)
    return inn, middle


def t_swept_table(r, n):
    """2026-12-27: what one player swept off a table stayed on it in the other player's game, as many objects moving at once were not sent.
    Both players stand by a laid table; a push that only the first game gets throws the things off.
    Each thing that moved there must lie within 30 units of the same place in the second game 15 s later."""
    # The second player further off: what moves next to another player's copy is left to that player's own game.
    laid = go_to_laid_table(r, n, NEXT_TO_TABLE, FAR_FROM_TABLE)
    if not laid:
        return
    inn, middle = laid
    before = [loose_things(g, 3000) for g in (r.a, r.b)]
    told = [len(g.session_log()) for g in (r.a, r.b)]
    r.a.papyrus('ObjectReference', 'PlaceAtMe', middle, [{'form': PUSH}, 1, False, False])
    time.sleep(15)
    after = [loose_things(g, 3000) for g in (r.a, r.b)]
    # Only what lay on or by the table: the inn's people kick what lies elsewhere.
    table = before[0][middle]
    moved = [form for form, at in before[0].items() if math.dist(at, table) < 200 and form in after[0] and math.dist(at, after[0][form]) > 30]
    apart = {form: round(math.dist(after[0][form], after[1][form])) if form in after[1] else 'gone' for form in moved}
    wrong = {form: far for form, far in apart.items() if far == 'gone' or far > 30}
    n.append('%s: %s, what the first player\'s game threw off the table lies the same in the second game (%d moved more than 30 units; wrong: %s)' % (
        'PASS' if len(moved) >= 5 and not wrong else 'FAIL', inn, len(moved), wrong or 'none'))
    if wrong:
        # Whether they still come together.
        time.sleep(5)
    later = [loose_things(g, 3000) for g in (r.a, r.b)] if wrong else None
    for form in wrong:
        places = [[round(x) for x in seen[form]] if form in seen else None for seen in (before[0], after[0], later[0], before[1], after[1], later[1])]
        n.append('   %s: first game from %s to %s, now %s; second game from %s to %s, now %s' % (form, *places))
    for g, start in zip((r.a, r.b), told):
        for line in moved_at_once(g.session_log()[start:]):
            n.append('   %s game: %s' % (g.label, line))


def t_table_load(r, n):
    """2026-12-27, from a review: a save loaded in the room of a swept table has its things on the table again, which this game took for a sweep and sent.
    The first game saves by a laid table, throws the things off and loads that save. In the second game none may jump back to where it lay before, and the first game must send none.
    Things that move on by themselves meanwhile are only named: a round one goes on rolling, and the inn's people kick some.
    The save is put aside by headless.ps1, as any save a test game makes."""
    laid = go_to_laid_table(r, n, NEXT_TO_TABLE, FAR_FROM_TABLE)
    if not laid:
        return
    inn, middle = laid
    r.a.p.console('save STSweptTable')
    time.sleep(10)
    before = [loose_things(g, 3000) for g in (r.a, r.b)]
    r.a.papyrus('ObjectReference', 'PlaceAtMe', middle, [{'form': PUSH}, 1, False, False])
    time.sleep(15)
    swept = loose_things(r.b, 3000)
    table = before[0][middle]
    moved = [form for form, at in before[1].items() if math.dist(at, table) < 200 and form in swept and math.dist(at, swept[form]) > 30]
    told = len(r.a.session_log())
    r.a.p.tool('game', {'action': 'load', 'name': 'STSweptTable'}, 60)
    time.sleep(5)
    r.wait_for_load()
    time.sleep(20)
    now = [loose_things(g, 3000) for g in (r.a, r.b)]
    back = [form for form in moved if form in now[1] and math.dist(now[1][form], before[1][form]) < 30]
    new_log = r.a.session_log()[told:]
    loaded = 'Finished loading, triggering visit cell' in new_log
    sent = [line for line in moved_at_once(new_log) if '; 0 of them are sent' not in line]
    n.append('%s: %s, after the first game loaded its save from before the sweep, nothing jumped back onto the table in the second game (%d swept there; back: %s; the save was loaded: %s)' % (
        'PASS' if len(moved) >= 5 and loaded and not back and not sent else 'FAIL', inn, len(moved), back or 'none', loaded))
    moved_on = {form: round(math.dist(swept[form], now[1][form])) for form in moved if form in now[1] and form not in back and math.dist(swept[form], now[1][form]) > 30}
    n.append('   moved on by themselves in the second game (units): %s' % (moved_on or 'none'))
    apart = [form for form in moved if form in now[0] and form in now[1] and math.dist(now[0][form], now[1][form]) > 30]
    n.append('   the first game has %d of them elsewhere than the second after its load' % len(apart))
    for line in re.findall(r'(?:WorldObject: \d+ objects began moving at once|WorldObject: .* is being moved here).*', new_log)[:6]:
        n.append('   first game after the load: %s' % line)


def t_blast_in_both(r, n):
    """2026-12-27, from a review: a fireball flies in both games, so both throw the same table and both send where its things come to rest.
    Both players stand about 200 units from a laid table, on different sides: nearer, only the game of the nearer player sends a thing. Both games get the push at once.
    Both games must have sent things of it, and each thing must lie within 30 units of the same place in both games 15 s later.
    The note says too how many moved again over 30 units after they had come to rest, which a player sees as a jump."""
    laid = go_to_laid_table(r, n, *ACROSS_TABLE)
    if not laid:
        return
    inn, middle = laid
    games = (r.a, r.b)
    before = [loose_things(g, 3000) for g in games]
    table = before[0][middle]
    seen = ([], [])
    told = [len(g.session_log()) for g in games]

    def push_and_watch(g, samples):
        g.papyrus('ObjectReference', 'PlaceAtMe', middle, [{'form': PUSH}, 1, False, False])
        end = time.time() + 15
        while time.time() < end:
            samples.append((time.time(), loose_things(g, 600)))
            time.sleep(0.1)
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        list(pool.map(push_and_watch, games, seen))
    after = [loose_things(g, 3000) for g in games]
    near = [form for form, at in before[0].items() if math.dist(at, table) < 200 and form in after[0] and form in after[1]]
    moved = [form for form in near if any(math.dist(before[i][form], after[i][form]) > 30 for i in (0, 1) if form in before[i])]
    apart = {form: round(math.dist(after[0][form], after[1][form])) for form in moved}
    wrong = {form: far for form, far in apart.items() if far > 30}
    # Only what this blast made each game log.
    lines = [moved_at_once(g.session_log()[start:]) for g, start in zip(games, told)]
    silent = [g.label for g, own in zip(games, lines) if not any('; 0 of them are sent' not in line for line in own)]
    n.append('%s: %s, what a blast in both games threw off the table lies the same in both (%d moved more than 30 units; wrong: %s; games that sent none of it: %s)' % (
        'PASS' if len(moved) >= 5 and not wrong and not silent else 'FAIL', inn, len(moved), wrong or 'none', ', '.join(silent) or 'none'))
    for g, samples, own in zip(games, seen, lines):
        jumps = {}
        for (_, one), (at_rest, two), (_, three) in zip(samples, samples[1:], samples[2:]):
            # At rest where the blast threw it, not where it lay before.
            for form in (x for x in moved if x in one and x in two and x in three and x in before[0] and math.dist(two[x], before[0][x]) > 30):
                if math.dist(one[form], two[form]) < 1 and math.dist(two[form], three[form]) > 30:
                    jumps[form] = (round(math.dist(two[form], three[form])), round(at_rest - samples[0][0], 1))
        n.append('   %s game: %d of %d moved again after they had come to rest (how far, and how many seconds after the push: %s); looked %.1f times a second' % (
            g.label, len(jumps), len(moved), jumps or 'none', len(samples) / 15))
        for line in own:
            n.append('   %s game: %s' % (g.label, line))


# Mistwatch's wooden door into the fort, by the rig's start: console travel does not move a connected player.
# The civil war's journal quest, the first hold and the keyword whose data says who holds it (WarState.h).
MISTWATCH_DOOR = '0x0003F562'
# A chest inside the fort, Mistwatch02.
FORT_CHEST = '0x0004496A'
WAR_QUEST, FIRST_HOLD, HOLD_OWNER_KEYWORD = '0x00029940', '0x00016770', '0x0002A456'
WORLD_KINDS = ('door-open', 'lock', 'container', 'activation', 'hold-owner', 'war-objective')


def world_lines(log, kinds):
    """The server's minute lines and its difference and miss lines for these kinds, each without its lead."""
    pattern = '|'.join(kinds)
    minutes = [line.split('Audit: ', 1)[1] for line in log.splitlines() if re.search(r'Audit: minute tick=\d+ kind=(%s) ' % pattern, line)]
    problems = [line.split('Audit: ', 1)[1][:300] for line in log.splitlines() if re.search(r'Audit: (differs|missed|refused) kind=(%s) ' % pattern, line)]
    return minutes, problems


def t_audit_world(r, n):
    """2026-12-24, the sync audit's fifth step: the doors, locks and containers of the cell both players are in, a door used, and the civil war.
    Both players go through Mistwatch's door into the fort; after 40 s the server must have compared its doors, locks and containers.
    The first player opens an inner door: the use must be seen in both games.
    What is switched off and what lies on the floor must be compared too, and the fort's chest switched off by the second game alone must be named.
    Then the war's journal quest is started in both games and the second game alone gives the first hold another owner, which the mod never sends from a game:
    with the second player a member, that must be named as differing, or put back by the leader's war, which a member's game follows every 30 s at most.
    The fort's chest must hold the same gold in both games: its pile keeps an extra list, and emptying it coin by coin once left 14 of 70 under the server's contents (2026-12-25)."""
    # A copy's use of a load door is not replayed, so each game takes its own player through.
    def cell_of(g):
        cell = g.papyrus('ObjectReference', 'GetParentCell', '0x14')
        return cell.get('editorId') if isinstance(cell, dict) else cell
    def outside(g):
        return 'Exterior' in str(cell_of(g))
    for _ in range(3):
        for g in (r.a, r.b):
            if outside(g):
                # The rig's two saves differ: in one the door is locked, and its outdoor cell's objects are never synced to a player standing in the next cell.
                g.papyrus('ObjectReference', 'Lock', MISTWATCH_DOOR, [False, False])
                time.sleep(1)
                g.papyrus('ObjectReference', 'Activate', MISTWATCH_DOOR, [{'form': '0x00000014'}, False])
                time.sleep(3)
                r.wait_for_load()
        if not outside(r.a) and not outside(r.b):
            break
        time.sleep(5)
    cells = [cell_of(g) for g in (r.a, r.b)]
    n.append('INFO: the players are in %s' % cells)
    time.sleep(10)
    _, before = server_log_from(0)
    # A minute line comes each minute; a container is compared only once both games made its contents, so it is not waited for.
    log, offset = wait_for_server(before, [minute_pattern(k) for k in ('door-open', 'lock', 'switched-off', 'ground-items')], 75)
    minutes, problems = world_lines(log, ('door-open', 'lock', 'container'))
    compared = {re.search(r'kind=([\w-]+)', line).group(1) for line in minutes if re.search(r' compared=[1-9]', line)}
    n.append('%s: the fort\'s doors, locks and containers were compared (kinds compared: %s)' % ('PASS' if {'door-open', 'lock'} <= compared else 'FAIL', ', '.join(sorted(compared)) or 'none'))
    for line in minutes:
        n.append('   minute: ' + line)
    gold = [g.papyrus('ObjectReference', 'GetItemCount', FORT_CHEST, [{'form': '0x0000000F'}]) for g in (r.a, r.b)]
    n.append('%s: the fort\'s chest holds the same gold in both games (%s and %s)' % ('PASS' if gold[0] == gold[1] and gold[0] else 'FAIL', gold[0], gold[1]))
    n.append('INFO: %d door, lock or container difference line(s) without a plant' % len(problems))
    for line in problems[:8]:
        n.append('   ' + line)

    refs = r.a.p.tool('inspect', {'kind': 'refs', 'formType': 'Door', 'radius': 0, 'limit': 200}).get('refs', [])
    # DevBench gives no teleport flag for these doors; a load door's model says Load.
    here = cell_of(r.a)
    inner = [x for x in refs if x.get('cell', {}).get('editorId') == here and 'Door' in x.get('model', '') and 'Load' not in x.get('model', '')]
    if not inner:
        n.append('NOT RUN: the door use; the first game sees no inner door here')
    else:
        r.a.papyrus('ObjectReference', 'Activate', inner[0]['formId'], [{'form': '0x00000014'}, False])
        used, offset = wait_for_server(offset, [minute_pattern('activation', 'events')], 75)
        minutes, problems = world_lines(used, ('activation',))
        seen = [line for line in minutes if re.search(r' events=[1-9]', line)]
        n.append('%s: the door use was seen in both games (%d minute line(s) with uses, %d miss or refusal line(s))' % ('PASS' if seen and not problems else 'FAIL', len(seen), len(problems)))
        for line in minutes + problems[:4]:
            n.append('   ' + line)

    minutes, _ = world_lines(log, ('switched-off', 'ground-items'))
    compared = {re.search(r'kind=([\w-]+)', line).group(1) for line in minutes if re.search(r' compared=[1-9]', line)}
    n.append('%s: what is switched off and what lies on the floor were compared (kinds compared: %s)' % ('PASS' if {'switched-off', 'ground-items'} <= compared else 'FAIL', ', '.join(sorted(compared)) or 'none'))
    for line in minutes:
        n.append('   minute: ' + line)
    # Only the leader's switches are sent: the second game, a member, switching the fort's chest off alone must be named.
    _, offset = server_log_from(0)
    r.b.papyrus('ObjectReference', 'Disable', FORT_CHEST, [False])
    switched, offset = wait_for_server(offset, [r'Audit: differs kind=switched-off'], 25)
    _, problems = world_lines(switched, ('switched-off',))
    n.append('%s: the chest the second game alone switched off was named (%d line(s))' % ('PASS' if problems else 'FAIL', len(problems)))
    for line in problems[:3]:
        n.append('   ' + line)
    r.b.papyrus('ObjectReference', 'Enable', FORT_CHEST, [False])

    for g in (r.a, r.b):
        g.papyrus('Quest', 'Start', WAR_QUEST)
    time.sleep(8)
    owner = r.b.papyrus('Location', 'GetKeywordData', FIRST_HOLD, [{'form': HOLD_OWNER_KEYWORD}])
    planted = 2.0 if owner != 2.0 else 1.0
    war_log = r.b.log_size()
    r.b.papyrus('Location', 'SetKeywordData', FIRST_HOLD, [{'form': HOLD_OWNER_KEYWORD}, planted])
    war, _ = wait_for_server(offset, [r'Audit: differs kind=hold-owner'], 25)
    minutes, problems = world_lines(war, ('hold-owner', 'war-objective'))
    named = [line for line in problems if 'kind=hold-owner' in line]
    followed = r.b.lines_since(war_log, 'following the leader.s war here')
    n.append('%s: the hold the second game alone gave another owner (%s to %s) was named (%d line(s)) or put back by the leader\'s war (%d line(s))' % (
        'PASS' if named or followed else 'FAIL', owner, planted, len(named), len(followed)))
    for line in minutes + problems[:6]:
        n.append('   ' + line)
    r.b.papyrus('Location', 'SetKeywordData', FIRST_HOLD, [{'form': HOLD_OWNER_KEYWORD}, owner if isinstance(owner, (int, float)) else 0.0])


JAGGED_CROWN, JAGGED_CROWN_ESCORT = '0x0002610B', '0x000A0E3D'


def t_audit_quests(r, n):
    """2026-12-23, the sync audit's fourth step: a quest stage set in one game must be set in the other, its stage agree, and the scene and its lines are measured.
    After the 30 s a party's games are given once they join, the first game starts the Jagged Crown at stage 100 and its escort scene (as live-quest-hold).
    The note says PASS or FAIL for the stage set seen in both games and the stage alike, and lists the scene and line results the server logged."""
    r.both_at(gap=200)
    time.sleep(32)
    _, before = server_log_from(0)
    r.a.papyrus('Quest', 'Start', JAGGED_CROWN)
    time.sleep(3)
    r.a.papyrus('Quest', 'SetCurrentStageID', JAGGED_CROWN, [100])
    time.sleep(3)
    r.a.papyrus('Scene', 'Start', JAGGED_CROWN_ESCORT)
    # A minute line is written each minute, and the one after it holds what was still being matched.
    _, counted = wait_for_server(before, [minute_pattern('quest-stage-set', 'events')], 125)
    wait_for_server(counted, [r'Audit: minute tick=\d+ '], 65)
    log, _ = server_log_from(before)
    quest = r'quest [0-9A-F]*2610B'
    missed_stage = [line.split('Audit: ', 1)[1][:260] for line in log.splitlines() if re.search(r'Audit: missed kind=quest-stage-set .*%s' % quest, line)]
    stage_diff = [line.split('Audit: ', 1)[1][:260] for line in log.splitlines() if re.search(r'Audit: differs kind=quest-stage .*%s' % quest, line)]
    stage_sets = [line for line in log.splitlines() if re.search(r'Audit: minute tick=\d+ kind=quest-stage-set .* events=[1-9]', line)]
    n.append('%s: the stage set was seen in both games (%d miss line(s); %d minute line(s) with stage sets)' % ('PASS' if stage_sets and not missed_stage else 'FAIL', len(missed_stage), len(stage_sets)))
    n.append('%s: the quest\'s stage agreed (%d difference line(s))' % ('PASS' if not stage_diff else 'FAIL', len(stage_diff)))
    for line in missed_stage + stage_diff:
        n.append('   ' + line)
    for kind in ('scene', 'line', 'quest-stage', 'quest-item'):
        for line in log.splitlines():
            if re.search(r'Audit: minute tick=\d+ kind=%s ' % kind, line):
                n.append('   minute: ' + line.split('Audit: ', 1)[1])
    problems = [line.split('Audit: ', 1)[1][:260] for line in log.splitlines() if re.search(r'Audit: (differs|missed|refused) kind=(scene|line) ', line)]
    n.append('INFO: %d scene or line difference(s), the first ones below' % len(problems))
    for line in problems[:10]:
        n.append('   ' + line)


def feet_swing(game, form, seconds):
    """How far a foot swings against the pelvis, sideways, sampled that long in that game; None when the feet could not be read.
    Walking legs read 28-75 units, a body walking on the spot too, and standing ones about 3 (live-check's feet check): the graph's Speed cannot tell."""
    def node(name):
        at = [game.papyrus('NetImmerse', 'GetNodeWorldPosition' + axis, None, [{'form': form}, name, False]) for axis in 'XY']
        return at if all(isinstance(v, (int, float)) for v in at) and any(at) else None
    offsets = {'NPC L Foot [Lft ]': [], 'NPC R Foot [Rft ]': []}
    end = time.time() + seconds
    while time.time() < end:
        pelvis = node('NPC Pelvis [Pelv]')
        for name, got in offsets.items():
            foot = node(name)
            if pelvis and foot:
                got.append((foot[0] - pelvis[0], foot[1] - pelvis[1]))
    spans = [max(math.dist(a, b) for a in got for b in got) for got in offsets.values() if len(got) >= 5]
    return max(spans) if spans else None


def graph_speed(game, form):
    """The walking speed that actor's animation is told in this game; what its owner's game reports of it, and what makes a copy walk."""
    return game.papyrus('ObjectReference', 'GetAnimationVariableFloat', form, ['Speed'])


def stands(game, form):
    """Whether that actor stands in this game: told no speed, and its feet still for 2 s."""
    swing = feet_swing(game, form, 2)
    return graph_speed(game, form) < 1 and swing is not None and swing <= 8


def keep_standing(game, form, seconds=20):
    """Restrain that game's own actor and wait until it really stands. Its AI switched off instead would freeze it mid-step, still told its walking speed, and its copies would rightly walk."""
    game.papyrus('Actor', 'SetRestrained', form, [True])
    end = time.time() + seconds
    while time.time() < end:
        if stands(game, form):
            return True
    return False


def t_rejoin_walk(r, n):
    """2026-12-20 16:29: after a reconnect an NPC walked on the spot against a wall while its owner's stood. Offline, the reconnecting game ran it and its AI began a walk; back as a copy, nothing ended it.
    The first game runs a Mistwatch bandit both saves have alive, and keeps it standing (restrained). The second drops its connection, has it run at its own player from afar, and connects again mid-run.
    A placed NPC would not do: its copy is made anew on a reconnect, with a graph that never walked. Run it in fresh games: the walk is left on.
    Its copy's legs must stand within 6 s, as its owner's do. The note says PASS or FAIL."""
    r.a.tough()
    r.b.tough()
    r.a.set_ai(False)
    r.both_at(gap=250)
    form = MISTWATCH_BANDIT
    try:
        rejoin_walk_steps(r, n, form)
    finally:
        r.a.papyrus('Actor', 'SetRestrained', form, [False])
        for g in (r.a, r.b):
            g.set_ai(True)


def rejoin_walk_steps(r, n, form):
    """t_rejoin_walk's steps, once both players stand beside each other; whatever it changes in the games, its caller puts back."""
    r.a.papyrus('ObjectReference', 'MoveTo', form, [{'form': play.PLAYER_FORM}, 0.0, 200.0, 0.0, False])
    # Moved from its post it would walk back there in its own game.
    stood = keep_standing(r.a, form)
    time.sleep(2)
    r.a.read_log()
    r.b.read_log()
    sid = next((s for s, f in reversed(list(r.a.sids.items())) if f == form), None)
    there = r.b.sids.get(sid) if sid else None
    if not there:
        n.append('NOT RUN: the first game does not run the bandit (server id %s), or the second has no copy of it' % sid)
        return
    if not stood:
        n.append('NOT RUN: the bandit does not stand in its own game')
        return
    here = r.b.p.position()
    toggle_connection(r.b, r.a)
    time.sleep(2)
    r.b.set_ai(True)
    # The copy took over being restrained from its owner's.
    r.b.papyrus('Actor', 'SetRestrained', there, [False])
    # Far enough that it is still running when the game connects again.
    r.b.p.console('player.setpos y %.0f' % (here[1] - 1800))
    time.sleep(0.5)
    walking = None
    for _ in range(3):
        r.b.papyrus('Actor', 'StartCombat', there, [{'form': play.PLAYER_FORM}])
        walking = feet_swing(r.b, there, 1.5)
        if walking is not None and walking >= 25:
            break
    if r.b.connected() or walking is None or walking < 25:
        n.append('NOT RUN: the second game was not offline with the NPC running (connected %s, feet swinging %s)' % (r.b.connected(), walking))
        if not r.b.connected():
            toggle_connection(r.b, r.a)
        return
    toggle_connection(r.b, r.a)
    r.b.set_ai(False)
    time.sleep(6)
    # The copy can come back under another id: the server's id says which it is now.
    r.a.read_log()
    r.b.read_log()
    sid = next((s for s, f in reversed(list(r.a.sids.items())) if f == form), sid)
    copy = r.b.sids.get(sid) or there
    # Read three times: a copy that only turns or slides to its owner's place swings its feet once, one that walks on the spot goes on.
    swings = [feet_swing(r.b, copy, 3) for _ in range(3)]
    copy_swing, owner_stands = None if None in swings else min(swings), stands(r.a, form)
    if copy_swing is None:
        verdict = 'NOT RUN (its feet could not be read)'
    elif not owner_stands:
        verdict = 'NOT RUN (its owner\'s did not stand)'
    else:
        verdict = 'PASS' if copy_swing <= 8 else 'FAIL'
    n.append('%s: offline the second game ran the NPC (feet swinging %.0f units); 6 s after the reconnect (connected %s) its copy %s\'s feet swing %s units, told a speed of %.0f; its owner\'s stands %s' % (
        verdict, walking, r.b.connected(), copy, ', then '.join('?' if s is None else str(round(s)) for s in swings), graph_speed(r.b, copy), owner_stands))
    for line in r.b.lines_since(0, '(CopyStride|LostStride|Takeover): .*%s' % copy[-8:].lstrip('0x').upper())[-4:]:
        n.append('   ' + line[-220:])


def head_of(game, form):
    """Where that actor's head is drawn in this game, or None when the game cannot say."""
    try:
        at = [game.papyrus('NetImmerse', 'GetNodeWorldPosition' + axis, None, [{'form': form}, 'NPC Head [Head]', False]) for axis in 'XYZ']
    except Exception:
        return None
    return at if all(isinstance(v, (int, float)) for v in at) else None


def heads_apart(r, form):
    """How far apart the two games draw that actor's head, in units, or None."""
    one, two = head_of(r.a, form), head_of(r.b, form)
    return round(math.dist(one, two)) if one and two else None


def t_held(r, n):
    """T-164: a living NPC the first game runs, held in the second player's HIGGS hand, as the first player sees it.
    The first game leads and runs Tolfdir, a reference of the save: the server leaves a placed (temporary) NPC with its owner while it lives.
    The second knocks him over in its own game and takes him with the right hand, as HIGGS's script grab takes no standing NPC.
    Its game must ask for him with the hold, get him although it does not lead, and send his bones, so that both games draw his head in one place.
    The note says PASS or FAIL for each step."""
    form = TOLFDIR
    for g in (r.a, r.b):
        g.tough()
    r.both_at(gap=150)
    offsets = {g.label: g.log_size() for g in (r.a, r.b)}
    r.a.papyrus('ObjectReference', 'MoveTo', form, [{'form': play.PLAYER_FORM}, 75.0, 120.0, 0.0, False])
    time.sleep(10)
    r.a.read_log()
    r.b.read_log()
    sid = next((s for s, f in r.a.sids.items() if f == form), None)
    copied = r.b.lines_since(offsets['second'], r'New entity remotely managed, form id: %X,' % int(form, 16))
    if not sid or not copied:
        n.append('NOT RUN: the first game does not run Tolfdir (server id %s), or the second has no copy of him (%s)' % (sid, copied[-1:]))
        return
    n.append('Tolfdir (server id %s) run by the first game; heads apart before: %s' % (sid, heads_apart(r, form)))
    r.b.papyrus('ObjectReference', 'PushActorAway', play.PLAYER_FORM, [{'form': form}, 2.0])
    time.sleep(1)
    r.b.papyrus('HiggsVR', 'GrabObject', None, [{'form': form}, False])
    held = None
    for _ in range(20):
        time.sleep(0.25)
        held = r.b.papyrus('HiggsVR', 'GetGrabbedObject', None, [False])
        if isinstance(held, dict) and int(held.get('formId', '0'), 16) == int(form, 16):
            break
    if not (isinstance(held, dict) and int(held.get('formId', '0'), 16) == int(form, 16)):
        n.append("NOT RUN: the second player's hand does not hold him (%s)" % held)
        return
    samples = []
    for _ in range(6):
        time.sleep(1)
        still = r.b.papyrus('HiggsVR', 'GetGrabbedObject', None, [False])
        samples.append((heads_apart(r, form), isinstance(still, dict)))
    n.append('while held, each second: heads apart, still held: %s' % samples)
    steps = (('second', 'its hand holds him', r"HeldActor: 1C1A1 \(.*\) is in this player's (left|right) hand"),
             ('second', 'it asks for him', r'HeldActor: NPC 1C1A1 \(server id %s\) is held here; asking for it' % sid),
             ('second', 'it gets him', r'Gained ownership of actor %s \(form 1C1A1\)' % sid),
             ('second', 'it sends his bones', r'VRBodySync: (NPC|body) 1C1A1 is (held|being moved) here, sending its bones'),
             ('first', 'it gives him up', r'Actor %s is now owned by player' % sid))
    for label, what, pattern in steps:
        game = r.a if label == 'first' else r.b
        found = game.lines_since(offsets[label], pattern)
        n.append('%s: the %s game: %s%s' % ('PASS' if found else 'FAIL', label, what, (': ' + found[0][-160:]) if found else ''))
    held_apart = [apart for apart, still in samples[2:] if still and apart is not None]
    n.append('%s: while held after the hand-over, his head is drawn at most %s units apart (wanted 40 or less)' % ('PASS' if held_apart and max(held_apart) <= 40 else 'FAIL', max(held_apart) if held_apart else None))
    r.b.papyrus('HiggsVR', 'DisableHand', None, [False])
    time.sleep(0.5)
    r.b.papyrus('HiggsVR', 'EnableHand', None, [False])
    time.sleep(6)
    n.append('6 s after letting go: heads apart %s; the second game: %s' % (heads_apart(r, form), [x[-120:] for x in r.b.lines_since(offsets['second'], r'HeldActor: 1C1A1 is out of')][-1:]))
    r.picture(r.a, 'held-after', r.a.p.position())


def t_sword_pause(r, n):
    """2026-11-15 Companions: one game sat paused in its journal while the other player drew a sword, and the paused game never showed it.
    The watcher pauses, the drawer draws, the watcher runs again: its copy of the drawer should hold the sword out."""
    r.both_at(gap=250)
    drawer, watcher = r.a, r.b

    def call(game, function, form='0x00000014'):
        return game.papyrus('Actor', function, form)

    call(drawer, 'SheatheWeapon')
    time.sleep(5)
    copy = next((c for c in watcher.copies() if c['has3d']), None)
    if not copy:
        n.append('%s has no copy of the other player' % watcher.label)
        return
    form = copy['form']
    n.append('before: %s weapon drawn %s; its copy %s in %s, drawn %s' % (drawer.label, call(drawer, 'IsWeaponDrawn'), form, watcher.label, call(watcher, 'IsWeaponDrawn', form)))
    offset = watcher.log_size()
    watcher.p.tool('menu', {'action': 'open', 'name': 'Journal Menu'})
    time.sleep(2)
    call(drawer, 'DrawWeapon')
    time.sleep(4)
    n.append('%s drew while %s sat in its journal: drawn %s' % (drawer.label, watcher.label, call(drawer, 'IsWeaponDrawn')))
    time.sleep(4)
    watcher.p.tool('menu', {'action': 'close', 'name': 'Journal Menu'})
    started = time.time()
    for at in (1, 3, 6):
        time.sleep(max(0.0, at - (time.time() - started)))
        n.append('  +%ds after the journal closed: the copy drawn %s' % (at, call(watcher, 'IsWeaponDrawn', form)))
    now = watcher.actor(form) or copy
    watcher.look_at(now['pos'])
    time.sleep(1)
    r.picture(watcher, 'sword-pause-copy', now['pos'])
    n.append('  %s log: %s' % (watcher.label, [x[-150:] for x in watcher.lines_since(offset, 'PlayerCopyWeapon|Weapon of player copy')[-6:]]))
    call(drawer, 'SheatheWeapon')


TESTS = {'walk-away': t_walk_away, 'rings': t_rings, 'swept-table': t_swept_table, 'blast-in-both': t_blast_in_both, 'table-load': t_table_load, 'spells-baseline': t_spells_baseline, 'spells': t_spells, 'respawn': t_respawn, 'corpse': t_corpse, 'drops': t_drops, 'reconnect-body': t_reconnect_body, 'door': t_door, 'npc-animation': t_npc_animation, 'brawl': t_brawl, 'sword-pause': t_sword_pause, 'copy-health': t_copy_health, 'audit': t_audit, 'audit-npcs': t_audit_npcs, 'audit-fights': t_audit_fights, 'audit-quests': t_audit_quests, 'audit-impacts': t_audit_impacts, 'audit-world': t_audit_world, 'audit-bodies': t_audit_bodies, 'audit-players': t_audit_players, 'dead-bodies': t_dead_bodies, 'cleared-room': t_cleared_room, 'puzzles': t_puzzles, 'npc-draw': t_npc_draw, 'npc-sheathe': t_npc_sheathe, 'dead-gear': t_dead_gear, 'rejoin-walk': t_rejoin_walk, 'held': t_held}


def game_ids():
    out = subprocess.run(['powershell', '-NoProfile', '-Command', "Get-Process urSovngarde -ErrorAction SilentlyContinue | Sort-Object StartTime | ForEach-Object { $_.Id }"], capture_output=True, text=True).stdout
    return [int(x) for x in out.split()]


def bring_up_second(second, travel=MISTWATCH):
    """The second game, from the main menu into the newest save and on to travel, or left where the save has it with none: whether it stands there connected."""
    keep = second.log_path
    if os.path.exists(keep):
        try:
            shutil.copyfile(keep, os.path.join(OUT, 'second-before-%s.log' % time.strftime('%H%M%S')))
            os.remove(keep)
        except OSError:
            pass
    second.offset = 0
    open(ASK_FILE, 'w').close()
    def wait(test, seconds):
        end = time.time() + seconds
        while time.time() < end:
            try:
                if test():
                    return True
            except Exception:
                pass
            time.sleep(2)
        return False
    if not wait(second.p.alive, 180):
        if os.path.exists(ANCHOR_LOG):
            with open(ANCHOR_LOG, encoding='utf-8') as f:
                log('what started the games says:', f.read())
        return False
    if not wait(lambda: 'Main Menu' in second.p.tool('menu', {'action': 'list'}).get('openMenus', []), 480):
        return False
    second.p.tool('game', {'action': 'loadLast'}, 60)
    if not wait(lambda: (second.p.alive() or {}).get('lastLifecycle') == 'postLoadGame', 240):
        return False
    time.sleep(3)
    if travel:
        second.p.console('cow ' + travel)
        time.sleep(3)
    wait(lambda: 'Loading Menu' not in second.p.tool('menu', {'action': 'list'}).get('openMenus', []), 180)
    return wait(second.connected, 90)


def start(travel=MISTWATCH):
    """Both games up, each with a body, and the scanner comparing them: (the Run, 0), or (None, the exit code) when a game is missing.
    A second game that has to be started goes on to travel, or stays where its save has it with none."""
    os.makedirs(OUT, exist_ok=True)
    a, b = Game('first', 8921, 1), Game('second', 8922, 2)
    if not a.p.alive():
        log('the first game is not up')
        return None, 5
    if not b.p.alive():
        log('bringing up the second game')
        if not bring_up_second(b, travel):
            log('the second game did not come up')
            return None, 6
    ids = game_ids()
    if len(ids) < 2:
        log('games found:', ids)
        return None, 6
    a.pid, b.pid = ids[0], ids[1]
    log('games', ids, 'connected', a.connected(), b.connected())
    if wait_answering((a, b)) is None:
        log('a game did not answer DevBench for %d s' % ANSWER_WAIT)
        return None, 5
    a.start_body()
    b.start_body()
    scanner = Scanner(a, b, os.path.join(OUT, 'findings.txt'), [])
    scanner.start()
    return Run(a, b, scanner), 0


def finish(run):
    """Stops the scanner and both bodies."""
    run.scanner.done = True
    if run.scanner.failed:
        log('the scanner could not look at times, last:', run.scanner.failed)
    for g in (run.a, run.b):
        try:
            g.body.finish()
        except Exception:
            pass


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('tests', nargs='*')
    parser.add_argument('--until', default='')
    args = parser.parse_args()
    run, code = start()
    if not run:
        return code
    a, b, scanner, shots = run.a, run.b, run.scanner, run.scanner.shots
    deadline = None
    if args.until:
        hour, minute = args.until.split(':')
        deadline = time.mktime(time.localtime()[:3] + (int(hour), int(minute), 0) + time.localtime()[6:]) + 180
    names = args.tests or list(TESTS)
    results_path = os.path.join(OUT, 'results.json')
    results = json.load(open(results_path, encoding='utf-8')) if os.path.exists(results_path) else []
    done_path = os.path.join(OUT, 'done.txt')
    done = open(done_path, encoding='utf-8').read().split() if os.path.exists(done_path) else []
    code = 0
    rounds = 0
    while True:
        rounds += 1
        for name in names:
            if deadline and time.time() > deadline:
                break
            if name in done and not args.tests and done.count(name) >= rounds:
                continue
            scanner.test = name
            notes = []
            log('=== %s, round %d' % (name, rounds))
            waited = wait_answering((a, b))
            if waited:
                notes.append('waited %d s for both games to answer first' % waited)
            started = time.time()
            _, server_from = server_log_from(0)
            error = None
            try:
                if waited is None:
                    raise TimeoutError('a game did not answer DevBench for %d s; not run' % ANSWER_WAIT)
                TESTS[name](run, notes)
            except Exception as e:
                error = '%s: %s' % (type(e).__name__, e)
            found = audit_found(server_log_from(server_from)[0])
            notes.append('the sync audit meanwhile: %s' % audit_text(found))
            notes += ['   first %s: %s' % (name_of, found[name_of][1][:260]) for name_of in sorted(found)]
            alive = {g.label: bool(g.p.alive()) for g in (a, b)}
            for line in notes:
                log('   ', line[:400])
            if error:
                log('    ERROR', error[:300])
            results.append({'test': name, 'round': rounds, 'started': time.strftime('%H:%M:%S', time.localtime(started)), 'seconds': round(time.time() - started), 'notes': notes, 'error': error, 'alive': alive,
                            'findings': [f for f in scanner.found if f['test'] == name]})
            with open(results_path, 'w', encoding='utf-8') as f:
                json.dump(results, f, indent=1)
            with open(done_path, 'a', encoding='utf-8') as f:
                f.write(name + '\n')
            done.append(name)
            while shots and run.shots_taken < 200:
                run.picture_of_finding(*shots.pop(0))
            if not alive['first']:
                log('THE FIRST GAME IS GONE during', name)
                code = 5
                break
            if not alive['second']:
                log('THE SECOND GAME IS GONE during', name)
                if not bring_up_second(b):
                    code = 6
                    break
                ids = game_ids()
                b.pid = ids[-1]
                b.start_body()
        if code or not deadline or time.time() > deadline or args.tests:
            break
    finish(run)
    log('finished, code', code)
    return code


if __name__ == '__main__':
    sys.exit(main())
