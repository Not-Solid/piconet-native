"""THE SWEEP for the immediate forms' seed (render1 step 5, decision 19; lib/fzr/imm_seed.hpp): every screen a player reaches on
start, through the game driver (handbook/driver.md: the pad, the pointer and the tree; never the PC's own input), each game with
the keys the packet route met written (AURORA_FZR_IMM_SEED_OUT). After each game the key file
is copied to SWEEP_KEEP/sweep-NAME.bin; imm-seed-merge.py joins them into the seed.

Games (each from a fresh start, under three minutes):
  pages_*      the every-page walk of test_every_page.py (title, main, Options' tabs, Course & Music, Practice, Online,
               Create, Replays; the Garage with its rooms and stations)
  race         a Practice race started from the menu: the grid, the countdown, the race held on the accelerator, the
               pause menu, QUIT, the page after a race
  venue_N      the menu over the demo race on course N (--demo-course N), one course a venue
  classic      Classic (--original-game): its title, then START and A through what a player's first presses reach
  (render1-b5c, 2026-11-24: the screens b5f's games did not reach; a picture of each kept in the trace, shot-*.png)
  finish       a Practice race of the fewest laps the menu offers, driven by the game's AI (APP_RACE_AUTOPILOT=1, the
               held clock), FINISHED: the game's results, the page after; then REPLAYS > PRACTICE: its recording
               played with the replay bar
  rewind       a Practice race: a save (D-pad right), the C-stick's rewind held (its timeline and controls), A resumes,
               the pause menu, QUIT
  owner_garage the owner's data (a copy): the Garage's CUSTOM shelf, a custom machine of theirs chosen, the EMBLEM station
  owner_race   the owner's data (a copy): Practice with a custom machine of theirs, the grid and the race; then one of
               the owner's replays played with the bar
  NOT here (2026-11-24): split screen (no page of ours starts a race of two players: app_solo_ports is given one human
  everywhere; Classic's Versus is step 7's); Classic's results (its one race these presses reach, Grand Prix, is three
  laps: driven by APP_ORIG_CPU=1 under the held clock the game ran ~70 frames a second, so ~10,500 frames to the results
  do not fit the house's 3 minutes, and the driver's race facts say race.on False in Classic: nothing to wait on)
  (render1-b5q, 2026-11-24: ONLINE, each game with a test server of this PC's own that the game starts beside it; the
  section "ONLINE" below says how; never play.piconet.live or Fly)
  online_pages ONLINE, QUICK PLAY's list and hero card, CUSTOM LOBBIES' list, its CREATE face
  lobby_pages  QUICK PLAY > JOIN (a server where one player starts no match): the lobby, chat's sidebar with a line
               sent, the RULES page, the CPU racers' vote
  lobby_race   QUICK PLAY > JOIN with one voter enough: the courses' vote, the machine sheet, the race with 29 CPU
               racers driven by the game's AI, our parts over an online race, the results with the lobby's clock, the
               lobby again (SWEEP_LOBBY_COURSE=N: a fixed course, no vote)
  custom_lobby CUSTOM LOBBIES > CREATE: the lobby made, its page as its host's, its RULES, its host's EDIT RULES
  spectate     a stand-in (Online.Bots) races; the game JOINs that lobby and watches the race
  The online games need a piconet-service build (SWEEP_SERVICE; outside this repo): without one each fails at once,
  saying so, and starts no game.
  Each game is one command: the line below with -k NAME (test names: test_NAME...).

  SWEEP_EXE=BUILD SWEEP_RUNTIME=DIR SWEEP_AURDATA='D:\\...' SWEEP_OUT=/mnt/d/... SWEEP_KEEP=DIR DRIVE_GAME_LOCK=FILE \\
    port/native/driver/drive run port/native/app/tools/imm-seed-sweep/test_imm_seed_sweep.py [-k venue] --pictures fail
THE SEED REMADE (every game, then the merge; the seed's own keys are NOT carried, so a key no game meets any more goes):
  SWEEP_EXE=... SWEEP_AURDATA=... SWEEP_KEEP=K DRIVE_GAME_LOCK=... port/native/driver/drive run \
    port/native/app/tools/imm-seed-sweep/test_imm_seed_sweep.py          (or one game at a time: -k test_NAME)
  port/native/app/tools/imm-seed-merge.py port/native/render/backends/aurora/seed/fzr_imm_seed.bin K/sweep-*.bin
  then a start of the program with that seed beside it says "immediate forms not in the seed: 0 (after the lift: 0)".
  A key met only beside a CENSUS line ("an immediate draw with no packet") is a symptom, not a form: leave it out.
ONLINE (render1-b5q): SWEEP_SERVICE (a piconet-service checkout with Online.Server and Online.Bots built; default the
driver's tests' ~/projects/integ-061/piconet-service), SWEEP_STAT_PACK, SWEEP_SERVER_DIR (a SMALL folder the server starts
in and logs to), SWEEP_LOBBY_PORT (default 47980; each game its own port above it; a server ends by its own clock,
SWEEP_SERVER_SECONDS, default 200: a rerun within that time takes another SWEEP_LOBBY_PORT), SWEEP_GAME_BUILD /
SWEEP_GAME_LINE (the build and line the game names, the server's log says them; the stand-in names the same to share
its lobby). E.g.:
  SWEEP_EXE=... SWEEP_AURDATA=... SWEEP_KEEP=K SWEEP_SERVICE=S SWEEP_SERVER_DIR=D DRIVE_GAME_LOCK=... \
    port/native/driver/drive run port/native/app/tools/imm-seed-sweep/test_imm_seed_sweep.py -k test_lobby_race
SWEEP_RUNTIME: the renderer's DLLs to stage (the program's own aurora-present.dll and Dawn; the driver stages menu-dev's
otherwise). SWEEP_AURDATA: the Aurora cache the games use (--aurora-data; a warm one keeps the starts short)."""
import os
import shutil
import subprocess
import sys

