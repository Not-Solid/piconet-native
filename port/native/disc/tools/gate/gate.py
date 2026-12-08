#!/usr/bin/env python3
# gate.py: the C disc checks (disccheck) against the 0.6.5 launcher's C# (DiscGate) on the real image and on changed
# copies of it, line by line: the verdict (outcome, message, file) always, and the digests when the image is taken.
#   python3 -I gate.py --iso IMAGE --work DIR --c DISCCHECK --cs DISCGATE.dll [--bundle DIR] [--only NAME,...]
# --c may be a command with its words split by '|' (the Windows build: 'win-disccheck.sh|disccheck.exe').
# --only takes case names or their beginnings.
# The image is only read. DIR is the scratch folder for the changed copy (one, changed and put back case by case;
# the cut-short cases last) and the C# preparation's data folders (each removed by DiscGate after its run).
# Prints one line per case (PASS/FAIL) and the two sides of a FAIL; exit 0 when every case passes.
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
import argparse
import os
import shutil
import struct
import subprocess
import sys

KEYS = ['refusal', 'status', 'outcome', 'message', 'file', 'content_sha256', 'files_sha256', 'folder_sha256', 'files_bytes',
        'total_bytes', 'files']


def run(cmd):
    p = subprocess.run(cmd, capture_output=True, text=True)
    out = {}
    for line in p.stdout.splitlines():
        if '=' in line:
            k, v = line.split('=', 1)
            out.setdefault(k, v)
    return out, p.returncode, p.stderr


class Gate:
    def __init__(self, a):
        self.a = a
        self.n = 0
        self.failed = []

    def compare(self, name, path, record_from_cs=False):
        """Both sides on one file: the first look, then (when nothing is against it) the whole check."""
        self.n += 1
        c_ref, _, _ = run(self.a.c.split('|') + ['refusal', path])
        s_ref, _, _ = run(['dotnet', self.a.cs, 'refusal', path])
        if c_ref.get('refusal') == 'none' and s_ref.get('refusal') == 'none':
            data = os.path.join(self.a.work, 'csdata-%d' % self.n)
            cmd = ['dotnet', self.a.cs, 'prepare', path, data]
            if record_from_cs and self.a.bundle:
                cmd += [self.a.bundle, '--keep']
            s, _, err = run(cmd)
            ccmd = self.a.c.split('|') + ['check', path]
            if record_from_cs and self.a.bundle:
                ccmd += ['--record', os.path.join(data, 'recomp-game', 'prepared.json')]
            c, _, _ = run(ccmd)
            if record_from_cs and os.path.isdir(data):
                shutil.rmtree(os.path.join(data, 'recomp-game'))   # the C# copy: 1.4 GB
                os.rmdir(data)
        else:
            c, s = c_ref, s_ref
        keys = [k for k in KEYS if k in s or k in c]
        same = all(c.get(k) == s.get(k) for k in keys)
        print('%s %-34s %s | %s' % ('PASS' if same else 'FAIL', name, s.get('outcome', s.get('refusal')),
                                    (s.get('message') or '')[:110]))
        if not same:
            self.failed.append(name)
            for k in keys:
                if c.get(k) != s.get(k):
                    print('    %s\n      C : %s\n      C#: %s' % (k, c.get(k), s.get(k)))
        sys.stdout.flush()


def fst(path):
    """The image's table: (table offset, entries [(index, flag, name_at, first, second, path)], names offset)."""
    with open(path, 'rb') as f:
        h = f.read(0x440)
        at, size = struct.unpack('>II', h[0x424:0x42C])
        f.seek(at)
        t = f.read(size)
    count = struct.unpack('>I', t[8:12])[0]
    names = count * 12
    entries, stack = [], [('', count)]
    for i in range(1, count):
        while i >= stack[-1][1]:
            stack.pop()
        w0, first, second = struct.unpack('>III', t[i * 12:i * 12 + 12])
        flag, name_at = w0 >> 24, w0 & 0xFFFFFF
        name = t[names + name_at:t.index(b'\0', names + name_at)].decode('ascii')
        p = (stack[-1][0] + '/' if stack[-1][0] else '') + name
        entries.append((i, flag, name_at, first, second, p))
        if flag:
            stack.append((p, second))
    return at, entries, names


