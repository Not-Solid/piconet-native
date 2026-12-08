# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The start report on the real program (PROTOCOL.md "The start report"; app/app_report.h):
  port/native/driver/drive run port/native/driver/tests/real/test_start_report.py [--exe X] [--linux] [--size ..]
A hidden driver start's report says every unit, each "off" or "none" with the variable, word or rule that said so; the
same rows are the log's `start:` lines."""
import json
import os

UNITS = ('run', 'window', 'sound', 'pads', 'disc', 'paths', 'layout', 'updates', 'discord', 'lobby', 'mods', 'driver')
NAMED = ('RECOMP_NO_SHOW', 'AURORA_HIDDEN_WINDOW', 'APP_TEST_START_AS_PLAYER', 'PICONET_', 'SDL_', '--', 'settings.json',
         'Velopack', 'no window', 'headless', 'a start that says what it runs', 'portable.txt', 'X display', 'no Aurora')


def rows_of(game):
    r = game.report()
    return {row['unit']: row for row in r}, r


def test_hidden_start_says_every_unit(game):
    game.wait(still=30, frames=1800)                   # (the lazy units decide at their first frames)
    by, rows = rows_of(game)
    print(json.dumps(list(rows), indent=1, ensure_ascii=False))
    missing = [u for u in UNITS if u not in by]
    assert not missing, f'units with no row: {missing}; the report: {json.dumps(list(rows), ensure_ascii=False)}'
    for u, row in by.items():
        assert row['decided'] and row['why'] and row['at'] in ('start', 'first frame'), row
        if row['decided'] in ('off', 'none', 'hidden', 'muted', 'not asked', 'virtual only'):
            assert any(n in row['why'] for n in NAMED), f'{u} is {row["decided"]} without naming what said so: {row}'
    assert by['driver']['decided'] == 'attached'
    assert by['run']['decided'] == "a player's start"
    assert by['updates']['decided'] == 'off' and by['lobby']['decided'] == 'none'
    if game.hello['platform'] == 'windows':           # (hidden: RECOMP_NO_SHOW, AURORA_HIDDEN_WINDOW)
        assert by['window']['decided'] == 'hidden' and by['discord']['decided'] == 'off', (by['window'], by['discord'])
        assert by['pads']['decided'] == 'virtual only'
    else:                                              # (shown in the wrapper's own X display, to nobody)
        assert by['window']['decided'] == 'shown', by['window']
        assert by['discord']['decided'] == 'on' and 'PICONET_DISCORD_PIPE' in by['discord']['why'], by['discord']
    with open(game.trace.log_path, encoding='utf-8', errors='replace') as f:
        log = f.read()
    for row in rows:                                   # (each row is one log line, in every run)
        line = f'start: {row["unit"]}: {row["decided"]}: {row["why"]}'
        assert line in log, f'not in the log: {line}'


def _norm(row, game):
    """a row's words with this game's own folders taken out (two starts differ by their sandboxes)"""
    why = row['why']
    for p in (game.sandbox.path if game.sandbox else None, (game.start_info or {}).get('program_dir')):
        if p:
            for form in (p, p.replace('/mnt/d/', 'D:\\').replace('/', '\\')):
                why = why.replace(form, '<folder>')
    import re
    why = re.sub(r'\d{4}-\d{6}-[^\\/ ]+-[0-9a-f]{6}', '<run>', why)
    return row['decided'], why


AS_PLAYER = {'run', 'pads', 'updates', 'discord', 'lobby'}    # (what APP_TEST_START_AS_PLAYER exists to change)


def _rows(opts, env, name):
    from piconet_driver import Game
    o = dict(opts, env=dict(opts.get('env') or {}, **env), pictures='off')
    out = os.path.join(os.environ.get('DRIVE_TMP') or os.path.expanduser('~/projects/mode-notes/driver-runs'),
                       'start-report-' + name + '-' + os.urandom(3).hex())
    with Game.start(name=name, trace=out, **o) as g:
        g.wait(still=30, frames=1800)
        rows = list(g.report())
        print(name, json.dumps(rows, indent=1, ensure_ascii=False))
        return {r['unit']: _norm(r, g) for r in rows}


def test_as_player_changes_exactly_its_rows():
    """two hidden starts, one game at a time: as they are, and with APP_TEST_START_AS_PLAYER=1. On Linux the driver's
    start is shown in the wrapper's own display; RECOMP_NO_SHOW=1 is given to both there, since the switch exists only
    beside it (entry_cpu.c)"""
    opts = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
    base = {'RECOMP_NO_SHOW': '1'} if opts.get('linux') else {}
    hidden = _rows(opts, base, 'hidden')
    player = _rows(opts, dict(base, APP_TEST_START_AS_PLAYER='1'), 'as-player')
    changed = {u for u in set(hidden) | set(player) if hidden.get(u) != player.get(u)}
    want = AS_PLAYER
    if opts.get('linux'):     # (a hidden Linux run has no window at all: updates "a headless run" in both; Discord
        want = AS_PLAYER - {'updates', 'discord'}   # the test's endpoint in both, PICONET_DISCORD_PIPE taken first)
    assert changed == want, (f'APP_TEST_START_AS_PLAYER changed {sorted(changed)}, it should change '
                                  f'{sorted(want)}:\n' + '\n'.join(f'  {u}: {hidden.get(u)} -> {player.get(u)}'
                                                                    for u in sorted(changed | want)))
    assert 'APP_TEST_START_AS_PLAYER' in player['pads'][1] and 'APP_TEST_START_AS_PLAYER' in player['run'][1]
