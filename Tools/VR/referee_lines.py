"""The client referee's log lines (client/Copies/CopyReferee.cpp): which copies and dead bodies it watched and which rules they broke.

A script allows a rule it breaks on purpose in its header:
    # referee allows: hands size
"unwatched" there allows a script that plays the player back to a copy that is never posed.

A script whose test is a rule itself says so, and a break of it then counts as that script's red:
    # referee proves: weapon-missing
"""
import re

_BROKE = re.compile(r'Referee: (?:copy|body) (\w+) broke ([a-z-]+): ([^\r\n]*)')
_STILL = re.compile(r'Referee: (?:copy|body) (\w+) judged at .* broken now:([a-z\- ]+)')
_WATCHING = re.compile(r'Referee: (?:watching (?:copy|body) (\w+)|(?:copy|body) (\w+) judged at)')
_ALLOWS = re.compile(r'^#\s*referee allows\s*:\s*(.*)$', re.IGNORECASE)
_PROVES = re.compile(r'^#\s*referee proves\s*:\s*(.*)$', re.IGNORECASE)
# Only a player's copy counts, not a dead body: a copy is what a played-back player leaves.
_JUDGED = re.compile(r'Referee: copy \w+ judged at (\d+) frame ends')
# About two seconds of the rig's frames: what the quicker rules need before they can break.
LEAST_FRAMES_JUDGED = 80
_PLAYS_THE_PLAYER_BACK = re.compile(r'^replay me\b', re.MULTILINE)


def breaks_in(lines):
    """
    Read the rules reported broken in these client log lines: newly broken, or still broken in a summary.

    @param lines Client log lines.
    @return Each broken rule's name with the copy and the reading of its first break.
    """
    found = {}
    for line in lines:
        match = _BROKE.search(line)
        if match:
            found.setdefault(match.group(2), (match.group(1), match.group(3).strip()))
            continue
        match = _STILL.search(line)
        if match:
            for rule in match.group(2).split():
                if rule != 'nothing':
                    found.setdefault(rule, (match.group(1), 'broken since before'))
    return found


def watched_in(lines):
    """
    Read which copies the referee judged in these client log lines.

    @param lines Client log lines.
    @return The copies' form ids.
    """
    return {match.group(1) or match.group(2) for match in map(_WATCHING.search, lines) if match}


def _rules_of_header(text, pattern):
    """
    Read the rule names a script's header lists on the lines a pattern finds.

    @param text The script's text.
    @param pattern The header line, its rules in the first group.
    @return The rule names.
    """
    rules = set()
    for line in text.splitlines():
        match = pattern.match(line.strip())
        if match:
            rules.update(name.strip(',') for name in match.group(1).split())
    return rules


def read_allowed_rules(text):
    """
    Read the rules a script's header allows to break.

    @param text The script's text.
    @return The rule names.
    """
    return _rules_of_header(text, _ALLOWS)


def read_proving_rules(text):
    """
    Read the rules a script's header says it tests.

    @param text The script's text.
    @return The rule names.
    """
    return _rules_of_header(text, _PROVES)


def nothing_judged(text, lines):
    """
    Whether a script that plays the player back to a copy left the referee nothing to judge.
    No copy was then posed long enough to be judged, so what the script checked of it proves nothing.

    @param text The script's text.
    @param lines The client log lines written while the script ran.
    @return True when the run cannot be trusted and the script does not allow "unwatched".
    """
    if not _PLAYS_THE_PLAYER_BACK.search(text) or 'unwatched' in read_allowed_rules(text):
        return False
    frames = sum(int(match.group(1)) for match in map(_JUDGED.search, lines) if match)
    return frames < LEAST_FRAMES_JUDGED
