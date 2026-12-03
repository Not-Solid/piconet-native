"""The chat's keys and clicks (chat-0731): what was plainly broken, and the two styles a try can start with
(PICONET_CHAT_STYLE, menu.h menu_chat_style). Games on this PC's own lobby server (chat_walk_lib: never play.piconet.live
or a Fly stack), each with the run's own program and start words (DRIVE_START_OPTS).
  CHAT_PORT=47900 port/native/driver/drive run port/native/driver/tests/bugs/test_chat_keys.py --exe STAGE

Today's chat (no start word):
- test_name_menu_rows: a name's menu says its rows (chat/menu/reply ...), so a click on Reply is a click on Reply (before:
  no rows in the tree; a click by place landed on Hide emblems).
- test_refused_line_keeps_its_words: a line the server refuses (more than five in five seconds) comes back on the line,
  chosen, so Enter sends it again and typing replaces it (before: its words were gone).
"enter" (PICONET_CHAT_STYLE=enter; the owner, 2026-12-02: "Enter is used for other things than chat. Which probably
shouldn't be by default on KB"):
- test_enter_is_the_chats: wherever the box shows the keyboard's Enter opens the line and confirms nothing; Space
  confirms; after a send the page has the keys; the hints show Space for confirm and Enter for Chat.
"still" (PICONET_CHAT_STYLE=still):
- test_still_box: the mark stays at rest; the pointer over the box opens nothing; a click opens it; a click on the page
  closes it and does the page's act."""
from piconet_driver import expect

from chat_walk_lib import Log, chat_now, editing, say, sees, server, start, talk, to_lobby, until, wait_server


def is_(g, id):
    return set(g.find(id=id).node().get('is') or [])


def test_name_menu_rows():
    with server() as srv:
        wait_server(srv)
        with start('keys-a', 'KESTREL') as a, start('keys-b', 'MARLIN') as b:
            to_lobby(a)
            to_lobby(b)
            talk(b, 'reply to me')
            c, ok = sees(a, 'reply to me', 300)
            assert ok, 'the line never came: ' + str(c['lines'])
            item = [n for n in c['items'] if 'reply to me' in str(n.get('value'))][0]
            r = item['rect']
            a.mouse.move((r[0] + r[2]) / 2, (r[1] + r[3]) / 2)  # (over the tile: the column opens and the tiles move;
            a.advance(20)                                     #  the walk's finding: aim, then aim again)
            item = [n for n in chat_now(a)['items'] if 'reply to me' in str(n.get('value'))][0]
            r = item['rect']
            a.mouse.click(r[0] + 0.02, r[1] + 0.012)          # (the name: the tile's top left)
            reply = a.find(id='chat/menu/reply')
            expect(reply).visible()
            assert reply.node().get('label') == 'Reply', reply.node()
            reply.click()
            expect(a.find(id='chat/field')).value('@MARLIN ')
            assert editing(chat_now(a))


def test_refused_line_keeps_its_words():
    with server() as srv:
        wait_server(srv)
        with start('keys-a', 'KESTREL') as a:
            to_lobby(a)
            a.key('Tab')
            a.key('Enter')
            L = Log(a)
            for i in range(10):                               # (the server: 5 lines in 5 s at most; a burst of ten)
                a.text(f'fast line {i + 1}', frames=1)
                a.key('Enter', frames=1)
                if i < 9:
                    a.key('Enter', frames=1)                  # (today's box goes back to its focus after a send: open again)
            a.advance(120)
            said = L.new(('menu chat', 'chat'))
            say('the burst: ' + ' / '.join(said))
            lines = chat_now(a)['lines']
            refused = [i + 1 for i in range(10) if not any(f'fast line {i + 1}' == w for w in lines)]
            assert refused, f'the server refused none: {lines}'
            if not editing(chat_now(a)):
                a.key('Enter')
                a.advance(4)
            v = a.find(id='chat/field').node().get('value')
            assert v == f'fast line {refused[-1]}', f'the line holds {v!r}; refused: {refused}'   # (the last, refused once closed)
            a.text('new words')                               # (the words given back are chosen: typing replaces them)
            expect(a.find(id='chat/field')).value('new words')


