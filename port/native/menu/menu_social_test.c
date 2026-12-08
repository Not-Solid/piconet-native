/* menu_social_test.c: the chat box's stills (menu_social.h): with MENU_SOCIAL_TEST=DIR the menu's online hooks
 * (menu_online.h) are a made-up lobby's instead of the program's link: six players clearly made up (PILOT-1, the
 * player, to PILOT-6) racing, watching, in the Garage, the stock emblems DIR/s0 s1 s2 s3 s12 s13.gci on their
 * machines' colours, a few chat lines of both channels in their order (the lobby's players by id, a few global senders
 * besides) and the lines the player sends. MENU_SOCIAL_TEST_DRIP=N: from the menu's update N, one more line every 70
 * updates (DRIP below: both channels, PILOT-5's for a mute); MENU_SOCIAL_TEST_DRIP_EVERY=U: every U updates instead,
 * MENU_SOCIAL_TEST_DRIP_LOOP=1: round again after the last (a try copy's lines coming all along). MENU_SOCIAL_TEST_NOLOBBY=1: online, in no lobby (the
 * Lobby channel off). Never a real player's data; never with a server (the hooks are replaced only while the
 * variable is set). Tests only.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "menu_emblem.h"
#include "menu_social.h"

#define NP 6
/* in the program's order: NEXT RACE (the player first), then the race's seats in their places */
static const struct {
    const char *name, *gci;
    uint32_t rgb;
    int doing, racing, place, seat, lap;
} P[NP] = {
    {"PILOT-1", "s0", 0x2F6BFF00u, MO_DOING_LOBBY, 0, 0, -1, 0},
    {"PILOT-4", "s3", 0xFF8A1E00u, MO_DOING_GARAGE, 0, 0, -1, 0},
    {"PILOT-5", "s12", 0xA45CFF00u, MO_DOING_WATCHING, 0, 0, -1, 0},
    {"PILOT-2", "s1", 0xFF2E7E00u, MO_DOING_RACING, 1, 1, 0, 2},
    {"PILOT-3", "s2", 0xFFC81E00u, MO_DOING_RACING, 1, 2, 1, 2},
    {"PILOT-6", "s13", 0x1EC8E000u, MO_DOING_RACING, 1, 3, 2, 2},
};
/* the chat so far, both channels in the order the lines came (ch 0 the lobby's, 1 global) */
static const struct { int ch; const char *name, *text; } FIRST[] = {
    {1, "PILOT-9", "anyone up for knockout later?"},
    {0, "PILOT-2", "gg last round, that jump was close"},
    {1, "PILOT-7", "new record on Multiplex, 1'41\"220"},
    {0, "PILOT-6", "one more after this?"},
    {0, "PILOT-1", "yes, I'm in the next race"},
    {1, "PILOT-2", "quick play 1 has room"},
    {0, "PILOT-3", "watch the second turn, the mines come back"},
    {0, "PILOT-4", "trying a new build in the Garage"},
};
#define NF (int)(sizeof FIRST / sizeof FIRST[0])
static int s_choice, s_choice_sent = -1;   /* MENU_SOCIAL_TEST_CHOICE's machine choice, the machine sent */
/* lines that come later (MENU_SOCIAL_TEST_DRIP), in this order */
static const struct { int ch; const char *name, *text; } DRIP[] = {
    {0, "PILOT-3", "that boost pad before the pipe is huge"},
    {0, "PILOT-5", "this line is muted once PILOT-5 is"},
    {1, "PILOT-8", "knockout lobby starting in two minutes, bring your best machine and a lot of patience"},
    {0, "PILOT-6", "ready when you are"},
    {1, "PILOT-7", "gg all"},
    {0, "PILOT-2", "who wants a rematch?"},
    {0, "PILOT-4", "back from the Garage, new paint"},
    {1, "PILOT-9", "anyone from EU around?"},
    {0, "PILOT-3", "GO GO GO"},
    {1, "PILOT-7", "see you all tomorrow"},
};
#define ND (int)(sizeof DRIP / sizeof DRIP[0])
/* every line in order: the first ones, then those come since (the drip's and the player's own) */
#define NMAX 400
static struct { int ch; char name[16], text[256]; } s_line[NMAX];
static int s_nline, s_drip_from = -1, s_dripped, s_updates, s_no_lobby, s_drip_every = 70, s_drip_loop;
static const char *s_dir;

