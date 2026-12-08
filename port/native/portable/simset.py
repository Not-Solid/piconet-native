# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The simulation set: which of the decomp's functions the native sim is generated from.

The set is not a list of names kept by hand: it is walked from seeds through the decomp's own
assembly on every run, so it follows upstream's re-splits. Seeds are (module, address) pairs, because
the decomp's names for unnamed functions are their addresses and a rename upstream keeps the address.

Source of the seeds and the stop rules: the native runner study (mode-notes/native-runner-study.md 1.1,
1.4, 1.5) and the race map (piconet-docs handbook/race-map.md 2.3).
"""
from __future__ import annotations

import re
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Set, Tuple

import asmgraph

REL = "main_rel"
DOL = "main"
# fze.option.rel, the game's Options (module 4: its functions fn_4_*, its data lbl_4_*): the native program loads it
# from the disc as the game does (main.rel fn_1_A5AA0, OSLink natively: port/native/app/app_module.c) and runs its code
# natively, the module's sections where the game's heap put them (sim_mem.h SIM_RELM)
OPT = "option"
# fze.title.rel, the title module (module 8: fn_8_*, lbl_8_*): run natively by the original game only (ORIGINAL below;
# in the menu's process the menu's title view stands in its place, port/native/menu/README.md "The title screen"); its logo packet's draw callback fn_8_0 (the fire over the
# F-ZERO GX letters) is taken in by the presentation's walk (PRES_SEEDS) and called by the menu's logo draw, over the
# module's sections linked from the disc as the game links them (OSLink natively: port/native/app/app_module.c)
TITLE = "title"
# the number of each module the generated code names: the function table's module (sim_fntab.h) and SIM_RELM's
# Grand Prix's modules: fze.winning.rel (module 15, the cup's ceremony, mode 14) and fze.interview.rel (module 17, the
# winner's interview, mode 16), in the default tree since native/grandprix (2026-11-17), walked as the Options module
# is, after OPT (port/native/app/README.md "Grand Prix"); and, if asked, fze.sel.rel (module 10, the select screens,
# mode 1), off by default: portable.py generate --modules sel (enable_modules) walks it as the Options module is walked
# (every function of the module a seed, opt_stopped's rule), after OPT.
WIN = "winning"
IV = "interview"
SEL = "sel"
# The original game's modules (Solo's F-ZERO GX, port/native/app/README.md "The original game", native/origgame
# 2026-11-18): the title (its whole module now, not only the logo's fire), the select screens, the Story, the colour
# change, the replays' menu, Customize, the pilot points and the Pilot Profiles, in the default tree, walked as the
# Options module is. Their own site rows: site-overrides-modules.tsv. And the Sofdec movies (native/origmovies): the
# movie's mode (fze.movie.rel, 5) and its player (fze.movie_module.rel, 12: CRI's Sofdec, MPEG-1 video and ADX audio).
ORIGINAL = [TITLE, SEL, "story", "car_colchg", "replay", "customize", "pilotpoint", "profile", "movie", "movie_module"]
MODULE_NUMBER = {DOL: 0, REL: 1, OPT: 4, TITLE: 8, WIN: 15, IV: 17, SEL: 10, "story": 7, "car_colchg": 9,
                 "replay": 13, "customize": 3, "pilotpoint": 14, "profile": 16, "movie": 5, "movie_module": 12}
MODULE_IDS = {WIN: 15, IV: 17, SEL: 10, "movie": 5, "movie_module": 12, TITLE: 8, "story": 7, "customize": 3,
              "car_colchg": 9, "replay": 13, "pilotpoint": 14, "profile": 16}
# the module closures walked like OPT (enable_modules adds to it)
MODULE_CLOSURES = [OPT, WIN, IV] + ORIGINAL

# --- seeds: (module, address, our name for it; the name is a comment for readers, never emitted) ----------
STEP_SEEDS = [
    (REL, 0xC42F4, "EnemyTotalControlMain, the CPU pre-pass"),
    (REL, 0xC4ABC, "the CPU driver"),
    (REL, 0x83858, "CarCalc, the car task"),
    (REL, 0xE49D4, "PhysObjCalc, the rigid hazards"),
    (REL, 0x850C4, "CarUpdate, the contact and race pass"),
    (REL, 0x34924, "start_countdown"),
    (REL, 0x1049E0, "Starter"),
    (REL, 0x9A5CC, "BackGroundCalc, scene objects and mines"),
    (REL, 0xF3AB0, "replay playback task"),
    (REL, 0xF326C, "replay record task"),
    (REL, 0x2C768, "dummy_count_up"),
    (REL, 0x2FDBC, "car_status_check (Time Attack)"),
    # called through pointers
    (REL, 0x331EC, "the rule hook [CM+0x30]"),
    (REL, 0x8B9B8, "ranking"),
    (REL, 0x32A40, "the race callback"),
    (REL, 0x32600, "the verdict"),
    (REL, 0x2BF8C, "the restore gate"),
]
FRAME_SEEDS = [
    (REL, 0x3A330, "the phase machine"),
    (REL, 0x37AA8, "the per-viewport loop"),
    (REL, 0x36B10, "frame flow"),
    # the phase table's (.data 0x5730 +0x38C) countdown and its change to the race, which fn_1_36B10 calls through it
    (REL, 0x39C60, "the countdown's update (GO: the change to the race)"),
    (REL, 0x3A044, "the countdown's exit"),
    (REL, 0x3A2C4, "the race's init"),
    # and the change from the race to the results (phase 0x2A, race_result; fn_1_3A330 asks for it once the race-over
    # test said "over" and the finish sequence is done): the race's exit, the results' init and update. f2 run on
    # past its recording stopped at the race's exit (stage 2, 2026-11-14)
    (REL, 0x3AEC4, "the race's exit"),
    (REL, 0x3B11C, "the results' init"),
    (REL, 0x3B7D4, "the results' update"),
    (REL, 0x3308, "the input layer"),
    (REL, 0xF2820, "the replay pad hook"),
    (REL, 0x33890, "the race-over test"),
    (REL, 0x407C, "the task manager"),
]
SETUP_SEEDS = [
    (REL, 0x3181C, "seats"),
    (REL, 0x83070, "cars_create"),
    (REL, 0x30054, "race init"),
    (REL, 0x861B4, "race restart"),
    (REL, 0xC40A0, "CPU set-up"),
    (REL, 0x3ED8C, "race set-up"),
    (REL, 0x7ACDC, "course_load"),
    (REL, 0x13B98, "course relocation"),
    (REL, 0xC3A0C, "racing lines"),
    (REL, 0x82724, "car model sets"),
    (REL, 0x85934, "grid rows (the image's grid routine calls it; stage 2, 2026-11-13)"),
    # a racer put at a course distance: sites_grid.py's spread routine (sim_rules_mines.c sim_rule_grid_spread)
    # calls it by its address for the story's mid-course start; no game C reaches it (m103 stopped at 0x802406CC)
    (REL, 0x85F90, "a racer put at a course distance (the grid's spread rule calls it)"),
]
# The study's section 1.5 (the uncertain set) and the SIM rows of its boundary table 1.4: functions outside
# the three walks that write or answer what the step reads. Each is taken with what it calls.
UNCERTAIN_SEEDS = [
    (REL, 0x9AF80, "scenery and mine update (BackGroundCalc's per-object dispatch; asm-only)"),
    (REL, 0x789E8, "StageCalc, the course's animated objects"),
    # StageCalc's own callees in screen_effect.c (a stop TU): the animated objects' matrices from their curves
    # (lbl_1_bss_3BE4's entries), their reset, and the fade keys' curve time. Each is memory and the matrix
    # library only (integration, 2026-11-13: the step stopped at fn_1_7A6B4)
    (REL, 0x7A6B4, "StageCalc: the animated objects' matrices"),
    (REL, 0x7A9B8, "StageCalc: the animated objects' reset"),
    (REL, 0x7AA50, "StageCalc: the fade keys' curve time"),
    # BackGroundCalc calls cloth.c's per-frame entry (a stop TU): fn_1_103AD4 counts the timer at .bss 0x85290 down,
    # fn_1_105768 is empty (integration, 2026-11-13: the step stopped at fn_1_103030)
    (REL, 0x103030, "BackGroundCalc: cloth.c's frame entry (a timer)"),
    # BackGroundCalc's per-course call: .data 0x2ABAC, 22 entries of 0x24 bytes indexed by the scenery set
    # (.data 0x2A7E0 +0), the word at +0xC of each (read out of a race's arena, 2026-11-13; entries 0 and 21 empty,
    # 17 and 18 share entry 1's). Course set 13 (the 0.1.0 recording f2-v010-ctlw2) calls fn_1_FA830
    (REL, 0x101404, "BackGroundCalc: a scenery set's step call (.data 0x2ABAC +0xC)"),
    (REL, 0xDAE24, "BackGroundCalc: a scenery set's step call (.data 0x2ABAC +0xC)"),
    (REL, 0xDAA34, "BackGroundCalc: a scenery set's step call (.data 0x2ABAC +0xC)"),
    (REL, 0xD3CF4, "BackGroundCalc: a scenery set's step call (.data 0x2ABAC +0xC)"),
    (REL, 0xD74C4, "BackGroundCalc: a scenery set's step call (.data 0x2ABAC +0xC)"),
    (REL, 0xDC268, "BackGroundCalc: a scenery set's step call (.data 0x2ABAC +0xC)"),
    (REL, 0xF5AF0, "BackGroundCalc: a scenery set's step call (.data 0x2ABAC +0xC)"),
    (REL, 0xFA830, "BackGroundCalc: a scenery set's step call (.data 0x2ABAC +0xC)"),
    (REL, 0xFE644, "BackGroundCalc: a scenery set's step call (.data 0x2ABAC +0xC)"),
    (REL, 0x153A28, "BackGroundCalc: a scenery set's step call (.data 0x2ABAC +0xC)"),
    (REL, 0x1505B4, "BackGroundCalc: a scenery set's step call (.data 0x2ABAC +0xC)"),
    (REL, 0x158984, "BackGroundCalc: a scenery set's step call (.data 0x2ABAC +0xC)"),
    (REL, 0x15B4FC, "BackGroundCalc: a scenery set's step call (.data 0x2ABAC +0xC)"),
    # Lightning's scenery step (fn_1_D74C4) sets each view's projection (fn_1_5948) before its per-view pass, and
    # its objects' animated rotations come from cloth.c's curve step: font.c's fn_1_549F4 (the view's aim and
    # frustum directions) and fn_1_54E00 (the view's camera record copied for the frustum tests), cloth.c's
    # fn_1_1030D4. Each is memory and the matrix library only (stage 2, 2026-11-13: story38-1 stopped at fn_1_54E00)
    (REL, 0x549F4, "the view's aim and frustum directions (font.c)"),
    (REL, 0x54E00, "the view's camera record for the frustum tests (font.c)"),
    # and the rest of font.c's view record: saved and put back around a pass (fn_1_550A8, fn_1_550E0, the car.c
    # passes), copied out (fn_1_54DCC), and the frustum test a point against its planes (fn_1_54E34): copies and
    # arithmetic (story38-1 stopped at fn_1_550A8)
    (REL, 0x550A8, "the view record saved (font.c)"),
    (REL, 0x550E0, "the view record put back (font.c)"),
    (REL, 0x54DCC, "the view record copied out (font.c)"),
    (REL, 0x54E34, "a point against the view's frustum planes (font.c)"),
    (REL, 0x1030D4, "an animated object's rotation from its curves (cloth.c)"),
    # the projection set-up's SDK calls (fn_800721FC, fn_80072270): the projection's seven words into the GX
    # context in main memory (gx +0x420..0x438) and the FIFO (the arena's write-gather sink), read back by the get
    (DOL, 0x80038B3C, "GXSetProjectionv: the GX context's projection and the FIFO"),
    (DOL, 0x80038BFC, "GXGetProjectionv: the GX context's projection"),
    # functions whose address step code takes in code (tables/address-taken.tsv) and that the step then calls
    # through it: fn_1_739C's qsort comparator, the scenery handler Lightning's step stores at .data 0x2A7E0 +0x2C,
    # Starter's callback (stage 2, 2026-11-13: story38-1 faulted in camera_compare_values's data stub)
    (REL, 0x8250, "camera_compare_values: fn_1_739C's qsort comparator"),
    (REL, 0xE87FC, "the scenery handler fn_1_D74C4 installs (.data 0x2A7E0 +0x2C)"),
    (REL, 0x106D30, "Starter's callback (fn_1_1049E0 takes its address)"),
    # course 41's scenery step (fn_1_D3CF4, a scenery set's step call) is mdlload.c's: its objects' per-view and
    # per-step passes (camera reads, curve steps, the matrix library), font.c's colour blend fn_1_539CC and burner.c's
    # setter of the scenery colour word fn_1_9A7A8 (story41-1 stopped at fn_1_D42A8)
    (REL, 0xD3E90, "course 41's scenery: mdlload.c"), (REL, 0xD3FDC, "course 41's scenery: mdlload.c"),
    (REL, 0xD41D8, "course 41's scenery: mdlload.c"), (REL, 0xD42A8, "course 41's scenery: mdlload.c"),
    (REL, 0xD4370, "course 41's scenery: mdlload.c"), (REL, 0xD47F0, "course 41's scenery: mdlload.c"),
    (REL, 0xD4FFC, "course 41's scenery: mdlload.c"), (REL, 0xD550C, "course 41's scenery: mdlload.c"),
    (REL, 0xD59A8, "course 41's scenery: mdlload.c"),
    (REL, 0x539CC, "a colour blend (font.c, arithmetic)"),
    (REL, 0x9A7A8, "the scenery colour word .data 0x2A7E0 +2 (burner.c)"),
    # setting a view (fn_1_5948) also moves the sound listener (fn_1_727C, fn_1_739C): sound.c's fn_1_A3D5C is the
    # level, pan and fade of a source from the view, arithmetic only; the requests it feeds are sim_sdk.c's no-ops
    (REL, 0xA3D5C, "a sound source's level from the view (sound.c, arithmetic)"),
    (REL, 0x68284, "the effect update that clears car object +0x390 bits"),
    (REL, 0x90E0, "the chase camera task"),
    (REL, 0xAA54, "the finished/retired view"),
    (REL, 0x15E1E8, "count_down_event, the HUD event timers"),
    (REL, 0x15E220, "ex_time_cnt"),
    (REL, 0x7B054, "course_get_current (137 step sites)"),
    (REL, 0x9D260, "the scenery layer mask"),
    (REL, 0x9D230, "scenery layer read"),
    (REL, 0x9AD54, "scenery read of the wall and mine walks"),
    (REL, 0x14F6F8, "custom machine stats sum (setup)"),
    # the effects' random generator (effects.c, .data 0x1D628, an LCG): a machine's step that meets a mine or an
    # obstacle draws from it (fn_1_694A4; rollback-state.tsv partial-guard-effects-generator). The death race
    # (v065-death-race-meteor) stopped at it
    (REL, 0x584AC, "the effects' random generator (effects.c)"),
    # the animation pass's triggered start (burner.c, a stop TU): fn_1_9AF80 calls it for an object whose animation
    # waits on a trigger; it starts the animation's frame for the viewport's slot and the object's motion
    # (fn_1_4270C). m102 (course 14) stopped at it
    (REL, 0x9ADCC, "the animation pass's triggered start (burner.c)"),
    # the screen fade's task and its end (alloc.c): the fade fn_1_4A00 (frame closure) registers fn_1_4E60 on the
    # game manager (.bss 0x5100, the frame function's first walk, which the native step leaves to the presentation)
    # with fn_1_4DE0 as its end callback, so both addresses go to memory. The race's end (fn_1_2DF98, the results'
    # update fn_1_3B7D4) starts one. f2 run on past its recording stopped at the store (stage 2, 2026-11-14)
    (REL, 0x4E60, "the screen fade's task (alloc.c)"),
    (REL, 0x4DE0, "the screen fade's end callback (alloc.c)"),
    # the results' init (fn_1_3B11C) resets the results screen's words (sel_static_disp.c, a stop TU: .bss 0x8E518,
    # the state GameResultCtrl reads): stores only
    (REL, 0x14A17C, "the results screen's words reset (sel_static_disp.c)"),
    # the results' init asks whether a results picture is loaded (bitmap.c's table .data 0xFCD4, a read); the loads
    # and frees it then asks for (fn_1_48004, fn_1_4811C: disc reads and the heap) are the drawing's (sim_sdk.c)
    (REL, 0x485A8, "whether a picture of bitmap.c's table is loaded (a read)"),
]
# The native program around the race (stage 3a, port/native/app): main.rel's prolog, which is the game's init and
# its main loop (_prolog, native-runner-study 0 item 2), and the mode machine's two tables (MD_GAME's handlers and
# the race's sub-modes; the other modes' handlers are the module loader of the fze.*.rel menus, which stop there).
# Its walk also takes the sound middleware the other closures stop at (APP_TAKE_PREFIXES): CRI ADX and AXRNA and
# the AX library's CPU side, so the game's own sound code drives the native mixer.
APP_SEEDS = [
    (REL, 0x0, "_prolog: the game's init and main loop"),
    (REL, 0x36330, "MD_GAME's start (.data 0x460 entry 2 +0x20)"),
    (REL, 0x37E98, "MD_GAME's end (.data 0x460 entry 2 +0x2C)"),
    (DOL, 0x80005660, "main.dol's init (main calls it before fn_8000591C loads main.rel, which app_boot.c does)"),
    # the race set-up port/native/app/app_direct.c calls in the title's place (the image's direct.py)
    (REL, 0x34E08, "START YOUR ENGINE's set-up: the 30-seat lineup and the machine preload"),
    (REL, 0x47F74, "a resource group's load (0x8B)"),
    (REL, 0x3EF8C, "the race type"),
    (REL, 0x3FCB0, "a rule flag set"),
    (REL, 0x3FCD4, "a rule flag cleared"),
    (REL, 0x3EC88, "the four ports' entries"),
    (REL, 0x36AD0, "the profile block"),
    # Solo's TIME ATTACK (app_timeattack.c): the select module's own set-up for it, which the direct start does not need
    (REL, 0xEB29C, "Time Attack's ghost slots reset (phys.c; sel.rel's course select calls it at its init)"),
    # a Solo mode's garage machine (app_solo_machine.c): the select module names the profiles as the table a garage
    # machine's pilot is found in (fn_10_436C: archive.c fn_1_12F10C) and makes their colours' table (fn_1_12AF7C)
    (REL, 0x12F10C, "the garage records' table (archive.c; sel.rel names the profiles)"),
    (REL, 0x12AF7C, "the garage records' colours (archive.c; sel.rel, from the profiles)"),
    (REL, 0xF79C8, "the course path's active region (lbl_1_bss_84420): the boot's save restore (memcard.c fn_1_C34F0) "
                   "sets it, before the title the direct start replaces"),
    # the title module's exit (fze.title.rel _epilog), first time only: the save's defaults (app_direct.c)
    (REL, 0x4FEC, "the title's exit, first time: alloc.c's word"),
    (REL, 0xC3378, "the title's exit, first time: the save block's defaults (memcard.c)"),
    (REL, 0xF7A20, "the title's exit, first time: the course path's data and the options record (spline.c)"),
    # the menu's progression record (port/native/menu/menu_progress.c): the game's save as the player's, read and
    # changed by spline.c's own functions (owned, on sale, NEW; buying), an item's name, and the save's checksum (not
    # fn_1_F8158, a part's NEW mark: it calls MWCC's __shl2i, asm only and not in stage 1's ppc_rt; the menu reads its
    # two words itself)
] + [
    (REL, a, "the menu's progression (menu_progress.c)") for a in (
        0xF7BE4, 0xF7EDC, 0xF7C48, 0xF809C, 0xF8334, 0xF9028, 0xF9244, 0xF965C, 0xF8D10, 0xF8D38,
        0xF7CAC, 0xF8214, 0xF946C, 0xF9888, 0xF8918, 0xF85A0, 0xF8E30, 0x1563E8)
] + [
    # Solo's GRAND PRIX (menu_grandprix.c, app_grandprix.c): what the cup select screen asks the save (spline.c: the
    # Master class, the Diamond and AX cups open) and the cups' courses (archive.c's table, the course intro's)
    (REL, a, "Grand Prix's page (menu_progress.c, menu_grandprix.c)") for a in (0xF9FEC, 0xFA070, 0xFA0BC, 0x12EF24)
] + [
    # _prolog's 3D library set-up in font.c (a drawing TU): it registers the allocator hooks (objput.c's
    # fn_1_56664/fn_1_566A0, main.rel's heap) the model and resource code allocates through (fn_80071794)
    (REL, 0x55118, "the 3D library's set-up: the allocator hooks"),
    # the music's fades (sound.c fn_1_A2A70, called by other modules only: the movie's, the select screens'): the start
    # menu's hand-over between the title's music and the course's (port/native/sim/sim_demo.c, the demo's music)
    (REL, 0xA2A70, "the music's fades (sim_demo.c)"),
] + [
    # main.dol's callbacks and thread bodies whose address the closure takes and does not call (the tree's
    # sim_fntab.c lists them): the DVD read's done callback, the AX library's callbacks, CRI's ADXM server threads and
    # SVM servers, the Sega driver's, the pad layer's sampling callbacks. The game registers them and the SDK layer
    # (port/native/app) calls them.
    (DOL, a, "a callback or thread body the game registers") for a in (
        0x80006340, 0x8000691C, 0x80006B4C, 0x80021AB8, 0x80021B20, 0x80021B2C, 0x80025D00, 0x80025D28,
        0x80041330, 0x80041354, 0x80041378, 0x800413A4, 0x800413C8, 0x800413EC, 0x80045F58, 0x80045F74,
        0x8004E7D4, 0x8004E8A0, 0x8004E8F8, 0x8004E9A8, 0x8004E9D8, 0x8004EA94, 0x8004EB00, 0x8004ECF4,
        0x80055580, 0x80056584, 0x80057DB8, 0x80057EC4, 0x80058070, 0x800581CC, 0x80058380, 0x800583DC,
        0x80058434, 0x80058440, 0x80058448, 0x800586E4, 0x8005A5A8, 0x80065AC4, 0x80065AD0, 0x8006AA20,
        0x8006AF94, 0x800700F4,
    )
]
# The presentation closure (native runner stage 3b, port/native/gfx: the race drawn natively). Generated only when
# asked for (portable.py generate --presentation): stage 2's tree stays the sim set alone. Its functions are compiled
# plain (the decomp's matched C under the memory rule, as the sim's) and drawn through Aurora: the SDK's GX library is
# in it, so the game's GX calls and its own write-gather pipe stores make the console's command stream (port/native/gfx
# README). Seeds: the drawing half of a frame (the race map 2.1: fn_1_37AA8 from 0x37C1C, _prolog's loop around the
# mode machine), the draw manager's tasks a race registers ([G+0x220A4], read out of a 30-machine race's arena at step
# 700 of nsim-a1-1), and the presentation tasks of the simulation manager the native step skips (port/native/sim
# sim_frame.c s_tasks: SKIP).
PRES_SEEDS = [
    # fn_1_37AA8 after the step: the draw manager's frame, the camera, the viewports, the HUD, the frame's font flush
    (REL, 0x3CC4, "the late frame's start"), (REL, 0x8DB94, "is a replay shown"), (REL, 0x106EB0, "the replay strip"),
    (REL, 0x86254, "a machine's car object"), (REL, 0x58C4, "viewports: count"), (REL, 0x5948, "viewport: set up"),
    (REL, 0x9A770, "viewport: the scenery's draw"), (REL, 0xC7224, "viewport: the HUD"),
    (REL, 0x627C, "viewport: finish"), (REL, 0x485A8, "a sprite set loaded"), (REL, 0x4F734, "a font packet"),
    (REL, 0xC6F8C, "the late frame's end"),
    # the title's logo fire (fze.title.rel fn_8_0: the logo packet's draw callback, flag 0x4000000 in fn_1_4EDAC; it
    # steps the 16 x 16 fire texture and adds it over the red letters): the menu's title view draws the logo with it
    (TITLE, 0x0, "the title logo's fire"),
    # _prolog's loop: before the input layer (the frame's draw lists) and after the mode machine (the ordered draws,
    # the 2D layers, the fonts, the frame end)
    (REL, 0xD31AC, "frame start"), (REL, 0xA8FA0, "frame start"), (REL, 0x4F724, "frame start: fonts"),
    (REL, 0x54320, "frame start: draw lists"), (REL, 0x545B8, "DrawOrdSys, the ordered draws"),
    (REL, 0x76218, "the 2D layers"), (REL, 0x728B0, "the 2D layers"),
    (REL, 0xB6B28, "the memory card's notice"), (REL, 0xFC40C, "the fade"), (REL, 0xFC410, "the fade"),
    (REL, 0x79654, "the screen effects"), (REL, 0x4DE44, "the font layers"), (REL, 0x4DEC0, "the font layers"),
    (REL, 0x4FD64, "the font flush"), (REL, 0xA9250, "the frame's 2D end"), (REL, 0xD3144, "the frame's end"),
    (REL, 0xD3178, "the frame's end"), (REL, 0xA6E68, "the frame's end"), (REL, 0xD0D88, "the capture path's test"),
    (REL, 0x9E1D0, "the EFB peeks"), (REL, 0xFB870, "the fade's word"),
    (REL, 0x4928, "the heap's delayed frees (alloc.c: the loop calls it between the draws; tools/gfxrun.c in a test)"),
    (REL, 0xD0E74, "the capture path"), (REL, 0xD0F60, "the capture path"), (DOL, 0x80007C60, "the copy's clear colour"),
    (DOL, 0x80039AFC, "GXClearGPMetric"),
    # the SDK's interrupt handlers, which the native GPU calls when it reads a draw-done or a token (port/native/gfx
    # gfx_dev.c): registered at GXInit, so the walk from the frame never reaches them
    (DOL, 0x800307CC, "__GXDefaultTexRegionCallback"), (DOL, 0x80030848, "the default TLUT region callback"),
    (DOL, 0x80034488, "GXFinishInterruptHandler"), (DOL, 0x800343BC, "GXTokenInterruptHandler"),
    (DOL, 0x800700F4, "the game's draw-done callback (GXSetDrawDoneCallback at fn_8006FD1C's set-up: sets the frame's flag)"),
    (REL, 0x566A0, "the callback font.c gives fn_80070DF0 (lbl_801A6D08): fn_80071718 calls it from Face's draws"),
    (DOL, 0x8006FD1C, "the frame's draw-done wait"), (DOL, 0x8006FDEC, "the draw-done test"),
    (DOL, 0x8006FEFC, "the frame end: the copy to the display"), (DOL, 0x8006CD50, "after the 2D layers"),
    (DOL, 0x8006CDA8, "after the 2D layers"),
    # the draw manager's tasks in a race
    (REL, 0xD27B8, "draw task"), (REL, 0x568F8, "draw task: a machine's shadow"), (REL, 0xE95B4, "draw task"),
    (REL, 0x58C6C, "draw task"), (REL, 0x8DD54, "draw task"), (REL, 0x7BAF8, "draw task: the course"),
    (REL, 0x7E9C4, "draw task"), (REL, 0xF78AC, "draw task"), (REL, 0x78EBC, "draw task"), (REL, 0xE38D4, "draw task"),
    (REL, 0x9A7BC, "draw task: the scenery"), (REL, 0xE39F0, "draw task"), (REL, 0xF78D8, "draw task"),
    (REL, 0x84860, "draw task: CarDisp"), (REL, 0x154798, "draw task"), (REL, 0x9835C, "draw task: the burners"),
    (REL, 0x12907C, "draw task"), (REL, 0x58994, "draw task: the effects"), (REL, 0x63D4, "draw task: the camera"),
    (REL, 0x58D38, "draw task"), (REL, 0x15C36C, "draw task"), (REL, 0x3F8EC, "draw task"), (REL, 0x7EAE8, "draw task"),
    # the simulation manager's presentation tasks (sim_frame.c SKIP and EFFECTS; sound and rumble are stage 3a's)
    (REL, 0x98230, "burner"), (REL, 0x58694, "effects"), (REL, 0x128F54, "Check"), (REL, 0xD2404, "Face"),
    (REL, 0x90E0, "chase camera"), (REL, 0xEE44, "TV cameras"), (REL, 0xDCED0, "FixCameraExec"),
    (REL, 0x6394, "CameraExec"), (REL, 0x56D4C, "CarShadowCalc"), (REL, 0x14A028, "GameResultCtrl"),
    (REL, 0x15E1E8, "count_down_event"), (REL, 0x15E220, "ex_time_cnt"),
    # the menu's Garage (port/native/menu/menu_garage.c: the game's garage scene, customize.rel fn_3_20B3C, drawn over
    # the running race by main.rel's own functions): a stock machine's models into a car object of its own and back
    # (fn_3_5D84 / fn_3_ACF4's calls), the custom parts' models into a parts record and back
    (REL, 0x80CC4, "the Garage: a stock machine's models"),
    (REL, 0x14DB48, "the Garage: a custom machine's parts"), (REL, 0x14DBCC, "the Garage: a parts record freed"),
    # CHOOSE's live machines, as sel.rel's machine select loads and frees them (fn_10_924C: the 41 machines of
    # vehicle_sel.arc into car objects; fn_10_95A0: their colour textures given back, the objects cleared)
    (REL, 0x80C18, "the Garage: CHOOSE's 41 machines (the machine select's load)"),
    (REL, 0x12C5E4, "the Garage: CHOOSE's machines' textures given back (the machine select's free)"),
    # and the stats its panel and parts list show (garage_stats_of: the weight's sum, a grade's text)
    (REL, 0x14EF40, "the Garage: a parts machine's weight"), (REL, 0x14EE00, "the Garage: a part's grade text"),
]
# main.rel's function tables whose functions the presentation walk takes, as data ranges (section, first, end): the
# scenery's per-course calls (lbl_1_data_2A9B8, 0x528 bytes: 180 step, draw and set-up functions, picked by the
# course's scenery set; no member names the table in its code, so the walk would not see them)
PRES_TABLE_RANGES = [(".data", 0x2A9B8, 0x2AEE0)]
PRES = "pres"
# where the presentation walk stops: the sound library (stage 3a's mixer) and the memory card (3a's files) in main.rel;
# in main.dol everything but the SDK's GX library, its matrix C, and the game's own code above the audio libraries
PRES_STOP_TUS = {"sound.c", "memcard.c", "rep_memcard.c"}
PRES_DOL_GX = (0x800307CC, 0x80039C40)          # __GXDefaultTexRegionCallback .. GXReadXfRasMetric's last helper
# more of main.dol the drawing calls: the game's own framework code after main (0x800055E0 .. the PPC SDK:
# the clear colour fn_80007AB4, the frame's start and end), the compiler's runtime helpers and MSL's libm (decides
# results; the sim's walk takes it the same way)
# and what a custom machine's name takes of MSL (fn_1_14FEAC: its part lookup's binary search fn_8007E96C, strtok
# fn_800839D8)
PRES_DOL_MORE = [(0x800055E0, 0x80009FBC), (0x80079654, 0x8007A060), (0x80085C7C, 0x80088648),
                 (0x8007E96C, 0x8007EA58), (0x800839D8, 0x80083B14)]
PRES_DOL_GAME = (0x8005BEAC, 0x800797C0)        # after AXRNA (RNARES_Create) .. the runtime (__save_fpr)
PRES_DOL_PREFIXES = ("C_MTX", "PSMTX", "C_VEC", "PSVEC", "C_QUAT", "PSQUAT")


def opt_stopped(g: "asmgraph.Graph", tu: Dict[str, str], name: str) -> bool:
    """The Options module's walk (OPT): see SEEDS[OPT]."""
    f = g.fns.get(name)
    if f is None:
        return True
    if (f.module, f.addr) in STOP_FUNCTIONS and (f.module, f.addr) not in APP_TAKE_FUNCTIONS:
        return True
    if f.module != DOL:
        return False
    if name.startswith(APP_TAKE_PREFIXES) or name in APP_TAKE_NAMES:
        return False
    if any(lo <= (f.addr or 0) < hi for lo, hi, _ in MODULE_TAKE_DOL) and not name.startswith(STOP_PREFIXES) \
            and name not in HOST_LIBC:
        return False
    if any(lo <= (f.addr or 0) < hi for lo, hi, _ in APP_SDK_RANGES):
        return True
    if not pres_stopped(g, tu, name):
        return False
    if name.startswith(STOP_PREFIXES) or name in HOST_LIBC:
        return True
    return not (PRES_DOL_MORE[0][0] <= (f.addr or 0) < PRES_DOL_MORE[0][1])