MOVE_KEYS = ('W', 'A', 'S', 'D', 'Up', 'Down', 'Left', 'Right', 'Q', 'E', 'X', 'Y', 'Z', 'Space', 'Backspace')


def snapshot(g):
    """what a key could change: the page, the page's focus, READY, the chat's state"""
    c = chat_now(g)
    ready = c['by'].get('lobby/ready') or {}
    return (c['page'], tuple(c['page_focus']), 'checked' in (ready.get('is') or []), c['open'], editing(c), c['loading'])


def keys_move_nothing(g, where):
    g.wait(still=10)
    before = snapshot(g)
    for k in MOVE_KEYS:
        g.key(k)
        g.advance(4)
        now = snapshot(g)
        assert now == before, f'{where}: the key {k} changed {before} into {now}'


def test_enter_is_the_chats():
    """PICONET_CHAT_STYLE=enter on keyboard and mouse: Enter opens the chat's line on every page the box shows and
    confirms nothing; no other key moves or acts on the main page, ONLINE, QUICK PLAY and the lobby but Esc; a click
    does every act; the hints show the click and the keys that still act; a line with the menu's letters types whole;
    a pad still moves"""
    with server() as srv:
        wait_server(srv)
        with start('keys-a', 'KESTREL', env={'PICONET_CHAT_STYLE': 'enter'}) as a:
            a.wait(page='main', frames=1800)
            a.mouse.move(0.5, 0.5)                            # (keyboard and mouse: the glyphs are theirs)
            keys_move_nothing(a, 'main')
            for page, way in (('main', None), ('online', 'main/online'), ('quick', 'online/quick_play')):
                if way:
                    a.find(id=way).click()                    # (the pointer's way in)
                    a.wait(page=page, frames=1200)
                    a.wait(still=10)
                a.key('Enter')
                a.advance(6)
                c = chat_now(a)
                assert c['page'] == page and editing(c), f'Enter on {page}: {c}'
                a.key('Escape')
                a.advance(6)
                c = chat_now(a)
                assert c['page'] == page and not editing(c), f'Esc on {page}: {c}'
            keys_move_nothing(a, 'quick')
            a.key('Escape')
            a.wait(page='online')
            keys_move_nothing(a, 'online')
            a.key('Escape')
            a.wait(page='main')
            a.find(id='main/options').click()                 # a click on a row: its page
            a.wait(page='options')
            a.key('Escape')
            a.wait(page='main')
            a.find(id='main/online').click()
            a.wait(page='online')
            a.find(id='online/quick_play').click()
            a.wait(page='quick')
            a.wait(node={'id': 'quick/hero/join'}, frames=1200)
            a.find(id='quick/hints/a').click()                # JOIN by its hint's click
            a.wait(page='lobby', frames=1200)
            a.wait(node={'id': 'lobby/ready'})
            a.mouse.move(0.5, 0.5)
            keys_move_nothing(a, 'lobby')
            ready = 'checked' in is_(a, 'lobby/ready')
            a.key('Enter')
            a.advance(6)
            assert editing(chat_now(a)), chat_now(a)
            assert ('checked' in is_(a, 'lobby/ready')) == ready, 'Enter pressed READY'
            words = 'wasd qe xyz go'
            typed_from = snapshot(a)[:3]
            a.text(words)
            a.advance(4)
            assert chat_now(a)['value'] == words, chat_now(a)
            assert snapshot(a)[:3] == typed_from, f'typing moved the page: {typed_from} -> {snapshot(a)[:3]}'
            a.key('Enter')
            c, ok = sees(a, words, 240)
            assert ok, c
            assert not editing(c) and not c['focused'], f'after the send the page has the keys: {c}'
            assert ('checked' in is_(a, 'lobby/ready')) == ready, 'the line moved READY'
            a.find(id='lobby/ready').click()                  # READY by a click
            a.advance(20)
            assert ('checked' in is_(a, 'lobby/ready')) != ready, 'a click did not press READY'
            a.wait(still=10)
            hints = {n['id']: n for n in a.tree().nodes if str(n.get('id')).startswith('lobby/hints/')}
            say('hints: ' + ', '.join(f"{k}={n.get('label')}:{n.get('value')}" for k, n in hints.items()))
            assert hints['lobby/hints/a'].get('value') == 'mouse_left', hints.get('lobby/hints/a')
            assert hints['lobby/hints/b'].get('value') == 'keyboard_escape', hints.get('lobby/hints/b')
            assert 'lobby/hints/lr' not in hints, 'a hint no key or click takes'
            chat = [n for n in hints.values() if n.get('label') == 'Chat']
            assert chat and chat[0].get('value') == 'keyboard_enter', chat
            a.shot('enter-style-lobby-hints')
            p = a.pad()                                       # a pad still moves: the D-pad to READY, A
            p.plug('xbox')
            a.find(id='lobby/ready').press()
            a.advance(20)
            assert ('checked' in is_(a, 'lobby/ready')) == ready, 'the pad\'s A did not press READY'
            hints = {n['id']: n for n in a.tree().nodes if str(n.get('id')).startswith('lobby/hints/')}
            assert hints['lobby/hints/a'].get('value') != 'mouse_left', hints.get('lobby/hints/a')
            a.key('Escape')                                   # Esc: Leave is a hold; a press leaves nothing
            a.advance(10)


