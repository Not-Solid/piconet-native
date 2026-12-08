# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Classic's race facts (classic.py): the original game's mode read from the lines the program logs, so race.on says
Classic's race (render1-b7r: the game's own reply says only our menu's race, False in Classic)."""
import os
import tempfile

from piconet_driver import classic

LOG = """app: frame 360 (copy 360): mode 10 sub-mode 156, phase 0x29, intro 60, race clock 48, 0 steps, 1 sound lists
app: original: the game's mode 1.14 at frame 900
app: frame 960 (copy 960): mode 1 sub-mode 14, phase 0x29, intro 60, race clock 547, 0 steps, 2 sound lists
app: original: the game's mode 2.36 at frame 2200
app: frame 2880 (copy 2880): mode 2 sub-mode 36, phase 0x27, intro 787, race clock 0, 0 steps, 3 sound lists
"""


def test_demo_and_menus_are_not_a_race():
    f = classic.feed({}, LOG.split('app: original: the game\'s mode 2.36')[0])
    v = classic.view(f)
    assert v['mode'] == 1 and v['sub'] == 14 and v['race_on'] is False, v     # (the attract demo's 0x29 is MD_TITLE's)


def test_race_on_at_go_and_off_at_a_mode_change():
    f = classic.feed({}, LOG)
    assert classic.view(f)['race_on'] is False and f['intro'] == 787
    classic.feed(f, 'app: frame 4080 (copy 4080): mode 2 sub-mode 36, phase 0x29, intro 60, race clock 51, 0 steps\n')
    st = classic.patch_state({'frame': 4080, 'race': {'on': False, 'online': False}, 'scene': {'kind': 'menu'}}, f)
    assert st['race']['on'] is True and st['race']['online'] is False and st['classic']['clock'] == 51, st
    classic.feed(f, "app: original: the game's mode 1.20 at frame 9000\n")
    assert 'phase' not in f                         # (the race's phase is not the new mode's)
    classic.feed(f, 'app: frame 8940 (copy 8940): mode 2 sub-mode 36, phase 0x29, intro 60, race clock 99, 0 steps\n')
    assert 'phase' not in f and f['sub'] == 20       # (a line written before the change, read after it)
    assert classic.view(f)['race_on'] is False      # (the mode line is exact to its frame; the phase is 60 frames late)


def test_the_log_read_on_whole_lines():
    d = tempfile.mkdtemp()
    p = os.path.join(d, 'game.log')
    with open(p, 'w') as f:
        f.write(LOG + 'app: original: the game\'s mode 2.3')      # (a line not yet whole)
    c = classic.ClassicLog(p)
    assert c.read()['sub'] == 36
    with open(p, 'a') as f:
        f.write('7 at frame 9100\n')
    assert c.read()['sub'] == 37
    os.remove(p)
    os.rmdir(d)


def test_not_a_classic_run_is_untouched():
    st = {'race': {'on': False}}
    assert classic.patch_state(st, {}) is st
