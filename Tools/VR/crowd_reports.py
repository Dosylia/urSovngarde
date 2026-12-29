"""Judges what eight bots wrote for crowd-check.py: whether they all saw the same players and the same NPCs, and who owned an NPC when."""
import math
import re

# The bots print whole units, and a player who stands still is where its last update said.
MOST_UNITS_APART = 10


def fill_in(template, number, count, values_of):
    """
    Give a bot its own copy of a script all of them share.

    @param template The script. {name} is this bot's value of that name; a line with {other_name} is repeated once for every other player, with theirs.
    @param number The bot's number, from 1.
    @param count How many bots there are.
    @param values_of A function that gives a player's values by its number, as a dict of names and values.
    @return The script to run.
    """
    lines = []
    for line in template.splitlines():
        about = [other for other in range(1, count + 1) if other != number] if '{other_' in line else [number]
        for player in about:
            filled = line
            for name, value in values_of(player).items():
                filled = filled.replace('{%s%s}' % ('' if player == number else 'other_', name), str(value))
            lines.append(filled)
    return '\n'.join(lines) + '\n'


def read_reports(log):
    """
    The "report" blocks of a bot's log.

    @param log The log's text.
    @return A list of dicts, one per block: 'me' and the list 'players' as places, and 'npcs' as a dict of server id and 'ours' or 'theirs'.
    """
    reports, players, npcs, me = [], [], {}, None
    for line in log.splitlines():
        if '[report] ' not in line:
            continue
        words = line.split('[report] ', 1)[1].split()
        if words[0] == 'player':
            players.append(tuple(float(w) for w in words[1:4]))
        elif words[0] == 'me':
            me = tuple(float(w) for w in words[1:4])
        elif words[0] == 'actor':
            npcs[words[1]] = words[5]
        elif words[0] == 'end':
            reports.append({'me': me, 'players': players, 'npcs': npcs})
            players, npcs, me = [], {}, None
    return reports


def player_faults(reports):
    """
    Where the bots disagree about the players: each must see every other one, once, where that one says it stands.

    @param reports One report of every bot, by its number.
    @return The faults in words, none when all agree.
    """
    faults = []
    for number, report in sorted(reports.items()):
        unmatched = list(report['players'])
        for other, theirs in sorted(reports.items()):
            if other == number:
                continue
            nearest = min(unmatched, key=lambda place: math.dist(place, theirs['me']), default=None)
            if nearest is None or math.dist(nearest, theirs['me']) > MOST_UNITS_APART:
                faults.append('player %d does not see player %d where they stand' % (number, other))
            else:
                unmatched.remove(nearest)
        if unmatched:
            faults.append('player %d sees %d more than there are' % (number, len(unmatched)))
    return faults


def npc_faults(reports, count):
    """
    Where the bots disagree about the NPCs: all must know the same ones, each run by exactly one of them.

    @param reports One report of every bot, by its number.
    @param count How many NPCs there must be.
    @return The faults in words, none when all agree.
    """
    faults = []
    every_npc = set().union(*(report['npcs'] for report in reports.values()))
    if len(every_npc) != count:
        faults.append('%d NPCs known, %d expected' % (len(every_npc), count))
    for npc in sorted(every_npc):
        blind = [number for number, report in sorted(reports.items()) if npc not in report['npcs']]
        if blind:
            faults.append('NPC %s is not known to player %s' % (npc, ', '.join(map(str, blind))))
        owners = [number for number, report in sorted(reports.items()) if report['npcs'].get(npc) == 'ours']
        if len(owners) != 1:
            faults.append('NPC %s is run by %d players' % (npc, len(owners)))
    return faults


def read_owners(log):
    """
    Every change of an NPC's owner a bot was told.

    @param log The bot's log.
    @return A dict of the epoch and the owner's player number.
    """
    return {int(epoch): int(owner) for owner, epoch in re.findall(r"Actor [0-9A-F]+ is now player (\d+)'s at epoch (\d+)", log)}


def handover_faults(logs, first_owner):
    """
    Whether one NPC went from player to player until one was left: at each change to one player, who had not left, and known to all who were still there.

    @param logs Every bot's log, by its number, which is its player number too.
    @param first_owner The bot that brought the NPC, and left first.
    @return The order of the owners, and the faults in words.
    """
    told = {number: read_owners(log) for number, log in logs.items()}
    order, faults = [first_owner], []
    for epoch in sorted(set().union(*told.values())):
        owners = {changes[epoch] for changes in told.values() if epoch in changes}
        if len(owners) != 1:
            faults.append('at epoch %d the players name the owners %s' % (epoch, sorted(owners)))
            continue
        owner = owners.pop()
        if owner in order:
            faults.append('at epoch %d the NPC went to player %d, who had left' % (epoch, owner))
            continue
        untold = [number for number in sorted(logs) if number not in order and epoch not in told[number]]
        if untold:
            faults.append('player %s was never told of epoch %d' % (', '.join(map(str, untold)), epoch))
        order.append(owner)
    missing = sorted(set(logs) - set(order))
    if missing:
        faults.append('the NPC never came to player %s' % ', '.join(map(str, missing)))
    return order, faults
