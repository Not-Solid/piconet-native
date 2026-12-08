# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A game's health, the smoke test's part f (handbook/driver.md "The smoke test"): at a game's start the memory and the
frame times are read once (`begin`, the start's own cost then said apart), at its end (`end`) read again and held to
bounds chosen from measured runs; the log is read for the words a crash, a hang, a failed assert or a full image pool
print; then `quit`, and the end must be clean: exit code 0 and the process gone. Every number is printed, so the
bounds can be checked against what a run saw (`drive smoke` prints them in its table's notes).

The bounds (BOUNDS) come from the measurements in handbook/driver.md "The smoke test"; a part may give its own
(a module's HEALTH = {...} beside START)."""
import os
import time

# The log's words for what must never happen in a smoke game: each is a line's beginning or a phrase only that event
# prints (app_crash.c, app_hang.c, app_os.c app_fail, menu_gx.c's pool). A word here is never one a test prints.
BAD_WORDS = (
    ('a crash', 'crash: the program stopped'),
    ('a crash', 'crash: no dump:'),
    ('a crash', 'crash: no dump and no box'),
    ('a stop', 'app: STOP:'),
    ('a hang', 'hang: the program ends now'),
    ('a hang', "hang: the game's thread has run no frame"),
    ('a failed assert', 'Assertion failed'),
    ('a failed assert', 'assertion failed'),
    ('a panic', 'OSPanic'),
    ('a full image pool', 'no image slot left'),
    # (render1-a3s28, decision 51's S2) printed only once render1-s10a arms it (texture.cpp LiveReadFails): a texel or palette
    # read of bytes the game wrote after the stream point, with no snapshot of its pages
    ('a live read past the stream', '[aurora-tex] LIVE READ PAST THE STREAM'),
    # (render1-s10h, gfx_fzr.c) a packet's mark reached the FIFO out of its race's order: the reader reads a loss
    ('packet marks out of order', 'PACKET MARKS OUT OF ORDER'),
)

# Measured 2026-11-21, with room. Windows (rep5, 44 games): commit at the end at most 2242 MB, the working set 2072 MB,
# growth in a test 1113 MB (courses: 30 course loads), 200 of 1024 image slots, the end 0.7-2.9 s after quit, the
# longest frame 1279 ms (a busy PC), long frames at most 103 in 15500 frames. With the owner's data (--owner-data) the
# start holds more (commit 1560 MB at rest, not 1110) and the course walk grew 1605 MB, to 3166. Linux (lavapipe, 7 games): commit 2848 MB,
# growth 2324 MB (its start's memory is read before Aurora is up), the longest frame 2992 ms, the end 12-16 s.
BOUNDS = {
    'windows': {'commit_mb': 4000, 'host_mb': 3000, 'grow_mb': 2000, 'long_frames': 60, 'long_share': 0.15,
                'frame_ms_max': 4000, 'cold_commit_mb': 5000, 'cold_grow_mb': 3000,
                'images_free': 1, 'quit_s': 10, 'quit_note_s': 10},
    'linux': {'commit_mb': 6000, 'host_mb': 5000, 'grow_mb': 3500, 'long_frames': 120, 'long_share': 0.5,
              'frame_ms_max': 20000, 'cold_commit_mb': 6000, 'cold_grow_mb': 3500,
              'images_free': 1, 'quit_s': 90, 'quit_note_s': 10},
}
# quit_s: how long the end may take after `quit` before it is not clean. On Linux (lavapipe, no whole cache) the
# program's end draws every picture its presenter still holds (the log's "catch-up: ... frames waiting behind it",
# hundreds after a short game, each pipeline compiled first) before the process ends: a player's quit there takes
# tens of seconds. A program finding (handbook/driver.md "Known open"), said by every end past quit_note_s, never
# hidden: the end is still bounded and must still be exit 0.


def _mem(state):
    m = state.get('mem') or {}
    return {k: m.get(k) for k in ('host_mb', 'commit_mb', 'images', 'images_pool')}


def begin(game):
    """the start's own numbers, once its first page stands still (30 frames): the frame times so far (the start's, taken apart from the test's: `state` reads them
    since the last read) and the memory now"""
    game.wait(still=30, frames=1800)        # (the start up to its first page at rest: its loads are the start's)
    s = game.state()
    game.health = {'start': {'frame': s.get('frame'), 'perf': dict(s.get('perf') or {}), 'mem': _mem(s)}}
    game.perf_reset()                       # (the test's frame times from here, every `state` read's summed)
    return game.health['start']


def _cold_start(path):
    """app_prepgfx.c's start line, when it says the plain look was not prepared: the line, else None"""
    try:
        with open(path, 'rb') as f:
            head = f.read(400_000).decode('utf-8', errors='replace')
    except OSError:
        return None
    for line in head.splitlines():
        if 'prepgfx: the graphics cache in' in line and 'plain not prepared' in line:
            return 'prepgfx: plain not prepared'
    return None


def log_words(path, start=0):
    """[(what, line)] of the bad words in the log at PATH (from byte START)"""
    found = []
    try:
        with open(path, 'rb') as f:
            f.seek(start)
            text = f.read().decode('utf-8', errors='replace')
    except OSError:
        return found
    for line in text.splitlines():
        for what, word in BAD_WORDS:
            if word in line:
                found.append((what, line.strip()[:300]))
                break
    return found


def end(game, bounds=None):
    """the end's numbers held to BOUNDS (the platform's, a part's own merged in), the log read, then quit and the end
    checked clean. Returns the numbers; raises AssertionError with every number when one is out"""
    plat = 'linux' if game.hello.get('platform') == 'linux' else 'windows'
    b = dict(BOUNDS[plat], **(bounds or {}))
    # a cold cache (--size's runtime, testsize-rt-1, CHECK RULES; Linux): the graphics are prepared during the test, on
    # threads of their own, and what they compile stays in memory: at 2560x1440 the course walk's commit grew 1794 MB
    # (1178 to 2972; 3347 at its top) where a prepared cache's grew 1113 at most. Its own bounds, said.
    cold = _cold_start(game.trace.log_path)
    if cold:
        b['commit_mb'], b['grow_mb'] = b['cold_commit_mb'], b['cold_grow_mb']
        print(f'health: the graphics were not prepared at the start ({cold}): their preparation\'s memory is the '
              f'test\'s; the bounds: commit {b["commit_mb"]} MB, growth {b["grow_mb"]} MB', flush=True)
    s = game.state()
    perf, mem = dict(game.perf_seen), _mem(s)          # (the whole test's: every read's frame times summed)
    start = (getattr(game, 'health', None) or {}).get('start') or {}
    m0 = start.get('mem') or {}
    out = {'frames': s.get('frame', 0) - (start.get('frame') or 0), 'perf': perf, 'mem': mem, 'mem_start': m0,
           'start_perf': start.get('perf')}
    bad = []
    for k in ('commit_mb', 'host_mb'):
        if mem.get(k) is None:
            bad.append(f'mem.{k}: the program did not say it')
        elif mem[k] > b[k]:
            bad.append(f'mem.{k} {mem[k]} MB over its bound {b[k]} MB')
    if mem.get('commit_mb') is not None and m0.get('commit_mb') is not None:
        out['grew_mb'] = round(mem['commit_mb'] - m0['commit_mb'], 1)
        if out['grew_mb'] > b['grow_mb']:
            bad.append(f'mem.commit_mb grew {out["grew_mb"]} MB in the test (from {m0["commit_mb"]}), over {b["grow_mb"]} MB')
    if mem.get('images') is not None and mem.get('images_pool'):
        if mem['images_pool'] - mem['images'] < b['images_free']:
            bad.append(f'mem.images {mem["images"]} of {mem["images_pool"]}: the image pool is full')
    # long frames: a few always (a start's loads, a course's), and on a PC other agents share, a burst whenever
    # their builds or games take the CPU or the GPU (rep5: up to 101 in a lap of 6409 frames, 13 in a start of 114);
    # what is held against the program is a game slow throughout: more than LONG_FRAMES and LONG_SHARE of its frames
    lf_bound = round(b['long_frames'] + b['long_share'] * (perf.get('frames') or 0))
    if perf.get('long_frames', 0) > lf_bound:
        bad.append(f'perf.long_frames {perf["long_frames"]} over {perf.get("frames")} frames, over its bound {lf_bound} '
                   f'({b["long_frames"]} + {b["long_share"]:.0%} of the frames)')
    if perf.get('frame_ms_max', 0) > b['frame_ms_max']:
        bad.append(f'perf.frame_ms_max {perf["frame_ms_max"]} ms over its bound {b["frame_ms_max"]} ms')
    words = log_words(game.trace.log_path)
    if words:
        bad += [f'the log says {what}: {line}' for what, line in words[:5]]
    print(f'health: frames {out["frames"]}, perf {perf}, mem {mem} (at the start {m0}; the start\'s perf '
          f'{start.get("perf")})', flush=True)
    assert not bad, 'the game\'s health:\n  ' + '\n  '.join(bad) + f'\n  bounds {b}'
    # the end: quit, a clean exit, the process gone (the sandbox kept until that is known)
    t0 = time.monotonic()
    e = game.close(passed=False, quit_wait_s=b['quit_s'])
    out['end'] = {k: e.get(k) for k in ('quit', 'exit_after_quit', 'game_gone')}
    out['end']['seconds'] = round(time.monotonic() - t0, 1)
    if out['end']['seconds'] > b['quit_note_s']:
        print(f'health: NOTE (a program finding, expected on {plat}): the end took {out["end"]["seconds"]} s after quit '
              f'(the presenter draws what it still holds first: "catch-up" in the log)', flush=True)
    gone = e.get('game_gone')
    rc = e.get('exit_after_quit')
    assert e.get('quit') == 'asked' and rc == 0 and gone, (
        f'the end was not clean: quit {e.get("quit")!r}, exit {rc!r} after it, gone {gone!r} ({game._end_words(e)}); '
        f'the log\'s last lines:\n{game.log_tail(15)}')
    if game.sandbox and os.path.isdir(game.sandbox.path):
        ok, why = game.sandbox.remove()
        e['sandbox'] = 'deleted' if ok else f'kept: {why}'
    print(f'health: quit, exit 0, the process gone in {out["end"]["seconds"]} s', flush=True)
    return out
