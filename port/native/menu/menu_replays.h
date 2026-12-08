/* menu_replays.h: the Replays page (menu_replays.c; README.md "Replays") and the bar over a replay that plays
 * (menu_replaybar.c). The behaviour is the launcher's (0.6.5: Launcher.Core ReplayFile, ReplayListing, ReplayWords,
 * ReplayDates, ReplayIndex; Launcher.App ReplaysViewModel): the player's replays newest first in groups by date, the
 * tabs All, Races and Practice, a replay's results, play, rename, delete, show the file.
 *
 * The data path is the online pages' (menu_online.h): a plain-C view of fixed-width types that the program fills
 * (app/app_replays_list.inc reads the folder and the index off the game's thread), the player's acts passed back. The
 * view's rows stay the program's until the next menu_replays_get: the menu reads them only between two gets.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_REPLAYS_H
#define MENU_REPLAYS_H
#include <stdint.h>

#define MR_RESULTS 30
/* one racer's line of a replay's results (ReplayWords.Results: place, paint, name, machine, time, best lap) */
typedef struct mr_result {
    char place[8];          /* "1st", "-" for a racer knocked out */
    char name[32];          /* a player's own, a CPU's "NAME (CPU)" or "CPU" */
    char machine[32];
    uint32_t colour;        /* 0xRRGGBB; bit 24: none (a CPU in its machine's own colours) */
    char time[20];          /* 2'01"182, "KO", "Disqualified" or "" */
    char best[20];          /* the best lap, or "" */
    uint8_t focused;        /* the recorder's own line */
    uint8_t out, dq;
} mr_result;

/* one replay as the list shows it (ReplayListing and ReplayItem's words) */
typedef struct mr_row {
    char path[520];         /* the file (the system's own form) */
    char file[160];         /* its name without .fzrp (UTF-8): what rename edits */
    int64_t recorded;       /* the recording's time, Unix seconds (the header's, else the file's) */
    int32_t course, laps;
    uint8_t practice;       /* a practice run: "Practice" in the result's place, no results */
    uint8_t out;            /* the recorder was knocked out: the place "KO" in red */
    uint8_t dq;             /* the recorder's time is "Disqualified" */
    uint8_t colour_set;
    uint8_t unfinished;     /* a race with no results: its recording ends before the race did (the program stopped on
                               the way, or the race was left): "Unfinished" in the result's place; it plays to its end */
    uint32_t colour;        /* the recorder's paint, 0xRRGGBB */
    char venue[32], track[48];   /* ReplayWords.Course: "Mute City", "Twist Road" */
    char under[160];        /* the venue, the laps, the mode and the stat pack: "Mute City · 3 laps · Knockout" */
    char racer[32];         /* ReplayWords.Racer: the name of the racer it is seen from */
    char machine[32];       /* their machine */
    char place[8], of[12];  /* "8th" "of 30", "KO", or "" */
    char time[20];          /* their finish time, "Disqualified", or "" */
    char players[160];      /* Replays.Racers: "DEEP40K, P201 and 28 more" */
    char when[32];          /* ReplayDates.When: "3:12 PM", "Mon 3:12 PM", "Oct 3, 3:12 PM" */
    char group[32];         /* ReplayDates.Group's title: "Today" .. "September", "December 2025" */
    int32_t group_order;
    int32_t results;        /* lines in the results (0: none) */
    uint32_t length_s;      /* the recording's length, seconds */
} mr_row;

/* what the program has read (menu_replays_get) */
typedef struct menu_replays_view {
    uint32_t version;       /* grows with every new list (a read done, a rename, a delete) */
    int loading;            /* a read is under way */
    int read;               /* a read has finished once (before it: the first read, nothing to show yet) */
    int count;
    const mr_row *rows;     /* newest first */
    char folder[520];       /* the replay folder */
    char notice[160];       /* a line from the last act that went wrong ("" none) */
} menu_replays_view;

/* the player's acts on the page (menu_replays_act): MR_READ the folder read again (the page shows); MR_DELETE `path`;
 * MR_RENAME `path` to `text` (a name without .fzrp); MR_SHOW the file in the system's file browser; MR_PLAY the replay
 * played over the menu's world (it readies itself behind the demo); MR_CANCEL the replay asked is let go before it is
 * shown (Back while MR_START_READYING) */
enum { MR_READ, MR_DELETE, MR_RENAME, MR_SHOW, MR_PLAY, MR_CANCEL };

/* set by the program (app/app_replays.c); NULL: no replays (a tool without the program) */
extern void (*menu_replays_get)(menu_replays_view *out);
extern int (*menu_replays_results)(const char *path, mr_result *out, int most);   /* lines filled */
extern void (*menu_replays_act)(int act, const char *path, const char *text);
/* A replay's start (menu.c "A replay's start"; app/app_replays.c "The replay's start"): MR_START_READYING from PLAY
 * while the replay readies itself behind the demo, which stays shown and moving (the page says it is starting, Back lets
 * it go: MR_CANCEL); MR_START_HELD once it waits at its GO, standing on its first step: the menu keeps the picture on
 * the screen (the demo and the page) and lays it whole over the frames around the cut (a replay set up in the demo's
 * place is MR_START_HELD from PLAY: the kept picture covers its hand-back, load, intro and countdown); MR_START_SHOWN the
 * replay is shown, standing, with its bar (the kept picture blends away over it); MR_START_BACK it handed back before it
 * was shown (the core refused it), the kept picture blends into the page once it is back; MR_START_NONE otherwise.
 * menu_replay_start_seen: the menu took MR_START_BACK */
