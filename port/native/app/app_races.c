/* app_races.c: two races at once on the game thread (app_races.h; README.md, "Two races at once").
 *
 * A race is an arena (its window, its bias), the race's host state (sim_inst.h: the section's bytes, kept here while
 * the race does not run) and a context on its own sim stack. The shown race is the one the program booted; a background
 * race is booted from the disc into a second arena when the shown demo race ends (app_races_want_next), from the host
 * state the first boot started from (app_races_template) and the data window main() left (app_direct.c). It runs in
 * the shown race's spare time: in the shown race's field wait (app_races_frame) it is resumed and runs until its own
 * field wait, or until the slice is used while its host work (disc reads, the boot's hash and decoding: app_disc_work)
 * runs on the I/O thread (app_races_off). It waits at
 * its first title request until the next course is wanted, sets it up as the demo's course switch does, loads it, and
 * waits at its gate. The cut (app_races_cut) hands Aurora the new main memory in the stream, then the background race
 * goes on as the shown one and frees the old. The menu's presentation memory needs no handing: it is one block shared
 * by every arena (sim_arena.h SIM_ARENA_PRES).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#else
#include <pthread.h>
#endif

#include "app_boot.h"
#include "app_core.h"
#include "app_disc.h"
#include "app_races.h"
#include "app_sceneload.h"
#include "app_rt.h"
#include "app_seam.h"
#include "app_shuffle.h"
#include "gfx.h"
#include "sim_image.h"
#include "sim_inst.h"
#include "sim_os.h"

__thread int app_race_background;   /* (per thread: a view on a runner of its own is a background race there, DESIGN.md piece B) */
int app_races_background(void) { return app_race_background; }   /* (for the menu's weak reference: menu_emblem.c) */
int app_races_cut_due;
int (*app_races_show_start)(void);
int (*app_races_show_kept)(void);
void (*app_races_show_cut)(void);
void (*app_races_show_cancel)(void);
void (*app_races_leaving)(void);
static int s_showing;   /* the switch to the loaded race: 0 not yet, 1 the menu plays it, 2 a plain cut */
/* The live fade (README.md, "The live fade"): the coming race waits at its gate, warm at once (Aurora prepares every pipeline up
 * front, behind the start's preparing screen: render1-vk79 removed the hidden warm-up frame it no longer sent); then the cut, and the
 * outgoing race goes on racing behind it, a field a frame, drawn as layer 1 from its own camera and laid over the new
 * race at a falling amount, heard falling too, and ended once it has faded (FADE_S). APP_LIVE_FADE=0: the cut and the
 * kept still, the way before. */
enum { FADE_NONE, FADE_WARM, FADE_LIVE };
#define WARM_CAP_S 3.0        /* (a lobby race's gate: how long its warm-up was waited for, app_races_gate_warm) */
#define FADE_S 0.8
#define FADE_STOP 0.06f       /* under this amount the outgoing race is no longer drawn (its last picture laid) */
#define FADE_HALF 0.5f        /* under this amount it is drawn at half the picture's resolution */
/* What the background race is for: the demo's next course (the menu's switch), or the track shuffle's next lap
 * (app_shuffle.h): a race of the menu's whose course changes at the line, faded over SHUFFLE_FADE_S, its race waiting
 * past its own start line (app_races_hold_line) and warmed as soon as it waits there */
/* ... or a race of the menu's (Solo, Practice, a race of the lobby, a replay: FOR_RACE, "A race of the menu's behind the
 * demo" below) */
/* ... or the demo's next race after a race of the menu's (FOR_BACK, "The way back" below) */
enum { FOR_DEMO, FOR_SHUFFLE, FOR_RACE, FOR_BACK };
#define SHUFFLE_FADE_S 0.3
static int s_for = FOR_DEMO;
static uint32_t s_for_course;
static double s_fade_s = FADE_S;   /* the fade under way's length */
static int s_warm_done;            /* the coming race is warm (warm_begin: at once, every pipeline prepared up front) */
static int s_fade, s_old = -1, s_live = -1;
static double s_fade_t0;
static float s_fade_amount = -1;   /* the outgoing race's amount this frame (-1 no fade) */
static uint32_t s_old_shadows = ~0u;
static int s_kept_scale = 1;       /* the scale of the picture in the menu's key (the kept still: 1) */
double app_races_slice_s;

enum { R_NONE, R_BOOTING, R_TITLE, R_LOADING, R_READY, R_SHOWN, R_DYING, R_SERVICE, R_FADING };
static const char *const PHASE[] = {"none", "booting", "at its title request", "loading", "ready", "shown", "dying",
                                    "serving", "fading out"};
typedef struct race {
    sim_arena arena;
    sim_ctx ctx;
    uint8_t *state;      /* its host state while it does not run */
    int phase;
    double t0;           /* when it was made (the host's clock) */
    double cpu;          /* its slices' time */
    double longest;      /* its longest slice */
    uint32_t slices, over;   /* its slices, and those over 8 ms past their budget */
    uint32_t fields;     /* its fields */
    uint16_t id;         /* never reused in the process: 1 the first race, then 2, 3, ... (log lines: "race #4") */
    uint16_t epoch;      /* moved on at each reset of its memory in place (app_inst_new_epoch) */
    struct rthread *rt;  /* the race thread it lives on ("Race threads" below), 0: a coroutine of the thread that booted it */
} race;
/* the instances' slots: the races' (the shown one and the next course's), then the Garage's (README-instances.md, "The
 * Garage object" and "N objects"). The slot is where an instance lives; what it is, its kind (app_inst_kind) */
/* ... then the views' (app_races.h APP_VIEWS: an instance each, drawn as a tile) */
enum { RACE_SLOTS = 2, GARAGE = RACE_SLOTS, VIEW0, SLOTS = VIEW0 + APP_VIEWS };
static race s_r[SLOTS] = {{.phase = R_SHOWN, .id = 1}};
static uint16_t s_ids = 1;   /* the last id given */
/* the game's thread (the one that installs app_disc_work's hook; the shown race's): only it may hand host work to the I/O
 * thread or give the thread back (app_races_off), by its own identity, not by a global's state (app_races_template) */
static __thread int t_game_thread;
static __thread int s_run;   /* the slot this thread runs (a runner: its view's, DESIGN.md piece B) */
static int s_shown, s_bg = -1;
static uint8_t *s_template;
static size_t s_size;
static int s_on = -1;
static int s_want;            /* the next course is wanted: the background race goes on from its title request */
static int s_dropped;         /* a race from the menu: none from now until it hands back */
static __thread double s_slice_end;
static __thread double s_io_wait_s;   /* the slice's wait for the I/O thread (APP_RACES_LOG's slice line) */
static int s_old_first;   /* the outgoing race's first fields after a live cut: until one of its frames is whole (live_frame) */
static int s_gjob;            /* a Garage job (app_garage_post): 1 posted, 2 under way, 0 none */
/* A real race runs alone (app_alone.h, app_races_alone): from its ask until the demo is shown again the Garage's
 * instance does nothing: a job of its still out is held where it stands (no slice of a race's frame is its), and a
 * request to it is counted (none is wanted: the menu is off) */
static int s_alone;
static unsigned s_alone_calls;
static int s_job_owner = -1;  /* whose host work the I/O thread took last (a slot) */
static int s_closing;         /* freed races' arenas still to close (Aurora has not decoded past them) */
static int s_gate;            /* a race of the lobby at its gate behind the demo (app_races_gate_wait): 1 it waits, 2 its go came */
static int s_gate_said;       /* ... and it said ready to the relay (app_races_gate_warm): the world change runs from here */
static unsigned s_cuts;
static int s_dying = -1;          /* the old race after its cut, freed at the next frame (its arena once Aurora has decoded past it) */
static int s_dying_live;   /* the dying race faded live: Aurora kept its copies at its keys (gfx_layer_drop) */
static __thread const char *s_where = "";   /* where the background race gave the thread back last */
/* the views (app_races.h, "Views"): each one's phase and what the menu wants of it; its fields' times (the game thread's
 * cost of a view: its step and its drawing, the drawing's own apart) */
enum { VIEW_TIMES = 1024 };
static struct view {
    int phase;                 /* APP_VIEW_* */
    int visible, scale, every; /* the menu's this frame (app_races_view_show) */
    uint64_t sent_frame;       /* its layer's frame count at its last send (a frame is sent once) */
    uint32_t flags;            /* GFX_LAYER_STILL or 0 */
    int leave;                 /* 1 asked (ended at its next field's end), 2 its core ended: freed at the next frame */
    int entered;               /* its core's race entered (app_direct.c view_enter) */
    int shadows;               /* its machines' shadow pictures asked again at its next field's end (it became visible) */
    const char *why;
    double t0, boot_ms;
    double commit0, ws0;       /* the process's memory (MiB) before its boot: the line at its first frame */
    uint32_t fields, drawn;
    float field_ms[VIEW_TIMES], draw_ms[VIEW_TIMES];
    uint32_t times;            /* fields timed (ring) */
    double field_sum, draw_sum, draw_t0, draw_now;
    int visible_run, every_run; /* on a runner: the menu's words as they were when its field was asked (runner_go) */
    struct runner *rn;               /* its runner (DESIGN.md piece B), or 0: a coroutine of the game's thread */
    uint32_t not_asked;        /* shown frames its runner was still in its field (no field asked) */
    int asked, racing_at_go;   /* a field of it asked and not yet counted; it raced when asked */
    uint64_t frames_at_go;     /* its layer's whole frames when its field was asked */
    double go_t0;              /* its runner's go's start (a live lobby race's catch-up: fields one after another) */
    uint32_t catch_up_fields;  /* fields run at once after another in a go (a live lobby race's catch-up) */
    int hurry;                 /* (app_races_view_hurry) on to its live picture as fast as it can, unseen */
    int went;                  /* its live lobby race had its relay's go (app_races_view_went) */
    int extra;                 /* a second field in this go (a live lobby race fallen behind live) */
    uint64_t asked_frame;      /* the shown frame its last field was asked in (view_field_ask) */
    uint32_t behind_fields;    /* such second fields */
    int game_phase;            /* (atomic) its game's race phase word (SIM_PHASE) at its last field's end, its runner's */
} s_v[APP_VIEWS];
static int view_of(int slot) { return slot >= VIEW0 && slot < VIEW0 + APP_VIEWS ? slot - VIEW0 : -1; }
static int view_layer(int slot) { return gfx_view_layers_on() ? GFX_VIEW_LAYER + view_of(slot) : 0; }

extern __thread uint8_t *ppc_mem_bias;
extern app_disc app_the_disc;
extern __thread uint8_t *app_aram;                  /* app_sound.c */
void app_game_main(void *unused);          /* app_main.c */
app_boot_info *app_boot_of(void);          /* app_main.c */
const uint8_t *app_direct_demo_window(void);   /* app_direct.c */
void app_races_free_state(void);           /* below: the host's buffers of the race whose state is loaded */
static void free_dying(void);
static int job_done(void);                 /* below: the I/O thread has no job out */

/* the process's resident memory in MiB (the log's: the old race is freed) */
static double resident_mib(void)
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS c;
    memset(&c, 0, sizeof c);
    return K32GetProcessMemoryInfo(GetCurrentProcess(), &c, sizeof c) ? (double)c.PagefileUsage / 1048576.0 : -1;
#else
    long pages = 0, rss = 0;
    FILE *f = fopen("/proc/self/statm", "r");
    if (f) {
        if (fscanf(f, "%ld %ld", &pages, &rss) != 2)
            rss = -1;
        fclose(f);
    }
    return (double)rss * 4096.0 / 1048576.0;
#endif
}

static double now_s(void)
{
#ifdef _WIN32
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
#endif
}



static void frame_layers(void);
/* the game's thread (the one that installs app_disc_work's hook): only it may hand host work to the I/O thread or give
 * the thread back (app_races_off), by its own identity, not by a global's state: app_race_background says which race
 * the GAME's thread runs, and another thread reaching the hook (a detached reader of its own) while a background race's
 * slice runs would take the one job slot and run give_back's copy and context switch on the wrong thread */
void app_races_template(void)
{
    t_game_thread = 1;
    app_disc_off = app_races_off;
    gfx_set_frame_layers(frame_layers);
    extern __thread int app_direct_done;
    if (!sim_inst_check() || !sim_inst_holds(&app_direct_done) || !sim_inst_holds(&app_aram)) {
        app_say("races: the race's host state is not where the linker should have put it: one race at a time");
        return;
    }
    s_size = sim_inst_size();
    s_template = (uint8_t *)malloc(s_size);
    if (s_template)
        sim_inst_save(s_template);
    s_r[0].phase = R_SHOWN;
    s_r[0].state = (uint8_t *)malloc(s_size);
    /* its arena (main()'s) recorded now: a coroutine's switch (run) records it at its first switch away, but with the
     * course switch's race on a thread of its own the game thread never switches before the first cut, and the cut's
     * fork, the live fade's frames and the old race's free read it (APP_RACE_THREAD=1, 2026-11-19: they read a null
     * bias, host 0x80000000 and up: Aurora read the outgoing race's textures and lists there, 100-200 times slower than
     * its memory, 110-220 ms a frame through the first fade, and ~40 frames not drawn) */
    s_r[0].arena = *app_arena;
    if (app_verbose)
        app_say("races: the race's host state is %zu bytes", s_size);
}

static unsigned long long copy_now(void)
{
    gfx_counts c;
    gfx_get_counts(&c);
    return (unsigned long long)c.xfb_copies;
}
/* The live fade's and the warm-up's clock: the host's for a player; a field a copy to the display when the frames are
 * not on the clock (a test's lockstep, AURORA_TEST_LOCKSTEP, or --no-pace: app_frames_on_clock), so two runs alike fade
 * over the same frames (the fade took 0.8 s of the host's clock: under lockstep 70-110 frames, each run its own, and the
 * outgoing race ran as many fields: wincheck --exact course switches differed run to run) */
int app_frames_on_clock(void);
static double fade_now(void)
{
    static int clock = -1;   /* (chosen once, at the first fade: the two clocks' times are far apart) */
    if (clock < 0)
        clock = app_frames_on_clock() != 0;
    return clock ? now_s() : (double)copy_now() * (1001.0 / 60000.0);
}
static int live_on(void)
{
    if (s_live < 0) {
        const char *e = getenv("APP_LIVE_FADE");
        s_live = !(e && e[0] == '0') && gfx_layer_on();
        app_say("races: a course switch's fade is %s", s_live ? "live (both races run and are drawn; the coming one warmed first)"
                                                         : "over a kept picture of the old race");
    }
    return s_live;
}

int app_races_live(void) { return live_on(); }
int app_races_fading(void) { return s_old >= 0 && s_run == s_old; }
/* the last cut's old race not let go yet (fading, or freed at a later frame): a switch asked now would be the game's
 * own hand-back (app_races_want_next refuses), so the D-pad's next course waits for it (menu.c "The D-pad's course") */
int app_races_letting_go(void) { return s_dying >= 0 || s_old >= 0; }
/* an outgoing race still holds its memory (fading live, or freed once Aurora has drawn past it: free_dying): what it
 * draws with may not be given back yet (menu_garage.c, the live swap's loan ended at its cut) */
int app_races_outgoing(void) { return s_old >= 0 || s_dying >= 0; }
/* a course switch under way: the next race loading or waiting, warming, or the old one fading (its last pictures
 * and copies as the shown race are kept for the fade: menu_gx_scene_begin covers nothing meanwhile) */
unsigned app_races_cuts(void) { return s_cuts; }
int app_races_switching(void) { return s_fade != FADE_NONE || app_races_next_taken(); }
const char *app_races_switch_phase(void)
{
    if (s_fade == FADE_LIVE)
        return "the old race fading";
    if (s_fade == FADE_WARM)
        return "the new race warming";
    if (app_races_ready())
        return "the new race ready";
    if (app_races_next_taken())
        return "the new race loading";
    if (s_dying >= 0)
        return "the old race let go";
    return NULL;
}

/* Draw only what is seen (menu/README.md): whether the shown race's next frame may lie under a full cover, sampled at
 * the frame's end (app_frame, after app_races_frame asked any shadows again): no course switch under way and no
 * one-time picture to draw. A drop-shadow record (shown_shadows_again's) not drawn yet is drawn and copied once, in the
 * race's next drawing, and that copy is read every frame after: under a cover it would be left out for good (Aurora's
 * check found it, 2026-11-16). A record drawn every frame (+0 bit 1) copies each frame and does not count. */
static uint32_t s_cover_records = 0;   /* the shadow table the sample read (0: no sample, or not a full cover) */
static uint32_t s_pictures_asked, s_asked_seen;   /* one-time pictures asked again (app_races_picture_asked), as sampled */
void app_races_picture_asked(void) { s_pictures_asked++; }
void app_races_cover_sample(void)
{
    /* (an ask since the last sample: its picture may have been drawn in this frame already, the bit set again) */
    const int asked = s_pictures_asked != s_asked_seen;
    s_asked_seen = s_pictures_asked;
    s_cover_records = 0;
    if (asked || app_races_switching())
        return;
    const uint32_t records = app_r32(SIM_MAIN_REL + SIM_CAR_SHADOWS), n = sim_img_machine_n();
    if (records < 0x80000000u || records >= 0x81800000u)
        return;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t at = records + i * SIM_CAR_SHADOW_SIZE;
        if (!(app_r32(at) & 2u) && !(app_r32(at + 4u) & 1u))
            return;
    }
    s_cover_records = records;
}
int app_races_may_cover(void)
{
    return s_cover_records != 0 && s_pictures_asked == s_asked_seen && !app_races_switching() &&
           app_r32(SIM_MAIN_REL + SIM_CAR_SHADOWS) == s_cover_records;
}

int app_races_on(void)
{
    if (s_on < 0) {
        const char *e = getenv("APP_SEAMLESS");
        s_on = !(e && e[0] == '0') && s_template && s_r[0].state && app_direct_demo_window() &&
               (!gfx_aurora_on() || gfx_aurora_can_move_ram());
        app_say("races: the course switch behind the menu %s", s_on ? "loads the next race beside the shown one"
                                                                    : "is the game's own (one race at a time)");
    }
    return s_on && !s_dropped;
}

/* the shown race's clock when it last ran (app_solo.c: the race behind it stands for the same console) */
static uint64_t s_shown_time;
uint64_t app_races_shown_time(void) { return s_run == s_shown ? app_time() : s_shown_time; }

/* ---- switching ---- */
/* `to` runs from where it stopped; the caller's side stops here until a switch back to it */
static void run(int to)
{
    race *f = &s_r[s_run], *t = &s_r[to];
    f->arena = *app_arena;
    if (s_run == s_shown)
        s_shown_time = app_time();
    sim_inst_save(f->state);
    sim_inst_load(t->state);
    *app_arena = t->arena;
    ppc_mem_bias = t->arena.bias;
    s_run = to;
    app_race_background = gfx_background = to != s_shown;
    app_core_inst_runs(t->id);   /* (whose calls the core gets next: app_core.h, a race prepared beside the shown game) */
    gfx_layer = to == s_shown || to == GARAGE || !gfx_layer_on() ? 0 : view_of(to) >= 0 ? view_layer(to) : to == s_old ? 1 : 2;
    sim_ctx_switch(&f->ctx, &t->ctx);
}

/* the background race gives the thread back to the shown one (and is resumed here); a view on a runner of its own gives
 * its runner's thread back to the runner (runner_yield, below) */
typedef struct runner runner;
void app_core_on_runner(int on);   /* app_core.cpp: the core's lock */
static __thread runner *t_runner;   /* the runner this thread is (0: the game's thread, or another) */
int app_races_on_runner(void) { return t_runner != 0; }
static void runner_yield(void);
typedef struct rthread rthread;
enum { RT_GO, RT_BOOT, RT_FREE, RT_SHOWN, RT_QUIT };
struct rthread {
    const char *name;
    int slot;            /* the instance it runs (-1 none) */
    int io;              /* its instance's host work goes to the I/O thread, its slice given back meanwhile */
    sim_ctx host;        /* its loop's context while its instance runs */
    sim_arena arena;     /* app_arena there */
    unsigned mxcsr;      /* the game thread's float mode */
    int busy;            /* (atomic) from a post to its go's end */
    int passed;          /* its loop's next turn tells no go's end: rt_pass told it (its own thread's word) */
    int cmd, boot_slot;
    int stop;            /* (atomic) its go ends at its next field's end (a drop, the program's end) */
    int sync;            /* its go is waited for (run_sync, a boot, a free): normal priority for it */
    int own;             /* a thread of its own (rt_start, a view's runner made one): it may be ended (RT_QUIT); 0 the main's */
    struct runner *to_runner;   /* its instance kept as a view at the way back's cut: its loop's next turn makes it that
                                 * view's runner (rt_become_runner; render1-vk152) */
    double slice_end;    /* the go's slice (s_slice_end there) */
    double ran_s;        /* its last go's time */
#ifdef _WIN32
    HANDLE go, done, th;
#else
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int posted;
    pthread_t th;
#endif
};
static __thread rthread *t_rt;   /* the race thread this thread is ("Race threads", below; 0: none) */
/* 1 on a race thread whose instance runs beside the shown race (the course switch's race: "Race threads") */
int app_races_beside(void) { return t_rt != 0 && !t_game_thread && !t_rt->io; }
/* what this thread is to the races, for a crash's line (app_crash.c): the thread that shows the race (the game thread's
 * role, which passes to a race thread at a course switch's cut), a race thread's own name, or NULL */
const char *app_races_thread_role(void)
{
    return t_game_thread ? "the thread showing the race" : t_rt ? t_rt->name : NULL;
}
enum { RTM_OFF, RTM_GARAGE, RTM_ON, RTM_SERIAL };   /* APP_RACE_THREAD (race_thread_mode) */
#define RT_SLICE_S 0.25   /* a go of the course switch's race on its thread: on to a field's end past this */
/* the race threads that show races in turn (the main thread's once adopted; a view's runner that became one when SPECTATE
 * took its race, app_races_view_take). At most three hold an instance at once (the shown, the one behind, the old one let
 * go), so a fourth place is always free or held by an idle thread that is ended (rt_place) */
