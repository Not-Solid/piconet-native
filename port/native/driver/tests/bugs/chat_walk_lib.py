# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The chat walk's shared parts (chat-0731): two games on this PC's own lobby server (tests/flow/flow_lobby.py: never
play.piconet.live or a Fly stack), the player (A) and a talker (B) whose lines give A something to read; what the chat is
now, as the tree says it; the log's new lines since a mark; a counter of the player's actions per job.
Every game takes the run's own program and start words (DRIVE_START_OPTS), never the driver's default program."""
import json
import os
import sys
import time
import urllib.request

SERVICE = os.path.expanduser(os.environ.get('TREE_SERVICE', '~/projects/rel-server-out/service'))
os.environ.setdefault('LOBBY_SERVER_DLL', os.path.join(SERVICE, 'net/src/Online.Server/bin/Debug/net10.0/Online.Server.dll'))
os.environ.setdefault('LOBBY_PACK', os.path.join(SERVICE, 'external/protocol/protocol/packs/gx-unleashed.fzstats'))
ADMIN_KEY = 'chat-walk-admin-key-0'
os.environ['FZGX_ADMIN_KEY'] = ADMIN_KEY
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'flow'))
from flow_lobby import LocalServer, address  # noqa: E402

from piconet_driver.game import Game  # noqa: E402

PORT = int(os.environ.get('CHAT_PORT', '47900'))
assert PORT not in (48300, 48301, 47910, 47911) and not 49151 <= PORT <= 49251, 'a port that is not this walk\'s'
T0 = time.time()


def say(s):
    print(f'WALK {time.time() - T0:6.1f} {s}', flush=True)


def status():
    try:
        with urllib.request.urlopen(f'http://127.0.0.1:{PORT}/api/status', timeout=2) as r:
            return json.loads(r.read().decode())
    except Exception:  # noqa: BLE001
        return {}


def admin(path, body):
    req = urllib.request.Request(f'http://127.0.0.1:{PORT}/admin/{path}', data=json.dumps(body).encode(), method='POST',
                                 headers={'Authorization': f'Bearer {ADMIN_KEY}', 'Content-Type': 'application/json'})
    try:
        with urllib.request.urlopen(req, timeout=3) as r:
            ans = r.read().decode()
    except Exception as e:  # noqa: BLE001
        ans = f'error {e}'
    say(f'ADMIN {path} {body} -> {ans[:160]}')
    return ans


def race_id():
    for lo in status().get('lobbies') or []:
        r = lo.get('race') or {}
        rid = r.get('matchId') or r.get('id') or lo.get('raceId')
        if rid:
            return rid
    return ''


def server(**k):
    """the walk's server; a lobby of two never votes unless voting_minimum says 2"""
    o = dict(name='chat-walk', laps=3, course=None, vote_seconds=10, choose_seconds=12, voting_minimum=9,
             cpu_fill='always', straggler_wait_seconds=10, bridge=True, bridge_seconds=400)
    o.update(k)
    return LocalServer(PORT, **o)


def wait_server(srv):
    for _ in range(40):
        if status():
            return
        time.sleep(0.5)
    raise AssertionError('the server never answered: ' + srv.tail(8))


def start(name, lobby_name, env=None, settings=None, args=None):
    """a game of the run's own program (DRIVE_START_OPTS), on the walk's server; CHAT_WALK_ENV (JSON) adds start words
    of the environment to the player's game (an alternative's)"""
    opts = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
    o = {k: v for k, v in opts.items() if k not in ('args', 'settings', 'pictures', 'name', 'env')}
    e = dict(opts.get('env') or {})
    e.update(env or {})
    return Game.start(name=name, pictures='fail', env=e or None,
                      args=list(opts.get('args') or []) + (args or []) + ['--lobby', address(PORT), '--lobby-name', lobby_name],
                      settings=dict(settings or {}), **o)


def player_env():
    return json.loads(os.environ.get('CHAT_WALK_ENV') or '{}')


# ---- what the game shows
def nodes(g):
    try:
        return g.tree().nodes
    except Exception:  # noqa: BLE001
        return []


