"""Regression runs of the live scripts: the whole suite on one build, each result against the script's own earlier ones, and the scripts a change touches.

    python Tools/VR/regress.py sweep [--order stale|name] [--limit N] [script ...]   every script (or those named) in fresh-game sessions
                                     [--lock <who>]                                 any sweep: takes the toolbox's rig lock, renews it each session, lets go at the end
    python Tools/VR/regress.py sweep --impact [<revision range>] [--limit N]        before a commit: the N scripts (20) that best test what the change touches, and the core
    python Tools/VR/regress.py sweep --resume [<sweep folder>] [script ...]         goes on with a stopped sweep (the newest by default), same build only;
                                                                                    the scripts named run again, their results so far set aside
    python Tools/VR/regress.py report [<sweep folder>]                              each result of a sweep against the script's earlier results
    python Tools/VR/regress.py impact [<revision range>]                            the scripts that test what a change touches (default: the uncommitted changes)

A sweep brings the rig up and down for every session (Tools/VR/headless.ps1) and runs live-check.py in between, as run-live.ps1 does.
It refuses while a game runs, never starts a session while one runs, and stops before the next session once build/regress/stop exists.
Scripts a crash left without a result are run once more in a session of their own at the end.
A sweep holds the rig for hours (about a minute and a half a script, plus a start a session): give --lock, or take the rig lock by hand.
It also stops when the rig's game ran another build than the sweep's bot: the build in build/ was not deployed.
Results: build/regress/<time>/ (sweep.json, the output of every step, report.txt); the verdicts go to live-check's history as always.
A sweep prints its report, as "report" does, and exits with 0 when nothing broke, 1 when a script regressed, fails with no earlier result or never got a run, 2 when it was refused or stopped.

A regression is a script that failed both of its runs on the sweep's build after it passed on an earlier one, on this PC (else on any PC).
The report names the commits since that pass that touch the code the script tests, most likely first.
"""
import collections
import datetime
import json
import math
import os
import re
import subprocess
import sys
import time

import psutil

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
SCRIPTS = os.path.join(ROOT, 'Code', 'bot', 'scripts')
OUT = os.path.join(ROOT, 'build', 'regress')
STOP_FILE = os.path.join(OUT, 'stop')
HERE_HISTORY = os.environ.get('LIVE_CHECK_HISTORY') or os.path.join(ROOT, 'build', 'live-history.jsonl')
SHARED_HISTORY = os.path.join(ROOT, '..', 'urSovngarde-toolbox', 'test-history', 'live.jsonl')
BOT = os.path.join(ROOT, 'build', 'windows', 'x64', 'release', 'STBot.exe')
HEADLESS = os.path.join(HERE, 'headless.ps1')
RIGLOCK = os.path.join(ROOT, '..', 'urSovngarde-toolbox', 'tools', 'riglock.py')
# The lock is taken for this long and renewed before every session, so a sweep that dies lets go of the rig soon.
LOCK_MINUTES = 120
LIVE_CHECK = os.path.join(HERE, 'live-check.py')
GAMES = {'urSovngarde.exe', 'SkyrimTogetherVR.exe', 'SkyrimVR.exe'}
# The fork point: commits before it are upstream's and say nothing about which script tests what.
FORK = 'fbf72883'
# A header that asks for a rig started another way than a plain "headless.ps1 up", or a script another tool writes.
SPECIAL_START = re.compile(r'^#.*(?:headless\.ps1 up -(?:Save|LeftHanded|ListServer)\b|--flat\b|flat-rig|written by Tools\\VR\\random_play\.py)', re.MULTILINE)
DECISIVE = ('ok', 'failed')
# The report's class for a script that fails here and passed only on another PC.
OK_ELSEWHERE = 'FAILS HERE, OK ONLY ON ANOTHER PC'
# The report's classes that keep a change from passing; the others are red already, unreliable, or red for this PC's own reasons.
NOT_PASSED = ('REGRESSED', 'FAILING, NO EARLIER RESULT', 'NO VERDICT (not run)')
# Broad scripts that pass reliably on FUS: every change runs them.
CORE = ['live-copy', 'live-equip', 'live-spell-drawn', 'live-death', 'live-teleport-far', 'live-world-object', 'live-blade']
CODE_FILES = ('.cpp', '.h', '.inl')
HUNK = re.compile(r'^@@ -[\d,]+ \+[\d,]+ @@ ?(.*)$')
FUNCTION_NAME = re.compile(r'([A-Za-z_~][\w:~]*)\s*\(')
# A function changed with a script counts like its file; fewer scripts share it, so it weighs more in the end (impact_ranked).
FUNCTION_WEIGHT = 1
# The function that writes a line a script checks is what the script tests most directly.
# Tried on eight scripts that went red after a change: with these weights five were among the first 20.
WRITER_WEIGHT = 4
# How many scripts a change runs before its commit, besides the core.
GATE_SIZE = 20
# A script's check of a log line: `logged <pattern>`, `absent <pattern>` and the waits for one.
CHECKED_LINE = re.compile(r'(?:logged|absent|waitlog)\s+(.+)$', re.MULTILINE)
# What separates the literal pieces of a pattern: classes, escapes, groups, repeats.
REGEX_SYNTAX = re.compile(r'\\[dwsbDWSB]|\[[^\]]*\]|\{\d*,?\d*\}|[.*+?()|^$]|\\')
# git grep -p: a function's first line ("path=line=text"), a match ("path:line:text").
GREP_FUNCTION = re.compile(r'^(.+?)=\d+=(.*)$')
GREP_MATCH = re.compile(r'^(.+?):\d+:(.*)$')
# A failed session start is tried once more: VR FPS Stabilizer crashes some starts (rigrun.py does the same).
UP_TRIES = 2


