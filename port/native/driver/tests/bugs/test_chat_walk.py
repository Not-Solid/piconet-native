"""The chat walked as a player who knows WoW's or FF14's chat and nothing about ours (chat-0731; the owner, 2026-12-02: "I
still feel the chat window is just hard to interact with and it shouldn't be"). Two games on this PC's own lobby
server: the player (A) and a talker (B). Each job (a) notice and read a new line, (b) read back, (c) a line to the
lobby, (d) to global, (e) the channel changed, (f) a particular player answered, (g) the box out of the way and back,
(h) the menu's keys and the chat's kept apart: tried first as such a player would, then the way that works; every
action counted, the outcome read from the tree and the log, a picture at each step that shows it.
  CHAT_PORT=47900 port/native/driver/drive run port/native/driver/tests/bugs/test_chat_walk.py --exe STAGE
CHAT_WALK_ENV='{"PICONET_CHAT_STYLE":"..."}' (enter, still, rl) starts the player's game with an alternative's start word.
A walk prints its JOBS table; it fails only when a game or the server breaks (the table is the finding)."""
from chat_walk_lib import (Jobs, Log, brief, chat_now, editing, player_env, say, sees, server, start, talk, to_lobby,
                           until, wait_server)


def centre(n):
    r = n['rect']
    return (r[0] + r[2]) / 2, (r[1] + r[3]) / 2


