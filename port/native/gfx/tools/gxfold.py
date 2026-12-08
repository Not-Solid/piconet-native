#!/usr/bin/env python3
"""gxfold.py: a frame trace folded to one frame in one file (fzr batch 6, frame traces v2: ~/projects/fzr5-traces/README.md
"DESIGN v2" and "FOLD").

    gxfold.py fold TRACE_DIR OUT.ftrace [--window W] [--to LAST] [--copy COPY]
    gxfold.py unpack IN.ftrace DIR
    gxfold.py info IN.ftrace

TRACE_DIR is a recorded trace (trace.sh record: t.stream, t.calls, t.txt, t-COPY.ram, COPY). The fold keeps every frame
mark and every command that is STATE (BP / CP / XF writes, indexed loads, list calls, every Aurora host command: stored list
defines and frees, draw marks, told writes, fzr packets, copies), and leaves out what only draws pixels nobody reads: the
immediate draws (opcodes 0x80..0xBF with their vertices, GX_AURORA_DRAW_SIZED / _INDEXED) of the frames before the window.
Frames kept WHOLE: the window (the W frames up to the traced copy, and every frame after it), the last frame before the
window that copies the picture into each texture destination (BP 0x52 without the display bit, by BP 0x4B's address; a
copy inside a called list counts: its bytes are read, stored lists from their define, lists in memory from the RAM image),
and any frame the parser cannot read to its end (said in the summary). Nothing is written per course, part or screen: the
grammar is the command processor's (gxstream.py's commands and vertex sizes; the 0x50 sizes from command_processor.cpp
handle_aurora), the rule is by data.

The calls beside the stream (t.calls) keep their place: before the same frame. The output is one xz-compressed tar of the
same five files, so `trace.sh replay` reads a folded trace as a recorded one. SPDX-License-Identifier: MPL-2.0
This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""
from __future__ import annotations

import argparse
import io
import lzma
import os
import struct
import sys
import tarfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gxstream import CP  # noqa: E402

PHYS = 0x03FFFFFF


class Unreadable(Exception):
    pass


def read_records(path):
    """t.stream as frames: [(copy, bytes)] (each frame's 'B' records joined) and the bytes after the last mark."""
    d = open(path, "rb").read()
    frames, cur, i = [], bytearray(), 0
    while i + 5 <= len(d):
        t = d[i]
        (n,) = struct.unpack_from("<I", d, i + 1)
        i += 5
        if t == ord("B"):
            cur += d[i:i + n]
            i += n
        elif t == ord("M"):
            (v,) = struct.unpack_from("<I", d, i)
            i += 4
            if n == 3:
                frames.append((v, bytes(cur)))
                cur = bytearray()
        else:
            raise SystemExit(f"gxfold: {path}: bad record {t:#x} at {i - 5}")
    return frames, bytes(cur)


# Aurora's host commands (0x50, u16 sub, then): fixed sizes, or a function of the bytes (command_processor.cpp handle_aurora)
FIXED = {0x0001: 24, 0x0002: 16, 0x0003: 64, 0x0030: 34, 0x0031: 23, 0x1000: 20, 0x0060: 4, 0x0063: 4, 0x0062: 4,
         0x0068: 8, 0x0069: 4, 0x0061: 8, 0x0042: 1, 0x0035: 16, 0x0036: 13, 0x0037: 8, 0x0078: 12, 0x0039: 8,
         0x003A: 0, 0x0032: 4, 0x0033: 4, 0x0034: 8, 0x0071: 4, 0x0072: 4, 0x0073: 16, 0x0074: 4, 0x0075: 8,
         0x0076: 8, 0x0077: 16}
for _s in range(0x0010, 0x0020):
    FIXED[_s] = 13


def be32(b, i):
    return int.from_bytes(b[i:i + 4], "big")


class Folder:
    def __init__(self, ram):
        self.cp = CP()
        self.ram = ram
        self.lists = {}         # stored list number -> its bytes (GX_AURORA_DL_DEFINE)
        self.copy_dst = 0       # BP 0x4B
        self.depth = 0
        self.unknown = {}

    def list_bytes_mem(self, addr, size):
        a = addr & PHYS
        if self.ram is None or a + size > len(self.ram):
            raise Unreadable(f"a list in memory at {addr:08X} ({size} bytes) outside the RAM image")
        return self.ram[a:a + size]

    def walk(self, b, draws=None, copies=None):
        """Read b to its end: CP state follows, draws' ranges go to `draws`, texture copies' keys to `copies`."""
        i, n = 0, len(b)
        cp = self.cp
        while i < n:
            op = b[i]
            if op >= 0x80:
                if i + 3 > n:
                    raise Unreadable("a draw cut")
                count = b[i + 1] << 8 | b[i + 2]
                end = i + 3 + count * cp.vertex_size(op & 7)
                if end > n:
                    raise Unreadable(f"a draw past the end (op {op:02X}, {count} vertices)")
                if draws is not None:
                    draws.append((i, end))
                i = end
            elif op == 0x08:
                r, v = b[i + 1], be32(b, i + 2)
                if r == 0x50:
                    cp.vcd_lo = v
                elif r == 0x60:
                    cp.vcd_hi = v
                elif 0x70 <= r < 0xA0:
                    cp.vat[(r - 0x70) >> 4][r & 7] = v
                i += 6
            elif op == 0x10:
                k = ((be32(b, i + 1) >> 16) & 0xFFFF) + 1
                i += 5 + 4 * k
            elif op in (0x20, 0x28, 0x30, 0x38):
                i += 5
            elif op == 0x40:
                addr, size = be32(b, i + 1), be32(b, i + 5)
                if self.depth == 0:
                    self.depth += 1
                    try:
                        self.walk(self.list_bytes_mem(addr, size), None, copies)
                    finally:
                        self.depth -= 1
                i += 9
            elif op == 0x61:
                v = be32(b, i + 1)
                r = v >> 24
                if r == 0x4B:
                    self.copy_dst = v & 0xFFFFFF
                elif r == 0x52 and not (v & (1 << 14)) and copies is not None:
                    copies.add(("dst", self.copy_dst))
                i += 5
            elif op in (0x00, 0x48, 0x44):
                i += 1
            elif op == 0x50:
                if i + 3 > n:
                    raise Unreadable("a host command cut")
                sub = b[i + 1] << 8 | b[i + 2]
                p = i + 3
                if sub in FIXED:
                    end = p + FIXED[sub]
                elif sub in (0x0079,):
                    end = p + 6 + be32(b, p + 2)
                elif sub == 0x007A:
                    end = p + 4 + be32(b, p)
                elif sub == 0x0070:
                    if self.depth:
                        raise Unreadable("a list define inside a list")
                    lid, size = be32(b, p), be32(b, p + 4)
                    end = p + 8 + size
                    self.lists[lid] = b[p + 8:end]
                elif sub == 0x0090:
                    end = p + 20 + be32(b, p + 16)
                elif sub == 0x0040:
                    end = p + 5 + be32(b, p + 1)
                    if draws is not None:
                        draws.append((i, end))
                elif sub == 0x0041:
                    vc, ic = b[p + 1] << 8 | b[p + 2], be32(b, p + 3)
                    end = p + 7 + 2 * ic + vc * cp.vertex_size(b[p] & 7)
                    if draws is not None:
                        draws.append((i, end))
                else:
                    self.unknown[sub] = self.unknown.get(sub, 0) + 1
                    raise Unreadable(f"host command {sub:04X} of unknown size")
                if end > n:
                    raise Unreadable(f"host command {sub:04X} past the end")
                if sub == 0x0071 and self.depth == 0:
                    lid = be32(b, p)
                    if lid in self.lists:
                        self.depth += 1
                        try:
                            self.walk(self.lists[lid], None, copies)
                        finally:
                            self.depth -= 1
                elif sub == 0x0072:
                    self.lists.pop(be32(b, p), None)
                i = end
            else:
                raise Unreadable(f"opcode {op:02X}")
        if i != n:
            raise Unreadable("the frame's last command runs past its end")


def fold(trace_dir, out, window, to, copy=None):
    t0 = time.time()
    if copy is None:
        copy = int(open(os.path.join(trace_dir, "COPY")).read().strip())
    last = to if to is not None else copy + 2
    ram_path = os.path.join(trace_dir, f"t-{copy}.ram")
    ram = open(ram_path, "rb").read()
    frames, tail = read_records(os.path.join(trace_dir, "t.stream"))
    # frames up to LAST only (a replay stops there)
    k_last = next((k for k, (c, _) in enumerate(frames) if c >= last), len(frames) - 1)
    frames = frames[:k_last + 1]
    first_window = next(k for k, (c, _) in enumerate(frames) if c >= copy - window + 1)
    f = Folder(ram)
    parsed, unreadable = [], []
    last_copier = {}
    for k, (c, b) in enumerate(frames):
        draws, copies = [], set()
        try:
            f.walk(b, draws, copies)
            parsed.append(draws)
        except Unreadable as e:
            parsed.append(None)
            unreadable.append((c, str(e)))
        if k < first_window:
            for key in copies:
                last_copier[key] = k
    whole = set(range(first_window, len(frames))) | set(last_copier.values())
    out_stream = io.BytesIO()
    orig_end, new_end = [], []
    pos = npos = 0
    dropped_draws = kept_whole = 0
    for k, (c, b) in enumerate(frames):
        if k in whole or parsed[k] is None:
            nb = b
            kept_whole += 1
        else:
            parts, at = [], 0
            for s, e in parsed[k]:
                parts.append(b[at:s])
                at = e
            parts.append(b[at:])
            nb = b"".join(parts)
            dropped_draws += len(parsed[k])
        if nb:
            out_stream.write(b"B" + struct.pack("<I", len(nb)) + nb)
        out_stream.write(b"M" + struct.pack("<II", 3, c))
        pos += len(b)
        npos += len(nb)
        orig_end.append(pos)
        new_end.append(npos)
    # the calls: each before the same frame as recorded (tracereplay issues a call at `at` once the bytes handed pass it)
    calls_in = open(os.path.join(trace_dir, "t.calls"), "rb").read()
    calls_out, i = bytearray(), 0
    while i + 16 <= len(calls_in):
        at, cid, n = struct.unpack_from("<QII", calls_in, i)
        data = calls_in[i + 16:i + 16 + n]
        i += 16 + n
        k = next((j for j, e in enumerate(orig_end) if e >= at), len(orig_end) - 1)
        before = orig_end[k - 1] if k > 0 else 0
        nbefore = new_end[k - 1] if k > 0 else 0
        nat = min(new_end[k], nbefore + (at - before)) if at > before else (nbefore if k > 0 else at)
        calls_out += struct.pack("<QII", nat, cid, n) + data
    stream = out_stream.getvalue()
    members = [("t.stream", stream), ("t.calls", bytes(calls_out)), ("t.txt", open(os.path.join(trace_dir, "t.txt"), "rb").read()),
               ("COPY", f"{copy}\n".encode()), (f"t-{copy}.ram", ram)]
    info = (f"fold 1\nfrom {os.path.abspath(trace_dir)}\ncopy {copy}\nlast {frames[-1][0]}\nwindow {window} (copies "
            f"{frames[first_window][0]}..{frames[-1][0]} whole)\nframes {len(frames)}\nwhole {sorted(frames[k][0] for k in whole)}\n"
            f"unreadable {unreadable[:8]}\ncopy destinations before the window {len(last_copier)}\n"
            f"stream {pos} -> {npos} bytes; draws left out {dropped_draws}\n")
    members.append(("FOLD.txt", info.encode()))
    with lzma.open(out, "wb", preset=6) as xz:
        with tarfile.open(fileobj=xz, mode="w") as tar:
            for name, data in members:
                ti = tarfile.TarInfo(name)
                ti.size = len(data)
                ti.mtime = int(time.time())
                tar.addfile(ti, io.BytesIO(data))
    sys.stdout.write(info)
    print(f"gxfold: {out}: {os.path.getsize(out)} bytes ({os.path.getsize(out) / 1e6:.1f} MB) in {time.time() - t0:.0f} s")
    return 0


def unpack(path, d):
    os.makedirs(d, exist_ok=True)
    with lzma.open(path, "rb") as xz, tarfile.open(fileobj=xz, mode="r") as tar:
        for m in tar.getmembers():
            if "/" in m.name or m.name.startswith(".") or not m.isfile():
                raise SystemExit(f"gxfold: {path}: unexpected member {m.name}")
            with open(os.path.join(d, m.name), "wb") as o:
                o.write(tar.extractfile(m).read())
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="what", required=True)
    a = sub.add_parser("fold")
    a.add_argument("trace_dir")
    a.add_argument("out")
    a.add_argument("--window", type=int, default=3)
    a.add_argument("--to", type=int)
    a.add_argument("--copy", type=int, help="the traced copy (its t-COPY.ram); the trace's COPY when left out")
    u = sub.add_parser("unpack")
    u.add_argument("ftrace")
    u.add_argument("dir")
    i = sub.add_parser("info")
    i.add_argument("ftrace")
    r = ap.parse_args(argv)
    if r.what == "fold":
        return fold(r.trace_dir, r.out, r.window, r.to, r.copy)
    if r.what == "unpack":
        return unpack(r.ftrace, r.dir)
    with lzma.open(r.ftrace, "rb") as xz, tarfile.open(fileobj=xz, mode="r") as tar:
        sys.stdout.write(tar.extractfile("FOLD.txt").read().decode())
    return 0


if __name__ == "__main__":
    sys.exit(main())
