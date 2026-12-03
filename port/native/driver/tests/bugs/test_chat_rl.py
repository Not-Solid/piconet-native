"""The chat's "rl" style (PICONET_CHAT_STYLE=rl, menu.h menu_chat_style 3; the owner, 2026-12-02: "Rocket League's example
is probably best since their game is controller based. Just no quick chat messages for us yet"). Games on this PC's own
lobby server (chat_walk_lib: never play.piconet.live or a Fly stack), each with the run's own program and start words
(DRIVE_START_OPTS).
  CHAT_PORT=47900 port/native/driver/drive run port/native/driver/tests/bugs/test_chat_rl.py --exe STAGE

- test_rl_keyboard: T opens the line wherever the box shows (Global outside a lobby, Lobby in one), Y in Global; Enter
  never opens it and confirms on the page as in 0.7.3; Enter sends, Esc cancels, and after either the page has the keys
  at once; Tab changes the channel while typing; the menus' other letters act nowhere the box shows; the lines faded at
  rest come back when the line opens; the hints show Enter for confirm and T for Chat.
- test_rl_pad: a pad's Z (RB) opens the line with its keyboard at once; the keyboard has no quick lines; Start sends and
  the page has the pad at once; B steps back to the box's lines, B again the page.
- test_rl_race: in a lobby's race T opens the line (Lobby), Y (Global), Enter does nothing, Enter sends, Esc cancels."""
import os

from chat_walk_lib import Log, chat_now, editing, say, sees, server, start, talk, to_lobby, until, wait_server

RL = {'PICONET_CHAT_STYLE': 'rl'}
LETTERS = ('W', 'A', 'S', 'D', 'Q', 'E', 'X', 'Z', 'C', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'Backspace')


def snapshot(g):
    c = chat_now(g)
    ready = c['by'].get('lobby/ready') or {}
    return (c['page'], tuple(c['page_focus']), 'checked' in (ready.get('is') or []), c['open'], editing(c), c['loading'])


def channel(c):
    n = c['by'].get('chat/channel') or c['by'].get('race/chat/channel') or {}
    return str(n.get('value') or '')


def letters_do_nothing(g, where):
    g.wait(still=10)
    before = snapshot(g)
    for k in LETTERS:
        g.key(k)
        g.advance(4)
        assert snapshot(g) == before, f'{where}: the letter {k} changed {before} into {snapshot(g)}'


def opens(g, key, where, want_channel):
    g.key(key)
    g.advance(6)
    c = chat_now(g)
    assert editing(c), f'{key} on {where} opened no line: {c["page"]} {c["is"]}'
    assert channel(c) == want_channel, f'{key} on {where}: the channel is {channel(c)!r}, not {want_channel}'
    return c


def test_rl_keyboard():
    with server() as srv:
        wait_server(srv)
        with start('rl-a', 'KESTREL', env=RL) as a, start('rl-b', 'MARLIN') as b:
            to_lobby(b)
            a.wait(page='main', frames=1800)
            a.mouse.move(0.5, 0.5)
            letters_do_nothing(a, 'main')
            for page, way in (('main', None), ('online', 'main/online'), ('quick', 'online/quick_play')):
                if way:
                    a.find(id=way).click()
                    a.wait(page=page, frames=1200)
                    a.wait(still=10)
                opens(a, 'T', page, 'GLOBAL')             # (no lobby: Global, the one channel there)
                a.shot(f'rl-{page}-t')
                a.key('Escape')
                a.advance(6)
                c = chat_now(a)
                assert c['page'] == page and not editing(c) and not c['focused'], f'Esc on {page}: {c["page"]} {c["is"]}'
            a.key('Escape')
            a.wait(page='online')
            a.key('Escape')
            a.wait(page='main')
            a.wait(still=10)
            L = Log(a)
            a.key('Enter')                                # Enter confirms as in 0.7.3: the focused row's page
            c, moved = until(a, lambda c: c['page'] not in (None, 'main') or editing(c), 600)
            say('Enter on main: ' + ' / '.join(L.new(('menu: page', 'menu chat'))))
            assert moved and not editing(c), f'Enter on main: page {c["page"]}, line {c["is"]}'
            a.key('Escape')
            a.wait(page='main', frames=600)
            a.find(id='main/online').click()
            a.wait(page='online')
            a.find(id='online/quick_play').click()
            a.wait(page='quick')
            a.wait(node={'id': 'quick/hero/join'}, frames=1200)
            a.find(id='quick/hints/a').click()
            a.wait(page='lobby', frames=1200)
            a.wait(node={'id': 'lobby/ready'})
            a.mouse.move(0.5, 0.5)
            letters_do_nothing(a, 'lobby')
            # the fade, and the lines back when the line opens
            talk(b, 'first from marlin')
            c, ok = sees(a, 'first from marlin', 300)
            assert ok, c['lines']
            a.shot('rl-lobby-line-came')
            c, gone = until(a, lambda c: not any('first from marlin' in w for w in c['lines']), 60 * 16)
            a.shot('rl-lobby-faded')
            assert gone, f'the line never faded: {c["lines"]}'
            c = opens(a, 'T', 'the lobby', 'LOBBY')
            a.advance(20)
            c = chat_now(a)
            a.shot('rl-lobby-t-lines-back')
            assert any('first from marlin' in w for w in c['lines']), f'the lines did not come back: {c["lines"]}'
            # Enter sends, the keys go back at once
            a.text('rl lobby words')
            a.key('Enter')
            _, ok = sees(b, 'rl lobby words', 240)
            assert ok, 'B never got the line'
            a.advance(6)
            c = chat_now(a)
            assert not editing(c) and not c['focused'], f'after the send the page has the keys: {c["is"]} focused {c["focused"]}'
            before = snapshot(a)
            a.key('Down')
            a.advance(6)
            if snapshot(a)[1] == before[1]:
                a.key('Up')
                a.advance(6)
            assert snapshot(a)[1] != before[1], f'the arrows moved nothing after the send: {before}'
            # Y: Global; Tab changes the channel while typing
            opens(a, 'Y', 'the lobby', 'GLOBAL')
            a.key('Tab')
            a.advance(4)
            assert channel(chat_now(a)) == 'LOBBY', channel(chat_now(a))
            a.key('Tab')
            a.advance(4)
            assert channel(chat_now(a)) == 'GLOBAL', channel(chat_now(a))
            a.text('rl global words')
            a.shot('rl-lobby-y-global')
            a.key('Enter')
            _, ok = sees(b, 'rl global words', 240)
            assert ok, 'B never got the Global line'
            # Esc cancels: closed, the page has the keys
            opens(a, 'T', 'the lobby', 'LOBBY')
            a.text('never sent')
            a.key('Escape')
            a.advance(6)
            c = chat_now(a)
            assert not editing(c) and not c['focused'] and c['page'] == 'lobby', f'Esc: {c["page"]} {c["is"]}'
            # Enter with the line closed: never the line
            a.key('Enter')
            a.advance(10)
            assert not editing(chat_now(a)), 'Enter opened the line'
            a.wait(still=10)
            hints = {n['id']: n for n in a.tree().nodes if str(n.get('id')).startswith('lobby/hints/')}
            say('hints: ' + ', '.join(f"{k}={n.get('label')}:{n.get('value')}" for k, n in hints.items()))
            assert hints['lobby/hints/a'].get('value') == 'keyboard_enter', hints.get('lobby/hints/a')
            chat = [n for n in hints.values() if n.get('label') == 'Chat']
            assert chat and chat[0].get('value') == 'keyboard_t', chat
            a.shot('rl-lobby-hints')