def test_enter_arrows_keys():
    """PICONET_CHAT_STYLE=enter-arrows: the arrows and Space stay on the covered pages; the letters do not"""
    with server() as srv:
        wait_server(srv)
        with start('keys-a', 'KESTREL', env={'PICONET_CHAT_STYLE': 'enter-arrows'}) as a:
            a.wait(page='main', frames=1800)
            a.wait(still=20)
            before = snapshot(a)
            for k in ('W', 'A', 'S', 'D', 'Q', 'E', 'X', 'Z', 'Backspace'):
                a.key(k)
                a.advance(4)
                assert snapshot(a) == before, f'the key {k} acted'
            a.key('Down')
            a.advance(6)
            assert snapshot(a)[1] != before[1], 'Down moved nothing'
            a.key('Up')
            a.advance(6)
            a.key('Space')
            c, ok = until(a, lambda c: c['page'] not in (None, 'main'), 600)
            assert ok, f'Space confirmed nothing: {c}'


def test_still_box():
    with server() as srv:
        wait_server(srv)
        with start('keys-a', 'KESTREL', env={'PICONET_CHAT_STYLE': 'still'}) as a:
            to_lobby(a)
            a.wait(still=20)
            mark = a.find(id='chat/mark')
            expect(mark).visible()                            # (no line showing: the mark stays)
            r = mark.node()['rect']
            a.mouse.move((r[0] + r[2]) / 2, (r[1] + r[3]) / 2)
            a.advance(20)
            assert not chat_now(a)['open'], 'the pointer over the mark opened the box'
            mark.click()
            a.advance(20)
            assert chat_now(a)['open'], 'a click on the mark did not open the box'
            a.shot('still-opened')
            ready = 'checked' in is_(a, 'lobby/ready')
            a.find(id='lobby/ready').click()                  # a click away: the box closes, the click is READY's
            a.advance(20)
            c = chat_now(a)
            assert not c['open'], c
            assert ('checked' in is_(a, 'lobby/ready')) != ready, 'the click away did not reach READY'
            a.key('Enter')                                    # (still is enter too)
            a.advance(6)
            a.text('half')
            a.advance(4)
            a.find(id='lobby/ready').click()                  # typing: a click away closes the line, words kept
            a.advance(20)
            c = chat_now(a)
            assert not editing(c) and not c['open'], c
            a.key('Enter')
            a.advance(6)
            expect(a.find(id='chat/field')).value('half')
