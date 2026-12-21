"""The Helgen intro of Alternate Perspective played by two real games, from the inn to the keep, with both compared all the way.

    powershell -Command "& Tools/VR/headless.ps1 up -AutoConnect -Twin -StartCell ''"
    python Tools/VR/two-games-helgen.py [--until inn|ride|axe|alduin|escape|keep] [--leader-first] [--save <save name>]

For MGO, SKYRIM_FUS_ROOT names its folder in both commands, or the logs of another list are read.
It starts in the Helgen inn before the player has slept, and the first player sleeps there as a player would, of a list with Alternate Perspective (MGO); the rig's own save in saves-rig stands there, so neither game travels first.
A second run in the same games loads that save again with --save.
The first game has to lead the party (it does when it connected first).
The second game walks out of the inn first, so it announces the carts and the quest's steps start in it; --leader-first turns that round.
Nothing is set by hand after the inn: the carts, the execution, the dragon and the escape run by the quest, and the players only walk where a player would.
While they run, the riders, the horses and the dragon are read in both games; what each game logged about them is summed up at the end.
Results: build/desync/two-games-helgen/, with results.json, findings.txt and pictures from both games.
Exit code 0: every step was reached and the checks hold, but for those named OPEN (an open item of VR_TODO.md); 1: a check failed; 2: a step was not reached; 5 or 6: a game is missing.
"""
import argparse
import importlib.util
import json
import math
import os
import re
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

spec = importlib.util.spec_from_file_location('two_games_bugs', os.path.join(HERE, 'two-games-bugs.py'))
games = importlib.util.module_from_spec(spec)
spec.loader.exec_module(games)

INTRO, ATTACK = '0x0003372B', '0x000D0593'
PLAYER = games.play.PLAYER_FORM
PLUGIN = 'AlternatePerspective.esp'
INN_DOOR, KEEP_DOOR = 0x591E, '0x00025FAE'
# The inn's bed, whose script runs the player's waking, and where it puts the player for it.
INN_BED, WAKING_PLACE, BED_SCRIPT = 0x3D5D9, 0x20A314, 'APStartIntroBedScript'
ALDUIN, LOKIR, RALOF = '0x00032DB7', '0x000654FB', '0x0002BF9E'
# The arms as both games have them, the forearm first: the bones, and what hangs on the hand and on the forearm's twist bone.
ARM_NODES = {'left': ['NPC L Forearm [LLar]', 'NPC L Hand [LHnd]', 'SHIELD', 'NPC L Finger20 [LF20]', 'NPC L Finger22 [LF22]'],
             'right': ['NPC R Forearm [RLar]', 'NPC R Hand [RHnd]', 'WEAPON', 'NPC R Finger20 [RF20]', 'NPC R Finger22 [RF22]']}
# How far a finger of the copy may be from where its owner has it, from the elbow on: a finger that came off its hand is 15 to 60 units away.
FINGER_OFF = 8.0
ARMOUR_OF_THE_BODY = 0x4
CART_HORSES = {'0x000B9DF2': 'cart horse 1', '0x000BB971': 'cart horse 2'}
RIDERS = {'0x0002BFA2': 'Hadvar', '0x000198BA': 'Tullius', '0x000198BC': 'Elenwen'}
IN_CARTS = {'0x000654F6': 'the driver', RALOF: 'Ralof', '0x000654ED': 'prisoner 1', '0x000654EE': 'prisoner 2', '0x000654EF': 'prisoner 3', '0x000654F0': 'prisoner 4'}
# The tower wall the dragon breaks, and the stage of its quest by which it has.
WALL, WALL_PIECE, WALL_BROKEN = '0x0006CF54', games.BREAKING_PIECES['0x0006CF46'], 40
KEEP_SCENES = {'0x0004E1E2': 'KeepIntroSceneB (Ralof)'}
SQUARE = (15351, -81578, 8215), (15286, -81846, 8215)
# The captain (MQ101ImperialSoldierOfficer) walks to the block on this package, to this marker; a freeze of hers on the way held the execution up (VR_TODO, "An NPC taken over while seated").
CAPTAIN, CAPTAIN_PACKAGE, CAPTAIN_MARKER = '0x000654F7', 'MQ101CaptainPatroltoMarker7', '0x00101AED'
# How long she may stand still on her way before the test moves her there, so that what comes after the execution is still tested.
CAPTAIN_STILL = 30
# The block strikes once the headsman, the captain and the first prisoner have each sat at it (its script, HeadChopBlockHookupScript); she did not in run 11.
BLOCK, BLOCK_SCRIPT, PRISONER_1 = '0x000AA7CC', 'HeadChopBlockHookupScript', '0x000654ED'
# How long the axe may take after the first prisoner is ready before the test helps, and again before it helps once more: it fell 21 s after in run 6.
BLOCK_WAIT = 45
SEATED = 3
# Where a player goes in the escape, and the stage of the dragon's quest that has to be done before the next place.
ESCAPE = [((15098, -82451, 8300), 20), ((14777, -82934, 8440), 25), ((14595, -83403, 8885), 35), ((14798, -83426, 9005), 40), ((15104, -83100, 8850), 103),
          ((16803, -83612, 9010), 120), ((16671, -82892, 8875), 130), ((18075, -81334, 8480), 155), ((17971, -80447, 8430), 160), ((18767, -79741, 8410), 164),
          ((18967, -79115, 8565), 170), ((17352, -78400, 8485), 190)]
