# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# boxleft.py REF.png NEW.png [--bound B] [--edge R] BOX...: what the corpus's ignore boxes leave out of the picture check, a
# line a box. BOX = x0,y0,x1,y1[:note]. The difference is the picture check's own (app/tools/piccheck.py `difference`: the
# worst channel beyond the other picture's (2R+1)^2 neighbourhood); a pixel counts once, in the FIRST box that holds it.
# The last line: the pixels beyond the bound outside every box (what the check still judges). class5, fzr batch 8; PIL only.
import os, sys
from PIL import Image
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'app', 'tools'))
import piccheck
args = sys.argv[1:]; bound, edge = 8, 1
for opt in ('--bound', '--edge'):
    if opt in args:
        i = args.index(opt); v = int(args[i + 1]); del args[i:i + 2]
        if opt == '--bound': bound = v
        else: edge = v
ref, new = (Image.open(p).convert('RGB') for p in args[:2])
D = piccheck.difference(ref, new, edge)
tot = 0
for spec in args[2:]:
    box, _, note = spec.partition(':')
    x0, y0, x1, y1 = (int(v) for v in box.split(','))
    h = D.crop((x0, y0, x1, y1)).histogram(); n = sum(h[bound + 1:]); tot += n
    print(f"box {x0},{y0}-{x1},{y1} left out {n} px beyond {bound}/255 (max {max(v for v in range(256) if h[v])})" + (f" [{note}]" if note else ""))
    D.paste(0, (x0, y0, x1, y1))
h = D.histogram()
print(f"left out in all {tot} px; outside the boxes {sum(h[bound + 1:])} px beyond {bound}/255 (max {max(v for v in range(256) if h[v])})")
