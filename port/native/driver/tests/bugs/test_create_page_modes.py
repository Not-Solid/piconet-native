# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""ONLINE > CUSTOM LOBBIES > CREATE lists every official mode the server offers, in the server's order, and a lobby-only
one (Timed race, Fast lap) is picked there with the pad and raced (the owner's try of the 0.7.54 candidate, 2026-12-11:
the list showed six, Quick Play's normal and spicy modes, never the lobby-only ones).

The cause: the program's built-in modes (app/gen_modes.py) were quickplay.toml's [normal] and [[spicy]] only, and the
create page (menu_custom.c ed_allow) lists a built-in row only when the server names it, so a mode of lobby_modes alone
could never be listed. Earlier proofs set the mode with the lobby script (--lobby-script create mode=...), which goes past
the page. Here the page alone: the list read from the tree, the mode chosen by the pad's D-pad, CREATE pressed.

The owner's changes of 2026-12-11 (protocol 5284f77): both modes have "Boost from the start", Off unless the host
turns it on; their clocks start at 30 s; their clock ends without the tick each second of its last ten (clock_beeps
off). Here: the create page's row Off for both; a 30 s Timed race and a 30 s Fast lap made on the page and raced.

On this PC's own test server (piconet_driver/lobby.py, TREE_SERVICE a built service of the release's line) with the
protocol's quickplay folder (CREATE_MODES_QP: another folder of the same files, e.g. the day's), never a Fly stack.

The lap-1 boost and the ticks, one game each, no server: the menu's Practice of the built-in Timed race on Sonic Oval
with CPUs, the smoke test's pilot driving (A held, the stick on the kept line) and the boost button (the stock set's
Y: an Xbox-type pad's Y) tapped every BOOST_EVERY frames from GO. State race.record's first byte says the press reached
the race (0x40, the boost button), race.boost which machines have an energy boost under way and which have no lap done
(PROTOCOL.md "State"). Off: no machine, the player's or a CPU's, boosts before its first lap is done, and the player's
taps boost after it; On: the player's tap boosts on the first lap. The ticks: the Practice's launch file
(APP_RACE_LAUNCH_OUT) raced again with the image's test logs on (debug.dump: a line per sound started, as
test_mode_banner_said.py reads them): no tick 0xA9092700 under Timed race's clock_beeps off; the same race with a test
mode of clock_limit and clock_beeps on (--mode-file) says one each second of the last ten.
  port/native/driver/drive run port/native/driver/tests/bugs/test_create_page_modes.py --exe STAGE [-k NAME]"""
import glob
import json
import math
import os
import re
import shutil
import sys
import time

from piconet_driver import Game, expect
from piconet_driver.lobby import LocalServer, address
from piconet_driver.start import DISC_WIN

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'smoke'))
from pilot import COURSE, SENSE_MIN, TICK as PILOT_TICK, cross, kept_line, steer  # noqa: E402

PORT = int(os.environ.get('CREATE_MODES_PORT', '47968'))
HERE = os.path.dirname(os.path.abspath(__file__))
QP = os.environ.get('CREATE_MODES_QP') or os.path.normpath(
    os.path.join(HERE, '../../../../../external/protocol/protocol/quickplay'))
START = {'args': ['--lobby', address(PORT)], 'frames': 1800, 'cap_s': 560.0}


def official_names():
    """the server's official lobby modes, in its order: quickplay.toml's lobby_modes, each file's `mode "NAME"`"""
    toml = open(os.path.join(QP, 'quickplay.toml'), encoding='utf-8').read()
    files = re.findall(r'"([^"]+\.fzmode)"', re.search(r'lobby_modes\s*=\s*\[(.*?)\]', toml, re.S).group(1))
    names = []
    for f in files:
        text = open(os.path.join(QP, f), encoding='utf-8').read()
        names.append(re.search(r'^mode "([^"]+)"', text, re.M).group(1))
    return names


def server(game):
    linux = game.hello.get('platform') == 'linux'
    return LocalServer(PORT, name='driver-create-modes', laps=None, course=1, vote_seconds=5, choose_seconds=10,
                       voting_minimum=1, bridge=not linux, bridge_seconds=520, extra=['--quick-play', QP])


def mode_rows(game):
    """the create page's mode list as the tree has it: [(id, label, is)] in its order (BUILT-IN, then YOURS)"""
    t = game.tree()
    return [(n.get('id'), n.get('label'), n.get('is') or []) for n in t.nodes
            if (n.get('id') or '').startswith('custom/') and '/modes/' in (n.get('id') or '') and n.get('label')]


def open_create(game):
    game.wait(page='main')
    game.find(id='main/online').press()
    game.wait(page='online')
    game.find(id='online/custom_lobbies').press(frames=1800)
    game.wait(page='custom', frames=900)
    game.wait(still=30)
    game.find(id='custom/create').press()
    game.wait(until={'node': {'id': 'custom/panel0/modes'}}, frames=600)
    game.wait(still=30)


def pick_by_pad(game, name):
    """the D-pad down the list until `name` is the chosen row (a built-in row is the editor's mode once the cursor is
    on it: menu_custom.c ed_take)"""
    rows = mode_rows(game)
    labels = [r[1] for r in rows]
    assert name in labels, f'{name!r} is not in the create page\'s list: {labels}'
    pad = game.pad()
    for _ in range(3):   # (the focus on the list, panel 0: the D-pad's left from the rules)
        if any('focused' in r[2] for r in mode_rows(game)):
            break
        pad.press('dleft')
        game.wait(still=8)
    for _ in range(len(rows) + 2):
        if any(r[1] == name and 'selected' in r[2] for r in mode_rows(game)):
            break
        pad.press('ddown')
        game.wait(still=8)
    chosen = [r[1] for r in mode_rows(game) if 'selected' in r[2]]
    assert chosen == [name], f'the pad did not reach {name!r}: chosen {chosen}, list {labels}'


