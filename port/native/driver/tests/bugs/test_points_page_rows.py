# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The results' points page of a race that ends by itself shows every row's own award (+N) and own total, in place
order, all 30 rows (the ones it scrolls to included).

The fault (modeprop-3, 2026-12-09; run mq7 of modeprop-2, Timed race with "Finish the lap you are on", 30 seats): every
row's total was right (award's points: sim_rules_results.c mode_sort writes each record's +0x4 from the mode's block as
the page opens) but its +N was the Grand Prix's points for the order the racers had finished in (100, 93, 87 ...). The
game books a finish (fn_1_2E928) with the race type of a race of ours (3, not VS's 0) as a Grand Prix's: the record's
+0x9 gets the cup's points by finishing order. The core's end clause writes award's points over it (mode.cpp EndClause),
but only when the mode ends the race (end_race, the clock); a race whose racers have all finished ends by itself and
kept the cup's points. The +N now comes from the mode's block as the page opens, as the total does.

One game: the player's own mode (doc_files) raced from the menu's Practice with 29 CPUs: at 12 s every racer still in
is awarded 31 - its place (30 down to 1: never the cup's points at that place) and finished; the mode does not end the
race (its clock, 2 minutes, is a backstop only), so the race ends by itself once they all have finished (race_waits
everyone). On the points page (state race.points_page: each
row as the page draws it) every row's +N and total are its seat's award, the rows in place order, every racer once.

The +N of a large award (faults-1 p353, 2026-12-10): a mode may award any whole number (MODE-REFERENCE `award`), and
`points_table game` gives the winner 100, but the page drew every +N above 99 as +99 (the game's drawer fn_1_148444
holds its mode 3, the points page, to two digits, and the record's +0x9 the row takes it from is one byte) while the
total beside it was right. The +N is now the seat's points from award held to 999, as the same drawer holds its Grand
Prix pages' +N (three digits: the game's own widest, clear of the name); the total stays held to its 16-bit field.
test_points_gain_wide: six racers awarded 70000, 65535, 1000, 256, 100 and 7 by place; every row's +N is its award held
to 999, its total its award held to 65535; the page's picture is taken.
  port/native/driver/drive run port/native/driver/tests/bugs/test_points_page_rows.py --exe OUT"""
import json
import os

from piconet_driver import Game, expect

COURSE = 1           # Mute City Twist Road
CPUS = 29
AT_S = 12
GAIN_MOST = 999      # the +N: the drawer's Grand Prix field (sim_rules_results.c mode_gain)
TOTAL_MOST = 65535   # the total: the results' 16-bit total field (mode.cpp EndClause, sim_rules_results.c mode_sort)
MODE = f'''// a test: at {AT_S} s every racer still in is awarded by its place and finished; the race ends by itself
mode "Points rows" {{ api 0.7.60; about "A test of the points page of a race that ends by itself."; }}

param cpu_racers "CPU racers" choice ["Off", "Vote", "Always"] default "Always";   // (Practice: its count of CPUs)
cpus cpu_racers;
laps unlimited;
clock_limit 2min;      // (a backstop: the race ends by itself long before)
race_waits everyone;
results_title "POINTS ROWS";
results points;
results_times off;

global int done;

rule "Award and finish" {{
  event every step;
  when race.started and race.steps >= {AT_S}s and done == 0;
  do {{
    done = 1;
    int n = 1;
    for each seat where racing by standing {{ {{give}} seat.place = n; finish_seat seat; n += 1; }}
  }}
}}
'''


def start_opts():
    """the run's own program and options (as test_mode_banner_said.py takes them), without what this test sets"""
    opts = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
    return {k: v for k, v in opts.items() if k not in ('args', 'settings', 'pictures', 'name', 'trace', 'frames',
                                                       'cap_s', 'env', 'doc_files')}, dict(opts.get('env') or {})


def points_page(name, give, cpus):
    """the mode raced from Practice with CPUS CPUs, each racer still in at AT_S given its points by GIVE (statements of
    the mode's that award `seat` by `n`, its place) and finished: the points page's rows as the page draws them (state
    race.points_page)"""
    o, env = start_opts()
    text = MODE.replace('{give}', give)
    with Game.start(name=name, pictures='off', env=env,
                    doc_files={'Piconet/Modes/points_rows.fzmode': text.encode('utf-8')}, **o) as g:
        g.wait(page='main')
        g.find(id='main/practice').press()
        g.wait(page='practice')
        g.find(id='practice/settings/course').click()
        expect(g.find(id='practice/courses')).state('open')
        g.find(id=f'practice/courses/cards/course_{COURSE}').press()
        expect(g.find(id='practice/courses')).gone()
        g.find(id='practice/modes/file_points_rows.fzmode').click()
        g.wait(until={'node': {'id': 'practice/settings', 'label': 'Points rows'}})
        # (the pointer to the row first: the pad's path from the modes' list to it steps the selected mode)
        g.find(id='practice/settings/cpu_racers').click()
        g.find(id='practice/settings/cpu_racers').set(str(cpus))
        expect(g.find(id='practice/modes/file_points_rows.fzmode')).state('selected')
        g.find(id='practice/settings/start').click()
        g.wait(frames=1800, state=[('race.on', '==', True), ('scene.loading', '==', False)])
        rows, st = None, None
        for _ in range(80):                  # (the race's 12 s, every FINISH!, the page: well under 80 x 60 frames)
            g.advance(60)
            st = g.state()
            rows = st['race'].get('points_page')
            if rows:
                break
        assert rows, f'no points page within {80 * 60} frames of the start: {st and st["race"]}'
        g.advance(30)                        # (the page as it stands, a moment later: the same rows)
        rows = g.state()['race'].get('points_page')
        picture = g.shot('points-page')
    for r in rows:
        print(f'place {r["place"]:2} seat {r["seat"]:2}: +{r["gain"]} > {r["total"]:04} pts, award {r["award"]}', flush=True)
    print(f'the page\'s picture: {picture}', flush=True)
    return rows


def own_awards(rows):
    """the rows whose +N or total is not their seat's award held to its field (below 0 as 0, above the field's most as
    it: GAIN_MOST, TOTAL_MOST)"""
    return [r for r in rows
            if r['gain'] != min(GAIN_MOST, max(0, r['award'])) or r['total'] != min(TOTAL_MOST, max(0, r['award']))]


def test_points_page_rows():
    rows = points_page('points-page-rows', 'award seat, 31 - n;', CPUS)
    assert len(rows) == CPUS + 1, f'{len(rows)} rows, not {CPUS + 1}: {rows}'
    assert sorted(r['seat'] for r in rows) == list(range(CPUS + 1)), f'a racer missing or twice: {rows}'
    awarded = [r for r in rows if r['award'] > 0]
    assert len(awarded) >= CPUS, f'only {len(awarded)} racers awarded (out before {AT_S} s?): {rows}'
    wrong = own_awards(rows)
    assert not wrong, f'{len(wrong)} rows whose +N or total is not their own award: {wrong}'
    assert [r['place'] for r in rows] == list(range(1, len(rows) + 1)), f'the places not 1, 2, 3 ... down the page: {rows}'
    assert all(a['total'] >= b['total'] for a, b in zip(rows, rows[1:])), f'the totals not in place order: {rows}'


WIDE = [70000, 65535, 1000, 256, 100, 7]   # by place: past the field, its end, four digits, past a byte, past 99, one


def test_points_gain_wide():
    give = f'int a = {WIDE[-1]}; ' + ' '.join(f'if (n == {i + 1}) {{ a = {a}; }}' for i, a in enumerate(WIDE[:-1])) + \
        ' award seat, a;'
    rows = points_page('points-gain-wide', give, len(WIDE) - 1)
    assert len(rows) == len(WIDE), f'{len(rows)} rows, not {len(WIDE)}: {rows}'
    assert sorted(r['award'] for r in rows) == sorted(WIDE), f'the awards are not {WIDE}: {rows}'
    wrong = own_awards(rows)
    assert not wrong, f'{len(wrong)} rows whose +N or total is not their own award held to its field: {wrong}'