STEPS = ['inn', 'ride', 'axe', 'alduin', 'escape', 'keep']


class Intro:
    """One run of the intro: the two games, what was measured and what did not hold."""

    def __init__(self, run):
        self.run = run
        self.pictured = set()   # the riders both games' pictures were taken of, once each
        self.captain = {}       # where the captain stood still since when, and whether her walk was judged (free_the_captain)
        self.block = {}         # when the first prisoner was ready, and how the test helped the axe since (free_the_block)
        self.results = {'started': time.strftime('%Y-%m-%d %H:%M:%S'), 'build': run.a.build(), 'steps': [], 'samples': [], 'checks': []}

    def save(self):
        with open(os.path.join(games.OUT, 'results.json'), 'w', encoding='utf-8') as f:
            json.dump(self.results, f, indent=1)

    def check(self, what, holds, detail='', open_item=''):
        """Notes whether a check holds; one that fails for an open item of VR_TODO.md is named as such and fails no run."""
        self.results['checks'].append({'check': what, 'holds': bool(holds), 'detail': str(detail), 'open item': open_item})
        games.log('%s  %s %s' % ('ok  ' if holds else 'OPEN' if open_item else 'FAIL', what, detail if holds or not open_item else '%s (%s)' % (detail, open_item)))

    def in_both(self, read):
        """What read(game) answers in the first and in the second game; None from a game that is busy loading."""
        def asked(game, _):
            try:
                return read(game)
            except OSError:
                return None
        return self.run.scanner.in_both(asked)

    def stage_done(self, quest, stage):
        return self.in_both(lambda game: game.papyrus('Quest', 'IsStageDone', quest, [stage]))

    def wait_for_stage(self, quest, stage, limit, meanwhile=None):
        """Waits until that stage is done in both games, with meanwhile() called every round: whether it came, and how long it took in each."""
        started, took = time.time(), [None, None]
        while time.time() - started < limit:
            for i, done in enumerate(self.stage_done(quest, stage)):
                if done and took[i] is None:
                    took[i] = round(time.time() - started, 1)
            if None not in took:
                break
            if meanwhile:
                meanwhile()
            time.sleep(1)
        name = 'stage %d of %s' % (stage, quest[-5:])
        self.results['steps'].append({'step': name, 'at': time.strftime('%H:%M:%S'), 'seconds in the first and the second game': took})
        games.log('%s: done after %s s (first, second game)' % (name, took))
        self.save()
        return None not in took

    def sample(self):
        """Where the horses, Lokir and the dragon are in each game, who lives, and who is on a horse."""
        def look(game):
            actors = {a['form']: a for a in game.view()['actors']}
            seen = {name: {'pos': [round(v) for v in actors[form]['pos']], 'alive': actors[form]['alive'], '3d': actors[form]['has3d']}
                    for form, name in {**CART_HORSES, LOKIR: 'Lokir', ALDUIN: 'Alduin', **RIDERS, **IN_CARTS}.items() if form in actors}
            if seen.get('Alduin', {}).get('3d'):
                seen['Alduin']['flying'] = game.papyrus('Actor', 'GetFlyingState', ALDUIN)
            for form, name in RIDERS.items():
                if seen.get(name, {}).get('3d'):
                    seen[name]['mounted'] = game.papyrus('Actor', 'IsOnMount', form)
            return seen
        first, second = self.in_both(look)
        self.results['samples'].append({'at': time.strftime('%H:%M:%S'), 'first': first, 'second': second})
        for name in RIDERS.values():
            seen = [(view or {}).get(name, {}) for view in (first, second)]
            riding = [one for one in seen if one.get('mounted')]
            if riding and name not in self.pictured:
                self.pictured.add(name)
                self.pictures('rider-' + name, riding[0]['pos'])

    def place(self, spots):
        """Each player at its spot."""
        for game, (x, y, z) in zip((self.run.a, self.run.b), spots):
            try:
                game.papyrus('ObjectReference', 'SetPosition', PLAYER, [float(x), float(y), float(z)])
            except OSError:
                pass    # a long load holds DevBench's answer

    def activate(self, game, form):
        try:
            game.papyrus('ObjectReference', 'Activate', form, [{'form': PLAYER}, False])
        except OSError:
            pass    # the loading screen behind the door holds the answer

    def through_door(self, form, order):
        """Both players through a door, the next one once the game before it stands behind it."""
        for game in order:
            before = len(re.findall('Menu closing: Loading Menu', game.session_log()))
            self.activate(game, form)
            end = time.time() + 120
            while time.time() < end and len(re.findall('Menu closing: Loading Menu', game.session_log())) == before:
                time.sleep(0.5)
        self.run.wait_for_load()

    def pictures(self, name, where):
        for game in (self.run.a, self.run.b):
            self.run.picture(game, name, where)

    def note(self, kind, what):
        """Keeps a reading of that kind for the report, with its time."""
        self.results.setdefault(kind, []).append({'at': time.strftime('%H:%M:%S'), **what})
        self.save()

    def clothes_of(self, form, name, moment):
        """What an NPC wears in both games, with a picture of it in each; the check is that both have armour on its body."""
        def look(game):
            return {'body armour': game.papyrus('Actor', 'GetWornForm', form, [ARMOUR_OF_THE_BODY]), 'worn': game.p.worn(form),
                    'pos': [game.papyrus('ObjectReference', 'GetPosition' + axis, form) for axis in 'XYZ']}
        first, second = self.in_both(look)
        self.note('clothes', {'of': name, 'moment': moment, 'first': first, 'second': second})
        for game, seen in ((self.run.a, first), (self.run.b, second)):
            if seen:
                close_up(self.run, game, '%s-%s' % (name, moment), seen['pos'], game.papyrus('ObjectReference', 'GetAngleZ', form))
        dressed = [bool(seen and seen['body armour']) for seen in (first, second)]
        self.check('%s wears body armour in both games %s' % (name, moment), all(dressed), 'first %s, second %s' % tuple(dressed))


