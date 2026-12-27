"""Writes a live script that plays at random: the player changes what they hold and how they stand, the bot plays it back,
and the client's referee judges the other player's copy all the way (live-check.py).

The same seed writes the same script, so a run that broke something can be run again.

Usage: python Tools/VR/random_play.py <seed> [rounds]
It writes Code/bot/scripts/live-random.txt; run it with: python Tools/VR/live-check.py live-random
"""
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, '..', '..', 'Code', 'bot', 'scripts', 'live-random.txt')
ROUNDS = 8

SWORD, DAGGER, BOW, FLAMES = '12EB7', '1397E', '13985', '12FCD'
# Each loadout: what it is, the player's console commands, then the bot's commands that put the same in its hands.
LOADOUTS = [
    ('a sword', ['player.additem %s 1' % SWORD, 'player.equipitem %s 1 right' % SWORD],
     ['additem %s 1' % SWORD, 'equip %s' % SWORD]),
    ('a sword and a dagger', ['player.additem %s 1' % SWORD, 'player.additem %s 1' % DAGGER, 'player.equipitem %s 1 right' % SWORD, 'player.equipitem %s 1 left' % DAGGER],
     ['additem %s 1' % SWORD, 'additem %s 1' % DAGGER, 'equip %s' % SWORD, 'equip %s left' % DAGGER]),
    ('a bow', ['player.additem %s 1' % BOW, 'player.equipitem %s' % BOW],
     ['additem %s 1' % BOW, 'equip %s bow' % BOW]),
    ('flames in both hands', ['player.addspell %s' % FLAMES, 'player.equipspell %s left' % FLAMES, 'player.equipspell %s right' % FLAMES],
     ['equip %s spell' % FLAMES, 'equip %s left spell' % FLAMES]),
    ('a sword and flames', ['player.additem %s 1' % SWORD, 'player.addspell %s' % FLAMES, 'player.equipitem %s 1 right' % SWORD, 'player.equipspell %s left' % FLAMES],
     ['additem %s 1' % SWORD, 'equip %s' % SWORD, 'equip %s left spell' % FLAMES]),
]


def stand_lines(rng):
    """
    The player holds the right hand somewhere in front, within reach, while being recorded.

    @param rng The seeded random numbers.
    @return The script lines.
    """
    across, height, ahead = rng.uniform(0.15, 0.35), rng.uniform(1.0, 1.4), rng.uniform(-0.3, -0.1)
    return ['log DO swing right %.2f %.2f %.2f %.2f 300 hold 120000' % (across, across, height, ahead), 'wait 2']


def move_lines(rng):
    """
    The player and the copy end up somewhere else before the next recording: walked, or left standing.

    @param rng The seeded random numbers.
    @return The script lines.
    """
    lines = []
    if rng.random() < 0.6:
        lines += ['log DO key %s %d' % (rng.choice('wasd'), rng.randrange(600, 2500, 100)), 'wait 3']
    return lines + ['log DO papyrus ObjectReference MoveTo 14 copy f:%d f:0 f:0 b:false' % rng.randrange(50, 110, 10), 'wait 3']


def round_lines(rng, number):
    """
    One round: a loadout taken up by both, drawn or not, recorded and played back, sometimes with the hands off height.

    @param rng The seeded random numbers.
    @param number The round, counted from 1.
    @return The script lines.
    """
    name, player, bot = rng.choice(LOADOUTS)
    drawn = rng.random() < 0.8
    lines = ['', 'log -- step: round %d, %s, %s' % (number, name, 'drawn' if drawn else 'put away')]
    lines += move_lines(rng)
    lines += ['log DO console %s' % command for command in player] + ['wait 2']
    lines += ['log DO papyrus Actor %s 14' % ('DrawWeapon' if drawn else 'SheatheWeapon'), 'wait 4']
    lines += stand_lines(rng)
    lines += bot + ['draw %s' % ('on' if drawn else 'off'), 'capture other 8', 'wait 1']
    lift = rng.choice([0, 0, 0, -20, -10, 10, 20])
    lines += ['handlift %d' % lift] if lift else []
    lines += ['log DO logmark', 'replay me %d' % rng.choice([1, 1, 2]), 'wait 2']
    lines += ['handlift 0'] if lift else []
    return lines + ['log CHECK logged VRBodySync: actor [0-9A-F]+ hands -- owner']


def write_script(seed, rounds=ROUNDS):
    """
    Make the whole script for a seed.

    @param seed The seed.
    @param rounds How many rounds it plays.
    @return The script's text.
    """
    rng = random.Random(seed)
    lines = ['# Random play, seed %d, %d rounds: written by Tools\\VR\\random_play.py, so do not edit; write it again.' % (seed, rounds),
             '# The referee judges the other player\'s copy all the way; a rule it breaks fails the run.',
             '# max runtime: 1200',
             'log live random play, seed %d' % seed,
             'waitfor connected 45',
             'expect known me',
             'waitfor known other 40',
             'wait 5',
             'log DO god on',
             'log DO papyrus ObjectReference MoveTo 14 copy f:50 f:0 f:0 b:false',
             'wait 3',
             'log REQUIRE copy 3d']
    for number in range(1, rounds + 1):
        lines += round_lines(rng, number)
    lines += ['',
              'log CHECK absent VRBodySync: actor [0-9A-F]+ has a bone the renderer cannot use',
              'log CHECK game alive',
              'log DO god off',
              'log -- the session\'s save again, so what was taken up here is not carried into the next script',
              'log DO load last',
              'log DO waitfor inworld 90',
              'wait 3',
              'log done',
              'stop']
    return '\n'.join(lines) + '\n'


def main(argv):
    """
    Write the script for the seed on the command line.

    @param argv The arguments after the program's name.
    @return 0 when written, 2 for a bad command line.
    """
    if not argv or not all(word.isdigit() for word in argv) or len(argv) > 2:
        print(__doc__)
        return 2
    seed = int(argv[0])
    rounds = int(argv[1]) if len(argv) > 1 else ROUNDS
    with open(SCRIPT, 'w', newline='\r\n', encoding='utf-8') as out:
        out.write(write_script(seed, rounds))
    print('wrote %s (seed %d, %d rounds)' % (os.path.normpath(SCRIPT), seed, rounds))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
