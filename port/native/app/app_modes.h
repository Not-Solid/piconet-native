/* app_modes.h: the modes Practice lists (menu/README.md "Practice"): the race with no mode, the built-in modes (the
 * server's official lobby modes from the protocol's quickplay.toml, gen/app_modes.g.h by app/gen_modes.py; the
 * custom lobby's create page lists those the server names) and the player's own (every .fzmode file in the
 * data folder's Modes folder), each compiled by port/native/fzmode, with the parameters' values the player set. The
 * menu reads them through menu.h's menu_modes_* hooks (app_menu.c sets them); a Practice race is started from them
 * (app_modes_race).
 *
 * Threads: the compiles and the folder's reading run on a worker thread of their own (app_modes_scan); the list the
 * menu reads is swapped in at app_modes_frame on the main thread, so a page never waits on a file and nothing it holds
 * changes inside a frame.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_MODES_H
#define APP_MODES_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { APP_MODE_NONE = 0, APP_MODE_BUILT_IN = 1, APP_MODE_YOURS = 2 };

/* The data folder (--data DIR: DIR/Modes is the player's), before the first scan; NULL: no folder, no modes of the
 * player's. The built-ins are compiled by the first scan. */
void app_modes_open(const char *modes_dir);   /* the Modes folder itself (app_paths.h APP_PATH_MODES) */
/* The Modes folder's path ("" none) */
const char *app_modes_folder(void);
/* Read the Modes folder again (and the built-ins the first time), on the worker; a scan under way is let finish and
 * one more asked. Never waits. */
void app_modes_scan(void);
/* Once a frame (main thread): a finished scan's list taken; 1 when the list changed this frame */
int app_modes_frame(void);
/* 1 while a scan runs or waits */
int app_modes_busy(void);

/* The list: 0 the race with no mode, then the built-ins in Quick Play's order, then the player's by file name */
int app_modes_count(void);
typedef struct app_mode_view {
    int group;                     /* APP_MODE_* */
    const char *name;              /* the mode's name ("Race" for none; the file's name when it does not compile) */
    const char *about;             /* its about line, or the compiler's first error for a file that does not compile */
    const char *badge;             /* its badge ("KNOCKOUT": a spicy mode's), "" none */
    const char *file;              /* the file's name ("" for none) */
    const char *path;              /* a player's file's whole path (UTF-8; "" for the others) */
    const char *hash;              /* the compiled mode's hash (fzmode_hash; "" for none or a file that does not compile) */
    int bad;                       /* 1: the file does not compile (it cannot be started) */
    int params;                    /* its rows (the race with none: Laps, CPU level and CPU racers) */
    const char *pack;              /* the stat pack the mode's file states itself (`stats "NAME"`; "Stock" for `stats
                                    * stock`); NULL: it states none, or a parameter's choice does: it races the main
                                    * page's Stats (app_modes_race's `follow`) */
} app_mode_view;
int app_modes_get(int i, app_mode_view *out);
/* A mode's rows (menu/README.md "The mode picker"): each parameter, except that the machine setting's two ends
 * (the parameters behind `machine-setting` and `machine-setting-high`) are one range row "Machine setting" where the
 * low end stands, and the mode's CPU choice (Off / Vote / Always) and Practice's number of CPUs are one stepper "CPU
 * racers" (Off, 1, 2, ... the racers the mode states less the player) where the choice stands, else last when the mode
 * may have CPUs. A row: its kind, its label and its value in words, its place in its range (first, last), a choice's
 * names when it has 2 to 6 (count; 0 otherwise), a switch's state (on), a range's ends (lo, hi: 0..1). 0 out of range. */
enum { APP_PARAM_STEPPER, APP_PARAM_SWITCH, APP_PARAM_CHOICE, APP_PARAM_RANGE };
typedef struct app_mode_param_view {
    int kind;                      /* APP_PARAM_* */
    char label[64];
    char value[64];
    int toggle, on;
    int first, last;
    int count, chosen;
    const char *names[6];
    float lo, hi;
    char key[32];                  /* the row's own name: the parameter's in the mode's file, else cpu_racers,
                                    * machine_setting (the range), laps, cpu_level (the race with no mode); the driver's
                                    * tree keys the row by it (handbook/driver.md "The tree") */
} app_mode_param_view;
int app_modes_param(int i, int k, app_mode_param_view *out);
/* A row's value a step on (+1) or back (-1) within its range; a switch: -1 off, +1 on, 0 flips; a range: its end's
 * (`end` 0 low, 1 high; the ends never cross) */
