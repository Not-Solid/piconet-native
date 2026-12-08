# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Classic (--original-game): the original game's own mode, read from the lines the program logs in every run.

WHY (render1-b7r, 2026-11-24): the game's `state` reply says the race of OUR menu (app_driver.c state_json:
`race.on` = app_core_menu_race(), the facts from app_core_race_facts_of). Classic's races are the original game's own
loop, which our menu never starts, so in Classic `race.on` stayed False, `scene.kind` "menu" and no race fact was said,
whatever the game showed (render1-b5c's classic_finish waited 1,800 frames on it in a race). The program cannot be
changed for this on a frozen build; what it already says, in every --log run (the driver always passes --log):

  app: original: the game's mode M.S at frame F                 at EVERY change (app_original.c app_original_frame)
  app: frame F (copy C): mode M sub-mode S, phase 0xP, intro I, race clock K, ...   every 60 frames (app_main.c)

The mode is .bss 0x960 (MD_TITLE 10, MD_GAME 2; 1 the mode and machine selects), the sub-mode .bss 0x962; the phase is
the race's (0x27 the course intro's fly-over, 0x28 the countdown, 0x29 GO and the race: handbook/race-map.md). A Classic
race is ON while the mode is MD_GAME (2) and the phase 0x29. The mode is exact to its frame (its change line); the
phase, intro and clock are as of the last 60-frame line (`at`) of the mode now (none until its first), so a phase change
is seen up to 60 frames late. Classic's Grand Prix in MD_GAME 2.36: phase 0x25 the course card (A), 0x26 MACHINE SETTINGS
(A), 0x27 the fly-over, 0x28 the countdown, 0x29 the race.
"""
import re

MD_GAME = 2
PHASE_RACE = 0x29
_MODE = re.compile(r"original: the game's mode (-?\d+)\.(-?\d+) at frame (\d+)")
_LINE = re.compile(r'app: frame (\d+) \(copy \d+\): mode (-?\d+) sub-mode (-?\d+), phase 0x([0-9a-fA-F]+), '
                   r'intro (\d+), race clock (\d+)')


class ClassicLog:
    """the newest Classic facts of one game's log, read on from where the last read stopped (lines only whole)"""

    def __init__(self, path):
        self.path = path
        self.off = 0
        self.facts = {}

    def read(self):
        try:
            with open(self.path, 'rb') as f:
                f.seek(self.off)
                data = f.read()
        except OSError:
            return self.facts
        end = data.rfind(b'\n')
        if end < 0:
            return self.facts
        self.off += end + 1
        feed(self.facts, data[:end + 1].decode('utf-8', 'replace'))
        return self.facts


def feed(facts, text):
    """FACTS updated by the lines of TEXT (in their order)"""
    for line in text.splitlines():
        m = _MODE.search(line)
        if m:
            for k in ('phase', 'intro', 'clock', 'at'):     # (a 60-frame line before the change is not this mode's)
                facts.pop(k, None)
            facts.update(mode=int(m.group(1)), sub=int(m.group(2)), mode_frame=int(m.group(3)))
            continue
        m = _LINE.search(line)
        if m:
            fr, mode, sub = int(m.group(1)), int(m.group(2)), int(m.group(3))
            if fr < facts.get('mode_frame', -1):       # (a line from before the last mode change: not this mode's)
                continue
            facts.update(mode=mode, sub=sub)
            facts.update(phase=int(m.group(4), 16), intro=int(m.group(5)), clock=int(m.group(6)), at=fr)
    return facts


def view(facts):
    """the `classic` member: mode, sub, phase, intro, clock, at (the 60-frame line's frame), race_on"""
    v = dict(facts)
    if 'mode' in v:
        v['race_on'] = v['mode'] == MD_GAME and v.get('phase') == PHASE_RACE
    return v


def patch_state(state, facts):
    """a Classic run's state reply: race.on from the original game's own mode (the reply's own is our menu's, always
    False in Classic), race.classic and the whole `classic` member beside it; nothing the game said is dropped"""
    v = view(facts)
    if not v:
        return state
    state = dict(state)
    state['classic'] = v
    race = dict(state.get('race') or {})
    race['on'] = bool(v.get('race_on'))
    race['source'] = 'classic'   # (the original game's mode lines: the menu's race facts are not said in Classic)
    state['race'] = race
    return state
