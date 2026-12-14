# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Classic's F-ZERO SHOP walked by pad (the bug tests of the shop's pages): a PNG reader (the driver's shots, standard library
only), the game's mode lines, the log since a point, and the walks START, CUSTOMIZE (and F-ZERO SHOP)"""
import re
import struct
import zlib

SHOP, MACHINES, PARTS = (5, 110), (5, 109), (5, 103)   # (the original game's mode.sub: the shop's menu, its machine and parts pages)
HELD = re.compile(r'THE HELD CHECK \(render1-vk171\) ([^:]*): (PASS|FAILURE): .*?rows dropped for a model not held (\d+)')


def read_png(path):
    """(width, height, rows of RGB bytes) of an 8-bit RGB or RGBA PNG (the driver's shots), standard library only"""
    with open(path, 'rb') as f:
        data = f.read()
    assert data[:8] == b'\x89PNG\r\n\x1a\n', f'{path}: not a PNG'
    at, idat, w = 8, b'', 0
    while at < len(data):
        n, kind = struct.unpack('>I4s', data[at:at + 8])
        body = data[at + 8:at + 8 + n]
        if kind == b'IHDR':
            w, h, depth, ctype = struct.unpack('>IIBB', body[:10])
            assert depth == 8 and ctype in (2, 6), f'{path}: a PNG of depth {depth} type {ctype}'
            bpp = 3 if ctype == 2 else 4
        elif kind == b'IDAT':
            idat += body
        at += 12 + n
    raw, stride = zlib.decompress(idat), w * bpp
    rows, prev = [], bytearray(stride)
    for y in range(h):
        ft, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b, c = prev[i], prev[i - bpp] if i >= bpp else 0
            if ft == 1:
                line[i] = (line[i] + a) & 255
            elif ft == 2:
                line[i] = (line[i] + b) & 255
            elif ft == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif ft == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(bytes(line) if bpp == 3 else bytes(v for k, v in enumerate(line) if k % 4 != 3))
        prev = line
    return w, h, rows


def say(game, what):
    c = game.classic()
    print(f'classic {what}: frame {game.state()["frame"]}, mode {c.get("mode")}.{c.get("sub")}', flush=True)


def until_mode(game, ms, most, step=30):
    for _ in range(most // step):
        c = game.classic()
        if (c.get('mode'), c.get('sub')) == ms:
            return True
        game.advance(step)
    return False


def log_from(game, at):
    with open(game.trace.log_path, 'rb') as f:
        f.seek(at)
        return f.read().decode('utf-8', 'replace').replace('\r', '')


def log_size(game):
    with open(game.trace.log_path, 'rb') as f:
        return f.seek(0, 2)


def start_at_title(game):
    """the title: START once its own wait is over"""
    for _ in range(40):
        if (game.classic().get('mode')) == 10 and game.state()['frame'] >= 580:
            break
        game.advance(30)
    game.pad().press('start', frames=6)


def to_customize(game):
    """SELECT MODE, CUSTOMIZE (two down from GRAND PRIX): its menu stands with GARAGE chosen"""
    pad = game.pad()
    assert until_mode(game, (1, 14), 1500), 'SELECT MODE never came'
    game.advance(60)
    for b in ('ddown', 'ddown', 'a'):
        pad.press(b, frames=6)
        game.advance(40)
    assert until_mode(game, (5, 92), 600), 'CUSTOMIZE never came'
    game.advance(60)


def to_shop(game):
    """SELECT MODE, CUSTOMIZE, F-ZERO SHOP (two right)"""
    pad = game.pad()
    to_customize(game)
    for b in ('dright', 'dright', 'a'):
        pad.press(b, frames=6)
        game.advance(40)
    assert until_mode(game, SHOP, 600), 'the F-ZERO SHOP never came'
    game.advance(120)
    say(game, 'shop')


def held_lines(game, at, most=25):
    """THE HELD CHECK's lines since log offset `at`: until one comes (every second while anything is dropped, else every 600
    frames), at most `most` x 30 frames"""
    lines = []
    for _ in range(most):
        lines = HELD.findall(log_from(game, at))
        if lines:
            break
        game.advance(30)
    print(f'held check: {lines}', flush=True)
    return lines




GARAGE, SLOTS, PILOTS, CARD = (5, 94), (5, 95), (5, 96), (5, 93)   # (the Garage's pages: its menu, the slots, the pilots' machines, the card's question)
WRITTEN = 'card: fzc.dat written'


def press(game, button, after=40):
    game.pad().press(button, frames=6)
    if after:
        game.advance(after)


def until_log(game, at, words, most=900, step=30):
    for _ in range(most // step):
        if words in log_from(game, at):
            return True
        game.advance(step)
    return False


def faults(game, at):
    """the stop and fault lines of the log since `at` (a fault, a stop of the sim's own, the crash's line)"""
    return [x for x in log_from(game, at).split('\n')
            if 'sim: fault' in x or 'memory fault' in x or 'MEMORY RULE BROKEN' in x or 'MISSING, stopping' in x
            or x.startswith('crash:')]


def to_garage_slots(game):
    """CUSTOMIZE, GARAGE on a new player's card (the Garage Data made: YES, the message's A): its slots stand"""
    to_customize(game)
    press(game, 'a', after=0)                              # GARAGE (chosen when CUSTOMIZE opens)
    assert until_mode(game, GARAGE, 600), 'the GARAGE never came'
    game.advance(150)                                      # the card's check, then its question: make the Garage Data
    at = log_size(game)
    press(game, 'a', after=0)                              # YES (chosen)
    assert until_log(game, at, WRITTEN), 'the Garage Data was never made on the card'
    game.advance(90)
    press(game, 'a', after=0)                              # the message's A
    assert until_mode(game, SLOTS, 600), 'the Garage\'s slots never came'
    game.advance(90)


def register_pilot_machine(game):
    """from the Garage's slots: the first slot, Register a Pilot-Exclusive Machine, the first machine, saved (YES), the
    save's message closed: the slots again with that machine in the first slot (the game's own way to fill a slot)"""
    press(game, 'a', after=90)                             # the slot: its two ways to register
    press(game, 'dright')
    press(game, 'a', after=0)                              # register a pilot-exclusive machine
    assert until_mode(game, PILOTS, 600), 'the pilots\' machines never came'
    game.advance(90)
    press(game, 'a', after=0)                              # the first machine
    assert until_mode(game, CARD, 600), 'the card\'s question never came'
    game.advance(150)                                      # save over the Garage Data? (NO chosen)
    at = log_size(game)
    press(game, 'dleft')
    press(game, 'a', after=0)                              # YES
    assert until_log(game, at, WRITTEN), 'the registered machine was never saved'
    game.advance(120)
    press(game, 'a', after=0)                              # the save's message's A
    assert until_mode(game, SLOTS, 600), 'the Garage\'s slots never came back after the save'
    game.advance(120)
