# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A machine's colour alt is its pilot's too: a seat raced in stock colour 1-3 shows its pilot's face as the game's own
`chara/<pilot>_face_cvN.tpl` in the race's face boxes (enemy_ctrl.c fn_1_D123C picks the file by the car's colour word
+0x3B8 % 4; colour 0's face is the one in chara/face_tpl.arc), as on the console. Before the fix the stock colour was
painted over the machine's texture after the load (the core's paint.cpp) and the game's own colour bits (.bss 0x523C,
fn_1_3181C) stayed colour 0, so every pilot kept its base face and a mod's `_face_cv1..3` were never shown (a player's
report on 0.7.34; app_direct.c app_seats_list now gives the game the bits).

One game: a practice from a launch file (seat 0 the player's, on the autopilot; CPU seats) in which four seats race the
same machine, Blue Falcon, in its colours 1, 2, 3 and 0, with a test mod made here from the disc's own face textures of
its pilot, each alt's tinted a colour of its own (cv1 green, cv2 blue, cv3 magenta; the loose base file yellow, which
the game never reads: its base face is the archive's), so the pictures show which file each face box drew. The
pictures' face column must hold each alt's tint (thousands of pixels; a race without them holds under 200 of any) and
the log says the mod's four files were laid. Nothing from the disc is kept: the mod is written into the sandbox only.
  port/native/driver/drive run port/native/driver/tests/bugs/test_face_follows_colour.py --exe OUT"""
import hashlib
import json
import os
import re
import struct
import zlib

from piconet_driver import Game
from piconet_driver.start import DISC_LINUX, DISC_WIN

MACHINE = 6                     # Blue Falcon (paint.cpp MACHINES[6], "bfalcon"); its pilot's files are chara/falcon_*
PILOT = 'falcon'
ALTS = {0: 1, 1: 2, 2: 3, 3: 0}  # seat: its stock colour (seat 0 the player's)
TINTS = {0: (255, 230, 0), 1: (0, 255, 0), 2: (0, 0, 255), 3: (255, 0, 255)}   # base yellow, cv1 green, cv2 blue, cv3 magenta
# a pixel of each alt's tint as a picture shows it (the base race's face column holds under 200 of any, sampled 1 in 4)
SEEN = {1: lambda r, g, b: g > 140 and r < 90 and b < 90, 2: lambda r, g, b: b > 150 and r < 70 and g < 110,
        3: lambda r, g, b: r > 140 and b > 140 and g < 80}
ENOUGH = 1000
MOD = 'face-alt-test'
RUN_DIR = os.environ.get('FACE_ALT_DIR', '/mnt/d/FZero/face-alt-run')
RUN_AS_GAME = os.environ.get('FACE_ALT_DIR_AS_GAME', 'D:/FZero/face-alt-run')


def disc_files(iso, names):
    """{name: bytes} of the disc's files NAMES (the GameCube file table: 0x424 its offset and size)"""
    out = {}
    with open(iso, 'rb') as f:
        f.seek(0x424)
        fst_at, fst_size = struct.unpack('>II', f.read(8))
        f.seek(fst_at)
        fst = f.read(fst_size)
        n = struct.unpack('>I', fst[8:12])[0]
        strings = fst[n * 12:]
        ends, i = [(n, '')], 1
        while i < n:
            while ends and i >= ends[-1][0]:
                ends.pop()
            word, a, b = struct.unpack('>III', fst[i * 12:i * 12 + 12])
            at = word & 0xFFFFFF
            name = (ends[-1][1] if ends else '') + strings[at:strings.index(b'\0', at)].decode('ascii', 'replace')
            if word >> 24:
                ends.append((b, name + '/'))
            elif name in names:
                f.seek(a)
                out[name] = f.read(b)
            i += 1
    assert set(out) == set(names), f'not on the disc: {sorted(set(names) - set(out))}'
    return out


def tinted(tpl, rgb):
    """a CMPR texture file with each block's two colours made RGB at their own brightness (the shading kept)"""
    d = bytearray(tpl)
    count = struct.unpack('>I', d[:4])[0]
    starts = sorted(struct.unpack('>II', d[4 + k * 16:12 + k * 16])[::-1] for k in range(count))   # (offset, format)
    for k, (at, fmt) in enumerate(starts):
        assert fmt == 14, f'texture {k} is format {fmt}, not CMPR: the tint knows only CMPR'
        end = starts[k + 1][0] if k + 1 < len(starts) else len(d)
        for b in range(at, end - 7, 8):
            c0, c1, ix = struct.unpack('>HHI', d[b:b + 8])
            four = c0 > c1

            def shade(c):
                lum = (((c >> 11) & 31) / 31 * 0.299 + ((c >> 5) & 63) / 63 * 0.587 + (c & 31) / 31 * 0.114)
                r, g, bl = (int(v * (0.3 + 0.7 * lum)) for v in rgb)
                return (r >> 3) << 11 | (g >> 2) << 5 | (bl >> 3)
            n0, n1 = shade(c0), shade(c1)
            if four and n0 == n1:
                n0, n1 = (n0, n0 - 1) if n0 else (1, 0)
            if (four and n0 < n1) or (not four and n0 > n1):
                n0, n1 = n1, n0          # (the order says the block's mode: the indices follow the swap)
                swap = (1, 0, 3, 2) if four else (1, 0, 2, 3)
                ix = sum(swap[(ix >> (2 * p)) & 3] << (2 * p) for p in range(16))
            d[b:b + 8] = struct.pack('>HHI', n0, n1, ix)
    return bytes(d)


def test_mod_files():
    """the tint itself, without a game: each texture's blocks keep their mode and every alt differs from the disc's"""
    names = [f'chara/{PILOT}_face.tpl'] + [f'chara/{PILOT}_face_cv{k}.tpl' for k in (1, 2, 3)]
    disc = disc_files(DISC_LINUX, names)
    for k, name in enumerate(names):
        t = tinted(disc[name], TINTS[k])
        assert len(t) == len(disc[name]) and t != disc[name] and t[:0x40] == disc[name][:0x40], name


def mod_doc_files():
    """the test mod as a player's Mods folder holds it (form 1: files/<disc path>), on, under the documents root"""
    names = [f'chara/{PILOT}_face.tpl'] + [f'chara/{PILOT}_face_cv{k}.tpl' for k in (1, 2, 3)]
    disc = disc_files(DISC_LINUX, names)
    files, docs = [], {}
    for k, name in enumerate(names):
        docs[f'Piconet/Mods/{MOD}/files/{name}'] = tinted(disc[name], TINTS[k])
        data = docs[f'Piconet/Mods/{MOD}/files/{name}']
        files.append({'disc': name, 'class': 'look', 'online': True, 'size': len(data),
                      'sha256': hashlib.sha256(data).hexdigest()})
    manifest = {'format': 1, 'id': MOD, 'name': 'Face alt test', 'source': MOD + '.zip', 'sourceSha256': '00',
                'imported': '2026-12-05T00:00:00.0000000+00:00', 'chosen': [MOD], 'dropped': {}, 'files': files}
    docs[f'Piconet/Mods/{MOD}/manifest.json'] = json.dumps(manifest).encode()
    docs['Piconet/Mods/mods.json'] = json.dumps({'format': 1, 'mods': [{'id': MOD, 'on': True}]}).encode()
    return docs


def launch_text():
    seats = []
    for seat in range(8):
        s = {'seat': seat, 'machine': MACHINE if seat in ALTS else (3 * seat) % 41, 'setting': 100}
        if seat in ALTS:
            s['stockColor'] = ALTS[seat]
        if seat == 0:
            s.update(name='FACE', playerId='p0')
        seats.append(s)
    match = {'matchId': 'face-alt', 'setup': {'course': 1, 'laps': 2, 'seats': seats}}
    return {'about': 'face follows the colour alt', 'widescreen': True, 'debug': {'autopilot': True},
            'match': {'practice': True, 'match': match}}


def start_opts():
    """the run's own program and options (test_mode_banner_said.py's way), without what this test sets"""
    opts = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
    return {k: v for k, v in opts.items() if k not in ('args', 'settings', 'pictures', 'name', 'trace', 'frames',
                                                       'cap_s', 'env', 'doc_files')}, dict(opts.get('env') or {})


def png_rows(path):
    """(width, height, bytes a pixel, rows) of an 8-bit RGB or RGBA PNG (the driver's shots)"""
    with open(path, 'rb') as f:
        d = f.read()
    assert d[:8] == b'\x89PNG\r\n\x1a\n', path
    at, idat = 8, b''
    while at < len(d):
        n, kind = struct.unpack('>I4s', d[at:at + 8])
        body = d[at + 8:at + 8 + n]
        at += 12 + n
        if kind == b'IHDR':
            w, h, depth, colour = struct.unpack('>IIBB', body[:10])
        elif kind == b'IDAT':
            idat += body
    assert depth == 8 and colour in (2, 6), (path, depth, colour)
    bpp = 3 if colour == 2 else 4
    raw, stride, rows, prev, p = zlib.decompress(idat), w * bpp, [], bytearray(w * bpp), 0
    for _ in range(h):
        kind, line = raw[p], bytearray(raw[p + 1:p + 1 + stride])
        p += 1 + stride
        for i in range(stride):
            a, b, c = (line[i - bpp] if i >= bpp else 0), prev[i], (prev[i - bpp] if i >= bpp else 0)
            if kind == 1:
                line[i] = (line[i] + a) & 255
            elif kind == 2:
                line[i] = (line[i] + b) & 255
            elif kind == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif kind == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(bytes(line))
        prev = line
    return w, h, bpp, rows


def tints_seen(path):
    """{alt: pixels of its tint} in the face boxes' column (the left of the picture), sampled every second pixel"""
    w, h, bpp, rows = png_rows(path)
    seen = {k: 0 for k in SEEN}
    for y in range(int(h * 0.04), int(h * 0.80), 2):
        row = rows[y]
        for x in range(int(w * 0.055), int(w * 0.14), 2):
            r, g, b = row[x * bpp:x * bpp + 3]
            for k, f in SEEN.items():
                seen[k] += f(r, g, b)
    return seen


def log_of(g):
    with open(os.path.join(g.trace.dir, 'game.log'), encoding='utf-8', errors='replace') as f:
        return f.read()


def test_face_follows_colour():
    os.makedirs(RUN_DIR, exist_ok=True)
    launch = os.path.join(RUN_DIR, 'face-alt.json')
    with open(launch, 'w', encoding='utf-8') as f:
        json.dump(launch_text(), f)
    o, env = start_opts()
    with Game.start(name='face-alt-race', pictures='off', env=env, doc_files=mod_doc_files(),
                    args=['--disc', DISC_WIN, '--frames', '4000', '--aurora', 'aurora-present.dll', '--show',
                          '--config', RUN_AS_GAME + '/face-alt.json'], **o) as g:
        for _ in range(40):
            g.advance(60)
            if 'the race begins at step' in log_of(g):
                break
        shots = []
        for k in range(6):
            shots.append(g.shot(f'race-{k}'))
            g.advance(120)
        text = log_of(g)
    os.remove(launch)
    os.rmdir(RUN_DIR) if not os.listdir(RUN_DIR) else None
    assert 'the overlay the guarded set lays 4 files' in text, re.findall(r'start: mods: .*', text)
    most = {k: 0 for k in SEEN}
    for shot in shots:
        seen = tints_seen(shot)
        print(f'{os.path.basename(shot)}: pixels of each alt\'s tint in the face column: {seen}')
        most = {k: max(most[k], seen[k]) for k in SEEN}
    missing = [f'colour {k} ({PILOT}_face_cv{k}.tpl)' for k in SEEN if most[k] < ENOUGH]
    assert not missing, f'faces never shown in a picture: {missing} (the most pixels of each tint: {most})'
