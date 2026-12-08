/* menu_lobby_words.h: the lobby's state as the player reads it: ONE record, ONE table of terms, ONE clock (render1-vk140;
 * the owner, 2026-11-29: "One singular way ..."; README.md "The lobby's words and clocks").
 * Every screen that says what a lobby is doing (the lobby column's plate and lap row, the drive's and the Garage's strip,
 * the Quick Play card and rows, the custom lobbies list, Social's lines, the Discord card) draws from a record made here,
 * in its own layout. No screen maps a stage to a word or writes a lobby clock itself: the terms are this file's table
 * (menu_lobby_words.c, static: a record's `word` / `caps` is the only way to one), the clocks are lw_clock's m:ss.
 * tools/lobbywords.py --gate (build-fast.sh, every build) fails the build when a lobby screen holds a term or a clock
 * format of its own, or decides a face outside ml_face (menu_lobby.c).
 * Plain C, no drawing: the Discord card's unit (app_presence.c) and its test take it too.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_LOBBY_WORDS_H
#define MENU_LOBBY_WORDS_H
#include <stddef.h>
#include <stdint.h>
#include "menu_online.h"
#ifdef __cplusplus
extern "C" {
#endif

/* the terms: one a thing (memory one-term-per-setting); the table's words in menu_lobby_words.c */
enum {
    LW_NONE,
    /* the lobby, and the player's place in it */
    LW_GATHERING,        /* the lobby gathers: no clock to the next race yet */
    LW_NEXT_RACE,        /* the player waits for the next race: with its clock */
    LW_COURSE_VOTE,
    LW_MACHINES,
    LW_RACE_STARTING,    /* the player's match has started: its race loads */
    LW_RACING,           /* the lobby's race runs (its LAP n/m) */
    LW_RACE_LEFT,        /* the race the player's game left still runs */
    LW_REJOIN,           /* ... its act */
    LW_SPECTATING,       /* the player watches a live race (never "Watching": a replay is watched) */
    LW_FULL,
    LW_LAP,
    LW_FINAL_LAP,
    /* a player outside a race (Social's line, the Discord card) */
    LW_IN_THE_LOBBY,
    LW_IN_A_LOBBY,       /* (the Discord card's: seen by people outside the lobby) */
    LW_IN_THE_GARAGE,
    LW_IN_THE_MENUS,
    LW_SOLO_RACE,
    LW_WATCHING_A_REPLAY,
    LW_KO,
    LW_TERMS
};
/* a clock's kind: how sure its figure is (drawn by its ring: LW_COUNTS and LW_AT_MOST solid, LW_ABOUT in dashes) */
enum { LW_CLOCK_NONE, LW_COUNTS /* the server's own countdown */, LW_AT_MOST /* an upper bound */, LW_ABOUT /* an estimate */ };

/* one line of the record: a term, its clock, its count */
typedef struct lw_line {
    int term;             /* LW_* (LW_NONE: nothing to say) */
    const char *word;     /* the table's ("Course vote"; "" none) */
    const char *caps;     /* the same in the display face's capitals ("COURSE VOTE"; "" none) */
    int32_t clock_ms;     /* the clock's ms (-1 none) */
    int kind;             /* LW_CLOCK_NONE, LW_COUNTS, LW_AT_MOST, LW_ABOUT */
    char clock[16];       /* the clock as lw_clock writes it ("1:12"; "" none) */
    int n, m;             /* its count, n of m (m 0: none) */
    int seats;            /* the count is the seats the start takes (filled as players come); else ticks (who voted) */
    char count[16];       /* "3/8" ("" none) */
} lw_line;

struct lw_record {
    lw_line you;         /* the player's next: NEXT RACE (its clock), GATHERING (the seats to fill), COURSE VOTE, MACHINES
                           * (their clocks), RACE STARTING, RACE LEFT (REJOIN); a listed lobby's: its RACE IN (the clock,
                           * the seats, FULL); a member's (lw_player): what they do */
    lw_line now;          /* what the lobby does: GATHERING, COURSE VOTE, MACHINES, RACE STARTING, RACING (with `lap`) */
    char lap[24];         /* the running race: "LAP 2/3", "FINAL LAP" ("" none) */
    char lap_word[24];    /* ... as a line says it: "Lap 2/3", "KO" ("" none) */
    int32_t lap_n, laps;  /* the leader's lap (1 first) of the laps (0: none) */
    char course[112];     /* the course drawn ("Lightning · Half Pipe · 3 laps") or the running race's ("Story · Dimension's
                           * Edge"); "" none */
    char flag[24];        /* the drawn card's mode flag (a spicy card's badge, "" the normal mode or none drawn) */
    int soon;             /* the machine choice's last LW_NEAR_MS: drawn amber where the screen has room for it */
    int theirs;           /* the player races the lobby's race (its match started with them in it) */
    const char *act, *act_word;   /* the act the plate offers: REJOIN on RACE LEFT, its hint's "Rejoin" ("" none) */
    const char *list_next, *list_racing;   /* the lobby's two lists' heads: NEXT RACE, RACING (lw_own) */
};
#define LW_NEAR_MS 10000

/* the record of the player's own lobby: `panel` the lobby page's panel now (0 the roster, 1 the vote, 2 the machine
 * choice: menu_online.c mo_panel_now), -1 worked out from the view alone (no page: the Discord card) */
void lw_own(const menu_online_view *v, int panel, struct lw_record *r);
/* a Quick Play lobby as the status lists it (the Quick Play page's card and rows); full: it takes nobody (its seats
 * taken, or a join refused as full: the page's own knowledge) */
void lw_listed(const mo_lobby *l, int full, struct lw_record *r);
/* a custom lobby's row (the custom lobbies list): `now` only */
void lw_custom(const mo_custom_lobby *c, struct lw_record *r);
/* a member of the player's lobby (Social's line): `you` is what they do, `lap_word` their lap */
void lw_player(const menu_online_view *v, const mo_player *p, struct lw_record *r);
typedef struct lw_record lw_record;

/* every lobby clock: m:ss ("0:15", "1:12"), whole seconds rounded up (a countdown of seconds is no lap time) */
void lw_clock(int32_t ms, char *out, size_t n);
/* "Port Town: Aero Dive" as a line writes it: venue, course ("" venue when the name has none) */
void lw_course_words(const char *name, char *venue, size_t vn, char *course, size_t cn);
/* a term's words by its id: the Discord card's only (app_presence.c: its race is the board's, no lobby record); the
 * check allows it nowhere else */
const char *lw_word(int term);

#ifdef __cplusplus
}
#endif
#endif
