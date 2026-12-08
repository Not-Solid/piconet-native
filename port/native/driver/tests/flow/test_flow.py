# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""THE FLOW WALK (render1-vk166, render1-vk169; README.md beside this file): every state a player can be in, every event that can arrive there, as a TABLE.

The walk drives the REAL game through the game driver (pads through SDL's queue, the semantic tree, waits in frames) on a
server of the walker's own (FLOW_PORT and the next port; never the owner's 48300 / 48301, never live, never Fly). A ROUTE is a list of
CELLS; a cell is one row: (state the game is in, event fired there, the action, the rest state the map names for the
answer, a bound in frames). After every cell the GENERAL INVARIANTS are judged (none is written for one screen):
  rest     the game reached the rest state the map names within the cell's bound (no limbo)
  out      at rest, the hints offer a way OUT (toward the main menu): B Back / Leave, START Lobby / pause, a race's pause
  pad      the pad has an owner at rest ([pad] the owner line is not "nothing reads the pad" outside a hand-back)
  world    no change of the world shown went around the one world change (the game's own hand-back counted by name)
  stage    what is shown agrees with the lobby's stage: a player whose lobby races is in it, spectating it, or told it runs
           (the column's lap / Racing plate); one launch of a race while it is held (THE ONE JOIN CHECK)
  checks   no FAILURE line of [pad], [hud], THE SEAT / ONE JOIN / STAND / LIFT / HELD CHECK, [flow], no FAULT; [camera] lines and
           FAILED binds COUNTED per cell (for their owners: render1-vk164, render1-vk163)
  frames   no frame longer than 50 ms outside a load's cover (the driver's perf since the cell's start)
One line per cell ("FLOW CELL route/n state | event | PASS|FAIL inv ... | counts") and the matrix at the end.
Adding a state or an event is one row of ROUTES.

env: ROUTE (a name of ROUTES, or all: README.md), FLOW_PORT, FLOW_OUT, FLOW_QUICKPLAY, FLOW_BOTS_DLL, LOBBY_SERVER_DLL,
FLOW_IDS=1 (every cell prints the tree's ids: for writing rows), RACE_NAME, SETTINGS_FILE, SIZE, RACE_EXTRA_ENV (k=v;k=v), LAPS, VOTE_S,
CHOOSE_S, COUNTDOWN, BOT_COUNT, BOT_VOTERS, VOTE_MIN, SHOTS=1 (the game's own --shots through SL_SHOTS_ARG only)."""
import hashlib
import json
import os
import re
import signal
import subprocess
import sys
import tempfile
import time
import urllib.request

from piconet_driver.game import Game

EXE = os.environ['SWEEP_EXE']
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import flow_stage  # noqa: E402
from flow_lobby import LocalServer, address  # noqa: E402
flow_stage.install(EXE)

ME = os.environ.get('FLOW_OUT') or tempfile.mkdtemp(prefix='flow-')
os.environ['FLOW_OUT'] = ME
OUT = os.path.join(ME, 'drive') + '/'
PORT = int(os.environ.get('FLOW_PORT', '51700'))
assert PORT not in (48300, 48301) and not 49151 <= PORT <= 49251, 'the owner\'s test server or a port Windows reserves'
ADMIN_KEY = 'flow-walk-admin-key'   # (the server wants 16 characters at least)
BOTS_DLL = os.path.expanduser(os.environ.get(
    'FLOW_BOTS_DLL', '~/projects/owner-online-test/service/net/src/Online.Bots/bin/Debug/net10.0/Online.Bots.dll'))
QP = os.environ.get('FLOW_QUICKPLAY', '')
ROUTE = os.environ.get('ROUTE', 'mid')
T0 = time.time()
SERVER = None
F_LOAD = 'load'   # (a cell whose answer is a load: its frames are under the start's cover)


def say(s):
    print(f'FLOW {time.time() - T0:6.1f} {s}', flush=True)


# ---------------------------------------------------------------- the server's side
def status():
    try:
        with urllib.request.urlopen(f'http://127.0.0.1:{PORT}/api/status', timeout=2) as r:
            return json.loads(r.read().decode())
    except Exception:  # noqa: BLE001
        return {}


def lobbies():
    return status().get('lobbies', []) or []


def stage_of_lobby():
    lo = lobbies()
    return str(lo[0].get('stage', '')).lower() if lo else 'none'


def lobby_racing():
    return next((lo for lo in lobbies() if str(lo.get('stage', '')).lower() == 'racing'), None)


def admin(path, body):
    req = urllib.request.Request(f'http://127.0.0.1:{PORT}/admin/{path}', data=json.dumps(body).encode(), method='POST',
                                 headers={'Authorization': f'Bearer {ADMIN_KEY}', 'Content-Type': 'application/json'})
    try:
        with urllib.request.urlopen(req, timeout=3) as r:
            ans = r.read().decode()
    except urllib.error.HTTPError as e:   # noqa: F821
        ans = f'HTTP {e.code} {e.read().decode()[:200]}'
    except Exception as e:  # noqa: BLE001
        ans = f'error {e}'
    say(f'ADMIN {path} {body} -> {ans[:200]}')
    return ans


def race_id():
    lo = lobby_racing() or {}
    r = lo.get('race') or {}
    return r.get('matchId') or r.get('id') or lo.get('raceId') or ''


def lobby_id():
    lo = lobbies()
    return lo[0].get('id', '') if lo else ''


class Bots:
    """test players of the game's own build key, AI-driven (the server's --allow-ai-inputs); ended by their own process
    handle (timeout's), never by name"""

    def __init__(self, seconds, count, voters, extra=()):
        sha = hashlib.sha1(open(EXE, 'rb').read()).hexdigest()
        self.args = ['timeout', '-k', '5', str(seconds), 'dotnet', BOTS_DLL, '--server', address(PORT), '--no-checksums',
                     '--name-prefix', 'BOT', '--count', str(count), '--build', f'{sha}/{sha}/{sha}', '--line', '0.7',
                     '--timeout', str(seconds), '--ai-steady', '--frames', os.environ.get('BOT_FRAMES', '7200'),
                     '--start-voters', str(voters)] + list(extra)
        self.p = None

    def start(self):
        os.makedirs(ME + '/server-run', exist_ok=True)
        self.log = tempfile.NamedTemporaryFile('w+', prefix='bots-', suffix='.log', delete=False, dir=ME + '/server-run')
        self.p = subprocess.Popen(self.args, stdout=self.log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
        say(f'BOTS pid {self.p.pid} log {self.log.name}')
        return self

    def stop(self):
        if not self.p:
            return
        if self.p.poll() is None:
            self.p.terminate()
            try:
                self.p.wait(10)
            except subprocess.TimeoutExpired:
                self.p.kill()
                self.p.wait(5)
        self.log.seek(0)
        say('BOTS said: ' + ' | '.join(self.log.read().splitlines()[-4:]))
        self.log.close()
        self.p = None


# ---------------------------------------------------------------- the game's side: where am I
class Log:
    """the game's log read on from where the last cell left it"""
    FAILS = [('pad', re.compile(r'\[pad\] THE OWNER CHECK FAILURE')), ('hud', re.compile(r'\[hud\].*CHECK FAILURE')),
             ('seat', re.compile(r'THE SEAT CHECK FAILURE')), ('join', re.compile(r'THE ONE JOIN CHECK FAILURE')),
             ('stand', re.compile(r'THE STAND CHECK FAILURE')), ('lift', re.compile(r'THE LIFT CHECK FAILURE')),
             ('flow', re.compile(r'\[flow\] THE FLOW CHECK FAILURE:')), ('fault', re.compile(r'\bFAULT\b')),
             ('nogx', re.compile(r'\[fzr-nogx\] FAILURE at')),
             ('cover', re.compile(r"THE LOAD's COVER CHECK FAILURE")),
             ('leave', re.compile(r'THE LEAVE CHECK.*FAILURE')),   # (render1-vk167: a recording ends where its player leaves)
             ('cut', re.compile(r'left for the cut .*FAILURE')),   # (THE CUT CHECK: a race's files told before its cut)   # (render1-vk165: a world change's picture with no command)   # (the renderer's: a draw with no record; render1-vk163 / vk165)
             ('held', re.compile(r'THE HELD CHECK .*: FAILURE:'))]   # (render1-vk171: told and not held, rows dropped for a model not held)
    COUNTS = [('camera', re.compile(r'\[camera\] THE HAND-OVER CHECK FAILURE')), ('binds', re.compile(r'FAILED immediate bind')),
              ('handback', re.compile(r"the game's own hand-back \(the one exception to the world change: ")),
              ('launch', re.compile(r'launched \(the one launch')), ('waychange', re.compile(r'the way back \(.*\): a world change')),
              ('viewboot', re.compile(r'views: the live lobby view boots')),
              ('kept', re.compile(r'views: the live lobby view goes on out of the lobby'))]

    def __init__(self, path):
        self.path, self.at = path, 0
        self.owner = ''

    def take(self):
        try:
            with open(self.path, 'rb') as f:
                f.seek(self.at)
                text = f.read().decode('utf-8', 'replace').replace('\r', '')
                self.at = f.tell()
        except OSError:
            text = ''
        found = {k: [] for k, _ in self.FAILS}
        counts = {k: 0 for k, _ in self.COUNTS}
        for ln in text.splitlines():
            for k, rx in self.FAILS:
                if rx.search(ln):
                    found[k].append(ln[:220])
            for k, rx in self.COUNTS:
                if rx.search(ln):
                    counts[k] += 1
            m = re.search(r'\[pad\] the owner at frame \d+: (.*)', ln)
            if m:
                self.owner = m.group(1)
        return found, counts


def tree(g):
    try:
        return g.tree() or {}
    except Exception:  # noqa: BLE001
        return {}


def nodes(t):
    """every node of the tree, flat: (id, role, label, value, states)"""
    out = []

    def walk(n, path):
        if not isinstance(n, dict):
            return
        nid = n.get('id')
        if nid:
            out.append((nid, n.get('role'), n.get('label'), n.get('value'), n.get('is') or []))
        for c in n.get('children') or n.get('nodes') or []:
            walk(c, path)
    root = t.get('tree') if isinstance(t, dict) and 'tree' in t else t
    for top in (root.get('nodes') or root.get('children') or []) if isinstance(root, dict) else []:
        walk(top, '')
    return out


def where(g):
    """the state now, as the walker judges it: page, world, the sheets up, the hints offered, the lobby's stage (the
    server's), the game's own flow line when the build says one"""
    st = g.state()
    t = tree(g)
    ns = nodes(t)
    ids = {n[0] for n in ns}
    hints = [(n[0].split('/')[-1], n[2]) for n in ns if '/hints/' in '/' + n[0] + '/' and n[1] == 'button']
    sc, rc = st.get('scene') or {}, st.get('race') or {}
    world = 'load' if sc.get('loading') else ('menu' if sc.get('kind') == 'menu' else
                                              ('online' if rc.get('online') else sc.get('kind', '?')))
    sheets = [s for s in ('vote', 'machines') if any(s in i.split('/') for i in ids)] + \
        (['pause'] if any(n[0].split('/')[-1] == 'pause' and 'open' in n[4] for n in ns) else [])
    w = {'page': t.get('page') if isinstance(t, dict) else None, 'changing': bool(t.get('changing')), 'world': world, 'sheets': sheets, 'hints': hints,
         'ids': ids, 'race': rc, 'told': next((str(n[3] or n[2] or 'said') for n in ns if n[0] == 'told' or n[0].endswith('/told')), None), 'flow': st.get('flow'), 'frame': st.get('frame'), 'perf': st.get('perf') or {}}
    return w


def short(w):
    f = w.get('flow') or {}
    h = ','.join(f'{k}:{v}' for k, v in w['hints'][:8])
    extra = (f" flow[{f.get('where', '')}]" if f else '') + (f" told[{w['told'][:90]}]" if w.get('told') else '')
    return f"page={w['page']} world={w['world']} sheets={'+'.join(w['sheets']) or '-'} hints=[{h}]{extra}"


# ---------------------------------------------------------------- the rest states the map names (predicates on where())
def at_page(*pages):
    return lambda w: w['page'] in pages and w['world'] != 'load'


def spectating(w):
    f = (w.get('flow') or {}).get('where', '')
    if f:
        return 'world the lobby\'s race, spectated' in f and ', a load' not in f
    return w['world'] == 'online' and ('race/lobby/ready' in w['ids'] or any(i.startswith('race/lobby') for i in w['ids']))


def watching_own(w):
    """the watch over the player's OWN race (a cut, a finish while others race on: the watch's column or its Full view
    over "the lobby's race, raced"), the rest the route's next cell ('watch-own', START Lobby) names"""
    f = (w.get('flow') or {}).get('where', '')
    return "world the lobby's race, raced" in f and "top the watch's" in f and ', a load' not in f


def racing(w):
    return w['world'] == 'online' and not spectating(w) and 'pause' not in w['sheets']


def column(w):   # the lobby's column over the menu's race
    return w['page'] == 'lobby' and w['world'] == 'menu'


def paused(w):
    return w['world'] == 'online' and 'pause' in w['sheets']


def sheet(name):
    return lambda w: name in w['sheets']


def has(node_id):
    return lambda w: node_id in w['ids']


def gone(node_id):
    return lambda w: node_id not in w['ids']


def all_(*ps):
    return lambda w: all(p(w) for p in ps)


def any_(*ps):
    return lambda w: any(p(w) for p in ps)


# ---------------------------------------------------------------- the actions (events) fired
def pad_press(*b):
    def f(g):
        g.pad().press(*b)
    f.__name__ = '+'.join(b)
    return f


def pad_hold(b, frames):
    def f(g):
        p = g.pad()
        p.hold(b)
        g.advance(frames)
        p.release(b)
    return f


def node_press(nid):
    def f(g):
        g.find(id=nid).press()
    return f


def wait_s(s):
    def f(g):
        g.advance(int(60 * s))
    return f


def server_wait(pred, s):
    """an event from outside: wait (in game frames) until the server's status says it"""
    def f(g):
        for _ in range(int(s * 2)):
            if pred():
                return
            g.advance(30)
    return f


def end_race(g):
    rid = race_id()
    admin('end-race', {'race': rid})


def close_lobby(g):
    admin('close-lobby', {'lobby': lobby_id(), 'reason': 'flow walk'})


def relay_hold(s):
    """the relay (and the server) held S seconds: SIGSTOP / SIGCONT on MY server's exact PID"""
    def f(g):
        pid = SERVER.p.pid
        os.kill(pid, signal.SIGSTOP)
        say(f'HOLD server pid {pid} stopped for {s} s')
        try:
            g.advance(int(60 * s))
        finally:
            os.kill(pid, signal.SIGCONT)
            say(f'HOLD server pid {pid} goes on')
    return f


def leave_pause(g):
    p = g.pad()
    if not paused(where(g)):   # (render1-vk173: a pause menu already open, close/20, is not closed by a START first)
        p.press('start')
    for _ in range(12):
        if paused(where(g)):
            break
        g.advance(10)
    g.advance(10)
    p.press('ddown')
    g.advance(6)
    p.press('a')


def drive_on(g):
    p = g.pad()
    p.press('x')
    g.wait(page='drive', frames=240)
    p.hold('a')


def race_to_end(g):
    """drive the race (A held, the autopilot when set) until finished / out / no longer online"""
    p = g.pad()
    p.hold('a')
    for _ in range(150):
        r = g.state().get('race') or {}
        if r.get('finished') or r.get('out') or not r.get('online', True):
            break
        g.advance(60)
    p.release('a')


def nothing(g):
    pass


def spectate_if_racing(g):
    """A Spectate where the server says the lobby races: the row MUST be offered then (a missing row is the cell's
    failure). A lobby forming (its race over: the player its only racer when the bots were too slow for the relay)
    offers none, and nothing is pressed: the rest is the column (render1-vk173, owner/18)"""
    if lobby_racing() or 'lobby/watch_race' in where(g)['ids']:
        node_press('lobby/watch_race')(g)


# ---------------------------------------------------------------- more events from outside
EXTRA_BOTS = []   # (bots a route starts in a cell: a custom lobby's host; stopped by their own process handle)


def bots_host(name):
    """a bot hosts a custom lobby of its own (Online.Bots --host-lobby): the lobby the player joins as a member"""
    def f(g):
        EXTRA_BOTS.append(Bots(170, 1, 0, ['--host-lobby', name]).start())
    f.__name__ = 'bots_host'
    return f


def watch_bot_leaves(path):
    """THE RELAY TEST (flow-map.md finding 5): a bot, a MEMBER of the racing lobby, watches its race (WatchRace: a member's
    spectator seat), writes its start (--handoff) and leaves (its connection ends); the game's card then plays THAT
    token (APP_HERO_MATCH): whether the relay feeds a member's seat once its owner left the lobby"""
    def f(g):
        assert not os.path.exists(path), path
        b = Bots(60, 1, 0, ['--watch', '--handoff', path]).start()
        for _ in range(80):
            if b.p.poll() is not None:
                break
            g.advance(30)
        say(f'RELAY TEST the watching bot is done (rc {b.p.poll()}), its start {os.path.getsize(path) if os.path.exists(path) else "none"} bytes')
        b.stop()
    f.__name__ = 'watch_bot_leaves'
    return f


def host_leaves(g):
    """the custom lobby's host leaves (its bot's connection ends: its own process handle)"""
    if EXTRA_BOTS:
        EXTRA_BOTS.pop(0).stop()


def admin_state():
    req = urllib.request.Request(f'http://127.0.0.1:{PORT}/admin/api/state', headers={'Authorization': f'Bearer {ADMIN_KEY}'})
    try:
        with urllib.request.urlopen(req, timeout=3) as r:
            return json.loads(r.read().decode())
    except Exception as e:  # noqa: BLE001
        say(f'ADMIN state: {e}')
        return {}


def my_player():
    """the game's player on the server: the one connected player that is no bot (BOT*, PRV*)"""
    st = admin_state()
    found = []

    def walk(o):
        if isinstance(o, dict):
            pid, nm = o.get('id'), o.get('name')
            if isinstance(pid, str) and re.fullmatch(r'p\d+', pid) and isinstance(nm, str) and not nm.startswith(('BOT', 'PRV')):
                found.append(pid)
            for v in o.values():
                walk(v)
        elif isinstance(o, list):
            for v in o:
                walk(v)
    walk(st)
    return found[0] if found else ''


def kick_me(g):
    admin('kick', {'player': my_player(), 'reason': 'flow walk'})


def server_gone(g):
    """the server gone for good (its own process handle): the game must land on a named rest with a way out"""
    SERVER.p.terminate()
    say(f'SERVER pid {SERVER.p.pid} ended (the server gone for good)')


def keys(*names):
    def f(g):
        for k in names:
            g.key(k)
            g.advance(4)
    f.__name__ = 'keys'
    return f


def type_text(t):
    def f(g):
        g.text(t)
    return f


def told(w):   # a rest with a word: the told line (menu_told.c: why a race or a visit ended) says what happened
    return bool(w.get('told'))


# ---------------------------------------------------------------- THE TABLE
# (state, event, action, rest, bound in frames[, flags]): one row a cell. A new state or event is a new row.
JOIN = [
    ('main', 'boot', nothing, at_page('main'), 1800, F_LOAD),
    ('main', 'A Online', node_press('main/online'), at_page('online'), 600),
    ('online', 'A Quick Play', node_press('online/quick_play'), at_page('quick'), 900),
]
OWN_LOBBY = [   # (a lobby of the player's own: alone with the server's CPUs; VOTE_MIN 1)
    ('quick', 'A New lobby', node_press('quick/hero/join'), all_(column, sheet('vote')), 1200),
    ('lobby+vote', 'A Vote', pad_press('a'), any_(sheet('machines'), all_(column, sheet('vote'))), 60 * 20),
    ('lobby+vote', 'the draw (server)', nothing, sheet('machines'), 60 * 20),
    ('lobby+machines', 'A Choose', pad_press('a'), lambda w: 'machines' not in w['sheets'], 60 * 5),
    ('lobby/choosing', 'the match starts (server)', nothing, racing, 60 * 40, F_LOAD),
]
OUT_OF_LOBBY = at_page('quick', 'online', 'main', 'custom')
BOTS_RACE = [('main', 'bots race (server)', server_wait(lambda: bool(lobby_racing()), 80),
              lambda w: w['page'] == 'main' and bool(lobby_racing()), 60)]
ROUTES = {
    # the lobby races without the player (bots): join mid-race, the drive, SPECTATE, START off it, SPECTATE again, B held
    # over the watch (finding 5: the card then shows THAT race: no second launch), JOIN again, B held on the column, the
    # card, JOIN again, SPECTATE, the race's end
    'mid': JOIN[:1] + BOTS_RACE + JOIN[1:] + [
        ('quick/racing', 'A Join', node_press('quick/hero/join'), column, 1200),
        ('lobby/racing', 'X Drive', pad_press('x'), at_page('drive'), 300),
        ('drive/racing', 'D-right Course', pad_press('dright'), at_page('drive'), 60 * 4, F_LOAD),
        ('drive/racing', 'START Lobby', pad_press('start'), column, 300),
        ('lobby/racing', 'A Spectate', node_press('lobby/watch_race'), spectating, 60 * 15, F_LOAD),
        ('watch', 'X Full view', pad_press('x'), spectating, 60),
        ('watch-full', 'X column', pad_press('x'), spectating, 60),
        ('watch', 'START Lobby', pad_press('start'), column, 60 * 10, F_LOAD),
        ('lobby/racing', 'A Spectate again', node_press('lobby/watch_race'), spectating, 60 * 15, F_LOAD),
        ('watch', 'B held Leave', pad_hold('b', 60), at_page('quick', 'online'), 60 * 12, F_LOAD),
        ('quick/racing', 'the card: the race left', wait_s(3), at_page('quick'), 60),
        ('quick/racing', 'A Join again', node_press('quick/hero/join'), column, 1200),
        ('lobby/racing', 'B held Leave (column)', pad_hold('b', 60), at_page('quick', 'online'), 60 * 5),
        ('quick/racing', 'the card: the race left', wait_s(2), at_page('quick'), 60),
        ('quick/racing', 'A Join again', node_press('quick/hero/join'), column, 1200),
        ('lobby/racing', 'A Spectate', node_press('lobby/watch_race'), spectating, 60 * 15, F_LOAD),
        ('watch', 'the race ends (operator)', end_race, column, 60 * 20, F_LOAD),
        ('lobby/gathering', 'B held Leave', pad_hold('b', 60), at_page('quick', 'online'), 60 * 5),
        ('quick', 'B Back', pad_press('b'), at_page('online'), 300),
    ],
    # (render1-vk171) the D-pad's course under the drive with the lobby's live picture running (three races at once: the shown,
    # the picture's, the coming one; try 13's fault: much of the course not drawn), then the course after its load
    'picture': JOIN[:1] + BOTS_RACE + JOIN[1:] + [
        ('quick/racing', 'A Join', node_press('quick/hero/join'), column, 1200),
        ('lobby/racing', 'X Drive', pad_press('x'), at_page('drive'), 300),
        ('drive/racing', 'D-right Course (the picture running)', pad_press('dright'), at_page('drive'), 60 * 4, F_LOAD),
        ('drive/racing', 'the new course, 4 s', wait_s(4), at_page('drive'), 60),
    ],
    # (render1-vk171) the same switch with no picture (two races: the shown, the coming one), from the main menu's drive
    'alone': [
        ('main', 'boot', nothing, at_page('main'), 1800, F_LOAD),
        ('main', 'X Drive', pad_press('x'), at_page('drive'), 300),
        ('drive', 'D-right Course', pad_press('dright'), at_page('drive'), 60 * 4, F_LOAD),
        ('drive', 'the new course, 4 s', wait_s(4), at_page('drive'), 60),
    ],
    # the player's own race: alone in a lobby, the vote, machines, the race, pause, LEAVE RACE, REJOIN, the race's end
    'own': JOIN + OWN_LOBBY + [
        ('race', 'START pause', pad_press('start'), paused, 120),
        ('pause', 'START Continue', pad_press('start'), racing, 120),
        ('race', 'LEAVE RACE', leave_pause, column, 60 * 12, F_LOAD),
        ('lobby/racing', 'START Rejoin', pad_press('start'), racing, 60 * 15, F_LOAD),
        ('race', 'the race runs to its end', race_to_end, any_(spectating, watching_own, column), 60 * 100),
        ('watch-own', 'START Lobby', pad_press('start'), column, 60 * 12, F_LOAD),
    ],
    # the player's OWN race done while others race (a Knockout lobby, FLOW_QUICKPLAY a Knockout rotation: the player, A
    # held into the walls, is cut first while the bots race on): the watch over the own race, START Lobby, B held
    'ko': JOIN[:1] + [
        ('main', 'bots form a lobby (server)', server_wait(lambda: bool(lobbies()), 30), lambda w: bool(lobbies()), 60),
    ] + JOIN[1:] + [
        ('quick', 'A Join (forming)', node_press('quick/hero/join'), column, 1200),
        ('lobby', 'the vote opens (server)', nothing, sheet('vote'), 60 * 40),
        ('lobby+vote', 'A Vote', pad_press('a'), any_(sheet('machines'), all_(column, sheet('vote'))), 60 * 20),
        ('lobby+vote', 'the draw (server)', nothing, sheet('machines'), 60 * 20),
        ('lobby+machines', 'A Choose', pad_press('a'), lambda w: 'machines' not in w['sheets'], 60 * 5),
        ('lobby/choosing', 'the match starts (server)', nothing, racing, 60 * 40, F_LOAD),
        ('race', 'the player is cut (A held)', race_to_end, any_(spectating, watching_own, column), 60 * 70),
        ('watch-own', 'START Lobby', pad_press('start'), column, 60 * 12, F_LOAD),
        ('lobby/racing', 'B held Leave', pad_hold('b', 60), OUT_OF_LOBBY, 60 * 5),
        ('quick/racing', 'the card', wait_s(2), OUT_OF_LOBBY, 60),
    ],
    # the owner's own sequence of 11-29 (try copy 12)
    'owner': JOIN[:1] + BOTS_RACE + JOIN[1:] + [
        ('quick/racing', 'A Join', node_press('quick/hero/join'), column, 1200),
        ('lobby/racing', 'X Drive', pad_press('x'), at_page('drive'), 300),
        ('drive/racing', 'D-right Course', pad_press('dright'), at_page('drive'), 60 * 4, F_LOAD),
        ('drive/racing', 'START Lobby', pad_press('start'), column, 300),
        ('lobby/racing', 'the race ends (operator)', end_race, all_(column, sheet('vote')), 60 * 25, F_LOAD),
        ('lobby+vote', 'A Vote', pad_press('a'), any_(sheet('machines'), all_(column, sheet('vote'))), 60 * 20),
        ('lobby+vote', 'the draw (server)', nothing, sheet('machines'), 60 * 20),
        ('lobby+machines', 'A Choose', pad_press('a'), lambda w: 'machines' not in w['sheets'], 60 * 5),
        ('lobby/choosing', 'the match starts (server)', nothing, racing, 60 * 40, F_LOAD),
        ('race', 'LEAVE RACE', leave_pause, column, 60 * 12, F_LOAD),
        ('lobby/racing', 'START Rejoin', pad_press('start'), racing, 60 * 15, F_LOAD),
        ('race', 'LEAVE RACE again', leave_pause, column, 60 * 12, F_LOAD),
        ('lobby/racing', 'B held Leave', pad_hold('b', 60), at_page('quick', 'online'), 60 * 5),
        ('quick/racing', 'A Join again', node_press('quick/hero/join'), column, 1200),
        ('lobby/racing', 'A Spectate', spectate_if_racing, any_(spectating, column), 60 * 10, F_LOAD),
        ('watch|lobby', 'A Spectate again', lambda g: (node_press('lobby/watch_race')(g) if 'lobby/watch_race' in where(g)['ids'] else None),
         any_(spectating, column), 60 * 10, F_LOAD),
    ],
    # events from outside over a race: the relay held (short, then past the lost-link line), the operator's end, the close
    'ends': JOIN + OWN_LOBBY + [
        ('race', 'relay held 3 s', relay_hold(3), any_(racing, column), 60 * 10),
        ('race', 'relay held 12 s (past the lost-link line)', relay_hold(12), any_(racing, column, OUT_OF_LOBBY), 60 * 20),
        ('race|lobby', 'the race ended (operator)', end_race, any_(column, OUT_OF_LOBBY), 60 * 30, F_LOAD),
        ('lobby/gathering', 'the lobby closed (operator)', close_lobby, OUT_OF_LOBBY, 60 * 10),
        ('quick', 'A New lobby', node_press('quick/hero/join'), all_(column, sheet('vote')), 1200),
        ('lobby+vote', 'the server gone for good', server_gone, all_(OUT_OF_LOBBY, told), 60 * 20),
        ('online|quick', 'B Back', pad_press('b'), at_page('online', 'main'), 300),
    ],
    # the lobby closing under each page: the vote sheet, the machine sheet, the pause menu over the race, the Garage (Y)
    'close': JOIN + [
        ('quick', 'A New lobby', node_press('quick/hero/join'), all_(column, sheet('vote')), 1200),
        ('lobby+vote', 'the lobby closed (operator)', close_lobby, all_(OUT_OF_LOBBY, told), 60 * 10),
        ('quick', 'A New lobby', node_press('quick/hero/join'), all_(column, sheet('vote')), 1200),
        ('lobby+vote', 'A Vote', pad_press('a'), any_(sheet('machines'), all_(column, sheet('vote'))), 60 * 20),
        ('lobby+vote', 'the draw (server)', nothing, sheet('machines'), 60 * 20),
        ('lobby+machines', 'the lobby closed (operator)', close_lobby, all_(OUT_OF_LOBBY, told), 60 * 10),
        ('quick', 'A New lobby', node_press('quick/hero/join'), all_(column, sheet('vote')), 1200),
        ('lobby+vote', 'Y Garage', pad_press('y'), at_page('garage'), 60 * 5, F_LOAD),
        ('garage', 'the lobby closed (operator)', close_lobby, at_page('garage', 'quick', 'online', 'main'), 60 * 10),
        ('garage', 'B Back', pad_press('b'), OUT_OF_LOBBY, 60 * 10, F_LOAD),
    ] + [('quick' if i == 0 else c[0],) + c[1:] for i, c in enumerate(OWN_LOBBY)] + [
        ('race', 'START pause', pad_press('start'), paused, 120),
        # (the race goes on on its relay after the close: the player is told over it and LEAVE RACE stays; THE OWNER's CALL
        # whether a close ends the race too: flow-map.md)
        ('pause', 'the lobby closed (operator)', close_lobby, any_(all_(paused, told), all_(OUT_OF_LOBBY, told)), 60 * 20, F_LOAD),
        ('pause+told', 'LEAVE RACE', leave_pause, OUT_OF_LOBBY, 60 * 15, F_LOAD),
    ],
    # custom lobbies: a bot's lobby joined, its host leaving (who is host next), the host's rules, the operator's kick
    'custom': [
        ('main', 'boot', nothing, at_page('main'), 1800, F_LOAD),
        ('main', 'a bot hosts a custom lobby (server)', bots_host('FLOWHOST'), at_page('main'), 60 * 5),
        ('main', 'A Online', node_press('main/online'), at_page('online'), 600),
        ('online', 'A Custom lobbies', node_press('online/custom_lobbies'), at_page('custom'), 900),
        ('custom', 'A Join FLOWHOST', lambda g: g.find(label_has='FLOWHOST').press(), at_page('lobby'), 60 * 10),
        ('lobby/custom', 'the host leaves', host_leaves, at_page('lobby'), 60 * 10),
        ('lobby/custom', 'host next: the player', nothing, all_(at_page('lobby'), has('lobby/edit_rules'), has('lobby/start_race')), 60 * 5),
        ('lobby/custom host', 'A Rules', node_press('lobby/rules'), all_(at_page('lobby'), has('lobby/rules/rule0')), 300),
        ('lobby/rules', 'B Back', pad_press('b'), all_(at_page('lobby'), gone('lobby/rules/rule0')), 300),
        ('lobby/custom host', 'the operator kicks the player', kick_me, all_(at_page('main', 'online', 'custom', 'quick'), told), 60 * 15),
        ('kicked', 'B Back', pad_press('b'), at_page('main', 'online'), 300),
    ],
}
# THE RELAY TEST (run with RACE_EXTRA_ENV=APP_HERO_MATCH=<the handoff file, as Windows names it>;APP_VIEWS_LOG=1 and
# FLOW_HANDOFF=<the same file, as WSL names it>): read the game's "views:" lines and the server's spectator lines after it
ROUTES['relay'] = JOIN[:1] + BOTS_RACE + [
    ('main', 'a member watches, then leaves (server)', watch_bot_leaves(os.environ.get('FLOW_HANDOFF', '/nonexistent/handoff')),
     at_page('main'), 60),
] + JOIN[1:] + [('quick/racing', 'the card on the member\'s token, 20 s', wait_s(20), at_page('quick'), 60)]
ROUTES['all'] = None   # (every route, each its own game: run_all)


# ---------------------------------------------------------------- the judge
def judge(g, log, name, cell, w, met, waited, perf_max):
    state, event, _a, _rest, bound = cell[:5]
    flags = cell[5:] if len(cell) > 5 else ()
    bad = []
    if not met:
        bad.append(f'rest(not in {bound} frames)')
    hint_words = ' '.join(f'{k}:{v}' for k, v in w['hints'])
    if met and w['world'] != 'online' and w['hints'] and not re.search(r'\b(Back|Leave|Lobby|Quit)\b', hint_words):
        bad.append('out(no way out offered)')
    found, counts = log.take()
    if met and 'nothing reads the pad' in log.owner and w['world'] != 'load':
        bad.append('pad(nobody owns it at rest)')
    if counts['handback']:
        bad.append(f"world(the game's own hand-back x{counts['handback']})")
    if counts['launch'] > 1:
        bad.append(f"stage(launches x{counts['launch']} in one cell)")
    if met and w['page'] == 'lobby' and w['world'] == 'menu' and stage_of_lobby() == 'racing' and \
            not any(i.endswith('/lap') or 'watch_race' in i or i.endswith('status') for i in w['ids']):
        bad.append('stage(racing lobby, nothing says so)')
    for k, ls in found.items():
        if ls:
            bad.append(f'checks({k} x{len(ls)}: {ls[0][:120]})')
    if perf_max > 50 and F_LOAD not in flags:
        bad.append(f'frames(longest {perf_max:.1f} ms)')
    verdict = 'PASS' if not bad else 'FAIL ' + ' ; '.join(bad)
    if os.environ.get('FLOW_IDS'):
        say(f"IDS {name} " + ' '.join(sorted(w['ids']))[:3000])
    say(f"CELL {name} {state} | {event} | {verdict} | after {waited} frames | camera {counts['camera']} binds {counts['binds']} "
        f"waychange {counts['waychange']} | {short(w)} | pad: {log.owner[:80]}")
    return bad, counts


def run_route(g, log, route):
    rows = []
    for n, cell in enumerate(ROUTES[route]):
        state, event, action, rest, bound = cell[:5]
        name = f'{route}/{n:02d}'
        g.state()   # (the perf counts from here: the driver's perf is since the last state asked)
        try:
            action(g)
            err = ''
        except Exception as e:  # noqa: BLE001
            err = f'{type(e).__name__}: {str(e)[:200]}'
        waited, met, w, perf_max = 0, False, None, 0.0
        while True:
            w = where(g)
            perf_max = max(perf_max, float(w['perf'].get('frame_ms_max') or 0))
            if rest(w) and not w['changing']:
                met = True
                break
            if waited >= bound:
                break
            g.advance(15)
            waited += 15
        if met:   # (rest: a short settle, the state asked again: a rest is a state that stays)
            g.advance(30)
            w2 = where(g)
            perf_max = max(perf_max, float(w2['perf'].get('frame_ms_max') or 0))
            if rest(w2) and not w2['changing']:
                w = w2
        bad, counts = judge(g, log, name, cell, w, met, waited, perf_max)
        if err:
            bad.insert(0, f'action({err})')
            say(f'CELL {name} action error: {err}')
        rows.append((name, state, event, bad, counts))
        if not met and not err and state == 'main' and event == 'boot':
            break
    return rows


def matrix(rows):
    say('MATRIX ' + '-' * 60)
    by = {}
    for name, state, event, bad, counts in rows:
        say(f"MATRIX {name:9s} {state:16s} {event:30s} {'PASS' if not bad else 'FAIL: ' + ' ; '.join(b.split('(')[0] for b in bad)}")
        for b in bad:
            by[b.split('(')[0]] = by.get(b.split('(')[0], 0) + 1
    say(f"MATRIX cells {len(rows)}, failed {sum(1 for r in rows if r[3])}; by invariant: {by}; camera "
        f"{sum(r[4]['camera'] for r in rows)} binds {sum(r[4]['binds'] for r in rows)}")


ROUTE_BOTS = {'mid': 2, 'picture': 2, 'owner': 2, 'ko': 2, 'relay': 2}   # (bots racing from the start: count; BOT_COUNT overrides)


def keep_recordings(g):
    """the online races' recordings the game wrote (its log names them) copied to FLOW_OUT/recordings before the driver's
    clean-up removes its sandbox: an online race's recording is played back as the walk's exactness proof"""
    try:
        text = open(g.trace.log_path, 'rb').read().decode('utf-8', 'replace')
    except OSError:
        return
    os.makedirs(ME + '/recordings', exist_ok=True)
    for win in sorted(set(re.findall(r'[A-Z]:\\[^\s"\']*?\.fzrp', text))):
        src = subprocess.run(['wslpath', '-u', win], capture_output=True, text=True).stdout.strip()
        if src and os.path.isfile(src):
            dst = os.path.join(ME, 'recordings', os.path.basename(os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(src))))) + '-' + os.path.basename(src))
            with open(src, 'rb') as a, open(dst, 'wb') as b:
                b.write(a.read())
            say(f'RECORDING kept: {dst}')


def one_route(route):
    global SERVER
    env = {'AURORA_TEST_SIZE': os.environ.get('SIZE', '2560x1440'), 'APP_RACE_SEED': '1', 'APP_RACES_LOG': '1'}
    for kv in filter(None, os.environ.get('RACE_EXTRA_ENV', '').split(';')):
        k, v = kv.split('=', 1)
        env[k] = v
    settings = json.load(open(os.environ['SETTINGS_FILE'])) if os.environ.get('SETTINGS_FILE') else None
    if settings:
        settings.pop('playerKey', None)
    name = os.environ.get('RACE_NAME', 'f') + ('' if ROUTE != 'all' else '-' + route)
    os.environ['FZGX_ADMIN_KEY'] = ADMIN_KEY
    os.environ['LOBBY_SERVER_EXTRA'] = f'--start-countdown {os.environ.get("COUNTDOWN", "25")} --allow-ai-inputs' + \
        (f' --quick-play {QP}' if QP else '')
    with LocalServer(PORT, name='flow', laps=int(os.environ.get('LAPS', '1')), course=None,
                     vote_seconds=int(os.environ.get('VOTE_S', '10')), choose_seconds=int(os.environ.get('CHOOSE_S', '15')),
                     voting_minimum=int(os.environ.get('VOTE_MIN', '1')), cpu_fill='always',
                     straggler_wait_seconds=int(os.environ.get('STRAGGLER_S', '10')), bridge=True) as server:
        SERVER = server
        say(f'SERVER {server.address} pid {server.p.pid} dir {server.dir}')
        for _ in range(40):
            if status():
                break
            time.sleep(0.5)
        assert status(), 'the walk\'s server never answered: ' + server.tail(8)
        bots = None
        if route in ROUTE_BOTS:
            bots = Bots(175, int(os.environ.get('BOT_COUNT', str(ROUTE_BOTS[route]))), int(os.environ.get('BOT_VOTERS', '12'))).start()
        args = ['--aurora', os.environ['S10B_AURORA'], '--aurora-data', os.environ['SWEEP_AURDATA'], '--demo-seed', '1',
                '--lobby', address(PORT)]
        if os.environ.get('SL_SHOTS_ARG'):
            args += ['--shots', os.environ['SL_SHOTS_ARG']]
        g = Game.start(exe=EXE, name=f'flow-{name}', trace=OUT + name, pictures='fail', env=env, args=args, settings=settings)
        ok = False
        rows = []
        try:
            log = Log(g.trace.log_path)
            rows = run_route(g, log, route)
            ok = True
        finally:
            matrix(rows)
            for b in [bots] + EXTRA_BOTS:
                if b:
                    b.stop()
            EXTRA_BOTS.clear()
            say('SERVER TAIL\n' + server.tail(30))
            keep_recordings(g)
            g.close(passed=ok)
    return rows


def test_flow():
    """ROUTE=name, a,b,... or all (each route its own game, one after another)"""
    names = [r for r in ROUTES if ROUTES[r] and r != 'relay'] if ROUTE == 'all' else ROUTE.split(',')
    total = []
    for r in names:
        total += one_route(r)
    if len(names) > 1:
        matrix(total)
