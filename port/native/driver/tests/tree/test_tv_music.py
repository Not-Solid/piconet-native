# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Piconet TV's music between races (handbook/app.md "Piconet TV"; app/app_music.c "Piconet TV's music"; the owner,
2026-12-02): while the TV shows no race, its sound is a shuffle bag of the game's course themes without their final-lap
parts, the pilots' themes and the story's tracks, never a menu's track; every track once a pass, in a drawn order, the
next pass's first never the last one played. A race shown plays its own music (the game's); after the race and its
results the bag goes on with its next track. The TV is a game started here as Piconet TV (the test server's test
broadcaster key) on a test server of this PC's own, its tracks cut short by the test's word --tv-music-test-seconds so
that a whole pass fits a run. Proof from the TV's log (each bag track's line, the engine's deck lines, the game's own
music player's starts: APP_MUSIC_LOG=1), the driver's state (sound.host_track, sound.music_track) and the TV's state
file (`music`).
  TREE_SERVICE=~/projects/tv-1-service port/native/driver/drive run port/native/driver/tests/tree/test_tv_music.py --exe OUT
Ports: TV_MUSIC_PORT (47930) and the next one (the relay)."""
import json
import os
import re

from piconet_driver import Game
from piconet_driver.lobby import Bots, LocalServer, address, build_of, tv_key_file

PORT = int(os.environ.get('TV_MUSIC_PORT', '47930'))
ADDRESS = address(PORT)
CHANNEL = 'twitch.tv/piconet_fz'
# the TV's key file and state file: where the TV game reads and writes them (a Windows game: a folder of this PC's D:)
RUN_DIR = os.environ.get('TV_MUSIC_DIR', '/mnt/d/FZero/tv-music-run')
RUN_AS_GAME = os.environ.get('TV_MUSIC_DIR_AS_GAME', 'D:/FZero/tv-music-run')
# what the TV's list holds (menu_music.c's groups less the final-lap parts): the 12 venues' themes and the 2 classics,
# the 41 pilots' themes, the story's 5 tracks; no menu's
COURSES, PILOTS, STORY = 14, 41, 5
BAG = re.compile(r'music: Piconet TV: (\S+) \((.*?), (.*?)\) is track (\d+) of (\d+) of pass (\d+)')
PASS = re.compile(r'music: Piconet TV: pass (\d+) of the bag: (\d+) tracks \((\d+) course themes, (\d+) pilot themes, '
                  r'(\d+) story tracks, (\d+) of the menus\)')
DECK = re.compile(r'music: (\S+) on deck \d')
# the game's own music players starting (APP_MUSIC_LOG): a race's, shown or loaded behind before its cut
GAME_START = re.compile(r'music: log: frame \d+: the game\'s music player (\d) starts \((?:the shown race|a race loaded '
                        r'behind); .*?the game\'s track word (\d+) ?(\S*)\)')


def tv_game(cut, frames=600):
    """Piconet TV on the test server, hidden and muted as every test game (the run's own program and start words, as
    test_tv_notice.py takes them), its music's tracks cut to CUT seconds, the music engine's log on"""
    tv_key_file(RUN_DIR)
    opts = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
    o = {k: v for k, v in opts.items() if k not in ('args', 'settings', 'pictures', 'name', 'trace', 'frames', 'cap_s',
                                                    'env')}
    env = dict(opts.get('env') or {}, APP_MUSIC_LOG='1')
    return Game.start(name='tv-music', pictures='off', frames=frames, cap_s=170.0, env=env,
                      args=['--tv', ADDRESS, '--tv-key-file', RUN_AS_GAME + '/tv-test-key.txt', '--tv-state',
                            RUN_AS_GAME + '/tv-state.json', '--tv-music-test-seconds', str(cut)], **o)


def log(g):
    with open(g.trace.log_path, 'rb') as f:
        return f.read().decode('utf-8', 'replace')


def bag_lines(text):
    """[(file, title, group, k, n, pass)] in the order they were said"""
    return [(m[1], m[2], m[3], int(m[4]), int(m[5]), int(m[6])) for m in BAG.finditer(text)]


def state_file():
    try:
        with open(os.path.join(RUN_DIR, 'tv-state.json'), encoding='utf-8') as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def until(g, what, cond, seconds):
    """advance a second at a time until cond() holds; at most SECONDS"""
    for _ in range(int(seconds)):
        if cond():
            return
        g.advance(60)
    assert cond(), f'{what}: not within {seconds} s\nthe log\'s end:\n{g.log_tail(40)}'


def check_pass(lines, p):
    """pass P of the bag: every track of the list once, numbered 1..N in order, none of the menus, no final-lap part"""
    got = [x for x in lines if x[5] == p]
    n = got[0][4]
    assert n == COURSES + PILOTS + STORY, f'pass {p}: {n} tracks, not {COURSES + PILOTS + STORY}'
    assert [x[3] for x in got] == list(range(1, n + 1)), f'pass {p}: its tracks\' numbers {[x[3] for x in got]}'
    files = [x[0] for x in got]
    assert len(set(files)) == n, f'pass {p}: a track twice: {sorted(f for f in files if files.count(f) > 1)}'
    groups = {g: sum(1 for x in got if x[2] == g) for g in {x[2] for x in got}}
    assert groups == {'COURSE THEMES': COURSES, 'PILOT THEMES': PILOTS, 'STORY': STORY}, f'pass {p}: {groups}'
    bad = [x for x in got if x[0].endswith('_b') or 'final lap' in x[1]]
    assert not bad, f'pass {p}: a final-lap part: {bad}'
    return files


def test_bag_pass():
    """the waiting phase (no lobby): a whole pass of the bag and the next pass's start, no immediate repeat across"""
    cut = 1.5
    with LocalServer(PORT, name='driver-tv-music', laps=1, course=1, broadcast_channel=CHANNEL):
        with tv_game(cut) as g:
            until(g, 'the TV waiting (its state file)', lambda: state_file().get('phase') == 'waiting', 90)
            seen, music, gains = set(), set(), []
            n = COURSES + PILOTS + STORY

            def second_pass():
                s = g.state().get('sound') or {}
                if s.get('host_track'):
                    seen.add(s['host_track'])
                    gains.append(s.get('music_gain'))
                m = state_file().get('music')
                if m:
                    music.add((m.get('title'), m.get('kind')))
                return any(x[5] == 2 and x[3] >= 2 for x in bag_lines(log(g)))
            until(g, 'a whole pass and the next one\'s second track', second_pass, n * cut + 60)
            # the bag kept for the TV's restart (its folder's tv-music-bag.txt, written at each track's start)
            with open(os.path.join(g.sandbox.path, 'local', 'Piconet', 'tv-music-bag.txt'), encoding='utf-8') as f:
                kept = f.read().splitlines()
            text = log(g)
    lines = bag_lines(text)
    first = check_pass(lines, 1)
    p2 = [x[0] for x in lines if x[5] == 2]
    assert p2[0] != first[-1], f'the next pass begins with the track that ended the last: {first[-1]}'
    order2 = ' '.join(m[1] for m in re.finditer(r"pass 2's order \d+-\d+: (.*)", text)).split()
    k = int(kept[2].split()[1]) if len(kept) > 2 and kept[2].startswith('next ') else -1
    assert kept[:2] == ['piconet-tv-music 1', 'pass 2'] and kept[4:] == order2 and 2 <= k <= len(p2) and \
        kept[3] == f'last {p2[k - 1]}' and order2[:len(p2)] == p2, f'the kept bag: {kept[:6]} ...'
    passes = [tuple(map(int, m.groups())) for m in PASS.finditer(text)]
    assert passes and passes[0][1:] == (n, COURSES, PILOTS, STORY, 0), f'the pass lines: {passes}'
    # the decks played what the bag said, in its order (the engine's own lines), and the game's player nothing
    decks = [m[1] for m in DECK.finditer(text)]
    assert decks[:n + 1] == first + p2[:1], f'the decks\' tracks are not the bag\'s:\n{decks[:n + 1]}\n{first + p2[:1]}'
    assert not GAME_START.search(text), f'the game\'s music player started in the waiting phase: {GAME_START.search(text)[0]}'
    assert seen <= set(first + p2), f'the driver\'s state named a track not of the bag: {seen - set(first + p2)}'
    assert gains and set(gains[2:]) == {0.0}, f'the game\'s music voices in the mix under the bag: {gains}'
    assert len(seen) >= n // 3, f'the driver\'s state saw only {len(seen)} of the tracks: {sorted(seen)}'
    assert music and all(k in ('course', 'pilot', 'story') for _, k in music), f'the state file\'s music: {music}'
    print(f'tv music: pass 1 of {n} tracks ({COURSES} course themes, {PILOTS} pilot themes, {STORY} story), first '
          f'{first[0]}, last {first[-1]}; pass 2 begins {p2[0]}; the state saw {len(seen)} tracks, the state file '
          f'{len(music)} titles', flush=True)


