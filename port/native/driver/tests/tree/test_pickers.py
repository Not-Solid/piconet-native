# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The pickers a player opens from the main page and from PRACTICE: Course & Music (its COURSE cards, the MUSIC list, the
COURSE MUSIC rows) and the presets sheet. Every node found by id (a course by its number, a music choice by its kind
or its file, a preset by the store's name for it), one real action each read back from the tree and from what the
program saved (settings.json's "demoCourse" and "demoMusic", the Presets folder's file), no hit region left unnamed.
The machine and course pickers opened by PRACTICE's rows: test_pickers_practice.py.
  port/native/driver/drive run port/native/driver/tests/tree/test_pickers.py [--size 2560x1440] [--owner-data]"""
import json
import os

from piconet_driver import expect


def no_unnamed(game):
    t = game.tree()
    left = [n for n in t.nodes if n.get('role') in ('unnamed', 'error')]
    assert not left, f'{len(left)} hit regions no node names (or ids said twice) on page {t.page!r}:\n' + t.outline()


def course_music(game):
    game.wait(page='main')
    game.find(id='main/course_music').click()
    expect(game.find(id='course_music')).state('open')


def test_course_card_chosen(game):
    course_music(game)
    expect(game.find(id='course_music/tabs/course')).state('selected')
    for key in ['tabs/prev', 'tabs/next', 'tabs/music', 'tabs/course_music', 'scroll', 'playing', 'hints/a',
                'hints/b']:
        expect(game.find(id=f'course_music/{key}')).visible()
    cards = game.find(id='course_music/cards').node()
    shown = {n['id']: n for n in game.all(under='course_music/cards').nodes()}
    print('course cards', cards['count'], 'drawn', len(shown))
    assert cards['count'] >= len(shown) > 1, cards
    no_unnamed(game)
    course = next(int(i.rsplit('_', 1)[1]) for i, n in shown.items()   # (the cards drawn: the list opens at the chosen)
                  if '/course_' in i and 'selected' not in (n.get('is') or []))
    card = game.find(id=f'course_music/cards/course_{course}')
    card.press()                                          # (the D-pad to it, A: "Race here")
    expect(card).state('selected')
    if game.all(id='course_music/cards/shuffle').count:   # (drawn when the list is at its top: the owner's data opens
        game.wait(node={'id': 'course_music/cards/shuffle',  # it at a course further down) races the chosen now
                        'label': 'Now ' + card.node()['label']})
    no_unnamed(game)
    game.pad().press('b')
    expect(game.find(id='course_music')).gone()
    game.wait(page='main')
    game.wait(still=30)
    assert game.settings().get('demoCourse') == course, game.settings().get('demoCourse')


def test_music_list_all_tracks(game):
    course_music(game)
    before = game.settings().get('demoMusic')
    game.find(id='course_music/tabs/music').click()
    expect(game.find(id='course_music/tabs/music')).state('selected')
    for key in ['search', 'shuffle', 'repeat', 'own', 'all', 'fav', 'new']:
        expect(game.find(id=f'course_music/rows/{key}')).visible()
    rows = game.find(id='course_music/rows').node()
    print('music rows', rows['count'])
    tracks = [n['id'] for n in game.all(under='course_music/rows').nodes() if '/track_' in n['id']]
    assert tracks, game.tree().outline()
    no_unnamed(game)
    row = game.find(id='course_music/rows/all')
    row.press()                                           # (the D-pad to it, A: "Play")
    expect(row).state('selected')
    game.find(id='course_music/tabs/course_music').click()
    expect(game.find(id='course_music/tabs/course_music')).state('selected')
    courses = [n['id'] for n in game.all(under='course_music/rows').nodes() if '/course_' in n['id']]
    assert courses, game.tree().outline()
    no_unnamed(game)
    game.pad().press('b')
    expect(game.find(id='course_music')).gone()
    game.wait(still=30)
    after = game.settings().get('demoMusic')
    assert after != before, (before, after)


def test_music_pilot_themes_named(game):
    """the pilots' themes by the game's own table (main.rel .rodata 0x42FC by pilot, named by .data 0x212A8; menu_music.c):
    Super Arrow's is arrows_t and Mrs. Arrow's arrowm_t (a player heard them swapped); The Skull's and Phoenix's are in"""
    course_music(game)
    game.find(id='course_music/tabs/music').click()
    expect(game.find(id='course_music/tabs/music')).state('selected')
    want = {'arrow': {'arrows_t': 'Super Arrow', 'arrowm_t': 'Mrs. Arrow'}, 'skull': {'arbingordon_t': 'The Skull'},
            'phoenix': {'sharock_t': 'Phoenix'}}
    for word, tracks in want.items():
        game.find(id='course_music/rows/search').click()   # (the pointer: the keyboard types at once)
        game.key('Escape')                                # (the search emptied)
        game.find(id='course_music/rows/search').click()
        game.text(word)
        for f, name in tracks.items():
            row = game.find(id=f'course_music/rows/track_{f}')
            expect(row).visible()
            assert row.node()['label'] == name, (f, row.node())
        game.shot(f'music-search-{word}')
    game.key('Escape')
    no_unnamed(game)


def test_preset_saved(game):
    name = 'Garage Test'
    game.wait(page='main')
    game.find(id='main/practice').press()
    game.wait(page='practice')
    game.pad().press('y')                                 # (PRACTICE's Y: the presets)
    sheet = game.find(id='practice/presets')
    expect(sheet).state('open')
    for key in ['done', 'save', 'list/default', 'hints/a', 'hints/x', 'hints/b']:
        expect(game.find(id=f'practice/presets/{key}')).visible()
    no_unnamed(game)
    n = game.find(id='practice/presets/list').node()['count']
    game.find(id='practice/presets/save').click()
    field = game.find(id='practice/presets/list/name')   # (the name typed in the list's place)
    expect(field).state('editing')
    field.type(name)
    expect(field).value(name)
    game.find(id='practice/presets/save').click()        # (Save again: the name sent)
    item = game.find(id='practice/presets/list/preset_garage_test')
    expect(item).state('focused')                         # (the tick stays on Default: the same settings, Default first)
    assert item.node()['label'] == name
    assert game.find(id='practice/presets/list').node()['count'] == n + 1
    no_unnamed(game)
    # the store writes on its own worker: its file looked for a frame-counted while (10 frames a look, 300 at most)
    for _ in range(30):
        mine = [(p, j) for p, j in presets(game) if j.get('name') == name]
        if mine:
            break
        game.advance(10)
    assert len(mine) == 1 and mine[0][1].get('page') == 'practice', presets(game)
    assert os.path.basename(os.path.dirname(mine[0][0])) == 'Practice', mine[0][0]


def presets(game):
    out = []   # (the user files: docs, and with --owner-data the copy the program's --data names)
    for d, _, fs in [w for r in ('docs', 'data') for w in os.walk(os.path.join(game.sandbox.path, r))]:
        for f in fs:
            if f.endswith('.fzpreset'):
                with open(os.path.join(d, f), encoding='utf-8') as fh:
                    out.append((os.path.join(d, f), json.load(fh)))
    return out
