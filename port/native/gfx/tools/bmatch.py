# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# bmatch.py A.png B.png x,y[;x,y...] [R] [S]: the screen motion of the patch at (x,y) (side 2R) from picture A to picture B, by
# block matching (sum of absolute differences over +-S px); class4, fzr batch 6; class5: the search by PIL crops (any S: a
# pad passing under the camera moves hundreds of pixels a frame); PIL only
import sys
from PIL import Image, ImageChops, ImageStat
a = Image.open(sys.argv[1]).convert('L'); b = Image.open(sys.argv[2]).convert('L')
R = int(sys.argv[4]) if len(sys.argv) > 4 else 16; S = int(sys.argv[5]) if len(sys.argv) > 5 else 24
W, H = b.size
for xy in sys.argv[3].split(';'):
    x, y = map(int, xy.split(','))
    pa = a.crop((x - R, y - R, x + R, y + R)); best = None; zero = None
    for dy in range(-S, S + 1):
        if y + dy - R < 0 or y + dy + R > H: continue
        for dx in range(-S, S + 1):
            if x + dx - R < 0 or x + dx + R > W: continue
            s = ImageStat.Stat(ImageChops.difference(pa, b.crop((x + dx - R, y + dy - R, x + dx + R, y + dy + R)))).sum[0]
            if dx == 0 and dy == 0: zero = s
            if best is None or s < best[0]:
                best = (s, dx, dy)
    print(f"({x},{y}): moved {best[1]},{best[2]} px (|{(best[1]**2+best[2]**2)**0.5:.1f}|), SAD {best[0]:.0f} (in place {zero:.0f})")