void app_modes_param_step(int i, int k, int end, int step);
/* A range row's end dragged to `amount` (0..1 of its range), on its step */
void app_modes_param_amount(int i, int k, int end, float amount);
/* The courses the mode races on its values (their numbers into out, up to max); 0: any course */
int app_modes_courses(int i, uint32_t *out, int max);

/* A Practice race of mode i on its values: what app_core_race takes beyond the course and the seat (app_core.h):
 * the laps on the course (0 unlimited), the CPU seats, their level, the rules a mode states, the seat's setting range,
 * the mode's match start (setup.mode, JSON; "" for the race with no mode). 0, or -1 when it cannot start (why). */
typedef struct app_mode_race {
    uint32_t laps, cpus, cpu_level;
    int boost_start;               /* rules.boostFromStart */
    uint32_t mine_regen_ms;        /* rules.mineRegenMs (0: the mines stay gone) */
    uint32_t finish_limit_s;       /* rules.finishLimitSeconds (0: none) */
    int setting_low, setting_high; /* the machine setting's range the mode allows (0..100: any) */
    char name[64];
    /* the race's stat pack as a match start carries one (setup.stats: a JSON object of name, fingerprint and values);
     * NULL: the disc's own stats. The pack the mode's file states itself (`stats "GX Unleashed"`, `stats stock`), else
     * the main page's Stats (`follow`: the race with no mode, a mode that states none, a mode whose pack is a
     * parameter's choice). The text is the list's own (app_balance.h) and stays for the program's life */
    const char *stats_json;
    char pack[48];                 /* its name ("Stock" the disc's), for the log and the pages */
    char mode_json[64 * 1024 * 2]; /* (a mode package is at most 64 KB: its base64 and the rest) */
    char why[200];
} app_mode_race;
/* `follow`: the main page's Stats, a pack's name in app_balance.h's list ("Stock" the disc's): the pack of a race whose
 * mode states none itself. A mode whose pack is a parameter's choice sends the choice that names it in its match start
 * (the parameter's default when none does: a player's own pack). */
int app_modes_race(int i, uint32_t course, const char *follow, app_mode_race *out);

/* Practice's presets (menu_presets.h menu_practice_preset, _default, _apply; app_presets.h the store). A body is one
 * line of JSON in a fixed order, so that two equal sets of settings are equal strings:
 *   {"mode":NAME,"modeFile":FILE,"modeHash":HASH,"values":{PARAM:VALUE,...},"cpus":N,"course":C}
 * "modeFile" only for one of YOURS (its file's name in the Modes folder), "modeHash" only for a compiled mode; "values"
 * every parameter by its name in the mode's order (the race with no mode: "laps", "cpu-level"; a real's bits as a whole
 * number); "cpus" the CPU racers row's number (as many as the mode allows on its values when the row says so; the mode's
 * Off is its CPU choice's value in "values") where the mode has that row. A body naming "Track shuffle (experimental)"
 * (0.7.0, 0.7.1's experimental mode, removed in 0.7.2) is laid as the race with no mode, its laps kept, said once. */
/* mode i's body on `course`: the bytes written without the 0; 0 none (out of range, a file that does not compile, too
 * small a buffer) */
int app_modes_preset(int i, uint32_t course, char *out, int bytes);
/* Practice's Default: the race with no mode on its defaults (Laps 3, Master, as many CPUs as it takes) on `course` */
int app_modes_preset_default(uint32_t course, char *out, int bytes);
/* a body laid on Practice: the mode found (one of YOURS by its file's name, any case when none has it exactly; else by
 * name, the built-ins and the race with no mode first), its values from their defaults set by name (a name the mode no
 * longer has dropped, a value out of range brought into it, the machine setting's ends never crossed), its CPU racers;
 * *mode its place, *course the body's when the mode races it (else left alone). 1, or 0: the mode is not here (or the
 * body is not one), nothing changed. */
int app_modes_preset_apply(const char *body, int *mode, uint32_t *course);
/* 1: `mode` is a name no longer in the list that _apply still lays as another (the track shuffle's, removed in 0.7.2: the
 * race with no mode), so Practice's preset sheet shows such a preset as one it can load */
int app_modes_preset_gone(const char *mode);

/* A .fzmode file opened (the program started with its path, or one handed over by the running one: app_open.h): its
 * copy into the Modes folder, on the worker (a file of the same name and other text is kept beside it, " (2)" and on),
 * then a scan. 0, or -1 (no folder; not a .fzmode). */
int app_modes_add_file(const char *path);
/* The last file added, once a scan took it into the list: its place in the list, once (-1 none): the page goes to it */
int app_modes_take_added(void);

#ifdef __cplusplus
}
#endif
#endif