def now():
    """The time as live-check writes it in its history.

    @return 'YYYY-MM-DD HH:MM:SS'.
    """
    return datetime.datetime.now().strftime('%Y-%m-%d %H:%M:%S')


def say(out, text):
    """Prints a line and appends it to the sweep's own log.

    @param out The sweep folder.
    @param text The line.
    """
    line = '%s %s' % (now()[11:], text)
    print(line, flush=True)
    with open(os.path.join(out, 'sweep.log'), 'a', encoding='utf-8') as f:
        f.write(line + '\n')


def game_running():
    """Whether any game process runs, the player's or a rig's.

    @return The name of a running game process, or None.
    """
    for p in psutil.process_iter(['name']):
        if p.info['name'] in GAMES:
            return p.info['name']
    return None


def read_history(path):
    """The rows of a live-check history file.

    @param path The file; a missing one has no rows.
    @return The rows, oldest first.
    """
    if not os.path.exists(path):
        return []
    rows = []
    with open(path, encoding='utf-8') as f:
        for line in f:
            if line.strip():
                try:
                    rows.append(json.loads(line))
                except ValueError:
                    pass
    return rows


def all_scripts():
    """Every live script a plain rig can run.

    @return Script names without the extension, sorted.
    """
    names = []
    for f in sorted(os.listdir(SCRIPTS)):
        if f.startswith('live-') and f.endswith('.txt'):
            with open(os.path.join(SCRIPTS, f), encoding='utf-8', errors='replace') as s:
                header = ''.join(line for line in s if line.startswith('#'))
            if not SPECIAL_START.search(header):
                names.append(f[:-4])
    return names


def stale_first(names):
    """Orders scripts by their last run on any PC, never run first.

    @param names The scripts.
    @return The same scripts, the longest unrun first.
    """
    last = {}
    for row in read_history(SHARED_HISTORY) + read_history(HERE_HISTORY):
        if row.get('script') in names:
            last[row['script']] = max(last.get(row['script'], ''), row.get('time', ''))
    return sorted(names, key=lambda n: (last.get(n, ''), n))


def sessions_of(names):
    """Splits scripts into game sessions as live-check.py does for run-live.ps1.

    @param names The scripts in the order to run them.
    @return Lists of script names, one per session.
    """
    out = subprocess.run([sys.executable, LIVE_CHECK, '--sessions'] + names, capture_output=True, text=True, cwd=ROOT, check=True).stdout
    return [line.split() for line in out.splitlines() if line.strip()]


def bot_build():
    """The build of the bot the sweep runs, which the deploy keeps the same as the client's.

    @return The bot's version line.
    """
    try:
        return subprocess.run([BOT, '--version'], capture_output=True, text=True, timeout=20).stdout.strip()
    except OSError as e:
        return 'unknown (%s)' % e


def stop_with_children(process):
    """Stops a program and every program it started.

    @param process The program's psutil process.
    """
    family = [process] + process.children(recursive=True)
    for member in family:
        try:
            member.kill()
        except psutil.NoSuchProcess:
            pass
    psutil.wait_procs(family, timeout=10)


def run_logged(out, name, command, timeout, stop_children=False):
    """Runs a step and keeps its whole output in the sweep folder.

    @param out The sweep folder.
    @param name The output file's name.
    @param command The command line.
    @param timeout Seconds before the step is given up.
    @param stop_children Whether a step given up takes the programs it started with it; else only the step itself is stopped.
    @return The step's exit code; -1 when it ran too long.
    """
    with open(os.path.join(out, name), 'w', encoding='utf-8', errors='replace') as f:
        process = psutil.Popen(command, stdout=f, stderr=subprocess.STDOUT, cwd=ROOT)
        try:
            return process.wait(timeout=timeout)
        except psutil.TimeoutExpired:
            return -1
        finally:
            if process.is_running():
                if stop_children:
                    stop_with_children(process)
                else:
                    process.kill()