class Patch:
    """Bytes of the work copy changed, and put back when the case is done."""
    def __init__(self, path):
        self.path = path
        self.saved = []

    def put(self, offset, data):
        with open(self.path, 'r+b') as f:
            f.seek(offset)
            self.saved.append((offset, f.read(len(data))))
            f.seek(offset)
            f.write(data)

    def back(self):
        with open(self.path, 'r+b') as f:
            for offset, data in reversed(self.saved):
                f.seek(offset)
                f.write(data)
        self.saved = []


def small(work, name, data):
    p = os.path.join(work, name)
    with open(p, 'wb') as f:
        f.write(data)
    return p


def status_cases(g, a, iso):
    data = os.path.join(a.work, 'csdata-status')
    if not os.path.isdir(data):
        run(['dotnet', a.cs, 'prepare', iso, data, '--keep'])
    game = os.path.join(data, 'recomp-game', 'GFZE01')
    record = os.path.join(data, 'recomp-game', 'prepared.json')

    def look(name):
        g.n += 1
        c, _, _ = run(a.c.split('|') + ['prepared', data])
        s, _, _ = run(['dotnet', a.cs, 'status', data])
        same = c.get('status') == s.get('status') and c.get('status_file') == s.get('status_file')
        print('%s %-34s %s | %s' % ('PASS' if same else 'FAIL', 'status: ' + name, s.get('state'), s.get('status')))
        if not same:
            g.failed.append('status: ' + name)
            print('      C : %s (%s)\n      C#: %s (%s)' % (c.get('status'), c.get('status_file'), s.get('status'), s.get('status_file')))
        sys.stdout.flush()

    def edit(path, offset, data_):
        with open(path, 'r+b') as f:
            f.seek(offset)
            old = f.read(len(data_))
            f.seek(offset)
            f.write(data_)
        return old

    look('as prepared')
    dol = os.path.join(game, 'sys', 'main.dol')
    old = edit(dol, 0x2000, b'\x12')
    look('a byte of main.dol')
    edit(dol, 0x2000, old)
    title = os.path.join(game, 'files', 'fze.title.rel')
    size = os.path.getsize(title)
    with open(title, 'rb') as f:
        body = f.read()
    with open(title, 'r+b') as f:
        f.truncate(size - 1)
    look('fze.title.rel cut short')
    with open(title, 'wb') as f:
        f.write(body)
    os.rename(title, title + '.away')
    look('fze.title.rel missing')
    os.rename(title + '.away', title)
    with open(record, 'rb') as f:
        text = f.read()
    with open(record, 'wb') as f:
        f.write(text.replace(b'"format": 2', b'"format": 1', 1))
    look('record of format 1')
    with open(record, 'wb') as f:
        f.write(text.replace(b'"content_sha256": "61', b'"content_sha256": "62', 1))
    look('record of another disc')
    with open(record, 'wb') as f:
        f.write(text[:len(text) // 2])
    look('record cut in half')
    with open(record, 'wb') as f:
        f.write(text)
    extra = os.path.join(game, 'files', 'zz-extra.bin')
    with open(extra, 'wb') as f:
        f.write(b'extra')
    look('an extra file')
    os.remove(extra)
    some = os.path.join(game, 'files', 'bg', 'bg_big.gma.lz')
    os.rename(some, some + '.away')
    look('an unpinned file missing')
    os.rename(some + '.away', some)
    with open(some, 'rb') as f:
        body = f.read()
    with open(some, 'r+b') as f:
        f.write(bytes(len(body)))
    look('an unpinned file emptied')
    with open(some, 'wb') as f:
        f.write(body)
    with open(record, 'wb') as f:
        f.write(text.replace(b'"ends": {', b'"ends": {\n  "zz-not-a-file": "x",', 1))
    look('record with an end not a number')
    with open(record, 'wb') as f:
        f.write(text)
    look('put back')
    shutil.rmtree(os.path.join(data, 'recomp-game'))
    os.rmdir(data)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--iso', required=True)
    ap.add_argument('--work', required=True)
    ap.add_argument('--c', required=True)
    ap.add_argument('--cs', required=True)
    ap.add_argument('--bundle')
    ap.add_argument('--only')
    a = ap.parse_args()
    os.makedirs(a.work, exist_ok=True)
    g = Gate(a)
    only = set(a.only.split(',')) if a.only else None

    def want(name):
        return only is None or any(name.startswith(o) for o in only)

    iso = a.iso
    with open(iso, 'rb') as f:
        head = f.read(0x40000)

    # ---- the real image, as it is ----
    if want('real'):
        g.compare('real image', iso)
    if want('real-bundle') and a.bundle:
        g.compare('real image, bundle words', iso, record_from_cs=True)

    # ---- the file's kind, on small files ----
    gc = bytearray(head[:0x440])
    kinds = {
        'rvz': b'RVZ\x01' + bytes(0x43C), 'wia': b'WIA\x01' + bytes(0x43C), 'gcz': b'\x01\xC0\x0B\xB1' + bytes(0x43C),
        'ciso': b'CISO' + bytes(0x43C), 'wbfs': b'WBFS' + bytes(0x43C), 'zip': b'PK\x03\x04' + bytes(100),
        'rar': b'Rar!' + bytes(100), '7z': b'\x37\x7A\xBC\xAF\x27\x1C' + bytes(100),
        'wii': bytes(0x18) + b'\x5D\x1C\x9E\xA3' + bytes(0x424), 'nkit': bytes(gc[:0x200]) + b'NKIT' + bytes(gc[0x204:]),
        'random': os.urandom(0x440), 'empty': b'', 'three bytes': b'RVZ',
        'header cut (0x300)': bytes(gc[:0x300]), 'header only': bytes(gc), 'to 0x2450 (loader)': head[:0x2450],
        'to 0x10000 (before main.dol)': head[:0x10000], 'to 0x20000 (in main.dol)': head[:0x20000],
    }
    for name, data in kinds.items():
        if want(name):
            g.compare(name, small(a.work, 'kind-' + name.split()[0] + '.bin', data))
    if want('missing'):
        g.compare('missing file', os.path.join(a.work, 'no such image.iso'))
    if want('folder'):
        g.compare('a folder', a.work)

    # ---- changed copies of the image ----
    work = os.path.join(a.work, 'work.iso')
    if not os.path.exists(work) or os.path.getsize(work) != os.path.getsize(iso):
        shutil.copyfile(iso, work)
    at, entries, names = fst(work)
    by_path = {e[5]: e for e in entries}
    p = Patch(work)

    def case(name, changes, record_from_cs=False):
        if not want(name):
            return
        for offset, data in changes:
            p.put(offset, data)
        try:
            g.compare(name, work, record_from_cs)
        finally:
            p.back()

    def flip(offset):
        with open(work, 'rb') as f:
            f.seek(offset)
            return (offset, bytes([f.read(1)[0] ^ 0xFF]))

    def entry_at(path):
        return at + by_path[path][0] * 12

    def name_at(path):
        return at + names + by_path[path][2]

    case('game id GFZP01 (Europe)', [(3, b'P')])
    case('game id GFZJ01 (Japan)', [(3, b'J')])
    case('game id GFZX01 (no region)', [(3, b'X')])
    case('game id GXXE01 (another game)', [(1, b'XX')])
    case('disc 2', [(6, b'\x01')])
    case('revision 1', [(7, b'\x01')])
    case('title changed, other id', [(1, b'XX'), (0x20, b'  Some Other Game  \0')])
    case('byte in boot.bin (title)', [(0x30, b'\xFF')])
    case('header layout word (taken)', [(0x43C, b'\x12\x34\x56\x78')])
    case('byte in bi2.bin', [(0x440 + 0x100, b'\x5A')])
    case('byte in apploader', [(0x2440 + 0x100, b'\x5A')])
    dol = struct.unpack('>I', head[0x420:0x424])[0]
    case('byte in main.dol', [(dol + 0x1000, b'\x5A')])
    t = by_path['fze.title.rel']
    case('byte in a pinned file (title.rel)', [flip(t[3] + 100)])
    t = by_path['enemy_line/line__.bin']
    case('byte in line__.bin', [flip(t[3] + t[4] - 1)])
    case('renamed pinned file (fze.titlf.rel)', [(name_at('fze.title.rel') + len('fze.titl'), b'f')])
    # an unpinned file: the largest one not named by a pin
    pinned = {'enemy_line/line__.bin'} | {e[5] for e in entries if e[5].startswith('fze.') and e[5].endswith('.rel')}
    files = [e for e in entries if not e[1] and e[5] not in pinned]
    big = max(files, key=lambda e: e[4])
    other = files[len(files) // 2]
    case('renamed file (%s)' % other[5].split('/')[-1], [(name_at(other[5]), b'Q' if other[5].split('/')[-1][0] != 'Q' else b'R')])
    case('file name with a colon', [(name_at(other[5]), b':')])
    case('file name with a byte past 0x7F', [(name_at(other[5]), b'\xE9')])
    # a name equal to its neighbour's but for case: the table names it twice
    def parent(e):
        return e[5].rsplit('/', 1)[0] if '/' in e[5] else ''
    groups = {}
    for e in files:
        groups.setdefault((parent(e), len(e[5])), []).append(e)
    pair = next((g2[:2] for g2 in groups.values() if len(g2) > 1 and g2[0][5] != g2[0][5].upper()), None)
    if pair:
        leaf = pair[0][5].split('/')[-1].upper().encode()
        case('two names equal but for case', [(name_at(pair[1][5]), leaf)])
    # a rebuilt image: a file moved into the filler between two others, its entry pointing there (the same files)
    placed = sorted((e for e in entries if not e[1]), key=lambda e: e[3])
    gaps = [(x[3] + x[4], y[3] - (x[3] + x[4])) for x, y in zip(placed, placed[1:])]
    gap = max(gaps, key=lambda g2: g2[1])
    moved = next((e for e in sorted(files, key=lambda e: -e[4]) if 0 < e[4] <= gap[1] - 64), None)
    if moved:
        with open(work, 'rb') as f:
            f.seek(moved[3])
            body = f.read(moved[4])
        place = gap[0] + 32
        case('a file moved (a rebuilt image), %d bytes' % moved[4],
             [(place, body), (entry_at(moved[5]) + 4, struct.pack('>I', place)), (moved[3], bytes(len(body)))])
    case('table size past 4 MiB', [(0x428, struct.pack('>I', 5 << 20))])
    case('table size past 24 MiB', [(0x428, struct.pack('>I', 25 << 20))])
    case('table entry count 0', [(at + 8, b'\0\0\0\0')])
    case('file past the image end', [(entry_at(other[5]) + 4, struct.pack('>I', 0x7FFF0000))])
    case('folder with a bad end', [(at + 8 + 12 * min(e[0] for e in entries if e[1]), struct.pack('>I', 1))])
    case('byte in an unpinned file (%s)' % big[5].split('/')[-1], [flip(big[3] + big[4] // 2)])
    # last: the copy cut short
    if want('cut short (1.2 GB)'):
        with open(work, 'r+b') as f:
            f.truncate(1_200_000_000)
        g.compare('cut short (1.2 GB)', work)
    if want('cut inside the table'):
        with open(work, 'r+b') as f:
            f.truncate(at + 0x100)
        g.compare('cut inside the table', work)
    # ---- a prepared folder's cheap status (DiscPrep.Status against disc_prepared_status), on a C# preparation ----
    if want('status'):
        status_cases(g, a, iso)
    print('%d cases, %d failed%s' % (g.n, len(g.failed), (': ' + ', '.join(g.failed)) if g.failed else ''))
    return 1 if g.failed else 0


sys.exit(main())
