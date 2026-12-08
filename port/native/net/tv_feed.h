/* Piconet TV's live feed (app/app_tv.h; the overlay's README "The live feed", ~/projects/f-zero-tv overlay): the race the
 * TV watches, as server-sent events on http://127.0.0.1:PORT/feed (--tv-feed-port, default 47920; loopback only, any
 * number of pages at once): "car" (the racer followed) every displayed frame of the race, "field" (everyone) ten times a
 * second and at once when the order, a lap, a racer's state, the followed racer or the race's status changes; a `:`
 * comment every 3 s when nothing else is sent. Only a TV's start opens the socket (app_tv.c app_tv_begin): a player's
 * game has none.
 *
 * The frame's side costs the game nothing that can stall it: the game's thread keeps the race's last picture of
 * numbers (tv_feed_frame: a copy), and only while a page is connected writes the messages (a few hundred bytes) into a
 * queue it takes with a try-lock, never a wait (a busy lock: the messages go with the next frame's). The feed's own
 * thread (piconet-tvfeed) sends them with non-blocking writes: a page that does not read is dropped once 512 KiB wait
 * for it, never waited on. With nobody connected the thread sleeps on its sockets (select, no timeout); with pages,
 * it wakes for the game's messages (a datagram to itself from the game's thread, at most one a drain) and for its
 * keep-alive comment.
 *
 * The race's numbers come from the core (fzgx/host.h TvShow, port/core/src/tv_show.cpp) through app_core.cpp, which
 * copies them into tv_feed_show below; the racers' names and machines from the race's start (net_lobby.cpp, at the
 * race's take: tv_feed_name). The state file's race.live is the same "field" (tv_feed_field_json).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
#include <string>
extern "C" {
#endif

typedef struct tv_feed_row {
    uint8_t seat, place, lap, out, finished, warning;
    uint32_t time_ms;
    int32_t gap_ms;   /* -1 none */
    int32_t lives;    /* -1 none */
    float at;         /* -1 none */
    char mark[16];
    char cells[3][16];
} tv_feed_row;
typedef struct tv_feed_car {
    uint32_t seat;    /* 0xFFFFFFFF none */
    float speed, energy;
    uint8_t boost, gap, warning, distance, rest;
    int32_t lives, gap_ms;
    float metres;
} tv_feed_car;
typedef struct tv_feed_show {
    uint32_t status;  /* 1 countdown, 2 racing, 3 over */
    uint32_t steps, laps, lap, racers, racers_in;
    uint8_t places, clock, clock_warn;
    uint32_t clock_ms;
    char clock_label[24];
    uint32_t heads;
    char head[3][24];
    uint32_t figures;
    char figure_label[2][24], figure_text[2][24];
    int32_t start_lives;
    uint32_t follow;
    uint32_t count;
    tv_feed_row rows[30];
    tv_feed_car car;
} tv_feed_show;

/* The feed's socket and thread on 127.0.0.1:port (app_tv_begin; port 0: none). 0, or -1 (said: the port taken, ...;
 * the thread tries the port again every 10 s) */
int tv_feed_start(int port);
/* At the program's end (atexit): the thread stopped and joined, the sockets closed */
void tv_feed_stop(void);
/* A race of the TV's begins (its start taken by the game): the last race's numbers and names forgotten */
void tv_feed_begin(void);
/* A seat's name (NULL: none: names off, or a CPU's seat) and machine, from the race's start (net_lobby.cpp) */
void tv_feed_name(int seat, const char *name, const char *machine);
/* The game's thread, once a displayed frame of a race the TV watches (app_core.cpp's Host::ShowTv) */
void tv_feed_frame(const tv_feed_show *show);
/* The race's last numbers (since tv_feed_begin): 1 and *out, or 0 none yet */
int tv_feed_last(tv_feed_show *out);
/* For the log and the driver's state: pages connected now, pages dropped as slow, messages and bytes sent */
void tv_feed_counts(uint32_t *pages, uint32_t *dropped, uint64_t *messages, uint64_t *bytes);

#ifdef __cplusplus
}
/* The "field" message's object (no `data: `) for `show`, its `phase` the overlay's ("race", "intermission"); with
 * names (the state file's race.live has every row's name and machine) */
std::string tv_feed_field_json(const tv_feed_show &show, const char *phase, uint32_t seq);
/* A name or machine of a seat as the feed has it ("" none) */
std::string tv_feed_name_of(int seat);
std::string tv_feed_machine_of(int seat);
#endif
