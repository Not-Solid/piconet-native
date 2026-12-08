# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Options > SOUND: the group SPATIAL AUDIO, its first row Spatial audio (Stereo / Headphones / 5.1 / 7.1, the owner's
names, 2026-12-08) and Acoustics (On / Off, live). A speaker layout the open sound device cannot play is shown greyed and cannot be chosen
(the pad's steps pass over it, a click on it does nothing), and the row's line says the device's channels. Each test
is a start of its own: SDL's dummy device opened (APP_SOUND_OPEN_MUTED: nothing heard) as a device of N channels
(--sound-device-channels N), with the settings a player could have saved. Judged by the tree (the row's value, each
value's node `spatial_audio.N` and its state, the line) and settings.json. A picture of the page each.
  port/native/driver/drive run port/native/driver/tests/tree/test_spatial_audio.py -k NAME --exe OUT"""
import json
import os

from piconet_driver import expect
from piconet_driver.game import Game

ROW = 'options/sound/spatial_audio'
VALUES = ['Stereo', 'Headphones', '5.1', '7.1']


def start(name, channels=None, settings=None):
    o = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
    env = dict(o.pop('env', None) or {})
    env['APP_SOUND_OPEN_MUTED'] = '1'     # (the dummy device opened, at gain 0: its channels are the row's)
    args = list(o.pop('args', None) or [])
    if channels:
        args += ['--sound-device-channels', str(channels)]
    s = dict(o.pop('settings', None) or {})
    s.update(settings or {})
    return Game.start(name=name, env=env, args=args, settings=s or None, **o)


def sound_page(game):
    game.wait(page='main')
    game.row('OPTIONS').press()
    game.wait(page='options')
    game.find(id='options/tabs/sound').click()
    expect(game.find(id='options/tabs/sound')).state('selected')
    game.wait(still=10)


def values(game):
    """{value's words: its states} of the row's value nodes (said only while some value is shut); {} none said"""
    t = game.tree()
    out = {}
    for k in range(len(VALUES)):
        for n in t.find(id=f'{ROW}.{k}'):
            out[n.get('label')] = n.get('is') or []
    return out


def focus(game):
    """the pointer over the row's label (its left end): the row takes the focus, nothing changes"""
    r = game.tree().find(id=ROW)[0].get('rect')
    game.mouse.move(r[0] + 0.01, (r[1] + r[3]) / 2)
    expect(game.find(id=ROW)).focused()
    game.wait(still=5)


def line(game):
    n = game.tree().find(id='options/sound/line')
    return n[0].get('label') if n else None


def heading_over_row(game):
    """the heading SPATIAL AUDIO stands right above the row, at the end of the page (Console sound above it)"""
    t = game.tree()
    ids = [n.get('id') for n in t.nodes if (n.get('id') or '').startswith('options/sound/')
           and '.' not in (n.get('id') or '').rsplit('/', 1)[-1]]
    head = [n for n in t.nodes if n.get('role') == 'text' and n.get('label') == 'SPATIAL AUDIO']
    assert len(head) == 1, t.outline()
    hid = head[0].get('id')
    assert hid in ids and ids.index(hid) + 1 == ids.index(ROW), ids
    assert ids.index('options/sound/console_sound') < ids.index(hid), ids


def test_stereo_device():
    """a 2-channel device: Stereo by default, 5.1 and 7.1 greyed, the line says the device's 2 channels; Headphones
    chosen and saved; Right at Headphones and a click on 5.1 change nothing"""
    with start('spatial-stereo-device') as game:
        sound_page(game)
        heading_over_row(game)
        row = game.find(id=ROW)
        expect(row).value('Stereo')
        game.wait(still=5)
        v = values(game)
        assert v and 'disabled' in v['5.1'] and 'disabled' in v['7.1'], v
        assert 'disabled' not in v['Stereo'] and 'disabled' not in v['Headphones'], v
        assert 'selected' in v['Stereo'], v
        focus(game)                                   # (the row's line is the page's while it has the focus)
        assert line(game) == 'Your sound device has 2 channels.', line(game)
        game.shot('sound-stereo-device-stereo')
        row.set('Headphones')
        expect(row).value('Headphones')
        game.pad().press('dright')                    # (5.1 cannot be chosen: the value stays)
        game.wait(still=10)
        expect(row).value('Headphones')
        n = game.tree().find(id=f'{ROW}.2')[0]        # a click on 5.1's segment: nothing
        r = n.get('rect')
        game.mouse.click((r[0] + r[2]) / 2, (r[1] + r[3]) / 2)
        game.wait(still=10)
        expect(row).value('Headphones')
        game.shot('sound-stereo-device-headphones')
        game.wait(still=30)
        s = game.settings()
        assert s.get('spatialAudio') == 'headphones', {k: v for k, v in s.items() if 'patial' in k or 'urround' in k}
        assert 'surround' not in s, s.get('surround')


def test_eight_channels():
    """an 8-channel device: every value can be chosen (no value node said); 7.1 chosen and saved"""
    with start('spatial-eight-channels', channels=8) as game:
        sound_page(game)
        row = game.find(id=ROW)
        expect(row).value('Stereo')
        game.wait(still=5)
        assert values(game) == {}, values(game)
        row.set('7.1')
        expect(row).value('7.1')
        game.wait(still=30)
        assert game.settings().get('spatialAudio') == '7.1'
        game.shot('sound-eight-channels-7.1')


def test_six_channels():
    """a 6-channel device (5.1): 5.1 can be chosen, 7.1 greyed; the line says 6 channels"""
    with start('spatial-six-channels', channels=6) as game:
        sound_page(game)
        row = game.find(id=ROW)
        row.set('5.1')
        expect(row).value('5.1')
        game.pad().press('dright')                    # (7.1 cannot be chosen)
        game.wait(still=10)
        expect(row).value('5.1')
        v = values(game)
        assert 'disabled' in v['7.1'] and 'disabled' not in v['5.1'] and 'selected' in v['5.1'], v
        assert line(game) == 'Your sound device has 6 channels.', line(game)
        game.wait(still=30)
        assert game.settings().get('spatialAudio') == '5.1'
        game.shot('sound-six-channels-5.1')


def test_saved_choice_kept():
    """7.1 saved, the device now stereo (the receiver unplugged): the row shows 7.1 greyed, the line says what plays,
    the saved choice is not rewritten; Left takes Headphones"""
    with start('spatial-saved-kept', settings={'spatialAudio': '7.1'}) as game:
        sound_page(game)
        row = game.find(id=ROW)
        expect(row).value('7.1')
        focus(game)
        v = values(game)
        assert 'disabled' in v['7.1'] and 'selected' in v['7.1'], v
        assert line(game) == 'Your sound device has 2 channels: Stereo plays.', line(game)
        game.shot('sound-saved-7.1-on-stereo')
        assert game.settings().get('spatialAudio') == '7.1'
        game.pad().press('dleft')                     # (5.1 is passed over: Headphones)
        game.wait(still=10)
        expect(row).value('Headphones')
        game.wait(still=30)
        assert game.settings().get('spatialAudio') == 'headphones'


def test_old_surround_key():
    """a settings.json of 0.7.50's unreleased builds ("surround": "auto"): read as nothing, the row Stereo"""
    with start('spatial-old-key', settings={'surround': 'auto'}) as game:
        sound_page(game)
        expect(game.find(id=ROW)).value('Stereo')


def log_text(game):
    with open(game.trace.log_path, 'rb') as f:
        return f.read().decode('utf-8', 'replace')


def log_waits(game, words, after=0, steps=60):
    """advance until the log holds WORDS past byte AFTER (a bake takes seconds: at most STEPS x 60 frames)"""
    for _ in range(steps):
        t = log_text(game)
        if words in t[after:]:
            return t.index(words, after)
        game.advance(60)
    raise AssertionError(f'the log never said {words!r}; its acoustics lines: '
                         + '\n'.join(l for l in log_text(game)[after:].splitlines() if 'acoustics' in l)[-3000:])


def test_acoustics_live():
    """Acoustics (On / Off, Off by default) under Spatial audio: On in Options turns them on at once (the log says so,
    the menu's drive then bakes its course and plays it), Off turns them off at once (no acoustics in the drive after)"""
    with start('spatial-acoustics-live') as game:
        sound_page(game)
        row = game.find(id='options/sound/acoustics')
        expect(row).value('Off')
        t = game.tree()
        ids = [n.get('id') for n in t.nodes if (n.get('id') or '').startswith('options/sound/')]
        assert ids.index(ROW) + 1 == ids.index('options/sound/acoustics'), ids
        row.set('On')
        expect(row).state('checked')
        game.shot('sound-acoustics-on')
        on_at = log_waits(game, "sound: acoustics: turned on (Options' Acoustics)")
        game.wait(still=30)
        assert game.settings().get('acoustics') is True
        game.pad().press('b')
        game.wait(page='main')
        game.pad().press('x')                         # the menu's drive: a race heard
        game.wait(page='drive', frames=600)
        log_waits(game, 'sound: acoustics: on: the player drives', on_at)
        ready = log_waits(game, 'ready after', on_at)
        game.advance(120)
        game.pad().press('start')
        game.wait(page='main', frames=600)
        game.row('OPTIONS').press()
        game.wait(page='options')
        game.find(id='options/tabs/sound').click()
        row = game.find(id='options/sound/acoustics')
        row.set('Off')
        off_at = log_waits(game, "sound: acoustics: turned off (Options' Acoustics)", ready)
        game.wait(still=30)
        assert game.settings().get('acoustics') is False
        game.shot('sound-acoustics-off')
        game.pad().press('b')
        game.wait(page='main')
        game.pad().press('x')
        game.wait(page='drive', frames=600)
        game.advance(300)
        after = log_text(game)[off_at:]
        assert 'sound: acoustics: on:' not in after, [l for l in after.splitlines() if 'acoustics' in l]
