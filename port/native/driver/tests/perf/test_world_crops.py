# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""(world-s2) The same frames of the menu's race on several courses, for pictures of two builds side by side (a look, not a
gate): the held clock from the first frame with the exact runs' switches (--demo-seed 1, the draws blocking, the
background race's loads whole: README "Test-only decisions"), so two builds race the same race frame for frame. For each
course of WORLD_CROPS (a comma list, the game's course numbers) Course & Music's card is chosen as a player chooses it,
the sheet closed, and once the demo races there a picture is taken at each of WORLD_CROP_AT's frames after its first
(default 2,600,1500: the start just after the scene load, then two places along the lap; WORLD_CROP_LOAD=N also every N
frames of the switch's scene load), the followed machine's place
printed beside it (the same in both builds, or the frames are not the same). The owner's picture settings without Motion
Blur and High refresh (a still picture each frame); WORLD_CROP_OWNER=1 with them (the owner's own look).
  WORLD_CROPS=1,3,5 port/native/driver/drive run port/native/driver/tests/perf/test_world_crops.py --exe STAGE --out OUT"""
import os

from piconet_driver import expect

COURSES = [int(c) for c in os.environ.get('WORLD_CROPS', '5').split(',') if c]
AT = [int(a) for a in os.environ.get('WORLD_CROP_AT', '2,600,1500').split(',') if a]
LOAD = int(os.environ.get('WORLD_CROP_LOAD', '0'))   # (N: a picture every N frames of the course switch's scene load, 12 at most)
SETTINGS = {'demoCourse': COURSES[0], 'auroraEdges': 4, 'hdr': True, 'perPixelLighting': True, 'auroraTextures': 16,
            'widescreen': 'trueWide', 'raceCamera': 1, 'motionBlur': False, 'auroraHighRefresh': 0}
ENV = {'AURORA_TEST_LOCKSTEP': '1', 'AURORA_DRAWS_BLOCKING': '1', 'GFX_AURORA_WAIT_DRAWN': '1', 'APP_TEST_RACES_WHOLE': '1'}
if os.environ.get('WORLD_CROP_OWNER') == '1':
    SETTINGS.update({'motionBlur': True, 'motionBlurShutter': 4, 'motionBlurStrength': 100, 'auroraHighRefresh': 240,
                     'vrr': True})
    ENV.update({'AURORA_MBLUR': '1', 'APP_TEST_SCREEN_HZ': '240'})
if os.environ.get('WORLD_VIEW'):   # (world-s3) one more view of the held course: APP_TEST_VIEW's x,y,w[,deg]
    ENV['APP_TEST_VIEW'] = os.environ['WORLD_VIEW']
if os.environ.get('WORLD_STATS') == '1':   # (the parts' lines: THE HELD COURSE's among them)
    ENV['AURORA_PART_STATS'] = '600'
START = {'settings': SETTINGS, 'env': ENV, 'args': ['--demo-seed', '1']}


def to_course(game, num):
    if game.state()['scene']['course'] != num:
        game.find(id='main/course_music').click()
        expect(game.find(id='course_music')).state('open')
        card = game.find(id=f'course_music/cards/course_{num}')
        for move in ['ddown'] * 12 + ['dup'] * 24:   # (the list scrolls with the focus: to the card's row)
            if card.exists():
                break
            game.pad().press(move)
            game.wait(still=5)
        card.press()
        expect(card).state('selected')
        game.pad().press('b')
        expect(game.find(id='course_music')).gone()
        f0, k = game.state()['frame'], 0
        while LOAD and k < 12 and (game.state()['scene'].get('loading') or game.state()['scene'].get('course') != num):
            game.advance(LOAD)
            k += 1
            game.shot(f'c{num}-ld{game.state()["frame"] - f0}')   # (the scene load: the switch's frames, the same in both builds)
    game.wait(state=[('scene.course', '==', num), ('scene.loading', '==', False), ('race.demo', '==', True)], frames=1800)


def test_world_crops(game):
    game.wait(page='main', frames=1800)
    for num in COURSES:
        to_course(game, num)
        f0 = game.state()['frame']
        for at in AT:
            now = game.state()['frame']
            if f0 + at > now:
                game.advance(f0 + at - now)
            s = game.state()
            p = game.shot(f'c{num}-at{at}')
            print(f'crop course {num} at {at}: frame {s["frame"]}, pos {s["race"].get("pos")}, speed {s["race"].get("speed")}: '
                  f'{os.path.basename(p)}', flush=True)
