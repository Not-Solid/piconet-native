# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The chat box scrolls, wraps and takes WoW's length (chatscroll-1; the owner, 2026-12-05: "we need this too now:
scrollable chat"; "it should just word wrap, and there should be a character limit but not short, what's wow's?").
Every rule is WoW's default chat frame's (menu/README.md "Scrolling, wrapping, WoW's length"). Games on this PC's own
lobby server (chat_walk_lib: never play.piconet.live or a Fly stack), or the made-up lobby (MENU_SOCIAL_TEST: no server).
  CHAT_PORT=47930 port/native/driver/drive run port/native/driver/tests/bugs/test_chat_scroll.py --exe STAGE

- test_scroll_lobby: lines kept past their fade; the wheel over the box scrolls it (the page under it does not
  move), off the box it is the page's (the chat does not move); a line arriving while scrolled up keeps the view, the
  jump to the latest shows and returns there; Page Up / Down / Shift+Page Down with the line open; the shared scroll
  bar shows and drags; READY by a click and by a pad with the chat scrolled up; a pad's line scrolls by its C-stick.
- test_scroll_place_across_a_race: the place across the vote, the machine choice, the load, the race (its keys there
  too) and the results.
- test_length_and_wrap: the typing line takes 255 bytes (the 256th refused; two-byte letters 127), wraps and grows
  upward; a 200-character line with a 120-letter word arrives whole and wrapped inside the box; a 255-character line
  against the service (its check: 200) is refused whole, its reason shown and its words given back.
- test_255_whole_made_up_lobby: a 255-character line sent and taken back whole in the made-up lobby (no service to
  refuse it), wrapped, no row wider than the box.

Each check is a row of the table printed at the end (moment | rule | seen | fine or FAULT); a test fails when any row
of its own is a FAULT, after its whole walk."""
import os
import time

from chat_walk_lib import admin, chat_now, editing, race_id, say, sees, server, start, talk, to_lobby, until, wait_server

ROWS = []


def row(moment, rule, seen, ok):
    ROWS.append((moment, rule, seen, ok))
    say(f'ROW {"fine " if ok else "FAULT"} | {moment} | {seen}')
    return ok


def table(rows):
    print('\nTABLE | moment | rule | seen | verdict', flush=True)
    for m, r, s, ok in rows:
        print(f'TABLE | {m} | {r} | {s} | {"fine" if ok else "FAULT"}', flush=True)
    bad = [r for r in rows if not r[3]]
    assert not bad, f'{len(bad)} FAULT rows: ' + '; '.join(f'{m}: {s}' for m, _, s, _ in bad)


def scroll(g):
    """the box's scroll as the state says it (handbook/driver.md "chat")"""
    try:
        return g.state().get('chat') or {}
    except Exception:  # noqa: BLE001
        return {}


def brief(g):
    s = scroll(g)
    return f"kept {s.get('kept')} back {s.get('back')} lines {s.get('lines')} latest {s.get('latest')} bar {s.get('bar')}"


def zone(g):
    """the box's zone (the tree's `chat` rect, 0..1 of the picture)"""
    return chat_now(g)['by']['chat']['rect']


def centre(r):
    return (r[0] + r[2]) / 2, (r[1] + r[3]) / 2


def drawn(g):
    """the lines drawn, newest (the view's foot) first"""
    return [str(n.get('value') or '') for n in chat_now(g)['items']]


def wheel_at(g, x, y, notches):
    g.mouse.move(x, y)
    g.advance(2)
    g.mouse.wheel(notches)
    g.advance(4)


def is_(g, id):
    return set(g.find(id=id).node().get('is') or [])


def page_shape(g):
    """what a wheel could move on the lobby page: its focus, READY, the roster's first row drawn"""
    c = chat_now(g)
    ready = c['by'].get('lobby/ready') or {}
    roster = c['by'].get('lobby/roster') or {}
    return (c['page'], tuple(c['page_focus']), 'checked' in (ready.get('is') or []), roster.get('first'))


def wait_real(g, seconds):
    """real time passes (the box's own clock), the game's frames with it"""
    t = time.time() + seconds
    while time.time() < t:
        g.advance(20)