def headless(out, action, name):
    """Brings the rig up or down.

    @param out The sweep folder.
    @param action 'up' or 'down'.
    @param name The output file's name.
    @return The exit code of headless.ps1.
    """
    return run_logged(out, name, ['powershell', '-ExecutionPolicy', 'Bypass', '-File', HEADLESS, action], timeout=1800)


def results_since(start, names):
    """The verdicts live-check wrote for scripts since a moment.

    @param start The moment, as the history writes it.
    @param names The scripts.
    @return Script name to its verdicts, in order.
    """
    found = collections.defaultdict(list)
    for row in read_history(HERE_HISTORY):
        if row.get('time', '') >= start and row.get('script') in names:
            found[row['script']].append(row.get('verdict'))
    return found


def counted_from(state, script):
    """When a sweep's results for a script begin: when the sweep started, or when it was asked to run the script again.

    @param state The sweep's record.
    @param script The script.
    @return The moment, as the history writes it.
    """
    return state.get('again', {}).get(script, state['started'])


def sweep_results(state):
    """The verdicts a sweep has for each of its scripts, each counted from counted_from().

    @param state The sweep's record.
    @return Script name to its verdicts, in order.
    """
    found = results_since(state['started'], state['scripts'])
    return {name: verdicts[len(verdicts) - len(results_since(counted_from(state, name), [name]).get(name, [])):] for name, verdicts in found.items()}


def run_session(out, number, names, state):
    """One game session: the rig up, the scripts, the rig down whatever happened.

    @param out The sweep folder.
    @param number The session's number, for the file names.
    @param names Its scripts.
    @param state The sweep's record, updated.
    @return The scripts that got no verdict (the game crashed, or never came up).
    """
    start = now()
    up = 1
    for attempt in range(UP_TRIES):
        up = headless(out, 'up', 's%02d-up%d.txt' % (number, attempt + 1))
        if up == 0:
            break
        headless(out, 'down', 's%02d-down-after-failed-up%d.txt' % (number, attempt + 1))
    if up != 0:
        say(out, 'session %d: the rig did not come up (s%02d-up*.txt); its scripts are left for the end' % (number, number))
        state['sessions'].append({'number': number, 'scripts': names, 'start': start, 'up': False})
        return names
    try:
        timeout = 600 * len(names) + 600
        # A bot left running would connect again and join every later session as one player more.
        code = run_logged(out, 's%02d-live-check.txt' % number, [sys.executable, LIVE_CHECK] + names, timeout=timeout, stop_children=True)
    finally:
        headless(out, 'down', 's%02d-down.txt' % number)
    verdicts = results_since(start, names)
    unrun = [n for n in names if not verdicts.get(n) or verdicts[n][-1] == 'not run']
    state['sessions'].append({'number': number, 'scripts': names, 'start': start, 'end': now(), 'up': True, 'liveCheckExit': code, 'verdicts': verdicts})
    say(out, 'session %d: %s' % (number, ', '.join('%s %s' % (n, '/'.join(verdicts.get(n) or ['-'])) for n in names)))
    return unrun


def version_of(text):
    """The version in a build's name, the same for the client, the server and the bot of one build.

    @param text What the history or `STBot --version` says, e.g. main@v1.9.83-65-g347e056a-dirty.526ef46.
    @return The version from its "v" on, or None.
    """
    m = re.search(r'\bv\d+\.\d+\.\d+\S*', text or '')
    return m.group(0) if m else None


def other_build_ran(state):
    """Whether the last session's game was another build than the sweep's: the server compares only the protocol, so an old deployed client connects.

    @param state The sweep's record.
    @return The version that ran, or None when it was the sweep's or no version is known.
    """
    session = state['sessions'][-1]
    wanted = version_of(state['build'])
    for row in read_history(HERE_HISTORY):
        ran = version_of(row.get('build'))
        if row.get('time', '') >= session['start'] and row.get('script') in session['scripts'] and wanted and ran and ran != wanted:
            return ran
    return None


def rig_lock(action, who):
    """Takes, renews or releases the shared rig lock with the toolbox's riglock.py.

    @param action 'take' (also renews one held by the same name) or 'release'.
    @param who The name the lock is held under.
    @return True when it is held (or let go); False when someone else holds it, or with no toolbox beside the repository.
    """
    if not os.path.exists(RIGLOCK):
        print('No toolbox at %s: the rig lock cannot be taken.' % RIGLOCK)
        return False
    command = [sys.executable, RIGLOCK, action, '--who', who]
    if action == 'take':
        command += ['--why', 'regression sweep of the live scripts (regress.py)', '--minutes', str(LOCK_MINUTES)]
    answer = subprocess.run(command, capture_output=True, text=True, env=dict(os.environ, PYTHONIOENCODING='utf-8'))
    return answer.returncode == 0