enum { RT_MOST = 4 };
static rthread *s_rts[RT_MOST];
static int s_title_copied;  /* the course switch's race's block copied at its title request (hold_title) */
int app_direct_race_title_held(void);   /* app_direct.c: the retry past the reach's race waits for the old race's core's end */
static void rt_post(rthread *r, int cmd, double slice_end);
static void rt_post_as(rthread *r, int cmd, double slice_end, int sync);
static void rt_wait(rthread *r);
static void rt_pass(void);
void app_window_thread_place(int place);
static void rt_yield(void);
static void run_sync(int slot, double slice_end);
static int rt_io(void);
static rthread *rt_start(const char *name, int io);
static void rt_boot(rthread *r, int slot);
static int race_thread_mode(void);
static int rt_busy(const rthread *r);
static void yield_to_shown(void)
{
    if (t_runner)
        runner_yield();
    else if (t_rt && !t_game_thread)
        rt_yield();
    else
        run(s_shown);
}

/* the shared presentation part (sim_arena.h): a word written through the running arena's window is read through the
 * new one's, and put back (the cut copies nothing, so a window without it would show the new race no menu) */
uint32_t pres_probe(void) __attribute__((weak));
static void check_shared(const sim_arena *n)
{
    const uint32_t at = pres_probe ? pres_probe() : SIM_ARENA_PRES + 0x30u;
    volatile uint32_t *a = (volatile uint32_t *)(app_arena->bias + at), *b = (volatile uint32_t *)(n->bias + at);
    const uint32_t was = *a;
    *a = 0x5EA7C0DEu ^ (uint32_t)s_ids;
    const int same = *b == *a;
    *a = was;
    if (!same)
        app_fail("races: the presentation part is not one block in every arena (a word written in one is not in the other)");
}

static void job_wait(void);
/* a race's arena closed once Aurora has decoded every frame that may read it (gfx_retire: the drawing names its memory in
 * the stream, a layer's or a frame's before a cut, read when Aurora decodes it) */
static void close_arena(void *arg)
{
    const double t0 = now_s();
    sim_arena *a = (sim_arena *)arg;
    sim_arena_close(a);
    free(a);
    s_closing--;
    app_say("races: a race's arena closed in %.2f ms", (now_s() - t0) * 1e3);
}
/* a race freed: its host state now, its arena once Aurora has decoded past it (a new race opens a window of its own meanwhile) */
static double s_free_ms;   /* the last free_race's time on the game's thread (its log line) */
static void free_race_arena(int i, double t0);
static void free_race_kept(int i);
static void free_race(int i)
{
    rthread *h = s_r[i].rt;
    if (h && h != t_rt) {   /* (its host buffers freed on its own thread, its state being that thread's) */
        const double t0 = now_s();
        __atomic_store_n(&h->stop, 1, __ATOMIC_RELAXED);
        rt_wait(h);
        rt_post(h, RT_FREE, 0);
        rt_wait(h);
        app_seam_waited("a freed race's end on its thread", now_s() - t0);
        free_race_arena(i, t0);
        return;
    }
    const double t0 = now_s();
    job_wait();
    app_seam_waited("a freed race's read on the I/O thread", now_s() - t0);
    race *r = &s_r[i];
    /* its host buffers: its state into the section for its modules to free them, the running race's back after */
    sim_inst_save(s_r[s_run].state);
    sim_inst_load(r->state);
    app_races_free_state();
    sim_inst_load(s_r[s_run].state);
    free_race_arena(i, t0);
}
/* a race whose host buffers were freed elsewhere (a view's, on its runner): its arena and its slot */
static void free_race_kept(int i) { free_race_arena(i, now_s()); }
static void free_race_arena(int i, double t0)
{
    race *r = &s_r[i];
    sim_arena *a = (sim_arena *)malloc(sizeof *a);
    if (a) {
        *a = r->arena;
        s_closing++;
        gfx_race_memory_gone(r->arena.bias + SIM_ARENA_RAM);   /* (render1-vk96: no word on its memory after its close) */
        gfx_retire(close_arena, a, "a race's memory");
    } else {
        app_say("races: no memory to queue a race's arena: kept for the run");   /* (never closed under Aurora) */
    }
    free(r->state);
    memset(r, 0, sizeof *r);
    s_free_ms = (now_s() - t0) * 1e3;
}

/* the background race's start: its arena from the disc as main() loads the first, the data window main() left, then
 * the boot on its own stack */
static void background_main(void *unused)
{
    (void)unused;
    app_boot_info b;
    if (app_boot_load_dol(app_arena, &app_the_disc, &b) != 0 || app_boot_load_rel(app_arena, &app_the_disc, &b) != 0 ||
        sim_arena_read_sections(app_arena) != 0 || sim_os_commit(app_arena->bias + 0xCC000000u, 0x10000u) != 0)
        app_fail("races: the background race's boot did not load");
    memcpy(app_g(SIM_ARENA_WINDOW), app_direct_demo_window(), SIM_ARENA_WINDOW_SIZE);
    app_game_main(0);
}

static int make_in(int slot, const char *what);
static rthread *rt_host(void);
static int make_background_on(int threaded)
{
    rthread *h = threaded && race_thread_mode() >= RTM_ON ? rt_host() : 0;
    if (make_in(1 - s_shown, h ? "for the next course, on a thread of its own" : "for the next course") != 0)
        return -1;
    s_bg = 1 - s_shown;
    s_title_copied = 0;
    if (h) {
        s_r[s_bg].rt = h;
        rt_boot(h, s_bg);
    }
    return 0;
}
static int make_background(void) { return make_background_on(0); }
static int make_in(int slot, const char *what)
{
    race *r = &s_r[slot];
    memset(r, 0, sizeof *r);
    r->state = (uint8_t *)malloc(s_size);
    if (!r->state || sim_arena_open(&r->arena) != 0) {
        free(r->state), r->state = 0;
        app_say("races: no memory for a second race: the game's own course switch");
        return -1;
    }
    memcpy(r->state, s_template, s_size);
    r->id = ++s_ids;
    check_shared(&r->arena);
    uint8_t *lo = r->arena.bias + SIM_ARENA_STACK;
    sim_ctx_make(&r->ctx, lo, lo + SIM_ARENA_STACK_SIZE - 64, background_main, 0);
    r->phase = R_BOOTING;
    r->t0 = now_s();
    app_say("races: a background race (race #%u) boots %s (the process holds %.0f MiB)", r->id, what, resident_mib());
    return 0;
}

int app_races_want_next(void)
{
    if (!app_races_on())
        return 0;
    if (s_dying >= 0 || s_old >= 0)
        return 0;   /* (the last cut's old race is still being let go: the game's own switch this once) */
    if (s_bg >= 0 && s_for != FOR_DEMO)
        return 0;
    if (s_bg < 0 && make_background_on(1) != 0) {
        s_on = 0;
        return 0;
    }
    s_for = FOR_DEMO;
    s_want = 1;
    return 1;
}

/* the track shuffle's next lap (app_shuffle.h): a race of the menu's runs (the demo's switch is off for it, s_dropped),
 * and the next course's race boots beside it as the demo's does; 0 while the last switch's old race is let go */
int app_races_want_shuffle(uint32_t course)
{
    (void)app_races_on();
    if (!s_on || s_bg >= 0 || s_dying >= 0 || s_old >= 0 || (s_gjob && !s_alone))
        return 0;
    if (make_background() != 0)
        return 0;
    s_for = FOR_SHUFFLE, s_for_course = course;
    s_want = 1;
    return 1;
}
/* the running race is the track shuffle's next course, in the background */
int app_races_bg_shuffle(void) { return app_race_background && s_run == s_bg && s_for == FOR_SHUFFLE; }
/* the track shuffle's next course waits past its line, warmed: the cut can come at once */
int app_races_shuffle_ready(void)
{
    return s_for == FOR_SHUFFLE && app_races_ready() && (!live_on() || (s_fade == FADE_WARM && s_warm_done));
}

/* ---- A race of the menu's behind the demo (Solo, Practice, a race of the lobby, a replay; app_direct.c) ----
 * The race is set up and loaded in a background race while the demo races on, shown: app_races_want_race boots one (or
 * takes the one already waiting at its title request for the demo's next course), and at its title request app_direct.c
 * enters the core for it there with the race's launch text (app_core.h, "A race prepared beside the shown game"): the
 * race is set up from a fresh boot's state, in its own arena, as a launch file's race in a fresh process is. It loads in
 * the shown race's spare time and waits at its first picture (app_races_hold_picture: the first field of its course
 * intro that drew); then the cut, as the demo's course switch's, and the demo is freed. Thrown away before its cut
 * (app_races_race_drop: its ask taken back, its set-up refused) nothing of it stays: its arena and host state freed as
 * any background race's, the core back to the demo's. */
static void free_bg(const char *why);
static void free_dying(void);
int app_races_want_race(void)
{
    (void)app_races_on();
    /* (the last plain cut's old race is let go here rather than at this frame's end: a race asked in the first frame
     * after the way back's cut, RETRY, takes the new path too) */
    if (!app_race_background)
        free_dying();
    /* (a Garage job out: held for a race asked to race, app_races_alone; a race only prepared waits for it) */
    if (!s_on || s_dying >= 0 || s_old >= 0 || (s_gjob && !s_alone))
        return 0;   /* (off, or the last cut's old race is still being let go: the race the old way, in the shown arena) */
    s_dropped = 1;  /* (no course switch of the demo's from here on: app_races_demo_back) */
    app_races_want_cut(0);
    /* a background race booted for the demo's next course and not yet past its title request (no course taken) is
     * taken as it is: its boot is the same boot */
    if (s_bg >= 0 && (s_r[s_bg].rt || !(s_for == FOR_DEMO && s_r[s_bg].phase < R_LOADING)))
        free_bg("a race from the menu takes its place");
    if (s_bg < 0 && make_background() != 0)
        return 0;
    s_for = FOR_RACE;
    s_want = 1;
    return 1;
}
/* the running race is the menu's race, in the background (set up, loading, or waiting at its first picture) */
int app_races_bg_race(void) { return app_race_background && s_run == s_bg && s_for == FOR_RACE; }
/* the menu's race behind the demo: 0 none, 1 booting or loading, 2 it waits at its first picture */
int app_races_race_state(void) { return s_bg < 0 || s_for != FOR_RACE ? 0 : app_races_ready() ? 2 : 1; }
/* ... it waits at its title request (app_direct.c "The retry past the reach as one load": held there for the hand-over) */
int app_races_race_at_title(void)
{
    return s_bg >= 0 && s_for == FOR_RACE && __atomic_load_n(&s_r[s_bg].phase, __ATOMIC_RELAXED) == R_TITLE;
}
/* a race of the menu's prepared before its START (app_direct.c "A race prepared before START"): warmed as soon as it
 * waits at its first picture, so START's cut comes at that frame's end */
static void warm_begin(void);
void app_races_race_warm(void)
{
    if (app_race_background || s_bg < 0 || s_for != FOR_RACE || !app_races_ready())
        return;
    warm_begin();
}
/* ... and it is warm (or has no warm-up): a cut asked now comes at this frame's end. After app_races_race_warm */
int app_races_race_warmed(void)
{
    return !app_race_background && s_bg >= 0 && s_for == FOR_RACE && app_races_ready() && (s_fade != FADE_WARM || s_warm_done);
}
/* thrown away before its cut (the shown race's call). 1: freed now (none, or not past its title request: the core was
 * not entered for it). 0: it has entered the core: it ends that itself, in its own arena, at its next field's end
 * (race_leave_here, in its next slice), and is freed in the shown race's frame after (app_races_frame) */
static int s_race_leave;   /* 1 the menu's race behind the demo is to leave; 2 it has ended its core and waits to be freed */
int app_races_race_drop(void)
{
    if (s_bg < 0 || s_for != FOR_RACE || app_race_background)
        return 1;
    app_races_want_cut(0);
    if (s_r[s_bg].phase >= R_LOADING) {
        s_race_leave = 1;
        return 0;
    }
    free_bg("its race is not raced");
    s_for = FOR_DEMO, s_want = 0;
    return 1;
}
static void race_leave_here(void)
{
    void app_direct_race_left(void);   /* app_direct.c: the core's race ended, here in its own arena */
    app_direct_race_left();
    s_race_leave = 2;
    for (;;)
        s_where = "its end, unraced", yield_to_shown();
}
/* a race of the menu's whose set-up was refused (its own call, app_direct.c): it waits here until it is dropped */
void app_races_park(void)
{
    s_r[s_run].phase = R_TITLE;
    if (view_of(s_run) >= 0)
        s_v[view_of(s_run)].phase = APP_VIEW_REFUSED;   /* (freed at the shown race's next frame: views_frame) */
    else
        s_want = 0;
    for (;;)
        s_where = "its refused set-up", yield_to_shown();
}
static void free_bg(const char *why)
{
    app_say("races: the background race (race #%u, %s) is dropped: %s", s_r[s_bg].id, PHASE[s_r[s_bg].phase], why);
    gfx_next_textures_go(NULL);   /* (its textures no more: its memory goes) */
    free_race(s_bg);
    s_bg = -1;
    s_gate = 0, s_gate_said = 0;
}

/* ---- The way back from a race of the menu's (app_direct.c) ----
 * Before, the race handed back under the game's fade (32 fields), and at its title request the demo's next race was set
 * up in the race's arena: the game's loader ran there for ~100 fields that showed nothing (92-332 ms). Now the demo's
 * next race is a background race from the hand-back on (app_races_want_back): a fresh boot with the window main() left
 * for the demo (the block the way back always set the demo up from), its course drawn and set up at its own title
 * request as any demo race's, loaded in the fading race's spare time, waiting at its gate. Once it waits it is warmed
 * while the race still draws (app_races_frame). At the race's title request the cut comes as soon as it can
 * (app_races_back_cut): the race draws no more from there, so a warm-up whose frame has not gone yet is left out (the
 * frame goes with the shown race's drawing: frame_layers), and one that has gone is waited for. (render1-vk79: none is sent: warm
 * at once, every pipeline prepared up front) */
int app_races_want_back(void)
{
    (void)app_races_on();
    if (!s_on || s_bg >= 0 || s_dying >= 0 || s_old >= 0 || (s_gjob && !s_alone))
        return 0;
    if (make_background() != 0)
        return 0;
    s_for = FOR_BACK;
    s_want = 1;
    return 1;
}
/* ... START off a watched race (render1-vk152, race-shown.md "Session 4"): the same way back, and the race shown goes on as
 * view v from its cut (keep_as_view: no end, no new join, no catch-up). The demo's next race boots on a race thread of its
 * own, so the cut hands the shown role to it (rt_pass) and the watched race stays on ITS thread, which becomes the view's
 * runner. 0: not possible (the shown race not on a race thread of its own, the view's place taken, no thread): nothing
 * asked */
static int s_keep_view = -1;          /* the view the race shown goes on as at the way back's cut (-1 none) */
static rthread *s_kept_rt;            /* its race thread, freed once its runner is up (races_frame) */
static struct runner *s_kept_rn;
int app_races_want_back_keep(int v)
{
    (void)app_races_on();
    if (v < 0 || v >= APP_VIEWS || s_v[v].phase != APP_VIEW_NONE || !t_rt || !t_rt->own || s_r[s_shown].rt != t_rt ||
        race_thread_mode() < RTM_ON || !s_on || s_bg >= 0 || s_dying >= 0 || s_old >= 0 || s_kept_rt || (s_gjob && !s_alone))
        return 0;
    if (make_background_on(1) != 0)
        return 0;
    s_for = FOR_BACK;
    if (!s_r[s_bg].rt) {
        free_bg("no race thread for the demo's next race: the watched race cannot be kept");
        s_for = FOR_DEMO;
        return 0;
    }
    s_want = 1, s_keep_view = v;
    return 1;
}
int app_races_back_cut(void)
{
    if (s_bg < 0 || s_for != FOR_BACK)
        return -1;
    if (!app_races_ready())
        return 0;
    app_races_want_cut(s_fade == FADE_WARM && s_warm_done ? 1 : 2);
    return 1;
}
/* the way back as a scene load (app_direct.c, before its way out begins): the demo's next race waits at its gate, its
 * textures sent, and warm (its warm-up, app_races_frame, decoded and its pipelines made, or none possible: no layer): 1;
 * 0 not yet; -1 none (gone) */
int app_races_back_ready(void)
{
    if (s_bg < 0 || s_for != FOR_BACK)
        return -1;
    if (!app_races_ready())
        return 0;
    if (s_fade == FADE_WARM)
        return s_warm_done;
    return !live_on() || s_warm_done;
}
void app_races_back_drop(void)
{
    if (s_bg < 0 || s_for != FOR_BACK || app_race_background)
        return;
    app_races_want_cut(0);
    free_bg("the demo is set up in the race's place");
    s_for = FOR_DEMO, s_want = 0, s_keep_view = -1;
}

/* (ready once its textures have gone to Aurora too: gfx.h gfx_next_textures_step, app_races_frame; the texels a frame) */
static int s_textures_sent;
static double s_cut_t[6];
enum { SHADOWS_PER_FRAME = 6 };   /* machines' shadows drawn again a frame after a cut (shown_shadows_again) */
static uint32_t s_shadows_from = ~0u;   /* the next record whose shadow is drawn again, ~0u: none */
static uint32_t s_shadows_again;        /* records drawn again so far */
/* a live cut draws them twice: first not waited for (their pipelines asked for: the render worker held the cut's
 * picture 150-270 ms for them), then again at the fade's end, waited for, the pipelines made by then */
static int s_shadows_nowait;
static int s_shadows_per_frame = -1;    /* APP_SHADOWS_PER_FRAME (0: all in the cut's first frame) */
static void shown_shadows_again(void);   /* the cut's parts' times (APP_RACES_LOG) */
#define COPIES_BEHIND_MS 1.5   /* (render1-vk156: a ~1.8 ms game frame at the menu leaves room; a race's whole set is 6-20 ms) */
int sim_geom_copies_behind(const void *race_bias, double budget_ms);   /* sim_rules_geom.c */
enum { NEXT_TEXTURE_BYTES = 320 * 1024 };   /* (768 KiB: up to 15 ms of Aurora's stream thread in a frame) */
static int bg_running(void) { return s_bg >= 0 && s_r[s_bg].rt && rt_busy(s_r[s_bg].rt); }   /* (beside the shown frame now) */
int app_races_ready(void) { return s_bg >= 0 && !bg_running() && s_r[s_bg].phase == R_READY && s_textures_sent; }
int app_races_next_taken(void) { return s_bg >= 0 && __atomic_load_n(&s_r[s_bg].phase, __ATOMIC_RELAXED) >= R_LOADING; }

static void fade_end(const char *why);
static void warm_begin(void);
void app_races_drop(void)
{
    const double t0 = now_s();
    s_dropped = 1;
    if (s_fade == FADE_LIVE)
        fade_end("a race from the menu");
    app_races_want_cut(0);
    s_shadows_from = ~0u;   /* (the shown race's shadows, if some are still to draw again, are no more this one's) */
    if (s_bg >= 0) {
        app_say("races: a race from the menu: the background race (%s) is dropped", PHASE[s_r[s_bg].phase]);
        gfx_next_textures_go(NULL);   /* (its textures no more: its memory goes) */
        free_race(s_bg);
        s_bg = -1;
        s_gate = 0, s_gate_said = 0;
    }
    s_want = 0;
    app_say("races: the drop took %.1f ms on the game's thread", (now_s() - t0) * 1e3);
}

void app_races_demo_back(void) { s_dropped = 0; }