def type_long(g, s):
    """typed in pieces (the driver takes 256 code points a request)"""
    for i in range(0, len(s), 200):
        g.text(s[i:i + 200])


def clear_line(g):
    """the open line emptied (Ctrl+A, Backspace)"""
    g.key('Ctrl', down=True)
    g.key('A')
    g.key('Ctrl', down=False)
    g.key('Backspace')
    g.advance(2)


def test_scroll_lobby():
    del ROWS[:]
    with server() as srv:                              # (a lobby of two that never votes: the page stays the lobby)
        wait_server(srv)
        with start('scroll-a', 'KESTREL') as a, start('scroll-b', 'MARLIN') as b:
            to_lobby(a)
            to_lobby(b)
            a.mouse.move(0.5, 0.5)
            for i in range(1, 13):                     # (the service: 5 lines in 5 s at most)
                talk(b, f'scroll line {i:02d}')
                time.sleep(1.1)
            c, ok = sees(a, 'scroll line 12', 300)
            row('lobby, twelve lines', 'they arrive', f'{ok}; {brief(a)}', ok)
            wait_real(a, 8.5)
            s = scroll(a)
            ok = s.get('lines') == 0 and (s.get('kept') or 0) >= 12
            row('lines faded', 'none drawn, every one kept to scroll', brief(a), ok)
            # the wheel over the box: three notches back; the page under it does not move
            zx, zy = centre(zone(a))
            before = page_shape(a)
            wheel_at(a, zx, zy, 3)
            s, now = scroll(a), page_shape(a)
            ok = s.get('back') == 3 and (s.get('lines') or 0) > 0 and now == before
            row('wheel over the box, 3 up', 'back 3, the faded lines shown again, the page unmoved',
                f'{brief(a)}; page {before} -> {now}; drawn {drawn(a)[:3]}', ok)
            a.shot('lobby-scrolled-pointer')
            ok = s.get('bar') is True and 'chat/scroll' in chat_now(a)['by']
            row('the bar, the pointer over the box', 'the shared scroll bar shows (chat/scroll)', brief(a), ok)
            # a line arriving while scrolled up: the view stays, the jump shows
            view = drawn(a)
            talk(b, 'arrives while scrolled up')
            a.advance(60)
            for _ in range(20):
                if (scroll(a).get('kept') or 0) >= 13:
                    break
                a.advance(10)
            s = scroll(a)
            ok = s.get('back') == 4 and drawn(a) == view and s.get('latest') is True and 'chat/latest' in chat_now(a)['by']
            row('a line while scrolled up', 'the view stays (back 3 -> 4), the jump to the latest shows',
                f'{brief(a)}; drawn {drawn(a)[:2]} (was {view[:2]})', ok)
            a.mouse.move(0.5, 0.5)                     # (the picture: the box at rest, scrolled, the jump flashing)
            a.advance(20)
            a.shot('lobby-scrolled-jump')
            # the jump: back to the latest
            a.find(id='chat/latest').click()
            a.advance(6)
            s = scroll(a)
            ok = s.get('back') == 0 and drawn(a)[:1] == ['arrives while scrolled up'] and not s.get('latest')
            row('the jump clicked', 'back 0, the newest at the foot, the jump gone', f'{brief(a)}; drawn {drawn(a)[:1]}', ok)
            # the wheel off the box: the page's (the roster's list when it overflows), never the chat's
            wheel_at(a, zx, zy, 2)
            b0 = scroll(a).get('back')
            roster = chat_now(a)['by'].get('lobby/roster')
            rx, ry = centre(roster['rect']) if roster else (0.25, 0.5)
            first0 = (roster or {}).get('first')
            wheel_at(a, rx, ry, -2)
            roster1 = chat_now(a)['by'].get('lobby/roster') or {}
            s = scroll(a)
            ok = s.get('back') == b0 == 2
            row('the wheel off the box (over the roster)', 'the chat does not move (back stays 2)',
                f'{brief(a)}; roster count {(roster or {}).get("count")} first {first0} -> {roster1.get("first")}', ok)
            # READY by a click near the box, and by a pad, with the chat scrolled up
            ready = 'checked' in is_(a, 'lobby/ready')
            rr = a.find(id='lobby/ready').node().get('rect')
            a.find(id='lobby/ready').click()
            a.advance(20)
            r1 = 'checked' in is_(a, 'lobby/ready')
            ok = r1 != ready and scroll(a).get('back') == 2
            row('READY clicked, the chat scrolled up', 'the click is the page\'s', f'ready {ready} -> {r1}; rect {rr}; {brief(a)}', ok)
            p = a.pad()
            p.plug('xbox')
            a.find(id='lobby/ready').press()
            a.advance(20)
            r2 = 'checked' in is_(a, 'lobby/ready')
            ok = r2 != r1 and scroll(a).get('back') == 2
            row('READY by the pad, the chat scrolled up', 'the pad drives the page', f'ready {r1} -> {r2}; {brief(a)}', ok)
            # a pad's line: its C-stick scrolls, every other button its keyboard's
            p.press('rb')                               # (Z: the line with the pad's keyboard)
            a.advance(6)
            opened = editing(chat_now(a))
            b0 = scroll(a).get('back')
            p.stick_up(side='right')
            a.advance(4)
            p.stick_centre(side='right')
            a.advance(4)
            b1 = scroll(a).get('back')
            p.stick_down(side='right')
            a.advance(4)
            p.stick_centre(side='right')
            a.advance(4)
            b2 = scroll(a).get('back')
            p.press('b')
            a.advance(6)
            ok = opened and b1 == b0 + 1 and b2 == b0 and not editing(chat_now(a))
            row('a pad\'s line, its C-stick', 'up a line older, down back; B closes', f'open {opened}; back {b0} -> {b1} -> {b2}', ok)
            p.unplug()
            a.mouse.move(0.5, 0.5)
            # Page Up / Down / Shift+Page Down with the line open (the keyboard's)
            a.key('Enter')
            a.advance(4)
            b0 = scroll(a).get('back')
            n = scroll(a).get('lines') or 1
            a.key('PageUp')
            a.advance(4)
            b1 = scroll(a).get('back')
            a.key('PageDown')
            a.advance(4)
            b2 = scroll(a).get('back')
            a.key('PageUp')
            a.advance(4)
            a.key('Shift', down=True)
            a.key('PageDown')
            a.key('Shift', down=False)
            a.advance(4)
            b3 = scroll(a).get('back')
            ok = b1 == b0 + max(n - 1, 1) and b2 == b0 and b3 == 0 and editing(chat_now(a))
            row('Page Up, Page Down, Shift+Page Down (line open)', 'a view less one up, down, then the latest',
                f'back {b0} -> {b1} -> {b2}; Shift+PgDn {b3}; lines {n}', ok)
            a.key('Escape')
            a.advance(4)
            closed_back = scroll(a).get('back')
            a.key('PageUp')                             # (closed: the key is the page's, the chat does not move)
            a.advance(4)
            ok = scroll(a).get('back') == closed_back == 0
            row('Page Up with the line closed', 'the page\'s key: the chat does not move', brief(a), ok)
            # the bar dragged: its thumb at the foot (the latest), taken there and moved to the top
            a.mouse.move(zx, zy)
            a.advance(20)
            node = chat_now(a)['by'].get('chat/scroll')
            if node:
                r = node['rect']
                x = (r[0] + r[2]) / 2
                b0 = scroll(a).get('back')
                a.mouse.down(x, r[3] - 0.004)
                a.mouse.move(x, r[1] - 0.05)
                a.advance(4)
                a.mouse.up()
                a.advance(4)
                b1 = scroll(a).get('back')
                ok = (b1 or 0) > (b0 or 0)
                row('the bar dragged up', 'the view goes back with it', f'back {b0} -> {b1}; {brief(a)}', ok)
            else:
                row('the bar dragged up', 'the view goes back with it', 'no chat/scroll node: ' + brief(a), False)
    table(ROWS)


