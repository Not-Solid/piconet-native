# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Piconet TV's notice to players (handbook/app.md "Piconet TV"): on a test server of this PC's own that names a
broadcast channel, the lobby's recording light (LIVE ON PICONET TV, beside the lobby's clock) only while a TV (a second
game, started here as Piconet TV with the test server's test broadcaster key) watches that Quick Play lobby; never in a
custom lobby. Quick Play's own page says nothing about the TV. Pictures by game.shot.
  port/native/driver/drive run port/native/driver/tests/tree/test_tv_notice.py --exe OUT"""
import json
import os

from piconet_driver import Game, expect
from piconet_driver.lobby import LocalServer, address, tv_key_file

PORT = int(os.environ.get('TV_NOTICE_PORT', '47966'))
ADDRESS = address(PORT)
CHANNEL = 'twitch.tv/piconet_fz'
START = {'args': ['--lobby', ADDRESS, '--lobby-name', 'PLAYER-ONE']}
# the TV's key file: written where the TV game reads it (a Windows game: a folder of this PC's D: drive)
KEY_DIR = os.environ.get('TV_KEY_DIR', '/mnt/d/FZero/tv-2-run')
KEY_AS_GAME = os.environ.get('TV_KEY_AS_GAME', 'D:/FZero/tv-2-run/tv-test-key.txt')


def Server():
    return LocalServer(PORT, name='driver-tv-notice', laps=1, course=1, vote_seconds=60, choose_seconds=30,
                       broadcast_channel=CHANNEL)


def quick(game):
    game.wait(page='main')
    game.find(id='main/online').press()
    game.wait(page='online')
    game.find(id='online/quick_play').press(frames=1800)
    game.wait(page='quick', frames=900)
    expect(game.find(id='quick/hero/join')).visible(frames=1200)
    game.wait(still=30)


def tv_game(game):
    """Piconet TV on the test server (its own sandbox), hidden and muted as every test game: the run's own program and
    start words (`drive run --exe X`, handed to tests as DRIVE_START_OPTS, as test_chat_handover.py takes them)"""
    tv_key_file(KEY_DIR)
    opts = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
    o = {k: v for k, v in opts.items() if k not in ('args', 'settings', 'pictures', 'name', 'trace', 'frames', 'cap_s')}
    return Game.start(name='tv', pictures='off', args=['--tv', ADDRESS, '--tv-key-file', KEY_AS_GAME], frames=600,
                      cap_s=170.0, **o)


def test_light(game):
    with Server():
        quick(game)
        assert not game.all(id='quick/tv').count, game.tree().outline()
        game.shot('quick-channel')
        game.find(id='quick/hero/join').press()
        game.wait(page='lobby', frames=1200)
        game.wait(still=60)
        assert not game.all(id='lobby/status/live').count, game.tree().outline()
        game.shot('lobby-no-tv')
        with tv_game(game):
            expect(game.find(id='lobby/status/live')).visible(frames=2400)
            game.wait(still=30)
            game.shot('lobby-tv-watching')


def test_custom_lobby_no_light(game):
    """a custom lobby of the player's with a TV on the server: no light (the seat takes Quick Play lobbies alone, and
    the light is never drawn in a custom one)"""
    with Server():
        with tv_game(game):
            game.wait(page='main')
            game.find(id='main/online').press()
            game.wait(page='online')
            game.find(id='online/custom_lobbies').press(frames=1800)
            game.wait(page='custom', frames=900)
            game.wait(still=30)
            game.find(id='custom/create').press()
            game.find(id='custom/panel1/create').click()
            game.wait(page='lobby', frames=1200)
            game.wait(still=120)
            assert not game.all(id='lobby/status/live').count, game.tree().outline()
            game.shot('custom-lobby-tv-on-server')
