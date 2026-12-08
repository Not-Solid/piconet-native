#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""emblem_gci.py: an F-Zero GX emblem save file (Dolphin's .gci of the US game) from a picture, for tests and imports
(port/native/menu/README.md, "Emblems"; the program takes one with --import-emblem).

  emblem_gci.py png FILE.png OUT.gci          a picture (any size: scaled to 64 x 64, its alpha kept)
  emblem_gci.py sample DISC N OUT.gci         the disc's sample emblem N (files/emblem/sample.bin, 41 of them)
  emblem_gci.py chara DISC N OUT.gci          the disc's pilot emblem N (files/emblem/chara.bin, 44)
  emblem_gci.py show FILE.gci OUT.png         the emblem of an emblem file as a picture (checked as the program does)

The file is the game's (main.rel's file kinds, .rodata 0x4AE0, kind 4 "fze", type 0x0152; memcard.c fn_1_C062C's
frame): the card's 64-byte entry (game GFZE, maker 8P, the file name, 3 blocks), then the save: the checksum (CRC-16,
reflected 0x8408 from 0xFFFF, inverted, over the save from its third byte: fn_1_1563E8), kind 4, version 1, two comment
lines, the banner (96 x 32) and icon (32 x 32, the emblem shrunk), and at 0x2060 the 8192-byte picture: 64 x 64 RGB5A3
in 4 x 4 tiles, a texel opaque with 5 bits a colour when its alpha is 0xE0 or more, else 3 bits of alpha and 4 a colour
(customize.rel's put-pixel, fn_3_14794). The banner is left blank (the program reads only the picture).
"""
import struct
import sys
import time

W = H = 64
PICTURE = W * H * 2
SAVE = 0x6000
PAYLOAD = 0x2060


def crc16(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0x8408 if crc & 1 else crc >> 1
    return crc ^ 0xFFFF


def texel(r, g, b, a) -> int:
    if a >= 0xE0:
        return 0x8000 | (r >> 3) << 10 | (g >> 3) << 5 | b >> 3
    return (a >> 5) << 12 | (r >> 4) << 8 | (g >> 4) << 4 | b >> 4


def untexel(v):
    if v & 0x8000:
        f = lambda x: x << 3 | x >> 2
        return f(v >> 10 & 31), f(v >> 5 & 31), f(v & 31), 255
    g = lambda x: x * 17
    return g(v >> 8 & 15), g(v >> 4 & 15), g(v & 15), (v >> 12 & 7) * 255 // 7


def at(x, y) -> int:
    return ((x // 4) + (y // 4) * (W // 4)) * 32 + ((x % 4) + (y % 4) * 4) * 2


def from_png(path) -> bytes:
    from PIL import Image
    im = Image.open(path).convert("RGBA").resize((W, H), Image.LANCZOS)
    out = bytearray(PICTURE)
    for y in range(H):
        for x in range(W):
            struct.pack_into(">H", out, at(x, y), texel(*im.getpixel((x, y))))
    return bytes(out)


def to_png(pic: bytes, path):
    from PIL import Image
    im = Image.new("RGBA", (W, H))
    for y in range(H):
        for x in range(W):
            im.putpixel((x, y), untexel(struct.unpack_from(">H", pic, at(x, y))[0]))
    im.resize((256, 256), Image.NEAREST).save(path)


def gci(pic: bytes) -> bytes:
    assert len(pic) == PICTURE
    tick = int(time.time() * 1000) & 0xFFFFFFFF
    name = b"fze%05X%05X%06X%08X.dat" % (0x2000, 0x2000, tick & 0xFFFFFF, tick)
    entry = bytearray(0x40)
    entry[0:4] = b"GFZE"
    entry[4:6] = b"8P"
    entry[6] = 0xFF
    entry[7] = 0x02                                  # banner: RGB5A3
    entry[8:8 + len(name)] = name
    struct.pack_into(">I", entry, 0x28, int(time.time()) - 946684800)
    struct.pack_into(">I", entry, 0x2C, 0x60)        # the banner's place (the comment at 4)
    struct.pack_into(">H", entry, 0x30, 0x0002)      # one icon, RGB5A3
    struct.pack_into(">H", entry, 0x32, 0x0003)      # its speed
    entry[0x34] = 0x04                               # permissions
    struct.pack_into(">H", entry, 0x38, SAVE // 0x2000)
    struct.pack_into(">I", entry, 0x3C, 4)           # the comment
    save = bytearray(SAVE)
    save[2], save[3] = 4, 1
    save[4:4 + 9] = b"F-ZERO GX"
    save[0x24:0x24 + 6] = b"EMBLEM"
    save[PAYLOAD:PAYLOAD + PICTURE] = pic
    struct.pack_into(">H", save, 0, crc16(bytes(save[2:])))
    return bytes(entry + save)


def check(data: bytes) -> bytes:
    if len(data) != 0x40 + SAVE or data[0:4] != b"GFZE" or data[4:6] != b"8P" or data[8:11] != b"fze":
        raise SystemExit("not an emblem file of the US game")
    s = data[0x40:]
    if struct.unpack_from(">H", s, 0)[0] != crc16(s[2:]) or s[2] != 4 or s[3] != 1:
        raise SystemExit("damaged, or another kind of file")
    return s[PAYLOAD:PAYLOAD + PICTURE]


def main(a):
    if len(a) == 3 and a[0] == "png":
        pic = from_png(a[1])
    elif len(a) == 4 and a[0] in ("sample", "chara"):
        with open(f"{a[1]}/files/emblem/{a[0]}.bin", "rb") as f:
            whole = f.read()
        n = int(a[2])
        if not 0 <= n < len(whole) // PICTURE:
            raise SystemExit(f"{a[0]}.bin has {len(whole) // PICTURE} emblems")
        pic = whole[n * PICTURE:(n + 1) * PICTURE]
    elif len(a) == 3 and a[0] == "show":
        with open(a[1], "rb") as f:
            to_png(check(f.read()), a[2])
        return 0
    else:
        print(__doc__)
        return 2
    with open(a[-1], "wb") as f:
        f.write(gci(pic))
    print(f"emblem_gci: {a[-1]}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
