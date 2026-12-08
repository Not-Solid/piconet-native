# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The rows fit the picture (menu/README.md "The rows fit the picture"): on every page laid in rows (the main page's
seven, ONLINE's and CREATE's two), each row with its plate lies inside the picture, clear of its edges, of Now playing
and of the hint row, at every window shape a player can have. The picture itself is 16:9 or 4:3 (Options' Aspect
ratio); a window of another shape shows it with bars, so the windows below are each a shape a player has: the owner's
screen (2560x1440, Borderless), a Steam Deck's (1280x800), an ultrawide (2520x1080), a 4:3 screen's (1024x768), and the
4:3 picture. The window is a player's Windowed window of that client size (settings.json displayMode, windowPlace).
Before (2026-12-06, rel-073 2ca2c719): at every 16:9 picture the main page's EXIT plate ran 1.44% of the picture's
height under its foot (21 pixels of 1440).
One game a test:
  port/native/driver/drive run port/native/driver/tests/tree/test_rows_fit.py --exe OUT -k NAME"""
from piconet_driver import Game, expect
import json
import os

FRAME = (16, 39)          # a Windowed window's frame around its client area (Windows, 96 DPI)
EDGE = 0.01               # the least a row keeps from the picture's edges (a share of the picture)
PAGES = {'main': ['practice', 'online', 'garage', 'create', 'replays', 'options', 'exit'],
         'online': ['quick_play', 'custom_lobbies'],
         'create': ['mods', 'balance']}


def start(name, client=None, settings=None):
    """a game whose window has that client area (None: Borderless on the PC's screen)"""
    o = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
    o = {k: v for k, v in o.items() if k in ('exe', 'linux')}
    st = dict(settings or {})
    if client:
        st.update({'displayMode': 'windowed', 'windowPlace': {'x': 0, 'y': 0, 'width': client[0] + FRAME[0],
                                                              'height': client[1] + FRAME[1], 'maximized': False}})
    return Game.start(name=name, pictures='off', settings=st, watchdog_s=165, cap_s=175.0, **o)


def overlap(a, b):
    return a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]


def rows_inside(g, page, focused):
    """each row of PAGE inside the picture by EDGE, clear of Now playing and of the page's hints (the tree's rects, 0..1
    of the picture; a rect is cut to the picture, so one that reaches an edge was cut there)"""
    g.wait(still=20)
    t = g.tree()
    nodes = {n.get('id'): n for n in t.nodes}
    others = [n for n in t.nodes if n.get('rect') and (n.get('id') == 'now_playing' or n.get('role') in ('button', 'choice'))]
    bad = []
    for key in PAGES[page]:
        n = nodes.get(f'{page}/{key}')
        r = n and n.get('rect')
        if not r:
            bad.append(f'{page}/{key}: no rect (not drawn, or wholly outside the picture)')
            continue
        if not (r[0] >= EDGE and r[1] >= EDGE and r[2] <= 1 - EDGE and r[3] <= 1 - EDGE):
            bad.append(f'{page}/{key}: {r} reaches within {EDGE} of the picture\'s edge')
        for o in others:
            if overlap(r, o['rect']):
                bad.append(f'{page}/{key}: {r} over {o.get("id")} {o["rect"]}')
    print(f'{page} ({focused} focused): ' + ', '.join(f'{k} {nodes.get(page + "/" + k, {}).get("rect")}'
                                                     for k in PAGES[page]))
    assert not bad, '\n'.join(bad) + '\n' + t.outline()


def walk(g):
    """the main page with each row focused in turn, then ONLINE and CREATE"""
    g.wait(page='main')
    pad = g.pad()
    rows = PAGES['main']
    expect(g.find(id=f'main/{rows[0]}')).focused()
    rows_inside(g, 'main', rows[0])
    for key in rows[1:]:
        pad.press('ddown')
        expect(g.find(id=f'main/{key}')).focused()
        rows_inside(g, 'main', key)
    for page in ('online', 'create'):
        g.find(id=f'main/{page}').press()
        g.wait(page=page, frames=900)
        rows_inside(g, page, '-')
        g.wait(still=10)
        pad.press('b')
        g.wait(page='main', frames=900)


def test_rows_fit_owner_screen():
    """2560x1440, Borderless: the owner's screen (the size of the test PC's screen)"""
    with start('rows-fit-2560x1440') as g:
        walk(g)


def test_rows_fit_deck():
    """1280x800 (16:10, a Steam Deck's screen): the 16:9 picture 1280x720 with bars"""
    with start('rows-fit-1280x800', (1280, 800)) as g:
        walk(g)


def test_rows_fit_ultrawide():
    """2520x1080 (21:9): the 16:9 picture 1920x1080 with bars at the sides"""
    with start('rows-fit-2520x1080', (2520, 1080)) as g:
        walk(g)


def test_rows_fit_four_three_window():
    """1024x768 (4:3 screen), Aspect ratio 16:9: the 16:9 picture 1024x576 with bars"""
    with start('rows-fit-1024x768', (1024, 768)) as g:
        walk(g)


def test_rows_fit_four_three_picture():
    """2560x1440, Aspect ratio 4:3: the 4:3 picture 1920x1440"""
    with start('rows-fit-43', settings={'widescreen': 'off'}) as g:
        walk(g)
