# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The drive (X on the main page) races on the player's own controller options (a player's report on 0.7.33: "When
going from the main menu to pilot the machine by pressing X on the controller, it does not use your calibrated control
stick and customized button layout").
The game's own controller options (Options > CONTROLLERS > Set up in the game; tests/tree/test_game_options.py) are
saved in the player's record; a race of the menu's has them (the core writes them: port/core boot.cpp
WriteControllerOptions). Before the fix the drive had the game's defaults in every start after the one that saved them:
the demo is no race of the core's, and nothing wrote them there (the start that saved them had them only because the
game's own screen had loaded them into the same memory).
One game saves the setting (Customize: Accelerate from the A Button to the B Button), a second start of the same
player (the record as the first left it) drives: B held is the seat's accelerator, A no longer, read from the seat's
own control record (state `race.record`, byte 4 the accelerator).
  port/native/driver/drive run port/native/driver/tests/bugs/test_drive_game_controls.py --exe OUT"""
import importlib.util
import json
import os

from piconet_driver.game import Game

HERE = os.path.dirname(os.path.abspath(__file__))
_spec = importlib.util.spec_from_file_location('game_options_steps', os.path.join(HERE, '..', 'tree', 'test_game_options.py'))
go = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(go)

RECORD = 'Piconet/Saves/8P-GFZE-f_zero.dat.gci'   # (under the documents root: menu_progress.c, go.RECORD)


def opts():
    return json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')


def accelerate_on_b(game):
    """Customize, this controller: Accelerate from the A Button to the B Button, saved (test_game_options.py's walk);
    the record's bytes as the game saved them"""
    gc = go.open_visit(game)
    step = go.step
    step(game, gc, 'ddown', 20)
    step(game, gc, 'a', 60, sub=0x52)
    step(game, gc, 'a', 60)
    for _ in range(4):
        step(game, gc, 'ddown', 20)
    step(game, gc, 'a', 30)
    step(game, gc, 'dright', 30)
    step(game, gc, 'a', 30)
    step(game, gc, 'x', 40)                               # Is this OK? (YES)
    step(game, gc, 'a', 60)
    step(game, gc, 'x', 40)                               # B: finish: Save changes? (YES)
    step(game, gc, 'a', 1)
    go.saved(game)
    return go.record(game)


def seated(game, pad, x, held):
    """X on the main page (the pad's button X), the flight landed with HELD held: the record is the pad's"""
    game.wait(page='main')
    pad.press(x)
    game.wait(page='drive', frames=600)
    pad.hold(held)
    for _ in range(40):                                   # (the CPU drives through the flight: its record is "the AI drives")
        rec = game.state()['race'].get('record')
        if rec is None:                                   # (a build before the state said it: the log's lines only)
            game.advance(200)
            return
        if rec[2:4] != '80':
            return
        game.advance(10)
    raise AssertionError('the seat never took the pad\'s record: ' + json.dumps(game.state()['race']))


def accel(rec):
    return int(rec[8:10], 16) if len(rec) == 12 else -1


def brake(rec):
    return int(rec[10:12], 16) if len(rec) == 12 else -1


def held_record(game, pad, button):
    """BUTTON alone held half a second: the seat's record (hex) as the race took it"""
    pad.release()
    pad.hold(button)
    game.advance(30)
    rec = game.state()['race'].get('record') or '(none)'
    pad.release()
    return rec


def test_drive_takes_saved_game_options():
    o = opts()
    with Game.start(name='padfix-options-saved', **o) as g:
        record = accelerate_on_b(g)
    drive_env = dict(o.pop('env', None) or {}, APP_DRIVE_LOG='1')   # (the drive's records in the trace's log as well)
    with Game.start(name='padfix-options-drive', doc_files={RECORD: record}, env=drive_env, **o) as g:
        gc = g.pad(1)
        gc.plug('gamecube')
        seated(g, gc, 'b', 'x')                           # (the GameCube pad's east button: X; its west: B)
        b = held_record(g, gc, 'x')                       # (B: the setting's Accelerate)
        a = held_record(g, gc, 'a')                       # (A: no longer Accelerate)
        assert accel(b) > 0 and accel(a) == 0, (f'the drive does not race on the saved setting: B held, the record {b}; '
                                                f'A held, {a} (the setting: Accelerate on B only; byte 4 the accelerator)')


# Piconet's own layout (Options > CONTROLLERS, a port's Custom layout: Config/GCPadNew.ini), the pad's A and B swapped:
# the race reads the layout (app_pad.c "Layouts change racing only"), the menus the standard buttons. Seated in the
# drive the race is driven: the layout's A (the pad's east button) accelerates, its B (south) brakes.
SWAPPED = {
    'Config/Dolphin.ini': '[Core]\nSIDevice0 = 6\nSIDevice1 = 0\nSIDevice2 = 0\nSIDevice3 = 0\n',
    'Config/GCPadNew.ini': ('[GCPad1]\nDevice = SDL/0/Piconet Driver Pad 1\n'
                            'Buttons/A = `Button B`\nButtons/B = `Button A`\nButtons/X = `Button X`\nButtons/Y = `Button Y`\n'
                            'Buttons/Z = `Shoulder R`\nButtons/Start = `Start`\n'
                            'Main Stick/Up = `Left Y+`\nMain Stick/Down = `Left Y-`\nMain Stick/Left = `Left X-`\n'
                            'Main Stick/Right = `Left X+`\nMain Stick/Calibration = 100.00\n'
                            'C-Stick/Up = `Right Y+`\nC-Stick/Down = `Right Y-`\nC-Stick/Left = `Right X-`\n'
                            'C-Stick/Right = `Right X+`\nC-Stick/Calibration = 100.00\n'
                            'Triggers/L = `Trigger L`\nTriggers/R = `Trigger R`\nTriggers/L-Analog = `Trigger L`\n'
                            'Triggers/R-Analog = `Trigger R`\n'
                            'D-Pad/Up = `Pad N`\nD-Pad/Down = `Pad S`\nD-Pad/Left = `Pad W`\nD-Pad/Right = `Pad E`\n'),
}


def test_drive_takes_the_ports_layout():
    o = opts()
    env = dict(o.pop('env', None) or {}, APP_DRIVE_LOG='1')
    with Game.start(name='padfix-layout-drive', user_files=SWAPPED, env=env, **o) as g:
        pad = g.pad(1)
        pad.plug('xbox')
        seated(g, pad, 'x', 'b')                          # (X: the standard buttons' X on the main page)
        east = held_record(g, pad, 'b')                   # (the layout's A)
        south = held_record(g, pad, 'a')                  # (the layout's B)
        assert accel(east) > 0 and accel(south) == 0 and brake(south) > 0, (
            f'the drive does not race on the port\'s layout (A and B swapped): east held {east}, south held {south} '
            '(the record\'s byte 4 the accelerator, 5 the brake)')
