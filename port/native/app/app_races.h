/* app_races.h: two races at once on the game thread (README.md, "Two races at once"). The shown race runs and draws;
 * a background race (a fresh boot in an arena of its own) sets the next course up and loads it in the shown race's
 * spare time, draws nothing and is never heard, then takes the shown race's place.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef APP_RACES_H
#define APP_RACES_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

/* 1 while the background race runs: its host calls draw nothing, play nothing, read no pads, never reach the core
 * or the menu */
extern __thread int app_race_background;
int app_races_on_runner(void);   /* 1 on a view's runner thread (DESIGN.md piece B) */
int app_races_beside(void);      /* 1 on a race thread beside the shown race (the course switch's, DESIGN.md piece F) */
#include <wchar.h>
void app_races_thread_name(const wchar_t *name);   /* this thread's name for thread lists (Windows; never on a sim's stack) */
void app_races_runners_idle(void);   /* every view's runner out of its field (the drawing's end) */
int app_races_background(void);

/* main(), just before the first boot: the race's host state a boot starts from */
void app_races_template(void);
/* on (APP_SEAMLESS=0 off) and possible here (an Aurora that takes the stream's main-memory command, or none) */
int app_races_on(void);

/* the shown demo race's end: the next course is wanted. 1: a background race takes it (the shown one races on, its
 * own end left out); 0: the game's own course switch, as before */
int app_races_want_next(void);
/* the next course's race is loaded and waits at its gate */
int app_races_ready(void);
/* the background race has taken its course already (past its title request: loading, or waiting at its gate) */
int app_races_next_taken(void);
/* the cut: the background race is shown from its gate on, the old one freed (the shown race's app_frame, after its
 * picture was handed over) */
void app_races_cut(void);
extern int app_races_cut_due;   /* app_races_want_cut said so: app_frame cuts at its end (once the picture is kept) */
/* the demo's step, its course switch wanted (s_next_asked): 1 the next race may be shown now, 0 not (driving); 2 as 1
 * with no warm-up before the cut (the way back's demo when the race it follows draws no more: its frame cannot go) */
void app_races_want_cut(int may);
/* the shown side of a cut (app_menu.c sets them; NULL: a plain cut): start, 1 when the menu plays the switch (the
 * camera's circle, the old picture kept and blended away); kept, 1 once the old race's picture is kept (the cut comes
 * at that frame's end); cut, the new race is shown; cancel, no cut after all */
extern int (*app_races_show_start)(void);
extern int (*app_races_show_kept)(void);
extern void (*app_races_show_cut)(void);
extern void (*app_races_show_cancel)(void);
/* the old race's last moment as the shown one, just before every cut (app_menu.c sets it; NULL: none): whatever the
 * process loaded into that race's tables (its archive table, its car objects, its task lists) is given back there,
 * since the new race never had it and the old one is freed whole */
extern void (*app_races_leaving)(void);
/* the live fade (app_races.c, README.md "The live fade"): 1 when a switch fades live (both races drawn); the menu's
 * copy of the layer drawn at the shown frame's start (its EFB copied and cleared, at the layer's render scale), the
 * outgoing race's layer flags (GXAurora.h: host kind, followed machine), and its amount to lay (-1 none) with the
 * scale of the picture kept */
int app_races_live(void);
extern void (*app_races_layer_kept)(int scale);
extern int (*app_races_layer_ready)(void);
extern uint32_t (*app_races_layer_flags)(void);
float app_races_fade_amount(int *scale);
/* a course switch under way (the next race loading or waiting, warming, or the old one fading): the shown race's
 * pictures and copies may be kept for a later frame (no full cover meanwhile: menu_gx.c) */
int app_races_switching(void);
const char *app_races_switch_phase(void);   /* the course switch's phase in words (the long frames' line), NULL none */
unsigned app_races_cuts(void);   /* the cuts so far (each a new race shown from the next frame: menu.c's drive's load) */
/* an outgoing race still holds its memory (its live fade, then until Aurora has drawn past it) */
int app_races_outgoing(void);
/* draw only what is seen: the frame's end samples whether the next frame's race may lie under a full cover (no switch
 * under way, no one-time picture such as a machine's drop shadow still to draw: app_races.c); menu_gx_scene_begin asks */