def test_scroll_place_across_a_race():
    """the place scrolled to holds across the vote, the machine choice, the load, the race and the results (one box:
    WoW's one frame); in the race the keys with the line open, and the picture"""
    del ROWS[:]
    os.environ['LOBBY_SERVER_EXTRA'] = '--start-countdown 3 --allow-ai-inputs'
    with server(voting_minimum=2, choose_seconds=12, vote_seconds=40) as srv:
        wait_server(srv)
        st = {'raceChat': 'all'}
        with start('across-a', 'KESTREL', settings=st) as a, start('across-b', 'MARLIN', settings=st) as b:
            to_lobby(a)
            to_lobby(b)
            for i in range(1, 7):
                talk(b, f'across line {i:02d}')
                time.sleep(1.1)
            sees(a, 'across line 06', 300)
            zx, zy = centre(zone(a))
            wheel_at(a, zx, zy, 2)
            a.mouse.move(0.5, 0.5)
            foot = drawn(a)[:1]
            row('the vote, the wheel over the box', 'back 2', f'{brief(a)}; foot {foot}', scroll(a).get('back') == 2)
            seen, phase = [], None
            t_end = time.time() + 120
            while time.time() < t_end:
                c = chat_now(a)
                ph = ('loading' if c['loading'] else 'race' if c['kind'] != 'menu' and c['race'].get('on')
                      else 'vote' if any('vote' in str(i).split('/') for i in c['by'])
                      else 'machines' if any('machines' in str(i).split('/') for i in c['by']) else c['page'] or c['kind'])
                if ph != phase:
                    phase = ph
                    seen.append((ph, scroll(a).get('back')))
                    say(f'phase {ph}: {brief(a)}')
                if ph == 'race':
                    break
                a.advance(8)
            ok = phase == 'race' and all(bk == 2 for _, bk in seen)
            row('the walk into the race', 'the place holds (back 2) at every phase', f'{seen}', ok)
            a.advance(60)
            # in the race: the same keys with the line open; the pictures
            a.key('Enter')
            a.advance(4)
            b0 = scroll(a).get('back')
            a.key('PageUp')
            a.advance(4)
            b1 = scroll(a).get('back')
            a.key('Escape')
            a.advance(10)
            s = scroll(a)
            ok = (b1 or 0) > (b0 or 0) and s.get('latest') is True and (s.get('lines') or 0) > 0
            row('the race: Page Up with the line open', 'back more, the jump and the lines shown',
                f'back {b0} -> {b1}; {brief(a)}', ok)
            a.shot('race-scrolled-jump')
            # the race's end, the results, the lobby again: the place holds
            here = scroll(a).get('back')
            admin('end-race', {'race': race_id()})
            seen = []
            c, _ = until(a, lambda c: c['page'] == 'lobby' and c['kind'] == 'menu' and not c['loading'], 60 * 30, step=8)
            seen.append(('lobby again', scroll(a).get('back')))
            ok = seen[-1][1] == here
            row('the results and the lobby again', 'the place holds', f'back {here} -> {seen}; {brief(a)}', ok)
    os.environ.pop('LOBBY_SERVER_EXTRA', None)
    table(ROWS)


