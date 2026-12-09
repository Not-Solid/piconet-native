/* sim_rules_picture.c: the image's picture-only sites (rule-sites-picture.tsv), each the C of its routine at the same
 * place of the game's code, reading the same words. Nothing here writes what a step reads: a trace is the same with
 * and without them. In a plain start (the mode word 0), or with its word 0, each leaves the game's own value.
 *
 *   trail_record, trail_streak, trail_bolts, trail_sparkles   the seats' boost trail colours (sites_trail.py)
 *   custom_paint, custom_colour, custom_record                 a custom seat's paint and name (sites_custom.py)
 *   seat_pilot (22 sites)                                       a custom seat's own pilot (sites_pilot.py)
 *   face_mark                                                   the mark on the followed racer's portrait (sites_faces.py)
 *   icon_port                                                   no rank icon over the racer the HUD follows (rankicons.py)
 *   view_slot, view_seat (25 sites)                             first person is the viewed racer's (raceview.py)
 *   meter_energy                                                energy over a mode's max energy (sites_energy.py)
 *   mark_body, mark_body_end, mark_deferred                     Aurora's draw marks (sites_marks.py), and every
 *   mark_task, mark_queued, mark_kind                           other kind's (gfxfound)
 *   mark_screen                                                 the original game's own screens (SCREEN 14, fzr2 P1)
 *   mark_icon                                                   a place icon names its machine (render1-vk119)
 *   host_band                                                   the menus' backdrop's parts told to a host that plays it
 *   camera_index_*, camera_view, camera_aa84, camera_ac08       the cameras' record 0 (sites_camera.py, sites.py)
 *   mine_shown, mine_fade                                       a mine that comes back fades in (sites_mines.py)
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stddef.h>

#include "sim_image.h"

/* ============================================================================================================
 * The seats' trail colours (sites_trail.py): the race block's table at RACE_TRAILS, an entry of TRAIL_ENTRY bytes a
 * seat: +0 the flame's idle colour, +4 its boost colour, +8 the sparks' colour, each 0x01RRGGBB (0: the game's own).
 * Each is drawn at the trails' one level (trail_word).
 * ============================================================================================================ */
#define TRAIL_SEATS 30u
#define TRAIL_NORMAL 0u
#define TRAIL_BOOST 4u
#define TRAIL_SPARKS 8u
#define OVER_255 0x3B808081u   /* 1/255, a float (the routine's constant) */

static float f_of(uint32_t bits) { float f; __builtin_memcpy(&f, &bits, 4); return f; }
static uint32_t bits_of(float f) { uint32_t u; __builtin_memcpy(&u, &f, 4); return u; }

/* `lookup`: the seat's entry word at `which`, 0 for a seat outside the table (cmplwi, bge: an unsigned bound).
 * Ours, not the image's routine: the word's colour is held to the one level every trail is drawn at
 * (sim_trail_locked, sim_image.h), whoever wrote the block (the core from a match start or a replay, the Garage), so
 * no racer's flame is dark or grey; a word whose colour has no hue is 0, the game's own. */
static uint32_t trail_word(int32_t seat, uint32_t which)
{
    if (!sim_img_race_on() || (uint32_t)seat >= TRAIL_SEATS)
        return 0;
    const uint32_t w = sim_img_race(SIM_IMG_RACE_TRAILS + (uint32_t)seat * SIM_IMG_TRAIL_ENTRY + which);
    const uint32_t rgb = w ? sim_trail_locked(w & 0xFFFFFFu) : 0;
    return rgb ? 0x01000000u | rgb : 0;
}

/* `trail_floats`' part: the byte at `shift` as a float, 0 to 255 (2^52 + k less 2^52 as a double, then frsp: exact) */
static float trail_part(uint32_t w, uint32_t shift) { return (float)((w >> shift) & 0xFFu); }

/* trail_record (fn_1_9885C 0x98880, `lwz r3, 0x28(r30)`): before the game copies the idle colour (+0x28) to the
 * colour it blends (+0x468), the seat's words over the record's idle (+0x28..) and boost (+0x34..) colours. The seat:
 * the record's +0x48 is its machine's block, whose +4 is the racer index (`lha 11, 4(31)`). */
void sim_rule_trail_record(void *record)
{
    if (!sim_img_race_on())
        return;
    const uint32_t r = SIM_A(record);
    const int32_t seat = (int16_t)sim_g16(sim_g32(r + 0x48u) + 4u);
    const uint32_t at[2] = {0x28u, 0x34u}, which[2] = {TRAIL_NORMAL, TRAIL_BOOST};
    for (int i = 0; i < 2; i++) {
        const uint32_t w = trail_word(seat, which[i]);
        if (w == 0)
            continue;
        sim_s32(r + at[i], bits_of(trail_part(w, 16)));
        sim_s32(r + at[i] + 4u, bits_of(trail_part(w, 8)));
        sim_s32(r + at[i] + 8u, bits_of(trail_part(w, 0)));
    }
}

/* `trail_sparks`: the seat's sparks word (0: none, the game's own colour stays) */
uint32_t sim_rule_trail_sparks(int32_t seat) { return trail_word(seat, TRAIL_SPARKS); }

/* its parts, 0 to 1: the byte's float times 1/255 in single precision (fmuls f1, f1, f7) */
float sim_rule_trail_spark(uint32_t w, uint32_t shift) { return trail_part(w, shift) * f_of(OVER_255); }

/* ============================================================================================================
 * The seats' custom machines in the pictures (sites_custom.py: custom_paint, custom_colour, custom_record). The record
 * made up for a seat's entry (sim_rule_custom_record, sim_rules_seat.c: entry - CUSTOM_RECORD) has the entry's parts
 * where a garage record has its own, so the game's routines read the entry.
 * ============================================================================================================ */
#define CUSTOM_SEATS 30u
#define CUSTOM_TABLE (SIM_IMG_RACE + SIM_IMG_RACE_CUSTOM)
#define CUSTOM_FAKE_LOW (CUSTOM_TABLE - SIM_IMG_CUSTOM_RECORD)   /* the first entry's made-up record */
#define CUSTOM_PILOT 28u                                          /* an entry's pilot byte */
_Static_assert(SIM_IMG_CUSTOM_RECORD == 0x81A0u && SIM_IMG_CUSTOM_ENTRY == 32u, "sites_custom.py's entry");

/* custom_colour (fn_1_151C9C 0x151CD4, r29 the record): a record made up for an entry (FAKE_LOW, SEATS x ENTRY on:
 * cmplwi, bge), in a race */
int sim_rule_custom_made(uint32_t record)
{
    return sim_img_race_on() && record - CUSTOM_FAKE_LOW < CUSTOM_SEATS * SIM_IMG_CUSTOM_ENTRY;
}

/* seat_pilot (sites_pilot.py; r3 the machine id, r11 the seat): a custom seat's (id CUSTOM_ID, an entry) pilot, the
 * entry's byte 28 (a stock machine id whose pilot it is); else the id as it was */
int32_t sim_rule_seat_pilot(int32_t id, int32_t seat)
{
    if (id != (int32_t)SIM_IMG_CUSTOM_ID || !sim_img_race_on() || (uint32_t)seat >= CUSTOM_SEATS)
        return id;
    const uint32_t entry = CUSTOM_TABLE + (uint32_t)seat * SIM_IMG_CUSTOM_ENTRY;
    return sim_g32(entry) != 0 ? (int32_t)sim_g8(entry + CUSTOM_PILOT) : id;
}

/* of_car: the seat of a car (its racer, +0x32C; the racer's index, +4), and its pilot */
int32_t sim_rule_car_pilot(int32_t id, const void *car)
{
    if (id != (int32_t)SIM_IMG_CUSTOM_ID || !sim_img_race_on())
        return id;
    return sim_rule_seat_pilot(id, (int16_t)sim_g16(sim_g32(SIM_A(car) + 0x32Cu) + 4u));
}

/* ============================================================================================================
 * The face board's mark (sites_faces.py face_mark, fn_1_C8294 0xC86CC `lwz r0, 0x18(r31)`).
 * ============================================================================================================ */
#define LOCAL_SEAT (SIM_IMG_SLOT + 4u)    /* the slot 'FZSI' +4: this game's seat */

/* rankicons.followed: the racer the HUD follows: the one answer (sim_image.h sim_seat_view; render1-vk142: it was the
 * camera record's racer here, machine 0 at a lobby race's start for a racer at another seat) */
static int32_t followed(void) { return sim_seat_view(); }

/* the row's mark (entry +0x18) with its racer (+4): on the race's board (`board`, r15, not 0) the followed racer's
 * row is marked (0), the others not (-1); on the results page the local seat's; a plain start: the game's word */
int32_t sim_rule_face_mark(int32_t mark, uint32_t racer, int32_t board)
{
    if (!sim_img_race_on())
        return mark;
    return (int32_t)racer == (board ? followed() : (int32_t)sim_g32(LOCAL_SEAT)) ? 0 : -1;
}

/* ============================================================================================================
 * The countdown's starter (render1-vk136; rule-sites-picture.tsv starter_machine, fn_1_104730 `mode = camera_get_mode()`; the
 * owner on try copy 9: "The countdown monitors are in the wrong position because they start depending on where the camera is.
 * You should start them based on where the camera will end instead."). The starter (fn_1_1049E0, at the countdown's 420) places
 * its three monitors once, in front of a machine: its place (+0x7C, fn_1_862D4) and turn (+0xEC, fn_1_8636C), the machine being
 * camera_get_mode() = fn_1_6B48: the chase record's racer (+2). On a console that is the player's. In a race of ours the
 * record follows machine 0 from the race's set-up (fn_1_8298: the machine of port 0) until the image's set-up turns it
 * (app_step.c chase_on_own_seat, after a step whose camera is the chase's), and the 420 runs in that first chase step (run l0,
 * a racer at seat 1: step 2, the record's racer 0): the monitors stood 40 ahead of machine 0, 6 units left of the player's and
 * 13 behind, and stayed there through the countdown (seen large and to the left from the player's camera). So the machine is
 * the one the camera ends on: the local seat while racing (the seat slot's +4; a replay's, the seat it watches), the racer the
 * image's cameras follow while spectating (+56, +252). Picture only: the starter's record (.bss 0x85298) is read by its own
 * step and draw alone, in no checksum (net/checksum.cpp: the machines' blocks and progress records); a plain start (no race of
 * ours) and a racer at seat 0 do what the game did.
 * ============================================================================================================ */
