# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""(worm-1) THE ANIMATED MODELS: the same frames of the models the game poses every frame, for pictures of two builds side by
side (a look), and THE HELD CHECK over them (a gate: no FAILURE line; its stitched counts say a list naming a matrix slot that
holds no bone of its model, or a slot the palette lacks). A STITCHED model (GCMF attribute 4: the venue creatures, the
pilots) puts each vertex on a bone the game loads into one of 8 matrix slots, mesh after mesh, a slot keeping its bone until
loaded again (lib/fzr/sticky_bones.hpp); before worm-1 the renderer took the model's table where a mesh's table left a slot
out, and Sand Ocean's worm and the close-up pilots drew parts on other bones. The held clock from the first frame with the
exact runs' switches (test_world_crops.py's), the race's seeds fixed (APP_RACE_SEED=1), the game's AI driving
(APP_RACE_AUTOPILOT=1), the owner's picture settings without Motion Blur and High refresh (ANIM_MB=1: Motion Blur on).
  test_sand_ocean   PRACTICE on course ANIM_COURSE (default 25, Sand Ocean Lateral Shift), 1 lap: a picture at each of
                    ANIM_AT's frames after GO (default: a sand bird in the sky at the top, GO+900..1020)
  test_sand_worm    the main page over the demo race on course 25 (--demo-seed 1): the game poses and draws the worm (its
                    leap: a sand spout behind the pyramid, then the worm) at the demo's frames 5233..5317 and 5711..6000; the
                    menu's camera has it behind the course's walls and roofs, so the pictures are the HELD CHECK's rows of
                    it, not a look (a picture at each of ANIM_WORM_AT's frames after the demo starts)
  test_menu_pilot   the main page over the demo race (ANIM_DEMO, default 25; the worm's frames need 25): the followed
                    machine's pilot in its cockpit at the camera (a picture at each of ANIM_MENU_AT's frames after the
                    demo starts)
  The close-up pilot (a stitched model the old rule broke most visibly) is Classic's MACHINE SETTINGS:
  app/tools/imm-seed-sweep/test_classic_walk.py test_classic_machine_settings (PILOT PROFILES, the podium and the interview
  draw the low-detail pilots).
  port/native/driver/drive run port/native/driver/tests/perf/test_animated_crops.py --exe STAGE --out OUT -k NAME"""
import os
import re

from piconet_driver import expect

MB = os.environ.get('ANIM_MB') == '1'
DEMO = int(os.environ.get('ANIM_DEMO', '25'))   # (the menu's demo course: 25 for the worm's frames)
COURSE = int(os.environ.get('ANIM_COURSE', '25'))
AT = [int(a) for a in os.environ.get('ANIM_AT', '900,960,1020').split(',') if a]
WORM_AT = [int(a) for a in os.environ.get('ANIM_WORM_AT', '5100,5250,5850').split(',') if a]
MENU_AT = [int(a) for a in os.environ.get('ANIM_MENU_AT', '300,900').split(',') if a]
SETTINGS = {'demoCourse': DEMO, 'auroraEdges': 4, 'hdr': True, 'perPixelLighting': True, 'auroraTextures': 16,
            'widescreen': 'trueWide', 'raceCamera': 1, 'motionBlur': MB, 'auroraHighRefresh': 0, 'vrr': False}
ENV = {'AURORA_TEST_LOCKSTEP': '1', 'AURORA_DRAWS_BLOCKING': '1', 'GFX_AURORA_WAIT_DRAWN': '1', 'APP_TEST_RACES_WHOLE': '1',
       'APP_RACE_AUTOPILOT': '1', 'APP_RACE_SEED': '1', 'AURORA_MBLUR': '1' if MB else '0'}
if MB:
    SETTINGS.update({'motionBlurShutter': 4, 'motionBlurStrength': 100})
START = {'settings': SETTINGS, 'env': ENV, 'args': ['--demo-seed', '1', '--demo-course', str(DEMO)]}
HELD = re.compile(r'THE HELD CHECK \(render1-vk171\) [^:]*: (PASS|FAILURE): .*?\(worm-1\) stitched lists loaded naming a slot with '
                  r'no bone of their model (\d+), stitched rows drawn with a slot the palette does not hold (\d+)')


def shot(game, name):
    s = game.state()
    r = s.get('race') or {}
    p = game.shot(name)
    print(f'anim {name}: frame {s["frame"]}, scene {s["scene"].get("kind")} course {s["scene"].get("course")}, pos {r.get("pos")}: '
          f'{os.path.basename(p)}', flush=True)


def at(game, f0, n, name):
    now = game.state()['frame']
    if f0 + n > now:
        game.advance(f0 + n - now)
    shot(game, name)


def held_check(game):
    """every HELD CHECK line of the run so far (one comes every 600 frames, and every second while anything fails): none
    FAILURE, and the stitched counts 0"""
    game.advance(620)
    with open(game.trace.log_path, 'rb') as f:
        text = f.read().decode('utf-8', 'replace')
    lines = HELD.findall(text)
    print(f'anim held check: {len(lines)} lines, {sum(1 for x in lines if x[0] != "PASS")} FAILURE, stitched lists with no bone '
          f'{sum(int(x[1]) for x in lines)}, rows with a slot the palette lacks {sum(int(x[2]) for x in lines)}', flush=True)
    assert lines, 'no HELD CHECK line with the stitched counts (a build before worm-1?)'
    assert all(x[0] == 'PASS' for x in lines), f'THE HELD CHECK failed: {[x for x in lines if x[0] != "PASS"]}'


def practice_on(game, course):
    game.find(id='main/practice').press()
    game.wait(page='practice')
    row = game.find(id='practice/settings/course')
    row.press()
    expect(game.find(id='practice/courses')).state('open')
    card = game.find(id=f'practice/courses/cards/course_{course}')
    for move in ['ddown'] * 12 + ['dup'] * 24:   # (the list scrolls with the focus: to the card's row)
        if card.exists():
            break
        game.pad().press(move)
        game.wait(still=5)
    card.press()
    expect(game.find(id='practice/courses')).gone()
    laps = game.find(id='practice/settings/laps')
    laps.set('1')
    expect(laps).value('1')
    game.find(id='practice/settings/start').click()
    game.wait(frames=1800, until={'node': {'id': 'race/map'}})
    game.wait(frames=900, until={'node': {'id': 'rewind/hints/cstick_left'}})   # (after GO)
    print(f'anim: GO at frame {game.state()["frame"]}', flush=True)
    return game.state()['frame']


def test_sand_ocean(game):
    game.wait(page='main', frames=1800)
    go = practice_on(game, COURSE)
    for n in AT:
        at(game, go, n, f'c{COURSE}-{n}')
    held_check(game)


def test_sand_worm(game):
    game.wait(page='main', frames=1800)
    game.wait(state=[('scene.course', '==', DEMO), ('scene.loading', '==', False), ('race.demo', '==', True)], frames=1800)
    f = game.state()['frame']
    for n in WORM_AT:
        at(game, f, n, f'worm-{n}')
    held_check(game)


def test_menu_pilot(game):
    game.wait(page='main', frames=1800)
    game.wait(state=[('scene.course', '==', DEMO), ('scene.loading', '==', False), ('race.demo', '==', True)], frames=1800)
    f = game.state()['frame']
    for n in MENU_AT:
        at(game, f, n, f'menu-{n}')
    held_check(game)
