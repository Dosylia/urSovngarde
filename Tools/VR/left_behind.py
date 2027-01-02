"""The characters a live script's bot leaves in the player's game: which ones, read from the client's log.

When a bot leaves, the server hands the NPCs it brought to the player's game, which then runs them next to the player.
A bear left by one script attacked the NPC and the player of the scripts after it, and their checks failed for it.
"""
import re

# This game took over an actor made while it ran (FF...): on the rig only a bot's NPC is one it was not running already.
_TAKEN_OVER = re.compile(r'Gained ownership of actor [0-9A-F]+ \(form (FF[0-9A-F]{6})\)')
# An actor made here for another game's one, with its name.
_MADE = re.compile(r'Spawn Actor: (FF[0-9A-F]{6}), and NPC (.*?)\s*$')
# An actor this game's mod took away: the game gives its id to the next one it makes.
_TAKEN_AWAY = re.compile(r'(?:Deleted actor |Temporary Remote Deleted )(FF[0-9A-F]{6})')


def left_behind(lines, since=0):
    """
    List the characters the game took over from a bot and still has.

    @param lines The client's log lines of this session.
    @param since The line to look from: those taken over before it were dealt with.
    @return Their form ids with the name each was made under, in the order they were taken; the game can have given the id to another since, so the name is to be compared.
    """
    names, left = {}, {}
    for index, line in enumerate(lines):
        made, taken_over, taken_away = _MADE.search(line), _TAKEN_OVER.search(line), _TAKEN_AWAY.search(line)
        if made:
            names[made.group(1)] = made.group(2)
            left.pop(made.group(1), None)
        elif taken_over and index >= since and taken_over.group(1) in names:
            left[taken_over.group(1)] = names[taken_over.group(1)]
        elif taken_away:
            left.pop(taken_away.group(1), None)
    return left
