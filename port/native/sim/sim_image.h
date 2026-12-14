/* sim_image.h: what the image's routines read and write, for the native frame routine (sim_frame.c), the seat
 * routines (sim_seat.c) and the rule sites (sim_rules*.c, rule-sites.tsv). The image (port/image) is PowerPC text in
 * the data window; natively each routine that changes the race is C here, reading the same words at the same guest
 * addresses (the arena is the console's memory: README, "The memory rule"), so a race keeps the rules its race block
 * and switches say, and an older race keeps its own.
 *
 * Every address comes from the facts table or from memmap.py through the generated sim_facts.h (SIM_IMG_<NAME> is
 * memmap.NAME). main.rel is pinned (the image's `pin`), so its sections have fixed addresses: SIM_BSS(x) is
 * "main.rel .bss x" as the race map writes it, SIM_TEXT(x) the retail code address of fn_1_x.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef SIM_IMAGE_H
#define SIM_IMAGE_H
#include <stdint.h>
#include "sim_mem.h"
#include "sim_facts.h"
#include "sim_trail.h"
#ifdef __cplusplus
extern "C" {
#endif

/* ---- main.rel's places (pinned) ---- */
#define SIM_TEXT(x) (SIM_MAIN_REL + SIM_REL_TEXT + (uint32_t)(x))      /* fn_1_x's retail address */
#define SIM_BSS(x) (SIM_MAIN_REL + SIM_REL_BSS + (uint32_t)(x))        /* main.rel .bss x */
#define SIM_DATA(x) (SIM_MAIN_REL + SIM_REL_DATA + (uint32_t)(x))      /* main.rel .data x */
#define SIM_RODATA(x) (SIM_MAIN_REL + SIM_REL_RODATA + (uint32_t)(x))  /* main.rel .rodata x */

/* the race's words the routines name (race map 1): R the race-setup block, G the game state, CM the car manager */
#define SIM_R SIM_BSS(0x3C30)              /* +0 the rule word, +5 the race type, +0xCC the race-over test, +0x1474 the clock */
#define SIM_RULE SIM_R
#define SIM_RACE_TYPE (SIM_R + 5u)
#define SIM_CLOCK (SIM_R + 0x1474u)        /* .bss 0x50A4 */
#define SIM_PHASE SIM_BSS(0x3C2A)          /* G+0x2A, a halfword: 0x28 the countdown, 0x29 the race */
#define SIM_CM SIM_BSS(0x6D820)
#define SIM_MACHINE_ARRAY SIM_BSS(0x6D838) /* [CM+0x18] */
#define SIM_MACHINE_N SIM_BSS(0x6D84A)     /* CM+0x2A, a byte */
#define SIM_TASKS SIM_BSS(0xDAC)           /* the current task manager (the simulation manager while a step runs) */
#define SIM_SIM_MANAGER SIM_BSS(0x25B88)   /* the simulation manager (fn_1_37AA8 makes it the current one, fn_1_435C,
                                             before its call at 0x37C14) */
#define SIM_CLOCK_CAP 0x57E40u             /* the frame function's top for the clock (fn_1_37AA8) */

/* ---- reads and writes of the arena by guest address (the active arena: ppc_mem_bias) ---- */
SIM_INLINE uint32_t sim_g32(uint32_t a) { return sim_ld32(ppc_mem_bias + a); }
SIM_INLINE uint16_t sim_g16(uint32_t a) { return sim_ld16(ppc_mem_bias + a); }
SIM_INLINE uint8_t sim_g8(uint32_t a) { return sim_ld8(ppc_mem_bias + a); }
SIM_INLINE float sim_gf(uint32_t a) { return sim_ldf(ppc_mem_bias + a); }
SIM_INLINE double sim_gd(uint32_t a) { return sim_ldd(ppc_mem_bias + a); }
SIM_INLINE void sim_s32(uint32_t a, uint32_t v) { sim_st32(ppc_mem_bias + a, v); }
SIM_INLINE void sim_s16(uint32_t a, uint16_t v) { sim_st16(ppc_mem_bias + a, v); }
SIM_INLINE void sim_s8(uint32_t a, uint8_t v) { sim_st8(ppc_mem_bias + a, v); }
SIM_INLINE void sim_sf(uint32_t a, float v) { sim_stf(ppc_mem_bias + a, v); }

/* PowerPC's shifts by a register: the count's low 6 bits, 32..63 shift every bit out (slw, srw) */
SIM_INLINE uint32_t sim_srw(uint32_t v, uint32_t n) { n &= 63u; return n > 31u ? 0u : v >> n; }
SIM_INLINE uint32_t sim_slw(uint32_t v, uint32_t n) { n &= 63u; return n > 31u ? 0u : v << n; }

/* ---- the image's words ---- */
/* the mode word (memmap.MODE): what the game was started for; 0 a plain start, where every patched site does what
 * the stock game does. Every rule site of the image tests it first, and so does its C. */
