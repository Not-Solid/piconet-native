#!/usr/bin/env python3
"""gxstream.py: the GX command stream as commands (the native renderer's checks; README.md, "The check").

    gxstream.py summary STREAM            the stream file gfxrun writes (gfx_stream.c): its frames, commands per kind
    gxstream.py dump STREAM [--from N] [--count K]   the commands, one a line
    gxstream.py ring RAM BASE END RP WP --out F      a FIFO's bytes from a RAM dump (main memory at 0x80000000): RP..WP
                                          of the ring BASE..END (physical addresses), as a stream file
    gxstream.py frame RAM --out F         a recomp dump's last whole frame, as a stream file: its GP FIFO (the frame
                                          before the dump, read pointer to write pointer: the SDK's FIFO object at
                                          0x801A6BF4) and then its CPU FIFO from the object's write pointer to the
                                          first copy to the display (the game copies a frame at the next one's start)

The parser is the command processor's: an opcode byte, then the command's bytes; a draw's vertex bytes from the
stream's own vertex descriptor (CP 0x50/0x60) and formats (CP 0x70..0x9F). It is the same reading as gfx_dev.c's,
written again so each checks the other. SPDX-License-Identifier: MPL-2.0
This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""
from __future__ import annotations

import argparse
import struct
import sys
from collections import Counter
from dataclasses import dataclass, field
from typing import Iterator, List, Optional, Tuple


def read_stream(path: str) -> Tuple[bytes, List[Tuple[int, int, int]]]:
    """The stream file's bytes and its marks (offset in the bytes, kind, value)."""
    d = open(path, "rb").read()
    out = bytearray()
    marks = []
    i = 0
    while i + 5 <= len(d):
        t = d[i]
        (n,) = struct.unpack_from("<I", d, i + 1)
        i += 5
        if t == ord("B"):
            out += d[i:i + n]
            i += n
        elif t == ord("M"):
            (v,) = struct.unpack_from("<I", d, i)
            i += 4
            marks.append((len(out), n, v))
        else:
            raise SystemExit(f"gxstream: {path}: bad record {t:#x} at {i - 5}")
    return bytes(out), marks


DIRECT_POS = [1, 1, 2, 2, 4]
COLOR = [2, 3, 4, 2, 3, 4, 4, 4]


def comp(fmt: int) -> int:
    return DIRECT_POS[fmt] if fmt < 5 else 4


@dataclass
class CP:
    vcd_lo: int = 0
    vcd_hi: int = 0
    vat: List[List[int]] = field(default_factory=lambda: [[0] * 8 for _ in range(3)])

    def vertex_size(self, v: int) -> int:
        lo, hi = self.vcd_lo, self.vcd_hi
        a, b, c = self.vat[0][v], self.vat[1][v], self.vat[2][v]
        n = sum((lo >> i) & 1 for i in range(9))
        d = (lo >> 9) & 3
        if d == 1:
            n += comp((a >> 1) & 7) * (3 if a & 1 else 2)
        elif d >= 2:
            n += d - 1
        d = (lo >> 11) & 3
        if d:
            nbt, idx3 = (a >> 9) & 1, (a >> 31) & 1
            if d == 1:
                n += comp((a >> 10) & 7) * (9 if nbt else 3)
            else:
                n += (d - 1) * (3 if nbt and idx3 else 1)
        for k in range(2):
            d = (lo >> (13 + 2 * k)) & 3
            if d == 1:
                n += COLOR[(a >> (14 + 4 * k)) & 7]
            elif d >= 2:
                n += d - 1
        tc = [(0, 21, 22), (1, 0, 1), (1, 9, 10), (1, 18, 19), (1, 27, 28), (2, 5, 6), (2, 14, 15), (2, 23, 24)]
        for t, (reg, cnt, fmt) in enumerate(tc):
            d = (hi >> (2 * t)) & 3
            r = (a, b, c)[reg]
            if d == 1:
                n += comp((r >> fmt) & 7) * (2 if (r >> cnt) & 1 else 1)
            elif d >= 2:
                n += d - 1
        return n


