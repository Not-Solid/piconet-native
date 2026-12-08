# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The end by exact PID in every exit path (the fake game is the harmless stand-in), the Windows PID's check and its
Stop-Process path (PING.EXE as the stand-in), the owner check and the cap check before every game (an owner try faked
by DRIVE_OWNER_ROOT, a folder of the selftest's own: never an owner folder), the free space, and the sandbox's deletion
guards."""
import os
import signal
import subprocess
import sys
import threading
import time

from helpers import DRIVE, DRIVER, fails, fake, gone, has, tmp
from piconet_driver import Game, StartError, StartRefused, start as st


def write_test(folder, body, start=None):
    p = os.path.join(folder, 'test_stand_in.py')
    with open(p, 'w') as f:
        f.write('import os, time\n')
        if start:
            f.write(f'START = {start!r}\n')
        f.write(body)
    return p


def runner(path, out, *extra):
    return subprocess.Popen([DRIVE, 'run', path, '--fake', '--pictures', 'off', '--out', out, *extra],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True,
                            env=dict(os.environ, PIDFILE=os.path.join(out, 'pid')))


def wait_pid(out, s=20):
    p = os.path.join(out, 'pid')
    t0 = time.monotonic()
    while time.monotonic() - t0 < s:
        if os.path.exists(p) and open(p).read().strip():
            return int(open(p).read())
        time.sleep(0.05)
    raise AssertionError(f'the test never wrote its game\'s PID to {p}')


PIDTEST = '''
def test_runs_on(game):
    open(os.environ['PIDFILE'], 'w').write(str(game.proc.pid))
    for _ in range(4000):
        game.advance(1)
        time.sleep(0.01)
'''


def test_end_after_a_passed_test():
    g = fake('passed')
    pid = g.proc.pid
    end = g.close(passed=True)
    assert end['quit'] == 'asked' and gone(pid) and end['sandbox'] == 'deleted', end


def test_end_after_failures_in_the_runner():
    """a failed assert, an exception and a timeout: each test's game ended by its PID, its sandbox kept"""
    d = tmp('failures')
    p = write_test(d, '''
def test_assert(game):
    open(os.environ['PIDFILE'] + '1', 'w').write(str(game.proc.pid))
    assert game.state().scene.kind == "race"

def test_exception(game):
    open(os.environ['PIDFILE'] + '2', 'w').write(str(game.proc.pid))
    raise RuntimeError("the test's own bug")

def test_timeout(game):
    open(os.environ['PIDFILE'] + '3', 'w').write(str(game.proc.pid))
    game.wait(page="lobby", frames=10)
''')
    out = os.path.join(d, 'out')
    r = runner(p, out)
    text = r.communicate(timeout=60)[0].decode()
    assert r.returncode == 1, text
    has(text, 'FAIL  test_stand_in.py::test_assert', 'assertion failed at', 'assert game.state().scene.kind == "race"',
        'FAIL  test_stand_in.py::test_exception', "RuntimeError: the test's own bug",
        'FAIL  test_stand_in.py::test_timeout', "game.wait(page='lobby', frames=10) ran out after 10 frames",
        'sandbox kept: ', 'drive: 0 of 3 passed')
    for i in (1, 2, 3):
        pid = int(open(os.path.join(out, 'pid') + str(i)).read())
        assert gone(pid), f'test {i}: the fake game {pid} still runs'
    kept = [l.split('kept: ', 1)[1].strip() for l in text.splitlines() if 'sandbox kept: ' in l]
    assert len(kept) == 3 and all(os.path.isdir(k) for k in kept), text


def test_ctrl_c_and_sigterm_to_the_runner():
    for sig in (signal.SIGINT, signal.SIGTERM):
        d = tmp(f'sig{sig.value}')
        out = os.path.join(d, 'out')
        os.makedirs(out)
        r = runner(write_test(d, PIDTEST), out)
        pid = wait_pid(out)
        os.kill(r.pid, sig)
        text = r.communicate(timeout=30)[0].decode()
        assert r.returncode == 130, (sig, r.returncode, text)
        has(text, 'interrupted', 'ended by its PID')
        assert gone(pid), f'{sig.name}: the fake game {pid} still runs'


def test_a_hung_game_when_the_runner_is_interrupted():
    """the game does not answer and cannot see its connection end: only the end by PID can stop it"""
    d = tmp('hungint')
    out = os.path.join(d, 'out')
    os.makedirs(out)
    p = write_test(d, '''
def test_hangs(game):
    open(os.environ['PIDFILE'], 'w').write(str(game.proc.pid))
    game.advance(1)
''', start={'fake': {'misbehave': 'hang', 'on': 'advance'}, 'watchdog_s': 120})
    r = runner(p, out)
    pid = wait_pid(out)
    time.sleep(0.5)
    t0 = time.monotonic()
    os.kill(r.pid, signal.SIGINT)
    r.communicate(timeout=30)
    assert gone(pid) and time.monotonic() - t0 < 10, 'the hung game outlived the interrupted runner'


def test_runner_killed_outright():
    """SIGKILL to the runner (no handler runs): the game sees its connection end and ends itself"""
    d = tmp('sigkill')
    out = os.path.join(d, 'out')
    os.makedirs(out)
    r = runner(write_test(d, PIDTEST), out)
    pid = wait_pid(out)
    os.kill(r.pid, signal.SIGKILL)
    r.communicate(timeout=10)
    assert gone(pid, 10), f'the fake game {pid} outlived its killed runner'


def test_crash_of_a_script_using_the_client():
    """an uncaught exception in a script that holds a hung game: atexit ends it by its PID"""
    d = tmp('crash')
    pidf = os.path.join(d, 'pid')
    code = f'''
import sys, threading, time
sys.path.insert(0, {DRIVER!r})
from piconet_driver import Game
g = Game.start(fake={{'misbehave': 'hang', 'on': 'advance'}}, trace={os.path.join(d, 'trace')!r}, pictures='off',
               watchdog_s=120)
open({pidf!r}, 'w').write(str(g.proc.pid))
def bg():
    try:
        g.advance(1)
    except Exception:
        pass                  # (its game is ended at the exit: the thread's error is not this test's)
threading.Thread(target=bg, daemon=True).start()
time.sleep(0.5)
raise RuntimeError('the script crashes')
'''
    r = subprocess.run([sys.executable, '-I', '-c', code], capture_output=True, timeout=60)
    assert r.returncode == 1 and b'the script crashes' in r.stderr, r.stderr
    pid = int(open(pidf).read())
    assert gone(pid), f'the hung fake game {pid} outlived the crashed script'


def wsl():
    return os.path.exists('/mnt/c/Windows/System32/PING.EXE') and os.path.exists('/proc/sys/fs/binfmt_misc/WSLInterop')


def test_windows_pid_checked_gone_and_stopped():
    """PING.EXE as the stand-in for the program: the Windows PID found by its folder, the guard against another
    folder (no stop), Stop-Process -Id for one still running from its folder, tasklist.exe says it is gone"""
    if not wsl():
        print('    (not under WSL: skipped)')
        return
    d = tmp('winpid')
    p = st.Process(['/mnt/c/Windows/System32/PING.EXE', '-n', '60', '127.0.0.1'], dict(os.environ),
                   os.path.join(d, 'ping.log'), cwd='/mnt/c')
    p.win_image = 'PING.EXE'
    p.win_dir = 'C:\\Windows\\System32'
    try:
        t0 = time.monotonic()
        wp = None
        while wp is None and time.monotonic() - t0 < 20:
            wp = p._find_win_pid()
        assert wp, 'PING.EXE not found by its folder'
        assert st.win_pid_running(wp, 'PING.EXE'), 'tasklist.exe does not show the stand-in'
        p.win_pid = wp
        p.win_dir = 'C:\\Nowhere'                    # (not our folder: never stopped)
        rec = {'steps': []}
        w = p._end_windows(rec)
        assert not any('Stop-Process' in s for s in rec['steps']) and st.win_pid_running(wp, 'PING.EXE'), (w, rec)
        p.win_dir = 'C:\\Windows\\System32'          # (ours: stopped by its PID while this side still runs)
        rec = {'steps': []}
        w = p._end_windows(rec)
        assert w['gone'] and f'Stop-Process -Id {wp}' in ' '.join(rec['steps']), (w, rec)
        assert not st.win_pid_running(wp, 'PING.EXE')
    finally:
        end = p.end('selftest')
    assert end['gone'] and end['win']['gone'], end


def test_cap_check_refuses_and_counts():
    d = tmp('cap')
    stand = os.path.join(d, 'tasklist')

    def lines(n):
        with open(stand, 'w') as f:
            f.write('#!/bin/sh\necho\necho "Image Name                     PID Session Name        Session#    Mem Usage"\n')
            for i in range(n):
                f.write(f'echo "piconet-native.exe          {1000 + i} Console                    1    512,000 K"\n')
            if n == 0:
                f.write('echo "INFO: No tasks are running which match the specified criteria."\n')
        os.chmod(stand, 0o755)
    lines(6)                                         # 3 games: refused at the cap 3 ("fewer than")
    e = fails(StartError, st.cap_check, cap=3, wait_s=0, tasklist=stand)
    has(e.message, 'no game slot: 3 games run (6 piconet-native.exe processes, 2 a game',
        'fewer than the cap, DRIVE_GAME_CAP=3', 'piconet-native.exe          1000')
    lines(5)                                         # an odd count rounds up: 3 games
    fails(StartError, st.cap_check, cap=3, wait_s=0, tasklist=stand)
    lines(4)
    assert st.cap_check(cap=3, wait_s=0, tasklist=stand) == (4, 2)
    lines(0)
    assert st.cap_check(cap=3, wait_s=0, tasklist=stand) == (0, 0)
    old = os.environ.get('DRIVE_GAME_CAP')
    try:
        os.environ.pop('DRIVE_GAME_CAP', None)
        assert st.game_cap() == 3                    # the default: the owner's game and at most 2 others
        os.environ['DRIVE_GAME_CAP'] = '4'
        lines(6)
        assert st.cap_check(wait_s=0, tasklist=stand) == (6, 3)
        os.environ['DRIVE_GAME_CAP'] = 'two'
        has(fails(StartError, st.game_cap).message, "DRIVE_GAME_CAP='two'", 'No game was started')
    finally:
        os.environ.pop('DRIVE_GAME_CAP', None)
        if old is not None:
            os.environ['DRIVE_GAME_CAP'] = old
    with open(stand, 'w') as f:
        f.write('#!/bin/sh\necho "ERROR: something"\nexit 1\n')
    e = fails(StartError, st.cap_check, cap=2, wait_s=0, tasklist=stand)
    has(e.message, 'the cap check gave no answer it can read', 'No game was started')


def owner_root(*fresh, old=()):
    """a stand-in for D:\\FZero (DRIVE_OWNER_ROOT): FOLDER/last-run.txt written now for each of FRESH, 200 s ago for OLD"""
    root = tmp('owner')
    for name, age in [(n, 0) for n in fresh] + [(n, 200) for n in old]:
        os.makedirs(os.path.join(root, name))
        p = os.path.join(root, name, 'last-run.txt')
        open(p, 'w').close()
        t = time.time() - age
        os.utime(p, (t, t))
    return root


def test_owner_check_refuses_at_once():
    # clear: no try folder, a stale owner log, a fresh log in a folder that is no owner try
    assert st.owner_playing(owner_root('driver-runs', 'render1-b5d-runs', old=('r070-owner-try', 'menu-dev'))) is None
    st.owner_check(owner_root(old=('ctrack1-try2',)))
    for name in ('r070-owner-try', 'x-owner-try3', 'menu-dev', 'ctrack1-try2', 'ctrack2-try', 'gen-drive-try1',
                 'rand1-try'):
        root = owner_root(name, 'driver-runs')
        t0 = time.monotonic()
        e = fails(StartRefused, st.owner_check, root)
        assert time.monotonic() - t0 < 2 and e.rc == 3 and isinstance(e, StartError), (name, e.rc)    # (no wait)
        has(e.message, 'REFUSED: the owner is playing', os.path.join(root, name, 'last-run.txt'), 'No game was started')
    e = fails(StartRefused, st.owner_check, os.path.join(tmp('owner'), 'no-such-folder'))   # (unreadable: refused)
    has(e.message, 'the owner check could not read', 'No game was started')


def test_game_ceiling_refuses_at_once():
    stand = os.path.join(tmp('ceiling'), 'tasklist')
    with open(stand, 'w') as f:
        f.write('#!/bin/sh\necho\n' + ''.join(f'echo "piconet-native.exe          {2000 + i} Console      1  512,000 K"\n'
                                              for i in range(15)))
    os.chmod(stand, 0o755)
    t0 = time.monotonic()
    e = fails(StartRefused, st.cap_check, cap=20, wait_s=300, tasklist=stand)   # (8 games: above any cap, no wait)
    assert time.monotonic() - t0 < 30 and e.rc == 4, e.rc
    has(e.message, 'REFUSED: 8 games run on the PC (15 piconet-native.exe processes', 'with 8 or more no game starts',
        'piconet-native.exe          2014')


def test_every_game_start_checks_the_owner_first():
    """Game.start of a real program runs the owner check, then the cap check, before each game (the cap check and
    everything after it stood in for, so that nothing here can stage or start a program)"""
    saved = {k: getattr(st, k) for k in ('cap_check', 'take_game_lock')}
    old = os.environ.get('DRIVE_OWNER_ROOT')

    class PastTheOwner(Exception):
        pass

    def cap_stand_in(*a, **k):
        raise PastTheOwner('the cap check ran')
    try:
        st.cap_check, st.take_game_lock = cap_stand_in, lambda path=None: None
        sb = tmp('start')
        for fresh, want in ((False, PastTheOwner), (True, StartRefused), (False, PastTheOwner), (True, StartRefused)):
            os.environ['DRIVE_OWNER_ROOT'] = owner_root(*(['r070-owner-try'] if fresh else []), 'driver-runs')
            e = fails(want, Game.start, exe=os.path.join(sb, 'no-program'), name='owner-check', pictures='off',
                      trace=os.path.join(tmp('start'), 'trace'), sandbox_root=sb)
            if fresh:
                assert e.rc == 3 and 'REFUSED: the owner is playing' in e.message, e
        assert os.listdir(sb) == [], os.listdir(sb)         # (no sandbox was made)
    finally:
        for k, v in saved.items():
            setattr(st, k, v)
        os.environ.pop('DRIVE_OWNER_ROOT', None)
        if old is not None:
            os.environ['DRIVE_OWNER_ROOT'] = old


def test_runner_stops_at_a_refusal():
    """a refused start stops the run: the refused test is said, no later test runs, `drive` exits 3"""
    d = tmp('refusal')
    mark = os.path.join(d, 'later-test-ran')
    path = write_test(d, f'''
from piconet_driver import start as st


def test_a_start():
    st.start_checks()
    raise AssertionError('the start was not refused')


def test_b_later():
    open({mark!r}, 'w').close()
''')
    r = subprocess.run([DRIVE, 'run', path, '--fake', '--pictures', 'off', '--out', os.path.join(d, 'out')],
                       capture_output=True, text=True, timeout=120, stdin=subprocess.DEVNULL,
                       env=dict(os.environ, DRIVE_OWNER_ROOT=owner_root('r070-owner-try')))
    assert r.returncode == 3, (r.returncode, r.stdout, r.stderr)
    has(r.stdout, 'REFUSED  test_stand_in.py::test_a_start', 'REFUSED: the owner is playing', '0 of 2 passed',
        '(1 not run)', 'drive: stopped, exit 3')
    assert not os.path.exists(mark), r.stdout


def test_free_space_refused():
    e = fails(StartError, st.free_check, tmp('df'), need_gb=10 ** 9)
    has(e.message, 'GB free on the disk of', 'refuses under 1000000000 GB', 'No game was started')


def test_sandbox_guards():
    root = tmp('sandbox')
    # a folder this process did not make
    other = os.path.join(root, 'other')
    os.mkdir(other)
    with open(os.path.join(other, st.MARKER), 'w') as f:
        f.write('tok\n')
    ok, why = st.remove_sandbox(other, 'tok')
    assert not ok and 'not made by this process' in why and os.path.isdir(other), why
    # the marker gone
    sb = st.Sandbox(root, 'nomarker', 'tok1')
    os.remove(os.path.join(sb.path, st.MARKER))
    ok, why = sb.remove()
    assert not ok and 'no marker file' in why and os.path.isdir(sb.path), why
    # another run's token
    sb = st.Sandbox(root, 'othertoken', 'tok2')
    with open(os.path.join(sb.path, st.MARKER), 'w') as f:
        f.write('someone-else\n')
    ok, why = sb.remove()
    assert not ok and 'another run' in why, why
    # reached through a link
    sb = st.Sandbox(root, 'real', 'tok3')
    link = os.path.join(root, 'link-to-real')
    os.symlink(sb.path, link)
    ok, why = st.remove_sandbox(link, 'tok3')
    assert not ok and 'is a link' in why and os.path.isdir(sb.path), why
    # a link inside is removed as a link, never followed
    outside = os.path.join(root, 'outside')
    os.mkdir(outside)
    keepme = os.path.join(outside, 'keep.txt')
    open(keepme, 'w').write('the owner\'s file')
    os.symlink(outside, os.path.join(sb.path, 'link-out'))
    os.makedirs(os.path.join(sb.path, 'a', 'b'))
    os.symlink(keepme, os.path.join(sb.path, 'a', 'b', 'file-link'))
    ok, why = sb.remove()
    assert ok, why
    assert not os.path.exists(sb.path) and os.path.isfile(keepme) and open(keepme).read() == 'the owner\'s file'


def test_failed_test_keeps_its_sandbox():
    g = fake('keep')
    path = g.sandbox.path
    end = g.close(passed=False)
    assert os.path.isdir(path) and end['sandbox'] == f'kept: {path}', end


def test_only_a_local_server():
    from piconet_driver import Game
    for args, env in ((['--lobby', 'wss://play.piconet.live/ws'], None), (None, {'PICONET_SERVER': 'wss://x.fly.dev/ws'})):
        e = fails(StartError, Game.start, fake={}, args=args, env=env, trace=os.path.join(tmp('lobby'), 't'))
        has(e.message, 'a test game reaches only a local server', 'No game was started')
    st.local_only(['--lobby', 'ws://127.0.0.1:8787/ws'], {'PICONET_SERVER': 'ws://localhost:8787'})
    assert 'PICONET_SERVER' not in st.clean_env({'PICONET_SERVER': 'x', 'HOME': '/h'})
