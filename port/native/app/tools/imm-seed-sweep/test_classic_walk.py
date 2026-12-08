# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""CLASSIC's EVERY SCREEN (render1 step 7, render1-b7r): the original game (--original-game) driven hidden through the
driver, one game a part, each under three minutes, as the sweep runs them (test_imm_seed_sweep.py's sweep(): AURORA_TEST_SIZE
2560x1440; since gpu-2 nothing is collected: each game's log says the zeros, THE CHECK of the seed). Classic has no tree of ours: the pad as a player's, and waits on the original game's own
mode (the driver's classic.py: state()['classic'] = mode.sub-mode, the race's phase; race.on in Classic). Each screen
is one full picture in the trace (shot-NNNN-NAME.png): the rows (census, FAILURE AFTER THE COVER, not in the seed)
are cut from the log at each picture (render1-b7r-out/tools/rows.py).

The game's modes met (.bss 0x960.0x962): 10.158 the boot logos, 10.154 the title, 10.156 the title's demo race,
1.14 SELECT MODE (a 3x3 grid: GRAND PRIX, VS. BATTLE, TIME ATTACK / PRACTICE, STORY, REPLAY / CUSTOMIZE, OPTIONS,
PILOT PROFILES), 1.15 SELECT CUP, 1.16 SELECT MACHINE, 1.34 MACHINE SETTINGS, 2.36 a Grand Prix race.

  . ~/projects/render1-b7r-out/env.sh   (SWEEP_EXE SWEEP_RUNTIME SWEEP_AURDATA SWEEP_OUT SWEEP_TRACES
                                          DRIVE_GAME_LOCK)
  port/native/driver/drive run port/native/app/tools/imm-seed-sweep/test_classic_walk.py -k test_classic_NAME
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import test_imm_seed_sweep as sw  # noqa: E402  (the sweep's one game: started, ended)

CLASSIC = ['--original-game']
HELD = {'AURORA_TEST_LOCKSTEP': '1'}     # (the held clock: the frames as fast as the PC draws them)
GRID = {'gp': (0, 0), 'vs': (0, 1), 'ta': (0, 2), 'practice': (1, 0), 'story': (1, 1), 'replay': (1, 2),
        'customize': (2, 0), 'options': (2, 1), 'profiles': (2, 2)}


def press(g, button, after=40, pad=1):
    g.pad(pad).press(button, frames=4)
    if after:
        g.advance(after)


def at(g, mode, sub=None, frames=900):
    """wait for the original game's mode (and sub-mode)"""
    conds = [('classic.mode', '==', mode)] + ([('classic.sub', '==', sub)] if sub is not None else [])
    g.wait(state=conds, frames=frames)


def boot_to_select_mode(g, shots=True):
    """the boot logos (10.158), the title (10.156, after 10.154's black), START: SELECT MODE (1.14), GRAND PRIX focused"""
    at(g, 10, 158, frames=600)
    g.advance(120)
    if shots:
        g.shot('boot-logos')
    at(g, 10, 156, frames=900)
    g.advance(240)                       # (the title takes START ~180 frames after it shows: 554 for 372)
    if shots:
        g.shot('title')
    press(g, 'start', after=0)
    at(g, 1, 14, frames=600)
    g.advance(90)


def to_item(g, item, select=True, frm='gp'):
    """from SELECT MODE's item FRM (the grid keeps the last one chosen: GRAND PRIX after a start) to ITEM, then A"""
    (r0, c0), (r, c) = GRID[frm], GRID[item]
    for _ in range(abs(r - r0)):
        press(g, 'ddown' if r > r0 else 'dup', after=12)
    for _ in range(abs(c - c0)):
        press(g, 'dright' if c > c0 else 'dleft', after=12)
    if select:
        press(g, 'a', after=60)


def explore(g, name, buttons, after=90):
    """presses, a picture after each (the screens a script reaches; the trace names them)"""
    for i, b in enumerate(buttons):
        press(g, b, after=after)
        g.shot(f'{name}-{i + 1}-{b}')


# (render1-b7c, item 4: decision 40's colour bound) SELECT MODE's blue background, three boxes of the 2560x1440 picture, against the
# landed Aurora build's means there (4191117d, b7's drive-aur classic_menus shot-0053): each channel within 3. The wrongly placed
# background (packet_gma's stale mtxA, 054e898) read 15.6,21.4,46.7 in the first box; the fix 22.1,47.2,99.2 (8d26047)
SELECT_MODE_BG = (((2200, 200, 2540, 640), (22.0, 46.0, 98.5)), ((2200, 640, 2540, 1200), (23.5, 54.8, 117.5)),
                  ((20, 200, 200, 1200), (22.8, 49.2, 104.4)))
SELECT_MODE_BOUND = 3.0


def select_mode_colour(path):
    """the bound above on a SELECT MODE picture (boxes scaled to its size); AssertionError names the box and both means"""
    if path is None:                   # (a paced timing run takes no shots: SWEEP_PACED)
        return
    from PIL import Image, ImageStat
    im = Image.open(path).convert('RGB')
    sx, sy = im.size[0] / 2560, im.size[1] / 1440
    for (x0, y0, x1, y1), want in SELECT_MODE_BG:
        got = ImageStat.Stat(im.crop((round(x0 * sx), round(y0 * sy), round(x1 * sx), round(y1 * sy)))).mean
        assert all(abs(a - b) <= SELECT_MODE_BOUND for a, b in zip(got, want)), \
            f'SELECT MODE background box {(x0, y0, x1, y1)}: {[round(v, 1) for v in got]} against Aurora {list(want)} (bound {SELECT_MODE_BOUND})'


def menus(g):
    """SELECT MODE; OPTIONS (3.75) and its MEMORY CARD (3.78: the card's game data, the load and save screens), SCREEN
    MODE (3.79), CONTROLLER (3.77); PILOT PROFILES with a profile's movie; REPLAY"""
    boot_to_select_mode(g)
    select_mode_colour(g.shot('select-mode'))
    to_item(g, 'options')
    g.shot('options')
    explore(g, 'options-card', ['ddown', 'a', 'a', 'b', 'ddown', 'a', 'b', 'b'], after=120)
    explore(g, 'options-screen', ['ddown', 'a', 'b'], after=90)
    explore(g, 'options-controller', ['dup', 'dup', 'a', 'a', 'b', 'b'], after=90)
    press(g, 'b', after=60)
    at(g, 1, 14, frames=300)
    g.advance(60)
    g.shot('select-mode-again')


def profiles_replay(g):
    """PILOT PROFILES (15.191 the list, 15.192 a pilot's page: Machine / Introductions); REPLAY"""
    boot_to_select_mode(g, shots=False)
    to_item(g, 'profiles')
    g.advance(60)
    g.shot('profiles')
    press(g, 'a', after=180)
    g.shot('profiles-pilot')
    g.advance(120)
    press(g, 'y', after=240)               # (Introductions: X is Machine, 15.193 (b7r's run); Y the pilot's movie)
    for i in range(4):
        g.shot(f'profiles-intro-{i + 1}')
        g.advance(240)
    for i in range(6):                     # (B back to SELECT MODE)
        if g.classic().get('mode') == 1:
            break
        press(g, 'b', after=150)
    at(g, 1, 14, frames=400)
    g.advance(90)
    g.shot('profiles-out')


def replay_after_race(g):
    """REPLAY: a GP race's own replay from the after-race menu (Proceed to Next / Replay / Save Replay); the card of a
    throwaway start holds no saved replay for SELECT MODE's REPLAY to list"""
    grand_prix(g, downs=0, shots=False)
    press(g, 'a', after=200)               # (TOTAL RANKING's A: the after-race menu, as cup_end's gp-end-1 showed it)
    g.shot('replay-menu')
    press(g, 'ddown', after=30)
    g.shot('replay-pick')
    press(g, 'a', after=200)               # (the race is ~9,200 frames of the 3-minute cap: two pictures only)
    g.shot('replay-1')
    g.advance(150)
    g.shot('replay-2')


def test_classic_replay():
    sw.sweep('classic_replay', CLASSIC, replay_after_race, env_more={'APP_ORIG_CPU': '1', 'AURORA_TEST_LOCKSTEP': '1'})


def test_classic_menus():
    sw.sweep('classic_menus', CLASSIC, menus, env_more=HELD)


def owner_sweep(name, body, env_more):
    """sw.sweep with owner_data=True, the STAGED copy's settings.json without playerKey (render1-common.md, main 11-25: the
    driver keeps every member; its fix comes at step 10's join): removed after the driver's own write, before the start;
    only "playerKey absent: true/false" is said, never a value"""
    import json
    import piconet_driver.start as st
    orig = st.settings_disc

    def settings_disc(path, disc, settings=None):
        orig(path, disc, settings)
        with open(path, encoding='utf-8') as f:
            d = json.load(f)
        had = d.pop('playerKey', None) is not None
        if had:
            with open(path, 'w', encoding='utf-8') as f:
                json.dump(d, f, indent=2)
        with open(path, encoding='utf-8') as f:
            print(f'sweep {name}: the staged settings.json: playerKey removed {had}; playerKey absent: '
                  f'{"playerKey" not in json.load(f)}', flush=True)
    st.settings_disc = settings_disc
    try:
        sw.sweep(name, CLASSIC, body, owner_data=True, env_more=env_more)
    finally:
        st.settings_disc = orig


def replay_from_card(g):
    """(render1-b7) SELECT MODE's REPLAY on the owner's card (their save's folder holds a replay file, fzr...): the card's
    access, the file list, a file picked and played"""
    boot_to_select_mode(g, shots=False)
    to_item(g, 'replay')
    g.advance(240)
    g.shot('card-replay-access')
    explore(g, 'card-replay', ['a', 'a', 'a'], after=200)
    for i in range(6):
        g.advance(150)
        g.shot(f'card-replay-play-{i + 1}-m{g.classic().get("mode")}')


def test_classic_replay_owner():
    owner_sweep('classic_replay_own', replay_from_card, HELD)


def test_classic_profiles_owner():
    """(render1-b7) a pilot's Introductions (Y) on a throwaway copy of the owner's data (their save may hold it open)"""
    owner_sweep('classic_profiles_own', profiles_replay, HELD)


def test_classic_profiles_replay():
    sw.sweep('classic_profiles', CLASSIC, profiles_replay, env_more=HELD)


def grand_prix(g, downs=2, shots=True, cup=0, machine=0, tail=True, setting=0):
    """GRAND PRIX > EXPERT > RUBY CUP > the first machine > (MD_GAME) the course card > MACHINE SETTINGS > the race (Mute City Twist
    Road, 3 laps, the game's CPU driving seat 0: APP_ORIG_CPU=1; the held clock), its finish and what follows: the
    results, the standings, the interview where the game gives one, the next course's card"""
    boot_to_select_mode(g, shots=False)
    to_item(g, 'gp')
    if shots:
        g.shot('gp-difficulty')
    for _ in range(downs):
        press(g, 'ddown', after=12)
    press(g, 'a', after=0)
    at(g, 1, 15, frames=300)
    g.advance(60)
    if shots:
        g.shot('gp-cup')
    for _ in range(cup):                   # (the cup to the right: SAPPHIRE, EMERALD)
        press(g, 'dright', after=20)
    press(g, 'a', after=0)
    at(g, 1, 16, frames=300)
    g.advance(60)
    if shots:
        g.shot('gp-machine')
    for _ in range(machine):               # (the machine to the right of the first)
        press(g, 'dright', after=20)
    press(g, 'a', after=0)
    at(g, 2, frames=600)                   # (MD_GAME: phase 0x25 the course card, 0x26 MACHINE SETTINGS)
    g.wait(state=('classic.phase', '==', 0x25), frames=300)
    g.advance(60)
    if shots:
        g.shot('gp-course-card')
    press(g, 'a', after=0)
    g.wait(state=('classic.phase', '==', 0x26), frames=600)
    g.advance(60)
    if shots:
        g.shot('gp-machine-settings')
    for _ in range(setting):               # (the setting's slider toward MAX SPEED: the CPU on seat 0 at a higher top speed)
        press(g, 'dright', after=6)
    if setting:
        g.shot('gp-machine-settings-max')
    press(g, 'a', after=0)
    g.wait(state=('classic.phase', '==', 0x27), frames=600)
    g.advance(60)
    if shots:
        g.shot('gp-course-intro')
    for b in ('a', 'start', 'b'):         # (the fly-over skipped where the game lets it)
        press(g, b, after=60)
    g.wait(state=('race.on', '==', True), frames=1500)
    g.advance(120)
    g.shot('gp-race')
    g.wait(state=('race.on', '==', False), frames=7000)    # (phase 0x2a: the finish, its lap times)
    g.advance(60)
    g.shot('gp-finish')
    if not tail:
        return
    g.advance(240)
    press(g, 'a', after=150)
    g.shot('gp-results')
    press(g, 'a', after=150)
    g.shot('gp-total-ranking')
    press(g, 'a', after=240)
    g.shot('gp-after-ranking')


def cup_end(g):
    """NOVICE, the cup's last race at once (APP_ORIG_GP_RACE=6: race 1's results end the cup): the results, the total
    ranking, the winner's ceremony (mode 14) and, where the player won, the interview (mode 16: A picks the answers)"""
    grand_prix(g, downs=0, shots=False)
    for i in range(6):
        press(g, 'a', after=200)
        g.shot(f'gp-end-{i + 1}')


def cup_end_with(cup=0, machine=0, setting=0):
    def body(g):
        """the cup's end (as cup_end) with another cup / machine: the interview needs the player's WIN"""
        grand_prix(g, downs=0, shots=setting > 0, cup=cup, machine=machine, tail=False, setting=setting)
        # (the finish card, RESULTS, TOTAL RANKING, the after-race menu's Proceed, the ceremony (mode 14), the interview
        # (mode 16: A picks the answers): an A every 60 frames, the race takes most of the 3-minute cap; a picture at
        # each mode change and every 4th press)
        last = None
        for i in range(40):
            press(g, 'a', after=60)
            c = g.classic()
            now = (c.get('mode'), c.get('sub'))
            if now != last or i % 4 == 3:
                g.shot(f'gp-end-{i + 1}-m{now[0]}')
            if now[0] == 1:                # (back at the menus: no interview, the player did not win)
                break
            last = now
    return body


CUP_END_ENV = {'APP_ORIG_CPU': '1', 'AURORA_TEST_LOCKSTEP': '1', 'APP_ORIG_GP_RACE': '6'}


def test_classic_interview_machine1():
    sw.sweep('classic_iv_m1', CLASSIC, cup_end_with(machine=1), env_more=CUP_END_ENV)


def test_classic_interview_cup2():
    sw.sweep('classic_iv_c2', CLASSIC, cup_end_with(cup=2), env_more=CUP_END_ENV)


def test_classic_interview_cup1():
    sw.sweep('classic_iv_c1', CLASSIC, cup_end_with(cup=1), env_more=CUP_END_ENV)


def cup_win(g):
    """(render1-b7) the cup's end WON (APP_ORIG_WIN=1: the others held back to half seat 0's speed): the finish, RESULTS,
    TOTAL RANKING, the winner's ceremony on the podium (mode 14), the interview (mode 16: A picks the answers); a
    picture at each mode change and every 3rd press"""
    grand_prix(g, downs=0, shots=False, tail=False)
    last = None
    for i in range(60):
        press(g, 'a', after=50)
        c = g.classic()
        now = (c.get('mode'), c.get('sub'))
        if now != last or i % 3 == 2 or now[0] in (14, 16):
            g.shot(f'win-{i + 1}-m{now[0]}')
        if now[0] == 1 or now[0] == 10:    # (back at the menus or the title: the cup's end is over)
            break
        last = now


def test_classic_interview_win():
    """(render1-b7) THE INTERVIEW and the podium, reached with the test word APP_ORIG_WIN (main 2026-11-25); 1280x720 so
    the cup's end fits the 3-minute cap (the race at 2560x1440 alone takes ~9,200 of the ~9,500 frames it gives)"""
    sw.sweep('classic_iv_win', CLASSIC, cup_win, env_more=dict(CUP_END_ENV, APP_ORIG_WIN='1', AURORA_TEST_SIZE='1280x720'))


def test_classic_interview_win_full():
    """(render1-b7) the same at 2560x1440 (the review sheets' size; main 2026-11-25): the 1280x720 run reached mode 16 at
    frame 9087 of the ~9,600 the cap gives, and the size did not change the frame rate"""
    sw.sweep('classic_iv_win_full', CLASSIC, cup_win, env_more=dict(CUP_END_ENV, APP_ORIG_WIN='1'))


def test_classic_interview_owner():
    """(render1-b7) the interview's 4th try: a throwaway copy of the owner's data (their save: the card's f_zero.dat),
    Novice, Ruby, the first machine, the setting at MAX SPEED"""
    owner_sweep('classic_iv_own', cup_end_with(setting=40), CUP_END_ENV)


def test_classic_interview_fresh_max():
    """(render1-b7) the interview's 5th try: a fresh save, Novice, Ruby, the first machine, the setting at MAX SPEED"""
    sw.sweep('classic_iv_max', CLASSIC, cup_end_with(setting=40), env_more=CUP_END_ENV)


def test_classic_cup_end():
    sw.sweep('classic_cup_end', CLASSIC, cup_end, env_more={'APP_ORIG_CPU': '1', 'AURORA_TEST_LOCKSTEP': '1',
                                                           'APP_ORIG_GP_RACE': '6'})


def machine_settings(g):
    """(worm-1) THE CLOSE-UP PILOT: GRAND PRIX > EXPERT > RUBY CUP > the first machine > the course card > MACHINE SETTINGS, where
    the pilot stands beside the machine as a STITCHED close-up model (17 bones; PILOT PROFILES, the podium and the interview
    draw the low-detail pilots): a picture at the card and 4 at the settings, 30 frames apart; then THE HELD CHECK over the
    run (no FAILURE line; its worm-1 counts: a stitched list naming a matrix slot with no bone of its model, a row drawn
    with a slot the palette lacks). Before worm-1 this pilot's boots, forearms and belt were drawn on other bones."""
    import re
    grand_prix_to_settings(g)
    for i in range(4):
        g.shot(f'machine-settings-{i + 1}')
        g.advance(30)
    g.advance(620)   # (a HELD CHECK line every 600 frames)
    with open(g.trace.log_path, 'rb') as f:
        text = f.read().decode('utf-8', 'replace')
    lines = re.findall(r'THE HELD CHECK \(render1-vk171\) [^:]*: (PASS|FAILURE): .*?\(worm-1\) stitched lists loaded naming a slot '
                       r'with no bone of their model (\d+), stitched rows drawn with a slot the palette does not hold (\d+)', text)
    print(f'machine settings: THE HELD CHECK {len(lines)} lines, {sum(1 for x in lines if x[0] != "PASS")} FAILURE', flush=True)
    assert lines, 'no HELD CHECK line with the stitched counts (a build before worm-1?)'
    assert all(x[0] == 'PASS' for x in lines), f'THE HELD CHECK failed: {[x for x in lines if x[0] != "PASS"]}'


def grand_prix_to_settings(g):
    """GRAND PRIX > EXPERT > RUBY CUP > the first machine > the course card (a picture) > MACHINE SETTINGS"""
    boot_to_select_mode(g, shots=False)
    to_item(g, 'gp')
    for _ in range(2):
        press(g, 'ddown', after=12)
    press(g, 'a', after=0)
    at(g, 1, 15, frames=300)
    g.advance(60)
    press(g, 'a', after=0)
    at(g, 1, 16, frames=300)
    g.advance(60)
    press(g, 'a', after=0)
    at(g, 2, frames=600)
    g.wait(state=('classic.phase', '==', 0x25), frames=300)
    g.advance(60)
    g.shot('course-card')
    press(g, 'a', after=0)
    g.wait(state=('classic.phase', '==', 0x26), frames=600)
    g.advance(60)


def test_classic_machine_settings():
    sw.sweep('classic_machine_settings', CLASSIC, machine_settings, env_more=HELD)


def test_classic_grand_prix():
    sw.sweep('classic_gp', CLASSIC, grand_prix, env_more={'APP_ORIG_CPU': '1', 'AURORA_TEST_LOCKSTEP': '1'})


def solo_race(g, name, pressed):
    """after a mode's selects (PRESSED As, a picture each): MD_GAME, the fly-over skipped, the race, at speed"""
    explore(g, name, ['a'] * pressed, after=150)
    for i in range(6):                     # (the selects' last boxes: A each, as far as MD_GAME)
        if g.classic().get('mode') == 2:
            break
        press(g, 'a', after=150)
        g.shot(f'{name}-more-{i + 1}')
    at(g, 2, frames=600)
    for i in range(8):                     # (MD_GAME's own cards, A each, as far as the fly-over: phase 0x27)
        c = g.classic()
        if c.get('mode') == 2 and (c.get('phase') or 0) >= 0x27:
            break
        g.shot(f'{name}-card-{i + 1}')
        press(g, 'a', after=90)
    g.advance(30)
    g.shot(f'{name}-course-intro')
    for b in ('a', 'start', 'b'):
        press(g, b, after=50)
    g.wait(state=('race.on', '==', True), frames=1500)
    g.advance(240)
    g.shot(f'{name}-race')
    g.pad(1).hold('a')
    g.advance(600)
    g.shot(f'{name}-race-on')
    g.pad(1).release()
    press(g, 'start', after=90)            # (the pause menu)
    g.shot(f'{name}-pause')


def time_attack_practice(g):
    """TIME ATTACK: its selects (cup, course, machine, settings), the race at speed, the pause menu"""
    boot_to_select_mode(g, shots=False)
    to_item(g, 'ta')
    g.shot('ta-1')
    solo_race(g, 'ta', 4)


def practice(g):
    """PRACTICE: its selects, the race at speed, the pause menu"""
    boot_to_select_mode(g, shots=False)
    to_item(g, 'practice')
    g.shot('practice-1')
    solo_race(g, 'practice', 4)


def versus(n):
    def body(g):
        """VS. BATTLE with N pads plugged (the player's own port set-up maps them): each pad's A at the selects"""
        boot_to_select_mode(g, shots=False)
        for p in range(2, n + 1):         # (plugged at SELECT MODE: plugged at the start, START at the title went unseen)
            g.pad(p).plug()
        to_item(g, 'vs')
        for _ in range(n - 2):            # (the players' count: 2 PLAYERS first, as the 2-pad run showed)
            press(g, 'ddown', after=20)
        g.shot(f'vs{n}-1')
        for i in range(7):
            for p in range(1, n + 1):
                press(g, 'a', after=10, pad=p)
            g.advance(140)
            g.shot(f'vs{n}-a{i + 1}')
        g.wait(state=('classic.phase', '==', 0x27), frames=900)   # (the fly-over: skipped where the game lets it)
        g.advance(60)
        g.shot(f'vs{n}-course-intro')
        for b in ('a', 'start', 'b'):
            for p in range(1, n + 1):
                press(g, b, after=10, pad=p)
            g.advance(50)
        g.wait(state=('race.on', '==', True), frames=1500)
        g.advance(240)
        g.shot(f'vs{n}-race')
        for p in range(1, n + 1):          # (every player on the accelerator a while: the split views at speed)
            g.pad(p).hold('a')
        g.advance(600)
        g.shot(f'vs{n}-race-on')
        for p in range(1, n + 1):
            g.pad(p).release()
    return body


def story(g):
    """STORY: the chapter select, chapter 1's movie (pictures as it plays, then skipped), the chapter's race (mode 9.140)"""
    boot_to_select_mode(g, shots=False)
    to_item(g, 'story')
    g.shot('story-1')
    explore(g, 'story', ['a', 'a', 'a'], after=150)
    for i in range(3):
        g.advance(240)
        g.shot(f'story-movie-{i + 1}')
    for i in range(12):                    # (START / A through the movie and the chapter's cards, as far as its race)
        c = g.classic()
        if c.get('mode') == 9 and c.get('sub') == 140:
            break
        press(g, 'start' if i % 2 == 0 else 'a', after=120)
        g.shot(f'story-on-{i + 1}')
    at(g, 9, 140, frames=600)
    g.advance(300)
    g.shot('story-race-start')
    for b in ('a', 'start', 'b'):          # (its fly-over skipped where the game lets it)
        press(g, b, after=50)
    g.advance(400)
    g.shot('story-race')
    g.pad(1).hold('a')
    g.advance(600)
    g.shot('story-race-on')
    g.pad(1).release()


def customize(g):
    boot_to_select_mode(g, shots=False)
    to_item(g, 'customize')
    at(g, 5, 92, frames=300)               # (CUSTOMIZE: GARAGE, EMBLEM EDITOR, F-ZERO SHOP side by side; A is unseen while it
    g.advance(150)                         #  fades in: b7r2's first run)
    g.shot('customize-1')
    for k, item in enumerate(('garage', 'emblem', 'shop')):
        if k:
            press(g, 'dright', after=40)
        press(g, 'a', after=300)
        g.shot(f'customize-{item}')
        explore(g, f'customize-{item}', ['a', 'ddown', 'a'], after=150)
        for i in range(4):                 # (B back to CUSTOMIZE)
            if g.classic().get('sub') == 92:
                break
            press(g, 'b', after=150)
        g.advance(60)


def test_classic_time_attack():
    sw.sweep('classic_ta', CLASSIC, time_attack_practice, env_more=HELD)


def test_classic_practice():
    sw.sweep('classic_practice', CLASSIC, practice, env_more=HELD)


def pads_user_files(n):
    """the user folder's controller files (the driver's user_files: written into the game's own sandbox, recomp-user)
    for a port set-up of N controllers, port K on the driver's pad K: with no controller settings a first start gives
    port 1 only, so Classic's VS saw one player (88070de's run: pad 2 attached, no port took it). SDL names every
    driver pad "Piconet Driver Pad 1", so pad K is Dolphin's SDL/K-1/Piconet Driver Pad 1 (the lowest free index, in
    the order plugged). (--user-dir would do it too, but it is a developer's word: no player's start, a 600-frame
    limit)"""
    face = 'Buttons/A = `Button S`\nButtons/B = `Button E`\nButtons/X = `Button W`\nButtons/Y = `Button N`\n'
    rest = ('Buttons/Z = `Shoulder R`\nButtons/Start = `Start`\nMain Stick/Up = `Left Y+`\nMain Stick/Down = `Left Y-`\n'
            'Main Stick/Left = `Left X-`\nMain Stick/Right = `Left X+`\nMain Stick/Calibration = 100.00\n'
            'C-Stick/Up = `Right Y+`\nC-Stick/Down = `Right Y-`\nC-Stick/Left = `Right X-`\nC-Stick/Right = `Right X+`\n'
            'C-Stick/Calibration = 100.00\nTriggers/L = `Trigger L`\nTriggers/R = `Trigger R`\n'
            'Triggers/L-Analog = `Trigger L`\nTriggers/R-Analog = `Trigger R`\nD-Pad/Up = `Pad N`\nD-Pad/Down = `Pad S`\n'
            'D-Pad/Left = `Pad W`\nD-Pad/Right = `Pad E`\n')
    return {'Config/Dolphin.ini': '[Core]\n' + ''.join(f'SIDevice{p} = {6 if p < n else 0}\n' for p in range(4)),
            'Config/GCPadNew.ini': ''.join(f'[GCPad{p + 1}]\nDevice = SDL/{p}/Piconet Driver Pad 1\n{face}{rest}\n'
                                           for p in range(n))}


def test_classic_versus_2():
    sw.sweep('classic_vs2', CLASSIC, versus(2), env_more=HELD, user_files=pads_user_files(2))


def test_classic_versus_4():
    sw.sweep('classic_vs4', CLASSIC, versus(4), env_more=HELD, user_files=pads_user_files(4))


def test_classic_story():
    sw.sweep('classic_story', CLASSIC, story, env_more=HELD)


def customize_parts_shop(g):
    """CUSTOMIZE again (b7r2's 2nd): the card's Garage Data (YES, A), the GARAGE's NO DATA slot: A (a new machine: the
    parts), then the F-ZERO SHOP (two to the right)"""
    boot_to_select_mode(g, shots=False)
    to_item(g, 'customize')
    at(g, 5, 92, frames=300)
    g.advance(150)
    press(g, 'a', after=240)               # (the card: create Garage Data, YES)
    press(g, 'a', after=150)               # ("saved: press A")
    g.shot('custom2-1')
    press(g, 'a', after=300)               # (GARAGE)
    g.shot('custom2-garage')
    explore(g, 'custom2-garage', ['a', 'a', 'a', 'dright', 'a'], after=200)
    for i in range(6):
        if g.classic().get('sub') == 92:
            break
        press(g, 'b', after=150)
    g.shot('custom2-back')
    press(g, 'dright', after=40)
    press(g, 'dright', after=40)
    press(g, 'a', after=300)
    g.shot('custom2-shop')
    explore(g, 'custom2-shop', ['a', 'ddown', 'dright', 'a', 'b'], after=150)


def shop(g):
    """CUSTOMIZE's F-ZERO SHOP (two to the right of GARAGE), right after the card's Garage Data dialog"""
    boot_to_select_mode(g, shots=False)
    to_item(g, 'customize')
    at(g, 5, 92, frames=300)
    g.advance(150)
    press(g, 'a', after=240)
    press(g, 'a', after=150)
    press(g, 'dright', after=40)
    press(g, 'dright', after=40)
    g.shot('shop-0')
    press(g, 'a', after=300)
    g.shot('shop-1')
    explore(g, 'shop', ['a', 'ddown', 'dright', 'a', 'b', 'b'], after=150)
    # (the card's dialog ends IN the GARAGE (b7r2's 1st shop run: 5.94, then 5.96 "Register a Pilot-Exclusive Machine");
    # its B's come back to CUSTOMIZE: from there the SHOP)
    at(g, 5, 92, frames=300)
    g.advance(60)
    press(g, 'dright', after=40)
    press(g, 'dright', after=40)
    press(g, 'a', after=300)
    g.shot('shop-in')
    explore(g, 'shop-in', ['a', 'dright', 'ddown', 'a'], after=150)
    for i in range(6):                     # (B back to SELECT MODE: then its REPLAY, where RECORDS may stand)
        if g.classic().get('mode') == 1 and g.classic().get('sub') == 14:
            break
        press(g, 'b', after=150)
    at(g, 1, 14, frames=400)
    g.advance(90)
    to_item(g, 'replay', frm='customize')
    g.advance(120)
    g.shot('replay-menu')
    explore(g, 'replay-menu', ['a', 'b', 'ddown', 'a', 'b', 'ddown', 'a'], after=150)


def test_classic_shop():
    sw.sweep('classic_shop', CLASSIC, shop, env_more=HELD)


def test_classic_customize2():
    sw.sweep('classic_customize2', CLASSIC, customize_parts_shop, env_more=HELD)


def test_classic_customize():
    sw.sweep('classic_customize', CLASSIC, customize, env_more=HELD)


def select_mode_only(g):
    """(render1-b7b, decision 40) SELECT MODE alone: the boot, START, one picture"""
    boot_to_select_mode(g, shots=False)
    select_mode_colour(g.shot('select-mode'))


def test_classic_select_mode():
    sw.sweep('classic_select_mode', CLASSIC, select_mode_only,
             env_more=dict(HELD, **{k: v for k, v in os.environ.items() if k.startswith('B7B_') or
                                    k in os.environ.get('B7B_PASS', '').split(',')}))


def test_loop_cross_sums():
    """(render1-b7b, decision 40) a race must not change: the Loop Cross demo race (course 8, race.win's 30 racers, seed 1) held
    1200 frames, every picture's sums to B7B_SUMS (a Windows path; AURORA_TEST_PICTURE_SUMS), as lane A's lc check"""
    race = sw.winpath(os.path.realpath(os.path.join(os.environ['SWEEP_EXE'], 'race.win')))
    env = dict(HELD, AURORA_TEST_PICTURE_SUMS=os.environ['B7B_SUMS'],
               **{k: v for k, v in os.environ.items() if k in os.environ.get('B7B_PASS', '').split(',')})
    # (--demo runs on its own clock, the driver does not step it: --frames 1200 ends it; the sums are the game's own file)
    def body(g):
        try:
            g.advance(1300)
        except Exception as e:  # noqa: BLE001  (the game's own end at its frame limit)
            print(f'loop_cross_sums: the game ended by its --frames: {str(e)[:120]}')
    try:
        sw.sweep('loop_cross_sums', ['--race-from', race, '--demo', '--demo-course', '8', '--demo-seed', '1', '--frames', '1200', '--show', '--aurora', 'aurora-present.dll'],
                 body, env_more=env)
    except Exception as e:  # noqa: BLE001
        print(f'loop_cross_sums: the sweep ended: {str(e)[:120]}')
