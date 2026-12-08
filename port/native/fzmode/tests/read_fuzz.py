# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Packages for the read gate (tests/gate_read.sh): the packages a compile gave, and packages made wrong on purpose from
them (bits flipped, bytes changed, cut short; a section's tag, length or count changed, a section dropped, doubled or
moved; code bytes made other ops or operands; rule offsets moved; the api or format changed; a text made bad UTF-8; a
board section put on; and small changes the reader takes: a value, a source letter). The same seed gives the same
packages.

    python3 -I read_fuzz.py SEED COUNT OUTDIR OUTPUT...
        OUTPUT: compiler outputs (their "package HEX" lines); writes OUTDIR/pkg/SHA16.fzmp (each package once) and
        OUTDIR/mut/m-NNNNN.fzmp, and prints every path written, the packages first
    python3 -I read_fuzz.py digest BLOCKS OUT
        the read blocks as the record keeps them: a refusal as it is, a package read as "ok" and a digest of its block
        (OUT.xz: compressed)
    python3 -I read_fuzz.py unxz IN.xz OUT"""
import hashlib
import lzma
import os
import random
import struct
import sys


def sections(b):
    """[(start of tag, tag, content start, content end)] as far as the layout reads."""
    out, at = [], 8
    while at + 8 <= len(b):
        tag = b[at:at + 4]
        n = struct.unpack(">I", b[at + 4:at + 8])[0]
        start = at + 8
        end = min(start + n, len(b))
        out.append((at, tag, start, end))
        at = start + n
    return out


def u16(v):
    return struct.pack(">H", v & 0xFFFF)


def u32(v):
    return struct.pack(">I", v & 0xFFFFFFFF)


BAD_UTF8 = [b"\xff", b"\xc0\x80", b"\xed\xa0\x80", b"\xf4\x90\x80\x80", b"\xe2\x82", b"\x80", b"\xef\xbb\xbf"]


def board(rng):
    lines = []
    count = rng.choice([0, 1, 1, 2, 3, 9])
    for _ in range(count):
        label = rng.choice([b"Score", b"", b"X" * 33, b"Laps\n", "Tête".encode()])
        words = [rng.choice([b"A", b"Gold", b"W" * 17]) for _ in range(rng.choice([0, 0, 1, 2, 17]))]
        lines.append(bytes([rng.choice([0, 1, 2, 3]), rng.choice([0, 1, 2, 5])]) + u16(rng.choice([0, 1, 300])) + u16(len(label)) + label
                     + bytes([len(words)]) + b"".join(u16(len(w)) + w for w in words))
    content = u16(count) + b"".join(lines)
    return b"BORD" + u32(len(content)) + content


def mutate(b, rng):
    b = bytearray(b)
    secs = sections(b)
    kind = rng.randrange(18)
    if kind == 0 and b:
        i = rng.randrange(len(b))
        b[i] ^= 1 << rng.randrange(8)
    elif kind == 1 and b:
        b[rng.randrange(len(b))] = rng.randrange(256)
    elif kind == 2:
        del b[rng.randrange(len(b) + 1):]
    elif kind == 3 and secs:
        at = rng.choice(secs)[0]
        b[at + rng.randrange(4)] = rng.choice([ord("X"), ord(" "), 0, 0xC3, ord("a")])
    elif kind == 4 and secs:
        at, _, start, end = rng.choice(secs)
        n = struct.unpack(">I", bytes(b[at + 4:at + 8]))[0]
        b[at + 4:at + 8] = u32(rng.choice([n + 1, n - 1, 0, 0xFFFFFFFF, n + 4, n * 2]))
    elif kind == 5 and len(secs) > 1:
        at, _, start, end = rng.choice(secs)
        del b[at:end]
    elif kind == 6 and secs:
        at, _, start, end = rng.choice(secs)
        b[end:end] = b[at:end]
    elif kind == 7 and len(secs) > 1:
        i = rng.randrange(len(secs) - 1)
        (a0, _, _, a1), (b0, _, _, b1) = secs[i], secs[i + 1]
        b[a0:b1] = b[b0:b1] + b[a0:a1]
    elif kind == 8 and secs:
        # a count: the first u16 of PARM, SETP, VARS, RULE or BORD
        cands = [s for s in secs if bytes(s[1]) in (b"PARM", b"SETP", b"VARS", b"RULE", b"BORD") and s[3] - s[2] >= 2]
        if cands:
            _, _, start, _ = rng.choice(cands)
            n = struct.unpack(">H", bytes(b[start:start + 2]))[0]
            b[start:start + 2] = u16(rng.choice([n + 1, n - 1, 0, 0xFFFF, 257, 65]))
    elif kind in (9, 10):
        code = [s for s in secs if bytes(s[1]) == b"CODE" and s[3] > s[2]]
        if code:
            _, _, start, end = code[0]
            i = rng.randrange(start, end)
            b[i] = rng.randrange(0x60) if kind == 9 else rng.choice([0, 1, 2, 0x1F, 0x40, 0x7F, 0xFF, rng.randrange(256)])
    elif kind == 11:
        rules = [s for s in secs if bytes(s[1]) == b"RULE" and s[3] - s[2] > 12]
        if rules:
            _, _, start, end = rules[0]
            i = rng.randrange(start, end - 3)
            b[i:i + 4] = u32(rng.choice([0, 1, 2, 5, 0xFFFFFFFF, rng.randrange(400)]))
    elif kind == 12 and len(b) >= 8:
        if rng.randrange(2):
            b[6:8] = u16(rng.choice([0, 1, 2, 3, 0xFFFF]))
        else:
            b[4:6] = u16(rng.choice([0, 2, 0x100]))
    elif kind == 13 and secs:
        texts = [s for s in secs if bytes(s[1]) in (b"HEAD", b"SRC ", b"RULE", b"PARM") and s[3] - s[2] > 2]
        if texts:
            _, _, start, end = rng.choice(texts)
            i = rng.randrange(start + 2, end)
            bad = rng.choice(BAD_UTF8)
            b[i:i + len(bad)] = bad
    elif kind == 14:
        b += board(rng)
    elif kind == 15 and secs:
        # a value the reader takes: a byte of VARS' values or of the source changed to a letter
        cands = [s for s in secs if bytes(s[1]) in (b"VARS", b"SRC ") and s[3] - s[2] > 4]
        if cands:
            _, tag, start, end = rng.choice(cands)
            i = rng.randrange(start + (4 if bytes(tag) == b"VARS" else 0), end)
            b[i] = rng.choice(b"abcxyz")
    elif kind == 16:
        setp = [s for s in secs if bytes(s[1]) == b"SETP" and s[3] - s[2] > 3]
        if setp:
            _, _, start, end = setp[0]
            i = rng.randrange(start + 2, end)
            b[i] = rng.choice([0, 1, 2, 3, 0x7F, 0x80, 0xFF, rng.randrange(80)])
    else:
        b += bytes([rng.randrange(256) for _ in range(rng.randrange(1, 9))])
    return bytes(b)


def digest(argv):
    with open(argv[2], encoding="utf-8") as f:
        text = f.read()
    out, block = [], []

    def flush():
        if not block:
            return
        if len(block) > 1 and block[1] == "ok":
            out.append(block[0])
            out.append("ok " + hashlib.sha256("\n".join(block[1:]).encode("utf-8")).hexdigest()[:16])
        else:
            out.extend(block)

    for line in text.split("\n"):
        if line.startswith("== "):
            flush()
            block = [line]
        elif line:
            block.append(line)
    flush()
    data = "".join(l + "\n" for l in out).encode("utf-8")
    if argv[3].endswith(".xz"):
        with lzma.open(argv[3], "wb", preset=9) as f:
            f.write(data)
    else:
        with open(argv[3], "wb") as f:
            f.write(data)
    return 0


def unxz(argv):
    with lzma.open(argv[2], "rb") as f, open(argv[3], "wb") as g:
        g.write(f.read())
    return 0


def main(argv):
    if argv[1] == "digest":
        return digest(argv)
    if argv[1] == "unxz":
        return unxz(argv)
    seed, count, out = int(argv[1]), int(argv[2]), argv[3]
    packages = {}
    for path in argv[4:]:
        with open(path, encoding="utf-8") as f:
            for line in f:
                if line.startswith("package ") and line.strip() != "package -":
                    b = bytes.fromhex(line[8:].strip())
                    packages.setdefault(hashlib.sha256(b).hexdigest()[:16], b)
    os.makedirs(os.path.join(out, "pkg"), exist_ok=True)
    os.makedirs(os.path.join(out, "mut"), exist_ok=True)
    names = sorted(packages)
    for n in names:
        p = os.path.join(out, "pkg", n + ".fzmp")
        with open(p, "wb") as f:
            f.write(packages[n])
        print(p)
    rng = random.Random(seed)
    for i in range(count):
        b = packages[rng.choice(names)]
        for _ in range(1 + rng.randrange(2)):
            b = mutate(b, rng)
        p = os.path.join(out, "mut", f"m-{i:05d}.fzmp")
        with open(p, "wb") as f:
            f.write(b)
        print(p)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
