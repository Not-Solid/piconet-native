#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""mkart.py ART_DIR OUT.c: the menu's own pictures as C data, a build step (app/build.sh, build-win.sh,
tools/fastbuild.py), as mkcursors.py makes the cursors: the program carries them and loads no file for them.

ART_DIR is menu/art: m-overlay/NAME.png (m-overlay's default skin, MIT: m-overlay/LICENSE.txt; the input display,
menu/menu_inputs.c) and kenney/NAME.png (Kenney's Input Prompts, CC0: kenney/License.txt; the button glyphs,
menu/menu_glyph.c) and pads/NAME.png (Kenney's whole-controller shapes and their holes for Options > CONTROLLERS, made by
mkpads.py from pads-src). A picture of one colour (the skin's white, a glyph's white or its button's colour: 98 % of its
covered pixels within 40 of it in each channel) is kept as its coverage (alpha, one byte a pixel) and that colour; any other (a D-pad glyph with its
pressed arm in red) as straight R G B A bytes. Either inside its box (the part with any coverage, one pixel of
margin). Straight RGBA 8-bit PNGs only, read by mkcursors.py's png_rgba (Python's own zlib).

OUT.c defines menu_art_list[] and menu_art_count (menu/menu_art.h), sorted by name ("m-overlay/a-pressed",
"kenney/xbox_lb"). Written only when its text changed (ninja's restat)."""
import os
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mkcursors import png_rgba  # noqa: E402  (the one PNG reader)

SETS = ("m-overlay", "kenney", "pads")


def main():
    if len(sys.argv) != 3:
        raise SystemExit("mkart.py ART_DIR OUT.c")
    src, out = sys.argv[1], sys.argv[2]
    items = []
    for s in SETS:
        d = os.path.join(src, s)
        for f in sorted(os.listdir(d)):
            if f.endswith(".png"):
                items.append((f"{s}/{f[:-4]}", os.path.join(d, f)))
    items.sort()
    lines = ["/* menu_art_data.c: made by app/tools/mkart.py from menu/art (m-overlay's skin, MIT; Kenney's Input Prompts,",
             f" * CC0); do not edit. {len(items)} pictures. */",
             "#include <stdint.h>", '#include "menu_art.h"', ""]
    entries = []
    for n, (name, path) in enumerate(items):
        w, h, rows = png_rgba(path)
        alpha = [[r[i + 3] for i in range(0, len(r), 4)] for r in rows]
        colours = Counter()
        for r in rows:
            for i in range(0, len(r), 4):
                if r[i + 3] >= 128:
                    colours[(r[i], r[i + 1], r[i + 2])] += 1
        rgb = colours.most_common(1)[0][0] if colours else (255, 255, 255)
        ys = [y for y in range(h) if any(alpha[y])]
        xs = [x for x in range(w) if any(alpha[y][x] for y in range(h))]
        if not ys:
            raise SystemExit(f"mkart: {path}: nothing drawn")
        x0, x1 = max(0, xs[0] - 1), min(w, xs[-1] + 2)
        y0, y1 = max(0, ys[0] - 1), min(h, ys[-1] + 2)
        near = sum(k for c, k in colours.items() if max(abs(c[j] - rgb[j]) for j in range(3)) <= 40)
        one = not colours or near >= 0.98 * sum(colours.values())
        if one:
            data = [alpha[y][x] for y in range(y0, y1) for x in range(x0, x1)]
        else:
            data = [v for y in range(y0, y1) for v in rows[y][4 * x0:4 * x1]]
        sym = f"a{n}"
        lines.append(f"static const uint8_t {sym}[{len(data)}] = {{ /* {name} */")
        for i in range(0, len(data), 40):
            lines.append("    " + ",".join(str(v) for v in data[i:i + 40]) + ",")
        lines.append("};")
        entries.append(f'    {{"{name}", {w}, {h}, {x0}, {y0}, {x1 - x0}, {y1 - y0}, {1 if one else 4}, 0x{rgb[0]:02X}{rgb[1]:02X}{rgb[2]:02X}u, {sym}}},')
    lines += ["", "const menu_art menu_art_list[] = {"] + entries + ["};",
              f"const int menu_art_count = {len(entries)};", ""]
    text = "\n".join(lines)
    try:
        if open(out).read() == text:
            return
    except OSError:
        pass
    tmp = out + ".tmp"
    with open(tmp, "w") as f:
        f.write(text)
    os.replace(tmp, out)


if __name__ == "__main__":
    main()
