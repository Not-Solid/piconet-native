# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The machine picker and the course picker as PRACTICE's rows open them: under the page that opened them
(practice/machines/..., practice/courses/...), with the ids the Garage's machine grid and Course & Music's cards have
(a machine by its number, a course by its number). A machine chosen, read back from the row and, once a practice race
is raced with it, from settings.json's "racer"; a course chosen, read back from the row.
No hit region left unnamed.
Needs PRACTICE's rows and the pause menu by their keys (practice/settings/machine, practice/settings/course, pause/quit,
after/main_menu, race/map, rewind/hints: native/driver-tree-pages).
  port/native/driver/drive run port/native/driver/tests/tree/test_pickers_practice.py [--size 2560x1440] [--owner-data]"""
from piconet_driver import expect


def no_unnamed(game):
    t = game.tree()
    left = [n for n in t.nodes if n.get('role') in ('unnamed', 'error')]
    assert not left, f'{len(left)} hit regions no node names (or ids said twice) on page {t.page!r}:\n' + t.outline()


def practice(game):
    game.wait(page='main')
    game.find(id='main/practice').press()
    game.wait(page='practice')


def test_machine_sheet_chosen(game):
    practice(game)
    game.find(id='practice/settings/machine').press()
    sheet = game.find(id='practice/machines')
    expect(sheet).state('open')
    for key in ['shelves/prev', 'shelves/custom', 'shelves/stock', 'shelves/mods', 'shelves/next', 'info',
                'info/stats', 'hints/a', 'hints/b']:
        expect(game.find(id=f'practice/machines/{key}')).visible()
    tab = game.find(id='practice/machines/shelves/stock')
    tab.click()
    expect(tab).state('selected')
    assert game.find(id='practice/machines/grid').node()['count'] == int(tab.node()['value'])
    no_unnamed(game)
    cells = {n['id']: n for n in game.all(under='practice/machines/grid').nodes()}
    machine = next(m for m in (6, 7, 8) if not {'selected', 'disabled'} & set(cells[f'practice/machines/grid/machine_{m}'].get('is') or []))
    cell = game.find(id=f'practice/machines/grid/machine_{machine}')
    name = cell.node()['label']
    cell.press()                                          # (the D-pad to it, A: "Choose")
    expect(sheet).gone()
    expect(game.find(id='practice/settings/machine')).value(name)
    no_unnamed(game)
    # raced, then QUIT from the pause menu and MAIN MENU from the page after: settings.json keeps the machine raced (the
    # build raced is kept back at the menu: menu.c race_back)
    game.find(id='practice/settings/start').click()
    game.wait(frames=1200, until={'node': {'id': 'race/map'}})
    game.wait(frames=900, until={'node': {'id': 'rewind/hints/cstick_left'}})   # (after GO: the race can pause)
    game.pad().press('start')
    game.wait(until={'node': {'id': 'pause/continue'}, 'is': ['focused']}, frames=300)
    game.find(id='pause/quit').press()
    game.wait(page='after', frames=1800)
    game.find(id='after/main_menu').press()
    game.wait(page='main', frames=900)
    game.wait(still=30)
    racer = game.settings().get('racer') or {}
    assert racer.get('machine') == machine and 'custom' not in racer, {k: racer.get(k) for k in ('machine', 'custom')}


def test_course_picker_chosen(game):
    practice(game)
    row = game.find(id='practice/settings/course')
    before = row.node()['value']
    row.press()
    picker = game.find(id='practice/courses')
    expect(picker).state('open')
    for key in ['title', 'cards', 'scroll', 'hints/a', 'hints/b']:
        expect(game.find(id=f'practice/courses/{key}')).visible()
    cards = {n['id']: n for n in game.all(under='practice/courses/cards').nodes()}
    assert game.find(id='practice/courses/cards').node()['count'] >= len(cards) > 1, cards
    no_unnamed(game)
    pick = next(n for n in cards.values() if '/course_' in n['id'] and n.get('label') != before
                and 'selected' not in (n.get('is') or []))
    card = game.find(id=pick['id'])
    card.press()                                          # (the D-pad to it, A: "Choose")
    expect(picker).gone()
    expect(row).value(f"{pick['value']} \u00b7 {pick['label']}")   # (VENUE · COURSE)
    no_unnamed(game)
