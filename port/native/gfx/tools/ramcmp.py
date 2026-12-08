#!/usr/bin/env python3
"""ramcmp.py: main memory of a native run against the recomp's dump of the same step (README.md, "The check").

    ramcmp.py REF NATIVE [--base NATIVE_NO_DRAW] [--labels SYMBOLS.json] [--top N]

REF and NATIVE are 24 MiB dumps of main memory from 0x80000000 (the recomp's snap-*.ram; gfxrun --dump). Differing
bytes are counted per 32-byte block and listed as address ranges. With --base (the same run with --no-draw 1: the
step alone), each differing range is put in one of three classes:

    drawing    differs with the drawing, equal without it: the native drawing wrote something the recomp's did not
    fixed      differs without the drawing, equal with it: memory only the drawing writes, now as the recomp has it
    both       differs either way: the step's or the dump's own (not the drawing's), or the drawing's on top

SPDX-License-Identifier: MPL-2.0
This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""
from __future__ import annotations

import argparse
import json
import sys
from bisect import bisect_right
from typing import List, Optional, Tuple

BASE = 0x80000000
BLOCK = 32


def differing_blocks(a: bytes, b: bytes) -> List[int]:
    out = []
    n = min(len(a), len(b))
    step = 4096
    for off in range(0, n, step):
        if a[off:off + step] == b[off:off + step]:
            continue
        for k in range(off, min(off + step, n), BLOCK):
            if a[k:k + BLOCK] != b[k:k + BLOCK]:
                out.append(k // BLOCK)
    return out


def ranges(blocks: List[int]) -> List[Tuple[int, int]]:
    out: List[Tuple[int, int]] = []
    for k in blocks:
        if out and out[-1][1] == k:
            out[-1] = (out[-1][0], k + 1)
        else:
            out.append((k, k + 1))
    return [(lo * BLOCK, hi * BLOCK) for lo, hi in out]


class Labels:
    """Retail symbols (bundle symbols.json: name -> address) for naming a range by the symbol at or below it."""

    def __init__(self, path: Optional[str]):
        self.addrs: List[int] = []
        self.names: List[str] = []
        if not path:
            return
        j = json.load(open(path))
        items = j.items() if isinstance(j, dict) else ((e.get("name"), e.get("address")) for e in j)
        pairs = []
        for name, a in items:
            if isinstance(a, dict):
                a = a.get("address")
            if isinstance(a, str):
                a = int(a, 16)
            if isinstance(a, int) and BASE <= a < BASE + 0x01800000:
                pairs.append((a, name))
        pairs.sort()
        self.addrs = [a for a, _ in pairs]
        self.names = [n for _, n in pairs]

    def name(self, a: int) -> str:
        i = bisect_right(self.addrs, a) - 1
        if i < 0:
            return ""
        return f"{self.names[i]}+0x{a - self.addrs[i]:X}"


def count(a: bytes, b: bytes, lo: int, hi: int) -> int:
    return sum(1 for x, y in zip(a[lo:hi], b[lo:hi]) if x != y)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("ref")
    ap.add_argument("native")
    ap.add_argument("--base")
    ap.add_argument("--labels")
    ap.add_argument("--top", type=int, default=25)
    a = ap.parse_args(argv)
    ref = open(a.ref, "rb").read()
    nat = open(a.native, "rb").read()
    labels = Labels(a.labels)
    d = set(differing_blocks(ref, nat))
    print(f"{a.native}: {len(d)} of {len(ref) // BLOCK} blocks differ from {a.ref}")
    if not a.base:
        for lo, hi in ranges(sorted(d))[:a.top]:
            print(f"  {BASE + lo:08X}..{BASE + hi:08X} {hi - lo:7d} bytes, {count(ref, nat, lo, hi):7d} differ"
                  f"  {labels.name(BASE + lo)}")
        return 0
    base = open(a.base, "rb").read()
    b = set(differing_blocks(ref, base))
    classes = {"drawing": sorted(d - b), "fixed": sorted(b - d), "both": sorted(d & b)}
    for k, blocks in classes.items():
        rs = ranges(blocks)
        nbytes = sum(count(ref, nat if k != "fixed" else base, lo, hi) for lo, hi in rs)
        print(f"{k}: {len(blocks)} blocks in {len(rs)} ranges, {nbytes} bytes differ")
        for lo, hi in sorted(rs, key=lambda r: r[0] - r[1])[:a.top]:
            print(f"  {BASE + lo:08X}..{BASE + hi:08X} {hi - lo:7d} bytes  {labels.name(BASE + lo)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
