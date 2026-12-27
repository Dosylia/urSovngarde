"""Waiting for a result instead of the clock: a live script's "wait until <seconds> <check>" line.

The bot cannot ask the game anything, so the line becomes two: one tells live-check.py what to wait for,
and one holds the bot until live-check writes to the gate file (the bot's own "listen" command).
"""
import re

GATE_FILE = 'live-gate.txt'
_WAIT_UNTIL = re.compile(r'^wait until (\d+) (\S.*?)\s*$')


def add_gates(script):
    """
    Turn each "wait until" line into the lines the bot can run.

    @param script The script's text.
    @return The text the bot runs.
    """
    lines = []
    for line in script.splitlines():
        match = _WAIT_UNTIL.match(line)
        if match:
            lines += ['log DO until %s %s' % match.groups(), 'listen %s' % GATE_FILE]
        else:
            lines.append(line)
    return '\n'.join(lines) + '\n'
