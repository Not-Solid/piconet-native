# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Each thread's CPU and how it waits, state by state (handbook/app.md "How a thread waits"): the game is put in a state
as a player puts it there, then app/tools/threadcpu.exe reads every thread of the program for IDLE_SECS (12) seconds:
its CPU (cycles), its wakes (context switches) and its state and wait reason every 25 ms. A measurement, not a gate:
it fails only when a state cannot be reached. The tables go to IDLE_OUT (a folder of the caller's, Linux path), one
STATE.tsv each, with the driver's frame times over the same seconds (STATE.perf.json); APP_FRAME_TIMES=FILE in the
start's environment (IDLE_FRAME_TIMES, a Windows path) adds a line a frame for the distribution.
  IDLE_OUT=DIR THREADCPU=threadcpu.exe port/native/driver/drive run port/native/driver/tests/perf/test_idle_threads.py \
     --exe OUT [--owner-data] [--size 2560x1440]
Windows only (the tool reads a Windows process); Linux: /proc/PID/task/*/stat, as idle-linux.py does."""
import json
import os
import subprocess

from piconet_driver.errors import WaitTimeout

TOOL = os.path.expanduser(os.environ.get('THREADCPU', '~/projects/idle-threads/tools/threadcpu.exe'))
OUT = os.path.expanduser(os.environ.get('IDLE_OUT', '~/projects/idle-threads/runs/last'))
SECS = float(os.environ.get('IDLE_SECS', '12'))
env = {}
if os.environ.get('IDLE_FRAME_TIMES'):
    env['APP_FRAME_TIMES'] = os.environ['IDLE_FRAME_TIMES']
for k in ('APP_WINDOW_DISPLAY', 'AURORA_CRT_SELFCHECK', 'APP_PRIORITY', 'AURORA_STAGELOG',
          'PICONET_DISCORD_PIPE'):
    if os.environ.get(k):
        env[k] = os.environ[k]
START = {'env': env}
SHARE = True


def sample(game, name):
    """the threads over SECS seconds in the state the game is in now, and the driver's frame times over them"""
    os.makedirs(OUT, exist_ok=True)
    pid = game.proc.win_pid
    assert pid, 'no Windows PID for the game'
    before = game.state()
    r = subprocess.run([TOOL, str(pid), str(SECS)], capture_output=True, text=True, timeout=SECS + 60)
    after = game.state()
    with open(os.path.join(OUT, f'{name}.tsv'), 'w') as f:
        f.write(r.stdout)
        if r.stderr:
            f.write('# stderr: ' + r.stderr)
    with open(os.path.join(OUT, f'{name}.perf.json'), 'w') as f:
        json.dump({'before': before, 'after': after}, f, indent=1)
    assert r.returncode == 0, r.stderr


def test_menu_options_practice(game):
    game.wait(page='main')
    game.wait(still=120)
    sample(game, 'main')
    if os.environ.get('IDLE_ONLY_MAIN'):
        return
    game.find(id='main/options').press()
    game.wait(page='options')
    game.wait(still=30)
    sample(game, 'options')
    game.pad().press('b')
    game.wait(page='main')
    game.find(id='main/practice').press()
    pad = game.pad()
    # the Practice page (no tree yet: handbook/driver.md "Not yet"): its first mode with A, then START until it races
    for _ in range(6):
        try:
            game.wait(state=('scene.kind', '==', 'practice'), frames=240)
            break
        except WaitTimeout:
            pad.press('a')
            try:
                game.wait(state=('scene.kind', '==', 'practice'), frames=240)
                break
            except WaitTimeout:
                pad.press('start')
    game.wait(state=('scene.kind', '==', 'practice'), frames=600)
    game.wait(state=('scene.loading', '==', False), frames=1200)
    game.advance(600)   # (past the countdown: the race on)
    sample(game, 'practice')
    pad.press('start')
    game.wait(state=('race.paused', '==', True), frames=120)
    game.advance(60)
    sample(game, 'practice_paused')