@dataclass
class Cmd:
    at: int
    op: int
    kind: str
    data: bytes          # the whole command, vertices included
    reg: Optional[int] = None
    value: Optional[int] = None


def commands(data: bytes, cp: Optional[CP] = None) -> Iterator[Cmd]:
    cp = cp or CP()
    i = 0
    n = len(data)
    while i < n:
        op = data[i]
        at = i
        need = {0x08: 6, 0x10: 5, 0x20: 5, 0x28: 5, 0x30: 5, 0x38: 5, 0x40: 9, 0x61: 5}.get(op, 3 if op >= 0x80 else 1)
        if i + need > n:
            return                            # a command cut at the end of the bytes
        if op == 0x10 and i + 5 + 4 * (((int.from_bytes(data[i + 1:i + 5], "big") >> 16) & 0xFFFF) + 1) > n:
            return
        if op >= 0x80:
            if i + 3 > n:
                return
            count = data[i + 1] << 8 | data[i + 2]
            size = cp.vertex_size(op & 7)
            end = i + 3 + count * size
            yield Cmd(at, op, "draw", data[at:end], reg=op & 0xF8, value=count)
            i = end
        elif op == 0x08:
            r, v = data[i + 1], int.from_bytes(data[i + 2:i + 6], "big")
            if r == 0x50:
                cp.vcd_lo = v
            elif r == 0x60:
                cp.vcd_hi = v
            elif 0x70 <= r < 0xA0:
                cp.vat[(r - 0x70) >> 4][r & 7] = v
            yield Cmd(at, op, "cp", data[i:i + 6], r, v)
            i += 6
        elif op == 0x10:
            h = int.from_bytes(data[i + 1:i + 5], "big")
            k = ((h >> 16) & 0xFFFF) + 1
            yield Cmd(at, op, "xf", data[i:i + 5 + 4 * k], h & 0xFFFF, k)
            i += 5 + 4 * k
        elif op in (0x20, 0x28, 0x30, 0x38):
            yield Cmd(at, op, "xf-indexed", data[i:i + 5], None, int.from_bytes(data[i + 1:i + 5], "big"))
            i += 5
        elif op == 0x40:
            yield Cmd(at, op, "call", data[i:i + 9], None, int.from_bytes(data[i + 1:i + 5], "big"))
            i += 9
        elif op == 0x61:
            v = int.from_bytes(data[i + 1:i + 5], "big")
            yield Cmd(at, op, "bp", data[i:i + 5], v >> 24, v & 0xFFFFFF)
            i += 5
        elif op in (0x00, 0x48):
            yield Cmd(at, op, "nop" if op == 0 else "vc-invalidate", data[i:i + 1])
            i += 1
        else:
            yield Cmd(at, op, "unknown", data[i:i + 1])
            i += 1


def ring(ram: bytes, base: int, end: int, rp: int, wp: int) -> bytes:
    """The bytes from RP to WP of the ring BASE..END (END: the last 32-byte block), physical addresses."""
    out = bytearray()
    guard = 0
    while rp != wp:
        out += ram[rp:rp + 32]
        rp = base if rp == end else rp + 32
        guard += 1
        if guard > len(ram) // 32:
            raise SystemExit("gxstream: RP never meets WP")
    return bytes(out)


def _word(ram: bytes, a: int) -> int:
    return int.from_bytes(ram[a - 0x80000000:a - 0x80000000 + 4], "big")


def fifo_object(ram: bytes, ptr_addr: int) -> dict:
    """The SDK's FIFO object the word at ptr_addr points to: base +0, top +4, size +8, read +0x14, write +0x18."""
    o = _word(ram, ptr_addr)
    return {"at": o, "base": _word(ram, o) & 0x03FFFFFF, "top": _word(ram, o + 4) & 0x03FFFFFF,
            "rp": _word(ram, o + 0x14) & 0x03FFFFFF, "wp": _word(ram, o + 0x18) & 0x03FFFFFF}


