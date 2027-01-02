"""When a live script's checks may be asked again, and when its fixed waits may end before their time.

A check is asked at one moment, and what it asks for can come a little later on a slow run.
One that says something happened, or became so, is asked again for LATE_LIMIT seconds before it fails.
One that says nothing happened, or that watches the game for a while, is asked once: asking again would change what it means.
So is one with "at once" in front of it, for a script about how soon something comes.

add_holds keeps the bot in step with the checks:
- the bot stands still at the end of a group of checks until all of them are judged, so its next line never changes what they read;
  it is not held when the driver sleeps in front of the group and the bot's next line is a replay: those checks look at the replay while it runs;
- a fixed wait in front of checks that can come late ends once all of them hold, when they did not all hold as the wait began;
- what is so as a wait begins and no longer is after it was lost in it, and is not asked again.
A wait keeps its full length when the group behind it says that something did not happen: "game alive", "absent", a check of the bot's own (expect).
It does too when "absent" or "fewer" stands anywhere later, up to the next logmark: those watch the whole time before them, which an early end would shorten.
"""
import re

# How long a check that can come late is asked again before it fails, in seconds.
LATE_LIMIT = 8
# How long a script's checks that fail in the end are asked again, all together: a build that fails many of them still ends before the bot runs out of time.
# A check that came late and held takes nothing from it, or a script with many late ones would find its last ones asked only once.
LATE_IN_ALL = 60
# How long a group must have held before its wait ends early, in seconds.
# What happened stays so; what is so can be put back by the game or by the mod, which looks again 1 and 3 seconds after a change.
HAPPENED_HOLDS_FOR = 0.5
STATE_HOLDS_FOR = 3.5
# What the bot's lines tell live-check.py: to let it go on, to settle the wait in front of some checks, and to note which hold before a wait.
GO_ON = 'DO go on'
SETTLE = 'DO settle '
NOTE = 'DO note '
# Between the checks on one settle line.
_BETWEEN = ' ;; '
# A wait this short is left alone: most of them pace the bot's own movement.
_SHORTEST_WAIT = 3.0

# The checks that say something happened, or is now so.
# Left out on purpose:
# - health, which heals through the value asked for, and "fights none", as a short fight is the bug it looks for;
# - what the bot last reported ("told", "desync"), and everything measured over a time.
_CAN_COME_LATE = re.compile(r'''
      (?:server\ |bot\ )?logged\ | atleast\ | crowd\ \d+\ 3d | game\ inworld | menu\ (?:open|closed)\b
    | (?:copy|npc|placed)\ (?:exists|gone|3d|alive|dead|standing|mounted|unmounted|has|equipped|unequipped|righthand|lefthand|infaction|notinfaction|weapon)\b
    | (?:copy|npc|placed)\ fights\ (?!none\b)
    | ref\ \S+\ (?:3d$|open|closed|locked|unlocked|enabled|disabled|dead|near|world|cell|count|righthand|lefthand|equipped|unequipped)
    | papyrus\ .*\ is\ (?!(?:0|false|none)$) | player\ (?:cell|in|has)\ | drop\ (?:exists|gone)\b | held\ | scene\ | moved\ \S+\ atleast\ | page\ (?:shows|hides)\ ''', re.VERBOSE)
# In front of a check, in a script about how soon something comes: it is asked once, and the wait in front of it keeps its length.
AT_ONCE = 'at once '
# The checks about something that happened: it cannot become untrue again.
_HAPPENED = re.compile(r'(?:(?:server |bot )?logged|atleast) ')
# The checks that watch the game while the bot goes on with its script: the bot is not held for them.
_WATCHES_THE_BOT = re.compile(r'\b(?:gait|feet|chest on hips|steady|went)\b')
# What the driver or the game does for a time of its own: a wait that covers it keeps its full length.
_LASTS = re.compile(r'^log DO (?:look|watch|record|menu \d|sample|walk|swing|vrswing|sleep|bots|measure|hold|reach)\b')
_ASKS = re.compile(r'^log (?:CHECK|REQUIRE) (.+)$')
_FIXED_WAIT = re.compile(r'^wait (\d+(?:\.\d+)?)$')
# The checks that watch the log for the whole time since the script began, or since its last mark.
_WATCHES_THE_LOG = re.compile(r'^log (?:CHECK|REQUIRE) (?:(?:server|bot) )?(?:absent|fewer)\b')
_LOG_MARK = 'log DO logmark'
_THE_BOTS_OWN_CHECK = 'expect '
_HOLDS_THE_BOT = 'listen '
_DRIVER_SLEEPS = 'log DO sleep '
# A replay holds the bot's own script until it ends, so what is to be asked while it runs stands in front of it.
_REPLAYS = 'replay '


