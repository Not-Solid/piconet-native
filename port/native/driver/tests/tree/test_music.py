# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Music On / Off (app/app_music.h app_music_set; settings.json "musicOn"): one setting, separate from Music volume,
reached from four places: Options' SOUND row (options/sound/music), the pause menu's MUSIC (pause/music, a switch; the
menu stays up), the replay viewer's Music (its hint: START on a pad, M on the keyboard) and the M key anywhere (never
while a field takes the keys). Each place is read back from the tree, settings.json and the sound path's own numbers
(state()['sound'], app_sound.c app_sound_said): off, the music's two gains are 0 and, in the menus (where the demo's race
sounds are off), what goes to the device is silence; in a race the effects stay (their gain 1, a level above 0) while
the game's music voices play on unheard (their advance goes on, no jump, the same track), so On again is in the right
place of the right track. Pictures by game.shot (the row, the pause menu, the replay's hints, the notice).
  port/native/driver/drive run port/native/driver/tests/tree/test_music.py --exe OUT"""
import json
import os

from piconet_driver import Game, expect

SILENT = 0.0001   # (the device's level, RMS of full scale: off in the menus is no sample at all; 0.0001 is -80 dBFS)


def sound(game):
    return game.state()['sound']


def music_is(game, on, frames=600):
    """the mixer's word and the music's gains at their end (a 50 ms ramp): off, both 0; on, the host's players' 1 (the
    game's music voices' gain is also the course music's hand-over: a race's segments read it)"""
    if on:
        game.wait(state=[('sound.music', '==', True), ('sound.host_music_gain', '==', 1.0)], frames=frames)
    else:
        game.wait(state=[('sound.music', '==', False), ('sound.music_gain', '==', 0.0),
                         ('sound.host_music_gain', '==', 0.0)], frames=frames)


def settings_music(game):
    s = game.settings()
    return s.get('musicOn', True), s.get('musicVolume', 100)


def options_sound(game):
    game.wait(page='main')
    game.row('OPTIONS').press()
    game.wait(page='options')
    game.find(id='options/tabs/sound').click()
    expect(game.find(id='options/tabs/sound')).state('selected')
    return game.find(id='options/sound/music')


def practice_race(game):
    """PRACTICE > Race > START, the race past its GO"""
    game.wait(page='main')
    game.find(id='main/practice').press()
    game.wait(page='practice')
    expect(game.find(id='practice/modes/race')).state('focused', 'selected')
    game.pad().press('a')
    for _ in range(16):
        if 'focused' in (game.find(id='practice/settings/start').node().get('is') or []):
            break
        game.pad().press('ddown')
    game.pad().press('a')
    game.wait(frames=1500, until={'node': {'id': 'rewind/hints/cstick_left'}})
    game.wait(state=[('scene.kind', '==', 'practice'), ('race.paused', '==', False)], frames=600)


def run_on(game, steps):
    s0 = game.state()['frames']['steps']
    game.wait(state=('frames.steps', '>=', s0 + steps), frames=steps * 4 + 600)


def segment(game, steps):
    """the game's music voice over STEPS race steps: its advance a list, its jumps, its track (app_sound_said)"""
    a = sound(game)
    run_on(game, steps)
    b = sound(game)
    lists = b['music_lists'] - a['music_lists']
    assert lists > 0, (a, b)
    return {'per_list': (b['music_played'] - a['music_played']) / lists, 'lists': lists,
            'jumps': b['music_jumps'] - a['music_jumps'], 'stalls': b['music_stalls'] - a['music_stalls'],
            'track': (a['music_track'], b['music_track']), 'end': b}


def test_options_row(game):
    """SOUND's Music row: On by default, Off silences the menu's music (the level handed on is silence), Music volume
    kept; saved; On again gives the music back"""
    row = options_sound(game)
    expect(row).value('On')
    expect(row).state('checked')
    expect(game.find(id='options/sound/music_volume')).visible()
    music_is(game, True)
    game.wait(state=('sound.level', '>', SILENT), frames=600)          # (the demo's music, heard in the menu)
    row.set('Off')
    expect(row).value('Off')
    music_is(game, False)
    game.wait(state=('sound.level', '<=', SILENT), frames=120)         # (a quarter second's window after the ramp)
    game.wait(still=30)
    assert settings_music(game) == (False, 100), game.settings()
    expect(game.find(id='options/sound/music_volume')).value('100')
    row.click()                                                         # (A or a click flips it, as every On / Off row)
    expect(row).value('On')
    music_is(game, True)
    game.wait(state=('sound.level', '>', SILENT), frames=600)
    game.wait(still=30)
    assert settings_music(game) == (True, 100), game.settings()
    row.set('Off')
    game.wait(still=20)
    game.shot('options-music-row')


def test_m_key_and_typing(game):
    """M anywhere: the notice says so, the setting is saved; M typed into a field is a letter, never the music"""
    game.wait(page='main')
    game.wait(still=30)
    game.key('M')
    expect(game.find(id='music_told')).visible(frames=60)
    assert game.find(id='music_told').node().get('label') == 'Music off'
    music_is(game, False)
    game.wait(state=('sound.level', '<=', SILENT), frames=120)
    game.shot('notice-music-off')
    game.wait(still=30)
    assert settings_music(game)[0] is False, game.settings()
    game.key('M')
    expect(game.find(id='music_told')).visible(frames=60)
    assert game.find(id='music_told').node().get('label') == 'Music on'
    music_is(game, True)
    # a field that takes the keys: the racer name, typed; M there is a letter
    game.wait(gone={'id': 'music_told'}, frames=300)
    game.row('OPTIONS').press()
    game.wait(page='options')
    game.find(id='options/tabs/online').click()
    name = game.find(id='options/online/name')
    name.type('Pi')
    expect(name).state('editing')
    was = name.node().get('value') or ''
    game.key('M')                                                       # (the key's press: the field's, not the music's)
    game.wait(still=10)
    assert not game.all(id='music_told').count, game.tree().outline()
    assert sound(game)['music'] is True, sound(game)
    assert (name.node().get('value') or '').lower().startswith(was.lower()), (was, name.node())
    expect(name).state('editing')
    game.key('Escape')
    game.wait(until={'node': {'id': 'options/online/name'}, 'not': ['editing']}, frames=120)
    assert settings_music(game)[0] is True, game.settings()


def run_opts():
    """the run's own start words for a game a test starts itself (`drive run --exe X`, handed to tests as
    DRIVE_START_OPTS, as test_tv_notice.py takes them): never the driver's default program, which is another build"""
    opts = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
    return {k: v for k, v in opts.items() if k not in ('args', 'settings', 'pictures', 'name', 'trace', 'frames', 'cap_s',
                                                         'owner_data')}


def test_restart_keeps_it():
    """Off by the M key in one game, the next start of the same player's settings starts silent with its row Off"""
    with Game.start(name='music-off', pictures='fail', frames=600, cap_s=170.0, **run_opts()) as g:
        g.wait(page='main')
        g.wait(still=30)
        g.key('M')
        music_is(g, False)
        g.wait(still=30)
        saved = g.settings()
    assert saved.get('musicOn') is False, saved
    kept = {k: saved[k] for k in ('musicOn', 'musicVolume') if k in saved}
    with Game.start(name='music-restart', pictures='fail', frames=600, cap_s=170.0, settings=kept, **run_opts()) as g:
        g.wait(page='main')
        music_is(g, False)
        g.wait(state=('sound.level', '<=', SILENT), frames=300)
        row = options_sound(g)
        expect(row).value('Off')
        expect(g.find(id='options/sound/music_volume')).value(str(kept.get('musicVolume', 100)))


def test_pause_menu_and_race(game):
    """the pause menu's MUSIC in a practice race: flipped with A (the menu stays), the race goes on with its effects
    heard and its music unheard; M mid-race turns it on again in the right place of the right track"""
    practice_race(game)
    run_on(game, 4 * 60)
    on1 = segment(game, 3 * 60)
    s = on1['end']
    assert s['music'] is True and s['music_voices'] > 0 and s['music_gain'] > 0.99 and s['effects_gain'] > 0.99, s
    assert s['level'] > SILENT, s
    game.pad().press('start')
    game.wait(until={'node': {'id': 'pause/continue'}, 'is': ['focused']}, frames=300)
    music = game.find(id='pause/music')
    expect(music).value('On')
    expect(music).state('checked')
    music.press()
    expect(music).value('Off')
    expect(game.find(id='pause/continue')).visible()                    # (the menu stays up)
    assert game.state()['race']['paused'] is True
    music_is(game, False)
    game.wait(still=10)
    game.shot('pause-music-off')
    assert settings_music(game)[0] is False, game.settings()
    game.find(id='pause/continue').press()
    game.wait(gone={'id': 'pause/continue'}, frames=600)
    game.wait(state=('race.paused', '==', False), frames=900)
    run_on(game, 60)
    off = segment(game, 4 * 60)
    s = off['end']
    assert s['music'] is False and s['music_gain'] == 0 and s['effects_gain'] > 0.99, s
    assert s['level'] > SILENT, f'the effects are not heard with the music off: {s}'
    assert s['music_voices'] > 0, f'the game\'s music stopped instead of playing on unheard: {s}'
    game.key('M')
    expect(game.find(id='music_told')).visible(frames=60)
    assert game.find(id='music_told').node().get('label') == 'Music on'
    music_is(game, True)
    on2 = segment(game, 3 * 60)
    print(f'the music voice a list: on {on1["per_list"]:.1f}, off {off["per_list"]:.1f}, on again {on2["per_list"]:.1f}; '
          f'jumps {on1["jumps"]} {off["jumps"]} {on2["jumps"]}; stalls {on1["stalls"]} {off["stalls"]} {on2["stalls"]}; '
          f'track words {on1["track"]} {off["track"]} {on2["track"]}')
    for seg in (off, on2):
        assert seg['jumps'] == 0 and seg['stalls'] == 0, (on1, off, on2)
        assert abs(seg['per_list'] - on1['per_list']) <= 0.02 * on1['per_list'], (on1, off, on2)
    assert on1['track'][1] == off['track'][0] == off['track'][1] == on2['track'][0], (on1, off, on2)


def test_replay_viewer():
    """a replay of the owner's (a copy of their data): the viewer's Music hint (START on the pad's line, M on the
    keyboard's), clicked and pressed; the replay's effects heard with the music off"""
    with Game.start(name='music-replay', pictures='fail', frames=600, cap_s=170.0, owner_data=True, **run_opts()) as game:
        game.wait(page='main')
        game.find(id='main/replays').press()
        game.wait(page='replays')
        game.wait(until={'node': {'id': 'replays/list'}, 'not': ['busy']})
        rows = [x for x in game.tree().nodes if x.get('parent') == 'replays/list' and x.get('role') == 'row']
        focused = [x for x in rows if 'focused' in (x.get('is') or [])] or rows
        game.find(id=focused[0]['id']).press()
        game.wait(until={'node': {'id': 'replay/bar'}}, frames=1800)
        game.wait(state=('scene.kind', '==', 'replay'), frames=600)
        game.find(id='replay/play').click()
        game.wait(until={'node': {'id': 'replay/play'}, 'is': ['checked']})
        run_on(game, 2 * 60)
        on1 = segment(game, 2 * 60)
        # the pointer last: the keyboard's line, its M Music clicked
        hint = game.find(id='replay/hints/m')
        assert hint.node().get('label') == 'Music', hint.node()
        game.shot('replay-hints-keyboard')   # (a replay that plays: its tree never stands still)
        hint.click()
        expect(game.find(id='music_told')).visible(frames=60)
        assert game.find(id='music_told').node().get('label') == 'Music off'
        music_is(game, False)
        off = segment(game, 3 * 60)
        s = off['end']
        eff = game.settings().get('effectsVolume', 100) / 100.0       # (the owner's own Sound effects volume)
        assert s['music_gain'] == 0 and abs(s['effects_gain'] - eff) < 0.01 and s['level'] > SILENT, (eff, s)
        assert settings_music(game)[0] is False, game.settings()
        # the pad's START: Music on again, the pad's line says START Music
        game.pad().press('start')
        expect(game.find(id='music_told')).visible(frames=60)
        assert game.find(id='music_told').node().get('label') == 'Music on'
        music_is(game, True)
        expect(game.find(id='replay/hints/start')).visible(frames=120)
        assert game.find(id='replay/hints/start').node().get('label') == 'Music'
        game.shot('replay-hints-pad')
        on2 = segment(game, 2 * 60)
        print(f'replay: the music voice a list: on {on1["per_list"]:.1f}, off {off["per_list"]:.1f}, on again '
              f'{on2["per_list"]:.1f}; jumps {on1["jumps"]} {off["jumps"]} {on2["jumps"]}; levels on '
              f'{on1["end"]["level"]}, off {s["level"]}')
        # the M key in the replay: off again
        game.key('M')
        music_is(game, False)
        assert s['music_voices'] > 0 and off['jumps'] == 0 and on2['jumps'] == 0, (on1, off, on2)
