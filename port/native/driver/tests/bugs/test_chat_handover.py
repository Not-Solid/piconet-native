# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The chat over every moment of a lobby session (chat-072; the owner, 2026-11-30: "It should just stay above everything
all the time"; chatkey-1, 2026-12-03: "the chat box should never disappear/fade away even during transitions. It operates
'on its own clock'"). Two games on this PC's own lobby server (tests/flow/flow_lobby.py: never play.piconet.live or a Fly
stack): A types, B reads. The moments: the lobby forming, the course vote, the vote's end (the machine choice opens),
the choice closing, the race's load, the count-down, the race, the race's end (the operator's end-race), the results,
the way back to the lobby and the next vote. At each: a line sent arrives on the other game; a half-typed line and its
editing survive the hand-over; the keys stay the line's while it is open and the menu's when it is not; the box is drawn
on every frame it belongs on the screen (the state's "chat": its frames missing, 0); a line's time runs on its own clock
across the hand-over (B's own line seen once, without a gap, for its 6 s and its fade); Enter opens the line on the vote
and never votes.

Every moment is a row of the table printed at the end (moment | the rule | what was seen | fine or FAULT); the test fails
when any row is a FAULT, after the whole walk (the table is the finding).
  CHAT_PORT=51760 port/native/driver/drive run port/native/driver/tests/bugs/test_chat_handover.py --exe STAGE
The server: LOBBY_SERVER_DLL / LOBBY_PACK (default the release's candidate, ~/projects/rel-server-out/service)."""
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
os.environ['LOBBY_SERVER_EXTRA'] = '--start-countdown 3 --allow-ai-inputs'
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'flow'))
from flow_lobby import LocalServer, address  # noqa: E402

from piconet_driver.game import Game  # noqa: E402

PORT = int(os.environ.get('CHAT_PORT', '51760'))
assert PORT not in (48300, 48301) and not 49151 <= PORT <= 49251, 'the owner\'s test server or a port Windows reserves'
ROWS = []
T0 = time.time()


def say(s):
    print(f'CHAT {time.time() - T0:6.1f} {s}', flush=True)


def row(moment, rule, seen, ok):
    ROWS.append((moment, rule, seen, ok))
    say(f'ROW {"fine " if ok else "FAULT"} | {moment} | {seen}')


# ---- the server's side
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


def status():
    try:
        with urllib.request.urlopen(f'http://127.0.0.1:{PORT}/api/status', timeout=2) as r:
            return json.loads(r.read().decode())
    except Exception:  # noqa: BLE001
        return {}


def stage():
    lo = status().get('lobbies') or []
    return str(lo[0].get('stage', '')).lower() if lo else 'none'


def race_id():
    for lo in status().get('lobbies') or []:
        r = lo.get('race') or {}
        rid = r.get('matchId') or r.get('id') or lo.get('raceId')
        if rid:
            return rid
    return ''


# ---- the game's side
def nodes(g):
    try:
        return g.tree().nodes
    except Exception:  # noqa: BLE001
        return []


def chat_now(g):
    """the chat as the tree says it: where its field is (box / race / none), the field's value and states, the lines
    drawn (their words), the page, the loading flag, the pad's owner"""
    ns = nodes(g)
    by = {n.get('id'): n for n in ns}
    f = by.get('chat/field') or by.get('race/chat/field')
    where = 'box' if 'chat/field' in by else 'race' if 'race/chat/field' in by else 'none'
    lines = [str(n.get('value') or '') for n in ns if n.get('role') == 'item' and
             ('/chat/history/' in '/' + str(n.get('id')))]
    st = {}
    try:
        st = g.state()
    except Exception:  # noqa: BLE001
        pass
    sc = st.get('scene') or {}
    flow = (st.get('flow') or {}).get('where', '')
    pad = flow.rsplit('| pad ', 1)[1] if '| pad ' in flow else ''
    sheets = [s for s in ('vote', 'machines') if any(s in str(i).split('/') for i in by)]
    try:
        page = g.tree().page
    except Exception:  # noqa: BLE001
        page = None
    return {'where': where, 'value': (f or {}).get('value') or '', 'is': (f or {}).get('is') or [], 'lines': lines,
            'page': page, 'loading': bool(sc.get('loading')), 'kind': sc.get('kind'), 'pad': pad[:60],
            'sheets': sheets, 'race': st.get('race') or {}, 'box': 'chat' in by,
            'focused': 'focused' in ((by.get('chat') or {}).get('is') or [])}


def brief(c):
    return (f"field {c['where']} '{c['value']}' {'+'.join(c['is']) or '-'}; page {c['page']} "
            f"{'+'.join(c['sheets']) or ''}{' LOADING' if c['loading'] else ''} {c['kind']}; pad {c['pad']}")


WATCH = []   # (called at each step of a wait: a second game's watch beside the walk's)


def until(g, pred, frames, step=8):
    k = 0
    while True:
        for f in list(WATCH):
            f()
        c = chat_now(g)
        if pred(c):
            return c, True
        if k >= frames:
            return c, False
        g.advance(step)
        k += step


def editing(c):
    return 'editing' in c['is']


def sees(g, words, frames):
    """B sees a line with WORDS (the box's or the race's), within FRAMES"""
    c, ok = until(g, lambda c: any(words in w for w in c['lines']), frames)
    return ok, c


def open_line(g):
    """the line opened as a player opens it: Enter, everywhere"""
    if editing(chat_now(g)):
        return
    g.key('Enter')
    g.advance(4)


def send(g, words):
    """the line opened (when it is not open), the words, Enter"""
    open_line(g)
    g.text(words)
    g.advance(4)
    g.key('Enter')


def open_and_type(g, words):
    open_line(g)
    g.text(words)
    g.advance(6)


def log_has(g, words):
    try:
        with open(g.trace.log_path, encoding='utf-8', errors='replace') as f:
            return words in f.read()
    except OSError:
        return False


def held_line(moment, a, words, shot=None):
    """the rule: the half-typed line stays open with its words over this moment"""
    c = chat_now(a)
    ok = editing(c) and c['value'] == words
    if shot:
        a.shot(shot)
    row(moment, 'the half-typed line stays open, its words whole', brief(c), ok)
    return c


def to_lobby(g):
    g.wait(page='main', frames=1800)
    g.find(id='main/online').press()
    g.wait(page='online')
    g.find(id='online/quick_play').press()
    g.wait(page='quick')
    g.wait(node={'id': 'quick/hero/join'}, frames=1200)
    g.find(id='quick/hero/join').press()
    g.wait(page='lobby', frames=1200)


def test_chat_through_a_lobby_session():
    opts = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
    args = list(opts.get('args') or [])
    settings = {'raceChat': 'all'}
    with LocalServer(PORT, name='chat-walk', laps=3, course=None, vote_seconds=10, choose_seconds=15, voting_minimum=2,
                     cpu_fill='always', straggler_wait_seconds=10, bridge=True, bridge_seconds=400) as server:
        for _ in range(40):
            if status():
                break
            time.sleep(0.5)
        assert status(), 'the server never answered: ' + server.tail(8)
        o = {k: v for k, v in opts.items() if k not in ('args', 'settings', 'pictures', 'name')}
        with Game.start(name='chat-a', pictures='fail', args=args + ['--lobby', address(PORT), '--lobby-name', 'TYPER'],
                        settings=settings, **o) as a, \
             Game.start(name='chat-b', pictures='fail', args=args + ['--lobby', address(PORT), '--lobby-name', 'READER'],
                        settings=settings, **o) as b:
            try:
                walk(a, b)
            finally:
                say('SERVER TAIL\n' + server.tail(40))
                table()
    bad = [r for r in ROWS if not r[3]]
    assert not bad, f'{len(bad)} of {len(ROWS)} moments break the rule: ' + '; '.join(f'{m}: {s}' for m, _, s, _ in bad)


def table():
    print('\nCHAT TABLE | moment | the rule | what was seen | verdict', flush=True)
    for m, rule, seen, ok in ROWS:
        print(f'CHAT TABLE | {m} | {rule} | {seen} | {"fine" if ok else "FAULT"}', flush=True)


def box_frames(g):
    """the box's frames since the start (the state's "chat"): belonged on the screen, drawn, missing"""
    try:
        c = g.state().get('chat') or {}
    except Exception:  # noqa: BLE001
        c = {}
    return c.get('frames', 0), c.get('drawn', 0), c.get('missed', -1)


class AgeWatch:
    """a line's presence on a game over real time: seen once, without a gap, for its time and fade"""

    def __init__(self, g, words):
        self.g, self.words, self.seen, self.t0 = g, words, [], time.monotonic()

    def __call__(self):
        try:
            ns = self.g.tree().nodes
        except Exception:  # noqa: BLE001
            return
        here = any(self.words in str(n.get('value')) for n in ns if '/chat/history/' in '/' + str(n.get('id')))
        self.seen.append((time.monotonic() - self.t0, here))
        if self.seen and not here and any(h for _, h in self.seen) and self.seen[-1][0] - self.last() > 2.0:
            WATCH.remove(self)

    def last(self):
        on = [t for t, h in self.seen if h]
        return on[-1] if on else 0

    def verdict(self):
        on = [t for t, h in self.seen if h]
        if not on:
            return 'never seen', False
        first, last = on[0], on[-1]
        gap = any(not h for t, h in self.seen if first < t < last)
        back = any(h for t, h in self.seen if t > last)
        span = last - first
        return (f'seen from {first:.1f} s to {last:.1f} s ({span:.1f} s), {len(self.seen)} looks, '
                f'{"a gap" if gap else "no gap"}'), not gap and not back and 4.5 <= span <= 8.5


def walk(a, b):
    fa0, fb0 = box_frames(a), box_frames(b)
    to_lobby(a)
    to_lobby(b)
    say('both in the lobby: A ' + brief(chat_now(a)) + ' / B ' + brief(chat_now(b)))
    # 1. the lobby: a line each channel
    send(a, 'one forming lobby')
    ok, c = sees(b, 'one forming lobby', 240)
    row('lobby, Lobby channel', 'a line sent shows on the other game', f'B: {"seen" if ok else "NOT seen"}; {brief(c)}', ok)
    send(a, '/g two forming global')
    ok, c = sees(b, 'two forming global', 240)
    row('lobby, Global channel', 'a line sent shows on the other game', f'B: {"seen" if ok else "NOT seen"}; {brief(c)}', ok)
    a.key('Escape')                                  # (0.7.0: out of the focused box after a send; else nothing)
    a.advance(10)
    c = chat_now(a)
    row('after a send', 'the line closes after Enter, the page has the keys', brief(c), not editing(c) and 'text field' not in c['pad'])
    # 2. the vote: the keyboard's Enter is the chat's, never the vote's (chatkey-1); a click on a card votes
    _, ok = until(a, lambda c: 'vote' in c['sheets'], 60 * 20)
    a.wait(still=10)
    a.key('Enter')
    a.advance(20)
    c = chat_now(a)
    voted = log_has(a, 'course vote: option')
    a.shot('a-vote-enter')
    row('the vote, the keyboard\'s Enter', 'Enter opens the line; it never votes',
        f"voted {voted}; {brief(c)}", not voted and editing(c))
    a.key('Escape')
    a.advance(6)
    # 3. a half-typed line across the vote's end, the machine choice, the load, into the race
    open_and_type(a, 'three')
    a.key('Tab')                                     # (the channel: one way and back, the words kept)
    a.key('Tab')
    held_line('the vote open, line half typed', a, 'three', shot='a-vote-half')
    c, ok = until(a, lambda c: 'machines' in c['sheets'] or c['loading'], 60 * 20)
    a.advance(20)
    held_line('the vote ends, the machine choice opens', a, 'three', shot='a-machines-half')
    a.text(' four')
    a.advance(4)
    held_line('typing over the machine choice', a, 'three four')
    b.pad().press('a')                               # (B chooses; A's choice closes at its time)
    b.advance(10)
    talk_b = 'age line from b'                      # B's own line: its time on B's box across the load and the race
    b.key('Enter')
    b.text(talk_b)
    b.key('Enter')
    age = AgeWatch(b, talk_b)
    WATCH.append(age)
    _, ok = until(a, lambda c: c['loading'] or c['kind'] != 'menu', 60 * 25, step=4)
    held_line('the race\'s load starts', a, 'three four', shot='a-load-half')
    c, _ = until(a, lambda c: c['kind'] != 'menu' and not c['loading'], 60 * 20, step=4)
    a.advance(10)
    held_line('the race shown (the count-down), the line from the lobby', a, 'three four', shot='a-countdown-half')
    b.shot('b-countdown')
    c, _ = until(a, lambda c: age not in WATCH, 60 * 12, step=8)   # (B's line: its time and fade on its own clock)
    seen, ok = age.verdict()
    row('B\'s line across the load into the race', 'its 6 s and fade run on, never reset or hidden by a load', seen, ok)
    # the line carried in: its words and Enter
    a.text(' five')
    a.advance(4)
    a.key('Enter')
    ok, c = sees(b, 'three four five', 60 * 10)
    row('the race, the carried line sent', 'it shows on the other game, whole',
        f'B: {"seen" if ok else "NOT seen"}; {brief(c)}', ok)
    # the race: a line, the pad driving while the keyboard types
    open_and_type(a, 'six')
    a.pad().hold('a')
    a.advance(90)
    st = a.state().get('race') or {}
    a.pad().release('a')
    c = chat_now(a)
    row('in the race, typing, the pad held A', 'the pad drives on (speed > 0) while the line is open',
        f"speed {st.get('speed')}; {brief(c)}", (st.get('speed') or 0) > 0 and editing(c) and c['value'] == 'six')
    a.shot('a-race-typing')
    a.key('Enter')
    ok, c = sees(b, 'six', 60 * 6)
    b.shot('b-race-lines')
    row('in the race, a line sent', 'it shows on the other game', f'B: {"seen" if ok else "NOT seen"}; {brief(c)}', ok)
    # 4. the race's end with a line half typed: results, the way back, the next vote
    open_and_type(a, 'seven')
    a.advance(10)
    admin('end-race', {'race': race_id()})
    c, _ = until(a, lambda c: c['loading'] or c['kind'] == 'menu' or not (c['race'] or {}).get('online'), 60 * 12, step=4)
    a.advance(30)
    held_line('the race\'s end (results, the hand-back)', a, 'seven', shot='a-results-half')
    c, ok = until(a, lambda c: c['page'] == 'lobby' and c['kind'] == 'menu' and not c['loading'], 60 * 25, step=8)
    a.advance(10)
    held_line('back in the lobby after the race', a, 'seven', shot='a-back-half')
    a.text(' eight')
    a.advance(4)
    c = chat_now(a)
    row('back in the lobby, typing', 'the keyboard types into the open line', brief(c),
        editing(c) and c['value'] == 'seven eight')
    a.key('Enter')
    ok, c = sees(b, 'seven eight', 60 * 6)
    row('back in the lobby, a line sent', 'it shows on the other game', f'B: {"seen" if ok else "NOT seen"}; {brief(c)}', ok)
    a.advance(10)
    c = chat_now(a)
    row('back in the lobby, line sent', 'the page has the keys again (no text field owns the pad)', brief(c),
        not editing(c) and 'text field' not in c['pad'])
    for name, g, f0 in (('A', a, fa0), ('B', b, fb0)):
        f1 = box_frames(g)
        row(f'the box on {name} over the whole walk', 'drawn on every frame it belongs on the screen (missing 0)',
            f'{f1[0] - f0[0]} frames it belonged, {f1[1] - f0[1]} drawn, {f1[2] - f0[2]} missing',
            f1[0] - f0[0] > 0 and f1[2] - f0[2] == 0)
