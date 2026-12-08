# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The connection: the handshake and the key check both ways, versions, a second peer, and each way a game can
misbehave on the wire. Each ends in a clear failure within a bound, and the fake game's process is ended."""
import json
import os
import socket
import threading
import time

from helpers import fails, fake, gone, has
from piconet_driver import (GameEnded, GameHung, HandshakeError, ProtocolError, StartError, conn, wire)


def test_handshake_and_quit():
    g = fake('ok')
    assert g.hello['commit'] == 'fake00000000' and g.hello['proto'] == 1
    assert g.ready['clock'] == 'held'
    pid = g.proc.pid
    end = g.close(passed=True)
    assert end['quit'] == 'asked' and end['exit'] == 0, end
    assert gone(pid) and end['sandbox'] == 'deleted', end


def test_game_proves_a_wrong_key():
    e = fails(HandshakeError, fake, 'wrongmac', misbehave='wrong-mac')
    has(e.message, 'proved a wrong key', 'not the game this client started', 'Nothing was sent', 'sandbox kept')


def test_client_proof_refused():
    e = fails(HandshakeError, fake, 'keyref', misbehave='key-refused')
    has(e.message, 'refused this client\'s key proof (key)')


def test_peer_without_key_learns_nothing():
    """a peer that is not the game: the client checks its MAC and sends nothing after its opening line"""
    lst = conn.Listener()
    got = []

    def peer():
        s = socket.create_connection(('127.0.0.1', lst.port))
        rd = wire.LineReader(s, wire.MAX_TO_CLIENT)
        got.append(json.loads(rd.line()))
        s.sendall(wire.encode({'hello': {'proto': 1, 'build': 'x', 'commit': 'x', 'pid': 1, 'platform': 'linux',
                                         'nonce': '1' * 32, 'mac': '0' * 40}}))
        try:
            got.append(rd.line())
        except wire.Closed as e:
            got.append(f'closed: {e}')
    t = threading.Thread(target=peer)
    t.start()
    p, _ = lst.accept(5, lambda: None)
    e = fails(HandshakeError, conn.handshake, p, wire.new_key())
    p.close()
    t.join(5)
    has(e.message, 'proved a wrong key')
    assert got[0]['driver'] == 'piconet' and set(got[0]) == {'driver', 'proto', 'nonce'}, got
    assert str(got[1]).startswith('closed'), got      # (no auth line was sent)


def test_hello_of_another_version():
    e = fails(HandshakeError, fake, 'proto', misbehave='proto', proto=2)
    has(e.message, 'protocol version 2', 'this client 1', 'commit fake00000000',
        'Use the client from the game\'s own commit')


def test_game_refuses_our_version():
    e = fails(HandshakeError, fake, 'refproto', misbehave='refuse-proto')
    has(e.message, 'refused this client\'s protocol version 1', 'speaks [2]', 'commit fakecommit02',
        'game build Piconet 0.8.0 (fake game)',
        'Use the client from the game\'s own commit')


def test_hello_names_another_pid():
    e = fails(HandshakeError, fake, 'pidlie', misbehave='pid-lie')
    has(e.message, 'names PID 1', 'not the process this client started')


def test_game_ends_before_dialing():
    e = fails(StartError, fake, 'early', misbehave='exit-early')
    has(e.message, 'ended before it dialed', 'exit 78', 'driver: (fake) ending before the dial')


def test_game_never_dials():
    t0 = time.monotonic()
    e = fails(StartError, fake, 'nodial', misbehave='no-dial', start_bound_s=2)
    has(e.message, 'the program ran 2 s and never dialed the driver', 'a build without the driver')
    assert time.monotonic() - t0 < 10


def test_second_game_on_the_listener():
    g = fake('second', misbehave='second')
    g.advance(1)
    g.close()
    with open(g.trace.log_path) as f:
        log = f.read()
    has(log, 'second dial: ')
    assert 'second dial: accepted' not in log, log


def test_game_hangs():
    g = fake('hang', misbehave='hang', on='wait', watchdog_s=2)
    pid = g.proc.pid
    t0 = time.monotonic()
    e = fails(GameHung, g.wait, page='online', frames=5)
    took = time.monotonic() - t0
    has(e.message, 'the game stopped answering at frame 0 while game.wait(page=\'online\', frames=5)',
        'no reply to wait within 2 s', 'ended by PID', 'misbehaving at wait', 'Dump: none found')
    assert took < 8, took
    assert gone(pid)
    g.close()


def test_cover_presents_extend_the_wait():
    # (render1-a3r15) a start held under the cover: no reply for 6 s past a 2 s watchdog, its ring presenting: waited for
    g = fake('cover', misbehave='cover', on='tree', slow_ms=6000, watchdog_s=2)
    t0 = time.monotonic()
    g.tree()
    took = time.monotonic() - t0
    assert 5.5 < took < 12, took
    g.close()


