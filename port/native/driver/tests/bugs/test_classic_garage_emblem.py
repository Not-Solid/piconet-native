# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Classic's GARAGE: Attach Emblem on a registered machine (a player's report on 0.7.53: "'attach emblem' in
Classic/Customize/Garage/Vehicle Select crashes the game with no error tab pop up"). The paste editor's start
(customize.rel fn_3_11FF0) reads the disc's sample and pilot emblem files by a table of names, one a language; that
table had no place in the arena and was linked to a data stub, which on Windows reads the process's own memory: the
player's run passed fn_1_45730 0x00380030 as the name and the memory rule stopped the program; elsewhere the name read
as nothing and every SAMPLE showed NO DATA. The tables are placed (port/native/portable/global-places.tsv); a stop of
the sim's own now ends as a fault does (sim_arena.c: the crash's line, dump and message).

One game a test, Classic (--original-game) from a new player's card, walked by pad as a player; the machine to attach
to is made by the game's own way: GARAGE (its Garage Data made), the first slot, Register a Pilot-Exclusive Machine,
the first, saved (classic_shop_lib.register_pilot_machine). The original game has no tree: the mode lines say where it
is (classic.py), the card's writes are the program's log lines (app_card.c), the pictures are looked at by the test
(SAMPLE's first card: the gold emblem's warm colours, not the plate's navy and NO DATA).
  - attach: Attach Emblem, the first place, the first sample, A held (pasted), B, Y (Save), YES, the card's YES: the card written, the
    game runs on, no stop or fault since the A on Attach Emblem
  - peel off: as attach, the place's emblem, X (Peel off), YES, Y (Save), YES, the card's YES: written, no fault
  - clear registration: the registered machine's Clear Registration, YES, the card's YES: written, the slot empty again, no fault
  port/native/driver/drive run port/native/driver/tests/bugs/test_classic_garage_emblem.py --exe OUT"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from classic_shop_lib import (SLOTS, WRITTEN, faults, log_from, log_size, press, read_png, register_pilot_machine, say,  # noqa: E402
                              start_at_title, to_garage_slots, until_log, until_mode)

START = {'env': {'AURORA_TEST_LOCKSTEP': '1'}, 'args': ['--original-game'], 'frames': 12000}
PASTE = (5, 104)   # (the original game's mode.sub: Attach Emblem's pages)


def emblem_drawn(path):
    """SAMPLE's first card (the select row's left end, 0.175-0.24 across, 0.70-0.80 down): the share of its pixels in
    warm colours (red over blue by 30 or more). The disc's first sample is a gold emblem (0.25 measured); the card's
    plate is navy and NO DATA white (0.00 measured on 0.7.53)"""
    w, h, rows = read_png(path)
    n = hit = 0
    for y in range(int(h * 0.70), int(h * 0.80), 4):
        r = rows[y]
        for x in range(int(w * 0.175), int(w * 0.24), 4):
            n += 1
            hit += r[3 * x] > r[3 * x + 2] + 30
    return hit / max(n, 1)


def to_attach(game, name):
    """the registered machine's slot, Attach Emblem (focused when its four ways open): its page, SAMPLE's row looked at"""
    press(game, 'a', after=90)                               # the slot: Change Parts, Change Color (shut), Attach Emblem, Clear
    at = log_size(game)
    press(game, 'a', after=0)                                # Attach Emblem
    assert until_mode(game, PASTE, 600), 'Attach Emblem\'s page never came'
    game.advance(180)
    assert not faults(game, at), 'a stop or fault at Attach Emblem: ' + ' | '.join(faults(game, at))
    shot = game.shot(name)
    share = emblem_drawn(shot) if shot else -1
    print(f'{name}: SAMPLE\'s first card: {share:.2f} of its pixels warm', flush=True)
    assert share > 0.10, f'SAMPLE\'s first card shows no emblem ({share:.2f}): the disc\'s samples were not read'
    return at


def save_yes(game, what):
    """Y (Save) on the place row; its question (NO chosen): Left, A (YES); the card's question, save over the Garage Data
    (NO chosen): Left, A (YES): the card written"""
    at = log_size(game)
    press(game, 'y', after=120)
    game.shot(what.replace(' ', '-') + '-asked')
    press(game, 'dleft', after=30)
    press(game, 'a', after=150)
    game.shot(what.replace(' ', '-') + '-card')                # the card's question: save over the Garage Data? (NO)
    press(game, 'dleft', after=30)
    press(game, 'a', after=0)                                  # YES
    ok = until_log(game, at, WRITTEN)
    game.shot(what.replace(' ', '-') + '-after')
    print(what + ': ' + ' | '.join(x for x in log_from(game, at).split('\n') if 'card' in x), flush=True)
    assert ok, f'{what}: the emblem was never saved'
    game.advance(150)
    say(game, what)


def attach_first_sample(game):
    press(game, 'a', after=90)                               # the first place (NEW DATA)
    press(game, 'a', after=150)                              # the sample focused: the paste editor
    game.pad().hold('a')
    game.advance(30)
    game.pad().release()
    game.advance(60)                                         # pasted
    press(game, 'b', after=90)                               # back to the places: the pasted emblem in the first


def test_attach_emblem(game):
    start_at_title(game)
    to_garage_slots(game)
    register_pilot_machine(game)
    at = to_attach(game, 'attach-page')
    attach_first_sample(game)
    game.shot('attach-pasted')
    save_yes(game, 'attach saved')
    game.shot('attach-saved')
    press(game, 'a', after=150)                              # the save's message closed
    say(game, 'attach done')
    game.shot('attach-done')
    assert not faults(game, at), 'a stop or fault after Attach Emblem: ' + ' | '.join(faults(game, at))


def test_peel_off_emblem(game):
    start_at_title(game)
    to_garage_slots(game)
    register_pilot_machine(game)
    at = to_attach(game, 'peel-page')
    attach_first_sample(game)
    save_yes(game, 'peel: attached')
    press(game, 'a', after=150)
    game.shot('peel-attached')
    press(game, 'x', after=90)                               # Peel off (the first place's emblem): Remove Emblem? (NO)
    press(game, 'dleft', after=30)
    press(game, 'a', after=90)                               # YES
    game.shot('peel-peeled')
    save_yes(game, 'peel saved')
    press(game, 'a', after=150)
    game.shot('peel-done')
    assert not faults(game, at), 'a stop or fault after Peel off: ' + ' | '.join(faults(game, at))


def test_clear_registration(game):
    start_at_title(game)
    to_garage_slots(game)
    register_pilot_machine(game)
    press(game, 'a', after=90)                               # the slot's four ways (Attach Emblem focused)
    press(game, 'dright', after=40)                          # Clear Registration
    game.shot('clear-chosen')
    at = log_size(game)
    press(game, 'a', after=150)                              # its question (NO chosen)
    press(game, 'dleft', after=30)
    press(game, 'a', after=150)                              # YES
    game.shot('clear-card')                                  # the card's question: save over the Garage Data? (NO)
    press(game, 'dleft', after=30)
    press(game, 'a', after=0)                                # YES
    ok = until_log(game, at, WRITTEN)
    game.shot('clear-after')
    assert ok, 'the cleared registration was never saved'
    game.advance(150)
    game.shot('clear-saved')
    press(game, 'a', after=0)                                # the save's message closed
    assert until_mode(game, SLOTS, 600), 'the Garage\'s slots never came back after clearing'
    game.advance(120)
    game.shot('clear-done')
    say(game, 'cleared')
    assert not faults(game, at), 'a stop or fault after Clear Registration: ' + ' | '.join(faults(game, at))
