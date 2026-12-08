# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""(world-s2) Classic (--original-game) pictures of two builds side by side (a look, not a gate), on the held clock with the
exact runs' switches as test_world_crops.py has them, so two builds play the same frames. WORLD_CLASSIC says what:
  demo   the title left alone until the original game's own demo race (mode 10) has raced WORLD_CROP_AT's frames
  story  the save seeded with every chapter cleared (APP_ORIG_SEED=story), then as a player: START at the title, STORY,
         the prologue skipped, chapter WORLD_CHAPTER (default 5: course 41, whose drawing feeds the step) chosen and
         raced (Story's mode 9.140, phase 0x29); a picture at each step and at WORLD_CROP_AT's frames of the race
The original game's mode lines say where it is (classic.py); every step's picture is kept, to see the path taken.
  WORLD_CLASSIC=story port/native/driver/drive run port/native/driver/tests/perf/test_world_classic.py --exe STAGE --out OUT"""
import os

WHAT = os.environ.get('WORLD_CLASSIC', 'demo')
CHAPTER = int(os.environ.get('WORLD_CHAPTER', '5'))
AT = [int(a) for a in os.environ.get('WORLD_CROP_AT', '2,450,900,1500').split(',') if a]
SETTINGS = {'auroraEdges': 4, 'hdr': True, 'perPixelLighting': True, 'auroraTextures': 16, 'widescreen': 'trueWide',
            'motionBlur': False, 'auroraHighRefresh': 0}
ENV = {'AURORA_TEST_LOCKSTEP': '1', 'AURORA_DRAWS_BLOCKING': '1', 'GFX_AURORA_WAIT_DRAWN': '1', 'APP_TEST_RACES_WHOLE': '1'}
if WHAT == 'story':
    ENV['APP_ORIG_SEED'] = 'story'
if os.environ.get('WORLD_STATS') == '1':
    ENV['AURORA_PART_STATS'] = '600'
STEPS = os.environ.get('WORLD_CLASSIC_STEPS') == '1'   # (a picture at each step of the path: to see it, at a cost in time)
START = {'settings': SETTINGS, 'env': ENV, 'args': ['--original-game'], 'frames': 3000}


def say(game, what):
    c = game.classic()
    print(f'classic {what}: frame {game.state()["frame"]}, mode {c.get("mode")}.{c.get("sub")}, phase '
          f'{c.get("phase")}, clock {c.get("clock")}', flush=True)


def until_mode(game, mode, most, step=30, sub=None):
    for _ in range(most // step):
        c = game.classic()
        if c.get('mode') == mode and (sub is None or c.get('sub') == sub):
            return True
        game.advance(step)
    return False


def race_shots(game, name):
    f0 = game.state()['frame']
    for at in AT:
        now = game.state()['frame']
        if f0 + at > now:
            game.advance(f0 + at - now)
        game.shot(f'{name}-at{at}')
        say(game, f'{name} at {at}')


def test_world_classic(game):
    pad = game.pad()
    shot = game.shot if STEPS else (lambda name: None)
    if WHAT == 'demo':
        assert until_mode(game, 10, 3000), 'the title never came'
        say(game, 'title')
        for _ in range(200):   # (the title's demo: a race in the title's own mode, 10.156, phase 0x29, its clock running)
            c = game.classic()
            if c.get('phase') == 0x29 and (c.get('clock') or 0) > 0:
                break
            game.advance(60)
        say(game, 'demo race')
        assert game.classic().get('phase') == 0x29, 'no demo race'
        race_shots(game, 'cdemo')
        return
    def at(frame):   # (the smoke gate's story path, its frames: START 580, down 700, right 760, A 820 880 940)
        now = game.state()['frame']
        if frame > now:
            game.advance(frame - now)
    at(560)
    say(game, 'title')
    shot('s0-title')
    at(580)
    pad.press('start', frames=6)
    at(700)
    shot('s1-select-mode')
    pad.press('ddown', frames=6)
    at(760)
    pad.press('dright', frames=6)
    at(815)
    shot('s2-story-cursor')
    for f in (820, 880, 940):
        at(f)
        pad.press('a', frames=6)
    ok = until_mode(game, 9, 600)
    say(game, 'story')
    shot('s3-story')
    assert ok, 'Story not entered'
    for k in range(40):   # (the prologue's movie, the chapter list: START / A until the chapter list holds)
        game.advance(60)
        c = game.classic()
        if k % 4 == 0:
            shot(f's4-{k}')
            say(game, f'after {k}')
        if c.get('mode') == 9 and k >= 6:
            break
        pad.press('start', frames=6)
    shot('s5-chapters')
    for _ in range(CHAPTER):   # (the list starts at the prologue)
        pad.press('dright', frames=6)
        game.advance(30)
    shot('s6-chapter')
    for k in range(12):   # (the chapter, then whatever it asks: A until its race)
        pad.press('a', frames=6)
        game.advance(90)
        c = game.classic()
        say(game, f'a {k}')
        shot(f's7-{k}')
        if (c.get('mode'), c.get('sub')) == (9, 140):   # (a chapter's race: Story's own mode 9.140)
            break
    for _ in range(60):
        c = game.classic()
        if (c.get('mode'), c.get('sub'), c.get('phase')) == (9, 140, 0x29) and (c.get('clock') or 0) > 0:
            break
        game.advance(60)
    say(game, 'chapter race')
    assert game.classic().get('phase') == 0x29, 'the chapter never raced'
    pad.hold('a')   # (accelerating the whole race: along the course, past what its drawing starts)
    race_shots(game, f'cst{CHAPTER}')
