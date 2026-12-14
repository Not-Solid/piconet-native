# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A race the mode ends: every machine still racing drives on under the CPU behind the results, as a finished machine
does in the game (rule set 3, api 0.7.60: core mode.cpp After, END_HANDS_TO_CPU_SINCE; handbook/sim.md "A mode's end").

The fault (the owner's try of the 0.7.60 try copy, 2026-12-11): "After the race is over here, the machines don't turn
on their AI racers and just sit there instead. Should be like what the game does." A mode's end (clock_limit,
end_race) stopped the mode's runs, so a player seat that had not finished stayed on its pad (sim_seat.c
player_inputs): with the pad at rest its machine coasted to a stop behind the results.

One game each, no server: the menu's Practice of the built-in Timed race and Fast lap on Sonic Oval, 30 s, CPUs, the
pilot driving (A held) to the clock. At the end (the results list's time column written: the end clause) the pad is let
go; for 15 s after it every racer's speed is read (state race.seats_now). Passing: at the end every racer neither
finished nor out is handed to the CPU (seats_now.handed) and none before it; 10 s after the end every such racer, the
player's own with the pad at rest included, still drives (above MOVING km/h); a picture of the results 3 s after the
end; the results list stands 300 frames with the pad at rest, A leaves it to the page after the race (RETRY, NEXT
COURSE, MAIN MENU).
  drive run port/native/driver/tests/bugs/test_end_hands_to_cpu.py --exe STAGE -k NAME"""
import os
import sys
import time

from piconet_driver import Game, expect

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_create_page_modes import Pilot, kept_line, practice_timed_race, start_opts  # noqa: E402

LENGTH = '30 s'
AFTER = 60 * 15        # frames read after the end
EVERY = 30             # frames between reads
MOVING = 100.0         # km/h: a machine driving (a machine at rest after a coast reads 0)
SHOT_AT = 60 * 3       # the results' picture, frames after the end


def ended(r):
    """the end clause has run: a racer's results time is written (state race.lap_times.column), or the racing seats
    are handed to the CPU (seats_now.handed; a Fast lap with no lap at the clock writes no time: every racer
    DISQUALIFIED)"""
    lt = r.get('lap_times') or {}
    return bool((r.get('seats_now') or {}).get('handed')) or any(c >= 0 for c in lt.get('column', []))


def drive_on(mode):
    o, env = start_opts()
    with Game.start(name=f'end-{mode}', pictures='off', env=dict(env, AURORA_TEST_LOCKSTEP='1'), **o) as g:
        practice_timed_race(g, LENGTH, 'Off', cpus=True, mode=mode)
        until = time.monotonic() + 110   # (a test game runs 3 minutes at most)
        p = Pilot(g, kept_line())
        before = []   # (frame, handed) while the race runs
        while True:
            r = p.frame(2)
            assert time.monotonic() < until and r.get('on', True), f'{mode}: the race never ended: {r}'
            now = r.get('seats_now') or {}
            if ended(r):
                break
            before.append((p.s['frame'], now.get('handed', 0)))
        end_frame = p.s['frame']
        r_end = r
        at_end = r['seats_now']
        racers = len(at_end['speed'])
        racing = [k for k in range(racers) if not (at_end['finished'] >> k & 1) and not (at_end['out'] >> k & 1)]
        print(f'{mode}: the race ended by frame {end_frame}, {racers} racers, racing {racing}, the player seat '
              f'{r["seat"]}; at the end {at_end}', flush=True)
        # the pad let go: the player's machine drives on only if the CPU has it
        p.pad.release('a')
        p.pad.stick(0, 0)
        rows = []
        shot = None
        for i in range(0, AFTER, EVERY):
            g.advance(EVERY)
            s = g.state()
            r = s['race']
            now = r.get('seats_now') or {}
            rows.append((s['frame'] - end_frame, now.get('speed'), now.get('handed'), r.get('speed'), r.get('pos')))
            if shot is None and s['frame'] - end_frame >= SHOT_AT:
                shot = g.shot(f'results-{mode}-driving-on')
        for row in rows:
            print(f'{mode}: +{row[0]} frames: speeds {row[1]}, handed {row[2]:#x}, the player {row[3]} km/h, '
                  f'at {row[4]}', flush=True)
        print(f'{mode}: picture {shot}', flush=True)
        # what a lap bettered after the clock moves: the game's best (lap_times.best, the lap list at the top right) and
        # not the mode's (given: seat.result_time; shown: the HUD's BEST) nor the results list's column
        lt0, lt1 = r_end.get('lap_times') or {}, g.state()['race'].get('lap_times') or {}
        print(f'{mode}: lap times at the end {lt0}\n{mode}: lap times {AFTER} frames on {lt1}', flush=True)
        if lt0 and lt1:
            assert lt1['given'] == lt0['given'] and lt1['column'] == lt0['column'] and lt1['shown'] == lt0['shown'], (lt0, lt1)
        assert all(h == 0 for _, h in before), f'{mode}: a seat was handed before the end: {before[-5:]}'
        want = sum(1 << k for k in racing)
        late = [row for row in rows if row[0] >= 60 * 10]
        assert late, rows
        for row in late:
            assert row[2] & want == want, f'{mode}: not every racing seat handed at +{row[0]}: {row[2]:#x}, want {want:#x}'
            slow = [k for k in racing if row[1][k] < MOVING]
            assert not slow, f'{mode}: at +{row[0]} frames racers {slow} stand: {row[1]}'
        # the results stand with the pad at rest, A leaves them to the page after the race
        assert g.state()['scene']['kind'] == 'practice', g.state()['scene']
        for _ in range(3):   # (A leaves each results page: the times, the points page)
            g.pad().press('a')
            try:
                g.wait(page='after', frames=600)
                break
            except Exception:
                pass
        g.wait(page='after', frames=60)
        for key in ['retry', 'next_course', 'main_menu']:
            expect(g.find(id=f'after/{key}')).visible()


def test_timed_race_drives_on_after_the_clock():
    drive_on('timed_race')


def test_fast_lap_drives_on_after_the_clock():
    drive_on('fast_lap')