def test_lobby_keyboard_and_mouse():
    J = Jobs()
    with server() as srv:
        wait_server(srv)
        with start('walk-a', 'KESTREL', env=player_env()) as a, start('walk-b', 'MARLIN') as b:
            to_lobby(a)
            to_lobby(b)
            a.wait(still=20)
            a.shot('01-lobby-before')
            # (a) notice and read: a line comes
            talk(b, 'anyone up for a race')
            c, ok = sees(a, 'anyone up for a race', 300)
            a.shot('02-line-came')
            J.add('a notice', 'none', [], f'the tile shows at once: {brief(c)}', ok)
            a.advance(60 * 12)
            c = chat_now(a)
            a.shot('03-twelve-seconds-later')
            J.add('a notice (12 s later)', 'none', [], f'{len(c["lines"])} lines drawn: {brief(c)}', True)
            # the pointer where the tile was: anything to take?
            a.mouse.move(0.86, 0.85)
            a.advance(20)
            c = chat_now(a)
            a.shot('04-pointer-where-the-tile-was')
            J.add('b read back (mouse, after the fade)', 'mouse', ['move to the corner'],
                  f'{"the column opens" if c["open"] else "nothing there"}: {brief(c)}', c['open'])
            a.mouse.move(0.40, 0.50)
            a.advance(10)
            # (c) the WoW way: Enter, the words, Enter
            L = Log(a)
            a.key('Enter')
            a.advance(10)
            c1 = chat_now(a)
            l1 = L.new()
            a.shot('05-enter-pressed')
            a.text('hello all')
            a.advance(10)
            c2 = chat_now(a)
            l2 = L.new()
            a.shot('06-words-typed')
            a.key('Enter')
            a.advance(20)
            l3 = L.new()
            _, ok = sees(b, 'hello all', 120)
            J.add('c to the lobby, the WoW way', 'keyboard', ['Enter', 'type', 'Enter'],
                  f'after Enter: {brief(c1)} log {l1}; after the words: {brief(c2)} log {l2}; after Enter: log {l3}; '
                  f'B {"got" if ok else "did NOT get"} it', ok)
            a.wait(still=30)
            # (the lobby's state back as it was: the vote / ready toggled by Enter is said by the log above)
            # (c) the way that works: Tab, Enter, the words, Enter
            L = Log(a)
            acts = ['Tab']
            a.key('Tab')
            a.advance(10)
            a.shot('07-tab-focused')
            c1 = chat_now(a)
            a.key('Enter')
            acts.append('Enter')
            a.advance(6)
            a.shot('08-enter-typing')
            a.text('second try')
            acts.append('type')
            a.key('Enter')
            acts.append('Enter')
            a.advance(20)
            _, ok = sees(b, 'second try', 120)
            c2 = chat_now(a)
            a.shot('09-after-send')
            J.add('c to the lobby, the hinted way', 'keyboard', acts,
                  f'after Tab: {brief(c1)}; after the send: {brief(c2)}; log {L.new()}', ok)
            # (h) after the send: does the menu have its keys?
            L = Log(a)
            a.key('Down')
            a.advance(10)
            c3 = chat_now(a)
            J.add('h the menu after a send', 'keyboard', ['Down'],
                  f'{brief(c3)}; log {L.new()}', not c3['focused'])
            a.key('Escape')
            a.advance(10)
            c4 = chat_now(a)
            J.add('h Esc after a send', 'keyboard', ['Esc'], f'{brief(c4)}; log {L.new()}', not c4['focused'])
            a.key('Escape')
            a.advance(30)
            c5 = chat_now(a)
            a.shot('10-second-esc')
            J.add('h a second Esc', 'keyboard', ['Esc'], f'{brief(c5)}; log {L.new()}', c5['page'] == 'lobby')
            if c5['page'] != 'lobby':
                a.wait(page='quick', frames=600)
                a.find(id='quick/hero/join').press()
                a.wait(page='lobby', frames=1200)
            # (d)(e) global: /g
            L = Log(a)
            a.key('Tab')
            a.key('Enter')
            a.text('/g hello world')
            a.advance(6)
            a.shot('11-slash-g')
            a.key('Enter')
            _, ok = sees(b, 'hello world', 120)
            J.add('d to global by /g', 'keyboard', ['Tab', 'Enter', 'type /g', 'Enter'], f'log {L.new()}', ok)
            a.key('Escape')
            a.advance(6)
            # (e) the channel by a click on the plate (the mouse player): the column must be open first
            c = chat_now(a)
            plate = c['by'].get('chat/channel')
            J.add('e channel by the plate (mouse), box at rest', 'mouse', [],
                  f'the plate {"is there" if plate and plate.get("rect") else "is not drawn"}: {brief(c)}',
                  bool(plate and plate.get('rect')))
            # (f) answer a player by the mouse: a fresh line, its name clicked, Reply
            talk(b, 'gg everyone')
            c, ok = sees(a, 'gg everyone', 300)
            items = [n for n in c['items'] if 'gg everyone' in str(n.get('value'))]
            acts = []
            if items:
                x, y = centre(items[0])
                a.mouse.move(x, y)
                acts.append('move over the tile')
                a.advance(20)
                a.shot('12-pointer-on-tile')
                c = chat_now(a)
                items = [n for n in c['items'] if 'gg everyone' in str(n.get('value'))]
                r = items[0]['rect'] if items else None
                if r:
                    a.mouse.click(r[0] + 0.02, r[1] + 0.012)
                    acts.append('click the name')
                    a.advance(15)
                    a.shot('13-name-menu')
                    t = a.tree()
                    reply = [n for n in t.nodes if 'Reply' in str(n.get('label'))]
                    say('the name menu: ' + ', '.join(f"{n.get('id')}:{n.get('label')}" for n in t.nodes
                                                     if str(n.get('id')).startswith('chat') and n.get('role') != 'item'))
                    if reply:
                        a.find(id=reply[0]['id']).click()
                    else:
                        x0 = r[0] - 0.12
                        a.mouse.click(x0, r[1] + 0.06)
                    acts.append('click Reply')
                    a.advance(10)
                    c = chat_now(a)
                    a.shot('14-reply-typed')
                    a.text('me')
                    acts += ['type', 'Enter']
                    a.key('Enter')
                    _, ok = sees(b, 'me', 120)
                    J.add('f answer MARLIN (mouse)', 'mouse+keyboard', acts, f'field after Reply: {brief(c)}', ok)
            else:
                J.add('f answer MARLIN (mouse)', 'mouse', acts, 'the line never showed', False)
            # (h) a click on the page while the line is open
            L = Log(a)
            a.key('Tab')
            a.key('Enter')
            a.text('half typed')
            a.advance(4)
            ready = chat_now(a)['by'].get('lobby/ready')
            if ready and ready.get('rect'):
                a.find(id='lobby/ready').click()
                a.advance(20)
                c = chat_now(a)
                a.shot('15-click-page-while-typing')
                J.add('h a click on READY while the line is open', 'mouse', ['click READY'],
                      f'{brief(c)}; ready {a.tree().nodes and [n.get("is") for n in a.tree().nodes if n.get("id") == "lobby/ready"]}; log {L.new()}',
                      not editing(c))
            a.key('Escape')
            a.key('Escape')
            # (b) read back: six lines from B, then the wheel over the column
            for i in range(6):
                talk(b, f'line {i + 1} of six')
                b.advance(70)
            c, ok = sees(a, 'line 6 of six', 400)
            a.shot('16-six-lines')
            it = [n for n in c['items'] if 'line 6' in str(n.get('value'))]
            if it:
                a.mouse.move(*centre(it[0]))
                a.advance(20)
                a.mouse.wheel(3)
                a.advance(20)
                c = chat_now(a)
                a.shot('17-wheel-back')
                J.add('b read back (mouse, while tiles show)', 'mouse', ['move over a tile', 'wheel x3'],
                      f'{brief(c)}; first line drawn: {c["lines"][-1:] if c["lines"] else "-"}', c['open'])
            # (g) fold and back
            c = chat_now(a)
            fold = c['by'].get('chat/fold')
            if fold and fold.get('rect'):
                a.find(id='chat/fold').click()
                a.advance(20)
                a.mouse.move(0.4, 0.5)
                a.advance(20)
                a.shot('18-folded')
                talk(b, 'while folded')
                a.advance(60)
                a.shot('19-folded-dot')
                J.add('g fold (mouse)', 'mouse', ['move over a tile', 'click the fold button'], brief(chat_now(a)), True)
            J.table()
            say('A ' + brief(chat_now(a)))


