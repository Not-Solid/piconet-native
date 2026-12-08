# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The client's end of the connection (PROTOCOL.md): a listener on 127.0.0.1 that takes exactly one game, the
handshake, then one request at a time with a wall-clock watchdog beside it, and the game's events."""
import queue
import select
import socket
import threading
import time

from . import ports, wire
from .errors import GameEnded, GameHung, HandshakeError, ProtocolError, StartError


class Listener:
    """a listener on 127.0.0.1 (never another address) for exactly one game, on a port by the port rule
    (ports.py: for a Windows game outside Windows' excluded ranges and its listeners; else any free one)"""

    def __init__(self, for_windows=False):
        self.sock = ports.listen(for_windows)
        self.port = self.sock.getsockname()[1]

    def accept(self, timeout_s, still_starting):
        """the first peer that dials, within TIMEOUT_S. STILL_STARTING() is asked every 0.2 s and raises when the game
        ended before it dialed. The listener is closed at once after the accept (or the failure): one peer only."""
        try:
            t0 = time.monotonic()
            while True:
                left = timeout_s - (time.monotonic() - t0)
                if left <= 0:
                    raise StartError(f'the game did not dial the driver\'s port 127.0.0.1:{self.port} within '
                                     f'{timeout_s:.0f} s of its start (it was started with --driver {self.port})')
                r, _, _ = select.select([self.sock], [], [], min(0.2, left))
                if r:
                    peer, addr = self.sock.accept()
                    return peer, addr
                still_starting()
        finally:
            self.close()

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass


def handshake(peer, key, timeout_s=10.0, check_pid=None):
    """PROTOCOL.md "Handshake", the client's side. Returns (hello, ready). The game's MAC is checked before ours is
    sent, so a peer without the key learns nothing. CHECK_PID(pid, hello) raises when the hello's pid is not the
    game this client started."""
    peer.settimeout(timeout_s)
    rd = wire.LineReader(peer, wire.MAX_TO_CLIENT)
    cn = wire.new_nonce()

    def read(step):
        try:
            text = rd.line()
        except socket.timeout:
            raise HandshakeError(f'the game sent no {step} within {timeout_s:.0f} s of the handshake\'s start')
        except wire.Closed as e:
            raise HandshakeError(f'the connection closed before the game\'s {step}: {e}')
        except wire.LineError as e:
            raise HandshakeError(f'the game\'s {step} could not be read: {e}')
        try:
            return wire.parse(text)
        except ValueError as e:
            raise HandshakeError(f'the game\'s {step} is {e}: {text[:200]!r}')

    peer.sendall(wire.encode({'driver': 'piconet', 'proto': wire.PROTO, 'nonce': cn}))
    msg = read('hello')
    if 'refused' in msg:
        r = msg['refused'] if isinstance(msg['refused'], dict) else {}
        if r.get('code') == 'proto':
            raise HandshakeError(
                f'the game refused this client\'s protocol version {wire.PROTO}: it speaks {r.get("speaks")} '
                f'(game build {r.get("build", "not said")}, commit {r.get("commit", "not said")}). '
                f'Use the client from the game\'s own commit (port/native/driver of that commit). '
                f'The game said: {r.get("message", "")}', speaks=r.get('speaks'), commit=r.get('commit'))
        raise HandshakeError(f'the game refused the handshake ({r.get("code")}): {r.get("message", "")}')
    hello = msg.get('hello')
    if not isinstance(hello, dict):
        raise HandshakeError(f'the game\'s first line is not a hello: {str(msg)[:200]}')
    for k, t in (('proto', int), ('pid', int), ('nonce', str), ('mac', str), ('commit', str)):
        if not isinstance(hello.get(k), t):
            raise HandshakeError(f'the game\'s hello has no {k} of type {t.__name__}: {str(hello)[:300]}')
    if hello['proto'] != wire.PROTO:
        raise HandshakeError(
            f'the game speaks protocol version {hello["proto"]}, this client {wire.PROTO} '
            f'(game build {hello.get("build", "?")}, commit {hello["commit"]}). '
            f'Use the client from the game\'s own commit (port/native/driver of commit {hello["commit"]}).',
            game_proto=hello['proto'], commit=hello['commit'])
    want = wire.game_mac(key, cn, hello['nonce'], hello['pid'], hello['proto'])
    if not wire.same(hello['mac'], want):
        raise HandshakeError(
            'the peer that dialed proved a wrong key: it is not the game this client started with its key '
            f'(hello pid {hello["pid"]}, commit {hello["commit"]}). Nothing was sent to it.')
    if check_pid:
        check_pid(hello['pid'], hello)
    peer.sendall(wire.encode({'auth': {'mac': wire.client_mac(key, hello['nonce'], cn)}}))
    msg = read('ready')
    if 'refused' in msg:
        r = msg['refused'] if isinstance(msg['refused'], dict) else {}
        raise HandshakeError(f'the game refused this client\'s key proof ({r.get("code")}): {r.get("message", "")}'
                             ' (the game proved the same key first, so the client\'s MAC was computed wrong)')
    ready = msg.get('ready')
    if not isinstance(ready, dict) or not isinstance(ready.get('frame'), int):
        raise HandshakeError(f'the game\'s answer to the key proof is not a ready: {str(msg)[:200]}')
    peer.settimeout(None)
    return hello, ready, rd


