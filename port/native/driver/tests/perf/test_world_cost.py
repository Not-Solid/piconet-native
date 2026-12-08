# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""(world-1, world-s1, world-s2) The course's cost at the owner's settings (a measurement, not a gate): the menu's race (the demo,
30 machines) on course WORLD_COURSE (default 5) for 3,600 shown frames, with the owner's picture settings (r070-owner-data's
settings.json: MSAA 4, anisotropy 16, HDR, VRR, per-pixel lighting, true wide, Motion Blur shutter 4 strength 100; not their
texture pack), High refresh "Up to 240" on a screen said to run at 240 Hz (APP_TEST_SCREEN_HZ), Motion Blur on (AURORA_MBLUR=1),
the GPU's time by pass (AURORA_GPU_PASSES=1: "[vk] gpu passes" every 600 frames) and the game thread's drawing by kind
(APP_DRAW_PARTS=1). Check in each log that the settings applied ("the picture's settings: MSAA 4 ..."). Compare GPU times of
runs made back to back with no other game running only. The demo's draw is fixed (WORLD_SEED, default 1),
so two builds race the same races (not frame for frame: the clock is not held).
  WORLD_COURSE=21 port/native/driver/drive run port/native/driver/tests/perf/test_world_cost.py --exe STAGE --out OUT"""
import os

COURSE = int(os.environ.get('WORLD_COURSE', '5'))
ENV = {'AURORA_MBLUR': '1', 'AURORA_GPU_PASSES': '1', 'APP_TEST_SCREEN_HZ': '240', 'APP_DRAW_PARTS': '1'}
SETTINGS = {'demoCourse': COURSE, 'auroraHighRefresh': 240, 'motionBlur': True, 'auroraEdges': 4, 'hdr': True,
            'perPixelLighting': True, 'auroraTextures': 16, 'vrr': True, 'motionBlurShutter': 4, 'motionBlurStrength': 100,
            'widescreen': 'trueWide', 'raceCamera': 1}
if os.environ.get('WORLD_VIEW'):   # (world-s3) one more view of the held course: APP_TEST_VIEW's x,y,w[,deg]
    ENV['APP_TEST_VIEW'] = os.environ['WORLD_VIEW']
if os.environ.get('WORLD_STATS') == '1':   # (world-s2) the parts' lines (THE HELD COURSE's among them): a check, not for timing
    ENV['AURORA_PART_STATS'] = '600'
if os.environ.get('WORLD_TSC') == '1':   # (world-s4) the packets' own clock (GFX_ROW_TSC): the game thread's cost of the other views'
    ENV['GFX_ROW_TSC'] = '1'             # machines ("gfx: (world-s4) THE MACHINES FOR OTHER VIEWS"); its clock reads cost: not for GPU timing
SHOTS = int(os.environ.get('WORLD_SHOTS', '0'))   # (world-s2) N pictures across the run (the menu over the race)
SEED = os.environ.get('WORLD_SEED', '1')   # (world-s2) the demo's draw fixed (--demo-seed): two builds race the same races; 0 unseeded
START = {'settings': SETTINGS, 'env': ENV, 'args': ['--demo-seed', SEED] if SEED != '0' else []}


def test_world_cost(game):
    game.wait(page='main')
    game.wait(state=[('scene.course', '==', COURSE), ('race.demo', '==', True)], frames=1200)
    f0 = game.state()['frames']['shown']
    for i in range(SHOTS):
        game.wait(state=('frames.shown', '>=', f0 + 3600 * (i + 1) // (SHOTS + 1)), frames=3700)
        game.shot(f'course{COURSE}-{i}')
    game.wait(state=('frames.shown', '>=', f0 + 3600), frames=3700)
    print(f'world cost course {COURSE}: frames {f0}..{game.state()["frames"]["shown"]}', flush=True)
