# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The smoke test's part e, one online race: a lobby server of this PC's own (piconet_driver/lobby.py: never
play.piconet.live or Fly), CPUs filling the lobby so that a lone player gets a race (the server's --cpu-fill always,
one voter enough), reached with the player's start word --lobby; ONLINE > QUICK PLAY > JOIN, READY, the machine
sheet's choice, the race on Sonic Oval driven by the pilot (smoke/pilot.py: A held, the stick on the line kept in
line-36.json), `race.online`, `race.lap` and `race.place` said through it, the race's end (the results, the lobby's
clock), the lobby page again (its READY and the player's seat, or the next match's machine sheet when the server has
started it already), `race.online` false; then the place said at the lap's end
against the race's results as REPLAYS shows its recording (online races record by default).
  port/native/driver/drive smoke --part online [--exe OUT]"""
import os

from piconet_driver import WaitTimeout, expect
from piconet_driver.lobby import LocalServer, address
from pilot import COURSE, drive_lap, kept_line, result_place

PORT = int(os.environ.get('SMOKE_LOBBY_PORT', '47970'))
START = {'args': ['--lobby', address(PORT)]}


def test_online_race_and_back(game):
    linux = game.hello.get('platform') == 'linux'
    with LocalServer(PORT, name='driver-smoke', laps=1, course=COURSE, vote_seconds=5, choose_seconds=30, voting_minimum=1,
                     cpu_fill='always', straggler_wait_seconds=10, bridge=not linux) as server:
        try:
            game.wait(page='main')
            game.find(id='main/online').press()
            game.wait(page='online')
            game.find(id='online/quick_play').press()
            game.wait(page='quick')
            expect(game.find(id='quick/hero/join')).visible(frames=1200)
            game.find(id='quick/hero/join').press()
            game.wait(page='lobby', frames=1200)
            # the lobby: READY (or, with one voter enough, the machine sheet at once)
            game.wait(until={'any': [{'node': {'id': 'lobby/roster'}}, {'node': {'id': 'lobby/machines'}}]}, frames=300)
            if game.all(id='lobby/machines').count == 0:
                mine = [n for n in game.all(role='slot', under='lobby/roster').nodes() if 'checked' in (n.get('is') or [])]
                assert len(mine) == 1, [n.get('id') for n in mine]
                game.find(id='lobby/ready').press()
                game.wait(until={'any': [{'node': {'id': 'lobby/ready'}, 'is': ['checked']},
                                         {'node': {'id': 'lobby/machines'}}]}, frames=300)
            game.wait(until={'node': {'id': 'lobby/machines/grid'}, 'is': ['focused']}, frames=60 * 40)
            game.pad().press('a')                               # (the focused machine chosen)
            game.wait(gone={'id': 'lobby/machines'}, frames=60 * 40)
            # the race: race.online, its facts; A held
            game.wait(state=[('race.online', '==', True), ('scene.loading', '==', False)], frames=60 * 60)
            game.wait(node={'id': 'race/map'}, frames=60 * 30)
            s0 = game.state()
            print(f'online: the race: {s0["scene"]} {s0["race"]}', flush=True)
            assert s0['race']['online'] and s0['scene']['course'] == COURSE, (s0['scene'], s0['race'])
            frames, top, s1 = drive_lap(game, kept_line())       # (the pilot: A held, the stick on the kept line)
            st = game.state()
            print(f'online: the lap in {frames} frames, top {top} km/h; then {st["race"]}', flush=True)
            assert st['race']['online'] and st['race']['laps_done'] >= 1 and 1 <= st['race']['place'] <= st['race']['racers'], st['race']
            place = st['race']['place']
            # its end: the results (the lobby's own clock: race/results_clock; A as a player presses it), the lobby
            for _ in range(40):
                try:
                    game.wait(page='lobby', frames=90)
                    break
                except WaitTimeout:
                    game.pad().press('a')
            game.wait(page='lobby', frames=90)
            s = game.state()
            assert s['race']['online'] is False, s['race']
            # the lobby again: its READY and the player's seat, or (the server's next match already on: one voter is
            # enough and CPUs fill it) that match's machine sheet, closed with B as a player who leaves closes it
            game.wait(until={'any': [{'node': {'id': 'lobby/ready'}}, {'node': {'id': 'lobby/machines'}}]}, frames=600)
            if game.all(id='lobby/machines').count:
                print('online: back in the lobby: the next match\'s machine sheet is up already (closed with B)', flush=True)
                game.pad().press('b')
                game.wait(gone={'id': 'lobby/machines'}, frames=300)
            else:
                mine = [n for n in game.all(role='slot', under='lobby/roster').nodes() if 'checked' in (n.get('is') or [])]
                assert len(mine) == 1, [n.get('id') for n in mine]
            # the place against the race's results: the race's recording (online races record by default) in
            # REPLAYS > RACES, its details' results with the recorder's racer selected
            game.pad().hold('b')                                # (LEAVE: B held, the hold fills)
            game.wait(page='quick', frames=600)                 # (back where it was joined from)
            game.pad().release('b')
            game.pad().press('b')
            game.wait(page='online', frames=900)
            game.pad().press('b')
            game.wait(page='main', frames=900)
            game.find(id='main/replays').press()
            game.wait(page='replays', frames=900)
            game.find(id='replays/tabs/races').click()
            expect(game.find(id='replays/tabs/races')).state('selected')
            game.wait(until={'node': {'id': 'replays/list'}, 'not': ['busy']})
            rows = [n for n in game.tree().nodes if n.get('parent') == 'replays/list' and n.get('role') == 'row']
            assert rows, game.tree().outline()
            key = max(rows, key=lambda n: n['id'])['id']        # (the newest: the names begin with the time; with
            focused = [n for n in rows if 'focused' in (n.get('is') or [])]   # --owner-data the owner's are there too)
            if not focused or focused[0]['id'] != key:
                game.find(id=key).click()
            print(f'online: REPLAYS > RACES: {len(rows)} rows drawn, the newest {key}', flush=True)
            got, results = result_place(game)
            print(f'online: the results REPLAYS shows: {results}; the own racer in place {got}, state said {place}')
            assert got == place, (f'state said place {place} at the lap\'s end, the race\'s results {got}: {results}')
        except Exception as e:
            raise AssertionError(f'{e}\nthe server said:\n{server.tail()}') from e
