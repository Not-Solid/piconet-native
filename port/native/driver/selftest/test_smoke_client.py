# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The client parts the smoke test needs (milestone 4): settings merged into settings.json before a start (Game.start
settings=, a module's START['settings']), never the player's key; the Linux start's --owner-data and its warm cache
(the staging only: no Linux game); --repeat's table; the smoke test's table and its health check."""
import json
import os
import subprocess

from helpers import DRIVE, fails, has, tmp
from piconet_driver import StartError, health, start as st
from piconet_driver import runner


def test_settings_are_merged_before_the_start():
    from piconet_driver import Game
    with Game.start(fake={}, trace=os.path.join(tmp('settings'), 'trace'), name='settings', pictures='off',
                    settings={'reducedMotion': True, 'showFrameRate': True}) as g:
        s = g.settings()
        assert s['reducedMotion'] is True and s['showFrameRate'] is True and s['discPath'], s


def test_settings_never_take_the_players_key():
    from piconet_driver import Game
    for bad, word in (({'playerKey': 'x'}, 'playerKey'), ({'discPath': 'C:/x.iso'}, 'discPath'), (['a'], 'dict')):
        e = fails(StartError, Game.start, fake={}, trace=os.path.join(tmp('nokey'), 'trace'), name='nokey',
                  pictures='off', settings=bad)
        has(e.message, word, 'No game was started')


def test_settings_merge_into_an_existing_file_and_keep_the_rest():
    d = tmp('merge')
    p = os.path.join(d, 'settings.json')
    with open(p, 'w') as f:
        json.dump({'playerKey': 'secret', 'recordPractice': False, 'demoCourse': 3}, f)
    st.settings_disc(p, 'D:/disc.iso', {'recordPractice': True})
    with open(p) as f:
        s = json.load(f)
    assert s == {'recordPractice': True, 'demoCourse': 3, 'discPath': 'D:/disc.iso'}, sorted(s)


def test_a_staged_copy_has_no_players_key():
    """the owner's copy as stage_windows / the Linux start write it back (settings_disc, no test settings): every other
    member kept, the player's key gone"""
    d = tmp('stagedkey')
    p = os.path.join(d, 'data', 'settings.json')
    os.makedirs(os.path.dirname(p))
    with open(p, 'w') as f:
        json.dump({'playerKey': 'secret', 'hdr': True, 'racer': {'name': 'X'}}, f)
    st.settings_disc(p, st.DISC_WIN)
    with open(p) as f:
        s = json.load(f)
    assert 'playerKey' not in s, sorted(s)
    assert s == {'hdr': True, 'racer': {'name': 'X'}, 'discPath': st.DISC_WIN}, sorted(s)


MODULE_SETTINGS = '''
START = {'settings': {'recordPractice': True}}

def test_reads_its_settings(game):
    assert game.settings()['recordPractice'] is True, game.settings()
'''


def test_a_modules_start_gives_settings():
    d = tmp('modsettings')
    with open(os.path.join(d, 'test_mod.py'), 'w') as f:
        f.write(MODULE_SETTINGS)
    out = subprocess.run([DRIVE, 'run', d, '--fake', '--pictures', 'off', '--out', os.path.join(d, 'run')],
                         capture_output=True, text=True, timeout=120)
    assert out.returncode == 0, out.stdout + out.stderr
    has(out.stdout, 'PASS  test_mod.py::test_reads_its_settings', '1 of 1 passed')


FLAKY = '''
import os
COUNT = os.path.join(os.path.dirname(__file__), 'count')

def test_steady(game):
    game.advance(3)

def test_every_other(game):
    n = int(open(COUNT).read()) if os.path.exists(COUNT) else 0
    open(COUNT, 'w').write(str(n + 1))
    assert n % 2 == 0, f'run {n + 1} fails on purpose'
'''


