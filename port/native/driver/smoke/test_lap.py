# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The smoke test's part d, one lap: a practice race on a flat course driven through the pad for its one lap, then its
recording played back in REPLAYS to the same lap.

The pad drives as a player's thumb would, from what the player sees of the race: the line is the demo's own (kept in
smoke/line-36.json; SMOKE_SAMPLE_LINE=1 samples it again: the course chosen in Course & Music as a player chooses it,
the machine the menu's camera follows read from `state` while the demo races there), and the stick steers toward a point of that line ahead of the machine (pure
pursuit on `race.pos` seen from above, the heading from the machine's own last move, the stick's sense measured
once at the start), A held. Under the held clock (a lockstep run:
AURORA_TEST_LOCKSTEP=1) the game stands between the pad's moves, so the PC's load never changes what the pad does at
a frame and the lap is as fast as the PC allows: with the kept line every run drives the same lap (a sampled line
starts wherever the demo is when its course switch comes, so two sampled runs drive slightly different laps).

Checks: `race.lap` rises (`laps_done` 0 to 1, `finished`), the speed above zero on the way, `scene.kind` a practice;
Record practice on (settings.json recordPractice, as a player who turned it on); after the race the page after it,
MAIN MENU, REPLAYS > PRACTICE: the newest recording played (it opens standing: played, then R held, four times the
race's speed) until its followed racer has done the same lap, in the same place, `scene.kind` a replay.
  port/native/driver/drive smoke --part lap [--exe OUT]"""
import json
import os
import time

from piconet_driver import expect
from pilot import COURSE, LAP_FRAMES, TICK, drive_lap, kept_line, result_place, results_to_after, sample_line

START = {'env': {'AURORA_TEST_LOCKSTEP': '1'}, 'settings': {'recordPractice': True, 'demoCourse': COURSE}}


def test_one_lap_and_its_replay(game):
    game.wait(page='main', frames=1800)
    t0 = time.monotonic()
    # the kept line (line-36.json, the demo's own, sampled 2026-11-21); SMOKE_SAMPLE_LINE=1 samples it again from the
    # demo (36-51 s more: with it a busy PC's run came within 10 s of the game's 3 minutes)
    line = sample_line(game) if os.environ.get('SMOKE_SAMPLE_LINE') == '1' else kept_line()
    t_line = time.monotonic() - t0
    with open(game.trace.path('line.json'), 'w', encoding='utf-8') as f:     # (kept as smoke/line-36.json: pilot.py)
        json.dump({'course': COURSE, 'tick': TICK, 'line': line}, f)
    game.find(id='main/practice').press()
    game.wait(page='practice')
    game.find(id='practice/settings/course').press()
    expect(game.find(id='practice/courses')).state('open')
    game.find(id=f'practice/courses/cards/course_{COURSE}').press()
    expect(game.find(id='practice/courses')).gone()
    game.find(id='practice/settings/laps').set('1')
    game.find(id='practice/settings/cpu_racers').set('1')
    game.find(id='practice/settings/start').click()
    game.wait(frames=1800, state=[('race.on', '==', True), ('scene.loading', '==', False)])
    game.wait(frames=900, until={'node': {'id': 'rewind/hints/cstick_left'}})   # (after GO: the practice's rewind)
    assert game.state()['race'].get('laps_done') == 0, game.state()['race']
    t1 = time.monotonic()
    frames, top, s = drive_lap(game, line)
    st = game.state()
    print(f'lap: the line {len(line)} places ({t_line:.1f} s); the lap in {frames} frames ({time.monotonic() - t1:.1f} s), '
          f'top speed {top} km/h; then {st["scene"]} {st["race"]}', flush=True)
    assert st['race']['laps_done'] >= 1 and st['race']['seat'] == s['seat'], st['race']
    assert st['scene']['kind'] in ('practice', 'race'), st['scene']
    # the page after the race, MAIN MENU, REPLAYS > PRACTICE: the newest recording
    results_to_after(game)
    game.find(id='after/main_menu').press()
    game.wait(page='main', frames=1800)
    game.find(id='main/replays').press()
    game.wait(page='replays', frames=900)
    game.find(id='replays/tabs/practice').click()
    expect(game.find(id='replays/tabs/practice')).state('selected')
    game.wait(until={'node': {'id': 'replays/list'}, 'not': ['busy']})
    rows = [n for n in game.tree().nodes if n.get('parent') == 'replays/list' and n.get('role') == 'row']
    print('replays: ' + ', '.join(f'{n["id"].rsplit("/", 1)[1]} {n.get("label")!r} {n.get("value")!r}' for n in rows))
    assert rows, game.tree().outline()
    key = max(rows, key=lambda n: n['id'])['id']        # (the newest: the names begin with the time)
    focused = [n for n in rows if 'focused' in (n.get('is') or [])]
    if not focused or focused[0]['id'] != key:
        game.find(id=key).click()
    place, results = result_place(game)                # (the results REPLAYS shows: the recorder's racer selected)
    print(f'replays: the results: {results}; the own racer in place {place}', flush=True)
    assert place == st['race']['place'], (f'state said place {st["race"]["place"]} at the lap\'s end, the results '
                                          f'REPLAYS shows {place}: {results}')
    game.pad().press('a')                              # (A on the row: it plays)
    game.wait(until={'node': {'id': 'replay/bar'}}, frames=1800)
    game.wait(until={'node': {'id': 'replay/play'}, 'not': ['checked']})
    game.find(id='replay/play').click()                # (it opens standing: played)
    game.wait(until={'node': {'id': 'replay/play'}, 'is': ['checked']})
    r0 = game.state()
    assert r0['scene']['kind'] == 'replay', r0['scene']
    game.wait(state=('scene.loading', '==', False), frames=1800)   # (it starts as a scene load: no facts said in it)
    game.pad().trigger(right=1.0)                       # (R held: the replay at four times the race's speed)
    game.wait(state=('race.laps_done', '>=', 1), frames=LAP_FRAMES)
    game.pad().trigger(right=0.0)
    r1 = game.state()
    print(f'replay: {key}: the followed racer (seat {r1["race"].get("seat")}) did its lap by frame '
          f'{r1["frame"] - r0["frame"]} of the playback; {r1["race"]}', flush=True)
    assert r1['scene']['kind'] == 'replay' and r1['race'].get('seat') == st['race']['seat'], (r1['scene'], r1['race'])
    assert r1['race'].get('place') == st['race']['place'], (f'the replay\'s lap ends in place {r1["race"].get("place")}, '
                                                           f'the race\'s in {st["race"]["place"]}')
    game.pad().press('b')
    game.wait(page='replays', frames=1200)