class Connection:
    """requests and replies after the handshake. One request at a time; ids rise by one from 1. The reader thread
    sorts the game's lines into replies and events; a line the protocol does not allow is kept as the reason the
    connection is unusable."""

    def __init__(self, peer, reader, on_event=None):
        self.peer, self.reader = peer, reader
        self.replies = queue.Queue()
        self.events = []                 # every event, in order
        self.event_times = []            # when each came (monotonic)
        self.hang_grace_s = 15.0         # a `hang` event during a request: its reply is waited for this long more
        self.crash_grace_s = 30.0        # a `crash` event: the process's end is waited for this long at most (a
                                         # Windows dump takes up to 25 s; a shown start's crash box waits for a player)
        # (render1-a3r15) the game's alive events (PROTOCOL.md): a request past its bound is waited for on while the game's
        # presents move (a start held under the cover answers nothing, its ring presents); it ends on no new present for
        # present_gap_s, or the game's frame unmoved for frame_still_s, or the game's wall-clock cap (send's cap_s)
        self.present_gap_s = 2.0
        self.frame_still_s = 120.0
        self.alive = None                # the last alive event's (presents, frame)
        self.present_moved_at = None     # when its presents last rose (monotonic; None: no rise seen yet)
        self.frame_moved_at = None       # when its frame last changed (from the first alive event)
        self.hung_alive = None           # why the last GameHung's wait was not extended (words), None when no alive came
        self.on_event = on_event
        self.next_id = 1
        self.closed_why = None           # why the line went (a Closed / LineError text / a malformed line)
        self.lock = threading.Lock()
        self.thread = threading.Thread(target=self._read, name='driver-reader', daemon=True)
        self.thread.start()

    def _read(self):
        while True:
            try:
                text = self.reader.line()
            except wire.Closed as e:
                self._end(f'{e}')
                return
            except wire.LineError as e:
                self._end(f'the game sent a line the framing cannot read: {e}')
                return
            except OSError as e:
                self._end(f'the socket failed: {e}')
                return
            try:
                msg = wire.parse(text)
            except ValueError as e:
                self._end(f'the game sent a line that is {e}: {text[:200]!r}', protocol=True)
                return
            if msg.get('event') == 'alive':      # (kept as its state, not in the event list: two a second)
                p, f = msg.get('presents'), msg.get('frame')
                if not isinstance(p, int) or not isinstance(f, int) or isinstance(p, bool) or isinstance(f, bool):
                    self._end(f'the game sent an alive event without integer presents and frame: {text[:200]!r}', protocol=True)
                    return
                now = time.monotonic()
                with self.lock:
                    if self.alive is not None and p > self.alive[0]:
                        self.present_moved_at = now
                    if self.alive is None or f != self.alive[1]:
                        self.frame_moved_at = now
                    self.alive = (p, f)
                continue
            if 'event' in msg:
                self.events.append(msg)
                self.event_times.append(time.monotonic())
                if self.on_event:
                    try:
                        self.on_event(msg)
                    except Exception:
                        pass
                continue
            if 'fatal' in msg:
                f = msg['fatal'] if isinstance(msg['fatal'], dict) else {}
                self._end(f'the game closed the connection with a fatal {f.get("code")}: {f.get("message")}',
                          protocol=True)
                return
            if 'id' in msg:
                self.replies.put(msg)
                continue
            self._end(f'the game sent an object that is neither a reply nor an event: {text[:200]!r}', protocol=True)
            return

    def _end(self, why, protocol=False):
        with self.lock:
            if self.closed_why is None:
                self.closed_why = why
                self.protocol_fault = protocol
        self.replies.put(None)

    def _alive_why(self, now):
        """None while the game's presents move (a new one within present_gap_s, its frame moved within frame_still_s);
        else why not, in words"""
        with self.lock:
            alive, pm, fm = self.alive, self.present_moved_at, self.frame_moved_at
        if alive is None:
            return 'no alive event came (no presents counted)'
        if pm is None or now - pm >= self.present_gap_s:
            return (f'no new present for {now - pm:.1f} s' if pm is not None else 'no present seen to move') + \
                f' (presents {alive[0]}, frame {alive[1]})'
        if now - fm >= self.frame_still_s:
            return f'the game\'s frame unmoved at {alive[1]} for {now - fm:.0f} s while its presents moved (presents {alive[0]})'
        return None

    def send(self, cmd, members, bound_s, describe, cap_s=None):
        """one request; its reply (ok or not) within BOUND_S seconds of wall time, else GameHung. Past BOUND_S the wait
        goes on while the game's alive events show its presents moving (_alive_why), never past CAP_S (the game's
        wall-clock cap; None: no extension). DESCRIBE() says what the test was doing, for the messages."""
        if self.closed_why is not None:
            raise GameEnded(f'the connection to the game is gone ({self.closed_why}) before {describe()}')
        rid = self.next_id
        self.next_id += 1
        req = {'id': rid, 'cmd': cmd}
        req.update(members)
        line = wire.encode(req)
        try:
            self.peer.sendall(line)
        except OSError as e:
            self._end(f'the send failed: {e}')
            raise GameEnded(f'the game\'s connection failed while sending {cmd} ({e}) during {describe()}')
        t0 = time.monotonic()
        n_events = len(self.events)
        crashed = None
        hang_seen = False
        self.hung_alive = None
        while True:
            for i in range(n_events, len(self.events)):   # (the game says it hangs: no full watchdog for that)
                if self.events[i].get('event') == 'hang':
                    bound_s = min(bound_s, self.event_times[i] - t0 + self.hang_grace_s)
                    hang_seen = True
            n_events = len(self.events)
            if crashed is None:                           # (a crash, before this request or during it)
                crashed = next((i for i, e in enumerate(self.events) if e.get('event') == 'crash'), None)
                if crashed is not None:
                    bound_s = min(bound_s, self.event_times[crashed] - t0 + self.crash_grace_s)
            now = time.monotonic()
            left = bound_s - (now - t0)
            if left <= 0 and crashed is None and not hang_seen and cap_s is not None and now - t0 < cap_s:
                why = self._alive_why(now)           # (past the bound: on while the presents move, to the cap at most)
                if why is None:
                    left = min(0.5, cap_s - (now - t0))
                else:
                    self.hung_alive = why if self.alive is not None else None
            if left <= 0 and crashed is not None:
                raise GameEnded(f'the game said it crashed and its process had not ended {self.crash_grace_s:.0f} s '
                                f'later, while it ran {cmd} (request {rid}) (a shown start\'s crash box waits for a '
                                'player: app_crash.c)', request=req)
            if left <= 0:
                hung = [e for e in self.events if e.get('event') == 'hang']
                raise GameHung(f'no reply to {cmd} (request {rid}) within {bound_s:.0f} s'
                               + (f'; the game said it hung: {hung[-1].get("why")} ({hung[-1].get("ms")} ms without a '
                                  'frame)' if hung else '')
                               + (f'; its alive events: {self.hung_alive}' if self.hung_alive else ''), request=req)
            try:
                msg = self.replies.get(timeout=min(left, 0.5))
            except queue.Empty:
                continue
            if msg is None:
                self.replies.put(None)     # (later sends see the end too)
                kind = ProtocolError if getattr(self, 'protocol_fault', False) else GameEnded
                raise kind(f'the game\'s connection ended while it ran {cmd} (request {rid}): {self.closed_why}',
                           request=req)
            if msg.get('id') != rid:
                raise ProtocolError(f'the game answered request {msg.get("id")} while request {rid} ({cmd}) was the '
                                    f'one asked: {str(msg)[:200]}', request=req)
            if not isinstance(msg.get('ok'), bool) or not isinstance(msg.get('frame'), int):
                raise ProtocolError(f'the game\'s reply to {cmd} has no ok or no frame: {str(msg)[:200]}', request=req)
            return req, msg, time.monotonic() - t0

    def close(self):
        try:
            self.peer.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        try:
            self.peer.close()
        except OSError:
            pass