def save_state(out, state):
    """Writes the sweep's record.

    @param out The sweep folder.
    @param state The record.
    """
    with open(os.path.join(out, 'sweep.json'), 'w', encoding='utf-8') as f:
        json.dump(state, f, indent=1)


def sweep(args):
    """Runs the scripts in fresh-game sessions until done, stopped, or a game is started by someone.

    @param args The command line after "sweep".
    @return The exit code.
    """
    order = 'stale'
    limit = None
    changed = None
    resume = None
    lock = None
    names = []
    i = 0
    while i < len(args):
        if args[i] == '--order':
            order, i = args[i + 1], i + 2
        elif args[i] == '--limit':
            limit, i = int(args[i + 1]), i + 2
        elif args[i] == '--impact':
            has_range = i + 1 < len(args) and not args[i + 1].startswith(('--', 'live-'))
            changed, i = (args[i + 1] if has_range else 'HEAD'), i + (2 if has_range else 1)
        elif args[i] == '--lock':
            lock, i = args[i + 1], i + 2
        elif args[i] == '--resume':
            has_folder = i + 1 < len(args) and not args[i + 1].startswith(('--', 'live-'))
            resume, i = (args[i + 1] if has_folder else latest_sweep()), i + (2 if has_folder else 1)
        else:
            names.append(args[i])
            i += 1
    running = game_running()
    if running:
        print('%s runs: no sweep while a game runs.' % running)
        return 2
    if os.path.exists(STOP_FILE):
        os.remove(STOP_FILE)
    if lock and not rig_lock('take', lock):
        print('The rig lock is held by someone else (riglock.py show): no sweep now.')
        return 2
    try:
        if resume:
            return resume_sweep(resume, lock, names)
        return new_sweep(names, order, limit, changed, lock)
    finally:
        if lock:
            rig_lock('release', lock)


def new_sweep(names, order, limit, changed, lock):
    """Plans a sweep and runs it.

    @param names The scripts named on the command line.
    @param order 'stale' (the longest unrun first) or 'name' (as given).
    @param limit At most this many scripts, or None.
    @param changed A revision range, or 'HEAD' for the uncommitted changes, to choose the scripts by what it touches; None for all.
    @param lock The rig lock's holder to renew before each session, or None.
    @return The exit code.
    """
    if changed:
        plain = set(all_scripts())
        # The scripts the change touches, most specific first, those named on the command line, and the core every change runs.
        names = [s for s, _ in impact_ranked(changed_keys(None if changed == 'HEAD' else changed)) if s in plain][:limit or GATE_SIZE] + names
        names = list(dict.fromkeys(names + CORE))
        limit = None
        order = 'name'
    names = names or all_scripts()
    if order == 'stale':
        names = stale_first(names)
    if limit:
        names = names[:limit]
    out = os.path.join(OUT, datetime.datetime.now().strftime('%Y%m%d-%H%M%S'))
    os.makedirs(out)
    sessions = sessions_of(names)
    state = {'started': now(), 'build': bot_build(), 'head': git('rev-parse', '--short=8', 'HEAD').strip(), 'scripts': names, 'planned': sessions, 'sessions': []}
    save_state(out, state)
    say(out, 'sweep of %d scripts in %d sessions, build %s; %s stops it after the running session' % (len(names), len(sessions), state['build'], STOP_FILE))
    return run_sessions(out, state, sessions, lock)


def latest_sweep():
    """The folder of the newest sweep.

    @return Its path, or None when there is none.
    """
    folders = sorted(d for d in os.listdir(OUT) if re.match(r'\d{8}-\d{6}$', d)) if os.path.isdir(OUT) else []
    return os.path.join(OUT, folders[-1]) if folders else None


def resume_sweep(out, lock, again=()):
    """Goes on with a stopped sweep: its scripts with no verdict yet, in its folder, its report over both parts.

    @param out The sweep's folder.
    @param lock The rig lock's holder to renew before each session, or None.
    @param again Scripts to run again whose results so far do not count, as when the script before left the game elsewhere.
    @return The exit code.
    """
    with open(os.path.join(out, 'sweep.json'), encoding='utf-8') as f:
        state = json.load(f)
    build = bot_build()
    if build != state['build']:
        print('The build changed since the sweep began (%s, now %s): start a new sweep.' % (state['build'], build))
        return 2
    unknown = [n for n in again if n not in state['scripts']]
    if unknown:
        print('Not in this sweep: %s' % ' '.join(unknown))
        return 2
    for name in again:
        state.setdefault('again', {})[name] = now()
    verdicts = sweep_results(state)
    remaining = [n for n in state['scripts'] if not verdicts.get(n) or verdicts[n][-1] == 'not run']
    if not remaining:
        print('Every script of %s has a verdict.' % out)
        return finish(out)
    state.pop('stopped', None)
    state.setdefault('resumed', []).append(now())
    sessions = sessions_of(remaining)
    save_state(out, state)
    say(out, 'resumed: %d scripts left in %d sessions' % (len(remaining), len(sessions)))
    return run_sessions(out, state, sessions, lock)