def close_up(run, game, name, at, heading, away=130.0):
    """A picture of who stands there, from in front and from that near."""
    turn = math.radians(heading or 0.0)
    eye = (at[0] + away * math.sin(turn), at[1] + away * math.cos(turn), at[2] + 95.0)
    pitch = math.atan2(30.0, away)
    path = os.path.join(games.OUT, '%s-%s-%s.png' % (time.strftime('%H%M%S'), name, game.label))
    try:
        game.p.tool('camera', {'action': 'freecam', 'on': True})
        game.p.tool('camera', {'action': 'drive', 'x': eye[0], 'y': eye[1], 'z': eye[2], 'pitch': pitch, 'yaw': turn + math.pi})
        time.sleep(0.4)
        return game.p.shot(name, path)
    except Exception as e:
        games.log('  no picture', name, type(e).__name__)
        return None
    finally:
        try:
            game.p.tool('camera', {'action': 'freecam', 'on': False})
        except OSError:
            pass


def arms_of(game, form):
    """Where the bones of ARM_NODES are in this game."""
    return {node: [game.papyrus('NetImmerse', 'GetNodeWorldPosition' + axis, None, [{'form': form}, node, False]) for axis in 'XYZ'] for nodes in ARM_NODES.values() for node in nodes}


def look_at_hands(intro, moment):
    """The first player's arms in their own game and on their copy in the second one, with a picture of the copy; the check is that its fingers are on its hands."""
    first, second = intro.run.a, intro.run.b
    copy = next(iter(second.copies()), None)
    if not copy:
        intro.note('hands', {'moment': moment, 'copy': None})
        return
    heading = first.papyrus('ObjectReference', 'GetAngleZ', PLAYER)
    own, shown = intro.in_both(lambda game: arms_of(game, PLAYER if game is first else copy['form']))
    gaps = {}
    for forearm, *nodes in ARM_NODES.values() if own and shown else ():
        for node in nodes:
            # From the elbow on, so neither the copy's delay nor the place of its body counts.
            one, two = ([a - b for a, b in zip(arms[node], arms[forearm])] for arms in (own, shown))
            gaps[node] = round(math.dist(one, two), 1)
    intro.note('hands', {'moment': moment, 'copy': copy, 'heading': heading, 'own': own, 'shown': shown, 'gaps from the elbow': gaps})
    games.log('hands %s: gaps from the elbow on %s' % (moment, gaps))
    off = {node: gap for node, gap in gaps.items() if 'Finger' in node and gap > FINGER_OFF}
    intro.check('the fingers of the first player are on their hands in the second game %s' % moment, gaps and not off, off)
    close_up(intro.run, second, 'hands-' + moment, copy['pos'], heading, 100.0)


