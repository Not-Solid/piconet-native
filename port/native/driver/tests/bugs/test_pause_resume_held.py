# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A held accelerator through the pause's resume (a player's report on 0.7.33: "When unpausing during a race, if you
hold the A button before the pause countdown is finished, it will not buffer the A press input").
A practice race (PRACTICE's Race), paused at rest on the grid's line after GO, CONTINUE, and A held before the
core's second of countdown is over: the race's first steps after it accelerate, as the console's own read of a held
button does (the race's pad read is level-based: a button held is read held at every step). Before the fix (0.7.33)
A pressed on CONTINUE and held on was unread until let go (app_pad.c: a press made under the pause menu, another
owner); A pressed after the menu had gone worked. The pause's own START keeps its rule: START held from CONTINUE
does not pause the race again.
  port/native/driver/drive run port/native/driver/tests/bugs/test_pause_resume_held.py --exe OUT"""
from piconet_driver import expect


def racing(game, frames=1500):
    game.wait(frames=frames, until={'node': {'id': 'rewind/hints/cstick_left'}})
    game.wait(state=[('scene.kind', '==', 'practice'), ('race.paused', '==', False)], frames=600)


def start_practice(game):
    game.wait(page='main')
    game.find(id='main/practice').press()
    game.wait(page='practice')
    game.find(id='practice/settings/start').click()
    racing(game)


def pause(game):
    game.pad().press('start')
    game.wait(until={'all': [{'node': {'id': 'pause/continue'}, 'is': ['focused']},
                             {'state': 'race.paused', 'op': '==', 'value': True}]}, frames=300)


def speed(game):
    return game.state()['race'].get('speed', 0)


def accelerates(game, why):
    """the race runs on, the seat's record has the accelerator (where the state says it) and the machine gathers speed
    within 3 s of the resume"""
    racing(game, frames=600)
    game.wait(state=('scene.loading', '==', False), frames=600)   # (RETRY's scene load: no racer facts while it builds)
    try:
        game.wait(state=('race.speed', '>', 60), frames=180)
    except Exception as e:
        raise AssertionError(f'{why}: A is held and the machine does not accelerate after the resume (speed '
                             f'{speed(game)}, record {game.state()["race"].get("record")})') from e
    rec = game.state()['race'].get('record')
    assert rec is None or int(rec[8:10], 16) > 0, f'{why}: the record has no accelerator: {rec}'


def test_a_pressed_in_the_countdown(game):
    start_practice(game)
    pad = game.pad()
    pause(game)
    assert speed(game) < 5, speed(game)
    game.find(id='pause/continue').press()          # (A on CONTINUE, let go)
    game.wait(gone={'id': 'pause/continue'}, frames=600)
    game.advance(20)                                 # (within the second of countdown)
    pad.hold('a')
    accelerates(game, 'A pressed in the countdown')


def test_a_held_from_continue(game):
    start_practice(game)
    pad = game.pad()
    pause(game)
    expect(game.find(id='pause/continue')).focused()
    pad.hold('a')                                    # (A on CONTINUE, held on through the countdown)
    game.wait(gone={'id': 'pause/continue'}, frames=600)
    accelerates(game, 'A held from CONTINUE')


def test_a_held_through_retry(game):
    """RETRY with A held on: the race from its first moment (the GO) accelerates at once, as a console's restart read
    with A held does"""
    start_practice(game)
    pad = game.pad()
    pause(game)
    game.find(id='pause/retry').press()              # (the D-pad walks to RETRY, A; then A pressed again and held)
    pad.hold('a')
    game.wait(gone={'id': 'pause/continue'}, frames=900)
    accelerates(game, 'A held through RETRY')


def test_start_held_from_continue_does_not_pause_again(game):
    """START closes the pause menu (CONTINUE) and is held on through the countdown: the race runs on, no pause again
    (START is the pause's own control: a new press only)"""
    start_practice(game)
    pad = game.pad()
    pause(game)
    pad.hold('start')
    game.wait(gone={'id': 'pause/continue'}, frames=600)
    racing(game, frames=600)
    game.advance(60)
    st = game.state()['race']
    assert st.get('paused') is False, f'START held from CONTINUE paused the race again: {st}'
    expect(game.find(id='pause/continue')).gone()
    pad.release()