import piconet_driver.start as st
from piconet_driver import expect
from piconet_driver.errors import WaitTimeout
from piconet_driver.game import Game

sys.path.insert(0, os.path.join(os.path.dirname(st.__file__), '..', 'tests', 'tree'))
import test_every_page as tep  # noqa: E402  (the walk's areas, as the page test walks them)

EXE = os.environ.get('SWEEP_EXE')
RUNTIME = os.environ.get('SWEEP_RUNTIME') or EXE
OUT = os.environ.get('SWEEP_OUT', '/mnt/d/FZero/render1-b5-runs/sweep')
KEEP = os.environ.get('SWEEP_KEEP', os.path.expanduser('~/projects/render1-b5-out/seed'))
TRACES = os.environ.get('SWEEP_TRACES', os.path.expanduser('~/projects/render1-b5-out/drive'))
LIVE = os.path.join(OUT, 'seed-live.bin')

# the run's program with this build's renderer (the driver's staging takes menu-dev's runtime unless told)
_program_for = st.program_for
st.program_for = lambda exe=None, aurora=None: _program_for(exe, aurora or RUNTIME)


def winpath(p):
    return subprocess.run(['wslpath', '-w', p], capture_output=True, text=True, check=True).stdout.strip()


def env():
    e = {'AURORA_FZR_IMM_SEED_OUT': winpath(LIVE), 'AURORA_PART_STATS': '1',
         'AURORA_MBLUR': '0', 'AURORA_TEST_SIZE': '2560x1440'}
    # (render1-b7b) SWEEP_PASS=NAME,NAME: those variables of this shell passed to every game too (a check's own word)
    e.update({k: os.environ[k] for k in os.environ.get('SWEEP_PASS', '').split(',') if k in os.environ})
    return e


def sweep(name, args, body, owner_data=False, env_more=None, settings=None, user_files=None):
    """one game: started, BODY(game), 60 frames more (the key file is written every 30), the keys kept, the game ended.
    OWNER_DATA: a throwaway copy of the owner's data (the driver's, in the game's own sandbox); ENV_MORE: variables added
    to env()'s; SETTINGS: settings.json members as a player who had set them"""
    os.makedirs(OUT, exist_ok=True)
    os.makedirs(KEEP, exist_ok=True)
    if os.path.exists(LIVE):
        os.remove(LIVE)    # (this sweep's own key file, rewritten by every game)
    extra = ['--aurora-data', os.environ['SWEEP_AURDATA']] if os.environ.get('SWEEP_AURDATA') else []
    genv = dict(env(), **(env_more or {}))
    # (render1-b7d, decision 41's count over the walk) SWEEP_PACED=1: the free clock (a player's pace: no held clock) and no
    # shots (a shot's readback is a present gap of its own; g.shot lets one frame pass and returns None);
    # SWEEP_SETTINGS=FILE.json: settings.json members under the test's own (High refresh 240 / 0, every advanced feature off)
    paced = os.environ.get('SWEEP_PACED') == '1'
    if paced:
        genv.pop('AURORA_TEST_LOCKSTEP', None)
    if os.environ.get('SWEEP_SETTINGS'):
        import json
        with open(os.environ['SWEEP_SETTINGS']) as f:
            settings = dict(json.load(f), **(settings or {}))
    g = Game.start(exe=EXE, name=f'sweep-{name}', trace=os.path.join(TRACES, name), pictures='fail',
                   env=genv, args=extra + list(args), owner_data=owner_data, settings=settings,
                   user_files=user_files)
    if paced:
        g.shot = lambda *a, **k: (g.advance(1), None)[1]
    ok = False
    try:
        body(g)
        g.advance(60)
        ok = True
    finally:
        if os.path.exists(LIVE):
            shutil.copyfile(LIVE, os.path.join(KEEP, f'sweep-{name}.bin'))
            print(f'sweep {name}: keys kept in {KEEP}/sweep-{name}.bin ({os.path.getsize(LIVE)} bytes)')
        else:
            print(f'sweep {name}: NO key file written')
        g.close(passed=ok)


