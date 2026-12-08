#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""cutcpu.py LOG...: per course cut (the app's "races: the cut N" line), the drain's own CPU (thread CPU, AURORA_STAGE_CPU's
STALL lines) of the next stalled drains: the first and the most of the next 3, and the list conversions in them (ms / count)."""
import re, sys
st = re.compile(r"drain ONE entry ([\d.]+) us wall, own CPU ([\d.]+) us, at stream frame (\d+)")
cv = re.compile(r"lc_1b_convert ([\d.]+) us \((\d+)")
res = {}
for path in sys.argv[1:]:
    cuts = {}; cur = None; seen = 0
    for s in open(path, errors="replace"):
        m = re.search(r"races: the cut (\d+) at copy", s)
        if m: cur = int(m.group(1)); cuts[cur] = []; continue
        if cur is not None and "[stage-cpu] STALL" in s:
            m = st.search(s)
            if m and len(cuts[cur]) < 3:
                c = cv.search(s)
                cuts[cur].append((float(m.group(2)) / 1000, float(m.group(1)) / 1000, float(c.group(1)) / 1000 if c else 0, int(c.group(2)) if c else 0))
    res[path] = cuts
    line = []
    for k, v in sorted(cuts.items()):
        if v:
            mx = max(v, key=lambda r: r[0])
            line.append(f"cut{k} {mx[0]:.1f}({mx[2]:.1f}/{mx[3]})")
    tot = [max(r[0] for r in v) for v in cuts.values() if v]
    print(f"{path.split('/')[-2]}: cuts {len(tot)}, drain CPU most-of-3 mean {sum(tot)/max(len(tot),1):.1f} ms, over 16.7 {sum(t > 16.7 for t in tot)}, worst {max(tot) if tot else 0:.1f} | " + " ".join(line))
