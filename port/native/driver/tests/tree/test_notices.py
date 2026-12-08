# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The notices: "Preparing graphics" (root `preparing`, a meter: its value the share drawn, busy while it prepares) as a
player sees it on a first start, an empty Aurora cache; it goes once the graphics are ready, the main page under it.
No hit region left unnamed while it shows.
  port/native/driver/drive run port/native/driver/tests/tree/test_notices.py [--size 2560x1440] [--owner-data]"""
from piconet_driver import expect

START = {'cold': True}


def test_notices_preparing_graphics(game):
    game.wait(page='main')
    prep = game.find(id='preparing')
    expect(prep).visible(frames=600)
    n = prep.node()
    print('notices: preparing', n.get('label'), n.get('value'), n.get('is'))
    assert n.get('role') == 'meter', n
    assert n.get('value', '').endswith('%') and 0 <= int(n['value'][:-1]) <= 100, n   # (the share as drawn: "37%")
    assert 'busy' in (n.get('is') or []), n
    t = game.tree()
    assert not [x for x in t.nodes if x.get('role') == 'unnamed'], t.outline()
    expect(game.find(id='main/practice')).visible()
