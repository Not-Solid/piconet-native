/* app_music.c: the player's music (app_music.h; menu/README.md "The music library", "Course music").
 *
 * Course music is the game's own: when a race (or the menu's demo race) asks for its course's music (fn_1_A1DCC), the
 * game is given the chosen theme instead (app_music_race_*, from app-sites rows in fn_1_A1DCC, fn_1_A2210 and
 * fn_1_A24CC), so the game's machinery plays it: the start, the final lap's switch to the theme's second part, the
 * pause, the fades, the results. Only what the music players are handed changes (the file, its level, the theme's
 * final-lap sequence: memory the undo log never holds); every word of the race's memory is written as without it.
 *
 * The engine, once a frame (app_music_frame, from menu.c's music step), plays only the menu's own music on the host:
 *   - the source: in the menu's demo the MUSIC tab's choice (the demo's), "" each course's own (the game's, with its
 *     course music); the title view: none, the game's title music; in a race: none (the game plays its course music);
 *   - a track source plays looped for as long as it is the source; a playlist plays its tracks in turn (shuffled when
 *     Shuffle is on), each through its loop twice (vgmstream's default, the usual way game music is listened to)
 *     and then crossfaded into the next over CROSS_S; Repeat One keeps the track playing. A change of source fades
 *     the old out and the new in over CHANGE_S, but a track heard that the new source plays now goes on where it
 *     is (source_set: the host keeps it, or takes the game's over at its player's place). The source is a word
 *     ("@3"): a course switch that keeps it (the demo's playlist over every course) never restarts or changes what
 *     plays; under each course's own the host takes the game's track over for a course switch and carries it on
 *     when the next course's own is the same track, else crossfades into it (carry_ask);
 *   - every track is read from the disc into host memory on a thread of its own (the frame never waits on the disc:
 *     the picker's read took 1.8-5 ms on the frame), the next of a playlist as soon as one starts;
 *   - what the game would play is left out in the demo by the races' set-ups (sim_demo_music_pick, the picker's way);
 *   - Piconet TV (app_tv.h): its own source over the demo, the shuffle bag "@tv" (below, "Piconet TV's music").
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app_rt.h"
#include "app_alone.h"
#include "app_core.h"
#include "app_disc.h"
#include "app_music.h"
#include "app_paths.h"
#include "app_tv.h"
#include "menu_music.h"
#include "sim_demo.h"
#include "sim_image.h"
#include "sim_inst.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif

#define CROSS_S 4.0          /* a playlist's crossfade from one track into the next */
#define CHANGE_S 1.0         /* a new source, a skip */
#define PREVIEW_S 0.4        /* into and out of a preview */
#define TAKE_S 0.02          /* the game's stream taken over: the deck in at its place and the game's voices out */
#define OWN_CROSS_S 1.0      /* each course's own music: a course switch to another track (or the final lap's switch
                              * under a track carried through one), the track heard out and the game's in over this */
#define LIST_LOOPS 2         /* a looped track in a playlist: its loop played twice, then the next */
#define TV_SRC "@tv"         /* Piconet TV's music between races (below, "Piconet TV's music"): the engine's source word */
#define TV_LOOPS 2           /* ... a track's loop played twice, then the next (a playlist's rule: ADX loop points, so a
                              * track ends where its music ends, never cut mid-phrase) */
#define TV_IN_S 2.0          /* ... the bag's track in after a race (and at the TV's start) */
#define TV_BAG_FILE "tv-music-bag.txt"   /* ... the bag kept in the TV's folder (APP_PATH_PROGRAM) for its restart */
#define BGM_PATHS 0x2D7B8u   /* main.rel .data: the BGM table's paths (97) */
#define BGM_TRACK SIM_BSS(0x6EAC4)       /* sound.c's S_TRACK: the track the game's player started last (255 none) */
#define COURSE_TRACKS SIM_RODATA(0x437C) /* fn_1_A1DCC's course-to-track bytes (46 courses) */
#define CYCLE_TRACKS SIM_RODATA(0x43AC)  /* ... its cycle for a course of none (6) */
#define FINAL_TRACKS SIM_RODATA(0x43B4)  /* fn_1_A2210's: a course's final-lap track (s8) and its sequence (s16 at +2), 4 bytes */
#define COURSES 46                       /* the courses the two tables hold */

/* app_sound.c's decks: 0 and 1 the source's (one playing, the other fading), 2 the preview's */
int app_sound_deck_load(int d, uint8_t *file, uint32_t len, const char *path, int loops);
int app_sound_deck_load_at(int d, uint8_t *file, uint32_t len, const char *path, int loops, uint64_t played, uint32_t rate);
void app_sound_deck_loops(int d, int loops);
void app_sound_deck_fade(int d, float to, double seconds);
void app_sound_deck_hold(int d, int hold);
double app_sound_deck_left(int d);
float app_sound_deck_level(int d);
int app_sound_deck_open(int d);
void app_sound_game_music(float to, double seconds);
double app_sound_deck_played(int d);
float app_sound_game_music_level(void);
extern __thread int app_demo_on;    /* app_direct.c */
extern uint64_t app_frame_number(void);        /* app_main.c */
extern __thread int app_race_background;       /* app_races.c: the running race is one loaded behind the shown one */
extern app_disc app_the_disc;

static app_music_store S;
static int s_open;

/* ---- the BGM table's names (from the game's memory once main.rel is in) ---- */
static struct {
    int ready;
    char name[SIM_DEMO_MUSIC_TRACKS][APP_MUSIC_ID];
    char path[SIM_DEMO_MUSIC_TRACKS][64];
    /* the themes (fn_1_A1DCC's and fn_1_A2210's tables): a course's track, its final-lap part and the sequence that
     * times the switch to it (sent to the sound driver; its callback fn_1_A04AC arms fn_1_A24CC) */
    uint8_t part2[SIM_DEMO_MUSIC_TRACKS];   /* a theme's final-lap track, 255 none */
    int16_t seq[SIM_DEMO_MUSIC_TRACKS];     /* its sequence */
    uint8_t is_part2[SIM_DEMO_MUSIC_TRACKS];
    signed char looped[SIM_DEMO_MUSIC_TRACKS];   /* the file loops (1), not (0), not read yet (-1) */
} B;
static void bgm_names(void)
{
    if (B.ready || !app_r32(SIM_DATA(BGM_PATHS)))
        return;
    for (uint32_t t = 0; t < SIM_DEMO_MUSIC_TRACKS; t++) {
        sim_demo_music_path(t, B.path[t], sizeof B.path[t]);
        const char *base = strrchr(B.path[t], '/');
        snprintf(B.name[t], sizeof B.name[t], "%s", base ? base + 1 : B.path[t]);
        char *dot = strrchr(B.name[t], '.');
        if (dot)
            *dot = 0;
    }
    for (uint32_t t = 0; t < SIM_DEMO_MUSIC_TRACKS; t++)
        B.part2[t] = 255, B.seq[t] = -1, B.looped[t] = -1;
    for (uint32_t c = 0; c < COURSES; c++) {
        const uint8_t t = *app_g(COURSE_TRACKS + c), f = *app_g(FINAL_TRACKS + 4 * c);
        if (t < SIM_DEMO_MUSIC_TRACKS && f < SIM_DEMO_MUSIC_TRACKS) {
            B.part2[t] = f, B.seq[t] = (int16_t)app_r16(FINAL_TRACKS + 4 * c + 2);
            B.is_part2[f] = 1;
        }
    }
    B.ready = 1;
}
int app_music_part2(const char *name)
{
    const int t = app_music_track_index(name);
    return t >= 0 && B.part2[t] < SIM_DEMO_MUSIC_TRACKS ? (int)B.part2[t] : -1;
}
int app_music_is_part2(const char *name)
{
    const int t = app_music_track_index(name);
    return t >= 0 && B.is_part2[t];
}
const char *app_music_track_name(int t) { bgm_names(); return B.ready && t >= 0 && t < (int)SIM_DEMO_MUSIC_TRACKS ? B.name[t] : ""; }
int app_music_track_index(const char *name)
{
    bgm_names();
    for (uint32_t t = 0; B.ready && name && t < SIM_DEMO_MUSIC_TRACKS; t++)
        if (B.name[t][0] && !strcmp(B.name[t], name))
            return (int)t;
    return -1;
}

