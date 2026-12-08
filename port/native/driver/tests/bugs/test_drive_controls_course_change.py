# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The drive (X on the main page) keeps the player's own controller options through a course change (the owner on
0.7.34: "After changing course, the menu race loses the settings being read from the controller calibration").
0.7.34 wrote the game's own controller options (button settings, stick calibration, dead zones: the player's record)
into the menu's race from X on (test_drive_game_controls.py). Here the course changes, in each way a player gets there:
  - while driving (the drive's D-pad: the next course loads under the drive, the AI drives through the load, the seat
    handed back);
  - before X (the main page's D-pad), then X;
  - X, START back to the menu, the main page's D-pad, X again.
One game saves the setting (Customize: Accelerate from the A Button to the B Button) and the stick's calibration (the
walk of tests/tree/test_game_options.py); each test is a second start of that player (the record as the first left
it). Judged by what the player races on: B held is the seat's accelerator and A is not (the seat's control record,
state `race.record`, byte 4), and the options the race's game holds for port 0 (state `race.controls`: button
settings, calibration, dead zones) are the ones the drive had before the change.
  port/native/driver/drive run port/native/driver/tests/bugs/test_drive_controls_course_change.py --exe OUT"""
import importlib.util
import json
import os

from piconet_driver.errors import WaitTimeout
from piconet_driver.game import Game

HERE = os.path.dirname(os.path.abspath(__file__))


def _load(name, path):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, path))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


go = _load('game_options_steps', os.path.join('..', 'tree', 'test_game_options.py'))
dc = _load('drive_game_controls', 'test_drive_game_controls.py')

RECORD = dc.RECORD
_saved = {}


def opts():
    return json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')


def calibrate(game, gc):
    """Calibration, this controller (from the controller menu, the cursor on Customize): the stick round a gate
    smaller than the pad's own, OK, YES; finish: Save changes? YES"""
    step = go.step
    step(game, gc, 'dup', 20)
    step(game, gc, 'a', 60, sub=0x50)
    step(game, gc, 'a', 60)
    r = 0.6
    for x, y in [(r, 0), (.7 * r, .7 * r), (0, r), (-.7 * r, .7 * r), (-r, 0), (-.7 * r, -.7 * r), (0, -r),
                 (.7 * r, -.7 * r), (r, 0)]:
        gc.stick(x, y)
        game.advance(12)
    gc.stick_centre()
    game.advance(20)
    step(game, gc, 'a', 40)                               # Is this OK?
    step(game, gc, 'a', 60)                               # YES
    step(game, gc, 'x', 40)                               # B: finish: Save changes? (YES)
    step(game, gc, 'a', 1)
    go.saved(game)


def saved_record():
    """the player's record with Accelerate on B and a calibration of their own, from one game (made once a run)"""
    if 'record' not in _saved:
        o = opts()
        with Game.start(name='padfix2-options-saved', **o) as g:
            dc.accelerate_on_b(g)
            gc = g.pad(1)
            calibrate(g, gc)
            _saved['record'] = go.record(g)
    return _saved['record']


def start(name):
    o = opts()
    env = dict(o.pop('env', None) or {}, APP_DRIVE_LOG='1')
    return Game.start(name=name, doc_files={RECORD: saved_record()}, env=env, **o)


def controls(game):
    """the options the race's game holds for port 0 ({} from a build before padfix-2, whose state does not say them:
    then the record alone judges)"""
    return game.state()['race'].get('controls') or {}


def course(game):
    return game.state()['scene']['course']


def change_course(game, pad):
    """the D-pad's Right (the main page's, or the drive's): the next course, loaded and racing"""
    c0 = course(game)
    pad.press('dright')
    game.wait(state=[('scene.course', '!=', c0), ('scene.loading', '==', False)], frames=60 * 30)
    game.wait(state=('race.demo', '==', True), frames=60 * 10)
    return c0, course(game)


def races_on_saved(game, pad, mine, where):
    """B held is the seat's accelerator, A is not; the race's game holds MINE (the drive's options before the change)"""
    if game.state()['race'].get('record') is None:       # (a build before the state said the record: 0.7.33)
        for button in ('x', 'a'):                         # (each held 2 s: the drive's log lines, APP_DRIVE_LOG, say it)
            pad.release()
            pad.hold(button)
            game.advance(120)
            print(f'{where}: {button} held to frame {game.state().get("frames")} (no record in the state: see the log)',
                  flush=True)
        pad.release()
        return
    b = dc.held_record(game, pad, 'x')                    # (the GameCube pad's west button: the game's B)
    a = dc.held_record(game, pad, 'a')
    now = controls(game)
    wrong = [k for k in ('bindings', 'calibration', 'dead_zones') if mine and now.get(k) != mine.get(k)]
    assert dc.accel(b) > 0 and dc.accel(a) == 0 and not wrong, (
        f'{where}: the drive does not race on the saved options: B held, the record {b}; A held, {a} (the setting: '
        f'Accelerate on B only; byte 4 the accelerator); the game holds other {", ".join(wrong) or "-"}: '
        f'{json.dumps(now)} (the drive had {json.dumps(mine)})')


