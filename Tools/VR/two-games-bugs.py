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

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import play  # noqa: E402
from pcfolders import client_dir, fus_root  # noqa: E402

ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
OUT = os.path.join(ROOT, 'build', 'desync', 'two-games-bugs')
LOGS = next((p for p in (os.path.join(client_dir(fus_root()), 'logs'), r'C:\Fus\tools\urSovngarde\logs', r'E:\FUS\tools\Skyrim Together VR\logs') if os.path.isdir(p)), None)
ASK_FILE = os.path.join(tempfile.gettempdir(), 'two-games-second')
SESSION_START = 'Skyrim Together client, build'
ANCHOR_LOG = os.path.join(tempfile.gettempdir(), 'two-games-anchor.log')
OLD_ORC, BANDIT_MELEE, BANDIT_TANK, MAGE = '62128', 'F62D7', 'F62D9', '753CB'
# Tolfdir, a reference of the save (not a base to place), who stands in the College when not moved: a game keeps the same actor for him across a reconnect.
TOLFDIR = '0x0001C1A1'
# Mirabelle Ervine, another such reference standing in the College in both modlists' saves; Ralof sits in his cart until the Helgen intro and cannot be moved.
MIRABELLE = '0x0001C1B9'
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
            time.sleep(1.0)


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
    form = r.a.spawn(MAGE)
    time.sleep(8)
    r.a.read_log()
    r.b.read_log()
    sid = next((s for s, f in r.a.sids.items() if f == form), None) if form else None
    there = r.b.sids.get(sid) if sid else None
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


def t_rejoin_walk(r, n):
    """2026-12-20 16:29: after a reconnect an NPC walked on the spot against a wall while its owner's stood. Offline, the reconnecting game ran it and its AI began a walk; back as a copy, nothing ended it.
    The first game runs Mirabelle Ervine, a reference of the save, and keeps her standing (its AI off); the second drops its connection, walks her by its own AI, and connects again mid-walk.
    A placed NPC would not do: its copy is made anew on a reconnect, with a graph that never walked. Run it in fresh games: the walk is left on.
    Its copy's legs must stand within 10 s, as its owner's do. The note says PASS or FAIL."""
    r.a.tough()
    r.b.tough()
    r.a.set_ai(False)
    r.b.set_ai(True)
    r.both_at(gap=250)
    form = MIRABELLE
    r.a.papyrus('ObjectReference', 'MoveTo', form, [{'form': play.PLAYER_FORM}, 0.0, 200.0, 0.0, False])
    time.sleep(10)
    r.a.read_log()
    r.b.read_log()
    sid = next((s for s, f in r.a.sids.items() if f == form), None)
    there = r.b.sids.get(sid) if sid else None
    if not there:
        n.append('NOT RUN: the first game does not run Mirabelle Ervine (server id %s), or the second has no copy of her' % sid)
        r.a.set_ai(True)
        return
    toggle_connection(r.b, r.a)
    time.sleep(5)
    r.b.papyrus('Actor', 'KeepOffsetFromActor', there, [{'form': play.PLAYER_FORM}, 0.0, -1500.0, 0.0, 0.0, 0.0, 0.0, 150.0, 75.0])
    walking = feet_swing(r.b, there, 3)
    if not r.b.connected() and walking is not None and walking >= 25:
        toggle_connection(r.b, r.a)
        time.sleep(15)
        # The copy can come back under another id: the server's id says which it is now.
        r.b.read_log()
        copy = r.b.sids.get(sid) or there
        copy_swing, owner_swing = feet_swing(r.b, copy, 6), feet_swing(r.a, form, 4)
        verdict = 'NOT RUN (its feet could not be read)' if copy_swing is None else 'PASS' if copy_swing <= 8 else 'FAIL'
        n.append('%s: offline the second game walked the NPC (feet swinging %.0f units); after the reconnect (connected %s) its copy %s\'s feet swing %s units, its owner\'s %s' % (
            verdict, walking, r.b.connected(), copy, None if copy_swing is None else round(copy_swing), None if owner_swing is None else round(owner_swing)))
    else:
        n.append('NOT RUN: the second game was not offline with the NPC walking (connected %s, feet swinging %s)' % (r.b.connected(), walking))
        if not r.b.connected():
            toggle_connection(r.b, r.a)
            time.sleep(15)
    r.a.set_ai(True)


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


TESTS = {'walk-away': t_walk_away, 'spells-baseline': t_spells_baseline, 'spells': t_spells, 'respawn': t_respawn, 'corpse': t_corpse, 'drops': t_drops, 'reconnect-body': t_reconnect_body, 'door': t_door, 'npc-animation': t_npc_animation, 'brawl': t_brawl, 'sword-pause': t_sword_pause, 'copy-health': t_copy_health, 'rejoin-walk': t_rejoin_walk, 'held': t_held}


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
            error = None
            try:
                if waited is None:
                    raise TimeoutError('a game did not answer DevBench for %d s; not run' % ANSWER_WAIT)
                TESTS[name](run, notes)
            except Exception as e:
                error = '%s: %s' % (type(e).__name__, e)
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