def test_pages_title_options_music():
    sweep('pages_a', ['--title'], lambda g: tep.walk(g, tep.title_and_main, tep.options, tep.course_music))


def test_pages_practice_online_create_replays():
    sweep('pages_b', ['--title'], lambda g: tep.walk(g, tep.title_and_main, tep.practice, tep.online, tep.create,
                                                     tep.replays))


def test_pages_garage():
    sweep('pages_c', ['--title'], lambda g: tep.walk(g, tep.title_and_main, tep.progression_on, tep.garage))


def race(g):
    g.wait(page='main', frames=1800)
    g.find(id='main/practice').press()
    g.wait(page='practice')
    g.find(id='practice/settings/start').click()
    g.wait(frames=1800, until={'node': {'id': 'race/map'}})       # (the course's view, then the grid's countdown)
    g.wait(frames=900, until={'node': {'id': 'rewind/hints/cstick_left'}})   # (after GO)
    pad = g.pad()
    pad.hold('a')                                                  # (the accelerator: the race at speed, the burners)
    g.advance(600)
    pad.release()
    pad.press('start')
    g.wait(until={'node': {'id': 'pause/continue'}, 'is': ['focused']}, frames=300)
    g.advance(60)
    g.find(id='pause/quit').press()
    g.wait(state=('scene.kind', '==', 'menu'), frames=1800)
    g.wait(page='after', frames=900)
    g.advance(120)


def test_race_from_the_menu():
    sweep('race', [], race)


def demo(g):
    g.wait(page='main', frames=1800)
    g.advance(900)


# one course a venue (menu/menu_tvcam.c's course numbers); Lightning's Loop Cross (8) is the race test start's
VENUES = {1: 'mute_city', 5: 'aeropolis', 7: 'port_town', 8: 'lightning', 10: 'green_plant', 14: 'big_blue',
          15: 'fire_field', 16: 'casino_palace', 24: 'cosmo_terminal', 25: 'sand_ocean', 28: 'phantom_road',
          32: 'outer_space'}


def _venue(n):
    def t():
        sweep(f'venue_{n}_{VENUES[n]}', ['--demo-course', str(n)], demo)
    t.__name__ = f'test_venue_{n}_{VENUES[n]}'
    return t


for _n in VENUES:
    globals()[f'test_venue_{_n}_{VENUES[_n]}'] = _venue(_n)


def classic(g):
    """Classic has no tree of ours: the pad as a player's first presses, a picture at each stop (the trace says where)"""
    g.advance(900)
    g.shot('classic-title')
    pad = g.pad()
    pad.press('start', frames=4)
    g.advance(240)
    g.shot('classic-after-start')
    for i in range(8):
        pad.press('a', frames=4)
        g.advance(240)
        g.shot(f'classic-a{i + 1}')
    # (2026-11-24: the eighth A stands at Grand Prix's course intro, Mute City Twist Road) the race on the accelerator: its HUD
    pad.hold('a')
    g.advance(1200)
    g.shot('classic-race')
    pad.release()


def test_classic():
    sweep('classic', ['--original-game'], classic)


# --- render1-b5c (2026-11-24): the screens b5f's games did not reach

HELD = {'AURORA_TEST_LOCKSTEP': '1'}     # (the held clock: the game stands between the driver's moves)


def practice_page(g):
    g.wait(page='main', frames=1800)
    g.find(id='main/practice').press()
    g.wait(page='practice')


def after_go(g):
    g.wait(frames=1800, until={'node': {'id': 'race/map'}})
    g.wait(frames=900, until={'node': {'id': 'rewind/hints/cstick_left'}})   # (after GO: the practice's rewind)


