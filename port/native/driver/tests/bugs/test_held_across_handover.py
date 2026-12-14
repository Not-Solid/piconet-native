# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A key or button held when control passes from one layer to another is not a press in the new layer until it is let
go once (a player's report on 0.7.53: "when hitting the bottom right Drive button while on the main menu screen ... and
then when you hit ESC to back out of that mode, there's a high likelihood it will autoenter one of the left highlighted
options ... if you press ESC while holding SPACE"). The drive's window keys were cut to its one key (Esc as START)
before the pad's owner followed them (app_padowner.c po_menu_frame), so Space, held all through the drive, was a fresh
press of the main page's A as the flight landed: PRACTICE opened by itself. The owner now follows every hold on the
keys and buttons as held, whatever a frame lets through.

Each test one game, a player's start (lockstep), the main page:
  - the report's case: Drive (its chip, the pointer), Space held (the accelerator), Esc, Space let go: the main page
    stays, nothing opens
  - the pad: X (the drive), A held, START (back), A let go: the main page stays; A pressed again opens PRACTICE at once
    (a press after the hand-over acts in the frame it comes, no delay added)
  port/native/driver/drive run port/native/driver/tests/bugs/test_held_across_handover.py --exe OUT"""

START = {'env': {'AURORA_TEST_LOCKSTEP': '1'}}


def stays_main(game, frames=180, step=15):
    """the main page stays for FRAMES frames (no page change under way): the pages seen otherwise"""
    seen = []
    for _ in range(frames // step):
        game.advance(step)
        t = game.tree()
        seen.append((t.page, t.changing))
    return [s for s in seen if s != ('main', False)]


def land_main(game, most=600):
    """the flight back from the drive done: the main page, no change under way"""
    game.wait(page='main', frames=most)


def test_esc_with_space_held(game):
    game.wait(page='main')
    game.find(id='main/drive').click()
    game.wait(page='drive', frames=600)
    game.key('Space', down=True)                     # the accelerator, held
    game.advance(90)
    game.shot('driving-space-held')
    game.key('Escape')                               # back to the main page, Space still held
    land_main(game)
    game.shot('main-space-still-held')
    bad = stays_main(game)
    game.key('Space', down=False)
    bad += stays_main(game, 90)
    game.shot('main-space-let-go')
    assert not bad, f'the main page did not stay after Esc with Space held (a held key acted as a press): {bad[:6]}'


def test_pad_start_with_a_held(game):
    pad = game.pad()
    game.wait(page='main')
    pad.press('x')                                   # the drive
    game.wait(page='drive', frames=600)
    pad.hold('a')                                    # the accelerator, held
    game.advance(90)
    pad.press('start')                               # back to the main page, A still held
    land_main(game)
    bad = stays_main(game)
    pad.release('a')
    bad += stays_main(game, 60)
    assert not bad, f'the main page did not stay after START with A held (a held button acted as a press): {bad[:6]}'
    f0 = game.state()['frame']
    pad.press('a', frames=2)                         # a fresh press: PRACTICE (the focused row) at once
    t = game.tree()
    f1 = game.state()['frame']
    assert t.page == 'practice', f'a fresh A after the hand-over did not act in the frames it was held ({f0}-{f1}): page {t.page}'
    print(f'a fresh A: PRACTICE asked within {f1 - f0} frames of the press', flush=True)