void app_races_cover_sample(void);
int app_races_may_cover(void);
/* a one-time picture asked again (a drop shadow's record cleared: the cut's, the Garage's swap): no cover in this frame
 * nor the next */
void app_races_picture_asked(void);
/* the shown race's field (app_frame, before the pace): the background race runs for the frame's spare time */
void app_races_frame(double budget_s);
extern double app_races_slice_s;   /* the last frame's slice (0: none), for APP_FRAME_TIMES */
/* the track shuffle (app_shuffle.h): the next lap's course asked beside a race of the menu's (1 taken, 0 not now); the
 * running race is that course's, in the background; it waits past its start line, warmed (the cut may come at once);
 * its wait there (app_step.c, at its step site's start, once its machine is past the line) */
int app_races_want_shuffle(uint32_t course);
int app_races_bg_shuffle(void);
int app_races_shuffle_ready(void);
void app_races_hold_line(void);
/* A race of the menu's behind the demo (app_races.c): asked (1 a background race takes it, 0 the old way: the demo
 * hands back and the race is set up in its arena); the running race is it, in the background; 0 none, 1 loading, 2
 * waiting at its first picture; thrown away before its cut (the shown race's call) */
int app_races_want_race(void);
void app_races_race_warm(void);     /* it waits and its cut is not asked yet (a preload): its warm-up meanwhile */
int app_races_race_warmed(void);    /* ... and it is warm: a cut asked now comes at this frame's end */
int app_races_bg_race(void);
int app_races_bg_unseen(void);      /* ... on its way to its GO, which it waits at: its frames are not drawn */
/* ... a race of the lobby, which waits at its gate for the relay's go (app_step.c's gate calls these while it is in
 * the background): one turn of the wait (the thread back to the shown demo until the next frame's slice); the go has
 * come (it waits to be shown: the cut comes in that frame); the shown side's word that the go has come */
int app_races_bg_gate(void);
/* ... a race of the menu's whose course intro is skipped (app_direct.c app_intro_skip), running behind the demo: it waits
 * at its gate, not at its first picture, so its cut shows its countdown */
int app_races_bg_countdown(void);
/* (render1-vk145) a demo race behind the menu runs on past its gate, unseen, until its machine rests (app_races.c): it does
 * now (settles); it rests at this step's start (settled: call once a step), and waits there until shown (hold_settled) */
int app_races_bg_settles(void);
int app_races_bg_settled(void);
void app_races_hold_settled(void);
/* ... and the boot's demo: its go (boot_go), each of its steps (boot_step), unseen (under the start's cover) until its machine rests */
void app_races_boot_go(void), app_races_boot_step(void);
int app_races_boot_unseen(void);
int app_races_gate_said(void);   /* a race of the lobby behind the demo said ready to the relay: the world change runs */
int app_races_bg_scene_load(void);   /* ... with a scene load: on past its gate, unseen, to its first frame with the machine */
void app_races_hold_scene_load(void);   /* ... and waits there until it is shown */
void app_races_gate_wait(void);
void app_races_gate_went(void);
int app_races_gate_gone(void);
void app_races_catch_up_step(void);   /* ... one catching up behind the demo: between two of a frame's steps */
int app_races_behind_unseen(void);   /* ... one that runs on behind the demo, unseen (s_gate 3; or 4, caught up and drawn
                                     * before its cut): its frame waits for the relay before the hook (app_step.c), never
                                     * inside it */
void app_races_wait_behind(void);    /* ... while it waits: the thread back to the shown race until the next slice */
int app_races_gate_warm(double waited_s);   /* ... it is warm at its gate (or has waited past the cap): it says ready */
int app_races_race_state(void);
int app_races_race_drop(void);      /* 1 freed now; 0 it ends its core itself first, freed a frame or more later */
void app_races_park(void);          /* its own call: its set-up was refused, it waits to be dropped (never returns) */
/* The way back from a race of the menu's (app_direct.c "The way back loads the demo behind the race's fade"): the
 * demo's next race boots and loads beside the race from its hand-back on (1 taken; 0 not possible, the demo is set up in
 * the race's arena as before). At the race's title request, where it draws no more: app_races_back_cut says 1 when the
 * cut comes at this frame's end, 0 not yet (the demo's race still loads, or its warm-up's frame is with Aurora), -1
 * none. Thrown away before its cut by app_races_back_drop (the shown race's call) */