static void garage_job_slice(double budget_s);
static void live_frame(void);
static void kept_rt_free(void);
static void keep_as_view(int v);
static int runner_busy(const struct runner *r);
static void races_frame(double budget_s);
static void views_frame(double budget_s);
void app_races_frame(double budget_s)
{
    races_frame(budget_s);
    if (!app_race_background)
        views_frame(budget_s - app_races_slice_s);
}
static void races_frame(double budget_s)
{
    app_races_slice_s = 0;
    if (s_shadows_from != ~0u && !app_race_background)
        shown_shadows_again();
    if (s_cut_t[5] != 0) {   /* APP_RACES_LOG: the cut's frame, in parts (the new race's first frame up to here) */
        app_seam_part("the cut", s_cut_t[3] - s_cut_t[0]);   /* (the long frames' line: app_seam.h) */
        app_seam_part("the new race's first words and shadows", s_cut_t[5] - s_cut_t[3]);
        if (getenv("APP_RACES_LOG"))
            app_say("races: the cut's frame: the menu's leaving %.2f ms, gfx_move_ram %.2f, "
                    "the switch %.2f, shadows %.2f, the new race's frame to here %.2f ms",
                    (s_cut_t[1] - s_cut_t[0]) * 1e3, (s_cut_t[3] - s_cut_t[1]) * 1e3,
                    (s_cut_t[4] - s_cut_t[3]) * 1e3, (s_cut_t[5] - s_cut_t[4]) * 1e3, (now_s() - s_cut_t[5]) * 1e3);
        memset(s_cut_t, 0, sizeof s_cut_t);
    }
    free_dying();
    if (s_kept_rt && !app_race_background && !runner_busy(s_kept_rn))
        kept_rt_free();   /* (the race kept as a view: its thread is its runner now) */
    if (s_race_leave == 2 && !app_race_background && s_bg >= 0) {   /* a prepared race let go has ended its core */
        void app_direct_race_gone(void);   /* app_direct.c */
        s_race_leave = 0;
        free_bg("its race is not raced");
        s_for = FOR_DEMO, s_want = 0;
        app_direct_race_gone();
    }
    if (s_fade == FADE_LIVE && !app_race_background)
        live_frame();
    /* the waiting race's textures to Aurora, a share a frame (gfx.h gfx_next_textures_step): its cut's first frames
     * then find them made, where they were all made at once at their first draws (0.1 s with no new picture) */
    /* (render1-vk156) and its model files' copies for the renderer, COPIES_BEHIND_MS a frame (sim_rules_geom.c sim_geom_copies_behind):
     * the race held here runs no frame start of its own, so they were all taken at the cut, in its frame (12-17 ms a course switch,
     * 40-53 ms a quit). It is ready once both are done */
    if (s_bg >= 0 && !app_race_background && !bg_running() && s_r[s_bg].phase == R_READY && !s_textures_sent) {
        const double t0 = now_s();
        const int sent = gfx_next_textures_step(NEXT_TEXTURE_BYTES);
        app_seam_part("the next race's textures", now_s() - t0);
        const double t1 = now_s();
        const int copied = sim_geom_copies_behind(s_r[s_bg].arena.bias, COPIES_BEHIND_MS);
        app_seam_part("the next race's model copies", now_s() - t1);
        s_textures_sent = sent && copied;
    }
    /* the track shuffle's next course warms as soon as it waits (its textures gone too), long before the line */
    /* (and the way back's demo, while the race it follows still draws) */
    if ((s_for == FOR_SHUFFLE || s_for == FOR_BACK) && !app_race_background && app_races_ready()) {
        warm_begin();
    }
    if (s_gjob && !s_alone && !app_race_background) {
        garage_job_slice(budget_s);
        return;   /* (a background race waits for the Garage's job: the I/O thread takes one job at a time) */
    }
    /* (the Garage's job held for a real race: its read still out on the I/O thread ends first, the thread is one) */
    if (s_gjob && s_job_owner == GARAGE && !job_done())
        return;
    /* (a view's read still out on the I/O thread: the thread takes one job; the background race's turn next frame) */
    if (!job_done() && view_of(s_job_owner) >= 0)
        return;
    if (bg_running() && !app_race_background)
        return;   /* (the course switch's race runs beside this frame on its own thread) */
    /* (a race let go while it waits is run once more: it ends its core at its hold) */
    /* (a race of the lobby at its gate is run a slice a frame: it serves its relay and waits for its go) */
    if (s_bg < 0 || app_race_background || (s_r[s_bg].phase == R_READY && s_race_leave != 1 && s_gate != 1) || s_race_leave == 2 ||
        (s_r[s_bg].phase == R_TITLE && !s_want))
        return;
    if (s_r[s_bg].rt) {   /* on its own thread: its last go counted, the next posted (serial: waited for) */
        race *b = &s_r[s_bg];
        rthread *h = b->rt;
        if (h->ran_s > 0) {
            b->cpu += h->ran_s, b->slices++;
            if (h->ran_s > b->longest)
                b->longest = h->ran_s;
            h->ran_s = 0;
        }
        if (b->phase == R_TITLE && s_want && !s_title_copied) {
            /* its race block as the shown race holds it now (hold_title): copied here, on the shown race's thread (not the
             * way back's demo: the block of the window it booted with, as hold_title's coroutine takes it) */
            if (s_for != FOR_BACK)
                memcpy(b->arena.bias + SIM_IMG_RACE, ppc_mem_bias + SIM_IMG_RACE, SIM_IMG_RACE_SIZE);
            s_title_copied = 1;
        }
        const double t = now_s();
        /* APP_TEST_RACES_WHOLE=1 (tests, wincheck --exact): as the coroutine's below, it runs on in this frame, each go
         * waited for and its reads too, until it waits (ready, or at a title request nothing wants yet): the frame it is
         * ready in is then never a matter of how far its thread got beside the shown frame (2026-11-19, race threads on
         * by default: two --exact course switch runs cut a copy apart, 625 and 626, and every frame after differed) */
        static int whole = -1;
        if (whole < 0)
            whole = getenv("APP_TEST_RACES_WHOLE") != NULL;
        if (whole) {
            for (;;) {
                job_wait();
                if (b->phase == R_TITLE && s_want && !s_title_copied) {   /* (as above, before the go past its title) */
                    if (s_for != FOR_BACK)
                        memcpy(b->arena.bias + SIM_IMG_RACE, ppc_mem_bias + SIM_IMG_RACE, SIM_IMG_RACE_SIZE);
                    s_title_copied = 1;
                }
                rt_post_as(h, RT_GO, now_s() + 1.0, 1);
                rt_wait(h);
                if (h->ran_s > 0) {   /* (its go counted as a slice, as above) */
                    b->cpu += h->ran_s, b->slices++;
                    if (h->ran_s > b->longest)
                        b->longest = h->ran_s;
                    h->ran_s = 0;
                }
                if (b->phase == R_READY || b->phase == R_NONE || (b->phase == R_TITLE && !s_want) || s_race_leave == 2 ||
                    s_gate != 0 || s_bg < 0 || &s_r[s_bg] != b)
                    break;
            }
            app_races_slice_s = now_s() - t;
            return;
        }
        rt_post_as(h, RT_GO, t + RT_SLICE_S, race_thread_mode() == RTM_SERIAL);
        if (race_thread_mode() == RTM_SERIAL) {
            rt_wait(h);
            app_races_slice_s = now_s() - t;
        }
        return;
    }
    if (budget_s < 0.001)
        budget_s = 0.001;   /* (some progress every frame) */
    const double t = now_s();
    s_slice_end = t + budget_s;
    race *b = &s_r[s_bg];
    const uint32_t fields0 = b->fields;
    s_io_wait_s = 0;
    run(s_bg);
    const double d = now_s() - t;
    app_races_slice_s = d;
    b->cpu += d, b->slices++;
    if (d > b->longest)
        b->longest = d;
    /* APP_RACES_LOG: a slice more than 8 ms past its budget said (APP_RACES_OVER_MS=N: N ms past it), with the fields
     * it ran and its wait for the I/O thread */
    static double over_s = -1;
    if (over_s < 0)
        over_s = getenv("APP_RACES_OVER_MS") ? atof(getenv("APP_RACES_OVER_MS")) * 1e-3 : 0.008;
    if (d > budget_s + 0.008)
        b->over++;
    if (d > budget_s + over_s && getenv("APP_RACES_LOG"))
        app_say("races: a slice of %.1f ms (budget %.1f ms) ended at %s (its field %u, %u fields in it, %.1f ms of it waiting "
                "for the I/O thread)", d * 1e3, budget_s * 1e3, s_where, b->fields, b->fields - fields0, s_io_wait_s * 1e3);
    /* APP_TEST_RACES_WHOLE=1 (tests only, off by default): the race behind runs on in this frame, slice after slice and
     * its reads waited for, until it waits (ready, or at a title request nothing wants yet): how long its set-up takes
     * then never moves the frame it is ready in, and two runs of a test are alike frame for frame */
    static int whole = -1;
    if (whole < 0)
        whole = getenv("APP_TEST_RACES_WHOLE") != NULL;
    /* (at its title request it also waits while the retry past the reach holds it there, wanted: app_races_hold_title's
     * wait. Before 2026-11-20 only "nothing wants it" was known here, and such a RETRY spun in this loop until the cap) */
    while (whole && s_bg >= 0 && !app_race_background && s_r[s_bg].phase != R_READY && s_r[s_bg].phase != R_NONE &&
           !(s_r[s_bg].phase == R_TITLE && (!s_want || (s_for == FOR_RACE && app_direct_race_title_held()))) &&
           s_race_leave != 2 && s_gate == 0) {
        job_wait();
        s_slice_end = now_s() + 1.0;
        run(s_bg);
    }
    /* a race of the lobby whose go came in this slice: the cut now, in this frame (app_frame's own cut was before this
     * call), so its first step is not a frame late against the relay's clock. Still warming: at a later frame's end */
    if (s_gate == 2 && s_bg >= 0 && !app_race_background) {
        app_races_want_cut(1);
        app_races_cut();
    }
}

/* ---- the I/O thread: a background race's host work (app_disc_work) runs there while the race gives the thread back.
 * One job at a time (one background race); the job touches its own buffers only (the folder's files, host buffers,
 * the background race's arena, which the shown race never touches). */
typedef void (*job_fn)(void *);
static job_fn s_job;
static void *s_job_arg;
static volatile int s_job_done = 1;
#ifdef _WIN32
static HANDLE s_job_go;
static DWORD WINAPI io_thread(LPVOID unused)
{
    (void)unused;
    for (;;) {
        WaitForSingleObject(s_job_go, INFINITE);
        s_job(s_job_arg);
        __atomic_store_n(&s_job_done, 1, __ATOMIC_RELEASE);
    }
    return 0;
}
static int io_start(void)
{
    if (s_job_go)
        return 1;
    s_job_go = CreateEventA(NULL, FALSE, FALSE, NULL);
    HANDLE t = s_job_go ? CreateThread(NULL, 256 * 1024, io_thread, NULL, 0, NULL) : NULL;
    if (!t) {
        if (s_job_go)
            CloseHandle(s_job_go), s_job_go = NULL;
        return 0;
    }
    CloseHandle(t);
    return 1;
}
static void io_post(void) { SetEvent(s_job_go); }
static void io_pause(void) { YieldProcessor(); }
#else
#include <pthread.h>
#include <sched.h>
static pthread_mutex_t s_job_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_job_cv = PTHREAD_COND_INITIALIZER;
static int s_job_posted, s_io_on;
static void *io_thread(void *unused)
{
    (void)unused;
    for (;;) {
        pthread_mutex_lock(&s_job_mu);
        while (!s_job_posted)
            pthread_cond_wait(&s_job_cv, &s_job_mu);
        s_job_posted = 0;
        pthread_mutex_unlock(&s_job_mu);
        s_job(s_job_arg);
        __atomic_store_n(&s_job_done, 1, __ATOMIC_RELEASE);
    }
    return 0;
}
static int io_start(void)
{
    pthread_t t;
    if (!s_io_on && pthread_create(&t, NULL, io_thread, NULL) == 0)
        pthread_detach(t), s_io_on = 1;
    return s_io_on;
}
static void io_post(void)
{
    pthread_mutex_lock(&s_job_mu);
    s_job_posted = 1;
    pthread_cond_signal(&s_job_cv);
    pthread_mutex_unlock(&s_job_mu);
}
static void io_pause(void) { __builtin_ia32_pause(); }
#endif
static int job_done(void) { return __atomic_load_n(&s_job_done, __ATOMIC_ACQUIRE); }

/* app_disc_work's hook: the shown race (and the program outside the races) does its work here; the background race
 * hands it to the I/O thread, waits for it while its slice lasts, and gives the thread back each time it is used */
static int s_serving;   /* the Garage's instance runs a request: its host work inline, as the shown race's */
void (*app_garage_away)(void);
void (*app_garage_back)(void);
/* the running instance gives the thread back here; a Garage job mid-way tells the menu first (app_garage_away) */
static void give_back(const char *where)
{
    const int job = s_run == GARAGE && s_gjob == 2;
    if (job && app_garage_away)
        app_garage_away();
    s_where = where, yield_to_shown();
    if (job && app_garage_back)
        app_garage_back();
}
void app_races_off(void (*work)(void *), void *arg)
{
    if (t_runner) {   /* (a view on its runner: the thread is its own, the read waits there) */
        work(arg);
        return;
    }
    if (t_rt && !t_game_thread && !rt_io()) {   /* (a race of its own thread's: its reads wait there) */
        work(arg);
        return;
    }
    if (!t_game_thread && !t_rt) {   /* never the job slot: the work on the caller's thread, and the bug said once */
        static int said;
        if (!__atomic_exchange_n(&said, 1, __ATOMIC_RELAXED))
            app_say("races: host work handed to the races' hook from a thread other than the game's (a bug: such a thread "
                    "reads with app_disc_read_here); run on that thread");
        work(arg);
        return;
    }
    if (!app_race_background || s_serving || !io_start()) {
        work(arg);
        return;
    }
    s_job = work, s_job_arg = arg;
    s_job_owner = s_run;
    __atomic_store_n(&s_job_done, 0, __ATOMIC_RELEASE);
    io_post();
    for (;;) {
        const double w0 = now_s();
        while (!job_done() && now_s() < s_slice_end)
            io_pause();
        s_io_wait_s += now_s() - w0;
        if (job_done())
            return;
        give_back("its host work (the I/O thread)");
    }
}

/* A background race's long host copies (a disc read's bytes into its arena, ARAM's DMA: app_races.h app_races_copy) in
 * parts, the thread given back between two parts once the slice is used: a course's files are many MB, and their copy
 * into an arena that was never touched (each page's first write a fault) passed the slice's budget by 4-13 ms (the
 * course switch behind the menu, cost map 2026-11-17: slices up to 21.8 ms). The shown race, and a race that is not
 * a background one, copies at once. */
#define COPY_PART (256u << 10)
void app_races_copy(void *dst, const void *src, size_t n, const char *where)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (;;) {
        const size_t k = n < COPY_PART ? n : COPY_PART;
        if (s)
            memcpy(d, s, k), s += k;
        else
            memset(d, 0, k);
        d += k, n -= k;
        if (!n)
            return;
        if ((t_game_thread || (t_rt && rt_io())) && app_race_background && !s_serving && now_s() >= s_slice_end)
            give_back(where);
    }
}

/* a race freed (or the program's end) while a job of its runs: the job ends first (its buffers are that race's) */
static void job_wait(void)
{
    while (!job_done())
        io_pause();
}

static void old_shadows_again(void);
static void race_field_end(void);
static uint64_t s_race_frames0;   /* layer 2's whole frames when the menu's race began its load (race_field_end) */
static int s_race_go;             /* the race that waits at its GO has had it: its frames are drawn from here */
static void view_field_end(int v);
void app_races_field_end(void)
{
    race *b = &s_r[s_run];
    b->fields++;
    if (view_of(s_run) >= 0) {
        view_field_end(view_of(s_run));
        return;
    }
    if (s_run == s_old && s_old_shadows != ~0u)
        old_shadows_again();
    /* the outgoing race's frame read by the GPU at its field's end, ahead of its hand-off at its next field's start
     * (gfx_fifo_catch_up, as the shown race's before the menu draws): whole for the shown frame that comes next, where
     * it was a field later (each picture of it a frame behind, and at the cut a field more to run first) */
    if (s_run == s_old && s_fade == FADE_LIVE) {
        gfx_fifo_catch_up(0);
        /* its machines and camera as it drew this field's frame: its own pictures between (app_core.h, runahead.h TakeLayer;
         * app_races_layer_key gives the frame a request's copy carried). That frame is the layer's next whole one: a frame
         * ends at its copy to the display, which the game puts in at its next field's start (fn_8006FD1C), so the one whole
         * now is the field before's (the tables' bodies stood a field's move, 3-6 units, off the places taken with it) */
        app_core_layer_take((uint32_t)gfx_layer_frames(1) + 1u);
    }
    if (s_run == s_bg && s_for == FOR_RACE && s_race_leave == 1)
        race_leave_here();   /* (never returns) */
    if (s_run == s_bg && s_for == FOR_RACE)
        race_field_end();
    if (!app_race_background)
        return;   /* (shown since: it waited at its first picture and the cut came; its field ends as the shown race's) */
    if (now_s() >= s_slice_end || (t_rt && __atomic_load_n(&t_rt->stop, __ATOMIC_RELAXED)))
        give_back("its field's end");
}

static void garage_service(void);
void app_races_hold_title(void)
{
    if (s_run == GARAGE)
        garage_service();   /* (never returns) */
    race *b = &s_r[s_run];
    if (view_of(s_run) >= 0) {   /* a view: its replay entered at once (app_direct.c view_enter); a second title request is
                                  * its race's own end, its hand-back: it leaves there */
        struct view *w = &s_v[view_of(s_run)];
        if (w->entered) {
            w->leave = 1, w->why = "its race handed back";
            view_field_end(view_of(s_run));   /* (never returns) */
        }
        b->phase = R_LOADING, w->phase = APP_VIEW_LOADING;
        app_say("races: view %d (race #%u) is at its title request after %u fields (%.0f ms of slices): its replay is entered",
                view_of(s_run), b->id, b->fields, b->cpu * 1e3);
        return;
    }
    __atomic_store_n(&b->phase, R_TITLE, __ATOMIC_RELAXED);   /* (read beside: app_races_id, app_races_next_taken) */
    app_say("races: the background race is at its title request after %u fields (%.0f ms of slices)", b->fields,
            b->cpu * 1e3);
    while (!s_want || (b->rt && !s_title_copied) ||   /* (on its own thread: its race block copied by the shown race's) */
           (s_for == FOR_RACE && app_direct_race_title_held()))
        s_where = "its title request", yield_to_shown();
    s_want = 0;
    __atomic_store_n(&b->phase, R_LOADING, __ATOMIC_RELAXED);
    s_race_frames0 = gfx_layer_frames(2);
    s_race_go = 0;
    /* the race block as the shown race holds it now: the next race is set up from it, as the game's own switch sets
     * the next one up from the one block (the Garage's machine, its setting and a custom's entry are in it, which the
     * window this race booted with does not have); the course is drawn into it after this */
    /* (a race of the menu's: its window is the core's, written for its launch text at this request: app_direct.c) */
    /* (the way back's demo: the block of the window it booted with, main()'s for the demo, as the way back always set the
     * demo up from; the shown race's is the menu's race's) */
    if (s_for != FOR_RACE && s_for != FOR_BACK && !b->rt)
        memcpy(app_g(SIM_IMG_RACE), s_r[s_shown].arena.bias + SIM_IMG_RACE, SIM_IMG_RACE_SIZE);
    /* the track shuffle's next lap: the shown race's block (its machine, laps, no CPUs, its rules) on the next course */
    if (s_for == FOR_SHUFFLE)
        app_w32(SIM_IMG_RACE + SIM_IMG_RACE_COURSE, s_for_course);
}

/* The race now shown draws again the pictures it draws once: each machine's shadow. The game draws a machine's
 * silhouette into the EFB and copies it to the 64x64 texture of its drop-shadow record (facts CAR_SHADOWS, racers x
 * CAR_SHADOW_SIZE) once, in its first drawing: the picture task fn_1_568F8 (shadowmap.c, CarShadowPreRend, made for
 * each record by fn_1_82724) returns at once while the record's +4 bit 0 says it is drawn (a record whose +0 bit 1 is
 * set draws it every frame). A background race's first drawing reaches no renderer (gfx.h: its stream is handed to no
 * sink), so Aurora never had that copy, and after the cut it read the texture from the arena's main memory, which no
 * copy ever wrote: a large blocky dark patch on the road under and behind each machine. With the bit cleared the
 * game's own task draws the silhouette again in the shown race's next drawing, which Aurora gets. */
static void shown_shadows_again(void)
{
    const uint32_t records = app_r32(SIM_MAIN_REL + SIM_CAR_SHADOWS), n = sim_img_machine_n();
    if (records < 0x80000000u || records >= 0x81800000u) {
        s_shadows_from = ~0u;
        return;
    }
    if (s_shadows_per_frame < 0) {
        const char *e = getenv("APP_SHADOWS_PER_FRAME");
        s_shadows_per_frame = e ? atoi(e) : SHADOWS_PER_FRAME;
    }
    if (s_shadows_from == 0)
        s_shadows_again = 0;
    app_races_picture_asked();
    /* (a share a frame: each is a machine drawn and copied, ~33 list calls; all 30 in the cut's first frame tripled its
     * drawing, the one frame the new race's picture came late. The cut's first frames lie under the menu's blend) */
    const uint32_t last = s_shadows_per_frame > 0 && n - s_shadows_from > (uint32_t)s_shadows_per_frame
                              ? s_shadows_from + (uint32_t)s_shadows_per_frame : n;
    const uint32_t before = s_shadows_again;
    for (uint32_t i = s_shadows_from; i < last; i++) {
        const uint32_t at = records + i * SIM_CAR_SHADOW_SIZE + 4u, done = app_r32(at);
        if (done & 1u)
            app_w32(at, done & ~1u), s_shadows_again++;
    }
    if (s_shadows_nowait && s_shadows_again != before)
        gfx_copy_waits_off();   /* (a live cut: asked for, not waited for; drawn again at the fade's end: fade_end) */
    s_shadows_from = last < n ? last : ~0u;
    if (s_shadows_from == ~0u)
        app_say("races: the shown race draws its machines' shadows again (%u of %u records were drawn in the background)",
                s_shadows_again, n);
}

static void hold_until_shown(const char *where);
void app_races_hold_gate(void) { hold_until_shown("its gate"); }
/* a race of the menu's (FOR_RACE): its field's end (app_frame). Its load's fields draw nothing; the first whole frame of
 * its course intro (the game's fade from black) is kept as the warm-up's, and it waits there: the cut shows the frame
 * after. Without layers (no Aurora with them) it waits at the first field its phase is the intro's. */
/* A race that waits at its GO instead (app_direct_race_to_go: a replay of the Replays page; the owner, 2026-11-17: the
 * demo stays on the screen and moving while the replay readies itself behind it, then the cut straight in at GO). It
 * races on in the background through its course intro and countdown, in the shown race's spare time, its frames not
 * drawn (app_races_bg_unseen: nobody sees them, as its frames under the menu's cover were not before); once the core
 * says its GO has come (app_direct_race_at_go) its frames are drawn again, and the first whole one is the warm-up's:
 * it waits there, two or three steps past its GO. */
int app_direct_race_to_go(void);
int app_direct_race_at_go(void);
int app_direct_race_to_gate(void);
int app_direct_race_solo(void);
int app_intro_skip(void);   /* app_direct.c: this race's course intro is skipped (the game's own skip, app-sites.tsv) */
/* (render1-vk165: a replay whose start a scene load covers waited at its GO undrawn, its own case of a frame drawn behind and shown at
 * the cut without the load's numbers; THE COVER, Aurora's sload.cpp, draws every frame of a world change under its command, so it
 * waits as every race behind does) */
static void race_field_end(void)
{
    race *b = &s_r[s_run];
    if (b->phase != R_LOADING)
        return;
    if (app_direct_race_solo())
        return;   /* (a Solo mode's race waits at its own gate, before its first phase: app_races_hold_first) */
    if (app_direct_race_to_gate()) {
        /* (a race of the lobby: on through its intro to its gate, app_races_gate_wait). One that ran already when this game
         * joined it (s_gate 3: a spectator's start, a rejoin) catches up behind the demo, its frames not drawn; once the
         * core says it has caught up (app_core_catching_up), its frames are drawn again and the first whole one is where
         * it waits for its cut, as at a go (app_races_gate_went) */
        if (s_gate == 3 && !app_core_catching_up() && app_world_change_cut_may()) {
            s_gate = 4;
            s_race_frames0 = gfx_layer_frames(2);
            app_say("races: the lobby's race has caught up behind the demo at copy %llu (step %u, %u fields): drawn again, "
                    "its cut at its next whole frame", copy_now(), app_r32(SIM_IMG_CONTROL + 124u), b->fields);
            if (gfx_layer_on())
                return;
        }
        if (s_gate == 4 && (!gfx_layer_on() || (gfx_layer_frames(2) > s_race_frames0 && gfx_layer_drawn(2))))
            app_races_gate_went();
        return;
    }
    if (app_direct_race_to_go()) {
        if (!s_race_go) {
            if (!app_direct_race_at_go())
                return;
            s_race_go = 1;
            s_race_frames0 = gfx_layer_frames(2);
            if (gfx_layer_on())
                return;
        }
        if (!gfx_layer_on() || (gfx_layer_frames(2) > s_race_frames0 && gfx_layer_drawn(2)))
            hold_until_shown("its GO");
        return;
    }
    if (app_intro_skip())
        return;   /* (its course intro skipped: on through the intro's last fields to its gate, where it waits: app_races_bg_countdown) */
    if (gfx_layer_on() ? gfx_layer_frames(2) > s_race_frames0 && gfx_layer_drawn(2) : app_r16(SIM_PHASE) == 0x27)
        hold_until_shown("its first picture");
}
/* a race whose course intro is skipped (app_direct.c app_intro_skip), behind the demo: the intro's fields up to its last
 * INTRO_DRAWN are seen by nobody (the course's fade from black, the wait for the game's skip to open, most of the closing
 * fade), so they are not drawn; its last ones are, so the frame it waits on at its gate is a whole drawn frame for the
 * warm-up (the course's pipelines), as a race of the lobby's. Drawn, ~176 fields took 1.9 s of slices with some of 77 ms
 * beside the paced demo (run p-b1s, 2026-11-19) */