def test_length_and_wrap():
    del ROWS[:]
    with server() as srv:
        wait_server(srv)
        with start('wrap-a', 'KESTREL') as a, start('wrap-b', 'MARLIN') as b:
            to_lobby(a)
            to_lobby(b)
            a.mouse.move(0.5, 0.5)
            z = zone(a)
            a.key('Enter')
            a.advance(4)
            one = a.find(id='chat/field').node()['rect']
            words = ('the long line being typed wraps onto more rows inside the box and grows upward, so the whole '
                     'message stays in view while it is written; it is one row again once sent or closed, and the '
                     'limit is two hundred and fifty five bytes like WoW chat, never cut off early ok')
            words3 = words + ' and these words go past the limit'
            type_long(a, words3)
            a.advance(6)
            v = chat_now(a)['value']
            field = a.find(id='chat/field').node()['rect']
            ok = len(v.encode()) == 255 and v == words3.encode()[:255].decode()
            row('typing past 255 bytes', 'the 256th byte refused, the first 255 kept', f'{len(v.encode())} bytes', ok)
            ok = (field[3] - field[1]) > 2 * (one[3] - one[1]) and field[3] == one[3] and field[2] <= z[2] + 0.002
            row('the typed line wraps', 'it grows upward, inside the zone\'s right edge',
                f'one row {one}; now {field}; zone {z}', ok)
            a.shot('typing-long')
            # sent: the service's own check (200 UTF-16 units) refuses it whole; its reason, its words back
            a.key('Enter')
            a.advance(60)
            got, _ = sees(b, words[:40], 120)
            got_b = any(words[:40] in w for w in got['lines'])
            a.key('Enter')
            a.advance(6)
            back = chat_now(a)['value']
            ok = not got_b and back == v
            row('255 sent to the service (its limit 200)', 'refused whole: nobody gets it, its words back on the line',
                f'B got it {got_b}; line holds {len(back.encode())} bytes', ok)
            clear_line(a)
            # two-byte letters: 127 of them (254 bytes), one more ASCII letter fits
            a.text('é' * 200)
            a.advance(4)
            v = chat_now(a)['value']
            a.text('a')
            a.advance(4)
            v2 = chat_now(a)['value']
            ok = v == 'é' * 127 and v2 == 'é' * 127 + 'a'
            row('two-byte letters', '127 of them (254 bytes), never split; one ASCII letter more',
                f'{len(v)} letters {len(v.encode())} bytes; then {len(v2.encode())} bytes', ok)
            clear_line(a)
            a.key('Escape')
            a.advance(4)
            # a 200-character line with a 120-letter word: whole, wrapped inside the box
            long_word = 'W' * 60 + 'w' * 60
            text = ('a long line from the other game with one very long word ' + long_word + ' then a few words more')
            text = (text + ' ' + 'x' * 200)[:199] + 'k'      # (no space at its end: a line is sent trimmed)
            talk(b, text)
            c, ok = sees(a, 'a long line from the other game', 300)
            item = [n for n in c['items'] if 'a long line from the other game' in str(n.get('value'))]
            r = item[0]['rect'] if item else [0, 0, 0, 0]
            whole = bool(item) and item[0].get('value') == text
            inside = bool(item) and r[0] >= z[0] - 0.002 and r[2] <= z[2] + 0.002
            tall = bool(item) and (r[3] - r[1]) > 2.5 * 36 / 1080
            row('200 characters, a 120-letter word', 'arrives whole, wrapped (taller than a row), no row wider than the box',
                f'whole {whole}; rect {r} zone {z}', whole and inside and tall)
            a.shot('wrapped-long')
    table(ROWS)


