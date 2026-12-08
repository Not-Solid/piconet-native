# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The menu's race has mines that come back (the owner, 2026-12-01: "In the menu race mines should respawn"): the demo
race's block carries the lobby's default rule (sim_demo.c sim_demo_race_block: 200 ms, 12 steps) and takes its
countdowns' block at its race start (sim_rules_mines.c sim_rule_mines_preload_demo). On Multiplex (course 5, nine
mines; the player's demo pick, settings.json demoCourse) the CPUs that drive the menu's race set mines off, and each
comes back: state race.mines_off rises, then race.mines_back reaches it.
  port/native/driver/drive run port/native/driver/tests/tree/test_demo_mines.py --exe OUT"""
from piconet_driver import expect

COURSE = 5   # Aeropolis Multiplex: nine mines (fzgx-docs research/course-design.md "Hazards are rare and local")
START = {'settings': {'demoCourse': COURSE}}


def mines(game):
    r = game.state().get('race') or {}
    return r.get('mines_off'), r.get('mines_back')


def test_menu_race_mines_come_back(game):
    game.wait(page='main')
    game.wait(state=[('scene.course', '==', COURSE), ('race.demo', '==', True)], frames=1200)
    # the rule's block in the menu's race (the counts are said only with one)
    game.wait(state=('race.mines_off', '>=', 0), frames=120)
    game.shot('menu-race')
    game.wait(state=('race.mines_off', '>=', 1), frames=7200)   # (a CPU's machine over a mine; bounded: two minutes)
    off, back = mines(game)
    print(f'mines: {off} went off, {back} came back', flush=True)
    game.shot('a-mine-went-off')
    # each comes back 12 steps after it went off: every mine set off so far is back within a second
    game.wait(state=('race.mines_back', '>=', off), frames=60)
    off2, back2 = mines(game)
    print(f'mines: {off2} went off, {back2} came back', flush=True)
    game.shot('mines-back')
    expect(game.find(id='main/online')).visible()
