# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A stand-in game that speaks PROTOCOL.md version 1 completely, so the client and the runner are tested without the
program: the handshake (it proves the key first and checks the client's proof), the held clock, a scripted tree of
pages (main, online, lobby with 30 slots, options with a switch, a choice, a field and a disabled button), focus that
moves on the D-pad, the pointer's hits, keys, text, waits with every condition, state, the start report, pictures as
small made-up PNGs, and the events. With --misbehave it fails in one way on purpose (--on CMD, --nth K: on the K-th
request of that command; default the first request after the handshake):

  wrong-mac      the hello's MAC is not the key's            proto N        the hello says protocol N (--proto)
  refuse-proto   refused: proto, speaks [2]                  key-refused    refused: key after the client's proof
  pid-lie        the hello names PID 1                       exit-early     ends with exit 78 before it dials
  no-dial        never dials                                 hang           stops answering (stays alive)
  close          closes the connection without a reply       malformed      a line that is not JSON
  crash          a crash event, then gone                    ending         an ending event, then gone
  slow           every reply --slow-ms late                  bad-id         a reply with another request's id
  fatal          a fatal framing line, then gone             second         dials twice: the second must be refused
  pad-never      pad.plug: 120 frames, then no-pad              hang-event     a hang event, then stops answering
  crash-box      a crash event, then alive (a crash box waiting for a player)
  cover          no reply for --slow-ms ms, the frame still, alive events with presents rising (a start's cover), then the reply
  ring-frozen    no reply, alive events with presents unmoved (a frozen ring)
  frame-stuck    no reply, alive events with presents rising, the frame still for good
--no-window: key, text and mouse answer no-window (a run with no window).

python3 -I fake_game.py --driver PORT [--misbehave X] [--on CMD] [--nth K] [--proto N] [--slow-ms MS] [--free]
    [--no-window]
Needs PICONET_DRIVER_KEY (64 hex digits) and PICONET_DRIVER_OUT (where pictures may be written)."""
import argparse
import json
import os
import socket
import struct
import sys
import time
import zlib

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from piconet_driver import wire  # noqa: E402

ROLES = set('page dialog panel tab list item row button switch choice stepper slider range field slot pip card text '
            'image meter hud unnamed'.split())
CMDS = {'ping': set(), 'clock': {'mode'}, 'advance': {'frames'}, 'pad.plug': {'pad', 'type'}, 'pad.unplug': {'pad'},
        'pad': {'pad', 'buttons', 'lx', 'ly', 'rx', 'ry', 'lt', 'rt'}, 'key': {'key', 'down'}, 'text': {'text'},
        'mouse': {'x', 'y', 'buttons', 'wheel', 'leave'}, 'tree': {'under'}, 'wait': {'until', 'frames'},
        'state': set(), 'report': set(), 'shot': {'file', 'width'}, 'quit': set()}
CHANGE_FRAMES = 10


def log(msg):
    print(msg, flush=True)


class World:
    """the scripted menus"""

    def __init__(self):
        self.frame = 0
        self.page = 'main'
        self.changing = 0
        self.history = []
        self.focus = {'main': 'main/solo', 'online': 'online/quick', 'lobby': 'lobby/leave',
                      'options': 'options/vrr'}
        self.vrr = 'On'
        self.size = '1x'
        self.laps = 3
        self.name = 'PICO'
        self.editing = False
        self.pads = {}            # n: {'buttons': set, 'axes': {}}
        self.prev = set()         # the buttons of all pads at the last frame
        self.keys = set()
        self.prev_keys = set()
        self.mouse = {'x': None, 'y': None, 'buttons': set()}
        self.prev_mouse = set()
        self.last_tree = None
        self.still = 0
        self.text_q = []

    # --- the pages
    def rows(self, page):
        if page == 'main':
            return [('main/solo', 'row', 'SOLO', None), ('main/online', 'row', 'ONLINE', None),
                    ('main/garage', 'row', 'GARAGE', None), ('main/replays', 'row', 'REPLAYS', None),
                    ('main/options', 'row', 'OPTIONS', None)]
        if page == 'online':
            return [('online/quick', 'row', 'QUICK PLAY', None), ('online/custom', 'row', 'CUSTOM LOBBIES', None)]
        if page == 'options':
            return [('options/vrr', 'switch', 'VRR', self.vrr), ('options/size', 'choice', 'SIZE', self.size),
                    ('options/name', 'field', 'NAME', self.name), ('options/reset', 'button', 'RESET', None),
                    ('options/back', 'button', 'BACK', None), ('options/laps', 'stepper', 'LAPS', str(self.laps))]
        if page == 'lobby':
            return [('lobby/leave', 'button', 'LEAVE', None)]
        return []

    def tree(self):
        p = self.page
        nodes = [{'id': p, 'role': 'page', 'label': p.upper(), 'rect': [0, 0, 1, 1], 'is': []}]
        rows = self.rows(p)
        lst = f'{p}/menu'
        nodes.append({'id': lst, 'role': 'list', 'label': '', 'rect': [0.1, 0.2, 0.5, 0.2 + 0.1 * len(rows)],
                      'is': [], 'parent': p, 'count': len(rows), 'first': 0})
        for i, (nid, role, label, value) in enumerate(rows):
            nd = {'id': nid, 'role': role, 'label': label, 'rect': [0.1, 0.2 + 0.1 * i, 0.5, 0.29 + 0.1 * i],
                  'is': [], 'parent': lst, 'hit': 100 + i}
            if value is not None:
                nd['value'] = value
            if nid == self.focus.get(p):
                nd['is'].append('focused')
            if nid == 'options/reset':
                nd['is'].append('disabled')
            if nid == 'options/vrr' and self.vrr == 'On':
                nd['is'].append('checked')
            if nid == 'options/name' and self.editing:
                nd['is'].append('editing')
            nodes.append(nd)
        if p == 'lobby':
            nodes.append({'id': 'lobby/slots', 'role': 'panel', 'label': '', 'rect': [0.55, 0.1, 0.95, 0.9], 'is': [],
                          'parent': p})
            for i in range(30):
                taken = i < 3
                nodes.append({'id': f'lobby/slots/{i + 1}', 'role': 'slot', 'label': f'RACER {i + 1}' if taken else '',
                              'rect': [0.55 + 0.2 * (i % 2), 0.1 + 0.026 * (i // 2) * 2, 0.75 + 0.2 * (i % 2),
                                       0.15 + 0.026 * (i // 2) * 2], 'is': [], 'parent': 'lobby/slots',
                              'value': 'taken' if taken else 'empty'})
        return {'frame': self.frame, 'page': p, 'changing': self.changing > 0, 'nodes': nodes}

    def go(self, page):
        log(f'menu: page {page} (from {self.page}) at frame {self.frame}')
        self.history.append(self.page)
        self.page = page
        self.changing = CHANGE_FRAMES

    def back(self):
        if self.editing:
            self.editing = False
        elif self.history:
            self.page = self.history.pop()
            self.changing = CHANGE_FRAMES

    def activate(self, nid):
        go = {'main/online': 'online', 'main/options': 'options', 'online/quick': 'lobby', 'online/custom': 'lobby'}
        if nid in go:
            self.go(go[nid])
        elif nid == 'options/vrr':
            self.vrr = 'Off' if self.vrr == 'On' else 'On'
        elif nid == 'options/size':
            self.step_size(1)
        elif nid == 'options/name':
            self.editing = not self.editing
        elif nid in ('options/back', 'lobby/leave'):
            self.back()

    def step_size(self, d):
        v = ['1x', '2x', '3x']
        self.size = v[(v.index(self.size) + d) % 3]

    def move(self, d):
        if self.changing:
            return
        rows = [r for r in self.rows(self.page) if r[0] != 'options/reset']
        ids = [r[0] for r in rows]
        cur = self.focus.get(self.page)
        if cur not in ids:
            return
        i = ids.index(cur)
        if d in ('dup', 'ddown'):
            j = i + (1 if d == 'ddown' else -1)
            if 0 <= j < len(ids):              # (no wrap: the ends hold)
                self.focus[self.page] = ids[j]
        elif cur == 'options/vrr':
            self.vrr = 'Off' if self.vrr == 'On' else 'On'
        elif cur == 'options/size':
            self.step_size(1 if d == 'dright' else -1)
        elif cur == 'options/laps':           # (a stepper: 1 to 9, the ends hold)
            self.laps = min(9, max(1, self.laps + (1 if d == 'dright' else -1)))

    # --- one frame
    def step(self):
        self.frame += 1
        held = set()
        for p in self.pads.values():
            held |= {f'{b}' for b in p['buttons']}
        new = held - self.prev
        self.prev = held
        newk = self.keys - self.prev_keys
        self.prev_keys = set(self.keys)
        if self.changing:
            self.changing -= 1
        else:
            for b in sorted(new):
                if b in ('dup', 'ddown', 'dleft', 'dright'):
                    self.move(b)
                elif b == 'a':
                    self.activate(self.focus.get(self.page))
                elif b == 'b':
                    self.back()
            for k in sorted(newk):
                m = {'Up': 'dup', 'Down': 'ddown', 'Left': 'dleft', 'Right': 'dright'}
                if k in m:
                    self.move(m[k])
                elif k == 'Enter':
                    self.activate(self.focus.get(self.page))
                elif k == 'Escape':
                    self.back()
            mb = self.mouse['buttons']
            released = self.prev_mouse - mb
            if 'left' in released and self.mouse['x'] is not None:
                hit = self.hit(self.mouse['x'], self.mouse['y'])
                if hit:
                    self.focus[self.page] = hit
                    self.activate(hit)
            for t in self.text_q:
                if self.editing:
                    self.name += t
        self.text_q = []
        self.prev_mouse = set(self.mouse['buttons'])
        t = self.tree()
        key = json.dumps([t['page'], t['changing'], t['nodes']], sort_keys=True)
        self.still = self.still + 1 if key == self.last_tree else 0
        self.last_tree = key

    def hit(self, x, y):
        for nd in self.tree()['nodes']:
            r = nd.get('rect')
            if nd.get('hit') and r[0] <= x <= r[2] and r[1] <= y <= r[3] and 'disabled' not in nd['is']:
                return nd['id']
        return None

    def state(self):
        return {'frame': self.frame, 'frames': {'shown': self.frame, 'steps': 0},
                'scene': {'kind': 'menu', 'course': 1, 'loading': False},
                'race': {'on': False, 'online': False, 'lap': 0, 'laps': 3, 'racers': 0, 'finished': False,
                         'paused': False},             # (no race: no place, speed or pos, never a made-up 0)
                'perf': {'frame_ms_mean': 4.2, 'frame_ms_max': 9.1, 'long_frames': 0, 'since': 0},
                'mem': {'host_mb': 612, 'images': 140}}


REPORT = [{'unit': u, 'decided': d, 'why': w, 'at': 'start'} for u, d, w in (
    ('run', 'player', 'no test word'), ('window', 'hidden', 'RECOMP_NO_SHOW at the start'),
    ('sound', 'muted', '--mute'), ('pads', 'virtual only', 'the driver plugs them'),
    ('disc', 'D:/FZero/F-Zero GX (USA).iso', 'settings.json discPath'), ('paths', 'installed', 'PICONET_* sandbox'),
    ('layout', 'installed', 'no portable.txt'), ('updates', 'off', 'no update feed in a hidden start'),
    ('discord', 'off', 'hidden start'), ('lobby', 'none', 'no --lobby'), ('mods', 'none', 'no mods'),
    ('driver', 'on', '--driver'))]


# --- conditions
def locate(tree, q):
    nodes = tree['nodes']
    by = {n['id']: n for n in nodes}
    out = []
    for n in nodes:
        if 'id' in q and n['id'] != q['id'] or 'role' in q and n['role'] != q['role']:
            continue
        if 'label' in q and n.get('label') != q['label'] or 'label_has' in q and q['label_has'] not in n.get('label', ''):
            continue
        if 'under' in q:
            p, ok = n.get('parent'), False
            while p:
                if p == q['under']:
                    ok = True
                    break
                p = by.get(p, {}).get('parent')
            if not ok:
                continue
        out.append(n)
    return out


class NoState(Exception):
    pass


class Ambiguous(Exception):
    def __init__(self, ms):
        self.ms = ms


def check_loc(q):
    if not isinstance(q, dict) or not q or set(q) - {'id', 'role', 'label', 'label_has', 'under'}:
        raise ValueError(f'a locator: {q!r}')


def holds(w, c, failed):
    """True/False for a condition; false leaves into FAILED with what was there"""
    t = w.tree()
    if not isinstance(c, dict) or len(c) == 0:
        raise ValueError(f'a condition: {c!r}')
    if 'all' in c:
        return all([holds(w, x, failed) for x in c['all']])
    if 'any' in c:
        sub = []
        r = any([holds(w, x, sub) for x in c['any']])
        if not r:
            failed += sub
        return r
    if 'not' in c and len(c) == 1:      # (the combinator; a node condition's "not" is its list of states)
        r = not holds(w, c['not'], [])
        if not r:
            failed.append({'cond': c, 'instead': 'the inner condition held'})
        return r
    if 'page' in c:
        r = t['page'] == c['page'] and not t['changing']
        if not r:
            failed.append({'cond': c, 'instead': {'page': t['page'], 'changing': t['changing']}})
        return r
    if 'node' in c:
        check_loc(c['node'])
        m = locate(t, c['node'])
        if len(m) > 1:
            raise Ambiguous(m)
        r = len(m) == 1 and all(s in m[0]['is'] for s in c.get('is', [])) and \
            not any(s in m[0]['is'] for s in c.get('not', [])) and ('value' not in c or m[0].get('value') == c['value'])
        if not r:
            failed.append({'cond': c, 'instead': m[0] if m else 'no node matches'})
        return r
    if 'gone' in c:
        check_loc(c['gone'])
        m = locate(t, c['gone'])
        if m:
            failed.append({'cond': c, 'instead': [n['id'] for n in m]})
        return not m
    if 'count' in c:
        n = len(locate(t, c['count']))
        r = op(c['op'], n, c['n'])
        if not r:
            failed.append({'cond': c, 'instead': n})
        return r
    if 'state' in c:
        v = w.state()
        for part in c['state'].split('.'):
            v = v.get(part) if isinstance(v, dict) else None
        if v is None:
            raise NoState(c['state'])
        r = op(c['op'], v, c['value'])
        if not r:
            failed.append({'cond': c, 'instead': v})
        return r
    if 'still' in c:
        r = w.still >= c['still']
        if not r:
            failed.append({'cond': c, 'instead': f'still for {w.still} frames'})
        return r
    raise ValueError(f'a condition: {c!r}')


def op(o, a, b):
    try:
        return {'==': a == b, '!=': a != b, '<': a < b, '<=': a <= b, '>': a > b, '>=': a >= b}[o]
    except (KeyError, TypeError):
        raise ValueError(f'op {o!r}')


def png(w, h, rgb):
    raw = b''.join(b'\0' + bytes(rgb) * w for _ in range(h))

    def chunk(t, d):
        c = struct.pack('>I', len(d)) + t + d
        return c + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))


# --- the game
class Fake:
    def __init__(self, a):
        self.a = a
        self.w = World()
        self.count = {}
        self.clock = 'free' if a.free else 'held'
        self.out = os.path.realpath(os.environ.get('PICONET_DRIVER_OUT', '.'))

    def send(self, obj):
        self.sock.sendall(wire.encode(obj, wire.MAX_TO_CLIENT))

    def bad(self, cmd):
        """is this the request to misbehave on"""
        a = self.a
        if not a.misbehave or a.misbehave in ('wrong-mac', 'proto', 'refuse-proto', 'key-refused', 'pid-lie',
                                              'exit-early', 'no-dial', 'slow', 'second', 'pad-never'):
            return False
        self.count[cmd] = self.count.get(cmd, 0) + 1
        self.total = getattr(self, 'total', 0) + 1
        if a.on:
            return cmd == a.on and self.count[cmd] == a.nth
        return self.total == a.nth

    def run(self):
        a = self.a
        key = os.environ.pop('PICONET_DRIVER_KEY', '')
        if len(key) != 64 or any(c not in '0123456789abcdefABCDEF' for c in key):
            log('driver: --driver without a well-formed PICONET_DRIVER_KEY: the program ends')
            sys.exit(78)
        if a.misbehave == 'exit-early':
            log('driver: (fake) ending before the dial, as a refused start does')
            sys.exit(78)
        if a.misbehave == 'no-dial':
            log('driver: (fake) never dialing')
            time.sleep(3600)
        self.sock = socket.create_connection(('127.0.0.1', a.driver), timeout=10)
        if a.misbehave == 'second':
            try:
                s2 = socket.create_connection(('127.0.0.1', a.driver), timeout=5)
                s2.settimeout(5)
                s2.sendall(wire.encode({'driver': 'piconet', 'proto': 1, 'nonce': '0' * 32}))
                got = s2.recv(100)
                log(f'driver: (fake) second dial: accepted, got {got!r}' if got else
                    'driver: (fake) second dial: closed by the client (refused)')
            except OSError as e:
                log(f'driver: (fake) second dial: refused ({e})')
        self.sock.settimeout(10)
        rd = wire.LineReader(self.sock, wire.MAX_TO_GAME)
        hi = wire.parse(rd.line())
        if hi.get('driver') != 'piconet':
            log('driver: the peer is not a driver')
            sys.exit(78)
        if a.misbehave == 'refuse-proto' or hi.get('proto') not in (1,):
            self.send({'refused': {'code': 'proto', 'speaks': [2], 'message': 'this game speaks protocol 2',
                                   'build': 'Piconet 0.8.0 (fake game)', 'commit': 'fakecommit02'}})
            log('driver: refused the client\'s protocol')
            sys.exit(78)
        proto = a.proto if a.misbehave == 'proto' else 1
        pid = 1 if a.misbehave == 'pid-lie' else os.getpid()
        gn = wire.new_nonce()
        m = wire.game_mac(key, hi['nonce'], gn, pid, proto)
        if a.misbehave == 'wrong-mac':
            m = wire.mac('00' * 32, 'game')
        self.send({'hello': {'proto': proto, 'build': 'Piconet 0.7.0 (fake game)', 'commit': 'fake00000000',
                             'pid': pid, 'platform': 'linux', 'nonce': gn, 'mac': m}})
        try:
            au = wire.parse(rd.line())
        except (wire.Closed, ValueError) as e:
            log(f'driver: the connection ended in the handshake: {e}')
            sys.exit(78)
        if a.misbehave == 'key-refused' or not wire.same((au.get('auth') or {}).get('mac'),
                                                         wire.client_mac(key, gn, hi['nonce'])):
            self.send({'refused': {'code': 'key', 'message': 'the client\'s proof is wrong'}})
            log('driver: refused the client\'s key proof')
            sys.exit(78)
        self.send({'ready': {'frame': self.w.frame, 'clock': self.clock, 'lockstep': self.clock == 'held'}})
        log('driver: ready (fake game)')
        self.sock.settimeout(None)
        while True:
            try:
                text = rd.line()
            except wire.LineError as e:
                self.send({'fatal': {'code': 'framing', 'message': str(e)}})
                log(f'driver: the connection ended: {e}')
                sys.exit(0)
            except wire.Closed as e:
                log(f'driver: the connection ended: {e}')
                sys.exit(0)
            try:
                req = wire.parse(text)
            except ValueError as e:
                self.send({'id': None, 'ok': False, 'frame': self.w.frame,
                           'error': {'code': 'bad-json', 'message': str(e)}})
                continue
            self.handle(req)

    def reply(self, rid, **kw):
        if self.a.misbehave == 'slow':
            time.sleep(self.a.slow_ms / 1000)
        self.send({'id': rid, 'ok': True, 'frame': self.w.frame, **kw})

    def error(self, rid, code, message, **kw):
        self.send({'id': rid, 'ok': False, 'frame': self.w.frame, 'error': {'code': code, 'message': message, **kw}})

    def handle(self, req):
        rid, cmd = req.get('id'), req.get('cmd')
        if not isinstance(rid, int) or isinstance(rid, bool) or rid < 0:
            return self.error(None, 'bad-value', 'no integer id from 0')
        if cmd not in CMDS:
            return self.error(rid, 'unknown-cmd', f'no command {cmd!r}')
        extra = set(req) - {'id', 'cmd'} - CMDS[cmd]
        if extra:
            return self.error(rid, 'unknown-member', f'{cmd} has no member {sorted(extra)[0]!r}')
        if self.bad(cmd):
            mb = self.a.misbehave
            log(f'driver: (fake) misbehaving at {cmd} (request {rid}): {mb}')
            if mb in ('hang', 'hang-event'):
                if mb == 'hang-event':          # (the game's own hang watch speaks first, as app_hang.c does)
                    self.send({'event': 'hang', 'ms': 5000, 'why': 'no frame for 5 s (fake)', 'dump': None})
                while True:
                    time.sleep(1)
            if mb == 'close':
                self.sock.close()
                sys.exit(3)
            if mb == 'malformed':
                self.sock.sendall(b'this is not json\n')
                time.sleep(30)
                sys.exit(3)
            if mb in ('crash', 'crash-box'):
                self.send({'event': 'crash', 'line': 'app: memory fault at 0x00000010 in menu_draw (fake)',
                           'dump': os.path.join(self.out, 'crash-fake.dmp') if mb == 'crash' else None})
                log('app: memory fault at 0x00000010 in menu_draw (fake)')
                if mb == 'crash-box':          # (Linux, a shown start: the crash's box waits for a player)
                    while True:
                        time.sleep(1)
                sys.exit(3)
            if mb == 'ending':
                self.send({'event': 'ending', 'why': 'the window was closed', 'exit': 0})
                log('app: the program ends: the window was closed')
                sys.exit(0)
            if mb == 'bad-id':
                return self.send({'id': rid + 7, 'ok': True, 'frame': self.w.frame})
            if mb in ('cover', 'ring-frozen', 'frame-stuck'):
                # (render1-a3r15) the start held under the cover: no reply, the frame stands, the alive events every 0.5 s
                # (app_driver.c): 'cover' presents for --slow-ms ms and then answers; 'ring-frozen' stops presenting (a
                # frozen ring); 'frame-stuck' presents for good (the frame's own bound ends it)
                t_end = time.monotonic() + self.a.slow_ms / 1000
                presents = 1000
                while mb != 'cover' or time.monotonic() < t_end:
                    presents += 0 if mb == 'ring-frozen' else 30
                    self.send({'event': 'alive', 'presents': presents, 'frame': self.w.frame})
                    time.sleep(0.5)
            if mb == 'fatal':
                self.send({'fatal': {'code': 'framing', 'message': 'a NUL in a line (fake)'}})
                sys.exit(3)
        try:
            return getattr(self, 'c_' + cmd.replace('.', '_'))(rid, req)
        except Ambiguous as e:
            return self.error(rid, 'ambiguous', f'{len(e.ms)} nodes match', matches=e.ms)
        except NoState as e:
            return self.error(rid, 'no-state', f'the program cannot say state {e.args[0]} now: it is left out')
        except ValueError as e:
            return self.error(rid, 'bad-value', str(e))

    def c_ping(self, rid, r):
        self.reply(rid)

    def c_clock(self, rid, r):
        if r.get('mode') not in ('held', 'free'):
            raise ValueError('mode: held or free')
        self.clock = r['mode']
        self.reply(rid, clock=self.clock)

    def frames(self, r, k='frames'):
        n = r.get(k)
        if not isinstance(n, int) or not 1 <= n <= 36000:
            raise ValueError(f'{k}: 1..36000')
        return n

    def c_advance(self, rid, r):
        for _ in range(self.frames(r)):
            self.w.step()
        self.reply(rid)

    def pad_n(self, r):
        n = r.get('pad')
        if not isinstance(n, int) or not 1 <= n <= 4:
            raise ValueError('pad: 1..4')
        return n

    def c_pad_plug(self, rid, r):
        n = self.pad_n(r)
        t = r.get('type', 'xbox')
        if t not in ('xbox', 'playstation', 'switch', 'gamecube', 'steam'):
            raise ValueError('type')
        if self.a.misbehave == 'pad-never':      # (the input module never opens it: 120 frames, then no-pad)
            for _ in range(120):
                self.w.step()
            return self.error(rid, 'no-pad', f'pad {n} was not opened by the input module within 120 frames')
        waited = 0
        if n not in self.w.pads:                  # (the reply waits until the input module has opened it: 2 frames)
            for _ in range(2):
                self.w.step()
                waited += 1
        self.w.pads[n] = {'buttons': set(), 'axes': {}}
        self.reply(rid, name=f'Fake {t} pad {n}', frames=waited)

    def c_pad_unplug(self, rid, r):
        n = self.pad_n(r)
        if n not in self.w.pads:
            return self.error(rid, 'no-pad', f'no pad {n} plugged')
        del self.w.pads[n]
        self.reply(rid)

    def c_pad(self, rid, r):
        n = self.pad_n(r)
        if n not in self.w.pads:
            return self.error(rid, 'no-pad', f'no pad {n} plugged')
        if 'buttons' in r:
            bs = r['buttons']
            ok = {'a', 'b', 'x', 'y', 'back', 'guide', 'start', 'ls', 'rs', 'lb', 'rb', 'dup', 'ddown', 'dleft', 'dright'}
            if not isinstance(bs, list) or set(bs) - ok:
                raise ValueError(f'buttons: {bs!r}')
            self.w.pads[n]['buttons'] = set(bs)
        for k in ('lx', 'ly', 'rx', 'ry', 'lt', 'rt'):
            if k in r:
                self.w.pads[n]['axes'][k] = r[k]
        self.reply(rid)

    def c_key(self, rid, r):
        if self.a.no_window:
            return self.error(rid, 'no-window', 'this run has no window to take keys')
        k = r.get('key')
        if not isinstance(k, str) or not isinstance(r.get('down'), bool):
            raise ValueError('key and down')
        (self.w.keys.add if r['down'] else self.w.keys.discard)(k)
        self.reply(rid)

    def c_text(self, rid, r):
        if self.a.no_window:
            return self.error(rid, 'no-window', 'this run has no window to take typing')
        if not isinstance(r.get('text'), str):
            raise ValueError('text')
        self.w.text_q.append(r['text'])
        self.reply(rid)

    def c_mouse(self, rid, r):
        if self.a.no_window:
            return self.error(rid, 'no-window', 'this run has no window to take the pointer')
        m = self.w.mouse
        if r.get('leave'):
            m['x'] = m['y'] = None
        for k in ('x', 'y'):
            if k in r:
                m[k] = r[k]
        if 'buttons' in r:
            m['buttons'] = set(r['buttons'])
        self.reply(rid)

    def c_tree(self, rid, r):
        t = self.w.tree()
        if 'under' in r:
            ids = {r['under']}
            keep = []
            for n in t['nodes']:
                if n['id'] == r['under'] or n.get('parent') in ids:
                    ids.add(n['id'])
                    keep.append(n)
            if not keep:
                return self.error(rid, 'no-node', f'no node {r["under"]!r}')
            t['nodes'] = keep
        self.reply(rid, tree=t)

    def c_wait(self, rid, r):
        n = self.frames(r)
        c = r.get('until')
        waited = 0
        while True:
            failed = []
            if holds(self.w, c, failed):
                return self.reply(rid, waited=waited)
            if waited >= n:
                return self.error(rid, 'timeout', f'the condition did not hold within {n} frames', until=c,
                                  failed=failed, waited=waited, tree=self.w.tree())
            self.w.step()
            waited += 1

    def c_state(self, rid, r):
        self.reply(rid, state=self.w.state())

    def c_report(self, rid, r):
        self.reply(rid, report=REPORT)

    def c_shot(self, rid, r):
        f = r.get('file')
        if not isinstance(f, str):
            raise ValueError('file')
        plain = 5 <= len(f) <= 128 and f[0] != '.' and f.endswith('.png') and \
            all(c.isascii() and (c.isalnum() or c in '-_.') for c in f)
        if not plain:     # (as the game's app_driver_proto.c: a plain name, no folder)
            return self.error(rid, 'bad-path', f'"file" must be a plain name inside PICONET_DRIVER_OUT, not {f!r}')
        p = os.path.join(self.out, f)
        self.w.step()                         # (the next shown picture: exactly one frame passes, PROTOCOL.md `shot`)
        width = r.get('width', 1408)
        h = width * 896 // 1408
        colour = {'main': (20, 40, 160), 'online': (20, 140, 60), 'lobby': (160, 80, 20), 'options': (90, 90, 90)}
        with open(p, 'wb') as fh:
            fh.write(png(min(width, 160), min(h, 102), colour.get(self.w.page, (0, 0, 0))))
        self.reply(rid, file=f, width=width, height=h)

    def c_quit(self, rid, r):
        self.reply(rid)
        self.send({'event': 'ending', 'why': 'the driver asked (quit)', 'exit': 0})
        log('app: the program ends (quit)')
        self.sock.close()
        sys.exit(0)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--driver', type=int, required=True)
    ap.add_argument('--misbehave')
    ap.add_argument('--on')
    ap.add_argument('--nth', type=int, default=1)
    ap.add_argument('--proto', type=int, default=2)
    ap.add_argument('--slow-ms', type=int, default=500)
    ap.add_argument('--free', action='store_true')
    ap.add_argument('--no-window', action='store_true')
    a = ap.parse_args()
    log(f'Piconet 0.7.0 (fake game) pid {os.getpid()}')
    try:
        Fake(a).run()
    except (BrokenPipeError, ConnectionResetError) as e:
        log(f'driver: the connection ended: {e}')
        sys.exit(0)


if __name__ == '__main__':
    main()
