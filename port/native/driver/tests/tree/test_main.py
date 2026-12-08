# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The main page: every row and the bottom buttons found by id (never by their words), the focus walked down the rows
with the pad, the course the D-pad steps, and no hit region left unnamed.
  port/native/driver/drive run port/native/driver/tests/tree/test_main.py [--size 2560x1440] [--owner-data]"""
from piconet_driver import expect

ROWS = ['practice', 'online', 'garage', 'create', 'replays', 'options', 'exit']
BUTTONS = ['drive', 'course_music', 'stats', 'classic']


def no_unnamed(game):
    t = game.tree()
    left = [n for n in t.nodes if n.get('role') == 'unnamed']
    assert not left, f'{len(left)} hit regions no node names on page {t.page!r}:\n' + t.outline()


def test_main_rows_and_buttons(game):
    game.wait(page='main')
    for key in ROWS + BUTTONS:
        expect(game.find(id=f'main/{key}')).visible()
    expect(game.find(id='main/practice')).focused()
    pad = game.pad()
    for key in ROWS[1:]:   # the focus walks the rows in their order, one D-pad down each
        pad.press('ddown')
        expect(game.find(id=f'main/{key}')).focused()
    no_unnamed(game)


def test_course_steps(game):
    """the D-pad's left and right step the course: its name shows at the bottom's middle (only after a step)"""
    game.wait(page='main')
    pad = game.pad()
    pad.press('dright')
    course = game.find(id='main/course_picked')
    expect(course).visible()
    n = course.node()
    first = (n.get('label'), n.get('value'))
    pad.press('dright')
    game.wait(still=10)   # (the step is drawn within the press; then the page holds still)
    n = game.find(id='main/course_picked').node()
    assert (n.get('label'), n.get('value')) != first, first
    no_unnamed(game)
