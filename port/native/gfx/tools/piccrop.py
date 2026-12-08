# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# piccrop.py OLD.png NEW.png x0,y0,x1,y1 OUT.png [pad] [scale]: old over new (and the difference x4 beneath) of one box (class4, fzr batch 6; PIL only)
import sys
from PIL import Image, ImageChops
a = Image.open(sys.argv[1]).convert('RGB'); b = Image.open(sys.argv[2]).convert('RGB')
x0, y0, x1, y1 = map(int, sys.argv[3].split(',')); pad = int(sys.argv[5]) if len(sys.argv) > 5 else 32
sc = float(sys.argv[6]) if len(sys.argv) > 6 else 1.0
box = (max(0, x0 - pad), max(0, y0 - pad), min(a.width, x1 + pad), min(a.height, y1 + pad))
ca, cb = a.crop(box), b.crop(box)
d = ImageChops.difference(ca, cb).point(lambda v: min(255, v * 4))
w, h = ca.size
out = Image.new('RGB', (w, h * 3 + 8), (255, 0, 255))
out.paste(ca, (0, 0)); out.paste(cb, (0, h + 4)); out.paste(d, (0, 2 * h + 8))
if sc != 1.0:
    out = out.resize((int(out.width * sc), int(out.height * sc)), Image.NEAREST)
out.save(sys.argv[4]); print(f"{sys.argv[4]}: box {box}, old top, ours middle, difference x4 bottom")