int app_races_want_back(void);
int app_races_back_cut(void);
void app_races_back_drop(void);
/* the way back as a scene load (app_direct.c "The way back as a scene load"): the demo's next race waits at its gate and
 * is warm, before the way out begins (1; 0 not yet; -1 none) */
int app_races_back_ready(void);
/* the running race is a live fade's outgoing one */
int app_races_fading(void);
/* a race was asked from the menu (Solo, online): no background race meanwhile */
void app_races_drop(void);
/* the demo is back after it (app_step_demo_set) */
void app_races_demo_back(void);

/* A real race runs alone (app_alone.h): on from its ask (1) and its first frame shown (2), off when the demo is shown
 * again. Meanwhile a Garage job out is held, none is taken, and from 2 a request to the Garage is counted. The census: what lives
 * beside the shown race, in words, and the count of what a real race may not have (0: alone; way_back: the demo's next
 * race may load behind the race's end fade) */
void app_races_alone(int on);
int app_races_alone_census(int way_back, char *out, unsigned n);

/* the background race's own hooks */
void app_races_field_end(void);     /* its VIWaitForRetrace, after its field's host work */
/* app_disc_work's hook: a background race's host work goes to the I/O thread, the thread given back meanwhile */
void app_races_off(void (*work)(void *), void *arg);
/* a host copy of n bytes (src 0: zeros) that gives a background race's thread back between its parts once its slice is
 * used (a disc read's bytes, ARAM's DMA); at once for any other race */
void app_races_copy(void *dst, const void *src, size_t n, const char *where);
void app_races_hold_title(void);    /* its first title request: waits there until the next course is wanted */
void app_races_hold_gate(void);     /* its gate: waits there until it is shown */
void app_races_hold_first(void);    /* a Solo mode's race (app_solo.h): before its first phase's init, until shown */
const uint8_t *app_races_shown_bias(void);   /* the shown race's memory, for the race behind it (NULL: it runs) */

/* instances (README-instances.md; the menu's handles, menu_inst.h): each race has an id never reused in the process
 * and an epoch moved on at each reset of its memory in place */
uint32_t app_inst_now(void);                        /* the running instance: id << 16 | epoch */
uint16_t app_races_id(int which);                   /* the shown race's id (0) or the background race's (1; 0 none) */
int app_inst_alive(uint16_t id, uint16_t epoch);    /* 1 at that epoch, 2 reset since, 0 gone */
const char *app_inst_name(uint16_t id, char *out, unsigned n);
void app_inst_new_epoch(void);                      /* the running instance's memory reset in place */
void app_inst_refused(const char *line);            /* a refused handle's line; APP_INST_STRICT=1: app_fail */
int app_inst_slot(void);                            /* the running one's slot (a race's: 0 .. its slots - 1) */
enum { APP_INST_RACE, APP_INST_GARAGE };            /* (menu_inst.h's INST_KIND_*: the same numbers) */
int app_inst_kind(uint16_t id);                     /* what the instance is: APP_INST_RACE also for none */

/* Views (app_views.c; port/native/app/README-views.md): instances drawn into the shown frame as tiles the menu lays (the
 * picture in picture). View v lives in a slot of its own after the Garage's, draws as Aurora's layer GFX_VIEW_LAYER + v,
 * is never shown, never heard, never cut to. Booted as a background race; at its title request it enters the core for
 * its replay (app_views_replay); it loads in slices, then runs ONE field a shown frame (its pacing: 60 true frames a
 * second whatever the screen's rate), its frames drawn only while it is visible. Leaving: its core ended in its own
 * arena at its next field's end, then it is freed. */
enum { APP_VIEWS = 4 };   /* instances at most (each its own arena: ~50 MiB commit) */
enum { APP_VIEW_NONE, APP_VIEW_BOOTING, APP_VIEW_LOADING, APP_VIEW_RACING, APP_VIEW_LEAVING, APP_VIEW_REFUSED };
int app_races_view_boot(int v);                     /* 0 booting, -1 not possible now (said) */
void app_races_view_leave(int v, const char *why);  /* its core ended in its arena, then freed (or freed now) */
int app_races_view_phase(int v);
/* what the menu wants of it this frame: drawn (visible), at 1 / scale of the picture, flags GFX_LAYER_STILL or 0, drawn
 * every `every`-th field (1: each; 2: 30 pictures a second, the fields between run but draw nothing; its tile shows its last
 * drawn picture: a layer is sent only when its instance drew a new whole frame) */