enum { INTRO_DRAWN = 4 };
#define INTRO_LEFT SIM_BSS(0x26C28)   /* the course intro's countdown (fn_1_391F0; the gate is its last frame, 1) */
static int intro_unseen(void)
{
    return app_intro_skip() && !app_direct_race_to_go() && app_r16(SIM_PHASE) == 0x27 && (int32_t)app_r32(INTRO_LEFT) > INTRO_DRAWN;
}
/* the running race is the menu's race on its way to its GO in the background: its frames are seen by nobody (the core's
 * present sites, app_core.cpp app_present_draw; the game's worker, app_os.c). Not on a course whose drawing feeds the
 * step (the facts table's DRAWING_FEEDS_STEP: drawn there, into no renderer) */
int app_races_bg_unseen(void)
{
    if (app_race_background && view_of(s_run) >= 0) {   /* a view not visible, or a field between its drawn ones (every) */
        const struct view *w = &s_v[view_of(s_run)];
        const int every = t_runner ? w->every_run : w->every, visible = t_runner ? w->visible_run : w->visible;
        const int between = w->phase == APP_VIEW_RACING && every > 1 && w->fields % (uint32_t)every != 0;
        return (!visible || between) && !SIM_DRAWING_FEEDS_STEP(app_r32(SIM_IMG_RACE + SIM_IMG_RACE_COURSE));
    }
    return app_race_background && s_bg >= 0 && s_run == s_bg && s_for == FOR_RACE && s_r[s_bg].phase == R_LOADING &&
           ((!s_race_go && app_direct_race_to_go()) || s_gate == 3 || intro_unseen()) &&
           !SIM_DRAWING_FEEDS_STEP(app_r32(SIM_IMG_RACE + SIM_IMG_RACE_COURSE));
}
/* the track shuffle's next course (app_shuffle.h): its machine just past its start line, the race waits there */
void app_races_hold_line(void) { hold_until_shown("its start line"); }
/* a race of a Solo mode of the game's (app_solo.h): MD_GAME started, its first phase's init next (the phase machine's
 * site): it waits there, having drawn nothing, and its first frame as the shown race is the game's first of that phase */
void app_races_hold_first(void) { hold_until_shown("its first phase"); }
/* the shown race's memory, for the race behind it (a Solo mode's next race reads the cup's state there, in the shown
 * race's spare time: the shown race stands between its frames); NULL while the shown race is the running one */
const uint8_t *app_races_shown_bias(void) { return s_run == s_shown ? NULL : s_r[s_shown].arena.bias; }
/* the race waiting behind the shown one, at rest (ready, not running now): its memory, to read (the scene load's camera
 * reads its chase camera at its gate: menu.c "A scene load's camera"); NULL else */
const uint8_t *app_races_ready_bias(void) { return app_races_ready() ? s_r[s_bg].arena.bias : NULL; }
/* (render1-vk136) ... and a race of the lobby's that runs on behind the demo, unseen (s_gate 3 / 4: its go came before the world
 * change may cut): its memory, to read its camera as it is now (menu.c "A scene load's camera": the swing ends on the camera the
 * race has at the cut, not on one read before it ran on). A coroutine of the game's thread (make_background, never on a thread
 * of its own): read only where it gave the thread back between two whole steps (its relay's next frame, its catch-up's
 * steps: s_behind_whole), never at a give-back inside a step (the disc's work: run l2, its camera's state read with its mode
 * set and its record not yet, the eye at the world's origin, the swing turned 81 degrees for a frame); NULL else */
static int s_behind_whole;
/* (render1-vk157) ... and one on a race thread of its own (SPECTATE took the strip's race as it runs: app_races_view_take) the
 * same way: between two of its gos (not running beside this frame: bg_running), where its last slice gave the thread back
 * between whole steps (s_behind_whole, written by that thread before its done, read after it: rt_busy's acquire). It had
 * no read before the cut: the spectated race's cut jumped to its camera, 22.7 degrees (session 4's SPECTATE, frame 1906) */
const uint8_t *app_races_behind_bias(void)
{
    return s_bg >= 0 && !app_race_background && !bg_running() && s_for == FOR_RACE && s_gate == 3 && s_behind_whole
               ? s_r[s_bg].arena.bias : NULL;
}
/* the running background race waits from here (hold_ready), and is the shown race again (hold_shown) */
static void hold_ready(const char *where)
{
    race *b = &s_r[s_run];
    __atomic_store_n(&b->phase, R_READY, __ATOMIC_RELAXED);
    s_textures_sent = 0;
    gfx_next_textures_go(b->arena.bias + SIM_ARENA_RAM);
    app_say("races: the background race is ready at %s: %u fields, %u slices, %.0f ms in them (the longest %.1f ms, "
            "%u more than 8 ms past their budget), %.0f ms since it was made; the process holds %.0f MiB; its clock %llu", where, b->fields,
            b->slices, b->cpu * 1e3, b->longest * 1e3, b->over, (now_s() - b->t0) * 1e3, resident_mib(),
            (unsigned long long)app_time());
    app_disc_mark(&app_the_disc, "a course switch's race at its gate");
}
static void hold_shown(void);
static void hold_until_shown(const char *where)
{
    race *b = &s_r[s_run];
    hold_ready(where);
    while (b->phase != R_SHOWN) {
        s_where = where, yield_to_shown();
        if (s_race_leave == 1 && s_run == s_bg && s_for == FOR_RACE)
            race_leave_here();   /* (never returns) */
    }
    hold_shown();
}
/* A race of the lobby waits for its go behind the demo (app_direct_race_to_gate; app_step.c's race-start gate). Before,
 * it was cut to at its first picture and then stood at its gate, on the course intro's last frame, in a loop on the
 * game's thread until every game of the match had loaded and the relay said go: a still picture and a window that
 * answered nothing, for as long as the slowest game took. Now it runs on through its intro (cut short, as an online
 * race's is) behind the demo, says ready at its gate and waits there for the go: each frame of the shown demo gives it
 * a short slice in which it serves its relay once (app_races_gate_wait, from the gate's loop) and gives the thread
 * back. It is warmed meanwhile (app_races_race_warm). When the go has come (app_races_gate_went) the cut is made in
 * that same frame (app_races_frame), and the race's first step is its first frame as the shown race: the countdown.
 * s_gate: 0 none, 1 it waits at its gate for its go (run a slice a frame), 2 its go has come (the cut is due).
 * A race that runs already when this game joins it (a spectator's start of a race under way, a rejoin: the core holds its
 * board at LOADING until it has caught up, rejoin.cpp CatchingUpOrLive) is not cut to at its go: it races on behind the
 * demo, its catch-up's steps in the shown race's spare time and its frames not drawn (app_races_bg_unseen), until the
 * core says it has caught up (race_field_end); then it is cut to as at a go. The player watches the demo and the lobby's
 * page meanwhile, never a picture racing by. s_gate 3: catching up; 4: caught up, drawn again, its cut at its next
 * whole frame. */
int app_races_bg_gate(void) { return app_race_background && s_run == s_bg && s_for == FOR_RACE && app_direct_race_to_gate(); }
/* A race of the menu's whose course intro is skipped (app_direct.c app_intro_skip; owner 2026-11-19) runs on behind the
 * demo through the intro's last fields, as a race of the lobby does, and waits at its gate (the intro's last frame:
 * app_step.c core_session) instead of at its first picture, which would show the course's fade from black and at once
 * the intro's closing fade. Its cut so shows its first step: the countdown, as a race of the lobby's */
int app_races_bg_countdown(void)
{
    return app_race_background && s_run == s_bg && s_for == FOR_RACE && !app_direct_race_to_gate() && !app_direct_race_to_go() &&
           !app_direct_race_solo() && app_intro_skip();
}
/* ... and when a scene load covers its start (app_sceneload.c; the owner, 2026-11-19: "the machine also loads in"): the
 * race's first two steps' frames have the course intro's TV camera and draw no machine (run s2-dim, frames 887-888: the
 * anchor not drawn), and the machine must be on screen in every picture from START to the end. So it does not wait at
 * its gate: it takes its go behind the demo and runs its first steps unseen, as its intro's fields, and waits at its first
 * frame whose camera is the race's chase camera, which draws the machine (app_races_hold_scene_load, app_step.c), one
 * countdown step into it. Shown, it runs on from there: its cut's frame runs its next step (app_sceneload.c, since the owner's
 * "the race is never held") */
int app_races_bg_scene_load(void) { return app_races_bg_countdown() && app_sceneload_wanted(); }
void app_races_hold_scene_load(void) { hold_until_shown("its first frame with the machine drawn"); }
/* (render1-vk145) A demo race behind the menu (the menu's next course, FOR_DEMO; the way back's, FOR_BACK) is not shown from its
 * gate: its machine is put down there a little above the road and at its step 2 drops onto it and bounces on its suspension
 * (~0.25 units, ~100 px under the menu's follow camera, a few steps), the jolt the hand-over check counted after every QUIT
 * and course switch. It takes its go behind the demo and runs on, drawn into no renderer, until its machine rests (its
 * drawn body's height over the road and its tilt off the road's normal: no second difference over the SETTLE_* limits for
 * SETTLE_QUIET steps running, from step
 * SETTLE_FROM; at most SETTLE_CAP steps), and waits at that step's start instead: shown, the menu's race starts settled.
 * Presentation only: the demo is no recording, and its steps are the ones it took (later shown, never other) */
enum { SETTLE_FROM = 3, SETTLE_QUIET = 4, SETTLE_CAP = 90 };
#define SETTLE_EPS 0.01f         /* units a step per step: its height over the road's second difference (the drop and bounce:
                                  * 0.05-0.19 at steps 3-17, under 0.01 from step 18, run b2b on course 24) */
#define SETTLE_TURN_EPS 0.05f    /* its tilt off the road's normal, the second difference (radians a step per step: a driven
                                  * machine rocks 0.005-0.04 for ever, run b2b; only a landing's rock is over this) */
typedef struct { uint32_t race, n, quiet; float h[3], u[3][3]; } settle_state;
static settle_state s_settle, s_boot_settle;
/* one step of the settle's watch (machine 0's drawn body): 1 once it rests, or at its cap */
static int races_settle_step(settle_state *st, const char *who)
{
    const uint32_t m = sim_img_machine_n() ? sim_img_machine(0) : 0, step = app_r32(SIM_IMG_CONTROL + 124u);
    if (m < 0x80000000u || m >= 0x81800000u)
        return 0;
    float pose[12], up[3], at[3], n[3];
    for (int i = 0; i < 12; i++)
        pose[i] = sim_gf(m + 0x14C + 4u * (uint32_t)i);
    for (int i = 0; i < 3; i++)
        at[i] = sim_gf(m + 0x1D4 + 4u * (uint32_t)i), n[i] = sim_gf(m + 0x1BC + 4u * (uint32_t)i);
    const float l = sqrtf(pose[1] * pose[1] + pose[5] * pose[5] + pose[9] * pose[9]), ln = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (!(l > 1e-6f) || !(ln > 0.5f && ln < 1.5f) || !(sim_gf(m + 0x1C8) > 0))
        return 0;   /* (no road in reach under it: not at rest) */
    for (int i = 0; i < 3; i++)
        up[i] = pose[4 * i + 1] / l - n[i] / ln;   /* (its tilt off the road's normal) */
    /* its height over the road under it (the ground query's point and normal, M+0x1D4 / +0x1BC) */
    const float h = ((pose[3] - at[0]) * n[0] + (pose[7] - at[1]) * n[1] + (pose[11] - at[2]) * n[2]) / ln;
    memmove(st->h + 1, st->h, 2 * sizeof(float)), memmove(st->u[1], st->u[0], 2 * sizeof st->u[0]);
    st->h[0] = h, memcpy(st->u[0], up, sizeof up);
    if (++st->n < 3)
        return 0;
    float dh = fabsf(st->h[0] - 2 * st->h[1] + st->h[2]), du = 0;
    for (int i = 0; i < 3; i++) {
        const float d = st->u[0][i] - 2 * st->u[1][i] + st->u[2][i];
        du += d * d;
    }
    du = sqrtf(du);
    st->quiet = step >= SETTLE_FROM && dh <= SETTLE_EPS && du <= SETTLE_TURN_EPS ? st->quiet + 1 : 0;
    if (getenv("APP_SETTLE_LOG"))
        app_say("races: %s settles: step %u, its height over the road %.4f (a second difference of %.4f), its tilt's %.5f%s", who, step, h, dh,
                du, st->quiet ? " (quiet)" : "");
    if (st->quiet < SETTLE_QUIET && step < SETTLE_CAP)
        return 0;
    app_say("races: %s has %s at step %u (course %u)", who, st->quiet >= SETTLE_QUIET ? "settled" : "not settled by its cap",
            step, app_r32(SIM_IMG_RACE + SIM_IMG_RACE_COURSE));
    return 1;
}
int app_races_bg_settles(void)
{
    return app_race_background && s_bg >= 0 && s_run == s_bg && (s_for == FOR_DEMO || s_for == FOR_BACK) &&
           s_r[s_bg].phase == R_LOADING;
}
int app_races_bg_settled(void)
{
    if (!app_races_bg_settles())
        return 0;
    const race *b = &s_r[s_bg];
    if (s_settle.race != b->id)
        memset(&s_settle, 0, sizeof s_settle), s_settle.race = b->id;
    return races_settle_step(&s_settle, "the demo race behind");
}
/* (render1-vk145) ... and the boot's own demo, the shown race from its first step (the menu over it from its go): its machine
 * drops and settles over its first ~20 steps under the menu's first camera (a 0.42-unit step at frame 134, and the game's
 * camera for a frame before the menu's). Its frames are drawn under the start's cover, which is asked to lift only once it
 * rests (app_menu.c veil_show, render1-vk149: not drawing them at all left the scene's first forms to after the lift): the
 * first picture is the menu's over the machine at rest. s_boot: 0 before the boot demo's go, 1 settling, 2 done (never again in the process) */
static int s_boot;
void app_races_boot_go(void)
{
    if (s_boot == 0 && !app_race_background)
        s_boot = 1, memset(&s_boot_settle, 0, sizeof s_boot_settle);
}
void app_races_boot_step(void)
{
    if (s_boot == 1 && !app_race_background && races_settle_step(&s_boot_settle, "the boot's demo race"))
        s_boot = 2;
}
int app_races_boot_unseen(void) { return s_boot == 1 && !app_race_background; }
void app_races_hold_settled(void) { hold_until_shown("its machine at rest"); }
int app_races_gate_gone(void) { return s_gate == 2; }
/* It says ready to the relay only once it is warm (its textures sent and its warm-up's frame drawn hidden, as the track
 * shuffle's next course waits for: app_races_shuffle_ready), so the go can be its cut in that frame. Said ready at once,
 * a game whose load was the match's last had its go before its textures and warm-up (a paced run: the cut 6 frames past
 * the go, the race's first steps late against the relay's clock). A warm-up that does not come is not waited for past
 * its cap and two seconds */
int app_races_gate_warm(double waited_s)
{
    const int warm = app_races_ready() && (!live_on() || (s_fade == FADE_WARM && s_warm_done));
    if (!warm && waited_s < WARM_CAP_S + 2.0)
        return 0;
    app_say("races: the lobby's race at its gate is %s at copy %llu, %.0f ms after it got there: it says ready to the relay "
            "(the world change's way out from here)", warm ? "warm" : "not warm in time", copy_now(), waited_s * 1e3);
    __atomic_store_n(&s_gate_said, 1, __ATOMIC_RELAXED);
    return 1;
}
void app_races_gate_wait(void)
{
    race *b = &s_r[s_run];
    if (b->phase == R_LOADING)
        hold_ready("its gate, for the relay's go"), s_gate = 1;
    s_where = "its gate", yield_to_shown();
    if (s_race_leave == 1 && s_run == s_bg && s_for == FOR_RACE)
        race_leave_here();   /* (never returns) */
}
/* ... and its frames while it catches up run up to 31 steps each (the core's catch-up, schedule.cpp RETURN_CATCH_UP):
 * between two of them the thread goes back to the shown race once the slice is used (app_step.c extra_steps_run), so a
 * frame of many steps never holds the demo's frame, as a Garage job's steps give it back (garage_job_step) */
void app_races_catch_up_step(void)
{
    if (app_race_background && s_run == s_bg && s_for == FOR_RACE && s_gate == 3 && now_s() >= s_slice_end)
        s_behind_whole = 1, give_back("its catch-up's steps"), s_behind_whole = 0;
}
/* (render1-vk127) ... and one that runs on behind the demo, unseen (s_gate 3: the go came before the world change may cut, or
 * a race joined that runs already): its frames never wait for the relay inside its slice. Through the countdown an online
 * race is lockstep, each frame's step waiting for the relay's next official frame (the core's WaitFor); a race behind at
 * real time is always at that edge, so each slice slept through the relay's ticks (53-61 ms, run lt3: the demo's frames
 * 35-40 a second for 2 s). Now its frame waits before the hook (app_step.c, app_core_relay_frame_here), the thread back
 * to the shown race until the next slice: the same wait, outside the core. (A frame that stood behind the demo instead
 * broke the race's exactness from step 0: runs lt4b / lt5's replays, 5500+ steps differed.) (render1-vk160) And so do its
 * frames once caught up (s_gate 4: drawn behind the demo until its first whole frame, race_field_end), still a race beside
 * the shown one: there a frame that stood ran its step anyway, on the step before's row (THE STAND CHECK, walk t1a: steps
 * 860-862 and 1629-1630 of the watched race) */
int app_races_behind_unseen(void)
{
    return app_race_background && s_run == s_bg && s_bg >= 0 && s_for == FOR_RACE && (s_gate == 3 || s_gate == 4);
}
void app_races_wait_behind(void)
{
    s_behind_whole = 1, give_back("its relay's next frame"), s_behind_whole = 0;
    if (s_race_leave == 1 && s_run == s_bg && s_for == FOR_RACE)
        race_leave_here();   /* (never returns) */
}
/* the lobby's race said ready (the shown thread's world change begins its way out from that frame) */
int app_races_gate_said(void) { return __atomic_load_n(&s_gate_said, __ATOMIC_RELAXED); }
void app_races_gate_went(void)
{
    race *b = &s_r[s_run];
    /* (a race that runs already catches up behind the demo, unseen; and a go that comes before the world change's cut may
     * (its way out not over: this game was the last ready, the go at once) runs the race on the same way, unseen, in real
     * time from the go, until it may: never held, no step late; race_field_end then draws it again and cuts at its next
     * whole frame) */
    const int catching = app_core_catching_up();
    if (s_gate != 4 && (catching || !app_world_change_cut_may())) {
        b->phase = R_LOADING;   /* (run on in the shown race's spare time: app_races_frame) */
        s_gate = 3;
        app_say("races: the relay's go came behind the demo at copy %llu %s: it runs on behind the demo, its frames not drawn",
                copy_now(), catching ? "for a race that runs already (it catches up)" : "before the world change's way out is over");
        return;
    }
    const int caught_up = s_gate == 4;
    if (b->phase == R_LOADING)
        hold_ready(caught_up ? "its race, caught up with" : "its gate, its go already there");
    s_gate = 2;
    app_say("races: %s behind the demo at copy %llu: the cut in this frame", caught_up ? "the race caught up with" : "the relay's go came",
            copy_now());
    while (b->phase != R_SHOWN) {
        s_where = "its go", yield_to_shown();
        if (s_race_leave == 1 && s_run == s_bg && s_for == FOR_RACE)
            race_leave_here();   /* (never returns) */
    }
    s_gate = 0;
    __atomic_store_n(&s_gate_said, 0, __ATOMIC_RELAXED);
    hold_shown();
}
__attribute__((weak)) void menu_emblems_shown(void);   /* menu_emblem.c */
__attribute__((weak)) void garage_races_shown(void);   /* menu_garage.c */
static void hold_shown(void)
{
    /* a live cut: the outgoing race's first two fields before this race's first frame draws. A race's frame goes to the
     * GP at its next field's start (fn_8006FD1C, the FIFO's swap): after these its first frame past its last shown one
     * is whole, and this frame lays it (the kept picture stood still over the new race's first pictures before) */
    if (s_fade == FADE_LIVE && s_old_first)
        live_frame();
    /* the menu's first-frame words for this race now, before it draws: this frame resumed here, past app_mode_hook, where they
     * come in every other frame (the followed seat's emblems, menu_emblems_shown; its paint, garage_races_shown: the stock
     * colours and no emblems showed for one picture before, 2026-11-20). Presentation only */
    if (menu_emblems_shown)
        menu_emblems_shown();
    if (garage_races_shown)
        garage_races_shown();
    s_cut_t[4] = now_s();
    s_shadows_from = 0;
    s_shadows_nowait = s_fade == FADE_LIVE;
    shown_shadows_again();   /* (the first share; the rest in the frames after: app_races_frame) */   /* (shown now: this race's bias, its drawing goes to Aurora from here) */
    s_cut_t[5] = now_s();
}

/* the old race freed the frame after its cut or fade: its arena once Aurora has decoded its last frames (free_race,
 * gfx_retire; they read that memory: GX_AURORA_RAM_BASE comes after them) */
static void free_dying(void)
{
    if (s_dying < 0 || app_race_background)
        return;
    if (s_dying_live)
        gfx_layer_drop(s_r[s_dying].arena.bias + SIM_ARENA_RAM);
    s_dying_live = 0;
    free_race(s_dying);
    app_seam_part("the old race freed", s_free_ms / 1e3);
    app_say("races: the old race is freed in %.2f ms, its memory once Aurora has decoded past it (the process holds %.0f MiB)", s_free_ms,
            resident_mib());
    s_dying = -1;
}

/* the host's buffers a race's modules allocated (their pointers are in its state, loaded now) */
void app_sound_race_free(void);
void app_fresh_race_free(void);
void app_dvd_race_free(void);
void app_races_free_state(void)
{
    app_sound_race_free();
    app_fresh_race_free();
    app_dvd_race_free();
}