/* ---- the store ---- */
static void store_put(void)
{
    if (app_settings_put_music(&S) != 0)
        app_say("music: the music settings were not written (no settings file)");
}
void app_music_open(void)
{
    if (s_open)
        return;
    memset(&S, 0, sizeof S);
    app_settings_get_music(&S);
    if (S.next_id < 1)
        S.next_id = 1;
    for (int i = 0; i < APP_MUSIC_LISTS; i++)
        if (S.list[i].id >= S.next_id)
            S.next_id = S.list[i].id + 1;
    s_open = 1;
    /* tests: APP_MUSIC_TEST_COURSE=N:CHOICE[,N:CHOICE...] gives course N that music for this run (not kept), for a run
     * whose launch file reads no settings.json (--config: the online two-program checks) */
    for (const char *tc = getenv("APP_MUSIC_TEST_COURSE"); tc && *tc && strchr(tc, ':');) {
        const unsigned c = (unsigned)atoi(tc);
        const char *w = strchr(tc, ':') + 1, *end = strchr(w, ',');
        if (c < APP_MUSIC_COURSES) {
            snprintf(S.course[c], APP_MUSIC_ID, "%.*s", (int)(end ? end - w : (long)strlen(w)), w);
            app_say("music: the test's course music: course %u races to %s (APP_MUSIC_TEST_COURSE)", c, S.course[c]);
        }
        tc = end ? end + 1 : NULL;
    }
    int lists = 0;
    for (int i = 0; i < APP_MUSIC_LISTS; i++)
        lists += S.list[i].id != 0;
    app_say("music: %d playlists, Shuffle %s, Repeat %s, the demo's music %s", lists, S.shuffle ? "on" : "off",
            S.repeat_one ? "One" : "All", S.demo[0] ? S.demo : "(each course's)");
}
const app_music_store *app_music_get(void)
{
    if (!s_open)
        app_music_open();
    return &S;
}
static app_music_list *list_of(int id)
{
    for (int i = 0; id > 0 && i < APP_MUSIC_LISTS; i++)
        if (S.list[i].id == id)
            return &S.list[i];
    return NULL;
}
const app_music_list *app_music_list_of(int id) { return list_of(id); }
static void name_copy(char *out, const char *name)
{
    snprintf(out, APP_MUSIC_NAME, "%s", name && *name ? name : "Playlist");
    /* cut at a character's start: a UTF-8 sequence the size left unfinished goes */
    size_t n = strlen(out), k = n;
    while (k > 0 && ((unsigned char)out[k - 1] & 0xC0) == 0x80)
        k--;
    if (k > 0 && ((unsigned char)out[k - 1] & 0x80)) {
        const unsigned char lead = (unsigned char)out[k - 1];
        const size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
        if (n - (k - 1) < need)
            out[k - 1] = 0;
    }
}
int app_music_list_new(const char *name)
{
    app_music_list *l = list_of(-1);
    for (int i = 0; !l && i < APP_MUSIC_LISTS; i++)
        if (!S.list[i].id)
            l = &S.list[i];
    if (!l)
        return 0;
    memset(l, 0, sizeof *l);
    l->id = S.next_id++;
    name_copy(l->name, name);
    store_put();
    return l->id;
}
int app_music_list_rename(int id, const char *name)
{
    app_music_list *l = list_of(id);
    if (!l)
        return -1;
    name_copy(l->name, name);
    store_put();
    return 0;
}
static void choice_drop(char *c, const char *word)
{
    if (!strcmp(c, word))
        c[0] = 0;
}
int app_music_list_delete(int id)
{
    app_music_list *l = list_of(id);
    if (!l)
        return -1;
    char word[16];
    snprintf(word, sizeof word, "@%d", id);
    for (int c = 0; c < APP_MUSIC_COURSES; c++)
        choice_drop(S.course[c], word);
    choice_drop(S.demo, word);
    memset(l, 0, sizeof *l);
    store_put();
    return 0;
}
int app_music_list_add(int id, const char *track)
{
    app_music_list *l = list_of(id);
    if (!l || !track || !*track || track[0] == '@' || l->n >= APP_MUSIC_LIST_TRACKS)
        return -1;
    snprintf(l->track[l->n++], APP_MUSIC_ID, "%s", track);
    store_put();
    return 0;
}
int app_music_list_remove(int id, int index)
{
    app_music_list *l = list_of(id);
    if (!l || index < 0 || index >= l->n)
        return -1;
    memmove(l->track[index], l->track[index + 1], (size_t)(l->n - index - 1) * APP_MUSIC_ID);
    l->n--;
    store_put();
    return 0;
}
int app_music_list_move(int id, int from, int to)
{
    app_music_list *l = list_of(id);
    if (!l || from < 0 || from >= l->n || to < 0 || to >= l->n || from == to)
        return -1;
    char t[APP_MUSIC_ID];
    memcpy(t, l->track[from], APP_MUSIC_ID);
    if (from < to)
        memmove(l->track[from], l->track[from + 1], (size_t)(to - from) * APP_MUSIC_ID);
    else
        memmove(l->track[to + 1], l->track[to], (size_t)(from - to) * APP_MUSIC_ID);
    memcpy(l->track[to], t, APP_MUSIC_ID);
    store_put();
    return 0;
}
int app_music_fav(const char *track)
{
    for (int i = 0; track && i < S.fav_n; i++)
        if (!strcmp(S.fav[i], track))
            return 1;
    return 0;
}
int app_music_set_fav(const char *track, int on)
{
    if (!track || !*track || track[0] == '@')
        return -1;
    int at = -1;
    for (int i = 0; i < S.fav_n && at < 0; i++)
        if (!strcmp(S.fav[i], track))
            at = i;
    if (on && at < 0) {
        if (S.fav_n >= APP_MUSIC_LIST_TRACKS)
            return -1;
        snprintf(S.fav[S.fav_n++], APP_MUSIC_ID, "%s", track);
    } else if (!on && at >= 0) {
        memmove(S.fav[at], S.fav[at + 1], (size_t)(S.fav_n - at - 1) * APP_MUSIC_ID);
        S.fav_n--;
    } else
        return 0;
    store_put();
    return 0;
}
void app_music_set_course(uint32_t course, const char *choice)
{
    if (course >= APP_MUSIC_COURSES)
        return;
    snprintf(S.course[course], APP_MUSIC_ID, "%s", choice ? choice : "");
    store_put();
    /* the demo's race on that course with each course's music: the game asks again, so it is heard at once */
    if (app_demo_on && !S.demo[0] && app_arena && *app_g(SIM_R + 6u) == course)
        sim_demo_music_again();
}
const char *app_music_course(uint32_t course) { return course < APP_MUSIC_COURSES ? S.course[course] : ""; }
void app_music_set_demo(const char *choice)
{
    snprintf(S.demo, sizeof S.demo, "%s", choice ? choice : "");
    store_put();
}
const char *app_music_demo(void) { return S.demo; }
void app_music_set_shuffle(int on)
{
    S.shuffle = on != 0;
    store_put();
}
void app_music_set_repeat_one(int on)
{
    S.repeat_one = on != 0;
    store_put();
}

/* ---- the reader: a track's file into host memory on a thread of its own ---- */
enum { JOB_FREE, JOB_READING, JOB_READY, JOB_FAILED };
#define JOBS 4
typedef struct job {
    char name[APP_MUSIC_ID], path[64];
    uint8_t *bytes;
    uint32_t len;
    int state;                  /* (atomic: the reader's thread sets READY or FAILED) */
    double ms;
} job;
static job s_jobs[JOBS];
static double now_ms(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}
/* (on the reader's own thread, or the game's when no thread starts: app_disc_read_here, never the races' I/O hook,
 * which only the game's thread may take: app_races.c app_races_off) */
static void job_run(job *j)
{
    const double t0 = now_ms();
    int ok = 0;
    const int32_t n = app_disc_entry_of(&app_the_disc, j->path);
    if (n >= 0) {
        j->len = app_the_disc.e[n].length;
        j->bytes = (uint8_t *)malloc(j->len);
        ok = j->bytes && app_disc_read_here(&app_the_disc, (uint32_t)n, 0, j->bytes, j->len) == (int64_t)j->len;
    }
    j->ms = now_ms() - t0;
    __atomic_store_n(&j->state, ok ? JOB_READY : JOB_FAILED, __ATOMIC_RELEASE);
}
#ifdef _WIN32
static DWORD WINAPI job_thread(LPVOID j) { job_run((job *)j); return 0; }
#else
static void *job_thread(void *j) { job_run((job *)j); return NULL; }
#endif
static int job_state(int k) { return k < 0 ? JOB_FREE : __atomic_load_n(&s_jobs[k].state, __ATOMIC_ACQUIRE); }
static void job_free(int k)
{
    if (k < 0 || job_state(k) == JOB_READING)   /* (a read under way is let finish; its slot is taken back later) */
        return;
    free(s_jobs[k].bytes);
    memset(&s_jobs[k], 0, sizeof s_jobs[k]);
}
/* a read asked for (the slot), -1 when the name is no track or no slot is free */
static int job_ask(const char *name)
{
    const int t = app_music_track_index(name);
    if (t < 0)
        return -1;
    for (int k = 0; k < JOBS; k++) {
        if (job_state(k) != JOB_FREE)
            continue;
        job *j = &s_jobs[k];
        memset(j, 0, sizeof *j);
        snprintf(j->name, sizeof j->name, "%s", name);
        snprintf(j->path, sizeof j->path, "%s", B.path[t]);
        j->state = JOB_READING;
#ifdef _WIN32
        HANDLE h = CreateThread(NULL, 64 * 1024, job_thread, j, 0, NULL);
        if (!h)
            job_run(j);
        else
            CloseHandle(h);
#else
        pthread_t th;
        if (pthread_create(&th, NULL, job_thread, j) != 0)
            job_run(j);
        else
            pthread_detach(th);
#endif
        return k;
    }
    return -1;
}

/* ---- the engine ---- */
static struct {
    char src[APP_MUSIC_ID];      /* the source now ("" none) */
    char order[APP_MUSIC_LIST_TRACKS][APP_MUSIC_ID];
    int n, pos;                  /* the queue (a playlist's tracks, shuffled when asked; one track: n 1) */
    int deck;                    /* the source's deck playing (0, 1), -1 none */
    char now[APP_MUSIC_ID];
    int start_job;               /* the read whose track starts when ready (-1 none) */
    double start_fade;
    int next_job;                /* the next track of the playlist, read ahead (-1 none) */
    int next_pos;
    int crossing;                /* the next's crossfade has begun */
    int heard;                   /* the host plays the source now (the game's music left out) */
    int keep;                    /* the host keeps its track under each course's own, which plays the same (below) */
    const void *keep_race;       /* (the shown race then: its arena's bias) */
    int take;                    /* the read asked is the game's stream taken over: started where its player is */
    int took;                    /* the game's music voices held silent while its player plays what was taken over */
    const void *took_race;
    char took_name[APP_MUSIC_ID];   /* (the track taken over) */
    int keep_own;                /* (keep) the shown race's own music runs under the kept track, its voices out of the
                                  * mix, the same track (the switch carried, below); 0: the race's music was left out */
    int carry;                   /* the read asked is the game's stream taken over for the course switch coming */
    unsigned carry_seen;         /* the course switch's set-ups seen (s_next_n) */
    int crossed;                 /* a keep ended in a crossfade: the deck's fade is under way already */
    char hkey[96];               /* what the host plays, as a word that changes only when it starts anew (app_music_stream) */
    int picked;                  /* sim_demo_music_pick's track given (-1 none) */
    int tv_res;                  /* Piconet TV's race-end music (tv_results_*): 1 its read asked, 2 on its deck, 3 it
                                  * could not be played (the bag next) */
    uint32_t rng;
    /* the preview */
    char pv[APP_MUSIC_ID];
    int pv_job, pv_on;
} E = {.deck = -1, .start_job = -1, .next_job = -1, .picked = -1, .pv_job = -1};

static void keep_end(const char *why, double cross);
static const void *shown_race(void);
/* the game's music voices held out of the mix while the shown race's player plays `name` (E.took) */
static void took_set(const char *name)
{
    E.took = 1, E.took_race = shown_race();
    snprintf(E.took_name, sizeof E.took_name, "%s", name);
}