def load_save(intro, name):
    """The save in both games, the first one before the second."""
    for game in (intro.run.a, intro.run.b):
        try:
            game.p.tool('game', {'action': 'load', 'name': name}, 60)
        except OSError:
            pass    # a long load holds DevBench's answer
    intro.run.wait_for_load(300)


def inn(intro, args):
    """The first player's sleep in the inn's bed, as its script runs it: it puts the player at its place, plays the waking and sets the step the quest goes on from."""
    first = intro.run.a
    bed, place = (first.papyrus('Game', 'GetFormFromFile', None, [form, PLUGIN])['formId'] for form in (INN_BED, WAKING_PLACE))
    x, y, z = (first.papyrus('ObjectReference', 'GetPosition' + axis, place) for axis in 'XYZ')
    games.log('the bed is %s, its player wakes at (%.0f, %.0f, %.0f)' % (bed, x, y, z))
    first.papyrus('Quest', 'SetCurrentStageID', INTRO, [1])
    intro.place(((x, y, z), (x + 80, y + 15, z)))
    time.sleep(5)
    look_at_hands(intro, 'before-the-sleep')

    def sleep():
        try:
            first.papyrus(BED_SCRIPT, 'OnSleepStart', bed, [0.0, 0.0])
        except OSError:
            pass    # the script runs for 12 s, longer than an answer is waited for
    threading.Thread(target=sleep, daemon=True).start()
    woke = time.time()
    for after in (3, 8, 14, 24):
        time.sleep(max(0.0, woke + after - time.time()))
        look_at_hands(intro, '%d-s-after-the-sleep' % after)
    return intro.wait_for_stage(INTRO, 5, 90)


def ride(intro, args):
    """Out of the inn, and the carts' way into the town until everybody is off them."""
    door = intro.run.a.papyrus('Game', 'GetFormFromFile', None, [INN_DOOR, PLUGIN])['formId']
    order = (intro.run.a, intro.run.b) if args.leader_first else (intro.run.b, intro.run.a)
    intro.through_door(door, order)
    reached = all([intro.wait_for_stage(INTRO, stage, 240, intro.sample) for stage in (20, 30, 41, 70)])
    intro.pictures('carts-arrived', (15000, -81700, 8215))
    return reached


