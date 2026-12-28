"""Loading a save as a player does, and whether the game is inside a save load, as DevBench's health answer says.

live-check.py asks the second when a check meets a DevBench timeout (504): a game inside a save load still answers its health,
but none of the tools that run on its main thread, so a check asked then proves nothing until the load ends.
"""
import json
import time
import urllib.request

# The last lifecycle event DevBench's health answer names between the start and the end of a save load.
IN_SAVE_LOAD = 'preLoadGame'
# How long a save load may still take after a check met a timeout, in seconds, before the game counts as stuck in it.
SAVE_LOAD_LIMIT = 60
# How often the health answer is asked while waiting for a save load to end, in seconds.
SAVE_LOAD_POLL = 2
# How long one health question may take, in seconds, as for live-check.py's "game alive".
HEALTH_TIMEOUT = 6
# The menus a player loads a save from.
# For a save whose mods are not all present the game asks whether to go on only while one of them is open, and ends at the main menu otherwise.
LOAD_MENUS = ('Main Menu', 'Journal Menu')
# The menu that question comes in, and its button for yes.
QUESTION_MENU = 'MessageBoxMenu'
YES_BUTTON = 0
# How long the journal may take to open, and the question or the loading screen to come, in seconds.
JOURNAL_LIMIT = 5
QUESTION_LIMIT = 10
# How long after its loading screen a load the game gives up may take to end at the main menu, in seconds: about one, measured.
GIVEN_UP_LIMIT = 3
# How often the open menus are asked for while waiting, in seconds.
MENU_POLL = 0.1


def last_lifecycle(health_url):
    """
    Ask the game which lifecycle event it went through last.

    @param health_url DevBench's health address, such as http://127.0.0.1:8921/api/health.
    @return The event's name, such as "preLoadGame" or "postLoadGame"; None when the game does not answer.
    """
    try:
        with urllib.request.urlopen(health_url, timeout=HEALTH_TIMEOUT) as answer:
            return json.loads(answer.read().decode()).get('lastLifecycle')
    except Exception:
        return None


def is_in_save_load(health_url):
    """
    Check if the game is between the start and the end of a save load.

    @param health_url DevBench's health address.
    @return True when its last lifecycle event started a save load; False otherwise, also when the game does not answer.
    """
    return last_lifecycle(health_url) == IN_SAVE_LOAD


def wait_for_save_load_end(health_url, limit):
    """
    Wait while the game is inside a save load, up to a limit.

    @param health_url DevBench's health address.
    @param limit Longest wait, in seconds.
    @return True when the game is not, or no longer, inside a save load; False when it still is once the limit has passed.
    """
    deadline = time.monotonic() + limit
    while is_in_save_load(health_url):
        if time.monotonic() >= deadline:
            return False
        time.sleep(SAVE_LOAD_POLL)
    return True


def wait_for_menu(tool, names, limit):
    """
    Wait until one of some menus is open.

    @param tool Calls a DevBench tool: tool(name, body) gives its answer.
    @param names The menus' names.
    @param limit Longest wait, in seconds.
    @return The first of them found open, or None when none was within the limit.
    """
    deadline = time.monotonic() + limit
    while True:
        try:
            menus = tool('menu', {'action': 'list'}).get('openMenus', [])
        except Exception:
            # A game inside a load answers no tool: asked again until the limit.
            menus = []
        found = [name for name in names if name in menus]
        if found:
            return found[0]
        if time.monotonic() >= deadline:
            return None
        time.sleep(MENU_POLL)


def open_journal(tool):
    """
    Open the journal, unless a menu a save can be loaded from is open already.

    @param tool Calls a DevBench tool: tool(name, body) gives its answer.
    """
    if wait_for_menu(tool, LOAD_MENUS, 0):
        return
    tool('menu', {'action': 'open', 'name': 'Journal Menu'})
    if not wait_for_menu(tool, LOAD_MENUS, JOURNAL_LIMIT):
        raise RuntimeError('the journal did not open in %d s' % JOURNAL_LIMIT)


def wait_for_load_start(tool, health_url, limit):
    """
    Wait until the game is loading: its loading screen is open, or its health says it is inside a save load.

    @param tool Calls a DevBench tool: tool(name, body) gives its answer.
    @param health_url DevBench's health address.
    @param limit Longest wait, in seconds.
    @return True when the load began within the limit.
    """
    deadline = time.monotonic() + limit
    while time.monotonic() < deadline:
        if wait_for_menu(tool, ('Loading Menu',), 0) or is_in_save_load(health_url):
            return True
        time.sleep(MENU_POLL)
    return False


def load_save(tool, health_url, name):
    """
    Load a save as a player does: from the journal, or the main menu when that is open, with a yes to the question about missing mods.
    Raises RuntimeError when the load does not begin, or when the game gives it up and goes to its main menu.

    @param tool Calls a DevBench tool: tool(name, body) gives its answer.
    @param health_url DevBench's health address.
    @param name The save's name, or an empty text for the most recent one.
    @return The loaded save's name, and True when the game asked the question.
    """
    open_journal(tool)
    answer = tool('game', {'action': 'load', 'name': name} if name else {'action': 'loadLast'})
    asked = wait_for_menu(tool, (QUESTION_MENU, 'Loading Menu'), QUESTION_LIMIT) == QUESTION_MENU
    if asked:
        tool('menu', {'action': 'accept', 'index': YES_BUTTON})
    if not wait_for_load_start(tool, health_url, QUESTION_LIMIT):
        # Left open, the journal would stay over the rest of the script.
        tool('menu', {'action': 'close', 'name': 'Journal Menu'})
        raise RuntimeError('the load did not begin in %d s' % QUESTION_LIMIT)
    if wait_for_menu(tool, ('Main Menu',), GIVEN_UP_LIMIT):
        raise RuntimeError('the game gave the load up and went to its main menu')
    return answer.get('name'), asked