/* the coming race at its gate, once it waits: warm at once (nogx11, main's decision B: the renderer prepares every pipeline up
 * front, behind the start's preparing screen: nothing is left to warm, no hidden frame is sent, nothing is waited for; render1-vk79
 * removed the hidden warm-up it replaced: gfx_prepared_up_front() is 1 with every renderer there is) */
/* (render1-vk167, what-made-it-run.md 15) THE CUT CHECK, where the coming race is first drawn (its warm-up, or its cut): its model files
 * were told to the renderer while it waited at its gate (sim_rules_geom.c sim_geom_copies_behind, a share a frame), so that frame decodes
 * none of them ("a cut never makes the renderer do work the wait before it could have done"). Said once a race; FAILURE: files left
 * for the cut (the renderer decodes them in that frame), or none told behind (a cut with nothing prepared) */
void sim_geom_behind_counts(const void *race_bias, unsigned long long out[6], int shown);   /* sim_rules_geom.c */
static unsigned s_cut_checked;   /* (the race last said) */
static void cut_check(const char *at, int shown)
{
    if (s_bg < 0)
        return;
    unsigned long long c[6];
    sim_geom_behind_counts(s_r[s_bg].arena.bias, c, shown);
    if (s_cut_checked == s_r[s_bg].id)
        return;
    s_cut_checked = s_r[s_bg].id;
    app_say("races: THE CUT CHECK (render1-vk167): %s (race #%u): its model files told behind %llu (%.1f MiB) over %llu frames, the most "
            "in a frame %.1f MiB; left for the cut %llu (%.1f MiB): %s", at, s_r[s_bg].id, c[2], c[3] / 1048576.0, c[4], c[5] / 1048576.0,
            c[0], c[1] / 1048576.0, c[0] ? "FAILURE" : c[2] ? "PASS" : "PASS (no model file of its own to tell)");
}
static void warm_begin(void)
{
    cut_check("its warm-up", 0);
    if (live_on() && s_fade == FADE_NONE && s_old < 0) {
        s_fade = FADE_WARM, s_warm_done = 1;
        app_say("races: the coming race needs no warm-up at copy %llu (every pipeline prepared up front): the fade starts",
                copy_now());
    }
}

void app_races_want_cut(int may)
{
    if (!may) {
        if (s_showing == 1 && app_races_show_cancel)
            app_races_show_cancel();
        s_showing = 0, app_races_cut_due = 0;
        if (s_fade == FADE_WARM)
            s_fade = FADE_NONE;   /* (the warm-up stops; the coming race waits on at its gate) */
        return;
    }
    if (!app_races_ready())
        return;
    /* (2: no warm-up: its frame is sent from the shown race's drawing, and the caller's shown race draws no more, the
     * way back's at its title request) */
    if (may != 2)
        warm_begin();
    else if (s_fade == FADE_WARM)
        s_fade = FADE_NONE;
    /* the demo's course switch (the menu's, the lobby's course) is the one world change (app_sceneload.h: APP_WORLD_MENU;
     * a drive's quicker load while the player drives): it begins once the coming race is warm, and the cut is a plain one
     * in the void's middle, never the live fade (-1: nothing drawn, a plain cut) */
    if (s_for == FOR_DEMO && may != 2) {
        int app_menu_driving(void);   /* app_menu.c */
        const int warm = s_fade != FADE_WARM || s_warm_done;
        const int r = app_world_change(APP_WORLD_MENU, -1, app_menu_driving() ? APP_WHOLE_BY_QUICK : APP_WHOLE_BY_READY, warm);
        if (r >= 0) {
            if (r == 1)
                app_world_change_cut(), s_showing = 2, app_races_cut_due = 1;
            return;
        }
    }
    /* (a race of the menu's: a plain cut, no switch of the menu's to play: the menu leaves at its cut) */
    if (!s_showing && (s_fade != FADE_WARM || s_warm_done))
        s_showing = s_for != FOR_RACE && s_for != FOR_BACK && app_races_show_start && app_races_show_start() ? 1 : 2;
    app_races_cut_due = 1;
}

void app_races_cut(void)
{
    if (!app_races_cut_due || !app_races_ready() || app_race_background)
        return;
    if (s_fade == FADE_WARM && !s_showing)
        return;   /* (still warming: app_races_want_cut starts the fade) */
    if (s_showing == 1 && app_races_show_kept && !app_races_show_kept())
        return;   /* (the menu's circle has not reached its blend: the old race's picture is not kept yet) */
    app_races_cut_due = 0;
    s_cut_t[0] = now_s();
    const int live = s_fade == FADE_WARM && s_showing == 1;   /* (the menu lays it: without the menu, a plain cut) */
    if (s_showing == 1 && app_races_show_cut)
        app_races_show_cut();
    s_showing = 0;
    /* what the menu holds in the old race's tables (the Garage's stand, its live swap, the emblems) given back while
     * that race is still the one running: the new race has none of it (app_menu.c, app_menu_races_leaving) */
    if (app_races_leaving)
        app_races_leaving();
    s_cut_t[1] = now_s();
    race *o = &s_r[s_shown], *n = &s_r[s_bg];
    const int shuffle = s_for == FOR_SHUFFLE;
    if (shuffle)
        app_shuffle_take();   /* (the player's machine, the outgoing race still the one running) */
    if (s_for == FOR_RACE) {
        void app_direct_race_cut(void);   /* app_direct.c: the menu's race is the shown one from here (the core's too) */
        app_direct_race_cut();
        s_for = FOR_DEMO;
    }
    /* (START off a watched race: the race shown goes on as a view, on its own thread, the shown role handed to the demo's) */
    const int keep = s_for == FOR_BACK && s_keep_view >= 0 && t_rt && t_rt->own && o->rt == t_rt && n->rt && n->rt != t_rt;
    if (s_for == FOR_BACK) {
        void app_direct_back_cut(void);   /* app_direct.c: the demo is the shown race again from here */
        app_direct_back_cut();
        s_for = FOR_DEMO;
    }
    /* (the presentation part is one block in every arena: nothing to copy, nothing copied ahead) */
    if (live)
        gfx_layer_fork(o->arena.bias + SIM_ARENA_RAM);   /* (the outgoing race's GX state, as Aurora has it now) */
    gfx_layer_hand_over(2);   /* (the copies its frame being filled was given, before the rest of that frame: gfx_dev.c) */
    gfx_layer_forget(2);
    cut_check("its cut", 1);
    /* Aurora: main memory is the new arena's from here on in the stream, and all of it new */
    gfx_move_ram(n->arena.bias + SIM_ARENA_RAM);
    app_core_cut();   /* (the new race's frame resumes past its tick: its pictures between are held ones) */
    if (shuffle) {
        /* the track shuffle: the session's race goes on in the new arena. Its data window is the shown race's (the core's
         * words, the bundle's image, the input ring, the step), and the practice's undo log begins again on its memory */
        uint8_t block[SIM_IMG_RACE_SIZE];   /* (its own race block kept: its course is the new one) */
        memcpy(block, n->arena.bias + SIM_IMG_RACE, sizeof block);
        memcpy(n->arena.bias + SIM_ARENA_WINDOW, o->arena.bias + SIM_ARENA_WINDOW, SIM_ARENA_WINDOW_SIZE);
        memcpy(n->arena.bias + SIM_IMG_RACE, block, sizeof block);
        app_core_course_moved();
        s_for = FOR_DEMO;
    }
    s_fade_s = shuffle ? SHUFFLE_FADE_S : FADE_S;
    s_cut_t[3] = now_s();
    n->phase = R_SHOWN;
    if (live) {   /* the outgoing race races on behind, drawn and heard, until it has faded (live_frame) */
        o->phase = R_FADING;
        o->cpu = 0, o->slices = 0, o->longest = 0;
        s_old = s_shown, s_fade = FADE_LIVE, s_fade_t0 = fade_now(), s_fade_amount = 1, s_kept_scale = 1, s_old_first = 1;
        /* (Aurora keeps the outgoing race's copies at its own keys through the fade, GXAurora.h GX_AURORA_LAYER_DROP:
         * its shadows' pictures are its own still. APP_OLD_SHADOWS=1: drawn again in its frames, the way before) */
        s_old_shadows = getenv("APP_OLD_SHADOWS") ? 0 : ~0u;
        void app_sound_live_fade(double seconds);
        app_sound_live_fade(s_fade_s);
    } else if (keep) {
        s_fade = FADE_NONE;
        keep_as_view(s_keep_view);   /* (the old race is view v from here: its slot moved, its thread its runner at rt_pass) */
    } else {
        o->phase = R_DYING;
        s_dying = s_shown, s_dying_live = 0;
        s_fade = FADE_NONE;
    }
    s_keep_view = -1;
    const int old = s_shown;
    s_shown = s_bg;
    s_bg = -1;
    s_cuts++;
    gfx_counts gc;
    gfx_get_counts(&gc);
    app_say("races: the cut %u at copy %llu: the new race is shown, the old one %s", s_cuts,
            (unsigned long long)gc.xfb_copies, live ? "races on behind it and fades out" : keep ? "goes on as a view" : "is freed");
    (void)old;
    if (n->rt && n->rt != t_rt)
        rt_pass();      /* (the new race shown by its own thread from here; back here as the outgoing race, its go) */
    else
        run(s_shown);   /* (back here only as the outgoing race of a live fade: its frame ends, app_frame returns) */
    /* (or as the race kept as a view, on its runner: its frame ends as a view's, app_frame returns) */
    if (s_run != s_old && view_of(s_run) < 0)
        app_fail("races: the old race ran again after its cut");
}

/* ---- the live fade: the outgoing race a field a frame, drawn as layer 1 (gfx.h), until it has faded ---- */
static float smooth01f(float x) { x = x < 0 ? 0 : x > 1 ? 1 : x; return x * x * (3 - 2 * x); }
/* The outgoing race's first fields, before the new race's first frame draws (app_races_hold_gate, live_frame) */
static void live_frame(void)
{
    const double t = fade_now() - s_fade_t0;
    if (t >= s_fade_s) {
        fade_end("faded");
        return;
    }
    s_fade_amount = 1.0f - smooth01f((float)(t / s_fade_s));
    if (s_fade_amount < FADE_STOP)
        return;   /* (no longer drawn: its last picture is laid on, fading) */
    s_slice_end = now_s();   /* (one field: it gives the thread back at its field's end) */
    const double t0 = now_s();
    race *o = &s_r[s_old];
    /* (its first fields, before the new race's first frame draws: until a frame of it past its last shown one is whole,
     * three at most; then one a frame) */
    int n = 0;
    while (n < (s_old_first ? 3 : 1)) {
        run_sync(s_old, now_s()), n++;
        if (s_old_first && gfx_layer_drawn(1))
            break;
    }
    if (s_old_first && getenv("APP_RACES_LOG"))
        app_say("races: the outgoing race's first frame past its last shown one is whole after %d fields (%.1f ms)", n,
                (now_s() - t0) * 1e3);
    s_old_first = 0;
    const double d = now_s() - t0;
    app_seam_part("the old race's fading field", d);
    o->cpu += d, o->slices++;
    if (d > o->longest)
        o->longest = d;
    app_races_slice_s = d;
}

/* the fade over (or cut short): the outgoing race freed once Aurora has drawn past its last layer */
static void fade_end(const char *why)
{
    if (s_fade != FADE_LIVE || s_old < 0)
        return;
    race *o = &s_r[s_old];
    o->phase = R_DYING;
    s_dying = s_old, s_dying_live = 1;
    app_say("races: the outgoing race (race #%u) has %s at copy %llu after %.2f s: it ran %u fields behind the new one (a field a "
            "frame while it is drawn), %.1f ms a field (the longest %.1f ms)", o->id, why, copy_now(), fade_now() - s_fade_t0, o->slices, o->slices ? o->cpu * 1e3 / o->slices : 0.0,
            o->longest * 1e3);
    s_old = -1, s_fade = FADE_NONE, s_fade_amount = -1, s_old_shadows = ~0u;
    app_core_layer_forget();
    if (s_shadows_nowait && s_shadows_from == ~0u)
        s_shadows_from = 0;   /* (the shown race's shadow pictures again, waited for now) */
    s_shadows_nowait = 0;
    gfx_layer_forget(1);
}

/* the shown race's drawing's start (gfx.h gfx_set_frame_layers): the coming race's warm-up frame, or the outgoing
 * race's last frame; then the EFB copied (and cleared) for the menu to lay (app_races_layer_kept) */
void (*app_races_layer_kept)(int scale);
int (*app_races_layer_ready)(void);
uint32_t (*app_races_layer_flags)(void);   /* the menu's: the outgoing race's host kind and followed machine */
static unsigned s_layer_unready;   /* shown frames of a warm-up or fade whose layer the menu could not take (said) */
/* the layer 1 frame each shown frame's drawing carried (gfx_layer_frames when sent), by the program's frame number: a request
 * for high refresh's pictures between is made at a frame's drawing for the frame before's copy (app_core.cpp Redraw) */
enum { LAYER_KEYS = 8 };
static struct { uint64_t frame; uint32_t key; } s_layer_keys[LAYER_KEYS];
uint64_t app_frame_number(void);
uint32_t app_races_layer_key(uint64_t frame)
{
    const int k = (int)(frame % LAYER_KEYS);
    return s_layer_keys[k].frame == frame ? s_layer_keys[k].key : 0;
}
static void fade_layers(void);
static void views_layers(void);
static void frame_layers(void)
{
    if (app_race_background)
        return;
    fade_layers();
    views_layers();
}
static void fade_layers(void)
{
    const uint64_t frame = app_frame_number();
    s_layer_keys[frame % LAYER_KEYS].frame = frame, s_layer_keys[frame % LAYER_KEYS].key = 0;
    if (!app_races_layer_kept || !app_races_layer_ready || !app_races_layer_ready()) {
        if (s_fade != FADE_NONE && !s_layer_unready++)
            app_say("races: a layer not sent at copy %llu: the menu cannot take it (%s)", copy_now(),
                    !app_races_layer_ready ? "no menu" : "the menu's drawing not ready");
        return;   /* (no copy to clear the EFB after it: no layer) */
    }
    int sent = 0, scale = 1;
    if (s_fade == FADE_WARM && s_bg >= 0)
        return;   /* (nogx11: no warm-up frame: every pipeline prepared up front) */
    if (s_fade == FADE_LIVE && s_old >= 0 && s_fade_amount >= FADE_STOP) {
        scale = s_fade_amount < FADE_HALF ? 2 : 1;
        const uint32_t f = app_races_layer_flags ? app_races_layer_flags() : 0xFF000000u;
        sent = gfx_layer_send(1, s_r[s_old].arena.bias + SIM_ARENA_RAM, (uint32_t)scale << 16 | f);
        if (sent)
            s_layer_keys[frame % LAYER_KEYS].key = (uint32_t)gfx_layer_frames(1);
    }
    static int dbg = -1;
    if (dbg < 0)
        dbg = getenv("GFX_LAYER_DEBUG") != NULL;
    if (dbg && s_fade != FADE_NONE)
        fprintf(stderr, "races layer debug: fade %d sent %d scale %d amount %.3f copy %llu, layer 1 frames %llu\n", s_fade, sent,
                scale, s_fade_amount, copy_now(), (unsigned long long)gfx_layer_frames(1));
    if (sent) {
        if (app_races_layer_kept)
            app_races_layer_kept(scale);
        if (s_fade == FADE_LIVE)
            s_kept_scale = scale;
    }
}
/* the menu's lay of the outgoing race: its amount (-1 no fade) and the scale of the picture kept */
float app_races_fade_amount(int *scale)
{
    *scale = s_kept_scale;
    return s_fade == FADE_LIVE ? s_fade_amount : -1.0f;
}

/* the outgoing race's machines' shadows drawn again in its own frames (as the new race's: shown_shadows_again): the
 * cut moved the copies Aurora kept at its addresses to the new race's (GX_AURORA_RAM_BASE), so its layer had none */
static void old_shadows_again(void)
{
    const uint32_t records = app_r32(SIM_MAIN_REL + SIM_CAR_SHADOWS), n = sim_img_machine_n();
    if (records < 0x80000000u || records >= 0x81800000u) {
        s_old_shadows = ~0u;
        return;
    }
    const uint32_t last = n - s_old_shadows > SHADOWS_PER_FRAME ? s_old_shadows + SHADOWS_PER_FRAME : n;
    for (uint32_t i = s_old_shadows; i < last; i++) {
        const uint32_t at = records + i * SIM_CAR_SHADOW_SIZE + 4u, done = app_r32(at);
        if (done & 1u)
            app_w32(at, done & ~1u);
    }
    s_old_shadows = last < n ? last : ~0u;
}

/* the shown race's id (which 0) or the background race's (1, 0 none) */
uint16_t app_races_id(int which)
{
    if (which == 0)
        return s_r[s_shown].id;
    const int phase = s_bg >= 0 ? __atomic_load_n(&s_r[s_bg].phase, __ATOMIC_RELAXED) : R_NONE;   /* (its own thread's word) */
    return phase != R_NONE && phase != R_DYING ? s_r[s_bg].id : 0;
}

/* ---- instances: owners for the handles the menu keeps (README-instances.md, "Handles with owners"; menu_inst.h) ---- */
uint32_t app_inst_now(void)
{
    const race *r = &s_r[s_run];
    return (uint32_t)r->id << 16 | r->epoch;
}

/* 1 the instance exists at that epoch, 2 it exists and its memory was reset since, 0 it is gone (a dying race's
 * handles are dead from its cut on) */
int app_inst_alive(uint16_t id, uint16_t epoch)
{
    for (int i = 0; i < SLOTS; i++)
        if (s_r[i].id == id && s_r[i].phase != R_NONE && s_r[i].phase != R_DYING && s_r[i].phase != R_FADING)
            return s_r[i].epoch == epoch ? 1 : 2;
    return 0;
}

int app_inst_slot(void) { return s_run; }
int app_inst_kind(uint16_t id) { return id && id == s_r[GARAGE].id ? APP_INST_GARAGE : APP_INST_RACE; }

const char *app_inst_name(uint16_t id, char *out, unsigned n)
{
    snprintf(out, n, "%s #%u", app_inst_kind(id) == APP_INST_GARAGE ? "garage" : "race", id);
    return out;
}

void app_inst_new_epoch(void)
{
    race *r = &s_r[s_run];
    r->epoch++;
    if (app_verbose)
        app_say("inst: %s #%u reset in place: epoch %u, its handles from before dead", s_run == GARAGE ? "garage" : "race",
                r->id, r->epoch);
}

/* a refused use of a handle (menu_inst.c): one line; APP_INST_STRICT=1 (the tests, the start check) stops there */
void app_inst_refused(const char *line)
{
    static int strict = -1;
    if (strict < 0) {
        const char *e = getenv("APP_INST_STRICT");
        strict = e && e[0] == '1';
    }
    if (strict)
        app_fail("%s (APP_INST_STRICT=1)", line);
    app_say("%s", line);
}

/* ---- A real race runs alone (app_alone.h) ----
 * on: 1 from a race's ask (the menu's START, the lobby's match start, a replay's PLAY: the menu is still shown and may
 * ask the Garage), 2 from its first frame as the shown race (a request to the Garage is a fault from here); off: the
 * demo is the shown race again, or the ask was refused. Meanwhile the Garage's job, if one is
 * out, is held (it goes on where it stood once the menu is back), no new one is taken, and a race asked for loads
 * behind the demo beside the held job (before, a job out sent the start the old way: the demo handed back and ~100
 * fields showed nothing, and the job's slices ran on into the race's own frames). */
void app_races_alone(int on)
{
    if (on == 1 && s_alone == 2)
        return;
    if (on == 2 && s_alone != 2)
        s_alone_calls = 0;
    if (on && !s_alone) {
        if (s_gjob)
            app_say("races: the Garage's job is held for the race: it goes on when the menu is back");
    }
    if (!on && s_alone && s_gjob)
        app_say("races: the Garage's job goes on (held for the race)");
    s_alone = on;
}
/* what lives beside the shown race, in words, and how much of it a real race may not have beside it (0: it runs
 * alone). The race's own are left out: the track shuffle's next course, and with way_back the demo's next race, loaded
 * behind the race's end fade. The Garage's instance stays parked for the program's life (README-instances.md): it runs
 * only when asked, and nothing asks in a race */
