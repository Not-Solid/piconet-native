#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""wincheck.py: wincheck.sh's reading side.

  wincheck.py shots RANGE                       RANGE (N, A-B, A-B/S, comma-separated) as the program's --shots list
  wincheck.py opaque RUNDIR                     RUNDIR/pics' shots written again without their alpha (opaque, as a
                                                player's F12 screenshot): the picture's alpha is ~0 where the menu lays
                                                kept cells (menu_gx_lay_kept), so viewers showed white machines there
  wincheck.py sheet RUNDIR                      RUNDIR/sheet.png: a contact sheet of RUNDIR/pics (48 at most, spread)
  wincheck.py result RUNDIR RC SECS FRAMES SHOTLIST TMO [PACED BUSY]
                                                PASS/FAIL by the start check's rule (start-check.sh), then the frame and timing lines;
                                                PACED 1 and BUSY (wincheck.sh's words for a busy PC, else empty): a shortfall
                                                of the 90%/95% alone is "PASS (pace not measured: PC busy, BUSY)"
  wincheck.py compare RUNDIR_A RUNDIR_B         picture sums (sums.csv) and the shots' pixels, copy for copy
"""
import hashlib
import os
import re
import sys


def expand(spec):
    """the copies a --shots list names (N, A-B)"""
    out = []
    for part in spec.split(',') if spec else []:
        a, _, b = part.partition('-')
        out.extend(range(int(a), int(b) + 1) if b else [int(a)])
    return out


def shots(rng):
    parts = []
    for part in rng.split(','):
        m = re.fullmatch(r'(\d+)(?:-(\d+)(?:/(\d+))?)?', part.strip())
        if not m or (m.group(2) and int(m.group(2)) < int(m.group(1))):
            sys.exit(f'wincheck: --shots: cannot read "{part}"')
        a, b, s = m.group(1), m.group(2), m.group(3)
        if s:
            parts.extend(str(c) for c in range(int(a), int(b) + 1, max(1, int(s))))
        else:
            parts.append(f'{a}-{b}' if b else a)
    if len(expand(','.join(parts))) > 8192:
        sys.exit('wincheck: --shots: 8192 pictures at most')
    print(','.join(parts))


def pics(rundir):
    """{copy: path} of a run's pictures (s-aurora-NNNNNN.png)"""
    d = os.path.join(rundir, 'pics')
    out = {}
    for f in os.listdir(d) if os.path.isdir(d) else []:
        m = re.fullmatch(r's-aurora-(\d+)\.png', f)
        if m:
            out[int(m.group(1))] = os.path.join(d, f)
    return out


def _opaque(path):
    from PIL import Image
    im = Image.open(path)
    if im.mode in ('RGBA', 'LA', 'P'):
        im.convert('RGB').save(path)


def opaque(rundir):
    ps = sorted(pics(rundir).values())
    if not ps:
        return
    from multiprocessing import Pool
    with Pool(min(4, len(ps))) as pool:
        pool.map(_opaque, ps)
    print(f'{len(ps)} shots opaque')


def sheet(rundir):
    from PIL import Image, ImageDraw
    ps = pics(rundir)
    ks = sorted(ps)
    if not ks:
        print('no pictures')
        return
    if len(ks) > 48:
        ks = [ks[i * (len(ks) - 1) // 47] for i in range(48)]
    w, h, cols = 320, 204, 4 if len(ks) <= 16 else 8
    rows = (len(ks) + cols - 1) // cols
    cols = min(cols, len(ks))
    im = Image.new('RGB', (cols * w, rows * (h + 16)), 'black')
    dr = ImageDraw.Draw(im)
    for i, k in enumerate(ks):
        x, y = (i % cols) * w, (i // cols) * (h + 16)
        im.paste(Image.open(ps[k]).convert('RGB').resize((w, h)), (x, y + 16))
        dr.text((x + 4, y + 2), f'copy {k}', fill='white')
    out = os.path.join(rundir, 'sheet.png')
    im.save(out)
    print(out)


def result(rundir, rc, secs, frames, shotlist, tmo, paced='0', busy=''):
    rc, secs, frames, tmo, paced = int(rc), float(secs), int(frames), int(tmo), paced == '1'
    log = open(os.path.join(rundir, 'run.txt'), encoding='utf-8', errors='replace').read().replace('\r', '')
    name = os.path.basename(rundir.rstrip('/'))
    lines, why, pace = [], [], []   # pace: the 90%/95% shortfalls (paced on a busy PC: not the build's)

    def last(rx):
        ms = re.findall(rx, log, re.M)
        return ms[-1] if ms else None

    lim = last(r'^app: (\d+) frames: the frame limit.*$')
    lim_line = last(r'^(app: \d+ frames: the frame limit.*)$')
    sent = last(r'^app: drawing: (\d+) copies to the display')
    au = last(r'^gfx: Aurora: (\d+) frames in, (\d+) drawn, (\d+) pictures \((\d+) taken\).*'
              r'stopped (\d+) failed (\d+) fatal (\d+)')
    if rc in (124, 137):
        why.append(f'the {tmo} s cap ended it (exit {rc}), not --frames')
    elif rc != 0:
        why.append(f'exit {rc}')
    if lim is None or int(lim) != frames:
        why.append(f'no "{frames} frames: the frame limit" line (the run did not end by --frames)')
    if au is None:
        why.append('no "gfx: Aurora:" line')
    else:
        fin, drawn, _, taken, st, fa, ft = map(int, au)
        at = len(why)   # (the shortfalls' place among the reasons, as before)
        if sent and fin * 10 < int(sent) * 9:
            pace.append(f'Aurora took in {fin} of the {sent} copies sent (under 90%)')
        if drawn * 100 < fin * 95:
            pace.append(f'Aurora drew {drawn} of {fin} (under 95%)')
        if st or fa or ft:
            why.append(f'Aurora stopped {st} failed {fa} fatal {ft}')
    if 'window was closed' in log:
        why.append('Aurora: "window was closed" (a signal reached the program: the cap)')
    for m in re.findall(r'^.*(?:app: STOP|memory fault|too many (?:frames|bytes) behind).*$', log, re.M)[:3]:
        why.append(m.strip())
    asked = sorted(set(expand(shotlist)))
    got = pics(rundir)
    missing = [c for c in asked if c not in got]
    if sent:
        missing_late = [c for c in missing if c >= int(sent)]
        missing = [c for c in missing if c < int(sent)]
    else:
        missing_late = []
    if missing:
        why.append(f'{len(missing)} pictures asked for were not taken: {missing[:12]}')

    if pace and not why and paced and busy:
        lines.append(f'wincheck {name}: PASS (pace not measured: PC busy, {busy})')
        lines += [f'  pace on a busy PC: {w}' for w in pace]
    else:
        if pace:
            why[at:at] = pace
        lines.append(f'wincheck {name}: ' + ('PASS' if not why else 'FAIL'))
        lines += [f'  why: {w}' for w in why]
    lines.append(f'  pictures: {len(asked) - len(missing) - len(missing_late)} of {len(asked)} taken'
                 + (f' ({len(missing_late)} past the run\'s last copy {sent})' if missing_late else '')
                 + f' -> {rundir}/pics, sheet {rundir}/sheet.png')
    for rx in (r'^app: \d+ frames: the frame limit.*$', r'^app: drawing: .*$', r'^gfx: Aurora: .*$',
               r'^\[aurora-present\] \d+ frames not drawn.*$', r'^\[aurora-present\] events: .*$'):
        m = last(rx)
        if m:
            lines.append('  ' + m.strip())
    # catch-ups (a true frame decoded and never drawn: the picture held, then a jump) after the start's first 60 copies.
    # The log has at most 10 lines a minute of them, so the start's (always among the first 10) are taken from the total
    ev = last(r'^\[aurora-present\] events: catch-ups (\d+),')
    if ev is not None:
        early = [int(c) for c in re.findall(r'^\[aurora-present\] catch-up: (?:step \S+ \()?copy (\d+)', log, re.M)]
        late = int(ev) - sum(1 for c in early if c < 60)
        shots_in = [c for c in asked if c < (int(sent) if sent else 1 << 60)]
        lines.append(f'  pace: {late} catch-ups after copy 60 ({ev} in all'
                     + (f'; copies {",".join(map(str, early[:10]))}' if early else '')
                     + (f'; {len(shots_in)} shots taken, each a catch-up of 3-5 frames when paced' if shots_in and late else '') + ')')
    sk = re.findall(r'^\[pipelines\] frame (\d+) at \d+ ms: skipped (\d+) of \d+ draws', log, re.M)
    if sk:
        lines.append(f'  pipelines: draws skipped in {len(sk)} frames (copies {sk[0][0]}..{sk[-1][0]}, '
                     f'{sum(int(s) for _, s in sk)} draws): those pictures lack them (--blocking waits instead)')
    else:
        lines.append('  pipelines: no draw skipped')
    if au:
        fps = int(au[1]) / secs if secs > 0 else 0
        lines.append(f'  time: {secs:.1f} s for {frames} frames; {fps:.1f} pictures/s over the whole run '
                     f'(start and loads included)')
    sums = os.path.join(rundir, 'sums.csv')
    if os.path.exists(sums):
        lines.append(f'  picture sums: {len(read_sums(sums))} frames -> {sums}')
    lines.append(f'  log: {rundir}/run.txt')
    print('\n'.join(lines))


def read_sums(path):
    d = {}
    for l in open(path, errors='replace'):
        p = l.strip().split(',')
        if len(p) == 2 and p[0].isdigit():
            d[int(p[0])] = p[1]
    return d


def compare(a, b):
    from PIL import Image, ImageChops
    na, nb = os.path.basename(a.rstrip('/')), os.path.basename(b.rstrip('/'))
    for r in (a, b):
        if not os.path.isdir(r):
            sys.exit(f'wincheck: no run {r}')
        info = os.path.join(r, 'info.txt')
        mode = [l for l in open(info) if l.startswith('mode')] if os.path.exists(info) else []
        print(f'{os.path.basename(r)}: {mode[0].strip() if mode else "(no info.txt)"}')
    sa, sb = os.path.join(a, 'sums.csv'), os.path.join(b, 'sums.csv')
    if os.path.exists(sa) and os.path.exists(sb):
        x, y = read_sums(sa), read_sums(sb)
        k = sorted(set(x) & set(y))
        diff = [c for c in k if x[c] != y[c]]
        print(f'picture sums: both {len(k)}' + (f' ({k[0]}..{k[-1]})' if k else '')
              + f': equal {len(k) - len(diff)}, differ {len(diff)} {diff[:24]}')
    else:
        print('picture sums: not in both runs (--sums or --exact makes them)')
    pa, pb = pics(a), pics(b)
    k = sorted(set(pa) & set(pb))

    def px(p):
        return hashlib.sha1(Image.open(p).convert('RGB').tobytes()).hexdigest()
    diff = [c for c in k if px(pa[c]) != px(pb[c])]
    print(f'shots: both {len(k)}: equal {len(k) - len(diff)}, differ {len(diff)} {diff[:24]}')
    if diff:
        c = diff[0]
        ia, ib = Image.open(pa[c]).convert('RGB'), Image.open(pb[c]).convert('RGB')
        mask = ImageChops.difference(ia, ib).convert('L').point(lambda v: 255 if v else 0)
        w, h = ia.size
        im = Image.new('RGB', (w * 3, h))
        im.paste(ia, (0, 0)); im.paste(ib, (w, 0)); im.paste(mask.convert('RGB'), (2 * w, 0))
        out = os.path.join(os.path.dirname(a.rstrip('/')), f'compare-{na}-{nb}-{c}.png')
        im.save(out)
        n = sum(1 for v in mask.getdata() if v)
        print(f'first differing shot: copy {c}, {n} pixels differ -> {out} ({na} | {nb} | the pixels that differ)')
    if not (os.path.exists(sa) and os.path.exists(sb)) and not k:
        sys.exit(1)


if __name__ == '__main__':
    cmd, args = sys.argv[1], sys.argv[2:]
    {'shots': shots, 'opaque': opaque, 'sheet': sheet, 'result': result, 'compare': compare}[cmd](*args)