def pres_stopped(g: "asmgraph.Graph", tu: Dict[str, str], name: str) -> bool:
    f = g.fns.get(name)
    if f is None:
        return True
    if f.module == REL:
        return tu.get(name) in PRES_STOP_TUS
    if (f.module, f.addr) in STOP_FUNCTIONS or name in HOST_LIBC:
        return True
    a = f.addr or 0
    if PRES_DOL_GX[0] <= a < PRES_DOL_GX[1] or name.startswith(PRES_DOL_PREFIXES):
        return False
    if any(lo <= a < hi for lo, hi in PRES_DOL_MORE):
        return name.startswith(STOP_PREFIXES)
    return not (PRES_DOL_GAME[0] <= a < PRES_DOL_GAME[1]) or name.startswith(STOP_PREFIXES)


SEEDS = {"step": STEP_SEEDS, "frame": FRAME_SEEDS, "setup": SETUP_SEEDS, "ghost": [], "uncertain": UNCERTAIN_SEEDS,
         "app": APP_SEEDS, PRES: PRES_SEEDS, OPT: []}
# The Options module's closure (OPT), walked last (closures(): after the presentation): every function of the module is
# a seed (the mode machine reaches them through the pointers its _prolog stores, .bss 0x7167C on), and the walk takes
# what they reach of main.rel whatever its TU (its menus draw, play sounds and use the memory card: the drawing's, the
# sound's and memcard.c's functions are the program's own), and of main.dol what the presentation's walk takes, the
# sound middleware the app closure takes and the framework's code (the heap, the disc); the SDK's other libraries, the
# host's libc and STOP_FUNCTIONS stay the native program's SDK layer. A seed list besides (OPT_SEEDS): main.rel
# functions the native program calls for a visit (port/native/app/app_gameopts.c)
OPT_SEEDS = [
    # the title's load of the save (fze.title.rel fn_8_2660, cases 15 and 16): the card task asked to load the game
    # data (fn_1_AA6D8(2, 0, args)), its busy and result words, then the save's restore (fn_1_C34F0)
    (REL, 0xAA6D8, "the memory card task asked for (memcard.c)"),
    (REL, 0xB7C00, "the memory card task busy (memcard.c)"),
    (REL, 0xB7C5C, "the memory card task's result (memcard.c)"),
    (REL, 0xC34F0, "the save's restore (memcard.c)"),
]
SEEDS[OPT] = OPT_SEEDS
SEEDS[WIN] = []
SEEDS[IV] = []
for _m in ORIGINAL:   # (each module's every function a seed, as OPT's walk: no extra seeds)
    SEEDS.setdefault(_m, [])


