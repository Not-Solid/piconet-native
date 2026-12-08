# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Spectating a lobby's race: L and R follow the racer before and after (the column's hint "L R Racer"), CPUs too.

One bot races a Quick Play lobby of a test server of this PC's own, CPUs filling the field (--cpu-fill always); the game
joins mid-race (it lands on the lobby's column over the menu's race), presses SPECTATE, and then, in the column over the
spectated race and in its Full view (X), presses R and L as each kind of device makes them: an XInput pad's triggers, a
GameCube-type pad's triggers and the keyboard's Q and E. Each press must move the racer followed (state race.followed,
the card replay/card) to another racer: with one player racing among CPUs, L and R stepped the column's roster only (players,
no CPU rows), so they followed nobody new (lobby-0731).
  TREE_SERVICE=~/projects/tv-1-service port/native/driver/drive run port/native/driver/tests/tree/test_lobby_spectate.py --exe OUT
Ports: SPECTATE_PORT (47950) and the next one (the relay)."""
import os

from piconet_driver import expect
from piconet_driver.lobby import Bots, LocalServer, address, build_of, lobby_racing

PORT = int(os.environ.get('SPECTATE_PORT', '47950'))
START = {'args': ['--lobby', address(PORT)]}


def followed(game):
    """the seat the spectated picture follows (state race.followed: the spectator's, app_core_watch)"""
    return (game.state().get('race') or {}).get('followed')


def step(game, press, what):
    """PRESS, then the picture follows another racer within a second (the card shows it: its words for the log)"""
    before = followed(game)
    assert before is not None, f'{what}: no racer followed (state race.followed): {game.state().get("race")}'
    press()
    try:
        game.wait(state=('race.followed', '!=', before), frames=60)
    except Exception as e:
        raise AssertionError(f'{what}: the racer followed stayed seat {before}\n{e}')
    card = game.find(id='replay/card').node() if game.all(id='replay/card').count else {}
    print(f'{what}: seat {before} -> {followed(game)} ({card.get("label")!r}, {card.get("value")!r})', flush=True)


def trigger(pad, side):
    def f():
        pad.trigger(**{side: 1.0})
        pad.game.advance(4)
        pad.trigger(**{side: 0.0})
    return f


def key(game, k):
    return lambda: game.key(k)


def spectate(game):
    """the game joins the lobby while its race runs, then SPECTATE: the column over the spectated race"""
    game.wait(page='main')
    for _ in range(90):   # (the bot's race: the vote's and the choice's seconds, then its start; bounded)
        if lobby_racing(PORT):
            break
        game.advance(60)
    assert lobby_racing(PORT), 'the bot\'s lobby never raced'
    game.find(id='main/online').press()
    game.wait(page='online')
    game.find(id='online/quick_play').press(frames=1800)
    game.wait(page='quick', frames=900)
    expect(game.find(id='quick/hero/join')).visible(frames=1200)
    game.find(id='quick/hero/join').press()
    game.wait(page='lobby', frames=1200)
    expect(game.find(id='lobby/watch_race')).visible(frames=1200)
    game.find(id='lobby/watch_race').press()
    expect(game.find(id='replay/card')).visible(frames=2400)   # (the watch: the card of the racer followed)
    game.wait(state=('scene.loading', '==', False), frames=1800)   # (the world change's load ends: the race's facts)
    game.advance(30)   # (a live race: its tree never stands still)


def test_l_r_follow_every_racer(game):
    exe = os.path.join(game.program.dir, 'piconet-native.exe')
    with LocalServer(PORT, name='driver-spectate', laps=3, course=1, vote_seconds=5, choose_seconds=5, voting_minimum=1,
                     cpu_fill='always', extra=['--allow-ai-inputs']) as server, Bots(PORT, build_of(exe)) as bots:
        try:
            spectate(game)
        except AssertionError as e:
            raise AssertionError(f'{e}\nthe server said:\n{server.tail()}\nthe bots said:\n{bots.tail()}')
        game.shot('column')
        xbox = game.pad(1)
        # the column over the spectated race (app_padowner.c R_WATCH: L, R and the triggers the column's)
        step(game, trigger(xbox, 'right'), 'column, XInput RT')
        step(game, trigger(xbox, 'left'), 'column, XInput LT')
        step(game, key(game, 'E'), 'column, keyboard E')
        step(game, key(game, 'Q'), 'column, keyboard Q')
        # its Full view (X): L and R still step the racer (R_WATCH_FULL)
        xbox.press('x')
        expect(game.find(id='replay/order')).visible(frames=120)   # (the Full view: the race's order, the column gone)
        step(game, trigger(xbox, 'right'), 'Full view, XInput RT')
        step(game, trigger(xbox, 'left'), 'Full view, XInput LT')
        step(game, key(game, 'E'), 'Full view, keyboard E')
        game.shot('full-view')
        # a GameCube-type pad (an SDL GameCube pad: its triggers by their labels) in port 1's place (online the menus read
        # the ports' pads only): in the Full view, then back in the column
        xbox.unplug()
        gc = game.pad(1)
        gc.plug('gamecube')
        step(game, trigger(gc, 'right'), 'Full view, GameCube-type R')
        game.key('X')   # (the column again: the window's X; the driver's 'x' is SDL's west button, a GameCube pad's B)
        expect(game.find(id='replay/order')).gone(frames=120)
        step(game, trigger(gc, 'left'), 'column, GameCube-type L')
        step(game, trigger(gc, 'right'), 'column, GameCube-type R')
        game.shot('column-stepped')
