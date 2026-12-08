# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Migrated: the start check's walk (land.sh's gate "start-check"), each row found by what it is. From the main page
(Skip title screen's default), with the demo behind the menu changing course every 250 of its frames: GARAGE opened
with its machine on the stand while a course switch comes due behind it (it waits: never played under the Garage's
room, 9728403; it plays once the main page is back), left, opened and left again across another switch, then
PRACTICE, its first mode (Race: the game's own rules) and down its rows to START: a race from the menu started in the
same process. The rows by id, the course switches by the program's state (`scene.course`), the race
by `scene.kind`; no press counted, no frame counted to reach anything. With a course kept in Course & Music
(settings.json "demoCourse", the owner's data: app_direct.c app_demo_course_pick, "while a course is kept the demo's
frames switch nothing") the same walk proves the other side: the kept course stays behind the menu and the Garage.

Its old form: app/tools/start-check.sh's menu script check-garage.txt (--menu-script, app/app_menu.c "FRAME KEYS"):
"700 d, 720 d" (down twice to GARAGE), "770 a", "1500 b", "3300 a", "3800 b", "3900 u, 3920 u, 3940 u" (up to
PRACTICE), "3980 a", "4050 a" (the first mode), "4100 d ... 4180 d" (down five, past Laps, CPU level, CPU racers,
Course and Machine, to START), "4230 a"; with --frames 5400 --demo-frames 250, judged from the log ("garage: ... on
the stand", "races: the cut N at copy", "race 1 from the menu: course"). A new main row, a new Practice row or a
focus that lands elsewhere moves every press after it (handbook/menu.md "Pages and routing").
  port/native/driver/drive run port/native/driver/tests/migrated/test_start_check_walk.py [--size 2560x1440] [--owner-data]"""
from piconet_driver import expect
from piconet_driver.errors import DriverError

START = {'args': ['--demo-frames', '250']}   # (the start check's CHECK_DEMO_FRAMES: a course switch every ~4 s)


def down_to(game, nid, limit=16):
    """the D-pad down until NID has the focus (a player's walk down a page: whatever rows lie between)"""
    for _ in range(limit):
        if 'focused' in (game.find(id=nid).node().get('is') or []):
            return
        game.pad().press('ddown')
    expect(game.find(id=nid)).focused(frames=1)


def course(game):
    return game.state()['scene']['course']


def kept_course(game):
    """the course kept in Course & Music (0: Shuffle, the default; a new player's sandbox has no settings.json yet)"""
    try:
        return game.settings().get('demoCourse') or 0
    except DriverError:
        return 0


def a_switch(game, c0, kept):
    """a course switch behind the menu (Shuffle), or, with a course kept, two switches' time with none"""
    if not kept:
        game.wait(state=[('scene.course', '!=', c0), ('scene.loading', '==', False)], frames=1200)
        return
    game.advance(600)
    now = course(game)
    assert now == kept, f'the demo left the kept course {kept}: on {now}'


def garage_visit(game, kept):
    """GARAGE from the main page: the machine on the stand while the demo's switch comes due behind it and waits (never
    played under the Garage's room: app_sceneload.c app_world_change, 9728403), B back to the main page, where it plays"""
    c0 = course(game)
    game.find(id='main/garage').press()
    game.wait(page='garage', frames=900)
    expect(game.find(id='garage/rooms/showroom')).state('selected')
    expect(game.find(id='garage/build')).visible(frames=900)          # (the machine on the stand: its name)
    for _ in range(20):                                               # (600 frames: two switches' time at 250)
        sc = game.state()['scene']
        assert sc['course'] == c0 and not sc.get('loading'), f'a course switch played under the Garage: {sc}'
        game.advance(30)
    expect(game.find(id='garage/build')).visible()
    game.pad().press('b')
    game.wait(page='main', frames=900)
    a_switch(game, c0, kept)                                          # (the waiting switch, on the main page)
    return c0, course(game)


def test_start_check_walk(game):
    game.wait(page='main')                                         # (the main page first: no title)
    c0 = course(game)
    kept = kept_course(game)
    assert not kept or c0 == kept, f'the first demo race on {c0}, not the kept course {kept}'
    a_switch(game, c0, kept)                                       # a switch on the main page
    first = garage_visit(game, kept)
    second = garage_visit(game, kept)
    # PRACTICE, A on its first mode, down its rows to START, A: a race from the menu in the same process
    game.find(id='main/practice').press()
    game.wait(page='practice')
    expect(game.find(id='practice/modes/race')).state('focused', 'selected')
    game.pad().press('a')
    down_to(game, 'practice/settings/start')
    assert game.find(id='practice/settings').node().get('label') == 'Race', game.tree().outline()
    game.pad().press('a')
    game.wait(state=[('scene.kind', '==', 'practice'), ('scene.loading', '==', False)], frames=1800)
    game.wait(frames=1500, until={'node': {'id': 'rewind/hints/cstick_left'}})      # (past its GO)
    expect(game.find(id='race/map')).visible()
    perf = game.state()['perf']
    lobby = game.report()['lobby']
    print(f'courses behind the menu ({f"kept {kept}" if kept else "Shuffle"}): {c0} -> garage {first} -> garage {second}; the race on course '
          f'{course(game)}; perf {perf}; lobby {lobby}')