def chat_now(g):
    ns = nodes(g)
    by = {n.get('id'): n for n in ns}
    f = by.get('chat/field') or by.get('race/chat/field')
    items = [n for n in ns if n.get('role') == 'item' and '/chat/history/' in '/' + str(n.get('id'))]
    st = {}
    try:
        st = g.state()
    except Exception:  # noqa: BLE001
        pass
    sc = st.get('scene') or {}
    flow = (st.get('flow') or {}).get('where', '')
    focused = [n.get('id') for n in ns if 'focused' in (n.get('is') or []) and not str(n.get('id')).startswith('chat')]
    page = None
    try:
        page = g.tree().page
    except Exception:  # noqa: BLE001
        pass
    chat = by.get('chat') or {}
    return {'where': 'box' if 'chat/field' in by else 'race' if 'race/chat/field' in by else 'none',
            'value': (f or {}).get('value') or '', 'is': (f or {}).get('is') or [],
            'lines': [str(n.get('value') or '') for n in items], 'items': items, 'page': page,
            'loading': bool(sc.get('loading')), 'kind': sc.get('kind'),
            'pad': flow.rsplit('| pad ', 1)[1][:60] if '| pad ' in flow else '',
            'open': 'open' in (chat.get('is') or []), 'focused': 'focused' in (chat.get('is') or []),
            'page_focus': focused[:3], 'by': by, 'race': st.get('race') or {}}


def editing(c):
    return 'editing' in c['is']


def brief(c):
    return (f"page {c['page']} focus {','.join(map(str, c['page_focus'])) or '-'}; chat {'open' if c['open'] else 'rest'}"
            f"{' focused' if c['focused'] else ''}; field {c['where']} '{c['value']}' {'+'.join(c['is']) or '-'}; "
            f"{len(c['lines'])} lines drawn{' LOADING' if c['loading'] else ''} {c['kind']}; pad {c['pad']}")


def until(g, pred, frames, step=8):
    k = 0
    while True:
        c = chat_now(g)
        if pred(c):
            return c, True
        if k >= frames:
            return c, False
        g.advance(step)
        k += step


def sees(g, words, frames):
    return until(g, lambda c: any(words in w for w in c['lines']), frames)


class Log:
    """the game's log from a mark: the lines a step added"""

    def __init__(self, g):
        self.g = g
        self.at = self._size()

    def _size(self):
        try:
            return os.path.getsize(self.g.trace.log_path)
        except OSError:
            return 0

    def new(self, words=('menu', 'lobby', 'vote', 'chat', 'drive', 'page')):
        try:
            with open(self.g.trace.log_path, 'rb') as f:
                f.seek(self.at)
                t = f.read().decode('utf-8', 'replace')
        except OSError:
            t = ''
        self.at = self._size()
        return [ln for ln in t.splitlines() if any(w in ln for w in words)][-12:]


def to_lobby(g):
    g.wait(page='main', frames=1800)
    g.find(id='main/online').press()
    g.wait(page='online')
    g.find(id='online/quick_play').press()
    g.wait(page='quick')
    g.wait(node={'id': 'quick/hero/join'}, frames=1200)
    g.find(id='quick/hero/join').press()
    g.wait(page='lobby', frames=1200)


def talk(b, words):
    """the talker sends a line as a player does: Enter (when the line is not open), the words, Enter"""
    if not editing(chat_now(b)):
        b.key('Enter')
        b.advance(3)
    b.text(words)
    b.advance(3)
    b.key('Enter')
    b.advance(3)


class Jobs:
    """the player's actions counted per job, and what came of them"""

    def __init__(self):
        self.rows = []

    def add(self, job, how, actions, outcome, ok):
        self.rows.append((job, how, actions, outcome, ok))
        say(f'JOB {job} | {how} | {len(actions)} actions: {" ".join(actions)} | {"works" if ok else "FAILS"} | {outcome}')

    def table(self):
        print('\nJOBS | job | input | actions | count | works | what happened', flush=True)
        for job, how, acts, outcome, ok in self.rows:
            print(f'JOBS | {job} | {how} | {" ".join(acts)} | {len(acts)} | {"yes" if ok else "NO"} | {outcome}', flush=True)