static void later_line(int ch, const char *name, const char *text)
{
    if (s_nline < NMAX) {
        s_line[s_nline].ch = ch;
        snprintf(s_line[s_nline].name, sizeof s_line[0].name, "%s", name);
        snprintf(s_line[s_nline].text, sizeof s_line[0].text, "%s", text);
        s_nline++;
    }
}
static int count_of(int ch)
{
    int n = 0;
    for (int i = 0; i < s_nline; i++)
        n += s_line[i].ch == ch;
    return n;
}
static int s_hidden[16], s_notes;   /* the made-up hide list (by player), the report answers so far */
static void fake_get(menu_online_view *v)
{
    s_updates++;
    if (s_drip_from >= 0 && (s_drip_loop || s_dripped < ND) && s_updates >= s_drip_from + s_drip_every * s_dripped) {
        int d = s_dripped % ND;
        later_line(DRIP[d].ch, DRIP[d].name, DRIP[d].text);
        fprintf(stderr, "menu social test: update %d: %s says on %s: %s\n", s_updates, DRIP[d].name,
                DRIP[d].ch ? "global" : "the lobby", DRIP[d].text);
        s_dripped++;
    }
    memset(v, 0, sizeof *v);
    v->server = 2;
    snprintf(v->server_name, sizeof v->server_name, "Test");
    v->status_ok = 1, v->nlobby = 1;
    mo_lobby *l = &v->lobby[0];
    snprintf(l->id, sizeof l->id, "qp-test-1");
    l->players = NP, l->capacity = 30, l->racing = 3, l->stage = MO_RACING, l->course = -1, l->lap = 2, l->laps = 3;
    l->joinable = 1;
    snprintf(l->course_name, sizeof l->course_name, "Aeropolis: Multiplex");
    v->in_lobby = 1, v->lobby_number = 1, v->stage = MO_RACING, v->course = -1, v->laps = 3, v->lap = 2;
    snprintf(v->lobby_id, sizeof v->lobby_id, "qp-test-1");
    snprintf(v->course_name, sizeof v->course_name, "Aeropolis: Multiplex");
    v->starts_in_ms = -1, v->capacity = 30, v->nplayer = NP, v->racing_count = 3;
    for (int i = 0; i < NP; i++) {
        mo_player *p = &v->player[i];
        snprintf(p->id, sizeof p->id, "test-%d", i);
        snprintf(p->name, sizeof p->name, "%s", P[i].name);
        p->me = i == 0, p->next_race = !P[i].racing, p->racing = P[i].racing, p->seat = P[i].seat;
        p->place = P[i].place, p->ping = 30 + 7 * i, p->rgb = P[i].rgb, p->emblem = (uint32_t)i + 1;
        p->doing = P[i].doing, p->lap = P[i].lap;
        p->emblems_hidden = i < 16 && s_hidden[i];
        if (p->emblems_hidden)
            p->emblem = 0;
    }
    v->emblem_notes = s_notes;
    if (s_notes)
        snprintf(v->emblem_note, sizeof v->emblem_note, "Reported");
    v->chat_count[0] = (uint32_t)count_of(0), v->chat_count[1] = (uint32_t)count_of(1);
    if (s_no_lobby) {          /* MENU_SOCIAL_TEST_NOLOBBY: online, in no lobby */
        v->in_lobby = 0, v->nplayer = 0, v->stage = MO_GATHERING, v->lobby_id[0] = 0;
    }
    if (s_choice) {            /* MENU_SOCIAL_TEST_CHOICE: the machine choice open on ten machines (the picker's L1) */
        static const int offered[] = {0, 1, 2, 3, 4, 5, 6, 12, 20, 33};
        v->stage = MO_CHOOSING, v->choice = 1, v->choice_ms = 45000, v->choice_course = 1;
        snprintf(v->choice_match, sizeof v->choice_match, "test-choice");
        v->nmachine = (int32_t)(sizeof offered / sizeof offered[0]);
        for (int i = 0; i < v->nmachine; i++)
            v->machine[i] = offered[i];
        v->choice_start = 5, v->choice_sent = s_choice_sent;
    }
}
static int fake_chat(int ch, uint32_t i, mo_chat_line *out)
{
    memset(out, 0, sizeof *out);
    uint32_t k = 0;
    for (int j = 0; j < s_nline; j++)
        if (s_line[j].ch == ch && k++ == i) {
            snprintf(out->name, sizeof out->name, "%s", s_line[j].name);
            snprintf(out->text, sizeof out->text, "%s", s_line[j].text);
            out->own = !strcmp(s_line[j].name, P[0].name);
            for (int p = 0; p < NP; p++)       /* (the lobby's players by their ids; the others' made up by name) */
                if (!strcmp(P[p].name, s_line[j].name))
                    snprintf(out->id, sizeof out->id, "test-%d", p);
            if (!out->id[0])
                snprintf(out->id, sizeof out->id, "test-%s", s_line[j].name);
            out->order = (uint32_t)j + 1;
            return 1;
        }
    return 0;
}
static void fake_act(int what, const char *arg)
{
    if ((what == MO_ACT_EMBLEMS_HIDE || what == MO_ACT_EMBLEMS_REPORT) && arg && !strncmp(arg, "test-", 5)) {
        const int i = atoi(arg + 5);
        if (i > 0 && i < 16)
            s_hidden[i] = what == MO_ACT_EMBLEMS_REPORT || strstr(arg, " 0") == NULL;
        s_notes += what == MO_ACT_EMBLEMS_REPORT;
        fprintf(stderr, "menu social test: %s %s\n", what == MO_ACT_EMBLEMS_REPORT ? "report" : "hide", arg);
    }
    if (what == MO_ACT_MACHINE && arg) {
        s_choice_sent = atoi(arg);
        fprintf(stderr, "menu social test: machine chosen: %s\n", arg);
    }
    if ((what == MO_ACT_CHAT_LOBBY || what == MO_ACT_CHAT_GLOBAL) && arg) {
        const int ch = what == MO_ACT_CHAT_LOBBY ? 0 : 1;
        later_line(ch, P[0].name, arg);
        fprintf(stderr, "menu social test: sent to %s: %s\n", ch ? "global" : "the lobby", arg);
    }
}
static int fake_emblem(uint32_t key, uint8_t *pic)
{
    if (key < 1 || key > NP || !s_dir)
        return 0;
    char path[1024], why[160];
    snprintf(path, sizeof path, "%s/%s.gci", s_dir, P[key - 1].gci);
    if (emblem_gci_read(path, pic, why, sizeof why) != 0) {
        static int said;
        if (!said++)
            fprintf(stderr, "menu social test: emblem %s: %s\n", path, why);
        return 0;
    }
    return 1;
}