def enable_modules(names: List[str]) -> None:
    """Take in more modules as OPT is (MODULE_IDS): their numbers, their closures (seeded by every function of the
    module, walked after OPT), no extra seeds."""
    for n in names:
        if n not in MODULE_IDS:
            raise SystemExit(f"simset: no module {n} (MODULE_IDS: {', '.join(MODULE_IDS)})")
        MODULE_NUMBER[n] = MODULE_IDS[n]
        SEEDS.setdefault(n, [])
        if n not in MODULE_CLOSURES:
            MODULE_CLOSURES.append(n)
# main.rel's function tables the Options closure takes, as data ranges (section, first, end): the memory card driver's
# (driver.c and memcard.c: lbl_1_data_3C58C and the tables it points at, 0x3C284 on). fn_1_AA6D8 starts a request
# through the first (its kind's begin function, .data 0x3C630), and the driver's frame runs the others; no member's
# code names them, so the walk would not see them
OPT_TABLE_RANGES = [(".data", 0x3C284, 0x3C7B8)]
# a function belongs to the first closure that reaches it; the presentation closure comes after these (closures())
ORDER = ["step", "frame", "setup", "ghost", "uncertain", "app"]
# Whole TUs taken as seeds (owner, 2026-11-13: Time Attack's ghost code is in the sim set). By the decomp's
# TU file name; every function of the TU is a seed of the closure named.
SEED_TUS = {"ghost": ["ghost.c"]}

