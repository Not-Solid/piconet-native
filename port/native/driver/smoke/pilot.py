# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The smoke test's pilot (smoke/test_lap.py, smoke/test_online.py): a race driven through the pad as a player's thumb
would, from what the player sees: A held, the stick steering toward a point of a line ahead of the machine (pure
pursuit on `race.pos` seen from above, the heading from the machine's own last move, the stick's sense measured once at
the start, never assumed). The line is the demo's own on COURSE (sample_line: the machine the menu's camera follows,
from `state`), or the one kept in line-36.json (a sample of it, for a race that has no demo before it). Also the
results' A and a replay's results as REPLAYS shows them."""
import json
import math
import os

from piconet_driver import WaitTimeout, expect

LINE_FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'line-36.json')

COURSE = 36          # Sonic Oval: an oval (banked turns): its line seen from above, in x and z, is a closed loop
TICK = 4             # frames between two moves of the stick
LOOK = 45.0          # how far ahead along the line the stick steers to (course units)
GAIN = 2.0           # the stick's tilt for each radian off the line
LAP_FRAMES = 3600    # a lap's frames at most (a lap on the line: about 1200)


def sample_line(game):
    """the demo's line on COURSE: the followed machine's places, one every TICK frames, over one lap of it (the demo
    starts there: settings.json demoCourse, as a player who chose it in Course & Music; else chosen there now)"""
    if game.state()['scene']['course'] != COURSE:
        game.find(id='main/course_music').click()
        expect(game.find(id='course_music')).state('open')
        card = game.find(id=f'course_music/cards/course_{COURSE}')
        card.press()
        expect(card).state('selected')
        game.pad().press('b')
        expect(game.find(id='course_music')).gone()
    game.wait(state=[('scene.course', '==', COURSE), ('scene.loading', '==', False), ('race.demo', '==', True)],
              frames=1800)
    s = game.state()['race']
    seat, done = s['seat'], s.get('laps_done', 0)
    line = []
    for _ in range(LAP_FRAMES // TICK):
        tick(game, TICK)
        r = game.state()['race']
        if r.get('seat') != seat or r.get('pos') is None:
            break                                 # (the demo moved on: the line so far)
        if r.get('speed', 0) > 100:
            line.append((r['pos'][0], r['pos'][2]))
        if r.get('laps_done', 0) >= done + 2 or (r.get('laps_done', 0) >= done + 1 and len(line) > 200
                                                 and math.dist(line[0], line[-1]) < 30):
            break
    assert len(line) > 100, f'the demo gave {len(line)} places of its line on course {COURSE}'
    return line


SENSE_MIN = 5.0       # the turn (cross of the headings) that shows the stick's sense; measured 17.9-40.0 at 24 frames
SENSE_FRAMES = 150    # the frames the stick may take to show it


def held(game):
    return (game.ready or {}).get('clock') == 'held'


def tick(game, n):
    """N frames under the held clock (its advance); on the free clock (a race of the lobby: the relay paces it) none
    asked: the game runs on while the pilot reads and steers, each request a frame or so"""
    if held(game):
        game.advance(n)


def cross(a, b):
    return a[0] * b[1] - a[1] * b[0]


def steer(line, at, heading, right):
    """the stick's x (-1 left .. 1 right) toward the point LOOK ahead of the line's nearest point to AT; RIGHT: the sign
    of cross(heading before, heading after) that the stick's right turns the machine by (measured, never assumed)"""
    i = min(range(len(line)), key=lambda k: (line[k][0] - at[0]) ** 2 + (line[k][1] - at[1]) ** 2)
    j, run = i, 0.0
    while run < LOOK:
        k = (j + 1) % len(line)
        run += math.dist(line[j], line[k])
        j = k
        if j == i:
            break
    t = (line[j][0] - at[0], line[j][1] - at[1])
    off = math.atan2(cross(heading, t), heading[0] * t[0] + heading[1] * t[1])   # (the target's angle off the heading)
    return max(-1.0, min(1.0, GAIN * off * right))


def drive_lap(game, line):
    """A held; once the machine runs (over 300 km/h), the stick's sense measured once (right for a few moves, the
    heading's turn read), then pure pursuit to the lap's end. Returns (the lap's frames, the top speed, the race)"""
    pad = game.pad()
    pad.hold('a')
    prev, top, right, calib = None, 0.0, None, None
    st = game.state()
    f0, s = st['frame'], st['race']
    frames = 0
    while not s.get('finished') and s.get('laps_done', 0) < 1:
        assert frames < LAP_FRAMES, f'no lap in {frames} frames: {s}'
        assert not s.get('out'), f'the machine is out after {frames} frames: {s}'
        at = (s['pos'][0], s['pos'][2])
        moved = prev is not None and math.dist(prev, at) > 0.5
        heading = (at[0] - prev[0], at[1] - prev[1]) if moved else None
        if right is None and moved and s.get('speed', 0) > 300:
            if calib is None:
                calib = [heading, st['frame']]
                pad.stick(0.6, 0)
            elif st['frame'] - calib[1] >= 6 * TICK:
                # the turn must show before its sign is taken: in a lobby race on a busy PC the stick's input reaches
                # the race late (the relay's "late inputs"), and a turn of 0 once gave the wrong sense (rep5 r2: the
                # machine steered into a wall for 3000 frames)
                turn = cross(calib[0], heading)
                if abs(turn) >= SENSE_MIN:
                    right = 1.0 if turn > 0 else -1.0
                    print(f'lap: the stick\'s right turns the heading by cross {turn:.1f} in {st["frame"] - calib[1]} '
                          f'frames: sense {right:+.0f}', flush=True)
                else:
                    assert st['frame'] - calib[1] < SENSE_FRAMES, (
                        f'the stick held right turned the heading by only cross {turn:.1f} in '
                        f'{st["frame"] - calib[1]} frames: its sense not seen: {s}')
        elif right is not None and moved:
            pad.stick(steer(line, at, heading, right), 0)
        if moved or prev is None:
            prev = at
        tick(game, TICK)
        st = game.state()
        s, frames = st['race'], st['frame'] - f0
        top = max(top, s.get('speed', 0))
    pad.stick_centre()
    pad.release('a')
    assert top > 0, s
    return frames, top, s


def results_to_after(game, presses=30):
    """the game's results stand until a player presses A (its own page, none of ours: the tree says no page): A, and
    again while the results stand, until the page after the race shows"""
    for i in range(presses):
        try:
            game.wait(page='after', frames=90)
            return i
        except WaitTimeout:
            game.pad().press('a')
    game.wait(page='after', frames=240)



def kept_line():
    """the line kept in line-36.json (a sample_line of COURSE, [[x, z] ...])"""
    with open(LINE_FILE, encoding='utf-8') as f:
        return [tuple(p) for p in json.load(f)['line']]


def result_place(game):
    """the place REPLAYS' details give the focused recording's own racer (the results list, by place from 1, the
    recorder's racer selected): what the race's results hold of it"""
    game.wait(until={'node': {'id': 'replays/details/results'}}, frames=300)
    items = [n for n in game.all(under='replays/details/results').nodes() if n.get('role') == 'item']
    own = [n for n in items if 'selected' in (n.get('is') or [])]
    assert len(own) == 1, f'REPLAYS\' details select {len(own)} racers: {[(n["id"], n.get("label")) for n in items]}'
    return int(own[0]['id'].rsplit('/', 1)[1]), [(n['id'].rsplit('/', 1)[1], n.get('label'), n.get('value')) for n in items]
