#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""mkcursors.py CURSORS_DIR OUT.c: Piconet's cursor set as C data, a build step (app/build.sh, build-win.sh,
tools/fastbuild.py), so the program carries its cursors and loads no file for them.

CURSORS_DIR is app/cursors: set/NAME_64.png, NAME_96.png, NAME_128.png (straight RGBA, 8 bits, the 100, 150 and 200 %
sizes) and hotspots.txt (make_cursors.py's table: NAME, then the hotspot at each size as "(x, y)", then a note). Every
row whose three images are in set/ is embedded; the busy cursor's animation frames set/busy_fN_SIZE.png (N 1..3; frame 0
is busy itself) take busy's hotspots. The rows with no images (the brush footprints, which the program builds from the
brush and the canvas's zoom) are named in the output's head.

OUT.c defines app_cursor_images[] and app_cursor_image_count (app_cursor.h): each image's name, size, hotspot and its
pixels as 32-bit words 0xAARRGGBB, straight alpha, top row first (a little-endian word is the B, G, R, A bytes of a
32-bit Windows DIB, and SDL's SDL_PIXELFORMAT_ARGB8888). Python's own zlib only (no Pillow): the images' PNG data
inflated and unfiltered here. The output is written only when its text changed (ninja's restat)."""
import os
import re
import struct
import sys
import zlib

SIZES = (64, 96, 128)   # the 100, 150 and 200 % sizes (make_cursors.py's SCALES)


def png_rgba(path):
    """(width, height, rows of RGBA bytes) of an 8-bit RGBA, non-interlaced PNG"""
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise SystemExit(f"mkcursors: {path}: not a PNG")
    pos, idat, head = 8, b"", None
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            head = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat += body
        elif kind == b"IEND":
            break
        pos += 12 + n
    w, h, depth, colour, _, _, interlace = head
    if depth != 8 or colour != 6 or interlace != 0:
        raise SystemExit(f"mkcursors: {path}: 8-bit RGBA non-interlaced only (depth {depth}, colour type {colour}, interlace {interlace})")
    raw = zlib.decompress(idat)
    stride, bpp = w * 4, 4
    rows, prev = [], bytearray(stride)
    for y in range(h):
        f, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0
            b = prev[x]
            c = prev[x - bpp] if x >= bpp else 0
            if f == 1:
                line[x] = (line[x] + a) & 255
            elif f == 2:
                line[x] = (line[x] + b) & 255
            elif f == 3:
                line[x] = (line[x] + ((a + b) >> 1)) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
            elif f != 0:
                raise SystemExit(f"mkcursors: {path}: filter {f}")
        rows.append(bytes(line))
        prev = line
    return w, h, rows


def main():
    if len(sys.argv) != 3:
        raise SystemExit("mkcursors.py CURSORS_DIR OUT.c")
    src, out = sys.argv[1], sys.argv[2]
    table = []                      # (name, {size: (x, y)})
    for line in open(os.path.join(src, "hotspots.txt")):
        if not line.strip():
            continue
        cols = line.rstrip("\n").split("\t")
        spots = [tuple(int(v) for v in re.findall(r"-?\d+", c)) for c in cols[1:4]]
        if len(cols) < 4 or any(len(s) != 2 for s in spots):
            raise SystemExit(f"mkcursors: hotspots.txt: cannot read {line!r}")
        table.append((cols[0], dict(zip(SIZES, spots))))
    spots = dict(table)
    names, skipped = [], []
    for name, _ in table:
        have = [os.path.exists(os.path.join(src, "set", f"{name}_{s}.png")) for s in SIZES]
        if all(have):
            names.append((name, name))
        elif any(have):
            raise SystemExit(f"mkcursors: {name}: some of its sizes are missing in set/")
        else:
            skipped.append(name)
    if "busy" in spots:
        for k in range(1, 10):
            if os.path.exists(os.path.join(src, "set", f"busy_f{k}_{SIZES[0]}.png")):
                names.append((f"busy_f{k}", "busy"))
    lines = ["/* app_cursor_data.c: made by tools/mkcursors.py from app/cursors (set/ and hotspots.txt); do not edit.",
             f" * {len(names)} cursors at {', '.join(map(str, SIZES))} px. Not embedded (no images in set/): "
             f"{', '.join(skipped) or 'none'}. */",
             "#include <stdint.h>", '#include "app_cursor.h"', ""]
    entries = []
    for name, spot_of in names:
        for s in SIZES:
            w, h, rows = png_rgba(os.path.join(src, "set", f"{name}_{s}.png"))
            if s > 128:   # app_cursor.h's APP_CURSOR_SIZE_MAX: the Windows mask's bound
                raise SystemExit(f"mkcursors: {s} px is over APP_CURSOR_SIZE_MAX (128)")
            if w != s or h != s:
                raise SystemExit(f"mkcursors: {name}_{s}.png is {w}x{h}")
            x, y = spots[spot_of][s]
            if not (0 <= x < s and 0 <= y < s):
                raise SystemExit(f"mkcursors: {name} {s}: hotspot {x},{y} outside the image")
            sym = f"px_{name}_{s}"
            words = []
            for r in rows:
                for i in range(0, len(r), 4):
                    R, G, B, A = r[i:i + 4]
                    words.append(f"0x{A:02X}{R:02X}{G:02X}{B:02X}u")
            lines.append(f"static const uint32_t {sym}[{s * s}] = {{")
            for i in range(0, len(words), 12):
                lines.append("    " + ",".join(words[i:i + 12]) + ",")
            lines.append("};")
            entries.append(f'    {{"{name}", {s}, {x}, {y}, {sym}}},')
    lines += ["", "const app_cursor_image app_cursor_images[] = {"] + entries + ["};",
              f"const int app_cursor_image_count = {len(entries)};", ""]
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