static uint32_t rnd(void)
{
    if (!E.rng) {   /* (seeded from the clock's nanoseconds too, and stirred: xorshift's first outputs from seeds a second
                     * apart stay alike: two starts minutes apart drew much the same first order) */
        struct timespec t;
        timespec_get(&t, TIME_UTC);
        E.rng = ((uint32_t)t.tv_sec * 2654435761u ^ (uint32_t)t.tv_nsec * 2246822519u) | 1u;
        for (int i = 0; i < 16; i++)
            E.rng ^= E.rng << 13, E.rng ^= E.rng >> 17, E.rng ^= E.rng << 5;
    }
    E.rng ^= E.rng << 13, E.rng ^= E.rng >> 17, E.rng ^= E.rng << 5;
    return E.rng;
}
/* a list of tracks in a drawn order (Fisher-Yates over rnd: a playlist's Shuffle, the TV's bag) */
static void shuffle_names(char (*o)[APP_MUSIC_ID], int n)
{
    for (int i = n - 1; i > 0; i--) {
        const int k = (int)(rnd() % (uint32_t)(i + 1));
        char t[APP_MUSIC_ID];
        memcpy(t, o[i], APP_MUSIC_ID), memcpy(o[i], o[k], APP_MUSIC_ID), memcpy(o[k], t, APP_MUSIC_ID);
    }
}

/* ---- Piconet TV's music (app_tv.h; handbook/app.md "Piconet TV"; the owner, 2026-12-02: "The game should shuffle
 * through all of the games track music (not lap 2 music though), pilot profile music, and story music. No menu music
 * should play. ... something that eventually plays every track in that list I want but jumps around.") ----
 * While the TV shows no race (its waiting and intermission pages over the unseen demo race) the engine's source is
 * TV_SRC, never the demo's choice: the TV's list is the catalogue's course themes (the classics with them), pilot
 * themes and story tracks (menu_music.c's groups, MM_MENUS never), less the themes' final-lap parts (the game's own
 * table, fn_1_A2210's: app_music_is_part2) and any track the disc lacks. It plays from a shuffle bag: a pass plays
 * every track of the list once in a drawn order (shuffle_names), the next pass a new order whose first is never the
 * track that played last. A track counts as played once it starts on a deck, so one a race cut short is not heard again
 * this pass: the race plays its own music (the game's, as for a player) and after the race and its results the bag goes
 * on with its next track. Each plays its loop TV_LOOPS times and crossfades into the next over CROSS_S (as a playlist's
 * tracks). The pass and its place are written to the TV's folder at each track's start (TV_BAG_FILE) and read at the
 * next start: the planned restart (app_tv.h, every 12 h or 3 GiB) goes on with the same pass. */
static struct {
    char order[APP_MUSIC_LIST_TRACKS][APP_MUSIC_ID];   /* the pass's order */
    int n, next;                 /* its tracks; the next to start (n: the pass is over) */
    int pass;                    /* the passes begun (the file's too) */
    char last[APP_MUSIC_ID];     /* the last started ("" none) */
    int ready;                   /* the file read (once) */
} T;
static int tv_src(void) { return !strcmp(E.src, TV_SRC); }
static int tv_group(int g) { return g == MM_COURSES || g == MM_PILOTS || g == MM_STORY; }
/* the TV's list in the catalogue's order; the count */
static int tv_list(char (*out)[APP_MUSIC_ID])
{
    const menu_music_track *t;
    const int m = menu_music_catalogue(&t);
    int n = 0;
    for (int i = 0; i < m && n < APP_MUSIC_LIST_TRACKS; i++)
        if (tv_group(t[i].group) && app_music_track_index(t[i].file) >= 0 && !app_music_is_part2(t[i].file))
            snprintf(out[n++], APP_MUSIC_ID, "%s", t[i].file);
    return n;
}
static void tv_bag_save(void)
{
    char path[1100], tmp[1120];
    if (app_path_file(APP_PATH_PROGRAM, TV_BAG_FILE, 1, path, sizeof path) != 0)
        return;
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    int ok = f && fprintf(f, "piconet-tv-music 1\npass %d\nnext %d\nlast %s\n", T.pass, T.next, T.last) > 0;
    for (int i = 0; ok && i < T.n; i++)
        ok = fprintf(f, "%s\n", T.order[i]) > 0;
    if (f && fclose(f) != 0)
        ok = 0;
#ifdef _WIN32
    ok = ok && MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING);
#else
    ok = ok && rename(tmp, path) == 0;
#endif
    if (!ok) {
        remove(tmp);
        static int said;
        if (!said++)
            app_say("music: Piconet TV: the bag could not be kept in %s (a restart then begins a new pass)", path);
    }
}
/* the kept bag (TV_BAG_FILE), when it is a pass of this list: every track once, its place in it */
static void tv_bag_load(void)
{
    char path[1100], line[128], list[APP_MUSIC_LIST_TRACKS][APP_MUSIC_ID];
    const int n = tv_list(list);
    const char *why = NULL;
    FILE *f = app_path_file(APP_PATH_PROGRAM, TV_BAG_FILE, 0, path, sizeof path) == 0 ? fopen(path, "rb") : NULL;
    if (!f)
        return;   /* (none yet: the first pass) */
    int pass = 0, next = -1, k = 0;
    char last[APP_MUSIC_ID] = "";
    if (!fgets(line, sizeof line, f) || strncmp(line, "piconet-tv-music 1", 18))
        why = "not a bag of this version";
    else if (!fgets(line, sizeof line, f) || sscanf(line, "pass %d", &pass) != 1 || !fgets(line, sizeof line, f) ||
             sscanf(line, "next %d", &next) != 1 || !fgets(line, sizeof line, f) || strncmp(line, "last ", 5))
        why = "its head is cut";
    else {
        snprintf(last, sizeof last, "%.*s", (int)strcspn(line + 5, "\r\n"), line + 5);
        while (!why && fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            int in = 0;
            for (int i = 0; i < n && !in; i++)
                in = !strcmp(list[i], line);
            for (int i = 0; i < k && in; i++)
                in = strcmp(T.order[i], line) != 0;
            if (!in || k >= n)
                why = "a track not in the list, or twice";
            else
                snprintf(T.order[k++], APP_MUSIC_ID, "%s", line);
        }
        if (!why && (k != n || next < 0 || next > n))
            why = "not the whole list";
    }
    fclose(f);
    if (why) {
        app_say("music: Piconet TV: the kept bag %s is not used (%s): a new pass", path, why);
        T.n = 0;
        return;
    }
    T.n = n, T.next = next, T.pass = pass;
    snprintf(T.last, sizeof T.last, "%s", last);
    app_say("music: Piconet TV: the kept bag goes on: pass %d, %d of its %d tracks played (the last %s)", T.pass, T.next,
            T.n, T.last[0] ? T.last : "none");
}
/* a new pass: the list in a drawn order, its first not the track played last */
static void tv_new_pass(void)
{
    T.n = tv_list(T.order);
    shuffle_names(T.order, T.n);
    if (T.n > 1 && !strcmp(T.order[0], T.last))
        memcpy(T.order[0], T.order[T.n - 1], APP_MUSIC_ID), memcpy(T.order[T.n - 1], T.last, APP_MUSIC_ID);
    T.next = 0, T.pass++;
    int g[MM_GROUPS] = {0};
    for (int i = 0; i < T.n; i++) {
        const menu_music_track *t = menu_music_find(T.order[i]);
        g[t ? t->group : MM_MENUS]++;
    }
    app_say("music: Piconet TV: pass %d of the bag: %d tracks (%d course themes, %d pilot themes, %d story tracks, %d of "
            "the menus), its first %s (the last played %s)", T.pass, T.n, g[MM_COURSES], g[MM_PILOTS], g[MM_STORY], g[MM_MENUS],
            T.n ? T.order[0] : "none", T.last[0] ? T.last : "none");
    for (int i = 0; i < T.n; i += 10) {   /* (the order, ten a line) */
        char l[10 * APP_MUSIC_ID + 16];
        size_t k = 0;
        for (int j = i; j < T.n && j < i + 10; j++)
            k += (size_t)snprintf(l + k, sizeof l - k, "%s%s", j > i ? " " : "", T.order[j]);
        app_say("music: Piconet TV: pass %d's order %d-%d: %s", T.pass, i + 1, i + 10 < T.n ? i + 10 : T.n, l);
    }
}
/* the engine's queue from the bag: its pass, at its next track (a new pass when this one is over) */
static void tv_queue(void)
{
    if (!T.ready)
        tv_bag_load(), T.ready = 1;
    if (T.next >= T.n)
        tv_new_pass();
    memcpy(E.order, T.order, (size_t)T.n * APP_MUSIC_ID);
    E.n = T.n, E.pos = T.next;
}
/* a track of the bag started on a deck: played, the bag's place kept */
static void tv_started(void)
{
    T.next = E.pos + 1;
    snprintf(T.last, sizeof T.last, "%s", E.now);
    const menu_music_track *t = menu_music_find(E.now);
    app_say("music: Piconet TV: %s (%s, %s) is track %d of %d of pass %d", E.now, t ? t->name : "?",
            t ? menu_music_group_name(t->group) : "?", T.next, T.n, T.pass);
    tv_bag_save();
}
const char *app_music_tv_track(const char **kind)
{
    /* (the race's own end music carried on is the race's: no title of the bag's, tv_results_*) */
    const menu_music_track *t = tv_src() && E.heard && E.deck >= 0 && !E.pv_on && !E.tv_res ? menu_music_find(E.now) : NULL;
    if (kind)
        *kind = !t ? "" : t->group == MM_COURSES ? "course" : t->group == MM_PILOTS ? "pilot" : "story";
    return t ? t->name : "";
}
const char *app_music_host_track(void) { return E.heard && E.deck >= 0 && !E.pv_on ? E.now : ""; }

