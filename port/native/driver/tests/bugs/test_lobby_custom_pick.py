# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A custom build chosen on the lobby's MACHINE sheet races as that custom, not as its pilot's stock machine (a player's
report on 0.7.33: "selecting a custom machine doesnt work, makes you go into a race with the pilots vehicle").

The cause (custom-1): the settings' racer keeps its last stock machine as "machine" beside a custom (app_core.cpp
app_settings_racer_put, the launcher's RacerProfile), and the lobby link took that machine as the custom's
(net_lobby.cpp PutMachine). The sheet's pick of the custom then sent the pilot's machine (menu_online.c send_pick), which
the link's MO_ACT_MACHINE read as "another machine than the custom's": the custom dropped, the pilot's stock machine
sent. It showed whenever the racer's kept stock machine was not the custom's pilot and the server took the second
message: the lobby not offering that stock machine (as here: the first message never went), another racer still
choosing, or the next race of the same lobby.

Here the racer's stock machine (2) is one the test server does not offer, the custom's pilot (1) is; the custom comes
from the 0.6.x launcher's list in settings.json (the Garage brings it into garage-builds.json, CUSTOM's one build).
What the seat races is read from the race's own block (state race.machine, race.custom, race.pilot), once by the pad
and once by the pointer. On this PC's own test server (piconet_driver/lobby.py), never a Fly stack.
  port/native/driver/drive run port/native/driver/tests/bugs/test_lobby_custom_pick.py --exe OUT"""
import os

from piconet_driver import expect
from piconet_driver.lobby import LocalServer, address

PORT = int(os.environ.get('BUGS_CUSTOM_PORT', '47986'))
RACER_MACHINE = 2      # the racer's last stock machine (settings.json racer.machine): not offered by the server
PILOT = 1              # the custom's pilot: offered
BUILD = {'body': 3, 'cockpit': 28, 'booster': 53, 'pilot': PILOT}
OFFERED = [m for m in range(41) if m != RACER_MACHINE]
START = {'args': ['--lobby', address(PORT)],
         'settings': {'racer': {'machine': RACER_MACHINE, 'stockColor': 0, 'setting': 100, 'customs': [BUILD]}}}


def custom_raced(game, by):
    linux = game.hello.get('platform') == 'linux'
    with LocalServer(PORT, name='driver-bugs-custom', laps=1, course=1, vote_seconds=5, choose_seconds=40,
                     voting_minimum=1, cpu_fill='always', straggler_wait_seconds=10, bridge=not linux,
                     extra=['--machines', ','.join(str(m) for m in OFFERED)]) as server:
        try:
            game.wait(page='main')
            game.find(id='main/online').press()
            game.wait(page='online')
            game.find(id='online/quick_play').press()
            game.wait(page='quick')
            expect(game.find(id='quick/hero/join')).visible(frames=1200)
            game.find(id='quick/hero/join').press()
            game.wait(page='lobby', frames=1200)
            game.wait(until={'any': [{'node': {'id': 'lobby/roster'}}, {'node': {'id': 'lobby/machines'}}]}, frames=300)
            if game.all(id='lobby/machines').count == 0:
                game.find(id='lobby/ready').press()
                game.wait(until={'any': [{'node': {'id': 'lobby/ready'}, 'is': ['checked']},
                                         {'node': {'id': 'lobby/machines'}}]}, frames=300)
            # the machine sheet: the CUSTOM shelf, its one build chosen
            game.wait(until={'node': {'id': 'lobby/machines/grid'}, 'is': ['focused']}, frames=60 * 40)
            shelf = game.find(id='lobby/machines/shelves/custom')
            assert shelf.node().get('value') in ('1', 1), shelf.node()
            if by == 'pad':
                pad = game.pad()                       # (L: the sheet's Shelf, the pad's left trigger)
                pad.trigger(left=1.0)
                game.advance(4)
                pad.trigger(left=0.0)
            else:
                shelf.click()
            build = game.find(id='lobby/machines/grid/custom_0')
            expect(build).visible(frames=120)
            game.wait(still=10)
            if by == 'pad':
                build.press()
            else:
                build.click()
            game.wait(gone={'id': 'lobby/machines'}, frames=60 * 45)
            # the race: what the player's seat races, from the race's block
            game.wait(node={'id': 'race/map'}, frames=60 * 60)
            game.wait(state=[('race.online', '==', True), ('scene.loading', '==', False)], frames=60 * 30)
            game.wait(state=('race.machine', '>=', 0), frames=600)
            race = game.state()['race']
            print(f'by {by}: the seat {race.get("seat")} races machine {race.get("machine")}, custom '
                  f'{race.get("custom")}, pilot {race.get("pilot")}')
            assert race.get('custom') is True and race.get('pilot') == PILOT, \
                f'the custom chosen on the sheet did not race: {race}'
        except Exception as e:
            raise AssertionError(f'{e}\nthe server said:\n{server.tail()}') from e


def test_custom_picked_by_pad(game):
    custom_raced(game, 'pad')


def test_custom_picked_by_pointer(game):
    custom_raced(game, 'pointer')