int32_t sim_rule_starter_machine(int32_t stock)
{
    if (stock < 0 || !sim_img_race_on())
        return stock;
    const int seat = sim_seat_view();   /* (the one answer: sim_image.h, render1-vk142) */
    return seat >= 0 && (uint32_t)seat < sim_img_machine_n() ? (int32_t)seat : stock;
}

/* ============================================================================================================
 * The rank icons (rankicons.py `icon`: fn_1_12999C's two reads of a machine's port, 0x129AA8 `lbz r0, 0x475(r30)` and
 * 0x129AC0, r30 the machine). The game draws 1ST, 2ND, 3RD over the machines in those places and leaves out the one
 * whose port is the viewport's own (fn_1_5910: 0 in a race of ours). Only seat 0 has a port, so the icon stood over
 * the racer watched in a replay or after the finish, and over a local racer in another seat (the owner, 2026-11-17:
 * "the 1st/2nd/3rd banner showing up above your racer while the replay is going"). Both reads give 0 for the racer
 * the HUD follows and -1 for the others: no icon over the racer watched, and it moves with the camera's racer. A
 * mode's `hide s, RANK` (MODE_HUD +8, the core's HUD pass) gives 0 for every machine: no icons at all. The image's
 * test counters (memmap.ICONS) are not here.
 * ============================================================================================================ */
#define MODE_HUD_RANK (SIM_IMG_MODE_HUD + 8u)   /* not 0: the viewed racer's RANK is hidden, the rank icons with it */
int32_t sim_rule_icon_port(const void *machine, int32_t port)
{
    if (!sim_img_race_on())
        return port;
    if (sim_g32(MODE_HUD_RANK) != 0)
        return 0;
    return sim_img_seat_of(SIM_A(machine)) == followed() ? 0 : -1;
}

/* ============================================================================================================
 * First person is the viewed racer's (raceview.py SLOT_READS and SLOT_CALLS, 25 reads of a machine's viewport slot,
 * +0x475: `lbz rt, 0x475(ra)` in fn_1_59EE4, fn_1_5F654, fn_1_64FB8, fn_1_68B6C, fn_1_694A4, fn_1_69BCC, fn_1_6A7A4,
 * fn_1_6BFB8, fn_1_86A2C and fn_1_9A0A8, and the `extsb r29, r3` after fn_1_86634 in fn_1_5D378 and fn_1_5D500). The
 * game asks through that slot "is this machine's camera in view 0?": the car's near-camera fade fn_1_86A2C (which hides
 * the machine the camera sits in), the burner's fade fn_1_9A0A8 and the effects' tests. fn_1_83070 gives the slot to
 * the humans' machines, so 0 to seat 0 in every race of ours and -1 to the others: with only the view opened
 * (vo_port, vo_bits below; the spectator's and a replay's view 0) the racer watched was drawn around the camera (the
 * owner, 2026-11-17: "The FPV view when spectating shows the machine inside") and seat 0's machine was the one faded
 * and given the effects. Each read gives 0 for the racer the cameras follow (`followed` above: the local seat while
 * racing, the racer watched after the finish, when out, live or in a replay) and 0xFF for the others; with camera_view
 * (a slot that is none of the four is in no view 0) that is the stock game for the machine actually viewed. The
 * slot's other readers (0x68C60, 0x6A814, 0x6A990: not about the view) stay the game's. Nothing is written: +0x475 is
 * in the checksum and stays seat 0's; the answers go to drawings and to effect records only (raceview.py's account).
 * ============================================================================================================ */
/* `machine` the machine's block (+4 its number, `lha`), `slot` the game's own read of its +0x475 */
uint8_t sim_rule_view_slot(const void *machine, uint8_t slot)
{
    if (!sim_img_race_on())
        return slot;
    return sim_img_seat_of(SIM_A(machine)) == followed() ? 0u : 0xFFu;
}
/* the effects' form (vo_effect): `seat` the effect's machine's number (+0x18), `slot` fn_1_86634's answer for it */
uint8_t sim_rule_view_seat(int32_t seat, uint8_t slot)
{
    if (!sim_img_race_on())
        return slot;
    return seat == followed() ? 0u : 0xFFu;
}

/* ============================================================================================================
 * The energy meter (sites_energy.py meter_energy, fn_1_867F8 0x86808 `lfs f1, 0x184(r3)`, r3 the machine).
 * ============================================================================================================ */
#define MACHINE_FULL 0x5DAu      /* the mode's max energy, a halfword: 100 the game's */
float sim_rule_meter_energy(const void *machine, float energy)
{
    if (!sim_img_race_on())
        return energy;
    const uint32_t full = sim_g16(SIM_A(machine) + MACHINE_FULL);
    if (full == 100u)
        return energy;
    /* (2^52 + full) less 2^52, then fsubs: full exactly; energy x 100.0f (fmuls), then / full (fdivs) */
    return (energy * 100.0f) / (float)full;
}

/* ============================================================================================================
 * Aurora's draw marks (sites_marks.py; the recomp's port/moderngekko/src/marks.cpp MarkCall), extended to every kind
 * of draw (gfxfound: the per-draw identities of AURORA_GBUF, Aurora's lib/gx/gbuffer.hpp): which object the next
 * draws are, told at the game's own draw sites. Every start, no mode test; the drawing only: memory is read, never
 * written (gfx_draw_mark: nothing without Aurora). A tag (aurora_present.h): bits 0-7 1 + the machine, 8-15 the kind,
 * 16-23 a burner's 1 + slot.
 *
 * The sites, all the game's own:
 *   - mark_body / mark_end: CarDisp fn_1_84860 (sites_marks.py), BODY of the car's machine;
 *   - mark_task / mark_end: the task manager fn_1_407C's call of a draw task (the draw manager's tasks only): the
 *     kind of the task's function (kinds_by_task, game-wide objects named once; never per course);
 *   - mark_queued: DrawOrdSys's queue fn_1_5489C: the kind current when a deferred node is queued, kept by node;
 *   - mark_deferred / mark_end: the walker fn_1_547F8's call of a node (sites_marks.py's mark_deferred): BURNER of
 *     the burner's draw fn_1_98F28 as before; the kind of a node's callback when it has one of its own, else the kind
 *     its node was queued with (the shared model nodes keep their owner's: a placed object's, an effect's, a body's);
 *   - mark_kind / mark_end: spans of one kind (the particles' and trails' flush after the walk: EFFECT; the HUD's
 *     draws in fn_1_37AA8 and the 2D section of the main loop: HUD; app-sites.tsv).
 * Marks nest (DrawOrdSys runs inside a list 0 task's picture of a shadow): a stack, and only a change is told.
 * ============================================================================================================ */
/* the renderer's gfx_draw_mark, set when Aurora starts (gfx_aurora.c); none: no marks (the sim's own tools) */
void (*sim_draw_mark)(uint32_t tag);
#define TAG_BODY 1u
#define TAG_BURNER 2u
#define TAG_COURSE 4u
#define TAG_SCENERY 5u
#define TAG_EFFECT 6u
#define TAG_SHADOW 7u
#define MARK_SHADOW_DECAL (1u << 16)   /* the SHADOW mark's bits 16-23: 1 the road decal (fn_1_571E8), 0 the shadows' pictures */
#define TAG_HUD 8u
#define TAG_HELPER 11u   /* depth only, no colour (StarterDisp's box: rule-sites-picture.tsv mark_kind HELPER) */
/* SCREEN (14, fzr2 P1; 13 is P4's QUEUE2D): the original game's own screens outside a race, which no other kind names; bits 0-7 which one
 * (mark_screen rows, kinds_by_task). Classic (--original-game) draws them; Piconet's own menu plays only the backdrop,
 * as the host (the Garage: its marks are the host's, mark_in_host). A draw mark only: the same pictures. */
#define TAG_SCREEN 14u
#define SCREEN_BACKDROP 1u   /* the menus' backdrop fn_1_133E04 (rings, frames, bands, its full-screen image) */
#define SCREEN_PICTURE 2u    /* a select screen's picture: fn_1_8D3F8's content and fn_1_8D210's (into an EFB copy, or straight into the picture)
                              * apart from its machines and pilots (mark_menu_body: BODY with no machine): Time Attack's course preview, the rest */
#define SCREEN_BETWEEN 3u    /* custom_memcard.c's draw task fn_1_132488 (the GP's between-races screen, phase 0x26) */
#define SCREEN_LOAD 4u       /* sel_static_disp.c's draw task fn_1_13C1A0 (the race's load plate, phase 0x25) */
#define SCREEN_GARAGE 5u     /* SCREEN_PICTURE's content while the game's mode is Customize (5: the Garage's room, the shop's and the emblem editor's
                              * pictures; customize.rel's callbacks through fn_1_8D1EC and fn_1_8D3F8), mark_picture (fzr3 classic) */