def test_repeat_measures_each_test():
    d = tmp('repeat')
    with open(os.path.join(d, 'test_flaky.py'), 'w') as f:
        f.write(FLAKY)
    out = os.path.join(d, 'run')
    r = subprocess.run([DRIVE, 'run', os.path.join(d, 'test_flaky.py'), '--fake', '--pictures', 'off', '--out', out,
                        '--repeat', '3'], capture_output=True, text=True, timeout=180)
    assert r.returncode == 1, r.stdout + r.stderr
    has(r.stdout, '--repeat: run 3 of 3', 'test_flaky.py::test_steady', ' 3 of 3 ', 'test_flaky.py::test_every_other',
        ' 2 of 3 ', 'failed: ', 'run 2 fails on purpose')
    table = open(os.path.join(out, 'repeat.txt')).read()
    assert 'seconds min / median / max' in table and os.path.isdir(os.path.join(out, 'r3')), table
    assert runner.stats([3, 1, 2]) == (1, 2, 3) and runner.stats([4, 1, 2, 3]) == (1, 2.5, 4)
    assert runner.stats([]) == (None, None, None)


def test_smoke_table_says_each_part():
    rows = {'boot': [{'passed': True, 'frames': 100, 'seconds': 9.5, 'traces': ['/r/boot'], 'tests': '1/1'}],
            'lap': [{'passed': False, 'frames': 50, 'seconds': 3.0, 'traces': ['/r/lap/t'], 'tests': '0/1'}],
            'online': []}
    lines = runner.smoke_table(rows, 1, 12.5)
    text = '\n'.join(lines)
    has(text, 'boot', 'pass', '/r/boot', 'lap', 'FAIL', '/r/lap/t', 'online', 'not run', 'drive smoke: FAIL in 12.5 s')
    rows = {'boot': [rows['boot'][0], dict(rows['boot'][0], passed=False, seconds=11.0, traces=['/r2/boot'])]}
    text = '\n'.join(runner.smoke_table(rows, 2, 30))
    has(text, ' 1 of 2 ', '9.5 /    10.2 /    11.0', 'failed: /r2/boot', 'FAIL')
    mod = runner.smoke_parts()
    names = [p[0] for p in mod.PARTS]
    assert set(mod.LAND) <= set(names) and len(set(names)) == len(names), (names, mod.LAND)
    for p in mod.PARTS:
        for f in p[1]:
            assert os.path.isfile(os.path.join(os.path.dirname(runner.SMOKE), f)), f


def test_health_reads_the_bad_words():
    d = tmp('health')
    p = os.path.join(d, 'game.log')
    with open(p, 'w') as f:
        f.write('menu: frame 3: page 1\ncrash: no dump writer made ahead (error 5): one is started at a crash\n'
                'menu_gx: no image slot left (512, garage asking)\nhang: the program ends now: no frame\n')
    found = health.log_words(p)
    assert [w for w, _ in found] == ['a full image pool', 'a hang'], found


def test_a_cold_start_is_known_from_its_log():
    d = tmp('cold')
    p = os.path.join(d, 'game.log')
    with open(p, 'w') as f:
        f.write('app: prepgfx: the graphics cache in D:\\x\\aur: plain not prepared, rays off (not prepared)\n')
    assert health._cold_start(p)
    with open(p, 'w') as f:
        f.write('app: prepgfx: the graphics cache in D:\\x\\aur: plain prepared, rays off (not prepared)\n')
    assert health._cold_start(p) is None


def test_frame_times_of_every_read_are_summed():
    """each `state` says the frame times from frame `since` (the read before) to its `frame`: the whole test's are
    their sum (health reads it), so a test's own reads never hide a long frame from the health part"""
    from piconet_driver.game import Game
    g = Game()
    for p, frame in (({'frame_ms_mean': 16.0, 'frame_ms_max': 20, 'long_frames': 0, 'since': 30}, 130),
                     ({'frame_ms_mean': 20.0, 'frame_ms_max': 400, 'long_frames': 3, 'since': 130}, 230),
                     ({'since': 230}, 230), (None, 240), ({'since': 240}, None)):
        g._perf_add(p, frame)
    assert g.perf_seen == {'frames': 200, 'frame_ms_mean': 18.0, 'frame_ms_max': 400, 'long_frames': 3}, g.perf_seen
    g.perf_reset()
    assert g.perf_seen['frames'] == 0 and g.perf_seen['long_frames'] == 0