def free_the_captain(intro):
    """Judges the captain's walk to the block once, and moves her to her marker in both games if she stood still on the way for CAPTAIN_STILL s."""
    seen = intro.captain
    if seen.get('judged'):
        return
    try:
        package = (intro.run.a.papyrus('Actor', 'GetCurrentPackage', CAPTAIN) or {}).get('editorId')
        at = [intro.run.a.papyrus('ObjectReference', 'GetPosition' + axis, CAPTAIN) for axis in 'XYZ']
    except OSError:
        return
    if package != CAPTAIN_PACKAGE:
        if seen.get('walking'):
            intro.check('the captain reaches the block by herself', True)
            seen['judged'] = True
        return
    seen['walking'] = True
    if seen.get('at') is None or math.dist(at, seen['at']) > 20:
        seen['at'], seen['since'] = at, time.time()
        return
    if time.time() - seen['since'] < CAPTAIN_STILL:
        return
    # A graph still in a furniture's idle (animation-driven) while the game has her standing holds every move of her AI back.
    seat = intro.in_both(lambda game: (game.papyrus('Actor', 'GetSitState', CAPTAIN), game.papyrus('ObjectReference', 'GetAnimationVariableBool', CAPTAIN, ['bAnimationDriven'])))
    intro.check('the captain reaches the block by herself', False, 'she stood still at %s for %d s, (sit state, animation-driven) %s (first, second game); moved to her marker' % (
        [round(v) for v in at], CAPTAIN_STILL, seat), open_item='captain froze')
    intro.in_both(lambda game: game.papyrus('ObjectReference', 'MoveTo', CAPTAIN, [{'form': CAPTAIN_MARKER}, 0.0, 0.0, 0.0, True]))
    seen['judged'] = True


def at_the_block(game):
    """Who sits at the block in this game, the state of its script, and what the captain does."""
    headsman = next((a['form'] for a in game.view()['actors'] if a['name'] == 'Headsman' and a['alive'] and a['has3d']), None)
    try:
        state = game.papyrus(BLOCK_SCRIPT, 'GetState', BLOCK)
    except Exception as e:
        state = 'unread: %s' % str(e)[:60]
    sits = {name: game.papyrus('Actor', 'GetSitState', form) for name, form in (('headsman', headsman), ('captain', CAPTAIN), ('prisoner', PRISONER_1)) if form}
    away = game.papyrus('ObjectReference', 'GetDistance', CAPTAIN, [{'form': BLOCK}])
    return {'headsman': headsman, 'sit states': sits, 'block': state, 'captain package': (game.papyrus('Actor', 'GetCurrentPackage', CAPTAIN) or {}).get('editorId'),
            'captain animation-driven': game.papyrus('ObjectReference', 'GetAnimationVariableBool', CAPTAIN, ['bAnimationDriven']),
            'captain from the block': round(away) if isinstance(away, (int, float)) else away}


def free_the_block(intro):
    """Helps the axe in the game that runs the first prisoner once it is late: those who do not sit at the block use it, and later he dies."""
    seen = intro.block
    if not all(intro.stage_done(INTRO, 85)):
        return
    seen.setdefault('ready', time.time())
    if seen.get('killed') or time.time() - seen.get('helped', seen['ready']) < BLOCK_WAIT:
        return
    # The game that last ran one of his scene's actions runs him.
    said = [[line for line in game.session_log().split('\n') if 'is complete for %s, run here' % PRISONER_1[-5:] in line] for game in (intro.run.a, intro.run.b)]
    index = 0 if (said[0][-1:] or [''])[0] >= (said[1][-1:] or [''])[0] else 1
    game = (intro.run.a, intro.run.b)[index]
    readings = intro.in_both(at_the_block)
    if 'helped' in seen:
        intro.check('the first prisoner dies once all sit at the block', False, '%s (first, second game); killed in the %s game' % (readings, game.label), open_item='captain at the block')
        seen['killed'] = True
        try:
            game.papyrus('Actor', 'Kill', PRISONER_1)
        except OSError as e:
            games.log('the first prisoner could not be killed: %s' % e)
        return
    sits = (readings[index] or {}).get('sit states', {})
    missing = [name for name in ('headsman', 'captain') if sits.get(name) != SEATED]
    intro.check('the headsman and the captain sit at the block by themselves', not missing, '%s (first, second game); %s used it in the %s game' % (
        readings, missing, game.label), open_item='captain at the block')
    seen['helped'] = time.time()
    for name in missing:
        form = CAPTAIN if name == 'captain' else (readings[index] or {}).get('headsman')
        try:
            if form:
                game.papyrus('ObjectReference', 'Activate', BLOCK, [{'form': form}, False])
        except OSError as e:
            games.log('the %s could not use the block: %s' % (name, e))