#define SCREEN_MOVIE 6u      /* the movie module's frame task fn_5_2E00 (rule-sites-picture.tsv): the frame, subtitles, fades */
#define SCREEN_CLEAR 7u      /* the game's clear quad fn_80008204 drawn under no other mark (mark_clear, below) */
#define MARK_GLOW_OK 0x80000000u   /* the host's own: a course placement drawn in a load ("The world's glows", below); never told */
#define MARK_DEPTH 16u
/* (the running thread's drawing: a view's race draws on its own runner, DESIGN.md piece B) */
static SIM_THREAD uint32_t mark_stack[MARK_DEPTH], mark_depth, mark_told;
/* (render1-a3, step 2 item 3) the thing each open mark draws: an object_slot site's object (the course loop's placement record,
 * a meteor, the starter: its address, stable while it lives), else the one of the mark around it. Read by the MODEL packet
 * (gfx_fzr_geom.c) with the mark: the instance's stable id is (mark, thing) */
static SIM_THREAD uint32_t thing_stack[MARK_DEPTH];
/* the scene load (app/app_sceneload.c, set at the program's start; none: nothing): CarDisp's entry, with 1 + the machine
 * (its drawn body frame read there, under the view it is drawn with) */
void (*sim_scene_body)(uint32_t machine);
/* ... and its flames' share for a machine (1 + racer order): 1 as they are (NULL: none) */
float (*sim_burner_share)(uint32_t machine);
/* The host's drawing (gfx.h gfx_draw_mark inside the overlay: the menu's) calls the game's own draws (a machine's model,
 * DrawOrdSys's walk and flush fn_1_545B8, the stand's trail): while it draws, every draw is the host's and carries the
 * host's mark, so the game's marks are not told there and a node queued there keeps the host's. Before (native/viewcut,
 * 2026-11-16) the flush's span ended on "none" and the queued nodes kept none: the menu's machines after a cell's flush
 * were the race's world to high refresh's pictures between, moved by the race camera's correction (the Garage grid
 * scattered in the pictures between, the chosen machine's outline left behind as a green blob). */
static SIM_THREAD int mark_in_host;
static SIM_THREAD uint32_t mark_host;
static void mark_tell(uint32_t tag)
{
    if (mark_in_host)
        return;
    tag &= ~MARK_GLOW_OK;
    if (tag != mark_told && sim_draw_mark) {
        mark_told = tag;
        sim_draw_mark(tag);
    }
}
/* (render1-a3s8) the host's mark now: inside a span of the host's machine models (mark_menu_body's, below) it carries
 * MARK_HOST_MACHINE. ONE source for the told mark and for MODEL's (mark_thing): both read this */
static SIM_THREAD uint32_t menu_body_depth, menu_body_host;
#define MARK_HOST_MACHINE (1u << 16)
static uint32_t host_mark(void) { return menu_body_host ? mark_host | MARK_HOST_MACHINE : mark_host; }
static uint32_t mark_now(void)
{
    if (mark_in_host)
        return host_mark();
    return mark_depth ? mark_stack[(mark_depth > MARK_DEPTH ? MARK_DEPTH : mark_depth) - 1u] : 0u;
}
/* gfx_frame.c gfx_draw_mark: the host told `tag` (the one told now); `in_host`: inside the overlay */
void sim_rule_mark_host(uint32_t tag, int in_host)
{
    mark_told = tag;
    mark_host = tag;
    mark_in_host = in_host != 0;
}
/* (tags-2) gfx_frame.c's HUD piece, the host's drawing between two of the game's draws (the name tags at the post point): the
 * marks put back as they were before it (the one told, the host's), outside the host's drawing, so the game's next mark is told
 * as before and a draw of the game's with no mark of its own keeps the one it had */
void sim_rule_mark_host_back(uint32_t told, uint32_t host)
{
    mark_told = told;
    mark_host = host;
    mark_in_host = 0;
}
/* APP_DRAW_PARTS=1 (a measure, off by default; native-render): the game thread's time in the drawing by the mark's kind
 * (the game's draw code and the GX device's write side together: the time between two mark changes is the kind's that was
 * current), each draw manager task's own time by its function (the task's call: marks pushed for every task while on), and
 * the course placements drawn (object_slot calls by part). The shown race only (gfx_background 0). A line every 600 shown
 * frames (gfx_frame.c gfx_run_overlay_hook prints it). Reads a clock; changes nothing drawn or stepped. */
