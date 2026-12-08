# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The smoke test's page walk: from a fresh start, every page a player can reach, each by the player's path and back:
the title, the main page, OPTIONS' nine tabs, Course & Music's three, PRACTICE with its machine sheet, course picker
and presets, ONLINE (with no server its two rows say so and stay shut), the GARAGE's rooms and
stations (PAINT, SETTING, EMBLEM with its drawing and import, SHOP once Options' "Follow the game's progression" is
on, as a player turns it on), CREATE with MODS and BALANCE, and REPLAYS with its tabs. On each: its id, no `unnamed`
or `error` node, the focus somewhere. One line a page: its id, its nodes, the frames it took to reach.
The start is a player's with Skip title screen off (the program's word for it, --title: the title view first).
QUICK PLAY and CUSTOM LOBBIES need a server: test_every_page_online.py walks them on this PC's own test server (a
start with --lobby opens on the main page, never the title, so it is a game of its own).
Pages no player can reach (the hidden Solo pages, TIME ATTACK, GRAND PRIX, the old Garage rows) are not walked;
the lobby itself is test_lobby.py's.
  port/native/driver/drive run port/native/driver/tests/tree/test_every_page.py [--size 2560x1440] [--owner-data]"""
from piconet_driver import expect

START = {'args': ['--title']}

OPTION_TABS = ['display', 'graphics', 'sound', 'controllers', 'online', 'replays', 'game', 'storage', 'about']


class Walk:
    def __init__(self, game):
        self.game, self.seen, self.frame = game, [], None

    def check(self, name, focus=True):
        """the tree now: the page (or the open part) NAME shows, nothing unnamed or wrong, the focus somewhere"""
        g = self.game
        g.wait(still=5)
        t = g.tree()
        bad = [n for n in t.nodes if n.get('role') in ('unnamed', 'error')]
        assert not bad, f'{len(bad)} unnamed or error nodes at {name} (page {t.page!r}):\n' + t.outline()
        if focus:
            assert any('focused' in (n.get('is') or []) for n in t.nodes), f'no focus at {name}:\n' + t.outline()
        frames = t.frame - self.frame if self.frame is not None else t.frame
        self.frame = t.frame
        self.seen.append(name)
        print(f'page {name:<28} {t.page or "-":<10} nodes {len(t.nodes):>4}  frames {frames:>5}')

    def page(self, pid, name=None, focus=True):
        self.game.wait(page=pid, frames=900)
        self.check(name or pid, focus)

    def opened(self, nid, name=None):
        expect(self.game.find(id=nid)).state('open')
        self.check(name or nid)

    def back(self, pid):
        self.game.wait(still=10)                          # (a part that just closed lets its page take B again)
        self.game.pad().press('b')
        self.game.wait(page=pid, frames=900)


def title_and_main(w):
    g = w.game
    w.page('title', focus=False)                         # (PRESS START: the whole picture, nothing to focus)
    g.pad().press('a')                                    # (START)
    w.page('main')
    g.pad().press('b')                                    # (B on the main page: the title again)
    w.page('title', 'title (again)', focus=False)
    g.pad().press('a')
    w.page('main', 'main (again)')


def options(w):
    g = w.game
    g.find(id='main/options').press()
    w.page('options')
    for tab in OPTION_TABS:
        g.find(id=f'options/tabs/{tab}').click()
        expect(g.find(id=f'options/tabs/{tab}')).state('selected')
        w.check(f'options/{tab}')
    w.back('main')


def progression_on(w):
    """Options > GAME > Follow the game's progression On, as a player turns it on: the Garage's SHOP stands only then"""
    g = w.game
    g.find(id='main/options').press()
    g.wait(page='options', frames=900)
    g.find(id='options/tabs/game').click()
    row = g.find(id='options/game/follow_progression')
    row.set('On')
    expect(row).state('checked')
    w.back('main')


def course_music(w):
    g = w.game
    g.find(id='main/course_music').click()
    w.opened('course_music')
    for tab in ['music', 'course_music', 'course']:
        g.find(id=f'course_music/tabs/{tab}').click()
        expect(g.find(id=f'course_music/tabs/{tab}')).state('selected')
        w.check(f'course_music/{tab}')
    g.pad().press('b')
    expect(g.find(id='course_music')).gone()
    g.wait(page='main')


def practice(w):
    g = w.game
    g.find(id='main/practice').press()
    w.page('practice')
    g.find(id='practice/settings/machine').press()
    w.opened('practice/machines')
    g.pad().press('b')
    expect(g.find(id='practice/machines')).gone()
    g.find(id='practice/settings/course').press()
    w.opened('practice/courses')
    g.pad().press('b')
    expect(g.find(id='practice/courses')).gone()
    g.pad().press('y')
    w.opened('practice/presets')
    g.pad().press('b')
    expect(g.find(id='practice/presets')).gone()
    # (the focus is on the settings, where the pickers' rows are: B goes back to the modes, B again leaves, the page's
    # own two steps: menu_practice.c prk_update, handbook/driver.md "Known open")
    g.wait(still=10)
    g.pad().press('b')
    expect(g.find(id='practice/modes/race')).focused()
    g.pad().press('b')
    g.wait(page='main', frames=900)


def online(w):
    g = w.game
    g.find(id='main/online').press()
    w.page('online')
    for row in ['quick_play', 'custom_lobbies']:          # (no server: both rows say so and stay shut; their pages on
        n = g.all(id=f'online/{row}').nodes()             # this PC's test server: test_every_page_online.py)
        assert len(n) == 1 and 'disabled' in (n[0].get('is') or []), n
        print(f'online/{row}: {n[0].get("value")!r}, disabled')
    w.back('main')


def garage(w):
    g = w.game
    g.find(id='main/garage').press()
    w.page('garage', 'garage/showroom')
    g.find(id='garage/rooms/workshop').click()
    expect(g.find(id='garage/rooms/workshop')).state('selected')
    w.check('garage/workshop')
    g.find(id='garage/rooms/showroom').click()
    expect(g.find(id='garage/rooms/showroom')).state('selected')
    for station in ['paint', 'setting', 'shop']:
        g.find(id=f'garage/stations/{station}').click()
        w.opened(f'garage/{station}')
        g.pad().press('b')
        g.wait(until={'node': {'id': f'garage/stations/{station}'}, 'not': ['open']})
    g.find(id='garage/stations/emblem').click()
    w.opened('garage/emblem')
    g.find(id='garage/emblem/new').click()
    expect(g.find(id='garage/emblem/canvas')).visible()
    w.check('garage/emblem (drawing)')
    g.pad().press('b')
    expect(g.find(id='garage/emblem/canvas')).gone()
    g.find(id='garage/emblem/import').click()
    expect(g.find(id='garage/emblem/folders')).visible()
    g.wait(until={'node': {'id': 'garage/emblem/files'}, 'not': ['busy']})
    w.check('garage/emblem (import)')
    g.pad().press('b')
    expect(g.find(id='garage/emblem/new')).visible()
    g.pad().press('b')
    g.wait(until={'node': {'id': 'garage/stations/emblem'}, 'not': ['open']})
    g.find(id='garage/hints/b').click()
    g.wait(page='main', frames=900)


def create(w):
    g = w.game
    g.find(id='main/create').press()
    w.page('create')
    g.find(id='create/mods').press()
    w.page('mods')
    w.back('create')
    g.find(id='create/balance').press()
    w.page('balance')
    w.back('create')
    w.back('main')


def replays(w):
    g = w.game
    g.find(id='main/replays').press()
    g.wait(page='replays', frames=900)
    for tab in ['races', 'practice', 'all']:
        g.find(id=f'replays/tabs/{tab}').click()
        expect(g.find(id=f'replays/tabs/{tab}')).state('selected')
        rows = g.find(id='replays/list').node().get('count', 0)   # (an empty list: nothing to focus, "No replays")
        w.check(f'replays/{tab} ({rows} rows)', focus=rows > 0)
    w.back('main')


def walk(game, *areas):
    w = Walk(game)
    for area in areas:
        area(w)
    print(f'{len(w.seen)} pages and parts walked, frame {game.tree().frame}')


# (three games, each from a fresh start, so that each stays under three minutes on Linux too)
def test_every_page_title_options_music(game):
    walk(game, title_and_main, options, course_music)


def test_every_page_practice_online_create_replays(game):
    walk(game, title_and_main, practice, online, create, replays)


def test_every_page_garage(game):
    walk(game, title_and_main, progression_on, garage)
