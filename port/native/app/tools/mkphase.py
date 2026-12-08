# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# mkphase.py DUMP...: THE MARK CHECK's tracks ([mkdump] lines, AURORA_REDRAW_MARK_DUMP): each picture between of a machine-marked
# thing against the straight line between its two true pictures at the picture's fraction, for the glow and for its machine's
# place; and the fraction its place implies along that step (1.0 = the next true picture's place)
import collections, statistics as st, sys
for path in sys.argv[1:]:
    tr = collections.defaultdict(list)
    for l in open(path):
        _, seq, tag, c, k, t, x, y, bx, by = l.split()
        tr[tag].append((k, float(t), float(x), float(y), float(bx), float(by)))
    out = []
    for tag, L in tr.items():
        trues = {round(e[1]): e for e in L if e[0] == 't'}
        for e in L:
            if e[0] != 'b':
                continue
            n = int(e[1]); f = e[1] - n
            if n in trues and n + 1 in trues:
                a, b = trues[n], trues[n + 1]
                for which, (i, j) in (('glow', (2, 3)), ('machine', (4, 5))):
                    ex = e[i] - (a[i] + (b[i] - a[i]) * f); ey = e[j] - (a[j] + (b[j] - a[j]) * f)
                    step = ((b[i] - a[i]) ** 2 + (b[j] - a[j]) ** 2) ** .5
                    pf = ((e[i] - a[i]) * (b[i] - a[i]) + (e[j] - a[j]) * (b[j] - a[j])) / step ** 2 if step > 2 else None
                    out.append((which, f, (ex * ex + ey * ey) ** .5, abs(ey) >= abs(ex), pf))
    print(path)
    for which in ('glow', 'machine'):
        o = [x for x in out if x[0] == which]
        if not o:
            continue
        d = sorted(x[2] for x in o)
        q = lambda p: round(d[min(len(d) - 1, int(p * len(d)))], 2)
        print(f"  {which}: {len(o)} pictures between; off the line px (1080 lines): median {q(.5)}, 90% {q(.9)}, 99% {q(.99)}, max {round(d[-1],1)}; "
              f"> 5 px {sum(x > 5 for x in d)}, > 15 px {sum(x > 15 for x in d)} (vertical {sum(1 for x in o if x[2] > 15 and x[3])})")
        b = collections.defaultdict(list)
        for x in o:
            if x[4] is not None:
                b[round(x[1], 2)].append(x[4])
        print("   implied fraction by the picture's:", {k: (len(v), round(st.median(v), 3)) for k, v in sorted(b.items())})