static void queue_build(void)
{
    E.n = 0, E.pos = 0;
    if (tv_src()) {   /* Piconet TV's bag (above): its own order, kept over a race */
        tv_queue();
        return;
    }
    if (!strcmp(E.src, "@all")) {   /* All tracks: the catalogue as one playlist (menu_music.c) */
        const menu_music_track *t;
        const int n = menu_music_catalogue(&t);
        for (int i = 0; i < n && E.n < APP_MUSIC_LIST_TRACKS; i++)
            if (app_music_track_index(t[i].file) >= 0)
                snprintf(E.order[E.n++], APP_MUSIC_ID, "%s", t[i].file);
    } else if (!strcmp(E.src, "@fav")) {   /* the favourites as one playlist */
        for (int i = 0; i < S.fav_n; i++)
            if (app_music_track_index(S.fav[i]) >= 0)
                memcpy(E.order[E.n++], S.fav[i], APP_MUSIC_ID);
    } else if (E.src[0] == '@') {
        const app_music_list *l = list_of(atoi(E.src + 1));
        for (int i = 0; l && i < l->n; i++)
            if (app_music_track_index(l->track[i]) >= 0)
                memcpy(E.order[E.n++], l->track[i], APP_MUSIC_ID);
    } else if (E.src[0] && app_music_track_index(E.src) >= 0)
        memcpy(E.order[E.n++], E.src, APP_MUSIC_ID);
    if (E.src[0] == '@' && S.shuffle)
        shuffle_names(E.order, E.n);
}
static int is_list(void) { return E.src[0] == '@' && E.n > 0; }
/* (the TV's bag: its own number, never Repeat One) */
static int loops_now(void) { return !is_list() ? 0 : tv_src() ? TV_LOOPS : S.repeat_one ? 0 : LIST_LOOPS; }

static void stop_source(double fade)
{
    for (int d = 0; d < 2; d++)
        app_sound_deck_fade(d, 0, fade);
    E.deck = -1, E.now[0] = 0, E.crossing = 0, E.take = 0, E.carry = 0, E.hkey[0] = 0, E.tv_res = 0;
    job_free(E.start_job), E.start_job = -1;
    job_free(E.next_job), E.next_job = -1;
}
/* the read job's track onto the free deck, faded in over `fade` while the one playing fades out; from its start, or
 * `played` samples at `rate` in (the game's stream taken over, -1 none) */
static void start_on_deck(int k, double fade, int64_t played, uint32_t rate)
{
    job *j = &s_jobs[k];
    const int d = E.deck == 0 ? 1 : 0;
    if (!(played >= 0 ? app_sound_deck_load_at(d, j->bytes, j->len, j->path, loops_now(), (uint64_t)played, rate)
                      : app_sound_deck_load(d, j->bytes, j->len, j->path, loops_now()))) {
        app_say("music: %s could not be played", j->path);
        free(j->bytes);
    }
    j->bytes = NULL;
    app_say("music: %s on deck %d (read in %.1f ms on the reader's thread), %s%s", j->name, d, j->ms,
            !is_list() ? "" : tv_src() ? "the TV's bag's " : "the playlist's ",
            !is_list() ? "looped" : tv_src() || !S.repeat_one ? "track" : "track, Repeat One");
    if (E.deck >= 0)
        app_sound_deck_fade(E.deck, 0, fade);
    app_sound_deck_fade(d, E.pv_on ? 0.0f : 1.0f, fade);
    E.deck = d, E.crossing = 0;
    memcpy(E.now, j->name, APP_MUSIC_ID);
    if (played < 0)
        snprintf(E.hkey, sizeof E.hkey, "%s", j->name);   /* (a stream taken over keeps the game's word) */
    job_free(k);
    if (tv_src())
        tv_started();
    /* the next of a playlist read ahead */
    if (is_list() && E.n > 1) {
        job_free(E.next_job);
        E.next_pos = (E.pos + 1) % E.n;
        E.next_job = job_ask(E.order[E.next_pos]);
    }
}
static void ask_start(int pos, double fade)
{
    if (!E.n)
        return;
    E.pos = ((pos % E.n) + E.n) % E.n;
    job_free(E.start_job);
    if (E.next_job >= 0 && E.next_pos == E.pos && !strcmp(s_jobs[E.next_job].name, E.order[E.pos]))
        E.start_job = E.next_job, E.next_job = -1;
    else
        E.start_job = job_ask(E.order[E.pos]);
    E.start_fade = fade;
}

void app_music_skip(int dir)
{
    if (E.keep) {   /* the course's own music's track kept: Skip is the game's request again (its playlist's next) */
        if (E.keep_own) {   /* (the race's own music runs under it: asked again, its voices out until its player stopped) */
            took_set(E.now);
            sim_demo_music_again();
        }
        keep_end("Skip", 0);
        return;
    }
    if (!is_list()) {   /* the demo's course music from a playlist: the game's request again, for its next track */
        const uint32_t course = B.ready ? *app_g(SIM_R + 6u) : 256;
        if (app_demo_on && !S.demo[0] && course < APP_MUSIC_COURSES && S.course[course][0] == '@')
            sim_demo_music_again();
        return;
    }
    if (E.pos + dir >= E.n && S.shuffle && dir > 0)
        queue_build(), E.pos = -1;
    ask_start(E.pos + (dir < 0 ? -1 : 1), CHANGE_S);
}

void app_music_preview(const char *track)
{
    if (!track || !*track) {
        if (E.pv_on || E.pv_job >= 0)
            app_say("music: the preview of %s ends: what played comes back", E.pv);
        job_free(E.pv_job), E.pv_job = -1;
        if (E.pv_on) {
            app_sound_deck_fade(2, 0, PREVIEW_S);
            app_sound_deck_hold(0, 0), app_sound_deck_hold(1, 0);
            if (E.deck >= 0 && E.heard)
                app_sound_deck_fade(E.deck, 1, PREVIEW_S);
        }
        E.pv_on = 0, E.pv[0] = 0;
        return;
    }
    if (!strcmp(track, E.pv))
        return;
    snprintf(E.pv, sizeof E.pv, "%s", track);
    job_free(E.pv_job);
    E.pv_job = job_ask(track);
}

static void preview_frame(void)
{
    if (E.pv_job < 0 || job_state(E.pv_job) == JOB_READING)
        return;
    job *j = &s_jobs[E.pv_job];
    if (job_state(E.pv_job) == JOB_READY) {
        if (app_sound_deck_load(2, j->bytes, j->len, j->path, 0)) {
            app_sound_deck_fade(2, 1, PREVIEW_S);
            for (int d = 0; d < 2; d++)
                app_sound_deck_fade(d, 0, PREVIEW_S), app_sound_deck_hold(d, 1);   /* (kept where they are) */
            E.pv_on = 1;
            app_say("music: the preview of %s (read in %.1f ms on the reader's thread)", j->name, j->ms);
        } else
            free(j->bytes);
        j->bytes = NULL;
    }
    job_free(E.pv_job), E.pv_job = -1;
}

static const char *game_now(void);
static int game_player_state(void);
static int race_track_ok(const char *name);
static const void *shown_race(void) { return app_arena->bias; }
/* the track the course's own music plays now on the shown race (fn_1_A1DCC's, through the course's choice) is `name`:
 * the course's own track, the theme chosen for it, or one its playlist may give a race */
static int own_plays(const char *name)
{
    const int t = app_music_track_index(name);
    const uint32_t c = *app_g(SIM_R + 6u);
    if (t < 0 || c >= COURSES || *app_g(COURSE_TRACKS + c) >= SIM_DEMO_MUSIC_TRACKS)   /* (a course of none: the cycle) */
        return 0;
    const char *w = app_music_course(c);
    if (!w[0])
        return *app_g(COURSE_TRACKS + c) == t;
    if (w[0] != '@')
        return app_music_track_index(w) == t;
    if (race_track_ok(name) < 0)
        return 0;
    if (!strcmp(w, "@all"))
        return menu_music_find(name) != NULL;
    if (!strcmp(w, "@fav"))
        return app_music_fav(name);
    const app_music_list *l = list_of(atoi(w + 1));
    for (int i = 0; l && i < l->n; i++)
        if (!strcmp(l->track[i], name))
            return 1;
    return 0;
}
/* the queue's first track is `name` (Shuffle: any track may come first, so the one heard does when it is in it) */
static int queue_starts_with(const char *name)
{
    if (tv_src())
        return 0;   /* (the TV's bag keeps its order: what played before it is never carried into it) */
    for (int i = 0; name[0] && i < E.n; i++)
        if (!strcmp(E.order[i], name)) {
            if (i && is_list() && S.shuffle)
                memcpy(E.order[i], E.order[0], APP_MUSIC_ID), memcpy(E.order[0], name, APP_MUSIC_ID);
            return !strcmp(E.order[0], name);
        }
    return 0;
}
/* the kept track given back to the game's own music; `cross` > 0: the deck out and the game's music voices in over it
 * (a crossfade: the race's own music has run under it since its start), else as at any change to the game's own */
static void keep_end(const char *why, double cross)
{
    if (!E.keep)
        return;
    E.keep = 0, E.keep_own = 0;
    if (cross > 0) {
        if (E.deck >= 0 && !E.pv_on)
            app_sound_deck_fade(E.deck, 0, cross);
        app_sound_game_music(E.pv_on ? 0.0f : 1.0f, cross);
        E.crossed = 1;
    }
    if (cross > 0)
        app_say("music: %s is the course's own music's no more (%s): crossfaded into the game's own, %s, over %.2f s", E.now,
                why, game_now()[0] ? game_now() : "none yet", cross);
    else
        app_say("music: %s is the course's own music's no more (%s): the game's own music", E.now, why);
}

/* ---- Piconet TV's race-end music (the owner's 12-02 words: at a race's end the picture is the stream's results page at
 * once, "the music can play"): a watched race hands back the frame its race ends by its mode's rule (net_lobby.cpp
 * TvEnd: no result screen is drawn; only such an end: a race left or lost hands the bag back at once,
 * app_lobby_tv_ended), and the game's player has just started the race's end music there (the
 * results' "goal", which the game starts at that frame). The bag does not cut it: the host reads that track and plays
 * it on a deck from the sample the game's player is at (sim_demo_music_time, as any take-over: the game's music voices
 * out over TAKE_S as the deck comes in, no gap), once to its file's end (deck loops 1: its loop body once, never
 * again), whatever the game's picture shows (the demo race loads behind the way back: the deck needs no frame of the
 * race). At its end the bag's next track comes in over TV_IN_S, read ahead; a race taken meanwhile stops it as it
 * stops the bag. Its title is the race's, not the bag's: the state file's `music` names none while it plays. ---- */
