# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A player's report on 0.7.51 / 0.7.52: "Practice > Retry causes sound effects to be turned off." The pause stops the
race's sounds with the game's own stop (sim_frame.c: fn_1_A0C68 at the first stood step) and only the restart
(fn_1_A0D20) opens the sound manager's channels again; RETRY within the rewind's reach seeks to the race's first moment
and resumes at once, and the restart came only after a step that stood, so every effect stayed shut for the rest of the
race (the music playing on). Read from the sound path's own numbers (state()['sound'], app_sound.c app_sound_said) with
Music Off, so the game's level is its effects alone: heard before the pause, silent under it, heard again after RETRY
(and the race-sound gate open all along the race, so a silent race is the game's voices, not the gate).
  port/native/driver/drive run port/native/driver/tests/bugs/test_retry_effects_heard.py --exe OUT"""
from piconet_driver import expect

# (APP_SOUND_OPEN_MUTED: SDL's dummy device opened at gain 0, the driver's own, so the sound numbers are the renderer's,
# what a player hears, as test_tv_race.py reads them)
START = {'settings': {'musicOn': False}, 'env': {'APP_SOUND_OPEN_MUTED': '1'}}
HEARD = 0.005   # (RMS of full scale over a quarter second: -46 dBFS; a Practice race's effects measure 0.03 to 0.15)


def racing(game, frames=3600):
    game.wait(frames=frames, until={'node': {'id': 'rewind/hints/cstick_left'}})
    game.wait(state=[('scene.kind', '==', 'practice'), ('race.paused', '==', False)], frames=600)


def effects_level(game, seconds=4):
    """the game's own level (its sound after the output level, before the host's music: Music Off, so the effects) every
    half second over SECONDS of race, from its second second (the race's start out of the way); their mean"""
    game.advance(60)
    got = []
    for _ in range(seconds * 2):
        game.advance(30)
        s = game.state()['sound']
        assert s['music'] is False and s['effects_gain'] == 1.0, s
        got.append(s['game_level'])
    return sum(got) / len(got), got


def pause(game):
    game.pad().press('start')
    game.wait(until={'all': [{'node': {'id': 'pause/continue'}, 'is': ['focused']},
                             {'state': 'race.paused', 'op': '==', 'value': True}]}, frames=300)


def test_retry_effects_heard(game):
    game.wait(page='main')
    game.find(id='main/practice').press()
    game.wait(page='practice')
    expect(game.find(id='practice/modes/race')).state('focused', 'selected')
    game.find(id='practice/settings/start').click()
    racing(game)
    before, b = effects_level(game)
    assert before > HEARD, f'the effects are not heard before the pause: {b}'
    pause(game)
    game.advance(60)
    assert game.state()['sound']['game_level'] < HEARD, game.state()['sound']   # (the game's stop: silent under it)
    game.find(id='pause/retry').press()
    game.wait(gone={'id': 'pause/continue'}, frames=900)
    racing(game)
    after, a = effects_level(game)
    print(f'the effects (RMS of full scale): before the pause {before:.4f} {b}; after RETRY {after:.4f} {a}')
    assert after > HEARD and after > before / 4, \
        f'after RETRY the effects are not heard: {after:.4f} (before the pause {before:.4f}); levels {a}'
    # a second RETRY the same
    pause(game)
    game.find(id='pause/retry').press()
    game.wait(gone={'id': 'pause/continue'}, frames=900)
    racing(game)
    again, a2 = effects_level(game, 2)
    assert again > HEARD, f'after the second RETRY the effects are not heard: {again:.4f}; levels {a2}'
