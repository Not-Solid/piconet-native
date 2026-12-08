#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""tasks.py SNAPSHOT.ram TREE: the simulation manager's tasks in an arena snapshot, with what the native tree has.

The step is the simulation manager [G+0x21F88] walked by fn_1_407C (the race map 2.2-2.3): lists 0..31 at
manager+0x18+4n, each list's first node at +8; a node is +0 the function, +4 its argument, +8 the next node,
+0x14 its group flags. Every function there is a retail code address the native step must map (sim_fntab.c):
this lists each with its closure and status in the tree's tables/functions.tsv, so the step's function table and
task policy are decided from what a race really registers, not from a reading of the code. Run with python3 -I."""
import pathlib
import struct
import sys

RAM = 0x80000000
REL_TEXT = 0x801BA660 + 0xDC
G = 0x803746A0 + 0x3C00          # the game-state block, .bss 0x3C00 (race map 1)
MANAGER = G + 0x21F88            # the simulation manager's pointer


def main():
    ram = pathlib.Path(sys.argv[1]).read_bytes()
    tree = pathlib.Path(sys.argv[2])
    w = lambda a: struct.unpack_from(">I", ram, a - RAM)[0]
    funcs = {}
    for line in (tree / "tables" / "functions.tsv").read_text().splitlines()[1:]:
        f = line.split("\t")
        addr = int(f[2], 16) + (REL_TEXT if f[1] == "main_rel" else 0)
        funcs[addr] = f
    mgr = w(MANAGER)
    print(f"simulation manager at 0x{mgr:08X}: skip mask 0x{w(mgr + 0x10):08X}, filter 0x{w(mgr + 0x14):08X}")
    print("prio\tfunction\tname\targument\tflags\tclosure\tstatus")
    for n in range(32):
        lst = w(mgr + 0x18 + 4 * n)
        node, seen = (w(lst + 8) if lst else 0), 0
        while node and seen < 200:
            fn, arg, flags = w(node), w(node + 4), w(node + 0x14)
            f = funcs.get(fn)
            name = f[0] if f else (f"fn_1_{fn - REL_TEXT:X}" if REL_TEXT <= fn < 0x80330000 else f"0x{fn:08X}")
            print(f"{n}\t0x{fn:08X}\t{name}\t0x{arg:08X}\t0x{flags:X}\t{f[4] if f else 'NOT IN THE TREE'}\t{f[7] if f else '-'}")
            node, seen = w(node + 8), seen + 1


if __name__ == "__main__":
    main()
