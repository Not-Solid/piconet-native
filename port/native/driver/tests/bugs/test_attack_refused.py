# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A seat whose attacks are off presses them and none begins; with them on, one does (api 0.7.60 seat.side_attacks and
seat.spin_attacks: sim_rules_mode.c attack_off clears the machine's flag in the step the press set it).

One game: the player's own mode in its Modes folder (doc_files), a mode that turns both attacks off for every seat at GO
and on again 20 s after it, raced from the menu's Practice (YOURS) on Sonic Oval, one CPU. The smoke test's pilot
(smoke/pilot.py: A held, the stick toward the kept line ahead) drives; at its moments the press: Side attack (the stock
set's X: an Xbox-type pad's X) with the stick hard over, or Spin (Z: the right shoulder) with the stick over, each for
PRESS_FRAMES frames, then the pilot again. While off, both; after 20 s, both again. Each press is seen to reach the race
(state race.record's first byte: 0x80 the side attack's button, 0x20 the spin's), and state race.attack (the attack
routine's own counters: a spin's rotation left, a side attack's countdown) says whether the attack began, read every frame
under the held clock (AURORA_TEST_LOCKSTEP=1). (A race started from a launch file with --mode-file has no race facts in
the state: race.on is the menu's race.)
  port/native/driver/drive run port/native/driver/tests/bugs/test_attack_refused.py --exe OUT"""
import json
import math
import os
import sys

from piconet_driver import Game, expect

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'smoke'))
from pilot import COURSE, SENSE_MIN, TICK, cross, kept_line, steer  # noqa: E402

ON_AFTER_S = 20
MODE = f'''// a test: no attacks from GO, both on again {ON_AFTER_S} s after it
mode "Attacks refused" {{ api 0.7.60; about "A test of seat.side_attacks and seat.spin_attacks."; }}

rule "Off at GO" {{
  event race_start;
  do {{ for each seat {{ seat.side_attacks = off; seat.spin_attacks = off; }} }}
}}

rule "On again" {{
  event each seat;
  when race.started and race.steps >= {ON_AFTER_S}s;
  do {{ seat.side_attacks = on; seat.spin_attacks = on; }}
}}
'''
SIDE_BIT, SPIN_BIT = 0x80, 0x20
PRESS_FRAMES = 3
WATCH_FRAMES = 90     # (frames read after the press: a spin runs about 64 steps, a side attack 5)


def start_opts():
    """the run's own program and options (as test_mode_banner_said.py takes them), without what this test sets"""
    opts = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
    return {k: v for k, v in opts.items() if k not in ('args', 'settings', 'pictures', 'name', 'trace', 'frames',
                                                       'cap_s', 'env', 'doc_files')}, dict(opts.get('env') or {})


class Pilot:
    """pilot.py's drive_lap one frame at a time: A held, the stick's sense measured once, then pure pursuit on the
    line, the stick moved every TICK frames; `frame()` runs one frame and returns the race's state"""
    def __init__(self, g, line):
        self.g, self.line, self.pad = g, line, g.pad()
        self.prev, self.right, self.calib, self.n = None, None, None, 0
        self.pad.hold('a')
        self.s = g.state()

    def frame(self, steer_on=True):
        st = self.s
        r = st['race']
        if steer_on and self.n % TICK == 0 and r.get('pos'):
            at = (r['pos'][0], r['pos'][2])
            moved = self.prev is not None and math.dist(self.prev, at) > 0.5
            heading = (at[0] - self.prev[0], at[1] - self.prev[1]) if moved else None
            if self.right is None and moved and r.get('speed', 0) > 300:
                if self.calib is None:
                    self.calib = [heading, st['frame']]
                    self.pad.stick(0.6, 0)
                elif st['frame'] - self.calib[1] >= 6 * TICK:
                    turn = cross(self.calib[0], heading)
                    if abs(turn) >= SENSE_MIN:
                        self.right = 1.0 if turn > 0 else -1.0
            elif self.right is not None and moved:
                self.pad.stick(steer(self.line, at, heading, self.right), 0)
            if moved or self.prev is None:
                self.prev = at
        self.n += 1
        self.g.advance(1)
        self.s = self.g.state()
        assert not self.s['race'].get('out'), f'the machine is out: {self.s["race"]}'
        return self.s['race']

    def drive(self, frames):
        for _ in range(frames):
            self.frame()

    def ready(self, most=1800):
        """driven until the stick's sense is known and the machine is over 400 km/h"""
        for _ in range(most):
            if self.right is not None and self.s['race'].get('speed', 0) >= 400:
                return
            self.frame()
        raise AssertionError(f'the pilot found no sense or speed in {most} frames: {self.s["race"]}')


def attempt(p, button, stick_x, bit, what):
    """BUTTON with the stick at STICK_X for PRESS_FRAMES frames, then the pilot again for WATCH_FRAMES, each frame
    read: (the press reached the race, an attack of WHAT began)"""
    p.ready()
    r0 = p.s['race']
    reached = began = False
    p.pad.stick(stick_x, 0)
    p.pad.hold(button)
    for _ in range(PRESS_FRAMES):
        r = p.frame(steer_on=False)
        reached |= int(r.get('record', '00')[:2], 16) & bit != 0
        began |= bool((r.get('attack') or {}).get(what))
    p.pad.release(button)
    for _ in range(WATCH_FRAMES):
        r = p.frame()
        began |= bool((r.get('attack') or {}).get(what))
    print(f'{what} at frame {p.s["frame"]}: pressed at {r0.get("speed")} km/h, the press '
          f'{"reached" if reached else "did NOT reach"} the race, an attack {"began" if began else "did not begin"}',
          flush=True)
    return reached, began


def test_attack_refused():
    o, env = start_opts()
    with Game.start(name='attack-refused', pictures='off', env=dict(env, AURORA_TEST_LOCKSTEP='1'),
                    doc_files={'Piconet/Modes/attacks_refused.fzmode': MODE.encode('utf-8')}, **o) as g:
        g.wait(page='main')
        g.find(id='main/practice').press()
        g.wait(page='practice')
        # (the pointer for each: the pad's path from the modes' list to a row below steps through the list's modes)
        g.find(id='practice/settings/course').click()
        expect(g.find(id='practice/courses')).state('open')
        g.find(id=f'practice/courses/cards/course_{COURSE}').press()
        expect(g.find(id='practice/courses')).gone()
        g.find(id='practice/modes/file_attacks_refused.fzmode').click()
        g.wait(until={'node': {'id': 'practice/settings', 'label': 'Attacks refused'}})
        expect(g.find(id='practice/modes/file_attacks_refused.fzmode')).state('selected')
        g.find(id='practice/settings/start').click()
        g.wait(frames=1800, state=[('race.on', '==', True), ('scene.loading', '==', False)])
        g.wait(frames=900, until={'node': {'id': 'rewind/hints/cstick_left'}})   # (after GO: the practice's rewind)
        go = g.state()['frame']
        p = Pilot(g, kept_line())
        side_off = attempt(p, 'x', -1.0, SIDE_BIT, 'side')
        spin_off = attempt(p, 'rb', 0.6, SPIN_BIT, 'spin')
        off_end = p.s['frame'] - go
        assert off_end < ON_AFTER_S * 60, f'the presses while off took to frame {off_end} after GO'
        p.drive(ON_AFTER_S * 60 - off_end + 60)
        side_on = attempt(p, 'x', -1.0, SIDE_BIT, 'side')
        spin_on = attempt(p, 'rb', 0.6, SPIN_BIT, 'spin')
    assert side_off[0] and spin_off[0] and side_on[0] and spin_on[0], \
        f'a press did not reach the race (side off/on {side_off[0]}/{side_on[0]}, spin {spin_off[0]}/{spin_on[0]})'
    assert not side_off[1], 'a side attack began while the seat\'s side attacks were off'
    assert not spin_off[1], 'a spin began while the seat\'s spin attacks were off'
    assert side_on[1], 'no side attack began with the seat\'s side attacks on'
    assert spin_on[1], 'no spin began with the seat\'s spin attacks on'