def run_sessions(out, state, sessions, lock=None):
    """Runs the sessions of a sweep until done, asked to stop, a game is started by someone, or the rig lock is lost; then the report.

    @param out The sweep's folder.
    @param state Its record, updated as sessions end.
    @param sessions Lists of script names.
    @param lock The rig lock's holder to renew before each session, or None.
    @return The exit code.
    """
    leftovers = []
    queue = [(s, False) for s in sessions]
    number = len(state['sessions'])
    while queue:
        if os.path.exists(STOP_FILE):
            state['stopped'] = 'asked to stop'
            break
        running = game_running()
        if running:
            state['stopped'] = '%s was started' % running
            break
        if lock and not rig_lock('take', lock):
            state['stopped'] = 'the rig lock is held by someone else'
            break
        these, second = queue.pop(0)
        number += 1
        unrun = run_session(out, number, these, state)
        ran = other_build_ran(state)
        if ran:
            # Counted from now on, so that after the deploy `--resume` runs them again.
            state.setdefault('again', {}).update(dict.fromkeys(these, now()))
            state['stopped'] = 'deploy first: the rig\'s game ran %s, build/ holds %s' % (ran, version_of(state['build']))
            break
        save_state(out, state)
        if unrun and not second:
            leftovers += unrun
        if not queue and leftovers:
            say(out, 'once more in fresh games: %s' % ' '.join(leftovers))
            queue = [(s, True) for s in sessions_of(leftovers)]
            leftovers = []
    state['ended'] = now()
    save_state(out, state)
    say(out, 'sweep %s; report: python Tools/VR/regress.py report %s' % ('stopped: ' + state['stopped'] if state.get('stopped') else 'done', out))
    return finish(out)


def finish(out):
    """Writes and prints a sweep's report, and judges it.

    @param out The sweep folder.
    @return The exit code: 2 for a sweep that was stopped, 1 when a class of NOT_PASSED has a script, else 0.
    """
    text, classes, stopped = write_report(out)
    print(text)
    if stopped:
        return 2
    return 1 if any(classes.get(kind) for kind in NOT_PASSED) else 0


def git(*args, patterns=None):
    """Runs git in the repository, read only.

    @param args Its arguments.
    @param patterns The lines git reads from its input, or None.
    @return Its output.
    """
    return subprocess.run(['git'] + list(args), input=patterns, capture_output=True, text=True, cwd=ROOT, encoding='utf-8', errors='replace').stdout


def commit_of(build):
    """The commit a build was made from, read from its version.

    @param build A build as the history writes it, e.g. main@v1.9.83-65-g347e056a-dirty.526ef46.
    @return The abbreviated commit, or None.
    """
    m = re.search(r'-g([0-9a-f]{7,})', build or '')
    return m.group(1) if m else None


def verdict_now(verdicts):
    """One word for a script's runs on the sweep's build.

    @param verdicts The verdicts of its runs there, in order.
    @return 'ok', 'failed', 'unreliable' (ok once, not the other time), or what the last run said; an INVALID run proves nothing, so it does not spoil an ok.
    """
    if not verdicts:
        return 'not run'
    verdicts = [v for v in verdicts if v != 'invalid'] or verdicts
    if 'ok' in verdicts and any(v != 'ok' for v in verdicts):
        return 'unreliable'
    return verdicts[-1]


def modlist_of(row):
    """The modlist a result was measured on, the same name on every PC.

    @param row A history row; its modlist is the game folder's name (FUS_NEW, Fus_new, MGO).
    @return 'FUS', 'MGO', or the folder's name.
    """
    name = (row.get('modlist') or '?').upper()
    return 'MGO' if 'MGO' in name else 'FUS' if name.startswith('FUS') else name


def last_decisive(rows, script, before, modlist):
    """A script's last ok or failed result before a moment on one modlist, outside expected-fail runs.

    @param rows History rows.
    @param script The script.
    @param before The moment.
    @param modlist modlist_of()'s name, or None for any.
    @return The row, or None.
    """
    found = None
    for row in rows:
        if row.get('script') == script and row.get('time', '') < before and row.get('verdict') in DECISIVE and not row.get('expect_fail'):
            if (modlist is None or modlist_of(row) == modlist) and (found is None or row.get('time', '') >= found.get('time', '')):
                found = row
    return found


