# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Piconet TV's racers' names over races whose roster changes (the owner's 12-05 report from the stream: "showing CPUs
with player names"). On a test server of this PC's own (never the live one) set up for Piconet TV, Death Race shortened
to a minute (test_tv_race.py's rotation), six racers, CPUs filling the field, and one Piconet TV game (hidden, muted,
--tv-tags on: the data window keeps the names, the tags' rule) watching both races:
- race 1: four bots (ALFA01-04) and two CPUs; race 2: two bots (BRAVO01, then CHARLIE01) and four CPUs, so the seats
  ALFA03 and ALFA04 had are CPUs' now; CHARLIE01 leaves 15 s into race 2 (the AI drives its seat from then on);
- every name the TV gives a seat, against the server's own record of the race (its log: "go (N player seats)", the
  players' seats first) and the bots that raced it: the live feed's rows (what the overlay's race page draws), the
  state file's race.live rows and its results rows (the intermission page), the name tags (the driver state's `tags`):
  a player's seat its player's name, a CPU's seat none, never a name of another race;
- the seat whose player left mid-race (CHARLIE01's): its name kept on the rows, today's rule (a seat the AI drives
  after its player left keeps the name on cards; no name tag over it), said in the log line for the owner;
- the overlay's race page (TV_NAMES_OVERLAY: an overlay folder of ~/projects/f-zero-tv, its tools/replay.mjs; and
  TV_NAMES_CHROME: a Chrome or chrome-headless-shell program): the recorded feed and state files played into ONE load of
  race.html?auto=1 for both races, as OBS's one-scene arrangement keeps it for the whole stream, the tower's and the
  card's names read every half second against the field drawn (TV_NAMES_REPLAY: the tool, for an overlay that has none).
  The overlay of 0d08e5f (the TV box's overlay-2) names race 2's CPUs ALFA03 and ALFA04 from race 1; fix/tv-names none.
Recordings (feed.txt, every state file seen, the TV's and the server's logs) go to TV_NAMES_RECORD (default: a folder of
the run's own).
  TREE_SERVICE=~/projects/tv-1-service port/native/driver/drive run port/native/driver/tests/tree/test_tv_names.py \\
      --exe STAGE   (TREE_SERVICE: a service with Piconet TV's broadcaster seat, --broadcast-channel)
Ports: TV_NAMES_PORT (47864) and the next (the relay); the feed TV_NAMES_FEED_PORT (47866); the overlay's replay
47868-47869. The run folder TV_NAMES_DIR (D:\\FZero\\tvnames-1-runs)."""
import contextlib
import json
import os
import re
import shutil
import subprocess
import tempfile
import time

import test_tv_race as tvr
from piconet_driver.lobby import Bots, address, build_of
from test_tv_race import Feed, StateWatch, modes_folder, server, tv_game, until, log

# this test's own ports and run folder, set on test_tv_race's helpers for the test's length only (its globals: a run of
# both files in one process keeps test_tv_race's own)
PORT = int(os.environ.get('TV_NAMES_PORT', '47864'))
FEED_PORT = int(os.environ.get('TV_NAMES_FEED_PORT', '47866'))
RUN_DIR = os.environ.get('TV_NAMES_DIR', '/mnt/d/FZero/tvnames-1-runs')
RUN_AS_GAME = os.environ.get('TV_NAMES_DIR_AS_GAME', 'D:/FZero/tvnames-1-runs')


@contextlib.contextmanager
def own_ports():
    own = {'PORT': PORT, 'ADDRESS': address(PORT), 'FEED_PORT': FEED_PORT, 'RUN_DIR': RUN_DIR, 'RUN_AS_GAME': RUN_AS_GAME}
    kept = {k: getattr(tvr, k) for k in own}
    for k, v in own.items():
        setattr(tvr, k, v)
    try:
        yield
    finally:
        for k, v in kept.items():
            setattr(tvr, k, v)


RECORD = os.environ.get('TV_NAMES_RECORD', '')
OVERLAY = os.environ.get('TV_NAMES_OVERLAY', '')
CHROME = os.environ.get('TV_NAMES_CHROME', '')
REPLAY = os.environ.get('TV_NAMES_REPLAY', '')   # (the replay tool: default the overlay's own tools/replay.mjs)
LEAVE_S = 15   # CHARLIE01 leaves this long into race 2


def bots(exe, prefix, count, seconds):
    """`count` bots named PREFIX01..., driving as players (a player's records, no "AI drives": their tags stand), each
    voting to start"""
    b = Bots(PORT, build_of(exe), count=count, seconds=seconds, voters=count, ai=False)
    b.args[b.args.index('--name-prefix') + 1] = prefix
    return b


def races_of(feed):
    """the feed's field messages in races: a new race after an "over" (the field has no race id)"""
    out, prev = [], None
    for t, m in feed.of('field'):
        if not out or (prev == 'over' and m.get('status') != 'over'):
            out.append([])
        out[-1].append((t, m))
        prev = m.get('status')
    return out


def server_races(text):
    """the server's record: each race's id and its player seats (go (N player seats): the players' seats first)"""
    return [(m[1], int(m[2])) for m in re.finditer(r'race (m\d+): go \((\d+) player seats\)', text)]


def check_rows(what, rows, players, names, left=None):
    """rows (id, name) of one race: a player's seat (below `players`) one of the race's player names, a CPU's none"""
    bad = []
    for seat, name in rows:
        if seat < players:
            if name not in names:
                bad.append((seat, name, 'a player\'s seat'))
        elif name is not None:
            bad.append((seat, name, 'a CPU\'s seat'))
    assert not bad, f'{what}: names not the race\'s own (seat, name, whose): {sorted(set(bad))}'


def test_names_across_races():
    folder = modes_folder('death_race')
    rec = RECORD or tempfile.mkdtemp(prefix='driver-tv-names-')
    os.makedirs(rec, exist_ok=True)
    tags_seen = []   # (frame, phase, fields so far, [(seat, name)])
    with own_ports(), server('death_race', folder) as srv:
        with tv_game(['--tv-tags', 'on'], name='tv-names') as g, \
                Feed(FEED_PORT, 230, os.path.join(rec, 'feed.txt')) as feed, StateWatch(rec) as states:
            g.deadline = time.monotonic() + 240   # (two races of a minute: bounded, past the house's 170 s)

            def tags_read():
                st = g.state()
                shown = [(t['seat'], t['name']) for t in (st.get('tags') or {}).get('shown', []) if t.get('name')]
                tags_seen.append((st['frame'], states.last().get('phase'), len(feed.of('field')), shown))

            def overs():
                tags_read()
                return sum(1 for _, m in feed.of('field') if m.get('status') == 'over')

            until(g, 'the TV waiting', lambda: states.last().get('phase') in ('waiting', 'intermission'), 60)
            exe = os.path.join(g.program.dir, 'piconet-native.exe')
            a, b, c = bots(exe, 'ALFA', 4, 150).__enter__(), None, None
            try:
                until(g, 'race 1 shown', lambda: states.last().get('phase') == 'race', 100,
                      more=f'\nthe server:\n{srv.tail()}\nthe bots:\n{a.tail()}')
                # the next race's racers wait in the lobby (BRAVO first: seat 0, CHARLIE seat 1)
                b = bots(exe, 'BRAVO', 1, 200).__enter__()
                time.sleep(2)
                c = bots(exe, 'CHARLIE', 1, 200).__enter__()
                until(g, 'race 1 over', lambda: overs() >= 1, 110, step=30)
                g.advance(240)
                a.__exit__(None, None, None)   # (the ALFA bots leave: race 2 is BRAVO's, CHARLIE's and CPUs')
                a = None
                until(g, 'race 2 racing', lambda: len(races_of(feed)) >= 2 and
                      any(m.get('status') == 'racing' for _, m in races_of(feed)[1]), 100,
                      more=f'\nthe server:\n{srv.tail()}\nthe bots:\n{b.tail()}\n{c.tail()}')
                go = time.monotonic()
                until(g, 'race 2 running', lambda: (tags_read() or True) and time.monotonic() - go >= LEAVE_S, 40, step=30)
                g.shot('race2-before-leave')
                c.__exit__(None, None, None)   # (CHARLIE01 leaves mid-race: the relay's "AI drives" for its seat)
                c = None
                left_at = time.monotonic()
                until(g, 'race 2 after the leave', lambda: (tags_read() or True) and time.monotonic() - left_at >= 12, 40, step=30)
                g.shot('race2-after-leave')
                text = log(g)
            finally:
                for x in (a, b, c):
                    if x:
                        x.__exit__(None, None, None)
            server_log = srv.tail(2000)
    shutil.rmtree(folder, ignore_errors=True)
    with open(os.path.join(rec, 'tags.json'), 'w') as f:
        json.dump(tags_seen, f)
    with open(os.path.join(rec, 'server.log'), 'w') as f:
        f.write(server_log)
    with open(os.path.join(rec, 'tv.log'), 'w') as f:
        f.write(text)

    # the server's record of the two races, and the TV's starts of them
    sr = server_races(server_log)
    assert len(sr) >= 2, f'the server raced {sr}'
    (m1, p1), (m2, p2) = sr[0], sr[1]
    assert (p1, p2) == (4, 2), f'the races\' player seats {sr} (four ALFA bots, then BRAVO01 and CHARLIE01)'
    starts = re.findall(r'tv: race start: match (m\d+)', text)
    assert starts[:2] == [m1, m2], f'the TV watched {starts}, the server raced {sr}'
    names1, names2 = {f'ALFA0{i}' for i in range(1, 5)}, {'BRAVO01', 'CHARLIE01'}

    # the live feed's rows (the race page's): race 1, race 2
    fr = races_of(feed)
    assert len(fr) >= 2, f'{len(fr)} races in the feed'
    for what, race, players, names in (('the feed, race 1', fr[0], p1, names1), ('the feed, race 2', fr[1], p2, names2)):
        rows = {(r['id'], r.get('name')) for _, m in race for r in m['rows']}
        check_rows(what, rows, players, names)
        assert {n for _, n in rows if n} == names, f'{what}: the players named {sorted({n for _, n in rows if n})}'
    # the state file: race.live rows while each race is shown (by the players' names it holds: a race's own), results
    live = [(s.get('race') or {}).get('live') for _, s in states.seen if s.get('phase') == 'race']
    live = [x for x in live if isinstance(x, dict)]
    by_race = {1: set(), 2: set()}
    for x in live:
        rows = {(r['id'], r.get('name')) for r in x.get('rows', [])}
        k = 2 if any(n in names2 for _, n in rows) else 1
        by_race[k] |= rows
    check_rows('the state file\'s race.live, race 1', by_race[1], p1, names1)
    check_rows('the state file\'s race.live, race 2', by_race[2], p2, names2)
    results = [s.get('results') for _, s in states.seen if s.get('results')]
    assert results, 'no results in the state file'
    res = results[-1]['rows']
    assert sorted(r['name'] for r in res if r.get('name')) == sorted(names1) and sum(1 for r in res if not r.get('name')) == 2, \
        f'race 1\'s results: {[(r.get("place"), r.get("name"), r.get("machine")) for r in res]}'
    # the name tags: a seat's tag its race's player's name (a CPU's seat none: no name in the data window)
    split = next((i for i, (_, _, n, _) in enumerate(tags_seen) if n > sum(len(r) for r in fr[:1])), len(tags_seen))
    t1 = {x for _, _, _, shown in tags_seen[:split] for x in shown}
    t2 = {x for _, _, _, shown in tags_seen[split:] for x in shown}
    check_rows('the name tags, race 1', t1, p1, names1)
    check_rows('the name tags, race 2', t2, p2, names2)
    # CHARLIE01 left mid-race: its seat (1) keeps its name on the rows to the end (today's rule), no tag after the leave
    last = fr[1][-1][1]
    kept = next((r.get('name') for r in last['rows'] if r['id'] == 1), None)
    assert kept == 'CHARLIE01', f'the left player\'s seat after the leave: {kept!r} (today\'s rule keeps the name)'
    print(f'tv names: races {sr}; the feed\'s race 1 {sorted({(r["id"], r.get("name") or "-" + r.get("machine", "")) for _, m in fr[0] for r in m["rows"]})}; '
          f'race 2 {sorted({(r["id"], r.get("name") or "-" + r.get("machine", "")) for _, m in fr[1] for r in m["rows"]})}; '
          f'tags race 1 {sorted(t1)}, race 2 {sorted(t2)}; the seat CHARLIE01 left mid-race (1) keeps {kept!r} on the rows '
          f'(today\'s rule: the AI drives it, the name stays on cards)', flush=True)

    # the overlay's race page over both races in one load (OBS's one-scene arrangement)
    if OVERLAY and CHROME:
        tool = REPLAY or os.path.join(OVERLAY, 'tools', 'replay.mjs')
        assert os.path.isfile(tool), f'no {tool} (an overlay of fix/tv-names or later, or TV_NAMES_REPLAY)'
        out = os.path.join(rec, 'overlay')
        p = subprocess.run(['node', tool, CHROME, OVERLAY, rec, out, '47868', '40'],
                           capture_output=True, text=True, timeout=300)
        said = (p.stdout + p.stderr).strip().splitlines()
        print('tv names: the overlay: ' + (said[-1] if said else '(nothing said)'), flush=True)
        wrong = [x for x in said if x.startswith('WRONG')]
        assert p.returncode == 0, f'the overlay\'s race page named racers by another race\'s names: {wrong[:3]}'
