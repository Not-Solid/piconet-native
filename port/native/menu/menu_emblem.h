/* menu_emblem.h: F-Zero GX's emblems on the race's machines (README.md, "Emblems").
 *
 * An emblem is the game's 64 x 64 RGB5A3 picture (8 KiB, EMBLEM_BYTES), the payload of its emblem save file. The
 * player's own comes from such a file (Dolphin's .gci, checked as the game's load checks one); other players' come with
 * the match start (the lobby link's SeatSetup.emblems: four slots' placements and pictures' names, the pictures
 * fetched once by name, README.md "Emblems online, four slots"; SeatSetup.emblem, base64, from a game of before). In a race each seat with one is set up as the game sets
 * up a local player's (fn_1_82C70) and drawn by the game's own emblem draw (the task fn_1_FCFA4), its garage record and
 * work area in presentation memory. Picture only: no step reads any of it.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_EMBLEM_H
#define MENU_EMBLEM_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define EMBLEM_BYTES 8192                     /* 64 x 64 x 2 */
#define EMBLEM_TEXT 10924                     /* its base64, padding included (Online.Protocol Emblems.TextLength) */
#define EMBLEM_SEATS 30

/* an emblem save file (Dolphin's .gci of the US game: "fze...", 3 blocks, kind 4, version 1, the checksum) read as the
 * game reads one: 0 and the picture, or -1 and a plain reason */
int emblem_gci_check(const uint8_t *file, size_t size, uint8_t pic[EMBLEM_BYTES], char *why, size_t n);
int emblem_gci_read(const char *path, uint8_t pic[EMBLEM_BYTES], char *why, size_t n);

/* base64 (the lobby link's single picture of a game from before): decode takes exactly one picture's text
 * (EMBLEM_TEXT characters) or nothing (-1). The four slots' pictures go by name (net_lobby.h app_lobby_set_emblems) */
int emblem_b64_decode(const char *text, size_t len, uint8_t pic[EMBLEM_BYTES]);

#define EMBLEM_OWN_FILE "emblem.gci"   /* the player's own emblem's file in the Emblems folder */
/* The player's own emblem: DIR/emblem.gci in the Emblems folder (app_paths.h APP_PATH_EMBLEMS: a data folder's emblem/);
 * `import` (a .gci, NULL none) is checked and copied there first (--import-emblem). 1 when the player has one. */
int emblem_own_open(const char *emblem_dir, const char *import_path);
const uint8_t *emblem_own(void);              /* NULL: none */

/* ---- four slots (README.md "Emblems: four slots") ----
 * A machine carries up to four emblems, as the game's garage record does: each slot its own picture, the part it goes
 * on and the paste editor's placement (customize.rel fn_3_11A38). The projector looks at (x, y, 0) from (x, y, 5) in
 * its own frame, turned by tilt (rot_x) and turn (rot_y); size is the record's W = H. `flip` is ours (the owner,
 * 2026-11-16; the game has none): the slot's picture goes into the record mirrored left to right. Plain data: the
 * record the game reads is the same shape either way. */
#define EMBLEM_SLOTS 4
#define EMBLEM_TILT_MIN 0x0800                /* 11.25 degrees above the horizon (fn_3_11A38's clamp) */
#define EMBLEM_TILT_MAX 0x3FFF                /* straight down */
#define EMBLEM_SIZE_MIN 0.05f                 /* fn_3_10CB8's X / Y clamp */
#define EMBLEM_SIZE_MAX 0.35f
#define EMBLEM_BOX_MARGIN 0.5f                /* how far past the part's box a placement may aim (the editor's own clamp
                                               * drops the view-axis part, so its stored points lie slightly outside) */
typedef struct emblem_slot {
    uint8_t used;                             /* 0 empty: the rest is not read */
    uint8_t part;                             /* 0 the body; a parts machine 1 cockpit, 2 booster (emblem_part_count) */
    uint8_t flip;                             /* the picture mirrored left to right (ours) */
    uint8_t pad;
    int16_t tilt;                             /* rot_x, EMBLEM_TILT_MIN..MAX */
    int16_t turn;                             /* rot_y, any */
    float x, y;                               /* the target in the projector's frame */
    float size;                               /* W = H, EMBLEM_SIZE_MIN..MAX */
    uint8_t pic[EMBLEM_BYTES];
} emblem_slot;
typedef struct emblem_set {
    emblem_slot slot[EMBLEM_SLOTS];
} emblem_set;

/* the paste editor's first placement for a picture (fn_3_106FC: straight down at the part's middle, the largest) */
void emblem_slot_default(emblem_slot *s, const uint8_t pic[EMBLEM_BYTES], int part);
int emblem_set_used(const emblem_set *set);   /* the used slots */
/* the parts a machine's emblems can go on (fn_3_11FF0): a parts machine 3, Fire Stingray (4) 2, Rainbow Phoenix (40)
 * 3, any other stock machine 1. `machine` is the game's id (the record's +5; 0x32 a parts machine) */
int emblem_part_count(int machine, int parts_machine);
/* the part's box the projector's target is kept in (fn_3_12E4C over customize.rel's .data 0x1EEC and 0x246C, read
 * from the player's disc), in the machine's frame; `part_ids` the build's three parts (a parts machine; NULL else).
 * 0, or -1 when the disc's table is not there */