static int tv_results_ask(const char *name)
{
    const int k = job_ask(name);
    if (k < 0)
        return 0;
    E.start_job = k, E.start_fade = TAKE_S, E.tv_res = 1;
    app_say("music: Piconet TV: the race's end music, %s, goes on where the game's player is (once to its end), then the "
            "bag's next track", name);
    return 1;
}
static void tv_results_start(int k)
{
    job *j = &s_jobs[k];
    uint32_t rate = 0;
    const int64_t n = !strcmp(game_now(), j->name) && game_player_state() >= 1 && game_player_state() <= 4
                          ? sim_demo_music_time(&rate) : -1;
    const int d = E.deck == 0 ? 1 : 0;
    if (!(n >= 0 ? app_sound_deck_load_at(d, j->bytes, j->len, j->path, 1, (uint64_t)n, rate)
                 : app_sound_deck_load(d, j->bytes, j->len, j->path, 1))) {
        app_say("music: %s could not be played: the bag at once", j->path);
        free(j->bytes);
        j->bytes = NULL;
        job_free(k);
        E.tv_res = 3;   /* (the bag at once: app_music_frame, after this read's turn) */
        return;
    }
    j->bytes = NULL;
    app_sound_deck_fade(d, E.pv_on ? 0.0f : 1.0f, TAKE_S);
    app_sound_game_music(0.0f, TAKE_S);
    took_set(j->name);
    E.deck = d, E.crossing = 0, E.tv_res = 2;
    memcpy(E.now, j->name, APP_MUSIC_ID);
    snprintf(E.hkey, sizeof E.hkey, "end:%s", j->name);
    app_say("music: Piconet TV: the race's end music %s on deck %d from %.2f s (the game's player's place), %.1f s left "
            "of it", j->name, d, n >= 0 && rate ? (double)n / rate : 0.0, app_sound_deck_left(d));
    job_free(k);
    job_free(E.next_job);   /* (the bag's next read ahead: it comes in at the end) */
    E.next_pos = E.pos, E.next_job = job_ask(E.order[E.pos]);
}

/* The source the engine plays: a change stops what played and starts the new one's first track, but for the track
 * heard (the owner, 2026-11-19: "Setting the music to "Each course's own" restarts the music if it's the same
 * theme/playing the same track"). When the track the new source plays now is the one heard, it goes on where it is:
 *   - the host's, under another source of the host's: its deck plays on, the new source's queue from it;
 *   - the host's, under each course's own: the host keeps it (looped, as the game's would be) until the shown race
 *     changes (the next course's cut, its title, a race), the course's music changes or Skip; then the game's
 *     own request plays as at any change to each course's own. The game's player only starts a track from its
 *     beginning, so the host keeps it; the demo race's set-up meanwhile leaves its music out as under a host source;
 *   - the game's (each course's own), under a source of the host's: the host takes it over where the game's player
 *     is (sim_demo_music_time, the game's ADXT_GetTime): the deck in at that sample, the game's music voices out of
 *     the mix over TAKE_S (presentation: the race's memory is not touched), then the game's player is faded out
 *     and stopped by sim_demo_music_switch as at any change to a host's source.
 * `menu`: the menu's pages over the demo (the title view and a race have the game's own music) */
static void source_set(const char *src, int menu)
{
    if (!strcmp(src, E.src))
        return;
    const int had = E.deck >= 0;
    const int host = menu && E.heard && E.deck >= 0 && E.now[0] && !app_race_background;
    const int game = menu && !E.heard && !app_race_background && sim_demo_music_on() == SIM_DEMO_MUSIC_COURSE;
    char g[APP_MUSIC_ID];
    snprintf(g, sizeof g, "%s", game ? game_now() : "");
    snprintf(E.src, sizeof E.src, "%s", src);
    queue_build();
    if (E.keep_own)   /* (the race's own music ran under the kept track: its voices stay out until its player stops) */
        took_set(E.now);
    E.keep = 0, E.keep_own = 0, E.carry = 0;
    if (host && (!E.src[0] ? own_plays(E.now) : queue_starts_with(E.now))) {
        job_free(E.start_job), E.start_job = -1;
        job_free(E.next_job), E.next_job = -1;
        E.pos = 0;
        if (!E.src[0]) {
            E.keep = 1, E.keep_race = shown_race();
            app_sound_deck_loops(E.deck, 0);
            app_say("music: the source is now the game's own: %s goes on, the course's own music is the same track "
                    "(the host keeps it until the course changes)", E.now);
        } else {
            app_sound_deck_loops(E.deck, loops_now());
            if (is_list() && E.n > 1)
                E.next_pos = 1, E.next_job = job_ask(E.order[1]);
            app_say("music: the source is now %s (%d tracks): %s goes on, its first track", E.src, E.n, E.now);
        }
        return;
    }
    /* (Piconet TV: a watched race handed back at its end: the music the game's player started for the race's end goes
     * on first, tv_results_*) */
    int app_lobby_tv_ended(void);   /* (net_lobby.h: a race ended in the game, not one left or lost) */
    const int tv_end = tv_src() && app_tv_on() && app_alone() == 3 && !had && !E.heard && app_lobby_tv_ended() &&
                       game_player_state() >= 1 && game_player_state() <= 4 && game_now()[0];
    char end_track[APP_MUSIC_ID];
    snprintf(end_track, sizeof end_track, "%s", tv_end ? game_now() : "");
    stop_source(CHANGE_S);
    if (tv_end && tv_results_ask(end_track))
        return;
    if (E.n && S.shuffle && is_list() && !tv_src())
        E.pos = 0;
    if (E.n && game && g[0] && queue_starts_with(g))
        E.take = 1;
    if (E.n)
        ask_start(E.pos, tv_src() ? TV_IN_S : had ? CHANGE_S : PREVIEW_S);
    app_say("music: the source is now %s (%d tracks)%s%s%s", E.src[0] ? E.src : "the game's own", E.n,
            E.take ? ": the game's player plays its first track, " : "", E.take ? g : "", E.take ? ", taken over where it is" : "");
}

/* A real race runs alone (app_alone.h), at its first frame as the shown race: the menu's music ends here, not at the
 * menu's next frame: a preview heard (which kept the game's own music down), the source and its reads. The decks'
 * fall is app_sound.c's (app_sound_host_music_end, after this). 0 with nothing open */
void app_music_race_alone(void)
{
    if (!s_open)
        return;
    app_music_preview(NULL);
    if (E.keep)
        keep_end("a race starts", 0), stop_source(CHANGE_S);
    source_set("", 0);
    E.took = 0;
    app_sound_game_music(1.0f, PREVIEW_S);
}
/* the engine's reads still out (a real race has none) */
int app_music_reads_out(void)
{
    int n = 0;
    for (int k = 0; k < (int)(sizeof s_jobs / sizeof s_jobs[0]); k++)
        n += job_state(k) == JOB_READING;
    return n;
}

static const char *game_now(void);
const char *app_music_now(void) { return E.pv_on ? E.pv : E.heard ? E.now : game_now(); }
const char *app_music_source(void) { return E.src; }
const char *app_music_stream(void)
{
    static char k[96];
    if (E.pv_on)
        return E.pv;
    if (E.heard)
        return E.hkey;
    const char *g = game_now();
    if (!g[0])
        return "";
    snprintf(k, sizeof k, "own:%u:%s", B.ready ? *app_g(SIM_R + 6u) : 0u, g);
    return k;
}

/* the game's music player's ADXT state (its handle +1: 1 to 4 a track under way), 0 no player */
static int game_player_state(void)
{
    const uint32_t hs = app_r32(SIM_BSS(0x6EAD0));
    const uint32_t h = hs >= 0x80000000u && hs < 0x81800000u ? app_r32(hs) : 0;
    return h >= 0x80000000u && h < 0x81800000u ? *app_g(h + 1u) : 0;
}
/* the read of the track the game's player plays: onto a deck where that player is, in over TAKE_S as the game's music
 * voices go out of the mix; from its start when the player no longer plays it */
static void take_over(int k)
{
    uint32_t rate = 0;
    const int64_t n = sim_demo_music_on() == SIM_DEMO_MUSIC_COURSE && !strcmp(game_now(), s_jobs[k].name) ? sim_demo_music_time(&rate) : -1;
    char name[APP_MUSIC_ID];
    snprintf(name, sizeof name, "%s", s_jobs[k].name);
    if (n < 0 && E.carry) {   /* (a switch's take: nothing to carry, the game's own music as without it) */
        app_say("music: the game's player no longer plays %s: nothing taken over for the course switch", name);
        job_free(k);
        E.carry = 0;
        return;
    }
    if (n < 0) {
        app_say("music: the game's player no longer plays %s: the host's from its start", name);
        start_on_deck(k, CHANGE_S, -1, 0);
        return;
    }
    snprintf(E.hkey, sizeof E.hkey, "%s", app_music_stream());   /* (the game's stream's word: the same stream) */
    start_on_deck(k, TAKE_S, n, rate);
    app_sound_game_music(0.0f, TAKE_S);
    took_set(name);
    E.heard = 1;
    if (E.carry) {   /* the course switch coming: the host keeps it, the race's own music on under it (app_music_frame) */
        E.carry = 0;
        E.keep = 1, E.keep_own = 1, E.keep_race = shown_race();
        app_say("music: %s taken over from the game's player at %.3f s (%lld samples at %u Hz) for the course switch: the "
                "host carries it through the cut when the next course's own music is the same track, else crossfades",
                name, rate ? (double)n / rate : 0.0, (long long)n, rate);
        return;
    }
    app_say("music: %s taken over from the game's player at %.3f s (%lld samples at %u Hz): the host plays the source, "
            "the demo's races leave theirs out", name, rate ? (double)n / rate : 0.0, (long long)n, rate);
}

/* tests: APP_MUSIC_TEST_DEMO=FRAME=CHOICE[,FRAME=CHOICE...] gives the demo that music at that program frame, as the
 * MUSIC tab's choice does (menu_picker.c take_music: app_music_set_demo); "600=" each course's own */