def test_pages_and_pad():
    """the main page and the pages the box does not show on (Options), a WoW player's Enter there; then a pad alone in the
    lobby: Z (RB), the on-screen keyboard, a line sent, a player answered"""
    J = Jobs()
    with server() as srv:
        wait_server(srv)
        with start('walk-a', 'KESTREL', env=player_env()) as a, start('walk-b', 'MARLIN') as b:
            to_lobby(b)
            a.wait(page='main', frames=1800)
            a.wait(still=20)
            talk(b, '/g hello from the lobby')
            c, ok = sees(a, 'hello from the lobby', 300)
            a.shot('20-main-global-line')
            J.add('a notice on the main page', 'none', [], brief(c), ok)
            L = Log(a)
            a.key('Enter')
            a.advance(30)
            c = chat_now(a)
            a.shot('21-main-enter')
            J.add('c the WoW Enter on the main page', 'keyboard', ['Enter'], f'{brief(c)}; log {L.new(("menu: page", "menu chat"))}',
                  c['page'] == 'main' and editing(c))
            if c['page'] != 'main':
                a.key('Escape')
                a.wait(page='main', frames=600)
            # Options: the box is not there
            a.find(id='main/options').press()
            a.wait(page='options')
            talk(b, '/g are you there')
            a.advance(90)
            c = chat_now(a)
            a.shot('22-options-line-came')
            J.add('a notice on Options', 'none', [], f'{"seen" if any("are you there" in w for w in c["lines"]) else "nothing shown"}: {brief(c)}',
                  any('are you there' in w for w in c['lines']))
            L = Log(a)
            a.key('Tab')
            a.advance(10)
            c = chat_now(a)
            J.add('c Tab on Options', 'keyboard', ['Tab'], f'{brief(c)}; log {L.new(("menu chat",))}', c['open'])
            a.key('Escape')
            a.wait(page='main', frames=600)
            a.advance(20)
            c = chat_now(a)
            a.shot('23-back-on-main')
            J.add('a the line from Options, back on the main page', 'keyboard', ['Esc'], brief(c),
                  any('are you there' in w for w in c['lines']))
            # the pad alone: to the lobby, then the chat
            p = a.pad()
            p.plug('xbox')
            a.find(id='main/online').press()
            a.wait(page='online')
            a.find(id='online/quick_play').press()
            a.wait(page='quick')
            a.wait(node={'id': 'quick/hero/join'}, frames=1200)
            a.find(id='quick/hero/join').press()
            a.wait(page='lobby', frames=1200)
            a.wait(still=20)
            L = Log(a)
            p.press('rb')
            a.advance(10)
            a.shot('24-pad-rb')
            c1 = chat_now(a)
            p.press('a')
            a.advance(20)
            a.shot('25-pad-keyboard')
            c2 = chat_now(a)
            t = a.tree()
            keys = [n for n in t.nodes if str(n.get('id')).startswith('keyboard/')]
            say(f'the on-screen keyboard: {len(keys)} keys; focused ' +
                ','.join(f"{n.get('id')}={n.get('label')}" for n in keys if 'focused' in (n.get('is') or [])))
            acts = ['RB', 'A']
            # one letter: the focused key, A
            p.press('a')
            acts.append('A (a letter)')
            a.advance(6)
            c3 = chat_now(a)
            p.press('start')
            acts.append('Start (send)')
            a.advance(20)
            _, ok = until(b, lambda c: any(c3['value'] and c3['value'] in w for w in c['lines']), 200)
            a.shot('26-pad-sent')
            J.add('c to the lobby by the pad', 'pad', acts,
                  f'after RB: {brief(c1)}; after A: {brief(c2)}; typed: {c3["value"]!r}; log {L.new(("menu chat",))}', ok)
            c = chat_now(a)
            L = Log(a)
            p.press('ddown')
            a.advance(10)
            J.add('h the pad after a send', 'pad', ['D-pad down'], f'{brief(chat_now(a))}; log {L.new(("menu chat", "lobby"))}',
                  not chat_now(a)['focused'])
            p.press('b')
            a.advance(10)
            # answer MARLIN by the pad: a new line, RB, up to it, X, A on Reply
            talk(b, 'pad people say hi')
            sees(a, 'pad people say hi', 300)
            L = Log(a)
            acts = []
            if not chat_now(a)['focused']:
                p.press('rb')
                acts.append('RB')
                a.advance(6)
            p.press('dup')
            acts.append('up')
            a.advance(6)
            a.shot('27-pad-line-chosen')
            p.press('x')
            acts.append('X')
            a.advance(10)
            a.shot('28-pad-name-menu')
            p.press('a')
            acts.append('A (Reply)')
            a.advance(20)
            c = chat_now(a)
            a.shot('29-pad-reply')
            J.add('f answer MARLIN by the pad', 'pad', acts, f'{brief(c)}; log {L.new(("menu chat",))}',
                  editing(c) and 'MARLIN' in c['value'])
            p.press('b')
            a.advance(6)
            p.press('b')
            J.table()


