# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Migrated: the pause menu's script test. A practice race started from PRACTICE, paused, its timeline jumped back,
REWIND taken there, a moment saved and loaded, RETRY, then QUIT to the page after the race and the main page: every
row reached by the pad from where the focus is, every result read from the pause menu's own tree (its timeline's
moment as drawn) and the program's state (the scene, the race standing), never from a log line.

Its old form: APP_PAUSE_SCRIPT (app/app_pause.c `script_word`, menu/README.md "Tests": `F:WORD,...` at the unit's
frame F from the first frame a practice tells its bar: start, back:N, here, save, load, retry, quit, row:N) with a
--menu-script FILE (app/app_menu.c: "FRAME KEYS" lines) walking the main page to PRACTICE and START by counted
presses, read back from the log's "pause: ..." lines. That form set the focus and the timeline by function
(mpz_choose_row, mpz_set_pos: no pad reaches them) and fixed the menu's clock at 1/60 s a frame.
  port/native/driver/drive run port/native/driver/tests/migrated/test_pause_menu.py [--size 2560x1440] [--owner-data]"""
from piconet_driver import expect

PAUSE = ['continue', 'retry', 'rewind', 'music', 'quit']   # the pause menu's rows, by their enum names (menu_pause.c keys[])


def seconds(text):
    """the timeline's moment as drawn (menu_pause.c race_time: M'SS"mmm) in seconds"""
    m, rest = text.split("'")
    s, ms = rest.split('"')
    return int(m) * 60 + int(s) + int(ms) / 1000.0


def moment(game):
    v = game.find(id='pause/timeline').node().get('value')
    assert v and "'" in v, f'the timeline says no moment: {v!r}\n' + game.tree().outline()
    return seconds(v)


def racing(game, frames=1500):
    """the race on and past its GO: the practice's rewind hints are up (they come after GO) and nothing stands"""
    game.wait(frames=frames, until={'node': {'id': 'rewind/hints/cstick_left'}})
    game.wait(state=[('scene.kind', '==', 'practice'), ('race.paused', '==', False)], frames=600)


def run_on(game, steps):
    """the race runs on STEPS of its steps (the program's own step count), whatever the PC's pace"""
    s0 = game.state()['frames']['steps']
    game.wait(state=('frames.steps', '>=', s0 + steps), frames=steps * 4 + 600)


def pause(game):
    """START on the pad: the pause menu up, CONTINUE focused, the race standing; the moment its timeline shows"""
    game.pad().press('start')
    game.wait(until={'all': [{'node': {'id': 'pause/continue'}, 'is': ['focused']},
                             {'state': 'race.paused', 'op': '==', 'value': True}]}, frames=300)
    return moment(game)


def down_to(game, nid, limit=16):
    """the D-pad down until NID has the focus (a player's walk down a page: whatever rows lie between)"""
    for _ in range(limit):
        if 'focused' in (game.find(id=nid).node().get('is') or []):
            return
        game.pad().press('ddown')
    expect(game.find(id=nid)).focused(frames=1)


def resume(game, row='continue'):
    """A on ROW (the pad walks the focus there from where it is); the menu goes, the race runs on"""
    game.find(id=f'pause/{row}').press()
    game.wait(gone={'id': 'pause/continue'}, frames=600)
    racing(game, frames=900)


def test_pause_menu_rows_used(game):
    pad = game.pad()
    # PRACTICE > START (the race with no mode: the game's own rules)
    game.wait(page='main')
    game.find(id='main/practice').press()
    game.wait(page='practice')
    # A on the first mode (Race: the game's own rules), then down its rows to START. (Not START.press(): the client's
    # path from the modes list moves by the rects' directions, and a D-pad step on the way selects another mode and
    # steps the setting rows it crosses: reported)
    expect(game.find(id='practice/modes/race')).state('focused', 'selected')
    game.pad().press('a')
    down_to(game, 'practice/settings/start')
    assert game.find(id='practice/settings').node().get('label') == 'Race', game.tree().outline()
    game.pad().press('a')
    racing(game)
    run_on(game, 12 * 60)                                   # (twelve seconds of race: room for a five-second jump)

    # START: the race stands, CONTINUE has the focus; the rows walked down and up by the D-pad
    t_pause = pause(game)
    assert t_pause > 6, t_pause
    for key in PAUSE + ['timeline', 'timeline/first', 'timeline/front', 'hints/start', 'hints/a', 'hints/lr']:
        expect(game.find(id=f'pause/{key}')).visible()
    for key in PAUSE[1:]:
        pad.press('ddown')
        expect(game.find(id=f'pause/{key}')).focused()
    for key in reversed(PAUSE[:-1]):
        pad.press('dup')
        expect(game.find(id=f'pause/{key}')).focused()

    # L: the timeline five seconds back (on any row); the moment drawn moves back, the race still stands
    was = game.find(id='pause/timeline').node().get('value')
    pad.trigger(left=1.0)
    game.advance(3)
    pad.trigger(left=0.0)
    game.wait(until={'not': {'node': {'id': 'pause/timeline'}, 'value': was}}, frames=120)
    t_back = moment(game)
    assert t_pause - 6.0 < t_back < t_pause - 4.0, (t_pause, t_back)
    assert game.state()['race']['paused'] is True
    # REWIND: A there goes on from the moment shown
    resume(game, 'rewind')
    t_after = pause(game)
    assert t_back - 0.5 <= t_after < t_pause - 2.0, f'REWIND went on from {t_after} s, the moment shown was {t_back} s ' \
                                                   f'(paused at {t_pause} s)'
    resume(game)

    # the save (D-pad right in the race): Load lights, the save's mark on the timeline; then run on and load (left)
    run_on(game, 2 * 60)
    pad.press('dright')
    game.wait(until={'node': {'id': 'rewind/hints/cstick_down'}, 'not': ['disabled']}, frames=300)
    t_save = pause(game)
    expect(game.find(id='pause/timeline/save')).visible()
    resume(game)
    run_on(game, 6 * 60)
    t_before_load = pause(game)
    assert t_before_load > t_save + 4.0, (t_save, t_before_load)
    resume(game)
    pad.press('dleft')
    game.wait(frames=300, until={'node': {'id': 'rewind/hints/cstick_left'}})
    t_loaded = pause(game)
    assert t_save - 0.5 <= t_loaded < t_save + 3.0, f'the load went to {t_loaded} s; saved at {t_save} s, ' \
                                                   f'{t_before_load} s before the load'

    # RETRY: the race from its start again (within the rewind's reach: a jump, no load)
    assert 'disabled' not in (game.find(id='pause/retry').node().get('is') or [])
    game.find(id='pause/retry').press()
    game.wait(gone={'id': 'pause/continue'}, frames=900)
    racing(game, frames=1800)
    t_retry = pause(game)
    assert t_retry < t_loaded and t_retry < 4.0, f'after RETRY the race is at {t_retry} s (was {t_loaded} s)'

    print(f'moments (s): paused {t_pause}, L {t_back}, REWIND went on from {t_after}, saved {t_save}, '
          f'before the load {t_before_load}, loaded {t_loaded}, after RETRY {t_retry}')
    # QUIT: the menu again, the page after the race, MAIN MENU
    game.find(id='pause/quit').press()
    game.wait(state=('scene.kind', '==', 'menu'), frames=1800)
    game.wait(page='after', frames=900)
    game.find(id='after/main_menu').press()
    game.wait(page='main', frames=900)
