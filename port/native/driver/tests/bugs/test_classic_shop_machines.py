# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Classic's F-ZERO SHOP draws its machines (a player's report on 0.7.34: "the f-zero shop doesn't show the machines themselves").
The shop's machine page (CUSTOMIZE, F-ZERO SHOP, MACHINES: the original game's mode 5.109) shows 21 cells, each a small picture
of its machine drawn by the game's own model draws. Before the fix every cell was empty: the renderer dropped every model row of
the page ("no state", THE HELD CHECK's FAILURE, 528 rows a frame): the frame opens with the page's 2D (an immediate row writes
VIEW 1), the first machine's STATE 1 follows under the same view, and the reader cleared the VIEWs at that first STATE, so the
rows named a VIEW it no longer held (models_draw.cpp run(): each table is now cleared at its own first record).

One game, Classic (--original-game) from a throwaway save (a new player's: 0 tickets; the page draws every machine whatever the
tickets), walked by pad as a player: START at the title, CUSTOMIZE, F-ZERO SHOP, MACHINES. The original game has no tree: the
mode lines say where it is (classic.py) and the cells' places are the page's own layout as fractions of the picture. Checks:
  - each of the 21 cells holds its machine: at least CELL_LIT of its inner box's pixels are brighter than the empty cell's
    dark (an empty cell: 0 such pixels; a drawn machine: thousands at 2560x1440)
  - THE HELD CHECK over the page: no FAILURE line and no row dropped (its line says the rows dropped since the line before)
  port/native/driver/drive run port/native/driver/tests/bugs/test_classic_shop_machines.py --exe OUT"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from classic_shop_lib import MACHINES, held_lines, log_size, read_png, say, start_at_title, to_shop, until_mode  # noqa: E402

ENV = {'AURORA_TEST_LOCKSTEP': '1', 'AURORA_DRAWS_BLOCKING': '1', 'GFX_AURORA_WAIT_DRAWN': '1'}
START = {'env': ENV, 'args': ['--original-game'], 'frames': 3000}
# the page's cells (3 rows of 7) as fractions of the picture: column centres, the inner box's half width, each row's inner box
COLS = [541 / 2560 + k * 246 / 2560 for k in range(7)]
HALF = 60 / 2560
ROWS = [(262 / 1440, 352 / 1440), (490 / 1440, 580 / 1440), (718 / 1440, 808 / 1440)]
CELL_LIT = 0.05     # (a share of the inner box: 0 in an empty cell)


def cells_lit(w, h, rows):
    """each cell's share of inner-box pixels brighter than the empty cell's dark (any channel over 96), row by row"""
    out = []
    for y0, y1 in ROWS:
        for cx in COLS:
            xa, xb, ya, yb = int((cx - HALF) * w), int((cx + HALF) * w), int(y0 * h), int(y1 * h)
            lit = n = 0
            for y in range(ya, yb, 2):
                line = rows[y]
                for x in range(xa, xb, 2):
                    n += 1
                    lit += max(line[3 * x], line[3 * x + 1], line[3 * x + 2]) > 96
            out.append(round(lit / max(n, 1), 3))
    return out


def test_classic_shop_machines(game):
    start_at_title(game)
    to_shop(game)
    game.pad().press('a', frames=6)
    assert until_mode(game, MACHINES, 600), 'the shop\'s machine page never came'
    say(game, 'machines')
    at = log_size(game)
    game.advance(150)   # (the page's cells drawn in)
    shot = game.shot('shop-machines')
    w, h, rows = read_png(shot)
    lit = cells_lit(w, h, rows)
    print(f'cells lit (share of the inner box): {lit}', flush=True)
    lines = held_lines(game, at)
    assert lines, 'no HELD CHECK line over the page'
    bad = [x for x in lines if x[1] != 'PASS' or x[2] != '0']
    empty = [k for k, s in enumerate(lit) if s < CELL_LIT]
    assert not empty, f'cells with no machine drawn (0..20, row by row): {empty}; shares {lit}'
    assert not bad, f'THE HELD CHECK over the shop\'s machine page: {bad}'
