# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The game's own controller options (Options > CONTROLLERS, a GameCube controller's port, "Set up in the game";
app/app_gameopts.c): the visit opened with a virtual GameCube-type pad, the game's menu drawn and worked with the pad, a
button setting and the stick's calibration changed and saved through the game's own save screens into the player's
record, B back to our CONTROLLERS page over the menu's race.
The row shows only for a GameCube controller (menu_ctl.c P_GC): the driver's virtual pad of the GameCube type (an SDL
GameCube pad: its west button is the game's B, so `x` here is B; the game's A, Y, D-pad and stick as labelled).
What only the drawn menu gives: the state's `game_options.game_2d` (the game's 2D, every item and text of its menus,
drawn this frame: the HUD's one answer, app/app_hud.c) and the pictures. Before the fix (render1-vk144 to 0.7.3) the
answer was asked only where a race draws, the game's Options kept the menu's "hidden" and the screen was the game's
backdrop alone (the owner, 2026-12-01).
  port/native/driver/drive run port/native/driver/tests/tree/test_game_options.py --exe OUT"""
import os

from piconet_driver import expect

PEAK = 64   # (the game's cursor bar pulses, 64 frames a cycle, brightest at a move: a picture at a multiple of it shows it)
RECORD = os.path.join('docs', 'Piconet', 'Saves', '8P-GFZE-f_zero.dat.gci')   # the player's record (menu_progress.c)


def open_visit(game):
    """our Options > CONTROLLERS > PORT 1 (a GameCube-type pad) > Set up in the game, until the game's controller menu
    (sub-mode 0x4D) stands, drawn"""
    game.wait(page='main')
    gc = game.pad(1)
    gc.plug('gamecube')
    game.row('OPTIONS').press()
    game.wait(page='options')
    game.find(id='options/tabs/controllers').click()
    game.find(id='options/controllers/port1').press()
    visit(game)
    return gc


def visit(game):
    """the row Set up in the game, from our CONTROLLERS page on the port: the game's controller menu stands, drawn"""
    game.find(id='options/controllers/game_controller').press()
    game.wait(state=[('game_options.state', '==', 'open'), ('game_options.sub', '==', 0x4D)], frames=900)
    game.wait(state=('game_options.game_2d', '==', True), frames=10)


def step(game, gc, button, frames, sub=None):
    gc.press(button)
    if frames:
        game.advance(frames)
    if sub is not None:
        game.wait(state=('game_options.sub', '==', sub), frames=300)


def back_out(game, gc):
    """B in the game's controller menu: the game leaves its Options, the demo's race comes back, our CONTROLLERS page on
    the row"""
    game.wait(state=('game_options.sub', '==', 0x4D), frames=300)
    gc.press('x')                                         # (the game's B)
    game.wait(page='options', frames=1200)
    expect(game.find(id='options/controllers/game_controller')).focused()
    st = game.state()
    assert 'game_options' not in st, st.get('game_options')
    game.wait(state=('race.demo', '==', True), frames=900)


def saved(game):
    """YES to a screen's "Save changes?": the card's messages (the screen's own sub-mode, many frames), the game's save
    screen (0x4C), its controller menu again"""
    game.wait(state=('game_options.sub', '==', 0x4C), frames=1200)
    game.wait(state=('game_options.sub', '==', 0x4D), frames=600)


def record(game):
    p = os.path.join(game.sandbox.path, RECORD)
    with open(p, 'rb') as f:
        return f.read()


def test_menu_drawn_and_back(game):
    gc = open_visit(game)
    game.advance(PEAK)
    game.shot('controller-menu')                          # Change Controller Settings: Calibration, Customize, Rumble
    assert game.state()['game_options']['game_2d'] is True
    step(game, gc, 'ddown', PEAK)
    game.shot('cursor-on-customize')
    back_out(game, gc)
    game.shot('back-on-controllers')


def test_settings_saved(game):
    gc = open_visit(game)
    # Customize, this controller: Accelerate (the fifth row) from the A Button to the B Button, OK, finish: Save changes?
    # YES. Its question is drawn only since native/gcopt-1 placed fzgx_pool_dirty (portable/global-places.tsv): before,
    # the screen said "Please wait a moment..." over nothing while the game waited for YES or NO (the picture
    # save-changes shows the question)
    step(game, gc, 'ddown', 20)
    step(game, gc, 'a', 60, sub=0x52)
    step(game, gc, 'a', 60)
    for _ in range(4):
        step(game, gc, 'ddown', 20)
    step(game, gc, 'a', 30)
    step(game, gc, 'dright', 30)
    step(game, gc, 'a', 30)
    game.shot('accelerate-on-b')
    step(game, gc, 'x', 40)                               # Is this OK? (YES)
    step(game, gc, 'a', 60)
    step(game, gc, 'x', 40)                               # B: finish: Save changes? (YES)
    game.shot('save-changes')
    step(game, gc, 'a', 1)
    saved(game)
    first = record(game)
    # Calibration, this controller: the stick round its gate, OK: YES, B: Save changes? YES
    step(game, gc, 'dup', 20)
    step(game, gc, 'a', 60, sub=0x50)
    step(game, gc, 'a', 60)
    for x, y in [(1, 0), (.7, .7), (0, 1), (-.7, .7), (-1, 0), (-.7, -.7), (0, -1), (.7, -.7), (1, 0)]:
        gc.stick(x, y)
        game.advance(12)
    game.shot('calibrated')
    gc.stick_centre()
    game.advance(20)
    step(game, gc, 'a', 40)                               # Is this OK?
    step(game, gc, 'a', 60)                               # YES
    step(game, gc, 'x', 40)                               # B: finish: Save changes? (YES)
    step(game, gc, 'a', 1)
    saved(game)
    second = record(game)
    assert first != second, 'the calibration saved nothing new into the record'
    back_out(game, gc)
    # the next visit loads the record again (app_gameopts.c step 3): Customize shows Accelerate on the B Button
    visit(game)
    step(game, gc, 'ddown', 20)
    step(game, gc, 'a', 60, sub=0x52)
    step(game, gc, 'a', 60)
    game.shot('accelerate-kept')
    assert record(game) == second