def to_results_then_after(g, presses=40):
    """the game's results stand until A (its own page, none of ours: the tree says no page): A until the page after"""
    for _ in range(presses):
        try:
            g.wait(page='after', frames=90)
            return
        except WaitTimeout:
            g.pad().press('a')
    g.wait(page='after', frames=240)


def play_replay(g, key, shot):
    """REPLAYS' row KEY played (A), the bar up, played by the pointer, a picture; B back to the list"""
    if 'focused' not in (g.find(id=key).node().get('is') or []):
        g.find(id=key).click()
    g.pad().press('a')
    g.wait(until={'node': {'id': 'replay/bar'}}, frames=1800)
    g.wait(state=('scene.loading', '==', False), frames=1800)
    g.wait(until={'node': {'id': 'replay/play'}, 'not': ['checked']})
    g.find(id='replay/play').click()
    g.wait(until={'node': {'id': 'replay/play'}, 'is': ['checked']})
    g.advance(300)
    g.shot(shot)
    g.pad().press('b')
    g.wait(page='replays', frames=1200)


def replay_rows(g):
    g.wait(until={'node': {'id': 'replays/list'}, 'not': ['busy']})
    return [n for n in g.tree().nodes if n.get('parent') == 'replays/list' and n.get('role') == 'row']


def finish(g):
    practice_page(g)
    laps = g.find(id='practice/settings/laps')
    laps.set('1')
    expect(laps).value('1')
    g.find(id='practice/settings/start').click()
    after_go(g)
    g.wait(state=('race.finished', '==', True), frames=7200)
    print(f'finish: {g.state()["race"]}', flush=True)
    g.advance(240)
    g.shot('finish-place')                                         # (the place, big, over the race)
    g.advance(600)
    g.shot('finish-results')                                       # (the game's results table, before any A)
    to_results_then_after(g)
    g.advance(60)
    g.shot('finish-after')
    g.find(id='after/main_menu').press()
    g.wait(page='main', frames=1800)
    g.find(id='main/replays').press()
    g.wait(page='replays', frames=900)
    g.find(id='replays/tabs/practice').click()
    rows = replay_rows(g)
    assert rows, g.tree().outline()
    play_replay(g, max(rows, key=lambda n: n['id'])['id'], 'finish-replay-bar')   # (the newest: names begin with the time)


def test_finish_and_its_replay():
    sweep('finish', [], finish, env_more=dict(HELD, APP_RACE_AUTOPILOT='1'), settings={'recordPractice': True})


def rewind(g):
    practice_page(g)
    g.find(id='practice/settings/start').click()
    after_go(g)
    pad = g.pad()
    pad.hold('a')
    g.advance(300)
    pad.release()
    pad.press('dright')                                            # (Practice's save: Load lit then)
    g.wait(until={'node': {'id': 'rewind/hints/cstick_down'}, 'not': ['disabled']})
    pad.stick_left(1.0, side='right')                              # (the C-stick's rewind held)
    g.wait(until={'node': {'id': 'rewind/controls/a'}})
    g.advance(120)
    g.shot('rewind-timeline')
    pad.stick_centre(side='right')
    expect(g.find(id='rewind/timeline')).visible()
    g.find(id='rewind/controls/a').click()                         # (A resumes: the countdown, then the race)
    g.wait(gone={'id': 'rewind/controls'}, frames=600)
    g.wait(until={'node': {'id': 'rewind/hints/cstick_left'}}, frames=600)
    pad.hold('a')
    g.advance(240)
    pad.release()
    pad.press('start')
    g.wait(until={'node': {'id': 'pause/continue'}, 'is': ['focused']}, frames=300)
    g.find(id='pause/quit').press()
    g.wait(state=('scene.kind', '==', 'menu'), frames=1800)
    g.wait(page='after', frames=900)


def test_rewind():
    sweep('rewind', [], rewind, env_more=HELD)


def owner_settle(g):
    """the main page once the start's preparation stands down (the owner's data: a longer cover; under it the pad did
    not move the focus, 2026-11-24)"""
    g.wait(page='main', frames=1800)
    g.wait(gone={'id': 'preparing'}, frames=3600)
    g.wait(still=30, frames=600)


def first_custom(g, grid):
    """the first custom machine's id drawn in GRID (custom_N: N its place in garage-builds.json, not every place shown)"""
    g.wait(until={'node': {'id': grid}}, frames=300)
    ids = [n['id'] for n in g.all(under=grid).nodes() if n['id'].rsplit('/', 1)[-1].startswith('custom_')]
    assert ids, g.tree().outline()
    print(f'the custom machines drawn in {grid}: {ids}', flush=True)
    return ids[0]


