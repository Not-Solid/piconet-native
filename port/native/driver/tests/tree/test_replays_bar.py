# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A replay played from REPLAYS and the bar over it: the scrubber (its value the time played), the play mark, the race
order, the followed racer's card, the course, the camera, the hints; paused and played by the pointer, the time moving
on; left with B, back on the page with its row focused. It plays one of the owner's replays (always on a copy of the
owner's data: a game of this file has replays before any race; a practice's QUIT before a replay:
tests/bugs/test_pause_gone_after_quit.py).
  port/native/driver/drive run port/native/driver/tests/tree/test_replays_bar.py [--size 2560x1440]"""
from piconet_driver import expect

START = {'owner_data': True}


def no_unnamed(game):
    t = game.tree()
    left = [n for n in t.nodes if n.get('role') == 'unnamed']
    assert not left, f'{len(left)} hit regions no node names on page {t.page!r}:\n' + t.outline()


def test_replay_bar(game):
    game.wait(page='main')
    game.find(id='main/replays').press()
    game.wait(page='replays')
    game.wait(until={'node': {'id': 'replays/list'}, 'not': ['busy']})
    n = game.find(id='replays/list').node()
    print(f'replays: the owner\'s list says count {n.get("count")}, first {n.get("first")}')
    assert n.get('count', 0) >= 1, n
    rows = [x for x in game.tree().nodes if x.get('parent') == 'replays/list' and x.get('role') == 'row']
    focused = [x for x in rows if 'focused' in (x.get('is') or [])] or rows
    key = focused[0]['id']
    game.find(id=key).press()                     # (A on the focused row: it plays)
    game.wait(until={'node': {'id': 'replay/bar'}}, frames=1800)
    assert game.state()['scene']['kind'] == 'replay', game.state()
    for k in ['replay/bar', 'replay/play', 'replay/hints', 'replay/hints/b']:
        expect(game.find(id=k)).visible()
    no_unnamed(game)
    # it opens standing (the two bars; the hint says Play); a click plays it, the time moves on; a click stands it
    play = game.find(id='replay/play')
    expect(game.find(id='replay/hints/a')).visible()
    assert game.find(id='replay/hints/a').node().get('label') == 'Play'
    game.wait(until={'node': {'id': 'replay/play'}, 'not': ['checked']})
    shown = game.find(id='replay/bar').node().get('value')
    play.click()
    game.wait(until={'node': {'id': 'replay/play'}, 'is': ['checked']})
    game.wait(until={'not': {'node': {'id': 'replay/bar'}, 'value': shown}}, frames=600)   # (the time played moves on)
    play.click()
    game.wait(until={'node': {'id': 'replay/play'}, 'not': ['checked']})
    game.pad().press('b')
    game.wait(page='replays', frames=1200)
    expect(game.find(id=key)).focused()