# --- where the walk stops ----------------------------------------------------------------------------------
# main.rel TUs (the decomp's recovered split) that are presentation or output
STOP_TUS = {
    "sound.c", "effect.c", "effect_car.c", "burner.c", "font.c", "driver.c", "bitmap.c", "light.c", "ptclput.c",
    "screen_effect.c", "shadowmap.c", "face.c", "avline.c", "mdlload.c", "rob.c", "cloth.c", "sel_static_disp.c",
    "objput.c",
}
# main.dol SDK and middleware, by symbol prefix
STOP_PREFIXES = (
    "GX", "VI", "AX", "ADX", "DSP", "AI", "AR", "DVD", "CARD", "PAD", "SI", "EXI", "OS", "DC", "IC", "LC", "TRK",
    "DB", "__OS", "__GX", "__VI", "__DVD", "__CARD", "__PAD", "__AX", "__AI", "__AR", "__SI", "__EXI", "__DSP",
)
# main.dol's C library where the host's own does the same thing: stdio (reached from the CPU pre-pass's
# debug logger and OSReport-style prints) and the memory and string functions. Not libm, not qsort: those
# decide results and stay the game's.
HOST_LIBC = {
    "sprintf", "vsprintf", "snprintf", "vsnprintf", "printf", "vprintf", "fprintf", "vfprintf", "puts", "fputs",
    "fopen", "fclose", "fwrite", "fread", "fflush", "fseek", "ftell", "setvbuf", "fgets", "fputc", "putc",
    "memcpy", "memset", "memmove", "memcmp", "memchr", "strlen", "strcpy", "strncpy", "strcat", "strncat",
    "strcmp", "strncmp", "strchr", "strrchr", "strstr", "atoi", "strtol", "strtoul", "wcstombs", "mbstowcs",
    "abort", "exit",
    # MSL's atof (main.dol fn_80083E84: strtod's scan over the string, ERANGE into errno), which the interview's text
    # markup reads its numbers with (rep_memcard.c fn_1_15530C: "w0.5", "s1.2"; a site row names it)
    "atof",
}
# single functions that are output, by (module, address): what each does, from its assembly
STOP_FUNCTIONS = {
    (DOL, 0x80072558): "loads mtxA into the graphics FIFO (0xCC008000) as the position and normal matrix; "
                       "writes no memory the sim reads (stage 1's resolution 10)",
    (DOL, 0x800074C4): "maps a range of virtual memory by the page table (the machine table at 0x23800000): the "
                       "native program's memory is the arena, the host maps it (port/native/app)",
    (DOL, 0x800075AC): "protects a range by the page table (the machine table read only): the host does it",
    (DOL, 0x80067344): "queues a command for the sound driver (channel, event, value into lbl_801A6C80's ring): "
                       "output, called by the view's sound listener pass fn_1_739C; port/native/sim/sim_sdk.c drops it",
}
# function-pointer tables the walk follows when a function of the set names them (study 1.1: the track
# segment handler table). (module, address of the table)
FOLLOW_TABLES = [(REL, ".data", 0x5548)]
# The app closure's own rules (APP_SEEDS): the SDK prefixes it takes instead of stopping at (the sound middleware:
# CRI's ADX and AXRNA, the AX library), the main.rel TUs it stops at (drawing: the native renderer's, stage 3b), and
# the mode machine's tables it follows (.data 0x460 the modes, 0x7C0 the sub-modes; fn_1_ECC names both)
APP_TAKE_PREFIXES = ("AX", "ADX", "__AX")
# SDK functions the app closure takes although their prefix stops it: computations on the game's own memory that
# touch no hardware (GXAdjustForOverscan fills the render mode the video framework sizes its frame buffer from)
APP_TAKE_NAMES = {"GXAdjustForOverscan"}
# STOP_FUNCTIONS the app closure takes: the sim's output, the native program's own. The sound driver's command queue
# carries every voice's volume, pan and pitch command (0xB0270000, 0xB02A0000, ...: the machine sound update fn_1_739C,
# the sound update fn_1_A0978); left to sim_sdk.c's stand-in natively, they were all dropped
APP_TAKE_FUNCTIONS = {(DOL, 0x80067344)}
APP_STOP_TUS = {
    "driver.c", "bitmap.c", "light.c", "shadowmap.c", "mdlload.c", "sel_static_disp.c",
    "ptclput.c", "screen_effect.c", "effect.c", "effect_car.c", "burner.c", "face.c", "avline.c", "rob.c", "cloth.c",
}
APP_FOLLOW_TABLES = [(REL, ".data", 0x460), (REL, ".data", 0x7C0)]
# main.dol ranges of an SDK library whose functions the decomp has not all named (the prefixes miss them): the
# native program's SDK layer stands in for the whole library. SI: SIBusy .. SetExiInterruptMask.
# main.dol code the modules' walk takes besides the named sound middleware (APP_TAKE_PREFIXES), as the app closure
# takes CRI's unnamed functions: CRI's AHX decoder, which fze.winning.rel attaches to its second stream (fn_15_1F28:
# fn_80051E64(stream, work + 0x944A0, 0x3000), the attach: the stream stopped, the decoder made in the work memory,
# three hooks stored at 0x8017E58C, 0x8017A280, 0x8017A284), from the attach down (its calls and the hooks it
# stores, walked off the asm: 50 functions, 12.8 KB) and the two lock words it takes (fn_8004EBB4, fn_8004EBD4)
MODULE_TAKE_DOL = [(0x8004EBB4, 0x8004EBF4, "CRI's lock and unlock (the AHX attach's)"),
                   (0x8004FF68, 0x80054664, "CRI's AHX decoder, attach to the last of its calls"),
                   # the Sofdec movies' (fze.movie_module.rel, native/origmovies): CRI's ADX, SJ (stream joints), SVM,
                   # LSC (the streams' loader) and file system of main.dol, ADXT_Finish .. RNARES_Create's file, which
                   # the player's audio and streams reach by functions the app closure's sound never calls
                   # (fn_8004784C, SJ_SearchTag, LSC_Start, fn_80059914 ...: the build's stubs, 2026-11-18)
                   (0x800410A4, 0x8005C120, "CRI's sound and stream middleware (the movies' ADX audio and streams)")]