def owner_garage(g):
    owner_settle(g)
    g.find(id='main/garage').press()
    g.wait(page='garage', frames=900)
    tab = g.find(id='garage/machines/shelves/custom')
    tab.click()
    expect(tab).state('selected')
    print(f'owner_garage: the CUSTOM shelf {tab.node().get("value")}', flush=True)
    g.advance(60)
    g.shot('owner-garage-custom-shelf')
    cell = g.find(id=first_custom(g, 'garage/machines/grid'))
    cell.press()                                                   # (the D-pad to it, A uses it)
    expect(cell).state('selected')
    g.advance(120)
    g.shot('owner-garage-custom')
    g.find(id='garage/stations/emblem').click()
    g.wait(until={'node': {'id': 'garage/stations/emblem'}, 'is': ['open']})
    g.advance(60)
    g.shot('owner-garage-emblems')
    g.pad().press('b')
    g.wait(until={'node': {'id': 'garage/stations/emblem'}, 'not': ['open']})


def test_owner_garage():
    sweep('owner_garage', [], owner_garage, owner_data=True)


def owner_race(g):
    owner_settle(g)
    practice_page(g)
    g.find(id='practice/settings/machine').press()
    expect(g.find(id='practice/machines')).state('open')
    g.find(id='practice/machines/shelves/custom').click()
    g.find(id=first_custom(g, 'practice/machines/grid')).press()
    expect(g.find(id='practice/machines')).gone()
    g.find(id='practice/settings/start').click()
    g.wait(frames=1800, until={'node': {'id': 'race/map'}})
    g.advance(60)
    g.shot('owner-race-grid')
    g.wait(frames=900, until={'node': {'id': 'rewind/hints/cstick_left'}})
    pad = g.pad()
    pad.hold('a')
    g.advance(300)
    g.shot('owner-race')
    pad.release()
    pad.press('start')
    g.wait(until={'node': {'id': 'pause/continue'}, 'is': ['focused']}, frames=300)
    g.find(id='pause/quit').press()
    g.wait(state=('scene.kind', '==', 'menu'), frames=1800)
    g.wait(page='after', frames=900)
    g.find(id='after/main_menu').press()
    g.wait(page='main', frames=1800)
    g.find(id='main/replays').press()
    g.wait(page='replays', frames=900)
    rows = replay_rows(g)
    assert rows, g.tree().outline()
    focused = [n for n in rows if 'focused' in (n.get('is') or [])] or rows
    play_replay(g, focused[0]['id'], 'owner-replay-bar')


def test_owner_race_and_replay():
    sweep('owner_race', [], owner_race, owner_data=True)


# --- render1-b5q (2026-11-24): ONLINE on a test server of this PC's own (never play.piconet.live, never Fly: the driver's
# start refuses a --lobby that is not 127.0.0.1, start.py local_only). The server is a piconet-service build's
# Online.Server (SWEEP_SERVICE, default the driver's own tests' build), started from a SMALL folder (SWEEP_SERVER_DIR: a
# server started in a big tree sat in disk wait, memory online-try-on-local-server), on 127.0.0.1 PORT (control) and
# PORT+1 (relay; for a Windows game its UDP bridged: piconet_driver/lobby.py UdpBridge), each game its own port, ended by
# its own clock (timeout SWEEP_SERVER_SECONDS, default 200: never stopped by name, not by us at all). No service build
# found: each online game fails at once, saying so, before any game starts.

SERVICE = os.path.expanduser(os.environ.get('SWEEP_SERVICE', '~/projects/integ-061/piconet-service'))
SERVER_DLL = os.path.join(SERVICE, 'net/src/Online.Server/bin/Debug/net10.0/Online.Server.dll')
BOTS_DLL = os.path.join(SERVICE, 'net/src/Online.Bots/bin/Debug/net10.0/Online.Bots.dll')
PACK = os.environ.get('SWEEP_STAT_PACK', os.path.expanduser('~/projects/integ-061/protocol/protocol/packs/gx-unleashed.fzstats'))
SERVER_DIR = os.environ.get('SWEEP_SERVER_DIR')
SERVER_SECONDS = int(os.environ.get('SWEEP_SERVER_SECONDS', '200'))
PORT0 = int(os.environ.get('SWEEP_LOBBY_PORT', '47980'))
ONLINE_PORTS = {'online_pages': 0, 'lobby_race': 2, 'custom_lobby': 4, 'spectate': 6, 'lobby_pages': 8}