def why_not_ok(row):
    """What made a result not ok, in a line: why it is invalid, its first failed checks, or why it did not run.

    @param row The history row.
    @return The reason, or '' for a result that is ok.
    """
    if row.get('verdict') == 'ok':
        return ''
    reasons = list(row.get('invalid') or []) + ['%s: %s' % (c.get('check', ''), c.get('detail', '')) for c in row.get('checks') or [] if c.get('result') == 'fail']
    return '; '.join(r.strip() for r in reasons[:2] or [row.get('note') or ''])[:220]


def write_report(out):
    """Writes report.txt for a sweep: each script's result against its earlier ones, regressions with their suspect commits.

    @param out The sweep folder.
    @return The report's text, its classes (name to (script, earlier result) pairs), and why the sweep was stopped, or None.
    """
    with open(os.path.join(out, 'sweep.json'), encoding='utf-8') as f:
        state = json.load(f)
    here = read_history(HERE_HISTORY)
    shared = read_history(SHARED_HISTORY)
    ran = {}
    last_bad = {}
    known_red = set()
    modlists = collections.Counter()
    for row in here:
        if row.get('script') in state['scripts'] and row.get('time', '') >= counted_from(state, row['script']) and not row.get('expect_fail'):
            ran.setdefault(row['script'], []).append(row.get('verdict'))
            if row.get('verdict') != 'ok':
                last_bad[row['script']] = row
            modlists[modlist_of(row)] += 1
            if row.get('knownRed'):
                known_red.add(row['script'])
    # A result on another modlist says nothing of this one: MGO's skeleton and mods fail scripts that pass on FUS.
    modlist = modlists.most_common(1)[0][0] if modlists else None
    changes = change_map()
    classes = collections.defaultdict(list)
    for script in state['scripts']:
        now_ = verdict_now(ran.get(script))
        before = last_decisive(here, script, state['started'], modlist) or last_decisive(shared, script, state['started'], modlist)
        was = before.get('verdict') if before else None
        if now_ == 'failed' and script in known_red:
            kind = 'KNOWN RED'
        elif now_ == 'failed' and was == 'ok' and before not in here:
            # Another PC's pass has another save, character and set-up behind it: the environment is suspect before the commits.
            kind = OK_ELSEWHERE
        elif now_ == 'failed':
            kind = 'REGRESSED' if was == 'ok' else 'STILL FAILING' if was == 'failed' else 'FAILING, NO EARLIER RESULT'
        elif now_ == 'ok':
            kind = 'FIXED' if was == 'failed' else 'OK'
        elif now_ == 'unreliable':
            kind = 'UNRELIABLE'
        else:
            kind = 'NO VERDICT (%s)' % now_
        classes[kind].append((script, before))
    lines = ['Sweep %s, build %s, HEAD %s, modlist %s (earlier results compared on it only)' % (os.path.basename(out), state['build'], state.get('head'), modlist),
             '%d scripts planned, %d with a verdict%s' % (len(state['scripts']), len(ran), '; stopped: ' + state['stopped'] if state.get('stopped') else ''), '']
    for kind in ('REGRESSED', OK_ELSEWHERE, 'FAILING, NO EARLIER RESULT', 'STILL FAILING', 'UNRELIABLE', 'FIXED', 'KNOWN RED') + tuple(k for k in classes if k.startswith('NO VERDICT')) + ('OK',):
        if not classes.get(kind):
            continue
        lines.append('%s (%d)' % (kind, len(classes[kind])))
        for script, before in classes[kind]:
            if before:
                where = 'here' if before in here else 'on another PC'
                lines.append('  %-42s %s %s on %s, %s' % (script, before['verdict'], before.get('time', '')[:16], before.get('build', '?'), where))
            else:
                other = last_decisive(here + shared, script, state['started'], None)
                lines.append('  %-42s %s' % (script, '(only on %s: %s %s)' % (modlist_of(other), other['verdict'], other.get('time', '')[:16]) if other else ''))
            if script in last_bad and kind != 'OK':
                lines.append('      now: %s %s' % (last_bad[script].get('verdict'), why_not_ok(last_bad[script])))
            if kind in ('REGRESSED', OK_ELSEWHERE):
                lines += ['      ' + s for s in suspects(script, commit_of(before.get('build')), state.get('head'), changes)]
        lines.append('')
    text = '\n'.join(lines)
    with open(os.path.join(out, 'report.txt'), 'w', encoding='utf-8') as f:
        f.write(text + '\n')
    return text, classes, state.get('stopped')