def check_list(game):
    want = official_names()
    rows = mode_rows(game)
    built_in = [r[1] for r in rows][:len(want)]
    print(f'the create page lists {[r[1] for r in rows]}; the server offers {want}')
    assert built_in == want, f'the create page lists {[r[1] for r in rows]}, the server offers {want}'


def test_create_page_lists_and_races_timed_race(game):
    with server(game) as s:
        try:
            open_create(game)
            check_list(game)
            pick_by_pad(game, 'Timed race')
            game.find(id='custom/hints/start').click()   # (CREATE: START, the hint's button)
            game.wait(page='lobby', frames=1200)
            game.wait(still=60)
            assert 'mode Timed race' in s.tail(100000) or 'Timed race' in game.tree().outline(), game.tree().outline()
            game.find(id='lobby/cpu_racers').press()
            game.wait(still=20)
            game.find(id='lobby/ready').press()
            game.wait(still=20)
            if any(n.get('id') == 'lobby/start_race' for n in game.tree().nodes):   # (alone, Ready starts it)
                game.find(id='lobby/start_race').press(frames=600)
            game.wait(state=[('race.online', '==', True), ('scene.loading', '==', False)], frames=60 * 60)
            print(f'the race on: {game.state().get("race")}')
            # the race runs to its clock (Timed race's default 3 min): the server says the race is over, and the game
            # leaves the race for its results and the lobby
            game.wait(state=('race.on', '==', False), frames=60 * 60 * 5)
            log = s.tail(100000)
            assert 'mode Timed race' in log, log
            assert 'over on its relay' in log or 'race is over' in log, log
        except Exception as e:
            raise AssertionError(f'{e}\nthe server said:\n{s.tail()}') from e


def test_create_page_fast_lap_lobby(game):
    with server(game) as s:
        try:
            open_create(game)
            check_list(game)
            pick_by_pad(game, 'Fast lap')
            game.find(id='custom/hints/start').click()   # (CREATE: START, the hint's button)
            game.wait(page='lobby', frames=1200)
            game.wait(still=60)
            log = s.tail(100000)
            print(log[-2000:])
            assert 'made custom lobby' in log, log
            expect(game.find(id='lobby/start_race')).visible()
            assert 'Fast lap' in game.tree().outline(), game.tree().outline()
        except Exception as e:
            raise AssertionError(f'{e}\nthe server said:\n{s.tail()}') from e


# ---- the create page's new rows: Boost from the start Off; 30 s races

def row_of(game, label):
    """the editor's row (id, value) by its label"""
    for n in game.tree().nodes:
        if n.get('label') == label and (n.get('id') or '').startswith('custom/'):
            return n.get('id'), n.get('value')
    return None, None


def focused_row(game):
    """the rules panel's focused row (id, label), or (None, None)"""
    for n in game.tree().nodes:
        if n.get('parent') == 'custom/panel1' and 'focused' in (n.get('is') or []):
            return n.get('id'), n.get('label')
    return None, None


def step_row(game, label, want, most=40):
    """the row LABEL stepped with the D-pad left until its value is WANT (a value row: right raises, left lowers).
    The row is reached by the pad from the chosen mode: Right into its settings, Down to the row (a walk through the
    modes list would choose another mode: the cursor is the choice)"""
    rid, value = row_of(game, label)
    assert rid, f'no row {label!r} on the create page: {[n.get("label") for n in game.tree().nodes if n.get("label")]}'
    pad = game.pad()
    pad.press('dright')
    game.wait(still=8)
    walked = [focused_row(game)[1]]
    while walked[-1] != label:
        assert len(walked) <= 12, f'{label}: the D-pad down never reached it: {walked}'
        pad.press('ddown')
        game.wait(still=8)
        walked.append(focused_row(game)[1])
    seen = [value]
    while seen[-1] != want:
        assert len(seen) <= most, f'{label}: {want!r} never showed: {seen}'
        pad.press('dleft')
        game.wait(still=8)
        seen.append(row_of(game, label)[1])
        assert seen[-1] != seen[-2], f'{label}: the D-pad left does not change it: {seen}'
    print(f'{label}: {" -> ".join(seen)}')


def boost_row_off(game, mode):
    pick_by_pad(game, mode)
    game.wait(still=30)
    rid, value = row_of(game, 'Boost from the start')
    print(f'{mode}: the create page\'s row "Boost from the start" ({rid}) reads {value!r}')
    assert rid and value == 'Off', f'{mode}: Boost from the start is {value!r} on the create page'


def test_create_page_boost_row_off(game):
    with server(game) as s:
        try:
            open_create(game)
            check_list(game)
            boost_row_off(game, 'Timed race')
            boost_row_off(game, 'Fast lap')
        except Exception as e:
            raise AssertionError(f'{e}\nthe server said:\n{s.tail()}') from e


def game_log(game):
    with open(os.path.join(game.trace.dir, 'game.log'), encoding='utf-8', errors='replace') as f:
        return f.read()


DISQUALIFIED = 254   # a results row's state the game's times list draws as DISQUALIFIED (state race.lap_times.row)