static unsigned said(char *out, unsigned n, unsigned k, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static unsigned said(char *out, unsigned n, unsigned k, const char *fmt, ...)
{
    if (k + 2 >= n)
        return k;
    if (k)
        out[k++] = ',', out[k++] = ' ', out[k] = 0;
    va_list ap;
    va_start(ap, fmt);
    const int w = vsnprintf(out + k, n - k, fmt, ap);
    va_end(ap);
    return w < 0 ? k : k + (unsigned)w >= n ? n - 1 : k + (unsigned)w;
}
int app_races_alone_census(int way_back, char *out, unsigned n)
{
    static const char *const WHAT[] = {"the demo's next course", "the track shuffle's next course", "a race of the menu's",
                                       "the demo's next race, for the way back"};
    int app_shuffle_on(void);   /* app_shuffle.c: the race is a track shuffle's practice */
    int app_solo_next_out(void);   /* app_solo.c: the next race of the shown Solo mode (a cup's) is prepared behind it */
    const int shuffle = app_shuffle_on(), cup = app_solo_next_out();
    int bad = 0;
    unsigned k = 0;
    out[0] = 0;
    for (int i = 0; i < RACE_SLOTS; i++) {
        const race *r = &s_r[i];
        if (i == s_shown || r->phase == R_NONE)
            continue;
        if (i == s_bg && (s_for == FOR_SHUFFLE || (way_back && s_for == FOR_BACK)))
            continue;
        int app_direct_retry_far(void);   /* (the retry past the reach: the same race readied behind, its way back's exception) */
        if (i == s_bg && way_back && s_for == FOR_RACE && app_direct_retry_far())
            continue;
        if (shuffle && (i == s_old || i == s_dying))
            continue;   /* (the track shuffle's last course, fading out behind its next: the race's own) */
        if (cup && i == s_bg && s_for == FOR_RACE)
            continue;   /* (the cup's next race, prepared behind this one's results: the race's own) */
        bad++;
        k = said(out, n, k, "race #%u is %s%s%s", r->id, PHASE[r->phase], i == s_bg ? ": " : "", i == s_bg ? WHAT[s_for] : "");
    }
    for (int v = 0; v < APP_VIEWS; v++)   /* (a view lives on the menu's main page only: gone before any race) */
        if (s_v[v].phase != APP_VIEW_NONE)
            bad++, k = said(out, n, k, "view %d (race #%u) is %s", v, s_r[VIEW0 + v].id, PHASE[s_r[VIEW0 + v].phase]);
    if (s_closing && !shuffle)
        bad++, k = said(out, n, k, "%d freed race%s memory not closed yet", s_closing, s_closing == 1 ? "'s" : "s'");
    if (s_gjob && !s_alone)
        bad++, k = said(out, n, k, "the Garage's job runs");
    if (s_alone_calls)
        bad++, k = said(out, n, k, "%u Garage requests served", s_alone_calls);
    if (!bad)
        k = said(out, n, k, "no other race%s%s", app_garage_on() ? "; the Garage's instance parked" : "",
                 s_gjob ? ", its job held" : "");
    return bad;
}

/* ---- the Garage's instance (README-instances.md, "The Garage object") ----
 * A game instance of its own, booted from the disc as a background race is (background_main, the template state), at
 * the menu's start and at once (its host work on the I/O thread, the shown race waiting: 7 fields, 14-38 ms of slices
 * for a background race), then parked at its title request in a service loop. The menu's model loads run there
 * (app_garage_call): what they allocate lands in the garage zone of the shared presentation part (menu_pres.c), and
 * their bookkeeping (the archive table lbl_1_bss_897AC, the current directory, the common textures lbl_1_bss_6D82C,
 * the byte counts) in its own main.rel .bss. It is never shown or heard, never reaches the menu or the core
 * (app_race_background is 1 while it runs) and lives as long as the program. */
static void (*s_req)(void *);
static void *s_req_arg;
static void (*s_job_fn)(void *);
static void *s_job_fn_arg;
static double s_job_t0, s_job_cpu, s_job_longest;
static unsigned s_job_slices;
static unsigned s_calls;
static double s_call_s;

static void garage_service(void)
{
    race *g = &s_r[GARAGE];
    g->phase = R_SERVICE;
    for (;;) {
        s_where = "the Garage's service", yield_to_shown();
        if (s_req) {
            void (*f)(void *) = s_req;
            s_req = 0;
            s_serving = 1;
            f(s_req_arg);
            s_serving = 0;
        } else if (s_gjob == 1) {
            s_gjob = 2;   /* (its host work to the I/O thread, the thread given back when the slice is used) */
            s_job_fn(s_job_fn_arg);
            s_gjob = 0;
        }
    }
}

int app_garage_on(void) { return s_r[GARAGE].phase == R_SERVICE; }

#ifdef _WIN32
static double working_mib(void)
{
    PROCESS_MEMORY_COUNTERS c;
    memset(&c, 0, sizeof c);
    return K32GetProcessMemoryInfo(GetCurrentProcess(), &c, sizeof c) ? (double)c.WorkingSetSize / 1048576.0 : -1;
}
#else
static double working_mib(void) { return resident_mib(); }
#endif

int app_garage_boot(void)
{
    if (app_garage_on())
        return 0;
    const char *e = getenv("APP_GARAGE_INST");
    if ((e && e[0] == '0') || !s_template || !app_direct_demo_window() || s_run != s_shown || app_race_background ||
        s_r[GARAGE].phase != R_NONE)
        return -1;
    race *g = &s_r[GARAGE];
    memset(g, 0, sizeof *g);
    g->state = (uint8_t *)malloc(s_size);
    if (!g->state || sim_arena_open(&g->arena) != 0) {
        free(g->state), g->state = 0;
        app_say("races: no memory for the Garage's instance: its loads run in the race shown");
        return -1;
    }
    job_wait();   /* (a background race's job, if one is out: the I/O thread is one) */
    const double commit0 = resident_mib(), ws0 = working_mib();
    memcpy(g->state, s_template, s_size);
    g->id = ++s_ids;
    check_shared(&g->arena);
    uint8_t *lo = g->arena.bias + SIM_ARENA_STACK;
    sim_ctx_make(&g->ctx, lo, lo + SIM_ARENA_STACK_SIZE - 64, background_main, 0);
    g->phase = R_BOOTING;
    g->t0 = now_s();
    static rthread *garage_rt;   /* (its thread: the Garage lives as long as the program) */
    if (race_thread_mode() && (garage_rt || (garage_rt = rt_start("the Garage's", 1)))) {
        g->rt = garage_rt;
        rt_boot(garage_rt, GARAGE);
    }
    /* at once: slices of 50 ms until it parks (each ends at a field's end or while its host work runs) */
    for (int k = 0; g->phase == R_BOOTING; k++) {
        if (k == 4000)
            app_fail("races: the Garage's instance did not reach its title request (%u fields)", g->fields);
        run_sync(GARAGE, now_s() + 0.05);
    }
    app_say("races: the Garage's instance (garage #%u) is ready: %u fields, %.0f ms; the process's commit %.0f -> %.0f "
            "MiB, its working set %.0f -> %.0f MiB", g->id, g->fields, (now_s() - g->t0) * 1e3, commit0, resident_mib(),
            ws0, working_mib());
    return 0;
}

/* one slice of the Garage's job (app_races_frame), once the I/O thread is free */
static void garage_job_slice(double budget_s)
{
    /* APP_TEST_RACES_WHOLE=1 (tests only, off by default; app_races_frame's): the Garage's job too runs on in this frame
     * to its end, its reads waited for, as app_garage_call finishes one, so the frame it ends in (the Garage ready: its
     * CHOOSE machines, and from there the main page's parts' thumbnails, one every fourth frame, menu_mpick.c) never
     * hangs on how long its slices took. Without it two lockstep runs of one build (wincheck --exact, 2026-11-18)
     * differed in every frame of the thumbnails' 300: they started a frame or two apart */
    static int whole = -1;
    if (whole < 0)
        whole = getenv("APP_TEST_RACES_WHOLE") != NULL;
    if (whole)
        job_wait();
    if (!job_done())
        return;   /* (a background race's read still out: next frame) */
    if (budget_s < 0.001)
        budget_s = 0.001;
    const double t = now_s();
    run_sync(GARAGE, t + budget_s);
    while (whole && s_gjob) {
        job_wait();
        run_sync(GARAGE, now_s() + 1.0);
    }
    const double d = now_s() - t;
    app_races_slice_s = d;
    app_seam_part("the Garage's job", d);   /* (the long frames' line: app_seam.h) */
    s_job_cpu += d, s_job_slices++;
    if (d > s_job_longest)
        s_job_longest = d;
    if (!s_gjob)
        app_say("races: the Garage's job ended: %u slices, %.1f ms of them (the longest %.1f ms), %.0f ms from its post",
                s_job_slices, s_job_cpu * 1e3, s_job_longest * 1e3, (now_s() - s_job_t0) * 1e3);
}

int app_garage_post(void (*fn)(void *), void *arg)
{
    /* (once a real race is the shown one nothing posts: the menu is off. From its ask to its cut a job is taken and
     * held: refused, the Garage's page would run the whole load at once on the game's thread) */
    if (!app_garage_on() || s_gjob || s_alone == 2 || s_run != s_shown || app_race_background || !io_start())
        return -1;
    s_job_fn = fn, s_job_fn_arg = arg;
    s_job_t0 = now_s(), s_job_cpu = 0, s_job_longest = 0, s_job_slices = 0;
    s_gjob = 1;
    return 0;
}

int app_garage_busy(void) { return s_gjob != 0; }

void app_garage_yield(void)
{
    if (s_run == GARAGE && s_gjob == 2 && now_s() >= s_slice_end)
        give_back("its job's step");
}

void app_garage_call(void (*fn)(void *), void *arg)
{
    if (s_run == GARAGE) {
        fn(arg);   /* (inside a request already) */
        return;
    }
    if (!app_garage_on() || s_run != s_shown || app_race_background)
        app_fail("races: a Garage request with no Garage instance, or from a race not shown");
    if (s_alone == 2 && !s_alone_calls++)
        app_say("races: a Garage request while a real race runs alone (nothing of the menu's is wanted in a race): served, and counted");
    if (s_gjob) {   /* the job out finished first (the instance's stack is in it), at once */
        const double t0 = now_s();
        job_wait();
        while (s_gjob)
            run_sync(GARAGE, t0 + 1e9);
        app_say("races: a Garage request finished the job out first (%.1f ms)", (now_s() - t0) * 1e3);
    }
    const double t = now_s();
    s_req = fn, s_req_arg = arg;
    run_sync(GARAGE, s_slice_end);
    if (s_req)
        app_fail("races: the Garage's instance did not take its request");
    s_calls++, s_call_s += now_s() - t;
    if (app_verbose && (s_calls & (s_calls - 1)) == 0)
        app_say("races: %u Garage requests, %.2f ms each on average", s_calls, s_call_s * 1e3 / s_calls);
}

/* the Garage's instance's resident memory now, as the log tells it (app_garage_memory_say: the menu's `memory` line) */
void app_garage_memory(double *commit_mib, double *working_mib_out)
{
    *commit_mib = resident_mib();
    *working_mib_out = working_mib();
}

/* ---- Views (app_races.h, "Views"; README-views.md): an instance drawn into the shown frame as a tile ----
 * Booted as a background race (make_in: the template state, the data window main() left), in its own slot after the
 * Garage's. At its title request it enters the core for its replay (app_direct.c view_enter: the core's race is that
 * instance's, beside the shown demo, as a replay of the Replays page is while it readies itself) and loads in the shown
 * race's spare time; from its course's first frame on it runs one field a shown frame (one true frame of its own a shown
 * frame: its pacing is the console's 60 whatever the screen's rate), its GX stream kept as Aurora's layer
 * GFX_VIEW_LAYER + v and put in at the shown race's drawing's start (views_layers), the menu copying it to the view's
 * key there. Never shown, never heard (app_sound.c drops a background race's lists), never reads pads, never the menu's
 * camera (no view hook for it, app_step.c presentation_task): its picture is its own game camera's. Not visible: its
 * frames are not drawn (app_races_bg_unseen), its sim steps on. */
/* ---- Runners (~/projects/inst-threads/DESIGN.md, piece B): a view's instance on a thread of its own ----
 * A view is never shown, so it lives on its runner from its boot to its free and never moves to another thread (a frame
 * on its stack may keep a thread-local address across the call that gives the thread back). The runner loads the
 * view's host state into its own copy of SIM_INST once, then each go runs one field of it (to its field's end,
 * view_field_end: runner_yield) and says done. The game's thread touches the view's state (its phase, its layer's
 * frames, its times) only while the runner is not in a field: it asks a field (runner_go) when the runner is done and
 * the view's last layer frame has gone into the stream (gfx_layer_pending). APP_VIEW_THREAD=0: views stay coroutines
 * of the game's thread (as before); =serial: the game's thread waits for each field (equal to a coroutine's, a check).
 * Its disc reads wait on its own thread (app_races_off), its host buffers are freed on it (runner_stop). */
#include <immintrin.h>
struct runner {
    int slot;
    sim_ctx host;           /* the runner thread's own context while its view runs */
    sim_arena arena;        /* app_arena there */
    unsigned mxcsr;         /* the game thread's float mode */
    int busy;               /* (atomic) 1 from runner_go to its field's end */
    int quit;               /* (atomic) its thread frees the view's host buffers and ends */
    double field_ms;        /* its last field's time on its thread */
    struct rthread *become; /* (atomic) its next go makes this thread that race thread (app_races_view_take) */
#ifdef _WIN32
    HANDLE go, done, th;
#else
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int posted, finished;
    pthread_t th;
#endif
};
static int s_view_thread = -1;   /* APP_VIEW_THREAD: 0 off, 1 on (the default in paced play), 2 serial (the default in a
                                  * run not paced on the clock: a test's lockstep, --exact, --no-pace, a replayed trace:
                                  * app_frames_on_clock): a view's field is run IN STEP with the frame that asks it, so two
                                  * runs alike show the same view frame at the same copy (the session coordinator's
                                  * decision 04:55 on 2026-11-22: a view's thread is free only in paced play) */
static int view_thread_mode(void)
{
    if (s_view_thread < 0) {
        const char *e = getenv("APP_VIEW_THREAD");
        s_view_thread = e && e[0] == '0' ? 0 : e && !strcmp(e, "serial") ? 2 : e && e[0] == '1' ? 1 : app_frames_on_clock() ? 1 : 2;
        app_say("races: views run %s", s_view_thread == 0 ? "on the game's thread (APP_VIEW_THREAD=0)"
                                       : s_view_thread == 2 ? "each on a thread of its own, the game's thread waiting for each field (serial)"
                                                            : "each on a thread of its own");
    }
    return s_view_thread;
}
static void runner_signal_done(runner *r)
{
    __atomic_store_n(&r->busy, 0, __ATOMIC_RELEASE);
#ifdef _WIN32
    SetEvent(r->done);
#else
    pthread_mutex_lock(&r->mu);
    r->finished = 1;
    pthread_cond_broadcast(&r->cv);
    pthread_mutex_unlock(&r->mu);
#endif
}
static void runner_wait_go(runner *r)
{
#ifdef _WIN32
    WaitForSingleObject(r->go, INFINITE);
#else
    pthread_mutex_lock(&r->mu);
    while (!r->posted)
        pthread_cond_wait(&r->cv, &r->mu);
    r->posted = 0;
    pthread_mutex_unlock(&r->mu);
#endif
}
/* the view's field's end on its runner: back to the runner's loop (and on from here at the next go) */
static void runner_yield(void)
{
    runner *r = t_runner;
    sim_ctx_switch(&s_r[r->slot].ctx, &r->host);
}
static void rt_loop(rthread *r);
void app_races_thread_name(const wchar_t *name);
/* SPECTATE took the view's race (app_races_view_take): this thread, the instance's from its boot, becomes the race thread
 * `x` of it (instances never move between threads: the role does). Its words from here are a race thread's: the race's
 * slot (the race behind the shown one), its arena as it holds it now, layer 2 (the race behind's), no runner's core
 * count. The runner is told done before the loop, and nothing of it is read after: the game's thread frees it */
static void runner_become(runner *r, rthread *x)
{
    x->arena = r->arena;
    app_arena = &x->arena;
    t_rt = x, t_runner = 0;
    s_run = x->slot;
    gfx_layer = gfx_layer_on() ? 2 : 0;
    app_core_on_runner(0);
    app_races_thread_name(L"Piconet race");
    runner_signal_done(r);
    rt_loop(x);   /* (until an RT_QUIT: then the thread ends) */
}
static void runner_loop(runner *r);
/* START off a watched race (app_races_want_back_keep; render1-vk152, race-shown.md "Session 4"): the reverse of
 * runner_become. This race thread, its instance's since its boot, showed that race until the way back's cut handed the
 * shown role to the demo's thread (rt_pass); its instance is view v's from here (its slot moved at the cut: keep_as_view)
 * and this thread becomes its runner (instances never move between threads: the role does). Its words from here are a
 * runner's: the view's slot, its arena as it holds it now, the view's layer, a runner's core count. The runner is told done
 * once it is a runner: nothing of the race thread is read after (the game's thread frees it, races_frame) */
static void rt_become_runner(rthread *x)
{
    runner *r = x->to_runner;
    r->arena = x->arena;
    app_arena = &r->arena;
    t_runner = r, t_rt = 0;
    s_run = r->slot;
    app_race_background = gfx_background = 1;
    gfx_layer = view_layer(r->slot);
    app_core_on_runner(1);
    app_core_inst_runs(s_r[r->slot].id);
    app_races_thread_name(L"Piconet view");
    runner_signal_done(r);
    runner_loop(r);   /* (until its quit: then the thread ends) */
}
static void runner_body(runner *r)
{
    t_runner = r;
    _mm_setcsr(r->mxcsr);
    race *b = &s_r[r->slot];
    r->arena = b->arena;
    app_arena = &r->arena;
    ppc_mem_bias = r->arena.bias;
    sim_inst_load(b->state);   /* (its state from here on is this thread's copy) */
    s_run = r->slot;
    app_race_background = gfx_background = 1;
    gfx_layer = view_layer(r->slot);
    app_core_on_runner(1);   /* (its core entries counted, its waits for the core's lock timed: app_core.cpp) */
    app_core_inst_runs(b->id);
    runner_loop(r);
}
/* a runner's goes: a field of its view each (or the turn that makes it a race thread: SPECTATE's take), until its quit */
static void runner_loop(runner *r)
{
    race *b = &s_r[r->slot];
    for (;;) {
        runner_wait_go(r);
        if (__atomic_load_n(&r->quit, __ATOMIC_ACQUIRE))
            break;
        if (__atomic_load_n(&r->become, __ATOMIC_ACQUIRE)) {
            runner_become(r, r->become);
            return;   /* (a race thread ended: nothing of the runner is left) */
        }
        const double t = now_s();
        sim_ctx_switch(&r->host, &b->ctx);
        r->field_ms = (now_s() - t) * 1e3;
        runner_signal_done(r);
    }
    app_races_free_state();   /* its host buffers, through its own state (this thread's copy) */
    runner_signal_done(r);
}
#ifdef _WIN32
static DWORD WINAPI runner_thread(LPVOID arg)
{
    runner_body((runner *)arg);
    return 0;
}
#else
static void *runner_thread(void *arg)
{
    runner_body((runner *)arg);
    return 0;
}
#endif
static runner *runner_start(int slot)
{
    runner *r = (runner *)calloc(1, sizeof *r);
    if (!r)
        return 0;
    r->slot = slot, r->mxcsr = _mm_getcsr();
#ifdef _WIN32
    r->go = CreateEventA(NULL, FALSE, FALSE, NULL), r->done = CreateEventA(NULL, FALSE, FALSE, NULL);
    r->th = r->go && r->done ? CreateThread(NULL, 1u << 20, runner_thread, r, 0, NULL) : NULL;
    /* APP_VIEW_THREAD_PRIORITY=below (a test): below the game's own threads. Normal is the default: 4 rounds each, one
     * build back to back (2026-11-18, PiP drawn at 240, a busy PC), pictures/s median 164 at normal, 131 below normal,
     * 126 as the game thread's coroutine; below normal the tile's fields came late when the cores were short */
    const char *pr = getenv("APP_VIEW_THREAD_PRIORITY");
    if (r->th && pr && strcmp(pr, "below") == 0)
        SetThreadPriority(r->th, THREAD_PRIORITY_BELOW_NORMAL);
    if (!r->th) {
        if (r->go)
            CloseHandle(r->go);
        if (r->done)
            CloseHandle(r->done);
        free(r);
        return 0;
    }
#else
    pthread_mutex_init(&r->mu, NULL);
    pthread_cond_init(&r->cv, NULL);
    if (pthread_create(&r->th, NULL, runner_thread, r) != 0) {
        free(r);
        return 0;
    }
#endif
    return r;
}
static int runner_busy(const runner *r) { return __atomic_load_n(&r->busy, __ATOMIC_ACQUIRE); }
static void runner_post(runner *r)
{
    __atomic_store_n(&r->busy, 1, __ATOMIC_RELEASE);
#ifdef _WIN32
    SetEvent(r->go);
#else
    pthread_mutex_lock(&r->mu);
    r->posted = 1, r->finished = 0;
    pthread_cond_broadcast(&r->cv);
    pthread_mutex_unlock(&r->mu);
#endif
}
int app_core_unlock_all(void);
void app_core_relock(int depth);
/* (never waited for inside the core: its lock let go meanwhile, so the runner's own entries go on) */
static void runner_wait_done(runner *r)
{
    if (!runner_busy(r))
        return;
    const int depth = app_core_unlock_all();
#ifdef _WIN32
    while (runner_busy(r))
        WaitForSingleObject(r->done, 50);
#else
    pthread_mutex_lock(&r->mu);
    while (runner_busy(r))
        pthread_cond_wait(&r->cv, &r->mu);
    pthread_mutex_unlock(&r->mu);
#endif
    app_core_relock(depth);
}
/* the drawing's end (app_step.c app_gfx_end): every runner's field over first, so that no view reads the drawing's
 * devices as they close (the stream's file, Aurora); a runner's own call (never, today) waits for none */
void app_races_runners_idle(void)
{
    if (t_runner)
        return;
    for (int v = 0; v < APP_VIEWS; v++)
        if (s_v[v].rn)
            runner_wait_done(s_v[v].rn);
    for (int i = 0; i < RT_MOST; i++)   /* (the course switch's race beside: its go ended at its next field's end) */
        if (s_rts[i] && s_rts[i] != t_rt && rt_busy(s_rts[i])) {
            __atomic_store_n(&s_rts[i]->stop, 1, __ATOMIC_RELAXED);
            rt_wait(s_rts[i]);
        }
}
/* its view's field: the menu's words as they are now, then the go (serial: and its end waited for) */
static void runner_go(int v)
{
    struct view *w = &s_v[v];
    w->visible_run = w->visible, w->every_run = w->every;
    w->go_t0 = now_s();
    w->extra = 0;
    w->draw_now = 0;
    if (w->draw_t0 > 0)
        w->draw_t0 = now_s();
    runner_post(w->rn);
    if (view_thread_mode() == 2)
        runner_wait_done(w->rn);
}
/* the view's end: its thread frees its host buffers (its state is that thread's) and ends; the rest as free_race */
static void runner_stop(runner *r)
{
    runner_wait_done(r);
    __atomic_store_n(&r->quit, 1, __ATOMIC_RELEASE);
    runner_post(r);
    runner_wait_done(r);
#ifdef _WIN32
    WaitForSingleObject(r->th, INFINITE);
    CloseHandle(r->th), CloseHandle(r->go), CloseHandle(r->done);
#else
    pthread_join(r->th, NULL);
    pthread_mutex_destroy(&r->mu);
    pthread_cond_destroy(&r->cv);
#endif
    free(r);
}


/* ---- Race threads (~/projects/inst-threads/DESIGN.md piece F) ----
 * An instance that lives on a race thread of its own (race.rt) is that thread's from its boot to its free, as a view's is
 * its runner's: the thread loads the instance's host state into its own copy of SIM_INST (rt_take), and each go runs it
 * from where it stopped until it gives the thread back (yield_to_shown: rt_yield, at a field's end or its service loop's
 * wait), then says done. The shown race's thread posts the goes; for the Garage's instance (APP_RACE_THREAD=0: a
 * coroutine of the game's thread, as before) it waits for each (run_sync: its requests and its job's slices, which share
 * the presentation part's heap with the menu, stay in the shown frame's order), and its host work goes to the I/O thread
 * as the game thread's background races' does (rt_io: the slice given back meanwhile). Nothing waits for a race thread
 * inside the core (app_core_unlock_all). */
/* APP_RACE_THREAD: 1 (the default since 2026-11-19: the Garage's instance and the course switch's race each on a race
 * thread of its own, the switch's loading beside the shown frame, the shown race's role handed to that thread at the
 * cut), 0 (the Garage and the course switch's race coroutines of the game's thread, as before), garage (the Garage's
 * instance alone on a thread of its own), serial (as 1, the shown race's thread waiting for each of its goes: the
 * coroutine's order, a check). Views on runners are needed for the course switch's (APP_VIEW_THREAD=0: the Garage's
 * alone). Default on once the first cut's catch-ups were found (the first shown race's arena unrecorded: its live fade
 * read a null bias) and fixed: 4 interleaved pairs at 240 Hz on Windows level (README "The course switch's race on a
 * thread of its own") */
static int s_race_thread = -1;
static int view_thread_mode(void);
static int race_thread_mode(void)
{
    if (s_race_thread < 0) {
        const char *e = getenv("APP_RACE_THREAD");
        s_race_thread = e && e[0] == '0' ? RTM_OFF : e && !strcmp(e, "garage") ? RTM_GARAGE : e && !strcmp(e, "serial") ? RTM_SERIAL : RTM_ON;
        if (s_race_thread >= RTM_ON && view_thread_mode() == 0)
            s_race_thread = RTM_GARAGE;
        app_say("races: the Garage's instance %s; the course switch's race %s",
                s_race_thread ? "runs on a thread of its own" : "is a coroutine of the game's thread (APP_RACE_THREAD=0)",
                s_race_thread == RTM_ON ? "loads on a thread of its own beside the shown race, and is shown from there"
                : s_race_thread == RTM_SERIAL ? "loads on a thread of its own, the shown race waiting for each of its slices (serial)"
                                              : "is a coroutine of the game's thread");
    }
    return s_race_thread;
}
static int rt_io(void) { return t_rt && t_rt->io; }
static int rt_busy(const rthread *r) { return __atomic_load_n(&r->busy, __ATOMIC_ACQUIRE); }

static void rt_signal_done(rthread *r)
{
#ifdef _WIN32
    __atomic_store_n(&r->busy, 0, __ATOMIC_RELEASE);
    SetEvent(r->done);
#else
    pthread_mutex_lock(&r->mu);
    __atomic_store_n(&r->busy, 0, __ATOMIC_RELEASE);
    pthread_cond_broadcast(&r->cv);
    pthread_mutex_unlock(&r->mu);
#endif
}
/* A go's hand-over in both directions spins a moment first: requests come in runs (the Garage's: a menu page's calls one
 * after another), and a thread woken from its wait waits again for a core on a loaded PC (the Garage's requests 0.26 ->
 * 0.81 ms each on average with plain waits, a hidden run beside other games, 2026-11-19) */
#define RT_SPIN_S 0.0005
static void rt_wait_go(rthread *r)
{
    const double until = now_s() + RT_SPIN_S;
    while (now_s() < until) {
#ifdef _WIN32
        if (WaitForSingleObject(r->go, 0) == WAIT_OBJECT_0)
            return;
#else
        if (__atomic_load_n(&r->posted, __ATOMIC_ACQUIRE))
            break;
#endif
        _mm_pause();
    }
#ifdef _WIN32
    WaitForSingleObject(r->go, INFINITE);
#else
    pthread_mutex_lock(&r->mu);
    while (!__atomic_load_n(&r->posted, __ATOMIC_ACQUIRE))
        pthread_cond_wait(&r->cv, &r->mu);
    __atomic_store_n(&r->posted, 0, __ATOMIC_RELAXED);
    pthread_mutex_unlock(&r->mu);
#endif
}
static void rt_post_as(rthread *r, int cmd, double slice_end, int sync);
static void rt_post(rthread *r, int cmd, double slice_end) { rt_post_as(r, cmd, slice_end, cmd != RT_GO); }
/* (sync: the poster waits for this go: the thread runs it at normal priority, app_window_thread_place) */
static void rt_post_as(rthread *r, int cmd, double slice_end, int sync)
{
    r->cmd = cmd, r->slice_end = slice_end, r->sync = sync;
    __atomic_store_n(&r->stop, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&r->busy, 1, __ATOMIC_RELEASE);
#ifdef _WIN32
    SetEvent(r->go);
#else
    pthread_mutex_lock(&r->mu);
    __atomic_store_n(&r->posted, 1, __ATOMIC_RELEASE);   /* (read by rt_wait_go's spin) */
    pthread_cond_broadcast(&r->cv);
    pthread_mutex_unlock(&r->mu);
#endif
}
static void rt_wait_spin(rthread *r, double spin_s);
static void rt_wait(rthread *r) { rt_wait_spin(r, RT_SPIN_S); }
/* (a go waited for that takes about a field, run_sync's: spun for through it, no wake on the waiting side) */
#define RT_SPIN_SYNC_S 0.025
static void rt_wait_spin(rthread *r, double spin_s)
{
    if (!rt_busy(r))
        return;
    const int depth = app_core_unlock_all();   /* (before the spin: the race's own core entries go on) */
    for (const double until = now_s() + spin_s; rt_busy(r) && now_s() < until;)
        _mm_pause();
#ifdef _WIN32
    while (rt_busy(r))
        WaitForSingleObject(r->done, 50);
#else
    pthread_mutex_lock(&r->mu);
    while (rt_busy(r))
        pthread_cond_wait(&r->cv, &r->mu);
    pthread_mutex_unlock(&r->mu);
#endif
    app_core_relock(depth);
}
/* the running instance gives its race thread back (yield_to_shown), and goes on here at its next go */
static void rt_yield(void) { sim_ctx_switch(&s_r[t_rt->slot].ctx, &t_rt->host); }
/* the slot's instance is this thread's from here: its arena and its host state (this thread's copy of SIM_INST) */
static void rt_take(rthread *r, int slot)
{
    race *b = &s_r[slot];
    r->arena = b->arena;
    app_arena = &r->arena;
    ppc_mem_bias = r->arena.bias;
    sim_inst_load(b->state);
    s_run = slot, r->slot = slot;
    app_race_background = gfx_background = 1;
    gfx_layer = slot == GARAGE || !gfx_layer_on() ? 0 : 2;
    app_core_inst_runs(b->id);
}
static void rt_shown_take(rthread *r);
static void rt_loop(rthread *r)
{
    for (;;) {
        if (r->passed)
            r->passed = 0;   /* (its go's end was told in rt_pass, before the new race's thread could post it a go) */
        else
            rt_signal_done(r);
        rt_wait_go(r);
        if (r->cmd != RT_SHOWN && !t_game_thread)
            app_window_thread_place(r->sync);
        if (r->cmd == RT_FREE) {
            app_races_free_state();   /* (its host buffers, through its state: this thread's copy) */
            r->slot = -1;
            continue;
        }
        if (r->cmd == RT_QUIT) {   /* (an idle race thread ended: its place in s_rts is wanted, rt_place) */
            rt_signal_done(r);
            return;
        }
        if (r->cmd == RT_BOOT) {
            rt_take(r, r->boot_slot);
            continue;
        }
        if (r->cmd == RT_SHOWN)
            rt_shown_take(r);   /* (its instance is the shown race: it gives the thread back only after a later cut) */
        s_slice_end = r->slice_end;
        const double t = now_s();
        sim_ctx_switch(&r->host, &s_r[r->slot].ctx);
        r->ran_s = now_s() - t;
        if (r->to_runner) {   /* (its instance kept as a view at the way back's cut, rt_pass's yield: its runner now) */
            rt_become_runner(r);
            return;           /* (its runner's quit: the thread ends) */
        }
    }
}
/* the thread's name for tools that list threads (a debugger, AURORA_STAGELOG's sampler, AURORA_STAGELOG_PC=Piconet_race);
 * never on a sim's stack (ntdll's call faulted there) */
void app_races_thread_name(const wchar_t *name)
{
#ifdef _WIN32
    typedef HRESULT(SIM_HOSTCALL * set_fn)(HANDLE, PCWSTR);   /* (a system call through a pointer: Windows' own convention) */
    static set_fn set;
    static int looked;
    if (!looked++)
        set = (set_fn)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetThreadDescription");
    if (set)
        set(GetCurrentThread(), name);
#else
    (void)name;
#endif
}
#ifdef _WIN32
static DWORD WINAPI rt_thread(LPVOID arg)
#else
static void *rt_thread(void *arg)
#endif
{
    rthread *r = (rthread *)arg;
    t_rt = r;
    app_races_thread_name(L"Piconet race");
    _mm_setcsr(r->mxcsr);
    app_window_thread_place(0);   /* (beside the shown frame until it shows the race or is waited for: app_window.c) */
    rt_loop(r);
    return 0;
}
static rthread *rt_start(const char *name, int io)
{
    rthread *r = (rthread *)calloc(1, sizeof *r);
    if (!r)
        return 0;
    r->name = name, r->slot = -1, r->io = io, r->mxcsr = _mm_getcsr(), r->busy = 1, r->own = 1;
#ifdef _WIN32
    r->go = CreateEventA(NULL, FALSE, FALSE, NULL), r->done = CreateEventA(NULL, FALSE, FALSE, NULL);
    r->th = r->go && r->done ? CreateThread(NULL, 1u << 20, rt_thread, r, 0, NULL) : NULL;
    if (!r->th) {
        if (r->go)
            CloseHandle(r->go);
        if (r->done)
            CloseHandle(r->done);
        free(r);
        app_say("races: no thread for %s instance: a coroutine of the game's thread", name);
        return 0;
    }
#else
    pthread_mutex_init(&r->mu, NULL);
    pthread_cond_init(&r->cv, NULL);
    if (pthread_create(&r->th, NULL, rt_thread, r) != 0) {
        free(r);
        app_say("races: no thread for %s instance: a coroutine of the game's thread", name);
        return 0;
    }
#endif
    rt_wait(r);   /* (its loop is up and waits) */
    return r;
}
/* the slot's instance (made: make_in, app_garage_boot) taken by its thread, which waits for its first go */
static void rt_boot(rthread *r, int slot)
{
    r->boot_slot = slot;
    rt_post(r, RT_BOOT, 0);
    rt_wait(r);
}

/* ---- The course switch's race on a race thread of its own, and the shown race's role handed over at its cut ----
 * The demo's next course (FOR_DEMO) boots on a race thread that is not the shown race's (rt_host: the other race thread,
 * made the first time) and loads there beside the shown frame: each frame the shown race's thread posts it a go when
 * its last one is over (races_frame), and it runs until it waits (its title request, its gate) or RT_SLICE_S has gone
 * at a field's end; its disc reads wait on its own thread. Its race block is the shown race's, copied by the shown
 * race's thread while it waits at its title request (hold_title). At the cut (app_races_cut) the thread showing the old
 * race hands the shown race's role over (rt_pass): its shown counts and the game thread's words to the new race's
 * thread, which shows it from there (rt_shown_take: the new race goes on from its gate as the shown one, the window's
 * watch follows it), and becomes a race thread itself, its old race its instance (the main thread's own loop on a stack
 * of its own: rt_adopt): a live fade's outgoing fields are its goes, waited for (live_frame), and it frees the old
 * race's host buffers on itself (free_race). One thread shows the race at a time: the giver's last word to the stream
 * is before its post, the taker's first after its wait. Instances never move between threads. */
#define RT_HOST_STACK (512u << 10)
static void rt_loop_entry(void *arg) { rt_loop((rthread *)arg); }
/* this thread (the one showing the race) as a race thread: the main thread's own loop on a stack of its own */
static rthread *rt_adopt(void)
{
    if (t_rt)
        return t_rt;
    rthread *r = (rthread *)calloc(1, sizeof *r);
    uint8_t *stack = (uint8_t *)malloc(RT_HOST_STACK);
    if (!r || !stack)
        app_fail("races: no memory for the main thread's loop");
    r->name = "the main", r->slot = s_run, r->mxcsr = _mm_getcsr(), r->busy = 1;
#ifdef _WIN32
    r->go = CreateEventA(NULL, FALSE, FALSE, NULL), r->done = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!r->go || !r->done)
        app_fail("races: no events for the main thread's loop");
#else
    pthread_mutex_init(&r->mu, NULL);
    pthread_cond_init(&r->cv, NULL);
#endif
    sim_ctx_make(&r->host, stack, stack + RT_HOST_STACK - 64, rt_loop_entry, r);
    t_rt = r;
    for (int i = 0; i < RT_MOST; i++)
        if (!s_rts[i]) {
            s_rts[i] = r;
            break;
        }
    return r;
}
/* the thread for the course switch's next race: a race thread not showing the race, with no instance (0: none) */
static rthread *rt_host(void)
{
    for (int i = 0; i < RT_MOST; i++)
        if (s_rts[i] && s_rts[i] != t_rt && s_rts[i]->slot < 0 && !rt_busy(s_rts[i]))
            return s_rts[i];
    for (int i = 0; i < RT_MOST; i++)
        if (!s_rts[i]) {
            s_rts[i] = rt_start("a race's", 0);
            return s_rts[i];
        }
    return 0;
}
/* a race thread's words and its events, no thread yet (rt_start makes one; a view's runner becomes one: runner_become) */
static rthread *rt_alloc(const char *name)
{
    rthread *r = (rthread *)calloc(1, sizeof *r);
    if (!r)
        app_fail("races: no memory for a race thread");
    r->name = name, r->slot = -1, r->mxcsr = _mm_getcsr(), r->busy = 1;
#ifdef _WIN32
    r->go = CreateEventA(NULL, FALSE, FALSE, NULL), r->done = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!r->go || !r->done)
        app_fail("races: no events for a race thread");
