"""A quest's cutscenes on two real games: each stage is set in the party leader's game, then every object near both players is compared.

    powershell -File Tools/VR/headless.ps1 up -AutoConnect -Twin
    python Tools/VR/two-games-cutscene.py <quest form or editor id> [stage ...] [--load] [--at <reference>] [--limit <seconds>] [--join-after <stage>]
    python Tools/VR/two-games-cutscene.py <quest form or editor id> --list        its stages and scenes in Skyrim.esm, no game
    python Tools/VR/two-games-cutscene.py --selftest                              planted differences, no game

With no stages given, every stage of the quest in Skyrim.esm is set in order.
--at puts both players by that reference first: a cutscene is only drawn, and only compared, near the players.
--load loads the last save in both games first: what an earlier run broke is whole again.
--join-after <stage> takes the second game offline first and connects it once that stage has run in the leader's game: does a player who joins during or after the scene see what it changed?
The first game has to lead the party (it does when it connected first): only the leader's quest stages reach the other game.
Results: build/desync/two-games-cutscene/<quest>/, with results.json, findings.txt and pictures from both games.
Exit code 0: the games agree; 1: they differ; 2: nothing was proven, as no stage ran in both games; 5 or 6: a game is missing.

Setting a stage skips what the player did to get there, so a stage can look broken only because its setup never ran.
Confirm a finding from a save made at that point before calling it a bug.
"""
import argparse
import importlib.util
import json
import os
import struct
import sys
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from pcfolders import pc_folder  # noqa: E402

spec = importlib.util.spec_from_file_location('two_games_bugs', os.path.join(HERE, 'two-games-bugs.py'))
games = importlib.util.module_from_spec(spec)
spec.loader.exec_module(games)

RESULTS = os.path.join(games.ROOT, 'build', 'desync', 'two-games-cutscene')
SCENE_START = 4     # seconds a stage has to start its scenes
JOINED = 20         # seconds a game that joined has to catch up with the party
COMPRESSED = 0x40000
STARTS_HIDDEN = 0x800
HEADER = 24         # bytes before a record's or a group's contents


def records(data, kind, groups=None):
    """The records of a kind in the plugin file's top groups of those kinds, its own by default: (form id, flags, its fields as (type, bytes))."""
    at = HEADER + struct.unpack_from('<I', data, 4)[0]
    while at < len(data):
        size, label = struct.unpack_from('<I4s', data, at + 4)
        if label in (groups or (kind,)):
            yield from group_records(data, at + HEADER, at + size, kind)
        at += size


def group_records(data, at, end, kind):
    """The records of that kind between two places of a plugin file, those in nested groups too."""
    while at < end:
        signature, size, flags, form = struct.unpack_from('<4sIII', data, at)
        if signature == b'GRUP':
            yield from group_records(data, at + HEADER, at + size, kind)
            at += size
            continue
        if signature == kind:
            contents = data[at + HEADER:at + HEADER + size]
            yield form, flags, list(fields(zlib.decompress(contents[4:]) if flags & COMPRESSED else contents))
        at += HEADER + size


def fields(contents):
    """A record's fields as (type, bytes). A field over 64 KB has its size in the XXXX field before it."""
    at, long_size = 0, None
    while at < len(contents):
        kind, size = struct.unpack_from('<4sH', contents, at)
        at += 6
        size, long_size = (long_size, None) if long_size is not None else (size, None)
        if kind == b'XXXX':
            long_size = struct.unpack_from('<I', contents, at)[0]
        else:
            yield kind, contents[at:at + size]
        at += size


def editor_id(record):
    return next((value.rstrip(b'\0').decode('latin1') for kind, value in record if kind == b'EDID'), '')


def skyrim_esm():
    with open(os.path.join(pc_folder('skyrimVR') or '', 'Data', 'Skyrim.esm'), 'rb') as f:
        return f.read()


def switched_references(data):
    """The references a script can show or hide, as the games name them: those that start hidden, and those that follow another's state."""
    return frozenset(as_form(form) for form, flags, fields_ in records(data, b'REFR', (b'CELL', b'WRLD')) if flags & STARTS_HIDDEN or any(kind == b'XESP' for kind, _ in fields_))


def find_quest(data, name):
    """A quest of Skyrim.esm by editor id or form id: {form, name, stages, scenes: {form: editor id}}, or None."""
    for form, _, record in records(data, b'QUST'):
        if name.lower() in (editor_id(record).lower(), '%x' % form):
            scenes = {scene: editor_id(fields_) for scene, _, fields_ in records(data, b'SCEN') if (b'PNAM', struct.pack('<I', form)) in fields_}
            return {'form': form, 'name': editor_id(record), 'stages': sorted({struct.unpack_from('<H', value)[0] for kind, value in record if kind == b'INDX'}), 'scenes': scenes}
    return None