static void test_demo(void)
{
    static const char *at;
    static int read;
    if (!read++)
        at = getenv("APP_MUSIC_TEST_DEMO");
    while (at && *at) {
        const unsigned long long f = strtoull(at, NULL, 10);
        const char *eq = strchr(at, '=');
        if (!eq || app_frame_number() < f)
            return;
        const char *end = strchr(eq + 1, ',');
        char w[APP_MUSIC_ID];
        snprintf(w, sizeof w, "%.*s", (int)(end ? end - eq - 1 : (long)strlen(eq + 1)), eq + 1);
        at = end ? end + 1 : NULL;
        app_say("music: test: frame %llu: the demo's music is now %s (APP_MUSIC_TEST_DEMO)", (unsigned long long)app_frame_number(),
                w[0] ? w : "each course's own");
        app_music_set_demo(w);
    }
}

/* The course switch under each course's own music (the owner, 2026-11-20: "If the music is 'each course's own' and I
 * change the track, then the music restarts even if it's the same track when I change course"; "The music abruptly
 * changing I think also makes the point in which the track changes more obvious, so what about a quick crossfade?").
 * The switch's cut is a plain one (the scene load's void): the old race is freed with its player, and the new race's
 * player, started at its set-up behind, opens its track from the beginning after the cut (a race behind runs no
 * stream). So the host plays the switch's part, the race's memory as without it:
 *   - once the next course's race is set up behind (app_music_demo_setup, s_next_n), the track the shown race's player
 *     plays is read and taken over where that player is (take_over, as at a change of source: ADXT_GetTime read only,
 *     the deck in and the game's music voices out over TAKE_S), and kept (E.keep, E.keep_own: the race's own music
 *     runs on under it, out of the mix);
 *   - the next race's set-up keeps its music in (sim_demo_music_pick -1 under each course's own: its own track, its
 *     final-lap part loaded and its sequence sent, as without the host);
 *   - at the cut: the new race's player plays the same track: the host's goes on, never restarted; another track: the
 *     host's out and the game's in over OWN_CROSS_S (the game's from its start, as it would be);
 *   - after the cut the host keeps the track until the race's own music changes: the final lap's switch (player 1 let
 *     go, the theme's part 2 from its start) or a new choice, crossfaded the same way; the next switch again.
 * The final lap's switch then comes at the new race's own moment of its own stream (its sequence's), which is not the
 * place the host's track is at: the crossfade covers it. */
static unsigned s_next_n;          /* the course switch races' set-ups behind the shown race (a race's own thread writes) */
static const void *s_next_race;    /* the last one's arena */
static void carry_ask(int menu)
{
    const unsigned n = __atomic_load_n(&s_next_n, __ATOMIC_ACQUIRE);
    if (app_race_background || n == E.carry_seen)
        return;
    if (__atomic_load_n(&s_next_race, __ATOMIC_ACQUIRE) == shown_race()) {   /* (shown already) */
        E.carry_seen = n;
        return;
    }
    if (!menu || E.src[0] || E.heard || E.keep || E.take || E.start_job >= 0 || E.pv_on || E.pv_job >= 0 ||
        sim_demo_music_on() != SIM_DEMO_MUSIC_COURSE || game_player_state() < 3 || game_player_state() > 4)
        return;   /* (not each course's own, or nothing of the game's playing yet: asked again next frame) */
    const char *g = game_now();
    if (!g[0])
        return;
    E.carry_seen = n;
    if ((E.start_job = job_ask(g)) < 0)
        return;
    E.take = 1, E.carry = 1, E.start_fade = TAKE_S;
    app_say("music: the course switch's next race is set up behind: %s, the game's, read to be taken over where its "
            "player is", g);
}

void app_music_frame(int title)
{
    if (!s_open)
        app_music_open();
    bgm_names();
    if (!B.ready)
        return;
    if (!app_race_background)
        test_demo();
    const uint8_t game_track = *app_g(BGM_TRACK);
    /* the source: the MUSIC tab's choice under the menu's pages ("" each course's own: the game plays it, its request
     * substituted by the course's music); none on the title view and in a race, where the game plays its own */
    /* (the demo's too once a race of the menu's hands back with the demo's next race loading behind its fade,
     * app_direct.c: that race's set-up takes its turn here as a demo's, and the fading race's frames after it must not
     * take the source back) */
    int app_direct_back_coming(void);
    /* (Piconet TV: from a watched race's hand-back on, app_alone.h's way back (3), its next demo race is set up behind
     * with the bag as its source, so that race's set-up leaves its own music out as at the TV's start; before, the
     * shown race's frames took the source back to the game's own between the set-up's turn here and its rules, and the
     * demo race started its course's music, heard for a moment at the cut) */
    const int demo = app_demo_on || app_direct_back_coming() || (app_tv_on() && app_alone() == 3);
    const int menu = demo && !title;
    /* (Piconet TV: its bag over the demo race, never the demo's choice; app_tv.h) */
    const char *menu_src = app_tv_on() ? TV_SRC : S.demo;
    if (E.keep && !menu) {
        if (E.keep_own)   /* (the race's own music, under it: its voices out until the game's own fade has stopped it) */
            took_set(E.now);
        keep_end(title ? "the title's view" : "the demo is gone", 0);
    } else if (E.keep && !app_race_background && shown_race() != E.keep_race) {
        /* the course switch's cut: the new race's own music (its set-up's, under each course's own) is the same track:
         * carried on where it is, the race's own music under it; else crossfaded into it */
        if (!strcmp(game_now(), E.now)) {
            E.keep_race = shown_race(), E.keep_own = 1;
            app_say("music: %s goes on through the course switch: course %u's own music is the same track (the host "
                    "keeps it, the race's own music under it until it changes)", E.now, (unsigned)*app_g(SIM_R + 6u));
        } else
            keep_end("the next course is shown", OWN_CROSS_S);
    } else if (E.keep && !app_race_background && (E.deck < 0 || app_sound_deck_left(E.deck) == 0 ||
                                                  (E.keep_own ? strcmp(game_now(), E.now) != 0 : !own_plays(E.now))))
        /* (the race's own music changed under it: the final lap's switch to the theme's second part, or a new choice) */
        keep_end(E.keep_own ? "the race's own music changed: the final lap's switch, or a new choice" : "the course's music changed",
                 E.keep_own ? OWN_CROSS_S : 0);
    /* (held until the game's player has stopped the stream taken over, or plays another: sim_demo_music_switch fades it
     * out, the title's starts on it) */
    if (E.took && !app_race_background && (shown_race() != E.took_race || game_player_state() < 1 || game_player_state() > 4 ||
                                           strcmp(game_now(), E.took_name) != 0))
        E.took = 0;
    source_set(menu ? menu_src : "", menu);
    carry_ask(menu);
    const int heard = (E.n > 0 && !E.take) || E.keep;
    /* heard or not: the decks' level */
    if (heard != E.heard) {
        E.heard = heard;
        if (E.deck >= 0 && !E.pv_on && !E.crossed)
            app_sound_deck_fade(E.deck, heard ? 1.0f : 0.0f, CHANGE_S);
        app_say("music: %s (the game's track %u%s%s)", heard ? "the host plays the source: the demo's races leave theirs out" : "the game's own music",
                game_track, game_track < SIM_DEMO_MUSIC_TRACKS ? ", " : "", game_track < SIM_DEMO_MUSIC_TRACKS ? B.name[game_track] : "");
    }
    if (!app_race_background)
        E.crossed = 0;
    /* (a keep: the race's own music, when it runs under the kept track, out of the mix; Piconet TV's bag: the demo's
     * own music never under it, whatever its set-up started (the way back from a race sets the next demo race up
     * before the bag is its source again)) */
    app_sound_game_music(E.pv_on || E.took || E.keep || (tv_src() && E.heard && E.tv_res != 1) ? 0.0f : 1.0f, PREVIEW_S);
    /* the demo's races: their music left out while the host plays (the picker's way); the title's view keeps its own.
     * But for each course's own: a kept track over the race's own music leaves it in (it runs under it), and so does a
     * course switch's race set up behind (app_music_demo_setup), so its own music can be carried on or crossed into */
    const int own_runs = !E.src[0] && (E.keep_own || app_race_background);
    const int pick = demo && heard && !own_runs ? (E.picked >= 0 ? E.picked : app_music_track_index(E.keep ? E.now : E.order[E.pos])) : -1;
    if (pick != E.picked)
        E.picked = pick;
    sim_demo_music_pick(pick);
    /* a read come in: start it (a stream taken over: on the shown race's frame, where its player is) */
    if (E.start_job >= 0 && job_state(E.start_job) != JOB_READING && !(E.take && app_race_background)) {
        if (job_state(E.start_job) == JOB_READY && E.tv_res == 1)
            tv_results_start(E.start_job);
        else if (E.tv_res == 1)
            app_say("music: %s could not be read: the bag at once", s_jobs[E.start_job].path), job_free(E.start_job),
                E.tv_res = 3;
        else if (job_state(E.start_job) == JOB_READY && E.take)
            take_over(E.start_job);
        else if (job_state(E.start_job) == JOB_READY)
            start_on_deck(E.start_job, E.start_fade, -1, 0);
        else
            app_say("music: %s could not be read", s_jobs[E.start_job].path), job_free(E.start_job);
        E.start_job = -1, E.take = 0, E.carry = 0;
        if (E.tv_res == 3)   /* (the race-end music could not be played: the bag at once) */
            E.tv_res = 0, ask_start(E.pos, TV_IN_S);
        if (!E.heard && E.deck >= 0)
            app_sound_deck_fade(E.deck, 0, 0);
    }
    /* Piconet TV's race-end music played out: the bag's next track in (read ahead) */
    if (E.tv_res == 2 && E.deck >= 0 && E.start_job < 0) {
        const double left = app_sound_deck_left(E.deck);
        if (left >= 0 && left <= 0.02) {
            app_say("music: Piconet TV: the race's end music %s has played out (%.1f s heard on the host's deck): the bag's "
                    "next track in over %.0f s", E.now, app_sound_deck_played(E.deck), TV_IN_S);
            E.tv_res = 0;
            ask_start(E.pos, TV_IN_S);
        }
    }
    /* a playlist's track near its end: the next crossfades in (read ahead when this one started) */
    else if (is_list() && E.deck >= 0 && E.start_job < 0 && !E.crossing && !E.tv_res) {
        double left = app_sound_deck_left(E.deck), cross = CROSS_S;
        const double cut = tv_src() ? app_tv_music_test_seconds() : 0;
        if (cut > 0) {   /* (a test's TV: each track cut to that many seconds, its crossfade a quarter of them) */
            const double rest = cut - app_sound_deck_played(E.deck);
            left = rest < 0 ? 0 : left < 0 || rest < left ? rest : left;
            cross = cut / 4 < CROSS_S ? cut / 4 : CROSS_S;
        }
        if (left >= 0 && left <= cross) {
            E.crossing = 1;
            int next = E.pos + 1;
            if (next >= E.n && (S.shuffle || tv_src())) {   /* round again: a new order, its first not the one just heard
                                                              * (the TV's bag: its next pass, tv_queue) */
                char was[APP_MUSIC_ID];
                memcpy(was, E.now, APP_MUSIC_ID);
                queue_build();
                if (E.n > 1 && !strcmp(E.order[0], was))
                    memcpy(E.order[0], E.order[E.n - 1], APP_MUSIC_ID), memcpy(E.order[E.n - 1], was, APP_MUSIC_ID);
                job_free(E.next_job), E.next_job = -1;
                next = 0;
            }
            ask_start(next, left > 0.5 ? left : 0.5);
        }
    }
    preview_frame();
}

