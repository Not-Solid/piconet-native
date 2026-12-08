# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The smoke test's part a, boot: a player's start of the build (the start report's every unit, as
tests/real/test_start_report.py holds it), the main page shown with the focus on it and no `unnamed` or `error` node.
  port/native/driver/drive smoke --part boot [--exe OUT]"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'tests', 'real'))
import test_start_report  # noqa: E402  (its checks, not a copy)
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), 'app', 'tools'))
import picblank  # noqa: E402  (nogxY: the blank check start-check uses, the same bounds)


def test_boot(game):
    test_start_report.test_hidden_start_says_every_unit(game)
    game.wait(page='main', frames=1800)
    game.wait(still=10)
    t = game.tree()
    bad = [n for n in t.nodes if n.get('role') in ('unnamed', 'error')]
    assert not bad, f'{len(bad)} unnamed or error nodes on the main page:\n' + t.outline()
    assert any('focused' in (n.get('is') or []) for n in t.nodes), 'no focus on the main page:\n' + t.outline()
    s = game.state()
    assert s['scene']['kind'] == 'menu' and not s['scene']['loading'], s['scene']
    print(f'boot: main page at frame {t.frame}, {len(t.nodes)} nodes; scene {s["scene"]}, race {s["race"]}')
    # THE BLANK CHECK (nogxY, 2026-11-23: a build that drew nothing passed the smoke test, which never looked at a picture):
    # one picture late in the part, after the main page stood still: at least 64 distinct colours, no colour on over 98% of it
    # (app/tools/picblank.py; real frames hold 24k-75k colours, the most common on 1-20%)
    shot = game.shot('late')
    colours, share, top = picblank.measure(shot)
    print(f'boot: the late picture {shot}: {colours} colours, the most common {top} on {share * 100:.1f}%')
    assert colours >= 64 and share <= 0.98, (f'the late picture is near-blank: {colours} colours, the most common {top} on '
                                             f'{share * 100:.1f}% of it ({shot}): the build draws (almost) nothing')
