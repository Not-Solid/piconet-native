# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The smoke test's part c, every course: each course of Course & Music's COURSE tab chosen as a player chooses it (the
D-pad to its card, A: "Race here"), and the demo behind the menu switched to it and racing there: `scene.course` is
the card's, not loading, the race's steps advancing for RUN_STEPS steps, and no storm of long frames on it. One line a
course: its number, name, the frames from A to the switch, the frames it raced, its long frames; then the totals.
Three games (the cards' first, second and last ten), so that each stays well under three minutes on a busy PC
(fifteen a game ran past the cap at WSL load 60: 9 s a switch).
  port/native/driver/drive smoke --part courses [--exe OUT]"""
import os
import time

from piconet_driver import expect

RUN_STEPS = 60        # the demo's steps raced on each course (a second of the race)
SWITCH_FRAMES = 1800  # the frames a switch may take
PARTS = 3             # the games the cards are walked in
STORM = 30            # long frames (over 50 ms) on one course's switch and run that make a storm said (NOTE)
STORM_SHARE = 0.5     # a storm that fails: more long frames than half its switch's and run's frames (a course slow
# throughout). On a PC other agents share, bursts of long frames come from their builds and games (the CPU, and the
# GPU, which WSL's load never shows): rep5 2026-11-21 had Surface Slide at 43 (WSL load 28-35) and Multiplex at 44
# (load 5.8) where quieter runs had 0-5; neither course is slow, so a burst is said with the load, not failed.


def cards_drawn(game):
    """[(id, number, label)] of the course cards drawn now, in the tree's order"""
    out = []
    for n in game.all(under='course_music/cards').nodes():
        key = n['id'].rsplit('/', 1)[1]
        if key.startswith('course_'):
            out.append((n['id'], int(key.split('_', 1)[1]), n.get('label')))
    return out


def walk(game, part, parts=PARTS, limit=None):
    game.wait(page='main', frames=1800)
    game.find(id='main/course_music').click()
    expect(game.find(id='course_music')).state('open')
    expect(game.find(id='course_music/tabs/course')).state('selected')
    count = game.find(id='course_music/cards').node()['count'] - 1     # (the list's rows less the shuffle card)
    # the list opens at the course chosen last (the owner's data: Lightning's row, its first drawn row 10): up to its
    # top first, by the list's own `first`, so that the walk down sees every card
    first, ups = game.find(id='course_music/cards').node().get('first', 0), 0
    while first:
        assert ups <= count, f'the course list stays at its row {first} after {ups} moves up:\n' + game.tree().outline()
        game.pad().press('dup')
        game.wait(still=5)
        first, ups = game.find(id='course_music/cards').node().get('first', 0), ups + 1
    lo, hi = count * part // parts, count * (part + 1) // parts
    hi = min(hi, lo + limit) if limit else hi
    order, seen, chosen = [], set(), []
    stuck = 0
    game.state()                                                       # (perf from here: the walk's own)
    t_all = time.monotonic()
    while len(chosen) < hi - lo:
        new = [c for c in cards_drawn(game) if c[1] not in seen]
        for c in new:
            seen.add(c[1])
            order.append(c)
        todo = [c for i, c in enumerate(order) if lo <= i < hi and c[1] not in chosen]
        drawn = {c[0] for c in cards_drawn(game)}
        todo = [c for c in todo if c[0] in drawn]
        if not todo:
            stuck = stuck + 1 if not new else 0
            assert stuck <= 8, (f'the course list showed no new card after {stuck} moves down; {len(order)} of '
                                f'{count} seen:\n' + game.tree().outline())
            game.pad().press('ddown')                                  # (the list scrolls with the focus)
            game.wait(still=5)
            continue
        cid, num, label = todo[0]
        t0, f0 = time.monotonic(), game.tree().frame
        card = game.find(id=cid)
        card.press()
        expect(card).state('selected')
        game.wait(state=[('scene.course', '==', num), ('scene.loading', '==', False), ('race.demo', '==', True)],
                  frames=SWITCH_FRAMES)
        s1 = game.state()
        f1 = s1['frame']
        game.wait(state=('frames.steps', '>=', s1['frames']['steps'] + RUN_STEPS), frames=RUN_STEPS * 4)
        s2 = game.state()
        longs = s1['perf']['long_frames'] + s2['perf']['long_frames']
        assert s2['scene']['course'] == num and s2['race'].get('racers', 0) > 0, (s2['scene'], s2['race'])
        load = os.getloadavg()[0]
        frames_here = s2['frame'] - f0
        assert longs <= max(STORM, STORM_SHARE * frames_here), (
            f'{label} ({num}): {longs} long frames of {frames_here} in its switch and run: slow throughout (the PC\'s '
            f'WSL load {load:.1f}): {s1["perf"]} {s2["perf"]}')
        if longs > STORM:
            print(f'courses: NOTE: {label} ({num}): a burst of {longs} long frames of {frames_here} in its switch and run '
                  f'(WSL load {load:.1f}; the GPU\'s other users unseen): said, not held against the course', flush=True)
        chosen.append(num)
        print(f'course {num:>2} {label or "?":<20} switched in {f1 - f0:>5} frames, raced {s2["frame"] - f1:>4} frames '
              f'({s2["race"].get("racers")} racers, the followed at {s2["race"].get("speed")} km/h), long frames '
              f'{longs}, max {max(s1["perf"]["frame_ms_max"], s2["perf"]["frame_ms_max"]):.0f} ms, commit '
              f'{s2["mem"].get("commit_mb")} MB, images {s2["mem"].get("images")}, '
              f'{time.monotonic() - t0:.1f} s, load {load:.1f}', flush=True)
    print(f'courses: {len(chosen)} of {count} in this game (cards {lo + 1}..{hi}) in {time.monotonic() - t_all:.1f} s',
          flush=True)
    game.pad().press('b')
    expect(game.find(id='course_music')).gone()
    game.wait(page='main')


def test_courses_first_third(game):
    walk(game, 0)


def test_courses_second_third(game):
    walk(game, 1)


def test_courses_last_third(game):
    walk(game, 2)
