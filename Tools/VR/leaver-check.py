"""Does a player who leaves before getting a character take somebody else's character with them?

    python Tools\\VR\\leaver-check.py

No game needed: a fresh server and three bots.

  Host     is there first and stays. On a fresh server its character is entity 0.
  Leaver   connects where nobody is, so it never asks for a character, and goes away after a few seconds.
  Checker  joins next to Host afterwards and looks for Host's character.

Found on 2026-10-02 with the real game as Host: after a bot that never found the player had given up, the server
logged "Entity is invalid: 0" four times a second and no newcomer was ever sent the host's character again. The clean-up
for a leaving player (GameServer.cpp, "Cleanup all entities that we own") removed "the leaver's own character",
which for a leaver without one was written as entity 0 -- a real entity, and the first one a server makes.

The server must be fresh, or entity 0 is long gone; this script stops a running server and starts its own. It
refuses to do that while the game is running.
"""
import re, sys, time

import bot_server
from bot_server import bot_log, server_lines, start_bot, wait_for


def main():
    if bot_server.game_is_running():
        print('The game is running; this test restarts the server. Not started.')
        return 2

    bot_server.copy_scripts(('leaver-host', 'leaver-checker'))
    server, skip = bot_server.start_fresh_server()

    procs = []
    ok = False
    try:
        host = start_bot('leaver-host.txt', 'Host', 'leaver-host.log', '--standalone', '--host-timeout', '2', '--x', '0', '--y', '0', '--max-runtime', '150')
        procs.append(host)
        if not wait_for('Host to be in the world', 40, lambda: 'In the world: our character is' in bot_log('leaver-host.log')):
            return 1
        m = re.search(r'In the world: our character is ([0-9A-Fa-f]+)', bot_log('leaver-host.log'))
        print('Host is in the world as character %s%s' % (m.group(1), '' if m.group(1) == '0' else '  (not 0: the test proves nothing)'), flush=True)
        if m.group(1) != '0':
            return 1

        # Far from anybody, and not standalone: it looks for a host, finds none, and never asks for a character.
        leaver = start_bot('leaver-host.txt', 'Leaver', 'leaver-leaver.log', '--x', '400000', '--y', '400000', '--max-runtime', '6')
        procs.append(leaver)
        leaver.wait(timeout=60)
        had_character = 'In the world: our character is' in bot_log('leaver-leaver.log')
        print('Leaver has gone%s' % ('  (it did get a character: the test proves nothing)' if had_character else ', without ever having a character'), flush=True)
        if had_character:
            return 1
        wait_for('the server to notice Leaver has gone', 40, lambda: any("'Leaver' disconnected" in l for l in server_lines(skip)))
        time.sleep(3)

        checker = start_bot('leaver-checker.txt', 'Checker', 'leaver-checker.log', '--x', '200', '--y', '0', '--max-runtime', '70')
        procs.append(checker)
        code = checker.wait(timeout=120)
        invalid = sum(1 for l in server_lines(skip) if 'Entity is invalid: 0' in l)
        saw_host = 'ok: known other' in bot_log('leaver-checker.log')
        ok = code == 0 and saw_host and invalid == 0
        print('%s  Checker %s Host\'s character; the server said "Entity is invalid: 0" %d times' %
              ('PASS' if ok else 'FAIL', 'was sent' if saw_host else 'was never sent', invalid), flush=True)
    finally:
        for p in procs:
            if p.poll() is None:
                p.kill()
        bot_server.stop_release_servers()
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