def fast_lap_rows(lt, racers):
    """Fast lap's results (state race.lap_times, read once the results stand): a racer with a lap at the clock (a time
    given: seat.result_time) has its best lap as its time to the thousandth and a place, in the best laps' order; a
    racer with none is DISQUALIFIED (row 254, the game's own word in place of a time), after every racer with a lap.
    Gives the seats disqualified"""
    timed = sorted((k for k in range(racers) if lt['given'][k] >= 0), key=lambda k: (lt['given'][k], lt['row'][k]))
    dq = [k for k in range(racers) if lt['given'][k] < 0]
    for k in timed:
        assert lt['column'][k] == lt['given'][k], f'seat {k}: its time is not its best lap: {lt}'
    assert [lt['row'][k] for k in timed] == list(range(len(timed))), f'the places are not the best laps\' order: {lt}'
    assert all(lt['row'][k] == DISQUALIFIED for k in dq), f'a racer with no lap is not DISQUALIFIED: {dq}, {lt}'
    assert sorted(lt['order'][len(timed):racers]) == dq, f'the disqualified are not after every racer with a lap: {lt}'
    return dq


def race_30s(game, mode, length_label, cpus=True, results=False, points=False, length='30 s'):
    """a 30 s MODE made on the create page and raced, with CPUs (the lobby's vote) or alone; RESULTS: the results as
    the race ends by its clock: every racer's page opens (the times list, or the points page), a picture 120 frames
    after the race's own results page stood, still there 300 frames on with the pad at rest, left by a new A; POINTS:
    a points mode's page (race.points_page) instead of every racer's page"""
    with server(game) as s:
        try:
            open_create(game)
            pick_by_pad(game, mode)
            game.wait(still=30)
            step_row(game, length_label, length)
            game.find(id='custom/hints/start').click()   # (CREATE: START, the hint's button)
            game.wait(page='lobby', frames=1200)
            game.wait(still=60)
            if cpus:
                game.find(id='lobby/cpu_racers').press()
                game.wait(still=20)
            game.find(id='lobby/ready').press()
            game.wait(still=20)
            if any(n.get('id') == 'lobby/start_race' for n in game.tree().nodes):   # (alone, Ready starts it)
                game.find(id='lobby/start_race').press(frames=600)
            game.wait(state=[('race.online', '==', True), ('scene.loading', '==', False)], frames=60 * 60)
            on_at = game.state()['frame']
            racers = game.state()['race'].get('racers')
            if results:
                # the results' pages as the HUD's meter race/results_clock says them (left/total ms: 15000 the race's
                # own page or a points page, 30000 every racer's page: session.cpp RESULTS_FIRST_PAGE, RESULTS_LEAVE);
                # timed by the game's own frame (a lobby's race does not wait for the driver)
                def clock():
                    for n in game.tree().nodes:
                        if n.get('id') == 'race/results_clock' and n.get('value'):
                            left, total = (int(v) for v in str(n['value']).split('/'))
                            return left, total
                    return None
                page = None
                seen_best = {}   # every best lap the game held for a seat during the race, sampled
                for _ in range(60 * 150 // 10):
                    game.advance(10)
                    page = clock()
                    lt_now = None if page else game.state()['race'].get('lap_times')
                    for k, best in enumerate((lt_now or {}).get('best', [])):
                        if best > 0:
                            seen_best.setdefault(k, set()).add(best)
                    if page and (page[1] == 30000 or (points and game.state()['race'].get('points_page'))):
                        break
                assert page, 'the results never began'
                opened = game.state()['frame']
                listed = page[1] == 30000
                points_seen = bool(game.state()['race'].get('points_page'))
                shot_at = still_at = None
                pages = [page]
                while True:
                    game.advance(10)
                    frame = game.state()['frame']
                    now = clock()
                    if now and now[1] != pages[-1][1]:
                        pages.append(now)
                    if shot_at is None and frame >= opened + 120:
                        shot_at = frame
                        game.shot(f'results-{mode.replace(" ", "-").lower()}-{"cpus" if cpus else "alone"}')
                    if frame >= opened + 300:
                        still_at, still = frame, now
                        times_at_results = game.state()['race'].get('lap_times')
                        break
                log = game_log(game)
                left_early = 'the player left the results' in log
                lines = [l for l in log.splitlines() if ('results' in l or "racer's page" in l) and 'fzgx' in l]
                print(f'{mode}, {racers} racer(s): the page opened at frame {opened} (its clock {page}); every '
                      f'racer\'s page: {listed}; the points page: {points_seen}; picture at frame {shot_at}; at frame '
                      f'{still_at} the clock {still}; pages seen {pages}; left with the pad at rest: {left_early}\n'
                      + '\n'.join(lines[-8:]), flush=True)
                assert not left_early and still, f'{mode} with {racers} racer(s): the results were left with the pad at rest'
                if points:
                    assert points_seen, f'{mode} with {racers} racer(s): the points page never opened'
                    assert all(p[1] != 30000 for p in pages), f'{mode} with {racers} racer(s): every racer\'s page opened'
                else:
                    assert listed and still[1] == 30000, f'{mode} with {racers} racer(s): every racer\'s page did not stand'
                for _ in range(2 if points else 1):   # (a points page: VS RESULTS, then VS TOTAL RANKING, whose A leaves)
                    if 'the player left the results' in game_log(game):
                        break
                    game.pad().press('a')
                    for _ in range(20):
                        game.advance(30)
                        if 'the player left the results' in game_log(game):
                            break
                log = game_log(game)
                assert 'the player left the results' in log, 'a new A did not leave the results'
                assert 'A pressed for the player' not in log, 'the clock pressed A, not the test'
                if mode == 'Fast lap':
                    # the results' time column: each racer's best lap as the game times it, to the thousandth; a racer
                    # with no lap at the clock is DISQUALIFIED (seat.disqualified, the owner's 2026-12-11), no time,
                    # after every racer with a lap
                    # (a CPU drives on after the clock and may better its lap then: the game's best at the results can
                    # be below the time the race ended with; the time shown is one the game held during the race)
                    lt = times_at_results
                    later = [k for k, best in enumerate(lt['best'][:racers]) if best > 0 and best != lt['given'][k]]
                    print(f'{mode}: lap times at the results (thousandths a seat): best {lt["best"]}, given '
                          f'{lt["given"]}, column {lt["column"]}, rows {lt["row"]}, order {lt["order"]}; seats whose '
                          f'best changed after the clock: {later}', flush=True)
                    fast_lap_rows(lt, racers)
                    for k in range(racers):
                        if lt['given'][k] >= 0:
                            assert lt['given'][k] in seen_best.get(k, ()), (
                                f'seat {k}: its results time {lt["given"][k]} is no best lap the game held: '
                                f'{sorted(seen_best.get(k, ()))}')
                        else:
                            assert not seen_best.get(k), f'seat {k} had a lap and no results time: {lt}'
            game.wait(state=('race.on', '==', False), frames=60 * 60 * 2)
            took = game.state()['frame'] - on_at
            log = s.tail(100000)
            print(f'{mode} 30 s, {racers} racer(s): the race and results took {took} frames; the server\'s last '
                  f'lines:\n' + log[-2000:])
            assert f'mode {mode}' in log, log
            assert 'over on its relay' in log or 'race is over' in log, log
        except Exception as e:
            raise AssertionError(f'{e}\nthe server said:\n{s.tail()}') from e


def test_create_page_timed_race_no_at_clock(game):
    """the owner, 2026-12-11: Timed race stops at the clock only. The create page's rows for Timed race and its lobby's
    rule line say nothing of "At the clock" (a picture of each)"""
    gone = ('At the clock', 'Stop at once', 'Finish the lap')
    with server(game) as s:
        try:
            open_create(game)
            pick_by_pad(game, 'Timed race')
            game.wait(still=30)
            rows = [(n.get('id'), n.get('label'), n.get('value')) for n in game.tree().nodes
                    if (n.get('id') or '').startswith('custom/') and n.get('parent') == 'custom/panel1']
            print(f'Timed race on the create page: {rows}', flush=True)
            game.shot('create-page-timed-race')
            said = [t for t in gone if t in game.tree().outline()]
            assert not said, f'the create page says {said}: {rows}'
            assert any(r[1] == 'Race length' for r in rows), rows
            game.find(id='custom/hints/start').click()   # (CREATE: START, the hint's button)
            game.wait(page='lobby', frames=1200)
            game.wait(still=60)
            outline = game.tree().outline()
            print(f'the lobby:\n{outline}', flush=True)
            game.shot('lobby-timed-race')
            assert 'Timed race' in outline, outline
            said = [t for t in gone if t in outline]
            assert not said, f'the lobby says {said}'
        except Exception as e:
            raise AssertionError(f'{e}\nthe server said:\n{s.tail()}') from e


def test_create_page_timed_race_30s(game):
    race_30s(game, 'Timed race', 'Race length')


def test_create_page_fast_lap_30s(game):
    race_30s(game, 'Fast lap', 'Session length')


def test_fast_lap_alone_results_stand(game):
    """the owner's 2026-12-11 (row A): a Fast lap of one racer left its results at once (the first page's A, pressed
    for a racer still racing, leaves with one racer: fn_1_14A328); now the times list opens and stands"""
    race_30s(game, 'Fast lap', 'Session length', cpus=False, results=True)


def test_fast_lap_cpus_results_stand(game):
    """with CPUs, 90 s: the CPUs' laps give the time column its best laps to the thousandth"""
    race_30s(game, 'Fast lap', 'Session length', cpus=True, results=True, length='90 s')


def test_timed_race_alone_points_page(game):
    race_30s(game, 'Timed race', 'Race length', cpus=False, results=True, points=True)


# ---- the lap-1 boost (the menu's Practice of Timed race; no server)

BOOST_BIT = 0x40       # race.record's first byte: the boost button
BOOST_EVERY = 20       # frames between taps of the boost button
OFF_LENGTH = '1 min 30 s'   # long enough for the first lap and boosts after it (a test game runs 3 minutes at most)
OFF_FRAMES = 60 * 92        # the session's frames read, to its clock
SESSION_FRAMES = 60 * 90    # OFF_LENGTH's clock in steps (the race clock counts a step from GO)
RUN_DIR = os.environ.get('CREATE_MODES_DIR', '/mnt/d/FZero/create-modes-run')
RUN_AS_GAME = os.environ.get('CREATE_MODES_DIR_AS_GAME', 'D:/FZero/create-modes-run')
TICK = 'A9092700'


def start_opts():
    """the run's own program and options (as test_attack_refused.py takes them), without what this test sets"""
    opts = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
    return {k: v for k, v in opts.items() if k not in ('args', 'settings', 'pictures', 'name', 'trace', 'frames',
                                                       'cap_s', 'env', 'doc_files')}, dict(opts.get('env') or {})


class Pilot:
    """test_attack_refused.py's: A held, the stick's sense measured once, then pure pursuit on the kept line"""
    def __init__(self, g, line):
        self.g, self.line, self.pad = g, line, g.pad()
        self.prev, self.right, self.calib, self.n = None, None, None, 0
        self.pad.hold('a')
        self.s = g.state()

    def frame(self, frames=1):
        """FRAMES frames on (the stick moved every PILOT_TICK: FRAMES 1, 2 or PILOT_TICK; a state read costs the run
        wall time, and a test game runs 3 minutes at most)"""
        st = self.s
        r = st['race']
        if self.n % PILOT_TICK == 0 and r.get('pos'):
            at = (r['pos'][0], r['pos'][2])
            moved = self.prev is not None and math.dist(self.prev, at) > 0.5
            heading = (at[0] - self.prev[0], at[1] - self.prev[1]) if moved else None
            if self.right is None and moved and r.get('speed', 0) > 300:
                if self.calib is None:
                    self.calib = [heading, st['frame']]
                    self.pad.stick(0.6, 0)
                elif st['frame'] - self.calib[1] >= 6 * PILOT_TICK:
                    turn = cross(self.calib[0], heading)
                    if abs(turn) >= SENSE_MIN:
                        self.right = 1.0 if turn > 0 else -1.0
            elif self.right is not None and moved:
                self.pad.stick(steer(self.line, at, heading, self.right), 0)
            if moved or self.prev is None:
                self.prev = at
        self.n += frames
        self.g.advance(frames)
        self.s = self.g.state()
        return self.s['race']


def step_left(g, rid, want, most=40):
    """the row RID stepped with the D-pad left until its value is WANT (a delay's words do not read as a number, so
    Node.set would step right only)"""
    node = g.find(id=rid)
    node._focus()
    seen = [node.node().get('value')]
    pad = g.pad()
    while seen[-1] != want:
        assert len(seen) <= most, f'{rid}: {want!r} never showed: {seen}'
        pad.press('dleft')
        g.wait(still=8)
        seen.append(g.find(id=rid).node().get('value'))
        assert seen[-1] != seen[-2], f'{rid}: the D-pad left does not change it: {seen}'
    print(f'{rid}: {" -> ".join(str(v) for v in seen)}', flush=True)


def practice_timed_race(g, length, boost, cpus=True, mode='timed_race', alone=False):
    """the menu's Practice of the built-in Timed race (or MODE, fast_lap) on Sonic Oval: LENGTH, Boost from the start
    BOOST, CPUs (ALONE: the CPU racers row set to none; else left as it stands)"""
    g.wait(page='main')
    g.find(id='main/practice').press()
    g.wait(page='practice')
    g.find(id='practice/settings/course').click()
    expect(g.find(id='practice/courses')).state('open')
    g.find(id=f'practice/courses/cards/course_{COURSE}').press()
    expect(g.find(id='practice/courses')).gone()
    g.find(id=f'practice/modes/{mode}').click()
    g.wait(until={'node': {'id': 'practice/settings', 'label': {'timed_race': 'Timed race', 'fast_lap': 'Fast lap'}[mode]}})
    rows = [(n.get('id'), n.get('value')) for n in g.tree().nodes if (n.get('id') or '').startswith('practice/settings/')]
    print(f'the Practice settings of {mode}: {rows}', flush=True)
    g.find(id='practice/settings/length').click()
    step_left(g, 'practice/settings/length', length)
    g.find(id='practice/settings/boost_first').click()
    g.find(id='practice/settings/boost_first').set(boost)
    if cpus:
        now = g.find(id='practice/settings/cpu_racers').node().get('value', '')   # (before the click: A steps it)
        g.find(id='practice/settings/cpu_racers').click()
        g.find(id='practice/settings/cpu_racers').set('5' if str(now).isdigit() else 'Always')
    elif alone:
        g.find(id='practice/settings/cpu_racers').click()
        g.find(id='practice/settings/cpu_racers').set('Off')   # (the row: Off, then 1 to 29)
    expect(g.find(id=f'practice/modes/{mode}')).state('selected')
    rows = [(n.get('id'), n.get('value')) for n in g.tree().nodes if (n.get('id') or '').startswith('practice/settings/')]
    print(f'raced with: {rows}', flush=True)
    g.find(id='practice/settings/start').click()
    g.wait(frames=1800, state=[('race.on', '==', True), ('scene.loading', '==', False)])


def boost_run(g, frames, step=2):
    """the pilot driving and the boost button tapped every BOOST_EVERY frames for FRAMES frames (or to the race's end),
    read every STEP frames: (frame, the press reached the race, the player's boost, every seat's, the seats on lap one,
    the player's seat)"""
    until = time.monotonic() + 100   # (the menu's part done: a test game runs 3 minutes at most)
    p = Pilot(g, kept_line())
    rows = []
    lap_at = None
    for i in range(0, frames, step):
        if time.monotonic() > until or (lap_at is not None and i - lap_at >= 900):
            break   # (900 frames after the player's first lap: its boosts after it)
        if i % BOOST_EVERY == 0:
            p.pad.hold('y')
        elif i % BOOST_EVERY == 4:
            p.pad.release('y')
        r = p.frame(step)
        if not r.get('on', True) or 'boost' not in r:
            break
        b = r['boost']
        if lap_at is None and not b['lap_one'] >> r['seat'] & 1:
            lap_at = i
        rows.append((p.s['frame'], int(r.get('record', '00')[:2], 16) & BOOST_BIT != 0, b['seat'], b['seats'],
                     b['lap_one'], r['seat']))
    return rows


def test_practice_lap_one_boost_refused_off():
    o, env = start_opts()
    with Game.start(name='boost-off', pictures='off', env=dict(env, AURORA_TEST_LOCKSTEP='1'), **o) as g:
        practice_timed_race(g, OFF_LENGTH, 'Off')
        rows = boost_run(g, OFF_FRAMES)
    assert rows, 'no race frames read'
    me = rows[0][5]
    pressed = [f for f, pr, *_ in rows if pr]
    mine_lap_one = [f for f, pr, mine, seats, lap1, _ in rows if mine and lap1 >> me & 1]
    cpus_lap_one = [(f, seats & lap1 & ~(1 << me)) for f, pr, mine, seats, lap1, _ in rows if seats & lap1 & ~(1 << me)]
    lap_done = next((f for f, pr, mine, seats, lap1, _ in rows if not lap1 >> me & 1), None)
    mine_after = [f for f, pr, mine, seats, lap1, _ in rows if mine and not lap1 >> me & 1]
    cpus_after = [f for f, pr, mine, seats, lap1, _ in rows if seats & ~lap1 & ~(1 << me)]
    print(f'Off: {len(rows)} frames from frame {rows[0][0]}; the boost button reached the race on {len(pressed)} frames; '
          f'the player\'s first lap done at frame {lap_done}; the player boosting on lap one {len(mine_lap_one)} frames, '
          f'after it {len(mine_after)} frames (first {mine_after[:1]}); a CPU boosting on its lap one {len(cpus_lap_one)} '
          f'frames {cpus_lap_one[:5]}; a CPU boosting after its lap one {len(cpus_after)} frames (first {cpus_after[:1]})')
    assert pressed, 'the boost button never reached the race'
    assert not mine_lap_one, f'the player boosted on the first lap with Boost from the start Off: frames {mine_lap_one[:10]}'
    assert not cpus_lap_one, f'a CPU boosted on its first lap with Boost from the start Off: {cpus_lap_one[:10]}'
    assert lap_done is not None, 'the player never finished the first lap: the unlock is not shown'
    assert mine_after, 'the player\'s taps never boosted after the first lap'
    assert cpus_after, 'no CPU boosted after its first lap'


def test_practice_lap_one_boost_taken_on():
    o, env = start_opts()
    with Game.start(name='boost-on', pictures='off', env=dict(env, AURORA_TEST_LOCKSTEP='1'), **o) as g:
        practice_timed_race(g, '30 s', 'On', cpus=False)
        rows = boost_run(g, 60 * 25)
    assert rows, 'no race frames read'
    me = rows[0][5]
    pressed = [f for f, pr, *_ in rows if pr]
    mine_lap_one = [f for f, pr, mine, seats, lap1, _ in rows if mine and lap1 >> me & 1]
    print(f'On: {len(rows)} frames; the boost button reached the race on {len(pressed)} frames; the player boosting on '
          f'lap one {len(mine_lap_one)} frames (first at frame {mine_lap_one[:1]}, the race read from frame {rows[0][0]})')
    assert pressed, 'the boost button never reached the race'
    assert mine_lap_one, 'with Boost from the start On the player\'s taps never boosted on the first lap'


# ---- Fast lap's best lap is the game's own, to the thousandth (the owner, 2026-12-11: "Why does the time get
# rounded?"): the HUD's BEST (show_time) is the player's best lap as the game's lap list at the top right has it, and
# every racer's results time (seat.result_time) its best lap; a sample right after a lap may still show the one before
# (the mode reads the lap the step after). The results time is read while the session's clock runs: at the clock the
# mode ends the race and runs no rule after (core mode.cpp Run: END), so a CPU's lap driven past the clock betters the
# game's best and not the results (stage4-fin, 2026-12-11: seat 4's lap 14522 after the clock, its results 14684).
# Since rule set 3 the player's own machine drives on under the CPU after the clock too (mode.cpp After): a lap it
# betters then moves the game's best and lap list, not the HUD's BEST (show_time, a rule of the mode), so the HUD's BEST
# is compared up to the clock as well.
# The clock (clock_limit, the race clock from GO) is read from GO: the first sample the player's machine moves (A held
# from the countdown on), less a second (GO seen up to a sample late, the machine's first steps slow)

def test_practice_fast_lap_best_is_the_games():
    o, env = start_opts()
    with Game.start(name='fast-lap-best', pictures='off', env=dict(env, AURORA_TEST_LOCKSTEP='1'), **o) as g:
        practice_timed_race(g, OFF_LENGTH, 'Off', mode='fast_lap')
        p = Pilot(g, kept_line())
        samples = []
        until = time.monotonic() + 100   # (the menu's part done: a test game runs 3 minutes at most)
        for i in range(OFF_FRAMES // PILOT_TICK):
            r = p.frame(PILOT_TICK)
            if not r.get('on', True) or 'lap_times' not in r:
                break
            samples.append((p.s['frame'], r['seat'], r['lap_times'], r.get('speed', 0)))
            if r.get('laps_done', 0) >= 3 or time.monotonic() > until:
                break
    assert samples, 'no race frames read'
    me = samples[0][1]
    go = next((f for f, _, _, speed in samples if speed > 0), None)
    assert go is not None, 'the player\'s machine never moved: no GO read'
    clock_end = go + SESSION_FRAMES - 60   # (the session's clock less a second: see above)
    past = [f for f, *_ in samples if f >= clock_end]
    print(f'GO read at frame {go}: the results times compared to frame {clock_end} (the clock), {len(past)} samples '
          f'after it not compared', flush=True)
    off_hud, off_given, off_list, prev = [], [], [], None
    for frame, _, lt, _ in samples:
        changed = prev is not None and lt['best'] != prev['best']
        mine = lt['best'][me]
        if mine > 0 and lt['shown'] != mine and not changed and frame < clock_end:
            off_hud.append((frame, lt['shown'], mine))
        laps = [x for x in lt['list'] if x > 0]
        if mine > 0 and laps and min(laps) != mine:
            off_list.append((frame, mine, lt['list']))
        for k, best in enumerate(lt['best']):
            if best > 0 and lt['given'][k] != best and not changed and frame < clock_end:
                off_given.append((frame, k, lt['given'][k], best))
        prev = lt
    last = samples[-1][2]
    mine = last['best'][me]
    steps = [b for b in last['best'] if b > 0 and b * 60 % 1000 != 0]
    print(f'Fast lap practice: {len(samples)} samples to frame {samples[-1][0]}; the player\'s lap list {last["list"]}, '
          f'its best {mine}, BEST shown {last["shown"]}; every seat\'s best {last["best"]}, results times given '
          f'{last["given"]}; bests that are not a whole step {len(steps)} of {sum(1 for b in last["best"] if b > 0)}; '
          f'BEST not the best {off_hud[:5]}; best not the lap list\'s least {off_list[:5]}; given not the best '
          f'{off_given[:5]}', flush=True)
    assert mine > 0, 'the player never finished a lap'
    assert not off_list, f'the best lap is not the least of the lap list: {off_list[:5]}'
    assert not off_hud, f'BEST is not the player\'s best lap: {off_hud[:5]}'
    assert not off_given, f'a results time is not its seat\'s best lap: {off_given[:5]}'
    assert last['shown'] == mine


# ---- Fast lap disqualifies a racer with no lap at the clock (the owner's try of the 0.7.60 candidate, 2026-12-11: "If
# a player races on fast lap and simply sits there without completing any laps, they get a time of 30 seconds. They
# should be disqualified."). The menu's Practice of the built-in Fast lap on Sonic Oval, one game each, no server: at
# the clock (the end hands the racing seats to the CPU: seats_now.handed) the results' rows are read (lap_times: row,
# order, given, column) and pictured; the times list stands with the pad at rest, A leaves it to the page after the race.
# Before the clock nothing of the race changes for the racer with no lap: it is not out and its machine is not stopped.

def fast_lap_ended(r):
    """the end clause has run: the racing seats handed to the CPU (seats_now.handed), or a results time written"""
    lt = r.get('lap_times') or {}
    return bool((r.get('seats_now') or {}).get('handed')) or any(c >= 0 for c in lt.get('column', []))


def practice_fast_lap_results(name, length, cpus, drive, read_frames=60 * 100):
    """a Practice of Fast lap (LENGTH, CPUs or alone), the player driving (DRIVE: the pilot) or sitting (the pad at rest
    from the menu on); at the end the rows read, a picture of the times list 4 s on, the list still there 300 frames
    later, then A to the page after the race. Gives (lap_times at the list, the player's seat, racers, out at the end,
    the frames the player's machine was out or stopped before the end)"""
    o, env = start_opts()
    with Game.start(name=name, pictures='off', env=dict(env, AURORA_TEST_LOCKSTEP='1'), **o) as g:
        practice_timed_race(g, length, 'Off', cpus=cpus, mode='fast_lap', alone=not cpus)
        until = time.monotonic() + 140   # (a test game runs 3 minutes at most)
        p = Pilot(g, kept_line()) if drive else None
        if p is None:
            g.pad().release('a')
        outs = []
        i = 0
        while True:
            if p is not None:
                r = p.frame(PILOT_TICK)
                s = p.s
            else:
                g.advance(PILOT_TICK)
                s = g.state()
                r = s['race']
            i += PILOT_TICK
            assert time.monotonic() < until and i < read_frames and r.get('on', True), f'{name}: the race never ended: {r}'
            if fast_lap_ended(r):
                break
            now = r.get('seats_now') or {}
            if now.get('out', 0) >> r['seat'] & 1:
                outs.append(s['frame'])
        me, end = r['seat'], s['frame']
        at_end = r['seats_now']
        racers = len(at_end['speed'])
        if p is not None:
            p.pad.release('a')
            p.pad.stick(0, 0)
        g.advance(60 * 4)
        shot = g.shot(f'results-{name}')
        lt = g.state()['race']['lap_times']
        print(f'{name}: the end by frame {end}, {racers} racers, the player seat {me}; at the end {at_end}; the '
              f'player out before the end on {len(outs)} reads; at the list (4 s on) lap times {lt}; picture {shot}',
              flush=True)
        g.advance(300)
        st = g.state()
        assert st['scene']['kind'] == 'practice', st['scene']
        assert not any((n.get('id') or '').startswith('after/') for n in g.tree().nodes), 'the list did not stand'
        lt2 = st['race'].get('lap_times') or {}
        assert lt2.get('row') == lt['row'] and lt2.get('order') == lt['order'], (lt, lt2)
        for _ in range(3):   # (A leaves the times list to the page after the race)
            g.pad().press('a')
            try:
                g.wait(page='after', frames=600)
                break
            except Exception:
                pass
        g.wait(page='after', frames=60)
        for key in ['retry', 'next_course', 'main_menu']:
            expect(g.find(id=f'after/{key}')).visible()
        print(f'{name}: the page after the race: RETRY, NEXT COURSE, MAIN MENU', flush=True)
    return lt, me, racers, at_end, outs


def test_practice_fast_lap_sitter_disqualified():
    """30 s with CPUs, the player never moves: the player DISQUALIFIED and last, the CPUs with a lap their best laps to
    the thousandth in their order; the player was never out before the end and is handed to the CPU at it"""
    lt, me, racers, at_end, outs = practice_fast_lap_results('fl-sit-cpus', '30 s', cpus=True, drive=False)
    dq = fast_lap_rows(lt, racers)
    assert racers > 1 and me in dq, f'the player (seat {me}) is not disqualified: {lt}'
    assert dq != [me] or lt['order'][racers - 1] == me, f'the player is not last: {lt}'
    assert any(lt['given'][k] >= 0 for k in range(racers) if k != me), f'no CPU had a lap: {lt}'
    assert not outs and not (at_end['out'] >> me & 1), f'the player was out before the end: {outs}, {at_end}'
    assert at_end['handed'] >> me & 1, f'the player is not handed to the CPU at the end: {at_end}'


def test_practice_fast_lap_alone_disqualified():
    """30 s alone, no lap: the one row DISQUALIFIED; the list stands until A, then RETRY / NEXT COURSE / MAIN MENU"""
    lt, me, racers, at_end, outs = practice_fast_lap_results('fl-sit-alone', '30 s', cpus=False, drive=False)
    assert racers == 1 and fast_lap_rows(lt, racers) == [me], lt


def test_practice_fast_lap_driven_lap_keeps_its_time():
    """90 s with CPUs, the player driving (the pilot): every racer with a lap has its best lap as its time to the
    thousandth, the places by the best laps; the player with a lap is not disqualified"""
    lt, me, racers, at_end, outs = practice_fast_lap_results('fl-drive', OFF_LENGTH, cpus=True, drive=True)
    dq = fast_lap_rows(lt, racers)
    assert lt['given'][me] > 0 and me not in dq, f'the player had no lap: {lt}'
    assert any(c * 60 % 1000 != 0 for c in lt['column'][:racers] if c > 0), f'no time between whole steps: {lt}'


# ---- the clock's ticks: none under clock_beeps off, one a second of the last ten with clock_beeps on

CONTROL_MODE = """// a test: the clock as Timed race's, its ticks on (clock_beeps on, the game's own)
mode "Ticks on" { api 0.7.60; about "A test of clock_beeps on."; }
laps unlimited;
clock_limit 30s;
clock_beeps on;
race_waits everyone;
rule "Clock" { event each seat; when race.started; do { show seat, TIMER; } }
"""


def log_of(g):
    with open(os.path.join(g.trace.dir, 'game.log'), encoding='utf-8', errors='replace') as f:
        return f.read()


def ticks_of(o, env, name, args):
    with Game.start(name=name, pictures='off', env=env, args=['--disc', DISC_WIN, '--frames', '4200'] + args, **o) as g:
        for _ in range(30):
            g.advance(150)
            m = re.findall(r'race clock (\d+)', log_of(g))
            if m and int(m[-1]) > 30 * 60 + 60:
                break
        text = log_of(g)
    assert 'sim: sound ' in text, f'{name}: no sound lines: the image logs were not on (debug.dump)'
    clocks = re.findall(r'race clock (\d+)', text)
    said = [int(s) for v, s, rest in re.findall(r'sim: sound ([0-9A-F]{8}) at step (\d+)(.*)', text)
            if v == TICK and 'run again' not in rest]
    print(f'{name}: the race clock to {clocks[-1] if clocks else None}; {TICK} said at steps {said}')
    return said, int(clocks[-1]) if clocks else 0


# the ticks' proof in three tests, one game each (run one by one, in this order: -k test_clock_ticks_launch, then
# test_clock_ticks_off, then test_clock_ticks_on): the first writes the Practice's launch file into RUN_DIR, the
# second races it (Timed race, clock_beeps off), the third the same race with a control mode (clock_beeps on)

def test_clock_ticks_launch():
    shutil.rmtree(RUN_DIR, ignore_errors=True)
    os.makedirs(RUN_DIR)
    o, env = start_opts()
    with Game.start(name='ticks-menu', pictures='off', env=dict(env, APP_RACE_LAUNCH_OUT=RUN_AS_GAME + '/tr'), **o) as g:
        practice_timed_race(g, '30 s', 'Off', cpus=False)
        g.wait(frames=1500, until={'node': {'id': 'race/map'}})
    files = sorted(glob.glob(os.path.join(RUN_DIR, 'tr-*.json')))
    assert files, f'no launch file written to {RUN_DIR} (APP_RACE_LAUNCH_OUT)'
    with open(files[-1], encoding='utf-8') as f:
        launch = json.load(f)
    launch['debug'] = {'dump': {'step': 900000, 'prefix': RUN_AS_GAME + '/never'}}
    with open(os.path.join(RUN_DIR, 'tr-logs.json'), 'w', encoding='utf-8') as f:
        json.dump(launch, f)
    control = json.loads(json.dumps(launch))
    del control['match']['match']['setup']['mode']
    with open(os.path.join(RUN_DIR, 'on-logs.json'), 'w', encoding='utf-8') as f:
        json.dump(control, f)
    with open(os.path.join(RUN_DIR, 'ticks_on.fzmode'), 'w', encoding='utf-8') as f:
        f.write(CONTROL_MODE)


def test_clock_ticks_off():
    assert os.path.exists(os.path.join(RUN_DIR, 'tr-logs.json')), 'run test_clock_ticks_launch first'
    o, env = start_opts()
    off, off_to = ticks_of(o, env, 'ticks-off', ['--config', RUN_AS_GAME + '/tr-logs.json'])
    assert off_to >= 30 * 60 - 60, f'the race did not reach its clock\'s end: {off_to}'
    assert off == [], f'Timed race (clock_beeps off) said the tick at steps {off}'


def test_clock_ticks_on():
    assert os.path.exists(os.path.join(RUN_DIR, 'on-logs.json')), 'run test_clock_ticks_launch first'
    o, env = start_opts()
    on, on_to = ticks_of(o, env, 'ticks-on', ['--config', RUN_AS_GAME + '/on-logs.json',
                                              '--mode-file', RUN_AS_GAME + '/ticks_on.fzmode'])
    assert on_to >= 30 * 60 - 60, f'the race did not reach its clock\'s end: {on_to}'
    assert len(on) >= 9 and all(b - a == 60 for a, b in zip(on, on[1:])), f'the control (clock_beeps on) said {on}'
    shutil.rmtree(RUN_DIR, ignore_errors=True)
