"""test_idle_threads.py's measure in the lobby and in an online race with rollbacks: a test server of this PC's (as
tests/tree/test_lobby.py's, its relay clock at IDLE_CLOCKRATE 0.96 as hold-gate.sh's), the game joins its Quick Play
lobby as a player does, the lobby is measured, then IDLE_BOTS (29) bots fill it and vote, and the race is measured once it runs (the game's seat
not driven: a player's start takes no launch file, so no debug.testLagMs; the lag's rollbacks are measured on Linux,
app/tools's threadcpu-linux.py beside a hold-gate.sh-like race). Never play.piconet.live: the server is this PC's.
  IDLE_OUT=DIR IDLE_EXE=EXE port/native/driver/drive run port/native/driver/tests/perf/test_idle_online.py --exe EXE"""
import hashlib
import os
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_idle_threads import OUT, env, sample  # noqa: E402,F401

from piconet_driver import expect  # noqa: E402

from piconet_driver.lobby import BOTS, PACK, SERVER, SERVICE  # noqa: E402,F401  (the one place: TREE_SERVICE)
PORT = int(os.environ.get('IDLE_PORT', '47972'))
ADDRESS = f'ws://127.0.0.1:{PORT}/ws'
CLOCKRATE = os.environ.get('IDLE_CLOCKRATE', '0.96')
NBOTS = int(os.environ.get('IDLE_BOTS', '29'))
START = {'args': ['--lobby', ADDRESS], 'env': env}


class Proc:
    """a dotnet process of this test, ended by its own handle, never by name"""

    def __init__(self, args, name):
        self.dir = tempfile.mkdtemp(prefix=f'idle-{name}-')
        self.log = open(os.path.join(self.dir, f'{name}.log'), 'w')
        self.p = subprocess.Popen(['dotnet'] + args, cwd=self.dir, stdout=self.log, stderr=subprocess.STDOUT,
                                  stdin=subprocess.DEVNULL)

    def end(self):
        if self.p.poll() is None:
            self.p.terminate()
            try:
                self.p.wait(10)
            except subprocess.TimeoutExpired:
                self.p.kill()
                self.p.wait(5)
        self.log.close()

    def tail(self):
        with open(self.log.name, encoding='utf-8', errors='replace') as f:
            return ''.join(f.readlines()[-20:])


def build_of(exe):
    """the build the game says to the server (net_lobby.cpp OwnBuild: its program file's SHA-1, three times)"""
    with open(exe, 'rb') as f:
        h = hashlib.sha1(f.read()).hexdigest()
    return f'{h}/{h}/{h}'


def test_lobby_and_online_race(game):
    server = Proc([SERVER, '--name', 'idle-threads', '--control-port', str(PORT), '--relay-port', str(PORT + 1),
                   '--no-announce', '--laps', '2', '--course', '1', '--vote-seconds', '5', '--choose-seconds', '5',
                   '--allow-ai-inputs', '--clock-rate', CLOCKRATE], 'server')
    bots = None
    try:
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
        game.wait(still=60)
        sample(game, 'lobby')
        game.find(id='lobby/ready').press()   # (a seat not ready watches the race)
        game.wait(still=10)
        args = [BOTS, '--server', ADDRESS, '--count', str(NBOTS), '--line', '0.7', '--start-voters', str(NBOTS),
                '--expect', str(NBOTS + 1), '--no-checksums', '--frames', '9000', '--timeout', '160', '--ai',
                '--clock-rate', CLOCKRATE]
        if os.environ.get('IDLE_EXE'):   # (the program the run's --exe names: the bots say the same build)
            args += ['--build', build_of(os.path.expanduser(os.environ['IDLE_EXE']))]
        bots = Proc(args, 'bots')
        try:
            game.wait(state=[('race.online', '==', True), ('scene.loading', '==', False)], frames=60 * 75)
        except Exception as e:
            raise AssertionError(f'{e}\nthe bots said:\n{bots.tail()}\nthe server said:\n{server.tail()}')
        game.advance(60 * 8)   # (past the countdown)
        sample(game, 'online_race')
        with open(os.path.join(OUT, 'online-server.log'), 'w') as f:
            f.write(server.tail())
    finally:
        if bots:
            bots.end()
        server.end()
