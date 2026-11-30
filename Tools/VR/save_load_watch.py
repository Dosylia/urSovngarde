"""Whether the game is inside a save load, as DevBench's health answer says, and a wait for that load to end.

live-check.py asks this when a check meets a DevBench timeout (504): a game inside a save load still answers its health,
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
