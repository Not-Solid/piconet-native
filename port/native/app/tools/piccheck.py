#!/usr/bin/env python3
"""piccheck.py: the automatic picture check of an fzr part (old path vs part on the same frames; fzr2 PLAN.md P1).

    piccheck.py OLD NEW [--bound B] [--edge R] [--share S] [--tile T] [--ignore x0,y0,x1,y1]... [--fps-box]
                        [--only K,K..] [--heat DIR] [--no-heat] [--quiet]

OLD, NEW: two runs' shots of the same frames: a wincheck run folder (its pics/), a folder of PNGs, or two PNG files.
Pictures pair by file name (wincheck's s-aurora-COPY.png: by copy number; film.sh's s-still/s-between-COPY-K.png; any
other NAME.png by name). An `X.exr` pair (Aurora's float captures: HDR on) is checked as well (HDR below; its X-preview.png,
made from it, is not). The OLD side is the reference (render1-vk76: the old path and its part mask AURORA_FZR are gone: an older build), NEW the change, both
`--exact` (same frames, the race byte-equal), same size, same settings.

Per pixel, the difference is what is left once a 1-pixel slip of edges is allowed (--edge 1): each channel of NEW is
held against the smallest and largest value of OLD in the 3x3 around it, and the other way round (OLD against NEW's),
and the larger excess of the two, in the worst channel, is the pixel's difference (0..255). Both ways, so a thin line
missing on either side still shows. A pixel is BEYOND when its difference is over the bound (--bound 8: 8/255 in any
channel). Why 8: the same Aurora drawing the same frame twice differs by 0 (MSAA 4: by 1 at single edge pixels, the
GPU's own, handbook gfx.md); our own shaders instead of TEV's 8-bit stages round each stage once instead of per stage,
a few 1/255 steps across 3-4 stages and the fog (4-6/255 seen in a smooth area is rounding); piccmp.py's "visible" is
16/255. 8 keeps rounding in and any wrong colour, missing object or moved piece out: those differ by tens to 255.

A frame FAILS when (a) more than --share (default 0.5%) of its pixels are beyond, or (b) any 16x16 tile has more than
--tile (default 12.5%: 32 of its 256 pixels) beyond: a cluster, i.e. something missing, extra, moved or the wrong
colour in one place (scattered single pixels are edges and noise). --ignore boxes (picture pixels; repeatable) are left
out of both: the place of something that differs between any two runs (--fps-box: the FPS counter's band at the top
right, as the owner has it on: it shows the run's own rate). The run FAILS when any frame fails or when a picture has
no partner; equal pictures pass at once.

HDR (X.exr pairs): linear scRGB halves, 1.0 = paper white (203 nits). Each is read as two 8-bit pictures and both are
checked by the same rule (the pixel's difference is the larger of the two): below white, the value cut at 1.0 in sRGB
(as the SDR picture: the same bound means the same thing); above white, the light in stops from paper white to the
owner's peak (1000 nits, 2.3 stops) over 0..255, so the bound 8 is 0.07 stop, about 5% of the light (a boost's plume
or a flare changed by more fails). The PNG beside it (the picture cut at white, or the -preview.png) is checked as any.

Out: a line a frame, one summary line, exit 0 PASS / 1 FAIL / 2 nothing to compare or a usage fault. With --heat DIR
(default: NEW's run folder /piccheck, or NEW/piccheck): heat-COPY.png a frame that is not equal (NEW in grey at a third
of its light; differences within the bound in blue, beyond it yellow to red by size; failing tiles boxed red, the 4 worst
others white), piccheck.csv (the numbers) and result.txt (the lines printed). Needs only PIL (no numpy in WSL).
SPDX-License-Identifier: MPL-2.0
This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""
from __future__ import annotations

import argparse
import math
import os
import re
import struct
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter

TILE = 16
FPS_BOX_FRAC = (0.925, 0.0, 0.99, 0.07)   # the FPS counter's box, a share of the picture (top right; 2368,0-2534,100 at 2560x1440)


# --- pictures and their pairs
def listing(d):
    """{key: path} of a folder's pictures (PNGs and EXRs); key = (kind, name)"""
    out = {}
    for f in sorted(os.listdir(d)):
        p = os.path.join(d, f)
        if not os.path.isfile(p) or f.startswith('heat-'):
            continue
        if f.endswith('-preview.png'):
            continue   # (Aurora's preview of an HDR capture: made from the X.exr, which is checked itself)
        if f.endswith('.png'):
            out[('png', f)] = p
        elif f.endswith('.exr'):
            out[('exr', f)] = p
    return out