SIM_INLINE int sim_img_race_on(void) { return sim_g32(SIM_IMG_MODE) != 0; }
SIM_INLINE uint32_t sim_img_control(uint32_t off) { return sim_g32(SIM_IMG_CONTROL + off); }
SIM_INLINE void sim_img_control_set(uint32_t off, uint32_t v) { sim_s32(SIM_IMG_CONTROL + off, v); }
/* the race block (memmap.RACE, 'FZRC'): a word at an offset (memmap.RACE_*) */
SIM_INLINE uint32_t sim_img_race(uint32_t off) { return sim_g32(SIM_IMG_RACE + off); }
/* the game mode's block (memmap.MODES +4; 0: the race has no mode) */
SIM_INLINE uint32_t sim_img_modes(void) { return sim_g32(SIM_IMG_MODES + 4u); }
/* the seat routines' slot 'FZSI' (standin.py): +4 seat, +8 enabled, +36 uniform, +40 the player seats, ... */
#define SIM_IMG_SLOT (SIM_IMG_IMAGE + 0x10u)
SIM_INLINE uint32_t sim_img_slot(uint32_t off) { return sim_g32(SIM_IMG_SLOT + off); }

/* ---- machines ---- */
SIM_INLINE uint32_t sim_img_machine_n(void) { return sim_g8(SIM_MACHINE_N); }
SIM_INLINE uint32_t sim_img_machine(uint32_t seat) { return sim_g32(SIM_MACHINE_ARRAY) + seat * SIM_IMG_MACHINE_SIZE; }
SIM_INLINE int32_t sim_img_seat_of(uint32_t m) { return (int16_t)sim_g16(m + 4u); }  /* M+0x4, `lha` */

/* ---- THE MACHINE THE VIEW IS ON (render1-vk142, one-way-inventory.md 2; agent_docs/render1/race-shown.md) ----
 * The one answer, for the race whose memory is read (ppc_mem_bias: the shown race, or a race behind or a view's race under
 * its own bias): every reader asks these two, none keeps a seat of its own (the menu's camera, the scene load's anchor,
 * the starter's monitors, the rank icons, the way back's camera, the lobby's column, the driver's racer, the Garage's
 * stand, the chase record's writer). From the race's own words, each with its one writer:
 *   the seat slot's +4 (the stand-in seat: the local seat; in a replay the racer watched): the race's set-up (the launch's
 *       seat), and in a replay the core's spectator (spectator_frame.cpp, the follow chosen) with its automatic follow
 *       (playback.cpp SpectateReplay, the racer out);
 *   the control block's +56 (the image's cameras spectate) and +252 (their racer): the core's spectator (ImageCameras, the
 *       spectator's follow) and the image's own spectating at a racer's knock-out;
 *   the control block's +0xA38 (a replay played as the race: session.cpp TakeTheGo).
 * The view: the image cameras' racer while they spectate (a lobby watch, a racer out after the finish), else the stand-in
 * seat (the player's own racing seat; a replay's racer watched; the demo's, the menu's race). The player's own: the
 * stand-in seat in a race the player races, -1 in a replay. A plain game (no image mode: a Solo mode's) is port 0's
 * machine, 0. -1: no seat yet (out of 0..29). ALWAYS A RACER THAT IS THERE (render1-vk154): while the image's cameras
 * spectate, a racer that goes out is left by the game's own camera for the next in race order that races, and the core's
 * spectator takes that same racer into +252 the frame after (spectator_frame.cpp MovedOn, the one rule for "which racer
 * next"), so this answer, the camera, the card and the HUD's seat move together. The core's twin, net::ViewedRacer / OwnSeat (port/core/src/minimap_frame.cpp,
 * the same rule with the spectator's controls' own follow for the frame the words are written in), is held to it by
 * THE SEAT CHECK (app_step.c). Reads only. */
#define SIM_SEAT_SPECTATING (SIM_IMG_CONTROL + 56u)
#define SIM_SEAT_RACER (SIM_IMG_CONTROL + 252u)
#define SIM_SEAT_AS_REPLAY (SIM_IMG_CONTROL + 0xA38u)
SIM_INLINE int sim_seat_view(void)
{
    if (!sim_img_race_on())
        return 0;
    const uint32_t s = sim_g32(SIM_SEAT_SPECTATING) != 0 ? sim_g32(SIM_SEAT_RACER) : sim_img_slot(4);
    return s < 30u ? (int)s : -1;
}
SIM_INLINE int sim_seat_own(void)
{
    if (!sim_img_race_on())
        return 0;
    const uint32_t s = sim_img_slot(4);
    return sim_g32(SIM_SEAT_AS_REPLAY) != 0 || s >= 30u ? -1 : (int)s;
}

