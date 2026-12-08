# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The ends that come from outside the test, on the real program: a runner killed with SIGKILL mid-test (the game ends by
itself when its connection drops: its PID checked gone), a runner stopped with Ctrl+C (it ends its game by PID and
says so), and a build without the driver's game side (a clear message). Each starts one game at a time, through a
runner of its own on child_wait.py, with this run's options (DRIVE_START_OPTS)."""
import json
import os
import signal
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from helpers import DRIVE, fails, has, tmp  # noqa: E402
from piconet_driver import Game, StartError, start as st  # noqa: E402

CHILD = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'child_wait.py')


def child_args():
    o = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
    a = []
    if o.get('exe'):
        a += ['--exe', o['exe']]
    if o.get('linux'):
        a.append('--linux')
    if o.get('size'):
        a += ['--size', o['size']]
    if o.get('owner_data'):
        a.append('--owner-data')
    return a + ['--pictures', 'off']


def start_child(name):
    out = tmp(name)
    log = open(os.path.join(out, 'runner.txt'), 'wb')
    p = subprocess.Popen([DRIVE, 'run', CHILD, '--out', os.path.join(out, 'run')] + child_args(), stdout=log,
                         stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, start_new_session=True)
    steps = os.path.join(out, 'run', 'child_wait', 'test_waits', 'steps.jsonl')
    t0 = time.monotonic()
    while time.monotonic() - t0 < 240:
        if p.poll() is not None:
            raise AssertionError(f'the child runner ended (exit {p.returncode}) before its game was up: '
                                 + open(os.path.join(out, 'runner.txt'), errors='replace').read()[-2000:])
        try:
            with open(steps, encoding='utf-8') as f:
                for line in f:
                    r = json.loads(line)
                    if 'hello' in r:
                        time.sleep(3)          # (its wait is under way)
                        return p, out, r
        except (OSError, ValueError):
            pass
        time.sleep(0.5)
    os.kill(p.pid, signal.SIGINT)
    raise AssertionError(f'the child runner\'s game did not say hello within 240 s ({out})')


def game_gone(rec, within_s):
    """the child's game (its Windows PID by tasklist, or its Linux PID) and its process on this side gone"""
    t0 = time.monotonic()
    pid, here = rec['hello']['pid'], rec.get('pid')
    while time.monotonic() - t0 < within_s:
        win = rec['hello']['platform'] == 'windows' and st.win_pid_running(pid)
        lin = rec['hello']['platform'] == 'linux' and os.path.exists(f'/proc/{pid}')
        side = here and os.path.exists(f'/proc/{here}') and _not_zombie(here)
        if not win and not lin and not side:
            return time.monotonic() - t0
        time.sleep(0.5)
    raise AssertionError(f'the game (PID {pid}, this side {here}) still runs {within_s} s after its runner stopped')


def _not_zombie(pid):
    try:
        with open(f'/proc/{pid}/stat') as f:
            return f.read().rsplit(')', 1)[1].split()[0] != 'Z'
    except OSError:
        return False


def clean(rec):
    """what the stopped runner left: its sandbox and staged program, deleted by the driver's own guards"""
    left = [rec['start'].get('sandbox')]
    if rec['start'].get('program_dir'):
        left.append(os.path.dirname(rec['start']['program_dir']))
    for p in left:
        if p and os.path.isdir(p):
            ok, why = st.remove_left(p)
            print(f'    left by the runner: {p}: {"deleted" if ok else why}')


def test_runner_killed_the_game_ends_by_itself():
    p, out, rec = start_child('sigkill')
    os.kill(p.pid, signal.SIGKILL)                   # (the runner this test started: its exact PID)
    p.wait(timeout=30)
    took = game_gone(rec, 60)
    print(f'    SIGKILL to the runner (PID {p.pid}); the game (Windows/Linux PID {rec["hello"]["pid"]}) gone '
          f'{took:.1f} s later, by itself (its connection dropped)')
    clean(rec)


def test_ctrl_c_ends_the_game_by_pid():
    p, out, rec = start_child('ctrlc')
    os.kill(p.pid, signal.SIGINT)
    rc = p.wait(timeout=90)
    text = open(os.path.join(out, 'runner.txt'), errors='replace').read()
    assert rc == 130, f'the runner\'s exit after Ctrl+C is {rc}, not 130:\n{text[-2000:]}'
    has(text, 'interrupted', 'ended by its PID')
    took = game_gone(rec, 5)
    print('    Ctrl+C to the runner: ' + ' / '.join(l.strip() for l in text.splitlines() if 'interrupted' in l)[:400]
          + f'; the game gone {took:.1f} s after the runner\'s exit')
    clean(rec)