def axe(intro, args):
    """The execution, seen from the square, until the dragon comes."""
    intro.place(SQUARE)
    def meanwhile():
        intro.sample()
        free_the_captain(intro)
        free_the_block(intro)
    reached = all([intro.wait_for_stage(INTRO, stage, 200, meanwhile) for stage in (85, 90)])
    intro.pictures('after-the-axe', (15050, -81500, 8215))
    intro.clothes_of(RALOF, 'Ralof', 'before-the-dragon')
    reached = intro.wait_for_stage(INTRO, 100, 200, intro.sample) and reached
    time.sleep(3)
    intro.clothes_of(RALOF, 'Ralof', 'as-the-dragon-comes')
    return reached


def alduin(intro, args):
    """The dragon flies in, lands on the tower and shouts, and both players wake up later in the burning town."""
    reached = all([intro.wait_for_stage(INTRO, stage, 120, intro.sample) for stage in (120, 145)])
    time.sleep(45)
    intro.run.wait_for_load()
    intro.clothes_of(RALOF, 'Ralof', 'after-the-title')
    can_both_move(intro)
    return reached


def can_both_move(intro, limit=40):
    """Whether both games gave their player's controls back: the scene that does it goes on once Ralof's line is over."""
    took, started = [None, None], time.time()
    while None in took and time.time() - started < limit:
        for i, free in enumerate(intro.in_both(lambda game: game.papyrus('Game', 'IsMovementControlsEnabled'))):
            if free and took[i] is None:
                took[i] = round(time.time() - started, 1)
        time.sleep(1)
    intro.check('both players can move again after the dragon came', None not in took, 'after %s s (first, second game)' % took)


def wall_piece(game):
    """Where the piece of the tower wall that flies off is in this game."""
    return [game.papyrus('NetImmerse', 'GetNodeWorldPosition' + axis, None, [{'form': WALL}, WALL_PIECE, False]) for axis in 'XYZ']


def escape(intro, args):
    """The way through the burning town, each place once the one before has done its stage in both games."""
    missed, whole = [], intro.in_both(wall_piece)
    for spot, stage in ESCAPE:
        end = time.time() + 60
        intro.place((spot, (spot[0] + 60, spot[1] + 60, spot[2])))
        while time.time() < end and not all(intro.stage_done(ATTACK, stage)):
            time.sleep(1)
        if not intro.wait_for_stage(ATTACK, stage, 1):
            missed.append(stage)
        if stage == WALL_BROKEN:
            # The bite comes a moment after the stage, and the piece flies for a second.
            moved, end = [], time.time() + 10
            while time.time() < end and not (moved and all(m and m > 100 for m in moved)):
                time.sleep(1)
                moved = [round(math.dist(before, now)) if before and now else None for before, now in zip(whole, intro.in_both(wall_piece))]
            intro.check('the dragon broke the tower wall in both games', all(m and m > 100 for m in moved), 'its piece moved %s units' % moved, open_item='T-323')
    games.log('escape: stages not reached: %s' % missed)
    intro.clothes_of(RALOF, 'Ralof', 'after-the-escape')
    return not missed


def keep(intro, args):
    """Into the keep with Ralof: the second game goes in first, so the first one hears of all its stages while it still loads."""
    for game in (intro.run.b, intro.run.a):
        intro.activate(game, KEEP_DOOR)
        time.sleep(2)
    intro.run.wait_for_load()
    reached = intro.wait_for_stage(INTRO, 250, 60)
    played = [set(), set()]
    end = time.time() + 45
    while time.time() < end:
        for i, names in enumerate(intro.in_both(lambda game: [name for form, name in KEEP_SCENES.items() if game.papyrus('Scene', 'IsPlaying', form)])):
            played[i] |= set(names or ())
        time.sleep(1)
    intro.check("Ralof's scene in the keep played in both games", all(played), [sorted(names) for names in played])
    intro.pictures('in-the-keep', intro.run.a.p.position())
    intro.clothes_of(RALOF, 'Ralof', 'in-the-keep')
    return reached


