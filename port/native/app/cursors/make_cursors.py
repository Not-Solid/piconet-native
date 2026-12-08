#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Piconet cursor set: design sheet + per-cursor PNGs (Pillow only, supersampled vector drawing).

Every shape is drawn in a 32-unit design grid, rendered at 8x supersampling and box-filtered down, so edges are
smooth at every size: 64 / 96 / 128 px at 100 / 150 / 200 % (SCALES; 2x the first set's 32 / 48 / 64, owner
2026-11-15 "2x normal size", after a 1.3x step at 42 / 63 / 84). The cursors go to set/ and hotspots.txt; the design sheet and the per-cursor
hotspot overlays go to $CURSOR_SHEET_DIR (default: this folder's sheet/, not kept in git). Pass 1 draws every shape grown by the edge width in true black; pass 2 draws the bodies.
Hotspots are kept on a pixel centre at every size."""
import math, os
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
SCR = os.path.dirname(HERE)
OUT = os.path.join(HERE, "set")
FONTS = "/mnt/p/Piconet-Repos/piconet-launcher/net/src/Launcher.App/Assets/Fonts/"
SS = 8
WHITE = (255, 255, 255, 255)
BLACK = (0, 0, 0, 255)
GREEN = (0x3D, 0xFF, 0x6A, 255)
DEBUG = (255, 43, 214, 255)   # magenta: debug marks only, never in a cursor
SCALES = [(2.0, 64), (3.0, 96), (4.0, 128)]   # (design units to px, px): the 100, 150, 200 % sizes
P1, P15, P2 = (px for _, px in SCALES)
SHEET = os.environ.get("CURSOR_SHEET_DIR") or os.path.join(HERE, "sheet")

# ---------------------------------------------------------------- geometry
def add(a, b): return (a[0] + b[0], a[1] + b[1])
def sub(a, b): return (a[0] - b[0], a[1] - b[1])
def mul(a, k): return (a[0] * k, a[1] * k)
def norm(a):
    l = math.hypot(*a); return (a[0] / l, a[1] / l)
def perp(a): return (-a[1], a[0])
def rot(p, ang, c=(0, 0)):
    s, co = math.sin(ang), math.cos(ang); x, y = p[0] - c[0], p[1] - c[1]
    return (c[0] + x * co - y * s, c[1] + x * s + y * co)

def area(poly):
    return 0.5 * sum(poly[i][0] * poly[(i + 1) % len(poly)][1] - poly[(i + 1) % len(poly)][0] * poly[i][1]
                     for i in range(len(poly)))

def inset(poly, d):
    """move every edge inward by d (miter joins)"""
    n = len(poly); sgn = 1 if area(poly) > 0 else -1
    lines = []
    for i in range(n):
        a, b = poly[i], poly[(i + 1) % n]
        nv = norm(perp(sub(b, a)))
        nv = mul(nv, sgn)            # inward for this orientation (y down)
        lines.append((add(a, mul(nv, d)), sub(b, a)))
    out = []
    for i in range(n):
        (p1, d1), (p2, d2) = lines[i - 1], lines[i]
        den = d1[0] * d2[1] - d1[1] * d2[0]
        if abs(den) < 1e-9:
            out.append(p2); continue
        t = ((p2[0] - p1[0]) * d2[1] - (p2[1] - p1[1]) * d2[0]) / den
        out.append(add(p1, mul(d1, t)))
    return out

def seg_quad(a, b, w):
    n = mul(norm(perp(sub(b, a))), w / 2)
    return [add(a, n), add(b, n), sub(b, n), sub(a, n)]

def parallelogram(x0, y0, x1, y1, lean):
    """box x0..x1, y0..y1 leaning forward: top shifted right by (y1-y0)*tan(lean)"""
    dx = (y1 - y0) * math.tan(math.radians(lean))
    return [(x0 + dx, y0), (x1 + dx, y0), (x1, y1), (x0, y1)]

def chamfer_rect(x0, y0, x1, y1, c):
    return [(x0 + c, y0), (x1 - c, y0), (x1, y0 + c), (x1, y1 - c), (x1 - c, y1), (x0 + c, y1), (x0, y1 - c), (x0, y0 + c)]

# ---------------------------------------------------------------- a cursor: ops in units
class Shape:
    def __init__(self, name, hot, size=32, note=""):
        self.name, self.hot, self.size, self.note = name, hot, size, note
        self.ops = []
    def poly(self, pts, col=WHITE, edge=True):
        self.ops.append(("poly", [tuple(p) for p in pts], col, edge)); return self
    def circle(self, c, r, col=WHITE, edge=True):
        self.ops.append(("circle", tuple(c), r, col, edge)); return self
    def line(self, pts, w, col=WHITE, edge=True):
        for a, b in zip(pts, pts[1:]):
            self.poly(seg_quad(a, b, w), col, edge)
        for p in pts[1:-1]:
            self.circle(p, w / 2, col, edge)
        return self

def hot_px(hot, s):
    return (int(math.floor(hot[0] * s + 1e-6)), int(math.floor(hot[1] * s + 1e-6)))

def render(sh, s, edge_px=1.0, shadow=True, ss=SS):
    W = int(round(sh.size * s))
    hp = hot_px(sh.hot, s)
    def T(p):
        return (((p[0] - sh.hot[0]) * s + hp[0] + 0.5) * ss, ((p[1] - sh.hot[1]) * s + hp[1] + 0.5) * ss)
    big = W * ss
    e = edge_px * s * ss
    mask = Image.new("L", (big, big), 0)
    md = ImageDraw.Draw(mask)
    col = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    cd = ImageDraw.Draw(col)
    for op in sh.ops:
        if op[0] == "poly":
            pts = [T(p) for p in op[1]]
            if op[3]:
                md.polygon(pts, fill=255)
                md.line(pts + [pts[0]], fill=255, width=max(1, int(round(2 * e))), joint="curve")
                for p in pts:
                    md.ellipse([p[0] - e, p[1] - e, p[0] + e, p[1] + e], fill=255)
            cd.polygon(pts, fill=op[2])
        else:
            c = T(op[1]); r = op[2] * s * ss
            if op[4]:
                md.ellipse([c[0] - r - e, c[1] - r - e, c[0] + r + e, c[1] + r + e], fill=255)
            cd.ellipse([c[0] - r, c[1] - r, c[0] + r, c[1] + r], fill=op[3])
    out = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    if shadow:
        sm = mask.filter(ImageFilter.GaussianBlur(1.1 * s * ss))
        sm = sm.point(lambda v: int(v * 0.42))
        sl = Image.new("RGBA", (big, big), (0, 0, 0, 0))
        sl.paste((0, 0, 0, 255), (int(0.5 * s * ss), int(1.0 * s * ss)), sm)
        out = Image.alpha_composite(out, sl)
    bl = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    bl.paste(BLACK, (0, 0), mask)
    out = Image.alpha_composite(out, bl)
    out = Image.alpha_composite(out, col)
    return out.resize((W, W), Image.BOX), hp

# ---------------------------------------------------------------- the set
def pointer_a(name="pointer", scale=1.0, at=(0, 0)):
    """direction A, the chevron: a concave arrowhead, the long left wing leaning forward, no stem"""
    sh = Shape(name, (3 + at[0], 2 + at[1]))
    P = [(3, 2), (4.6, 24.5), (10.2, 18.6), (20.5, 17.4)]
    P = [add((3 + at[0], 2 + at[1]), mul(sub(p, (3, 2)), scale)) for p in P]
    sh.poly(P)
    sh.pts = P
    return sh

def pointer_b2(name="pointer_b"):
    """direction B, built from a dart and a band cut across its long wing"""
    sh = Shape(name, (3, 2))
    T, L, N, R = (3, 2), (5.0, 26.0), (10.4, 17.0), (19.4, 18.4)
    # cut band: lines through two points along the long wing, the cut leaning like the plates (parallel to N->R?)
    def clip(poly, a, n, keep_pos):
        # keep points where dot(p-a, n) >= 0 (keep_pos) or <= 0
        out = []
        for i in range(len(poly)):
            p, q = poly[i], poly[(i + 1) % len(poly)]
            dp = (p[0] - a[0]) * n[0] + (p[1] - a[1]) * n[1]
            dq = (q[0] - a[0]) * n[0] + (q[1] - a[1]) * n[1]
            if not keep_pos: dp, dq = -dp, -dq
            if dp >= 0: out.append(p)
            if (dp >= 0) != (dq >= 0):
                t = dp / (dp - dq); out.append(add(p, mul(sub(q, p), t)))
        return out
    body = [T, L, N, R]
    cutdir = norm(sub(R, N))           # the cut runs parallel to the notch's outer edge
    n = perp(cutdir)
    c1 = (4.3, 16.6)
    nn = n if n[1] > 0 else (-n[0], -n[1])   # pointing down the wing
    front = clip(body, c1, nn, False)
    tail = clip(body, add(c1, mul(nn, 2.8)), nn, True)
    sh.poly(front); sh.poly(tail)
    return sh

def pointer_active():
    sh = pointer_a("pointer_active")
    ins = inset(sh.pts, 2.6)
    sh.poly(ins, GREEN, edge=False)
    return sh

def cross(name="cross", ticks=False):
    sh = Shape(name, (16, 16))
    c = (16, 16); w = 2.0; r0, r1 = 4.0, 14.0 if not ticks else 15.0
    for d in [(1, 0), (-1, 0), (0, 1), (0, -1)]:
        sh.line([add(c, mul(d, r0)), add(c, mul(d, r1))], w)
    if ticks:
        for d in [(1, 0), (-1, 0), (0, 1), (0, -1)]:
            p = perp(d)
            for r in (8.0, 12.0):
                a = add(c, mul(d, r))
                sh.line([sub(a, mul(p, 2.6)), add(a, mul(p, 2.6))], 1.2)
    sh.poly([(15.25, 15.25), (16.75, 15.25), (16.75, 16.75), (15.25, 16.75)], GREEN)
    return sh

def eyedropper(name="eyedropper", swatch=(0x3D, 0xFF, 0x6A, 255)):
    tip = (2.5, 29.5)
    sh = Shape(name, tip)
    d = norm((1, -1)); n = perp(d)
    P = lambda along, side: add(add(tip, mul(d, along)), mul(n, side))
    # needle: a long sharp spike
    sh.poly([tip, P(13, 1.9), P(13, -1.9)])
    # collar: a short leaning plate across the axis
    sh.poly([P(12.2, 4.4), P(15.0, 4.4), P(15.0, -4.4), P(12.2, -4.4)])
    # bulb: an angular capsule that holds the colour under the tip
    bulb = [P(16.0, 3.6), P(22.5, 5.0), P(27.0, 2.2), P(27.0, -2.2), P(22.5, -5.0), P(16.0, -3.6)]
    sh.poly(bulb)
    sh.poly(inset(bulb, 1.25), BLACK, edge=False)
    sh.poly(inset(bulb, 2.0), swatch, edge=False)
    return sh

def claw(name, closed):
    """a gripper: a flat bar, two arms with inward teeth; open the arms splay, shut they close on a green load"""
    sh = Shape(name, (16, 17))
    if closed:
        sh.poly([(8.0, 3.0), (24.0, 3.0), (24.0, 6.4), (8.0, 6.4)])
        arm = [(8.0, 5.0), (11.4, 5.0), (11.4, 19.5), (15.0, 22.5), (11.4, 24.5), (11.4, 27.0), (8.0, 27.0)]
        sh.poly(arm); sh.poly([(32 - x, y) for x, y in arm])
        sh.poly(chamfer_rect(13.0, 9.5, 19.0, 20.0, 1.3), GREEN)
    else:
        sh.poly([(5.0, 3.0), (27.0, 3.0), (27.0, 6.4), (5.0, 6.4)])
        arm = [(5.0, 5.0), (8.4, 5.0), (8.4, 18.5), (12.6, 21.8), (8.4, 23.8), (8.4, 26.5), (5.0, 26.5)]
        ang = math.radians(12)
        armL = [rot(p, ang, (6.7, 5.0)) for p in arm]
        sh.poly(armL); sh.poly([(32 - x, y) for x, y in armL])
        sh.poly([(15.25, 16.25), (16.75, 16.25), (16.75, 17.75), (15.25, 17.75)], GREEN)
    return sh

def rotate_c():
    sh = Shape("rotate", (16, 16))
    c = (16, 16); r = 10.0; w = 2.4
    a0, a1 = math.radians(-205), math.radians(30)
    pts = [add(c, (r * math.cos(a0 + (a1 - a0) * i / 28), r * math.sin(a0 + (a1 - a0) * i / 28))) for i in range(29)]
    sh.line(pts[:-2], w)
    # arrowhead at the end, along the tangent
    end = pts[-1]; tang = norm(sub(pts[-1], pts[-3])); nn = perp(tang)
    base = sub(end, mul(tang, 1.0))
    sh.poly([add(base, mul(tang, 5.0)), add(base, mul(nn, 4.6)), sub(base, mul(tang, 1.2)), sub(base, mul(nn, 4.6))])
    sh.poly([(15.25, 15.25), (16.75, 15.25), (16.75, 16.75), (15.25, 16.75)], GREEN)
    return sh

def scale_c(name, deg):
    sh = Shape(name, (16, 16))
    c = (16, 16); d = (math.cos(math.radians(deg)), math.sin(math.radians(deg))); n = perp(d)
    L = 13.0; head = 6.0; hw = 4.4
    for sgn in (1, -1):
        dd = mul(d, sgn)
        tip = add(c, mul(dd, L)); base = sub(tip, mul(dd, head))
        sh.poly([tip, add(base, mul(n, hw)), add(base, mul(dd, 1.4)), sub(base, mul(n, hw))])
        sh.line([add(c, mul(dd, 3.0)), add(base, mul(dd, 1.0))], 2.0)
    q = [add(c, add(mul(d, a), mul(n, b))) for a, b in [(-2.6, -2.6), (2.6, -2.6), (2.6, 2.6), (-2.6, 2.6)]]
    sh.poly(q)
    return sh

def textbar():
    sh = Shape("text", (16, 16))
    sh.poly([(15.0, 7.5), (17.0, 7.5), (17.0, 24.5), (15.0, 24.5)])
    sh.poly(parallelogram(12.0, 5.0, 19.0, 7.6, 30))
    sh.poly(parallelogram(13.0, 24.4, 20.0, 27.0, 30))
    return sh

def not_allowed():
    sh = pointer_a("not_allowed", scale=0.82)
    plate = chamfer_rect(16.5, 16.5, 29.5, 29.5, 2.4)
    sh.poly(plate)
    sh.poly(seg_quad((19.2, 26.8), (26.8, 19.2), 2.3), BLACK, edge=False)
    return sh

def busy(frame):
    sh = pointer_a("busy", scale=0.82)
    for i in range(3):
        x0 = 13.0 + i * 5.6
        p = parallelogram(x0, 21.5, x0 + 3.4, 29.0, 20)
        sh.poly(p, GREEN if i == frame else WHITE)
    return sh

def brush(n, s, round_tip=False, cell_1x=6):
    """the footprint: n x n emblem pixels at the emblem's zoom (cell_1x px per emblem pixel at 1x), snapped to the
    grid; black-white-black so it reads on white and on black pixels; the hotspot cell's centre marked green"""
    z = int(round(cell_1x * s)); W = int(round(32 * s))
    cells = set()
    r = n // 2
    for j in range(-r, r + 1):
        for i in range(-r, r + 1):
            if round_tip and n >= 3 and abs(i) == r and abs(j) == r:
                continue
            cells.add((i, j))
    w = max(1, int(round(s)))      # white line
    e = max(1, int(round(s * 0.75)))
    c0 = (W - n * z) // 2
    def m(grow):
        im = Image.new("L", (W, W), 0); d = ImageDraw.Draw(im)
        for (i, j) in cells:
            x = c0 + (i + r) * z; y = c0 + (j + r) * z
            d.rectangle([x - grow, y - grow, x + z - 1 + grow, y + z - 1 + grow], fill=255)
        if grow < 0:   # erosion of a union is not the union of erosions: erode the union instead
            base = m(0)
            return base.filter(ImageFilter.MinFilter(2 * (-grow) + 1))
        return im
    M = m(0); D = m(e)
    E = M.filter(ImageFilter.MinFilter(2 * w + 1))
    E2 = E.filter(ImageFilter.MinFilter(2 * e + 1))
    from PIL import ImageChops
    black_out = ImageChops.subtract(D, M)
    white = ImageChops.subtract(M, E)
    black_in = ImageChops.subtract(E, E2)
    out = Image.new("RGBA", (W, W), (0, 0, 0, 0))
    out.paste((255, 255, 255, 38), (0, 0), E2)
    out.paste(BLACK, (0, 0), black_out); out.paste(BLACK, (0, 0), black_in)
    out.paste(WHITE, (0, 0), white)
    hc = c0 + r * z + z // 2
    g = max(1, int(round(s)))
    gx = hc - g // 2
    if n == 1:
        pass
    else:
        ImageDraw.Draw(out).rectangle([gx - e, gx - e, gx + g - 1 + e, gx + g - 1 + e], fill=BLACK)
        ImageDraw.Draw(out).rectangle([gx, gx, gx + g - 1, gx + g - 1], fill=GREEN)
    return out, (hc, hc)


# ---------------------------------------------------------------- shared parts for the editors
def badge(sh, glyph):
    """the set's one badge: a white chamfered plate bottom-right, a black glyph (plus, minus, slash)"""
    sh.poly(chamfer_rect(18.5, 18.5, 29.5, 29.5, 2.2))
    if glyph in ("plus", "minus"):
        sh.poly(seg_quad((20.8, 24.0), (27.2, 24.0), 2.1), BLACK, edge=False)
    if glyph == "plus":
        sh.poly(seg_quad((24.0, 20.8), (24.0, 27.2), 2.1), BLACK, edge=False)
    if glyph == "slash":
        sh.poly(seg_quad((21.2, 26.8), (26.8, 21.2), 2.3), BLACK, edge=False)
    return sh

def node(sh, c, r=3.3, fill=None):
    """a course point: a chamfered square, hollow, a green centre (the hotspot)"""
    sh.poly(chamfer_rect(c[0] - r, c[1] - r, c[0] + r, c[1] + r, r * 0.35))
    if fill is None:
        sh.poly(inset(chamfer_rect(c[0] - r, c[1] - r, c[0] + r, c[1] + r, r * 0.35), 1.3), BLACK, edge=False)
        g = 0.75
        sh.poly([(c[0] - g, c[1] - g), (c[0] + g, c[1] - g), (c[0] + g, c[1] + g), (c[0] - g, c[1] + g)], GREEN, edge=False)
    else:
        sh.poly(inset(chamfer_rect(c[0] - r, c[1] - r, c[0] + r, c[1] + r, r * 0.35), 1.1), fill, edge=False)
    return sh

def hot_dot(sh, c, g=0.75):
    sh.poly([(c[0] - g, c[1] - g), (c[0] + g, c[1] - g), (c[0] + g, c[1] + g), (c[0] - g, c[1] + g)], GREEN)

def arrowhead(sh, tip, d, length=4.6, half=3.4, col=WHITE):
    d = norm(d); n = perp(d); base = sub(tip, mul(d, length))
    sh.poly([tip, add(base, mul(n, half)), add(base, mul(d, 0.9)), sub(base, mul(n, half))], col)

def chevron(sh, at, d, size=3.6, w=2.2):
    d = norm(d); n = perp(d)
    sh.line([add(sub(at, mul(d, size * 0.8)), mul(n, size)), at, sub(sub(at, mul(d, size * 0.8)), mul(n, size))], w)

def mirror_x(sh, name):
    m = Shape(name, (32 - sh.hot[0], sh.hot[1]))
    for op in sh.ops:
        if op[0] == "poly":
            m.ops.append(("poly", [(32 - x, y) for x, y in op[1]][::-1], op[2], op[3]))
        else:
            m.ops.append(("circle", (32 - op[1][0], op[1][1]), op[2], op[3], op[4]))
    return m

# ---------------------------------------------------------------- track editor
def add_point(name="add_point", glyph="plus"):
    sh = Shape(name, (11, 12))
    d = norm((1, -0.6))
    sh.line([sub((11, 12), mul(d, 10)), add((11, 12), mul(d, 10))], 1.5)     # the course line
    node(sh, (11, 12))
    return badge(sh, glyph)

PLATE_LEAN = 40
def ground_plate(sh, c, w=15.0, h=6.0):
    pl = parallelogram(c[0] - w / 2, c[1] - h / 2, c[0] + w / 2, c[1] + h / 2, PLATE_LEAN)
    dx = h * math.tan(math.radians(PLATE_LEAN)) / 2
    pl = [(x - dx, y) for x, y in pl]
    sh.line(pl + [pl[0]], 1.3)
    return pl

def move_axis(name, axis):
    c = (16, 16)
    sh = Shape(name, c)
    if axis == "x":
        d = (1, 0)
    elif axis == "y":   # the ground's depth: along the plate's leaning side
        d = norm((math.tan(math.radians(PLATE_LEAN)), -1))
    else:
        d = (0, -1)
    if axis == "h":
        ground_plate(sh, (16, 28.0), 14.0, 3.6)
        sh.line([(16, 1.5), (16, 26.0)], 1.2)
        arrowhead(sh, (16, 2.8), (0, -1)); arrowhead(sh, (16, 24.6), (0, 1), 4.0, 3.2)
    else:
        ground_plate(sh, c, 10.0, 5.0)
        L = 15.2
        sh.line([sub(c, mul(d, L)), add(c, mul(d, L))], 1.2)
        arrowhead(sh, add(c, mul(d, 14.2)), d, 4.8, 3.6); arrowhead(sh, sub(c, mul(d, 14.2)), mul(d, -1), 4.8, 3.6)
    node(sh, c, 2.6 if axis == "h" else 3.0)
    return sh

def curve_handle():
    hot = (24, 8)
    sh = Shape("curve_handle", hot)
    nd = (9, 21)
    T = norm(sub(hot, nd)); N = perp(T)
    if N[1] < 0: N = mul(N, -1)
    pts = [add(add(nd, mul(T, t)), mul(N, 0.06 * t * t)) for t in [-4 + i for i in range(20)]]
    sh.line(pts, 1.8)
    sh.line([nd, sub(hot, mul(T, 2.5))], 1.1)
    node(sh, nd, 2.9)
    sh.poly(chamfer_rect(hot[0] - 2.6, hot[1] - 2.6, hot[0] + 2.6, hot[1] + 2.6, 0.9))
    hot_dot(sh, hot)
    return sh

def orbit():
    c = (16, 16)
    sh = Shape("orbit", c)
    rx, ry, tilt = 12.8, 5.6, math.radians(-14)
    a0, a1 = math.radians(150), math.radians(150 + 300)
    pts = [rot(add(c, (rx * math.cos(a0 + (a1 - a0) * i / 40), ry * math.sin(a0 + (a1 - a0) * i / 40))), tilt, c)
           for i in range(41)]
    sh.line(pts[:-3], 2.2)
    arrowhead(sh, pts[-1], sub(pts[-1], pts[-4]), 5.0, 3.8)
    r = 3.6
    sh.poly([(c[0], c[1] - r), (c[0] + r, c[1]), (c[0], c[1] + r), (c[0] - r, c[1])])
    hot_dot(sh, c)
    return sh

def pan():
    c = (16, 16)
    sh = Shape("pan", c)
    for d in [(1, 0), (-1, 0), (0, 1), (0, -1)]:
        arrowhead(sh, add(c, mul(d, 14.5)), d, 5.6, 4.2)
    sh.poly(chamfer_rect(12.0, 12.0, 20.0, 20.0, 1.4))
    sh.poly(inset(chamfer_rect(12.0, 12.0, 20.0, 20.0, 1.4), 1.6), BLACK, edge=False)
    hot_dot(sh, c)
    return sh

def zoom(name, plus):
    c = (16, 16)
    sh = Shape(name, c)
    R, L, w = 11.5, 5.5, 2.1
    for sx in (-1, 1):
        for sy in (-1, 1):
            corner = (c[0] + sx * R, c[1] + sy * R)
            sh.line([(corner[0] - sx * L, corner[1]), corner, (corner[0], corner[1] - sy * L)], w)
    sh.line([(11.5, 16), (20.5, 16)], 2.3)
    if plus:
        sh.line([(16, 11.5), (16, 20.5)], 2.3)
    return sh

def select_box(name="select_box", glyph=None):
    hot = (6, 6)
    sh = Shape(name, hot)
    sh.line([(hot[0] - 4.5, hot[1]), (hot[0] + 4.5, hot[1])], 1.6)
    sh.line([(hot[0], hot[1] - 4.5), (hot[0], hot[1] + 4.5)], 1.6)
    x0, y0, x1, y1 = 10.0, 10.0, 27.5 if glyph is None else 24.0, 24.0 if glyph is None else 21.0
    def dashes(a, b):
        L = math.hypot(*sub(b, a)); d = norm(sub(b, a)); t = 0.0
        while t < L - 0.5:
            sh.line([add(a, mul(d, t)), add(a, mul(d, min(L, t + 3.0)))], 1.5); t += 5.0
    dashes((x0, y0), (x1, y0)); dashes((x1, y0), (x1, y1)); dashes((x1, y1), (x0, y1)); dashes((x0, y1), (x0, y0))
    if glyph:
        badge(sh, glyph)
    return sh

def snap():
    c = (16, 16)
    sh = Shape("snap", c)
    for t in (-8.0, 8.0):   # the grid round the point, thin
        sh.line([(1.5, c[1] + t), (30.5, c[1] + t)], 1.0)
        sh.line([(c[0] + t, 1.5), (c[0] + t, 30.5)], 1.0)
    sh.line([(1.5, c[1]), (30.5, c[1])], 1.0)
    sh.line([(c[0], 1.5), (c[0], 30.5)], 1.0)
    sh.poly(chamfer_rect(c[0] - 4.0, c[1] - 4.0, c[0] + 4.0, c[1] + 4.0, 1.4), GREEN)
    return sh

def measure():
    hot = (4, 4)
    sh = Shape("measure", hot)
    sh.line([(hot[0] - 3.0, hot[1]), (hot[0] + 3.0, hot[1])], 1.5)
    sh.line([(hot[0], hot[1] - 3.0), (hot[0], hot[1] + 3.0)], 1.5)
    d = norm((1, 1)); n = perp(d)
    a = add(hot, mul(d, 6.5)); b = add(hot, mul(d, 32.5))
    body = [add(a, mul(n, 3.4)), add(b, mul(n, 3.4)), sub(b, mul(n, 3.4)), sub(a, mul(n, 3.4))]
    sh.poly(body)
    for i in range(1, 7):
        p = add(a, mul(d, i * 3.6)); ln = 2.6 if i % 2 == 0 else 1.5
        sh.poly(seg_quad(add(p, mul(n, 3.5)), add(p, mul(n, 3.4 - ln)), 1.0), BLACK, edge=False)
    return sh

# ---------------------------------------------------------------- replay editor and spectator
def scrub():
    hot = (16, 20)
    sh = Shape("scrub", hot)
    sh.line([(16, 9), (16, 29.5)], 1.8)
    sh.poly([(11, 2.5), (21, 2.5), (21, 8.0), (16, 12.0), (11, 8.0)])
    arrowhead(sh, (4.0, 20), (-1, 0), 4.4, 3.2); arrowhead(sh, (28.0, 20), (1, 0), 4.4, 3.2)
    hot_dot(sh, hot)
    return sh

def trim_in(name="trim_in"):
    hot = (13, 16)
    sh = Shape(name, hot)
    sh.poly([(11.5, 4), (19.5, 4), (19.5, 7.0), (14.5, 7.0), (14.5, 25.0), (19.5, 25.0), (19.5, 28.0), (11.5, 28.0)])
    sh.line([(6.5, 16), (11.0, 16)], 1.6); arrowhead(sh, (3.0, 16), (-1, 0), 4.2, 3.2)
    sh.line([(15.0, 16), (23.5, 16)], 1.6); arrowhead(sh, (27.5, 16), (1, 0), 4.2, 3.2)
    return sh

def split():
    hot = (16, 16)
    sh = Shape("split", hot)
    sh.poly(chamfer_rect(2.5, 12.0, 13.0, 20.0, 1.3))
    sh.poly(chamfer_rect(19.0, 12.0, 29.5, 20.0, 1.3))
    sh.line([(16, 8.5), (16, 29.5)], 1.4)
    sh.poly([(12.0, 2.5), (20.0, 2.5), (16.0, 8.5)])
    hot_dot(sh, hot)
    return sh

def keyframe_add():
    hot = (11, 11)
    sh = Shape("keyframe_add", hot)
    r = 6.5
    sh.poly([(hot[0], hot[1] - r), (hot[0] + r, hot[1]), (hot[0], hot[1] + r), (hot[0] - r, hot[1])])
    hot_dot(sh, hot, 1.0)
    return badge(sh, "plus")

def target_pick():
    c = (16, 16)
    sh = Shape("target_pick", c)
    for d in [(1, 0), (-1, 0), (0, 1), (0, -1)]:
        arrowhead(sh, add(c, mul(d, 5.2)), mul(d, -1), 5.4, 3.0)
    R = 12.0
    for k in range(4):
        a0 = math.radians(18 + 90 * k); a1 = math.radians(72 + 90 * k)
        sh.line([add(c, (R * math.cos(a0 + (a1 - a0) * i / 8), R * math.sin(a0 + (a1 - a0) * i / 8))) for i in range(9)], 1.6)
    hot_dot(sh, c, 1.0)
    return sh

def free_cam():
    c = (16, 16)
    sh = Shape("free_cam", c)
    for d in [(1, 1), (1, -1), (-1, 1), (-1, -1)]:
        d = norm(d)
        sh.line([add(c, mul(d, 3.6)), add(c, mul(d, 7.0))], 1.7)
    hot_dot(sh, c, 1.0)
    return sh

def speed_drag():
    c = (16, 16)
    sh = Shape("speed_drag", c)
    chevron(sh, (4.0, 16), (-1, 0))
    chevron(sh, (24.5, 16), (1, 0)); chevron(sh, (29.5, 16), (1, 0))
    sh.poly([(14.9, 10.5), (17.1, 10.5), (17.1, 21.5), (14.9, 21.5)])
    hot_dot(sh, c)
    return sh

def bookmark():
    hot = (16, 28)
    sh = Shape("bookmark", hot)
    sh.line([(16, 15.0), (16, 28.6)], 1.6)
    sh.poly([(10.5, 3.0), (21.5, 3.0), (21.5, 17.0), (16.0, 13.0), (10.5, 17.0)])
    return sh

def slip():
    c = (16, 16)
    sh = Shape("slip", c)
    blk = parallelogram(8.5, 11.0, 22.0, 21.0, 20)
    blk = [(x - 1.8, y) for x, y in blk]
    sh.poly(blk)
    sh.poly(seg_quad((12.4, 13.6), (11.0, 18.4), 1.0), BLACK, edge=False)
    sh.poly(seg_quad((19.6, 13.6), (18.2, 18.4), 1.0), BLACK, edge=False)
    arrowhead(sh, (2.0, 16), (-1, 0), 4.6, 3.6); arrowhead(sh, (30.0, 16), (1, 0), 4.6, 3.6)
    return sh

SET_TRACK = [
    ("add_point", lambda: add_point(), "insert a point on the course line"),
    ("remove_point", lambda: add_point("remove_point", "minus"), "remove the point under the cursor"),
    ("move_axis_x", lambda: move_axis("move_axis_x", "x"), "drag along the ground's x"),
    ("move_axis_y", lambda: move_axis("move_axis_y", "y"), "drag along the ground's depth (y)"),
    ("move_height", lambda: move_axis("move_height", "h"), "drag up off the ground"),
    ("curve_handle", curve_handle, "bend the course between points"),
    ("orbit", orbit, "turn the camera round a target"),
    ("pan", pan, "slide the view (not an object)"),
    ("zoom_in", lambda: zoom("zoom_in", True), "zoom in (both editors)"),
    ("zoom_out", lambda: zoom("zoom_out", False), "zoom out (both editors)"),
    ("select_box", lambda: select_box(), "drag a selection box"),
    ("select_add", lambda: select_box("select_add", "plus"), "add to the selection"),
    ("select_remove", lambda: select_box("select_remove", "minus"), "take out of the selection"),
    ("snap", snap, "the point will snap (grid or road)"),
    ("measure", measure, "measure a distance"),
]
SET_REPLAY = [
    ("scrub", scrub, "drag the playhead"),
    ("trim_in", lambda: trim_in(), "drag the in bracket"),
    ("trim_out", lambda: mirror_x(trim_in(), "trim_out"), "drag the out bracket"),
    ("split", split, "cut the clip here"),
    ("keyframe_add", keyframe_add, "add a camera keyframe"),
    ("target_pick", target_pick, "pick a racer to follow (3D or minimap)"),
    ("free_cam", free_cam, "game-drawn centre reticle while mouse-look flies"),
    ("speed_drag", speed_drag, "drag to change the play rate"),
    ("bookmark", bookmark, "mark a moment"),
    ("slip", slip, "slide a clip in time"),
]

# ---------------------------------------------------------------- the catalogue
SWATCH_RED = (0xFF, 0x2D, 0x2D, 255)
SET = [
    ("pointer", lambda: pointer_a(), "the main pointer (direction A, chevron)"),
    ("pointer_active", pointer_active, "pointer over something pressable / held"),
    ("cross", lambda: cross(), "precise cross: emblem pixels"),
    ("cross_ticks", lambda: cross("cross_ticks", True), "precise cross with coordinate ticks: track editor"),
    ("eyedropper", lambda: eyedropper(), "eyedropper, the bulb holds the colour under the tip"),
    ("grab", lambda: claw("grab", False), "grab: the claw open"),
    ("grabbing", lambda: claw("grabbing", True), "grabbing: the claw shut on its load"),
    ("rotate", rotate_c, "rotate about the green pivot"),
    ("scale_ew", lambda: scale_c("scale_ew", 0), "scale handle, left-right"),
    ("scale_ns", lambda: scale_c("scale_ns", 90), "scale handle, up-down"),
    ("scale_nwse", lambda: scale_c("scale_nwse", 45), "scale handle, corner"),
    ("scale_nesw", lambda: scale_c("scale_nesw", -45), "scale handle, corner"),
    ("text", textbar, "text bar"),
    ("not_allowed", not_allowed, "not allowed"),
    ("busy", lambda: busy(0), "working: animated, 4 frames"),
]
BRUSHES = [(1, False), (3, False), (5, False), (3, True), (5, True)]

def font(name, size):
    return ImageFont.truetype(FONTS + name, size)
F_DISP = lambda sz: font("SairaCondensed-ExtraBold.ttf", sz)
F_BODY = lambda sz: font("SairaSemiCondensed-Medium.ttf", sz)
F_REG = lambda sz: font("SairaSemiCondensed-Regular.ttf", sz)

def display_text(img, xy, text, size, fill=WHITE, skew=12):
    """the display face leaning forward (12 degrees), in capitals, as TextBlock.display"""
    f = F_DISP(size)
    bbox = f.getbbox(text.upper())
    w, h = bbox[2] + int(size * 0.4), int(size * 1.4)
    t = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    ImageDraw.Draw(t).text((int(size * 0.25), 0), text.upper(), font=f, fill=fill)
    k = math.tan(math.radians(skew))
    t = t.transform((w, h), Image.AFFINE, (1, k, -k * h * 0.75, 0, 1, 0), resample=Image.BICUBIC)
    img.alpha_composite(t, (int(xy[0]), int(xy[1])))
    return w

def text(img, xy, s, size=20, fill=WHITE, f=None):
    ImageDraw.Draw(img).text(xy, s, font=(f or F_BODY)(size), fill=fill)

def mark_hot(img, hp, ox, oy, zoom=1, ext=6, col=DEBUG):
    d = ImageDraw.Draw(img)
    x, y = ox + hp[0] * zoom, oy + hp[1] * zoom
    d.rectangle([x - 1, y - 1, x + zoom, y + zoom], outline=col, width=1)
    c = (x + zoom / 2, y + zoom / 2)
    L = ext * zoom
    lw = 2 if zoom >= 3 else 1
    d.rectangle([x - 2, y - 2, x + zoom + 1, y + zoom + 1], outline=col, width=lw)
    d.line([c[0] - L, c[1], x - 4, c[1]], fill=col, width=lw)
    d.line([x + zoom + 3, c[1], c[0] + L, c[1]], fill=col, width=lw)
    d.line([c[0], c[1] - L, c[0], y - 4], fill=col, width=lw)
    d.line([c[0], y + zoom + 3, c[0], c[1] + L], fill=col, width=lw)

def grey_grid(w, h, cell=8):
    g = Image.new("RGBA", (w, h), (0x80, 0x80, 0x80, 255))
    d = ImageDraw.Draw(g)
    for x in range(0, w, cell): d.line([x, 0, x, h], fill=(0x88, 0x88, 0x88, 255))
    for y in range(0, h, cell): d.line([0, y, w, y], fill=(0x88, 0x88, 0x88, 255))
    for x in range(0, w, cell * 4): d.line([x, 0, x, h], fill=(0x74, 0x74, 0x74, 255))
    for y in range(0, h, cell * 4): d.line([0, y, w, y], fill=(0x74, 0x74, 0x74, 255))
    return g

def nearest(im, k): return im.resize((im.width * k, im.height * k), Image.NEAREST)

# ---------------------------------------------------------------- build
def build():
    os.makedirs(OUT, exist_ok=True); os.makedirs(SHEET, exist_ok=True)
    renders = {}     # name -> {px: (img, hp)}
    table = []
    for name, fn, note in SET:
        renders[name] = {}
        for s, px in SCALES:
            sh = fn()
            im, hp = render(sh, s)
            renders[name][px] = (im, hp)
            im.save(os.path.join(OUT, f"{name}_{px}.png"))
        table.append((name, note, {px: renders[name][px][1] for _, px in SCALES}))
    for group in (SET_TRACK, SET_REPLAY):
        for name, fn, note in group:
            renders[name] = {}
            for s, px in SCALES:
                im, hp = render(fn(), s)
                renders[name][px] = (im, hp)
                im.save(os.path.join(OUT, f"{name}_{px}.png"))
    # busy frames
    for fr in range(4):
        for s, px in SCALES:
            im, hp = render(busy(fr), s)
            if fr:   # frame 0 is busy itself (busy_SIZE.png)
                im.save(os.path.join(OUT, f"busy_f{fr}_{px}.png"))
            renders.setdefault(f"busy_f{fr}", {})[px] = (im, hp)
    # eyedropper swatches
    for nm, sw in [("eyedropper_red", SWATCH_RED), ("eyedropper_black", (0, 0, 0, 255)),
                   ("eyedropper_white", (255, 255, 255, 255)), ("eyedropper_yellow", (0xFF, 0xD2, 0x1F, 255))]:
        for s, px in SCALES:
            renders.setdefault(nm, {})[px] = render(eyedropper(nm, sw), s)
    # pointer B
    for s, px in SCALES:
        renders.setdefault("pointer_b", {})[px] = render(pointer_b2(), s)
        renders["pointer_b"][px][0].save(os.path.join(SHEET, f"pointer_b_{px}.png"))   # a design option, not in the set
    # brushes
    for n, rt in BRUSHES:
        nm = f"brush_{'round' if rt else 'square'}_{n}"
        for s, px in SCALES:
            im, hp = brush(n, s, rt)
            im.save(os.path.join(SHEET, f"{nm}_{px}.png"))   # the program draws the footprint (canvas zoom): not in set/
            renders.setdefault(nm, {})[px] = (im, hp)
        table.append((nm, f"brush footprint {n} px {'round' if rt else 'square'} (6 px per emblem pixel at 1x)",
                      {px: renders[nm][px][1] for _, px in SCALES}))
    # debug overlays: per cursor, the three sizes magnified with the hotspot marked
    for nm, sizes in renders.items():
        if nm.startswith("eyedropper_") or nm.startswith("busy_f"): continue
        k = 6
        W = sum(px * k + 24 for _, px in SCALES) + 24
        dbg = grey_grid(W, P2 * k + 70)
        x = 24
        for _, px in SCALES:
            im, hp = sizes[px]
            big = nearest(im, k)
            dbg.alpha_composite(big, (x, 40))
            mark_hot(dbg, hp, x, 40, k, ext=3)
            text(dbg, (x, 8), f"{px} px  hotspot {hp[0]},{hp[1]}", 20)
            x += px * k + 24
        dbg.save(os.path.join(SHEET, f"{nm}_hotspot_debug.png"))
    return renders, table

# ---------------------------------------------------------------- the sheet
BG = (0, 0, 0, 255)
def section_title(img, y, title, sub):
    w = display_text(img, (40, y), title, 40, GREEN)
    text(img, (40 + w + 8, y + 14), sub, 22, (0xBC, 0xC2, 0xBC, 255), F_REG)
    return y + 66

def crop(path, box, up=1):
    im = Image.open(path).convert("RGBA").crop(box)
    if up != 1: im = im.resize((im.width * up, im.height * up), Image.LANCZOS)
    return im

def place(dst, cur, hp, at):
    """put a cursor's hotspot at `at` in dst"""
    dst.alpha_composite(cur, (int(at[0] - hp[0]), int(at[1] - hp[1])))

def cursor_panel(renders, names, W):
    cols = 8; cw = W // cols - 10; chh = 300
    rows = (len(names) + cols - 1) // cols
    panel = grey_grid(W - 80, rows * chh + 16)
    for i, nm in enumerate(names):
        cx, cy = (i % cols) * cw + 16, (i // cols) * chh + 12
        im, hp = renders[nm][P2]
        panel.alpha_composite(nearest(im, 3), (cx, cy + 34))
        mark_hot(panel, hp, cx, cy + 34, 3, ext=4)
        panel.alpha_composite(im, (cx + 200, cy + 34 + 64))
        text(panel, (cx, cy + 4), nm, 21, WHITE, F_BODY)
        text(panel, (cx + 200, cy + 34 + 140), f"{hp[0]},{hp[1]}", 18, WHITE, F_REG)
    return panel

def scale_strip(img, renders, names, y, W):
    strip = Image.new("RGBA", (W - 80, 120), (0, 0, 0, 255))
    x = 24; xs = []
    for nm in names:
        xs.append(x)
        for _, px in SCALES:
            im, hp = renders[nm][px]
            strip.alpha_composite(im, (x, 60 - px // 2))
            x += px + 6
        x += 20
    img.alpha_composite(strip, (40, y))
    for nm, x in zip(names, xs):
        text(img, (40 + x, y + 120), nm, 16, (0xBC, 0xC2, 0xBC, 255), F_REG)
    return y + 160

def sheet(renders, table):
    W = 2560
    H = 7600
    img = Image.new("RGBA", (W, H), BG)
    display_text(img, (32, 24), "Piconet cursors", 64)
    text(img, (40, 112), "Direction D: white bodies, a thin true-black edge, green only for what is active or for a hotspot. "
         "System cursor (zero lag) for the mouse; game-drawn for the pad's pointer.", 24, (0xBC, 0xC2, 0xBC, 255), F_REG)
    y = 176
    # ---- 1: at 2x on grey with names and hotspots
    y = section_title(img, y, "1  The set at 2x", "64 px each, shown 1:1 and magnified 3x; magenta marks the hotspot pixel (debug only)")
    names = [n for n, _, _ in table]
    cols = 8; cw = W // cols - 10; chh = 300
    rows = (len(names) + cols - 1) // cols
    panel = grey_grid(W - 80, rows * chh + 16)
    for i, nm in enumerate(names):
        cx, cy = (i % cols) * (cw + 0) + 16, (i // cols) * chh + 12
        im, hp = renders[nm][P2]
        mag = nearest(im, 3)
        panel.alpha_composite(mag, (cx, cy + 34))
        mark_hot(panel, hp, cx, cy + 34, 3, ext=4)
        panel.alpha_composite(im, (cx + 200, cy + 34 + 64))
        text(panel, (cx, cy + 4), nm, 21, WHITE, F_BODY)
        text(panel, (cx + 200, cy + 34 + 140), f"{hp[0]},{hp[1]}", 18, WHITE, F_REG)
    img.alpha_composite(panel, (40, y))
    y += panel.height + 40
    # ---- 2: scale ladder
    y = section_title(img, y, "2  1x  1.5x  2x", "32 / 48 / 64 px, 1:1 on the theme's ground, a surface tone and mid grey")
    strip_names = ["pointer", "pointer_active", "cross", "cross_ticks", "eyedropper", "grab", "grabbing", "rotate",
                   "scale_nwse", "text", "not_allowed", "busy", "brush_square_3"]
    for bi, bgc in enumerate([(0, 0, 0, 255), (0x23, 0x26, 0x23, 255), (0x80, 0x80, 0x80, 255)]):
        strip = Image.new("RGBA", (W - 80, 120), bgc)
        x = 24
        for nm in strip_names:
            for _, px in SCALES:
                im, hp = renders[nm][px]
                strip.alpha_composite(im, (x, 60 - px // 2))
                x += px + 6
            x += 20
        img.alpha_composite(strip, (40, y))
        y += 120
    x = 64
    for nm in strip_names:
        text(img, (x, y + 6), nm, 16, (0xBC, 0xC2, 0xBC, 255), F_REG)
        x += 32 + 48 + 64 + 18 + 20
    y += 60
    # ---- 3: readability
    y = section_title(img, y, "3  Readability over real frames",
                      "1x cursors on 1:1 crops of 2560x1440 frames, the whole picture magnified 2x so you can judge the edges")
    emb = os.path.join(SCR, "garageui2/out/emblem.png")
    crops = [
        ("bright: emblem pixels, white and green", crop(emb, (600, 420, 1000, 640))),
        ("bright: the white slot plate", crop(emb, (2040, 990, 2440, 1210))),
        ("dark: the track in shadow (source tile 1/4 size, upscaled 4x)",
         crop(os.path.join(SCR, "menufix/solo-check.png"), (420, 280, 520, 335), 4)),
    ]
    cx = 40
    for label, cimg in crops:
        c = cimg.copy()
        p, php = renders["pointer"][P1]; cr, chp = renders["cross"][P1]; br, bhp = renders["brush_square_3"][P1]
        ey, ehp = renders["eyedropper_red"][P1]
        place(c, p, php, (60, 50)); place(c, cr, chp, (170, 70)); place(c, br, bhp, (290, 100))
        place(c, ey, ehp, (120, 190))
        c = nearest(c, 2)
        img.alpha_composite(c.crop((0, 0, min(c.width, 800), min(c.height, 440))), (cx, y))
        text(img, (cx, y + 448), label, 20, (0xBC, 0xC2, 0xBC, 255), F_REG)
        cx += 840
    y += 500
    # ---- 4: the pad's pointer, game-drawn
    y = section_title(img, y, "4  The pad's pointer, drawn by the game",
                      "the C-stick pointer: 1.5x, a target ring, a green trail; the footprint snaps to the grid")
    demo, notes = controller_demo(renders)
    img.alpha_composite(demo, (40, y))
    ny = y
    for line in notes:
        text(img, (40 + demo.width + 40, ny), line, 22, WHITE if not line.startswith(" ") else (0xBC, 0xC2, 0xBC, 255), F_REG)
        ny += 34
    y += demo.height + 40
    # ---- 5: two directions for the pointer
    y = section_title(img, y, "5  Two directions for the pointer", "A: the chevron (in the set above)  /  B: the notched dart")
    y = directions(img, y, renders)
    y += 30
    # ---- 6: track editor
    y = section_title(img, y, "6  Track editor", "points, axes, the view, selection; zoom is shared with the replay editor")
    names = [n for n, _, _ in SET_TRACK]
    panel = cursor_panel(renders, names, W)
    img.alpha_composite(panel, (40, y)); y += panel.height + 16
    y = scale_strip(img, renders, names[:8], y, W)
    y = scale_strip(img, renders, names[8:], y, W)
    mock, notes = track_mock(renders)
    img.alpha_composite(mock, (40, y))
    ny = y
    for line in notes:
        text(img, (40 + mock.width + 40, ny), line, 22, WHITE if not line.startswith(" ") else (0xBC, 0xC2, 0xBC, 255), F_REG)
        ny += 34
    y += mock.height + 50
    # ---- 7: replay and spectator
    y = section_title(img, y, "7  Replay and spectator", "the timeline, the clips, the camera; zoom as in the track editor")
    names = [n for n, _, _ in SET_REPLAY]
    panel = cursor_panel(renders, names, W)
    img.alpha_composite(panel, (40, y)); y += panel.height + 16
    y = scale_strip(img, renders, names, y, W)
    mock, notes = replay_mock(renders)
    img.alpha_composite(mock, (40, y))
    ny = y
    for line in notes:
        text(img, (40 + mock.width + 40, ny), line, 22, WHITE if not line.startswith(" ") else (0xBC, 0xC2, 0xBC, 255), F_REG)
        ny += 34
    y += mock.height + 20
    return img.crop((0, 0, W, y + 40))

def controller_demo(renders):
    emb = os.path.join(SCR, "garageui2/out/emblem.png")
    box = (470, 300, 1200, 1000)
    c = crop(emb, box)
    ox, oy = box[0], box[1]
    # the canvas: a slightly turned quad in this frame (measured from the green border's inner edge)
    TL, TR, BR, BL = (537, 352.4), (1133, 366.8), (1133, 929.7), (537, 935.2)
    def Q(u, v):
        top = add(TL, mul(sub(TR, TL), u)); bot = add(BL, mul(sub(BR, BL), u))
        p = add(top, mul(sub(bot, top), v))
        return (p[0] - ox, p[1] - oy)
    K = 4
    big = c.resize((c.width * K, c.height * K), Image.LANCZOS)
    S4 = lambda p: (p[0] * K, p[1] * K)
    # footprint: a 3x3 brush on cells 39..41 x 29..31, black-white-black like the cursor footprints
    cu0, cv0, n = 27, 9, 3
    quad = [Q(cu0 / 64, cv0 / 64), Q((cu0 + n) / 64, cv0 / 64), Q((cu0 + n) / 64, (cv0 + n) / 64), Q(cu0 / 64, (cv0 + n) / 64)]
    fl = Image.new("RGBA", big.size, (0, 0, 0, 0)); fd = ImageDraw.Draw(fl)
    fd.polygon([S4(p) for p in quad], fill=(255, 255, 255, 40))
    for wdt, colr in ((4 * K, BLACK), (2 * K, WHITE)):
        qd = [S4(add(p, mul(sub(p, Q((cu0 + 1.5) / 64, (cv0 + 1.5) / 64)), -0.0))) for p in quad]
        fd.line(qd + [qd[0]], fill=colr, width=wdt, joint="curve")
    big = Image.alpha_composite(big, fl)
    hot = Q((cu0 + 1.5) / 64, (cv0 + 1.5) / 64)
    # trail: where the pointer was over the last frames (a C-stick sweep up and to the right), tapered, fading
    path = [add(hot, (-17 * k, 6 * k - 0.5 * k * k)) for k in range(7, 0, -1)] + [hot]
    tl = Image.new("RGBA", big.size, (0, 0, 0, 0)); td = ImageDraw.Draw(tl)
    for i in range(len(path) - 1):
        a, b = path[i], path[i + 1]
        t0, t1 = i / (len(path) - 1), (i + 1) / (len(path) - 1)
        nv = norm(perp(sub(b, a)))
        w0, w1 = 0.5 + 4.5 * t0, 0.5 + 4.5 * t1
        poly = [add(a, mul(nv, w0)), add(b, mul(nv, w1)), sub(b, mul(nv, w1)), sub(a, mul(nv, w0))]
        td.polygon([S4(p) for p in poly], fill=(0x3D, 0xFF, 0x6A, int(40 + 190 * t1 * t1)))
    tl = tl.filter(ImageFilter.GaussianBlur(0.6 * K))
    big = Image.alpha_composite(big, tl)
    # target ring: four arcs, gaps on the diagonals, white with a black edge
    rl = Image.new("RGBA", big.size, (0, 0, 0, 0)); rd = ImageDraw.Draw(rl)
    hc = S4(hot); R = 30 * K
    for a0 in (20, 110, 200, 290):
        rd.arc([hc[0] - R, hc[1] - R, hc[0] + R, hc[1] + R], a0, a0 + 50, fill=BLACK, width=int(5.5 * K))
    for a0 in (20, 110, 200, 290):
        r2 = R - 1.25 * K
        rd.arc([hc[0] - r2, hc[1] - r2, hc[0] + r2, hc[1] + r2], a0 + 2, a0 + 48, fill=WHITE, width=int(3 * K))
    big = Image.alpha_composite(big, rl)
    c2 = big.resize(c.size, Image.BOX)
    p, php = renders["pointer"][P15]
    place(c2, p, php, hot)
    # the same, magnified 3x around the pointer
    zx, zy = int(hot[0] - 95), int(hot[1] - 75)
    zoom = nearest(c2.crop((zx, zy, zx + 190, zy + 150)), 3)
    ImageDraw.Draw(c2).rectangle([zx, zy, zx + 189, zy + 149], outline=(0xBC, 0xC2, 0xBC, 255), width=2)
    # in 3D: the ring laid on the ground plane, the pointer's tip on its centre
    dark = crop(os.path.join(SCR, "menufix/solo-check.png"), (380, 250, 570, 376), 3)
    big2 = dark.resize((dark.width * K, dark.height * K), Image.LANCZOS)
    l2 = Image.new("RGBA", big2.size, (0, 0, 0, 0)); d2 = ImageDraw.Draw(l2)
    gc = (285 * K, 250 * K); rx, ry = 70 * K, 21 * K
    for a0 in (20, 110, 200, 290):
        d2.arc([gc[0] - rx, gc[1] - ry, gc[0] + rx, gc[1] + ry], a0, a0 + 50, fill=BLACK, width=int(5 * K))
    for a0 in (20, 110, 200, 290):
        d2.arc([gc[0] - rx, gc[1] - ry, gc[0] + rx, gc[1] + ry], a0 + 3, a0 + 47, fill=WHITE, width=int(2.4 * K))
    d2.ellipse([gc[0] - 5 * K, gc[1] - 1.6 * K, gc[0] + 5 * K, gc[1] + 1.6 * K], fill=GREEN, outline=BLACK, width=K)
    big2 = Image.alpha_composite(big2, l2)
    dk = big2.resize(dark.size, Image.BOX)
    place(dk, p, php, (285, 250))
    colw = max(zoom.width, dk.width)
    W = c2.width + 24 + colw
    H = max(c2.height, zoom.height + 40 + dk.height + 40)
    out = Image.new("RGBA", (W, H), BG)
    out.alpha_composite(c2, (0, 0))
    out.alpha_composite(zoom, (c2.width + 24, 0))
    text(out, (c2.width + 24, zoom.height + 6), "the boxed part, magnified 3x", 18, (0xBC, 0xC2, 0xBC, 255), F_REG)
    out.alpha_composite(dk, (c2.width + 24, zoom.height + 40))
    text(out, (c2.width + 24, zoom.height + 46 + dk.height), "in 3D: the ring laid on the ground (track editor)", 18,
         (0xBC, 0xC2, 0xBC, 255), F_REG)
    notes = [
        "Left: a 1:1 crop of the Garage Emblem page at 2560x1440.",
        "  The canvas is a turned quad; the 3x3 footprint goes through",
        "  the page's hit quad (u, v), so it sits on the emblem grid.",
        "The pointer: the same chevron at 1.5x (48 px), tip on the cell.",
        "The ring: four arcs, gaps on the diagonals, 30 px radius:",
        "  a stick-driven pointer tells itself from the mouse at a glance.",
        "The trail: the last ~7 frames, green (it is yours), fading;",
        "  only while the stick moves, gone 150 ms after it rests.",
        "Snapping: the pointer glides, the footprint jumps cell to cell;",
        "  A paints the footprint's cells.",
        "In 3D the ring lies on the surface under the tip (perspective),",
        "  a green dot where it lands.",
    ]
    return out, notes


GREY_DIM = (0xBC, 0xC2, 0xBC, 255)
def course_point(t):
    a = 2 * math.pi * t
    r = 1 + 0.16 * math.sin(2 * a) + 0.07 * math.cos(3 * a)
    return (720 + 560 * r * math.cos(a), 330 + 235 * r * math.sin(a))

def track_mock(renders):
    W, H, K = 1440, 660, 3
    img = Image.new("RGBA", (W * K, H * K), (0x0D, 0x0E, 0x0D, 255))
    d = ImageDraw.Draw(img)
    for x in range(0, W, 40):
        d.line([x * K, 0, x * K, H * K], fill=(0x23, 0x26, 0x23, 255) if x % 200 else (0x2F, 0x33, 0x2F, 255), width=K)
    for y in range(0, H, 40):
        d.line([0, y * K, W * K, y * K], fill=(0x23, 0x26, 0x23, 255) if y % 200 else (0x2F, 0x33, 0x2F, 255), width=K)
    S = lambda p: (p[0] * K, p[1] * K)
    path = [S(course_point(i / 400)) for i in range(401)]
    d.line(path, fill=(0x2F, 0x33, 0x2F, 255), width=40 * K, joint="curve")
    d.line(path, fill=(0x5C, 0x61, 0x5C, 255), width=2 * K, joint="curve")
    def nd(p, col=WHITE, r=6):
        x, y = S(p)
        d.rectangle([x - (r + 2) * K, y - (r + 2) * K, x + (r + 2) * K, y + (r + 2) * K], fill=BLACK)
        d.rectangle([x - r * K, y - r * K, x + r * K, y + r * K], fill=col)
    pts = [course_point(i / 12) for i in range(12)]
    for i, p in enumerate(pts):
        nd(p, GREEN if i in (2, 3) else WHITE)
    # the selection box round points 2 and 3 (made with select_box)
    bx0, by0 = min(pts[2][0], pts[3][0]) - 30, min(pts[2][1], pts[3][1]) - 30
    bx1, by1 = max(pts[2][0], pts[3][0]) + 30, max(pts[2][1], pts[3][1]) + 30
    for (a, b) in [((bx0, by0), (bx1, by0)), ((bx1, by0), (bx1, by1)), ((bx1, by1), (bx0, by1)), ((bx0, by1), (bx0, by0))]:
        L = math.hypot(*sub(b, a)); dv = norm(sub(b, a)); t = 0
        while t < L:
            d.line([S(add(a, mul(dv, t))), S(add(a, mul(dv, min(L, t + 8))))], fill=WHITE, width=2 * K); t += 14
    # point 6 dragged along x: the game shows the axis
    p6 = pts[6]
    d.line([S((p6[0] - 160, p6[1])), S((p6[0] + 160, p6[1]))], fill=GREEN, width=2 * K)
    # point 9: its curve handles
    p9 = pts[9]; tdir = norm(sub(pts[10], pts[8])); h1 = add(p9, mul(tdir, 70)); h0 = sub(p9, mul(tdir, 70))
    d.line([S(h0), S(h1)], fill=WHITE, width=2 * K)
    for h in (h0, h1):
        x, y = S(h); d.ellipse([x - 5 * K, y - 5 * K, x + 5 * K, y + 5 * K], fill=BLACK); d.ellipse([x - 3 * K, y - 3 * K, x + 3 * K, y + 3 * K], fill=WHITE)
    # a measure between points 0 and 11
    m0, m1 = (980, 420), (980, 270)
    d.line([S(m0), S(m1)], fill=WHITE, width=2 * K)
    for m in (m0, m1):
        d.line([S((m[0] - 8, m[1])), S((m[0] + 8, m[1]))], fill=WHITE, width=2 * K)
    out = img.resize((W, H), Image.BOX)
    od = ImageDraw.Draw(out)
    lab = lambda xy, s, col=GREY_DIM: od.text(xy, s, font=F_REG(17), fill=col)
    big = lambda nm: renders[nm][P15]
    def put(nm, at, label, dx=26, dy=10):
        im, hp = big(nm); place(out, im, hp, at); lab((at[0] + dx, at[1] + dy), label)
    # cursors at 1.5x (48 px), each with its name
    put("cross_ticks", (330, 120), "cross_ticks")
    od.text((330 + 30, 120 - 34), "x 312.0  z -88.5", font=F_BODY(17), fill=WHITE)
    mid = course_point(0.5 / 12 + 4 / 12)
    nd(mid, (0, 0, 0, 0), 0)
    put("add_point", mid, "add_point: a new point lands here", 40, 54)
    put("move_axis_x", p6, "move_axis_x", 26, 20)
    put("curve_handle", h1, "curve_handle", 22, 4)
    put("select_add", (bx1, by1), "select_add (Shift)", 22, 22)
    put("measure", m1, "measure  150 m", 26, -6)
    od.text((m0[0] + 12, (m0[1] + m1[1]) / 2 - 10), "150 m", font=F_BODY(17), fill=WHITE)
    snap_at = (1160, 120)
    put("snap", snap_at, "snap: the point will land on the grid", 28, 12)
    notes = [
        "A top-down course: the line is the course, squares its points.",
        "cross_ticks: the editor's precise cursor; its readout",
        "  (world x, z) is game-drawn next to it.",
        "add_point appears over the line between points;",
        "  remove_point over a point with Alt held.",
        "move_axis_*: the drag is locked; the game draws the axis",
        "  in green across the course, the cursor says which one.",
        "pan differs from grab: grab takes a thing (a point, a clip),",
        "  pan moves the whole view. Both happen in this editor, often",
        "  one click apart, so they must not look alike.",
        "orbit turns the camera in the 3D view (not shown here).",
        "snap replaces move_* while the point would snap.",
        "Cursors at 1.5x (48 px) on a 1:1 mock.",
    ]
    return out, notes

def replay_mock(renders):
    W, H, K = 1440, 310, 3
    img = Image.new("RGBA", (W * K, H * K), (0x17, 0x19, 0x17, 255))
    d = ImageDraw.Draw(img)
    S = lambda p: (p[0] * K, p[1] * K)
    R = lambda x0, y0, x1, y1, col, r=6: d.rounded_rectangle([x0 * K, y0 * K, x1 * K, y1 * K], r * K, fill=col)
    X0, X1 = 140, 1400
    tx = lambda s: X0 + (X1 - X0) * s / 120.0          # 0..120 s on the strip
    # ruler
    for s in range(0, 121, 2):
        h = 14 if s % 10 == 0 else 6
        d.line([S((tx(s), 40)), S((tx(s), 40 + h))], fill=(0x9B, 0xA2, 0x9B, 255), width=K)
    # tracks
    rows = [("RACE", 80), ("CAMERA", 150), ("MARKS", 220)]
    for _, y in rows:
        R(X0, y, X1, y + 52, (0x0D, 0x0E, 0x0D, 255), 6)
    clips = [(0, 34, "Lap 1"), (34, 71, "Lap 2"), (71, 120, "Lap 3")]
    for a, b, _ in clips:
        R(tx(a) + 2, 84, tx(b) - 2, 128, (0x2F, 0x33, 0x2F, 255), 6)
    # in / out: the kept part bright, the rest dimmed
    tin, tout = 18, 96
    d.rectangle([S((X0, 76)), S((tx(tin), 136))], fill=(0, 0, 0, 150))
    d.rectangle([S((tx(tout), 76)), S((X1, 136))], fill=(0, 0, 0, 150))
    for t, sgn in ((tin, 1), (tout, -1)):
        x = tx(t)
        d.rectangle([S((x - 3, 74)), S((x + 3, 138))], fill=WHITE)
        d.rectangle([S((x - 3, 74)), S((x + 3 + 12 * sgn, 80))] if sgn > 0 else [S((x - 3 - 12, 74)), S((x + 3, 80))], fill=WHITE)
        d.rectangle([S((x - 3, 132)), S((x + 3 + 12 * sgn, 138))] if sgn > 0 else [S((x - 3 - 12, 132)), S((x + 3, 138))], fill=WHITE)
    # camera keyframes
    for t in (8, 30, 52, 77):
        x, y = tx(t), 176
        d.polygon([S((x, y - 11)), S((x + 11, y)), S((x, y + 11)), S((x - 11, y))], fill=WHITE)
    # bookmarks
    for t in (44, 88):
        x = tx(t)
        d.polygon([S((x - 8, 228)), S((x + 8, 228)), S((x + 8, 252)), S((x, 245)), S((x - 8, 252))], fill=WHITE)
    # the playhead
    ph = tx(61)
    d.polygon([S((ph - 11, 24)), S((ph + 11, 24)), S((ph + 11, 34)), S((ph, 44)), S((ph - 11, 34))], fill=WHITE)
    d.line([S((ph, 40)), S((ph, 280))], fill=WHITE, width=2 * K)
    out = img.resize((W, H), Image.BOX)
    od = ImageDraw.Draw(out)
    for s in range(0, 121, 10):
        od.text((tx(s) + 4, 6), f"{s // 60}'{s % 60:02d}\"000", font=F_REG(15), fill=(0x9B, 0xA2, 0x9B, 255))
    for nm, y in rows:
        od.text((24, y + 14), nm, font=F_BODY(17), fill=GREY_DIM)
    for a, b, nm in clips:
        od.text((tx(a) + 12, 95), nm, font=F_BODY(17), fill=WHITE)
    # 3D insets below: target_pick on a machine, the free camera's reticle
    def put(dst, nm, at, label, dx=26, dy=10, size=P15):
        im, hp = renders[nm][size]; place(dst, im, hp, at)
        if label: ImageDraw.Draw(dst).text((at[0] + dx, at[1] + dy), label, font=F_REG(17), fill=WHITE,
                                           stroke_width=2, stroke_fill=BLACK)
    put(out, "scrub", (ph, 30), "scrub", 30, -6)
    put(out, "trim_in", (tx(tin), 106), "trim_in", -84, 30)
    put(out, "slip", (tx(52), 116), "slip (Alt)", 28, 0)
    put(out, "split", (tx(34), 118), "split (S)", -100, 4)
    put(out, "keyframe_add", (tx(64), 176), "keyframe_add", 34, 2)
    put(out, "bookmark", (tx(66), 250), "bookmark", 24, -26)
    od.rounded_rectangle([18, 22, 132, 54], 6, fill=(0x23, 0x26, 0x23, 255))
    od.text((26, 26), "1.00x", font=F_BODY(19), fill=WHITE)
    put(out, "speed_drag", (110, 38), "speed_drag", -88, 22)
    frame = crop(os.path.join(SCR, "menufix/solo-check.png"), (1560, 470, 1860, 610), 1)
    frame = frame.resize((frame.width * 2, frame.height * 2), Image.LANCZOS)
    put(frame, "target_pick", (330, 150), "target_pick", 30, 14)
    dark = crop(os.path.join(SCR, "menufix/solo-check.png"), (2240, 395, 2540, 535), 1)
    dark = dark.resize((dark.width * 2, dark.height * 2), Image.LANCZOS)
    put(dark, "free_cam", (dark.width // 2, dark.height // 2), "free_cam: system cursor hidden", 24, 18)
    full = Image.new("RGBA", (W, H + 20 + frame.height), (0, 0, 0, 255))
    full.alpha_composite(out, (0, 0))
    full.alpha_composite(frame, (0, H + 20))
    full.alpha_composite(dark, (frame.width + 24, H + 20))
    notes = [
        "A timeline strip, 0 to 2 minutes, three laps as clips.",
        "trim_in / trim_out: brackets that move along the strip;",
        "  outside them the race is dimmed.",
        "scrub on the playhead; speed_drag on the rate (0.25x-4x).",
        "split cuts the clip under the playhead's line.",
        "slip slides a clip's content in time, its edges stay.",
        "keyframe_add on the camera track; bookmark on the marks.",
        "Below: target_pick over a racer (in 3D or on the minimap);",
        "  free_cam while mouse-look flies the camera: the system",
        "  cursor is hidden and the game draws this reticle at the",
        "  centre, where the camera looks.",
        "Frames below: 2x crops of quarter-size tiles.",
    ]
    return full, notes

def directions(img, y, renders):
    k = 10
    x = 40
    for key, title, lines in [
        ("pointer", "A  The chevron", [
            "One solid shape, a deep notch, the long wing leaning forward",
            "like the display face. Reads at 32 px with nothing lost; the",
            "inset green state (pointer_active) fits inside it. Calm enough",
            "to sit over the busy, glowing race behind the menus."]),
        ("pointer_b", "B  The notched dart", [
            "A leaning cut sets the long wing's end off as a chip: speed,",
            "like the plates' lean. More character at 2x, but at 1x the cut",
            "is 2-3 px and the chip reads as a stub stem, close to the stock",
            "arrow; the two pieces leave less room for a green state."]),
    ]:
        im32, hp32 = renders[key][P1]
        big = grey_grid(32 * k, 32 * k, k)
        big.alpha_composite(nearest(im32, k))
        mark_hot(big, hp32, 0, 0, k, ext=2)
        img.alpha_composite(big, (x, y))
        display_text(img, (x + 32 * k + 30, y), title, 36, WHITE)
        ty = y + 60
        for ln in lines:
            text(img, (x + 32 * k + 30, ty), ln, 21, (0xBC, 0xC2, 0xBC, 255), F_REG); ty += 30
        sx = x + 32 * k + 30; sy = ty + 16
        for bgc in [(0, 0, 0, 255), (255, 255, 255, 255), (0x80, 0x80, 0x80, 255)]:
            tile = Image.new("RGBA", (180, 90), bgc)
            for (s, px), tx in zip(SCALES, (12, 52, 104)):
                im, hp = renders[key][px]
                tile.alpha_composite(im, (tx, 12))
            img.alpha_composite(tile, (sx, sy)); sx += 190
        x += 1250
    y += 32 * k + 20
    text(img, (40, y), "Pick: A. It holds up at 1x (most of the time the pointer is 32 px), it has room for the green active "
         "state, and the set builds on it (not_allowed, busy). B's cut is better used where it is big: the pad's pointer could "
         "carry it.", 22, WHITE, F_REG)
    return y + 40

if __name__ == "__main__":
    renders, table = build()
    with open(os.path.join(HERE, "hotspots.txt"), "w") as f:
        for nm, note, hps in table:
            f.write(f"{nm}\t{hps[P1]}\t{hps[P15]}\t{hps[P2]}\t{note}\n")
        for grp in (SET_TRACK, SET_REPLAY):
            for nm, _, note in grp:
                f.write(f"{nm}\t{renders[nm][P1][1]}\t{renders[nm][P15][1]}\t{renders[nm][P2][1]}\t{note}\n")
    print("ok: set/ and hotspots.txt at", ", ".join(f"{px} px" for _, px in SCALES))
    try:   # the design sheet's mocks read screenshots from the design pass's scratch folder (SCR), not in the repo
        sh = sheet(renders, table)
    except FileNotFoundError as e:
        print("no design sheet (its mock input is missing):", e.filename)
    else:
        sh.convert("RGB").save(os.path.join(SHEET, "cursor-sheet.png"))
        print("sheet", sh.size)