def can_come_late(check):
    """
    Whether a check says something that can come a little later, and so may be asked again.

    @param check The line after CHECK or REQUIRE.
    @return True when it may.
    """
    return bool(_CAN_COME_LATE.match(check))


def stays_so(check):
    """
    Whether what a check says stays so once it is, as something that happened does.

    @param check The line after CHECK or REQUIRE.
    @return True when it does.
    """
    return bool(_HAPPENED.match(check))


def holds_for(checks):
    """
    How long a group of checks must have held before its wait may end early.

    @param checks The checks.
    @return The seconds.
    """
    return HAPPENED_HOLDS_FOR if all(map(stays_so, checks)) else STATE_HOLDS_FOR


def read_note(line):
    """
    Read a note line: the checks to ask before the wait in front of them.

    @param line The line as the bot printed it, from NOTE on.
    @return The checks.
    """
    return line[len(NOTE):].split(_BETWEEN)


def read_settle(line):
    """
    Read a settle line: how long its wait is, and which checks stand behind it.

    @param line The line as the bot printed it, from SETTLE on.
    @return The seconds and the list of checks.
    """
    seconds, checks = line[len(SETTLE):].split(' ', 1)
    return float(seconds), checks.split(_BETWEEN)


def _code(line):
    """
    Take a script line without its comment; an empty text for a line the bot skips or only prints.

    @param line The line.
    @return What it does.
    """
    line = line.strip()
    return '' if line.startswith(('#', 'log --')) else line


def _checks_after(lines, index):
    """
    Find the group of checks that stands right behind a line.

    @param lines The script's lines.
    @param index The line's place.
    @return The checks of the group; empty when something else comes first.
    """
    checks = []
    for line in map(_code, lines[index + 1:]):
        asked = _ASKS.match(line)
        if asked:
            checks.append(asked.group(1).strip())
        elif line:
            break
    return checks


def _ends_a_group(lines, index):
    """
    Whether a check is the last of its group, with more of the script to come.

    @param lines The script's lines.
    @param index The check's place.
    @return True when the bot has something left to do that could change what the check reads.
    """
    if _checks_after(lines, index):
        return False
    return any(line not in ('', 'log done', 'stop') for line in map(_code, lines[index + 1:]))


def _group_before(lines, index):
    """
    Collect the checks of a group that ends at a line.

    @param lines The script's lines.
    @param index The place of the group's last check.
    @return Its checks, the last first.
    """
    checks = []
    for line in map(_code, reversed(lines[:index + 1])):
        asked = _ASKS.match(line)
        if asked:
            checks.append(asked.group(1).strip())
        elif line:
            break
    return checks


def _looks_at_a_replay(lines, index):
    """
    Whether a group of checks is meant to be asked while the replay behind it runs: the driver sleeps in front of it, for the replay to get going.

    @param lines The script's lines.
    @param index The place of the group's last check.
    @return True when it is.
    """
    behind = next((line for line in map(_code, lines[index + 1:]) if line and not line.startswith('log ')), '')
    if not behind.startswith(_REPLAYS):
        return False
    for line in map(_code, reversed(lines[:index + 1])):
        if line.startswith(_DRIVER_SLEEPS):
            return True
        if line and not line.startswith('log '):
            return False
    return False


