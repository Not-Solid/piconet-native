# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Migrated: a race of the lobby, as a player has it. A test server of this PC's own (a piconet-service build's
Online.Server, started here, stopped by its own process handle) with CPUs filling the lobby and one voter enough;
the player's start word --lobby ws://127.0.0.1:PORT/ws; then ONLINE > QUICK PLAY > JOIN, READY, the vote and the
choice as the lobby runs them, the race driven with the pad (A held: the online race's own board says the lap, the
place and the speed), the race's end, and the lobby page again. Every step by the tree's ids and the program's
`state` (race.online, race.lap, race.speed, race.racers), never a log line.

Its old form: app/tools/seam-online.sh (a lobby's race set up behind the demo is the race its recording holds):
the program started with no menu (`--race-from race.win --demo --lobby ws://WSL_IP:PORT/ws --config base.json` with
the launch text's "debug": {"autopilot": true, "trace": ..., "traceStates": ...}), 9 Online.Bots (--ai) to fill the
lobby and vote, the race driven by the core's autopilot, then its recording played in a fresh process; read back from
the log's lines and the two traces. (`--lobby-script FILE`, net/README.md "The test hook", drives the same link by its
acts with no menu at all; no committed script uses it.)
  port/native/driver/drive run port/native/driver/tests/migrated/test_lobby_race.py [--size 2560x1440] [--owner-data]"""
import os

from piconet_driver import expect
from piconet_driver.lobby import LocalServer, address

PORT = int(os.environ.get('MIGRATE_PORT', '47966'))
START = {'args': ['--lobby', address(PORT)]}


def recordings(game):
    """the race recordings (.fzrp) anywhere in the sandbox"""
    return {os.path.join(d, f) for d, _, fs in os.walk(game.sandbox.path) for f in fs if f.endswith('.fzrp')}


def test_lobby_race_and_back(game):
    # the test server (1 lap of course 1, CPUs always, one voter enough) and, for a Windows game, the relay's UDP
    # bridged: piconet_driver/lobby.py, the one way a driver test gets a lobby on this PC
    linux = game.hello.get('platform') == 'linux'
    with LocalServer(PORT, name='driver-migrate', laps=1, course=1, vote_seconds=5, choose_seconds=30, voting_minimum=1,
                     cpu_fill='always', straggler_wait_seconds=10, bridge=not linux) as server:
        try:
            # ONLINE > QUICK PLAY > JOIN: the lobby, the player's own row in the roster
            game.wait(page='main')
            before = recordings(game)                  # (--owner-data's copy holds the owner's own races)
            game.find(id='main/online').press()
            game.wait(page='online')
            game.find(id='online/quick_play').press()
            game.wait(page='quick')
            expect(game.find(id='quick/hero/join')).visible(frames=1200)
            game.find(id='quick/hero/join').press()
            game.wait(page='lobby', frames=1200)
            # the lobby: the roster, the player's own row alone (a free seat draws none), READY; with one voter enough the server may start the
            # match as the seat is taken, and the machine sheet comes up at once (its choice by the pad's A)
            game.wait(until={'any': [{'node': {'id': 'lobby/roster'}}, {'node': {'id': 'lobby/machines'}}]}, frames=300)
            if game.all(id='lobby/machines').count == 0:
                seats = game.all(role='slot', under='lobby/roster')
                assert seats.count == 1, game.tree().outline()
                mine = [n for n in seats.nodes() if 'checked' in (n.get('is') or [])]
                assert len(mine) == 1, [n.get('id') for n in mine]
                ready = game.find(id='lobby/ready')
                ready.press()
                game.wait(until={'any': [{'node': {'id': 'lobby/ready'}, 'is': ['checked']},
                                         {'node': {'id': 'lobby/machines'}}]}, frames=300)
            # the machine sheet: the focused machine chosen (A), the sheet goes
            # (--choose-seconds 30: the sheet stays up long enough for the test's look and A; with 5 the sheet closed on
            # the server's clock before the look, and at 2560x1440 before the READY wait saw it)
            game.wait(until={'node': {'id': 'lobby/machines/grid'}, 'is': ['focused']}, frames=60 * 40)
            chosen = next((n for n in game.all(under='lobby/machines/grid').nodes() if 'focused' in (n.get('is') or [])), {})
            assert chosen.get('label'), f'no machine focused on the sheet: {game.tree().outline()}'
            game.pad().press('a')
            game.wait(gone={'id': 'lobby/machines'}, frames=60 * 40)
            # the race: our parts over it (the course map) and `state`; A held, the machine moves
            game.wait(node={'id': 'race/map'}, frames=60 * 60)
            game.wait(state=[('race.online', '==', True), ('scene.loading', '==', False)], frames=60 * 30)
            pad = game.pad()
            pad.hold('a')
            game.wait(state=('race.speed', '>', 30), frames=60 * 40)
            racing = game.state().race
            assert racing.racers == 30 and 1 <= racing.place <= 30 and racing.laps == 1, racing
            # its end (the player's finish, or the stragglers' wait after the CPUs'): the lobby page again
            game.wait(page='lobby', frames=60 * 150)
            pad.release()
            assert game.state()['race']['online'] is False, game.state()
            recorded = sorted(recordings(game) - before)
            print(f'the machine chosen: {chosen.get("label")}; the race recorded: {recorded}')
            assert len(recorded) == 1, f'the lobby race left {len(recorded)} new recordings in the sandbox: {recorded}'
            # the lobby again: READY and the player's seat, or (one voter enough, CPUs fill it: the server's next match
            # may be on already, as smoke/test_online.py meets it) that match's machine sheet, closed with B
            game.wait(until={'any': [{'node': {'id': 'lobby/ready'}}, {'node': {'id': 'lobby/machines'}}]}, frames=600)
            if game.all(id='lobby/machines').count:
                print('back in the lobby: the next match\'s machine sheet is up already (closed with B)')
                game.pad().press('b')
                game.wait(gone={'id': 'lobby/machines'}, frames=300)
            else:
                mine = [n for n in game.all(role='slot', under='lobby/roster').nodes() if 'checked' in (n.get('is') or [])]
                assert len(mine) == 1, [n.get('id') for n in mine]
        except Exception as e:
            raise AssertionError(f'{e}\nthe server said:\n{server.tail()}') from e
