#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""picblank.py PNG [--min-colours N] [--max-share F]: is a picture (near) blank? (nogxY, 2026-11-23: a build that draws
nothing passed start-check and smoke, which counted frames and never looked at one: today's GONE renderer with its
defaults then, the part mask unset, drew no part and no catch-all.) The measure, on the picture's RGB (alpha left out), sampled
on a grid of at most 512x288 points (every picture of the owner's size and the hidden size alike):
  colours  the number of distinct RGB values among the samples
  share    the share of the samples that hold the most common value
BLANK when colours < MIN_COLOURS (default 64) or share > MAX_SHARE (default 0.98). The bounds come from real frames
(handbacks/nogxY.md "THE BLANK CHECK": the GONE menu and race pictures hold thousands of colours, the most common
under ~30%; a build drawing nothing holds a handful). Prints one line
  picblank: PNG: C colours, the most common R,G,B on S% of the picture: PASS | BLANK (...)
and exits 0 on PASS, 1 on BLANK, 2 when the picture cannot be read. Also importable: measure(path) -> (colours, share, rgb)."""
from __future__ import annotations

import argparse
import sys

from PIL import Image

GRID_W, GRID_H = 512, 288


def measure(path: str) -> tuple[int, float, tuple[int, int, int]]:
    im = Image.open(path).convert('RGB')
    w, h = im.size
    sw, sh = min(w, GRID_W), min(h, GRID_H)
    px = im.load()
    counts: dict[tuple[int, int, int], int] = {}
    for j in range(sh):
        y = (j * h) // sh
        for i in range(sw):
            c = px[(i * w) // sw, y]
            counts[c] = counts.get(c, 0) + 1
    n = sw * sh
    top = max(counts, key=counts.get)
    return len(counts), counts[top] / n, top


def main() -> int:
    a = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    a.add_argument('png')
    a.add_argument('--min-colours', type=int, default=64)
    a.add_argument('--max-share', type=float, default=0.98)
    o = a.parse_args()
    try:
        colours, share, top = measure(o.png)
    except Exception as e:  # (a missing or broken picture is no picture: the caller fails on it)
        print(f'picblank: {o.png}: cannot read the picture ({e})')
        return 2
    why = []
    if colours < o.min_colours:
        why.append(f'under {o.min_colours} colours')
    if share > o.max_share:
        why.append(f'one colour over {o.max_share * 100:.0f}%')
    print(f'picblank: {o.png}: {colours} colours, the most common {top[0]},{top[1]},{top[2]} on {share * 100:.1f}% of the picture: '
          + ('PASS' if not why else 'BLANK (' + ', '.join(why) + ')'))
    return 0 if not why else 1


if __name__ == '__main__':
    sys.exit(main())
