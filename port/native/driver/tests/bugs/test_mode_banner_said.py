# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A mode's stock_banner is said: Knockout's beep each second under DANGER (`stock_banner seat, TICK` in the rule "Warn
the last racer", external/protocol quickplay/knockout.fzmode) is the timed race's countdown beep 0xA9092700, played by
the mode point's mode_banners (sim_rules_modehud.c; the image's sites_modehud.py). Before 0.7.34 the native program
had no mode_banners: no stock_banner was ever raised or said (0.6.5's image said them all).
Two games: the menu's Practice raced as Knockout with its first cut at 20 s, written out as a launch file
(APP_RACE_LAUNCH_OUT); that race again from the file with the image's test logs on (debug.dump at a step the race never
reaches), so every sound start of the game's thread is a log line `sim: sound ID at step N` (sim_rules_mute.c). The
racer gives no input after the rolling start's GO, so it is last from the warning's start to the cut: the beep is said
once a second through the warning, never in a step run again.
  port/native/driver/drive run port/native/driver/tests/bugs/test_mode_banner_said.py --exe OUT"""
import glob
import json
import os
import re
import shutil

from piconet_driver import Game
from piconet_driver.start import DISC_WIN

RUN_DIR = os.environ.get('BANNER_SAID_DIR', '/mnt/d/FZero/banner-said-run')
RUN_AS_GAME = os.environ.get('BANNER_SAID_DIR_AS_GAME', 'D:/FZero/banner-said-run')
TICK = 'A9092700'
FIRST_CUT_STEPS = 20 * 60
WARN_FROM = 5          # knockout.fzmode's warn_from default: seconds before the cut


def start_opts():
    """the run's own program and options (as test_tv_race.py takes them), without what this test sets"""
    opts = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
    return {k: v for k, v in opts.items() if k not in ('args', 'settings', 'pictures', 'name', 'trace', 'frames',
                                                       'cap_s', 'env')}, dict(opts.get('env') or {})


def log_of(g):
    with open(os.path.join(g.trace.dir, 'game.log'), encoding='utf-8', errors='replace') as f:
        return f.read()


def test_knockout_tick_said():
    shutil.rmtree(RUN_DIR, ignore_errors=True)
    os.makedirs(RUN_DIR)
    o, env = start_opts()
    # 1. the menu's Practice as Knockout, the first cut at 20 s: its launch file
    with Game.start(name='banner-said-menu', pictures='off', env=dict(env, APP_RACE_LAUNCH_OUT=RUN_AS_GAME + '/ko'),
                    **o) as g:
        g.wait(page='main')
        g.find(id='main/practice').press()
        g.wait(page='practice')
        g.find(id='practice/modes/knockout').click()
        g.wait(until={'node': {'id': 'practice/settings', 'label': 'Knockout'}})
        row = g.find(id='practice/settings/first_cut')
        row.set(re.sub(r'\d+', '20', row.node().get('value', ''), count=1))
        g.find(id='practice/settings/start').click()
        g.wait(frames=1500, until={'node': {'id': 'race/map'}})
    files = sorted(glob.glob(os.path.join(RUN_DIR, 'ko-*.json')))
    assert files, f'no launch file written to {RUN_DIR} (APP_RACE_LAUNCH_OUT)'
    with open(files[-1], encoding='utf-8') as f:
        launch = json.load(f)
    setup = launch['match']['match']['setup']
    assert setup['mode']['params'][1] == FIRST_CUT_STEPS, setup['mode']['params']
    launch['debug'] = {'dump': {'step': 900000, 'prefix': RUN_AS_GAME + '/never'}}
    with open(os.path.join(RUN_DIR, 'ko-logs.json'), 'w', encoding='utf-8') as f:
        json.dump(launch, f)
    # 2. that race from the file, the image's test logs on, past the first cut
    with Game.start(name='banner-said-race', pictures='off', env=env,
                    args=['--disc', DISC_WIN, '--frames', '6000', '--config', RUN_AS_GAME + '/ko-logs.json'], **o) as g:
        for _ in range(40):
            g.advance(150)
            m = re.findall(r'race clock (\d+)', log_of(g))
            if m and int(m[-1]) > FIRST_CUT_STEPS + 120:
                break
        text = log_of(g)
    said = [(int(s), rest) for v, s, rest in re.findall(r'sim: sound ([0-9A-F]{8}) at step (\d+)(.*)', text) if v == TICK]
    print(f'{TICK} said: {said}')
    assert 'sim: sound ' in text, 'no sound lines: the image logs were not on (debug.dump)'
    first = [s for s, rest in said if 'run again' not in rest]
    assert len(first) >= WARN_FROM - 1, f'the warning\'s beep said {len(first)} times, not once a second: {said}'
    assert all(b - a == 60 for a, b in zip(first, first[1:])), f'the beeps are not a second apart: {first}'
    shutil.rmtree(RUN_DIR, ignore_errors=True)
