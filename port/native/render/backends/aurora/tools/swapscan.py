#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# swapscan.py ISO DISCDIR [TARGET=0x800729B0] (render1-a3r4): every call of TARGET (GXSetTevSwapModeTable) in the DOL and the RELs with the
# constant arguments loaded before it (li r3..r7 within 12 instructions back): the values the game's code puts in each swap table
import sys, struct, os
iso, disc = sys.argv[1], sys.argv[2]
T = int(sys.argv[3], 16) if len(sys.argv) > 3 else 0x800729B0
f = open(iso, 'rb'); f.seek(0x420); dol_off = struct.unpack('>I', f.read(4))[0]
f.seek(dol_off); h = f.read(0x100)
offs = struct.unpack('>18I', h[0:72]); addrs = struct.unpack('>18I', h[72:144]); sizes = struct.unpack('>18I', h[144:216])
def args(words, i):
    r = {}
    for j in range(i - 1, max(-1, i - 13), -1):
        w = words[j]
        if w >> 26 == 18: break  # an earlier branch-and-link ends the look back
        if w >> 26 == 14 and (w >> 16 & 31) == 0:  # li rD, imm
            d = w >> 21 & 31
            if 3 <= d <= 7 and d not in r: r[d] = struct.unpack('>h', struct.pack('>H', w & 0xffff))[0]
    return tuple(r.get(d, '?') for d in range(3, 8))
seen = {}
for k in range(7):  # text sections
    if not sizes[k]: continue
    f.seek(dol_off + offs[k]); b = f.read(sizes[k]); words = struct.unpack('>%dI' % (len(b) // 4), b)
    for i, w in enumerate(words):
        if w >> 26 == 18 and w & 3 == 1:
            li = w & 0x3fffffc
            if li & 0x2000000: li -= 0x4000000
            pc = addrs[k] + 4 * i
            if pc + li == T: seen.setdefault(args(words, i), []).append('dol:%08x' % pc)
for n in sorted(os.listdir(disc)):
    if not n.endswith('.rel'): continue
    b = open(os.path.join(disc, n), 'rb').read()
    mid, _, _, nsec, secoff = struct.unpack('>5I', b[0:20])[0:5]
    secs = [struct.unpack('>2I', b[secoff + 8 * s: secoff + 8 * s + 8]) for s in range(nsec)]
    impoff, impsize = struct.unpack('>2I', b[0x28:0x30])
    for e in range(impsize // 8):
        m, ro = struct.unpack('>2I', b[impoff + 8 * e: impoff + 8 * e + 8])
        if m != 0: continue
        at = ro; sec = None; pos = 0
        while True:
            off, typ, s, add = struct.unpack('>HBBI', b[at:at + 8]); at += 8
            if typ == 203: break
            if typ == 202: sec = s; pos = 0; continue
            pos += off
            if typ == 10 and add == T and sec is not None:  # R_PPC_REL24 to the DOL's function
                so = secs[sec][0] & ~1
                ws = struct.unpack('>%dI' % ((pos // 4) + 1), b[so: so + pos + 4])
                seen.setdefault(args(ws, len(ws) - 1), []).append('%s:%x' % (n, pos))
for a, where in sorted(seen.items(), key=lambda x: str(x[0])):
    print('table %s = %s  (%d calls: %s)' % (a[0], ','.join(str(x) for x in a[1:]), len(where), ' '.join(where[:6])))
