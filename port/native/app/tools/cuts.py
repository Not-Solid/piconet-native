#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""cuts.py LOG...: the stage-cpu STALL lines of drains holding list conversions (lc_1b_convert) or first-use textures: wall, own
CPU, the conversions' sum/count, tg_2_textures, im_3_textures (ms)."""
import re, sys
for path in sys.argv[1:]:
    rows = []
    for s in open(path, errors="replace"):
        if "[stage-cpu] STALL" not in s or "drain ONE entry" not in s: continue
        m = re.search(r"drain ONE entry ([\d.]+) us wall, own CPU ([\d.]+) us, at stream frame (\d+)", s)
        if not m: continue
        f = lambda k: (lambda x: (float(x.group(1)) / 1000, int(x.group(2))) if x else (0, 0))(re.search(k + r" ([\d.]+) us \((\d+)", s))
        lc, tg, im = f("lc_1b_convert"), f("tg_2_textures"), f("im_3_textures")
        if int(m.group(3)) < 100: continue
        rows.append((int(m.group(3)), float(m.group(1)) / 1000, float(m.group(2)) / 1000, lc, tg, im))
    big = [r for r in rows if r[3][1] >= 150]
    print(f"== {path}: drains over the threshold {len(rows)}, over 16.7 ms {sum(r[1] > 16.7 for r in rows)}, over 25 {sum(r[1] > 25 for r in rows)}; "
          f"with >= 150 conversions {len(big)}")
    for r in big:
        print(f"  frame {r[0]}: wall {r[1]:.1f} cpu {r[2]:.1f} | convert {r[3][0]:.1f} ms / {r[3][1]} | tg_2 {r[4][0]:.1f} / {r[4][1]} | im_3 {r[5][0]:.1f}")
    conv = sum(r[3][1] for r in rows); print(f"  conversions in stalls {conv}, their ms {sum(r[3][0] for r in rows):.1f}")