#else
    pthread_mutex_init(&r->mu, NULL);
    pthread_cond_init(&r->cv, NULL);
#endif
    return r;
}
/* x in the race threads' table; full: an idle race thread of its own (no instance, not busy, not this one) is ended */
static int rt_place(rthread *x)
{
    for (int i = 0; i < RT_MOST; i++)
        if (!s_rts[i]) {
            s_rts[i] = x;
            return 0;
        }
    for (int i = 0; i < RT_MOST; i++) {
        rthread *r = s_rts[i];
        if (r->own && r != t_rt && r->slot < 0 && !rt_busy(r)) {
            rt_post(r, RT_QUIT, 0);
            rt_wait(r);
#ifdef _WIN32
            WaitForSingleObject(r->th, INFINITE);
            CloseHandle(r->th), CloseHandle(r->go), CloseHandle(r->done);
#else
            pthread_join(r->th, NULL);
            pthread_mutex_destroy(&r->mu);
            pthread_cond_destroy(&r->cv);
#endif
            app_say("races: an idle race thread (%s) ended: its place is the new one's", r->name);
            free(r);
            s_rts[i] = x;
            return 0;
        }
    }
    return -1;
}
/* the shown race's role taken by this race thread (its loop, RT_SHOWN) */
void app_seam_game_thread_set(int on);
void app_watch_follow(void);
static void rt_shown_take(rthread *r)
{
    (void)r;
    t_game_thread = 1;
    app_seam_game_thread_set(1);
    app_race_background = gfx_background = 0;
    gfx_layer = 0;
    gfx_role_take();
    app_watch_follow();
    app_window_thread_place(2);   /* (the game thread's priority and MMCSS from here: app_window.c) */
}
/* APP_TEST_PASS_LATE_MS=N (a test, off by default): the thread giving the shown race's role away sleeps N ms after its post
 * to the new race's thread, before its own loop goes on: a thread slow there (descheduled on a loaded PC) on demand, so
 * the hand-over's order is proven (two --exact menu runs with course switches equal with it) */
static void test_pass_late(void)
{
    static int ms = -1;
    if (ms < 0)
        ms = getenv("APP_TEST_PASS_LATE_MS") ? atoi(getenv("APP_TEST_PASS_LATE_MS")) : 0;
    if (ms <= 0)
        return;
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&ts, NULL);
#endif
}
/* the cut to a race of another race thread (app_races_cut, the old race still this thread's): the role handed over, this
 * thread a race thread with the old race its instance; back here only at its go (a live fade's outgoing field) */
static void rt_pass(void)
{
    rthread *y = s_r[s_shown].rt, *x = rt_adopt();
    const int depth = app_core_unlock_all();
    if (depth)
        app_fail("races: the cut to a race of another thread inside the core (%d entries)", depth);
    x->slot = s_run;
    s_r[s_run].rt = x;
    gfx_role_give();
    t_game_thread = 0;
    app_seam_game_thread_set(0);
    app_race_background = gfx_background = 1;
    gfx_layer = !gfx_layer_on() ? 0 : s_run == s_old ? 1 : 2;
    app_window_thread_place(0);   /* (beside the shown frame from here, normal again for its waited goes) */
    /* this thread's go over (not busy) before the new race's thread runs: that thread's first word to it is a go of the
     * outgoing race's (hold_shown's live_frame, run_sync), at once. Told by this thread's loop after rt_yield, as it was
     * until 2026-11-19 (native/switch-det), the go's end came after that post whenever this thread was slower to its loop
     * (below normal from the line above, the woken thread at normal): it cleared that go's busy, run_sync's wait ended
     * with no field run and the next go was posted while the field ran, so the outgoing race ran a field more than the
     * fade asked and its picture was a field ahead to the fade's end (wincheck --exact menu runs: about 1 fade in 25 on a
     * loaded PC, 47 frames differing; every fade with APP_TEST_PASS_LATE_MS=20) */
    x->passed = 1;
    rt_signal_done(x);
    rt_post(y, RT_SHOWN, 0);
    test_pass_late();
    rt_yield();
}

/* the slot's instance runs from where it stopped until it gives its thread back (a coroutine's: on this thread), the
 * slice to `slice_end`; waited for */
static void run_sync(int slot, double slice_end)
{
    rthread *h = s_r[slot].rt;
    if (h && h != t_rt) {
        if (s_run == s_shown)
            s_shown_time = app_time();   /* (as run() keeps it: app_races_shown_time from the other thread) */
        rt_post_as(h, RT_GO, slice_end, 1);
        rt_wait_spin(h, RT_SPIN_SYNC_S);
        return;
    }
    s_slice_end = slice_end;
    run(slot);
}

/* a live lobby race's catch-up on its runner (view_field_end): a go runs fields one after another for at most this long,
 * while more than this many of the relay's frames are in hand past its steps (the core's RETURN_CATCH_UP + 1) */
#define VIEW_CATCH_UP_GO_S 0.1
#define VIEW_CATCH_UP_AHEAD 31u
#define VIEW_LIVE_AHEAD 30u   /* (half a second: the core's spectator keeps 9 to 18 in hand, SPECTATE_SLACK) */
#define VIEW_FIELD_GRACE_S 0.004   /* a racing view's field: a disc read inside it may take this long before the thread goes back */
static void view_free(int v, const char *why)
{
    struct view *w = &s_v[v];
    const int slot = VIEW0 + v;
    if (s_r[slot].phase != R_NONE) {
        app_say("races: view %d (race #%u) is freed: %s (%u fields raced, %u frames drawn)", v, s_r[slot].id, why, w->fields,
                w->drawn);
        if (gfx_view_layers_on())
            gfx_layer_drop(s_r[slot].arena.bias + SIM_ARENA_RAM);   /* (the copies Aurora kept at its keys) */
        if (w->rn) {   /* its host buffers freed on its runner (its state is that thread's), then the rest */
            runner_stop(w->rn), w->rn = 0;
            free_race_kept(slot);
        } else
            free_race(slot);
    }
    gfx_layer_forget(GFX_VIEW_LAYER + v);
    w->phase = APP_VIEW_NONE, w->leave = 0, w->entered = 0, w->visible = 0;
}
int app_races_view_boot(int v)
{
    (void)app_races_on();
    if (v < 0 || v >= APP_VIEWS || app_race_background)
        return -1;
    struct view *w = &s_v[v];
    if (w->phase != APP_VIEW_NONE)
        return 0;
    if (!s_on || !s_template || !gfx_view_layers_on()) {
        static int said;
        if (!said++)
            app_say("races: no view possible: %s", !s_on || !s_template ? "one race at a time (the course switch behind the menu is off)"
                                                                         : "the running Aurora draws no view layers (AURORA_FEATURE_VIEW_LAYERS)");
        return -1;
    }
    char what[40];
    snprintf(what, sizeof what, "for view %d", v);
    const double commit0 = resident_mib(), ws0 = working_mib();
    if (make_in(VIEW0 + v, what) != 0)
        return -1;
    memset(w, 0, sizeof *w);
    w->phase = APP_VIEW_BOOTING, w->t0 = now_s(), w->scale = 4;
    w->commit0 = commit0, w->ws0 = ws0;
    if (view_thread_mode() && !(w->rn = runner_start(VIEW0 + v)))
        app_say("races: view %d: no thread of its own could be made: a coroutine of the game's thread", v);
    gfx_layer_forget(GFX_VIEW_LAYER + v);   /* (its layer's frames and lists from nothing; its state forked from the shown) */
    return 0;
}
void app_races_view_leave(int v, const char *why)
{
    if (v < 0 || v >= APP_VIEWS || app_race_background)
        return;
    struct view *w = &s_v[v];
    if (w->phase == APP_VIEW_NONE || w->leave)
        return;
    w->why = why;
    w->visible = 0;
    if (!w->entered) {   /* (its core never entered: nothing of it to end in its own arena) */
        job_wait();
        view_free(v, why);
        return;
    }
    w->leave = 1, w->phase = APP_VIEW_LEAVING;
}
int app_races_view_phase(int v) { return v >= 0 && v < APP_VIEWS ? s_v[v].phase : APP_VIEW_NONE; }
int app_races_view_game_phase(int v)
{
    return v >= 0 && v < APP_VIEWS && s_v[v].phase != APP_VIEW_NONE ? __atomic_load_n(&s_v[v].game_phase, __ATOMIC_RELAXED) : 0;
}
void app_races_view_show(int v, int visible, int scale, uint32_t flags, int every)
{
    if (v < 0 || v >= APP_VIEWS)
        return;
    struct view *w = &s_v[v];
    if (visible && !w->visible)
        w->shadows = 1;   /* (its drop shadows' pictures were drawn, if ever, in frames no one took: drawn again) */
    w->visible = visible && w->phase != APP_VIEW_LEAVING, w->scale = scale < 1 ? 1 : scale > 15 ? 15 : scale, w->flags = flags;
    w->every = every < 1 ? 1 : every > 8 ? 8 : every;
}
int app_races_bg_view(void) { return app_race_background && view_of(s_run) >= 0 ? view_of(s_run) + 1 : 0; }
/* a view on its way to its live picture (app_races_view_hurry), on its runner and not drawn: its next field at once,
 * not at the next shown frame, while its go lasts less than VIEW_CATCH_UP_GO_S and it loads, or runs its (cut) intro
 * before its relay's go, or catches up with the relay's frames in hand for a whole catch-up field (the core's
 * RETURN_CATCH_UP, 30 steps a frame; fewer: one field a shown frame, as every view). Its steps are the core's own: only
 * their pace changes. A leave is taken at the next field's end */
