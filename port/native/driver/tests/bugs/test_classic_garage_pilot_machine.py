# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Classic's GARAGE registers a pilot-exclusive machine (a player's report on 0.7.52: "registering a pilot exclusive
machine in classic causes a crash"). CUSTOMIZE, GARAGE, a slot, the pilots' machines, one chosen, its save to the card
YES: at the A that closes the save's message the program stopped (a read of the guest address 0x805CFA18 as a host
pointer in customize.rel's fn_3_AF8, which the card save's end, fn_3_39F0, calls with the Garage's word as a u32; fixed by
the site row of fn_3_39F0 in port/native/portable/site-overrides-modules.tsv). The same end follows every Garage save
that leaves a callback (fn_3_B30, fn_3_B68 too).

One game, Classic (--original-game) from a throwaway save (a new player's card: no Garage Data yet, so the GARAGE first
asks to make it: YES), walked by pad as a player. The original game has no tree: the mode lines say where it is
(classic.py) and the card's writes are the program's own log lines (app_card.c "card: fzc.dat written"). Checks:
  - the Garage Data is written twice (made, then the machine registered)
  - after the A that closes the save's message the game runs on and comes back to the Garage's slots
  - no fault in the log since that A
  port/native/driver/drive run port/native/driver/tests/bugs/test_classic_garage_pilot_machine.py --exe OUT"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from classic_shop_lib import log_from, log_size, say, start_at_title, to_customize, until_mode  # noqa: E402

ENV = {'AURORA_TEST_LOCKSTEP': '1'}
START = {'env': ENV, 'args': ['--original-game'], 'frames': 6000}
GARAGE, SLOTS, PILOTS, CARD = (5, 94), (5, 95), (5, 96), (5, 93)   # (the original game's mode.sub)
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


def test_classic_garage_pilot_machine(game):
    start_at_title(game)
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
    game.shot('slot-empty')
    press(game, 'a', after=90)                             # the slot: its two ways to register
    press(game, 'dright')
    press(game, 'a', after=0)                              # register a pilot-exclusive machine
    assert until_mode(game, PILOTS, 600), 'the pilots\' machines never came'
    game.advance(90)
    game.shot('pilot-machines')
    press(game, 'a', after=0)                              # the first machine
    assert until_mode(game, CARD, 600), 'the card\'s question never came'
    game.advance(150)                                      # save over the Garage Data? (NO chosen)
    at = log_size(game)
    press(game, 'dleft')
    press(game, 'a', after=0)                              # YES
    assert until_log(game, at, WRITTEN), 'the registered machine was never saved'
    game.advance(120)
    game.shot('saved')
    say(game, 'saved')
    at = log_size(game)
    press(game, 'a', after=0)                              # the message's A: the save's end calls the Garage's callback
    assert until_mode(game, SLOTS, 600), 'the Garage\'s slots never came back after the save'
    game.advance(120)
    game.shot('registered')
    say(game, 'registered')
    tail = log_from(game, at)
    bad = [x for x in tail.split('\n') if 'sim: fault' in x or 'memory fault' in x or x.startswith('crash:')]
    assert not bad, 'a fault after the save: ' + ' | '.join(bad)
