# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Locators, actions, waits and checks against the fake game, and every failure's message (its content asserted):
what was asked, what was there instead, the page and its tree."""
from helpers import fails, fake, has
import json
import os

from piconet_driver import GameRefused, LocatorError, WaitTimeout, expect


def test_unknown_locator_lists_the_nearest():
    with fake('unknown') as g:
        e = fails(LocatorError, g.row('ONLNE').press, frames=5)
        has(e.message, "find(role='row', label='ONLNE') matches no node on page 'main'", 'waited 5 frames',
            'nearest: row main/online "ONLINE"', "page 'main', frame", 'row main/solo "SOLO" [focused]',
            'tree-')


def test_label_case_is_kept_and_said():
    with fake('case') as g:
        e = fails(LocatorError, g.row('Online').click, frames=3)
        has(e.message, "labels match with their case kept: 'ONLINE' is drawn, 'Online' was asked")


def test_ambiguous_locator_lists_the_matches():
    with fake('ambiguous') as g:
        e = fails(LocatorError, g.find(role='row').press, frames=3)
        has(e.message, 'matches 5 nodes where one is asked for', 'row main/solo "SOLO"', 'row main/options',
            'Add id=, under= or label=')


def test_disabled_node_is_not_acted_on():
    with fake('disabled') as g:
        g.row('OPTIONS').press()
        g.wait(page='options')
        e = fails(LocatorError, g.button('RESET').press, frames=4)
        has(e.message, 'matches only a disabled node', 'button options/reset "RESET" [disabled]')


def test_wait_timeout_says_what_was_there():
    with fake('waitpage') as g:
        e = fails(WaitTimeout, g.wait, page='lobby', frames=20)
        has(e.message, "game.wait(page='lobby', frames=20) ran out after 20 frames", "page 'main'",
            "- page 'lobby': the page shown was 'main'",
            'the game said, for each false condition, what was there instead:',
            "- page 'lobby': {\"page\": \"main\", \"changing\": false}")


def test_wait_all_conditions_names_each_false_one():
    with fake('waitall') as g:
        e = fails(WaitTimeout, g.wait, page='main', gone=g.row('ONLINE'), state=('race.lap', '>=', 1), frames=6)
        has(e.message, "gone find(role='row', label='ONLINE'): still there: row main/online",
            'state race.lap >= 1: race.lap was 0')
        assert "- page 'main'" not in e.message, e.message      # (the one that held is not listed)


def test_expect_focused_says_where_the_focus_is():
    with fake('expfocus') as g:
        e = fails(WaitTimeout, expect(g.row('ONLINE')).focused, frames=5)
        has(e.message, "expect(find(role='row', label='ONLINE')).focused(frames=5) ran out after 5 frames",
            'the node was there: row main/online "ONLINE"', 'the focus was on row main/solo "SOLO" [focused]')


def test_expect_count_and_value():
    with fake('expcount') as g:
        g.row('ONLINE').press()
        g.wait(page='online')
        g.row('QUICK PLAY').press()
        g.wait(page='lobby')
        assert g.slots().count == 30
        assert g.all(role='slot', under='lobby/slots').count == 30
        expect(g.slots()).count(30)
        e = fails(WaitTimeout, expect(g.slots()).count, 31, frames=4)
        has(e.message, 'count of find(role=\'slot\') == 31: 30 matched')
        e = fails(WaitTimeout, expect(g.slot(id='lobby/slots/1')).value, 'empty', frames=3)
        has(e.message, "value 'empty'", "= 'taken'")


def test_press_moves_the_focus_with_the_pad():
    with fake('press') as g:
        g.row('OPTIONS').press()                       # four moves down from SOLO, then A
        g.wait(page='options')
        expect(g.find(id='options/vrr')).focused()
        g.pad(1).press('b')
        g.wait(page='main')
        expect(g.row('OPTIONS')).focused()


def test_press_that_cannot_reach_says_why():
    with fake('stuck') as g:
        g.row('ONLINE').press()
        g.wait(page='online')
        g.row('QUICK PLAY').press()
        g.wait(page='lobby')
        e = fails(LocatorError, g.slot(id='lobby/slots/6').press)
        has(e.message, 'the focus does not reach the node on page \'lobby\'',
            'The focus is on button lobby/leave "LEAVE" [focused]', 'slot lobby/slots/6',
            'left the focus where it was', '<-- focus')


def test_click_type_and_set():
    with fake('click') as g:
        g.row('OPTIONS').click()
        g.wait(page='options')
        g.field('NAME').type('X1')
        expect(g.field('NAME')).value('PICOX1')
        g.find(id='options/size').set('3x')
        expect(g.find(id='options/size')).value('3x')
        e = fails(LocatorError, g.find(id='options/vrr').set, 'Maybe')
        has(e.message, ".set('Maybe'): the value never showed 'Maybe'", "'On' -> 'Off' -> 'On'")
        g.find(id='options/laps').set('1')       # (a number below: stepped left)
        expect(g.find(id='options/laps')).value('1')
        g.find(id='options/laps').set(4)
        expect(g.find(id='options/laps')).value('4')


def test_keys_text_mouse_and_pads():
    with fake('inputs') as g:
        g.key('Down')
        expect(g.row('ONLINE')).focused()
        g.key('Enter')
        g.wait(page='online')
        g.key('Escape')
        g.wait(page='main')
        p2 = g.pad(2)
        assert p2.plug('playstation') == 'Fake playstation pad 2'
        p2.hold('ddown')
        p2.release()
        p2.stick(0.5, -1)
        p2.trigger(right=1.0)
        p2.unplug()
        g.mouse.move(0.3, 0.25)
        g.mouse.click(0.3, 0.65)                       # (OPTIONS' rect)
        g.wait(page='options')


def test_mouse_held_down():
    """down() keeps the button down until up() (the fake game acts at the release); hold() and click(hold=) hold it
    the frames asked"""
    with fake('held') as g:
        g.mouse.down(0.3, 0.65)                        # (OPTIONS' rect)
        g.advance(10)
        assert g.tree().page == 'main', g.tree().outline()
        g.mouse.up()
        g.wait(page='options')
        g.key('Escape')
        g.wait(page='main')
        f0 = g.state().frames.shown
        g.mouse.hold(0.3, 0.65, 40)
        g.wait(page='options')
        assert g.state().frames.shown - f0 >= 40, (f0, g.state().frames.shown)
        g.key('Escape')
        g.wait(page='main')
        f0 = g.state().frames.shown
        g.row('OPTIONS').click(hold=30)
        g.wait(page='options')
        assert g.state().frames.shown - f0 >= 30, (f0, g.state().frames.shown)


def test_state_report_and_tree():
    with fake('state') as g:
        s = g.state()
        assert s.scene.kind == 'menu' and s.race.on is False
        e = fails(AttributeError, lambda: s.scene.nope)
        has(str(e), "'nope' is not in this object; it has: course, kind, loading")
        r = g.report()
        assert r['updates'].decided == 'off'
        e = fails(KeyError, lambda: r['nope'])
        has(str(e), 'no row for \'nope\'', 'updates')
        t = g.tree()
        assert t.page == 'main' and len(t.find(role='row')) == 5
        sub = g.tree(under='main/menu')
        assert {n['id'] for n in sub.nodes} >= {'main/menu', 'main/solo'}
        assert 'row main/online "ONLINE"' in t.outline()
        assert g.find(id='main/solo').node().label == 'SOLO'


def test_free_clock_waits_too():
    with fake('free', free=True) as g:
        assert g.ready['clock'] == 'free'
        g.row('ONLINE').press()
        g.wait(page='online')


def test_no_state_no_window_no_pad_are_explained():
    with fake('nostate') as g:
        e = fails(GameRefused, g.wait, state=('race.speed', '>', 100), frames=30)
        has(e.message, 'refused the wait (no-state)', 'race.speed', 'never a made-up 0', 'wait for the scene')
        assert e.code == 'no-state'
    with fake('nowindow', no_window=True) as g:
        e = fails(GameRefused, g.key, 'Enter')
        has(e.message, 'refused key (no-window)', 'the window\'s own queue', 'use the pad')
        g.pad(1).press('ddown')                         # (the pad needs no window)
    with fake('padnever', misbehave='pad-never') as g:
        e = fails(GameRefused, g.pad(1).plug)
        has(e.message, 'refused pad.plug (no-pad)', 'within 120 frames', 'Plug the pad first')


def test_pad_plug_waits_and_sticks_have_names():
    with fake('sticks') as g:
        p = g.pad(1)
        f0 = g.frame
        assert p.plug() == 'Fake xbox pad 1' and p.plug_frames == 2 and g.frame >= f0 + 2
        p.stick_up()
        p.stick_right(0.5)
        p.stick_down(0.25, side='right')
        p.stick_left()
        p.stick_centre()
        for bad in (lambda: p.stick_up(2), lambda: p.stick(0, 1.5), lambda: p.stick(0, 0, side='middle')):
            fails(ValueError, bad)
        with open(os.path.join(g.trace.dir, 'steps.jsonl'), encoding='utf-8') as f:
            pads = [r['request'] for r in map(json.loads, f) if (r.get('request') or {}).get('cmd') == 'pad']
        got = [(q.get('lx'), q.get('ly'), q.get('rx'), q.get('ry')) for q in pads]
        assert got == [(0.0, -1.0, None, None), (0.5, 0.0, None, None), (0.5, 0.0, 0.0, 0.25),
                       (-1.0, 0.0, 0.0, 0.25), (0.0, 0.0, 0.0, 0.25)], got   # (up is SDL's y -1, down +1)


def test_same_frames_whatever_the_pictures():
    """PROTOCOL.md `shot`: one frame per step whether its picture is kept or not, so frames never depend on it"""
    seen = {}
    for pics in ('step', 'fail', 'off'):
        with fake(f'pics-{pics}', pictures=pics) as g:
            fr = []
            g.row('ONLINE').press()
            fr.append(g.frame)
            g.wait(page='online')
            fr.append(g.frame)
            g.pad(1).press('ddown')
            fr.append(g.frame)
            g.state()
            fr.append(g.frame)
            g.advance(3)
            fr.append(g.frame)
            seen[pics] = (fr, json.dumps(g._tree(), sort_keys=True))
    assert seen['step'] == seen['fail'] == seen['off'], {k: v[0] for k, v in seen.items()}
