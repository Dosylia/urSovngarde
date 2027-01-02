"""How a run of live scripts is split into game sessions, when a script may end early, and when it is run a second time.

The game grows with every area it loads (run-live.ps1), so a session ends after enough loads, not after enough scripts.
"""
import re

# The most area loads one game session takes: half of what six travelling scripts, two loads each, made it take.
MOST_LOADS = 6
# The most scripts in one session, loads or not: a freeze or crash costs the rest of its session.
MOST_SCRIPTS = 20
# A live script line that makes the player's game load an area: a save load, or console travel.
_LOADS_AN_AREA = re.compile(r'^\s*log DO (?:load\b|console (?:coc|cow|player\.moveto)\b)', re.MULTILINE | re.IGNORECASE)
# A script header saying the script ends with the player away from the rig's start ("It leaves the player in Helgen's keep").
_LEAVES_THE_PLAYER_AWAY = re.compile(r'^#\s*(?:It\s+)?leaves the player (?:in|inside|on|at)\b', re.MULTILINE | re.IGNORECASE)
# A live script line that takes the player somewhere else: a save load, console travel, or the player's Papyrus MoveTo to a placed reference.
# A MoveTo next to the bot's copy or a few steps from the player is no trip.
_MOVES_THE_PLAYER = re.compile(r'^\s*log DO (?:load\b|console (?:coc|cow|player\.moveto)\b|papyrus ObjectReference MoveTo 14 (?!14\b)[0-9A-F]+\b).*$', re.MULTILINE | re.IGNORECASE)
# A move back to the rig's start at Mistwatch, where headless.ps1 up puts the player: to its marker 4AFD9, to an object that lies there
# (the plates 92CFD and 92D04, the bottle 92CFE), or travel to its cell.
_BACK_TO_THE_START = re.compile(r'log DO (?:(?:papyrus ObjectReference MoveTo 14|console player\.moveto) (?:4AFD9|92CFD|92CFE|92D04)\b|console cow Tamriel 34 -9\s*$)', re.IGNORECASE)
# A script header saying the script needs a game nothing ran in before ("run this in a fresh game", "after a fresh `headless.ps1 up`").
_NEEDS_A_FRESH_GAME = re.compile(r'^#.*\bfresh (?:game|start|`?headless\.ps1 up)', re.MULTILINE | re.IGNORECASE)
# The verdicts a second run can tell apart from chance.
# An INVALID run is not one: of 110 repeated on the rig, 100 were INVALID again.
_WORTH_A_SECOND_RUN = ('failed', 'inconclusive', 'not run')
# A script header asking for a second run after an INVALID one, as its moment comes by chance ("second run when INVALID: ...").
_SECOND_RUN_WHEN_INVALID = re.compile(r'^#\s*second run when INVALID\b', re.MULTILINE)
# The bot's own commands that change nothing lasting in the game, or nothing that outlasts the bot.
_BOT_LEAVES_NOTHING = frozenset((
    'additem', 'capture', 'cast', 'cell', 'claim', 'collect', 'disconnect', 'draw', 'equip', 'expect', 'handtargets', 'health', 'hit', 'holdpose', 'infront', 'listen',
    'npc', 'npchealth', 'npcidle', 'npclife', 'npcmove', 'ownership', 'party', 'reconnect', 'record', 'release', 'replay', 'report', 'stay', 'teleport', 'unequip',
    'wait', 'waitfor', 'walk', 'waypoint'))
# The game's actions that leave nothing for a script's later lines to undo: they pass by themselves, or live-check.py undoes them
# (the player's place, god mode, combat AI, an actor of "DO place"). One kept as "placed" may be the game's own, so it is not among them.
_GAME_LEAVES_NOTHING = re.compile(
    r'(?!.* as placed$)DO (?:(?:god|combat) (?:on|off)|(?:go on|logmark|look|mark|note|record|sample|settle|sleep|swing|vrswing|until|waitfor|watch)\b|place [0-9A-F]+$'
    r'|console (?:coc|cow|player\.(?:additem|moveto|removeitem|stopcombat))\b'
    r'|papyrus (?:ObjectReference MoveTo 14\b|Actor SheatheWeapon 14\b|\S+ (?:Get|Is)\w+ ))', re.IGNORECASE)
_F6 = 'DO f6'


def area_loads(script):
    """
    How many times a live script makes the player's game load an area.

    @param script The script's text.
    @return The count.
    """
    return len(_LOADS_AN_AREA.findall(script))


