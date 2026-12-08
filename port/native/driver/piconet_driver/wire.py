# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The wire of PROTOCOL.md version 1: lines of JSON, the key and its MACs, and the handshake's client side.
Pure functions and one line reader; shared by the client (conn.py) and the fake game (fake_game.py)."""
import hashlib
import hmac
import json
import os
import socket

PROTO = 1
MAX_TO_GAME = 64 * 1024          # a line to the game, its "\n" included
MAX_TO_CLIENT = 4 * 1024 * 1024  # a line to the client


def new_key():
    """32 random bytes, as the 64 hex digits PICONET_DRIVER_KEY carries"""
    return os.urandom(32).hex()


def new_nonce():
    return os.urandom(16).hex()


def mac(key_hex, text):
    """HMAC-SHA1 over ASCII text with the key's 32 bytes, 40 lower-case hex digits"""
    return hmac.new(bytes.fromhex(key_hex), text.encode('ascii'), hashlib.sha1).hexdigest()


def game_mac(key_hex, client_nonce, game_nonce, pid, proto):
    return mac(key_hex, f'game\n{client_nonce}\n{game_nonce}\n{pid}\n{proto}')


def client_mac(key_hex, game_nonce, client_nonce):
    return mac(key_hex, f'client\n{game_nonce}\n{client_nonce}')


def same(a, b):
    return isinstance(a, str) and isinstance(b, str) and hmac.compare_digest(a, b)


def encode(obj, limit=MAX_TO_GAME):
    """one object as one line (no line break inside: json.dumps escapes them)"""
    line = (json.dumps(obj, separators=(',', ':'), ensure_ascii=False) + '\n').encode('utf-8')
    if len(line) > limit:
        raise ValueError(f'a line of {len(line)} bytes is over the protocol\'s {limit}')
    return line


class LineError(Exception):
    """a line the framing cannot use: too long, not UTF-8, a NUL"""


class Closed(Exception):
    """the peer closed the connection (EOF) or the socket failed"""


class LineReader:
    """reads one line at a time from a socket, at most LIMIT bytes a line"""

    def __init__(self, sock, limit):
        self.sock, self.limit, self.buf = sock, limit, b''

    def line(self):
        """the next line as text (without its \\n); Closed at the end; LineError for a line the framing refuses"""
        while True:
            i = self.buf.find(b'\n')
            if i >= 0:
                raw, self.buf = self.buf[:i], self.buf[i + 1:]
                if len(raw) + 1 > self.limit:
                    raise LineError(f'a line of {len(raw) + 1} bytes (the limit is {self.limit})')
                if b'\0' in raw:
                    raise LineError('a NUL byte in a line')
                try:
                    return raw.decode('utf-8')
                except UnicodeDecodeError as e:
                    raise LineError(f'a line that is not UTF-8 ({e})')
            if len(self.buf) > self.limit:
                raise LineError(f'a line longer than {self.limit} bytes with no end')
            try:
                chunk = self.sock.recv(65536)
            except socket.timeout:
                raise
            except OSError as e:
                raise Closed(f'the socket failed: {e}')
            if not chunk:
                raise Closed('the peer closed the connection' + (f' ({len(self.buf)} bytes of a line unread)'
                                                                 if self.buf else ''))
            self.buf += chunk


def parse(text):
    """a line as a JSON object, or ValueError saying why not"""
    try:
        obj = json.loads(text)
    except json.JSONDecodeError as e:
        raise ValueError(f'not JSON ({e.msg} at column {e.colno})')
    if not isinstance(obj, dict):
        raise ValueError(f'JSON but not an object ({type(obj).__name__})')
    return obj