def test_jobs_side_by_side():
    """the eight jobs on keyboard and mouse, each done the way the style asks (CHAT_WALK_ENV's PICONET_CHAT_STYLE: none
    is today's), with a picture at each step named by its job; run once per style for the owner's side-by-side"""
    env = player_env()
    style = env.get('PICONET_CHAT_STYLE', '')
    J = Jobs()
    tag = style or 'today'
    with server() as srv:
        wait_server(srv)
        with start('jobs-a', 'KESTREL', env=env) as a, start('jobs-b', 'MARLIN') as b:
            to_lobby(a)
            to_lobby(b)
            a.mouse.move(0.45, 0.55)
            a.wait(still=20)

            def shot(name):
                a.shot(f'{tag}-{name}')

            def open_line():
                """the line opened the style's way: today Tab then Enter; a style Enter; rl T"""
                acts = []
                if not style:
                    a.key('Tab')
                    acts.append('Tab')
                    a.advance(4)
                key = 'T' if style == 'rl' else 'Enter'
                a.key(key)
                acts.append(key)
                a.advance(6)
                return acts

            # (a) a line comes, and 12 s later
            talk(b, 'anyone up for a race')
            c, ok = sees(a, 'anyone up for a race', 300)
            shot('a1-line-came')
            a.advance(60 * 12)
            c = chat_now(a)
            shot('a2-twelve-seconds-later')
            mark = c['by'].get('chat/mark')
            J.add('a notice, then 12 s', 'none', [], f'{len(c["lines"])} lines drawn; mark {"shown" if mark else "none"}', ok)
            # (b) read back with the mouse where the line was (the mark's place when there is one)
            m = chat_now(a)['by'].get('chat/mark')
            a.mouse.move(*((m['rect'][0] + m['rect'][2]) / 2, (m['rect'][1] + m['rect'][3]) / 2) if m else (0.92, 0.86))
            a.advance(20)
            a.mouse.wheel(2)
            a.advance(20)
            c = chat_now(a)
            shot('b1-wheel-where-the-line-was')
            J.add('b read back (mouse)', 'mouse', ['move to the corner', 'wheel'],
                  f'{"open" if c["open"] else "nothing"}: {len(c["lines"])} lines drawn', c['open'] and len(c['lines']) > 0)
            a.mouse.click(0.45, 0.55) if style == 'still' else a.mouse.move(0.45, 0.55)
            a.advance(20)
            # (h, c) the WoW way: Enter, the words (with the menu's letters), Enter
            L = Log(a)
            ready0 = 'checked' in ((chat_now(a)['by'].get('lobby/ready') or {}).get('is') or [])
            a.key('Enter')
            a.advance(6)
            shot('c1-enter')
            a.text('wasd gg')
            a.advance(6)
            shot('c2-typed')
            a.key('Enter')
            _, ok = sees(b, 'wasd gg', 180)
            c = chat_now(a)
            ready1 = 'checked' in ((c['by'].get('lobby/ready') or {}).get('is') or [])
            shot('c3-after-send')
            J.add('c to the lobby, the WoW way', 'keyboard', ['Enter', 'type', 'Enter'],
                  f'B got it: {ok}; READY changed: {ready0 != ready1}; after: {brief(c)}; log {L.new(("ready:", "menu chat:", "menu: page"))}', ok)
            # (c) the way that works
            acts = open_line()
            a.text('second line')
            a.key('Enter')
            acts += ['type', 'Enter']
            _, ok = sees(b, 'second line', 180)
            c = chat_now(a)
            if c['focused'] or editing(c):
                a.key('Escape')
                acts.append('Esc (the keys back to the page)')
                a.advance(6)
            J.add('c to the lobby, the working way', 'keyboard', acts, brief(chat_now(a)), ok)
            # (d) global, (e) the channel by /g
            if style == 'rl':                                 # (rl: Y opens the line in Global)
                a.key('Y')
                a.advance(6)
                acts = ['Y']
                a.text('hello world')
                acts.append('type')
            else:
                acts = open_line()
                a.text('/g hello world')
                acts.append('type /g ...')
            a.advance(4)
            shot('d1-slash-g')
            a.key('Enter')
            acts.append('Enter')
            _, ok = sees(b, 'hello world', 180)
            c = chat_now(a)
            if c['focused'] or editing(c):
                a.key('Escape')
                acts.append('Esc')
                a.advance(6)
            J.add('d to global (/g)', 'keyboard', acts, brief(chat_now(a)), ok)
            # (e) back to the lobby channel by a click on the plate
            acts = open_line()
            c = chat_now(a)
            plate = c['by'].get('chat/channel')
            if plate and plate.get('rect'):
                a.find(id='chat/channel').click()
                acts.append('click the plate')
                a.advance(10)
                shot('e1-channel-list')
                c = chat_now(a)
                J.add('e channel by the plate', 'mouse', acts, brief(c), True)
            a.key('Escape')
            a.advance(4)
            if chat_now(a)['focused']:
                a.key('Escape')
            a.advance(6)
            # (f) answer MARLIN: a fresh line, its name clicked, Reply
            talk(b, 'who is racing')
            c, ok = sees(a, 'who is racing', 300)
            acts = []
            it = [n for n in c['items'] if 'who is racing' in str(n.get('value'))]
            if it:
                r = it[0]['rect']
                a.mouse.move(r[0] + 0.02, r[1] + 0.012)       # (aimed at the name)
                acts.append('aim at the name')
                a.advance(2)
                shot('f1-aimed-at-the-name')
                a.advance(15)
                shot('f2-a-moment-later')
                c2 = chat_now(a)
                it2 = [n for n in c2['items'] if 'who is racing' in str(n.get('value'))]
                moved = bool(it2) and abs(it2[0]['rect'][0] - r[0]) > 0.01
                a.mouse.click(r[0] + 0.02, r[1] + 0.012)
                acts.append('click')
                a.advance(10)
                shot('f3-after-the-click')
                rep = a.all(id='chat/menu/reply').count
                if not rep:                                   # (the name moved away: aim again)
                    it2 = [n for n in chat_now(a)['items'] if 'who is racing' in str(n.get('value'))]
                    if it2:
                        r2 = it2[0]['rect']
                        if editing(chat_now(a)):
                            a.key('Escape')
                            acts.append('Esc (the click opened the line instead)')
                        a.mouse.click(r2[0] + 0.02, r2[1] + 0.012)
                        acts.append('aim again, click')
                        a.advance(10)
                if a.all(id='chat/menu/reply').count:
                    a.find(id='chat/menu/reply').click()
                    acts.append('click Reply')
                    a.advance(8)
                a.text('me')
                a.key('Enter')
                acts += ['type', 'Enter']
                _, ok = sees(b, 'me', 180)
                J.add('f answer MARLIN', 'mouse+keyboard', acts, f'the name moved under the pointer: {moved}', ok)
                if chat_now(a)['focused']:
                    a.key('Escape')
            # (g) out of the way and back; (h) a click on READY while typing
            acts = open_line()
            a.text('half typed')
            a.advance(4)
            L = Log(a)
            a.find(id='lobby/ready').click()
            acts.append('click READY')
            a.advance(20)
            c = chat_now(a)
            shot('h1-click-ready-while-typing')
            J.add('h a click on the page while typing', 'mouse', acts,
                  f'the line {"still open: the keys are the chat\\'s" if editing(c) else "closed, words kept"}; {L.new(("ready:",))}', not editing(c))
            if editing(c):
                a.key('Escape')
                a.advance(4)
            if chat_now(a)['focused']:
                a.key('Escape')
            a.advance(60 * 12)
            c = chat_now(a)
            shot('g1-at-rest')
            J.add('g out of the way', 'none', ['wait'], f'at rest: {len(c["lines"])} lines, mark {"shown" if c["by"].get("chat/mark") else "none"}', True)
            J.table()


def test_style_session():
    """a lobby session on keyboard and mouse with a style (CHAT_WALK_ENV, default enter): the vote and the machine choice
    by clicks alone, what the keys do there, the chat over the load, the race, the results; pictures at each"""
    from chat_walk_lib import admin, race_id
    env = player_env() or {'PICONET_CHAT_STYLE': 'enter'}
    tag = env.get('PICONET_CHAT_STYLE', 'today')
    J = Jobs()
    with server(voting_minimum=2, vote_seconds=12, choose_seconds=12) as srv:
        wait_server(srv)
        with start('sess-a', 'KESTREL', env=env, settings={'raceChat': 'all'}) as a, \
             start('sess-b', 'MARLIN', settings={'raceChat': 'all'}) as b:
            to_lobby(a)
            to_lobby(b)
            a.mouse.move(0.45, 0.55)

            def hit_nodes(prefix):
                return [n for n in a.tree().nodes if str(n.get('id')).startswith(prefix) and n.get('hit')]

            c, ok = until(a, lambda c: any(str(i).startswith('lobby/vote/') for i in c['by']), 60 * 25)
            a.shot(f'{tag}-v1-vote')
            cards = hit_nodes('lobby/vote/')
            hints = [(n['id'], n.get('label'), n.get('value'), bool(n.get('hit'))) for n in a.tree().nodes if '/hints/' in str(n.get('id'))]
            say(f'the vote: {len(cards)} cards take a click; hints {hints}')
            before = snapshot_vote = [n.get('is') for n in cards]
            L = Log(a)
            for k in ('Up', 'Down', 'Left', 'Right', 'Space', 'X'):
                a.key(k)
                a.advance(3)
            keys_log = L.new(('course vote', 'vote:'))
            if cards:
                a.find(id=cards[1 if len(cards) > 1 else 0]['id']).click()
                a.advance(10)
            voted = L.new(('course vote', 'vote:'))
            a.shot(f'{tag}-v2-voted-by-click')
            J.add('the vote by a click', 'mouse', ['click a card'], f'keys before: {keys_log}; the click: {voted}; cards were {before[:2]}', bool(voted))
            b.pad().press('a')
            c, ok = until(a, lambda c: any('/machines' in str(i) for i in c['by']) or c['loading'], 60 * 25)
            a.advance(20)
            a.shot(f'{tag}-m1-machine-choice')
            ms = hit_nodes('lobby/machines')
            say('the machine choice takes clicks on: ' + ', '.join(f"{n['id']}:{n.get('role')}:{n.get('label')}" for n in ms[:12]))
            hints = [(n['id'], n.get('label'), n.get('value'), bool(n.get('hit'))) for n in a.tree().nodes if '/hints/' in str(n.get('id'))]
            say(f'the machine choice hints {hints}')
            L = Log(a)
            pick = [n for n in ms if n.get('role') in ('slot', 'card', 'item')]
            if pick:
                a.find(id=pick[min(2, len(pick) - 1)]['id']).click()
                a.advance(10)
                a.shot(f'{tag}-m2-machine-clicked')
            done = [n for n in hit_nodes('lobby/') if n.get('role') == 'button' and str(n.get('label') or '').upper() in ('CHOOSE', 'DONE', 'READY', 'OK', 'RACE')]
            if done:
                a.find(id=done[0]['id']).click()
                a.advance(10)
            J.add('the machine choice by clicks', 'mouse', ['click a machine'] + (['click ' + str(done[0].get('label'))] if done else []),
                  f'log {L.new(("machine", "choice", "chose"))}', True)
            # the load and the race: Enter is the race's chat, as today
            c, ok = until(a, lambda c: c['loading'] or c['kind'] != 'menu', 60 * 25, step=4)
            a.shot(f'{tag}-l1-load')
            c, ok = until(a, lambda c: c['kind'] != 'menu' and not c['loading'], 60 * 25, step=4)
            a.advance(60 * 5)
            talk(b, 'good luck all')
            a.key('Enter')
            a.advance(6)
            a.text('you too')
            a.advance(4)
            a.shot(f'{tag}-r1-race-typing')
            a.key('Enter')
            _, ok = sees(b, 'you too', 360)
            J.add('a line in the race', 'keyboard', ['Enter', 'type', 'Enter'], brief(chat_now(a)), ok)
            admin('end-race', {'race': race_id()})
            c, _ = until(a, lambda c: c['kind'] == 'menu' and c['page'] == 'lobby' and not c['loading'], 60 * 30, step=8)
            a.advance(30)
            a.shot(f'{tag}-r2-back-in-the-lobby')
            a.key('Enter')
            a.advance(6)
            J.add('Enter back in the lobby', 'keyboard', ['Enter'], brief(chat_now(a)), editing(chat_now(a)))
            a.key('Escape')
            J.table()
