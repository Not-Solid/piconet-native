# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A practice's QUIT, then a replay played from REPLAYS: the pause menu the QUIT closed is gone, and the replay's bar
stands over the replay (before the fix the closed pause menu stayed drawn over the next replay or race, hiding the
bar: menu_pause.c's clock stood once mpz_close ran with no mpz_update after it; app_pause.c now runs the closing on
its own clock until it is gone). The replay played is the practice's own recording (Record practice on).
  port/native/driver/drive run port/native/driver/tests/bugs/test_pause_gone_after_quit.py [--size 2560x1440] [--owner-data]"""
import os

from piconet_driver import expect

START = {'settings': {'recordPractice': True}}


def recordings(game):
    """the recordings (.fzrp) in the sandbox's user files, by name without .fzrp"""
    return {f[:-5] for root in ('docs', 'data') for d, _, fs in os.walk(os.path.join(game.sandbox.path, root))
            for f in fs if f.endswith('.fzrp')}


def test_pause_gone_over_the_next_replay(game):
    game.wait(page='main')
    before = recordings(game)
    game.find(id='main/practice').press()
    game.wait(page='practice')
    game.find(id='practice/settings/start').click()
    game.wait(frames=1200, until={'node': {'id': 'rewind/hints/cstick_left'}})   # (the race runs: after GO)
    pad = game.pad()
    pad.press('start')
    game.wait(until={'node': {'id': 'pause/continue'}, 'is': ['focused']}, frames=300)
    game.find(id='pause/quit').press()
    game.wait(page='after', frames=1800)
    game.find(id='after/main_menu').press()
    game.wait(page='main', frames=900)
    new = sorted(recordings(game) - before)
    assert new, 'the practice left no recording (Record practice on)'
    raced = new[0]                                       # (the practice's: the first written; its name holds the time)
    game.find(id='main/replays').press()
    game.wait(page='replays')
    game.wait(until={'node': {'id': 'replays/list'}, 'not': ['busy']})
    game.find(id=f'replays/list/{raced}').press()        # (A on the row: it plays)
    game.wait(state=('scene.kind', '==', 'replay'), frames=1800)
    # the replay plays: its bar over it, and no pause menu left from the practice
    expect(game.find(id='replay/bar')).visible(frames=600)
    expect(game.find(id='pause')).gone()
    game.pad().press('b')
    game.wait(page='replays', frames=1200)
