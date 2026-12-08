# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""PRACTICE: the page as a player opens it (its modes, the chosen mode's rows by their own names, the course, the machine,
START), a mode's own rows, a row stepped and read back; then a practice race started, the drive's C-stick rewind, its
save, the pause menu walked by the pad and resumed, and the race's parts that are ours (the course map, the frame rate,
Now playing). Every node by id; no hit region left unnamed on any page or layer of these.
  port/native/driver/drive run port/native/driver/tests/tree/test_practice.py [--size 2560x1440] [--owner-data]"""
import os

from piconet_driver import expect

ROWS = ['laps', 'cpu_level', 'cpu_racers', 'course', 'machine']   # the race with no mode: its rows, then Practice's own
PAUSE = ['continue', 'retry', 'rewind', 'music', 'quit']                    # the pause menu's rows, by their enum names


def no_unnamed(game):
    t = game.tree()
    left = [n for n in t.nodes if n.get('role') == 'unnamed']
    assert not left, f'{len(left)} hit regions no node names on page {t.page!r}:\n' + t.outline()


def open_practice(game):
    game.wait(page='main')
    game.find(id='main/practice').press()
    game.wait(page='practice')


def test_practice_page(game):
    open_practice(game)
    for key in ['heading', 'modes', 'modes/race', 'settings', 'settings/mode', 'settings/start', 'settings/stats',
                'hints/a', 'hints/b', 'hints/start']:
        expect(game.find(id=f'practice/{key}')).visible()
    for key in ROWS:
        expect(game.find(id=f'practice/settings/{key}')).visible()
    expect(game.find(id='practice/modes/race')).state('selected')
    assert game.find(id='practice/settings').node().get('label') == 'Race'
    no_unnamed(game)
    # a row stepped with the pad, its value read back from the tree
    laps = game.find(id='practice/settings/laps')
    laps.set('5')
    expect(laps).value('5')
    expect(laps).focused()
    # another mode: its own rows by the names its file gives them (the CPU racers and the course stay Practice's)
    game.find(id='practice/modes/knockout').click()
    expect(game.find(id='practice/modes/knockout')).state('selected')
    game.wait(until={'node': {'id': 'practice/settings', 'label': 'Knockout'}})   # (the panel's label: the mode's name)
    rows = [n for n in game.tree().nodes if n.get('parent') == 'practice/settings'
            and n.get('role') in ('switch', 'choice', 'stepper', 'slider', 'range')]
    assert len(rows) >= 3, game.tree().outline()
    for n in rows:
        assert not n['id'].split('/')[-1].startswith('row'), f'a row with no name of its own: {n}'
    expect(game.find(id='practice/settings/course')).visible()
    no_unnamed(game)


def test_practice_race_paused(game):
    # the frame rate on (Options > Display), read back from settings.json
    game.wait(page='main')   # (the pad's owner the main page, past the start's preparing screen: driver.md "Wait")
    game.find(id='main/options').press()
    game.wait(page='options')
    game.find(id='options/tabs/display').click()
    game.find(id='options/display/show_frame_rate').set('On')
    game.wait(still=20)
    assert game.settings().get('showFrameRate') is True
    game.pad().press('b')
    open_practice(game)
    game.find(id='practice/settings/start').click()
    # the race: ours over it, the game's HUD not (the course map, the frame rate, Now playing's chip)
    game.wait(frames=1200, until={'node': {'id': 'race/map'}})
    assert game.state()['scene']['kind'] in ('race', 'practice'), game.state()
    # the practice's rewind is up once the race begins (after GO): its hints, Load dim with no save
    game.wait(frames=900, until={'node': {'id': 'rewind/hints/cstick_left'}})
    expect(game.find(id='rewind/hints/cstick_down')).state('disabled')
    for key in ['race/map', 'race/frame_rate', 'race/now_playing']:
        expect(game.find(id=key)).visible()
    assert game.find(id='race/frame_rate').node().get('value', '').endswith('FPS')
    no_unnamed(game)
    # the save: Practice's D-pad right; Load is lit then
    game.pad().press('dright')
    game.wait(until={'node': {'id': 'rewind/hints/cstick_down'}, 'not': ['disabled']})
    # the C-stick's rewind held: the picture stands, its timeline and controls; A resumes (the countdown, then the race)
    pad = game.pad()
    pad.stick_left(1.0, side='right')
    game.wait(until={'node': {'id': 'rewind/controls/a'}})
    pad.stick_centre(side='right')
    expect(game.find(id='rewind/timeline')).visible()
    expect(game.find(id='rewind/timeline/save')).visible()
    no_unnamed(game)
    game.find(id='rewind/controls/a').click()
    game.wait(gone={'id': 'rewind/controls'}, frames=600)
    game.wait(until={'node': {'id': 'rewind/hints/cstick_left'}}, frames=600)
    # (the one save goes with a rewind past it: README "Save states in the drive"): saved again for the pause menu's mark
    pad.press('dright')
    game.wait(until={'node': {'id': 'rewind/hints/cstick_down'}, 'not': ['disabled']})
    # the pause menu: START; its rows walked down with the pad and back up
    pad.press('start')
    game.wait(until={'node': {'id': 'pause/continue'}, 'is': ['focused']}, frames=300)
    for key in ['pause/stats', 'pause/timeline', 'pause/timeline/save', 'pause/timeline/first', 'pause/timeline/front',
                'pause/hints/start', 'pause/hints/a', 'pause/hints/lr']:
        expect(game.find(id=key)).visible()
    no_unnamed(game)
    for key in PAUSE[1:]:
        pad.press('ddown')
        expect(game.find(id=f'pause/{key}')).focused()
    for key in reversed(PAUSE[:-1]):
        pad.press('dup')
        expect(game.find(id=f'pause/{key}')).focused()
    # resumed with A on CONTINUE: the countdown's figure, then the race again
    game.find(id='pause/continue').press()
    expect(game.find(id='pause/countdown')).visible()
    game.wait(gone={'id': 'pause'}, frames=600)
    expect(game.find(id='race/map')).visible()
    # QUIT: the pause menu again, its last row; the menu comes back
    pad.press('start')
    game.wait(until={'node': {'id': 'pause/continue'}, 'is': ['focused']}, frames=300)
    game.find(id='pause/quit').press()
    game.wait(state=('scene.kind', '==', 'menu'), frames=1800)
    # the page after a race (RETRY, NEXT COURSE, MAIN MENU), then the main page
    game.wait(page='after', frames=900)
    for key in ['retry', 'next_course', 'main_menu']:
        expect(game.find(id=f'after/{key}')).visible()
    no_unnamed(game)
    game.find(id='after/main_menu').press()
    game.wait(page='main', frames=900)
