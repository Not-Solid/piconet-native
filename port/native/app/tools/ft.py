#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""ft.py CSV [FROM]: APP_FRAME_TIMES numbers as nogxD2's G1 table: frames over 25/33/50 ms (interval), worst, work over 16.7 ms,
overlay over 10 ms; FROM: frame index to start at (default: the first frame after the first interval under 20 ms)."""
import sys
rows = [l.strip().split(",") for l in open(sys.argv[1], errors="replace") if l[:1].isdigit()]
iv = [int(r[3]) for r in rows]; wk = [int(r[2]) for r in rows]; ov = [int(r[12]) if len(r) > 12 else 0 for r in rows]
s = int(sys.argv[2]) if len(sys.argv) > 2 else 0
iv, wk, ov = iv[s:], wk[s:], ov[s:]
print(f"frames {len(iv)}: >25 {sum(v > 25000 for v in iv)}, >33 {sum(v > 33333 for v in iv)}, >50 {sum(v > 50000 for v in iv)}, "
      f"worst {max(iv)/1000:.0f} ms, work >16.7 {sum(v > 16700 for v in wk)}, overlay >10 {sum(v > 10000 for v in ov)}")