/* The demo's race about to be set up (app_direct.c, each title request of the demo: the program's first race, a course
 * switch's, the demo again after a race of the menu's): the engine's turn now, before the set-up, for the view the
 * menu asks (sim_demo_music_wanted: the title's first with Skip title screen off, else the pages'). Its rules installer
 * (sim_demo_rules) then finds the host's track given (sim_demo_music_pick) and leaves the course's music out, and the
 * track is read while the course loads: it is on its deck at the menu's first frame.
 * Before, the engine ran from the menu's frames only, and the first of them comes after the first set-up (the menu
 * starts at the race's gate): the set-up knew no pick and started the course's music, which the menu's first frame
 * faded out again under the picked track (the owner, 2026-11-16: "it starts playing the course's music for a brief
 * period then goes to the track I had set"). The same after a race of the menu's: the demo's switch came back on
 * after that frame's music step. Only with the menu (--menu): no other run has an engine to play the track. */
extern const char *app_menu_fonts;   /* app_menu.c */
void app_music_demo_setup(void)
{
    if (!app_menu_fonts)
        return;
    if (!app_race_background)   /* (the game's own course switch, no race beside: the next race in this one's place) */
        keep_end("the demo's next race is set up in its place", 0);
    else {   /* (a course switch's race behind the shown one: carry_ask's) */
        __atomic_store_n(&s_next_race, (const void *)shown_race(), __ATOMIC_RELEASE);
        __atomic_add_fetch(&s_next_n, 1, __ATOMIC_ACQ_REL);
    }
    app_music_frame(sim_demo_music_wanted() == SIM_DEMO_MUSIC_TITLE);
}

/* ---- APP_MUSIC_LOG=1 (a test's): what starts to sound, as it starts ----
 * Once a game frame, in every race's frame (app_direct.c's mode hook): the game's two ADX players (sound.c's handles,
 * .bss 0x6EAD0: player 0 the music's, 1 the final lap's) as they start and stop (the ADXT state byte at +1: 1 to 4
 * a track under way), and the host's players (the engine's decks, the Garage's Feather) as they are first heard and
 * fall silent. It reads; nothing of a race or of the players is written. */
float app_sound_garage_level(void);            /* app_sound.c: Feather's share heard now */
/* Once a second of the shown race (60 frames): where the music heard is in its track, the host's deck playing and the
 * game's music player each (their seconds played, the loops counted: app_sound_deck_played, sim_demo_music_time), the
 * player's state and the track word; the one heard (the louder: a deck's level, the game's music voices' level in the
 * mix) against the line before: "a jump" when its place moved by other than the second gone by (a restart: back to
 * its start), "a stall" when it did not move. Reads only. */
static void log_progress(void)
{
    static uint64_t last_f;
    static double last_at = -1;
    static char last_name[APP_MUSIC_ID];
    const uint64_t f = app_frame_number();
    if (last_f && f < last_f + 60)
        return;
    const double gone = last_f ? (double)(f - last_f) / 59.94 : 0;
    last_f = f;
    const int st = game_player_state();
    const uint8_t t = *app_g(BGM_TRACK);
    uint32_t rate = 0;
    const int64_t n = sim_demo_music_time(&rate);
    const double g_at = n >= 0 && rate ? (double)n / rate : -1, d_at = app_sound_deck_played(E.deck);
    const float d_lv = E.deck >= 0 ? app_sound_deck_level(E.deck) : 0, g_lv = app_sound_game_music_level();
    const int g_on = st >= 1 && st <= 4 && sim_demo_music_on() != -1;
    const char *g_name = game_now();
    /* the one heard */
    const int host = d_at >= 0 && d_lv > 0 && (!g_on || d_lv >= g_lv);
    const char *name = host ? E.now : g_on ? g_name : "";
    const double at = host ? d_at : g_on ? g_at : -1;
    char what[48] = "";
    if (last_at >= 0 && at >= 0 && !strcmp(name, last_name)) {
        const double moved = at - last_at;
        if (moved > -0.05 && moved < 0.05 && gone > 0.5)
            snprintf(what, sizeof what, ": a stall (%.2f s in %.2f s)", moved, gone);
        else if (moved < gone - 0.25 || moved > gone + 0.25)
            snprintf(what, sizeof what, ": a jump of %+.2f s (%.2f s in %.2f s)", moved - gone, moved, gone);
    } else if (last_at >= 0 && at >= 0 && name[0] && last_name[0])
        snprintf(what, sizeof what, ": another track");
    app_say("music: log: frame %llu: heard %s%s at %.2f s%s; deck %d %s at %.2f s, level %.2f; the game's player 0 %s "
            "(state %d, given %d), track word %u %s at %.2f s, its music voices at %.2f",
            (unsigned long long)f, host ? "the host's deck: " : g_on ? "the game's player: " : "none", name, at, what,
            E.deck, E.deck >= 0 ? E.now : "-", d_at, d_lv, g_on ? "playing" : "silent", st, sim_demo_music_on(), t,
            t < SIM_DEMO_MUSIC_TRACKS && B.ready ? B.name[t] : "-", g_at, g_lv);
    last_at = at;
    snprintf(last_name, sizeof last_name, "%s", name);
}
void app_music_log_frame(void)
{
    static int on = -1;
    static int s_log_host[4];                  /* the decks and Feather heard (the process's) */
    static SIM_INST int s_log_game[2];         /* this race's players playing */
    if (on < 0)
        on = getenv("APP_MUSIC_LOG") != NULL;
    if (!on)
        return;
    const char *race = app_race_background ? "a race loaded behind" : "the shown race";
    const uint32_t hs = app_r32(SIM_BSS(0x6EAD0));
    for (uint32_t k = 0; k < 2 && hs >= 0x80000000u && hs < 0x81800000u; k++) {
        const uint32_t h = app_r32(hs + 4u * k);
        const int st = h >= 0x80000000u && h < 0x81800000u ? *app_g(h + 1u) : 0, playing = st >= 1 && st <= 4;
        if (playing == s_log_game[k])
            continue;
        s_log_game[k] = playing;
        /* (the track word is the last the game's own start wrote, fn_1_A1DCC's or fn_1_A2210's: a track started by
         * fn_1_A1588 alone, the title's, leaves it; the menu's own line names that one) */
        static const char *const word[5] = {"", "reading its header", "ready", "playing", "its last block decoded"};
        const uint8_t t = *app_g(BGM_TRACK);
        if (playing)
            app_say("music: log: frame %llu: the game's music player %u starts (%s; %s; the game's track word %u%s%s)",
                    (unsigned long long)app_frame_number(), k, race, word[st], t, t < SIM_DEMO_MUSIC_TRACKS && B.ready ? " " : "",
                    t < SIM_DEMO_MUSIC_TRACKS && B.ready ? B.name[t] : "");
        else
            app_say("music: log: frame %llu: the game's music player %u stops (%s; state %d)",
                    (unsigned long long)app_frame_number(), k, race, st);
    }
    if (!app_race_background)
        log_progress();
    for (int d = 0; d < 4; d++) {
        const int heard = (d < 3 ? app_sound_deck_level(d) : app_sound_garage_level()) > 0;
        if (heard == s_log_host[d])
            continue;
        s_log_host[d] = heard;
        app_say("music: log: frame %llu: the host's %s%s %s%s%s", (unsigned long long)app_frame_number(),
                d < 2 ? "music deck " : d == 2 ? "preview deck" : "Feather", d < 2 ? (d ? "1" : "0") : "",
                heard ? "is heard" : "is silent", heard && d < 2 && d == E.deck ? ": " : "", heard && d < 2 && d == E.deck ? E.now : "");
    }
}

/* ---- course music: the game's own music request, substituted (menu/README.md "Course music") ----
 *
 * GX plays a course's music in three places (main.rel sound.c):
 *   fn_1_A1DCC(course)  the race's set-up: the course's track (.rodata 0x437C) on the music player (ADX player 0), at
 *                       its level in the BGM table (.data 0x2D93C);
 *   fn_1_A2210(course)  the start: the final-lap part (.rodata 0x43B4, +0) loaded on player 1 and paused, and the
 *                       sound driver's sequence 0xA8000000 | seq (+2) sent, whose callback (fn_1_A04AC) arms the switch;
 *   fn_1_A24CC()        each frame: once the leader is on the final lap and the switch is armed, player 0 is stopped
 *                       and player 1 let go.
 * A theme is a track with its final-lap part and that sequence (every course of a theme has the same two). The rows
 * hand the players the chosen theme's files, levels and sequence; the words the race's memory keeps (the track word
 * S_TRACK, the volume targets, the flags) are the course's own, as without course music: the race's memory is the
 * same whatever plays, and the undo log and the checksums never see a choice (players in one online race may each
 * hear their own). Only the players (in the sound heap) and the driver's queue (main.dol's) differ, which no step
 * reads and no rollback puts back.
 * A course's music is chosen at its race's request (app_music_race_begin, fn_1_A1DCC): a track gives its theme; a
 * playlist gives one of its tracks a race (in its order, or with Shuffle any but the one before), the tracks that are
 * a theme's final-lap part left out (they come with their theme) and those that do not loop (the title's). A theme
 * with no final-lap part (the classics, the story's, a pilot's theme from a playlist) plays on through the final lap.
 * On a course whose own music has no final-lap part (the story's chapters) the game arms no switch: a theme plays its
 * first part throughout, as GX's own music does there. */