def test_linux_owner_data_and_warm_cache_are_staged():
    """the Linux start's staging with --owner-data and settings (stand-ins for the runtime, the wrapper, the program
    and the owner's data; no game is started): --data names the copy, its settings.json has the disc and the
    settings, the whole cache of this runtime is copied where the program takes it"""
    d = tmp('linuxstage')
    rt, owner, warm = os.path.join(d, 'rt'), os.path.join(d, 'owner'), os.path.join(d, 'warm')
    os.makedirs(os.path.join(rt, 'fonts'))
    for f in ('libaurora-present.so',):
        open(os.path.join(rt, f), 'w').write(f)
    os.makedirs(os.path.join(owner, 'Replays'))
    open(os.path.join(owner, 'Replays', 'a.fzrp'), 'w').write('x')
    json.dump({'playerKey': 'k', 'demoCourse': 5}, open(os.path.join(owner, 'settings.json'), 'w'))
    prog = os.path.join(d, 'piconet-native')
    open(prog, 'w').write('#!/bin/sh\n')
    wrap = os.path.join(d, 'xwrap.sh')
    open(wrap, 'w').write('#!/bin/sh\n')
    os.chmod(wrap, 0o755)
    saved = (st.LINUX_RT, st.OWNER_DATA, st.XWRAP, st.LINUX_WARM_ROOT)
    st.LINUX_RT, st.OWNER_DATA, st.XWRAP, st.LINUX_WARM_ROOT = rt, owner, wrap, warm
    try:
        sb = st.Sandbox(os.path.join(d, 'sb'), 'one', 'tok1')
        argv, out, info = st.linux_start(sb, ['--driver', '1'], prog, owner_data=True, settings={'recordPractice': True})
        data = os.path.join(sb.path, 'data')
        assert argv[argv.index('--data') + 1] == data, argv
        s = json.load(open(os.path.join(data, 'settings.json')))
        assert s['recordPractice'] is True and s['demoCourse'] == 5 and s['discPath'] == st.DISC_LINUX, sorted(s)
        assert os.path.isfile(os.path.join(data, 'Replays', 'a.fzrp'))
        has(info['cache'], 'cold', 'drive warm-linux')
        whole, partial = st.linux_warm_dir()
        os.makedirs(partial)                                  # (a partial cache: drive warm-linux's runs only go on from it)
        open(os.path.join(partial, 'part.bin'), 'w').write('p')
        sbp = st.Sandbox(os.path.join(d, 'sb'), 'part', 'tokp')
        argv, out, info = st.linux_start(sbp, ['--driver', '1'], prog)
        has(info['cache'], 'cold')
        assert not os.path.exists(os.path.join(sbp.path, 'local', 'cache', 'piconet', 'aur', 'part.bin'))
        st.warming[0] = True
        try:
            sbq = st.Sandbox(os.path.join(d, 'sb'), 'partw', 'tokq')
            argv, out, info = st.linux_start(sbq, ['--driver', '1'], prog)
        finally:
            st.warming[0] = False
        has(info['cache'], 'partial')
        assert os.path.isfile(os.path.join(sbq.path, 'local', 'cache', 'piconet', 'aur', 'part.bin'))
        os.makedirs(whole)
        open(os.path.join(whole, 'pipelines-plain.stamp'), 'w').write('s')
        open(os.path.join(whole, 'dawn.bin'), 'w').write('d')
        sb2 = st.Sandbox(os.path.join(d, 'sb'), 'two', 'tok2')
        argv, out, info = st.linux_start(sb2, ['--driver', '1'], prog)
        has(info['cache'], 'warm')
        assert os.path.isfile(os.path.join(sb2.path, 'local', 'cache', 'piconet', 'aur', 'dawn.bin'))
        assert '--data' not in argv
    finally:
        st.LINUX_RT, st.OWNER_DATA, st.XWRAP, st.LINUX_WARM_ROOT = saved


def test_game_lock_is_held_for_a_game_and_waited_for():
    """DRIVE_GAME_LOCK: one game at a time for the agents of one slot; a second waits, said, until the first ends"""
    import time
    d = tmp('gamelock')
    lock = os.path.join(d, 'slot.lock')
    assert st.take_game_lock(None) is None or os.environ.get('DRIVE_GAME_LOCK')
    holder = subprocess.Popen(['flock', lock, 'sleep', '1.5'])
    t0 = time.monotonic()
    while not os.path.exists(lock) and time.monotonic() - t0 < 5:
        time.sleep(0.05)
    time.sleep(0.2)
    f = st.take_game_lock(lock)
    waited = time.monotonic() - t0
    holder.wait(5)
    try:
        assert waited >= 1.0, f'the lock was taken after {waited:.2f} s while another held it'
    finally:
        st.give_game_lock(f)
    g = st.take_game_lock(lock)              # (free again at once)
    st.give_game_lock(g)
