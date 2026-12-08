/* menu_progress.h: the game's progression (README.md "The game's progression"): what F-Zero GX's own save keeps of a
 * player's way through the game (machines bought, parts bought, tickets, story chapters, AX courses, staff ghosts,
 * the shop's stock), kept in the player's data folder as the game's own save file, so a GameCube save (.gci) is taken
 * over by a straight copy.
 *
 * The record is the game's save file, `DIR/progression/8P-GFZE-f_zero.dat.gci` (Dolphin's name and frame: a 64-byte
 * directory entry, then the save's four 8 KiB blocks). Its game data (0x59E0 bytes at 0x2060, the copy of main.rel's
 * lbl_1_bss_718E0) holds the progression block at +0x1C0: main.rel's lbl_1_bss_7F0C0 (0x5360 bytes), scrambled by
 * fn_1_F85A0 and read back by fn_1_F8918. Every read and change of the block is the game's own function (spline.c,
 * the progression's TU), run on the block put in its own place for the call and taken out again: the race's memory is
 * the same before and after (README).
 *
 * Off ("Follow the game's progression" off, the default): everything is unlocked and the Garage has no Shop. On: the
 * Garage locks what the record does not own, and the Shop sells what the game's shop sells, for the record's tickets.
 * Online always has everything (no lock is asked there).
 *
 * All calls from the menu's thread on the arena's stack (the frame's hooks), after progress_start.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_PROGRESS_H
#define MENU_PROGRESS_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* the record's file in the Saves folder (the game's own save, as a card's file): its being there is "a native record"
 * (app_setup.c's take-over imports a launcher's save only when it is not) */
#define PROGRESS_FILE_NAME "8P-GFZE-f_zero.dat.gci"

#define PROGRESS_MACHINES 41
#define PROGRESS_PARTS 75
#define PROGRESS_ITEMS 44

/* before the game starts (app_main.c): the Saves folder (app_paths.h APP_PATH_SAVES: a data folder's progression/;
 * NULL: the record lives in memory only) and a
 * GameCube save to take over at the start (--import-gci FILE; NULL: none) */
void progress_set_folder(const char *data_dir);
void progress_set_import(const char *gci_path);
/* the record's folder (DIR/progression; "" without --data): the core's card folder too (app_core.cpp CardFolder), so a
 * race reads the player's controller options from the record as the recomp's from its card (boot.cpp) */
const char *progress_folder(void);
/* once, with the arena's game running (app_menu.c, at the demo's gate): the import asked for, then the record read
 * (or the game's new save made, nothing written until it changes). 0 ok */
int progress_start(void);
int progress_ready(void);
/* the switch (Options, settings.json "followProgression"); 1: the Garage locks and the Shop is open */
void progress_set_follow(int on);
int progress_follow(void);

/* A GameCube save file taken over: checked as the game checks its save (main.rel's load task fn_1_B03CC: the
 * checksum fn_1_1563E8 from the third byte, the save kind 1 and version 11) and as Dolphin names it (GFZE, 8P,
 * f_zero.dat, four blocks), then copied as it is into the record. The player's own file is only read. 0 ok; -1 with
 * the reason in `why` (plain words for the player). */
int progress_import(const char *gci_path, char *why, size_t n);
/* A GameCube save file of the US game (Dolphin's .gci) checked as the game's load checks one: 0, or -1 with a plain reason
 * in `why` (name: the file name's start, e.g. "f_zero.dat", "fze"; save_size: its blocks' bytes; kind and version the
 * save's bytes 2 and 3; what: the file's name for the words) */
int progress_gci_check(const uint8_t *file, size_t size, const char *name, uint32_t save_size, uint8_t kind,
                       uint8_t version, const char *what, char *why, size_t n);

/* ---- the record's state, by the game's own functions ---- */
typedef struct progress_entry {
    int owned;      /* machines fn_1_F7BE4, parts fn_1_F809C, items fn_1_F9028 */
    int offered;    /* on sale or owned: fn_1_F7EDC, fn_1_F8334 (or owned), fn_1_F9244 */
    int fresh;      /* the shop's NEW mark: fn_1_F7C48, fn_1_F8158, fn_1_F965C */
    int price;      /* tickets: .rodata 0x3DD8 (fn_1_8D640), 0x9CDC +10 (fn_1_14E9E4), 0x6E38 +4 (fn_1_F8D5C) */
    int kind;       /* parts: 0 body, 1 cockpit, 2 booster (.rodata 0x9CDC +2); items: the type (0 story chapter, 1 AX
                     * course, 2 staff ghost, 3 other: .rodata 0x6E38 +2) */
} progress_entry;
const progress_entry *progress_machine(int id);   /* 0..40, the machine's number - 1 (NULL out of range) */
const progress_entry *progress_part(int part);    /* 0..74 */
const progress_entry *progress_item(int item);    /* 0..43 */
uint32_t progress_tickets(void);                  /* fn_1_F8D10: at most 99999 */
/* an item's name, the game's (fn_1_F8E30, English) */
const char *progress_item_name(int item, char *out, size_t n);

/* ---- the locks (the Garage): 1 when following the progression and the record does not own it ---- */
int progress_machine_locked(int id);
int progress_part_locked(int part);
/* Grand Prix: a cup (1 Ruby .. 5 AX) or a class (0 Novice .. 3 Master) the save has not opened, by the game's own
 * tests (fn_1_FA070 Diamond, fn_1_FA0BC AX, fn_1_F9FEC Master, as the select screens ask them) */
int progress_cup_locked(int cup);
int progress_class_locked(int cls);
/* a whole build (menu_garage.h garage_build): a stock machine its machine's; a custom one any of its three parts or its
 * pilot (the pilot is a machine's: the shop's MACHINES page sells the pilots) */
struct garage_build;
int progress_build_locked(const struct garage_build *b);
/* the Garage's edited build made one the player owns when it is locked (the first machine the save owns, by number;
 * the setting kept): when the Garage opens and when a race is set up. 1 when it changed */
int progress_keep_build(void);
/* a course's best Time Attack time in the record (min << 20 | sec << 12 | ms; 0 none) */
uint32_t progress_course_time(uint32_t course);
/* the name the player gave the course's record of time TIME (the results' name entry): 0, or -1 (no such record) */
int progress_record_name(uint32_t course, uint32_t time, char *out, size_t n);

/* ---- buying (the Shop), as customize.rel's shops do: the price taken off the tickets (fn_1_F8D38), the thing owned
 * (fn_1_F7CAC, fn_1_F8214, fn_1_F946C then fn_1_F9888), the record written. 0 bought; -1 not for sale, owned already
 * or too few tickets ---- */
int progress_buy_machine(int id);
int progress_buy_part(int part);
int progress_buy_item(int item);

/* the course's staff ghost: bought (the game's fn_1_F21B8 over the record), its time (min << 20 | sec << 12 | ms; 0: the
 * course has none) */
int progress_staff_bought(uint32_t course);
uint32_t progress_staff_time(uint32_t course);

/* ---- the memory card (port/native/app/app_card.c): the record is slot A's one file, f_zero.dat ----
 * the file as the card shows it (FILE_SIZE bytes: the directory entry, then the save; a new save's sealed first: the
 * game's fn_1_F85A0 and its checksum); NULL before progress_start */
const uint8_t *progress_card_file(void);
/* the file the game wrote (its Options' save): checked as progress_import checks a save, taken as the record, written.
 * 0 ok */
int progress_card_write(const uint8_t *file);

/* a change written into the record file: the number of writes so far (tests), the last write's result (0 ok) */
int progress_writes(void);

#ifdef __cplusplus
}
#endif
#endif