typedef struct race_music {
    int set;                     /* a choice substitutes this course's music */
    int said;                    /* the switch's line logged (the theme's sequence arms it again every few seconds) */
    uint8_t own1, own2, c1, c2;  /* the course's own tracks and the chosen theme's (255 none) */
    int16_t own_seq, c_seq;
} race_music;
static race_music s_race[256];
static _Thread_local int s_race_cur = -1;   /* the course whose request fn_1_A1DCC's player is starting (per race
                                             * thread: the course switch's race starts its music on its own) */
static int s_race_lock;   /* s_race's entries: a course switch's race writes one on its own thread while the menu reads
                           * the shown race's (handbook/app.md "Race threads") */
static void race_lock(void)
{
    while (__atomic_exchange_n(&s_race_lock, 1, __ATOMIC_ACQUIRE))
        __builtin_ia32_pause();
}
static void race_unlock(void) { __atomic_store_n(&s_race_lock, 0, __ATOMIC_RELEASE); }
static struct {
    char word[APP_MUSIC_ID];
    int next, last;
} s_pl[8];
static uint32_t s_rng;

static int track_loops(int t)
{
    if (B.looped[t] < 0) {   /* the ADX header's loop flag (version 3: +0x18), read once */
        uint8_t h[0x20] = {0};
        const int32_t n = app_disc_entry_of(&app_the_disc, B.path[t]);
        B.looped[t] = n >= 0 && app_disc_read(&app_the_disc, (uint32_t)n, 0, h, sizeof h) == (int64_t)sizeof h
                          ? (h[0x18] | h[0x19] | h[0x1A] | h[0x1B]) != 0 : 0;
    }
    return B.looped[t];
}
static int race_track_ok(const char *name)
{
    const int t = app_music_track_index(name);
    return t >= 0 && !B.is_part2[t] && track_loops(t) ? t : -1;
}
/* the playlist's track for one race, -1 none */
static int race_from_list(const char *word)
{
    int cand[APP_MUSIC_LIST_TRACKS], n = 0;
    if (!strcmp(word, "@all")) {
        const menu_music_track *t;
        const int m = menu_music_catalogue(&t);
        for (int i = 0; i < m && n < APP_MUSIC_LIST_TRACKS; i++)
            if ((cand[n] = race_track_ok(t[i].file)) >= 0)
                n++;
    } else if (!strcmp(word, "@fav")) {
        for (int i = 0; i < S.fav_n; i++)
            if ((cand[n] = race_track_ok(S.fav[i])) >= 0)
                n++;
    } else {
        const app_music_list *l = list_of(atoi(word + 1));
        for (int i = 0; l && i < l->n; i++)
            if ((cand[n] = race_track_ok(l->track[i])) >= 0)
                n++;
    }
    if (!n)
        return -1;
    int k = 0;
    for (; k < 7 && s_pl[k].word[0] && strcmp(s_pl[k].word, word); k++)
        ;
    if (strcmp(s_pl[k].word, word))
        snprintf(s_pl[k].word, sizeof s_pl[k].word, "%s", word), s_pl[k].next = 0, s_pl[k].last = -1;
    int t;
    if (S.shuffle) {
        if (!s_rng)
            s_rng = (uint32_t)time(NULL) * 2246822519u | 1u;
        do {
            s_rng ^= s_rng << 13, s_rng ^= s_rng >> 17, s_rng ^= s_rng << 5;
            t = cand[s_rng % (uint32_t)n];
        } while (n > 1 && t == s_pl[k].last);
    } else
        t = cand[s_pl[k].next++ % n];
    s_pl[k].last = t;
    return t;
}

static void race_begin(uint32_t course);
void app_music_race_begin(uint32_t course)
{
    race_lock();
    race_begin(course);
    race_unlock();
}
static void race_begin(uint32_t course)
{
    if (!s_open)
        app_music_open();
    bgm_names();
    s_race_cur = -1;
    if (!B.ready || course > 255)
        return;
    race_music *r = &s_race[course];
    memset(r, 0, sizeof *r);
    r->own1 = r->own2 = r->c1 = r->c2 = 255, r->own_seq = r->c_seq = -1;
    if (course < COURSES) {
        r->own1 = *app_g(COURSE_TRACKS + course), r->own2 = *app_g(FINAL_TRACKS + 4 * course);
        r->own_seq = (int16_t)app_r16(FINAL_TRACKS + 4 * course + 2);
    }
    s_race_cur = (int)course;
    const char *w = app_music_course(course);
    if (!w[0] || r->own1 >= SIM_DEMO_MUSIC_TRACKS)   /* (a course of none: the game's cycle, as ever) */
        return;
    const int t = w[0] == '@' ? race_from_list(w) : app_music_track_index(w);
    if (t < 0) {
        app_say("music: course %u: %s has no track to race to: the game's own music", course, w);
        return;
    }
    r->set = 1, r->c1 = (uint8_t)t, r->c2 = B.part2[t], r->c_seq = B.seq[t];
    app_say("music: course %u races to %s%s%s (asked for %s; the game's own %s, %s)", course, B.name[t],
            r->c2 < SIM_DEMO_MUSIC_TRACKS ? ", its final lap " : ", one part", r->c2 < SIM_DEMO_MUSIC_TRACKS ? B.name[r->c2] : "", w,
            B.name[r->own1], r->own2 < SIM_DEMO_MUSIC_TRACKS ? B.name[r->own2] : "no final-lap part");
}
int app_music_race_part1(int own)
{
    const race_music *r = s_race_cur >= 0 ? &s_race[s_race_cur] : NULL;
    return r && r->set && own == r->own1 ? r->c1 : own;
}
int app_music_race_part2(uint32_t course, int own)
{
    const race_music *r = course < 256 ? &s_race[course] : NULL;
    return r && r->set && own == r->own2 ? r->c2 : own;
}
int app_music_race_seq(uint32_t course, int own)
{
    const race_music *r = course < 256 ? &s_race[course] : NULL;
    return r && r->set && r->c2 < SIM_DEMO_MUSIC_TRACKS ? r->c_seq : own;
}
int app_music_race_switch(uint32_t course)
{
    race_music *r = course < 256 ? &s_race[course] : NULL;
    const int on = !(r && r->set && r->c2 >= SIM_DEMO_MUSIC_TRACKS);
    if (r && !r->said++)
        app_say("music: course %u: the final lap's switch%s", course,
                !r->set ? "" : on ? " to the chosen theme's final-lap part" : " left out: the chosen theme has one part, it plays on");
    return on;
}
/* The file one of the game's two ADX players (sound.c's handles, .bss 0x6EAD0: 0 the music's, 1 the final lap's) has
 * open, as its index in the BGM table (-1 none): ADXT_StartFname (fn_8004D18C) copies the name it is handed into the
 * handle's own room (the pointer at +0xAC, kept at +0xB0) as the player opens it, so it is the stream itself, the
 * course music's substitution included (the rows hand the player the chosen theme's file). `heard`: the player is
 * under way (its state at +1, 1 to 4) and not paused (+0x72): player 1 holds the final-lap part paused from the start
 * (fn_1_A2210) until the switch (fn_1_A24CC: player 0 stopped, player 1 let go). Reads only. */
static int game_player_file(uint32_t k, int heard)
{
    const uint32_t hs = app_r32(SIM_BSS(0x6EAD0));
    const uint32_t h = hs >= 0x80000000u && hs < 0x81800000u ? app_r32(hs + 4u * k) : 0;
    if (!(h >= 0x80000000u && h < 0x81800000u))
        return -1;
    const int st = *app_g(h + 1u);
    if (!(st >= 1 && st <= 4) || (heard && *app_g(h + 0x72u)))
        return -1;
    const uint32_t at = app_r32(h + 0xB0u);
    char f[64];
    size_t i = 0;
    for (; at >= 0x80000000u && at + i < 0x81800000u && i + 1 < sizeof f; i++)
        if (!(f[i] = (char)*app_g(at + (uint32_t)i)))
            break;
    f[i] = 0;
    for (uint32_t t = 0; f[0] && i + 1 < sizeof f && t < SIM_DEMO_MUSIC_TRACKS; t++)
        if (!strcmp(B.path[t], f))
            return (int)t;
    return -1;
}
/* what the game's music player plays, by its name: the stream the game's player has open (game_player_file: player 0
 * while it plays, which is part 1 through the race's start and laps, then player 1 once the final lap's switch let it
 * go); with neither under way (a race between its music's starts), the track word, through the course's substitution */
static const char *game_now(void)
{
    if (!B.ready)
        return "";
    int p = game_player_file(0, 0);
    if (p < 0)
        p = game_player_file(1, 1);
    if (p >= 0)
        return B.name[p];
    const uint8_t t = *app_g(BGM_TRACK);
    const uint32_t course = *app_g(SIM_R + 6u);
    if (t >= SIM_DEMO_MUSIC_TRACKS)
        return "";
    race_music rc = {0};
    const race_music *r = NULL;
    if (course < 256) {
        race_lock();
        rc = s_race[course], r = &rc;
        race_unlock();
    }
    /* fn_1_A2210 sets the word to the final-lap part while part 1 plays on, until the switch clears its flag (.bss
     * 0x6F23C bit 0x20): until then the word's part 1 is what plays, with or without a choice */
    const int before_switch = (app_r32(SIM_BSS(0x6F23C)) & 0x20u) != 0;
    if (r && r->set && t == r->own1)
        return B.name[r->c1];
    if (r && r->set && t == r->own2)
        return B.name[r->c2 < SIM_DEMO_MUSIC_TRACKS && !before_switch ? r->c2 : r->c1];
    if (course < COURSES && B.is_part2[t] && before_switch && t == *app_g(FINAL_TRACKS + 4 * course) &&
        *app_g(COURSE_TRACKS + course) < SIM_DEMO_MUSIC_TRACKS)
        return B.name[*app_g(COURSE_TRACKS + course)];
    return B.name[t];
}
