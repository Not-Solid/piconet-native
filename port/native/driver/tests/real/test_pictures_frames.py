# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""PROTOCOL.md `shot`: one frame per picture, kept or not. Under the held clock the same test gives the same reply
frames and equal trees with --pictures step, fail and off (three games, one at a time)."""
import json
import os

from piconet_driver import Game

# the held clock exists only in a lockstep run (PROTOCOL.md "The clock"); and the run's own timing out of the picture:
# wincheck.sh --exact's switches and a fixed demo course (handbook/driver.md "Test-only decisions": the determinism
# proof's), as the game side's held-clock proof ran
LOCKSTEP = {'AURORA_TEST_LOCKSTEP': '1', 'AURORA_DRAWS_BLOCKING': '1', 'GFX_AURORA_WAIT_DRAWN': '1',
            'APP_TEST_RACES_WHOLE': '1'}
ARGS = ['--demo-seed', '1']


def walk(g):
    """a short walk: the frames of every reply and each step's tree"""
    seen = []

    def note(what):
        t = g._tree()
        seen.append((what, g.frame, json.dumps(t, sort_keys=True)))
    assert g.clock('held') == 'held'
    g.wait(page='main', frames=1800)
    g.wait(still=30, frames=1800)
    note('still')
    g.find(id='main/options').click()
    note('click')
    g.wait(still=20, frames=600)
    note('options')
    g.pad(1).press('ddown')
    note('ddown')
    g.state()
    note('state')
    g.pad(1).press('b')
    g.wait(still=20, frames=600)
    note('back')
    g.advance(7)
    note('advance')
    return seen


def test_same_frames_and_trees_whatever_the_pictures():
    opts = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
    runs = {}
    for pics in ('step', 'fail', 'off'):
        o = dict(opts, pictures=pics, env=dict(opts.get('env') or {}, **LOCKSTEP), args=list(opts.get('args') or []) + ARGS)
        with Game.start(name=f'pictures-{pics}', **o) as g:
            assert g.ready['clock'] == 'held' or g.ready.get('lockstep'), g.ready
            runs[pics] = walk(g)
            shots = g.shots
        print(f'    --pictures {pics}: frames {[f for _, f, _ in runs[pics]]}, {shots} pictures')
    for pics in ('fail', 'off'):
        for (w1, f1, t1), (w2, f2, t2) in zip(runs['step'], runs[pics]):
            assert (w1, f1) == (w2, f2), f'step and {pics} differ at {w1}: frame {f1} and {f2}'
            assert t1 == t2, f'step and {pics}: the trees differ at {w1} (frame {f1})'
