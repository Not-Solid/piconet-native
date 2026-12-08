# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Starting and ending a game: the owner check and the live cap check before every game, the free space, the throwaway sandbox and its guarded deletion,
the staging (tools/testgame.sh, shared with wincheck.sh), the process by its exact PID, and the check that the
Windows process is gone. Nothing here kills by name or pattern: every end is by a PID this client started or read
from the game's own hello and checked against the sandbox's folder."""
import atexit
import fnmatch
import hashlib
import json
import os
import random
import shutil
import signal
import subprocess
import sys
import time

from .errors import StartError, StartRefused

HERE = os.path.dirname(os.path.abspath(__file__))
DRIVER = os.path.dirname(HERE)                                   # port/native/driver
TOOLS = os.path.join(os.path.dirname(DRIVER), 'app', 'tools')    # port/native/app/tools
TESTGAME = os.path.join(TOOLS, 'testgame.sh')

WIN_ROOT = '/mnt/d/FZero/driver-runs'                 # the Windows games' sandboxes (D:\FZero\driver-runs\NAME)
LINUX_ROOT = os.path.expanduser('~/projects/mode-notes/driver-sandboxes')
OWNER_DATA = '/mnt/d/FZero/r070-owner-data'           # the master: only ever copied (CHECK RULES)
SIZE_RT = '/mnt/d/FZero/testsize-rt-1'                # --size's runtime (CHECK RULES)
DISC_WIN = 'D:/FZero/F-Zero GX (USA).iso'             # the owner's ISO, read in place
DISC_LINUX = '/mnt/d/FZero/F-Zero GX (USA).iso'      # (the same ISO, read in place)
XWRAP = os.path.expanduser('~/projects/deck-linux-work/tools/xwrap91.sh')    # a private Xvfb (XWRAP_SIZE), lavapipe
LINUX_RT = os.path.expanduser('~/projects/r070-linux-work/build-G')            # libaurora-present.so, seeds, fonts
MARKER = '.piconet-driver-run'
MIN_FREE_GB = 10
GAME_CAP_DEFAULT = 3   # start only while FEWER than this many games run, the owner's included (at most 2 others)
GAMES_MAX = 8          # 8 or more games on the PC: no start, refused at once whatever DRIVE_GAME_CAP says (no wait)
TASKLIST = os.environ.get('DRIVE_TASKLIST', 'tasklist.exe')   # (the selftest points it at a stand-in)
OWNER_ROOT = '/mnt/d/FZero'                           # where the owner's tries live (DRIVE_OWNER_ROOT: the selftest's)
OWNER_FRESH_S = 90                                    # a last-run.txt changed this recently: the owner plays
OWNER_TRIES = ('*-owner-try*', 'ctrack1-try*', 'ctrack2-try*', 'gen-drive-try*', 'rand1-try*', 'menu-dev')

_made = set()          # the sandboxes this process made (realpaths): the only ones it may delete
_live = []             # the processes this process started and has not seen end


def say(msg):
    print(f'drive: {msg}', file=sys.stderr, flush=True)


# --- the owner, the cap and the disk

def owner_playing(root=None, now=None):
    """the owner check (render1's owner-once.sh, here so the driver needs no file outside the repo): files only, no
    process is looked up. The path of the first OWNER_ROOT/TRY/last-run.txt (TRY: one of OWNER_TRIES, a folder the
    owner starts the game from; the game rewrites that log every 10 s) changed in the last OWNER_FRESH_S seconds, else
    None. ROOT, else DRIVE_OWNER_ROOT (read at each check; only the selftest sets it), else OWNER_ROOT."""
    root = root or os.environ.get('DRIVE_OWNER_ROOT') or OWNER_ROOT
    now = time.time() if now is None else now
    try:
        names = sorted(os.listdir(root))
    except OSError as e:
        raise StartRefused(f'the owner check could not read {root} ({e}): the owner may play. No game was started.',
                           rc=3)
    for name in names:
        if not any(fnmatch.fnmatchcase(name, pat) for pat in OWNER_TRIES):
            continue
        p = os.path.join(root, name, 'last-run.txt')
        try:
            if os.stat(p).st_mtime > now - OWNER_FRESH_S:
                return p
        except OSError:
            continue
    return None


def owner_check(root=None):
    """before every game: refused at once (StartRefused, exit 3) while the owner plays; never a wait or a retry"""
    p = owner_playing(root)
    if p:
        raise StartRefused(f'REFUSED: the owner is playing ({p} changed in the last {OWNER_FRESH_S} s). No game was '
                           'started and this run starts none: do other work and run it again later (never a wait '
                           'loop on it).', rc=3, owner=p)
    say(f'owner check: clear (no owner try\'s last-run.txt under {root or os.environ.get("DRIVE_OWNER_ROOT") or OWNER_ROOT} '
        f'changed in the last {OWNER_FRESH_S} s)')


def start_checks():
    """the checks before EVERY game the driver starts (Game.start, after the game lock): the owner, then the live cap"""
    owner_check()
    return cap_check()


def count_games(tasklist=None):
    """(processes, games, lines) of piconet-native.exe running on the PC: `tasklist.exe /FI "IMAGENAME eq
    piconet-native.exe"`, read only. A game shows 2 processes (the program and its crash-dump writer)."""
    cmd = [tasklist or TASKLIST, '/FI', 'IMAGENAME eq piconet-native.exe']
    try:
        out = subprocess.run(cmd, capture_output=True, timeout=60, cwd='/', stdin=subprocess.DEVNULL)
    except (OSError, subprocess.TimeoutExpired) as e:
        raise StartError(f'the cap check could not run ({" ".join(cmd)}): {e}. No game was started.')
    text = out.stdout.decode('utf-8', 'replace').replace('\r', '')
    lines = [l for l in text.splitlines() if l.lower().startswith('piconet-native.exe')]
    if out.returncode != 0 or ('piconet-native.exe' not in text.lower() and 'INFO:' not in text):
        raise StartError(f'the cap check gave no answer it can read (exit {out.returncode}): {text.strip()[:300]!r}. '
                         'No game was started.')
    n = len(lines)
    return n, (n + 1) // 2, lines


def game_cap():
    """DRIVE_GAME_CAP (read at each check, so a lowered cap holds from the next start): start only while fewer than
    this many games run. Default 3: the standing rule while the owner may play (the owner's game and at most 2 others)."""
    v = os.environ.get('DRIVE_GAME_CAP', '')
    if not v:
        return GAME_CAP_DEFAULT
    if not v.isdigit() or int(v) < 1:
        raise StartError(f'DRIVE_GAME_CAP={v!r}: a whole number of games from 1 (start only while fewer than it run). '
                         'No game was started.')
    return int(v)


def cap_check(cap=None, wait_s=None, poll_s=10, tasklist=None):
    """the live game cap before every start: start only if FEWER than CAP games run, the owner's included (2
    processes a game, counted rounding up). Over it, the check is made again every POLL_S seconds, WAIT_S at most,
    then StartError "no game slot". GAMES_MAX (8) or more games: StartRefused at once (exit 4), never a wait."""
    cap = game_cap() if cap is None else cap
    wait_s = float(os.environ.get('DRIVE_CAP_WAIT_S', '300')) if wait_s is None else wait_s
    t0 = time.monotonic()
    told = -1e9
    while True:
        n, games, lines = count_games(tasklist)
        if games >= GAMES_MAX:
            raise StartRefused(f'REFUSED: {games} games run on the PC ({n} piconet-native.exe processes, 2 a game, the '
                               f'owner\'s included): with {GAMES_MAX} or more no game starts, and no wait. This run '
                               'starts none: do other work and run it again later. tasklist.exe said:\n  '
                               + '\n  '.join(lines), rc=4, games=games)
        if games < cap:
            say(f'cap check: {n} piconet-native.exe processes ({games} games) run; a start needs fewer than '
                f'DRIVE_GAME_CAP={cap}: start')
            return n, games
        if time.monotonic() - t0 >= wait_s:
            raise StartError(f'no game slot: {games} games run ({n} piconet-native.exe processes, 2 a game, the '
                             f'owner\'s included) and a start needs fewer than the cap, DRIVE_GAME_CAP={cap} (default '
                             f'{GAME_CAP_DEFAULT}); waited {wait_s:.0f} s (DRIVE_CAP_WAIT_S). tasklist.exe said:\n  '
                             + '\n  '.join(lines or ['(no piconet-native.exe)']))
        if time.monotonic() - told > 60:
            say(f'cap check: {games} games run, a start needs fewer than DRIVE_GAME_CAP={cap}; asking again every '
                f'{poll_s} s, {wait_s:.0f} s at most')
            told = time.monotonic()
        time.sleep(poll_s)


def take_game_lock(path=None):
    """DRIVE_GAME_LOCK=FILE: an exclusive flock on FILE for one game's life (taken before its cap check, given back at
    its end), so that agents who share a slot take turns game by game rather than run by run; the wait is said. None
    when unset. (The lock goes with the process: a runner killed outright lets it go.)"""
    import fcntl
    path = path or os.environ.get('DRIVE_GAME_LOCK')
    if not path:
        return None
    f = open(path, 'a')
    try:
        fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        t0 = time.monotonic()
        say(f'waiting for the game lock {path} (DRIVE_GAME_LOCK: another game of this slot runs)')
        fcntl.flock(f, fcntl.LOCK_EX)
        say(f'the game lock taken after {time.monotonic() - t0:.0f} s')
    return f


def give_game_lock(f):
    if f is not None:
        import fcntl
        try:
            fcntl.flock(f, fcntl.LOCK_UN)
        finally:
            f.close()


def free_check(path, need_gb=MIN_FREE_GB):
    st = os.statvfs(path)
    free = st.f_bavail * st.f_frsize / 1e9
    if free < need_gb:
        raise StartError(f'only {free:.1f} GB free on the disk of {path} (df -h {path}); a game\'s run folder is '
                         f'0.7-1 GB and the driver refuses under {need_gb} GB. Delete old run folders, one literal '
                         'path each. No game was started.')
    return free


def local_only(args=None, env=None):
    """a test reaches no server but this PC's: --lobby, --tv (Piconet TV's) and PICONET_SERVER only to 127.0.0.1 or
    localhost"""
    from urllib.parse import urlsplit
    args, env = list(args or []), dict(env or {})
    urls = [args[i + 1] for i, a in enumerate(args[:-1]) if a in ('--lobby', '--tv')] + \
        [v for k, v in env.items() if k == 'PICONET_SERVER']
    for u in urls:
        host = urlsplit(u if '//' in u else '//' + u).hostname or ''
        if host not in ('127.0.0.1', 'localhost', '::1'):
            raise StartError(f'a test game reaches only a local server: {u!r} is {host or "no host"} (house rule: '
                             'never play.piconet.live or a Fly stack). No game was started.')


def clean_env(env):
    """the client's environment for the game's process: no PICONET_* of the agent's own (a server, a feed, folders)
    reaches it; the start sets its own"""
    return {k: v for k, v in env.items() if not k.startswith('PICONET_')}


# --- sandboxes

class Sandbox:
    """a throwaway folder made new for one game, with a marker holding this run's token. Deleted only by remove(),
    only when this process made it, the marker is there and holds the token, and no link is followed."""

    def __init__(self, root, name, token):
        os.makedirs(root, exist_ok=True)
        path = os.path.join(root, name)
        os.mkdir(path)                       # (FileExistsError: never reused)
        self.path = os.path.realpath(path)
        self.token = token
        with open(os.path.join(self.path, MARKER), 'x') as f:
            f.write(f'{token}\nmade by the driver (port/native/driver), pid {os.getpid()}; deleted when its test '
                    'passed\n')
        _made.add(self.path)

    def sub(self, *parts):
        p = os.path.join(self.path, *parts)
        os.makedirs(p, exist_ok=True)
        return p

    def remove(self):
        """(True, '') when deleted; (False, why) when kept"""
        return remove_sandbox(self.path, self.token)


def remove_sandbox(path, token):
    """the guarded delete (also what the selftest calls on hand-made folders)"""
    if os.path.islink(path):
        return False, f'{path} is a link: kept (a link is never followed)'
    real = os.path.realpath(path)
    if real != os.path.abspath(path):
        return False, f'{path} goes through a link (it is really {real}): kept'
    if real not in _made:
        return False, f'{path} was not made by this process: kept'
    if not os.path.isdir(real):
        return False, f'{path} is not a folder: kept'
    marker = os.path.join(real, MARKER)
    if os.path.islink(marker) or not os.path.isfile(marker):
        return False, f'{path} has no marker file {MARKER} of its own: kept'
    try:
        with open(marker) as f:
            got = f.readline().strip()
    except OSError as e:
        return False, f'{path}: its marker cannot be read ({e}): kept'
    if got != token:
        return False, f'{path}: its marker holds another run\'s token: kept'
    if not shutil.rmtree.avoids_symlink_attacks:
        return False, f'{path}: this Python\'s rmtree could follow links: kept'
    try:
        shutil.rmtree(real)                  # (links inside are removed as links, never followed)
    except OSError as e:
        return False, f'{path} could not be deleted whole ({e}): what is left is kept'
    _made.discard(real)
    return True, ''


def remove_left(path):
    """a sandbox or staged program a runner left (it was killed): deleted only when it lies straight under the driver's
    own roots, is reached through no link and holds the driver's marker; the marker's token is read from it, so this
    deletes only what a driver made (the caller checks first that no game of it still runs). (True, '') or (False, why)"""
    real = os.path.realpath(path)
    if os.path.dirname(real) not in (os.path.realpath(WIN_ROOT), os.path.realpath(LINUX_ROOT)):
        return False, f'{path} is not straight under {WIN_ROOT} or {LINUX_ROOT}: kept'
    try:
        with open(os.path.join(real, MARKER)) as f:
            token = f.readline().strip()
    except OSError as e:
        return False, f'{path} has no readable marker ({e}): kept'
    _made.add(real)
    ok, why = remove_sandbox(path, token)
    _made.discard(real)
    return ok, why


# --- the process

def winpath(p):
    out = subprocess.run(['wslpath', '-w', p], capture_output=True, text=True, timeout=30)
    if out.returncode != 0:
        raise StartError(f'wslpath -w {p} failed: {out.stderr.strip()}')
    return out.stdout.strip()


def descendants(pid):
    """the PIDs whose parent chain reaches PID (read from /proc; deepest first)"""
    kids = {}
    for d in os.listdir('/proc'):
        if not d.isdigit():
            continue
        try:
            with open(f'/proc/{d}/stat') as f:
                s = f.read()
            ppid = int(s[s.rindex(')') + 2:].split()[1])
        except (OSError, ValueError, IndexError):
            continue
        kids.setdefault(ppid, []).append(int(d))
    out = []

    def walk(p):
        for c in kids.get(p, []):
            walk(c)
            out.append(c)
    walk(pid)
    return out


def win_pid_running(pid, image='piconet-native.exe'):
    """the tasklist.exe line of Windows PID when it is IMAGE, else '' (read only)"""
    try:
        out = subprocess.run([TASKLIST, '/FI', f'PID eq {int(pid)}', '/FO', 'CSV', '/NH'], capture_output=True,
                             timeout=60, cwd='/', stdin=subprocess.DEVNULL)
    except (OSError, subprocess.TimeoutExpired) as e:
        return f'(tasklist failed: {e})'
    text = out.stdout.decode('utf-8', 'replace').replace('\r', '').strip()
    for l in text.splitlines():
        if l.lower().startswith(f'"{image.lower()}"'):
            return l
    return ''


def win_exe_path(pid):
    """the Windows ExecutablePath of PID (Get-CimInstance, read only), '' when there is none"""
    cmd = (f"Get-CimInstance Win32_Process -Filter \"ProcessId={int(pid)}\" | "
           "ForEach-Object { \"$($_.Name)|$($_.ExecutablePath)\" }; 'checked'")
    try:
        out = subprocess.run(['powershell.exe', '-NoProfile', '-Command', cmd], capture_output=True, timeout=60,
                             cwd='/', stdin=subprocess.DEVNULL)
    except (OSError, subprocess.TimeoutExpired) as e:
        return None
    text = out.stdout.decode('utf-8', 'replace').replace('\r', '')
    if 'checked' not in text:
        return None
    for l in text.splitlines():
        if '|' in l:
            return l.split('|', 1)[1].strip()
    return ''


class Process:
    """the game's process on this side, by its exact PID; on Windows also the program's Windows PID (the hello's)
    and the folder it must run from"""

    def __init__(self, argv, env, log_path, cwd=None):
        self.log_path = log_path
        self.log = open(log_path, 'ab', buffering=0)
        self.argv = argv
        self.popen = subprocess.Popen(argv, env=env, stdout=self.log, stderr=subprocess.STDOUT,
                                      stdin=subprocess.DEVNULL, cwd=cwd, start_new_session=True)
        self.pid = self.popen.pid
        self.win_pid = None
        self.win_dir = None           # the Windows folder the program runs from (D:\...\game)
        self.win_image = 'piconet-native.exe'
        self.ended = None             # the record of the end, once made
        self.xdisplay = None          # a Linux game's private X display (its Xvfb ended with it)
        _live.append(self)

    def exit_code(self):
        return self.popen.poll()

    def wait_exit(self, s):
        try:
            return self.popen.wait(timeout=s)
        except subprocess.TimeoutExpired:
            return None

    def check_win_pid(self, pid):
        """the hello's pid must be piconet-native.exe running from this sandbox's folder"""
        p = win_exe_path(pid)
        if p is None:
            raise StartError(f'the game\'s hello names Windows PID {pid}, and PowerShell could not say what runs '
                             'there: the game is ended by this side\'s PID only')
        want = self._want()
        if p.lower() != want:
            raise StartError(f'the game\'s hello names Windows PID {pid}, which runs {p or "nothing"}, not {want}: '
                             'it is not the game this client started')
        self.win_pid = pid

    def end(self, why='', grace_s=5.0):
        """the end by exact PID, always: this side's process and its descendants (SIGTERM, then SIGKILL), then the
        Windows PID checked gone (tasklist.exe /FI "PID eq N"), stopped by Stop-Process -Id N only when it still runs
        from this sandbox's folder. Returns the record (also self.ended)."""
        if self.ended is not None:
            return self.ended
        rec = {'pid': self.pid, 'why': why, 'steps': []}
        if self.popen.poll() is None:
            kids = descendants(self.pid)
            for sig in (signal.SIGTERM, signal.SIGKILL):
                for p in kids + [self.pid]:
                    if p == self.pid and self.popen.poll() is not None:
                        continue
                    try:
                        os.kill(p, sig)
                        rec['steps'].append(f'{sig.name} to PID {p}')
                    except ProcessLookupError:
                        pass
                    except PermissionError as e:
                        rec['steps'].append(f'{sig.name} to PID {p} refused: {e}')
                if self.wait_exit(grace_s) is not None:
                    alive = [p for p in kids if os.path.exists(f'/proc/{p}')]
                    if not alive:
                        break
        else:
            for p in descendants(self.pid):   # (a child left by a parent that ended: by its exact PID)
                try:
                    os.kill(p, signal.SIGKILL)
                    rec['steps'].append(f'SIGKILL to PID {p} (left by {self.pid})')
                except ProcessLookupError:
                    pass
        rc = self.popen.poll()
        rec['exit'] = rc
        rec['gone'] = rc is not None
        if self.xdisplay is not None:
            end_display(self.xdisplay, rec)
        if self.win_dir is not None:
            rec['win'] = self._end_windows(rec)
        try:
            self.log.close()
        except OSError:
            pass
        if self in _live:
            _live.remove(self)
        self.ended = rec
        return rec

    def _end_windows(self, rec):
        pid = self.win_pid
        if pid is None:     # no hello: the program's PID is found by its folder (the sandbox's: one program)
            pid = self._find_win_pid()
            if pid is None:
                return {'pid': None, 'gone': True, 'how': 'no program ran from the sandbox\'s folder'}
        for i in range(10):
            line = win_pid_running(pid, self.win_image)
            if not line:
                return {'pid': pid, 'gone': True, 'how': f'tasklist.exe /FI "PID eq {pid}": none'
                        + (' (after Stop-Process)' if i else '')}
            if line.startswith('(tasklist failed'):
                return {'pid': pid, 'gone': False, 'how': line}
            if i == 0 or i == 5:
                path = win_exe_path(pid)
                want = self._want()
                if path is not None and path.lower() == want:
                    subprocess.run(['powershell.exe', '-NoProfile', '-Command', f'Stop-Process -Id {int(pid)}'],
                                   capture_output=True, timeout=60, cwd='/', stdin=subprocess.DEVNULL)
                    rec['steps'].append(f'Stop-Process -Id {pid} (it ran {path})')
                elif path is not None and path.lower() != want:
                    return {'pid': pid, 'gone': True, 'how': f'PID {pid} now runs {path or "nothing"}: ours is gone'}
            time.sleep(1)
        return {'pid': pid, 'gone': False, 'how': f'Windows PID {pid} still runs after Stop-Process: {line}'}

    def _want(self):
        return self.win_dir.rstrip('\\').lower() + '\\' + self.win_image.lower()

    def _find_win_pid(self):
        cmd = (f"Get-CimInstance Win32_Process -Filter \"Name='{self.win_image}'\" | Where-Object {{ $_.CommandLine "
               f"-notlike '*--crash-dump*' }} | ForEach-Object {{ \"$($_.ProcessId)|$($_.ExecutablePath)\" }}; 'checked'")
        try:
            out = subprocess.run(['powershell.exe', '-NoProfile', '-Command', cmd], capture_output=True, timeout=60,
                                 cwd='/', stdin=subprocess.DEVNULL).stdout.decode('utf-8', 'replace')
        except (OSError, subprocess.TimeoutExpired):
            return None
        want = self._want()
        for l in out.replace('\r', '').splitlines():
            if '|' in l and l.split('|', 1)[1].strip().lower() == want:
                return int(l.split('|', 1)[0])
        return None


def end_all(why):
    """every process this client started and has not ended (the runner's last resort: atexit, a signal)"""
    for p in list(_live):
        try:
            p.end(why)
        except Exception as e:      # (the last resort goes on to the next one)
            say(f'the end of PID {p.pid} failed: {e}')


# --- staging

class Program:
    """the Windows program staged ONCE per run (testgame.sh stage) and shared by every game of the run: each game
    runs from it with its own sandbox (docs, local with its own copy of the warm cache, out, data). A game never
    writes into it: its listing (names, sizes, times) is taken when staged and compared after every game
    (check()), and a difference fails that test. Deleted (guarded, as a sandbox) when the run ends."""

    def __init__(self, exe=None, aurora=None, root=None):
        token = os.urandom(8).hex()
        self.box = Sandbox(root or WIN_ROOT, f'{time.strftime("%m%d-%H%M%S")}-program-{token[:6]}', token)
        self.dir = os.path.join(self.box.path, 'game')
        t0 = time.monotonic()
        cmd = ['bash', TESTGAME, 'stage', self.dir] + ([exe] if exe else []) + (['--aurora', aurora] if aurora else [])
        out = subprocess.run(cmd, capture_output=True, text=True, timeout=900, stdin=subprocess.DEVNULL)
        if out.returncode != 0:
            raise StartError(f'the staging failed ({" ".join(cmd)}):\n{out.stderr.strip()}')
        self.stage_s = round(time.monotonic() - t0, 1)
        self.info = dict(l.split(' ', 1) for l in out.stdout.splitlines() if ' ' in l)
        self.win_dir = winpath(self.dir)
        self.listing = listing(self.dir)
        self.games = 0
        self.unsure = None            # why a game of it may still run (its end was not checked gone): no more starts
        say(f'staged the program once for this run in {self.stage_s} s: {self.dir} ({len(self.listing)} files)')

    def check(self):
        """'' when the folder is as staged, else the differences"""
        now = listing(self.dir)
        if now == self.listing:
            return ''
        diff = []
        for k in sorted(set(now) | set(self.listing)):
            if k not in self.listing:
                diff.append(f'new {k}')
            elif k not in now:
                diff.append(f'gone {k}')
            elif now[k] != self.listing[k]:
                diff.append(f'changed {k} {self.listing[k]} -> {now[k]}')
        self.listing = now            # (one test is blamed once)
        return '; '.join(diff[:20]) + (f'; and {len(diff) - 20} more' if len(diff) > 20 else '')

    def remove(self):
        if self.unsure:
            return False, f'kept: {self.box.path} ({self.unsure})'
        return self.box.remove()


def listing(top):
    """{relative path: (size, mtime_ns)} of every file and link under TOP (links not followed)"""
    out = {}
    for d, ds, fs in os.walk(top):
        for f in fs + [x for x in ds if os.path.islink(os.path.join(d, x))]:
            p = os.path.join(d, f)
            st_ = os.lstat(p)
            out[os.path.relpath(p, top)] = (st_.st_size, st_.st_mtime_ns)
    return out


_programs = {}       # (exe, aurora): Program, for this run


def program_for(exe=None, aurora=None):
    """the run's staged program for EXE and AURORA, staged on first use"""
    k = (os.path.realpath(exe) if exe else None, aurora)
    p = _programs.get(k)
    if p is not None and p.unsure:
        raise StartError(f'the run\'s staged program {p.dir} may still be in use: {p.unsure}. No game was started.')
    if p is None:
        p = _programs[k] = Program(exe, aurora)
    return p


def release_programs(keep=False):
    """the run's staged programs deleted (guarded; kept with --keep or when a game of it may still run); the lines"""
    lines = []
    for k, p in list(_programs.items()):
        if keep:
            lines.append(f'the staged program kept (--keep): {p.box.path}')
        else:
            ok, why = p.remove()
            lines.append(f'the staged program {"deleted" if ok else why}' + (f': {p.box.path}' if ok else ''))
        del _programs[k]
    return lines


def stage_windows(sandbox, exe=None, aurora=None, owner_data=False, cold=False, settings=None):
    """the sandbox's layout for a Windows game, the program shared (program_for): docs\\ (PICONET_DOCUMENTS),
    local\\ (PICONET_LOCALAPPDATA: Piconet\\settings.json with the disc, a copy of the warm cache in
    Piconet\\Cache\\aur), out\\ (PICONET_DRIVER_OUT), and with OWNER_DATA data\\: a copy of the owner's data
    (the program's --data, as the owner's own start file gives it). Returns (the Program, the staging's facts)."""
    free_check('/mnt/d')
    prog = program_for(exe, aurora)
    t0 = time.monotonic()
    sandbox.sub('docs')
    sandbox.sub('out')
    if owner_data:
        data = os.path.join(sandbox.path, 'data')
        say(f'copying the owner\'s data (a throwaway copy of {OWNER_DATA}) to {data}')
        t1 = time.monotonic()
        out = subprocess.run(['bash', TESTGAME, 'copy', OWNER_DATA, data], capture_output=True, text=True, timeout=900,
                             stdin=subprocess.DEVNULL)
        if out.returncode != 0:          # (robocopy could not: the same copy through WSL's file system)
            shutil.copytree(OWNER_DATA, data, symlinks=True, dirs_exist_ok=True)
        say(f'the owner\'s data copied in {time.monotonic() - t1:.1f} s')
        settings_disc(os.path.join(data, 'settings.json'), DISC_WIN, settings)
        cache = os.path.join(data, 'cache', 'aur')
        sandbox.sub('local')
    else:
        settings_disc(os.path.join(sandbox.sub('local', 'Piconet'), 'settings.json'), DISC_WIN, settings)
        cache = os.path.join(sandbox.path, 'local', 'Piconet', 'Cache', 'aur')
    cmd = ['bash', TESTGAME, 'cache', prog.dir, cache] + (['--cold'] if cold else [])
    out = subprocess.run(cmd, capture_output=True, text=True, timeout=900, stdin=subprocess.DEVNULL)
    if out.returncode != 0:
        raise StartError(f'the cache copy failed ({" ".join(cmd)}):\n{out.stderr.strip()}')
    info = dict(prog.info)
    info.update(dict(l.split(' ', 1) for l in out.stdout.splitlines() if ' ' in l))
    info['times'] = {'program_staged_s': prog.stage_s if prog.games == 0 else 0.0,
                     'sandbox_s': round(time.monotonic() - t0, 1)}
    info['program_dir'] = prog.dir
    prog.games += 1
    return prog, info


def windows_start(sandbox, words, exe=None, size=None, owner_data=False, cold=False, env=None, args=None,
                  secret=(), settings=None, user_files=None, doc_files=None, local_files=None):
    """the Windows start (the run's staged program, the sandbox, then testgame.sh run): (argv, out folder here, out
    folder as the game names it, what was started, the Program). WORDS: the driver's (--driver PORT), or a test's own
    (--frames N) for a start without it. The start is a player's start otherwise: every word and variable it adds is
    in handbook/driver.md."""
    prog, info = stage_windows(sandbox, exe=exe, aurora=SIZE_RT if size else None, owner_data=owner_data, cold=cold,
                               settings=settings)
    for rel, text in (user_files or {}).items():   # (the user folder, recomp-user: the controllers, the card)
        parts = rel.replace('\\', '/').split('/')
        if not parts or any(x in ('', '.', '..') for x in parts):
            raise StartError(f'user_files: {rel!r} is not a plain path under the user folder')
        base = os.path.join(sandbox.path, 'data') if owner_data else os.path.join(sandbox.path, 'local', 'Piconet')
        path = os.path.join(base, 'recomp-user', *parts)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w', encoding='utf-8') as f:
            f.write(text)
    for rel, data in (doc_files or {}).items():   # (the documents root: the Saves folder's record, a player's files)
        parts = rel.replace('\\', '/').split('/')
        if not parts or any(x in ('', '.', '..') for x in parts):
            raise StartError(f'doc_files: {rel!r} is not a plain path under the documents root')
        if owner_data:
            raise StartError('doc_files: not with owner_data (its documents are the copy\'s own)')
        path = os.path.join(sandbox.path, 'docs', *parts)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as f:
            f.write(bytes(data))
    for rel, data in (local_files or {}).items():   # (the local data root: a player's caches, the lobby's emblem pictures)
        parts = rel.replace('\\', '/').split('/')
        if not parts or any(x in ('', '.', '..') for x in parts):
            raise StartError(f'local_files: {rel!r} is not a plain path under the local data root')
        if owner_data:
            raise StartError('local_files: not with owner_data')
        path = os.path.join(sandbox.path, 'local', *parts)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as f:
            f.write(bytes(data))
    w = winpath(sandbox.path)
    vars_ = [f'PICONET_DOCUMENTS={w}\\docs', f'PICONET_LOCALAPPDATA={w}\\local', f'PICONET_DRIVER_OUT={w}\\out']
    if size:
        vars_.append(f'AURORA_TEST_SIZE={size}')
    vars_ += [f'{k}={v}' for k, v in (env or {}).items()] + list(secret)
    words = list(words) + ['--mute', '--log'] + (['--data', w + '\\data'] if owner_data else []) + list(args or [])
    argv = ['bash', TESTGAME, 'run', prog.dir] + vars_ + ['--'] + words
    info = dict(info, sandbox=sandbox.path, words=' '.join(words),
                variables=' '.join(v.split('=')[0] for v in vars_) + ' and testgame-lib.sh TG_ENV')
    return argv, os.path.join(sandbox.path, 'out'), w + '\\out', info, prog


XDISPLAYS = range(120, 200)     # the private Xvfb's display numbers (xwrap91.sh's default 91 is other runs')


def _x_lock_pid(n):
    """the PID that /tmp/.X{N}-lock names when that process runs (an X server holds display N), else None"""
    try:
        with open(f'/tmp/.X{n}-lock') as f:
            pid = int(f.read().strip())
    except (OSError, ValueError):
        return None
    return pid if pid > 0 and os.path.exists(f'/proc/{pid}') else None


def free_display(rand=None):
    """a display number no running X server holds (its lock file names no live PID): one a Linux game, so two games
    (this run's, a stopped runner's left over, another agent's) never meet at one display"""
    rand = rand or random.Random()
    for n in rand.sample(list(XDISPLAYS), len(XDISPLAYS)):
        if _x_lock_pid(n) is None:
            return n
    raise StartError(f'every private X display {XDISPLAYS.start}-{XDISPLAYS.stop - 1} is held by a running X server: '
                     'no Linux game was started')


def end_display(n, rec=None):
    """the private Xvfb of display N, when it outlived its wrapper (its parent ended first): SIGKILL to the exact PID
    its lock file names, only when that process is Xvfb on :N"""
    pid = _x_lock_pid(n)
    if pid is None:
        lock = f'/tmp/.X{n}-lock'                    # (a killed Xvfb leaves its lock: this display's, ours, stale)
        try:
            if os.stat(lock).st_uid == os.getuid():
                os.remove(lock)
        except OSError:
            pass
        return
    try:
        with open(f'/proc/{pid}/cmdline', 'rb') as f:
            cmd = f.read().split(b'\0')
    except OSError:
        return
    if not cmd or not os.path.basename(cmd[0].decode(errors='replace')).startswith('Xvfb') or f':{n}'.encode() not in cmd:
        return
    try:
        os.kill(pid, signal.SIGKILL)
        if rec is not None:
            rec['steps'].append(f'SIGKILL to PID {pid} (the private Xvfb :{n}, left by its wrapper)')
    except (ProcessLookupError, PermissionError):
        pass


def linux_start(sandbox, words, exe, size=None, env=None, args=None, owner_data=False, settings=None):
    """the Linux start: the program, LINUX_RT's libaurora-present.so, seeds and fonts copied into the sandbox's game/,
    run by testgame.sh run-linux in XWRAP's private Xvfb (its own display, never the desktop's: the window is shown
    there, to nobody), muted, with every folder a program may write in the sandbox (PICONET_*, HOME, XDG_*, TMPDIR) and
    no desktop bus. Returns (argv, out folder, what was started)."""
    if not exe:
        raise StartError('--linux needs --exe: the Linux program (a build-fast.sh OUT, OUT/linux/ or the program); no '
                         'Linux build is landed')
    prog = exe if os.path.isfile(exe) else os.path.join(exe, 'piconet-native')
    if not os.path.isfile(prog):
        prog = os.path.join(exe, 'linux', 'piconet-native')
    if not os.path.isfile(prog):
        raise StartError(f'no Linux program at {exe} (or its piconet-native, linux/piconet-native)')
    for f in ('libaurora-present.so', 'fonts'):
        if not os.path.exists(os.path.join(LINUX_RT, f)):
            raise StartError(f'the Linux runtime {LINUX_RT} has no {f}. No game was started.')
    if not os.access(XWRAP, os.X_OK):
        raise StartError(f'no Xvfb wrapper {XWRAP}: a Linux test game runs only in its own X display. No game was started.')
    t0 = time.monotonic()
    gdir = sandbox.sub('game')
    shutil.copy2(prog, os.path.join(gdir, 'piconet-native'))
    for f in LINUX_RT_FILES + LINUX_RT_LISTS:
        if os.path.exists(os.path.join(LINUX_RT, f)):
            shutil.copy2(os.path.join(LINUX_RT, f), os.path.join(gdir, f))
    shutil.copytree(os.path.join(LINUX_RT, 'fonts'), os.path.join(gdir, 'fonts'))
    data_words = []
    if owner_data:          # (CHECK RULES: a throwaway copy of the owner's whole data, --data as their start file gives it)
        free_check(os.path.dirname(sandbox.path))
        data = os.path.join(sandbox.path, 'data')
        say(f'copying the owner\'s data (a throwaway copy of {OWNER_DATA}) to {data}')
        t1 = time.monotonic()
        shutil.copytree(OWNER_DATA, data, symlinks=True)
        say(f'the owner\'s data copied in {time.monotonic() - t1:.1f} s')
        settings_disc(os.path.join(data, 'settings.json'), DISC_LINUX, settings)
        data_words = ['--data', data]
    else:
        settings_disc(os.path.join(sandbox.sub('local', 'config', 'piconet'), 'settings.json'), DISC_LINUX, settings)
    warm = linux_warm_cache(sandbox, data if owner_data else None)
    out = sandbox.sub('out')
    sb = sandbox.path
    dpy = free_display()
    vars_ = [f'PICONET_DOCUMENTS={sandbox.sub("docs")}', f'PICONET_LOCALAPPDATA={sb}/local', f'PICONET_DRIVER_OUT={out}',
             f'HOME={sandbox.sub("home")}', f'XDG_DATA_HOME={sandbox.sub("xdg", "data")}',
             f'XDG_CONFIG_HOME={sandbox.sub("xdg", "config")}', f'XDG_CACHE_HOME={sandbox.sub("xdg", "cache")}',
             f'XDG_STATE_HOME={sandbox.sub("xdg", "state")}', f'TMPDIR={sandbox.sub("tmp")}',
             f'DBUS_SESSION_BUS_ADDRESS=unix:path={sb}/no-bus', f'XWRAP_SIZE={size or "1280x800"}',
             f'XWRAP_DPY={dpy}',
             f'PICONET_DISCORD_PIPE={sb}/discord-test-endpoint']   # (a shown start links Discord by rule: to nobody)
    vars_ += [f'{k}={v}' for k, v in (env or {}).items()]
    words = list(words) + ['--mute', '--log'] + data_words + list(args or [])
    argv = ['bash', TESTGAME, 'run-linux', XWRAP, gdir] + vars_ + ['--', os.path.join(gdir, 'piconet-native')] + words
    info = {'program': prog, 'runtime': LINUX_RT, 'sandbox': sb, 'words': ' '.join(words),
            'variables': ' '.join(v.split('=')[0] for v in vars_), 'display': f'Xvfb :{dpy} {size or "1280x800"} (XWRAP)', 'xdisplay': dpy,
            'times': {'sandbox_s': round(time.monotonic() - t0, 1)}, 'cache': warm}
    return argv, out, info


SECRET_SETTINGS = ('playerKey',)


def check_settings(settings):
    """a test's settings (Game.start settings=, a module's START['settings']): a dict of settings.json members, never
    the player's key; raises StartError before anything is started"""
    if settings is None:
        return {}
    if not isinstance(settings, dict):
        raise StartError(f'settings= takes a dict of settings.json members ({{"reducedMotion": True}}), not '
                         f'{type(settings).__name__}. No game was started.')
    bad = [k for k in settings if k in SECRET_SETTINGS]
    if bad:
        raise StartError(f'settings= may not set {", ".join(bad)}: the player\'s key is never a test\'s to give or read '
                         '(it stays the owner\'s, in --owner-data\'s copy only). No game was started.')
    if 'discPath' in settings:
        raise StartError('settings= may not set discPath: the driver chooses the disc (a player who chose it). No game '
                         'was started.')
    return dict(settings)


LINUX_WARM_ROOT = os.path.expanduser('~/projects/mode-notes/driver-linux-warm')   # whole Linux caches, one a runtime
LINUX_RT_FILES = ('libaurora-present.so',)
# (render1-vk25: the renderer's seed, read beside the program; gpu-1 piece 5: its shipped SPIR-V beside it; not in the cache's key)
LINUX_RT_LISTS = ('fzr_imm_seed.bin', 'fzr_imm_told.bin', 'fzr_spirv.bin')
warming = [False]     # (drive warm-linux sets it: a partial cache is given to its own runs only)


def linux_rt_key():
    """the Linux runtime's key: what app_prepgfx.c's stamp holds of it (each file's name, size and time), so a cache
    made for one runtime is only ever given to that one"""
    h = hashlib.sha256()
    for f in LINUX_RT_FILES:
        p = os.path.join(LINUX_RT, f)
        h.update(f.encode() + b'\0')
        if os.path.exists(p):
            st_ = os.stat(p)
            h.update(f'{st_.st_size} {int(st_.st_mtime)}'.encode())
    return h.hexdigest()[:16]


def linux_warm_dir():
    """(the whole cache's folder for this runtime, the partial one's): drive warm-linux makes them"""
    base = os.path.join(LINUX_WARM_ROOT, linux_rt_key())
    return os.path.join(base, 'aur'), os.path.join(base, 'partial')


def linux_warm_cache(sandbox, data=None):
    """the Linux start's Aurora cache, as a Windows start gets the warm one: a copy of this runtime's whole cache (its
    plain look's stamp written: app_prepgfx.c) into the folder the program takes (--data's cache/aur, else
    PICONET_LOCALAPPDATA's cache/piconet/aur). None made yet: the seeds only, said ("drive warm-linux" makes it)."""
    whole, partial = linux_warm_dir()
    dst = os.path.join(data, 'cache', 'aur') if data else os.path.join(sandbox.path, 'local', 'cache', 'piconet', 'aur')
    if not os.path.isfile(os.path.join(whole, 'pipelines-plain.stamp')):
        if warming[0] and os.path.isdir(partial):
            shutil.copytree(partial, dst, symlinks=True)     # (drive warm-linux: the run before's cache goes on)
            return f'partial: a copy of {partial} (drive warm-linux goes on from it)'
        return f'cold: the seeds only (no whole Linux cache for runtime {linux_rt_key()}; drive warm-linux --exe OUT makes it)'
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    t0 = time.monotonic()
    shutil.copytree(whole, dst, symlinks=True)
    return f'warm: a copy of {whole} ({time.monotonic() - t0:.1f} s)'


def settings_disc(path, disc, settings=None):
    """settings.json with the disc chosen (a player who chose the disc) and SETTINGS merged in (as a player who had set
    them before this start): a new one, or the owner's copy with those members set; nothing else of it is read out or
    printed. The player's key never stays in a staged copy (the owner's rule: a copy of their data races without it;
    render1-a4f, 2026-11-24): every SECRET_SETTINGS member is dropped at this write-back"""
    d = {}
    if os.path.exists(path):
        with open(path, encoding='utf-8') as f:
            d = json.load(f)
    for k in SECRET_SETTINGS:
        d.pop(k, None)
    d.update(check_settings(settings))
    d['discPath'] = disc
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8') as f:
        json.dump(d, f, indent=2)


def _at_exit():
    end_all('the process that started it ended')        # (a script's crash too: by exact PID)
    for line in release_programs():
        say(line)


atexit.register(_at_exit)