def test_255_whole_made_up_lobby():
    """the made-up lobby (MENU_SOCIAL_TEST: its hooks in place of the link, so no service refuses the line; the game is
    still given the walk's local server, the driver's rule): the player's own line comes back as the log's: 255 whole"""
    del ROWS[:]
    with server() as srv, start('wrap-made-up', 'KESTREL', env={'MENU_SOCIAL_TEST': 'no-emblems-here'}) as a:
        wait_server(srv)
        a.wait(page='main', frames=1800)
        a.mouse.move(0.5, 0.5)
        a.wait(still=10)
        z = zone(a)
        text = ('two hundred and fifty five characters: ' + 'Longwordwithoutaspace' * 3 + ' and many shorter words '
                'after it so the message wraps at its spaces as well as inside the one long word, as WoW wraps them, '
                'never cut off at the end of the row ok ok ok ok ok ok ok ok ok')
        text = (text + ' ' + 'y' * 255)[:254] + 'k'           # (no space at its end: a line is sent trimmed)
        assert len(text.encode()) == 255
        a.key('Enter')
        a.advance(4)
        type_long(a, text + 'z')
        a.advance(4)
        v = chat_now(a)['value']
        row('the made-up lobby, typing 256', 'the 256th refused', f'{len(v.encode())} bytes', v == text)
        a.key('Enter')
        c, _ = sees(a, 'two hundred and fifty five characters', 120)
        item = [n for n in c['items'] if 'two hundred and fifty five characters' in str(n.get('value'))]
        r = item[0]['rect'] if item else [0, 0, 0, 0]
        whole = bool(item) and item[0].get('value') == text
        inside = bool(item) and r[0] >= z[0] - 0.002 and r[2] <= z[2] + 0.002
        row('255 sent and taken back', 'whole, wrapped inside the box', f'whole {whole}; rect {r} zone {z}', whole and inside)
        a.shot('made-up-255')
    table(ROWS)