def port_free(port):
    import socket
    for p in (port, port + 1):
        for kind in (socket.SOCK_STREAM, socket.SOCK_DGRAM):
            s = socket.socket(socket.AF_INET, kind)
            try:
                s.bind(('127.0.0.1', p))
            except OSError:
                return False
            finally:
                s.close()
    return True


class Server:
    """the test server for one game; WORDS: Online.Server's own (--laps 1 --cpu-fill always ...); BRIDGE: its relay's UDP
    bridged to Windows (a race); it ends by its own clock (SERVER_SECONDS), whatever the game did"""

    def __init__(self, name, words=(), bridge=False):
        assert os.path.isfile(SERVER_DLL), f'no Online.Server build at {SERVER_DLL} (SWEEP_SERVICE): the online ' \
            'games need one (no game started)'
        self.name, self.port = name, PORT0 + ONLINE_PORTS[name]
        assert port_free(self.port), f'127.0.0.1:{self.port}/{self.port + 1} in use (an earlier server of this sweep ' \
            f'ends by itself within {SERVER_SECONDS} s; or SWEEP_LOBBY_PORT=another)'
        self.dir = SERVER_DIR or os.path.join(OUT, 'server')
        os.makedirs(self.dir, exist_ok=True)
        self.address = f'ws://127.0.0.1:{self.port}/ws'
        self.cmd = ['setsid', 'timeout', str(SERVER_SECONDS), 'dotnet', SERVER_DLL, '--name', f'sweep-{name}',
                    '--control-port', str(self.port), '--relay-port', str(self.port + 1), '--no-announce'] + list(words)
        if os.path.isfile(PACK):
            self.cmd += ['--stat-pack', PACK]
        self.bridge = bridge

    def __enter__(self):
        self.logpath = os.path.join(self.dir, f'server-{self.name}.log')
        self.log = open(self.logpath, 'w')
        print(f'sweep {self.name}: the server (cd {self.dir}): {" ".join(self.cmd)}', flush=True)
        self.p = subprocess.Popen(self.cmd, cwd=self.dir, stdout=self.log, stderr=subprocess.STDOUT,
                                  stdin=subprocess.DEVNULL)
        if self.bridge:
            from piconet_driver.lobby import UdpBridge
            self.bridge = UdpBridge(self.port + 1, SERVER_SECONDS)
            self.bridge.__enter__()
        return self

    def __exit__(self, *exc):
        if self.bridge:
            self.bridge.__exit__(*exc)     # (the bridge's own PowerShell, by the PID this client started)
        self.log.close()
        print(f'sweep {self.name}: the server left to end by its own clock ({SERVER_SECONDS} s; its PID {self.p.pid}); '
              f'its log {self.logpath}', flush=True)
        return False

    def tail(self, n=20):
        with open(self.logpath, encoding='utf-8', errors='replace') as f:
            return ''.join(f.readlines()[-n:])


def online_sweep(name, words, body, bridge=False, env_more=None):
    with Server(name, words, bridge) as server:
        try:
            sweep(name, ['--lobby', server.address], lambda g: body(g, server), env_more=env_more)
        except BaseException:
            print(f'sweep {name}: the server said, last:\n{server.tail()}', flush=True)
            raise


def outline(g, what):
    print(f'--- {what}: page {g.tree().page!r}\n{g.tree().outline()}', flush=True)


def to_quick(g):
    g.wait(page='main', frames=1800)
    g.find(id='main/online').press()
    g.wait(page='online')
    g.find(id='online/quick_play').press(frames=1800)    # (disabled while it says Connecting)
    g.wait(page='quick', frames=900)
    expect(g.find(id='quick/hero/join')).visible(frames=1200)


def online_pages(g, server):
    """ONLINE, QUICK PLAY's list (its hero card), CUSTOM LOBBIES' list and its CREATE face, each by the player's path"""
    to_quick(g)
    g.advance(60)
    g.shot('online-quick')
    g.wait(still=10)
    g.pad().press('b')
    g.wait(page='online', frames=900)
    g.find(id='online/custom_lobbies').press()
    g.wait(page='custom', frames=900)
    g.wait(until={'node': {'id': 'custom/create'}, 'not': ['disabled']}, frames=1200)
    g.advance(60)
    g.shot('online-custom')
    g.find(id='custom/create').press()
    g.advance(90)
    outline(g, 'custom: CREATE pressed')
    g.shot('online-custom-create')
    g.pad().press('b')
    g.advance(60)