def leaves_the_player_away(script):
    """
    Whether a live script ends with the player away from the rig's start: its header says so, or its last move of the player is not back there.
    A save load counts as away: up loads the save and then moves the player to the start.
    The scripts after it look for the player at the start (a bot looks in Tamriel), so its session ends with it.

    @param script The script's text.
    @return True when it leaves the player away.
    """
    if _LEAVES_THE_PLAYER_AWAY.search(script):
        return True
    moves = _MOVES_THE_PLAYER.findall(script)
    return bool(moves) and not _BACK_TO_THE_START.search(moves[-1])


def needs_a_fresh_game(script):
    """
    Whether a live script's header says it needs a game no other script ran in, as when an earlier one keeps the NPC it takes.

    @param script The script's text.
    @return True when it needs a fresh game.
    """
    return bool(_NEEDS_A_FRESH_GAME.search(script))


def split_into_sessions(names, loads_of, ends_session=(), starts_session=(), most_loads=MOST_LOADS, most_scripts=MOST_SCRIPTS):
    """
    Split scripts into game sessions, keeping their order: scripts depend on where the one before left the player.

    @param names The scripts, in the order they run.
    @param loads_of The area loads of each script, by name.
    @param ends_session The scripts that leave the player away from the rig's start: each is the last of its session.
    @param starts_session The scripts that need a fresh game: each is the first of its session.
    @param most_loads The most loads one session takes; a single script with more has a session of its own.
    @param most_scripts The most scripts one session takes.
    @return The sessions, each a list of names.
    """
    sessions, session, loads = [], [], 0
    for name in names:
        if session and (name in starts_session or len(session) >= most_scripts or loads + loads_of[name] > most_loads):
            sessions.append(session)
            session, loads = [], 0
        session.append(name)
        loads += loads_of[name]
        if name in ends_session:
            sessions.append(session)
            session, loads = [], 0
    if session:
        sessions.append(session)
    return sessions


def can_end_at_require(script, number):
    """
    Whether a live script may end at a REQUIRE line that did not hold, though the lines after it then undo nothing.

    @param script The script's text.
    @param number Which of its REQUIRE lines it is, counted from 1.
    @return True when what the script did before that line leaves nothing to undo; F6 pressed twice leaves the game connected.
    """
    presses = 0
    for line in script.splitlines():
        line = line.strip()
        if line.startswith('log REQUIRE '):
            number -= 1
            if number == 0:
                return presses % 2 == 0
        elif line.startswith('log DO '):
            action = line[len('log '):]
            if action == _F6:
                presses += 1
            elif not _GAME_LEAVES_NOTHING.match(action):
                return False
        elif line and not line.startswith(('#', 'log ')) and line.split()[0] not in _BOT_LEAVES_NOTHING:
            return False
    return False


def comes_by_chance(script):
    """
    Whether a live script's header asks for a second run after an INVALID one.

    @param script The script's text.
    @return True when it does.
    """
    return bool(_SECOND_RUN_WHEN_INVALID.search(script))


def needs_second_run(kind, expect_fail, known_red, crashed, by_chance=False):
    """
    Whether a script's first run is to be repeated, to tell a real result from a chance one.

    @param kind The first run's verdict.
    @param expect_fail True for a red run on a build without the fix, which is run once.
    @param known_red True for a script that fails on purpose for an open ticket.
    @param crashed True when the game crashed: there is nothing left to run it in.
    @param by_chance True for a script that asks for a second run after an INVALID one (comes_by_chance).
    @return True when it is run again.
    """
    return (kind in _WORTH_A_SECOND_RUN or (by_chance and kind == 'invalid')) and not (expect_fail or known_red or crashed)


def after_second_run(first_kind, first_note, second_kind, second_note):
    """
    What two runs of one script prove together. A script that passed only after it failed is not a pass; an INVALID first run proves nothing, so the second stands.

    @param first_kind The first run's verdict.
    @param first_note What the first run said.
    @param second_kind The second run's verdict.
    @param second_note What the second run said.
    @return The verdict and the note for the table.
    """
    if second_kind == 'ok' and first_kind == 'invalid':
        return 'ok', 'ok (second run; the first: %s)' % first_note
    if second_kind == 'ok':
        return 'unreliable', 'UNRELIABLE: ok only the second time; the first: %s' % first_note
    return second_kind, '%s (the first run too: %s)' % (second_note, first_note)
