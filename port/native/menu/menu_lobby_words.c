/* menu_lobby_words.c: the lobby's state as the player reads it (menu_lobby_words.h): the term table, the record, the
 * clock. The table is the only place a lobby's term is written; tools/lobbywords.py reads it from here.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "menu_lobby_words.h"
#include <stdio.h>
#include <string.h>

/* THE TERMS (one a thing; tonight's decisions 2026-11-29 the table's start: NEXT RACE, RACING over its LAP n/m,
 * GATHERING, COURSE VOTE, MACHINES, RACE STARTING, RACE LEFT / REJOIN, SPECTATING / Spectating; a line's words, then the
 * display face's capitals) */
static const struct { const char *word, *caps; } s_terms[LW_TERMS] = {
    [LW_NONE] = {"", ""},
    [LW_GATHERING] = {"Gathering", "GATHERING"},
    [LW_NEXT_RACE] = {"Next race", "NEXT RACE"},
    [LW_COURSE_VOTE] = {"Course vote", "COURSE VOTE"},
    [LW_MACHINES] = {"Machines", "MACHINES"},
    [LW_RACE_STARTING] = {"Race starting", "RACE STARTING"},
    [LW_RACING] = {"Racing", "RACING"},
    [LW_RACE_LEFT] = {"Race left", "RACE LEFT"},
    [LW_REJOIN] = {"Rejoin", "REJOIN"},
    [LW_SPECTATING] = {"Spectating", "SPECTATING"},
    [LW_FULL] = {"Full", "FULL"},
    [LW_LAP] = {"Lap", "LAP"},
    [LW_FINAL_LAP] = {"Final lap", "FINAL LAP"},
    [LW_IN_THE_LOBBY] = {"In the lobby", "IN THE LOBBY"},
    [LW_IN_A_LOBBY] = {"In a lobby", "IN A LOBBY"},
    [LW_IN_THE_GARAGE] = {"In the Garage", "IN THE GARAGE"},
    [LW_IN_THE_MENUS] = {"In the menus", "IN THE MENUS"},
    [LW_SOLO_RACE] = {"Solo race", "SOLO RACE"},
    [LW_WATCHING_A_REPLAY] = {"Watching a replay", "WATCHING A REPLAY"},
    [LW_KO] = {"KO", "KO"},
};
const char *lw_word(int term) { return term > LW_NONE && term < LW_TERMS ? s_terms[term].word : ""; }

void lw_clock(int32_t ms, char *out, size_t n)
{
    if (ms < 0) {
        snprintf(out, n, "%s", "");
        return;
    }
    const int s = (int)((ms + 999) / 1000);
    snprintf(out, n, "%d:%02d", s / 60, s % 60);
}

void lw_course_words(const char *name, char *venue, size_t vn, char *course, size_t cn)
{
    const char *c = strstr(name, ": ");
    if (c) {
        snprintf(venue, vn, "%.*s", (int)(c - name), name);
        snprintf(course, cn, "%s", c + 2);
    } else
        snprintf(venue, vn, "%s", ""), snprintf(course, cn, "%s", name);
}

/* ---- a line's parts ---- */
static void term(lw_line *l, int t)
{
    l->term = t;
    l->word = s_terms[t > LW_NONE && t < LW_TERMS ? t : LW_NONE].word;
    l->caps = s_terms[t > LW_NONE && t < LW_TERMS ? t : LW_NONE].caps;
}
static void set_clock(lw_line *l, int32_t ms, int kind)
{
    if (ms < 0)
        return;
    l->clock_ms = ms, l->kind = kind;
    lw_clock(ms, l->clock, sizeof l->clock);
}
static void count(lw_line *l, int n, int m, int seats)
{
    if (m <= 0)
        return;
    l->n = n, l->m = m, l->seats = seats;
    snprintf(l->count, sizeof l->count, "%d/%d", n, m);
}
static void blank(lw_record *r)
{
    memset(r, 0, sizeof *r);
    term(&r->you, LW_NONE), term(&r->now, LW_NONE);
    r->you.clock_ms = r->now.clock_ms = -1;
    r->act = s_terms[LW_NONE].caps, r->act_word = s_terms[LW_NONE].word;
    r->list_next = s_terms[LW_NEXT_RACE].caps, r->list_racing = s_terms[LW_RACING].caps;
}
static void lap_of(lw_record *r, int lap, int laps)
{
    if (lap <= 0 || laps <= 0)
        return;
    r->lap_n = lap, r->laps = laps;
    if (lap >= laps)
        snprintf(r->lap, sizeof r->lap, "%s", s_terms[LW_FINAL_LAP].caps), snprintf(r->lap_word, sizeof r->lap_word, "%s", s_terms[LW_FINAL_LAP].word);
    else
        snprintf(r->lap, sizeof r->lap, "%s %d/%d", s_terms[LW_LAP].caps, lap, laps),
            snprintf(r->lap_word, sizeof r->lap_word, "%s %d/%d", s_terms[LW_LAP].word, lap, laps);
}
static void race_course(lw_record *r, const char *name)
{
    if (!name || !name[0])
        return;
    char venue[48], course[64];
    lw_course_words(name, venue, sizeof venue, course, sizeof course);
    snprintf(r->course, sizeof r->course, venue[0] ? "%s \xC2\xB7 %s" : "%s%s", venue, course);
}