/* The game's own verdict on a machine (fn_1_32600 as fn_1_32A40 calls it): routines/outtest.py's text, in C.
 * restore 0 is the verdict of the game without Restore (sites_wreck.py). */
int sim_img_out(uint32_t m, int restore);

/* ---- calls into the game's code ---- */
/* A main.rel function by its retail address, through the function table (sim_fntab.h): every call the image's
 * routines make into the game is made this way, so a function the tree does not define stops the sim by its name. */
typedef void (*sim_fn_v1)(void *);
typedef int32_t (*sim_fn_i1)(void *);
typedef int32_t (*sim_fn_i0)(void);
SIM_INLINE void sim_call_v1(uint32_t retail, uint32_t arg) { ((sim_fn_v1)sim_fn_host(retail))(sim_host(arg)); }

/* ---- the host's services the image called (memmap.HOST_*) ---- */
/* The mode point and a mode's pause (memmap.HOST_MODE): the game mode's rules, the host's (port/core mode.cpp).
 * The host sets it before the first step of a race with a mode; a race with a mode and no host stops the sim. */
extern void (*sim_host_mode)(void);

/* ---- the image's routines entered through a pointer in the arena ---- */
/* The seat routines (standin.py): seat_routine wraps the per-machine pre-hook [CM+0x30] = fn_1_331EC; rank_refs
 * wraps the per-racer post-contact hook [CM+0x150] = fn_1_32A40; race_over replaces the race-over test R+0xCC =
 * fn_1_33890. Each is installed in the arena as the image's address; sim_image_bind() maps that address to the C. */
void sim_img_seat_routine(void *m);
void sim_img_rank_refs(void *m);
int32_t sim_img_race_over(void);
/* raceend.py's text: the race is over by the machines and the host's rule; behind = how many steps the clock word is
 * behind the boundary (1 before an extra step, else 0). endtest (frame_replay.py) wraps it with its guards. */
int sim_img_raceend(uint32_t behind);
/* the race's mines that went off and came back (sim_rules_mines.c); 0: no countdowns' block (the rule off) */
int sim_img_mines_counts(uint32_t *went_off, uint32_t *came_back);
/* the results' points page, row by row as it draws them while it is open (sim_rules_results.c); 0: no such row */
typedef struct {
    int32_t seat;    /* the row's racer: the page's order, R+0x1394 */
    int32_t place;   /* its place, 1 first: the record's +0x8 (the sort's) + 1 */
    int32_t gain;    /* the +N drawn: the seat's points from award, 0 to 999 (mode_gain); -1 none drawn (a racer RUNNING) */
    int32_t total;   /* the total drawn: the record's +0x4 */
    int32_t award;   /* award's points of that seat, the mode's block (signed) */
} sim_points_row;
int sim_img_points_row(uint32_t row, sim_points_row *out);
/* a racer's lap times in thousandths, for the driver's state (sim_rules_results.c): nothing written */
typedef struct {
    int32_t best;     /* the game's own best lap (the progress record's +0x1CC, as its lap list shows it); 0 no lap */
    int32_t laps[8];  /* the game's lap list: 1 to 8 laps ago (+0x16C, +0x178, ...); 0 none */
    int32_t given;    /* the results time the mode gave the seat (seat.result_time, api 0.7.60); -1 none */
    int32_t column;   /* the results list's time of the seat (its record's +0x24 for the race's slot); -1 none written */
    int32_t row;      /* the results list's state of the seat (its record's +0xE for the race's slot): its place from 0,
                         255 RUNNING, 254 DISQUALIFIED (the game's two words for no time) */
    int32_t order;    /* the seat in the standing's row `seat` (R+0xE + seat: the order the end holds), read as a row */
} sim_lap_times;
int sim_img_lap_times(uint32_t seat, sim_lap_times *out);
/* the HUD's SCORE as a time in thousandths (show_time, api 0.7.60) for the seat the HUD shows; -1 none or a number */
int32_t sim_img_score_time(void);
int sim_img_endtest(uint32_t behind);
/* The ghost task (sites_ghostdraw.py ghost_disp; sim_rules_ghost.c): a Ghost race's draw task, which the race's set-up
 * puts in the draw tasks' set at this key (the native program's own, in the image's range, beside sim_demo.h's) */
#define SIM_GHOST_DISP_GUEST 0x8180FFD0u
void sim_img_ghost_disp(void *arg);

/* The image's routines by name (the bundle's symbols.json) at the addresses the snapshot's image has them: binds each
 * routine that has C to its address, for sim_fn_host. 0 on success; an unknown name is ignored (most have no C:
 * they are sites, entered by the patched code, not through memory). */
int sim_image_bind(const char *name, uint32_t guest);
/* The native function for an image address bound above, or 0 (sim_step.c's sim_fn_host asks it first). */
sim_fn_any sim_image_fn(uint32_t guest);
uint32_t sim_image_guest(sim_fn_any fn);

#ifdef __cplusplus
}
#endif
#endif