def first_drive(game, gc, visited=False):
    """X: seated, the saved options taken (proven by test_drive_game_controls.py; checked again here), and they differ
    from the demo's own before X in the button settings and the calibration (unless VISITED: the game's own screen
    loaded them into the demo's memory already)"""
    game.wait(page='main')
    before = controls(game)
    dc.seated(game, gc, 'b', 'x')
    mine = controls(game)
    if mine and not visited:
        assert mine['bindings'] != before['bindings'], f'X took no button settings of the record: {json.dumps(mine)}'
        assert mine['calibration'] != before['calibration'], (
            f'the record\'s calibration is the demo\'s own (nothing for this test to tell): {json.dumps(mine)}')
    races_on_saved(game, gc, mine, 'the first drive')
    return mine


def test_course_change_while_driving():
    """X, then the drive's D-pad: the next course loads under the drive; seated again, the options hold"""
    with start('padfix2-change-driving') as g:
        gc = g.pad(1)
        gc.plug('gamecube')
        mine = first_drive(g, gc)
        c0, c1 = change_course(g, gc)
        _reseated(g, gc)
        races_on_saved(g, gc, mine, f'the drive after the course changed under it ({c0} to {c1})')


def _reseated(game, pad):
    """the seat the pad's again after a load under the drive (the AI drove it through the load)"""
    pad.hold('x')
    for _ in range(60):
        rec = game.state()['race'].get('record')
        if rec is None and game.state()['race'].get('demo'):   # (a build before the state said it: the log alone)
            game.advance(300)
            pad.release()
            return
        if rec and rec[2:4] != '80':
            pad.release()
            return
        game.advance(10)
    raise AssertionError('the seat never came back to the pad after the load: ' + json.dumps(game.state()['race']))


def test_course_change_before_drive():
    """the main page's D-pad, then X: the options taken on the new course"""
    with start('padfix2-change-before') as g:
        gc = g.pad(1)
        gc.plug('gamecube')
        g.wait(page='main')
        before = controls(g)
        c0, c1 = change_course(g, gc)
        g.wait(page='main')
        dc.seated(g, gc, 'b', 'x')
        mine = controls(g)
        if mine:
            assert mine['bindings'] != before['bindings'], f'X on course {c1} took no button settings: {json.dumps(mine)}'
        races_on_saved(g, gc, mine, f'the drive after the course changed before X ({c0} to {c1})')


def test_course_change_between_drives():
    """X, START back to the menu, the main page's D-pad, X again"""
    with start('padfix2-change-between') as g:
        gc = g.pad(1)
        gc.plug('gamecube')
        mine = first_drive(g, gc)
        gc.release()
        gc.press('start')
        g.wait(page='main', frames=600)
        c0, c1 = change_course(g, gc)
        g.wait(page='main')
        dc.seated(g, gc, 'b', 'x')
        races_on_saved(g, gc, mine, f'the second drive, the course changed between ({c0} to {c1})')


def test_course_change_after_visit():
    """the owner's own sequence (their log of 12-04, a 0.7.33 start): the game's controller options visited and left
    (nothing saved: the record already holds the player's), back to the main page, X, then the drive's D-pad twice.
    Before 0.7.34 the visit had loaded the record into the demo's memory, so the first drive had the player's options
    and every course after it the game's defaults (each course a fresh race: the fault the owner saw)"""
    with start('padfix2-change-after-visit') as g:
        gc = go.open_visit(g)
        go.back_out(g, gc)
        for _ in range(4):                                # (the game's B: our Options page back to the main page,
            gc.press('x')                                 # a level a press: the port's row, the tabs, the page)
            try:
                g.wait(page='main', frames=120)
                break
            except WaitTimeout:
                pass
        mine = first_drive(g, gc, visited=True)
        for n in (1, 2):
            c0, c1 = change_course(g, gc)
            _reseated(g, gc)
            races_on_saved(g, gc, mine, f'the drive after course change {n} under it ({c0} to {c1}), the visit before')