int emblem_part_box(int machine, int parts_machine, int part, const uint8_t part_ids[3], float lo[3], float hi[3]);
/* a slot checked against the game's limits for that machine: the part, tilt, size, finite numbers and the target
 * inside the part's box (with EMBLEM_BOX_MARGIN); 0, or -1 and a plain reason */
int emblem_slot_check(const emblem_slot *s, int machine, int parts_machine, const uint8_t part_ids[3], char *why,
                      size_t n);
/* where the target lies in the machine's frame (fn_3_11A38's transform: turn about y, then tilt about x) */
void emblem_slot_point(const emblem_slot *s, float out[3]);
/* the target kept in the part's box as fn_3_11A38 keeps it (the point in the machine's frame clamped, back in the
 * projector's frame, its depth dropped) */
void emblem_slot_clamp(emblem_slot *s, const float lo[3], const float hi[3]);
/* a garage record (0x81C0 bytes of guest memory at `rec`, the game's shape) for a machine wearing `set`: `parts` a
 * parts machine whose three part entries (id, colour: 8 bytes each) are `entries`. Each used slot checked
 * (emblem_slot_check; one that fails left off, logged with `whose`), flipped pictures mirrored. The slots written, -1
 * when a parts machine has no entries */
int emblem_record_fill(uint32_t rec, int machine, int parts, const uint8_t entries[24], const emblem_set *set,
                       const char *whose);
#define EMBLEM_RECORD_BYTES 0x81C0u
#define EMBLEM_WORK_BYTES 0x10440u
/* a picture mirrored left to right (64 x 64 RGB5A3 in 4 x 4 tiles) */
void emblem_pic_flip(const uint8_t in[EMBLEM_BYTES], uint8_t out[EMBLEM_BYTES]);
/* a picture's outer ring of texels (rows and columns 0 and 63) made clear, as the game's drawing editor keeps it
 * (fn_3_16FD0): the draw clamps the picture over the whole part, so the ring is what shows around it. Every picture
 * that goes into a record gets it (emblem_record_fill); the canvas and the picture fit make theirs so */
void emblem_pic_ring_clear(uint8_t pic[EMBLEM_BYTES]);

/* The next race's seats (a match start's, a Solo race's): cleared, then each seat's picture (copied); `own` the
 * player's seat (-1 none), whose emblem shows when the others' are hidden. emblem_race_seat gives a seat one picture
 * at the paste default (slot 0 on the body); emblem_race_seat_set its four slots (copied; each slot checked at the
 * race's set-up against the seat's machine, a slot that fails left off and logged) */
void emblem_race_clear(void);
void emblem_race_seat(int seat, const uint8_t pic[EMBLEM_BYTES]);
void emblem_race_seat_set(int seat, const emblem_set *set);
/* one slot of a seat from another player (the lobby's match start, SeatSetup.emblems: app_core.cpp): `place` its part,
 * flip, tilt and turn, `target` its x, y and size, the picture copied. Unchecked numbers: the race's set-up checks the
 * slot against the seat's machine as every other (emblem_slot_check), and leaves off one that fails */
void emblem_race_seat_slot(int seat, int slot, const int32_t place[4], const float target[3], const uint8_t pic[EMBLEM_BYTES]);
void emblem_race_own(int seat);
/* Options' "Show other players' emblems" (settings.json showOtherEmblems, on by default): 0 hides every seat's but the
 * player's own, from the next race's set-up */
void emblem_show_others(int on);

/* the program's rows (app-sites.tsv): fn_1_82724's end (the race's cars made), fn_1_85688's start (they are freed),
 * fn_1_FDB40's seat limit (the game's 4; the race's seats while ours are set up) and fn_1_FCFA4's start (one task draws
 * every seat's) */
void menu_emblems_setup(void *manager, uint32_t count, uint32_t drivers);
/* the shown race's frame (app_direct.c's mode hook): a race whose cars were made while it was a background race sets
 * its emblems up now, once */
void menu_emblems_shown(void);
void menu_emblems_end(void);
void menu_emblems_forget(void);   /* a cut: the old race's emblems go with it (nothing freed) */
int menu_emblems_seats(void);
/* The demo's followed seat (menu_garage.c menu_demo_emblems names it and its build's emblems, read at each demo race's
 * set-up): menu_emblems_demo_set puts a changed set on it in the running demo race at once (the record and shells made
 * again, the depth pictures at the emblem task's next run); nothing when no demo race runs. menu_emblems_seat_off
 * takes a seat's shells off its car before the car object is swapped or handed back (how: 0 freed once drawn past, 1
 * now, 2 forgotten with the race's lease); menu_emblems_frame, each menu frame, frees those drawn past. Picture only */
void menu_emblems_demo_set(int seat, const emblem_set *set);
void menu_emblems_seat_off(int seat, int how);
void menu_emblems_frame(void);
int menu_emblems_task(void *work);            /* fn_1_FCFA4's start: 1 when it drew every seat's for the lead's task */
/* around a call of fn_1_FD844 (the projectors' depth pictures: drawn once, read every frame after): 1 its draws wait for
 * their pipelines, 0 Aurora's way again (gfx_draws_blocking; menu_emblem.c project_call's note). EMBLEM_PROJECT_NOWAIT=1
 * (a test): nothing */
void menu_emblems_depth_wait(int on);

#ifdef __cplusplus
}
#endif
#endif
