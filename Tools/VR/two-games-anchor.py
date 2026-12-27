"""Started once by Mod Organizer (headless.ps1 up -Twin): starts both games inside its one virtual folder.

Every launch through Mod Organizer copies the Root files again and remounts the virtual folder under a game already running, which crashed Mod Organizer.
A process Mod Organizer started passes the virtual folder on to what it starts, so this one starts the first game at once and a second when asked.
It ends when no game is left.

Community Shaders lets one game at a time use a shader cache, and a game that finds it taken compiles every shader again, for over an hour.
So the second game gets a copy of the cache, made before the first game starts and deleted at the end; the mod's own files are never changed.
"""
import ctypes
import os
import re
import shutil
import subprocess
import tempfile
import time
import traceback
from ctypes import wintypes

import pcfolders

ASK_FILE = os.path.join(tempfile.gettempdir(), 'two-games-second')
LOG_FILE = os.path.join(tempfile.gettempdir(), 'two-games-anchor.log')
SECOND_FOLDER = os.path.join(os.environ['LOCALAPPDATA'], 'SkyrimTogetherVR', 'two-games-second')
# An empty file only the second game's copy of the shader cache holds.
COPY_MARK = 'two-games-second-copy'
# The name Mod Organizer gives its virtual folder, and two flags of usvfsVirtualLinkDirectoryStatic (usvfs.h).
VIRTUAL_FOLDER = b'mod_organizer_instance'
LINK_NEW_FILES_TOO = 4
LINK_WITH_CONTENTS = 8


def fus_root():
    root = pcfolders.fus_root('')
    if root and os.path.isfile(os.path.join(root, 'ModOrganizer.exe')):
        return root
    raise SystemExit('Mod Organizer not found')


def game_exe(root):
    path = os.path.join(pcfolders.client_dir(root, ''), 'urSovngarde.exe')
    if os.path.isfile(path):
        return path
    raise SystemExit('urSovngarde.exe not found')


def game_folder(root):
    with open(os.path.join(root, 'ModOrganizer.ini'), encoding='utf-8', errors='replace') as f:
        found = re.search(r'^gamePath=@ByteArray\((.*)\)\s*$', f.read(), re.M)
    return found.group(1).replace('\\\\', '\\') if found else None


def log(text):
    """Mod Organizer shows no output of what it starts, so a line goes to a file."""
    with open(LOG_FILE, 'a', encoding='utf-8') as f:
        f.write(f'{time.strftime("%H:%M:%S")} {text}\n')


def listed(folder):
    """The names in a folder of Mod Organizer's virtual folder, or None when it shows no such folder.

    Python 3.12 on recent Windows 11 asks isdir, exists and stat through a call the virtual folder does not answer, so they see only the real disk.
    A listing goes through the virtual folder.
    """
    try:
        return os.listdir(folder)
    except OSError:
        return None


def copy_shader_cache(cache):
    """The second game's copy of the cache, as the mods have it now, marked as the copy; None when there is no cache to copy."""
    shutil.rmtree(SECOND_FOLDER, ignore_errors=True)
    if listed(cache) is None:
        return None
    copy = os.path.join(SECOND_FOLDER, 'ShaderCache')
    # Contents only: copying a file's times and attributes asks stat, which does not see the virtual folder.
    shutil.copytree(cache, copy, copy_function=shutil.copyfile, dirs_exist_ok=True)
    open(os.path.join(copy, COPY_MARK), 'w').close()
    return copy


def link_in_virtual_folder(root, source, destination):
    """From now on every game that opens destination gets source; files a game has open already stay as they are.

    The library Mod Organizer put into this process has no link function that works here, so a copy of it is loaded under another name.
    """
    library = os.path.join(SECOND_FOLDER, 'usvfs-link.dll')
    if not os.path.exists(library):
        shutil.copyfile(os.path.join(root, 'usvfs_x64.dll'), library)
    usvfs = ctypes.WinDLL(library, use_last_error=True)
    usvfs.usvfsCreateParameters.restype = ctypes.c_void_p
    usvfs.usvfsSetInstanceName.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    usvfs.usvfsConnectVFS.argtypes = [ctypes.c_void_p]
    usvfs.usvfsVirtualLinkDirectoryStatic.argtypes = [wintypes.LPCWSTR, wintypes.LPCWSTR, ctypes.c_uint]
    parameters = usvfs.usvfsCreateParameters()
    usvfs.usvfsSetInstanceName(parameters, VIRTUAL_FOLDER)
    if not usvfs.usvfsConnectVFS(parameters):
        raise OSError("could not connect to Mod Organizer's virtual folder")
    try:
        if not usvfs.usvfsVirtualLinkDirectoryStatic(source, destination, LINK_NEW_FILES_TOO | LINK_WITH_CONTENTS):
            raise ctypes.WinError(ctypes.get_last_error())
    finally:
        usvfs.usvfsDisconnectVFS()


def start_second(root, exe, folder, cache, cache_copy):
    """The second game's process; raises OSError when its shader cache could not be given to it."""
    if cache_copy:
        link_in_virtual_folder(root, cache_copy, cache)
        # Only the copy holds the mark, so the game folder shows it once the link took.
        if COPY_MARK not in (listed(cache) or []):
            raise OSError('the game folder still shows the first game\'s shader cache')
    log('second game: ' + (f'shader cache {cache_copy}' if cache_copy else 'no shader cache to copy'))
    return subprocess.Popen([exe], cwd=folder, env=dict(os.environ, TWO_GAMES_SECOND='1'))


def main():
    if os.path.exists(LOG_FILE):
        os.remove(LOG_FILE)
    root = fus_root()
    exe, folder = game_exe(root), game_folder(root)
    if os.path.exists(ASK_FILE):
        os.remove(ASK_FILE)
    cache = os.path.join(folder, 'Data', 'ShaderCache')
    cache_copy = copy_shader_cache(cache)
    games = [subprocess.Popen([exe], cwd=folder)]
    while any(game.poll() is None for game in games):
        if os.path.exists(ASK_FILE):
            os.remove(ASK_FILE)
            try:
                games.append(start_second(root, exe, folder, cache, cache_copy))
            except OSError:
                log('second game not started:\n' + traceback.format_exc())
        time.sleep(0.5)
    shutil.rmtree(SECOND_FOLDER, ignore_errors=True)


if __name__ == '__main__':
    main()