def source(arg):
    """a run folder (its pics/), a folder of pictures, or one picture -> {key: path}"""
    if os.path.isfile(arg):
        return {('png' if arg.endswith('.png') else 'exr', '1'): arg}
    if os.path.isdir(os.path.join(arg, 'pics')):
        arg = os.path.join(arg, 'pics')
    if not os.path.isdir(arg):
        sys.exit(f'piccheck: no pictures at {arg}')
    return listing(arg)


def label(name):
    m = re.fullmatch(r'(?:.*-)?aurora-(\d+)(-hdr)?\.(png|exr)', name)
    if m:
        return str(int(m.group(1)))
    return re.sub(r'\.(png|exr)$', '', name)


# --- HDR: Aurora's OpenEXR (aurora_present.cpp write_hdr_capture: scanline, NO_COMPRESSION, HALF, channels B G R)
PAPER_NITS, PEAK_NITS = 203.0, 1000.0
_LUT = None


def _luts():
    """half bits -> (sRGB 8-bit of the value cut at white, stops above white up to the peak over 0..255)"""
    lo, hi = bytearray(65536), bytearray(65536)
    stops = math.log2(PEAK_NITS / PAPER_NITS)
    for h in range(65536):
        v = struct.unpack('<e', struct.pack('<H', h))[0]
        if not v > 0 or math.isnan(v):
            continue
        v = min(v, 65504.0)
        c = min(v, 1.0)
        c = c * 12.92 if c <= 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055
        lo[h] = int(c * 255 + 0.5)
        if v > 1.0:
            hi[h] = min(255, int(255 * math.log2(v) / stops + 0.5))
    return bytes(lo), bytes(hi)


def read_exr(path):
    """Aurora's HDR capture as two 8-bit RGB pictures: below white (sRGB) and above white (stops)"""
    global _LUT
    data = open(path, 'rb').read()
    if data[:4] != b'\x76\x2f\x31\x01':
        raise ValueError(f'{path}: not OpenEXR')
    i, attrs = 8, {}
    while data[i] != 0:
        n = data.index(b'\0', i); name = data[i:n].decode(); i = n + 1
        n = data.index(b'\0', i); typ = data[i:n].decode(); i = n + 1
        size = struct.unpack_from('<I', data, i)[0]; i += 4
        attrs[name] = (typ, data[i:i + size]); i += size
    i += 1
    chans, b = [], attrs['channels'][1]
    j = 0
    while b[j] != 0:
        n = b.index(b'\0', j); chans.append((b[j:n].decode(), struct.unpack_from('<I', b, n + 1)[0])); j = n + 17
    if attrs['compression'][1][0] != 0 or chans != [('B', 1), ('G', 1), ('R', 1)]:
        raise ValueError(f'{path}: not Aurora\'s plain half B G R capture')
    x0, y0, x1, y1 = struct.unpack('<4i', attrs['dataWindow'][1])
    w, h = x1 - x0 + 1, y1 - y0 + 1
    first = struct.unpack_from('<Q', data, i)[0]
    if _LUT is None:
        _LUT = _luts()
    out = []
    for lut in _LUT:
        planes = [bytearray(w * h) for _ in range(3)]   # B G R
        line = 8 + w * 6
        mv = memoryview(data)
        for y in range(h):
            o = first + y * line + 8
            for c in range(3):
                row = mv[o + c * w * 2:o + (c + 1) * w * 2].cast('H')
                planes[c][y * w:(y + 1) * w] = bytes(lut[v] for v in row)
        bb, gg, rr = (Image.frombytes('L', (w, h), bytes(p)) for p in planes)
        out.append(Image.merge('RGB', (rr, gg, bb)))
    return out