enum { MR_START_NONE, MR_START_HELD, MR_START_SHOWN, MR_START_BACK, MR_START_READYING };
extern int (*menu_replay_start)(void);
extern void (*menu_replay_start_seen)(void);
extern void (*menu_replay_start_covered)(void);   /* the cover is laid (the frames after it are not drawn) */
extern int (*menu_replay_start_unseen)(void);     /* 1: this frame is not drawn (nothing of the menu's either) */

/* ---- the page (menu_replays.c): menu.c's PAGE_REPLAYS is its own, as PAGE_OPTIONS is Options' ---- */
void mr_enter(double now, const char *focus_path);   /* the page opens (the row of `focus_path` chosen, or the first) */
int mr_update(double now, uint32_t pressed, uint32_t held, uint32_t repeat);   /* GUI_STAY or GUI_LEAVE */
int mr_leave_asked(void);
int mr_typing(void);                                  /* a rename's field has the keys */
void mr_draw(double now, float appear, int word_at_rest, float aspect, uint32_t picture_width);
int mr_pointer_at(float x, float y, int *look);
void mr_click(int item, uint32_t button);
int mr_hover(int item, int apply);
void mr_pointer(float x, float y, int valid, int held, float wheel);
void mr_tune(void);
const char *mr_played(void);                          /* the replay last asked to play ("" none) */

/* ---- the bar over a replay that plays (menu_replaybar.c; README.md "Replays", "Playback") ---- */
typedef struct mrb_racer {
    uint8_t seat, rank, laps, out, finished;
    uint8_t pickable;       /* a watcher may follow it (not a racer out whose body is gone) */
    uint32_t colour;
    char name[16];
    uint8_t gap_kind;
    uint32_t gap_ms, gap_laps;
} mrb_racer;
typedef struct mrb_view {
    uint32_t first, last, played, buffered;   /* the scrubber's bar (steps) */
    int standing, end_known, heard;
    uint32_t laps, lap_at[16];
    uint32_t go;            /* the race clock's start (steps; 0xFFFFFFFF none yet) */
    int spec_on;
    uint32_t view;          /* 0 observer, 1 the game's HUD, 2 clean (spectator::View) */
    uint32_t follow, how, kind;
    uint32_t kinds;         /* the camera kinds the course allows (bits) */
    int kind_chosen;
    uint32_t lap, race_laps;
    char machine[24];
    float speed;
    uint32_t count;
    mrb_racer rows[30];
    char course[64];        /* "Mute City: Twist Road" */
    int leaving;            /* B taken: the replay hands back */
    int live;               /* a live race watched (a racer finished or out): no bar, no scrub; the observer's parts */
} mrb_view;
void mrb_set(const mrb_view *v, double now);   /* EVERY frame (app_replays_frame): the replay or watched race the core
                                                 * shows now, else NULL (the bar, its pointer, mrb_live off) */
int mrb_shown(void);
/* the lobby page C over a watched race (menu_lobby.c): its column on (1: the order list and the hints are its own;
 * 2: its Full view, X the column back), the watch live, a racer to follow asked (the racer followed: sim_seat_view) */
void mrb_column(int on);
int mrb_live(void);
void mrb_ask_follow(uint32_t seat);
void mrb_draw(float aspect, uint32_t picture_width);   /* flat, over the race (menu.c menu_overlay) */
/* the pointer over it (menu.c's pointer layer routes it while the bar is shown, as the pause menu's): the item under
 * the pointer and its look (0 plain, 1 over a part, 2 the bar: a press starts a drag, 3 dragging), the hover's tone, a
 * click or a wheel notch (MENU_BTN_OK, or LEFT / RIGHT), the drag */
int mrb_owns(int item);
int mrb_pointer_at(float x, float y, int valid, int *look);
void mrb_hover(int item, int shown);
void mrb_click(int item, uint32_t button);
void mrb_pointer(float x, float y, int valid, int held);
/* what the pointer asked since the last call (app/app_replays.c takes it each frame and hands it to the core's own
 * controls); 1 when anything was */
typedef struct mrb_ask {
    int pause;              /* pause or play (as A) */
    int leave;              /* back to the Replays page (as B) */
    int kind;               /* a camera kind to take (the core's spectator::Kind; -1 none) */
    uint32_t follow;        /* a racer's seat to follow (0xFFFFFFFF none) */
    uint32_t scrub;         /* the step under the pointer while the bar is held (0xFFFFFFFF none) */
    int music;              /* Music On / Off flipped (its hint clicked: as START) */
} mrb_ask;
int mrb_asked(mrb_ask *out);
/* the racer `by` places after the one followed in the race order, round (0xFFFFFFFF: no other), and the camera kind
 * `by` after the one shown among those the course allows (-1: none): what the D-pad's sides and its up and down take,
 * for the keys that do the same (app/app_replays.c app_replays_key) */
uint32_t mrb_racer_by(int by);
int mrb_kind_by(int by);

#endif
