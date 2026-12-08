# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""GARAGE, as a player goes through it: the SHOWROOM's shelves and a machine used, the PAINT, SETTING and EMBLEM
stations, the WORKSHOP's parts and pilots and a custom saved, an emblem put on the machine and placed, one drawn and
saved, the import folder. Every node found by id (a machine by its number, a custom by its place in the builds' file, a
part by its part id, an emblem by its file or its number on the disc's shelf), one real action a page read back from
the tree and from what the program saved (settings.json's "racer", Machines/garage-builds.json,
Machines/garage-emblems.bin, the Emblems folder), and no hit region left unnamed.
  port/native/driver/drive run port/native/driver/tests/tree/test_garage.py [--size 2560x1440] [--owner-data]"""
import json
import os

from piconet_driver import expect


def no_unnamed(game):
    t = game.tree()
    left = [n for n in t.nodes if n.get('role') in ('unnamed', 'error')]
    assert not left, f'{len(left)} hit regions no node names (or ids said twice) on page {t.page!r}:\n' + t.outline()


def user_folders(game):
    """the sandbox's user files: docs (PICONET_DOCUMENTS), and with --owner-data the copy the program's --data names"""
    return [p for p in (os.path.join(game.sandbox.path, 'docs'), os.path.join(game.sandbox.path, 'data'))
            if os.path.isdir(p)]


def sandbox_file(game, name):
    """the one file of that name among the user files (None: none)"""
    found = [os.path.join(d, name) for root in user_folders(game) for d, _, fs in os.walk(root) if name in fs]
    assert len(found) <= 1, found
    return found[0] if found else None


def read_bytes(path):
    if not path:
        return None
    with open(path, 'rb') as f:
        return f.read()


def look_of(racer, machine):
    """settings.json's look of a stock machine (app_core.cpp LookOf): its last entry in "looks", else the profile's own
    when it is the profile's machine"""
    for e in reversed(racer.get('looks') or []):
        if e.get('machine') == machine:
            return e
    return racer if racer.get('machine') == machine else {}


def garage(game):
    game.wait(page='main')
    game.find(id='main/garage').press()
    game.wait(page='garage')
    expect(game.find(id='garage/rooms/showroom')).state('selected')


def leave(game):
    """B from the Garage's home: the main page, settings.json written"""
    game.find(id='garage/hints/b').click()
    game.wait(page='main')
    game.wait(still=30)


def test_showroom_machine_used(game):
    garage(game)
    for key in ['rooms/workshop', 'machines/shelves/prev', 'machines/shelves/next', 'stations/paint',
                'stations/emblem', 'stations/setting', 'build', 'build_stats', 'hints/a', 'hints/b']:
        expect(game.find(id=f'garage/{key}')).visible()
    counts = {}
    for shelf in ['custom', 'mods', 'stock']:            # (each shelf's grid says its count: the tab's number)
        tab = game.find(id=f'garage/machines/shelves/{shelf}')
        tab.click()
        expect(tab).state('selected')
        grid = game.find(id='garage/machines/grid').node()
        counts[shelf] = int(tab.node()['value'])
        new = 1 if shelf == 'custom' else 0               # (CUSTOM's first cell: + NEW)
        assert grid['count'] == counts[shelf] + new, (shelf, grid, counts)
        if new:
            expect(game.find(id='garage/machines/grid/new')).visible()
        no_unnamed(game)
    print('garage shelves', counts)
    assert counts['stock'] == 41
    nodes = {n['id']: n for n in game.all(under='garage/machines/grid').nodes()}
    machine = next(m for m in (6, 7, 8, 9) if not {'selected', 'disabled'} & set(nodes[f'garage/machines/grid/machine_{m}'].get('is') or []))
    cell = game.find(id=f'garage/machines/grid/machine_{machine}')
    cell.press()                                          # (the pad's way: the D-pad to it, A uses it)
    expect(cell).state('selected')
    expect(game.find(id='garage/build')).visible()
    assert game.find(id='garage/build').node()['label'] == cell.node()['label'].upper()
    no_unnamed(game)
    leave(game)
    racer = game.settings().get('racer') or {}
    assert racer.get('machine') == machine and 'custom' not in racer, {k: racer.get(k) for k in ('machine', 'custom')}


def test_stations_paint_and_setting(game):
    garage(game)
    machine = int(next(n for n in game.all(under='garage/machines/grid').nodes()
                       if 'selected' in (n.get('is') or []))['id'].rsplit('_', 1)[1])
    # PAINT: a stock colour chosen with the pointer
    game.find(id='garage/stations/paint').click()
    expect(game.find(id='garage/paint')).state('open')
    for key in ['tabs/prev', 'tabs/next', 'colour/swatches/yours', 'colour/hue', 'colour/richness',
                'colour/brightness', 'colour/hex']:
        expect(game.find(id=f'garage/paint/{key}')).visible()
    sw = {n['id'].rsplit('/', 1)[1]: n for n in game.all(under='garage/paint/colour/swatches').nodes()}
    pick = next(k for k in ('3', '2', '4') if 'selected' not in (sw[k].get('is') or []))
    swatch = game.find(id=f'garage/paint/colour/swatches/{pick}')
    swatch.click()
    expect(swatch).state('selected')
    expect(game.find(id='garage/paint/colour/hex')).value(swatch.node()['value'])
    no_unnamed(game)
    game.pad().press('b')
    expect(game.find(id='garage/paint')).gone()
    # SETTING: the balance clicked at a quarter of its rail
    game.find(id='garage/stations/setting').click()
    bal = game.find(id='garage/setting/balance')
    before = bal.node()['value']
    x0, y0, x1, y1 = bal.node()['rect']
    game.mouse.click(x0 + (x1 - x0) * 0.25, (y0 + y1) / 2)
    game.wait(until={'not': {'node': {'id': 'garage/setting/balance'}, 'value': before}})
    game.wait(still=20)
    # every whole value can be set (no steps of 5): one press to the right is one more
    was = int(bal.node()['value'])
    game.pad().press('dright')
    expect(bal).value(str(was + 1))
    game.wait(still=20)
    setting = bal.node()['value']
    no_unnamed(game)
    game.pad().press('b')
    expect(game.find(id='garage/setting/balance')).gone()
    leave(game)
    look = look_of(game.settings().get('racer') or {}, machine)
    assert look.get('stockColor') == int(pick) - 1, (pick, look)
    assert str(look.get('setting')) == str(setting), (setting, before, look)


def test_workshop_custom_saved(game):
    garage(game)
    builds = sandbox_file(game, 'garage-builds.json')
    saved_before = json.loads(read_bytes(builds)) if builds else []
    game.find(id='garage/rooms/workshop').click()
    expect(game.find(id='garage/rooms/workshop')).state('selected')
    expect(game.find(id='garage/builds/new')).visible()
    for key in ['prev', 'body', 'cockpit', 'booster', 'pilot', 'next']:
        expect(game.find(id=f'garage/parts/kinds/{key}')).visible()
    # the pilots: the 41 stock machines' pilots under parts/pilots
    game.find(id='garage/parts/kinds/pilot').click()
    expect(game.find(id='garage/parts/kinds/pilot')).state('selected')
    expect(game.find(id='garage/parts/pilots/grid/machine_0')).visible()
    expect(game.find(id='garage/parts/pilot_name')).visible()
    no_unnamed(game)
    # a body fitted (part ids 0-24 bodies, 25-49 cockpits, 50-74 boosters), then X saves the build
    game.find(id='garage/parts/kinds/body').click()
    expect(game.find(id='garage/parts/kinds/body')).state('selected')
    grid = game.find(id='garage/parts/grid').node()
    assert grid['count'] == 25, grid
    cells = {n['id']: n for n in game.all(under='garage/parts/grid').nodes()}
    part = next(p for p in (3, 4, 5, 6) if not {'selected', 'disabled'} & set(cells[f'garage/parts/grid/part_{p}'].get('is') or []))
    cell = game.find(id=f'garage/parts/grid/part_{part}')
    cell.press()
    expect(cell).state('selected')
    expect(game.find(id='garage/tags/body')).value(cell.node()['label'])
    no_unnamed(game)
    n_before = game.find(id='garage/builds').node()['count']
    game.find(id='garage/hints/x').click()                # "Save"
    expect(game.find(id=f'garage/builds/custom_{len(saved_before)}')).state('selected')   # (its place in the file)
    assert game.find(id='garage/builds').node()['count'] == n_before + 1
    no_unnamed(game)
    saved = json.loads(read_bytes(sandbox_file(game, 'garage-builds.json')))
    assert len(saved) == len(saved_before) + 1, (len(saved_before), saved[-1:])
    assert saved[-1]['custom']['body'] == part, saved[-1]
    assert saved[-1]['name'].upper() == game.find(id='garage/build').node()['label'], saved[-1]


def test_emblem_sample_placed(game):
    garage(game)
    store = sandbox_file(game, 'garage-emblems.bin')
    kept = read_bytes(store)
    game.find(id='garage/stations/emblem').click()
    expect(game.find(id='garage/emblem')).state('open')
    for key in ['stand', 'new', 'import', 'shelves/mine', 'shelves/samples', 'shelves/pilots', 'shortcuts']:
        expect(game.find(id=f'garage/emblem/{key}')).visible()
    slots = game.find(id='garage/emblem/slots')
    used = int(slots.node()['value'].split(' of ')[0])
    assert used < 4, f'the machine has 4 emblems on it already: {slots.node()}'
    for shelf in ['pilots', 'mine', 'samples']:
        tab = game.find(id=f'garage/emblem/shelves/{shelf}')
        tab.click()
        expect(tab).state('selected')
        assert game.find(id='garage/emblem/shelf').node()['count'] == int(tab.node()['value']), (shelf, tab.node())
        no_unnamed(game)
    print('emblem shelves', {s: game.find(id=f'garage/emblem/shelves/{s}').node()['value']
                             for s in ('mine', 'samples', 'pilots')})
    # a sample put on the machine: the first free slot, PLACE opens; DONE keeps it
    game.find(id='garage/emblem/shelf/sample_3').click()
    expect(game.find(id='garage/emblem/done')).visible()
    # (the square is drawn on the machine: a stand with no machine has none; handbook/driver.md "Known open", Linux)
    expect(game.find(id='garage/emblem/square')).visible(frames=1200)
    expect(game.find(id='garage/emblem/slot')).visible()
    expect(game.find(id='garage/emblem/picture')).visible()
    assert game.find(id='garage/emblem/picture').node()['label'] == 'Sample 4'
    for key in ['turn', 'size', 'flip', 'view', 'face', 'snap', 'views/top', 'views/tail', 'square', 'handle_0',
                'knob']:
        expect(game.find(id=f'garage/emblem/{key}')).visible()
    no_unnamed(game)
    game.find(id='garage/emblem/done').click()
    expect(game.find(id='garage/emblem/slots')).value(f'{used + 1} of 4')
    expect(game.find(id=f'garage/emblem/slots/{used + 1}')).state('checked')
    no_unnamed(game)
    game.pad().press('b')
    expect(game.find(id='garage/emblem/slots')).gone()   # (the station closed: its panel folds away)
    leave(game)
    now = read_bytes(sandbox_file(game, 'garage-emblems.bin'))
    assert now and now != kept, (len(kept or b''), len(now or b''))


def emblem_files(game):
    """the Emblems folder's files (docs: Piconet/Emblems; --data: emblem)"""
    folders = [os.path.join(r, 'Piconet', 'Emblems') for r in user_folders(game)] + \
              [os.path.join(r, 'emblem') for r in user_folders(game)]
    return sorted(f for d in folders if os.path.isdir(d) for f in os.listdir(d))


def test_emblem_drawn_saved(game):
    garage(game)
    game.find(id='garage/stations/emblem').click()
    mine = int(game.find(id='garage/emblem/shelves/mine').node()['value'])
    files_before = emblem_files(game)
    game.find(id='garage/emblem/new').click()
    expect(game.find(id='garage/emblem/canvas')).visible()
    for key in ['title', 'tools/pen', 'tools/fill', 'tools/erase', 'sizes/1', 'sizes/5', 'colour', 'see/0', 'undo',
                'redo', 'save', 'filled', 'grid', 'mirror', 'zoom', 'rotate', 'flip', 'clear', 'sample']:
        expect(game.find(id=f'garage/emblem/{key}')).visible()
    no_unnamed(game)
    # the MORE sheet (the D-pad down from the canvas): its rows under emblem/sheet
    game.pad().press('ddown')
    expect(game.find(id='garage/emblem/sheet')).visible()
    no_unnamed(game)
    game.pad().press('b')
    expect(game.find(id='garage/emblem/sheet')).gone()
    # a dot of the pen in the canvas's middle, SAVE, and YES to "put it on the machine?": a new file in the Emblems
    # folder, MY EMBLEMS one more, its cell found by the file's key
    game.find(id='garage/emblem/tools/pen').click()
    expect(game.find(id='garage/emblem/tools/pen')).state('selected')
    game.find(id='garage/emblem/canvas').click()
    game.wait(until={'node': {'id': 'garage/emblem/undo'}, 'not': ['disabled']})   # (the dot is a step to undo)
    game.find(id='garage/emblem/save').click()
    expect(game.find(id='confirm')).state('open')
    game.find(id='confirm/yes').click()
    expect(game.find(id='garage/emblem/picture')).visible()   # (on the machine: PLACE)
    game.find(id='garage/emblem/done').click()
    expect(game.find(id='garage/emblem/shelves/mine')).value(str(mine + 1))
    new = [f for f in emblem_files(game) if f not in files_before]
    assert len(new) == 1, (files_before, emblem_files(game))
    game.find(id='garage/emblem/shelves/mine').click()
    expect(game.find(id='garage/emblem/shelves/mine')).state('selected')
    stem = os.path.splitext(new[0])[0].lower()
    cells = [n['id'] for n in game.all(under='garage/emblem/shelf').nodes()]
    assert f'garage/emblem/shelf/file_{stem}' in cells, (new, cells)
    no_unnamed(game)


def test_emblem_import_folder(game):
    garage(game)
    game.find(id='garage/stations/emblem').click()
    expect(game.find(id='garage/emblem')).state('open')
    game.wait(still=20)   # (the panel slides in: a click while it moves meets IMPORT unfocused, which focuses it only)
    game.find(id='garage/emblem/import').click()
    expect(game.find(id='garage/emblem/folders')).visible()
    game.wait(until={'node': {'id': 'garage/emblem/files'}, 'not': ['busy']})
    files = game.find(id='garage/emblem/files').node()
    assert files['count'] > 0 or game.find(id='garage/emblem/files/empty').exists(), files
    no_unnamed(game)
    game.pad().press('b')
    expect(game.find(id='garage/emblem/new')).visible()


def test_course_switch_waits_for_the_room(game):
    """A course switch behind the menu (the D-pad's course here; a lobby's course the same) is not played under the
    Garage's room: the scene load would take the room for the course and unbuild and build it, stand and machine (a
    player's "it acts like it's generating a track while I'm placing an emblem", 2026-12-01). It waits until the room
    is gone and plays on the page left to."""
    game.wait(page='main')
    before = game.state()['scene']['course']
    game.pad().press('dright')                            # (the next course: switched to once the D-pad rests 0.4 s)
    game.advance(30)
    game.find(id='main/garage').press()
    game.wait(page='garage')
    game.find(id='garage/stations/emblem').click()
    expect(game.find(id='garage/emblem')).state('open')
    game.find(id='garage/emblem/shelves/samples').click()
    game.find(id='garage/emblem/shelf/sample_3').click()
    expect(game.find(id='garage/emblem/done')).visible()   # (PLACE)
    for _ in range(30):                                   # (the next race loads in about 2 s; its load is 4 s more)
        sc = game.state()['scene']
        assert not sc.get('loading') and sc['course'] == before, f'a course switch played under the Garage: {sc}'
        game.advance(12)
    game.pad().press('b')                                 # (PLACE given up, the station closed, the Garage left)
    expect(game.find(id='garage/emblem/slots')).visible()
    game.pad().press('b')
    expect(game.find(id='garage/emblem/slots')).gone()
    leave(game)
    game.wait(state=('scene.course', '!=', before), frames=1200)
    game.wait(state=('scene.loading', '==', False), frames=1200)
