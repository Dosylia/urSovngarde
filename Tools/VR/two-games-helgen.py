"""The Helgen intro of Alternate Perspective played by two real games, from the inn to the keep, with both compared all the way.

    powershell -Command "& Tools/VR/headless.ps1 up -AutoConnect -Twin -StartCell ''"
    python Tools/VR/two-games-helgen.py [--until inn|ride|axe|alduin|escape|keep] [--leader-first] [--save <save name>]

For MGO, SKYRIM_FUS_ROOT names its folder in both commands, or the logs of another list are read.
It starts in the Helgen inn before the player has slept, of a list with Alternate Perspective (MGO); the rig's own save in saves-rig stands there, so neither game travels first.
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
ALDUIN, LOKIR = '0x00032DB7', '0x000654FB'
CART_HORSES = {'0x000B9DF2': 'cart horse 1', '0x000BB971': 'cart horse 2'}
RIDERS = {'0x0002BFA2': 'Hadvar', '0x000198BA': 'Tullius', '0x000198BC': 'Elenwen'}
IN_CARTS = {'0x000654F6': 'the driver', '0x0002BF9E': 'Ralof', '0x000654ED': 'prisoner 1', '0x000654EE': 'prisoner 2', '0x000654EF': 'prisoner 3', '0x000654F0': 'prisoner 4'}
# The tower wall the dragon breaks, and the stage of its quest by which it has.
WALL, WALL_PIECE, WALL_BROKEN = '0x0006CF54', games.BREAKING_PIECES['0x0006CF46'], 40
KEEP_SCENES = {'0x0004E1E2': 'KeepIntroSceneB (Ralof)'}
SQUARE = (15351, -81578, 8215), (15286, -81846, 8215)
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


def load_save(intro, name):
    """The save in both games, the first one before the second."""
    for game in (intro.run.a, intro.run.b):
        try:
            game.p.tool('game', {'action': 'load', 'name': name}, 60)
        except OSError:
            pass    # a long load holds DevBench's answer
    intro.run.wait_for_load(300)


def inn(intro, args):
    """The step the player's sleep in the inn sets; the quest goes on by itself from there."""
    for stage in (1, 3):
        intro.run.a.papyrus('Quest', 'SetCurrentStageID', INTRO, [stage])
        time.sleep(3)
    return intro.wait_for_stage(INTRO, 5, 90)


def ride(intro, args):
    """Out of the inn, and the carts' way into the town until everybody is off them."""
    door = intro.run.a.papyrus('Game', 'GetFormFromFile', None, [INN_DOOR, PLUGIN])['formId']
    order = (intro.run.a, intro.run.b) if args.leader_first else (intro.run.b, intro.run.a)
    intro.through_door(door, order)
    reached = all([intro.wait_for_stage(INTRO, stage, 240, intro.sample) for stage in (20, 30, 41, 70)])
    intro.pictures('carts-arrived', (15000, -81700, 8215))
    return reached


def axe(intro, args):
    """The execution, seen from the square, until the dragon comes."""
    intro.place(SQUARE)
    reached = all([intro.wait_for_stage(INTRO, stage, 200, intro.sample) for stage in (85, 90)])
    intro.pictures('after-the-axe', (15050, -81500, 8215))
    return intro.wait_for_stage(INTRO, 100, 200, intro.sample) and reached


def alduin(intro, args):
    """The dragon flies in, lands on the tower and shouts, and both players wake up later in the burning town."""
    reached = all([intro.wait_for_stage(INTRO, stage, 120, intro.sample) for stage in (120, 145)])
    time.sleep(45)
    intro.run.wait_for_load()
    return reached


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
            intro.check('the dragon broke the tower wall in both games', all(m and m > 100 for m in moved), 'its piece moved %s units' % moved)
    games.log('escape: stages not reached: %s' % missed)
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
