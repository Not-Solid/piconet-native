"""The hint row's one-button hints take a click as the other pages' do: a click is the hint's button pressed (before:
menu_online.c mo_hint_row drew the lobby's, the chat box's and the watch column's hints with no hit region; a click did
nothing). On the lobby page: Chat unfolds chat as Tab does, A is A on the focused row (READY), Y the Garage. In the
chat box: Channel steps the channel, Back leaves the box, Type types. A two-button hint (L R Racer) takes no click.
Leave (B held) takes a press held as long as the pad's hold: test_lobby_leave_hold.py. On this PC's own test server
(piconet_driver/lobby.py), never a Fly stack.
  port/native/driver/drive run port/native/driver/tests/bugs/test_lobby_hint_click.py [--size 2560x1440] [--owner-data]"""
import os

from piconet_driver import expect
from piconet_driver.lobby import LocalServer, address

PORT = int(os.environ.get('BUGS_PORT', '47976'))
START = {'args': ['--lobby', address(PORT)]}


def lobby(game, server):
    """ONLINE > QUICK PLAY > JOIN: the lobby's page, standing"""
    game.wait(page='main')
    game.find(id='main/online').press()
    game.wait(page='online')
    game.find(id='online/quick_play').press()
    game.wait(page='quick')
    try:
        expect(game.find(id='quick/hero/join')).visible(frames=1200)
    except Exception as e:
        raise AssertionError(f'{e}\nthe server said:\n{server.tail()}')
    game.find(id='quick/hero/join').press()
    game.wait(page='lobby', frames=1200)
    game.wait(still=20)


def hints(game):
    """the hint row's buttons by their key (lobby/hints/KEY), as drawn now"""
    return {n['id'].rsplit('/', 1)[1]: n for n in game.all(role='button', under='lobby/hints').nodes()}


def test_lobby_chat_hint_clicked(game):
    linux = game.hello.get('platform') == 'linux'
    with LocalServer(PORT, name='driver-bugs', bridge=not linux) as server:
        lobby(game, server)
        hint = game.find(id='lobby/hints/social')
        assert hint.node().get('label') == 'Chat', hint.node()
        assert hint.node().get('hit'), f'the hint "Chat" has no hit region: {hint.node()}'
        hint.click()
        expect(game.find(id='chat/field')).visible(frames=120)
        expect(game.find(id='chat')).state('focused', frames=120)


def test_lobby_page_hints_clicked(game):
    """every one-button hint of the lobby's page has a region and is its button; the two-button one (L R) has none"""
    linux = game.hello.get('platform') == 'linux'
    with LocalServer(PORT, name='driver-bugs', bridge=not linux) as server:
        lobby(game, server)
        h = hints(game)
        print('the lobby page\'s hints:', {k: (n.get('label'), bool(n.get('hit'))) for k, n in h.items()})
        assert 'lr' in h and not h['lr'].get('hit'), h.get('lr')   # (two buttons: no click)
        for k in ('a', 'y', 'b', 'social'):
            assert k in h and h[k].get('hit'), f'the hint {k} has no hit region: {h.get(k)}'
        # A: A on the focused row, READY at the page's start (menu_lobby.c ml_update: READY when no racer is followed)
        expect(game.find(id='lobby/ready')).focused()
        was = 'checked' in (game.find(id='lobby/ready').node().get('is') or [])
        game.find(id='lobby/hints/a').click()
        game.wait(until={'node': {'id': 'lobby/ready'}, ('not' if was else 'is'): ['checked']}, frames=300)
        game.find(id='lobby/hints/a').click()                      # (and again: READY as it was)
        game.wait(until={'node': {'id': 'lobby/ready'}, ('is' if was else 'not'): ['checked']}, frames=300)
        # Y: the Garage, and its B back to the lobby
        game.find(id='lobby/hints/y').click()
        game.wait(page='garage', frames=600)
        game.find(id='garage/hints/b').click()
        game.wait(page='lobby', frames=900)


def test_chat_box_hints_clicked(game):
    """the chat box's hints while it has the focus: Channel steps the channel, Back lets the focus go (the box folds
    away), Type types"""
    linux = game.hello.get('platform') == 'linux'
    with LocalServer(PORT, name='driver-bugs', bridge=not linux) as server:
        lobby(game, server)
        game.key('Tab')                                            # (the box focused, as the pad's Z)
        expect(game.find(id='chat')).state('focused', frames=120)
        game.wait(still=10)
        h = hints(game)
        print('the chat box\'s hints:', {k: (n.get('label'), bool(n.get('hit'))) for k, n in h.items()})
        for k, n in h.items():
            assert n.get('hit'), f'the chat box\'s hint {k} has no hit region: {n}'
        channel = game.find(id='chat/channel').node().get('value')
        assert h['y'].get('label') == 'Channel', h['y']
        game.find(id='lobby/hints/y').click()                      # Channel: the other one
        expect(game.find(id='chat/channel')).value('GLOBAL' if channel == 'LOBBY' else 'LOBBY', frames=120)
        game.find(id='lobby/hints/b').click()                      # Back: the box lets the focus go
        game.wait(until={'any': [{'gone': {'id': 'chat'}}, {'node': {'id': 'chat'}, 'not': ['focused']}]}, frames=120)
        game.key('Tab')
        expect(game.find(id='chat')).state('focused', frames=120)
        game.wait(still=10)
        typ = [n for n in hints(game).values() if n.get('label') == 'Type']
        assert len(typ) == 1, hints(game)
        game.find(id=typ[0]['id']).click()                         # Type: the line takes the keys
        expect(game.find(id='chat/field')).state('editing', frames=120)