def _covers_something_lasting(lines, index):
    """
    Whether a wait covers something that takes a time of its own, such as a recording or a held menu.

    @param lines The script's lines.
    @param index The wait's place.
    @return True when such a line stands between this wait and the one before it.
    """
    for line in map(_code, reversed(lines[:index])):
        if _LASTS.match(line):
            return True
        if _FIXED_WAIT.match(line) or line.startswith('wait until '):
            return False
    return False


def _has_the_bots_own_check(lines, index):
    """
    Whether the checks right behind a line have one of the bot's own among them, which the bot asks once.

    @param lines The script's lines.
    @param index The line's place.
    @return True when one stands there.
    """
    for line in map(_code, lines[index + 1:]):
        if line.startswith(_THE_BOTS_OWN_CHECK):
            return True
        if line and not _ASKS.match(line):
            return False
    return False


def _is_watched_later(lines, index):
    """
    Whether a check further down watches the log over the time of a line, for something that must not come.

    @param lines The script's lines.
    @param index The line's place.
    @return True when one stands before the next mark of the log.
    """
    for line in map(_code, lines[index + 1:]):
        if line == _LOG_MARK:
            return False
        if _WATCHES_THE_LOG.match(line):
            return True
    return False


def _with_its_checks(lines, index):
    """
    Say what the driver does at a fixed wait: end it early, or only note which of the checks behind it hold as it begins.

    @param lines The script's lines.
    @param index The place of a line.
    @return The line for the bot to print, or nothing when this line is no such wait.
    """
    wait = _FIXED_WAIT.match(_code(lines[index]))
    if not wait or float(wait.group(1)) < _SHORTEST_WAIT:
        return None
    checks = _checks_after(lines, index)
    must_last = _has_the_bots_own_check(lines, index) or _covers_something_lasting(lines, index) or _is_watched_later(lines, index)
    may_end_early = checks and all(map(can_come_late, checks)) and not must_last
    if may_end_early:
        return 'log %s%s %s' % (SETTLE, wait.group(1), _BETWEEN.join(checks))
    states = [check for check in checks if can_come_late(check) and not stays_so(check)]
    return 'log %s%s' % (NOTE, _BETWEEN.join(states)) if states else None


def _goes_on_meanwhile(lines, index):
    """
    Whether the bot has to go on with its script while a group of checks is judged.

    @param lines The script's lines.
    @param index The place of the group's last check.
    @return True when the checks watch what the bot does next.
    """
    return any(map(_WATCHES_THE_BOT.search, _group_before(lines, index))) or _looks_at_a_replay(lines, index)


def add_holds(script, gate):
    """
    Keep the bot in step with a script's checks (see the top of this file).

    @param script The script's text.
    @param gate The file the bot listens to until it may go on.
    @return The text the bot runs.
    """
    lines = script.splitlines()
    held = []
    for index, line in enumerate(lines):
        said = _with_its_checks(lines, index)
        if said and said.startswith('log ' + SETTLE):
            held += [said, _HOLDS_THE_BOT + gate]
        else:
            held += [said, line] if said else [line]
        if _ASKS.match(_code(line)) and _ends_a_group(lines, index) and not _goes_on_meanwhile(lines, index):
            held += ['log ' + GO_ON, _HOLDS_THE_BOT + gate]
    return '\n'.join(held) + '\n'


def name_source_lines(script, text):
    """
    Put the script's own line numbers into what the bot said: it also counts the lines that were added to it.

    @param script The text the bot runs, from add_holds and script_gate.add_gates.
    @param text What the bot said, such as "Line 41: nobody to hit".
    @return The same text, with the line as the script was written.
    """
    lines = script.splitlines()

    def as_written(match):
        before = lines[:int(match.group(1))]
        added = sum(line.startswith((_HOLDS_THE_BOT, 'log ' + NOTE)) or line == 'log ' + GO_ON for line in before)
        return 'Line %d:' % (len(before) - added)

    return re.sub(r'\bLine (\d+):', as_written, text)
