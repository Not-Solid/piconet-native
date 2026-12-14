# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A pad's first press right after it is plugged in counts (p351: in a spectated race's Full view the driver's
GameCube-type pad was plugged and R pressed at once, and the racer followed stayed). The input module's device list
(app_input.c update_devices) followed SDL's only every 30 fields while a pad was plugged: a press made in the half
second after a plug, before the list had the new pad, was lost. Now the list follows SDL's every field.
On the main page, with a pad already plugged (the list was then refreshed every 30 fields only), a GameCube-type pad is
plugged at several phases of those 30 fields and its D-pad pressed at once (Down, Up, Down): the focus must move each time.
  port/native/driver/drive run port/native/driver/tests/bugs/test_pad_first_press.py --exe OUT"""

PHASES = (1, 11, 21)   # (the field's place in the old 30: each press ends before the next multiple of 30)


def focused(game):
    return [n.get('id') for n in game.tree().get('nodes') or [] if 'focused' in (n.get('is') or [])]


def to_phase(game, phase):
    """frames pass until the game's frame stands at PHASE of 30"""
    frame = game.state()['frame']
    game.advance((phase - frame) % 30 or 30)
    return game.state()['frame']


def test_first_press_after_plug(game):
    game.wait(page='main')
    xbox = game.pad(2)
    xbox.plug('xbox')        # (a pad plugged before: the old list's every-30-fields refresh)
    game.advance(10)
    game.key('Down')         # (a focus on the page)
    game.advance(10)
    for i, phase in enumerate(PHASES):
        gc = game.pad(1)
        at = to_phase(game, phase)
        before = focused(game)
        gc.plug('gamecube')
        gc.press('ddown' if i % 2 == 0 else 'dup')   # (down, up, down: never past the page's last row)
        game.advance(2)
        after = focused(game)
        print(f'plugged at frame {at} (phase {at % 30} of 30): focus {before} -> {after}', flush=True)
        assert after != before, (f'a GameCube-type pad plugged at frame {at} (phase {at % 30} of 30), D-pad pressed at '
                                 f'once: the focus stayed {before}')
        gc.unplug()
        game.advance(10)
