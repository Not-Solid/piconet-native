# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A player left in the GARAGE: the demo race behind it runs its frames (the title's 11040 steps, about 3 min 4 s;
--demo-frames 1800 here, 30 s) and its own course switch comes due with nobody pressing anything. It is not played under
the Garage's room (the owner, 2026-12-02, on 0.7.3: "when a player spends too long in the garage, the view goes through
the scene load animation"): it waits, its race ready behind, and plays once the Garage is left (app_sceneload.c
app_world_change, APP_WORLD_MENU while menu_room_shown). Fails on 0.7.3 (the room unbuilt to the void at the 1800th
step), passes from 9728403 on.
  port/native/driver/drive run port/native/driver/tests/tree/test_garage_idle.py --exe BUILD"""
from piconet_driver import expect

FRAMES = 1800
START = {'args': ['--demo-frames', str(FRAMES)]}


def test_demo_switch_waits_in_the_garage(game):
    game.wait(page='main')
    before = game.state()['scene']['course']
    game.find(id='main/garage').press()
    game.wait(page='garage')
    expect(game.find(id='garage/rooms/showroom')).state('selected')
    while True:                                           # (to 1800 steps past its frames: due, its next race warm)
        st = game.state()
        sc = st['scene']
        assert not sc.get('loading') and sc['course'] == before, f'a course switch played under the Garage: {sc}'
        assert game.tree().page == 'garage', game.tree().page
        if st['frames']['steps'] >= 2 * FRAMES:
            break
        game.advance(30)
    game.find(id='garage/hints/b').click()                # (the Garage left: the waiting switch plays on the main page)
    game.wait(page='main')
    game.wait(state=('scene.course', '!=', before), frames=1200)
    game.wait(state=('scene.loading', '==', False), frames=1200)