def patch_keys(text):
    """The code a patch touches, commit by commit: each code file, and each function its changes are in.

    @param text Output of `git log -p -U0 --format=@@@<line>`, or of `git diff -U0` (one commit with an empty line).
    @return [commit line, keys, live scripts] per commit; a key is a file's path, or path:function for a function in it.
    """
    commits = []
    current = path = None
    for line in text.splitlines():
        if line.startswith('@@@'):
            current = [line[3:], set(), set()]
            commits.append(current)
        elif line.startswith('diff --git '):
            if current is None:
                current = ['', set(), set()]
                commits.append(current)
            path = line.split(' b/', 1)[-1]
            if path.startswith('Code/bot/scripts/live-') and path.endswith('.txt'):
                current[2].add(os.path.basename(path)[:-4])
                path = None
            elif path.startswith('Code/bot/scripts/') or not path.endswith(CODE_FILES):
                path = None
            else:
                current[1].add(path)
        elif line.startswith('@@ ') and path:
            # git names the function a change is in after the second "@@": the last line before it that starts a definition.
            m = HUNK.match(line)
            name = FUNCTION_NAME.search(m.group(1)) if m else None
            if name:
                current[1].add('%s:%s' % (path, name.group(1)))
    return commits


def change_map(until='HEAD'):
    """Which code each live script tests, read from the repository's history and the scripts' own checks.

    A script tests the files and functions changed in the commits that added or changed it, and the files that write a log line it checks for.
    @param until The last commit of the history read.
    @return Script name to {key: weight}, a key as patch_keys() makes them.
    """
    tested = collections.defaultdict(collections.Counter)
    log = git('log', '--no-merges', '-p', '-U0', '--format=@@@%h', FORK + '..' + until, '--', 'Code')
    for _, keys, scripts in patch_keys(log):
        files = [k for k in keys if ':' not in k]
        # A commit that touches dozens of files (a merge of work, a rename) says little about any one script.
        if not scripts or not files or len(files) > 25:
            continue
        for s in scripts:
            for k in keys:
                tested[s][k] += FUNCTION_WEIGHT if ':' in k else 1
    for script, topics in checked_topics().items():
        for f in files_writing(topics):
            tested[script][f] += 1
    for script, functions in checked_functions().items():
        for k in functions:
            tested[script][k] += WRITER_WEIGHT
    return tested


def changed_keys(revisions=None):
    """The files and functions a change touches.

    @param revisions A revision range, or None for the uncommitted changes.
    @return Keys as patch_keys() makes them.
    """
    keys = set()
    for _, found, _ in patch_keys(git('diff', '-U0', revisions or 'HEAD', '--', 'Code')):
        keys |= found
    return keys


def checked_topics():
    """The log topics each script waits for or checks, such as "BladeStop" in a `logged BladeStop: ...` check.

    @return Script name to its set of topics.
    """
    topics = {}
    pattern = re.compile(r'(?:logged|absent|waitlog|wait until \d+ \w+ logged)\s+\^?\\?(?:\[[^\]]*\]\s*)?([A-Z][A-Za-z]+):')
    for f in os.listdir(SCRIPTS):
        if f.startswith('live-') and f.endswith('.txt'):
            with open(os.path.join(SCRIPTS, f), encoding='utf-8', errors='replace') as s:
                found = set(pattern.findall(s.read()))
            if found:
                topics[f[:-4]] = found
    return topics


def checked_lines():
    """The log lines each script checks or waits for, as the literal pieces of their patterns.

    @return Script name to a set of pieces, the two longest of each pattern, each long enough to name one line of the code.
    """
    found = {}
    for f in os.listdir(SCRIPTS):
        if f.startswith('live-') and f.endswith('.txt'):
            with open(os.path.join(SCRIPTS, f), encoding='utf-8', errors='replace') as s:
                patterns = CHECKED_LINE.findall(s.read())
            pieces = set()
            for pattern in patterns:
                literal = sorted((p.strip() for p in REGEX_SYNTAX.split(pattern)), key=len, reverse=True)
                pieces.update(p for p in literal[:2] if len(p) >= 10 and re.search('[A-Za-z]{3}', p) and '"' not in p)
            if pieces:
                found[f[:-4]] = pieces
    return found


def checked_functions():
    """The functions that write the log lines each script checks, found by the lines' text in the code.

    @return Script name to keys path:function.
    """
    lines = checked_lines()
    pieces = sorted(set().union(*lines.values())) if lines else []
    if not pieces:
        return {}
    writers = collections.defaultdict(set)
    function = {}
    # The pieces go in by git's input: a command line holds 32,767 characters, and every new test adds some.
    for line in git('grep', '-n', '-p', '-F', '-f', '-', '--', 'Code/client', 'Code/server', patterns='\n'.join(pieces) + '\n').splitlines():
        header = GREP_FUNCTION.match(line)
        if header:
            name = FUNCTION_NAME.search(header.group(2))
            function[header.group(1)] = '%s:%s' % (header.group(1), name.group(1)) if name else None
            continue
        match = GREP_MATCH.match(line)
        if match and function.get(match.group(1)):
            for piece in pieces:
                if piece in match.group(2):
                    writers[piece].add(function[match.group(1)])
    return {script: set().union(*(writers[p] for p in found)) for script, found in lines.items()}