APP_SDK_RANGES = [(0x8001191C, 0x80013A88, "SI"), (0x8000CAC8, 0x8000D4F4, "OSFont: the IPL font, drawing")]

# --- the DOL's hand-written matrix library -----------------------------------------------------------------
# Paired-single assembly with no C: the block of entry labels 0x8006D044..0x8006E200 and the functions after it
# (transforms by mtxA's transpose, mathutil's rotations and quaternions). Stage 1 writes the whole range in C
# (port/native/ppc/ppc_mtx.h, "0x8006D044..0x8006E5FC"), each entry as ppc_mtx_<the decomp's symbol>; every
# call into it becomes that name. The decomp also names entries inside a function by offset
# (`mathutil_mtxA_rotate_z__fzgx_offset_C`): those are library entries too.
MTX_REGION = (0x8006D044, 0x8006E5FC)
OFFSET_ALIAS_RE = re.compile(r"^(\w+?)__fzgx_offset_([0-9A-Fa-f]+)$")
ADDR_NAME_RE = re.compile(r"^(?:lbl|fn)_([0-9A-Fa-f]{8})$")


ADDR_REF_RE = re.compile(r"\b([A-Za-z_]\w*)@(?:ha|h|l|sda21)\b")


class LibraryNames(frozenset):
    """The library's symbols; `in` also answers for their `__fzgx_offset_` aliases.

    `addr`: each symbol's address (symbols.txt). An entry is its ADDRESS, not its name: a decomp pin may name an
    entry anew (d81aab3f's label `mathutil_mtxA_rotate_z_s_c` = 0x8006E430, which 15729eaa's bg_cas.c called
    `mathutil_mtxA_rotate_z__fzgx_offset_C`, the name stage 1 writes). bind(declared) maps every symbol stage 1
    does not declare to the declared entry at its address; stage1(name) is the name a call is written with."""

    def __new__(cls, names=(), addr=None):
        self = super().__new__(cls, names)
        self.addr = dict(addr or {})
        self.alias = {}
        return self

    def __init__(self, names=(), addr=None):
        pass

    def __contains__(self, name) -> bool:
        if frozenset.__contains__(self, name):
            return True
        m = OFFSET_ALIAS_RE.match(name) if isinstance(name, str) else None
        return bool(m) and frozenset.__contains__(self, m.group(1))

    def entry_addr(self, name: str) -> Optional[int]:
        """The address a library name stands for: a symbol's own, `X__fzgx_offset_N` X's plus N, `lbl_/fn_ADDR`."""
        if name in self.addr:
            return self.addr[name]
        m = OFFSET_ALIAS_RE.match(name)
        if m and m.group(1) in self.addr:
            return self.addr[m.group(1)] + int(m.group(2), 16)
        m = ADDR_NAME_RE.match(name)
        return int(m.group(1), 16) if m else None

    def bind(self, declared) -> "LibraryNames":
        """declared: the entries stage 1 writes (ppc_mtx.h's names without the prefix). A symbol it does not declare
        whose address one it declares stands for is that entry (self.alias); one at no declared address keeps its
        own name (the link's stub says so, loud)."""
        at: Dict[int, str] = {}
        for n in sorted(declared):
            a = self.entry_addr(n)
            if a is not None:
                at.setdefault(a, n)
        self.alias = {n: at[self.addr[n]] for n in sorted(self)
                      if n not in declared and self.addr.get(n) in at}
        return self

    def stage1(self, name: str) -> str:
        return self.alias.get(name, name)

    def unbound(self, declared) -> List[str]:
        """The symbols stage 1 has no entry for, by name or by address."""
        return [n for n in sorted(self) if n not in declared and n not in self.alias]


