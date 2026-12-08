#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""film.py: read a film (film.sh: RUN/pics/s-still-COPY-K.png, s-between-COPY-K.png).

  film.py measure RUN [x0,y0,x1,y1]     each picture's place of the background against the true picture of its copy
                                        (the shift, in pixels, that lays its box best on the true picture's box): a
                                        table RUN/film.csv and a line a copy. A picture between of a background that
                                        the true pictures keep still must not shift; one of a moving background lies
                                        at its fraction of the way to the next true picture.
  film.py strip OUT.png [LABEL=]RUN[,[LABEL=]RUN2] x0,y0,x1,y1 SCALE COPY...   a strip: a row a copy and a run: true | the three
                                        pictures between | the next true | the five laid over each other (what the
                                        eye is shown in one field at 240: a doubled edge is a wrong picture between)
  film.py squash RUN                    the film's pictures written again compressed (the same pixels)
RUN: a run's name in WINCHECK_OUT (wincheck.sh's, default ~/projects/mode-notes/wincheck) or its folder's path.
The box is in the picture's pixels (1408x896 in a lockstep film). Needs numpy and PIL."""
import sys, os
import numpy as np
from PIL import Image, ImageDraw
S = os.environ.get('WINCHECK_OUT') or os.path.expanduser('~/projects/mode-notes/wincheck')

def path(run, kind, copy, k):
    return os.path.join(S, run, 'pics', 's-%s-%06d-%d.png' % (kind, copy, k))

def squash_one(p):
    a = os.path.getsize(p)
    im = Image.open(p); im.load()
    im.save(p + '.tmp.png', compress_level=6); os.replace(p + '.tmp.png', p)
    return a, os.path.getsize(p)

def squash(run):
    from concurrent.futures import ProcessPoolExecutor
    d = os.path.join(S, run, 'pics')
    ps = [os.path.join(d, f) for f in sorted(os.listdir(d)) if f.endswith('.png') and not f.endswith('.tmp.png')]
    with ProcessPoolExecutor(8) as ex:
        r = list(ex.map(squash_one, ps, chunksize=8))
    print('film %s: %d pictures, %.0f MB -> %.0f MB' % (run, len(r), sum(a for a, _ in r) / 1e6, sum(b for _, b in r) / 1e6))

def grey(p, box):
    a = np.asarray(Image.open(p).convert('L').crop(box), dtype=np.float32)
    gy, gx = np.gradient(a)          # edges: the shift of the lines, not of the fills
    return np.hypot(gx, gy)

def shift(a, b):
    """how far b's picture lies from a's (dx, dy), by phase correlation"""
    fa, fb = np.fft.rfft2(a), np.fft.rfft2(b)
    r = fa * np.conj(fb); r /= np.abs(r) + 1e-6
    c = np.fft.irfft2(r, s=a.shape)
    y, x = np.unravel_index(np.argmax(c), c.shape)
    if y > a.shape[0] // 2: y -= a.shape[0]
    if x > a.shape[1] // 2: x -= a.shape[1]
    return int(-x), int(-y), float(c.max())

def copies(run):
    return sorted({int(f.split('-')[2]) for f in os.listdir(os.path.join(S, run, 'pics')) if f.startswith('s-between-')})

def measure(run, box):
    out = open(os.path.join(S, run, 'film.csv'), 'w')
    out.write('copy,next_dx,next_dy,b0_dx,b0_dy,b1_dx,b1_dy,b2_dx,b2_dy\n')
    cs = copies(run); worst = 0; rows = 0; wrong = 0; worst_at = None
    for c in cs:
        t = path(run, 'still', c, 0)
        if not os.path.exists(t): continue
        a = grey(t, box); row = [c]
        n = path(run, 'still', c + 1, 0)
        nd = shift(a, grey(n, box))[:2] if os.path.exists(n) else (None, None)
        row += list(nd)
        for k in range(3):
            p = path(run, 'between', c, k)
            d = shift(a, grey(p, box))[:2] if os.path.exists(p) else (None, None)
            row += list(d)
            # off: the picture between against its fraction of the way to the next true picture
            # (a fast move, over a fifth of the box in the field, is not measured: the correlation wraps there)
            lim = 0.2 * min(box[2] - box[0], box[3] - box[1])
            if d[0] is not None and nd[0] is not None and abs(nd[0]) < lim and abs(nd[1]) < lim:
                f = (k + 1) / 4.0
                off = max(abs(d[0] - f * nd[0]), abs(d[1] - f * nd[1]))
                if off > worst: worst, worst_at = off, (c, k)
                wrong += off > 3
        out.write(','.join('' if v is None else str(v) for v in row) + '\n'); rows += 1
        if '-v' in sys.argv: print('copy %d: next true %s; between %s %s %s' % (c, nd, tuple(row[3:5]), tuple(row[5:7]), tuple(row[7:9])))
    print('film %s: %d copies: %d pictures between more than 3 px from their place on the way to the next true picture, the worst %.1f px (copy.picture %s)'
          % (run, rows, wrong, worst, worst_at))

def strip(outp, runs, box, sc, cs):
    tw, th = int((box[2] - box[0]) * sc), int((box[3] - box[1]) * sc)
    rows = []
    for c in cs:                         # a copy's runs one under the other (before, after)
        for spec in runs:
            label, run = spec.split('=', 1) if '=' in spec else (spec, spec)
            names = [('true %d' % c, path(run, 'still', c, 0))] + [('between %d.%d' % (c, k), path(run, 'between', c, k)) for k in range(3)] \
                    + [('true %d' % (c + 1), path(run, 'still', c + 1, 0))]
            tiles = [(n, Image.open(p).convert('RGB').crop(box)) for n, p in names if os.path.exists(p)]
            if len(tiles) < 5: continue
            acc = np.mean([np.asarray(t, dtype=np.float32) for _, t in tiles[:4]], axis=0)
            tiles.append(('the four of one field, laid over', Image.fromarray(acc.astype(np.uint8))))
            rows.append((label, tiles))
    img = Image.new('RGB', (6 * tw, len(rows) * (th + 16)), (16, 16, 16)); d = ImageDraw.Draw(img)
    for i, (run, tiles) in enumerate(rows):
        for j, (cap, t) in enumerate(tiles):
            img.paste(t.resize((tw, th), Image.LANCZOS), (j * tw, i * (th + 16) + 16))
            d.text((j * tw + 3, i * (th + 16) + 2), run + ': ' + cap, fill=(255, 255, 0))
    img.save(outp); print(outp, img.size)

if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'measure':
        box = tuple(int(v) for v in sys.argv[3].split(',')) if len(sys.argv) > 3 and ',' in sys.argv[3] else (40, 260, 552, 772)
        measure(sys.argv[2], box)
    elif len(sys.argv) == 3 and sys.argv[1] == 'squash':
        squash(sys.argv[2])
    elif len(sys.argv) >= 7 and sys.argv[1] == 'strip':
        strip(sys.argv[2], sys.argv[3].split(','), tuple(int(v) for v in sys.argv[4].split(',')), float(sys.argv[5]), [int(v) for v in sys.argv[6:]])
    else:
        print(__doc__); sys.exit(2)
