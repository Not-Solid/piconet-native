# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The Garage's EMBLEM station opened with the pointer, then closed with B: its Shortcuts chip (words and hit region)
goes with the station (before the fix the closed station kept it, drawn and clickable, for 20 s after the pointer's
last move: menu_garage_emblem.c card(), drawn after the station's fold, unfolded).
  port/native/driver/drive run port/native/driver/tests/bugs/test_emblem_card_closed.py [--size 2560x1440] [--owner-data]"""
from piconet_driver import expect


def test_emblem_shortcuts_go_with_the_station(game):
    game.wait(page='main')
    game.find(id='main/garage').press()
    game.wait(page='garage')
    game.find(id='garage/stations/emblem').click()       # (the pointer: the chip shows while it was used last)
    expect(game.find(id='garage/emblem')).state('open')
    expect(game.find(id='garage/emblem/shortcuts')).visible()
    game.pad().press('b')
    game.wait(until={'node': {'id': 'garage/stations/emblem'}, 'not': ['open']})
    game.wait(still=20)                                  # (the station's fold closing)
    expect(game.find(id='garage/emblem/shortcuts')).gone(frames=60)
    game.find(id='garage/hints/b').click()
    game.wait(page='main', frames=900)
