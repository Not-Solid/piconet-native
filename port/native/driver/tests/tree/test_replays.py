# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""REPLAYS: a practice race recorded as a player records one (Options > Replays > Record practice on), found in the
list by its file's name (the list's count is the folder's), the tabs, chosen (its details), renamed with X and the
keyboard (the file on disk follows), played with A. With --owner-data the owner's replays are in the list too. Every node by id; no hit region left unnamed.
  port/native/driver/drive run port/native/driver/tests/tree/test_replays.py [--size 2560x1440] [--owner-data]"""
import os

from piconet_driver import expect


def no_unnamed(game):
    t = game.tree()
    left = [n for n in t.nodes if n.get('role') == 'unnamed']
    assert not left, f'{len(left)} hit regions no node names on page {t.page!r}:\n' + t.outline()


def replays_dir(game):
    """the sandbox's Replays folder: --owner-data's data/replays, else the player's Documents\\Piconet\\Replays"""
    root = game.sandbox.path
    data = os.path.join(root, 'data')
    return os.path.join(data, 'replays') if os.path.isdir(data) else os.path.join(root, 'docs', 'Piconet', 'Replays')


def files(game):
    d = replays_dir(game)
    return set(f for f in os.listdir(d) if f.endswith('.fzrp')) if os.path.isdir(d) else set()


def key_of(name):
    """a replay's key in the tree: its file's name without .fzrp, lower case, every other byte '_' (menu_tree.h mt_kid)"""
    stem = name[:-5] if name.endswith('.fzrp') else name
    out = ''
    for b in stem.encode('utf-8'):
        c = chr(b).lower() if 65 <= b <= 90 else chr(b)
        out += c if ('a' <= c <= 'z' or '0' <= c <= '9' or c in '-.') else '_'
    return out


def focus_by_pad(game, row):
    """the list's focus moved onto ROW with the D-pad (up or down by where it stands), one step a check: a press would
    play it, a click too (client: a locator's focus without A is not there yet)"""
    for _ in range(game.find(id='replays/list').node().get('count', 0) + 1):
        target = row.node()
        if 'focused' in (target.get('is') or []):
            return
        now = [n for n in game.tree().nodes if n.get('parent') == 'replays/list' and 'focused' in (n.get('is') or [])]
        up = bool(now) and now[0]['rect'][1] > target['rect'][1]
        game.pad().press('dup' if up else 'ddown')
        game.wait(still=5)


def record_a_practice(game):
    """Options > Replays > Record practice On; a practice race to its first moments, paused, quit; back at main.
    Returns the recordings in the folder once the page after the race shows (the race's own is written by then)"""
    game.wait(page='main')
    game.find(id='main/options').press()
    game.wait(page='options')
    game.find(id='options/tabs/replays').click()
    game.find(id='options/replays/record_practice').set('On')
    game.wait(still=20)
    assert game.settings().get('recordPractice') is True
    game.pad().press('b')
    game.wait(page='main')
    game.find(id='main/practice').press()
    game.wait(page='practice')
    game.find(id='practice/settings/start').click()
    game.wait(frames=900, until={'node': {'id': 'rewind/hints/cstick_left'}})
    game.pad().press('start')
    game.wait(until={'node': {'id': 'pause/continue'}, 'is': ['focused']}, frames=300)
    game.find(id='pause/quit').press()
    game.wait(page='after', frames=1800)
    at_after = files(game)
    game.find(id='after/main_menu').press()
    game.wait(page='main', frames=900)
    return at_after


def test_replay_recorded_renamed(game):
    before = files(game)
    new = record_a_practice(game) - before
    assert len(new) == 1, f'one new recording in {replays_dir(game)}: {sorted(new)} (before {len(before)})'
    name = new.pop()
    key = key_of(name)
    game.find(id='main/replays').press()
    game.wait(page='replays')
    game.wait(until={'node': {'id': 'replays/list'}, 'not': ['busy']})
    lst = game.find(id='replays/list')
    row = game.find(id=f'replays/list/{key}')
    expect(row).visible()
    n = lst.node()
    print(f'replays: the list says count {n.get("count")}, first {n.get("first")} ({len(before)} were there before)')
    assert n.get('count') == len(files(game)), (n, sorted(files(game)))   # (the list is the folder's)
    assert row.node().get('value') == 'Practice', row.node()
    for k in ['heading', 'tabs/all', 'tabs/races', 'tabs/practice', 'tabs/prev', 'tabs/next', 'hints/b']:
        expect(game.find(id=f'replays/{k}')).visible()
    expect(game.find(id='replays/tabs/all')).state('selected')
    no_unnamed(game)
    # the tabs: PRACTICE has it, RACES not
    game.find(id='replays/tabs/races').click()
    expect(game.find(id='replays/tabs/races')).state('selected')
    expect(row).gone()
    game.find(id='replays/tabs/practice').click()
    expect(row).visible()
    # chosen with the pad (a click on a row plays it): its details and the hints of a replay
    focus_by_pad(game, row)
    expect(row).focused()
    for k in ['details', 'details/file', 'hints/a', 'hints/x', 'hints/y', 'hints/z']:
        expect(game.find(id=f'replays/{k}')).visible()
    no_unnamed(game)
    # renamed with X and the keyboard: the row's key and the file on disk follow
    game.pad().press('x')
    field = game.find(id=f'replays/list/{key}/name')
    expect(field).state('editing')
    game.key('End')
    game.text('-drv')
    game.key('Enter')
    game.wait(gone={'id': f'replays/list/{key}/name'})
    renamed = name[:-5] + '-drv.fzrp'
    game.wait(until={'node': {'id': f'replays/list/{key_of(renamed)}'}}, frames=600)
    assert renamed in files(game) and name not in files(game), sorted(files(game))
    # played with A: the replay starts (its bar: test_replays_bar.py, which starts with no practice quit before it:
    # a practice's QUIT leaves its pause menu drawn over the next replay, handbook/driver.md "Known open")
    game.find(id=f'replays/list/{key_of(renamed)}').press()
    game.wait(state=('scene.kind', '==', 'replay'), frames=1800)
