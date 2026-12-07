"""Which tickets a live script proves, and a hash of what it does.

A script names its tickets in its header:
    # ticket: T-270            the script proves that ticket's fix (several may be named, with commas or spaces)
    # known red: T-291         the script fails on purpose until that ticket is fixed
live-check.py writes them into each history row, so the hub can link a test to its ticket without anyone remembering.
The code hash leaves out comment and blank lines, so adding a header or rewording a comment is not a changed test.
"""
import hashlib
import re

_TICKET = re.compile(r'T-\d+')
_HEADER = re.compile(r'^#\s*(ticket|known red)\s*:\s*(.*)$', re.IGNORECASE)


def read_ticket_header(text):
    """
    Read the tickets a script names in its comment lines.

    @param text The script's text.
    @return (tickets it proves, tickets it is known red for), each in the order first named, without repeats.
    """
    tickets, known_red = [], []
    for line in text.splitlines():
        match = _HEADER.match(line.strip())
        if not match:
            continue
        target = known_red if match.group(1).lower() == 'known red' else tickets
        for ticket in _TICKET.findall(match.group(2)):
            if ticket not in target:
                target.append(ticket)
    return tickets, known_red


def code_hash(data):
    """
    Hash what a script does: its lines without comments and blank lines, with line endings evened out.

    @param data The script's bytes.
    @return The first 12 hex digits of the SHA-1 of its command lines.
    """
    lines = data.decode('utf-8', errors='replace').replace('\r\n', '\n').split('\n')
    commands = [line.rstrip() for line in lines if line.strip() and not line.lstrip().startswith('#')]
    return hashlib.sha1('\n'.join(commands).encode('utf-8')).hexdigest()[:12]


def merge_tickets(header_tickets, flag_tickets):
    """
    Join the tickets a script's header names with those given by --ticket on the command line.

    @param header_tickets The tickets from the header.
    @param flag_tickets The tickets from --ticket.
    @return (tickets, where they came from: "header", "flag", "both" or None when there are none).
    """
    joined = list(header_tickets) + [t for t in flag_tickets if t not in header_tickets]
    if header_tickets and flag_tickets:
        source = 'both'
    elif header_tickets:
        source = 'header'
    elif flag_tickets:
        source = 'flag'
    else:
        source = None
    return joined, source