/* the members of the lobby (the view lists a racer who races the next race too twice, and its race's CPUs without an id) */
static int members(const menu_online_view *v)
{
    int n = 0;
    for (int i = 0; i < v->nplayer; i++) {
        int seen = !v->player[i].id[0];
        for (int j = 0; j < i && !seen; j++)
            seen = !strcmp(v->player[j].id, v->player[i].id);
        n += !seen;
    }
    return n;
}
static int me_racing(const menu_online_view *v)
{
    for (int i = 0; i < v->nplayer; i++)
        if (v->player[i].me && v->player[i].racing)
            return 1;
    return 0;
}
static int figure_kind(int k) { return k == MO_WHEN_ABOUT ? LW_ABOUT : k == MO_WHEN_AT_MOST ? LW_AT_MOST : LW_CLOCK_NONE; }

void lw_own(const menu_online_view *v, int panel, lw_record *r)
{
    blank(r);
    if (!v || !v->in_lobby)
        return;
    if (panel < 0)   /* (no page: the view's own, as menu_online.c vote_panel without the draw's animation) */
        panel = v->choice ? 2 : v->vote && v->nopt > 0 && (v->stage == MO_STARTING || (v->stage == MO_CHOOSING && v->drawn >= 0)) ? 1 : 0;
    const int racing = v->stage == MO_RACING;
    r->theirs = racing && me_racing(v) && !v->can_rejoin;
    /* the course: the drawn card's (with its laps and its flag) from the draw to the race, the running race's while it runs */
    const mo_option *o = v->vote && v->drawn >= 0 && v->drawn < v->nopt ? &v->opt[v->drawn] : 0;
    if (o && !racing && v->stage != MO_GATHERING) {
        snprintf(r->flag, sizeof r->flag, "%s", o->badge);
        if (o->laps > 0)
            snprintf(r->course, sizeof r->course, "%s%s%s \xC2\xB7 %d %s", o->venue, o->venue[0] ? " \xC2\xB7 " : "",
                     o->track, o->laps, o->laps == 1 ? "lap" : "laps");
        else
            snprintf(r->course, sizeof r->course, "%s%s%s", o->venue, o->venue[0] ? " \xC2\xB7 " : "", o->track);
    } else if (racing)
        race_course(r, v->course_name);
    if (racing)
        lap_of(r, v->lap, v->laps);
    /* now: what the lobby does */
    if (racing)
        term(&r->now, r->theirs && v->lap <= 0 ? LW_RACE_STARTING : LW_RACING);
    else if (panel == 2 || v->stage == MO_CHOOSING) {
        term(&r->now, LW_MACHINES);
        if (v->choice)
            set_clock(&r->now, v->choice_ms, LW_COUNTS);
    } else if (panel == 1 || v->stage == MO_STARTING) {
        term(&r->now, LW_COURSE_VOTE);
        if (v->vote && v->drawn < 0)
            set_clock(&r->now, v->vote_ms, LW_COUNTS);
        if (v->voters > 0)
            count(&r->now, v->voted > v->voters ? v->voters : v->voted, v->voters, 0);
    } else {
        term(&r->now, LW_GATHERING);
        if (v->voting_open)
            count(&r->now, v->start_votes, v->voting_minimum > 0 ? v->voting_minimum : 1, 0);
    }
    /* you: the player's next */
    lw_line *y = &r->you;
    if (panel == 2) {
        term(y, LW_MACHINES);
        set_clock(y, v->choice_ms, LW_COUNTS);
        r->soon = v->choice_ms >= 0 && v->choice_ms <= LW_NEAR_MS;
    } else if (panel == 1) {
        term(y, LW_COURSE_VOTE);
        if (v->drawn < 0)
            set_clock(y, v->vote_ms, LW_COUNTS);
        if (v->voters > 0)
            count(y, v->voted > v->voters ? v->voters : v->voted, v->voters, 0);
    } else if (racing && v->can_rejoin) {
        term(y, LW_RACE_LEFT);
        r->act = s_terms[LW_REJOIN].caps, r->act_word = s_terms[LW_REJOIN].word;
    }
    else if (r->theirs && v->lap <= 0)
        term(y, LW_RACE_STARTING);
    else if (v->stage == MO_GATHERING && v->starts_in_ms >= 0) {
        term(y, LW_NEXT_RACE);                       /* (the start's own countdown: a time, not an estimate) */
        set_clock(y, v->starts_in_ms, LW_COUNTS);
    } else if (v->stage == MO_GATHERING && !v->custom && v->voting_minimum > 0 && members(v) < v->voting_minimum) {
        term(y, LW_GATHERING);                       /* too few to start: the seats to fill, no figure */
        count(y, members(v), v->voting_minimum, 1);
    } else if (v->next_ms >= 0 && figure_kind(v->next_kind) != LW_CLOCK_NONE) {
        term(y, LW_NEXT_RACE);                       /* the link's figure: the race's expected end and what follows
                                                      * it ("about"), or the server's clocks ("at most") */
        set_clock(y, v->next_ms, figure_kind(v->next_kind));
    } else if (v->stage == MO_GATHERING) {
        term(y, LW_GATHERING);
        if (v->voting_open)
            count(y, v->start_votes, v->voting_minimum > 0 ? v->voting_minimum : 1, 0);
    } else
        term(y, LW_NEXT_RACE);                       /* (a race or a match without the player, no figure sent) */
}