def library_names(dol_syms) -> LibraryNames:
    """The matrix library's symbols of main.dol (symbols.txt's functions and labels in MTX_REGION), with addresses."""
    names = {n: s.addr for n, s in dol_syms.items()
             if s.section == ".text" and s.kind in ("label", "function") and MTX_REGION[0] <= s.addr < MTX_REGION[1]}
    return LibraryNames(names, names)


@dataclass
class Member:
    name: str
    module: str
    addr: int
    size: int
    closure: str                 # step / frame / setup / uncertain
    tu: Optional[str]            # the decomp's TU file for a main.rel function
    seed: bool = False


@dataclass
class SimSet:
    members: Dict[str, Member]
    crossings: Dict[str, Dict[str, int]]         # closure -> stopped callee -> number of call sites
    unresolved: List[str]                        # seeds the asm does not have
    indirect: Dict[str, int]                     # function -> count of bctrl/bctr/blrl
    mtx_calls: Dict[str, int]                    # matrix library entry -> call sites in the set
    taken: Dict[str, Dict[str, List[str]]] = field(default_factory=dict)
    # functions outside the set whose address a member takes, in code (`fn@ha`/`fn@l`) or through a data
    # table it names: function -> {"code" or the table: [members]}. The walk does not follow them (a pointer
    # may be a draw callback as well as a task); they are the place to look for sim code the seeds miss.