def as_form(form):
    return '0x%08X' % form


def playing(run, quest):
    """The quest's scenes that play in either game, by editor id."""
    def in_game(game, _):
        return {name for form, name in quest['scenes'].items() if game.papyrus('Scene', 'IsPlaying', as_form(form))}
    first, second = run.scanner.in_both(in_game)
    return first | second


def wait_for_scenes(run, quest, limit):
    """Waits until none of the quest's scenes plays in either game: (the names seen playing, those still playing at the limit)."""
    seen, started = set(), time.time()
    time.sleep(SCENE_START)
    while True:
        now = playing(run, quest)
        seen |= now
        if not now or time.time() - started > limit:
            return sorted(seen), sorted(now)
        time.sleep(1)


def load_save(run):
    """The last save in both games."""
    for game in (run.a, run.b):
        try:
            game.p.tool('game', {'action': 'loadLast'}, 60)
        except OSError:
            pass    # a long load holds DevBench's answer
    run.wait_for_load(300)


def connect_second(run, wanted):
    """Takes the second game offline, or connects it again; the first one must stay connected.
    The scanner rests while it is offline, as each game then runs its own NPCs."""
    run.scanner.paused = not wanted
    if run.b.connected() != wanted:
        games.toggle_connection(run.b, run.a)
    end = time.time() + 60
    while run.b.connected() != wanted and time.time() < end:
        time.sleep(1)
    if run.b.connected() != wanted or not run.a.connected():
        raise SystemExit('connected: first %s, second %s; wanted the first and %s the second' % (run.a.connected(), run.b.connected(), 'also' if wanted else 'not'))


def put_players(run, reference):
    """Both players by a reference, the second a little to the side, once both games have loaded the place."""
    for game, aside in ((run.a, 0.0), (run.b, 150.0)):
        try:
            game.papyrus('ObjectReference', 'MoveTo', games.play.PLAYER_FORM, [{'form': '0x' + reference}, 250.0 + aside, 0.0, 60.0, False])
        except OSError:
            pass    # a long load holds DevBench's answer
    run.wait_for_load()


def compare(run):
    """Every object near both players in both games, with the scanner resting meanwhile: (the differences, how many were compared)."""
    resting, run.scanner.paused = run.scanner.paused, True
    try:
        return run.scanner.compare_objects()
    finally:
        run.scanner.paused = resting


def play_stage(run, quest, stage, limit, before, join=False):
    """Sets one stage in the leader's game, waits for its scenes and compares the two games, after connecting the second one with join.
    While the second game is offline nothing is compared, as the stage did not run there.
    before holds the differences there were already, as (form, what), so that a difference is blamed on the stage it came with."""
    form = as_form(quest['form'])
    run.scanner.test = 'stage %d' % stage
    result = {'stage': stage, 'reached by': 'SetCurrentStageID', 'done before': run.a.papyrus('Quest', 'IsStageDone', form, [stage])}
    try:
        run.a.papyrus('Quest', 'SetCurrentStageID', form, [stage])
    except OSError:
        pass    # what the stage runs held the answer; whether it was set is read below
    result['scenes'], result['still playing'] = wait_for_scenes(run, quest, limit)
    if join:
        connect_second(run, True)
        result['second game'] = 'joined after this stage'
        time.sleep(JOINED)
    elif not run.b.connected():
        result.update({'second game': 'offline', 'done in': [], 'compared': 0, 'differences': []})
        games.log('stage %d: the second game is offline, scenes %s, still playing %s' % (stage, result['scenes'], result['still playing']))
        return result
    result['done in'] = [label for label, done in zip(('first', 'second'), run.scanner.in_both(lambda game, _: game.papyrus('Quest', 'IsStageDone', form, [stage]))) if done]
    found, result['compared'] = compare(run)
    for difference in found:
        key = difference['form'], difference['what']
        difference['since'] = before.setdefault(key, 'stage %d' % stage)
        text = '%s %s %s: %s' % (difference['kind'], difference['name'], difference['form'], difference['text'])
        if difference['since'] == 'stage %d' % stage:
            run.scanner.write('DIFFERENCE %s' % text)
            difference['pictures'] = run.picture_of_finding('%d-%s-%s' % (stage, difference['form'][-6:], difference['what']), difference['pos'])
    for key in set(before) - {(d['form'], d['what']) for d in found}:
        run.scanner.write('the games agree again on %s of %s' % (key[1], key[0]))
        del before[key]
    result['differences'] = found
    games.log('stage %d: done in %s, scenes %s, still playing %s; %d objects compared, %d differ' % (
        stage, result['done in'], result['scenes'], result['still playing'], result['compared'], len(found)))
    return result


