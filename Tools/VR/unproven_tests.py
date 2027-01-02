"""Which live scripts prove nothing so far, by the history of their runs: a green list says little while such scripts stand in it.

live-check.py --unproven prints them. It needs no game.
"""
import json
import re

# How many of a script's newest runs are looked at for one that gave an answer.
NEWEST_RUNS = 4
# A run that gave an answer about the build: what was checked held, or it did not.
_ANSWERS = ('ok', 'failed', 'red', 'not red')
# A header that says the script must fail on a build without the fix.
_MUST_BE_RED = re.compile(r'^#.*--expect-fail\b', re.MULTILINE)

# What can be wrong with a script, worst first, with the words it is printed under.
NEVER_RUN = 'never run'
NEVER_OK = 'run, but never ok'
NO_ANSWER = 'no answer in its newest runs (INVALID, INCONCLUSIVE or not run)'
NEVER_RED = 'never failed where its header says it must (run it with --expect-fail on a build without its fix)'
KINDS = (NEVER_RUN, NEVER_OK, NO_ANSWER, NEVER_RED)


def read_history(path):
    """
    Read the history of the live scripts' runs.

    @param path The history file, one JSON object per line.
    @return The runs, oldest first. Lines that are no JSON are left out: a run cut off while writing leaves one.
    """
    runs = []
    with open(path, encoding='utf-8') as lines:
        for line in lines:
            try:
                runs.append(json.loads(line))
            except ValueError:
                continue
    return runs


def what_is_missing(script, verdicts):
    """
    Say what keeps a script from proving anything.

    @param script The script's text.
    @param verdicts The verdicts of its runs, oldest first.
    @return One of KINDS, or None when nothing is missing.
    """
    if not verdicts:
        return NEVER_RUN
    if 'ok' not in verdicts:
        return NEVER_OK
    if not any(verdict in _ANSWERS for verdict in verdicts[-NEWEST_RUNS:]):
        return NO_ANSWER
    if _MUST_BE_RED.search(script) and 'red' not in verdicts:
        return NEVER_RED
    return None


def unproven(scripts, runs):
    """
    Sort the scripts that prove nothing by what is missing.

    @param scripts Each script's text by its name.
    @param runs The history's runs, oldest first.
    @return Each of KINDS with the names of its scripts, in order.
    """
    verdicts = {name: [] for name in scripts}
    for run in runs:
        if run.get('script') in verdicts:
            verdicts[run['script']].append(run.get('verdict'))
    found = {kind: [] for kind in KINDS}
    for name in sorted(scripts):
        missing = what_is_missing(scripts[name], verdicts[name])
        if missing:
            found[missing].append(name)
    return found


def explain(found, how_many):
    """
    Put the scripts that prove nothing into lines to print.

    @param found Each of KINDS with the names of its scripts.
    @param how_many How many scripts were looked at.
    @return The lines.
    """
    lines = ['%d of %d live scripts prove nothing yet, or not all they should.' % (sum(map(len, found.values())), how_many)]
    for kind in KINDS:
        if found[kind]:
            lines.append('%d %s:' % (len(found[kind]), kind))
            lines += ['  ' + name for name in found[kind]]
    return lines
