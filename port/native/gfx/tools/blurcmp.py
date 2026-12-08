# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# blurcmp.py OLD_SHOW.png NEW_SHOW.png x0,y0,x1,y1 [LONG] [SHORT]: AURORA_MBLUR_SHOW=1 pictures (blue = blur length / a tile)
# compared in a box: pixels "old long (>= LONG), ours short (< SHORT)" and the other way (class4, fzr batch 6; PIL only)
import sys
from PIL import Image
a = Image.open(sys.argv[1]).convert('RGB'); b = Image.open(sys.argv[2]).convert('RGB')
x0, y0, x1, y1 = map(int, sys.argv[3].split(','))
L = int(sys.argv[4]) if len(sys.argv) > 4 else 128; S = int(sys.argv[5]) if len(sys.argv) > 5 else 64
pa, pb = a.load(), b.load()
ol = no = same = n = 0; sa = sb = 0
for y in range(y0, y1):
    for x in range(x0, x1):
        la, lb = pa[x, y][2], pb[x, y][2]; n += 1; sa += la; sb += lb
        if la >= L and lb < S: ol += 1
        elif lb >= L and la < S: no += 1
        elif la == lb: same += 1
print(f"box {x0},{y0}-{x1},{y1} ({n} px): old long (>= {L}/255 of a tile) ours short (< {S}): {ol}; ours long old short: {no}; "
      f"equal length: {same}; mean length old {sa/n/255:.3f} ours {sb/n/255:.3f} tile")