def test_frozen_ring_still_fires():
    # alive events whose presents stand: the watchdog fires about 2 s after the last present, as before at its bound
    g = fake('ring-frozen', misbehave='ring-frozen', on='wait', watchdog_s=2)
    pid = g.proc.pid
    t0 = time.monotonic()
    e = fails(GameHung, g.wait, page='online', frames=5)
    took = time.monotonic() - t0
    has(e.message, 'no reply to wait within 2 s', 'Its alive events: no present seen to move', 'ended by PID')
    assert took < 8, took
    assert gone(pid)
    g.close()


def test_stuck_frame_still_fires():
    # presents moving while the game's frame stands: the frame's own bound (120 s; 4 s here) ends it
    g = fake('frame-stuck', misbehave='frame-stuck', on='wait', watchdog_s=2)
    g.conn.frame_still_s = 4.0
    pid = g.proc.pid
    t0 = time.monotonic()
    e = fails(GameHung, g.wait, page='online', frames=5)
    took = time.monotonic() - t0
    has(e.message, "Its alive events: the game's frame unmoved at 0 for 4 s while its presents moved", 'ended by PID')
    assert 3.5 < took < 10, took
    assert gone(pid)
    g.close()


def test_connection_closes_mid_request():
    g = fake('close', misbehave='close', on='tree')
    e = fails(GameEnded, g.tree)
    has(e.message, 'the game ended at frame 0 while game.tree()', 'connection ended while it ran tree', 'Exit code 3')
    g.close()


def test_malformed_line():
    g = fake('malformed', misbehave='malformed', on='state')
    e = fails(ProtocolError, g.state)
    has(e.message, 'a line that is not JSON', 'this is not json')
    assert gone(g.proc.pid)
    g.close()


def test_crash_event():
    g = fake('crash', misbehave='crash', on='advance')
    e = fails(GameEnded, g.advance, 10)
    has(e.message, 'it crashed: app: memory fault at 0x00000010 in menu_draw (fake)', 'crash-fake.dmp')
    g.close()


def test_ending_event():
    g = fake('ending', misbehave='ending', on='advance')
    e = fails(GameEnded, g.advance, 10)
    has(e.message, 'it said it was ending: the window was closed (exit 0)')
    g.close()


def test_slow_replies_within_and_past_the_watchdog():
    g = fake('slow', misbehave='slow', slow_ms=300, watchdog_s=5)
    g.advance(1)                                 # (slow, within the bound: fine)
    g.watchdog_s = 0.1
    e = fails(GameHung, g.advance, 1)
    has(e.message, 'no reply to advance within 0 s')
    g.close()


def test_reply_with_another_id():
    g = fake('badid', misbehave='bad-id', on='state')
    e = fails(ProtocolError, g.state)
    has(e.message, 'while request', 'was the one asked')
    g.close()


def test_fatal_line():
    g = fake('fatal', misbehave='fatal', on='tree')
    e = fails(ProtocolError, g.tree)
    has(e.message, 'fatal framing', 'a NUL in a line (fake)')
    g.close()


def test_framing_limit_to_the_game():
    e = fails(ValueError, wire.encode, {'text': 'x' * (wire.MAX_TO_GAME + 1)})
    has(str(e), 'over the protocol\'s 65536')


def test_listener_is_loopback_and_single():
    lst = conn.Listener()
    assert lst.sock.getsockname()[0] == '127.0.0.1'
    a = socket.create_connection(('127.0.0.1', lst.port))
    p, _ = lst.accept(5, lambda: None)
    try:
        b = socket.create_connection(('127.0.0.1', lst.port), timeout=2)
        b.close()
        raise AssertionError('a second peer could dial after the accept')
    except OSError:
        pass
    a.close()
    p.close()


def test_hang_event_cuts_the_watchdog():
    g = fake('hangev', misbehave='hang-event', on='wait', watchdog_s=60)
    g.conn.hang_grace_s = 1.0
    t0 = time.monotonic()
    e = fails(GameHung, g.wait, still=5, frames=10)
    assert time.monotonic() - t0 < 15, time.monotonic() - t0          # (not the 60 s watchdog)
    has(e.message, 'the game stopped answering', 'The game said it hung: no frame for 5 s (fake)', 'ended by PID')
    g.close()


def test_crash_that_stays_is_ended():
    g = fake('crashbox', misbehave='crash-box', on='wait', watchdog_s=60)
    g.conn.crash_grace_s = 1.0
    t0 = time.monotonic()
    e = fails(GameEnded, g.wait, still=5, frames=10)
    assert time.monotonic() - t0 < 15, time.monotonic() - t0          # (not the 60 s watchdog)
    has(e.message, 'it crashed: app: memory fault at 0x00000010 in menu_draw (fake)',
        'its process had not ended 1 s later', 'ended')
    assert e.facts['end']['gone'], e.facts['end']
    g.close()