def load(kind, path):
    """a list of RGB pictures, checked together (one for a PNG, two for an EXR)"""
    if kind == 'exr':
        return read_exr(path)
    return [Image.open(path).convert('RGB')]


# --- the difference
def _worst(rgb):
    r, g, b = rgb.split()
    return ImageChops.lighter(ImageChops.lighter(r, g), b)


def difference(old, new, edge):
    """per pixel 0..255: the excess of each side beyond the other's (2*edge+1)^2 neighbourhood, worst channel"""
    if edge <= 0:
        return _worst(ImageChops.difference(old, new))
    k = 2 * edge + 1

    def beyond(a, ref):
        lo, hi = ref.filter(ImageFilter.MinFilter(k)), ref.filter(ImageFilter.MaxFilter(k))
        return ImageChops.lighter(ImageChops.subtract(a, hi), ImageChops.subtract(lo, a))
    return _worst(ImageChops.lighter(beyond(new, old), beyond(old, new)))


def boxes_of(args, size):
    w, h = size
    out = []
    for s in args.ignore or []:
        x0, y0, x1, y1 = (int(v) for v in s.split(','))
        out.append((x0, y0, x1, y1))
    if args.fps_box:
        a, b, c, d = FPS_BOX_FRAC
        out.append((int(a * w), int(b * h), int(c * w), int(d * h)))
    return out


