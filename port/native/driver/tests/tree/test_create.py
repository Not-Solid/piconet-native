# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""CREATE and its pages: the CREATE rows, MODS (its chips, its list, a file the player put in the Mods folder shown as
waiting, imported from the page: the program's answer in the tree, nothing left in the folder), BALANCE (the built-in
packs, a .fzstats the player put in the Balance folder listed by its file and removed from the page: the file is gone
from disk). The system's file dialogs (Folder..., Import..., Add) are not the program's: a hidden start opens none and
says what it would ask (app_create.c `ask`); a test gives the files the way a player's folder has them.
  port/native/driver/drive run port/native/driver/tests/tree/test_create.py [--size 2560x1440] [--owner-data]"""
import os

from piconet_driver import expect

# a stat pack a player might write: one allowed constant (handbook stat-pack-constants), named for the test
PACK = 'fzstats 1\nname Driver Test Pack\nversion 1\nconstant DashPlateBase 30\n'


def no_unnamed(game):
    t = game.tree()
    left = [n for n in t.nodes if n.get('role') == 'unnamed']
    assert not left, f'{len(left)} hit regions no node names on page {t.page!r}:\n' + t.outline()


def user_dir(game, docs_name, data_name):
    """a folder of the player's files in the sandbox: --owner-data's data/NAME, else Documents\\Piconet\\NAME"""
    root = game.sandbox.path
    data = os.path.join(root, 'data')
    d = os.path.join(data, data_name) if os.path.isdir(data) else os.path.join(root, 'docs', 'Piconet', docs_name)
    os.makedirs(d, exist_ok=True)
    return d


def open_create(game):
    game.wait(page='main')
    game.find(id='main/create').press()
    game.wait(page='create')
    for key in ['mods', 'balance']:
        expect(game.find(id=f'create/{key}')).visible()
    no_unnamed(game)


def test_mods_waiting_file_imported(game):
    mods = user_dir(game, 'Mods', 'Mods')
    before = set(os.listdir(mods))
    folder = os.path.join(mods, 'driver-test-mod')     # (a folder with no game file in it: the import refuses it)
    os.makedirs(folder)
    with open(os.path.join(folder, 'readme.txt'), 'w') as f:
        f.write('a folder with no game files\n')
    open_create(game)
    game.find(id='create/mods').press()
    game.wait(page='mods')
    for key in ['heading', 'chips/add_folder', 'chips/add_file', 'chips/show', 'list', 'hints/x', 'hints/z', 'hints/b']:
        expect(game.find(id=f'mods/{key}')).visible()
    wait = game.find(id='mods/list/wait_driver-test-mod')
    expect(wait).visible()
    expect(game.find(id='mods/list/waiting')).visible()
    no_unnamed(game)
    wait.click()                                         # (the pointer focuses it: its Import shows)
    imp = game.find(id='mods/list/wait_driver-test-mod/import')
    imp.click()
    expect(game.find(id='mods/notice')).visible(frames=1200)
    print('mods: the import answered:', game.find(id='mods/notice').node().get('label'))
    game.wait(still=30)
    left = set(os.listdir(mods)) - before - {'driver-test-mod'}
    assert not [x for x in left if not x.endswith('.json')], f'the refused import left {sorted(left)} in {mods}'
    no_unnamed(game)


def test_balance_pack_listed_and_removed(game):
    folder = user_dir(game, 'Balance', 'Balance')
    path = os.path.join(folder, 'drivertest.fzstats')
    with open(path, 'w', newline='\n') as f:
        f.write(PACK)
    open_create(game)
    game.find(id='create/balance').press()
    game.wait(page='balance')
    for key in ['heading', 'chips/add', 'chips/show', 'list', 'list/gx_unleashed', 'list/stock', 'list/built_in',
                'hints/x', 'hints/z', 'hints/b']:
        expect(game.find(id=f'balance/{key}')).visible()
    row = game.find(id='balance/list/drivertest.fzstats')
    expect(row).visible()
    assert row.node().get('label', '').startswith('Driver Test Pack'), row.node()
    expect(game.find(id='balance/list/yours')).visible()
    no_unnamed(game)
    row.click()
    expect(row).focused()
    game.find(id='balance/list/drivertest.fzstats/remove').click()
    game.find(id='balance/list/drivertest.fzstats/sure').click()
    expect(row).gone()
    game.wait(still=10)
    assert not os.path.exists(path), f'{path} is still there'
    no_unnamed(game)
