# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Record practice on: one practice raced and quit, the page after the race left by MAIN MENU once the RETRY race was
readied behind it (it takes its go there: its recording's first steps are written), leaves ONE recording, the race
raced: REPLAYS lists one more row than before and the replay folder holds one more file (before the fix the readied
race, never raced, left a second recording when it was let go: app_core.cpp app_core_race_drop).
  port/native/driver/drive run port/native/driver/tests/bugs/test_practice_recorded_once.py [--size 2560x1440] [--owner-data]"""
import os

from piconet_driver import expect

START = {'settings': {'recordPractice': True}}


def recordings(game):
    """the recordings (.fzrp) in the sandbox's user files, by name without .fzrp"""
    return {f[:-5] for root in ('docs', 'data') for d, _, fs in os.walk(os.path.join(game.sandbox.path, root))
            for f in fs if f.endswith('.fzrp')}


def frames_on(game, n):
    """N frames on (the page as it is: nothing pressed)"""
    game.wait(state=('frames.shown', '>=', game.state()['frames']['shown'] + n), frames=n + 90)


def readied(game, before):
    """on the page after the race, until the RETRY race readied behind the demo has taken its go there (its recording's
    first steps are written then: the race raced and that one are two new files), at most 1800 frames"""
    for _ in range(60):
        if len(recordings(game) - before) >= 2:
            return
        frames_on(game, 30)
    new = sorted(recordings(game) - before)
    raise AssertionError(f'no race readied behind the page after the race: new recordings {new}')


def listed(game):
    """REPLAYS' list (ALL) as read: its count"""
    game.find(id='main/replays').press()
    game.wait(page='replays')
    game.find(id='replays/tabs/all').click()
    expect(game.find(id='replays/tabs/all')).state('selected')
    game.wait(until={'node': {'id': 'replays/list'}, 'not': ['busy']})
    n = game.find(id='replays/list').node().get('count', 0)
    game.pad().press('b')
    game.wait(page='main', frames=900)
    return n


def test_practice_recorded_once(game):
    game.wait(page='main')
    count0, before = listed(game), recordings(game)
    game.find(id='main/practice').press()
    game.wait(page='practice')
    game.find(id='practice/settings/start').click()
    game.wait(frames=1200, until={'node': {'id': 'rewind/hints/cstick_left'}})   # (the race runs: after GO)
    pad = game.pad()
    pad.press('start')
    game.wait(until={'node': {'id': 'pause/continue'}, 'is': ['focused']}, frames=300)
    game.find(id='pause/quit').press()
    game.wait(page='after', frames=1800)
    expect(game.find(id='after/retry')).visible()
    readied(game, before)                                # (the player stays on the page: RETRY readied behind)
    game.find(id='after/main_menu').press()
    game.wait(page='main', frames=900)
    for _ in range(20):                                  # (the race let go behind the demo: its end's frames)
        if len(recordings(game) - before) <= 1:
            break
        frames_on(game, 30)
    new = sorted(recordings(game) - before)
    print(f'recordings: {len(before)} before, new {new}')
    assert len(new) == 1, f'one practice raced, {len(new)} new recordings: {new}'
    count1 = listed(game)
    print(f'REPLAYS lists {count0} before, {count1} after')
    assert count1 == count0 + 1, (count0, count1)