void app_races_view_show(int v, int visible, int scale, uint32_t flags, int every);
int app_races_bg_view(void);                        /* the running instance is a view: its number + 1, else 0 */
/* a view's own wait inside its field (its live lobby race at the start gate, for the relay's go: app_step.c): the thread
 * back until its next field, as at a field's end; a leave asked meanwhile is taken here */
void app_races_view_wait(const char *where);
/* view v on its way to its live picture (a live lobby race not drawn yet): on its runner its fields one after another
 * through its load, its intro and its catch-up (app_races.c view_hurries); off once it is drawn */
void app_races_view_hurry(int v, int on);
void app_races_view_went(void);   /* the view's own call: its relay's go came (app_step.c's gate) */
extern void (*app_races_view_kept)(int v, int scale);   /* the menu's: view v's corner of the EFB copied to its key */
typedef struct app_view_stats {
    uint16_t id;                 /* its instance's id (0 none) */
    uint32_t fields, drawn;      /* fields run since it races; frames whole (its layer's) */
    uint64_t sent, sent_again;   /* layers sent; of those the same frame again */
    double field_ms_mean, field_ms_p50, field_ms_p99, draw_ms_mean, draw_ms_p50, draw_ms_p99;   /* game thread, per field */
    double boot_ms;              /* from its boot to its first whole frame */
    uint32_t catch_up_fields;    /* fields its runner ran at once after another (a live lobby race's catch-up) */
    uint32_t behind_fields;      /* second fields in a go (a live lobby race fallen behind live: app_races.c) */
} app_view_stats;
void app_races_view_stats(int v, app_view_stats *out);
/* view v's game's race phase word (sim_image.h SIM_PHASE: 0x28 the countdown, 0x29 the race; after it the finish and
 * the results) at its last field's end; 0 none */
int app_races_view_game_phase(int v);
/* view v's race, racing and entered, becomes the race behind the shown one (FOR_RACE: a race of the lobby watched, run on
 * unseen until the world change's cut), its instance on its own thread (its runner made its race thread) or a coroutine
 * of the thread showing the race, as it was (render1-vk150, SPECTATE: one join). 1 taken; 0 not now; -1 none */
int app_races_view_take(int v);
/* ... and back (render1-vk152): START off that race asks the way back (FOR_BACK) with the race shown kept as view v at the
 * cut, on its own thread (its race thread made its runner), running on as it runs. 1 asked; 0 not possible (nothing asked) */
int app_races_want_back_keep(int v);
void app_races_view_draw(int begin);                /* app_core.cpp's present sites: a view's drawing begins (1) / ends (0) */

/* the Garage's instance (README-instances.md, "The Garage object"): booted at once at the menu's start (0, or -1:
 * none, APP_GARAGE_INST=0 or no memory: the menu's loads run in the race shown), parked in a service loop; a request
 * runs fn(arg) on its own stack, its bias and its state, and returns (two switches of the races' state) */
int app_garage_boot(void);
int app_garage_on(void);
void app_garage_call(void (*fn)(void *), void *arg);
/* a long load in the Garage's instance in slices (README-instances.md: "a long load in another instance belongs in
 * slices"): fn(arg) runs there in the frame's spare time (app_races_frame), its disc reads on the I/O thread, giving the
 * thread back when the slice is used (at a read, or at app_garage_yield). 0 posted, -1 none (no instance, or one is
 * out). A request (app_garage_call) while one is out finishes it first. app_garage_away/_back (the menu's, NULL none)
 * are called in the instance just before it gives the thread back mid-job and just after it has it again (the menu
 * leaves the presentation zone it is in). A background race waits while a job is out. */
int app_garage_post(void (*fn)(void *), void *arg);
int app_garage_busy(void);                          /* 1 while a posted job has not ended */
void app_garage_yield(void);                        /* inside a job: the thread back if the slice is used */
extern void (*app_garage_away)(void);
extern void (*app_garage_back)(void);
void app_garage_memory(double *commit_mib, double *working_mib);

#ifdef __cplusplus
}
#endif
#endif
