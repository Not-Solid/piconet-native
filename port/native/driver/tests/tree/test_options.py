# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Options, every page: each tab opened, its rows found by id (the setting's key, never its words), no hit region left
unnamed; one switch set with the pad and read back from the tree and from settings.json.
  port/native/driver/drive run port/native/driver/tests/tree/test_options.py [--size 2560x1440] [--owner-data]"""
from piconet_driver import expect

# each tab's rows that every start has (a row the program hides on some PCs, as Monitor with one screen, is left out)
ROWS = {
    'display': ['display_mode', 'resolution', 'widescreen', 'vertical_sync', 'high_refresh', 'vrr', 'show_frame_rate'],
    'graphics': ['render_scale', 'anti_aliasing', 'anisotropic', 'motion_blur', 'hdr'],
    'controllers': [],
    'online': ['name', 'avatar', 'show_emblems', 'hide_swear_words', 'race_chat', 'discord', 'server'],
    'replays': ['record_races', 'record_practice', 'replay_folder'],
    'game': ['follow_progression', 'reduced_motion', 'skip_title', 'skip_course_intro', 'mirror_mode'],
    'storage': ['st_disc', 'st_user'],
    'about': [],
}


def no_unnamed(game):
    t = game.tree()
    left = [n for n in t.nodes if n.get('role') == 'unnamed']
    assert not left, f'{len(left)} hit regions no node names on page {t.page!r}:\n' + t.outline()


def test_every_options_page(game):
    game.wait(page='main')   # (the pad's owner the main page, past the start's preparing screen: driver.md "Wait")
    game.row('OPTIONS').press()
    game.wait(page='options')
    for tab, rows in ROWS.items():
        game.find(id=f'options/tabs/{tab}').click()
        expect(game.find(id=f'options/tabs/{tab}')).state('selected')
        game.wait(still=10)
        for key in rows:
            expect(game.find(id=f'options/{tab}/{key}')).visible()
        no_unnamed(game)


def test_switch_set_and_saved(game):
    game.wait(page='main')   # (the pad's owner the main page, past the start's preparing screen: driver.md "Wait")
    game.row('OPTIONS').press()
    game.wait(page='options')
    game.find(id='options/tabs/game').click()
    row = game.find(id='options/game/reduced_motion')
    row.set('On')
    expect(row).state('checked')
    game.wait(still=30)
    s = game.settings()
    assert s.get('reducedMotion') is True, {k: v for k, v in s.items() if 'otion' in k}


def test_server_address_typed(game):
    """a field typed with the keyboard's text and finished with the pad's START; the tree's value and settings.json
    agree (an address of this PC's: the program links to a server only at its start, so nothing is reached)"""
    address = 'ws://127.0.0.1:47962/ws'
    game.wait(page='main')   # (the pad's owner the main page, past the start's preparing screen: driver.md "Wait")
    game.row('OPTIONS').press()
    game.wait(page='options')
    game.find(id='options/tabs/online').click()
    game.find(id='options/online/server').set('Custom')
    row = game.find(id='options/online/server_address')
    row.type(address)
    expect(row).value(address)
    game.pad().press('start')                     # the keyboard's Done (its hint: START)
    game.wait(until={'node': {'id': 'options/online/server_address'}, 'not': ['editing']})
    expect(row).value(address)
    game.wait(still=30)
    assert game.settings().get('server') == address