void lw_listed(const mo_lobby *l, int full, lw_record *r)
{
    blank(r);
    if (!l)
        return;
    if (l->stage == MO_RACING) {
        term(&r->now, LW_RACING);
        lap_of(r, l->lap, l->laps);
        race_course(r, l->course_name);
    } else if (l->stage == MO_CHOOSING) {
        term(&r->now, LW_MACHINES);
        set_clock(&r->now, l->choose_ms, LW_COUNTS);
    } else if (l->stage == MO_STARTING) {
        term(&r->now, LW_COURSE_VOTE);
        set_clock(&r->now, l->vote_ms, LW_COUNTS);
    } else {
        term(&r->now, LW_GATHERING);
        if (l->starts_at > 0)
            count(&r->now, l->players, l->starts_at, 1);
    }
    snprintf(r->flag, sizeof r->flag, "%s", l->badge);
    /* RACE IN: full; the figure where a fact gives it; the seats the start takes */
    const int cap = l->capacity > 0 ? l->capacity : 30;
    if (full || l->players >= cap)
        term(&r->you, LW_FULL);
    else if (l->when_ms >= 0) {
        term(&r->you, LW_NEXT_RACE);
        set_clock(&r->you, l->when_ms, l->when_kind == MO_WHEN_ABOUT ? LW_ABOUT : LW_AT_MOST);
    } else if (l->starts_at > 0) {
        term(&r->you, LW_GATHERING);
        count(&r->you, l->players, l->starts_at, 1);
    }
}

void lw_custom(const mo_custom_lobby *c, lw_record *r)
{
    blank(r);
    if (!c)
        return;
    term(&r->now, c->phase == MO_RACING ? LW_RACING : c->phase == MO_CHOOSING ? LW_MACHINES
                : c->phase == MO_STARTING ? LW_COURSE_VOTE : LW_GATHERING);
}

void lw_player(const menu_online_view *v, const mo_player *p, lw_record *r)
{
    blank(r);
    if (!v || !p)
        return;
    const int d = p->doing != MO_DOING_UNSAID ? p->doing : p->racing ? MO_DOING_RACING : MO_DOING_LOBBY;
    switch (d) {
    case MO_DOING_RACING: {
        term(&r->you, LW_RACING);
        if (p->out)
            snprintf(r->lap_word, sizeof r->lap_word, "%s", s_terms[LW_KO].word);
        else
            lap_of(r, p->lap > 0 ? p->lap : v->lap, v->laps);
        race_course(r, v->course_name);
        break;
    }
    case MO_DOING_WATCHING: term(&r->you, LW_SPECTATING); break;
    case MO_DOING_GARAGE: term(&r->you, LW_IN_THE_GARAGE); break;
    case MO_DOING_MENUS: term(&r->you, LW_IN_THE_MENUS); break;
    case MO_DOING_SOLO: term(&r->you, LW_SOLO_RACE); break;
    case MO_DOING_REPLAYS: term(&r->you, LW_WATCHING_A_REPLAY); break;
    default: term(&r->you, p->next_race && v->stage == MO_RACING ? LW_NEXT_RACE : LW_IN_THE_LOBBY); break;
    }
}