static int view_hurries(const struct view *w)
{
    if (!t_runner || !w->hurry || w->visible_run || now_s() - w->go_t0 >= VIEW_CATCH_UP_GO_S)
        return 0;
    if (w->phase != APP_VIEW_RACING || !w->went)
        return 1;
    return app_core_view_watch_state() == 1 && app_core_view_watch_ahead() > VIEW_CATCH_UP_AHEAD;
}
void app_races_view_hurry(int v, int on)
{
    if (v >= 0 && v < APP_VIEWS)
        s_v[v].hurry = on;
}
void app_races_view_went(void)
{
    if (app_race_background && view_of(s_run) >= 0)
        s_v[view_of(s_run)].went = 1;
}
static void view_leave_here(int v);
void app_races_view_wait(const char *where)
{
    const int v = view_of(s_run);
    if (!app_race_background || v < 0)
        return;
    if (s_v[v].leave)
        view_leave_here(v);   /* (never returns) */
    give_back(where);
    if (s_v[v].leave)
        view_leave_here(v);
}
/* the view's core's race is entered (app_direct.c view_enter, its own call at its title request) */
void app_races_view_entered(void)
{
    if (view_of(s_run) >= 0)
        s_v[view_of(s_run)].entered = 1;
}
static int cmp_f(const void *a, const void *b)
{
    const float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}
static double pct(const float *v, uint32_t n, double q)
{
    static float t[VIEW_TIMES];
    if (!n)
        return 0;
    memcpy(t, v, n * sizeof *t);
    uint32_t kq = (uint32_t)(q * (n - 1) + 0.5);
    const int k = (int)(kq < n ? kq : n - 1);
    /* the k-th smallest by selection (our own loop: no qsort with our comparator across the ABI, app.md): the value a
     * whole sort puts at k, in O(n). It runs every frame a view lives (app_views.c take_stats); the insertion sort before
     * was O(n^2): ~1 ms of the game thread a frame with the PiP tile (waste-audit AUDIT.md #3) */
    int lo = 0, hi = (int)n - 1;
    while (lo < hi) {
        const float p = t[lo + (hi - lo) / 2];
        int i = lo, j = hi;
        while (i <= j) {
            while (cmp_f(&t[i], &p) < 0)
                i++;
            while (cmp_f(&t[j], &p) > 0)
                j--;
            if (i <= j) {
                const float x = t[i];
                t[i] = t[j], t[j] = x;
                i++, j--;
            }
        }
        if (k <= j)
            hi = j;
        else if (k >= i)
            lo = i;
        else
            break;   /* (between the two halves: t[k] is the pivot's value) */
    }
    return t[k];
}
void app_races_view_stats(int v, app_view_stats *o)
{
    memset(o, 0, sizeof *o);
    if (v < 0 || v >= APP_VIEWS)
        return;
    const struct view *w = &s_v[v];
    const uint32_t n = w->times < VIEW_TIMES ? w->times : VIEW_TIMES;
    o->id = s_r[VIEW0 + v].id, o->fields = __atomic_load_n(&w->fields, __ATOMIC_RELAXED), o->drawn = w->drawn, o->boot_ms = w->boot_ms;
    o->catch_up_fields = __atomic_load_n(&w->catch_up_fields, __ATOMIC_RELAXED);
    o->behind_fields = __atomic_load_n(&w->behind_fields, __ATOMIC_RELAXED);
    gfx_layer_sends(GFX_VIEW_LAYER + v, &o->sent, &o->sent_again);
    o->field_ms_mean = w->times ? w->field_sum / w->times : 0, o->draw_ms_mean = w->times ? w->draw_sum / w->times : 0;
    o->field_ms_p50 = pct(w->field_ms, n, 0.5), o->field_ms_p99 = pct(w->field_ms, n, 0.99);
    o->draw_ms_p50 = pct(w->draw_ms, n, 0.5), o->draw_ms_p99 = pct(w->draw_ms, n, 0.99);
}
/* app_core.cpp's present sites, in a view's field: its drawing's time (the game's draw code and our GX translation) */
void app_races_view_draw(int begin)
{
    const int v = view_of(s_run);
    if (!app_race_background || v < 0)
        return;
    if (begin)
        s_v[v].draw_t0 = now_s();
    else if (s_v[v].draw_t0 > 0)
        s_v[v].draw_now += now_s() - s_v[v].draw_t0, s_v[v].draw_t0 = 0;
}
/* its machines' drop-shadow pictures drawn again in its next drawing (as shown_shadows_again for a cut's race): the game
 * draws each once, and a frame of it no one took (not visible, or its load) took them with it */
static void view_shadows_again(void)
{
    const uint32_t records = app_r32(SIM_MAIN_REL + SIM_CAR_SHADOWS), n = sim_img_machine_n();
    if (records < 0x80000000u || records >= 0x81800000u)
        return;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t at = records + i * SIM_CAR_SHADOW_SIZE + 4u, done = app_r32(at);
        if (done & 1u)
            app_w32(at, done & ~1u);
    }
}
/* a view leaves (its own call, at its field's end): its core's race ended here, in its own arena, as a prepared race's is
 * (app_direct.c app_direct_race_left), then it waits to be freed */
static void view_leave_here(int v)
{
    void app_direct_race_left(void);
    if (s_v[v].entered)
        app_direct_race_left();
    s_v[v].entered = 0, s_v[v].leave = 2;
    for (;;)
        s_where = "its end, as a view", yield_to_shown();
}
int app_core_menu_race_done(void);
static void view_field_end(int v)
{
    struct view *w = &s_v[v];
    if (w->leave)
        view_leave_here(v);   /* (never returns) */
    /* its replay's end (the core's stop): it leaves; app_views.c boots it again (the loop) */
    if (w->entered && app_core_menu_race_done()) {
        w->why = "its replay ended";
        view_leave_here(v);
    }
    if (w->shadows && w->visible)
        view_shadows_again(), w->shadows = 0;
    const int16_t phase = (int16_t)app_r16(SIM_PHASE);
    __atomic_store_n(&w->game_phase, (int)phase, __ATOMIC_RELAXED);   /* (app_races_view_game_phase: read on the game's thread) */
    if (w->phase == APP_VIEW_LOADING && phase >= 0x27 && phase <= 0x2A) {
        w->phase = APP_VIEW_RACING, w->boot_ms = (now_s() - w->t0) * 1e3;
        app_say("races: view %d (race #%u) races (its course's first frame) %.0f ms after its boot, %u fields; the process's "
                "commit %.0f -> %.0f MiB, its working set %.0f -> %.0f MiB", v, s_r[s_run].id, w->boot_ms, s_r[s_run].fields,
                w->commit0, resident_mib(), w->ws0, working_mib());
    }
    if (w->phase != APP_VIEW_RACING) {
        if (view_hurries(w))
            return;   /* (a hurried view's load: its next field at once, below) */
        if (t_runner || now_s() >= s_slice_end)   /* (on its runner: a field a go, as when it races) */
            give_back("a view's field's end, loading");
        return;
    }
    /* its frame read by the GPU side at its field's end, as the outgoing race's: whole for the next shown frame */
    gfx_fifo_catch_up(0);
    __atomic_store_n(&w->fields, w->fields + 1, __ATOMIC_RELAXED);   /* (its runner's alone; read whole by the stats) */
    /* a live lobby race catching up behind the page (README-views.md "The live lobby view"): on its runner and not drawn,
     * its next field at once while the relay's frames in hand hold a whole catch-up field (the core's RETURN_CATCH_UP,
     * 30 steps a frame) and its go lasts less than VIEW_CATCH_UP_GO_S; else one field a shown frame, as every view. A
     * leave is taken at the next field's end (above). Its steps are the core's catch-up's: only their pace changes */
    if (view_hurries(w)) {
        w->catch_up_fields++;
        return;
    }
    /* a live lobby race watched behind live (the core's lockstep): its steps one a field, its fields one a shown frame, so
     * a field the shown frames left out (its runner still busy, a stood frame) put it a field further behind for good
     * (the core's own way back, Host::SetPace up to 1.25, is not the native host's). More than VIEW_LIVE_AHEAD of the
     * relay's frames in hand: a second field in this go, the speed the core asks for (its tile shows the last) */
    if (t_runner && w->went && !w->extra && app_core_view_watch_state() == 2 && app_core_view_watch_ahead() > VIEW_LIVE_AHEAD) {
        w->extra = 1, w->behind_fields++;
        return;
    }
    give_back("a view's field's end");   /* (one field a shown frame) */
}
/* a runner's field done: counted as views_frame counts a coroutine's (its time is its thread's, not the game thread's) */
static void view_field_counted(int v)
{
    struct view *w = &s_v[v];
    race *r = &s_r[VIEW0 + v];
    if (!w->asked)
        return;
    w->asked = 0;
    const double d = w->rn->field_ms * 1e-3;
    r->cpu += d, r->slices++;
    if (d > r->longest)
        r->longest = d;
    w->drawn += (uint32_t)(gfx_layer_frames(GFX_VIEW_LAYER + v) - w->frames_at_go);
    if (w->racing_at_go && w->phase == APP_VIEW_RACING) {
        const uint32_t k = w->times++ % VIEW_TIMES;
        w->field_ms[k] = (float)(d * 1e3), w->draw_ms[k] = (float)(w->draw_now * 1e3);
        w->field_sum += d * 1e3, w->draw_sum += w->draw_now * 1e3;
    }
}
static void view_field_ask(int v)
{
    struct view *w = &s_v[v];
    /* a live lobby race past its go: one field a shown frame at most (a view's two asks, views_frame's and views_layers',
     * both come in a frame whose field drew nothing: every 2nd ran ~106 fields a second, the core's lockstep then stood
     * every other one with no official frame in hand, the tile's motion uneven). Its pace is the relay's 59.94, near
     * the shown frames' 60; a field behind is made up by view_field_end's second field */
    if (w->went && w->asked_frame == app_frame_number())
        return;
    w->asked_frame = app_frame_number();
    w->asked = 1, w->racing_at_go = w->phase == APP_VIEW_RACING || w->phase == APP_VIEW_LEAVING;
    w->frames_at_go = gfx_layer_frames(GFX_VIEW_LAYER + v);
    runner_go(v);
}
static void views_frame(double budget_s)
{
    for (int v = 0; v < APP_VIEWS; v++) {
        struct view *w = &s_v[v];
        const int slot = VIEW0 + v;
        race *r = &s_r[slot];
        if (w->rn && runner_busy(w->rn))
            continue;   /* (in its field: its phase and its leave are its runner's words until the field's end) */
        if (w->phase == APP_VIEW_NONE)
            continue;
        if (w->phase == APP_VIEW_REFUSED || w->leave == 2) {
            job_wait();
            view_free(v, w->phase == APP_VIEW_REFUSED ? "its replay was refused" : w->why ? w->why : "it left");
            continue;
        }
        if (w->rn) {   /* on its runner: its last field counted, the next asked (DESIGN.md piece B) */
            if (runner_busy(w->rn))
                continue;
            view_field_counted(v);
            /* a whole frame of it not yet sent: views_layers sends it at the next drawing's start and asks the field then */
            if (w->phase == APP_VIEW_RACING && w->visible && gfx_layer_drawn(GFX_VIEW_LAYER + v) &&
                gfx_layer_frames(GFX_VIEW_LAYER + v) != w->sent_frame && app_races_layer_ready && app_races_layer_ready())
                continue;
            view_field_ask(v);
            continue;
        }
        if (!job_done() && s_job_owner != slot)
            continue;   /* (the I/O thread has another's read: one job at a time) */
        const int racing = w->phase == APP_VIEW_RACING || w->phase == APP_VIEW_LEAVING;
        const double t = now_s();
        const uint64_t frames0 = gfx_layer_frames(GFX_VIEW_LAYER + v);
        w->draw_now = 0;
        if (w->draw_t0 > 0)
            w->draw_t0 = t;   /* (a drawing left open at the last slice's end goes on from here: the field's end comes
                                 between the game's draw start and its depth site, so a drawing spans two slices) */
        s_slice_end = t + (racing ? VIEW_FIELD_GRACE_S : budget_s > 0.001 ? budget_s : 0.001);
        run(slot);
        const double d = now_s() - t;
        if (w->draw_t0 > 0)
            w->draw_now += t + d - w->draw_t0;   /* (its open drawing's part in this slice; reopened at the next) */
        r->cpu += d, r->slices++;
        if (d > r->longest)
            r->longest = d;
        app_races_slice_s += d;
        budget_s -= d;
        w->drawn += (uint32_t)(gfx_layer_frames(GFX_VIEW_LAYER + v) - frames0);
        if (racing && w->phase == APP_VIEW_RACING) {
            const uint32_t k = w->times++ % VIEW_TIMES;
            w->field_ms[k] = (float)(d * 1e3), w->draw_ms[k] = (float)(w->draw_now * 1e3);
            w->field_sum += d * 1e3, w->draw_sum += w->draw_now * 1e3;
        }
    }
}
/* the shown race's drawing's start (frame_layers): each visible racing view's last whole frame as its layer, then the
 * menu's copy of it to the view's key (the EFB's top-left 1 / scale, cleared after) */
static void views_layers(void)
{
    if (!app_races_view_kept || !app_races_layer_ready || !app_races_layer_ready() || !gfx_view_layers_on())
        return;
    for (int v = 0; v < APP_VIEWS; v++) {
        const struct view *w = &s_v[v];
        const int L = GFX_VIEW_LAYER + v;
        if (w->rn && runner_busy(w->rn)) {
            s_v[v].not_asked++;   /* (its runner is still in its field: its layer's buffers are its; the tile keeps its picture) */
            continue;
        }
        if (w->phase != APP_VIEW_RACING || !w->visible || !gfx_layer_drawn(L))
            continue;
        /* a frame is sent once: no new whole frame (a field between its drawn ones, or its field not run this frame), and
         * its key keeps the picture it has */
        const uint64_t frames = gfx_layer_frames(L);
        if (frames == s_v[v].sent_frame)
            continue;
        const uint32_t flags = (uint32_t)w->scale << 16 | (w->flags & GFX_LAYER_STILL) | 0xFF000000u;
        if (gfx_layer_send(L, s_r[VIEW0 + v].arena.bias + SIM_ARENA_RAM, flags)) {
            s_v[v].sent_frame = frames;
            app_races_view_kept(v, w->scale);
        }
        if (w->rn) {   /* (its frame's bytes went with the send: its next field now, a whole shown frame for it) */
            view_field_counted(v);
            view_field_ask(v);
        }
    }
}
void (*app_races_view_kept)(int v, int scale);

/* ---- ONE WATCHED RACE PER LOBBY RACE, DRAWN WHERE IT IS WANTED (render1-vk150; agent_docs/render1/race-shown.md
 * "Session 3") ----
 * A lobby's race the player does not drive is joined ONCE (a view's: the strip's picture, the Quick Play card) and that
 * race is what SPECTATE shows: the view's instance becomes the race behind the shown one (FOR_RACE, as a LOBBY_WATCH asked
 * behind the demo), already caught up, and runs on unseen in real time until the world change's cut, which shows it as any
 * race behind is shown. Its relay is not joined again and it never catches up again. The instance stays on its thread: a
 * view on its runner makes the runner that race's race thread (runner_become), and at the cut the shown role moves to it
 * (rt_pass / rt_shown_take, the course switch's own hand-over); a view that is a coroutine of the game's thread stays one.
 * The slot's words move (s_r: its arena, its context, its state, its id), the instance does not. 1 taken; 0 not now (the
 * shown race letting an old one go, a Garage job); -1 none to take (no live racing view v) */
static rthread *rt_alloc(const char *name);
static int rt_place(rthread *x);
int app_races_view_take(int v)
{
    if (v < 0 || v >= APP_VIEWS || app_race_background || !s_on)
        return -1;
    struct view *w = &s_v[v];
    if (w->phase != APP_VIEW_RACING || w->leave || !w->entered)
        return -1;
    if (s_dying >= 0 || s_old >= 0 || s_fade == FADE_LIVE || (s_gjob && !s_alone))
        return 0;
    if (w->rn) {   /* (its field over: its words are the game thread's from here) */
        runner_wait_done(w->rn);
        view_field_counted(v);
    }
    if (s_bg >= 0)
        free_bg("the watched race takes its place behind the shown one");
    job_wait();
    const int slot = VIEW0 + v, to = 1 - s_shown;
    const uint16_t id = s_r[slot].id;
    s_r[to] = s_r[slot];
    memset(&s_r[slot], 0, sizeof s_r[slot]);
    race *b = &s_r[to];
    __atomic_store_n(&b->phase, R_LOADING, __ATOMIC_RELAXED);
    s_bg = to, s_for = FOR_RACE, s_want = 0, s_dropped = 1;
    app_races_want_cut(0);
    /* (it runs already and has caught up: on behind the shown race unseen, in real time from its relay's frames, until the
     * world change may cut: race_field_end draws it again then and the cut comes at its next whole frame) */
    s_gate = 3, s_race_go = 0, s_race_leave = 0, s_title_copied = 1, s_behind_whole = 0;
    __atomic_store_n(&s_gate_said, 1, __ATOMIC_RELAXED);
    gfx_layer_forget(2);
    gfx_layer_forget(GFX_VIEW_LAYER + v);
    const char *how = "a coroutine of the thread showing the race, as it was";
    if (w->rn) {
        runner *rn = w->rn;
        rthread *x = rt_alloc("a watched race's");
        x->slot = to, x->own = 1;
        x->th = rn->th;   /* (the thread's own handle: rt_place ends it by it) */
        __atomic_store_n(&rn->become, x, __ATOMIC_RELEASE);
        runner_post(rn);
        runner_wait_done(rn);   /* (told before its loop: rn is the game thread's to free from here) */
#ifdef _WIN32
        CloseHandle(rn->go), CloseHandle(rn->done);
#else
        pthread_mutex_destroy(&rn->mu);
        pthread_cond_destroy(&rn->cv);
#endif
        free(rn);
        rt_wait(x);   /* (its loop is up and waits for its first go) */
        b->rt = x;
        if (rt_place(x) != 0)
            app_fail("races: no place for the watched race's thread (more than %d race threads hold races)", RT_MOST - 1);
        how = "its runner made its race thread (the shown role moves to it at the cut)";
    }
    memset(w, 0, sizeof *w);
    w->phase = APP_VIEW_NONE;
    app_say("races: view %d's race (race #%u) is the race behind the shown one now (SPECTATE): no new join, no catch-up; %s",
            v, id, how);
    return 1;
}

/* ---- ... AND BACK: START off the watched race keeps it, as a view, on its own thread (render1-vk152; race-shown.md
 * "Session 4") ----
 * The way back's cut (app_races_cut, the old race the running one on its race thread, the demo's next race on another's:
 * app_races_want_back_keep) shows the demo, and the watched race goes on AS IT RUNS as view v: its slot's words move to
 * the view's (its arena as this thread holds it, its context saved there by rt_pass's yield, its state this thread's copy,
 * its id), the view's words are a live lobby race's (racing, its core entered, its relay's go had: one field a shown frame),
 * and its race thread becomes the view's runner at rt_pass's yield (rt_become_runner). Nothing ends, nothing joins the relay
 * again, nothing catches up again; SPECTATE takes it again as it took it the first time (app_races_view_take) */
static void keep_as_view(int v)
{
    const int from = s_shown, slot = VIEW0 + v;
    struct view *w = &s_v[v];
    rthread *x = t_rt;
    runner *rn = (runner *)calloc(1, sizeof *rn);
    if (!rn)
        app_fail("races: no memory for the kept view's runner");
    rn->slot = slot, rn->mxcsr = x->mxcsr, rn->busy = 1;   /* (busy until this thread is its runner: views_frame waits) */
#ifdef _WIN32
    rn->go = CreateEventA(NULL, FALSE, FALSE, NULL), rn->done = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!rn->go || !rn->done)
        app_fail("races: no events for the kept view's runner");
#else
    pthread_mutex_init(&rn->mu, NULL);
    pthread_cond_init(&rn->cv, NULL);
#endif
    rn->th = x->th;   /* (its thread's own handle: runner_stop joins it) */
    const uint16_t id = s_r[from].id;
    s_r[slot] = s_r[from];
    s_r[slot].arena = *app_arena;
    s_r[slot].rt = 0;
    __atomic_store_n(&s_r[slot].phase, R_LOADING, __ATOMIC_RELAXED);   /* (a racing view's slot, as hold_title leaves it) */
    memset(&s_r[from], 0, sizeof s_r[from]);
    memset(w, 0, sizeof *w);
    w->phase = APP_VIEW_RACING, w->entered = 1, w->went = 1, w->scale = 4, w->every = 1, w->t0 = now_s();
    w->rn = rn;
    gfx_layer_forget(GFX_VIEW_LAYER + v);   /* (its layer's frames and lists from nothing) */
    x->to_runner = rn;
    s_kept_rt = x, s_kept_rn = rn;
    s_run = slot;   /* (this thread's: rt_pass saves the race's context into the view's slot) */
    app_say("races: the shown race (race #%u) goes on as view %d (START off the watch): no end, no new join, no catch-up; its "
            "thread becomes its runner at the cut", id, v);
}
/* the kept race's old race thread, once that thread is its runner (it reads nothing of it from there): out of the table */
static void kept_rt_free(void)
{
    rthread *x = s_kept_rt;
    if (s_r[s_kept_rn->slot].rt == x)
        s_r[s_kept_rn->slot].rt = 0;   /* (rt_pass named it the slot's thread: a view's is its runner) */
    for (int i = 0; i < RT_MOST; i++)
        if (s_rts[i] == x)
            s_rts[i] = 0;
#ifdef _WIN32
    CloseHandle(x->go), CloseHandle(x->done);   /* (not its thread's handle: the runner's now) */
#else
    pthread_mutex_destroy(&x->mu);
    pthread_cond_destroy(&x->cv);
#endif
    free(x);
    s_kept_rt = 0, s_kept_rn = 0;
    app_say("races: the kept view's thread is its runner: its race thread's words freed");
}
