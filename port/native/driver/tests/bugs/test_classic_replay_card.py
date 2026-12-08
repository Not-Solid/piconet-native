# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Classic's REPLAY lists a replay file of the card (a player's crash on 0.7.1 to 0.7.34: SELECT MODE's REPLAY with a saved replay
on the card stopped the program, "sim: memory fault (a write) at guest address 0x81860000").

The card task's file list (memcard.c fn_1_B22AC, kinds 2, 4 and 5: ghosts, emblems, replays) copies each matching name's middle
with strncpy(entry, name + 3, end - (name + 3)). The size is the unit's 32-bit word; the host's strncpy reads a 64-bit size_t,
and the compiler left the name pointer's high half in the register's upper half (0x100000015 for 21): a 4 GiB zero fill
through the arena. The fix: every tree unit's sized memory and string call goes through a function that takes the 32-bit word
and hands it on zero-extended (portable.h PORTABLE_LIBC_SIZED, memory_rule.c).

One game, Classic (--original-game) from a throwaway data box whose Saves folder holds one replay-kind file this test makes:
the card's directory entry (the public GCI layout: game GFZE, maker 8P, the name, one block) and a block of zeros. The list
reads only the directory, so its name is all the fault needs; what the game then says of the file's contents is its own.
Walked by pad: START at the title, SELECT MODE, REPLAY, A three times (the card, the list, a file), then 900 frames.
Checks: the game is alive at the end (a fault ends the run: the driver's link drops), no memory fault in the log, the original
game is in its REPLAY modes (12.x), and the card's list found at least two files, the save and this replay (APP_CARD_LOG=1's
CARDGetStatus lines).
  port/native/driver/drive run port/native/driver/tests/bugs/test_classic_replay_card.py --exe OUT"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from classic_shop_lib import log_from, log_size, say, start_at_title, until_mode  # noqa: E402

NAME = 'fzr' + '00008000' + 'c1test0000000' + '.dat'   # (the kind's start, the 8 hex digits it reads as a size, a .dat end)


def replay_gci(name):
    """the card file as a .gci: the 0x40-byte directory entry, then one 8 KiB block of zeros"""
    e = bytearray(0x40)
    e[0:4], e[4:6], e[6] = b'GFZE', b'8P', 0xFF
    e[8:8 + len(name)] = name.encode('ascii')
    struct.pack_into('>I', e, 0x2C, 0xFFFFFFFF)   # (no icon, no banner)
    e[0x34] = 0x04                                # (permission: public)
    struct.pack_into('>HH', e, 0x36, 5, 1)        # (first block, one block)
    struct.pack_into('>H', e, 0x3A, 0xFFFF)
    struct.pack_into('>I', e, 0x3C, 0)            # (the comment at the data's start: empty)
    return bytes(e) + bytes(0x2000)


START = {'env': {'AURORA_TEST_LOCKSTEP': '1', 'APP_CARD_LOG': '1'}, 'args': ['--original-game'], 'frames': 3000,
         'doc_files': {f'Piconet/Saves/8P-GFZE-{NAME}.gci': replay_gci(NAME)}}


def test_classic_replay_card(game):
    at = log_size(game)
    start_at_title(game)
    assert until_mode(game, (1, 14), 1500), 'SELECT MODE never came'
    game.advance(90)
    pad = game.pad()
    for b in ('ddown', 'dright', 'dright', 'a'):   # (GRAND PRIX focused: REPLAY is the middle row's third)
        pad.press(b, frames=4)
        game.advance(12 if b != 'a' else 60)
    game.advance(240)
    say(game, 'replay')
    for _ in range(3):
        pad.press('a', frames=4)
        game.advance(200)
        say(game, 'replay a')
    for _ in range(6):
        game.advance(150)
    c = game.classic()
    say(game, 'end')
    log = log_from(game, at)
    found = sum(1 for x in log.splitlines() if 'card: CARDGetStatus(0) -> 0' in x)
    opened = [x.split('card: ', 1)[1] for x in log.splitlines() if 'card: CARDOpen ' in x]
    print(f'card: statuses found {found}; opened {opened}', flush=True)
    assert 'memory fault' not in log, 'the sim stopped on a memory fault'
    assert c.get('mode') == 12, f'not in the original game\'s REPLAY modes at the end: {c}'
    assert found >= 2, f'the card listed fewer than two files (the save and this replay): {found}'
