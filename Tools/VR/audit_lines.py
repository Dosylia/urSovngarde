"""What the server's sync audit said while a test ran: printed after every test and kept in the history, so each test also looks for what it does not ask about."""
import re

# A difference, an event one game missed, or one it refused.
_SAID = re.compile(r'Audit: (differs|missed|refused) kind=([a-z-]+) (.*)')
# A bot is no game: it tells the audit nothing of what it saw, so the server counts its silence as a miss.
# One that a game missed as well is a real one.
_MISSED_BY_A_BOT = re.compile(r"not by player \d+ 'Bot\w*'(?:, player \d+ 'Bot\w*')*(?!, player \d)")


def audit_found(text):
    """
    Count what the audit said, without the events only a bot missed.

    @param text The server's log while the test ran.
    @return How often each thing was said and its first line, by its words ("differs npc-held").
    """
    found = {}
    for line in text.splitlines():
        said = _SAID.search(line)
        if not said or _MISSED_BY_A_BOT.search(line):
            continue
        name = '%s %s' % said.group(1, 2)
        count, first = found.get(name, (0, said.group(3).strip()))
        found[name] = (count + 1, first)
    return found


def audit_text(found):
    """
    Put what the audit said on one line.

    @param found What audit_found returned.
    @return The line's words; "nothing" when it said nothing.
    """
    return ', '.join('%s %d' % (name, found[name][0]) for name in sorted(found)) or 'nothing'