def test_rl_pad():
    with server() as srv:
        wait_server(srv)
        with start('rl-a', 'KESTREL', env=RL) as a, start('rl-b', 'MARLIN') as b:
            to_lobby(b)
            p = a.pad()
            p.plug('xbox')
            to_lobby(a)
            a.wait(still=20)
            p.press('rb')                                 # Z: the line and its keyboard at once
            a.advance(20)
            c = chat_now(a)
            a.shot('rl-pad-rb')
            keys = [n for n in a.tree().nodes if str(n.get('id')).startswith('chat/keyboard/')]
            assert editing(c) and keys, f'RB opened no line with a keyboard: {c["is"]}, {len(keys)} keys'
            quick = [n.get('label') for n in keys if str(n.get('id')).startswith('chat/keyboard/k0_') or
                     n.get('label') in ('gg', 'gl', 'nice', 'one more')]
            assert not quick, f'quick lines on the keyboard: {quick}'
            p.press('a')                                  # the focused key: a letter
            a.advance(6)
            typed = chat_now(a)['value']
            assert typed, 'A typed nothing'
            p.press('start')
            a.advance(20)
            _, ok = until(b, lambda c: any(typed in w for w in c['lines']), 240)
            assert ok, f'B never got {typed!r}'
            c = chat_now(a)
            a.shot('rl-pad-sent')
            assert not editing(c) and not c['focused'], f'after the send the page has the pad: {c["is"]} focused {c["focused"]}'
            p.press('rb')
            a.advance(10)
            assert editing(chat_now(a))
            p.press('b')                                  # B: back to the box's lines
            a.advance(10)
            c = chat_now(a)
            assert not editing(c) and c['focused'], f'B from the keyboard: {c["is"]} focused {c["focused"]}'
            a.shot('rl-pad-b-lines')
            p.press('b')
            a.advance(10)
            assert not chat_now(a)['focused'], 'B again left the box focused'


def test_rl_race():
    os.environ['LOBBY_SERVER_EXTRA'] = '--start-countdown 3 --allow-ai-inputs'
    with server(voting_minimum=2, choose_seconds=15) as srv:
        wait_server(srv)
        st = {'raceChat': 'all'}
        with start('rl-a', 'KESTREL', env=RL, settings=st) as a, start('rl-b', 'MARLIN', settings=st) as b:
            to_lobby(a)
            to_lobby(b)
            b.pad().press('a')
            c, ok = until(a, lambda c: c['loading'] or c['kind'] != 'menu', 60 * 60, step=8)
            assert ok, 'no race came'
            b.pad().press('a')
            c, ok = until(a, lambda c: c['kind'] != 'menu' and not c['loading'], 60 * 30, step=4)
            assert ok, 'the race never showed'
            a.advance(30)
            a.key('Enter')                                # Enter: nothing (never the line)
            a.advance(10)
            c = chat_now(a)
            a.shot('rl-race-enter')
            assert not editing(c), f'Enter opened the race line: {c["where"]} {c["is"]}'
            c = opens(a, 'T', 'the race', 'LOBBY')
            assert c['where'] == 'race', c['where']
            a.text('race words')
            a.shot('rl-race-t')
            a.key('Enter')
            _, ok = sees(b, 'race words', 60 * 8)
            assert ok, 'B never got the race line'
            assert not editing(chat_now(a)), 'the line stayed open after the send'
            opens(a, 'Y', 'the race', 'GLOBAL')
            a.shot('rl-race-y')
            a.key('Escape')
            a.advance(6)
            assert not editing(chat_now(a)), 'Esc left the race line open'