void ms_test_install(void)
{
    static int done;
    if (done)
        return;
    done = 1;
    s_dir = getenv("MENU_SOCIAL_TEST");
    if (!s_dir || !s_dir[0])
        return;
    menu_online_get = fake_get, menu_online_chat = fake_chat, menu_online_act = fake_act, menu_online_emblem = fake_emblem;
    menu_online_mask = NULL;
    s_choice = getenv("MENU_SOCIAL_TEST_CHOICE") != NULL;
    s_no_lobby = getenv("MENU_SOCIAL_TEST_NOLOBBY") != NULL;
    for (int i = 0; i < NF; i++)
        later_line(FIRST[i].ch, FIRST[i].name, FIRST[i].text);
    const char *drip = getenv("MENU_SOCIAL_TEST_DRIP");
    if (drip && drip[0])
        s_drip_from = atoi(drip);
    const char *every = getenv("MENU_SOCIAL_TEST_DRIP_EVERY");
    if (every && atoi(every) > 0)
        s_drip_every = atoi(every);
    s_drip_loop = getenv("MENU_SOCIAL_TEST_DRIP_LOOP") != NULL;
    fprintf(stderr, "menu social test: a made-up lobby (PILOT-1 ... PILOT-6), emblems from %s\n", s_dir);
}
