#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""mkpads.py: the controller pictures of Options > CONTROLLERS (menu/menu_ctl.c), made from Kenney's whole-controller
shapes (Input Prompts 1.5A, CC0: menu/art/pads-src, copied from the pack's Vector folders). Run by hand when the shapes
or the table below change; its outputs are kept in the tree and carried by the program like the other menu pictures
(mkart.py embeds menu/art/pads):

  menu/art/pads/KIND.png         the shape as Kenney ships it: one solid silhouette whose buttons are holes (even-odd),
                                 white coverage (the menu tints it)
  menu/art/pads/KIND_PART.png    a part's hole (the ring between a hole and an island in it), white coverage, in the
                                 same 1024 x 1024 frame (16 px a unit of Kenney's 64-unit box): the menu draws it green
                                 when the part is pressed
  menu/menu_pads.inc             the table: each kind's parts, where each part's callout line starts (the hole's middle,
                                 or for a part with no hole of its own a point on the shape: the triggers, bumpers, the
                                 small middle buttons), and the shape's bounds

The design (owner 2026-11-16, the mockup's kart.py solid_pad and SOLID_AT): every pad is Kenney's shape as shipped; a
part finds its hole as the nearest subpath within 2.5 units of the part's place, the D-pad as every hole within 4 units
smaller than 8 (the PlayStation's four arrows); parts with no hole anchor at the SOLID_AT points.

PIL only (no SVG library): the files are one path of absolute M, L and Q commands; each subpath is flattened and
filled at 4x and the even-odd rule is the XOR of the subpaths' fills."""
import os
import re
import sys
from PIL import Image, ImageChops, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
MENU = os.path.join(HERE, "..", "..", "menu")
SRC = os.path.join(MENU, "art", "pads-src")
OUT = os.path.join(MENU, "art", "pads")
INC = os.path.join(MENU, "menu_pads.inc")
UNIT = 16          # pixels a unit in the stored pictures (64 units: 1024 px)
SS = 4             # supersampling

# the parts (menu_ctl.h MP_*): SDL's gamepad places; a GameCube controller's A is south, B west, X east, Y north, Z the
# right bumper's place, L and R the triggers', the C-stick the right stick's
PARTS = ["SOUTH", "EAST", "WEST", "NORTH", "LB", "RB", "LT", "RT", "LS", "RS", "DPAD", "START", "BACK"]

# kind: (Kenney file, {part: ("hole", x, y) | ("at", x, y)})
KINDS = {
    "xbox": ("controller_xboxseries", {
        "SOUTH": ("hole", 43.0, 29.0), "EAST": ("hole", 47.0, 25.0), "WEST": ("hole", 39.0, 25.0),
        "NORTH": ("hole", 43.0, 21.0), "LS": ("hole", 20.5, 23.5), "DPAD": ("hole", 25.5, 32.5),
        "RS": ("hole", 36.0, 32.0),
        "LT": ("at", 16.9, 17.6), "LB": ("at", 21.0, 16.3), "RB": ("at", 43.0, 16.3), "RT": ("at", 47.1, 17.6),
        "BACK": ("at", 28.6, 24.8), "START": ("at", 35.4, 24.8)}),
    "ps": ("controller_playstation5", {
        "SOUTH": ("hole", 46.6, 29.3), "EAST": ("hole", 49.4, 26.3), "WEST": ("hole", 43.5, 26.3),
        "NORTH": ("hole", 46.6, 23.4), "LS": ("hole", 25.0, 32.1), "RS": ("hole", 38.9, 32.1),
        "DPAD": ("dpad", 17.85, 25.95),
        "LT": ("at", 13.9, 18.6), "LB": ("at", 18.6, 16.9), "RB": ("at", 45.4, 16.9), "RT": ("at", 50.1, 18.6),
        "START": ("at", 41.8, 19.2), "BACK": ("at", 22.2, 19.2)}),
    "gc": ("gamecube_controller", {
        "SOUTH": ("hole", 46.0, 24.0), "WEST": ("hole", 39.5, 26.5), "LS": ("hole", 18.0, 25.0),
        "RS": ("hole", 40.0, 37.0), "DPAD": ("hole", 24.0, 37.0),
        "LT": ("at", 17.4, 16.8), "RT": ("at", 48.6, 17.2), "RB": ("at", 44.4, 16.4), "NORTH": ("at", 44.85, 19.4),
        "EAST": ("at", 50.5, 22.85), "START": ("at", 32.0, 25.0)}),
    # the Steam Controller (2015): two round trackpads (the left one the D-pad, the right one the right stick), the
    # stick, the face buttons
    "steam": ("controller_steam", {
        "SOUTH": ("hole", 37.5, 35.5), "EAST": ("hole", 40.5, 32.5), "WEST": ("hole", 34.5, 32.5),
        "NORTH": ("hole", 37.5, 29.5), "LS": ("hole", 26.5, 32.5), "DPAD": ("hole", 19.0, 25.0),
        "RS": ("hole", 45.0, 25.0),
        "LT": ("at", 14.5, 18.2), "LB": ("at", 19.5, 17.0), "RB": ("at", 44.5, 17.0), "RT": ("at", 49.5, 18.2),
        "BACK": ("at", 28.6, 25.0), "START": ("at", 35.4, 25.0)}),
    # the Steam Controller (2026): the D-pad and the face buttons on top, the two square trackpads below (the sticks'
    # place in the picture)
    "steam2026": ("controller_steam_new", {
        "SOUTH": ("hole", 42.0, 29.0), "EAST": ("hole", 46.0, 25.0), "WEST": ("hole", 38.0, 25.0),
        "NORTH": ("hole", 42.0, 21.0), "DPAD": ("hole", 21.0, 25.0), "LS": ("hole", 24.48, 36.5),
        "RS": ("hole", 39.5, 36.5),
        "LT": ("at", 14.5, 17.6), "LB": ("at", 19.5, 16.4), "RB": ("at", 44.5, 16.4), "RT": ("at", 49.5, 17.6),
        "BACK": ("at", 29.0, 22.0), "START": ("at", 35.0, 22.0)}),
    # the keyboard: its shape only (the ports page's card)
    "keyboard": ("keyboard", {}),
}


def subpaths(name):
    t = open(os.path.join(SRC, name + ".svg")).read()
    out = []
    for d in re.findall(r'<path[^>]*\sd="([^"]+)"', t):
        toks = re.findall(r"[MLQZmlqz]|-?\d+(?:\.\d+)?", d)
        cur, pts, cmd, i = None, None, None, 0
        while i < len(toks):
            tk = toks[i]
            if tk in "MLQZmlqz":
                cmd = tk.upper()
                i += 1
                if cmd == "Z":
                    continue
                if cmd == "M":
                    if pts:
                        out.append(pts)
                    pts = []
                continue
            if cmd in ("M", "L"):
                cur = (float(toks[i]), float(toks[i + 1]))
                pts.append(cur)
                i += 2
                if cmd == "M":
                    cmd = "L"   # (an M's further pairs are lines)
            elif cmd == "Q":
                c = (float(toks[i]), float(toks[i + 1]))
                e = (float(toks[i + 2]), float(toks[i + 3]))
                for k in range(1, 9):
                    s = k / 8.0
                    pts.append(((1 - s) ** 2 * cur[0] + 2 * (1 - s) * s * c[0] + s * s * e[0],
                                (1 - s) ** 2 * cur[1] + 2 * (1 - s) * s * c[1] + s * s * e[1]))
                cur = e
                i += 4
            else:
                raise SystemExit("mkpads: %s: command %s" % (name, cmd))
        if pts:
            out.append(pts)
    return out


def box(p):
    xs, ys = [q[0] for q in p], [q[1] for q in p]
    return min(xs), min(ys), max(xs), max(ys)


def fill(polys):
    """the even-odd fill of `polys` (units) as a 1024 x 1024 coverage picture, white"""
    n = 64 * UNIT * SS
    acc = Image.new("1", (n, n), 0)
    for p in polys:
        m = Image.new("1", (n, n), 0)
        ImageDraw.Draw(m).polygon([(x * UNIT * SS, y * UNIT * SS) for x, y in p], fill=1)
        acc = ImageChops.logical_xor(acc, m)
    a = acc.convert("L").resize((64 * UNIT, 64 * UNIT), Image.BOX)
    im = Image.new("RGBA", a.size, (255, 255, 255, 0))
    im.putalpha(a)
    return im


def main():
    os.makedirs(OUT, exist_ok=True)
    lines = ["/* menu_pads.inc: made by app/tools/mkpads.py from Kenney's controller shapes (menu/art/pads-src, CC0); do",
             " * not edit. Per kind: its picture, the shape's bounds (units of Kenney's 64-unit box), and each part's callout",
             " * point and its hole's picture (\"\" none: a part the shape has no hole for). */", ""]
    kinds = []
    for kind, (file, parts) in KINDS.items():
        subs = subpaths(file)
        body = max(subs, key=lambda p: (box(p)[2] - box(p)[0]) * (box(p)[3] - box(p)[1]))
        holes = [p for p in subs if p is not body]
        fill(subs).save(os.path.join(OUT, kind + ".png"))
        bx = box(body)
        rows = []
        for pid in PARTS:
            if pid not in parts:
                continue
            how, px, py = parts[pid]
            art = ""
            if how in ("hole", "dpad"):
                def mid(p):
                    b = box(p)
                    return (b[0] + b[2]) / 2, (b[1] + b[3]) / 2

                def size(p):
                    b = box(p)
                    return max(b[2] - b[0], b[3] - b[1])
                if how == "dpad":
                    mine = [p for p in holes if (mid(p)[0] - px) ** 2 + (mid(p)[1] - py) ** 2 < 16 and size(p) < 8]
                else:
                    near = min(holes, key=lambda p: (mid(p)[0] - px) ** 2 + (mid(p)[1] - py) ** 2)
                    mine = [near] if (mid(near)[0] - px) ** 2 + (mid(near)[1] - py) ** 2 < 6.25 else []
                if not mine:
                    raise SystemExit("mkpads: %s %s: no hole near (%.2f, %.2f)" % (kind, pid, px, py))
                px = sum(mid(p)[0] for p in mine) / len(mine)
                py = sum(mid(p)[1] for p in mine) / len(mine)
                # an island inside a hole (a stick's cap) stays the shape's: the hole's picture is the ring
                inner = []
                for p in holes:
                    if any(p is q for q in mine):
                        continue
                    b = box(p)
                    if any(box(q)[0] <= b[0] and box(q)[1] <= b[1] and b[2] <= box(q)[2] and b[3] <= box(q)[3]
                           for q in mine):
                        inner.append(p)
                art = "pads/%s_%s" % (kind, pid.lower())
                fill(mine + inner).save(os.path.join(OUT, "%s_%s.png" % (kind, pid.lower())))
            rows.append('    {MP_%s, %.3ff, %.3ff, "%s"},' % (pid, px, py, art))
        if rows:
            lines.append("static const mpad_part s_parts_%s[] = {" % kind)
            lines += rows
            lines.append("};")
        kinds.append('    {"%s", "pads/%s", %d, {%.3ff, %.3ff, %.3ff, %.3ff}, %s, %d},'
                     % (kind, kind, UNIT, bx[0], bx[1], bx[2], bx[3], "s_parts_" + kind if rows else "NULL",
                        len(rows)))
    lines += ["", "static const mpad_kind s_pad_kinds[] = {"] + kinds + ["};", ""]
    text = "\n".join(lines)
    with open(INC, "w") as f:
        f.write(text)
    print("mkpads: %d kinds -> %s, %s" % (len(KINDS), OUT, INC))


if __name__ == "__main__":
    main()