def tu_of(tus: dict) -> Dict[str, str]:
    out = {}
    for t in tus.get("tus", []):
        for f in t["functions"]:
            out[f] = t["file"]
    return out


def in_mtx(g: asmgraph.Graph, name: str) -> bool:
    f = g.owner(name)
    if f is None or f.module != DOL or f.addr is None:
        return False
    a = f.addr
    if name in g.entry_of:
        idx = dict(f.entries)[name]
        a = f.ins[idx].addr if idx < len(f.ins) else f.addr
    return MTX_REGION[0] <= a < MTX_REGION[1]


def writes_gx_pipe(f) -> bool:
    """The app closure's drawing rule: a function that addresses the write-gather pipe (lis rN, 0xCC01: the GX FIFO
    at 0xCC008000) is drawing, the native renderer's (stage 3b), whatever TU it is in."""
    return any(i.mnem == "lis" and i.ops.replace(" ", "").lower().endswith(",0xcc01") for i in f.ins)


def walk(g: asmgraph.Graph, tus: dict, by_addr: Dict[Tuple[str, int], str],
         table_names: Dict[Tuple[str, str, int], str], order: Optional[List[str]] = None) -> SimSet:
    """The closures of `order` (default ORDER: the sim set; ORDER + [PRES] adds the presentation closure). The
    presentation walk also follows the functions its members take the address of (draw tasks and callbacks are
    registered, not called), and stops by its own rule (pres_stopped)."""
    order = order or ORDER
    tu = tu_of(tus)
    members: Dict[str, Member] = {}
    crossings: Dict[str, Dict[str, int]] = {}
    unresolved: List[str] = []
    mtx_calls: Dict[str, int] = {}
    sim_tables = {table_names[k] for k in FOLLOW_TABLES if k in table_names}
    app_tables = sim_tables | {table_names[k] for k in APP_FOLLOW_TABLES if k in table_names}
    clo = ""

    def stopped(name: str) -> bool:
        f = g.fns.get(name)
        if f is None:
            return True                      # an entry label inside a hand-written block, or not code we have
        if (f.module, f.addr) in STOP_FUNCTIONS and not (clo == "app" and (f.module, f.addr) in APP_TAKE_FUNCTIONS):
            return True
        if f.module == REL:
            if clo == "app" and writes_gx_pipe(f):
                return True
            return tu.get(name) in (APP_STOP_TUS if clo == "app" else STOP_TUS)
        if clo == "app" and (name.startswith(APP_TAKE_PREFIXES) or name in APP_TAKE_NAMES):
            return False
        if clo == "app" and (writes_gx_pipe(f) or any(lo <= (f.addr or 0) < hi for lo, hi, _ in APP_SDK_RANGES)):
            return True
        return name.startswith(STOP_PREFIXES) or name in HOST_LIBC

    # With the presentation, the app closure is walked once more after it: where the drawing stops at the sound and
    # the memory card (PRES_STOP_TUS: the presentation's own build leaves them to stand-ins), the native program
    # runs the game's own functions, under the app closure's rules (driver.c's memory card set-up fn_1_C3378, the
    # sound requests the HUD and the effects make). The sim's closures stop there too (STOP_TUS has sound.c): what
    # they call of it is taken the same way, as the console runs it in the step and the frame (the machine sound
    # update fn_1_739C's lean, pitch and echo calls fn_1_A3654, fn_1_A47F4, fn_1_A4268, fn_1_A358C; the slide sound
    # fn_1_A3C78; the start fn_1_A2E5C; the countdown's music cue fn_1_A2210), not left to the sim build's stand-ins
    # (sim_sdk.c), which made those sounds silent natively
    # (the Options module's closure after all of them: what it reaches first is its own, nothing of the others changes)
    passes = [c for c in order if c not in MODULE_CLOSURES] + (["app"] if PRES in order and "app" in order else []) + \
        [c for c in MODULE_CLOSURES if c in order]
    for k_pass, clo in enumerate(passes):
        tables = app_tables if clo == "app" else sim_tables
        cross = crossings.setdefault(clo, {})
        stop = (lambda n: pres_stopped(g, tu, n)) if clo == PRES else (lambda n: opt_stopped(g, tu, n)) \
            if clo in MODULE_CLOSURES \
            else stopped
        todo: List[str] = []
        if clo == "app" and k_pass > 0 and "app" in passes[:k_pass]:
            for name in sorted({n for c in order for n in crossings.get(c, {})}):
                f = g.fns.get(name)
                if f is not None and f.module == REL and tu.get(name) in PRES_STOP_TUS and name not in members \
                        and not stopped(name):
                    members[name] = Member(name, f.module, f.addr or 0, f.size, clo, tu.get(name), seed=True)
                    todo.append(name)
        for module, addr, _ in SEEDS[clo]:
            name = by_addr.get((module, addr))
            if name is None or name not in g.fns:
                unresolved.append(f"{clo}: {module} 0x{addr:X}")
                continue
            if name not in members:
                f = g.fns[name]
                members[name] = Member(name, f.module, f.addr or 0, f.size, clo, tu.get(name), seed=True)
                todo.append(name)
        if clo == PRES:
            for (mod, sec, addr), tname in sorted(table_names.items()):
                if mod == REL and any(sec == r[0] and r[1] <= addr < r[2] for r in PRES_TABLE_RANGES):
                    for name in g.tables.get(tname, []):
                        if name in g.fns and name not in members and not pres_stopped(g, tu, name):
                            f = g.fns[name]
                            members[name] = Member(name, f.module, f.addr or 0, f.size, clo, tu.get(name), seed=True)
                            todo.append(name)
            # what the sim's closures call and stop at (a presentation TU, the SDK's GX): drawing too, and in one
            # program with the sim the game's own functions must stand there, not the sim build's stand-ins
            # and the functions the sim's members take the address of (a comparator for qsort, a draw callback a
            # sim function registers): the walk of those closures does not follow them
            taken_by_sim = set()
            for n in list(members):
                for i in g.fns[n].ins:
                    if i.mnem.startswith("b"):
                        continue
                    for w in ADDR_REF_RE.findall(i.ops):
                        if w in g.fns:
                            taken_by_sim.add(w)
                        elif w in g.tables:
                            taken_by_sim.update(x for x in g.tables[w] if x in g.fns)
            for name in sorted({t for c in crossings.values() for t in c} | taken_by_sim):
                if in_mtx(g, name):
                    continue
                f = g.fns.get(name)
                if f is not None and f.module != REL and PRES_DOL_MORE[0][0] <= (f.addr or 0) < PRES_DOL_MORE[0][1]:
                    continue                 # main.dol's framework (pad, reset, heap, disc): the program's, not drawing

                if name in g.fns and name not in members and not pres_stopped(g, tu, name):
                    f = g.fns[name]
                    members[name] = Member(name, f.module, f.addr or 0, f.size, clo, tu.get(name))
                    todo.append(name)
        if clo == OPT:
            for (mod, sec, addr), tname in sorted(table_names.items()):
                if mod == REL and any(sec == r[0] and r[1] <= addr < r[2] for r in OPT_TABLE_RANGES):
                    for name in g.tables.get(tname, []):
                        if name in g.fns and name not in members and not opt_stopped(g, tu, name):
                            f = g.fns[name]
                            members[name] = Member(name, f.module, f.addr or 0, f.size, clo, tu.get(name), seed=True)
                            todo.append(name)
        if clo in MODULE_CLOSURES:
            for name in sorted((n for n, f in g.fns.items() if f.module == clo), key=lambda n: g.fns[n].addr or 0):
                if name not in members:
                    f = g.fns[name]
                    members[name] = Member(name, f.module, f.addr or 0, f.size, clo, None, seed=True)
                    todo.append(name)
        for file in SEED_TUS.get(clo, []):
            names = [n for n in sorted(tu, key=lambda n: g.fns[n].addr or 0 if n in g.fns else 0) if tu[n] == file]
            if not names:
                unresolved.append(f"{clo}: no TU {file}")
            for name in names:
                if name in g.fns and name not in members:
                    f = g.fns[name]
                    members[name] = Member(name, f.module, f.addr or 0, f.size, clo, file, seed=True)
                    todo.append(name)
        if clo == "app":
            # what the earlier closures' members register (a callback whose address they take, a table they name)
            # runs in the native program too: those functions are the app closure's
            for n in sorted(members):
                if members[n].closure == "app":
                    continue
                for i in g.fns[n].ins:
                    if i.mnem.startswith("b"):
                        continue
                    for w in ADDR_REF_RE.findall(i.ops):
                        for t in ([w] if w in g.fns else [x for x in g.tables.get(w, []) if x in g.fns]):
                            if t in members or in_mtx(g, t) or stopped(t):
                                continue
                            ft = g.fns[t]
                            members[t] = Member(t, ft.module, ft.addr or 0, ft.size, clo, tu.get(t))
                            todo.append(t)
        while todo:
            name = todo.pop()
            f = g.fns[name]
            targets = list(f.calls())
            for i in f.ins:
                for t in tables:
                    if t in i.ops:
                        targets.extend(x for x in g.tables.get(t, []) if x in g.fns)
                if (clo in ("app", PRES) or clo in MODULE_CLOSURES) and not i.mnem.startswith("b"):
                    # the native program runs what the game registers: a function whose address a member takes
                    # (`fn@ha/@l`: a callback, a thread body) and the functions of a table it names (CRI's file
                    # system interfaces, the task tables), under the same stop rules as its calls
                    for w in ADDR_REF_RE.findall(i.ops):
                        if w in g.fns:
                            targets.append(w)
                        elif w in g.tables:
                            targets.extend(x for x in g.tables[w] if x in g.fns)
            for t in targets:
                if t == name:
                    continue
                if in_mtx(g, t):
                    mtx_calls[t] = mtx_calls.get(t, 0) + 1
                    continue
                if t in members:
                    continue
                if stop(t):
                    cross[t] = cross.get(t, 0) + 1
                    continue
                ft = g.fns[t]
                members[t] = Member(t, ft.module, ft.addr or 0, ft.size, clo, tu.get(t))
                todo.append(t)
    indirect = {n: g.fns[n].has_indirect() for n in sorted(members) if g.fns[n].has_indirect()}
    taken: Dict[str, Dict[str, List[str]]] = {}
    for n in sorted(members):
        for i in g.fns[n].ins:
            if i.mnem.startswith("b"):
                continue
            for w in ADDR_REF_RE.findall(i.ops):
                if w in g.fns and w not in members:
                    taken.setdefault(w, {}).setdefault("code", []).append(n)
                elif w in g.tables:
                    for t in g.tables[w]:
                        if t in g.fns and t not in members and not in_mtx(g, t):
                            taken.setdefault(t, {}).setdefault(w, []).append(n)
    for t in taken.values():
        for k in t:
            t[k] = sorted(set(t[k]))
    return SimSet(members, crossings, unresolved, indirect, mtx_calls, taken)