#include <stdlib.h>
#include <time.h>
extern __thread int gfx_background;   /* gfx_dev.c (thread-local: gfx.h) */
#define PARTS_KINDS 16u
#define PARTS_TASKS 64u
static SIM_THREAD int parts_on = -1;
static SIM_THREAD double parts_t, parts_kind_s[PARTS_KINDS], parts_task_s[PARTS_TASKS];
static SIM_THREAD uint32_t parts_task_fn[PARTS_TASKS], parts_task_n[PARTS_TASKS], parts_slots[8];
static SIM_THREAD double parts_stack_t[MARK_DEPTH];
static SIM_THREAD uint32_t parts_stack_task[MARK_DEPTH];
static double parts_now(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
static int parts(void)
{
    if (parts_on < 0) {
        const char *v = getenv("APP_DRAW_PARTS");
        parts_on = v && v[0] == '1';
    }
    return parts_on && !gfx_background;
}
/* before a change of mark: the time since the last change is the kind's that was current (none outside any mark) */
static void parts_charge(void)
{
    const double now = parts_now();
    if (mark_depth)
        parts_kind_s[(mark_now() >> 8 & 0xFFu) < PARTS_KINDS ? mark_now() >> 8 & 0xFFu : 0u] += now - parts_t;
    parts_t = now;
}
/* gfx_frame.c's frame (APP_DRAW_PARTS's line is printed there: no stdio in a step's objects): 1 when on; the sums since the
 * last take, then zero */
int sim_rule_draw_parts_on(void) { return parts(); }
void sim_rule_draw_parts_take(double kind_s[16], uint32_t task_fn[64], double task_s[64], uint32_t task_n[64], uint32_t slots[8])
{
    for (uint32_t k = 0; k < PARTS_KINDS; k++)
        kind_s[k] = parts_kind_s[k], parts_kind_s[k] = 0;
    for (uint32_t i = 0; i < PARTS_TASKS; i++)
        task_fn[i] = parts_task_fn[i], task_s[i] = parts_task_s[i], task_n[i] = parts_task_n[i], parts_task_s[i] = 0, parts_task_n[i] = 0;
    for (uint32_t i = 0; i < 8u; i++)
        slots[i] = parts_slots[i], parts_slots[i] = 0;
}
static uint32_t parts_task_index(uint32_t fn)
{
    for (uint32_t i = 0; i < PARTS_TASKS; i++)
        if (parts_task_fn[i] == fn || parts_task_fn[i] == 0) {
            parts_task_fn[i] = fn;
            return i;
        }
    return PARTS_TASKS - 1u;
}
static void mark_push(uint32_t tag)
{
    if (parts())
        parts_charge();
    if (mark_depth < MARK_DEPTH)
        parts_stack_task[mark_depth] = 0;
    if (mark_depth < MARK_DEPTH)
        mark_stack[mark_depth] = tag, thing_stack[mark_depth] = mark_depth && mark_depth <= MARK_DEPTH ? thing_stack[mark_depth - 1u] : 0u;
    mark_depth++;
    mark_tell(mark_now());
}
/* mark_end: the mark around these draws ends; the one around it again */
void sim_rule_mark_end(void)
{
    if (parts()) {
        parts_charge();
        if (mark_depth && mark_depth <= MARK_DEPTH && parts_stack_task[mark_depth - 1u]) {
            const uint32_t i = parts_stack_task[mark_depth - 1u] - 1u;
            parts_task_s[i] += parts_t - parts_stack_t[mark_depth - 1u];
            parts_task_n[i]++;
        }
    }
    if (mark_depth)
        mark_depth--;
    mark_tell(mark_now());
}
#define CAR_MACHINE 0x32Cu
#define NODE_RECORD 8u
#define RECORD_MACHINE 0x48u
#define BURNERS SIM_BSS(0x6EA04)          /* facts BURNERS_AT (MAIN_REL + BURNERS, burner.c's pool) */
#define BURNER_FIRST 0x80u
#define BURNER_SIZE 0x4ACu
#define BURNER_SLOTS 120u
#define BURNER_DRAW SIM_TEXT(0x98F28)     /* fn_1_98F28: the burner's draw callback */
#define DRAW_MANAGER SIM_BSS(0x25CA4)     /* G+0x220A4: the draw manager (fn_1_37AA8's fn_1_435C) */

/* 1 + the machine whose block this is (racer order), 0 for any other */
static uint32_t mark_machine(uint32_t block)
{
    const uint32_t first = sim_g32(SIM_MACHINE_ARRAY);
    if (first == 0 || block < first || block >= first + 30u * SIM_MACHINE_SIZE || (block - first) % SIM_MACHINE_SIZE)
        return 0;
    return (block - first) / SIM_MACHINE_SIZE + 1u;
}
/* 1 + the slot of this burner record in the game's pool, 0 for any other */
static uint32_t mark_burner_slot(uint32_t record)
{
    const uint32_t first = sim_g32(BURNERS) + BURNER_FIRST;
    if (first == BURNER_FIRST || record < first || record >= first + BURNER_SLOTS * BURNER_SIZE ||
        (record - first) % BURNER_SIZE)
        return 0;
    return (record - first) / BURNER_SIZE + 1u;
}
/* mark_body (CarDisp fn_1_84860's entry; the car object: +0x32C its machine's block) */
void sim_rule_mark_body(const void *car)
{
    const uint32_t m = mark_machine(sim_g32(SIM_A(car) + CAR_MACHINE));
    mark_push(m ? TAG_BODY << 8 | m : 0);
    if (sim_scene_body && m)
        sim_scene_body(m);
}
/* mark_icon (render1-vk119; rule-sites-picture.tsv: each of fn_1_12999C's draws of a machine's place icon, fn_1_129D9C with the
 * machine's drawn frame, `machine` the machine's block): the HUD's mark with MARK_HUD_ICON in bits 16-23 and 1 + the machine, so
 * the pictures between carry the icon on its machine's place, not turned with it (the old build's Icon class, 4191117 redraw.cpp,
 * which read it from the draw's data: a model scaled 2 times or more standing 4 to 40 units over a machine); since stage 2's cut
 * every HUD draw was held still on the screen while the machine under it moved. sim_rule_mark_end after the draw */
#define MARK_HUD_ICON (1u << 16)
void sim_rule_mark_icon(const void *machine)
{
    mark_push(TAG_HUD << 8 | MARK_HUD_ICON | mark_machine(SIM_A(machine)));
}
/* mark_car (the host's call of a game draw of a car's own outside CarDisp: menu_emblem.c's emblem draw fn_1_FCFA4, a
 * seat's shells with its emblems projected on them): that car's machine's body mark around it (sim_rule_mark_end after),
 * so its draws are its machine's, as CarDisp's are: the scene load keeps them real with their machine (Aurora's load_mark
 * marks a body draw's machine in the motion target; under the world's mark the shells, drawn over the whole body, made
 * the anchor's machine the world's there and it was taken apart with it: the owner, 2026-11-20, try-0108), and high
 * refresh's pictures between move them with it. A car with no machine of the race: the mark around it again. 1 pushed */
int sim_rule_mark_car(uint32_t car)
{
    if (!sim_draw_mark || !car)
        return 0;
    const uint32_t m = mark_machine(sim_g32(car + CAR_MACHINE));
    mark_push(m ? TAG_BODY << 8 | m : mark_now());
    return 1;
}

/* The draw manager's tasks by their function (the game's task names, .data 0x5730 on; registered in game.c, car.c,
 * alloc.c, bg_tow.c, phys.c): what each draws. 0: the task marks itself (CarDisp) or draws what its nodes say
 * (DrawOrdSys) or nothing (lights, fog, LOD, BurnerDisp's queue): the mark around it stands. */
static const struct { uint32_t fn, kind, which; } kinds_by_task[] = {
    {0x568F8, TAG_SHADOW},   /* CarShadowPreRend: a machine's shadow picture */
    {0xE95B4, TAG_SHADOW},   /* PhysShadowPreRend: the moving objects' shadow pictures */
    {0x58C6C, TAG_EFFECT},   /* EffectDispBefore */
    {0x58994, TAG_EFFECT},   /* EffectDisp */
    {0x58D38, TAG_EFFECT},   /* EffectDispAfter */
    {0xD27B8, TAG_HUD},      /* Face: the portraits */
    {0x9A7BC, TAG_COURSE},   /* BackGroundDisp: the course's placed models (road, rails, props, backdrop) */
    {0x78EBC, TAG_SCENERY},  /* StageDisp: the course's static objects */
    {0xE38D4, TAG_SCENERY},  /* PhysObjDisp: the course's moving objects */
    {0xE39F0, TAG_SCENERY},  /* PhysObjPostDisp */
    {0x154798, TAG_HUD},     /* the replay's memory card dialog */
    {0x12907C, TAG_HUD},     /* CheckDisp: the markers */
    {0x63D4, TAG_HUD},       /* the TV and replay cameras' overlay */
    {0x3F8EC, TAG_HUD},      /* yajirushi_disp: the arrow */
    {0x15C36C, TAG_HUD},     /* GameResultDisp: the banners */
    {0xF23E8, TAG_BODY},     /* the Story ghost's machine rising at the start line (chapter 9; no seat) */
    {0x92530, TAG_BODY},     /* a pilot's model as a task (the ceremony's and the interview's pilots: no machine) */
    {0x1050D0, TAG_SCENERY},  /* StarterDisp: the countdown's starter (a piece with a slot is OBJECT by its object_slot row; its depth box HELPER;
                               * until fzr3 classic its pieces without a slot were under no mark: 330 GX draws a frame at the race's start) */
    {0x132488, TAG_SCREEN, SCREEN_BETWEEN},   /* custom_memcard.c: the between-races screen (its backdrop inside) */
    {0x13C1A0, TAG_SCREEN, SCREEN_LOAD},      /* sel_static_disp.c: the race's load plate (its backdrop inside) */
};
/* The deferred draws' callbacks with an object of their own (font.c's walker; their queuers: burner.c, shadowmap.c,
 * effect.c, accessory.c, the bg_* units) */
static const struct { uint32_t fn, kind; } kinds_by_callback[] = {
    {0x571E8, TAG_SHADOW},                                            /* a machine's shadow on the road */
    {0x5EB98, TAG_EFFECT}, {0x5FEBC, TAG_EFFECT}, {0x638E8, TAG_EFFECT},
    {0x64388, TAG_EFFECT}, {0x652F4, TAG_EFFECT}, {0x65748, TAG_EFFECT},
    {0x103FCC, TAG_SCENERY}, {0xD7C44, TAG_SCENERY}, {0xD8878, TAG_SCENERY},
    {0xDB53C, TAG_SCENERY}, {0xDC764, TAG_SCENERY}, {0x57E84, TAG_SCENERY},
    {0x12A0E0, TAG_HUD},                                              /* CheckDisp's marker */
};
/* mark_task (fn_1_407C, before a task's call: `manager` the manager it runs, `node` the task's node: +0 its function,
 * +4 its argument): 1 when a mark was pushed (mark_end after the call) */
/* the draw managers: the race's (DRAW_MANAGER), and the cup's ceremony's and the winner's interview's own, which run the same
 * draw tasks (BackGroundDisp, StageDisp, the effects ..) for their scenes: winning.rel fn_15_260 runs its .bss +0x10 (and, with
 * +0x21 set, +0x28) a viewport, interview.rel fn_17_2B4 its .bss +0x18 (fzr3 classic: until then the podium and the studio
 * were under no mark, 11447 and 6102 GX draws a frame). A module not loaded has no .bss (0). */
static int mark_draw_manager(uint32_t manager)   /* 1 the race's, 2 the ceremony's or the interview's own, 0 no draw manager */
{
    if (manager == sim_g32(DRAW_MANAGER))
        return 1;
    const uint32_t winning = sim_module_section[15][6], interview = sim_module_section[17][6];
    return (winning && (manager == sim_g32(winning + 0x10u) || manager == sim_g32(winning + 0x28u))) ||
           (interview && manager == sim_g32(interview + 0x18u)) ? 2 : 0;
}
int sim_rule_mark_task(uint32_t manager, const void *node)
{
    const int managed = sim_draw_mark && manager ? mark_draw_manager(manager) : 0;
    if (!managed)
        return 0;
    const uint32_t fn = sim_g32(SIM_A(node));
    const uint32_t depth = mark_depth;
    int pushed = 0;
    for (size_t k = 0; k < sizeof kinds_by_task / sizeof kinds_by_task[0]; k++)
        if (fn == SIM_TEXT(kinds_by_task[k].fn)) {
            mark_push(kinds_by_task[k].kind << 8 | kinds_by_task[k].which);
            pushed = 1;
            break;
        }
    /* a task of the ceremony's or the interview's own (winning.rel's and interview.rel's draw functions: 23 and 710 GX draws
     * a frame), and any other the table does not name there: SCENERY. A task that marks itself (CarDisp)
     * or draws what its nodes say (DrawOrdSys) tells its own inside. */
    if (!pushed && managed == 2)
        mark_push(TAG_SCENERY << 8), pushed = 1;
    if (!pushed && parts())
        mark_push(mark_now()), pushed = 1;   /* (APP_DRAW_PARTS: every task timed; the same mark, so nothing told) */
    if (pushed && parts() && depth < MARK_DEPTH) {
        parts_stack_task[depth] = parts_task_index(fn - SIM_TEXT(0)) + 1u;
        parts_stack_t[depth] = parts_t;
    }
    return pushed;
}
/* mark_queued (fn_1_5489C, a deferred node put on DrawOrdSys's list): the mark current then, kept by the node */
/* (render1-vk118: 2048 with 8 probes let a full race start's effects push live nodes out at the eighth probe: 8-26 machines'
 * road decals a run lost the machine they were queued under, at held frames 165-200; the table is never emptied, so it is sized
 * for the stale nodes it keeps) */
#define QUEUED 16384u
#define QUEUED_PROBES 16u
static SIM_THREAD struct { uint32_t node, tag; } queued[QUEUED];
void sim_rule_mark_queued(const void *node)
{
    if (!sim_draw_mark || !node)
        return;
    const uint32_t at = SIM_A(node);
    uint32_t h = (at >> 3) * 2654435761u >> 18;   /* (14 bits) */
    for (uint32_t probe = 0; probe < QUEUED_PROBES; probe++, h = (h + 1u) & (QUEUED - 1u))
        if (queued[h].node == at || queued[h].node == 0 || probe == QUEUED_PROBES - 1u) {
            queued[h].node = at, queued[h].tag = mark_now();
            return;
        }
}
static uint32_t queued_tag(uint32_t at)
{
    uint32_t h = (at >> 3) * 2654435761u >> 18;
    for (uint32_t probe = 0; probe < QUEUED_PROBES; probe++, h = (h + 1u) & (QUEUED - 1u))
        if (queued[h].node == at)
            return queued[h].tag;
    return 0;
}
/* mark_deferred (fn_1_547F8's call of a node's callback): 1 when a mark was pushed (mark_end after the call) */
int sim_rule_mark_deferred(const void *node, uint32_t callback)
{
    if (!sim_draw_mark)
        return 0;
    if (callback == BURNER_DRAW) {
        const uint32_t record = sim_g32(SIM_A(node) + NODE_RECORD);
        const uint32_t m = mark_machine(sim_g32(record + RECORD_MACHINE));
        mark_push(m ? mark_burner_slot(record) << 16 | TAG_BURNER << 8 | m : TAG_BURNER << 8);
        return 1;
    }
    for (size_t k = 0; k < sizeof kinds_by_callback / sizeof kinds_by_callback[0]; k++)
        if (callback == SIM_TEXT(kinds_by_callback[k].fn)) {
            /* an effect's node keeps the machine its record was drawn under (mark_effect, when it was queued); (render1-vk118) a
             * machine's road decal the machine of the BODY mark it was queued under (fn_1_5745C, from CarDisp's mark_car): the
             * pictures between move it with that machine, as the GX path's notes did by its data (whole near it) until stage 2's
             * cut; with no machine in its mark it moved as the world, three shadows behind the machine a field at 240 */
            const uint32_t kind = kinds_by_callback[k].kind;
            const uint32_t q = kind == TAG_EFFECT || kind == TAG_SHADOW ? queued_tag(SIM_A(node)) : 0u;
            const uint32_t qk = q >> 8 & 0xFFu;
            /* (a machine's road decal carries MARK_SHADOW_DECAL in bits 16-23, so a part can claim the decals without the
             * silhouettes' meshes, which are under the same kind: Aurora fzr Hooks::claimBits16Kinds; fzr batch 5) */
            mark_push(kind << 8 | (kind == TAG_SHADOW ? MARK_SHADOW_DECAL : 0u) |
                      ((kind == TAG_EFFECT && qk == TAG_EFFECT) || (kind == TAG_SHADOW && qk == TAG_BODY) ? q & 0xFFu : 0u));
            return 1;
        }
    const uint32_t tag = queued_tag(SIM_A(node));
    mark_push(tag);
    return 1;
}
/* ============================================================================================================
 * The effects' machine (the scene load, 2026-11-19: Aurora keeps the anchor's own BURNER and EFFECT draws aside and
 * draws them over the void, by bits 0-7 of their marks). An effect's mark carries 1 + the machine it comes off:
 *   - mark_effect: EffectDispBefore/EffectDisp/EffectDispAfter (fn_1_58C6C, fn_1_58994, fn_1_58D38) before each
 *     record's handler, inside the task's EFFECT mark: the record's machine (effect_machine) on that mark;
 *   - an effect callback's node (mark_deferred): the machine of the mark it was queued under;
 *   - mark_line / mark_line_draw: the trails' lines (avline.c fn_1_581AC queues one, fn_1_58248 draws them in the
 *     flush's EFFECT span): the machine of the mark current at its queueing, on the flush's mark at its draw;
 *   - mark_put / mark_put_draw: the particles' two lists (ptclput.c fn_1_9F914, fn_1_9F9A4; drawn in fn_1_9FA18), the
 *     same way.
 * An effect record's machine: its +0x18, the machine's number (+4 of its block: sim_img_seat_of), which effect_car's
 * spawns copy from the car's (and sim_rule_view_seat reads), and only when the record stands within EFFECT_NEAR of that
 * machine: other units spawn records with +0x18 left 0 (bg_lig.c's fn_1_D6C10 and fn_1_D6748: kind 13 and 0x13, kind
 * 13 being a car's kind too), and the place tells them apart. Reads only; the drawing's marks alone.
 * ============================================================================================================ */
#define EFFECT_SEAT 0x18u      /* s16: the machine's number */
#define EFFECT_AT 0x3Cu        /* the record's place in the world (Vec) */
#define BODY_FRAME 0x14Cu      /* a machine block's drawn body, 3x4 row-major: its place at +12, +28, +44 */
#define EFFECT_NEAR 60.0f
static int smoothed(uint32_t index, float o[3]);
static uint32_t effect_machine(uint32_t record)
{
    if (record == 0)
        return 0;
    const int32_t seat = (int16_t)sim_g16(record + EFFECT_SEAT);
    const uint32_t first = sim_g32(SIM_MACHINE_ARRAY), n = sim_img_machine_n();
    if (seat < 0 || seat >= 30 || first == 0)
        return 0;
    for (uint32_t i = 0; i < n && i < 30u; i++) {
        const uint32_t m = first + i * SIM_MACHINE_SIZE;
        if (sim_img_seat_of(m) != seat)
            continue;
        /* the race's place: a rival the smoothing draws with an offset is drawn `o` from it (rivals_smooth.h) */
        float o[3] = {0.0f, 0.0f, 0.0f};
        if (!smoothed(i, o))
            o[0] = o[1] = o[2] = 0.0f;
        const float dx = sim_gf(record + EFFECT_AT) - (sim_gf(m + BODY_FRAME + 12u) - o[0]);
        const float dy = sim_gf(record + EFFECT_AT + 4u) - (sim_gf(m + BODY_FRAME + 28u) - o[1]);
        const float dz = sim_gf(record + EFFECT_AT + 8u) - (sim_gf(m + BODY_FRAME + 44u) - o[2]);
        return dx * dx + dy * dy + dz * dz < EFFECT_NEAR * EFFECT_NEAR ? i + 1u : 0u;
    }
    return 0;
}
/* the machine a mark names (a body's, a burner's, an effect's), else 0 */
static uint32_t mark_machine_of(uint32_t tag)
{
    const uint32_t kind = tag >> 8 & 0xFFu;
    return kind == TAG_BODY || kind == TAG_BURNER || kind == TAG_EFFECT ? tag & 0xFFu : 0u;
}
/* the EFFECT mark on top now names machine m (nothing when the top is another kind's, or inside the host's drawing) */
static void mark_top_machine(uint32_t m)
{
    if (!sim_draw_mark || mark_in_host || mark_depth == 0 || mark_depth > MARK_DEPTH)
        return;
    uint32_t *top = &mark_stack[mark_depth - 1u];
    if ((*top >> 8 & 0xFFu) != TAG_EFFECT)
        return;
    *top = TAG_EFFECT << 8 | (m & 0xFFu);
    mark_tell(*top);
}
void sim_rule_mark_effect(const void *record)
{
    if (sim_draw_mark && !mark_in_host)
        mark_top_machine(effect_machine(SIM_A(record)));
}

/* ============================================================================================================
 * The rivals' smoothing's followers (port/core/src/rivals.h, the image's smooth.py; its sites_drawn.py, sites_shadow.py
 * and sites_effects.py as C). The smoothing draws a rival with an offset after a rollback; its record, one a seat at
 * SIM_IMG_SMOOTH (48 bytes: +12 the offset from the race's place to the drawn one, +36 not 0 when the machine is drawn
 * with it in this frame), is the one place every picture that must stay with the body reads it from (`smoothed`,
 * the image's drawn_entry). Nothing here writes what a step reads:
 *   - rivals_shadow (fn_1_56D4C, the machine's drop shadow, before its alpha; the image's shadow_follow): the shadow
 *     record's place (its matrix's fourth column, +0x18/+0x28/+0x38), which both of its ways take from the machine's
 *     contact point (+0x1D4), moves by the offset less its part along the machine's up vector (+0x1BC): a machine on
 *     the road has no such part (its shadow moves exactly as its body), one in the air keeps its shadow on the road
 *     under the drawn body. The record is the drawing's own (rebuilt every frame).
 *   - rivals_effect (EffectDisp fn_1_58994, around each record's handler; the image's effect_draw, its kinds): every
 *     draw starts from the view (mtxB, 0xE0000030) or, for a streak, from the view the camera struct holds at its +0
 *     ([0x801A66CC]); for a record of a machine (its +0x18, the machine's index) drawn with an offset o, both views'
 *     translations become t + R o for the handler (a point w is drawn at w + o), and are put back after it where the
 *     handler left them (a word it wrote itself stays).
 * Outside a race of ours, and for this game's own machine and the followed one, no record is written: nothing moves.
 * ============================================================================================================ */
#define SHADOW_TARGET 0x48u    /* the shadow record's machine block */
#define SHADOW_PLACE 0x18u     /* its matrix (+0x0C) row 0's fourth column; rows 16 bytes apart */
#define EFFECT_KIND 0x0Cu      /* s16 */
#define EFFECT_COURSE 0xB2u    /* kind 13 is a machine's only when this is 0 */
#define EFFECT_VIEW 0xE0000030u
#define EFFECT_CAMERA 0x801A66CCu
#define SMOOTH_ENTRY 48u
#define SMOOTH_OFFSET 12u
#define SMOOTH_WRITTEN 36u
static const uint8_t effect_followed[] = {2, 5, 12, 13, 14, 15, 16, 17, 20, 24, 27, 28, 29, 31, 33, 34, 35, 37, 38, 39};

/* the machine at `index` is drawn with an offset in this frame: 1 and the offset (sites_drawn.py drawn_entry) */
static int smoothed(uint32_t index, float o[3])
{
    if (index >= 30u)
        return 0;
    const uint32_t entry = SIM_IMG_SMOOTH + index * SMOOTH_ENTRY;
    if (sim_g8(entry + SMOOTH_WRITTEN) == 0)
        return 0;
    for (uint32_t k = 0; k < 3u; k++)
        o[k] = sim_gf(entry + SMOOTH_OFFSET + 4u * k);
    return 1;
}
/* the index of machine block `block` in the machines' array, else -1 (sites_drawn.py drawn_machine) */
static int32_t rivals_index(uint32_t block)
{
    const uint32_t first = sim_g32(SIM_MACHINE_ARRAY), n = sim_img_machine_n();
    if (first == 0 || block < first || (block - first) % SIM_MACHINE_SIZE || (block - first) / SIM_MACHINE_SIZE >= n)
        return -1;
    return (int32_t)((block - first) / SIM_MACHINE_SIZE);
}
void sim_rule_rivals_shadow(void *entry)
{
    if (!sim_img_race_on())
        return;
    const uint32_t r = SIM_A(entry), m = sim_g32(r + SHADOW_TARGET);
    const int32_t i = rivals_index(m);
    float o[3], u[3];
    if (i < 0 || !smoothed((uint32_t)i, o))
        return;
    for (uint32_t k = 0; k < 3u; k++)
        u[k] = sim_gf(m + SIM_IMG_MACHINE_UP_X + 4u * k);
    const float along = o[0] * u[0] + o[1] * u[1] + o[2] * u[2];
    for (uint32_t k = 0; k < 3u; k++)
        sim_sf(r + SHADOW_PLACE + 16u * k, sim_gf(r + SHADOW_PLACE + 16u * k) + (o[k] - along * u[k]));
}

static SIM_THREAD uint32_t effect_views[2], effect_old[2][3], effect_set[2][3];
static SIM_THREAD int effect_moved;
void sim_rule_rivals_effect(const void *record, int before)
{
    if (!before) {
        if (!effect_moved)
            return;
        effect_moved = 0;
        for (uint32_t v = 0; v < 2u; v++)
            for (uint32_t k = 0; effect_views[v] && k < 3u; k++)
                if (sim_g32(effect_views[v] + 16u * k + 12u) == effect_set[v][k])
                    sim_s32(effect_views[v] + 16u * k + 12u, effect_old[v][k]);
        return;
    }
    effect_moved = 0;
    if (!sim_img_race_on() || record == NULL)
        return;
    const uint32_t r = SIM_A(record);
    const int32_t kind = (int16_t)sim_g16(r + EFFECT_KIND);
    int followed = 0;
    for (size_t k = 0; k < sizeof effect_followed; k++)
        followed |= kind == effect_followed[k];
    if (!followed || (kind == 13 && sim_g16(r + EFFECT_COURSE) != 0))
        return;
    const int32_t index = (int16_t)sim_g16(r + EFFECT_SEAT);
    float o[3];
    if (index < 0 || !smoothed((uint32_t)index, o))
        return;
    effect_views[0] = EFFECT_VIEW;
    effect_views[1] = sim_g32(EFFECT_CAMERA);
    if (effect_views[1] == EFFECT_VIEW)
        effect_views[1] = 0;
    for (uint32_t v = 0; v < 2u; v++) {
        const uint32_t m = effect_views[v];
        if (m == 0)
            continue;
        for (uint32_t k = 0; k < 3u; k++) {
            const uint32_t at = m + 16u * k;
            const float t = sim_gf(at + 12u) + sim_gf(at) * o[0] + sim_gf(at + 4u) * o[1] + sim_gf(at + 8u) * o[2];
            effect_old[v][k] = sim_g32(at + 12u);
            effect_set[v][k] = bits_of(t);
            sim_s32(at + 12u, effect_set[v][k]);
        }
    }
    effect_moved = 1;
}
#define LINES 100u      /* avline.c's queue (fn_1_581AC: 0x64) */
#define PUTS 256u       /* ptclput.c's two lists (0x100 each) */
static SIM_THREAD uint8_t line_machine[LINES], put_machine[2][PUTS];
void sim_rule_mark_line(uint32_t i)
{
    if (sim_draw_mark && i < LINES)
        line_machine[i] = (uint8_t)mark_machine_of(mark_now());
}
void sim_rule_mark_line_draw(uint32_t i) { mark_top_machine(i < LINES ? line_machine[i] : 0u); }
void sim_rule_mark_put(uint32_t list, uint32_t i)
{
    if (sim_draw_mark && list < 2u && i < PUTS)
        put_machine[list][i] = (uint8_t)mark_machine_of(mark_now());
}
void sim_rule_mark_put_draw(uint32_t list, uint32_t i) { mark_top_machine(list < 2u && i < PUTS ? put_machine[list][i] : 0u); }

/* mark_kind (a span of one kind: the effects' flush, the HUD's draws): mark_end after it */
void sim_rule_mark_kind(uint32_t kind) { mark_push(kind << 8); }
/* mark_screen (rule-sites-picture.tsv, fzr2 P1): one of the original game's screens' own draws (TAG_SCREEN's which) */
void sim_rule_mark_screen(uint32_t which) { mark_push(TAG_SCREEN << 8 | (which & 0xFFu)); }
/* mark_clear / mark_clear_end (rule-sites-picture.tsv, render1-vk47): THE GAME's CLEAR QUAD fn_80008204, the copy clear's colour
 * drawn over the whole EFB at the far plane (its callers fn_80007A44 / fn_80007AB4 / fn_80007B68: the boot's GX set-up
 * fn_80005738, the disc's messages, the title, the winning and interview screens, burner.c's and car.c's; a select picture's
 * fn_1_8D3F8 / fn_1_8D210 call it inside their own mark). Under NO mark its draw carried mark 0, which no part claims: not
 * drawn, a counted error (the Linux demo start's boot quad at stream frame 1). There it is SCREEN_CLEAR for its one draw (the
 * scene part claims every SCREEN sub-kind); under any mark (a picture's, a shadow's, the host's) nothing: it stays that mark's
 * draw. A draw mark only: the same pictures, nothing a step reads */
static SIM_THREAD int clear_pushed;   /* (the quad calls nothing that draws it again: one span at a time) */
void sim_rule_mark_clear(void)
{
    clear_pushed = !mark_in_host && mark_now() == 0u;
    if (clear_pushed)
        mark_push(TAG_SCREEN << 8 | SCREEN_CLEAR);
}
void sim_rule_mark_clear_end(void)
{
    if (clear_pushed)
        clear_pushed = 0, sim_rule_mark_end();
}
/* mark_picture (rule-sites-picture.tsv, fzr3 classic: fn_1_8D3F8's and fn_1_8D210's content callback and the DrawOrdSys
 * flush after it; mark_end after): SCREEN_PICTURE, or SCREEN_GARAGE while the game's mode word (.bss 0x960) is Customize
 * (5). Inside a shadow's mark the mark around stands (phys.c fn_1_E8938 through fn_1_8D1C8: Story's moving objects'
 * shadow volumes, drawn inside PhysShadowPreRend's SHADOW mark; fzr2 P1's row named them SCREEN). Reads only. */
#define GAME_MODE SIM_BSS(0x960)   /* s16: the game's mode (app_original.c: 1 select, 2 race, 5 Customize ..) */
void sim_rule_mark_picture(void)
{
    const uint32_t now = mark_now();
    if (!mark_in_host && (now >> 8 & 0xFFu) == TAG_SHADOW)
        mark_push(now);
    else
        mark_push(TAG_SCREEN << 8 | ((int16_t)sim_g16(GAME_MODE) == 5 ? SCREEN_GARAGE : SCREEN_PICTURE));
}
/* mark_menu_body / mark_menu_body_end (rule-sites-picture.tsv, fzr3 classic): a machine's or a pilot's model drawn outside
 * CarDisp, at the game's own model draws of a car: fn_1_870BC (the machine's body, CarDisp's too), fn_1_14E2DC (a parts
 * machine's pieces, fn_1_870BC's too), fn_1_9250C and fn_1_92530 (a pilot's model on a menu, at the ceremony, in the interview: both fn_1_92554). Their whole call.
 *   - Under a SCREEN mark (the original game's menus: machine select's grid and its turning machine, the between-races
 *     screen's machines, the Garage, the shop, Pilot Profiles ..): BODY with no machine (bits 0-7 0, as the Time Attack
 *     ghost's), so the machines part can claim them by their kind and SCREEN's draws stay the scene part's (the machines
 *     worker's ask, fzr2/REQUESTS.md 14:17).
 *   - Under any other mark (CarDisp's BODY with its machine, a shadow's picture, the ghost's task): nothing. Under no
 *     mark: a pilot's model (`pilot` 1: fn_1_9250C, and fn_1_92530, the same draw as a task of the cup's ceremony and the
 *     interview) is BODY with no machine too; a machine's (`pilot` 0) nothing (the host may call it outside its overlay).
 *   - Inside the host's own drawing (Piconet's Garage: the stand's machine, the grid, the stills; menu_garage.c calls the
 *     same draws under its VIEW marks): the host's mark with MARK_HOST_MACHINE in bits 16-23 (a burner's bits, 0 for every
 *     other kind until now), told for the span and the host's own mark again after it: the kind and its bits 0-7 (what
 *     high refresh's pictures between read) stand. A deferred node queued inside keeps the host's mark as before.
 * A draw mark only: the same pictures. */
/* (MARK_HOST_MACHINE: defined above mark_now) */
#define MENU_BODY_DEPTH 8u
static SIM_THREAD uint8_t menu_body_did[MENU_BODY_DEPTH];   /* per open span: 0 nothing, 1 a mark pushed, 2 the host's told */
/* (menu_body_depth, menu_body_host: above mesh_draw; the open spans, and those of them that told the host's mark) */
void sim_rule_mark_menu_body(uint32_t pilot)
{
    uint8_t did = 0;
    if (!sim_draw_mark)
        ;
    else if (mark_in_host) {
        if ((mark_host >> 8 & 0xFFu) == 3u && !(mark_host & MARK_HOST_MACHINE)) {   /* (AURORA_TAG_VIEW) */
            if (menu_body_host++ == 0)
                sim_draw_mark(host_mark());
            did = 2;
        }
    } else if ((mark_now() >> 8 & 0xFFu) == TAG_SCREEN || (pilot && (mark_now() & ~MARK_GLOW_OK) == 0u)) {
        mark_push(TAG_BODY << 8);
        did = 1;
    }
    if (menu_body_depth < MENU_BODY_DEPTH)
        menu_body_did[menu_body_depth] = did;
    else if (did == 1)   /* (never met: deeper than the draws nest; keep the stack whole) */
        sim_rule_mark_end();
    else if (did == 2 && --menu_body_host == 0)
        sim_draw_mark(host_mark());
    menu_body_depth++;
}
void sim_rule_mark_menu_body_end(void)
{
    if (menu_body_depth == 0)
        return;
    const uint8_t did = --menu_body_depth < MENU_BODY_DEPTH ? menu_body_did[menu_body_depth] : 0;
    if (did == 1)
        sim_rule_mark_end();
    else if (did == 2 && menu_body_host && --menu_body_host == 0 && sim_draw_mark && mark_in_host)
        sim_draw_mark(host_mark());
}
/* host_band (app-sites.tsv, the menus' backdrop fn_1_133E04: its start 0, before its first band of rings 1, before its
 * side frames and last band 2): the function draws things that stand and bands that scroll at two speeds in the one
 * call, so a host that plays it (the Garage, menu_garage.c) hears where each begins and tells each its own mark for
 * high refresh's pictures between. No host listening (the game's own menus): nothing. */
static void (*host_band)(uint32_t band);
void sim_rule_host_band_hook(void (*hook)(uint32_t band)) { host_band = hook; }
void sim_rule_host_band(uint32_t band)
{
    if (host_band)
        host_band(band);
}
/* object_slot (app-sites.tsv; app/app_objects.c, gfx/README.md "Object slots"): a draw site of a thing the step moves and
 * the draw only shows, before its draws; mark_end after them. The host gives the object a slot for this frame and the
 * draws go out under that slot's mark (AURORA_TAG_OBJECT 9, bits 0-7 slot + 1), so high refresh's pictures between move
 * them by the object's own move. No host listening, no slot (a thing that stands, none left), or inside the host's own
 * drawing: the mark around stays (pushed again, so that mark_end always closes this). `part`: the host's kind in the low
 * byte (app_objects.c KINDS), the site's own word above */
uint32_t (*sim_object_slot)(uint32_t at, uint32_t part);
static uint32_t glow_place(const void *object, uint32_t part);
void sim_rule_object_slot(const void *object, uint32_t part)
{
    const uint32_t slot = sim_draw_mark && sim_object_slot && object && !mark_in_host ? sim_object_slot(SIM_A(object), part) : 0u;
    if (parts() && !mark_in_host)
        parts_slots[part & 7u]++;
    mark_push((slot ? 9u << 8 | slot : mark_now() & ~MARK_GLOW_OK) | glow_place(object, part));
    if (object && mark_depth && mark_depth <= MARK_DEPTH)
        thing_stack[mark_depth - 1u] = SIM_A(object);
}
/* (render1-a3) the mark now and the thing it draws (0: none), for a model's row (render1-vk82); the host's mark inside its own drawing */
uint32_t sim_rule_mark_thing(uint32_t *thing)
{
    *thing = !mark_in_host && mark_depth && mark_depth <= MARK_DEPTH ? thing_stack[mark_depth - 1u] : 0u;
    return mark_now() & ~MARK_GLOW_OK;
}
/* ============================================================================================================
 * Flat parts (app-sites.tsv; app/app_flat.c, gfx/README.md "Flat parts"): the game's own 2D that moves by a law over a
 * counter (FINISH! flying in, the place stamp zooming down), for high refresh's pictures between. Its pictures are
 * packets queued by fn_1_4F734 and drawn later by fn_1_4FD64, placed by the part's own function from the counter. A
 * part's site calls that function twice:
 *   flat_ahead   before a call of the part's function with the counter one count on: 1 when the host takes it (the
 *                call is then made, "the call ahead"); while it runs, each packet it queues is kept by the host and
 *                NOT queued (flat_packet), the sprite grid's words go to a copy of the host's (flat_grid_set,
 *                flat_grid), and no sound starts (flat_sound; the sound queue itself refuses one that got that far).
 *                The call ahead writes no game memory: APP_TEST_FLAT_AHEAD=1 compares all of it around every one.
 *   flat_now     the call ahead is over; the part's own call follows, its packets queued as ever and known by their
 *                place in the queue
 *   flat_end     after the part's own call
 * and at the queue's draw each packet of a part goes out under a slot's mark (flat_draw: AURORA_TAG_FLAT 10, bits 0-7
 * slot + 1). `which`: the part's own word (a view), `next`: its count one count on; when the pictures between are asked the
 * host reads the part's count again (app_flat.c's kinds) and moves the part only if it is then `next`.
 * No host listening, inside the host's own drawing, or a background race: each is nothing and the game's call alone.
 * ============================================================================================================ */
enum { FLAT_AHEAD = 1, FLAT_NOW = 2, FLAT_END = 3, FLAT_PACKET = 4, FLAT_DRAW = 5, FLAT_SOUND = 6, FLAT_SHIFT = 7 };
uint32_t (*sim_flat_hook)(uint32_t op, const void *p, uint32_t a, int32_t b);
/* (the capture is the game thread's alone, inside one draw site: the rollback worker's threads run steps meanwhile, and their
 * sounds, sprite grids and packets must never see it) */
static SIM_THREAD int flat_capture;
static int flat_open;
/* the sprite grid's six halfwords (fn_1_51564 writes them, fn_1_5158C reads them through a pointer 0x7FA4 past them:
 * .bss 0x4C678 + 0x1805C), the call ahead's own copy at this block's start */
#define FLAT_GRID SIM_BSS(0x4C678 + 0x1805C)
#define FLAT_GRID_PAST 0x7FA4u
static uint8_t flat_grid[FLAT_GRID_PAST + 12u];
int sim_rule_flat_ahead(uint32_t part, uint32_t which, int32_t next)
{
    if (!sim_flat_hook || !sim_draw_mark || mark_in_host || flat_capture || !sim_flat_hook(FLAT_AHEAD, 0, part | which << 8, next))
        return 0;
    for (uint32_t i = 0; i < 12u; i++)
        flat_grid[i] = sim_g8(FLAT_GRID + i);
    flat_capture = 1;
    return 1;
}
void sim_rule_flat_now(void)
{
    flat_capture = 0;
    if (sim_flat_hook)
        sim_flat_hook(FLAT_NOW, 0, 0, 0);
}
void sim_rule_flat_end(void)
{
    if (sim_flat_hook)
        sim_flat_hook(FLAT_END, 0, 0, 0);
}
int sim_rule_flat_capturing(void) { return flat_capture; }
/* A part whose place is a value the DRAW itself eases (the title card: its bar's and its name's x are advanced by
 * fn_1_CFB28 and fn_1_D0428 at each drawing): its function cannot be called ahead, and need not be. The next true
 * frame's value is the game's own expression applied once more to the value just stored (the site's row says it, beside
 * the game's line), and every picture placed from the value moves by the same amount:
 *   flat_part      the part's draw begins (`next`: its count one count on); flat_part_end: it is over
 *   flat_tell      a value one count on, handed from the function that eases it to the one it calls with it (the
 *                  name's fn_1_CFCA4 places from its argument); flat_told gives it back (the argument itself when
 *                  none was told: no move)
 *   flat_shift     from here to flat_end every packet queued is the part's piece `which` and is, in the next true
 *                  frame, (dx, dy) further: one slot for all of them
 * Nothing is called twice and nothing of the game's is written. */
static int flat_part_on, flat_tells;
static uint32_t flat_part;
static int32_t flat_part_next;
static float flat_told;
void sim_rule_flat_part(uint32_t part, int32_t next) { flat_part_on = 1, flat_tells = 0, flat_part = part, flat_part_next = next; }
void sim_rule_flat_part_end(void) { flat_part_on = 0, flat_tells = 0; }
void sim_rule_flat_tell(float next) { flat_told = next, flat_tells = flat_part_on; }
float sim_rule_flat_told(float now) { return flat_tells ? flat_told : now; }
/* A part's function that takes its entry by a pointer (the lap banner's pieces, fn_1_15E7F4(entry, view): it reads
 * its count there, and at 255 writes it): its call ahead gets a copy of the entry in the rules' own memory, the count
 * set one on by the site's row. */
static _Alignas(8) uint8_t flat_entry[64];
void *sim_rule_flat_copy(const void *entry, uint32_t size)
{
    for (uint32_t i = 0; i < sizeof flat_entry; i++)
        flat_entry[i] = i < size ? ((const uint8_t *)entry)[i] : 0u;
    return flat_entry;
}
void sim_rule_flat_shift(uint32_t which, float dx, float dy)
{
    if (!flat_part_on || !sim_flat_hook || !sim_draw_mark || mark_in_host || flat_capture)
        return;
    const float d[2] = {dx, dy};
    sim_flat_hook(FLAT_SHIFT, d, flat_part | which << 8, flat_part_next);
}
/* fn_1_4F734's start: 1 in a call ahead (the packet kept by the host, not queued); `count`: the queue's length now */
int sim_rule_flat_packet(const void *packet, uint32_t count)
{
    if (!sim_flat_hook)
        return 0;
    sim_flat_hook(FLAT_PACKET, packet, count, flat_capture);
    return flat_capture;
}
/* a sound's start in the game's code (fn_1_A2D84, fn_1_A5244): 1 in a call ahead, the function returns at once */
int sim_rule_flat_sound(void)
{
    if (flat_capture && sim_flat_hook)
        sim_flat_hook(FLAT_SOUND, 0, 0, 0);
    return flat_capture;
}
/* the sound queue's own start (sim_rules_mute.c): 1 in a call ahead, counted apart (the proof that none got there) */
int sim_rule_flat_sound_reached(void)
{
    if (flat_capture && sim_flat_hook)
        sim_flat_hook(FLAT_SOUND, 0, 1, 0);
    return flat_capture;
}
int sim_rule_flat_grid_set(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f)
{
    if (!flat_capture)
        return 0;
    const uint32_t v[6] = {a, b, c, d, e, f};
    for (uint32_t i = 0; i < 6u; i++)
        sim_st16(flat_grid + 2u * i, (uint16_t)v[i]);
    return 1;
}
void *sim_rule_flat_grid(void *state) { return flat_capture ? (void *)(flat_grid + FLAT_GRID_PAST) : state; }
/* fn_1_4FD64's loop, before a queued packet's draw (`index`: its place in the queue), and after the loop (no packet) */
void sim_rule_flat_draw(const void *packet, uint32_t index)
{
    if (flat_open) {
        flat_open = 0;
        sim_rule_mark_end();
    }
    if (!sim_flat_hook || !sim_draw_mark || mark_in_host)
        return;
    const uint32_t slot = sim_flat_hook(FLAT_DRAW, packet, index, 0);
    if (slot) {
        mark_push(10u << 8 | slot);
        flat_open = 1;
    }
}
/* (Aurora clears its mark at the display copy: every span here has closed by then, so the last told is 0 as well) */

/* ============================================================================================================
 * The cameras' records (sites_camera.py; sites.py camera_aa84, camera_ac08): in a race of ours a viewport slot that
 * is none of the four is record 0 (the one screen's), and the chase camera writes record 0.
 * ============================================================================================================ */
uint32_t sim_rule_camera_index(uint32_t index) { return sim_img_race_on() && index >= 4u ? 0u : index; }
/* camera_view: 1 for a slot that is none of the four (its callers ask "is this machine's camera in view 0?") */
int sim_rule_camera_view(uint32_t index) { return sim_img_race_on() && index >= 4u; }
/* sim_rule_race_on (the race test the rows above call) is sim_rules_core.c's */

/* vo_bits (raceview.py `bits`, fn_1_ABAC's two reads of the port's newly set control bits, .bss 0xCC0[port]: 0x02 the
 * next view, 0x01 the view before; vo_port gives port 0 in a race of ours): a racer changes the camera view from the
 * input rows, as on a console. The byte is byte 0 of the followed seat's row (the camera record's +0x2) for the step
 * that is running (control block +124) and-not the row of the step before, as sim_seat.c makes "newly pressed"; 0 before
 * the race runs (+120), while this game spectates (+248 from 180), before the countdown (phase 0x28), for a seat out of
 * the rows, or for a row whose steering byte says the AI drives. Outside a race of ours the stock byte. Nothing is
 * written but the byte the pointer gives: the view stays where the game keeps it (the camera record's +0xA4). */
const uint8_t *sim_rule_view_bits(const uint8_t *stock, int16_t followed)
{
    static SIM_THREAD uint8_t bits;   /* the running thread's own (sim_inst.h): the worker's threads run the camera's step too */
    if (!sim_img_race_on())
        return stock;
    bits = 0;
    if (sim_img_control(120) == 0 || (int32_t)sim_img_control(248) >= 180 || (int16_t)sim_g16(SIM_PHASE) < 0x28 ||
        (uint32_t)(uint16_t)followed >= 30u)
        return &bits;
    const uint32_t step = sim_img_control(124), seat = (uint16_t)followed;
    const uint32_t rec = SIM_IMG_INPUTS + (((step & 1023u) * 30u + seat) << 3);
    const uint32_t prev = SIM_IMG_INPUTS + ((((step - 1u) & 1023u) * 30u + seat) << 3);
    if (sim_g8(rec + 1) == 0x80)
        return &bits;
    bits = (uint8_t)(sim_g8(rec) & ~sim_g8(prev));
    return &bits;
}

/* ============================================================================================================
 * A mine that comes back fades in (sites_mines.py mine_shown, mine_fade; fn_1_9BBE4, r15 the record). Both decide
 * the same way from memory nothing between them writes: fading when the record is a spent mine of the table whose
 * countdown c is 1 .. W - 1, W = min(the rule, FADE_STEPS).
 * ============================================================================================================ */
#define MINE_SPENT_BIT 0x40000000u
#define MINE_OBJECT 0x4000u
#define MINE_FADE_STEPS 15u
#define COURSE_HEADER_P SIM_BSS(0x3BE0)
static int mine_fading(uint32_t rec, float *fade)
{
    if (!sim_img_race_on())
        return 0;
    const uint32_t block = sim_g32(SIM_IMG_MINES + 4u);
    if (block == 0 || !(sim_g32(rec) & MINE_SPENT_BIT))
        return 0;
    const uint32_t header = sim_g32(COURSE_HEADER_P);
    const uint32_t d = rec - sim_g32(header + 0x54u);
    if (d & 0x3Fu)
        return 0;
    const uint32_t k = (d >> 6) - sim_g32(header + 0x50u);
    if (k >= SIM_IMG_MINE_TABLE)
        return 0;
    const uint32_t collider = sim_g32(sim_g32(rec + 8u) + 0xCu);
    if (collider == 0 || !(sim_g32(collider) & MINE_OBJECT))
        return 0;
    const uint32_t c = sim_g16(block + SIM_IMG_MINE_COUNTS + 2u * k);
    uint32_t w = sim_img_race(SIM_IMG_RACE_MINE_REGEN);
    if (w > MINE_FADE_STEPS)
        w = MINE_FADE_STEPS;
    if (c == 0 || c >= w)
        return 0;
    *fade = (float)c / (float)w;   /* both exact (below 2^23); fdivs */
    return 1;
}
/* mine_shown: the flags the draw reads, without "spent" while fading (the mine's own model) */
uint32_t sim_rule_mine_flags(const void *record, uint32_t flags)
{
    float f;
    return mine_fading(SIM_A(record), &f) ? flags & ~MINE_SPENT_BIT : flags;
}
/* mine_fade: the model's fade c / W while fading, else the record's own (+0x2C) */
float sim_rule_mine_fade(const void *record, float own)
{
    float f;
    return mine_fading(SIM_A(record), &f) ? f : own;
}

/* ---- The flames' share (the scene load; the owner, 2026-11-19: the booster fire "doesn't fade gradual like what it would
 * look like normally turning it off": the demo's flames at full thrust, the race at its gate with none, a pop at the cut).
 * The burner's draw fn_1_98F28 reads its record's strength (+0x74: above 1 the thrust's flare and a longer flame, the main
 * flame's size and its trail by it) at each place through here (rule-sites-picture.tsv burner_speed): inside its BURNER
 * mark, the machine's strength is scaled by the scene load's share for it (app_sceneload.c: the anchor's, going to 0 over
 * OUT and the void's first half as a throttle let off, from 0 after the cut back to the race's own), so the flame shrinks
 * and comes back through the game's own shapes. Read only: the record and the race are never written */
float sim_rule_burner_speed(float speed)
{
    const uint32_t tag = mark_now();
    if (!sim_burner_share || (tag >> 8 & 0xFFu) != TAG_BURNER || !(tag & 0xFFu))
        return speed;
    return speed * sim_burner_share(tag & 0xFFu);
}

/* ---- The world's glows in a scene load (the owner, 2026-11-19: "the lights switch on"; ~/projects/scene-load HOST.md M).
 * A glow on a course (Port Town's beacons: a soft round light on a pole) is a light, not a surface: during a load it stays
 * dark through its place's violet step, flares on across the blue step and is whole when the colour arrives; on the way out
 * the mirror. The beacon is one mesh of its pole's model: an additive sprite that writes depth over its whole square, which
 * the pass shaded as a violet square. Three rules, drawing only:
 *   - object_slot (the course loop fn_1_9BBE4, each placement drawn): while a load runs (the last post point sent the scene
 *     load's command: app_sceneload.c) and the placement is not the track's own (+0 flags 0x80010: the road and its lights,
 *     which build as the road), its mark carries MARK_GLOW_OK, the host's own bit, never told to Aurora (mark_tell); its
 *     translucent meshes drawn later by DrawOrdSys keep it (mark_queued);
 *   - (render1-vk82, stage 1's cut) the per-mesh half (glow_mesh / glow_mesh_end in the mesh draw fn_800789D8, glow_alpha in
 *     fn_80077488) went with the DOL renderer's bodies: a baked mesh is drawn from its row, which carries the mark with
 *     MARK_GLOW_OK; the glow test below and the share are the renderer's to apply at the row (what-made-it-run.md 10.I).
 * A glow, from the records alone (no course or model named): a mesh in its model's translucent list, unlit (render flags
 * 0x1), its colour not the vertices' (0x100: its alpha could not be scaled), that adds its light (blend destination ONE), every
 * textured layer's texture clamped both ways (layer flags bits 2-5: an image placed once, a sprite; a strip of light repeats
 * its texture along itself). Nothing written; no load: nothing changes (no bit, every read as it is). */
extern __thread int gfx_layer;   /* gfx.h */
/* app_sceneload.c: the glow's share (0..1) at a place in this frame's view, < 0 when no load runs; NULL place: 0 or < 0, whether
 * one runs (NULL hook: none) */
float (*sim_glow_share)(const float centre[3]);
static int glow_in_ram(uint32_t a) { return a >= 0x80000000u && a < 0x817FFFC0u; }
static uint32_t glow_place(const void *object, uint32_t part)
{
    const uint32_t kind = part & 0xFFu, rec = SIM_A(object);
    if (!sim_glow_share || mark_in_host || gfx_background || gfx_layer || (kind != 2u && kind != 3u) || !glow_in_ram(rec))
        return 0;
    if (sim_g32(rec) & 0x80010u)
        return 0;
    return sim_glow_share(NULL) < 0 ? 0u : MARK_GLOW_OK;
}
/* the mesh is in its model's translucent list (fn_800789D8's walk: the opaque list first) */
