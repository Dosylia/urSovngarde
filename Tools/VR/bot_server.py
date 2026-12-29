"""A local test server and headless bots for the tests that need no game (leaver-check.py, crowd-check.py), and what live-check.py shares with them."""
import io
import os
import re
import shutil
import socket
import subprocess
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
RELEASE = os.path.join(ROOT, 'build', 'windows', 'x64', 'release')
SERVER_LOG = os.path.join(RELEASE, 'logs', 'STServerOut.log')
BOT = os.path.join(RELEASE, 'STBot.exe')
GAMES = ('urSovngarde.exe', 'SkyrimTogetherVR.exe', 'SkyrimVR.exe')
_NEW_CONSOLE = 0x00000010
_NO_WINDOW = 0x08000000
# What a server needs from its start to its first player.
SERVER_START = 4
# A full server as this repo ships it, whatever the release folder's own STServer.ini says, and announced nowhere.
_OWN_SERVER_INI = """[GameServer]
uPort=%d
uMaxPlayerCount=8

[LiveServices]
bAnnounceServer=false
bPublicStatus=false

[Gameplay]
bAutoPartyCreate=true
bAutoPartyJoin=true
"""


def running(name):
    """
    Whether a program of that name runs on this PC.

    @param name The program's file name, such as "STBot.exe".
    @return True when one does.
    """
    out = subprocess.run(['tasklist', '/FI', 'IMAGENAME eq ' + name], capture_output=True, text=True).stdout
    return name.lower() in out.lower()


def game_is_running():
    """Whether the game runs under any of its names: a test must not restart the server it plays on."""
    return any(running(name) for name in GAMES)


def test_server_address():
    """
    The local test server's address, with the port the release folder's server listens on (its STServer.ini), as headless.ps1 gives the game.
    When another server holds 10578, the port is moved in that ini, and the bot goes where the game goes.

    @return "127.0.0.1:<port>", 10578 when the ini names none.
    """
    try:
        with open(os.path.join(RELEASE, 'config', 'STServer.ini'), encoding='utf-8-sig', errors='replace') as f:
            for line in f:
                m = re.match(r'\s*uPort\s*=\s*(\d+)', line)
                if m:
                    return '127.0.0.1:' + m.group(1)
    except OSError:
        pass
    return '127.0.0.1:10578'


def server_lines(skip):
    """
    The server log's lines after the first ones.

    @param skip How many lines to leave out; a log shorter than that has rotated and is given whole.
    @return The lines.
    """
    with io.open(SERVER_LOG, encoding='utf-8', errors='replace') as f:
        lines = f.read().splitlines()
    return lines[skip:] if skip <= len(lines) else lines


def stop_release_servers():
    """Stops the servers started from the release folder, never one started elsewhere (such as the owner's own)."""
    command = ("Get-Process urSovngardeServer, SkyrimTogetherServer -ErrorAction SilentlyContinue | "
               "Where-Object { $_.Path -and $_.Path.StartsWith('%s', 'OrdinalIgnoreCase') } | Stop-Process -Force" % RELEASE)
    subprocess.run(['powershell', '-NoProfile', '-Command', command], capture_output=True)


def start_fresh_server():
    """
    Stop the release folder's servers and every bot, and start a server that has seen nobody yet.

    @return The server's process, and how many lines of the server log were there before it.
    """
    stop_release_servers()
    subprocess.run(['taskkill', '/F', '/IM', 'STBot.exe'], capture_output=True)
    time.sleep(2)
    skip = len(server_lines(0)) if os.path.exists(SERVER_LOG) else 0
    server = subprocess.Popen([os.path.join(RELEASE, 'urSovngardeServer.exe')], cwd=RELEASE, creationflags=_NEW_CONSOLE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(SERVER_START)
    if os.path.exists(SERVER_LOG) and len(server_lines(0)) < skip:
        skip = 0   # the log rotated at start-up
    return server, skip


def start_own_server(folder):
    """
    Start a server that shares nothing with any other: its own folder, settings, log and port.

    @param folder The server's folder, which is made new each time: what an earlier server left in it goes.
    @return The server's process, and its address.
    """
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(os.path.join(folder, 'config'))
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as free:
        free.bind(('', 0))
        port = free.getsockname()[1]
    with open(os.path.join(folder, 'config', 'STServer.ini'), 'w', encoding='utf-8') as f:
        f.write(_OWN_SERVER_INI % port)
    server = subprocess.Popen([os.path.join(RELEASE, 'urSovngardeServer.exe')], cwd=folder, creationflags=_NO_WINDOW, stdin=subprocess.DEVNULL,
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(SERVER_START)
    return server, '127.0.0.1:%d' % port


def copy_scripts(names):
    """
    Copy bot scripts of the repo to the release folder, where the bot reads them.

    @param names The scripts, without ".txt".
    """
    for name in names:
        with io.open(os.path.join(ROOT, 'Code', 'bot', 'scripts', name + '.txt'), 'rb') as f:
            data = f.read()
        with io.open(os.path.join(RELEASE, 'scripts', name + '.txt'), 'wb') as f:
            f.write(data)


def start_bot(script, name, log, *extra, server=None, env=None):
    """
    Start a bot in Tamriel, its output in a log of its own.

    @param script The script's file name in the release folder's scripts, such as "leaver-host.txt", or its full path.
    @param name The player name it joins with.
    @param log The log's file name in the release folder's logs, or its full path.
    @param extra More of the bot's options.
    @param server The server's address, or None for the release folder's test server.
    @param env The bot's environment, or None for this program's own.
    @return The bot's process.
    """
    command = [BOT, os.path.join('scripts', script), '--server', server or test_server_address(), '--name', name, '--worldspace', '3C'] + list(extra)
    with io.open(os.path.join(RELEASE, 'logs', log), 'w', encoding='utf-8') as out:
        return subprocess.Popen(command, cwd=RELEASE, env=env, stdout=out, stderr=subprocess.STDOUT)


def bot_log(log):
    """
    What a bot wrote so far.

    @param log The log's file name in the release folder's logs, or its full path.
    @return Its text.
    """
    with io.open(os.path.join(RELEASE, 'logs', log), encoding='utf-8', errors='replace') as f:
        return f.read()


def wait_for(what, seconds, test):
    """
    Wait until something holds, asking twice a second, and say so when it does not.

    @param what What is waited for, in words.
    @param seconds The longest wait.
    @param test A function that answers whether it holds now.
    @return True when it held in time.
    """
    deadline = time.time() + seconds
    while time.time() < deadline:
        if test():
            return True
        time.sleep(0.5)
    print('   gave up waiting for ' + what, flush=True)
    return False
