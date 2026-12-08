# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A stock machine's colour alt is its pilot's in the Garage's racer too: the menu's race behind the main page shows the
followed seat (the player's machine, at the camera) with its pilot in the texture of the stock colour chosen, the game's
own `chara/<pilot>_100_cvN.tpl` (driver.c fn_1_A75DC, as the game's colour change between races does: stcoli.c
fn_1_38CF4). Before (face-2), the live swap (menu_garage.c swap_model, leaving the Garage with another machine or
colour) and the demo race's paint of the seat (seat_paint, a new race and a start with a kept colour) put the colour on
the machine's texture only: the pilot kept colour 0's `<pilot>_100.tpl`. The Garage's stand itself draws no pilot (the
game's own garage, customize.rel's fn_1_80CC4 load, has none), so the race behind is where the pilot shows.

Two games, each with a test mod made here from the disc's own pilot textures of Blue Falcon's pilot, each alt's tinted a
colour of its own (cv1 green, cv2 blue, cv3 magenta), so the pictures show which file the pilot drew; nothing from the
disc is kept (the mod is written into the sandbox only):
  - test_pilot_colour_on_leaving: the Garage, Blue Falcon, PAINT colour 4 (stock colour 3), leave: the live swap;
  - test_pilot_colour_after_restart: a start whose settings keep Blue Falcon in stock colour 3: the demo's set-up.
The pictures (the owner's size) must hold colour 3's tint where the machine is (thousands of pixels; the release
line's build before face-2 holds none). face-1's test_face_follows_colour.py makes the tint.
  port/native/driver/drive run port/native/driver/tests/bugs/test_garage_pilot_colour.py --exe OUT -k NAME"""
import hashlib
import json
import os

from piconet_driver import Game, expect
from test_face_follows_colour import DISC_LINUX, TINTS, disc_files, png_rows, start_opts, tinted

MACHINE = 6                     # Blue Falcon; its pilot's files are chara/falcon_*
PILOT = 'falcon'
COLOUR = 3                      # the stock colour chosen (the PAINT swatch 4); its tint magenta (TINTS[3])
COURSE = 1                      # the demo's course, kept (settings.json "demoCourse"): the same scene each run
SIZE = '2560x1440'              # the owner's size (AURORA_TEST_SIZE with the stage's own Aurora)
ENOUGH = 1000                   # pixels of the tint in one picture's machine area, sampled 1 in 4
MOD = 'pilot-alt-test'


def mod_doc_files():
    """the test mod as a player's Mods folder holds it (form 1: files/<disc path>), on, under the documents root"""
    names = {k: f'chara/{PILOT}_100_cv{k}.tpl' for k in (1, 2, 3)}
    disc = disc_files(DISC_LINUX, list(names.values()))
    files, docs = [], {}
    for k, name in names.items():
        data = tinted(disc[name], TINTS[k])
        docs[f'Piconet/Mods/{MOD}/files/{name}'] = data
        files.append({'disc': name, 'class': 'look', 'online': True, 'size': len(data),
                      'sha256': hashlib.sha256(data).hexdigest()})
    manifest = {'format': 1, 'id': MOD, 'name': 'Pilot alt test', 'source': MOD + '.zip', 'sourceSha256': '00',
                'imported': '2026-12-06T00:00:00.0000000+00:00', 'chosen': [MOD], 'dropped': {}, 'files': files}
    docs[f'Piconet/Mods/{MOD}/manifest.json'] = json.dumps(manifest).encode()
    docs['Piconet/Mods/mods.json'] = json.dumps({'format': 1, 'mods': [{'id': MOD, 'on': True}]}).encode()
    return docs


def magenta(r, g, b):
    """a pixel of the magenta pilot as the pictures show it, under the machine's blue canopy: blue a little over red,
    both well over green (measured: (60-145, 35-50, r+10..35)); Mute City's pink lights have red over blue and are not"""
    return g < 64 and b - g >= 40 and r - g >= 15 and 0 <= b - r <= 45


def tint_seen(path):
    """pixels of colour 3's tint where the followed machine stands (the picture's right 60%, below the logo), 1 in 4
    (the build before face-2 at most 290 in 12 pictures, the fix up to 2203)"""
    w, h, bpp, rows = png_rows(path)
    seen, f = 0, magenta
    for y in range(int(h * 0.25), int(h * 0.90), 2):
        row = rows[y]
        for x in range(int(w * 0.40), w, 2):
            r, g, b = row[x * bpp:x * bpp + 3]
            seen += f(r, g, b)
    return seen


def log_of(g):
    with open(os.path.join(g.trace.dir, 'game.log'), encoding='utf-8', errors='replace') as f:
        return f.read()


def start(name, settings):
    o, env = start_opts()
    o.pop('size', None)
    env['AURORA_TEST_SIZE'] = SIZE
    return Game.start(name=name, pictures='off', env=env, doc_files=mod_doc_files(),
                      settings=dict(settings, demoCourse=COURSE), **o)


def main_shots(g, n=6):
    """the main page's race, N pictures 40 frames apart: the most of the tint in one"""
    most = 0
    for k in range(n):
        shot = g.shot(f'main-{k}')
        seen = tint_seen(shot)
        print(f'{os.path.basename(shot)}: pixels of colour {COLOUR}\'s tint where the machine is: {seen}')
        most = max(most, seen)
        g.wait(still=40)
    return most


def mod_laid(text):
    assert 'the overlay the guarded set lays 3 files' in text, [line for line in text.splitlines() if 'mods' in line][:8]


def test_pilot_colour_on_leaving():
    with start('pilot-alt-leaving', {}) as g:
        g.wait(page='main')
        g.find(id='main/garage').press()
        g.wait(page='garage')
        g.find(id='garage/machines/shelves/stock').click()
        cell = g.find(id=f'garage/machines/grid/machine_{MACHINE}')
        cell.press()
        expect(cell).state('selected')
        g.find(id='garage/stations/paint').click()
        expect(g.find(id='garage/paint')).state('open')
        sw = g.find(id=f'garage/paint/colour/swatches/{COLOUR + 1}')
        sw.click()
        expect(sw).state('selected')
        g.pad().press('b')
        expect(g.find(id='garage/paint')).gone()
        g.find(id='garage/hints/b').click()
        g.wait(page='main')
        most = main_shots(g)
        text = log_of(g)
    mod_laid(text)
    assert f'swap: stock colour {COLOUR} on seat' in text, 'no live swap in stock colour 3 in the log'
    assert most >= ENOUGH, f'the pilot never in colour {COLOUR}\'s texture after the live swap (the most pixels: {most})'


def test_pilot_colour_after_restart():
    with start('pilot-alt-restart', {'racer': {'machine': MACHINE, 'stockColor': COLOUR}}) as g:
        g.wait(page='main')
        g.wait(still=60)
        most = main_shots(g)
        text = log_of(g)
    mod_laid(text)
    assert most >= ENOUGH, f'the pilot never in colour {COLOUR}\'s texture at a start that keeps it (the most: {most})'