_TOPIC_FILES = {}


def files_writing(topics):
    """The code files that write log lines of these topics.

    @param topics Topic prefixes.
    @return Repository paths of the files.
    """
    found = set()
    for topic in topics:
        if topic not in _TOPIC_FILES:
            out = git('grep', '-l', '-F', '"%s:' % topic, '--', 'Code/client', 'Code/server', 'Code/encoding')
            _TOPIC_FILES[topic] = [f for f in out.splitlines() if f.strip()]
        found.update(_TOPIC_FILES[topic])
    return found


def rarity(changes):
    """How much each file or function says about the scripts that test it: one many scripts test (CharacterService.cpp) says little about which of them matters.

    @param changes change_map()'s answer.
    @return Key to its factor, higher for a key fewer scripts test.
    """
    testers = collections.Counter(k for tested in changes.values() for k in tested)
    return {k: math.log(1 + len(changes) / n) for k, n in testers.items()}


def suspects(script, since, until, changes):
    """The commits between a script's last pass and the sweep that touch what it tests, most likely first, each with its score.

    @param script The script.
    @param since The commit of its last pass.
    @param until The sweep's commit.
    @param changes change_map()'s answer.
    @return Lines naming the commits; the uncommitted changes of the build count as one more.
    """
    if not since:
        return ['(the build of its last pass names no commit)']
    tested, factor = changes.get(script, {}), rarity(changes)
    log = git('log', '--no-merges', '-p', '-U0', '--format=@@@%h %s', '%s..%s' % (since, until or 'HEAD'), '--', 'Code')
    scored = [(round(sum(tested[k] * factor[k] for k in keys if k in tested), 3), head[:150]) for head, keys, _ in patch_keys(log)]
    if not scored:
        return ['no commit in %s..%s changed code: the cause is the environment or the uncommitted changes of a build' % (since, until)]
    ranked = sorted(scored, key=lambda s: -s[0])
    lines = ['%d commits since its pass; touching what it tests:' % len(scored)]
    lines += ['  %5.1f  %s' % (weight, head) for weight, head in ranked if weight > 0][:8]
    if all(weight == 0 for weight, _ in ranked):
        lines.append('  none of them, by the map (script changes and the log topics it checks)')
    return lines


def impact_ranked(keys, changes=None):
    """The existing scripts that test any of these files or functions, the most specific first (rarity).

    @param keys What a change touches, as changed_keys() gives it.
    @param changes change_map()'s answer, or None to read it now.
    @return (script, weight) pairs, highest weight first, weight above 0.
    """
    existing = {f[:-4] for f in os.listdir(SCRIPTS) if f.startswith('live-') and f.endswith('.txt')}
    changes = {s: t for s, t in (changes or change_map()).items() if s in existing}
    factor = rarity(changes)
    score = collections.Counter()
    for script, tested in changes.items():
        for k in keys:
            if tested.get(k):
                score[script] += tested[k] * factor[k]
    # Equal scores go by name, so that two runs over one change choose the same scripts.
    return sorted(((s, round(w, 3)) for s, w in score.items() if w > 0), key=lambda scored: (-scored[1], scored[0]))


def impact(args):
    """Prints the scripts that test what a change touches.

    @param args A revision range, or nothing for the uncommitted changes.
    @return The exit code.
    """
    keys = changed_keys(args[0] if args else None)
    if not keys:
        print('No code changed.')
        return 0
    ranked = impact_ranked(keys)
    plain = set(all_scripts())
    print('Changed: %s; %d functions' % (', '.join(sorted(k for k in keys if ':' not in k)), sum(1 for k in keys if ':' in k)))
    for script, weight in ranked[:30]:
        print('  %-44s %5.1f%s' % (script, weight, '' if script in plain else '  (needs a special start, see its header)'))
    if len(ranked) > 30:
        print('  ... %d more' % (len(ranked) - 30))
    print('Before a commit: python Tools/VR/regress.py sweep --impact%s (the first 20 of these a plain rig runs, and the core: %s)' % (' ' + args[0] if args else '', ' '.join(CORE)))
    return 0


def main():
    """Runs the command the arguments name.

    @return The exit code.
    """
    # A report quotes log lines, which can hold characters this console cannot show.
    sys.stdout.reconfigure(errors='replace')
    if len(sys.argv) < 2 or sys.argv[1] not in ('sweep', 'report', 'impact'):
        print(__doc__.strip())
        return 2
    if sys.argv[1] == 'sweep':
        return sweep(sys.argv[2:])
    if sys.argv[1] == 'impact':
        return impact(sys.argv[2:])
    out = sys.argv[2] if len(sys.argv) > 2 else latest_sweep()
    if not out:
        print('No sweep yet.')
        return 2
    return finish(out)


if __name__ == '__main__':
    sys.exit(main())