def check(olds, news, args):
    """numbers of one pair of picture lists: {equal, beyond, share, tiles: [(share, x, y)], fail_tiles, max, mean, D}"""
    w, h = news[0].size
    n = w * h
    if all(ImageChops.difference(o, x).getbbox() is None for o, x in zip(olds, news)):
        return {'equal': True}
    D = None
    for o, x in zip(olds, news):
        d = difference(o, x, args.edge)
        D = d if D is None else ImageChops.lighter(D, d)
    boxes = boxes_of(args, news[0].size)
    for bx in boxes:
        D.paste(0, bx)
    hist = D.histogram()
    beyond = sum(hist[args.bound + 1:])
    B = D.point(lambda v: 255 if v > args.bound else 0)
    tw, th = (w + TILE - 1) // TILE, (h + TILE - 1) // TILE
    pad = Image.new('L', (tw * TILE, th * TILE), 0); pad.paste(B, (0, 0))
    T = pad.reduce(TILE)                            # each tile's mean of 0/255 = 255 * its share beyond
    tiles = sorted(((v / 255.0, (i % tw) * TILE, (i // tw) * TILE) for i, v in enumerate(T.tobytes()) if v),
                   reverse=True)
    return {'equal': False, 'beyond': beyond, 'share': beyond / n, 'tiles': tiles,
            'fail_tiles': [t for t in tiles if t[0] > args.tile],
            'max': max(v for v in range(256) if hist[v]), 'mean': sum(v * hist[v] for v in range(256)) / n,
            'D': D, 'boxes': boxes}


def pair(job):
    """one frame: (label, verdict EQUAL|PASS|FAIL|MISSING, csv row or None, printed lines)"""
    kind, lab, pa, pz, args, hd = job
    if pa is None or pz is None:
        return lab, 'MISSING', None, [f'  {lab:>10}  only in {"new" if pa is None else "old"}  -> FAIL']
    try:
        o, n = load(kind, pa), load(kind, pz)
    except (OSError, ValueError, KeyError, IndexError, struct.error) as e:
        return lab, 'MISSING', None, [f'  {lab:>10}  unreadable: {e}  -> FAIL']
    if o[0].size != n[0].size:
        return lab, 'FAIL', None, [f'  {lab:>10}  sizes differ {o[0].size} {n[0].size}  -> FAIL']
    r = check(o, n, args)
    if r['equal']:
        return lab, 'EQUAL', (lab, 1, 0, 0.0, 0, 0.0, 0, '', 'PASS'), [f'  {lab:>10}  equal  -> PASS']
    bad = r['share'] * 100 > args.share or r['fail_tiles']
    top = r['tiles'][0] if r['tiles'] else None
    where = f'worst tile ({top[1]},{top[2]}) {100 * top[0]:.0f}%' if top else 'no tile beyond'
    if r['fail_tiles']:
        xs = [t[1] for t in r['fail_tiles']]; ys = [t[2] for t in r['fail_tiles']]
        where += (f', {len(r["fail_tiles"])} tiles over {100 * args.tile:g}% in box '
                  f'{min(xs)},{min(ys)}-{max(xs) + TILE},{max(ys) + TILE}')
    v = 'FAIL' if bad else 'PASS'
    out = [f'  {lab:>10}  beyond {100 * r["share"]:.3f}% ({r["beyond"]} px)  max {r["max"]}  mean {r["mean"]:.3f}  '
           f'{where}  -> {v}']
    if r['tiles']:
        out.append('              worst tiles (x,y share): '
                   + ' '.join(f'{x},{y} {100 * s:.0f}%' for s, x, y in r['tiles'][:16]))
    if hd:
        heat(n[0], r, args, os.path.join(hd, f'heat-{re.sub(r"[^A-Za-z0-9._-]", "_", lab)}.png'))
    return lab, v, (lab, 0, r['beyond'], f'{r["share"]:.6f}', r['max'], f'{r["mean"]:.4f}', len(r['fail_tiles']),
                    f'{top[1]};{top[2]}' if top else '', v), out


def heat(new, r, args, out):
    D = r['D']
    base = new.convert('L').point(lambda v: v // 3).convert('RGB')
    b = args.bound

    def lut(f):
        return [0 if v == 0 else f(v) for v in range(256)]
    span = max(1, 255 - b)
    R = D.point(lut(lambda v: 40 if v <= b else 255))
    G = D.point(lut(lambda v: 90 if v <= b else max(0, 255 - (v - b) * 255 // min(span, 64))))
    Bc = D.point(lut(lambda v: 255 if v <= b else 0))
    mask = D.point(lambda v: 255 if v else 0)
    im = Image.composite(Image.merge('RGB', (R, G, Bc)), base, mask)
    dr = ImageDraw.Draw(im)
    for _, x, y in r['fail_tiles'][:400]:
        dr.rectangle((x - 1, y - 1, x + TILE, y + TILE), outline=(255, 0, 0))
    for _, x, y in [t for t in r['tiles'] if t[0] <= args.tile][:4]:
        dr.rectangle((x - 1, y - 1, x + TILE, y + TILE), outline=(255, 255, 255))
    for bx in r['boxes']:
        dr.rectangle(bx, outline=(0, 160, 255))
    im.save(out, compress_level=6)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('old'); ap.add_argument('new')
    ap.add_argument('--bound', type=int, default=8, help='per-pixel bound, 0..255 in any channel [8]')
    ap.add_argument('--edge', type=int, default=1, help='edge slip allowed, pixels [1]')
    ap.add_argument('--share', type=float, default=0.5, help='a frame fails past this %% of its pixels beyond [0.5]')
    ap.add_argument('--tile', type=float, default=12.5, help='a frame fails when a 16x16 tile has more than this %% beyond [12.5]')
    ap.add_argument('--ignore', action='append', metavar='x0,y0,x1,y1')
    ap.add_argument('--fps-box', action='store_true', help='leave the FPS counter band (top right) out')
    ap.add_argument('--only', help='only these frames (labels: copy numbers or names), comma-separated')
    ap.add_argument('--heat', help='folder for the heat maps, piccheck.csv, result.txt')
    ap.add_argument('--no-heat', action='store_true')
    ap.add_argument('--quiet', action='store_true', help='the summary line only')
    ap.add_argument('--jobs', type=int, default=4, help='frames checked at once [4]')
    a = ap.parse_args(argv)
    if not 0 <= a.bound <= 254:
        sys.exit('piccheck: --bound 0..254')
    a.tile /= 100.0
    A, Z = source(a.old), source(a.new)
    if os.path.isfile(a.old) and os.path.isfile(a.new):
        keys = sorted(A)
        Z = {k: v for k, v in zip(keys, Z.values())}
    want = set(a.only.split(',')) if a.only else None
    keys = sorted(set(A) | set(Z), key=lambda k: (k[0], label(k[1]).zfill(12)))
    keys = [k for k in keys if want is None or label(k[1]) in want]
    hd = a.heat
    if hd is None and not a.no_heat:
        base = a.new if os.path.isdir(a.new) else os.path.dirname(os.path.abspath(a.new))
        hd = os.path.join(base, 'piccheck')
    if a.no_heat:
        hd = None
    if hd:
        os.makedirs(hd, exist_ok=True)
    lines, rows = [], []

    def say(s, always=False):
        lines.append(s)
        if always or not a.quiet:
            print(s, flush=True)
    say(f'piccheck {a.old} (old) vs {a.new} (new): bound {a.bound}/255 after {a.edge}-px edges, frame fails past '
        f'{a.share:g}% beyond or a 16x16 tile over {100 * a.tile:g}% beyond'
        + (f'; left out: {", ".join(a.ignore or [])}{" + FPS band" if a.fps_box else ""}' if a.ignore or a.fps_box else ''))
    jobs = [(k[0], label(k[1]) + (' (hdr)' if k[0] == 'exr' else ''), A.get(k), Z.get(k), a, hd) for k in keys]
    if len(jobs) > 1 and a.jobs > 1:
        from concurrent.futures import ProcessPoolExecutor
        with ProcessPoolExecutor(min(a.jobs, len(jobs))) as ex:
            results = list(ex.map(pair, jobs))
    else:
        results = [pair(j) for j in jobs]
    worst = (0.0, '')
    for lab, v, row, out in results:
        for l in out:
            say(l)
        if row:
            rows.append(row)
            if float(row[3]) >= worst[0] and v != 'EQUAL':
                worst = (float(row[3]), lab)
    missing = [r[0] for r in results if r[1] == 'MISSING']
    fails = [r[0] for r in results if r[1] == 'FAIL']
    neq = sum(1 for r in results if r[1] == 'EQUAL')
    npass = sum(1 for r in results if r[1] == 'PASS')
    nf = len(results) - len(missing)
    ok = nf > 0 and not fails and not missing
    summ = (f'piccheck: {"PASS" if ok else "FAIL"}  {nf} frames: {neq} equal, {npass} within, {len(fails)} beyond '
            f'{fails[:12]}' + (f', {len(missing)} without a partner {missing[:12]}' if missing else '')
            + f'; bound {a.bound}/255 after {a.edge}-px edges; worst share beyond {100 * worst[0]:.3f}%'
            + (f' (frame {worst[1]})' if worst[1] else '') + (f'; heat maps {hd}' if hd else ''))
    if nf == 0:
        summ = f'piccheck: FAIL  no pair of pictures to compare ({len(A)} old, {len(Z)} new)'
    say(summ, always=True)
    if hd:
        with open(os.path.join(hd, 'piccheck.csv'), 'w') as f:
            f.write('frame,equal,beyond_px,beyond_share,max,mean,tiles_over,worst_tile,verdict\n')
            for r in rows:
                f.write(','.join(str(x) for x in r) + '\n')
        with open(os.path.join(hd, 'result.txt'), 'w') as f:
            f.write('\n'.join(lines) + '\n')
    return 0 if ok else (2 if nf == 0 else 1)


if __name__ == '__main__':
    sys.exit(main())
