# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Piconet TV over a whole race (handbook/app.md "Piconet TV"; the owner's 12-02 words: the HUD empty, the race's
numbers the stream overlay's, no result screen: the overlay's results page). On a test server of this PC's own with a
Quick Play rotation of one test mode (a copy of the service's mode file, shortened: one lap and a 20 s finish limit;
Knockout's first cut at 10 s in a minute's race; Death Race and Crown a minute long), a bot and CPUs racing, and a
game started here as Piconet TV (the test server's test broadcaster key):
- the clean picture: the game's HUD off with the TV's reason, the observer's parts off (the game's own lines), pictures;
  with --tv-map game and --tv-tags on, the map and the tags back;
- the live feed (curl.exe on Windows reading http://127.0.0.1:PORT/feed, the TV's own loopback): "car" and "field"
  in their rates, the standings in the mode's order, out racers marked, `follow` said at every change, `status` "over";
- the race's end: the state file written at once with `intermission`, next.stage "results" and the results; no
  result screen (pictures across the end, the log's hand-back); the next race taken;
- the race's sound at its end (the owner, 12-03: "Piconet TV should mute the game audio when the results screen shows
  up. Crossfade works."): from the end's frame the game's whole sound (the race's voices and its results music) out
  within TV_END_S of the game's time, held out, the bag's track in and heard, from the game's own sound numbers (the
  driver state's `sound`, read every 6 frames across the end, with the device opened at gain 0 on SDL's dummy driver:
  APP_SOUND_OPEN_MUTED, so they are the renderer's, what the TV plays) and, in the lap race, the mix's level across the
  end (the device's: the race's sound and the bag together) never silent; nothing of the race back until the next race
  is shown, then its sound back;
- a TV joining a race that runs already (Knockout);
- a player's game: no feed socket, its HUD as before.
Recordings (the feed's text, every state file seen) go to TV_RACE_RECORD when set, for the overlay's own pages.
  TREE_SERVICE=~/projects/tv-1-service port/native/driver/drive run port/native/driver/tests/tree/test_tv_race.py --exe OUT
Ports: TV_RACE_PORT (47880) and the next (the relay); the feed TV_RACE_FEED_PORT (47890)."""
import json
import os
import re
import shutil
import subprocess
import tempfile
import threading
import time

from piconet_driver import Game
from piconet_driver.lobby import SERVICE, Bots, LocalServer, address, build_of, lobby_racing, tv_key_file

PORT = int(os.environ.get('TV_RACE_PORT', '47880'))
FEED_PORT = int(os.environ.get('TV_RACE_FEED_PORT', '47890'))
ADDRESS = address(PORT)
CHANNEL = 'twitch.tv/piconet_fz'
RUN_DIR = os.environ.get('TV_RACE_DIR', '/mnt/d/FZero/tv-race-run')
RUN_AS_GAME = os.environ.get('TV_RACE_DIR_AS_GAME', 'D:/FZero/tv-race-run')
RECORD = os.environ.get('TV_RACE_RECORD', '')
CURL = '/mnt/c/Windows/System32/curl.exe'
QUICKPLAY = os.path.join(SERVICE, 'external/protocol/protocol/quickplay')
RACERS = 6
TV_END_S = 1.5      # app_music.c TV_END_S: the race's sound out and the bag in over this at a watched race's end
TV_RACE_IN_S = 0.5  # app_music.c TV_RACE_IN_S: the next race's sound in over this
GAME_MUSIC_OUT_S = 0.4   # app_music.c PREVIEW_S: a race's own music voices out over this while the host plays
# the run's own game (test_player_game's): a player's start on the test server, as test_tv_notice.py's (an invented name)
START = {'args': ['--lobby', ADDRESS, '--lobby-name', 'PLAYER-ONE']}

# each test mode: the service's file, shortened (its parameters' defaults; a range widened where the default leaves it)
MODES = {
    'lap': ('competitive.fzmode', [(r'(param lap_count .*?) default "By course"', r'\1 default 1'),
                                   (r'(param finish_in .*?) default 90', r'\1 default 20'),
                                   (r'(param cpu_racers .*?) default "Vote"', r'\1 default "Always"')]),
    'knockout': ('knockout.fzmode', [(r'delay 4min\.\.10min step 30s default 7min', 'delay 1min..10min step 30s default 1min'),
                                     (r'delay 20s\.\.45s step 5s default 45s', 'delay 5s..45s step 5s default 10s'),
                                     (r'(param cpu_racers .*?) default "Vote"', r'\1 default "Always"')]),
    'death_race': ('death_race.fzmode', [(r'delay 3min\.\.10min step 30s default 6min', 'delay 1min..10min step 30s default 1min'),
                                         (r'(param cpu_racers .*?) default "Vote"', r'\1 default "Always"')]),
    'crown': ('crown.fzmode', [(r'delay 2min\.\.8min step 30s default 4min', 'delay 1min..8min step 30s default 1min')]),
    # (Overdrive: racers out all the time, the director's forced cuts: the speed rising at its fastest, the CPUs Novice)
    'overdrive': ('overdrive.fzmode', [(r'(param rise .*?) default 120', r'\1 default 150'),
                                       (r'(param cpu_racers .*?) default "Vote"', r'\1 default "Always"'),
                                       (r'(param cpu_skill .*?) default "Master"', r'\1 default "Novice"')]),
}


def modes_folder(kind):
    """a Quick Play rotation of the one test mode (its normal option, no spicy one): a folder of its own"""
    name, edits = MODES[kind]
    d = tempfile.mkdtemp(prefix=f'driver-tv-race-{kind}-')
    with open(os.path.join(QUICKPLAY, name), encoding='utf-8') as f:
        text = f.read()
    for a, b in edits:
        text, n = re.subn(a, b, text)
        assert n == 1, f'{name}: the test\'s edit {a!r} found {n} times (the service\'s mode file changed?)'
    with open(os.path.join(d, name), 'w', encoding='utf-8') as f:
        f.write(text)
    with open(os.path.join(d, 'quickplay.toml'), 'w', encoding='utf-8') as f:
        # (a spicy mode as the one spicy card, Random landing on it too: its card carries the mode's badge, as on live;
        # the lap race is the normal option itself)
        if kind == 'lap':
            f.write(f'cards = 3\nspicy_cards = 0\nrandom_spicy_chance = 0.0\nleaderboards = false\nshow_laps = true\n'
                    f'lobby_modes = ["{name}"]\n\n[normal]\nmode = "{name}"\n')
        else:
            shutil.copy(os.path.join(QUICKPLAY, 'competitive.fzmode'), os.path.join(d, 'competitive.fzmode'))
            f.write(f'cards = 1\nspicy_cards = 1\nrandom_spicy_chance = 1.0\nleaderboards = false\nshow_laps = true\n'
                    f'lobby_modes = ["competitive.fzmode", "{name}"]\n\n[normal]\nmode = "competitive.fzmode"\n\n'
                    f'[[spicy]]\nmode = "{name}"\nweight = 1\n')
    return d


def server(kind, folder):
    return LocalServer(PORT, name=f'driver-tv-race-{kind}', laps=None, course=None, vote_seconds=5, choose_seconds=5,
                       voting_minimum=1, cpu_fill='always', straggler_wait_seconds=3, broadcast_channel=CHANNEL,
                       bridge_seconds=420, extra=['--allow-ai-inputs', '--racers', str(RACERS), '--quick-play', folder])


def tv_game(words=(), name='tv-race', env_more=None, settings=None):
    """Piconet TV on the test server, hidden and muted as every test game (the run's own program and start words, as
    test_tv_notice.py takes them), its feed on FEED_PORT, the music engine's log on"""
    tv_key_file(RUN_DIR)
    try:
        os.unlink(os.path.join(RUN_DIR, 'tv-state.json'))
    except OSError:
        pass
    opts = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
    o = {k: v for k, v in opts.items() if k not in ('args', 'settings', 'pictures', 'name', 'trace', 'frames', 'cap_s',
                                                    'env')}
    # (APP_SOUND_OPEN_MUTED: the device opened at gain 0 on SDL's dummy driver, the driver's own, so the sound numbers
    # are the renderer's, what the TV plays: with --mute and no device the game's DSP is the control step, which mixes
    # nothing, and its numbers are silent)
    env = dict(opts.get('env') or {}, APP_MUSIC_LOG='1', APP_SOUND_OPEN_MUTED='1', **(env_more or {}))
    return Game.start(name=name, pictures='off', frames=600, cap_s=170.0, env=env, settings=settings,
                      args=['--tv', ADDRESS, '--tv-key-file', RUN_AS_GAME + '/tv-test-key.txt', '--tv-state',
                            RUN_AS_GAME + '/tv-state.json', '--tv-feed-port', str(FEED_PORT), *words], **o)


class Feed:
    """the feed as a page reads it: curl.exe on Windows (the game's loopback is Windows'), its lines parsed here;
    bounded by --max-time, ended by its own process handle"""

    def __init__(self, port, seconds, record=None):
        self.args = [CURL, '-N', '-s', '-i', '--retry', '60', '--retry-connrefused', '--retry-delay', '1',
                     '--max-time', str(seconds), f'http://127.0.0.1:{port}/feed']
        self.msgs, self.comments, self.headers, self.lock = [], 0, [], threading.Lock()
        self.record = open(record, 'w', encoding='utf-8') if record else None

    def __enter__(self):
        self.p = subprocess.Popen(self.args, stdout=subprocess.PIPE, stdin=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.t = threading.Thread(target=self._read, name='tv-race-feed', daemon=True)
        self.t.start()
        return self

    def _read(self):
        head = True
        for raw in self.p.stdout:
            line = raw.decode('utf-8', 'replace').rstrip('\r\n')
            now = time.monotonic()
            if self.record:
                self.record.write(f'{now:.3f} {line}\n')
            if head:
                if line == '':
                    head = False
                else:
                    self.headers.append(line)
                continue
            with self.lock:
                if line.startswith(':'):
                    self.comments += 1
                elif line.startswith('data: '):
                    try:
                        self.msgs.append((now, json.loads(line[6:])))
                    except ValueError:
                        self.msgs.append((now, {'bad': line}))

    def __exit__(self, *exc):
        if self.p.poll() is None:
            self.p.terminate()
            try:
                self.p.wait(10)
            except subprocess.TimeoutExpired:
                self.p.kill()
                self.p.wait(5)
        self.t.join(5)
        if self.record:
            self.record.close()
        return False

    def of(self, kind):
        with self.lock:
            return [(t, m) for t, m in self.msgs if m.get('t') == kind]

    def over(self):
        return next(((t, m) for t, m in self.of('field') if m.get('status') == 'over'), None)


class StateWatch:
    """the TV's state file read every 50 ms: each new text kept with when it was seen"""

    def __init__(self, record_dir=None):
        self.seen, self.stop, self.record_dir = [], threading.Event(), record_dir

    def __enter__(self):
        self.t = threading.Thread(target=self._run, name='tv-race-state', daemon=True)
        self.t.start()
        return self

    def _run(self):
        last = None
        while not self.stop.wait(0.05):
            try:
                with open(os.path.join(RUN_DIR, 'tv-state.json'), encoding='utf-8') as f:
                    text = f.read()
                j = json.loads(text)
            except (OSError, ValueError):
                continue
            if text != last:
                last = text
                self.seen.append((time.monotonic(), j))
                if self.record_dir:
                    name = f'state-{len(self.seen):05d}.json'
                    with open(os.path.join(self.record_dir, name), 'w') as f:
                        f.write(text)
                    with open(os.path.join(self.record_dir, 'seen.txt'), 'a') as f:
                        f.write(f'{self.seen[-1][0]:.3f} {name}\n')   # (the feed.txt's clock)

    def __exit__(self, *exc):
        self.stop.set()
        self.t.join(5)
        return False

    def last(self):
        return self.seen[-1][1] if self.seen else {}


def log(g):
    with open(g.trace.log_path, 'rb') as f:
        return f.read().decode('utf-8', 'replace')


def until(g, what, cond, seconds, step=30, more=''):
    for _ in range(int(seconds * 60 / step)):
        if cond():
            return
        g.advance(step)
    assert cond(), f'{what}: not within {seconds} s\nthe log\'s end:\n{g.log_tail(40)}{more}'


def record_dir(kind):
    if not RECORD:
        return None
    d = os.path.join(RECORD, kind)
    os.makedirs(d, exist_ok=True)
    return d


def rates(msgs, t0, t1):
    n = sum(1 for t, _ in msgs if t0 <= t <= t1)
    return n / max(0.001, t1 - t0)


def check_race(kind, g, feed, states, text, laps):
    """the feed and the state file over one race and its end; returns a line for the log"""
    fields, cars = feed.of('field'), feed.of('car')
    racing = [(t, m) for t, m in fields if m.get('status') == 'racing']
    assert racing, f'{kind}: no racing field in the feed ({len(fields)} fields, {len(cars)} cars)'
    over = feed.over()
    assert over, f'{kind}: the feed never said over'
    t0, t1 = racing[0][0], over[0]
    car_rate, field_rate = rates(cars, t0, t1), rates(fields, t0, t1)
    # (the rates as the reader saw them: a race shown at 60 frames: car 20/s at least, field 5/s at least, 10/s + changes)
    assert car_rate >= 20, f'{kind}: car {car_rate:.1f}/s'
    assert 5 <= field_rate <= 40, f'{kind}: field {field_rate:.1f}/s'
    assert all(m.get('v') == 1 for _, m in fields + cars), f'{kind}: a message without v 1'
    seqs = [m['seq'] for _, m in fields + cars if 'seq' in m]
    assert seqs and len(set(seqs)) == len(seqs), f'{kind}: seq repeats'
    assert any(h.lower().startswith('content-type: text/event-stream') for h in feed.headers), feed.headers
    assert any(h.lower().startswith('access-control-allow-origin: *') for h in feed.headers), feed.headers
    # the car is the followed racer's
    follows = {m.get('follow') for _, m in fields}
    bad = [m for _, m in cars if m.get('id') not in follows]
    assert not bad, f'{kind}: a car of a racer never followed: {bad[:1]}'
    # every field's rows: places 1..N, everyone, the standings in place order
    for _, m in racing:
        rows = m['rows']
        assert len(rows) == RACERS, f'{kind}: {len(rows)} rows: {m}'
        if m.get('places', True):
            assert sorted(r['place'] for r in rows) == list(range(1, RACERS + 1)), f'{kind}: places {m}'
        if laps:
            assert m.get('laps') == laps and 1 <= m.get('lap', 0) <= laps, f'{kind}: laps {m.get("laps")} lap {m.get("lap")}'
        else:
            assert 'laps' not in m and m.get('racersIn') == sum(1 for r in rows if not r.get('out')), \
                f'{kind}: racersIn {m.get("racersIn")} with outs {[r.get("out") for r in rows]}'
            # out racers below every racer still in (the mode's own order: the last out first)
            ins = [r['place'] for r in rows if not r.get('out')]
            outs = [r['place'] for r in rows if r.get('out')]
            if kind == 'knockout' and ins and outs:
                assert max(ins) < min(outs), f'{kind}: an out racer above a racer still in: {rows}'
    # the follow said at every change: the fields' follow changes and the log's director cuts
    changes = [m['follow'] for i, (_, m) in enumerate(fields) if i == 0 or m.get('follow') != fields[i - 1][1].get('follow')]
    # the end: the state file says intermission, results, at once (the first file seen after the over)
    m = over[1]
    after = [(t, s) for t, s in states.seen if t >= over[0] - 0.5 and s.get('phase') == 'intermission']
    assert after, f'{kind}: no intermission state file after the over'
    t_file, s = after[0]
    assert (s.get('next') or {}).get('stage') == 'results', f'{kind}: next {s.get("next")}'
    res = s.get('results') or {}
    assert len(res.get('rows', [])) == RACERS, f'{kind}: results {res}'
    assert sum(1 for r in res['rows'] if r.get('followed')) == 1, f'{kind}: followed rows {res["rows"]}'
    assert [r['place'] for r in res['rows']] == sorted(r['place'] for r in res['rows'])
    assert res.get('heads', []) == m.get('heads', []), f'{kind}: results heads {res.get("heads")} feed {m.get("heads")}'
    delay = t_file - over[0]
    # (the file is read every 50 ms through WSL's file system: written in the game's same frame, seen within ~0.3 s)
    assert delay < 0.6, f'{kind}: the state file said intermission {delay:.2f} s after the over'
    assert 'is over in the game by its mode\'s rule' in text and 'no result screen' in text, 'no TvEnd line in the log'
    return (f'{kind}: car {car_rate:.1f}/s, field {field_rate:.1f}/s, {feed.comments} comments, follow changes '
            f'{len(changes) - 1} ({changes[:8]}), over at timeMs {m.get("timeMs")}, the state file {delay * 1000:.0f} ms '
            f'later; heads {m.get("heads")}; results {[(r["place"], r.get("name") or r.get("machine"), r.get("timeMs"), r.get("ko"), r.get("running"), r.get("cells")) for r in res["rows"]]} final {res.get("final", True)}')


def no_chip(g, when):
    """the Now Playing chip never on the stream (menu_nowplaying.c: no node in the driver's tree)"""
    n = g.all(id='now_playing').count
    assert n == 0, f'the Now Playing chip on the TV ({when}): {n} nodes'


class SoundLog:
    """the driver state's `sound` (the game's own numbers) with the frame and the TV's phase, each time it is read"""

    def __init__(self, g, states):
        self.g, self.states, self.seen = g, states, []

    def take(self):
        st = self.g.state()
        self.seen.append((st['frame'], self.states.last().get('phase'), dict(st['sound'])))

    def advance(self, frames, every=6):
        for _ in range(max(1, frames // every)):
            self.g.advance(every)
            self.take()


def end_frames(text, after=0):
    """the TV's race's end in its log (app_music.c tv_race_end; app_sound.c the hold): the frame, the mix's frame, the mix's
    frame and the game's frame the game's sound was out at; None when not there"""
    m = re.search(r'music: Piconet TV: the watched race (ended by its mode\'s rule|left or lost) \(frame (\d+), the mix\'s '
                  r'frame (\d+)\)', text[after:])
    if not m:
        return None
    out = re.search(r'sound: Piconet TV: the game\'s sound is out \(level 0\) at the mix\'s frame (\d+) \(frame (\d+)\)',
                    text[after + m.end():])
    return {'why': m[1], 'frame': int(m[2]), 'mix': int(m[3]), 'out_mix': int(out[1]) if out else None,
            'out_frame': int(out[2]) if out else None, 'at': after + m.start()}


def check_sound_end(kind, text, sounds, until_frame=None):
    """the race's end heard: the race's sound out within TV_END_S and held out, the bag in and heard; a line for the log"""
    e = end_frames(text, text.find('is over in the game by its mode\'s rule'))
    assert e and e['why'] == 'ended by its mode\'s rule', f'{kind}: no TV race end line in the log'
    assert e['out_mix'] is not None, f'{kind}: the game\'s sound never reached 0 after the end'
    # the fade in the game's time: the level falls a step a list over TV_END_S, and the game's lists follow its frames (a
    # list every 5 ms of the game's clock: 0 at TV_END_S, the end's frame and a frame's lists at most later); the mix's
    # frames are the device's, which go on through a long frame of the game (the hand-back's), so they say more
    out_frames = e['out_frame'] - e['frame']
    out_s = out_frames / 60
    assert out_frames <= round(TV_END_S * 60) + 2, f'{kind}: the game\'s sound out after {out_frames} frames ({out_s:.3f} s)'
    before = [s for f, _, s in sounds if f < e['frame'] - 6]
    # (the reads after the fade: the game's level is a quarter second's RMS, published each quarter: a read 0.5 s past the
    # fade's end has one wholly after it)
    held = [(f, p, s) for f, p, s in sounds
            if f >= e['frame'] + int((TV_END_S + 0.5) * 60) + 6 and (until_frame is None or f < until_frame)]
    assert held, f'{kind}: no sound read after the fade ({len(sounds)} reads)'
    loud = [s['game_level'] for s in before]
    assert loud and max(loud) > 0.0005, f'{kind}: the race not heard before its end: {loud[-8:]}'
    bad = [(f, p, s['game_level'], s['game_out'], s['game_held']) for f, p, s in held
           if s['game_level'] != 0 or s['game_out'] != 0 or not s['game_held']]
    assert not bad, f'{kind}: the race\'s sound heard after its end: {bad[:5]}'
    # (the music voices are a race's own: a race cut to after the end, the demo's under the TV's pages, starts with its
    # own at 1 and takes them out over PREVIEW_S, under the hold: nothing of it heard, the game's level 0 above)
    cuts = [int(c) for c in re.findall(r'scene load: the cut at [\d.]+ s, frame (\d+)', text[e['at']:])]
    fresh = lambda f: any(c <= f < c + int(GAME_MUSIC_OUT_S * 60) + 6 for c in cuts)   # noqa: E731
    bad = [(f, p, s['music_gain']) for f, p, s in held if s['music_gain'] != 0 and not fresh(f)]
    assert not bad, f'{kind}: the game\'s music voices (its results music) not at 0 after the end: {bad[:5]} (cuts {cuts})'
    bag = [(f, s['host_track'], s['level']) for f, _, s in held]
    bad = [b for b in bag if not b[1] or b[2] <= 0.001]
    assert not bad, f'{kind}: the bag not heard after the end: {bad[:5]}'
    # the crossfade's reads: the frames from the end, the game's level and output level, the mix's level, the deck's track
    across = [(f - e['frame'], round(s['game_out'], 3), round(s['game_level'], 4), round(s['level'], 4), s['host_track'])
              for f, _, s in sounds if e['frame'] - 12 <= f <= e['frame'] + 120]
    return e, (f'{kind}: the end at frame {e["frame"]}; the race heard before it (game level {min(loud, default=0):.4f}..'
               f'{max(loud, default=0):.4f} over {len(loud)} reads); its sound out after {out_frames} frames ({out_s:.3f} s; '
               f'{(e["out_mix"] - e["mix"]) / mix_rate(text):.3f} s of the device\'s mix); {len(held)} reads after '
               f'the fade: game level 0, output 0, music voices 0, the bag {sorted({b[1] for b in bag})} heard (mix level '
               f'{min(b[2] for b in bag):.4f}..{max(b[2] for b in bag):.4f}); across the end (frames from it, game out, game '
               f'level, mix level, deck track): {across}')


def mix_rate(text):
    """the device's frames a second (app_sound.c: "the stream at N Hz"): the mix's frames are the device's"""
    m = re.search(r'the stream at (\d+) Hz', text)
    assert m, 'no sound device opened (APP_SOUND_OPEN_MUTED: the device at gain 0 on SDL\'s dummy driver)'
    return int(m[1])


def race_through(kind, g, feed, states, laps, shots, sounds=None):
    """the race shown (pictures), its end (pictures across it, the sound read every 6 frames), the next race taken; the
    checks"""
    sounds = sounds or SoundLog(g, states)
    until(g, f'{kind}: a race shown', lambda: (states.last().get('phase') == 'race'), 100)
    until(g, f'{kind}: racing in the feed', lambda: any(m.get('status') == 'racing' for _, m in feed.of('field')), 30)
    if shots:
        g.advance(240)
        no_chip(g, f'{kind}: a race')
        g.shot(f'{kind}-race-clean-1')
        g.advance(300)
        g.shot(f'{kind}-race-clean-2')
    def over_read():
        sounds.take()
        return feed.over() is not None
    until(g, f'{kind}: the race over in the feed', over_read, 120, step=6)
    at = g.state().get('flow', {}).get('where')
    shots_end = [g.shot(f'{kind}-end-0')]
    for k in range(3):
        sounds.advance(60)
        shots_end.append(g.shot(f'{kind}-end-{k + 1}'))
    sounds.advance(60)
    where = g.state().get('flow', {}).get('where')
    no_chip(g, f'{kind}: after the race')
    text = log(g)
    line = check_race(kind, g, feed, states, text, laps)
    # no result screen: the game handed back (the way back), the flow never on a results page
    assert re.search(r'app: the way back \(|the race from the menu hands back|hands back', text[text.find('is over in the game'):]), \
        'no hand-back after the end'
    print(f'tv race: {line}; the flow at the over: {at}; 3 s later: {where}', flush=True)
    _, said = check_sound_end(kind, text, sounds.seen)
    print(f'tv race: sound: {said}', flush=True)
    return text


def test_lap_race():
    """a lap race (Quick Play's rules, one lap), watched from its start; at its end the race's sound out and the bag in (a
    crossfade), held out until the next race, which is taken (a second bot comes in as the first one's run ends: the
    server's race ends with its last player) and heard; the mix's level across the end (the device's)"""
    folder = modes_folder('lap')
    rec = record_dir('lap')
    with server('lap', folder) as srv:
        with tv_game() as g, \
                Feed(FEED_PORT, 165, rec and os.path.join(rec, 'feed.txt')) as feed, StateWatch(rec) as states:
            sounds = SoundLog(g, states)
            until(g, 'the TV waiting or between races', lambda: states.last().get('phase') in ('waiting', 'intermission'), 60)
            g.advance(300)   # (the bag's first track has begun: the chip would show now)
            no_chip(g, 'waiting')
            g.shot('lap-waiting-no-chip')
            exe = os.path.join(g.program.dir, 'piconet-native.exe')
            bots = Bots(PORT, build_of(exe), seconds=150).__enter__()
            try:
                until(g, 'lap: a race shown', lambda: (states.last().get('phase') == 'race'), 100,
                      more=f'\nthe server:\n{srv.tail()}\nthe bots:\n{bots.tail()}')
                # a second racer waits in the lobby for the next race; the first one's run ends at the race's end (the
                # server's race ends with its last player: a test bot never leaves its results by itself)
                with Bots(PORT, build_of(exe), seconds=140) as bots2:
                    race_through('lap', g, feed, states, 1, True, sounds)
                    bots.__exit__(None, None, None)
                    bots = None

                    # (the hold also stands from the bag's first start, decksrc-1: the first race's own "sound back"
                    # came before this end; the next race's is the next one)
                    backs = log(g).count('sound: Piconet TV: the game\'s sound back')

                    def next_race():
                        sounds.take()
                        return log(g).count('sound: Piconet TV: the game\'s sound back') > backs
                    until(g, 'the next race taken', next_race, 60, step=12,
                          more=f'\nthe server:\n{srv.tail()}\nthe bots:\n{bots2.tail()}')
                    back_at = sounds.seen[-1][0]
                    sounds.advance(240, every=12)   # (the next race heard: its sound back over TV_RACE_IN_S)
                    text = log(g)
            finally:
                if bots:
                    bots.__exit__(None, None, None)
    assert 'hud: the game\'s HUD off, our course map off (Piconet TV\'s clean picture)' in text, 'no clean HUD line'
    assert 'fzgx: spectator: Piconet TV: the clean picture' in text, 'no clean observer line'
    assert 'tv feed: serving http://127.0.0.1:' in text
    # the race's end: its sound out and held until the next race (every read from the fade's end to the hold's end),
    # the bag in at once (its track started after the end line, no race end music carried any more)
    e, said = check_sound_end('lap (to the next race)', text, sounds.seen, until_frame=back_at - 12)
    after = text[e['at']:]
    assert 'the race\'s end music' not in after, 'the race\'s end music was carried on (the 12-02 way)'
    bag = re.search(r'music: (\S+) on deck \d \(read in [\d.]+ ms on the reader\'s thread\), the TV\'s bag\'s track', after)
    assert bag and bag.start() < after.find('alone: '), 'the bag\'s track did not start between the end and the next race'
    back = re.search(r'sound: Piconet TV: the game\'s sound back: [\d.]+ -> 1\.00 over ([\d.]+) s', after)
    assert back and abs(float(back[1]) - TV_RACE_IN_S) < 0.01, 'the next race\'s sound not back over TV_RACE_IN_S'
    # (the hold ends in the next race's first frame as the shown one: app_alone_begin, its music's turn just before its line)
    shown = after.find('alone: ', back.start())
    assert after.find('alone: ') == shown and shown - back.end() < 200, 'the hold did not end as the next race was shown'
    heard = [(f, s['game_level'], s['game_out'], s['game_held']) for f, _, s in sounds.seen if f >= back_at + 60]
    assert heard and all(s_out == 1 and not h for _, _, s_out, h in heard), f'the next race\'s sound not back: {heard[:5]}'
    assert max(lv for _, lv, _, _ in heard) > 0.001, f'the next race silent: {heard[:8]}'
    print(f'tv race: sound to the next race: {said}', flush=True)
    print(f'tv race: the bag\'s {bag[1]} in after the end; the next race\'s sound back over {back[1]} s; game level after '
          f'it {[round(lv, 4) for _, lv, _, _ in heard[:12]]}', flush=True)
    # the mix across the end, the game's whole sound and the bag together: no gap (every read from the end to 10 s after
    # it heard: the device's level, a quarter second's RMS, sound.level). (Until rel-075 this read a --wav file; the WAV is
    # the renderer's own voices, before the TV's level and without the bag, so it can no longer show the crossfade.)
    lv = [(f, s['level']) for f, _, s in sounds.seen if e['frame'] <= f <= e['frame'] + 600]
    # (the 10 s covered: a read at least every half second, the game running free between them)
    steps = [b - a for (a, _), (b, _) in zip(lv, lv[1:])]
    assert lv and lv[0][0] - e['frame'] <= 30 and lv[-1][0] - e['frame'] >= 570 and max(steps, default=999) <= 30, \
        f'the sound reads do not cover the 10 s after the end: {[f - e["frame"] for f, _ in lv]}'
    gap = [(round((f - e['frame']) / 60, 2), round(r, 5)) for f, r in lv if r < 0.002]
    assert not gap, f'the mix silent across the end: {gap[:6]}'
    print(f'tv race: the mix across the end (s from it, RMS): {[(round((f - e["frame"]) / 60, 2), round(r, 4)) for f, r in lv]}',
          flush=True)
    shutil.rmtree(folder, ignore_errors=True)


def test_knockout_joined_late():
    """Knockout (no laps: the racers still in, cuts), the TV started while the race runs"""
    folder = modes_folder('knockout')
    rec = record_dir('knockout')
    with server('knockout', folder) as srv:
        # (the program the bots name: the run's own, as the TV's)
        opts = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
        exe = opts.get('exe') or ''
        exe = exe if exe.endswith('.exe') else os.path.join(exe, 'piconet-native.exe')
        with Bots(PORT, build_of(exe), seconds=165) as bots:
            deadline = time.monotonic() + 90
            while time.monotonic() < deadline and not lobby_racing(PORT):
                time.sleep(1)
            assert lobby_racing(PORT), f'the lobby never raced\n{srv.tail()}\n{bots.tail()}'
            time.sleep(12)   # (past GO and the first cut: the TV joins a race that runs)
            with tv_game() as g, Feed(FEED_PORT, 150, rec and os.path.join(rec, 'feed.txt')) as feed, StateWatch(rec) as states:
                try:
                    race_through('knockout', g, feed, states, 0, True)
                except AssertionError as e:
                    raise AssertionError(f'{e}\nthe server said:\n{srv.tail()}\nthe bots said:\n{bots.tail()}')
                over = feed.over()[1]
                assert over.get('racersIn') == 1, f'knockout ended with {over.get("racersIn")} racers in'
                res = states.seen[-1][1].get('results') or {}
                rows = res.get('rows', [])
                assert rows and not rows[0].get('ko') and all(r.get('ko') for r in rows[1:]), f'knockout results {rows}'
    shutil.rmtree(folder, ignore_errors=True)


def run_clock_mode(kind, words, env_more=None, settings=None):
    folder = modes_folder(kind)
    rec = record_dir(kind)
    with server(kind, folder) as srv:
        with tv_game(words, env_more=env_more, settings=settings) as g, Feed(FEED_PORT, 165, rec and os.path.join(rec, 'feed.txt')) as feed, StateWatch(rec) as states:
            until(g, 'the TV waiting or between races', lambda: states.last().get('phase') in ('waiting', 'intermission'), 60)
            exe = os.path.join(g.program.dir, 'piconet-native.exe')
            with Bots(PORT, build_of(exe), seconds=160) as bots:
                try:
                    text = race_through(kind, g, feed, states, 0, True)
                except AssertionError as e:
                    raise AssertionError(f'{e}\nthe server said:\n{srv.tail()}\nthe bots said:\n{bots.tail()}')
                fields = feed.of('field')
                clocks = [m['clock']['ms'] for _, m in fields if m.get('status') == 'racing' and m.get('clock')]
                over = feed.over()[1]
                # the end by the mode's rule: the clock run out, or one racer in
                assert (clocks and clocks[-1] < 1500) or over.get('racersIn') == 1, \
                    f'{kind}: over with the clock at {clocks[-1:]} and {over.get("racersIn")} in'
                race = next((s.get('race') for _, s in reversed(states.seen) if s.get('race')), {})   # (the status's
                # view of the race comes within 5 s of its start: the race's last state file has it)
    shutil.rmtree(folder, ignore_errors=True)
    return text, race


def test_overdrive():
    """Overdrive (no laps, no clock until one racer is left: racers out all the time, the director's forced cuts), to
    its end by the mode's rule and its sound's end"""
    folder = modes_folder('overdrive')
    rec = record_dir('overdrive')
    with server('overdrive', folder) as srv:
        with tv_game() as g, Feed(FEED_PORT, 165, rec and os.path.join(rec, 'feed.txt')) as feed, StateWatch(rec) as states:
            until(g, 'the TV waiting or between races', lambda: states.last().get('phase') in ('waiting', 'intermission'), 60)
            exe = os.path.join(g.program.dir, 'piconet-native.exe')
            with Bots(PORT, build_of(exe), seconds=160) as bots:
                try:
                    race_through('overdrive', g, feed, states, 0, False)
                except AssertionError as e:
                    raise AssertionError(f'{e}\nthe server said:\n{srv.tail()}\nthe bots said:\n{bots.tail()}')
    shutil.rmtree(folder, ignore_errors=True)


def test_death_race_words():
    """Death Race (a clock, lives, points, KOs) with the owner's two choices on: our map and the tags"""
    text, race = run_clock_mode('death_race', ['--tv-map', 'game', '--tv-tags', 'on'])
    assert 'hud: the game\'s HUD off, our course map on (Piconet TV\'s clean picture)' in text, 'the map word: no map'
    assert race.get('badge') == 'DEATH RACE' and race.get('lives') == 3 and race.get('progress', 'time_left') == 'time_left', \
        f'the state file\'s race: {race}'


def test_crown_sixty():
    """Crown (a clock, the crown as a mark); the TV draws 60 pictures a second though its settings ask "Up to 240" and
    its screen is said to run at 240 Hz (APP_TEST_SCREEN_HZ): no run ahead, no pictures between"""
    text, race = run_clock_mode('crown', [], env_more={'APP_TEST_SCREEN_HZ': '240'}, settings={'auroraHighRefresh': 240})
    # (progress and lengthMs are the server's RaceView's, which it works out from its racers' live reports: the test's
    # bots send none, so here they are checked only when the server had them)
    assert race.get('badge') == 'CROWN' and race.get('progress', 'time_left') == 'time_left' and \
        race.get('lengthMs', 60000) == 60000, f'the state file\'s race: {race}'
    # (the screen's rate is never asked for on a TV: nothing follows it; the switch stands for a 240 Hz screen if it were)
    assert 'Piconet TV: 60 pictures a second' in text, 'no TV 60 line'
    assert 'fzgx: run ahead: up to' not in text, 'the run ahead started on the TV'
    rates = [int(m[1]) for m in re.finditer(r'fzgx: high refresh: (\d+) pictures/s', text)]
    assert all(r == 60 for r in rates), f'high refresh rates on the TV: {rates}'
    paces = [(int(m[1]), int(m[2])) for m in re.finditer(r'\[vk-pace\] the last 10 s: (\d+) presents \((\d+) pictures between\)', text)]
    assert paces and all(b == 0 for _, b in paces) and max(p for p, _ in paces) <= 610, f'the presents: {paces}'
    print(f'tv race: crown at 240 Hz asked: presents a 10 s {[p for p, _ in paces]}, between {[b for _, b in paces]}', flush=True)


def test_player_game(game):
    """a player's game (the run's own, with its start words): no feed socket, the HUD as before over its own race"""
    folder = modes_folder('lap')
    with server('player', folder):
        game.wait(page='main')
        game.find(id='main/online').press()
        game.wait(page='online')
        game.find(id='online/quick_play').press(frames=1800)
        game.wait(page='quick', frames=900)
        game.find(id='quick/hero/join').press(frames=1200)
        game.wait(page='lobby', frames=1200)
        exe = os.path.join(game.program.dir, 'piconet-native.exe')
        with Bots(PORT, build_of(exe), seconds=120):
            until(game, 'the player\'s race', lambda: 'hud: the game\'s HUD shown' in log(game), 100)
            game.advance(300)
            game.shot('player-race-hud')
            got = subprocess.run([CURL, '-s', '--max-time', '2', 'http://127.0.0.1:47920/feed'], capture_output=True)
            text = log(game)
    assert got.returncode == 7, f'a feed on 47920 answered the player\'s run: curl exit {got.returncode}'
    assert 'tv feed:' not in text, 'the player\'s game started the TV\'s feed'
    shutil.rmtree(folder, ignore_errors=True)
