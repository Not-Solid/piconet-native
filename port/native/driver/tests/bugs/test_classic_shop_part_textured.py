# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Classic's F-ZERO SHOP draws its custom parts with their textures (a player's report on 0.7.34: "Custom parts shaders look
simplified"). The shop's parts page (CUSTOMIZE, F-ZERO SHOP, PARTS: the original game's mode 5.103) turns the part chosen in the
list above it, drawn by the game's own model draws with its layer records' textures. Before the fix every layer of the part was
drawn with no texture stage, in its meshes' flat colours (the paint's green and white, no panel lines): the renderer's kit of the
part's file kept texture object 0 in every layer record (its copy was taken before the game wrote the objects), and the watch
never compared that file again, because a drawn model was given to the file whose header is the nearest below it and the
loader of this page lays a file's header AFTER its models (gfx_fzr_given.c file_of: the file must hold the model).

One game, Classic (--original-game) from a throwaway save (a new player's: the page lists every part whatever the tickets), walked
by pad as a player: START at the title, CUSTOMIZE, F-ZERO SHOP, PARTS (down once, A). Checks:
  - the part is drawn with its textures: the part's own pixels (the paint's green: green over red and blue) in the box it turns
    in take at least SHADES_MIN distinct shades (each channel's top 4 bits), in each of three turns: flat mesh colours give
    about 9, the textured part 50 to 120 (its panel lines, vents, grille); the share darker than flat (green under 90) is said,
    not checked (it follows the turn: 0.33 to 0.63 textured, 0.23 flat)
  - THE HELD CHECK over the page: no FAILURE and no row dropped; when it notes rows drawn with no texture stage because every
    layer's texture object is 0 in the kit's records, there are none (the game's own records at the draw hold an object)
  port/native/driver/drive run port/native/driver/tests/bugs/test_classic_shop_part_textured.py --exe OUT"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from classic_shop_lib import PARTS, held_lines, log_from, log_size, read_png, say, start_at_title, to_shop, until_mode  # noqa: E402

ENV = {'AURORA_TEST_LOCKSTEP': '1', 'AURORA_DRAWS_BLOCKING': '1', 'GFX_AURORA_WAIT_DRAWN': '1'}
START = {'env': ENV, 'args': ['--original-game'], 'frames': 3000}
BOX = (0.39, 0.61, 0.22, 0.40)   # (the box the part turns in, as fractions of the picture: x from, x to, y from, y to)
SHADES_MIN = 20
OBJECTS_0 = re.compile(r"every layer's texture object 0 (\d+)")


def part_look(w, h, rows):
    """(the part's pixels, their distinct shades, the share of them darker than flat) in BOX, every second pixel"""
    xa, xb, ya, yb = int(BOX[0] * w), int(BOX[1] * w), int(BOX[2] * h), int(BOX[3] * h)
    n = dark = 0
    seen = set()
    for y in range(ya, yb, 2):
        line = rows[y]
        for x in range(xa, xb, 2):
            r, g, b = line[3 * x], line[3 * x + 1], line[3 * x + 2]
            if g > r + 20 and g > b + 20:
                n += 1
                seen.add((r >> 4, g >> 4, b >> 4))
                dark += g < 90
    return n, len(seen), round(dark / max(n, 1), 3)


def test_classic_shop_part_textured(game):
    start_at_title(game)
    to_shop(game)
    pad = game.pad()
    pad.press('ddown', frames=6)
    game.advance(40)
    pad.press('a', frames=6)
    assert until_mode(game, PARTS, 600), 'the shop\'s parts page never came'
    say(game, 'parts')
    at = log_size(game)
    game.advance(150)   # (the part drawn in and turning)
    looks = []
    for k in range(3):   # (three turns of the part, 40 frames apart)
        w, h, rows = read_png(game.shot(f'shop-part-{k}'))
        looks.append(part_look(w, h, rows))
        game.advance(40)
    print(f'the part (pixels, distinct shades, dark share): {looks}', flush=True)
    lines = held_lines(game, at, most=30)
    zeros = [int(x) for x in OBJECTS_0.findall(log_from(game, at))]
    print(f'rows with every layer\'s texture object 0 in the kit, by held line: {zeros}', flush=True)
    assert lines, 'no HELD CHECK line over the page'
    flat = [x for x in looks if x[0] < 1000 or x[1] < SHADES_MIN]
    assert not flat, f'the part drawn flat (pixels, shades, dark share): {flat}; all {looks}'
    bad = [x for x in lines if x[1] != 'PASS' or x[2] != '0']
    assert not bad, f'THE HELD CHECK over the shop\'s parts page: {bad}'
    assert not any(zeros), f'rows drawn with no texture stage, every layer\'s texture object 0 in the kit: {zeros}'