def check_ride(intro):
    """What the samples and both logs say of the ride."""
    samples = [s for s in intro.results['samples'] if s['first'] and s['second']]
    dead = [s['at'] for s in samples if (s['first'].get('Lokir', {}).get('alive') is False) != (s['second'].get('Lokir', {}).get('alive') is False)]
    intro.check('Lokir lives or is dead in both games alike', not dead, 'differs at %s' % dead[:5] if dead else '')
    died = {name: s['at'] for s in reversed(samples) for name in IN_CARTS.values() if False in (s['first'].get(name, {}).get('alive'), s['second'].get(name, {}).get('alive'))}
    intro.check('the driver and the prisoners live through the ride', not died, 'first seen dead: %s' % died if died else '')
    for name in RIDERS.values():
        seen = [(s['first'].get(name, {}).get('mounted'), s['second'].get(name, {}).get('mounted')) for s in samples]
        differs = sum(1 for one, two in seen if None not in (one, two) and one != two)
        intro.check('%s is on the horse in both games alike' % name, differs <= 2, '%d of %d looks differ; first %d, second %d times mounted' % (
            differs, len(seen), sum(1 for one, _ in seen if one), sum(1 for _, two in seen if two)), open_item='Mounts')
    leader = intro.run.a.session_log().split('\n')
    for form, name in CART_HORSES.items():
        stopped = [line for line in leader if 'Takeover: NPC %s was moving' % form[-5:] in line]
        intro.check('%s was not taken over on its way' % name, not stopped, stopped[:1])


def check_dragon(intro):
    """Whether the dragon moved in both games once it was there, and was never left to itself in the second one."""
    alone = [line for line in intro.run.b.session_log().split('\n') if "Actor %s: no character from the leader's game" % ALDUIN[-5:] in line]
    intro.check('Alduin was never on his own in the second game', not alone, alone[:2])
    landed = [line for line in intro.run.b.session_log().split('\n') if "DragonActionDiag: %s " % ALDUIN[-5:] in line and 'FlyStopPerchTowerVertical' in line]
    intro.check('Alduin landed on the tower in the second game as in the first', any('(taken)' in line for line in landed), landed[:1])
    for label in ('first', 'second'):
        places = [s[label]['Alduin']['pos'] for s in intro.results['samples'] if s[label] and s[label].get('Alduin', {}).get('3d')]
        furthest = max((math.dist(places[0], place) for place in places), default=0)
        intro.check('Alduin flew in the %s game' % label, furthest > 1000, 'up to %.0f units from where he appeared, seen %d times' % (furthest, len(places)))


def sum_up(intro):
    """What each game logged about deaths, claims, waiting stages and clothes, for the report."""
    interesting = re.compile(r'SpawnDeathDiag|LeaderClaim|switched on by|no character from the leader|Quest stage \d+ for|held quest stage|QuestHold|what its owner|CrashPlace|crash occurred')
    for game in (intro.run.a, intro.run.b):
        path = os.path.join(games.OUT, 'session-%s.log' % game.label)
        text = game.session_log()
        with open(path, 'w', encoding='utf-8') as f:
            f.write(text)
        lines = [line for line in text.split('\n') if interesting.search(line)]
        intro.results['log of the %s game' % game.label] = lines[:200]
        games.log('%s game: %d lines about deaths, claims and stages; its whole session in %s' % (game.label, len(lines), path))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--save', help='load this save in both games first, without .ess')
    parser.add_argument('--until', choices=STEPS, default='keep', help='the last step to play')
    parser.add_argument('--leader-first', action='store_true', help='the first game walks out of the inn before the second')
    args = parser.parse_args()

    games.OUT = os.path.join(games.ROOT, 'build', 'desync', 'two-games-helgen')
    run, code = games.start(travel=None)
    if not run:
        return code
    intro = Intro(run)
    play = {'inn': inn, 'ride': ride, 'axe': axe, 'alduin': alduin, 'escape': escape, 'keep': keep}
    missed = []
    try:
        if args.save:
            load_save(intro, args.save)
        for game in (run.a, run.b):
            game.tough()
        for step in STEPS[:STEPS.index(args.until) + 1]:
            run.scanner.test = step
            games.log('=== %s' % step)
            if not play[step](intro, args):
                missed.append(step)
            if step == 'ride':
                check_ride(intro)
            if step == 'alduin':
                check_dragon(intro)
            intro.save()
            if not run.a.p.alive() or not run.b.p.alive():
                games.log('a game is gone in step %s' % step)
                return 5
            if missed:
                break
    finally:
        sum_up(intro)
        intro.results['findings'] = run.scanner.found
        intro.save()
        games.finish(run)
    failed = [c['check'] for c in intro.results['checks'] if not c['holds'] and not c['open item']]
    games.log('rig: played %s; steps not reached: %s; checks that failed: %s' % (args.until, missed, failed))
    return 2 if missed else 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