def test_race_between():
    """a lobby's race comes (a bot, CPUs filling): the race plays its own music, the bag stops; after the race and its
    results the bag goes on with its next track"""
    cut = 5.0
    with LocalServer(PORT, name='driver-tv-music', laps=1, course=1, vote_seconds=5, choose_seconds=5, voting_minimum=1,
                     cpu_fill='always', straggler_wait_seconds=3, broadcast_channel=CHANNEL, extra=['--allow-ai-inputs']) as server:
        with tv_game(cut) as g:
            until(g, 'two tracks of the bag before any lobby', lambda: len(bag_lines(log(g))) >= 2, 90)
            exe = os.path.join(g.program.dir, 'piconet-native.exe')
            with Bots(PORT, build_of(exe), seconds=45) as bots:
                try:
                    until(g, 'a race of the lobby shown', lambda: 'tv: phase race' in log(g), 100)
                except AssertionError as e:
                    raise AssertionError(f'{e}\nthe server said:\n{server.tail()}\nthe bots said:\n{bots.tail()}')
                text = log(g)
                at_race = text.find('tv: phase race')
                before = bag_lines(text[:at_race])
                since = text.rfind('music: Piconet TV:', 0, at_race)   # (the last bag track before the race)
                until(g, 'the race\'s own music', lambda: GAME_START.search(log(g), since) is not None, 30)
                g.advance(120)
                race_sound, race_file = g.state().get('sound') or {}, state_file()
                g.advance(120)
                race_sound2 = g.state().get('sound') or {}
                until(g, 'the race over and the bag again', lambda: len(bag_lines(log(g))) > len(before), 120)
                g.advance(240)   # (the way back's cut: the demo race shown again, its own music handed over)
                back_sound = g.state().get('sound') or {}
                text = log(g)
    starts = [m for m in GAME_START.finditer(text, since)]
    after = bag_lines(text)[len(before)]
    last = before[-1]
    bag_back = text.find('music: Piconet TV:', at_race)
    # the race's own music: the game's players started its tracks, its music voice plays on, no host deck, no bag track
    # until the race is over (the bag's next line comes after the race's), the state file names no music meanwhile
    assert starts and starts[0].start() < at_race, f'the game\'s player started nothing for the race: {starts}'
    assert race_sound.get('host_track') == '' and race_sound2.get('host_track') == '', f'a host track over the race: {race_sound}'
    assert race_sound.get('music_voices', 0) > 0 and race_sound2['music_played'] > race_sound['music_played'], \
        f'the race\'s music voice did not play: {race_sound} then {race_sound2}'
    assert race_file.get('phase') == 'race' and 'music' not in race_file, f'the state file over the race: {race_file}'
    assert 'alone: the lobby\'s race' in text[since:bag_back], 'the bag went on before the race was over'
    # the bag went on with its next track: the one after the last before the race (that one counted as played)
    assert (after[5], after[3]) == ((last[5], last[3] + 1) if last[3] < last[4] else (last[5] + 1, 1)), \
        f'after the race the bag went on at {after}, the last before it {last}'
    assert after[0] != last[0]
    # the way back's demo race was set up under the bag: it started no music of its own
    way_back = re.search(r'app: the way back \(|the race from the menu hands back', text[at_race:])
    assert way_back, 'no way back from the race in the log'
    late = [m[0] for m in GAME_START.finditer(text, at_race + way_back.start())]
    assert not late, f'the game\'s player started after the race handed back: {late}'
    # back over the demo race: the bag's track alone (the game's music voices out of the mix: whatever the demo race's
    # set-up started under the way back is never heard with it)
    assert back_sound.get('host_track') in (after[0], *[x[0] for x in bag_lines(text)[len(before):]]) and \
        back_sound.get('music_gain') == 0.0, f'after the race: {back_sound}'
    print(f'tv music: before the race {len(before)} bag tracks (the last {last[0]}, {last[3]} of {last[4]}); the race\'s '
          f'own players started {[(m[1], m[3]) for m in starts]} (host_track "", music_track '
          f'{race_sound.get("music_track")}, its voice {race_sound2["music_played"] - race_sound["music_played"]} samples '
          f'on in 2 s); after it {after[0]}, {after[3]} of {after[4]} of pass {after[5]}', flush=True)
