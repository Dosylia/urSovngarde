"""The players beside a live script's own bot (live-check.py's "DO bots"), so that one real game meets a full server."""
import os
import re

import bot_server
import crowd_reports

# They stand in rows in front of the player, near enough to be drawn in full.
_FIRST_ROW, _ROW_DEPTH, _PER_ROW, _APART = 200, 90, 3, 110
# Or each runs in a lane of its own outdoors, one cell wide, beside the script's own bot.
_LANE = 4096
# Longer than any live script; live-check.py ends them itself.
_MAX_RUNTIME = 900


def values_of(number):
    """
    Where one of them stands, or which lane it runs in.

    @param number Its number, from 1.
    @return The values for crowd_reports.fill_in.
    """
    row, place = divmod(number - 1, _PER_ROW)
    return {'number': number, 'distance': _FIRST_ROW + row * _ROW_DEPTH, 'side': (place - 1) * _APART, 'lane': number * _LANE}


class OtherBots:
    """The bots of one live script beside its own."""

    def __init__(self):
        """Start with none."""
        self._running = []
        self._started = 0
        self._gone = []

    def set_count(self, count, script, place, env):
        """
        Bring their number up or down: the missing ones join all at once, and those too many vanish all at once, as when their games crash.

        @param count How many there must be.
        @param script Their script in Code/bot/scripts, without ".txt".
        @param place Where the player stands, as x and y.
        @param env Their environment, as the script's own bot has it.
        """
        self._stop(self._running[count:])
        self._running = self._running[:count]
        with open(os.path.join(bot_server.ROOT, 'Code', 'bot', 'scripts', script + '.txt'), encoding='utf-8') as f:
            template = f.read()
        for number in range(len(self._running) + 1, count + 1):
            self._started += 1
            name = '%s-%d' % (script, self._started)
            path = os.path.join(bot_server.RELEASE, 'scripts', name + '.txt')
            with open(path, 'w', encoding='utf-8') as f:
                f.write(crowd_reports.fill_in(template, number, count, values_of))
            log = name + '-bot.log'
            process = bot_server.start_bot(name + '.txt', 'Other%d' % self._started, log, '--x', '%.0f' % place[0], '--y', '%.0f' % place[1],
                                           '--max-runtime', str(_MAX_RUNTIME), env=env)
            self._running.append((process, log))

    def ids(self):
        """The server ids of those in the world now."""
        return [found for found in (self._id(log) for _, log in self._running) if found]

    def gone_ids(self):
        """The server ids of those that are gone."""
        return list(self._gone)

    def end(self):
        """Stop them all."""
        self._stop(self._running)
        self._running = []

    def _stop(self, bots):
        """Kill these bots and remember their ids."""
        for process, _ in bots:
            process.kill()
        for process, log in bots:
            process.wait()
            self._gone += [found for found in [self._id(log)] if found]

    @staticmethod
    def _id(log):
        """The server id a bot's log says it got last, or None."""
        found = re.findall(r'In the world: our character is ([0-9A-F]+)', bot_server.bot_log(log))
        return found[-1] if found else None