def test_online_pages():
    online_sweep('online_pages', ['--laps', '1', '--course', '1'], online_pages)


def lobby_pages(g, server):
    """QUICK PLAY > JOIN on a server where one player never starts a match (--voting-minimum 2): the lobby (its 30
    seats, READY on as joined, the status pips), chat's sidebar unfolded with a line sent, the RULES page, the CPU
    racers' vote"""
    to_quick(g)
    g.find(id='quick/hero/join').press()
    g.wait(page='lobby', frames=1200)
    g.wait(until={'node': {'id': 'lobby/roster'}}, frames=600)
    g.wait(still=20)
    outline(g, 'the lobby')
    g.shot('lobby')
    g.key('Tab')                                         # (chat unfolds: a pad's RB)
    expect(g.find(id='chat/field')).visible()
    g.find(id='chat/field').type('sweep')
    g.key('Enter')
    g.advance(60)
    g.shot('lobby-chat')
    g.key('Tab')
    g.advance(30)
    g.find(id='lobby/rules').press()                     # (the lobby's RULES page)
    g.wait(until={'node': {'id': 'lobby/rules'}, 'is': ['open']}, frames=300)
    g.advance(60)
    outline(g, 'the lobby\'s RULES')
    g.shot('lobby-rules')
    g.pad().press('b')
    g.wait(until={'node': {'id': 'lobby/rules'}, 'not': ['open']}, frames=300)
    g.wait(still=10)
    g.find(id='lobby/cpu_racers').press()                # (the CPU racers' vote: its pip lit)
    g.wait(until={'node': {'id': 'lobby/cpu_racers'}, 'is': ['checked']}, frames=300)
    g.advance(60)
    g.shot('lobby-cpu-vote')


def test_lobby_pages():
    online_sweep('lobby_pages', ['--laps', '1', '--voting-minimum', '2'], lobby_pages)


def lobby_race(g, server):
    """QUICK PLAY > JOIN with one voter enough (--voting-minimum 1: the join starts the match), the courses' vote
    (no --course: the vote of courses), the machine sheet, the race with CPU racers (--cpu-fill always) driven by the
    game's AI (APP_RACE_AUTOPILOT=1), our parts over an online race, its end (the results, the lobby's clock), the
    lobby again"""
    to_quick(g)
    g.find(id='quick/hero/join').press()
    g.wait(page='lobby', frames=1200)
    g.wait(until={'any': [{'node': {'id': 'lobby/vote'}, 'is': ['open']}, {'node': {'id': 'lobby/machines'}}]},
           frames=60 * 30)
    if g.all(id='lobby/machines').count == 0:
        g.advance(60)
        outline(g, 'the course vote')
        g.shot('lobby-vote')
    g.wait(until={'node': {'id': 'lobby/machines/grid'}, 'is': ['focused']}, frames=60 * 40)
    g.advance(30)
    g.shot('lobby-machines')
    g.pad().press('a')
    g.wait(gone={'id': 'lobby/machines'}, frames=60 * 40)
    g.wait(state=[('race.online', '==', True), ('scene.loading', '==', False)], frames=60 * 60)
    g.wait(node={'id': 'race/map'}, frames=60 * 30)
    g.advance(600)
    outline(g, 'the online race')
    g.shot('online-race')
    # (race.finished is not said in an online race: its end is the lobby's clock over the results, race/results_clock)
    g.wait(node={'id': 'race/results_clock'}, frames=60 * 90)
    print(f'lobby_race: {g.state()["race"]}', flush=True)
    g.advance(120)
    outline(g, 'the online race finished')
    g.shot('online-results')
    for _ in range(40):
        try:
            g.wait(page='lobby', frames=90)
            break
        except WaitTimeout:
            g.pad().press('a')
    g.wait(page='lobby', frames=90)
    g.advance(60)
    g.shot('lobby-after')


def test_lobby_race():
    course = ['--course', os.environ['SWEEP_LOBBY_COURSE']] if os.environ.get('SWEEP_LOBBY_COURSE') else []   # (a fixed
    # course: no vote; 2026-11-24 a course switch to Sand Ocean (25) behind the machine sheet stopped Aurora: see b5q)
    online_sweep('lobby_race', course + ['--laps', '1', '--vote-seconds', '8', '--choose-seconds', '30',
                                '--voting-minimum', '1', '--cpu-fill', 'always', '--straggler-wait-seconds', '10',
                                '--allow-ai-inputs'], lobby_race, bridge=True, env_more={'APP_RACE_AUTOPILOT': '1'})


