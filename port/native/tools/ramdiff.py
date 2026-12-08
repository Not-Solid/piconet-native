#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""ramdiff.py A.ram B.ram [--skip LO:HI ...] [--max N]: every byte two main-memory images (24 MiB, console byte order)
differ in, as ranges with the place each starts in.

For the whole-memory check of a native step: A is the recomp's dump just after step N (recomp-dumps.sh: the run's
snap-after-1L.ram), B is simrun --dump after the same step from the dump before it (simrun --snapshot
RUN/snap-before-1L --to N+1 --dump B). The trace compares the machine blocks; this compares everything else the step
wrote: the course's objects, the collision tables, the module's .bss and .data, the heaps.

A place is main.rel's section and offset (the module list's first entry at 0x800030C8, its section table) or the
DOL's address. Ranges closer than 16 bytes are one range. --skip leaves out guest ranges known to differ for a
reason outside the simulation (hex, e.g. the presentation's buffers). Run with python3 -I."""
import argparse
import struct
import sys

BASE = 0x80000000
MODULE_LIST = 0x800030C8
NAMES = {1: ".text", 2: ".ctors", 3: ".dtors", 4: ".rodata", 5: ".data", 6: ".bss"}


def sections(ram):
    def r32(a):
        return struct.unpack_from(">I", ram, a - BASE)[0]

    module = r32(MODULE_LIST)
    if not BASE <= module < BASE + len(ram):
        return []
    count, table = r32(module + 0x0C), r32(module + 0x10)
    if not count or count > 32 or not BASE <= table < BASE + len(ram):
        return []
    out = []
    for k in range(count):
        addr, size = r32(table + k * 8) & ~1, r32(table + k * 8 + 4)
        if addr and size:
            out.append((addr, addr + size, NAMES.get(k, f"section {k}")))
    return out


def place(addr, secs):
    for lo, hi, name in secs:
        if lo <= addr < hi:
            return f"main.rel {name}+0x{addr - lo:X}"
    return "DOL / heap"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("a")
    ap.add_argument("b")
    ap.add_argument("--skip", action="append", default=[])
    ap.add_argument("--max", type=int, default=60)
    o = ap.parse_args()
    a = open(o.a, "rb").read()
    b = open(o.b, "rb").read()
    if len(a) != len(b):
        print(f"ramdiff: sizes differ ({len(a)} and {len(b)})")
        return 2
    skips = [tuple(int(x, 16) - BASE for x in s.split(":")) for s in o.skip]
    secs = sections(a)
    ranges = []
    step = 1 << 16
    for blk in range(0, len(a), step):
        if a[blk:blk + step] == b[blk:blk + step]:
            continue
        for i in range(blk, min(blk + step, len(a))):
            if a[i] != b[i] and not any(lo <= i < hi for lo, hi in skips):
                if ranges and i - ranges[-1][1] < 16:
                    ranges[-1][1] = i + 1
                else:
                    ranges.append([i, i + 1])
    total = sum(hi - lo for lo, hi in ranges)
    print(f"ramdiff: {len(ranges)} ranges, {total} bytes in them")
    for lo, hi in ranges[:o.max]:
        n = min(hi - lo, 16)
        print(f"  {BASE + lo:08X} +{hi - lo:<6} {place(BASE + lo, secs):28} A {a[lo:lo + n].hex()}  B {b[lo:lo + n].hex()}")
    return 1 if ranges else 0


if __name__ == "__main__":
    sys.exit(main())
