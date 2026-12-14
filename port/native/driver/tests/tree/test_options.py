# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Options, every page: each tab opened, its rows found by id (the setting's key, never its words), no hit region left
unnamed; one switch set with the pad and read back from the tree and from settings.json.
  port/native/driver/drive run port/native/driver/tests/tree/test_options.py [--size 2560x1440] [--owner-data]
The last: STORAGE's Your files typed as a folder inside the program's own folder is refused by the move's own check
(app_paths.h app_move_check) before the question and before settings.json."""
import json
import subprocess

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


def test_storage_into_program_folder_refused(game):
    """Your files typed as a folder inside the program's own folder (an update or an uninstall replaces it): the move's
    own check (app_paths.h app_move_check) refuses it on the row's line, before the move's question and before
    settings.json takes the folder (menu_storage.c apply). Before int-pages the page asked its question, or with no
    files to move took the folder at once"""
    prog = (game.start_info or {}).get('program_dir')
    assert prog, f'no program_dir in the start info: {game.start_info!r}'
    win = subprocess.run(['wslpath', '-w', prog], capture_output=True, text=True, timeout=30).stdout.strip()
    assert win, prog
    inside = win.rstrip('\\') + '\\Your files'
    game.wait(page='main')   # (the pad's owner the main page, past the start's preparing screen: driver.md "Wait")
    game.row('OPTIONS').press()
    game.wait(page='options')
    game.find(id='options/tabs/storage').click()
    row = game.find(id='options/storage/st_user')
    row.type(inside)
    game.pad().press('start')                     # the keyboard's Done (its hint: START)
    game.wait(until={'node': {'id': 'options/storage/st_user'}, 'not': ['editing']})
    game.wait(still=10)
    t = game.tree()
    asked = [n for n in t.nodes if n.get('id') == 'confirm' and 'open' in (n.get('is') or [])]
    assert not asked, 'the move was asked about:\n' + t.outline()
    line = game.find(id='options/line')
    words = line.node().label or ''
    # (the owner's words, 2026-12-10: a test's start is an installed layout, its install folder the program's)
    assert words.startswith('Uninstalling removes everything in ') and words.endswith('Choose a folder outside it.'), \
        f'the row\'s line: {words!r}'
    s = game.settings()
    assert 'Your files' not in json.dumps(s.get('folders', {})), s.get('folders')