def dump_frame(ram: bytes) -> Tuple[bytes, str]:
    gp = fifo_object(ram, 0x801A6BF4)
    cpu = fifo_object(ram, 0x801A6BF0)
    body = ring(ram, gp["base"], gp["top"] & ~31, gp["rp"] & ~31, gp["wp"] & ~31)
    # the CPU FIFO from its saved write pointer: the next frame's start, up to its copy to the display
    tail = bytearray()
    at = cpu["wp"] & ~31
    end = cpu["top"] & ~31
    while True:
        tail += ram[at:at + 32]
        at = cpu["base"] if at == end else at + 32
        stop = None
        for c in commands(bytes(tail)):
            if c.kind == "bp" and c.reg == 0x52 and c.value & (1 << 14):
                stop = c.at + len(c.data)
                break
        if stop is not None:
            tail = tail[:stop]
            break
        if len(tail) >= 1024:
            tail = None                       # not within the next frame's first 1 KiB
            break
    if tail is None:
        # At the dump the next frame's copy can still be in the recomp's write-gather buffer, not in memory: the
        # copy commands at the frame's own start (the frame before's copy: the same registers, the display buffer's
        # address may alternate) stand in for it, from its first BP 0xF3 to the copy
        cs = list(commands(body))
        k = next(i for i, c in enumerate(cs) if c.kind == "bp" and c.reg == 0x52 and c.value & (1 << 14))
        j = max(i for i in range(k) if cs[i].kind == "bp" and cs[i].reg == 0xF3)
        tail = bytearray(body[cs[j].at:cs[k].at + len(cs[k].data)])
        how = f"the frame's own start's copy commands ({len(tail)} bytes: the next frame's is not in memory yet)"
    else:
        how = f"the CPU FIFO from {cpu['wp']:08X}: {len(tail)} bytes to its copy to the display"
    return body + bytes(tail), f"GP FIFO {gp['rp']:08X}..{gp['wp']:08X} ({len(body)} bytes), then {how}"


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="what", required=True)
    s = sub.add_parser("summary")
    s.add_argument("stream")
    d = sub.add_parser("dump")
    d.add_argument("stream")
    d.add_argument("--from", dest="start", type=int, default=0)
    d.add_argument("--count", type=int, default=200)
    r = sub.add_parser("ring")
    for k in ("ram", "base", "end", "rp", "wp"):
        r.add_argument(k)
    r.add_argument("--out", required=True)
    fr = sub.add_parser("frame")
    fr.add_argument("ram")
    fr.add_argument("--out", required=True)
    a = ap.parse_args(argv)
    if a.what == "frame":
        ram = open(a.ram, "rb").read()
        b, info = dump_frame(ram)
        with open(a.out, "wb") as f:
            f.write(b"B" + struct.pack("<I", len(b)) + b)
        print(f"gxstream: {len(b)} bytes: {info}")
        return 0
    if a.what == "ring":
        ram = open(a.ram, "rb").read()
        b = ring(ram, int(a.base, 16), int(a.end, 16) & ~31, int(a.rp, 16), int(a.wp, 16))
        with open(a.out, "wb") as f:
            f.write(b"B" + struct.pack("<I", len(b)) + b)
        print(f"gxstream: {len(b)} bytes")
        return 0
    data, marks = read_stream(a.stream)
    if a.what == "summary":
        kinds = Counter()
        bps = Counter()
        unknown = []
        frames = [m for m in marks if m[1] == 3]
        for c in commands(data):
            kinds[c.kind] += 1
            if c.kind == "bp":
                bps[c.reg] += 1
            if c.kind == "unknown" and len(unknown) < 5:
                unknown.append((c.at, c.op))
        print(f"{len(data)} bytes, {len(marks)} marks, {len(frames)} copies to the display at "
              f"{[m[0] for m in frames][:8]}")
        print("commands:", dict(kinds))
        print("BP registers:", " ".join(f"{r:02X}:{n}" for r, n in sorted(bps.items())))
        if unknown:
            print("first unknown opcodes (offset, opcode):", unknown)
        return 0
    for k, c in enumerate(commands(data)):
        if k < a.start:
            continue
        if k >= a.start + a.count:
            break
        extra = "" if c.reg is None else f" reg {c.reg:#x}"
        extra += "" if c.value is None else f" value {c.value:#x}"
        print(f"{c.at:8d} {c.kind:12s} op {c.op:02X}{extra} ({len(c.data)} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