def custom_lobby(g, server):
    """CUSTOM LOBBIES > CREATE: its three panels (the preset, the name and password, the server's rules), CREATE: the
    lobby made, its page as its host's, its RULES page, its host's EDIT RULES"""
    g.wait(page='main', frames=1800)
    g.find(id='main/online').press()
    g.wait(page='online')
    g.find(id='online/custom_lobbies').press(frames=1800)
    g.wait(page='custom', frames=900)
    g.wait(until={'node': {'id': 'custom/create'}, 'not': ['disabled']}, frames=1200)
    g.find(id='custom/create').press()
    g.wait(until={'node': {'id': 'custom/panel1/create'}}, frames=300)
    g.find(id='custom/panel1/create').click()
    g.wait(page='lobby', frames=1200)
    g.wait(still=20)
    outline(g, 'the custom lobby, its host\'s')
    g.shot('custom-lobby')
    g.find(id='lobby/rules').press()
    g.wait(until={'node': {'id': 'lobby/rules'}, 'is': ['open']}, frames=300)
    g.advance(60)
    outline(g, 'the custom lobby\'s RULES')
    g.shot('custom-lobby-rules')
    g.pad().press('b')
    g.wait(until={'node': {'id': 'lobby/rules'}, 'not': ['open']}, frames=300)
    g.wait(still=10)
    g.find(id='lobby/edit_rules').press()                # (the host's EDIT RULES: the create face again, SAVE)
    g.advance(90)
    outline(g, 'the custom lobby: EDIT RULES')
    g.shot('custom-lobby-edit-rules')
    g.pad().press('b')
    g.advance(60)


def test_custom_lobby():
    online_sweep('custom_lobby', ['--laps', '1'], custom_lobby)


# the stand-in that races while the game watches: Online.Bots naming the game's own build and line so that it shares
# the game's Quick Play lobby (the server's log says the build a game names: "RACER of game build B is in lobby ... of
# line L"; SWEEP_GAME_BUILD / SWEEP_GAME_LINE: the frozen program ba0d811's, 2026-11-24)
GAME_BUILD = os.environ.get('SWEEP_GAME_BUILD', '534647ee/534647ee/534647ee')
GAME_LINE = os.environ.get('SWEEP_GAME_LINE', '0.7')


def spectate(g, server):
    """a stand-in (one Online.Bots bot, its seat driven by the games' AI: --ai-steady) queues, votes the start and CPU
    racers, and races; the game then QUICK PLAY > JOIN: that lobby with its race on, the race watched (the spectator's
    view and parts), a picture"""
    assert os.path.isfile(BOTS_DLL), f'no Online.Bots build at {BOTS_DLL} (SWEEP_SERVICE)'
    g.wait(page='main', frames=1800)
    bot = ['timeout', '170', 'dotnet', BOTS_DLL, '--server', server.address, '--count', '1', '--name-prefix', 'Stand',
           '--start-voters', '1', '--cpu-voters', '1', '--frames', '9000', '--ai-steady', '--build', GAME_BUILD,
           '--line', GAME_LINE, '--timeout', '160']
    print(f'spectate: the stand-in (cd {server.dir}): {" ".join(bot)}', flush=True)
    log = open(os.path.join(server.dir, 'bot-spectate.log'), 'w')
    p = subprocess.Popen(bot, cwd=server.dir, stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
    print(f'spectate: the stand-in\'s PID {p.pid}, left to end by its own clock (170 s)', flush=True)
    import time
    t0 = time.monotonic()
    while ' go (' not in open(server.logpath, encoding='utf-8', errors='replace').read():   # (the race's "go", bounded)
        assert time.monotonic() - t0 < 60, f'the stand-in\'s race did not start in 60 s:\n{server.tail()}'
        g.advance(30)
    print(f'spectate: the stand-in\'s race went after {time.monotonic() - t0:.0f} s', flush=True)
    to_quick(g)
    g.advance(30)
    outline(g, 'QUICK PLAY with a race on')
    g.find(id='quick/hero/join').press()
    g.wait(state=[('race.on', '==', True), ('scene.loading', '==', False)], frames=60 * 40)
    g.advance(300)
    print(f'spectate: {g.state()["race"]}', flush=True)
    outline(g, 'the race watched')
    g.shot('spectate')
    g.advance(600)
    g.shot('spectate-later')
    log.close()


def test_spectate():
    online_sweep('spectate', ['--laps', '3', '--vote-seconds', '5', '--choose-seconds', '5', '--voting-minimum', '1',
                              '--cpu-fill', 'always', '--allow-ai-inputs'], spectate, bridge=True)
