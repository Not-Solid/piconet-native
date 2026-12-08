/* app_flow.c: WHERE THE PLAYER IS, in one line, and the flow's own check (render1-vk166, 2026-11-29; fzgx-docs agent_docs
 * online-flow/flow-map.md). Each frame (app_menu.c, after the pad's owner is decided) the state is put together from the
 * one owners that decide it: the top (the menu's page and the sheet on it, or what is over a race: menu.c menu_flow_top),
 * the world shown (app_direct.c's shown race and its kind, the drive, the world change running: app_sceneload_phase), the
 * lobby's stage as the server tells it (menu_online.h's view) and the pad's owner (app_padowner.c's arrangement). A change
 * of any is one log line, "[flow] where at frame F: ...", and the driver's state carries it ("flow"). THE FLOW CHECK lives
 * here, said in every build: a rest with nobody owning the pad (no load, no race handing back) for more than LIMBO_FRAMES
 * is a FAILURE (a state the player cannot act in); the ways a shown race ended are counted by their kind (the world
 * change's way back, the game's own hand-back: the one named exception), every 3600 frames and at the end.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "app_flow.h"
#include "app_padowner.h"
#include "app_sceneload.h"
#include "app_core.h"
#include "../menu/menu.h"
#include "../menu/menu_online.h"

void app_say(const char *fmt, ...);
void app_at_end(void (*fn)(void));         /* app_launch.c: said at the run's end */
uint64_t app_frame_number(void);
int app_menu_racing(void);                 /* app_direct.c */
app_race_kind app_direct_shown(void);      /* app_direct.c: the kind of the race shown (APP_KIND_NONE: the menu's) */
int app_direct_way_back(void);             /* app_direct.c: the way back as a world change has the race */
int app_direct_race_leaving(void);         /* app_direct.c: the race hands back */
int app_menu_driving(void);                /* app_menu.c */
const char *menu_flow_top(void);           /* menu.c: the page and the sheet on it ("" the menu off) */
int menu_active(void);                     /* menu.c */
int ml_watch_shown(void), ml_watching(void);   /* menu_lobby.c: the watch's column, the watch */
int app_pause_open(void);                  /* app_pause.c */
const menu_online_view *mo_view(void);     /* menu_online.c: NULL no link */

enum { LIMBO_FRAMES = 600 };
static struct {
    char where[160];
    uint64_t since;          /* the frame the state last changed */
    uint64_t limbo_from;     /* the frame nobody owned the pad from (0: somebody does) */
    int limbo_said;
    unsigned changes, failures, ways_back, hand_backs;
    uint64_t next_line;
} F;

static const char *stage_word(const menu_online_view *v)
{
    if (!v || !v->in_lobby)
        return v && v->joining ? "joining" : "none";
    static const char *const s[] = {"forming", "starting", "choosing", "racing"};
    return v->stage >= 0 && v->stage <= 3 ? s[v->stage] : "?";
}

static const char *world_word(char *out, size_t n)
{
    const app_race_kind k = app_direct_shown();
    const char *load = app_sceneload_phase();
    const char *w = k == APP_KIND_NONE ? (app_menu_driving() ? "the menu's race, driven" : "the menu's race")
                    : k == APP_KIND_LOBBY ? "the lobby's race, raced" : k == APP_KIND_LOBBY_WATCH ? "the lobby's race, spectated"
                    : app_kind_replay(k) ? "a replay" : "a race of the menu's";
    snprintf(out, n, "%s%s%s", w, load ? ", a load: " : "", load ? load : "");
    return out;
}

void app_flow_frame(void)
{
    const menu_online_view *v = mo_view();
    char world[96], now[sizeof F.where];
    world_word(world, sizeof world);
    const char *pad = app_pad_owner_now();
    const char *top = menu_active() ? menu_flow_top() : app_pause_open() ? "the pause menu" : ml_watch_shown() ? "the watch's column"
                      : ml_watching() ? "the watch's Full view" : "the race";
    snprintf(now, sizeof now, "top %s | world %s | lobby %s%s%s | pad %s", top, world, stage_word(v),
             v && v->in_lobby && v->watch_race == 2 ? " (spectating)" : "", v && v->can_rejoin ? " (REJOIN offered)" : "", pad);
    const uint64_t f = app_frame_number();
    if (strcmp(now, F.where) != 0) {
        memcpy(F.where, now, sizeof F.where);
        F.since = f, F.changes++;
        app_say("[flow] where at frame %llu: %s", (unsigned long long)f, F.where);
    }
    /* THE FLOW CHECK: nobody owns the pad at rest (no load, no race handing back, no way back running) */
    const int nobody = strncmp(pad, "nothing reads the pad", 21) == 0;
    const int moving = app_sceneload_phase() != NULL || app_direct_way_back() || app_direct_race_leaving();
    if (nobody && !moving) {
        if (!F.limbo_from)
            F.limbo_from = f;
        if (!F.limbo_said && f - F.limbo_from > LIMBO_FRAMES) {
            F.limbo_said = 1, F.failures++;
            app_say("[flow] THE FLOW CHECK FAILURE: nobody owns the pad at rest for %u frames (from frame %llu): %s",
                    (unsigned)LIMBO_FRAMES, (unsigned long long)F.limbo_from, F.where);
        }
    } else
        F.limbo_from = 0, F.limbo_said = 0;
    static int at_end;
    if (!at_end)
        at_end = 1, app_at_end(app_flow_line);   /* (the counts at the run's end too) */
    if (f >= F.next_line) {
        F.next_line = f + 3600;
        app_flow_line();
    }
}

void app_flow_way_back(void) { F.ways_back++; }
void app_flow_hand_back(void) { F.hand_backs++; }

void app_flow_line(void)
{
    app_say("[flow] THE FLOW CHECK %s: %u changes of where the player is; failures %u; a shown race left by the world change's way back "
            "%u times, by the game's own hand-back (the one exception) %u times",
            F.failures ? "FAILURE" : "PASS", F.changes, F.failures, F.ways_back, F.hand_backs);
}

const char *app_flow_where(void) { return F.where; }