def selftest():
    """Planted states: each difference is found, and what is no difference is not."""
    same = {'pos': [0, 0, 0], 'hidden': False, 'open': 3, 'destroyed': 0, 'locked': False, 'piece': [0, 0, 50]}
    cases = [({}, {}, []), ({'hidden': True}, {}, ['shown']), ({'open': 1}, {}, ['open']), ({'open': 4}, {}, []), ({'open': 1}, {'open': 2}, []), ({'open': 0}, {'open': 1}, []),
             ({'destroyed': 2}, {}, ['destroyed']), ({'locked': True}, {}, ['locked']), ({'pos': [0, 0, 51]}, {}, ['pos']), ({'pos': [0, 0, 49]}, {}, []),
             ({'piece': [0, 0, -200]}, {}, ['piece']), ({'hidden': True}, {'hidden': True, 'open': 1}, [])]
    failed = 0
    for one, two, wanted in cases:
        found = sorted(games.object_differences({**same, **one}, {**same, **two}))
        failed += found != wanted
        print('%s %s against %s: %s' % ('ok  ' if found == wanted else 'FAIL', one, two, found))
    print('%d of %d' % (len(cases) - failed, len(cases)))
    return 1 if failed else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('quest', nargs='?')
    parser.add_argument('stages', nargs='*', type=int)
    parser.add_argument('--at', metavar='REFERENCE', help='put both players by this reference first, a hex form id')
    parser.add_argument('--load', action='store_true', help='load the last save in both games first')
    parser.add_argument('--join-after', metavar='STAGE', type=int, help='the second game is offline until this stage has run')
    parser.add_argument('--limit', type=float, default=90, help="seconds a stage's scenes may play")
    parser.add_argument('--list', action='store_true')
    parser.add_argument('--selftest', action='store_true')
    args = parser.parse_args()
    if args.selftest:
        return selftest()
    if not args.quest:
        parser.error('name a quest')
    data = skyrim_esm()
    quest = find_quest(data, args.quest)
    if not quest:
        parser.error('Skyrim.esm has no quest %s' % args.quest)
    stages = args.stages or quest['stages']
    if args.join_after is not None and args.join_after not in stages:
        parser.error('--join-after has to be one of the stages that are set')
    if args.list:
        print('%s %s\nstages %s\nscenes %s' % (as_form(quest['form']), quest['name'], quest['stages'], ', '.join('%X %s' % scene for scene in sorted(quest['scenes'].items()))))
        return 0

    games.OUT = os.path.join(RESULTS, quest['name'])
    run, code = games.start()
    if not run:
        return code
    run.scanner.switched = switched_references(data)
    results = {'quest': quest['name'], 'started': time.strftime('%Y-%m-%d %H:%M:%S'), 'build': run.a.build(), 'stages': []}
    try:
        if args.load:
            load_save(run)
        for game in (run.a, run.b):
            game.tough()
        if args.at:
            put_players(run, args.at)
        connect_second(run, args.join_after is None)
        found, compared = compare(run)
        before = {(d['form'], d['what']): 'before the first stage' for d in found}
        results['before'] = {'compared': compared, 'differences': found}
        games.log('%s: before the first stage %d objects compared, %d differ' % (quest['name'], compared, len(found)))
        for stage in stages:
            results['stages'].append(play_stage(run, quest, stage, args.limit, before, join=stage == args.join_after))
            with open(os.path.join(games.OUT, 'results.json'), 'w', encoding='utf-8') as f:
                json.dump(results, f, indent=1)
            if not run.a.p.alive() or not run.b.p.alive():
                games.log('a game is gone after stage %d' % stage)
                return 5
    finally:
        games.finish(run)
    both = [r for r in results['stages'] if len(r['done in']) == 2 and r['compared']]
    differing = [r['stage'] for r in both if any(d['since'] == 'stage %d' % r['stage'] for d in r['differences'])]
    games.log('rig: the games agree after %d of %d stages that ran in both; they differ from stages %s' % (len(both) - len(differing), len(both), differing))
    return 2 if not both else 1 if differing else 0


if __name__ == '__main__':
    sys.exit(main())
