/* app_main.c: the native program (stage 3a). The game's own boot and main loop, compiled from the decomp:
 *
 *   1. the arena from the player's disc (app_boot.c): main.dol, low memory, main.rel placed and linked
 *   2. the OS as OSInit leaves it (app_os.c), then main.dol's init fn_80005660 natively (VI, GX, PAD, the sound
 *      libraries' set-up), then main.rel's prolog as fze.sample.rel would enter it: _prolog is the game's init and
 *      its endless main loop (native-runner-study 0 item 2)
 *   3. every frame the loop ends in VIWaitForRetrace (fn_8006FEFC), which is the host's turn: the clock, the sound
 *      ticks, the frame limit (app_frame)
 *
 * The game's code runs on the game thread (background races and the Garage are contexts on it: app_races.c), on the
 * sim's stack inside the arena's window (sim_arena.h), in the Gekko's float mode (stage 1's ppc_fpenv_enter), and a
 * deep rollback's steps on the rollback worker's threads in arenas of their own (app_worker.cpp). Other helper threads
 * (network, disc and music reads, the watchdog, Aurora's) are meant to run no game code; the music thread's disc reads
 * can still reach the race switcher (handbook/app.md "Threads" and "Known open").
 *
 *   piconet-native --disc DIR [--frames N] [--log] [--dump RAM] [--race-from WIN] [--rows ROWS] [--trace OUT]
 *                  [--aurora LIB --aurora-data DIR] [--shots PREFIX:N,N,..] [--stream FILE]
 *
 *   --disc PATH      the game disc: a plain disc image (ISO/GCM) read in place, or an extracted game folder (DIR/sys,
 *                    DIR/files), a 0.6.5 launcher's data folder or its recomp-game folder (app_disc.h)
 *
 *   --dump RAM       main memory when the program ends (the frame limit or a stop), as a recomp .ram dump
 *
 *   --race-from WIN  the race block and the seats' block from a data-window dump (the core's debug.dump PREFIX.win): the race the recomp
 *                    ran, for the comparison, until the native program writes the block from the launch file itself
 *
 *   --rows ROWS      a playback: the replay's rows (port/native/tools/replay_rows.py), one a step from the go, as the
 *                    core plays a recording back (app_step.c)
 *   --trace OUT      a line a step (step,L,checksum,race clock), the core's debug.trace form (simcompare.py)
 *
 *   --aurora LIB     draw through aurora-present (LIB its shared library; a hidden window), Aurora's caches in
 *                    --aurora-data DIR; without it the command stream is made and read but not drawn
 *   --shots P:N,..   the pictures of those copies to the display as P-aurora-<N>.png (Aurora's test pictures);
 *                    A-B for every copy from A to B (8192 at most)
 *   --stream FILE    the command stream the GPU read (stage 3b's test file)
 *   --wav FILE       the sound as a WAV file too; --mute: no sound device (agent runs)
 *   --ax-record FILE the mixer's every input and output, list by list (a test recording: app_sound.c)
 *   --trace OUT      also writes OUT.states: the machines' blocks after each step (the core's debug.traceStates);
 *                    with --original-game (no step of ours runs) a line and a row once a game frame, kind G
 *
 *   --demo           the menu's demo race: the race block's race as a free run, seat 0 driven by its CPU, never out;
 *                    as GX's own attract demo (sim_demo.h): no course view or countdown, each race on a course drawn
 *                    as the title draws (its formula, from the demo's course list), 11040 frames a race and then the
 *                    next (the game's hand-back)
 *   --demo-courses L the demo's course list (and Solo's): quickplay (the default: Quick Play's courses, the protocol's
 *                    CoursePool) or game (the title's own 14)
 *   --demo-grid      the demo's start as a race of ours: the course intro and the countdown on the grid
 *   --demo-course N  every demo race on course N (no draw); --demo-frames N: the frames of a race (0: one race, no
 *                    switch); --demo-seed N: the draw's generator word (default: from the host clock)
 *   --demo-every-course  the draw keeps courses the native program cannot run yet (none now; 26 runs since 2026-11-14)
 *   --data DIR       the launcher's data folder (M1): DIR/settings.json, the player's settings (Options writes them
 *                    back), and DIR/recomp-user as --user-dir unless that is given
 *   --import-gci FILE  a GameCube save of F-Zero GX (Dolphin's .gci, the US game's) taken over as the player's game
 *                    progression at the start (menu_progress.h): checked as the game checks its save, copied into
 *                    DIR/progression with --data; the file itself is only read
 *   --import-emblem FILE  a GameCube emblem file of F-Zero GX (Dolphin's .gci, "fze...") taken as the player's emblem
 *                    (menu_emblem.h): checked as the game checks one, copied to DIR/emblem/emblem.gci with --data (the
 *                    player's emblem from then on); the file itself is only read
 *   --user-dir DIR   the player's folder (the launcher's user folder, as the runner's): Aurora's caches in DIR/Aurora
 *                    unless --aurora-data says otherwise; the controller ports and mappings (Config/Dolphin.ini,
 *                    Config/GCPadNew.ini) and the card folder the core reads the controller options from (app_input.h);
 *                    without it port 1 is what the launcher's first start gives (the adapter, a gamepad, the keyboard)
 *   --disc-probe P   whether P (a disc image or a folder, as --disc takes) is a usable game disc (app_disc_probe):
 *                    "usable" or the sentence why not on standard output, exit 0 or 1; nothing else runs
 *   --game DIR       the same as --disc (the launcher's word); --module X and --no-mods are taken and left
 *                    DIR may be a game folder (DIR/sys, DIR/files), a 0.6.5 launcher's data folder or its
 *                    recomp-game folder: the prepared game is found, its record checked and its written words read as
 *                    the stock ones (app_disc.h, port/native/disc/M2DISC.md); nothing is written into it
 *   --title TEXT     the window's name (the launcher's); --fzgx-log FILE: the output into FILE, 19 runs kept beside it
 *                    (app_launch.c); the core's exit code (EXIT_RACE_OVER, EXIT_LEFT_RACING) is the process's
 *   --controllers USER  the launcher's controller helper: handed to app_pad.c (not in the native program yet)
 *   --menu FONTDIR   the start menu over the demo race (app_menu.c; --menu-script FILE; --no-title / --title:
 *                    the main page or the title view first, over Options' Skip title screen)
 *   --bundle DIR     the mod bundle (mod.bin, manifest.json, patches.json) a race from the menu's Solo -> RACE is
 *                    raced with: its launch text's "bundle" (app_core.h app_core_race_begin; without it no race)
 *   --show           the picture in the program's own window, the whole primary monitor (app_window.c; Windows);
 *                    RECOMP_NO_SHOW=1 keeps it hidden. Closing it ends the program.
 *   --lobby URL      Quick Play over the network (port/native/net, net_lobby.h): a coordinator's ws://HOST:PORT/ws (or
 *                    wss://), the lobby's events in the log; a match start is raced over the relay (with --demo and
 *                    --bundle: M0's handover, NETRACE.md), its reports and its end sent; the frames on the clock. With
 *                    --menu the player picks a lobby on the Online pages (menu/menu_online.h); without it, or with
 *                    --lobby-queue, the link queues at once. --lobby-name NAME the racer's name, --lobby-chat TEXT a
 *                    chat line once in the lobby. --lobby-script FILE (a test's): the menus' link, no queue, the
 *                    file's lines played through the Online pages' acts (custom lobbies: net/README.md)
 *                    Without --lobby: a package's player start takes the settings' "server", else the official
 *                    server (official_lobby; --lobby-official the same in a test, never the built-in address)
 *   --pace-every-frame  pace the frames that show nothing too (the game's loads; app_frame_unshown)
 *   --screen-normal  the game's screen option Normal (4:3) instead of Wide Screen (16:9, the default, as the
 *                    launcher's "widescreen": true); the picture's shape follows it
 *   --no-true-widescreen  the game's own Wide Screen view (its cut of the vertical view) instead of true
 *                    widescreen's (port/image/sites_view.py; the launcher's trueWidescreen)
 *   --no-mute-city-ground-fix  the Mute City ground's lights as the game draws them on 1, 3 and 43 (the launch file's
 *                    "muteCityGroundFix": false; port/core/src/course_fix.h)
 *   --hfr N          high refresh: "Up to N" pictures a second (the launch file's auroraHighRefresh; the core's run ahead,
 *                    port/core/src/runahead.cpp: the largest multiple of 60 at or under N and the window's screen's rate).
 *                    Default with --show 240, without 0; 0: none between, the game's 60
 *   --rivals-log FILE   tests: every displayed race frame's rivals through rollbacks (port/core/src/rivals.h), for
 *                    the offline measure of their smoothing
 *   --no-pace        no clock pace for the window's frames (a measuring tool: how fast the program and Aurora go)
 *   --config FILE    the launch file, the runner's own (protocol/launch.toml), read by port/core (app_core.h): the
 *                    picture settings (the screen option, true widescreen's word, Aurora's switches), and with a
 *                    "match" or "replay" the race (the race block, the seats' block, the image) in place of
 *                    --race-from; --screen-normal is the launch file's "widescreen": false
 *   --mode-file FILE.fzmode  with --config's match (one with no setup.mode): the mode file compiled here
 *                    (port/native/fzmode) and started as the match's game mode, its parameters at their defaults, as the
 *                    launcher would write it compiled; the compiler's errors refuse the start
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif

#include "app_boot.h"
#include "app_crash.h"
#include "app_driver.h"
#include "app_hang.h"
#include "app_seam.h"
#include "app_disc.h"
#include "app_setup.h"
#include "app_input.h"
#include "app_launch.h"
#include "app_prepgfx.h"
#include "app_rt.h"
#include "app_races.h"
#include "app_sceneload.h"
#include "sim_facts.h"
#include "sim_image.h"
#include "sim_step.h"
#include "sim_os.h"
#include "gfx.h"
#include "sim_demo.h"
#include "app_core.h"
#include "app_sound_render.h"   /* --sound-fx-check, --sound-device-rate */
#include "app_sound_acou.h"     /* --sound-acoustics */
#include "app_modes.h"
#include "app_balance.h"
#include "app_presets.h"
#include "app_open.h"
#include "app_paths.h"
#include "app_presence.h"
#include "app_install.h"
#include "app_update.h"
#include "entry_cpu.h"
#include "app_start.h"
#include "app_version.h"
#include "app_report.h"
#include "app_kdiag.h"
#include "../net/net_lobby.h"
#include "menu_progress.h"
#include "menu_emblem.h"
#include "app_tv.h"

void app_os_init_arena(void);
int app_step_rows(const char *path);
int app_step_trace(const char *path);
void app_step_finish(void);
void app_step_demo(void);
uint64_t app_step_count(void);
uint32_t app_step_last(void);
void app_step_split(double out[3], uint64_t gfx[2]);
void app_step_cpu_split(double out[2]);
void app_gfx_end(void);
extern gfx_config app_gfx_config;
void app_sound_field(void);
uint64_t app_sound_lists(void);
int app_sound_wav(const char *path);
int app_sound_ax_record(const char *path);
extern const char *app_sound_library;
extern int app_sound_muted, app_sound_volume, app_sound_click_test, app_sound_crackle_trace, app_sound_headroom_trace,
    app_sound_headroom_off;
extern const char *app_menu_fonts, *app_menu_script;   /* app_menu.c */
void ppc_fpenv_enter(void);
void ppc_fpenv_leave(void);

app_disc app_the_disc;
static sim_arena s_arena;
__thread sim_arena *app_arena = &s_arena;   /* per thread, as ppc_mem_bias (app_worker.cpp) */
static app_boot_info s_boot;

static uint64_t s_frames, s_frame_limit = 600;
extern int app_direct_on;
extern __thread int app_demo_on;
extern int app_demo_pool, app_demo_attract, app_demo_every_course;   /* app_direct.c, app_step.c */
extern uint32_t app_demo_frames, app_demo_seed;
int app_sound_playing(void);
void app_sound_begin(void);
void app_sound_end(void);
void *app_window_open(void);
void app_window_frame(int paced);
void app_window_pump(void);
extern int app_window_closed;

#define FIELD_TICKS 675676u /* one NTSC field (59.94 Hz) of the 40.5 MHz time base */

void app_os_frame(void);
void app_os_run_workers(void);
/* the Quick Play link (port/native/net/net_lobby.h; C++, its own thread) */
int app_lobby_start(const char *url, const char *name);
int app_lobby_start_with(const char *url, const char *name, int menus);
void app_lobby_frame(void);
void app_sound_attention(int moment);   /* app_sound.c: the lobby's moments noticed (net_lobby.h app_lobby_attention) */
void app_lobby_chat(const char *text);
int app_lobby_on(void);
void app_vi_retrace(void);
void gfx_dev_debug(const char *where);
void app_cri_wait(void);
void app_cri_field(void);
extern uint64_t app_setup_frame;   /* app_setup.c: the disc screen's own frames while it runs before the game */
uint64_t app_frame_number(void) { return app_setup_frame ? app_setup_frame : __atomic_load_n(&s_frames, __ATOMIC_RELAXED); }

/* A frame with no copy to the display shows nothing (the game's loader: fn_1_3F75C waits on its queue, one step a
 * field, about 110 fields at the boot and at each demo course switch). Ours, not the game's: such a frame is not
 * paced (the window's clock, the speakers) and its sound is not sent to the device (the WAV keeps it), so a load
 * takes the host's time rather than the console's. The game sees the same fields and virtual clock either way.
 * --pace-every-frame paces them as the console would. */
int app_frame_unshown;
/* a start that shows its window (--show, or a player's start; app_input.c: a start without it is a test and never opens a
 * real controller) */
int app_show_asked;
const char *app_show_asked_why = "not decided yet";   /* why app_show_asked is what it is (the start report's pads row) */
static int s_pace_every_frame;

/* The start hold (app_menu_start at the demo's first gate sets it; Classic's start too, classic-1). The gate's frame hands Aurora the course's lists for
 * the first time (2.9 MB, 4560 list calls decoded: 44 ms) while the pipeline warm-up still compiles; Aurora then took
 * 85 ms over that frame and the next, 3 frames queued behind them and the next was decoded and never drawn (a catch-up
 * at copies 11-13 in about one paced start in three, nativepace 2026-11-15: the fade-in's first pictures). Those
 * pictures are still black, so the program waits there once for Aurora to draw what it was given, and the clock's
 * schedule starts again from then (app_window_pace_restart). The wait is 100 ms at most (it was 1 s): the start's veil
 * holds the picture black until a frame is drawn whole. EACH FIELD HAS ONE PACE (decision 41, render1-a4u 2026-11-25):
 * when the start gate HELD, its loop's last turn already paced the field after the last cover frame it handed over, so
 * the restart puts the next deadline there (or at now, if the wait above ran past it) and this frame's own pace does not
 * wait a second field: the race's next frame follows one field after the cover's last (it waited two, 35.8 ms, before).
 * A start whose gate did not hold restarts from now as before. */
int app_start_hold;
void app_window_pace_restart(int field_paced);

/* THE START COVER (app_menu.c "The start's veil"): the picture held black from Aurora's first one (asked before Aurora's start),
 * the start gate below holding the game until every pipeline is made, and the cover lifted at the first frame drawn whole after
 * the ask to show (app_menu.c veil_show: the menu's start over the demo race, a demo's first go with no menu, Classic's first
 * frame with its heaps). Every start that draws the game has it: the demo's (the menu's or not) and Classic's (classic-1; before,
 * Classic had none, so nothing held its first pictures, the renderer's cover never lifted and nothing it made by a draw was
 * counted in play). FONTS: the menu's fonts folder, whose font the preparing screen's words are drawn in (nogxG:
 * AURORA_PREPARE_FONT, named before the library's load; none read: the renderer's own font), and the graphics cache's stamp
 * decided (app_prepgfx.c) */
/* (amd-5) THE RENDERER's TRY WORDS (AURORA_VK_TRY: Aurora's own switch, its experiments for a driver that misbehaves; never a
 * player's default) given to a player in a way that cannot fail silently: the command line's `--vk-try WORDS` (Velopack's stub
 * passes its words on to current\Piconet.exe; unproven on a player's PC) and the file `vk-try.txt` beside settings.json (its
 * words, by commas, spaces or lines; '#' starts a note). They are added to the environment's (the start's: entry_cpu.c) and set
 * as AURORA_VK_TRY before the renderer is loaded. One line at the log's top says the words in force and where each came from,
 * "none" when none; the renderer's own line at its device says what it took (unknown words named there) */
static const char *s_vk_try_word;   /* --vk-try */
static void vk_try_add(char *to, size_t n, const char *words)
{
    size_t at = strlen(to);
    int open = 0;   /* (a word being copied) */
    for (const char *c = words; *c && at + 2 < n; c++) {
        if (*c == '#') {   /* (a note to the line's end) */
            while (c[1] && c[1] != '\n')
                c++;
            open = 0;
            continue;
        }
        const int keep = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '=' || *c == '_';
        if (!keep) {
            open = 0;
            continue;
        }
        if (!open && at > 0 && to[at - 1] != ',')
            to[at++] = ',';
        open = 1;
        to[at++] = (*c >= 'A' && *c <= 'Z') ? (char)(*c - 'A' + 'a') : *c;
        to[at] = 0;
    }
}
static void vk_try_start(const char *settings_dir)
{
    int too_long = 0;
    const char *env = app_start_vk_try(&too_long);
    char file_words[256] = "", line_words[256] = "", all[768] = "";
    char file[1100] = "";
    if (settings_dir) {
        snprintf(file, sizeof file, "%s/vk-try.txt", settings_dir);
        FILE *f = fopen(file, "rb");
        if (f) {
            char text[1024];
            const size_t k = fread(text, 1, sizeof text - 1, f);
            fclose(f);
            text[k] = 0;
            vk_try_add(file_words, sizeof file_words, text);
        } else {
            file[0] = 0;
        }
    }
    if (s_vk_try_word)
        vk_try_add(line_words, sizeof line_words, s_vk_try_word);
    if (env[0])
        snprintf(all, sizeof all, "%s", env);
    vk_try_add(all, sizeof all, file_words);
    vk_try_add(all, sizeof all, line_words);
    if (file_words[0] || line_words[0]) {
#ifdef _WIN32
        SetEnvironmentVariableA("AURORA_VK_TRY", all);
        _putenv_s("AURORA_VK_TRY", all);
#else
        setenv("AURORA_VK_TRY", all, 1);
#endif
    }
    app_report("try words", all[0] ? all : "none",
               "the renderer's try words (AURORA_VK_TRY) in force: %s; from the command line's --vk-try: %s; from the file vk-try.txt beside "
               "settings.json: %s; from the environment at the start: %s%s",
               all[0] ? all : "none", s_vk_try_word ? (line_words[0] ? line_words : "(no word in it)") : "not given",
               file[0] ? (file_words[0] ? file_words : "(the file there, no word in it)") : "no such file",
               env[0] ? env : "not set", too_long ? " (set, but longer than 255 characters: not taken)" : "");
}
static void start_cover(const char *fonts)
{
    void app_menu_veil_start(void);
    app_menu_veil_start();
    if (fonts) {
        static char font[1024];
        snprintf(font, sizeof font, "%s/SairaSemiCondensed-SemiBold.ttf", fonts);
#ifdef _WIN32
        SetEnvironmentVariableA("AURORA_PREPARE_FONT", font);
        _putenv_s("AURORA_PREPARE_FONT", font);
#else
        setenv("AURORA_PREPARE_FONT", font, 1);
#endif
    }
    if (fonts && app_gfx_config.aurora_library)
        app_prepgfx_decide(app_gfx_config.aurora_data_dir ? app_gfx_config.aurora_data_dir : ".", app_gfx_config.aurora_library);
}

/* THE START GATE (nogxD2; the owner 2026-11-23, after the first cold start of the build that draws only by fzr: "I could tell
 * that the race was started in the background because the audio started from midway on the renderer. I would prefer if the race
 * didn't start until all the graphics were prepared"; and the owner's rule: while the ring is on NOTHING runs behind it). Where the
 * renderer prepares every pipeline up front (gfx_prepared_up_front), the start hold's frame (the frame after the demo's first
 * gate: the gate's frame and its draws are handed over, so both drawers have handed their forms over) holds the GAME there while
 * the preparation still has work (gfx_prepare_waiting: the renderer's own word, nothing timed): the game's thread runs no step, so
 * the race, its clock, its sound and its music stand at that frame. Meanwhile it hands the renderer frames with nothing of the game's
 * (gfx_idle_frame: the cover and its ring drawn on them) at the clock's pace and answers the window, so the window and the ring
 * never stop. Then the race goes on from where it stood: its next frame is the first picture shown (the veil's whole frame) and
 * its sound the first heard. A hang guard (10 minutes, as the veil's) lets it go, said loudly. APP_START_GATE=0: no gate (the
 * race runs under the cover, as before). Returns the seconds held. */
static double frame_now_s(void);
/* (amd-072) THE PREPARATION's REFUSAL: the GPU's driver refused one of the game's pipelines (gfx_pipelines_refused: an AMD
 * Radeon RX 6650 XT's driver at its first start, 2026-11-30). The start stops here, under the preparing screen, with the
 * player's message, as a requirement the GPU lacks stops it (app_step.c app_gx_ready): never a race drawn without its
 * pipelines, no other way of drawing. Before, the maker's exit(3) ended the process with no word, or the driver crashed.
 * Noted here (the gate's turns and every frame's end), the program ENDS at the frame's end by the program's one end
 * (app_frame: the hang bound armed, the drawing's end, then the last resort's message and exit 70): app_fail from
 * inside the gate's turn, mid-frame, left Aurora's stop waiting for its thread with no bound (a test start: 20 s, then
 * ended by its driver) */
static const char *s_refused;   /* (the player's words once noted) */
static int pipelines_refused_noted(void)
{
    if (s_refused)
        return 1;
    if (!app_gfx_config.aurora_library)
        return 0;
    const char *why = gfx_pipelines_refused();
    if (!why)
        return 0;
    static char words[700];
    snprintf(words, sizeof words, APP_NAME " can't start: the graphics card's driver could not make the game's graphics pipelines (%s). "
             "A newer graphics driver may fix it.", why);
    app_start_why(words);
    s_refused = words;
    app_say("STOP at frame %llu: the GPU's driver refused one of the game's pipelines: %s; the program ends at this frame's end",
            (unsigned long long)s_frames, why);
    return 1;
}
/* (lost-1) THE GRAPHICS DEVICE's FAILURE: a Vulkan call of the renderer failed after its start (gfx_device_failed: above all a lost
 * device, VK_ERROR_DEVICE_LOST: a player's RX 6600 XT on AMD's driver 26.11.2 at frame 53 of 0.7.50, right after the cover's lift).
 * The renderer has stopped for the run (its thread parked, no frame of ours waited for); its line says the call, the result, the
 * thread and what the driver told (lib/vk/lost.hpp). The program ENDS at this frame's end by the program's one end, as a refused
 * pipeline ends it (app_frame: the player's message, the hang bound, the drawing's end, exit 70). Before, the renderer's thread
 * called exit(3): the exit handlers ran on that thread while the game's went on, read the game's arena through ppc_mem_bias (null
 * there) and faulted; the window froze and the process never ended */
static const char *s_lost;   /* (the player's words once noted) */
static int device_failed_noted(void)
{
    if (s_lost)
        return 1;
    if (!app_gfx_config.aurora_library)
        return 0;
    int lost = 0;
    const char *why = gfx_device_failed(&lost);
    if (!why)
        return 0;
    static char words[400];
    snprintf(words, sizeof words, "%s", lost
             ? APP_NAME " stopped because the graphics card stopped responding. Start the game again. If it keeps happening, "
               "updating the graphics driver may help."
             : APP_NAME " stopped because the graphics card's driver reported an error. Start the game again. If it keeps happening, "
               "updating the graphics driver may help.");
    app_start_why(words);
    s_lost = words;
    app_say("STOP at frame %llu: the graphics device failed (%s): %s; the program ends at this frame's end",
            (unsigned long long)s_frames, lost ? "lost" : "a failed call", why);
    return 1;
}
static double start_gate(void)
{
    const int off = app_start_gate_off();   /* (APP_START_GATE=0, latched at the start: entry_cpu.c) */
    int app_menu_preparing(void);
    if (pipelines_refused_noted() || device_failed_noted())
        return 0;
    if (off || !app_gfx_config.aurora_library || !gfx_prepared_up_front() || !app_menu_preparing() || !gfx_prepare_waiting())
        return 0;
    void app_window_frame(int paced);
    extern int app_window_closed;
    const double t0 = frame_now_s();
    uint64_t idle = 0, turns = 0;
    app_say("start gate: the game held at frame %llu under the preparing screen until every pipeline is made (the race, its clock and "
            "its sound stand)", (unsigned long long)s_frames);
    /* (render1-vk47) the driver's requests each turn too, as the main loop takes them each frame: its quit under the cover posts the
     * window's close (read at this turn's pump) or, with no window, ends the start (app_driver_end) */
    while (gfx_prepare_waiting() && !app_window_closed && !app_driver_end) {
        if (pipelines_refused_noted() || device_failed_noted())
            break;   /* (the frame's end ends the program: app_frame) */
        idle += (uint64_t)gfx_idle_frame();
        turns++;
        if (app_driver_on)
            app_driver_gate_turn();
        app_window_frame(0);   /* (the window's messages and the clock's pace, 59.94 a second) */
        if (frame_now_s() - t0 > 600.0) {
            app_say("start gate: !!! THE GATE'S HANG GUARD FIRED: the preparation still had work after %.1f minutes: the game goes on !!!",
                    (frame_now_s() - t0) / 60.0);
            break;
        }
    }
    const double held = frame_now_s() - t0;
    if (pipelines_refused_noted())   /* (also when the last of the queue refused: the gate opens on its count) */
        app_say("start gate: ENDED UNDER THE COVER after %.0f ms (%llu turns): the GPU's driver refused one of the game's pipelines: "
                "the program ends", held * 1e3, (unsigned long long)turns);
    else if (device_failed_noted())
        app_say("start gate: ENDED UNDER THE COVER after %.0f ms (%llu turns): the graphics device failed: the program ends",
                held * 1e3, (unsigned long long)turns);
    else if ((app_window_closed || app_driver_end) && gfx_prepare_waiting())
        app_say("start gate: ENDED UNDER THE COVER after %.0f ms (%llu turns): %s, the preparation still at work (nothing of it saved "
                "as done): the program ends", held * 1e3, (unsigned long long)turns,
                app_window_closed ? "the window was closed (a driver's quit is its close)" : "its driver's connection ended");
    else
        app_say("start gate: open after %.0f ms (%llu turns, %llu frames of the cover alone handed over): the race goes on from frame %llu",
                held * 1e3, (unsigned long long)turns, (unsigned long long)idle, (unsigned long long)s_frames);
    return held;
}

/* The game's screen option (facts SCREEN_OPTION, main.rel's header + 0x229630): 1 Wide Screen, the game's own 16:9
 * (its aspect getter gives 16/9 to every camera's projection), 0 Normal (4:3). Written every field as the core's
 * boot.cpp OnFrame and PlainField write it (the launcher's "widescreen", true by default): these boots never load the
 * player's options. Drawing reads it, never the step (the trace is the same either way, checked 2026-11-14). Without
 * it the game ran Normal, its 4:3 projection shown in a 16:9 picture: stretched sideways by a third. */
/* --no-pace (a measuring tool): the window's frames as fast as the program and Aurora go, no clock */
static int s_no_pace;
/* --hfr N: high refresh's "Up to N" (-1: not given) */
static long s_hfr = -1;
/* The frames follow the host's clock (a shown or hidden window, or the sound, paced on the clock), as a player's do;
 * 0 for a test's lockstep (AURORA_TEST_LOCKSTEP=1: the game waits for Aurora), --no-pace, or no window and no sound.
 * The menu's motion then takes a field a frame instead of the clock's time (app_menu.c): two runs alike, alike pictures. */
int app_frames_on_clock(void)
{
    extern int app_window_width;
    static int lockstep = -1;   /* (a start switch, read once: this runs several times a frame; waste-audit AUDIT.md #11) */
    if (lockstep < 0) {
        const char *lock = getenv("AURORA_TEST_LOCKSTEP");
        lockstep = lock && lock[0] == '1';
    }
    if (lockstep)
        return 0;
    return (app_sound_playing() || app_window_width > 0 || app_lobby_on()) && !s_no_pace;
}

int app_screen_normal;
float app_picture_shape(void) { return app_screen_normal ? 4.0f / 3.0f : 16.0f / 9.0f; }

/* True widescreen (port/image/sites_view.py): the core's boot (boot.cpp TrueAspectWord, PlainField and OnFrame, through
 * app_core.h) writes the image's word TRUE_ASPECT each field: in Wide Screen 16/9's bits, to the bit the game's own Wide Screen aspect (main.rel rodata 0x49F8),
 * and two app-sites.tsv rows read it at the view sites: fn_1_5948 leaves out Wide Screen's cut of the vertical view
 * (fovy x 0.8660254), fn_1_A6FE8 gives the word's aspect. The race view keeps Normal's whole vertical view and its
 * sides widen. 0 (Normal, or --no-true-widescreen: the launcher's trueWidescreen false) is every site as the game.
 * Drawing only: the trace is the same either way. */
static int s_no_true_widescreen;
/* --rivals-log (app_core.h app_core_rivals_set) */
static const char *s_rivals_log = "";
static int s_no_ground_fix;   /* --no-mute-city-ground-fix */
uint32_t app_true_aspect_word(void) { return app_r32(SIM_IMG_TRUE_ASPECT); }

static int getenv_frame_times_on(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("APP_FRAME_TIMES") != NULL;
    return on;
}
#if (defined(__linux__) && defined(__x86_64__)) || (defined(_WIN32) && defined(_M_X64))
static void samples_write(void);
static const char *s_sample_path;
static volatile uint32_t s_sample_clock;    /* (APP_SAMPLE: the race clock at the last frame's end, app_frame) */
#endif
/* APP_FRAME_TIMES=FILE (a measuring tool, RBPERF.md): a line a frame that shows something, "frame,steps,work_us,
 * interval_us,step,net_us,first_us,extra_us,extra_fifo_bytes,extra_draws,races_us": the steps it ran (re-simulated ones too), its work (from the last frame's pace to this frame's end:
 * what the game, the core and the session took, the pace's wait left out) and the time since the frame before ended.
 * Then (the cost map, ~/projects/costmap/README.md) ",draw_us,overlay_us,tail_us,pace_us,cpu_us,step_cpu_us,net_cpu_us":
 * the game's draw half (its DRAW_ASK 1 to 2: app_present_draw to app_present_depth, the game's drawing calls into the
 * stream), our overlay (gfx_run_overlay_hook: the menu, or over a race the course map, the frame rate and the inputs),
 * the frame before's tail (its end to its pace: app_frame's host work, the lobby, a background race's slice, the
 * window's messages) and its pace (app_window_frame: the clock's wait), so interval = tail + pace + work; and the game
 * thread's own CPU time in the work, in its steps (first and further) and in the network hook (its waits and any time
 * it was not given a CPU left out: Windows QueryThreadCycleTime's TSC cycles at the TSC's rate measured against the
 * performance counter, Linux CLOCK_THREAD_CPUTIME_ID); then ",draw_cpu_us,overlay_cpu_us": the same CPU time in the
 * draw half and in the overlay; then ",copies,aurora_in,aurora_drawn,page_faults,working_set_mib" (below), then the game
 * thread's frame split by phase (render1-vk41: split_take, below).
 * Written through the C library's buffer; nothing of the game reads it. */
double app_thread_cycles(void)
{
#ifdef _WIN32
    ULONG64 c = 0;
    QueryThreadCycleTime(GetCurrentThread(), &c);
    return (double)c;
#else
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
#endif
}
static double frame_now_s(void);
/* the thread cycles' rate (a second's): Linux's are ns; Windows' the TSC's, measured since the first call */
static double thread_cycle_rate(void)
{
#ifdef _WIN32
    static double t0;
    static unsigned long long c0;
    const double t = frame_now_s();
    const unsigned long long c = __builtin_ia32_rdtsc();
    if (t0 == 0)
        t0 = t, c0 = c;
    return t - t0 > 1.0 ? (double)(c - c0) / (t - t0) : 3.0e9;
#else
    return 1e9;
#endif
}
static double s_draw_from, s_draw_s, s_tail_s, s_pace_s, s_pace_from, s_cpu_at, s_draw_cyc_from, s_draw_cyc;
/* app_core.cpp's present sites: the draw half's start and its end (no arguments: a call from a host unit's C++ comes in
 * Windows' registers, README-windows.md "Calls") */
static void frame_times_draw(int end);
void app_frame_times_draw_begin(void) { frame_times_draw(0); }
void app_frame_times_draw_end(void) { frame_times_draw(1); }
static void frame_times_draw(int end)
{
    /* (always: the long frames' line has the draw's time too; the CPU's cycles only for APP_FRAME_TIMES) */
    const double now = frame_now_s(), cyc = getenv_frame_times_on() ? app_thread_cycles() : 0;
    if (!end)
        s_draw_from = now, s_draw_cyc_from = cyc;
    else if (s_draw_from != 0)
        s_draw_s += now - s_draw_from, s_draw_cyc += cyc - s_draw_cyc_from, s_draw_from = 0;
}
static double frame_now_s(void)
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
static FILE *s_frame_times;
static double s_frame_paced_at, s_frame_ended_at;
static uint64_t s_frame_steps_at;
static double s_frame_work_s;   /* the frame before's work (its pace's end to its end), for the lanes' rule */
static double s_paced_end;
/* The lanes' rule (app_partial.cpp LanesFor): OUT[0] this frame's work so far (s), from its pace's end; [1] the frame
 * before's work and [2] its tail (its end to this frame's pace: the host's turn); [3] this frame's number; [4] the
 * frame's period (s): the game's 59.94 a second, whatever the screen's refresh (High refresh's pictures between are
 * Aurora's; what their requests cost the game's thread is in the frame's work, measured). Host timing only. */
void app_frame_for_lanes(double *out)
{
    out[0] = s_paced_end > 0 ? frame_now_s() - s_paced_end : 0;
    out[1] = s_frame_work_s, out[2] = s_tail_s;
    out[3] = (double)app_frame_number();
    out[4] = 1001.0 / 60000.0;
}

/* ---- Long frames (owner 2026-11-20: "a big stutter when loading a new track"; nothing logged a frame of the game's
 * thread that took long: aurora-present's late-frame lines measure the GPU's work only) ----
 * A frame of the shown race whose wall time from the frame before (the start of one app_frame to the next: the host's
 * turn, the pace, then the game's frame) is over LONG_FRAME_S gets one line, at most one each LONG_LINE_GAP_S (the
 * frames between counted in the next line):
 *   app: a long frame: N ms since the frame before (frame F at T ms of the process[, it showed nothing]): the game's
 *   frame W ms (its steps S ms, its draw D ms, our overlay O ms), the host's turn H ms (a background race's slice B ms),
 *   the pace P ms; the game's thread over it: its CPU C ms, the system's ticks: kernel K ms, user U ms; in it: PARTS; the
 *   disc: R reads, M MiB, X ms (every thread's); the course switch: PHASE; the scene load: PHASE; Aurora: K frames waiting
 *   (handed over, not yet decoded)
 * (diag-1) The game's thread's CPU is its cycles over the gap (exact: busy or waiting); kernel and user are the system's
 * own counts, taken at its clock's ticks (15.6 ms steps: measured so on the owner's PC with the timer at 0.5 ms).
 * PARTS are the host's named parts of that frame (app_seam.h app_seam_part: the cut, the new race's first words, the old
 * race's fading field, the old race freed, the Garage's job, the next race's textures, our locks' waits). The parts'
 * times are the frame_times measures (APP_FRAME_TIMES's, taken always: a few clock reads a frame). The game's thread only; nothing of
 * the game reads it. Aurora's own threads (its compiles, its presents) are not in it: they say their own lines. */
#define LONG_FRAME_S 0.050
#define LONG_LINE_GAP_S 0.25
static void long_frame(double now, const double split[3], const double own[3])
{
    static double said_t = -1;
    static unsigned more;
    static app_disc_stat d0;
    app_disc_stat d;
    extern app_disc app_the_disc;
    app_disc_stats(&app_the_disc, &d);
    char parts[512];
    app_seam_parts_take(parts, sizeof parts);   /* (cleared every frame: the next frame's own) */
    const double gap = now - s_frame_ended_at;
    const app_disc_stat was = d0;
    d0 = d;
    static uint64_t copies0;
    gfx_counts c;
    gfx_get_counts(&c);
    const int shown = c.xfb_copies != copies0;   /* (the game's frame just ended sent a copy to the display) */
    copies0 = c.xfb_copies;
    if (s_frame_ended_at == 0 || gap <= LONG_FRAME_S)
        return;
    if (said_t >= 0 && now - said_t < LONG_LINE_GAP_S) {
        more++;
        return;
    }
    extern double gfx_overlay_s;
    const double work = s_frame_paced_at != 0 ? now - s_frame_paced_at : 0;
    char sw[160] = "", sl[64] = "", more_s[64] = "";
    const char *phase = app_races_switch_phase();
    if (phase)
        snprintf(sw, sizeof sw, "; the course switch: %s", phase);
    const char *lp = app_sceneload_phase();
    if (lp)
        snprintf(sl, sizeof sl, "; the scene load: %s", lp);
    if (more)
        snprintf(more_s, sizeof more_s, " (%u more long frames since the last line)", more);
    /* (Aurora's backlog: frames handed over and not yet decoded. Not frames_in - frames_drawn: that also counts every
     * frame decoded and not drawn to catch up since the start, so at 240 Hz it stood at 28-29 in the owner's log of
     * 2026-11-20 with nothing waiting) */
    const uint64_t a_behind = gfx_aurora_behind();
    app_say("a long frame: %.0f ms since the frame before (frame %llu at %.0f ms of the process%s): the game's frame %.1f ms "
            "(its steps %.1f ms, its draw %.1f ms, our overlay %.1f ms), the host's turn %.1f ms (a background race's slice %.1f "
            "ms), the pace %.1f ms; the game's thread over it: its CPU %.1f ms, the system's ticks: kernel %.1f ms, user %.1f ms; "
            "in it: %s; the disc: %llu reads, %.1f MiB, %.1f ms (every thread's)%s%s; Aurora: %llu frames waiting%s",
            gap * 1e3, (unsigned long long)s_frames, app_disc_process_ms(), shown ? "" : ", it showed nothing",
            work * 1e3, (split[0] + split[1] + split[2]) / 1e6, s_draw_s * 1e3, gfx_overlay_s * 1e3, s_tail_s * 1e3,
            app_races_slice_s * 1e3, s_pace_s * 1e3, own[0] * 1e3, own[1] * 1e3, own[2] * 1e3, parts[0] ? parts : "no part of ours named",
            (unsigned long long)(d.reads - was.reads), (double)(d.bytes - was.bytes) / 1048576.0, d.read_ms - was.read_ms, sw, sl,
            (unsigned long long)a_behind, more_s);
    said_t = now, more = 0;
}

/* the shown frames' times since the last take (the driver's `state` perf): their wall time from one frame's end to the
 * next (the driver's held clock left out: app_frame), the longest, the count over LONG_FRAME_S, from which frame */
static struct { double sum, max; uint64_t n, longs, since; } s_perf;
void app_frame_perf_take(int reset, double *mean_ms, double *max_ms, uint64_t *long_frames, uint64_t *since)
{
    *mean_ms = s_perf.n ? s_perf.sum / (double)s_perf.n * 1e3 : 0;
    *max_ms = s_perf.max * 1e3, *long_frames = s_perf.longs, *since = s_perf.since;
    if (reset)
        memset(&s_perf, 0, sizeof s_perf), s_perf.since = s_frames;
}

/* ---- (render1-vk41) The game thread's frame split: APP_FRAME_TIMES's game-split columns, appended to each line after
 * working_set_mib: ",clock,phase,pre_us,site_us,mid_us,frame_us,post_us,field_us,sound_us,cri_us,driver_us,walk_us,ai_us,
 * machines_us,carupdate_us,objects_us,course_us,replay_us,tasks_other_us,present_us,checksum_us,rows_us,marks_us,imm_us,
 * values_us,laneb_us,guard_faults,catchup_us,hook_us,ours_draw_us,ours_overlay_us,world_us,ours_world_us,nax_us". The time stamp
 * counter's marks (sim_step.h
 * sim_split_tsc; a handful a frame, two a sim
 * task call, none a draw), the counter's rate measured against the performance counter from the file's start:
 *   clock, phase  the race clock and the race's phase word at the line (0x28 the countdown, 0x29 the race)
 *   pre    the pace's end to the step site (app_step.c app_step_site): the main loop's top, the frame begin's copy, the pads,
 *          the mode's frame function up to its simulation manager's call
 *   site   the step site whole: the network hook (net_us: a practice's undo log and keys, NetSync), the steps (first_us,
 *          extra_us), the session's words and the site's own rules
 *   mid    the site's end to FRAME (gfx_frame.c gfx_run_frame_layers): fn_1_37AA8's tail, the phase machine, the HFR site
 *   frame  FRAME to FRAME_END (gfx_run_overlay_hook): the game's own draw code (the views, DrawOrdSys, the screen effects,
 *          the 2D and sprites, the delayed free, the depth read-back) with its SDK calls; our rows and packets inside it
 *          (rows .. laneb)
 *   post   the overlay's end to this line: fn_8006FEFC, the frame's end, to VIWaitForRetrace
 *   field  the host turn before this frame's pace (in tail_us): race_field whole; of it sound (app_sound_field: the AI's
 *          DMA interrupts, the game's sound driver and the nax mixer) and cri (the CRI servers: the music's ADX); driver
 *          the driver's requests (app_driver_frame_on, its held clock included; not in tail_us)
 *   walk .. checksum  the shown race's steps on this thread (sim_frame.c, sim_step.h SIM_SPLIT_*): the walk whole, its
 *          task calls by group, the image's checksum
 *   rows .. laneb  our own counted rows (always counted, gfx.h gfx_pk_cyc and gfx_fzr_imm.c): the rows' packets, the marks,
 *          the IMM packets, VALUES before an IMM, lane B's rows 0-7 (GFX_ROW_TSC=1; else 0)
 *   guard_faults  the undo log's guard's first writes caught since the line before (a fault each: port/core page_guard.h)
 *   catchup, hook  the overlay (overlay_us) in two: FRAME_END's packet and the frame's FIFO read ahead (gfx_frame.c
 *          gfx_fifo_catch_up: the GPU side's reading of the frame's commands), then our overlay's own drawing (menu_overlay)
 *   ours_draw, ours_overlay  the counted rows above (all of them) inside FRAME .. FRAME_END and inside the overlay
 *   world, ours_world  of frame: FRAME to the post point after DrawOrdSys (gfx_frame.c gfx_run_post_point: the 3D views
 *          and the ordered draw list; the rest of frame is the screen effects, the 2D, the sprites, the HUD, the depth
 *          read-back), and our rows inside it
 *   nax    of sound: the native mixer's AX lists (app_sound.c DSPSendMailToDSP: nax runs a list, its output pushed); the
 *          rest of sound is the game's own sound driver in the AI's interrupts
 * A mark the frame did not reach (no step site, no FRAME: a menu's frame) gives its columns 0. Reads clocks only. */
static uint64_t s_sp_paced, s_sp_site_in, s_sp_site_out, s_sp_field, s_sp_sound, s_sp_cri, s_sp_driver, s_sp_c0;
static unsigned long long s_sp_ours0[5];
static uint64_t s_sp_guard0;
static double s_sp_t0;
int app_split_timing;            /* (1 while the file is open: app_sound.c reads it) */
uint64_t app_split_nax_ticks;    /* app_sound.c DSPSendMailToDSP: the mixer's AX lists */
uint64_t app_core_guard_faults(void);   /* app_core.cpp */
void app_split_site(int end)   /* (app_step.c app_step_site) */
{
    if (!s_frame_times)
        return;
    const uint64_t t = sim_split_tsc();
    if (!end && !s_sp_site_in)
        s_sp_site_in = t;
    else if (end)
        s_sp_site_out = t;
}
static double split_hz(void)
{
    const double t = frame_now_s();
    const uint64_t c = sim_split_tsc();
    if (s_sp_t0 == 0)
        s_sp_t0 = t, s_sp_c0 = c;
    return t - s_sp_t0 > 1.0 ? (double)(c - s_sp_c0) / (t - s_sp_t0) : 3.0e9;
}
static void split_ours(unsigned long long v[5])
{
    extern unsigned long long gfx_imm_cyc, gfx_imm_vcyc, sim_b5_cyc[10];
    v[0] = gfx_pk_cyc[0], v[1] = gfx_pk_cyc[1], v[2] = gfx_imm_cyc, v[3] = gfx_imm_vcyc, v[4] = 0;
    for (int i = 0; i < 8; i++)
        v[4] += sim_b5_cyc[i];
}
/* this frame's columns into F (0: the line is not written) and every sum back to 0 */
static void split_take(FILE *f)
{
    const uint64_t now = sim_split_tsc(), from = s_sp_paced;
    const double us = 1e6 / split_hz();
#define SPLIT_IN(x) ((x) != 0 && (x) >= from && (x) <= now)
#define SPLIT_US(a, b) ((b) > (a) ? (double)((b) - (a)) * us : 0.0)
    const uint64_t in = s_sp_site_in, out = s_sp_site_out, fr = gfx_split_at[0], fe = gfx_split_at[1], oe = gfx_split_at[2];
    const int has_site = SPLIT_IN(in) && SPLIT_IN(out) && out >= in, has_frame = SPLIT_IN(fr) && SPLIT_IN(fe) && fe >= fr;
    unsigned long long ours[5];
    split_ours(ours);
    const uint64_t faults = app_core_guard_faults();
    if (f) {
        fprintf(f, ",%u,0x%X,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f", app_r32(SIM_CLOCK), (unsigned)app_r16(SIM_PHASE),
                has_site ? SPLIT_US(from, in) : 0.0, has_site ? SPLIT_US(in, out) : 0.0,
                SPLIT_IN(fr) ? SPLIT_US(has_site ? out : from, fr) : 0.0, has_frame ? SPLIT_US(fr, fe) : 0.0,
                SPLIT_IN(oe) && oe >= fe ? SPLIT_US(oe, now) : SPLIT_IN(fe) ? SPLIT_US(fe, now) : 0.0,
                (double)s_sp_field * us, (double)s_sp_sound * us, (double)s_sp_cri * us, (double)s_sp_driver * us);
        static const int order[SIM_SPLIT_N] = {SIM_SPLIT_WALK, SIM_SPLIT_AI, SIM_SPLIT_MACHINES, SIM_SPLIT_CARUPDATE, SIM_SPLIT_OBJECTS,
                                               SIM_SPLIT_COURSE, SIM_SPLIT_REPLAY, SIM_SPLIT_OTHER, SIM_SPLIT_PRESENT, SIM_SPLIT_CHECKSUM};
        for (int k = 0; k < SIM_SPLIT_N; k++)
            fprintf(f, ",%.0f", (double)sim_split_ticks[order[k]] * us);
        for (int i = 0; i < 5; i++)
            fprintf(f, ",%.0f", (double)(ours[i] - s_sp_ours0[i]) * us);
        fprintf(f, ",%llu", (unsigned long long)(faults - s_sp_guard0));
        const uint64_t cu = gfx_split_at[3];
        const int has_overlay = SPLIT_IN(fe) && SPLIT_IN(cu) && SPLIT_IN(oe) && fe <= cu && cu <= oe;
        fprintf(f, ",%.0f,%.0f,%.0f,%.0f", has_overlay ? SPLIT_US(fe, cu) : 0.0, has_overlay ? SPLIT_US(cu, oe) : 0.0,
                has_frame ? (double)(gfx_split_ours[1] - gfx_split_ours[0]) * us : 0.0,
                has_overlay ? (double)(gfx_split_ours[2] - gfx_split_ours[1]) * us : 0.0);
        const uint64_t pp = gfx_split_at[4];
        const int has_world = has_frame && SPLIT_IN(pp) && fr <= pp && pp <= fe;
        fprintf(f, ",%.0f,%.0f,%.0f", has_world ? SPLIT_US(fr, pp) : 0.0,
                has_world ? (double)(gfx_split_ours[3] - gfx_split_ours[0]) * us : 0.0, (double)app_split_nax_ticks * us);
    }
    app_split_nax_ticks = 0;
#undef SPLIT_IN
#undef SPLIT_US
    memcpy(s_sp_ours0, ours, sizeof ours);
    s_sp_guard0 = faults;
    memset(sim_split_ticks, 0, sizeof sim_split_ticks);
    s_sp_site_in = s_sp_site_out = s_sp_field = s_sp_sound = s_sp_cri = s_sp_driver = 0;
}

static void frame_times_end(void)
{
    static int looked;
    if (!looked) {
        looked = 1;
        const char *p = getenv("APP_FRAME_TIMES");
        s_frame_times = p && *p ? fopen(p, "w") : 0;
        if (s_frame_times)   /* (render1-vk41: the game split's FRAME marks, its mixer's; the counter's rate from here) */
            gfx_split_on = 1, app_split_timing = 1, split_hz();
    }
    const double now = frame_now_s();
    const uint64_t steps = app_step_count();
    double split[3], cpu_split[2];
    uint64_t gfx[2];
    app_step_split(split, gfx);   /* (a frame that shows nothing has its own: they are not carried to the next) */
    app_step_cpu_split(cpu_split);
    extern double gfx_overlay_s, gfx_overlay_cycles;   /* (gfx_frame.c: the overlay's time and cycles, summed while on) */
    extern double (*gfx_frame_times_cycles)(void);
    gfx_frame_times_cycles = app_thread_cycles;
    /* the game's thread's own time since the frame before's end (the long frame line: busy or waiting, and in the kernel
     * or not): its cycles (exact) and the system's user and kernel times (counted at the clock's ticks). Two system
     * calls a frame (app_kdiag.h) */
    static double own_cyc, own_user, own_kernel;
    double own[3], user, kernel;
    const double cyc = app_thread_cycles();
    app_kdiag_thread_times(&user, &kernel);
    own[0] = own_cyc != 0 ? (cyc - own_cyc) / thread_cycle_rate() : 0;
    own[1] = kernel - own_kernel, own[2] = user - own_user;
    own_cyc = cyc, own_user = user, own_kernel = kernel;
    long_frame(now, split, own);
    s_frame_work_s = s_frame_paced_at != 0 ? now - s_frame_paced_at : 0;
    if (s_frame_ended_at != 0) {   /* (the driver's `state`: app_frame_perf_take) */
        const double gap = now - s_frame_ended_at;
        s_perf.sum += gap, s_perf.n++;
        s_perf.max = gap > s_perf.max ? gap : s_perf.max;
        s_perf.longs += gap > LONG_FRAME_S;
    }
    if (!s_frame_times) {
        s_draw_s = 0, gfx_overlay_s = 0, s_draw_cyc = 0, gfx_overlay_cycles = 0;
        s_frame_ended_at = now;
        s_frame_steps_at = steps;
        return;
    }
    const double cpu = app_thread_cycles(), rate = thread_cycle_rate();
    if (s_frame_paced_at != 0 && !app_frame_unshown)
    {
        fprintf(s_frame_times, "%llu,%llu,%.0f,%.0f,%u,%.0f,%.0f,%.0f,%llu,%llu,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f", (unsigned long long)s_frames,
                (unsigned long long)(steps - s_frame_steps_at), (now - s_frame_paced_at) * 1e6,
                (now - s_frame_ended_at) * 1e6, app_step_last(), split[0] / 1e3, split[1] / 1e3, split[2] / 1e3,
                (unsigned long long)gfx[0], (unsigned long long)gfx[1], app_races_slice_s * 1e6,
                s_draw_s * 1e6, gfx_overlay_s * 1e6, s_tail_s * 1e6, s_pace_s * 1e6,
                s_cpu_at != 0 ? (cpu - s_cpu_at) / rate * 1e6 : 0.0, cpu_split[0] / rate * 1e6, cpu_split[1] / rate * 1e6,
                s_draw_cyc / rate * 1e6, gfx_overlay_cycles / rate * 1e6);
        /* then ",copies,aurora_in,aurora_drawn": the copies sent to the display so far (the logs' copy numbers) and
         * Aurora's frames handed over and drawn so far (in - drawn: frames not drawn to catch up, plus those waiting) */
        gfx_counts c;
        uint64_t a_in, a_drawn;
        gfx_get_counts(&c);
        gfx_aurora_frames(&a_in, &a_drawn);
        /* and ",page_faults,working_set_mib": the process's page faults so far and its working set (Windows; 0 elsewhere) */
        unsigned long long faults = 0;
        double ws_mib = 0;
#ifdef _WIN32
        PROCESS_MEMORY_COUNTERS pm;
        memset(&pm, 0, sizeof pm);
        if (K32GetProcessMemoryInfo(GetCurrentProcess(), &pm, sizeof pm))
            faults = pm.PageFaultCount, ws_mib = (double)pm.WorkingSetSize / 1048576.0;
#endif
        fprintf(s_frame_times, ",%llu,%llu,%llu,%llu,%.0f", (unsigned long long)c.xfb_copies, (unsigned long long)a_in,
                (unsigned long long)a_drawn, faults, ws_mib);
        split_take(s_frame_times);   /* (render1-vk41: the game split's columns, above) */
        fputc('\n', s_frame_times);
    } else
        split_take(NULL);
    s_draw_s = 0, gfx_overlay_s = 0, s_draw_cyc = 0, gfx_overlay_cycles = 0;
    s_frame_ended_at = now;
    s_frame_steps_at = steps;
}

/* APP_FIELD_CPU=FILE (a measuring tool, course switch study): a line a field, "frame,mode,sub_mode,copies,cpu_us": the
 * game thread's own CPU time over the field (the pace's wait left out by its nature), every field, shown or not */
static void field_cpu_end(void)
{
    static FILE *f;
    static int looked;
    static double last;
    if (!looked) {
        looked = 1;
        const char *p = getenv("APP_FIELD_CPU");
        f = p && *p ? fopen(p, "w") : 0;
    }
    if (!f)
        return;
#ifdef _WIN32
    ULONG64 cyc = 0;
    QueryThreadCycleTime(GetCurrentThread(), &cyc);
    const double now = (double)cyc / 3.0e9;   /* cycles at a nominal 3 GHz: an order, not a measure */
#else
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    const double now = (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
#endif
    gfx_counts c;
    gfx_get_counts(&c);
    fprintf(f, "%llu,%d,%d,%llu,%.0f\n", (unsigned long long)s_frames, (int16_t)app_r16(SIM_MAIN_REL + SIM_REL_BSS + 0x960),
            (int16_t)app_r16(SIM_MAIN_REL + SIM_REL_BSS + 0x962), (unsigned long long)c.xfb_copies,
            last > 0 ? (now - last) * 1e6 : 0.0);
    last = now;
}

/* a race's own field work (the shown race's and a background race's alike, app_races.h) */
static void race_field(void)
{
    const int timed = s_frame_times && !app_race_background;   /* (render1-vk41: the game split's field, sound and cri) */
    const uint64_t t0 = timed ? sim_split_tsc() : 0;
    app_cri_wait();           /* CRI's main server: the one ready thread while the game waits for the field */
    const uint64_t t1 = timed ? sim_split_tsc() : 0;
    app_os_run_workers();     /* the game's one-shot workers resumed this frame (app_os.c: the monitors' JPEG decode) */
    app_os_frame();
    app_card_frame();         /* the memory card's callbacks of the calls since the last frame (app_card.c) */
    app_vi_retrace();
    app_time_advance(FIELD_TICKS);
    const uint64_t t2 = timed ? sim_split_tsc() : 0;
    app_cri_field();          /* at the field: CRI's V-sync and file servers, before the game thread goes on */
    const uint64_t t3 = timed ? sim_split_tsc() : 0;
    app_sound_field();        /* the AI's DMA interrupts that fall in this field, at the recomp's rate (app_sound.c) */
    if (timed) {
        const uint64_t t4 = sim_split_tsc();
        s_sp_field += t4 - t0, s_sp_cri += (t1 - t0) + (t3 - t2), s_sp_sound += t4 - t3;
    }
}

/* the shown race's spare time this frame for a background race (app_races_frame): the field's period less this frame's
 * work so far and a margin for the pace; a fixed slice when the frames are not on the clock (tests) */
static double races_budget(void)
{
    if (!app_frames_on_clock())
        return 0.004;
    const double work = s_paced_end > 0 ? frame_now_s() - s_paced_end : 0;
    double b = 0.0105 - work;
    return b > 0.008 ? 0.008 : b;
}

void app_frame(void)
{
    if (app_race_background) {   /* the background race's field: its host work, then the thread back if its slice is used */
        app_core_screen_field();   /* (the picture it will be shown in: app_core.h) */
        race_field();
        app_races_field_end();
        return;
    }
    frame_times_end();
    field_cpu_end();
#if (defined(__linux__) && defined(__x86_64__)) || (defined(_WIN32) && defined(_M_X64))
    if (s_sample_path) {
        static long until = -1;
        if (until < 0)
            until = getenv("APP_SAMPLE_FRAMES") ? atol(getenv("APP_SAMPLE_FRAMES")) : 0;
        s_sample_clock = app_r32(SIM_CLOCK);   /* (the samples' race clock: once a frame, only while sampling) */
        if (until > 0 && (long)s_frames == until)
            samples_write(), s_sample_path = 0;   /* (APP_SAMPLE_FRAMES=N: written at frame N, not at exit) */
    }
#endif
    __atomic_store_n(&s_frames, s_frames + 1, __ATOMIC_RELAXED);   /* (read on other threads: app_frame_number) */
    app_crash_frame(s_frames);   /* (APP_TEST_CRASH's frame; app_crash.h) */
    app_hang_frame(s_frames);    /* (APP_TEST_HANG's; app_hang.h) */
    {
        /* APP_FRAME_RATE_LOG=1 (a test): once a second of the host's clock, the pictures shown (Aurora's count, what the
         * frame rate readout shows) and the frames, for a run's log: a paced run's pictures a second, part by part */
        static int rate_log = -1;
        static double l0;
        static uint64_t lp0, lf0;
        if (rate_log < 0)
            rate_log = getenv("APP_FRAME_RATE_LOG") != NULL;
        if (rate_log) {
            const double t = frame_now_s();
            const uint64_t pics = gfx_aurora_pictures();
            if (l0 == 0 || t - l0 > 3.0)
                l0 = t, lp0 = pics, lf0 = s_frames;
            else if (t - l0 >= 1.0) {
                app_say("frame rate: frame %llu: %.1f pictures/s, %.1f frames/s", (unsigned long long)s_frames,
                        (double)(pics - lp0) / (t - l0), (double)(s_frames - lf0) / (t - l0));
                l0 = t, lp0 = pics, lf0 = s_frames;
            }
        }
    }
    {
        static SIM_INST uint64_t s_copies_seen;
        gfx_counts c;
        gfx_get_counts(&c);
        app_frame_unshown = !s_pace_every_frame && s_frames > 1 && c.xfb_copies == s_copies_seen;
        s_copies_seen = c.xfb_copies;
        app_seam_frame(app_frame_unshown);   /* a race start's line (app_seam.h) */
        /* a load of the shown race (a run of frames that show nothing, never paced): its wall time and the disc's counts
         * once the picture comes back (app_disc_mark; the start's, a race from the menu's) */
        static SIM_INST double s_load_from;
        static SIM_INST uint64_t s_load_frames;
        if (app_frame_unshown) {
            if (!s_load_frames++)
                s_load_from = frame_now_s();
        } else if (s_load_frames) {
            if (s_load_frames >= 10 && !app_race_background) {
                char what[128];
                snprintf(what, sizeof what, "a load ended (%llu frames showed nothing, %.0f ms)", (unsigned long long)s_load_frames,
                         (frame_now_s() - s_load_from) * 1e3);
                app_disc_mark(&app_the_disc, what);
            }
            s_load_frames = 0;
        }
    }
    /* the screen option and true widescreen's word TRUE_ASPECT: the core's boot writes both (app_core.h), from the launch
     * file or, without one, from --screen-normal and --no-true-widescreen (PlainField each field; OnFrame in a race) */
    app_core_field();
    app_lobby_frame();        /* --lobby: what the network thread brought, the session's answers, the lobby's log */
    app_presence_frame();     /* the player's status on Discord (app_presence.h: read only, its own thread) */
    app_update_frame();       /* the program's updates (app_update.h: read only, its own thread; never in a race) */
    gfx_dev_debug("frame");   /* GFX_DEV_DEBUG=1: the devices' registers once a frame */
    race_field();
    if (app_verbose && (s_frames < 10 || s_frames % 60 == 0))
    {
        gfx_counts c;
        gfx_get_counts(&c);
        app_say("frame %llu (copy %llu): mode %d sub-mode %d, phase 0x%x, intro %u, race clock %u, %llu steps, %llu sound lists", (unsigned long long)s_frames,
                (unsigned long long)c.xfb_copies,
                (int16_t)app_r16(SIM_MAIN_REL + SIM_REL_BSS + 0x960), (int16_t)app_r16(SIM_MAIN_REL + SIM_REL_BSS + 0x962),
                (unsigned)app_r16(SIM_PHASE), app_r32(SIM_BSS(0x26C28)), app_r32(SIM_CLOCK),
                (unsigned long long)app_step_count(), (unsigned long long)app_sound_lists());
    }
    /* test pictures with a software renderer: the program waits for Aurora every 30 frames rather than running so
     * far ahead that Aurora stops ("too many bytes behind"); not when the frames are on the clock (a paced test: Aurora
     * keeps up, and a wait of ~110 ms every 30 frames was a stall the paced pictures and the menu's clock then showed) */
    if (app_gfx_config.aurora_library && app_gfx_config.shot_count && s_frames % 30 == 0 && !app_frames_on_clock())
        gfx_wait_pictures(60000);
    /* the start hold (above): the frame after the gate's has handed the gate's copy over */
    /* (nogxG, the owner 2026-11-23: "While the ring is on nothing should be playing in the background") under the preparing
     * screen (app_menu.c app_menu_preparing) the start is not over: no sound goes to the device until the picture is shown */
    {
        int app_menu_preparing(void);
        static int due, said;
        static uint64_t from;
        if (app_start_hold || !app_menu_fonts)
            due = 1;
        if (due && app_menu_preparing()) {   /* (render1-vk21: a demo start with no menu holds its sound the same way) */
            if (!said)
                said = 1, from = (uint64_t)s_frames, app_say("sound: held under the preparing screen: none until the picture is shown");
        } else if (due) {
            if (said == 1)
                said = 2, app_say("sound: the preparing screen is over after %llu program frames: the game's sound goes to the device from now",
                                  (unsigned long long)((uint64_t)s_frames - from));
            app_sound_begin();   /* the program's start is over (the menu's set-up done; at once without a menu): the game's
                              * sound goes to the device from here, the device itself starting after the hold (app_sound.c) */
        }
    }
    if (app_start_hold && ++app_start_hold > 2) {
        app_start_hold = 0;
        const double held = start_gate();
        s_frame_ended_at += held;   /* (nogxD2: the seconds the gate held the game are not the frame's) */
        app_prepgfx_start_over();   /* (the cache's stamp, once the cover has nothing left to make: app_prepgfx.c) */
        if (app_gfx_config.aurora_library && app_frames_on_clock()) {
            /* (100 ms at most, prep4 2026-11-22: the game's thread never waits long on the drawing; a cold cache on a
             * loaded PC kept Aurora behind for over a second here, one 1.1 s frame. The pictures are under the veil:
             * a catch-up of black ones is never seen) */
            gfx_wait_pictures(100);
            app_window_pace_restart(held > 0);   /* (the gate's loop paced the field ahead: above) */
        }
    }
    /* the window's messages, then the clock's pace (59.94): with a window or with sound, as the recomp's emulator keeps
     * the console's speed by its clock (CoreTiming::Throttle) and its sound follows the frames (app_sound.c, nax/queue.h);
     * not for --no-pace, a frame that shows nothing, or a test with neither (as fast as it goes) */
    extern int app_window_width;
    /* (with --lobby too: a race over the relay follows real time, port/core schedule.cpp, as a player's game does) */
    app_races_cut();                   /* the background race's cut, when asked (app_races.h) */
    if (app_race_background)
        return;                        /* (back here as a live fade's outgoing race: its field is over, app_races.c) */
    gfx_retire_tick();                 /* memory let go, freed once Aurora has decoded past it (gfx.h) */
    app_races_frame(races_budget());   /* a background race in the frame's spare time (app_races.h) */
    app_races_cover_sample();          /* (the next frame's full cover allowed: app_races.h) */
    /* the driver's requests (app_driver.h; without --driver one branch): here, the frame drawn and before its window's
     * messages and the next frame's input are taken; the seconds its held clock stood are not the frame's */
    if (app_driver_on) {
        const uint64_t d0 = s_frame_times ? sim_split_tsc() : 0;
        s_frame_ended_at += app_driver_frame_on();
        if (d0)
            s_sp_driver += sim_split_tsc() - d0;   /* (render1-vk41: the game split's driver) */
    }
    s_pace_from = frame_now_s();   /* (the pace's parts: APP_FRAME_TIMES's and the long frames' line) */
    app_window_frame(s_no_pace || app_frame_unshown || !(app_window_width > 0 || app_sound_playing() || app_lobby_on()));
    s_paced_end = frame_now_s();
    if (s_frame_times)
        s_sp_paced = sim_split_tsc();   /* (render1-vk41: the game split's marks are taken from here) */
    s_frame_paced_at = s_paced_end;
    s_tail_s = s_pace_from - s_frame_ended_at, s_pace_s = s_frame_paced_at - s_pace_from;
    if (s_frame_times)
        s_cpu_at = app_thread_cycles();
    void app_original_frame(void);
    app_original_frame();   /* (the original game's first frame: the player's settings and save, app_original.c) */
    {   /* SIM_LZSS_CHECK=1 (tests): each LZSS decode's numbers and its comparison with the game's own (sim_rules_lzss.c) */
        int sim_rule_lzss_take(double v[10]);
        double v[10];
        while (sim_rule_lzss_take(v))
            app_say("[lzss] frame %llu: decode %.0f: input %.0f bytes, output %.0f (size %.0f), %.0f reader calls, %.0f refills; "
                    "host %.3f ms, game %.3f ms: %s", (unsigned long long)s_frames, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7],
                    v[8] > 0 ? "EQUAL" : v[8] == 0 ? "DIFFERING" : "returned early, not compared");
    }
    void app_step_trace_original_frame(uint64_t frame);
    app_step_trace_original_frame(s_frames);   /* (--original-game --trace: the race's state once a game frame, app_step.c) */
    int app_original_end_held(void);   /* app_original.c: a card write of the original game's ends first */
    /* (amd-072: pipelines_refused_noted, a refused pipeline of the game's, ends the program here too, with the player's message;
     * lost-1: device_failed_noted, a failed Vulkan call of the renderer's, a lost device above all, the same way) */
    /* (Piconet TV's restart point, app_tv.h: a long run ends at a quiet point to be started again) */
    const int tv_restart = app_tv_restart_now();
    if ((s_frames >= s_frame_limit || app_window_closed || app_driver_end || pipelines_refused_noted() || device_failed_noted() ||
         tv_restart) &&
        !app_original_end_held()) {
        if (s_frame_times)
            fclose(s_frame_times), s_frame_times = 0;
        app_say("%llu frames: %s; the program ends (%llu steps run)", (unsigned long long)s_frames,
                s_refused ? "the GPU's driver refused one of the game's pipelines" : s_lost ? "the graphics device failed"
                : app_window_closed ? "the window was closed"
                : app_driver_end ? "its driver's connection ended" : tv_restart ? "Piconet TV's restart point" : "the frame limit",
                (unsigned long long)app_step_count());
        void app_window_pace_say(void);
        app_window_pace_say();   /* (the pace's end line: app_pace.h) */
        fflush(stderr);
        if (s_refused || s_lost)
            app_last_resort(NULL);   /* (the player's message, before the hang bound: its box waits for the player) */
        app_hang_ending();   /* (5 s for what follows, then the end at once: app_hang.c) */
        /* the drawing ends before exit: Aurora's own C++ statics are torn down by exit before this program's atexit
         * handlers run (they were registered later, at its dlopen), while its thread still draws the queued frames */
        app_sound_end();   /* the sound first, faded to silence and its device closed (app_sound.c), as the recomp stops its
                            * sound stream before the rest: the drawing's end takes a quarter of a second and more */
        app_step_finish();
        app_gfx_end();
        void app_original_at_end(void);
        app_original_at_end();   /* (Solo's F-ZERO GX: the program again as the original game, app_original.c) */
        app_exit(s_refused || s_lost ? 70 : tv_restart ? APP_TV_RESTART_EXIT : 0);   /* (our handlers, then the end at once: app_launch.h;
                                                                         * 70 as app_fail's; the TV's restart its own) */
    }
}

app_boot_info *app_boot_of(void) { return &s_boot; }

static void game_main(void *unused)
{
    (void)unused;
    /* main.dol's main: the language word, then its init (the exception vectors it writes have no native meaning) */
    app_w32(0x801A66B4u, 0);
    ((void (*)(void))sim_fn_host(0x80005660u))();
    /* fn_8000591C, natively: main.rel is at its pinned place; the arena's low end after it, the high end kept */
    const uint32_t lo = app_r32(0x801A6428u);
    if (lo > s_boot.rel_base)
        app_fail("main.dol's init took the arena up to 0x%08X, past main.rel's pinned place 0x%08X", lo, s_boot.rel_base);
    app_w32(0x801A6428u, (s_boot.rel_end + 31u) & ~31u);
    if (app_verbose)
        app_say("main.dol's init done (arena 0x%08X..0x%08X); main.rel's prolog at 0x%08X", app_r32(0x801A6428u),
                app_r32(0x801A6790u), s_boot.rel_prolog);
    ((void (*)(void))sim_fn_host(s_boot.rel_prolog))();
    app_fail("main.rel's prolog returned (its main loop never does)");
}
void app_game_main(void *unused) { game_main(unused); }   /* a background race's boot (app_races.c) */

/* --dump FILE: main memory (0x80000000..0x81800000, the console's bytes) when the program ends, the form of a
 * recomp .ram dump, for bootcheck and the comparisons (and FILE.l1, FILE.win beside it) */
static const char *s_dump;
static void dump_file(const char *prefix, const char *ext, uint32_t from, uint32_t size)
{
    char path[4096];
    snprintf(path, sizeof path, "%s.%s", prefix, ext);
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(app_g(from), 1, size, f) != size)
        fprintf(stderr, "app: cannot write %s\n", path);
    if (f)
        fclose(f);
}
void app_dump_arena(const char *prefix)
{
    dump_file(prefix, "ram", 0x80000000u, 0x01800000u);
    /* the locked cache (0xE0000000, 16 KiB) beside it, as the recomp's .l1 */
    dump_file(prefix, "l1", 0xE0000000u, 0x4000u);
    /* and the image's data window (0x81800000, 384 KiB) as the recomp's .win: the control block, the race block,
     * the generator log (memmap.GENERATOR_LOG) */
    dump_file(prefix, "win", 0x81800000u, 0x60000u);
    dump_file(prefix, "lc", SIM_ARENA_LC, SIM_ARENA_LC_SIZE);
    dump_file(prefix, "hw", SIM_ARENA_HWREGS, SIM_ARENA_HWREGS_SIZE);
    /* the machine table's mapping (app_os.c, the view the game reads the car data by: fn_1_82EDC) */
    dump_file(prefix, "map", SIM_ARENA_CARDATA, SIM_ARENA_CARDATA_SIZE);
    extern __thread uint8_t *app_aram;   /* app_sound.c */
    if (app_aram) {
        char path[4096];
        snprintf(path, sizeof path, "%s.aram", prefix);
        FILE *f = fopen(path, "wb");
        if (!f || fwrite(app_aram, 1, 0x01000000u, f) != 0x01000000u)
            fprintf(stderr, "app: cannot write %s\n", path);
        if (f)
            fclose(f);
    }
}
static void dump_ram(void)
{
    /* FILE itself, FILE.l1 and FILE.win beside it (FILE's .ram left out of theirs) */
    char prefix[4096];
    const size_t n = strlen(s_dump);
    snprintf(prefix, sizeof prefix, "%.*s", (int)(n > 4 && !strcmp(s_dump + n - 4, ".ram") ? n - 4 : n), s_dump);
    FILE *f = fopen(s_dump, "wb");
    if (!f || fwrite(app_g(0x80000000u), 1, 0x01800000u, f) != 0x01800000u)
        fprintf(stderr, "app: cannot write %s\n", s_dump);
    if (f)
        fclose(f);
    dump_file(prefix, "l1", 0xE0000000u, 0x4000u);
    dump_file(prefix, "win", 0x81800000u, 0x60000u);
}

#if defined(_WIN32)
/* Windows: the sim's vectored handler (sim_os_win.c) reports both; these hooks run first */
extern void (SIM_PROGCALL *sim_os_fault_hook)(void);   /* (SIM_PROGCALL: sim_os.h, Windows-only functions in a hook) */
extern void (SIM_PROGCALL *sim_os_trap_hook)(uint64_t pc);
void sim_os_traps(void);
static void SIM_PROGCALL on_fault_dump(void)
{
    fprintf(stderr, "app: a memory fault: %s holds memory as it left it\n", s_dump);
    dump_ram();
}
static void SIM_PROGCALL on_trap(uint64_t pc)
{
    fprintf(stderr, "app: STOP: arithmetic trap (an integer division by zero?) at pc 0x%llx, frame %llu\n",
            (unsigned long long)pc, (unsigned long long)s_frames);
    fflush(stderr);
}
#else
/* a memory fault with --dump: memory as the fault left it, then the sim's report (its handler, chained) */
static struct sigaction s_sim_segv;
static void on_segv_dump(int sig, siginfo_t *si, void *uc)
{
    static volatile int once;
    if (!once++) {
        fprintf(stderr, "app: a memory fault: %s holds memory as it left it\n", s_dump);
        dump_ram();
    }
    s_sim_segv.sa_sigaction(sig, si, uc);
}

/* an integer division by zero traps on x86-64 and not on the Gekko (divw leaves an undefined result): say where */
static void on_fpe(int sig, siginfo_t *si, void *uc)
{
    (void)sig, (void)uc;
    fprintf(stderr, "app: STOP: arithmetic trap (an integer division by zero?) at pc %p, frame %llu\n", si->si_addr,
            (unsigned long long)s_frames);
    fflush(stderr);
    if (sim_os_crash_hook)
        sim_os_crash_hook(0);   /* (before the fault reporter's: app_crash.c) */
    _Exit(73);
}
#endif

/* APP_SAMPLE=FILE (Linux and Windows x86-64, a measuring tool, RBPERF.md): the game's thread sampled every 0.5 ms (Linux:
 * of its own CPU time, so a sleep is never cut short and the pace stays the game's; at the kernel's tick, 1 ms at 1000 Hz;
 * Windows: of wall time, a wait's samples in the system's modules): its pc, the frame, the race clock at the frame's end before (s_sample_clock), the step count with the place
 * in its top two bits (1 inside a step, 2 inside the network hook: app_step_where), the frame's part (with APP_FRAME_TIMES
 * on: the last of its split marks passed, sample_take) and up to SAMPLE_RETS return addresses
 * on its stack, innermost first. The game's tree units have no unwind tables (on Linux no .eh_frame; app_watch.c), so
 * the stack is read, not unwound: a word counts as a return address when it lies in the program's own code and a call
 * instruction ends just before it (sample_after_call), so data words never count; a stale return address left in a
 * live frame can still come between the live ones (callers are hints, the pc is exact). Linux: a signal on the game
 * thread itself (its own timer); Windows (render1-vk62): a thread of its own suspends the game thread, takes its
 * registers and its stack's words (no lock, no allocation while it is held), resumes it, then reads the copy. Written
 * at exit (or at frame APP_SAMPLE_FRAMES) as "B code_start code_end", then lines "S frame clock step part pc ret ..." (each
 * ret from code_start, all in hex but the first three), then the modules as "M ..." lines
 * (Linux: /proc/self/maps; Windows: "M base size path") for the names off the machine. Off (unset or empty): nothing
 * runs; on, the frame's end stores the clock once a frame. Sampling only: no game state is read but the clock word. */
#if (defined(__linux__) && defined(__x86_64__)) || (defined(_WIN32) && defined(_M_X64))
#define SAMPLES_MAX 400000                  /* (200 s of samples) */
#define SAMPLE_RETS 30
typedef struct { uint32_t frame, clock, step, phase, n; uint64_t pc; uint32_t ret[SAMPLE_RETS]; } sample_t;
static sample_t *s_samples;
static volatile uint32_t s_sample_n;
static uintptr_t s_code_lo, s_code_hi;      /* the program's own code (its image): where a return address can be */
/* a return address: in the program's code, a call instruction ending just before it (as app_watch.c after_call) */
static int sample_after_call(uint64_t a)
{
    if (a < (uint64_t)s_code_lo + 8 || a >= (uint64_t)s_code_hi || a - (uint64_t)s_code_lo > 0xFFFFFFFFull)
        return 0;
    const uint8_t *p = (const uint8_t *)(uintptr_t)a;
    return p[-5] == 0xE8 ||                                   /* call rel32 */
           (p[-2] == 0xFF && (p[-1] & 0x38) == 0x10) ||       /* call r/m (register) */
           (p[-3] == 0xFF && (p[-2] & 0x38) == 0x10) ||       /* call [r+disp8] */
           (p[-6] == 0xFF && (p[-5] & 0x38) == 0x10) ||       /* call [rip+disp32], [r+disp32] */
           (p[-7] == 0xFF && (p[-6] & 0x38) == 0x10);         /* (with a SIB byte) */
}
/* one sample from the thread's pc and the words of its stack from its rsp up (n of them) */
static void sample_take(uint64_t pc, const uint64_t *words, size_t n)
{
    if (!s_samples || s_sample_n >= SAMPLES_MAX)
        return;
    sample_t *x = &s_samples[s_sample_n];
    extern uint32_t app_step_last(void);
    extern volatile int app_step_where;   /* app_step.c: 1 inside a step, 2 inside the network hook */
    x->frame = (uint32_t)s_frames, x->clock = s_sample_clock;
    x->step = app_step_last() | (uint32_t)app_step_where << 30;
    /* the frame's part: the last of APP_FRAME_TIMES's split marks passed (time stamps the frame took already; 0 when
     * that file is off): 1 pre (from the pace's end), 2 the step site, 3 mid, 4 FRAME (the world draw), 5 the post point
     * (the 2D, the effects, the HUD), 6 FRAME_END (the overlay's catch-up), 7 our overlay's drawing, 8 post (the frame's
     * end, the host's field: the sound, the driver, the pace) */
    const uint64_t marks[8] = {s_sp_paced, s_sp_site_in, s_sp_site_out, gfx_split_at[0], gfx_split_at[4], gfx_split_at[1],
                               gfx_split_at[3], gfx_split_at[2]};
    uint32_t phase = 0;
    uint64_t latest = 0;
    for (uint32_t i = 0; i < 8; i++)
        if (marks[i] && marks[i] >= latest)   /* (a tie: the later mark, as the overlay's two with no hook) */
            latest = marks[i], phase = i + 1;
    x->phase = phase;
    x->pc = pc;
    uint32_t k = 0;
    for (size_t i = 0; i < n && k < SAMPLE_RETS; i++)
        if (sample_after_call(words[i]))
            x->ret[k++] = (uint32_t)(words[i] - (uint64_t)s_code_lo);   /* (from the code's start: "B" below) */
    x->n = k;
    s_sample_n++;
}
static void samples_write_modules(FILE *f);
static void samples_write(void)
{
    FILE *f = s_sample_path ? fopen(s_sample_path, "w") : 0;
    if (f)   /* (the return addresses are written from the code's start; the pc whole) */
        fprintf(f, "B %llx %llx\n", (unsigned long long)s_code_lo, (unsigned long long)s_code_hi);
    for (uint32_t i = 0; f && i < s_sample_n; i++) {
        const sample_t *x = &s_samples[i];
        fprintf(f, "S %u %u %u %u %llx", x->frame, x->clock, x->step, x->phase, (unsigned long long)x->pc);
        for (uint32_t k = 0; k < x->n; k++)
            fprintf(f, " %x", x->ret[k]);
        fputc('\n', f);
    }
    if (f)
        samples_write_modules(f), fclose(f);
}
#endif
#if defined(__linux__) && defined(__x86_64__)
#include <ucontext.h>
#include <sys/syscall.h>
#include <unistd.h>
static void on_sample(int sig, siginfo_t *si, void *ctx)
{
    (void)sig, (void)si;
    const ucontext_t *uc = (const ucontext_t *)ctx;
    const uint64_t *sp = (const uint64_t *)uc->uc_mcontext.gregs[15] /* REG_RSP */;
    extern __thread uint8_t *ppc_mem_bias;
    const uint8_t *top = ppc_mem_bias && (const uint8_t *)sp >= ppc_mem_bias + SIM_ARENA_STACK &&
                                 (const uint8_t *)sp < ppc_mem_bias + SIM_ARENA_STACK + SIM_ARENA_STACK_SIZE
                             ? ppc_mem_bias + SIM_ARENA_STACK + SIM_ARENA_STACK_SIZE : (const uint8_t *)(sp + 1024);
    sample_take((uint64_t)uc->uc_mcontext.gregs[16] /* REG_RIP */, sp, (size_t)(top - (const uint8_t *)sp) / 8);
}
static void samples_write_modules(FILE *f)
{
    FILE *m = fopen("/proc/self/maps", "r");
    char line[1024];
    while (m && fgets(line, sizeof line, m))
        fprintf(f, "M %s", line);
    if (m)
        fclose(m);
}
static void samples_start(void)
{
    s_sample_path = getenv("APP_SAMPLE");
    if (!s_sample_path || !*s_sample_path || !(s_samples = (sample_t *)malloc(sizeof(sample_t) * SAMPLES_MAX))) {
        s_sample_path = 0;   /* (APP_SAMPLE set but empty is off) */
        return;
    }
    {   /* the program's own code: its executable mapping that holds this function */
        FILE *m = fopen("/proc/self/maps", "r");
        char line[1024];
        const uintptr_t here = (uintptr_t)&on_sample;
        while (m && fgets(line, sizeof line, m)) {
            unsigned long long lo, hi;
            char perm[8];
            if (sscanf(line, "%llx-%llx %7s", &lo, &hi, perm) == 3 && perm[2] == 'x' && here >= lo && here < hi)
                s_code_lo = (uintptr_t)lo, s_code_hi = (uintptr_t)hi;
        }
        if (m)
            fclose(m);
    }
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_sample;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGRTMIN + 3, &sa, 0);
    struct sigevent ev;
    memset(&ev, 0, sizeof ev);
    ev.sigev_notify = SIGEV_THREAD_ID;
    ev.sigev_signo = SIGRTMIN + 3;
    ev._sigev_un._tid = (int)syscall(SYS_gettid);
    timer_t t;
    struct itimerspec its = {{0, 500000}, {0, 500000}};
    /* (render1-vk62) the thread's CPU clock: a wall clock's signal woke the pace's nanosleep early, so a sampled run went
     * unpaced (the frames back to back, the hand-over to Aurora then waited on) */
    if (timer_create(CLOCK_THREAD_CPUTIME_ID, &ev, &t) == 0)
        timer_settime(t, 0, &its, 0);
    app_at_end(samples_write);
}
#elif defined(_WIN32) && defined(_M_X64)
static HANDLE s_sample_thread;              /* the game's thread (a real handle) */
#define SAMPLE_COPY_WORDS 8192              /* (64 KiB of its stack from rsp, at most) */
static uint64_t s_sample_words[SAMPLE_COPY_WORDS];
static DWORD WINAPI sample_loop(LPVOID unused)
{
    (void)unused;
    HANDLE timer = CreateWaitableTimerExW(NULL, NULL, 0x00000002 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    while (s_samples && s_sample_n < SAMPLES_MAX && s_sample_path) {
        if (timer) {
            LARGE_INTEGER due;
            due.QuadPart = -5000;   /* 0.5 ms, in 100 ns units, relative */
            SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE);
            WaitForSingleObject(timer, INFINITE);
        } else
            Sleep(1);
        if (SuspendThread(s_sample_thread) == (DWORD)-1)
            break;
        CONTEXT c;
        memset(&c, 0, sizeof c);
        c.ContextFlags = CONTEXT_CONTROL;
        size_t n = 0;
        int ok = GetThreadContext(s_sample_thread, &c) != 0;
        if (ok) {   /* (the stack's words while the thread is held: VirtualQuery and a copy, nothing that locks) */
            MEMORY_BASIC_INFORMATION m;
            if (VirtualQuery((const void *)(uintptr_t)c.Rsp, &m, sizeof m) == sizeof m && m.State == MEM_COMMIT) {
                const uint64_t end = (uint64_t)(uintptr_t)m.BaseAddress + m.RegionSize;
                n = end > c.Rsp ? (size_t)((end - c.Rsp) / 8) : 0;
                if (n > SAMPLE_COPY_WORDS)
                    n = SAMPLE_COPY_WORDS;
                memcpy(s_sample_words, (const void *)(uintptr_t)c.Rsp, n * 8);
            }
        }
        ResumeThread(s_sample_thread);
        if (ok)
            sample_take(c.Rip, s_sample_words, n);
    }
    return 0;
}
static void samples_write_modules(FILE *f)
{
    HMODULE mods[512];
    DWORD bytes = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &bytes))
        return;
    for (DWORD i = 0; i < bytes / sizeof mods[0] && i < 512; i++) {
        MODULEINFO mi;
        char path[MAX_PATH];
        if (K32GetModuleInformation(GetCurrentProcess(), mods[i], &mi, sizeof mi) &&
            K32GetModuleFileNameExA(GetCurrentProcess(), mods[i], path, sizeof path))
            fprintf(f, "M %llx %lx %s\n", (unsigned long long)(uintptr_t)mi.lpBaseOfDll, (unsigned long)mi.SizeOfImage, path);
    }
}
static void samples_start(void)
{
    s_sample_path = getenv("APP_SAMPLE");
    if (!s_sample_path || !*s_sample_path || !(s_samples = (sample_t *)malloc(sizeof(sample_t) * SAMPLES_MAX))) {
        s_sample_path = 0;
        return;
    }
    MODULEINFO mi;   /* the program's own code: its image */
    if (K32GetModuleInformation(GetCurrentProcess(), GetModuleHandleW(NULL), &mi, sizeof mi))
        s_code_lo = (uintptr_t)mi.lpBaseOfDll, s_code_hi = (uintptr_t)mi.lpBaseOfDll + mi.SizeOfImage;
    if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &s_sample_thread,
                         THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0)) {
        s_sample_path = 0;
        return;
    }
    HANDLE t = CreateThread(NULL, 0, sample_loop, NULL, 0, NULL);
    if (t)
        CloseHandle(t);
    app_at_end(samples_write);
}
#else
static void samples_start(void) {}
#endif

const char *app_start_disc;   /* the disc this start opened (Options' STORAGE page shows it) */
/* The storage keys at the start (app_paths.h, app_core.h app_storage): the folders the player chose; a cache folder
 * changed last time moved now, before Aurora opens it (copy, check, remove the old; never through a link); the files
 * kept beside the program before taken into Machines; the game disc from "discPath" when --disc names none */
static void storage_start(const char **disc)
{
    static app_storage st;
    app_settings_get_storage(&st);
    if (st.cache_from[0] && !app_paths_aurora_is_given()) {
        app_paths_choose(&st.paths);
        /* only the caches' own folder (aur), never the rest of a folder the player once named for them */
        static char old_aur[1100];
        snprintf(old_aur, sizeof old_aur, "%s/aur", st.cache_from);
        const char *from[1] = {old_aur}, *to[1] = {app_path(APP_PATH_AURORA)};
        app_move_state m;
        app_move_now(from, to, 1, &m);
        fprintf(stderr, "paths: the graphics cache moved from %s to %s at the start: %s\n", old_aur, to[0], m.line);
        st.cache_from[0] = 0;   /* (done or not: the next start uses the new folder; a cache is made again) */
        app_settings_put_storage(&st);
    }
    app_paths_choose(&st.paths);
    app_settings_replay_folder_chosen();   /* (the player's "replayFolder": the folder chosen now, app_core.cpp) */
    app_paths_adopt();
    if (!*disc && st.disc[0])
        *disc = st.disc;
}

/* a .fzmode opened (app_open.h): a C function, as app_modes.cpp is a host unit (README-windows.md "Calls") */
static int open_mode(const char *path) { return app_modes_add_file(path); }
static int open_pack(const char *path) { return app_balance_add_file(path); }

static int start(int argc, char **argv);
/* Online's server when the start line names none (net/README.md "The official server"; the launcher's
 * Settings.QuickPlayServer: the player's "server", else the official one, none with "noServer"). In force only:
 *   - for a player's start of a package's copy: no word that says what a start runs (app_start_is_player), not hidden
 *     (app_start_hidden_env), the copy Velopack's (app_install.h: Setup's install or Velopack's portable zip), and no
 *     PICONET_NO_LOBBY=1. Every test, tool, gate, hidden or headless run and the menu-dev start file says what it runs
 *     or is not a package: never;
 *   - or with the test word --lobby-official, in any copy: the same choice, but the built-in address is never one: the
 *     official server there is PICONET_OFFICIAL_SERVER's (a local server) or none, so no test reaches the real one.
 * PICONET_OFFICIAL_SERVER (a ws:// or wss:// address) stands for the built-in one in both. --lobby URL always wins
 * (the caller asks this only without it). Said in the log; NULL: no server (no network thread). */
/* (gpu-1 piece 6) the renderer's walk's disc (gfx.h gfx_disc_reader): this start's disc layer, the mods' files laid over the
 * disc's (app_disc.h app_disc_read_aside, app_disc_source); the walk's own thread. Called by the renderer: SIM_HOSTCALL (gfx.h) */
static int SIM_HOSTCALL walk_entry(void *user, uint32_t n, char *path, uint32_t size, uint32_t *length, int *dir)
{
    const app_disc *d = (const app_disc *)user;
    if (n == 0 || n >= d->count)
        return -1;
    *dir = d->e[n].dir;
    *length = d->e[n].dir ? 0 : d->e[n].length;
    return app_disc_name(d, n, path, size);
}
static int64_t SIM_HOSTCALL walk_read(void *user, uint32_t n, uint64_t offset, void *buf, uint32_t len)
{
    return app_disc_read_aside((const app_disc *)user, n, offset, buf, len);
}
static int SIM_HOSTCALL walk_source(void *user, uint32_t n, char *id, uint32_t size)
{
    return app_disc_source((const app_disc *)user, n, id, size);
}

static const char *official_lobby(int player, int word)
{
    static char chosen[600];
    const app_install *in = app_install_this();
    const char *no = getenv("PICONET_NO_LOBBY");
    const int package = in && in->velopack;
    const int in_force = word || (player && !app_start_hidden_env() && package && !(no && !strcmp(no, "1")));
    if (!in_force) {
        app_report("lobby", "none", "no --lobby, and the official server is a package's player start's only: %s",
                   !player ? "a start that says what it runs"
                   : app_start_hidden_env() ? app_start_latch_words()
                   : !package ? "not a package's copy (no Velopack layout)" : "PICONET_NO_LOBBY=1");
        return NULL;   /* (a test's or a tool's start, or no package: as before, Online has no server) */
    }
    app_settings st;
    app_settings_get(&st);
    const char *over = getenv("PICONET_OFFICIAL_SERVER");
    if (over && !app_server_address(over)) {
        app_say("lobby: PICONET_OFFICIAL_SERVER is no ws:// or wss:// address: not taken");
        over = NULL;
    }
    const char *how = word ? "--lobby-official" : "a package's player start";
    if (st.no_server) {
        app_say("lobby: no server (%s): the settings' noServer, or a server that is no address", how);
        app_report("lobby", "none", "%s: the settings' noServer, or a server that is no address", how);
        return NULL;
    }
    if (st.server[0]) {
        snprintf(chosen, sizeof chosen, "%s", st.server);
        app_say("lobby: the player's server %s (%s: the settings' \"server\")", chosen, how);
        app_report("lobby", "custom", "%s: the settings' \"server\"", how);
        return chosen;
    }
    if (over) {
        snprintf(chosen, sizeof chosen, "%s", over);
        app_say("lobby: the official server %s (%s; PICONET_OFFICIAL_SERVER for the built-in %s)", chosen, how, APP_OFFICIAL_SERVER);
        app_report("lobby", "official", "%s; PICONET_OFFICIAL_SERVER stands for the built-in address", how);
        return chosen;
    }
    if (word && !(player && !app_start_hidden_env() && package)) {
        app_say("lobby: no server (--lobby-official in a test's start: the built-in address is a package's player start's "
                "only; PICONET_OFFICIAL_SERVER or the settings' \"server\" give one)");
        app_report("lobby", "none", "--lobby-official in a test's start: the built-in address is a package's player start's only");
        return NULL;
    }
    snprintf(chosen, sizeof chosen, "%s", APP_OFFICIAL_SERVER);
    app_say("lobby: the official server %s (%s)", chosen, how);
    app_report("lobby", "official", "%s: the built-in address", how);
    return chosen;
}

/* A start with no words is a player's (entry_cpu.h app_start_is_player: none of the words that say what a start runs):
 * the menu over the demo race in a shown window, with no frame limit, the menu's fonts and the Aurora runtime beside the
 * program, the program's own demo race and image (no race.win, no bundle), the paths' installed layout and the disc
 * settings.json names (handbook/app.md "The start"). A start that cannot go on tells the player (app_start.h). */
int main(int argc, char **argv)
{
    {
        const int dump = app_crash_dump_main(argc, argv);   /* (a crashed program's dump writer: app_crash.h) */
        if (dump >= 0)
            return dump;
    }
    if (app_install_hook(argc, argv))
        return 0;   /* (Velopack's hooks: Setup, an update, the uninstall; no window, no log, no folder: app_install.h) */
    if (app_start_begin(argc, argv))
        return 0;   /* (--version) */
    app_races_thread_name(L"Piconet main");
    const int rc = start(argc, argv);
    if (rc != 0)
        app_last_resort(NULL);
    app_exit(rc);   /* (as main's return, then the end at once: app_launch.h) */
}

static int start(int argc, char **argv)
{
    const char *data_dir = NULL;   /* --data DIR: the launcher's data folder (settings.json, recomp-user): app_paths.h's
                                    * APP_LAYOUT_DATA, the explicit root that wins */
    const char *disc_default = NULL;   /* --disc-default PATH: the game disc when neither --disc nor settings.json names one */
    const char *import_emblem = NULL;   /* --import-emblem FILE (menu_emblem.h) */
#if defined(_WIN32)
    sim_os_trap_hook = on_trap;
    sim_os_traps();
#else
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_fpe;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGFPE, &sa, NULL);
#endif
    app_launch_exit_code_at_end();   /* the first atexit, so the last: the core's exit code once all else closed, and the
                                      * process's end at once (app_exit) */
    samples_start();   /* (APP_SAMPLE: its atexit after that one, so it runs before the end) */
    app_at_end(app_core_shutdown);       /* the second, so just before it: the core's session closed (fzgx::Shutdown) */
    const char *lobby = NULL, *lobby_name = NULL, *lobby_chat = NULL, *lobby_script = NULL;
    int lobby_queue = 0;
    int lobby_official = 0;   /* --lobby-official (a test's word: official_lobby) */
    const char *disc = NULL, *race_from = NULL, *config = NULL, *rows = NULL, *trace = NULL, *shots = NULL, *wav = NULL;
    int demo = 0, seeded = 0, show = 0, frames_given = 0;
    const char *mode_file = NULL;  /* --mode-file: a .fzmode for the launch file's match */
    const char *user_dir = NULL;   /* --user-dir: the player's folder; Aurora's caches in <user-dir>/Aurora */
    uint32_t demo_course = 0;
    static uint64_t shot_list[8192];
    for (int i = 1; i < argc; i++) {
        {   /* Piconet TV's words (app_tv.h: --tv URL and its own) */
            const int tv = app_tv_words(argc, argv, &i);
            if (tv < 0)
                return 2;
            if (tv)
                continue;
        }
        if ((!strcmp(argv[i], "--disc") || !strcmp(argv[i], "--game")) && i + 1 < argc)
            disc = argv[++i];
        else if (!strcmp(argv[i], "--disc-probe") && i + 1 < argc) {
            /* app_disc_probe's answer for a path (the Storage page's check), then the end: 0 usable, 1 not */
            char why[2048];
            const int r = app_disc_probe(argv[i + 1], why, sizeof why);
            printf("%s\n", r == 0 ? "usable" : why);
            return r == 0 ? 0 : 1;
        }
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc)
            s_frame_limit = strtoull(argv[++i], NULL, 0), frames_given = 1;
        else if (!strcmp(argv[i], "--log"))
            app_verbose = 1;
        else if (!strcmp(argv[i], "--dump") && i + 1 < argc)
            s_dump = argv[++i];
        else if (!strcmp(argv[i], "--race-from") && i + 1 < argc)
            race_from = argv[++i];
        else if (!strcmp(argv[i], "--config") && i + 1 < argc)
            config = argv[++i];
        else if (!strcmp(argv[i], "--mode-file") && i + 1 < argc)
            mode_file = argv[++i];
        else if (!strcmp(argv[i], "--rows") && i + 1 < argc)
            rows = argv[++i];
        else if (!strcmp(argv[i], "--trace") && i + 1 < argc)
            trace = argv[++i];
        else if (!strcmp(argv[i], "--aurora") && i + 1 < argc)
            app_gfx_config.aurora_library = argv[++i];
        else if (!strcmp(argv[i], "--fzgx-log") && i + 1 < argc)
            app_launch_output_to(argv[++i]);   /* from here on (app_launch.c); if it cannot be made, output stays */
        else if (!strcmp(argv[i], "--title") && i + 1 < argc) {
            extern const char *app_window_title;
            app_window_title = argv[++i];
        }
        else if (!strcmp(argv[i], "--controllers") && i + 1 < argc) {
            int app_pad_controller_helper(const char *user_folder);   /* app_pad.c: no game */
            return app_pad_controller_helper(argv[++i]);
        }
        else if (!strcmp(argv[i], "--import-gci") && i + 1 < argc)
            progress_set_import(argv[++i]);
        else if (!strcmp(argv[i], "--import-emblem") && i + 1 < argc)
            import_emblem = argv[++i];
        else if (!strcmp(argv[i], "--data") && i + 1 < argc)
            data_dir = argv[++i];
        else if (!strcmp(argv[i], "--disc-default") && i + 1 < argc)
            disc_default = argv[++i];
        else if (!strcmp(argv[i], "--user-dir") && i + 1 < argc) {
            user_dir = argv[++i];
            app_input_set_user_folder(user_dir);   /* the controllers, the card (app_input.h) */
        }
        else if (!strcmp(argv[i], "--module") && i + 1 < argc)
            i++;   /* the launcher's word for the runner's game module: the native program is its own */
        else if (!strcmp(argv[i], "--no-mods"))
            ;
        else if (!strcmp(argv[i], "--aurora-data") && i + 1 < argc)
            app_gfx_config.aurora_data_dir = argv[++i];
        else if (!strcmp(argv[i], "--stream") && i + 1 < argc)
            app_gfx_config.stream_path = argv[++i];
        else if (!strcmp(argv[i], "--shots") && i + 1 < argc)
            shots = argv[++i];
        else if (!strcmp(argv[i], "--wav") && i + 1 < argc)
            wav = argv[++i];
        else if (!strcmp(argv[i], "--ax-record") && i + 1 < argc)
            app_sound_ax_record(argv[++i]);
        else if (!strcmp(argv[i], "--mute"))
            app_sound_muted = 1;
        else if (!strcmp(argv[i], "--sound-check") && i + 1 < argc) {
            extern int app_sound_check;   /* app_sound_records.c: the sound's records checked (sound-3) */
            ++i;
            app_sound_check = !strcmp(argv[i], "records") ? 1 : !strcmp(argv[i], "control") ? 2 : 0;
            if (!app_sound_check)
                app_fail("--sound-check: \"%s\" is not records or control", argv[i]);
        } else if (!strcmp(argv[i], "--sound-character") && i + 1 < argc) {
            ++i;   /* (app_sound_render.h: the voices' character, over Options' "Console sound") */
            app_sound_character_forced = !strcmp(argv[i], "console") ? 1 : !strcmp(argv[i], "clean") ? 0 : -1;
            if (app_sound_character_forced < 0)
                app_fail("--sound-character: \"%s\" is not console or clean", argv[i]);
        } else if (!strcmp(argv[i], "--sound-fx-check"))
            app_sound_fx_check = 1;   /* (app_sound_render.h: the game's effects against ours, list by list) */
        else if (!strcmp(argv[i], "--sound-device-rate") && i + 1 < argc) {
            app_sound_device_rate = atoi(argv[++i]);   /* (app_sound.c device_open: the renderer's stream at this rate) */
            if (app_sound_device_rate < 22050 || app_sound_device_rate > 192000)
                app_fail("--sound-device-rate: \"%s\" is not 22050..192000", argv[i]);
        }
        else if (!strcmp(argv[i], "--sound-spatial-audio") && i + 1 < argc) {
            ++i;   /* (app_sound_render.h: over Options' "Spatial audio") */
            app_sound_spatial_forced = !strcmp(argv[i], "stereo") ? APP_SPATIAL_STEREO
                                     : !strcmp(argv[i], "headphones") ? APP_SPATIAL_HEADPHONES
                                     : !strcmp(argv[i], "5.1") ? APP_SPATIAL_51 : !strcmp(argv[i], "7.1") ? APP_SPATIAL_71
                                     : !strcmp(argv[i], "headphones-noair") ? APP_SPATIAL_VALUES : -1;
            if (app_sound_spatial_forced < 0)
                app_fail("--sound-spatial-audio: \"%s\" is not stereo, headphones, 5.1, 7.1 or headphones-noair", argv[i]);
        } else if (!strcmp(argv[i], "--sound-acoustics") && i + 1 < argc) {
            ++i;   /* (app_sound_acou.h: the course's baked acoustics, over Options' "Acoustics" for the run) */
            app_sound_acoustics = !strcmp(argv[i], "on") ? 1 : !strcmp(argv[i], "no-blocking") ? 2
                                : !strcmp(argv[i], "no-game-reverb") ? 3 : !strcmp(argv[i], "no-open-tail") ? 4
                                : !strcmp(argv[i], "full") ? 5 : !strcmp(argv[i], "off") ? 0 : -1;
            app_sound_acoustics_forced = 1;   /* (over Options' "Acoustics" for this run) */
            if (app_sound_acoustics < 0)
                app_fail("--sound-acoustics: \"%s\" is not on, full, no-blocking, no-game-reverb, no-open-tail or off", argv[i]);
        } else if (!strcmp(argv[i], "--sound-acoustics-speed") && i + 1 < argc) {
            /* (app_sound_acou.h: the acoustics' times divided by N, as if sound went N times faster) */
            app_sound_acoustics_speed = (float)atof(argv[++i]);
            if (!(app_sound_acoustics_speed >= 1.0f && app_sound_acoustics_speed <= 16.0f))
                app_fail("--sound-acoustics-speed: \"%s\" is not a number from 1 to 16", argv[i]);
        } else if (!strcmp(argv[i], "--sound-device-channels") && i + 1 < argc) {
            app_sound_device_channels = atoi(argv[++i]);   /* (app_sound.c device_open: the device taken as N channels) */
            if (app_sound_device_channels < 1 || app_sound_device_channels > 8)
                app_fail("--sound-device-channels: \"%s\" is not 1..8", argv[i]);
        }
        else if (!strcmp(argv[i], "--sound-click-test"))
            app_sound_click_test = 1;   /* (app_sound.c: a click on each D-pad press, the sound's delay measured) */
        else if (!strcmp(argv[i], "--sound-crackle-trace"))
            app_sound_crackle_trace = 1;   /* (app_sound_render.c: each discontinuity at the renderer's output said) */
        else if (!strcmp(argv[i], "--sound-headroom-trace"))
            app_sound_headroom_trace = 1;   /* (app_sound_render.c: each moment the mix went over full scale said) */
        else if (!strcmp(argv[i], "--sound-headroom-off"))
            app_sound_headroom_off = 1;   /* (app_sound_render.c: the output's levels before fidelity-1, no headroom) */
        else if (!strcmp(argv[i], "--demo"))
            demo = 1;
        else if (!strcmp(argv[i], "--demo-grid"))
            app_demo_attract = 0;
        else if (!strcmp(argv[i], "--demo-course") && i + 1 < argc)
            demo_course = (uint32_t)strtoul(argv[++i], NULL, 0), app_demo_pool = 0;
        else if (!strcmp(argv[i], "--lobby") && i + 1 < argc)
            lobby = argv[++i];
        else if (!strcmp(argv[i], "--lobby-name") && i + 1 < argc)
            lobby_name = argv[++i];
        else if (!strcmp(argv[i], "--lobby-chat") && i + 1 < argc)
            lobby_chat = argv[++i];
        else if (!strcmp(argv[i], "--lobby-queue"))
            lobby_queue = 1;
        else if (!strcmp(argv[i], "--lobby-official"))
            lobby_official = 1;
        else if (!strcmp(argv[i], "--lobby-script") && i + 1 < argc)
            lobby_script = argv[++i];   /* a test's: lines played through the Online pages' acts (net_lobby.h) */
        else if (!strcmp(argv[i], "--pace-every-frame"))
            s_pace_every_frame = 1;
        else if (!strcmp(argv[i], "--screen-normal"))
            app_screen_normal = 1;
        else if (!strcmp(argv[i], "--rivals-log") && i + 1 < argc) {
            s_rivals_log = argv[++i];   /* (tests: every displayed race frame's rivals, rivals.h) */
            app_core_rivals_set(s_rivals_log);
        }
        else if (!strcmp(argv[i], "--hfr") && i + 1 < argc) {
            s_hfr = (long)strtoul(argv[++i], NULL, 0);
        }
        else if (!strcmp(argv[i], "--no-true-widescreen"))
            s_no_true_widescreen = 1;
        else if (!strcmp(argv[i], "--no-mute-city-ground-fix"))
            s_no_ground_fix = 1;
        else if (!strcmp(argv[i], "--no-pace"))
            s_no_pace = 1;
        else if (!strcmp(argv[i], "--demo-every-course"))
            app_demo_every_course = 1;
        else if (!strcmp(argv[i], "--demo-courses") && i + 1 < argc) {
            const sim_demo_courses *l = sim_demo_courses_named(argv[++i]);
            if (!l) {
                fprintf(stderr, "piconet-native: --demo-courses quickplay or game (not %s)\n", argv[i]);
                return 2;
            }
            sim_demo_courses_use(l);
        }
        else if (!strcmp(argv[i], "--demo-frames") && i + 1 < argc)
            app_demo_frames = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--demo-seed") && i + 1 < argc)
            app_demo_seed = (uint32_t)strtoul(argv[++i], NULL, 0), seeded = 1;
        else if (!strcmp(argv[i], "--show"))
            show = 1;
        else if (!strcmp(argv[i], "--menu") && i + 1 < argc)
            app_menu_fonts = argv[++i];
        else if (!strcmp(argv[i], "--original-game")) {
            extern int app_original_on;   /* app_original.c: F-ZERO GX as it shipped, a start of its own */
            app_original_on = 1;
        }
        else if (!strcmp(argv[i], "--menu-script") && i + 1 < argc)
            app_menu_script = argv[++i];
        else if (!strcmp(argv[i], "--setup-script") && i + 1 < argc)
            app_setup_script = argv[++i];   /* the first start's disc screen by script (app_setup.h) */
        else if (!strcmp(argv[i], "--no-title") || !strcmp(argv[i], "--title")) {
            extern int app_menu_title;   /* app_menu.c: the main page first (0) or the title view (1), over the setting */
            app_menu_title = !strcmp(argv[i], "--title");
        }
        else if (!strcmp(argv[i], "--bundle") && i + 1 < argc) {
            extern const char *app_race_bundle;   /* app_direct.c: a race from the menu's mod bundle */
            app_race_bundle = argv[++i];
        }
        else if (argv[i][0] && argv[i][0] != '-')
            app_open_arg(i, argv[i]);   /* a file to open (app_open.h: a .fzmode the system opens with the program) */
        else if (!strcmp(argv[i], "--version"))
            ;   /* (app_start_begin) */
        else if (!strcmp(argv[i], "--driver") && i + 1 < argc)
            i++;   /* (a driver's port: app_driver_start reads it) */
        else if (!strcmp(argv[i], "--vk-try") && i + 1 < argc)
            s_vk_try_word = argv[++i];   /* (amd-5: the renderer's try words for this start: vk_try_start) */
        else {
            fprintf(stderr, "piconet-native [FILE..] --disc DIR [--frames N] [--log] [--dump RAM] [--config FILE [--mode-file FILE]] [--user-dir DIR] [--race-from WIN] [--rows ROWS] "
                            "[--trace OUT] [--aurora LIB --aurora-data DIR] [--shots PREFIX:N,..] [--stream FILE] [--wav FILE] [--ax-record FILE] [--mute] [--show] [--pace-every-frame] [--screen-normal] [--no-true-widescreen] [--no-mute-city-ground-fix] [--hfr N] [--rivals-log FILE] [--no-pace] [--demo [--demo-grid] "
                            "[--demo-course N] [--demo-courses quickplay|game] [--demo-every-course] [--demo-frames N] [--demo-seed N] [--menu FONTDIR [--menu-script FILE] [--no-title|--title] [--bundle DIR]]] [--lobby URL [--lobby-name NAME] [--lobby-chat TEXT]]\n"
                            "piconet-native [FILE..] [--frames N] [--mute] [--log] [--lobby URL] [--data DIR] [--aurora LIB]: a player's start\n"
                            "piconet-native --version\n");
            return 2;
        }
    }
    const int disc_given = disc != NULL;   /* --disc (else settings.json's, else the first start: app_setup.h) */
    /* a player's start (entry_cpu.h): the start file's words as the program's own defaults (main above) */
    const int player = app_start_is_player(argc, argv);
    extern int app_original_on;
    void app_original_args(int argc, char **argv);
    app_original_args(argc, argv);   /* (the words the program starts again with: app_original.c) */
    if (player) {
        static char fonts[1100], library[1100];
        demo = !app_original_on, show = 1;   /* (the original game: no demo race, no menu: the game's own boot) */
        if (!frames_given)
            s_frame_limit = UINT64_MAX;   /* (no frame limit: the window's close ends it) */
        snprintf(fonts, sizeof fonts, "%s/fonts", app_paths_program_dir());
        if (!app_original_on)
            app_menu_fonts = fonts;
        if (!app_gfx_config.aurora_library) {
#if defined(_WIN32)
            snprintf(library, sizeof library, "%s/aurora-present.dll", app_paths_program_dir());
#else
            snprintf(library, sizeof library, "%s/libaurora-present.so", app_paths_program_dir());
#endif
            app_gfx_config.aurora_library = library;
        }
    }
    /* where the player's files are (app_paths.h): --data's folder, a portable copy's own folder (portable.txt beside the
     * program, Velopack's portable zip, an AppImage's portable home), or a player's start (a window shown, not a
     * hidden test run) in Documents\Piconet and %LOCALAPPDATA%\Piconet; else none */
    /* (app_start_hidden_env is the start's, latched at the process's entry: gfx_aurora.c sets AURORA_HIDDEN_WINDOW later in
     * every run. A test as a player's start, APP_TEST_START_AS_PLAYER, never opens a real controller) */
    app_show_asked = show && !app_start_hidden_env() && !app_start_test_as_player();
    app_show_asked_why = !show ? "a start with no window (no --show in a start that says what it runs)"
                         : app_start_hidden_env() ? app_start_latch_words()
                         : app_start_test_as_player() ? "APP_TEST_START_AS_PLAYER (a test as a player's start: never a real controller)"
                                                      : "a window shown to a player";
    {   /* the start report: what kind of start this is, and why (entry_cpu.c, the latch at the process's entry) */
        const char *word = app_start_run_word(argc, argv);
        if (player)
            app_report("run", app_original_on ? "a player's start (the original game)" : "a player's start",
                       "no word that says what a start runs; %s", app_start_latch_words());
        else
            app_report("run", "a test's or a tool's start", "the word %s says what it runs; %s; a window %s", word ? word : "?",
                       app_start_latch_words(), show ? "asked (--show)" : "not asked");
    }
    if (app_start_test_log())
        fprintf(stderr, "piconet-native: the start is %s; AURORA_HIDDEN_WINDOW now %s\n", app_start_latch_words(),
                getenv("AURORA_HIDDEN_WINDOW") ? getenv("AURORA_HIDDEN_WINDOW") : "unset");
    {
        app_paths_init(data_dir, show && !app_start_hidden_env());
        app_start_output();   /* (a start given nowhere to write: its own log in APP_PATH_LOGS, app_start.h) */
        app_report_log_ready();   /* (the start report's rows said so far, in the log now: app_report.h) */
        (void)app_install_this();   /* (the kind of copy, found now in every start: the start report's layout row) */
        if (player && app_original_on)
            fprintf(stderr, "piconet-native: a player's start of the original game (F-ZERO GX as it shipped: its own boot, title and "
                            "menus; none of our changes but high refresh), Aurora %s, %s\n",
                    app_gfx_config.aurora_library, frames_given ? "the frame limit --frames gives" : "no frame limit");
        else if (player)
            fprintf(stderr, "piconet-native: a player's start: the menu over the demo race, fonts %s, Aurora %s, %s\n",
                    app_menu_fonts, app_gfx_config.aurora_library, frames_given ? "the frame limit --frames gives" : "no frame limit");
        if (app_paths_layout() != APP_LAYOUT_NONE)
            fprintf(stderr, "paths: %s: your files %s, settings %s\n", app_paths_layout_name(), app_path(APP_PATH_USER),
                    app_path(APP_PATH_PROGRAM));
        app_kdiag_start();   /* where the process's time goes: the start's lines, then every 10 s (app_kdiag.h) */
        app_at_end(app_kdiag_end);
        app_crash_begin();   /* a crash from here on: its lines, a dump beside the log, the last resort (app_crash.h) */
#if !defined(_WIN32)
        void app_window_signals(void);
        app_window_signals();   /* SIGTERM, SIGINT, SIGHUP: the end as at the window's close (app_window_sdl.c) */
#endif
        app_driver_start(argc, argv);   /* --driver PORT: the dial and the handshake, or the end with why (app_driver.h) */
        if (app_driver_on)
            app_report("driver", "attached", "--driver and PICONET_DRIVER_KEY: the handshake done (port/native/driver/PROTOCOL.md)");
        else
            app_report("driver", "off", "no --driver word: no socket, no thread, the tree's hooks off");
        if (app_paths_layout() == APP_LAYOUT_INSTALLED)
            app_install_start(player && show && !app_start_hidden_env());   /* (Linux: an AppImage copy's file types) */
    }
    const char *settings_dir = app_paths_layout() != APP_LAYOUT_NONE ? app_path(APP_PATH_PROGRAM) : NULL;
    /* one program per data folder: files given to a later one go to the first (app_open.h), and that one ends here */
    if (app_open_start(settings_dir, argc, argv))
        return 0;
    vk_try_start(settings_dir);   /* (amd-5: the renderer's try words, said at the log's top; before Aurora is loaded) */
    if (shots) {
        static char prefix[4096];
        const char *colon = strrchr(shots, ':');
        if (!colon || (size_t)(colon - shots) >= sizeof prefix) {
            fprintf(stderr, "piconet-native: --shots PREFIX:N,N,..\n");
            return 2;
        }
        memcpy(prefix, shots, (size_t)(colon - shots));
        app_gfx_config.shot_prefix = prefix;
        /* N or A-B (every copy from A to B: a video's frames), comma-separated */
        const uint32_t most = (uint32_t)(sizeof shot_list / sizeof shot_list[0]);
        for (const char *q = colon + 1; *q && app_gfx_config.shot_count < most;) {
            char *end;
            const uint64_t n = strtoull(q, &end, 0);
            if (end == q)
                break;
            uint64_t last = n;
            if (*end == '-') {
                const char *b = end + 1;
                last = strtoull(b, &end, 0);
                if (end == b || last < n)
                    last = n;
            }
            for (uint64_t c = n; c <= last && app_gfx_config.shot_count < most; c++)
                shot_list[app_gfx_config.shot_count++] = c;
            q = *end == ',' ? end + 1 : end;
        }
        app_gfx_config.shots = shot_list;
    }
    /* ray tracing off until it is reworked with bloom (app_core.h app_rays_available): decided before any switch is set
     * and before Aurora reads the environment */
    app_rays_available();
    static char user_aurora[4096];
    if (user_dir && !app_gfx_config.aurora_data_dir) {   /* Aurora's caches under the user folder */
        snprintf(user_aurora, sizeof user_aurora, "%s/Aurora", user_dir);
        app_paths_make_dirs(user_aurora);
        app_gfx_config.aurora_data_dir = user_aurora;
    }
    app_paths_aurora_given(app_gfx_config.aurora_data_dir);   /* (named by the start: the caches' setting leaves it) */
    if ((rows && app_step_rows(rows) != 0) || (trace && app_step_trace(trace) != 0))
        return 1;
    /* the original game started from the menu (app_original.c start_again) has the menu's start words and --original-game:
     * the menu's words (--demo, --menu, --race-from, --bundle, --menu-script, the lobby's) are kept for the way back
     * (the program started again without --original-game is the menu as it was started) and set aside here: the game's
     * own boot, no demo race, no menu, no lobby. Until 2026-11-19 they were refused (exit 2), so from the menu-dev start
     * file, which gives them all, F-ZERO GX on the main page ended the menu and started nothing (native/classic-start).
     * A launch file (--config, the launcher's race) is still refused: it says a race */
    if (app_original_on && config) {
        fprintf(stderr, "piconet-native: --original-game is the game's own boot: no --config\n");
        return 2;
    }
    if (app_original_on && (demo || app_menu_fonts || race_from || app_menu_script || lobby || lobby_script || lobby_official)) {
        fprintf(stderr, "piconet-native: the original game: the menu's start words set aside (%s%s%s%s%s), kept for the way back\n",
                demo ? "--demo " : "", app_menu_fonts ? "--menu " : "", race_from ? "--race-from " : "",
                app_menu_script ? "--menu-script " : "", lobby || lobby_script || lobby_official ? "the lobby's" : "");
        demo = 0, app_menu_fonts = NULL, race_from = NULL, app_menu_script = NULL;
        lobby = NULL, lobby_script = NULL, lobby_official = 0;
    }
    if (app_menu_fonts && !demo) {
        fprintf(stderr, "piconet-native: --menu is the demo race's menu (--demo)\n");
        return 2;
    }
    if (app_menu_fonts) {   /* the menu's font field baked from now on a thread of its own, taken at the menu's start
                             * (menu_font.c menu_font_bake_ahead: never on the game's thread in its long first frame) */
        void menu_font_bake_ahead(const char *dir);
        menu_font_bake_ahead(app_menu_fonts);
    }
    /* the launch file (app_core.h), read before the picture's shape, the window and Aurora (its switches are the
     * environment Aurora reads at GXInit): its settings stand in for the program's own flags. Without one, the flags
     * are the core's settings (--screen-normal: "widescreen" false, --no-true-widescreen: "trueWidescreen" false) */
    if (config) {
        if (app_screen_normal || s_no_true_widescreen || s_no_ground_fix) {
            fprintf(stderr, "piconet-native: --screen-normal, --no-true-widescreen or --no-mute-city-ground-fix with --config: the launch file says it\n");
            return 2;
        }
        if (app_core_config(config) != 0 || (mode_file && app_core_mode_file(mode_file) != 0))
            return 1;
        const app_core_options *o = app_core_options_get();
        app_screen_normal = !o->widescreen;
        s_no_true_widescreen = !o->true_widescreen;
        app_sound_volume = (int)o->volume;
        /* High refresh: the launch file's "auroraHighRefresh" (Off, Up to 120, Up to 240); its Aurora switches are the
         * core's (aurora_switches.cpp HIGH_REFRESH_SET), already set by app_core_config */
        if (s_hfr >= 0) {
            fprintf(stderr, "piconet-native: --hfr with --config: the launch file says it (auroraHighRefresh)\n");
            return 2;
        }
    } else if (mode_file) {
        fprintf(stderr, "piconet-native: --mode-file is a mode for the launch file's match (--config)\n");
        return 2;
    } else if (settings_dir) {
        /* the player's settings (M1): settings.json (a data folder's, the launcher's), as the launch file the launcher
         * would write from it; the controllers and the card in recomp-user unless --user-dir says another */
        if (app_screen_normal || s_no_true_widescreen || s_hfr >= 0 || s_no_ground_fix) {
            fprintf(stderr, "piconet-native: --screen-normal, --no-true-widescreen, --hfr or --no-mute-city-ground-fix with the player's settings (%s): the settings say it\n",
                    app_paths_layout_name());
            return 2;
        }
        /* the first start of a player coming from a 0.6.x launcher (app_setup.h): its files copied in, read only */
        const int taken = !disc_given && app_setup_take_launcher();
        if (app_settings_open(settings_dir, show) != 0)
            return 1;
        if (taken) {
            app_setup_take_settings();   /* (its replay folder and its disc, before the storage keys are read) */
            const char *save = app_setup_taken_save();   /* (none when the native record is there: never over it) */
            if (save)
                progress_set_import(save);
            if (!import_emblem)
                import_emblem = app_setup_taken_emblem();   /* (the same for the emblem) */
        }
        storage_start(&disc);   /* the folders the player chose, a cache move left for this start, the disc */
        progress_set_folder(app_path(APP_PATH_SAVES));   /* the game's progression (menu_progress.h) */
        {
            app_settings st;
            app_settings_get(&st);
            emblem_show_others(st.show_other_emblems);   /* Options' "Show other players' emblems" */
            void app_sound_set_mix(int music, int effects);
            app_sound_set_mix(st.music_volume, st.effects_volume);   /* Options' Music and Sound Effects Volume */
            void app_sound_set_music(int on);
            app_sound_set_music(st.music_on);   /* Music On / Off (app_music.h) */
            app_sound_set_character(st.console_sound);    /* Console sound (app_sound_render.h) */
            app_sound_set_spatial_audio(st.spatial_audio);   /* Spatial audio (app_sound.c: before the device opens) */
            app_sound_set_acoustics(st.acoustics);   /* Acoustics (app_sound_acou.c; --sound-acoustics over it) */
        }
        const app_core_options *o = app_core_options_get();
        app_screen_normal = !o->widescreen;
        s_no_true_widescreen = !o->true_widescreen;
        app_sound_volume = (int)o->volume;
        if (!user_dir)
            app_input_set_user_folder(app_path(APP_PATH_INPUT));
    } else {
        /* --hfr N, or "Up to 240" with a window (the launcher's highest), none without */
        app_core_defaults(!app_screen_normal, !s_no_true_widescreen, s_hfr >= 0 ? (uint32_t)s_hfr : show ? 240u : 0u);
        if (s_no_ground_fix)
            app_core_no_ground_fix();
    }
    if (app_original_on) {
        /* the original game: none of our changes (app_original.c). The Mute City ground's lights as the game draws them */
        app_core_no_ground_fix();
        fprintf(stderr, "piconet-native: the original game: the disc's machines (no stat pack), the game's own rules, the Mute "
                        "City ground as the game draws it; high refresh, the picture settings, controllers and volume the player's\n");
    }
    if (app_menu_fonts) {
        /* the start menu's first page, from here on fixed: --title / --no-title, else Options' Skip title screen (the
         * settings just read; on by default). The title view: the first demo race starts under the title's TV camera
         * (sim_demo_rules), set up before the menu starts at its gate (menu/README.md "The title screen") */
        int app_menu_title_choose(void);   /* app_menu.c */
        if (app_menu_title_choose())
            sim_demo_camera(1), sim_demo_music(1);
    }
    /* Aurora's caches: the start's (--aurora-data, --user-dir's), else the caches' folder's aur (app_paths.h) */
    if (!app_gfx_config.aurora_data_dir && app_paths_layout() != APP_LAYOUT_NONE && *app_path_make(APP_PATH_AURORA))
        app_gfx_config.aurora_data_dir = app_path(APP_PATH_AURORA);
    app_gfx_config.picture_shape = app_picture_shape();
    app_sound_library = app_gfx_config.aurora_library;
    app_gfx_config.before_start = app_input_start;   /* (render1-a3r4, G1: SDL's gamepads before the first picture) */
    if (show && app_gfx_config.aurora_library)
        app_gfx_config.window = app_window_open();   /* before the game: Aurora starts into it at GXInit */
    else
        app_report("window", "none", "%s", !show ? "a start with no window (no --show in a start that says what it runs)"
                                                  : "no Aurora library to draw into a window");
    if (app_gfx_config.window)
        app_gfx_config.pump = app_window_pump;   /* (the window answers while the program waits for Aurora) */
    if (wav && app_sound_wav(wav) != 0) {
        fprintf(stderr, "piconet-native: cannot write %s\n", wav);
        return 1;
    }
    /* the first start (app_setup.h): no --disc, a player's settings, and the disc settings.json names gone, unreadable
     * or none: the disc screen in the window, before the game boots; a disc accepted there boots in this process */
    if (!disc_given && !disc_default && settings_dir) {
        static char setup_disc[1100];
        const int r = app_setup_disc(disc, app_menu_fonts, frames_given ? s_frame_limit : 0, setup_disc, sizeof setup_disc);
        if (r == 1)
            return 0;   /* (the player closed the program on the disc screen) */
        if (r == 0)
            disc = setup_disc;
        else if (!disc || !*disc)
            disc = NULL;
    }
    if (disc_given)
        app_report("disc", "the start's word", "--disc %s", disc);
    else if (!(settings_dir && !disc_default) && disc && *disc)
        app_report("disc", "the settings", "settings.json discPath %s (no disc screen: %s)", disc,
                   disc_default ? "--disc-default given" : "no settings folder");
    if (!disc && disc_default)
        app_report("disc", "the start's default", "--disc-default %s (no --disc, no settings.json discPath that reads)", disc_default);
    if (!disc)
        disc = disc_default;   /* (after --disc and settings.json's discPath: the start file's) */
    if (!disc) {
        app_report("disc", "none", "no --disc, no settings.json discPath that reads, and no disc chosen on the disc screen");
        fprintf(stderr, "piconet-native: --disc PATH (a disc image, ISO or GCM; or the extracted disc: DIR/sys, DIR/files; or the launcher's data folder)\n");
        app_start_why(APP_NAME " can't start: no F-Zero GX disc is chosen yet.");
        return 2;
    }
    app_start_disc = disc;
    app_start_why(APP_NAME " can't start: the F-Zero GX disc could not be read.");
    if (app_disc_open(&app_the_disc, disc) != 0 || sim_arena_open(&s_arena) != 0 ||
        app_boot_load_dol(&s_arena, &app_the_disc, &s_boot) != 0 || app_boot_load_rel(&s_arena, &app_the_disc, &s_boot) != 0)
        return 1;
    app_disc_mark(&app_the_disc, "the boot's files read");
    app_start_why(NULL);
    {
        /* (render1 step 3; gpu-1 piece 6) the renderer's disc walk (lib/fzr/disc_walk.cpp) reads the disc this start opened through
         * THIS disc layer (app_disc_read_aside: the mods' files the next block lays over the disc's are read as the game reads
         * them, so a mod's models are prepared before the cover lifts), told to the renderer at its start (gfx_disc_reader_set,
         * aurora_present_disc_reader): an image or a game folder alike. AURORA_FZR_DISC=0: none told (the walk off: the measuring
         * runs' "no walk") */
        const char *w = getenv("AURORA_FZR_DISC");
        const int off = w && !strcmp(w, "0");
        if (!off) {
            const gfx_disc_reader r = {&app_the_disc, app_the_disc.count, app_build_commit(), walk_entry, walk_read, walk_source};
            gfx_disc_reader_set(&r);
        }
        app_report("disc", "the walk", "%s", off ? "AURORA_FZR_DISC=0: none told (the walk off)" : "the disc layer told (mods' files laid over)");
    }
    {
        /* app_create.c: the files of the mods that are on over the disc's, from here on. Classic (app_original.h) lays
         * the offline set, every data file of theirs (single player); Piconet's own process the guarded set. With no
         * mod on, nothing: the disc as it is */
        void app_create_boot(int offline);
        app_create_boot(app_original_on);
    }
    /* the first start's take-over (app_setup.h): the launcher's replays and Mods library copied on a thread of its own
     * from here, the window up and the start's Mods list read (until native/r070-fix-a on this thread before the window:
     * a big Mods library showed nothing for minutes, and an end then left the rest untaken) */
    app_setup_take_files();
    if (sim_init(&s_arena) != 0)
        return 1;
    app_at_end(app_gfx_end);
    app_at_end(app_step_finish);   /* runs first: the last step's line */
    if (s_dump) {
        app_at_end(dump_ram);
#if defined(_WIN32)
        sim_os_fault_hook = on_fault_dump;
#else
        struct sigaction d;
        memset(&d, 0, sizeof d);
        d.sa_sigaction = on_segv_dump;
        d.sa_flags = SA_SIGINFO | SA_ONSTACK;
        sigaction(SIGSEGV, &d, &s_sim_segv);
#endif
    }
    /* the hardware registers the game's code reaches directly (0xCC000000: CP, PE, VI, PI, MI, DSP, DI, SI, EXI, AI,
     * and the write-gather pipe at 0xCC008000), from the boot on. GXInit's end (app_gx_ready) hands the page to stage
     * 3b's devices: gfx_init commits it again (zeroed), sets the FIFO registers from the SDK's FIFO objects and makes
     * the pipe's page read-only (every store to it is the pipe's, portable_devices.h) */
    if (sim_os_commit(s_arena.bias + 0xCC000000u, 0x10000u) != 0) {
        fprintf(stderr, "piconet-native: cannot commit the hardware registers' page\n");
        return 1;
    }
    /* the core started over the arena before the boot: the image, the race block, the seats' block (boot::Prepare) */
    app_seam_game_thread();
    app_core_start();
    app_core_swatches_begin();   /* the machines' colours, all 41, on a thread of their own from now (app_core.h) */
    if (app_core_race_refused()) {
        fprintf(stderr, "piconet-native: the race could not be set up from %s\n", app_core_race_refused());
        return 2;
    }
    {
        const app_core_options *o = app_core_options_get();
        if (o->race) {
            if (race_from) {
                fprintf(stderr, "piconet-native: --race-from with a launch file's race: the race is the launch file's\n");
                return 2;
            }
            app_direct_on = 1;   /* the race block, the seats' block and the image are the core's (boot::Prepare) */
        }
    }
    int blocks = 0;   /* the race block and the seats' block are written: race.win's, or the program's own demo race */
    if (race_from) {
        FILE *f = fopen(race_from, "rb");
        if (!f || fseek(f, (long)(SIM_IMG_RACE - SIM_ARENA_WINDOW), SEEK_SET) != 0 ||
            fread(app_g(SIM_IMG_RACE), 1, SIM_IMG_RACE_SIZE, f) != SIM_IMG_RACE_SIZE) {
            fprintf(stderr, "piconet-native: no race block in %s\n", race_from);
            return 1;
        }
        /* the seats' block (facts SEAT_BLOCK): each seat's constants (the machine setting's curve, the dash plate, the
         * energy boost, the speed cap) and rows, as the core's boot writes them before the race (const_pack.cpp
         * SeatBlock). Without it every constant reads 0: fn_1_22B10's curve zeroes the grip, turn and boost stats at
         * the setting's call and the machines crawl. SEAT_SETTING is the call's own word, 0 between calls. */
        if (fseek(f, (long)(SIM_IMG_SEAT_BLOCK - SIM_ARENA_WINDOW), SEEK_SET) != 0 ||
            fread(app_g(SIM_IMG_SEAT_BLOCK), 1, SIM_IMG_SEAT_BLOCK_SIZE, f) != SIM_IMG_SEAT_BLOCK_SIZE) {
            fprintf(stderr, "piconet-native: no seats' block in %s\n", race_from);
            return 1;
        }
        fclose(f);
        blocks = 1;
    } else if (demo && app_core_options_get()->race) {
        fprintf(stderr, "piconet-native: --demo needs a race block (--race-from), not a launch file's race\n");
        return 2;
    } else if (demo) {
        /* no race.win: the program's own demo race, the blocks race.win holds (app_core.h app_core_demo_blocks) */
        if (app_core_demo_blocks() != 0) {
            fprintf(stderr, "piconet-native: the program's demo race could not be set up\n");
            return 1;
        }
        blocks = 1;
        fprintf(stderr, "piconet-native: the demo race is the program's own (no --race-from)\n");
    }
    if (blocks) {
        app_w32(SIM_IMG_SEAT_BLOCK + SIM_IMG_SEAT_SETTING, 0);
        app_direct_on = 1;
        app_w32(SIM_IMG_MODE, 1);   /* the image's MODE word, as the core's boot::Prepare writes it */
        if (demo) {
            /* the menu's demo race: the block's race as the game's free run (laps 0, type 3, Restore, flow 1), seat 0
             * driven by its CPU, never ending (sim_demo.h); --rows are not read */
            sim_demo_race_block();
            app_step_demo();
            app_demo_on = 1;
            if (demo_course)
                app_w32(SIM_IMG_RACE + SIM_IMG_RACE_COURSE, demo_course);
            /* the demo picker's course as kept (settings.json "demoCourse"): every demo race on it, when it is one of
             * the demo's list (--demo-course N, a test's, goes before it) */
            if (app_demo_pool && app_settings_on()) {
                extern uint32_t app_demo_course_pick;
                app_settings st;
                app_settings_get(&st);
                const sim_demo_courses *l = sim_demo_courses_now();
                for (uint32_t k = 0; k < l->n; k++)
                    if (st.demo_course > 0 && l->at[k].stage == (uint32_t)st.demo_course)
                        app_demo_course_pick = (uint32_t)st.demo_course;
            }
            /* main.rel's _prolog seeds the executable's generator with OSGetTick() ^ 0xCAE87FB5: the draw's word the
             * same way from the host's clock (the program's OSGetTick is the virtual clock, the same every run) */
            if (!seeded)
                app_demo_seed = (uint32_t)time(NULL) ^ 0xCAE87FB5u;
            /* the first course's pipelines are compiled first from Aurora's start, before the game has chosen it */
            uint32_t app_demo_first_course(void);
            static char first[32];
            snprintf(first, sizeof first, "course %u", app_demo_first_course());
            app_gfx_config.pipelines_first = first;
            /* (render1-vk21, main's ruling 11-26: the cover holds until every pipeline told ahead is made) EVERY demo start has
             * it, the menu's or not: a demo race with no menu (a test's --race-from --demo) had no cover and no start gate, so
             * the engine's sets and the disc walk were told and made in its play (the Vega: 731 of 905 made after its race
             * showed, the makers on 4 of its 8 threads for ~90 s) */
            start_cover(app_menu_fonts);
            /* the window as the demo starts from, put back after each race from the menu (app_direct.c) */
            void app_direct_demo_saved(void);
            app_direct_demo_saved();
        }
    }
    if (app_original_on) {
        /* (classic-1) Classic's start has the same cover as every start: held from Aurora's first picture, the start gate at
         * the original game's first frame with its heaps (app_original.c app_original_frame -> app_menu_start), lifted at the
         * first frame drawn whole after it. The preparing screen's words in the menu's font, the program's own (a player's
         * start's fonts folder; none there: the renderer's own font). Before, a Classic start had no cover and no gate */
        static char fonts[1100];
        snprintf(fonts, sizeof fonts, "%s/fonts", app_paths_program_dir());
        start_cover(fonts);
    }
    {
        /* a race from the menu without --bundle: the program's own image (fzgx Host::OwnImage, app_core.cpp), "" */
        extern const char *app_race_bundle;
        if (!app_race_bundle)
            app_race_bundle = "";
    }
    /* the player's own emblem (DIR/emblem/emblem.gci, or --import-emblem's): their seat's in every race from the menu and
     * the lobby's, and sent with their machine */
    /* Practice's modes (app_modes.h): DIR/Modes the player's, read with the built-ins on their worker from now on */
    app_modes_open(app_path(APP_PATH_MODES));
    if (app_menu_fonts)
        app_modes_scan();
    app_open_handler(".fzmode", open_mode);   /* a .fzmode opened: into DIR/Modes (app_open.h) */
    /* the stat packs (app_balance.h): the built-ins, and the player's own files of the Balance folder on their worker */
    app_balance_open(app_path(APP_PATH_BALANCE));
    if (app_menu_fonts)
        app_balance_scan();
    app_open_handler(".fzstats", open_pack);   /* a .fzstats opened: into the Balance folder */
    /* presets (app_presets.h): the Presets folder, a folder a page; read on their worker when a page opens */
    app_presets_open(app_path(APP_PATH_PRESETS));
    {
        int app_replays_open_file(const char *path);   /* app_replays.c: a .fzrp opened plays as the Replays page's PLAY */
        app_open_handler(".fzrp", app_replays_open_file);
    }
    emblem_own_open(app_path(APP_PATH_EMBLEMS), import_emblem);
    {
        void app_import_start(void);   /* app_import.c: the emblem imports' clipboard, open dialog and opened files */
        app_import_start();
    }
    /* the network thread before the game's float environment (it keeps the host's); no --lobby: the official server
     * where it is in force (official_lobby), else none */
    if (app_tv_on()) {   /* Piconet TV (app_tv.h): its server, the broadcaster seat's link, no title */
        extern int app_menu_title;
        lobby = app_tv_url(), lobby_queue = 1, app_menu_title = 0;
        app_report("lobby", "Piconet TV", "--tv names the server: the broadcaster seat, every Quick Play race watched");
    } else if (lobby)
        app_report("lobby", "the start's server", "--lobby or the lobby script names the server");
    else if (app_original_on)
        app_report("lobby", "none", "the original game (Classic) has no lobby");
    if (!lobby && !app_original_on)   /* (the original game: no lobby, a package's player start too) */
        lobby = official_lobby(player, lobby_official);
    if (lobby) {
        static app_settings st;   /* the hello's name: --lobby-name, else the player's (settings.json racer.name) */
        if (!lobby_name && app_settings_on())
            app_settings_get(&st), lobby_name = st.name;
        {   /* the racer's machine's emblems, told with it (app_menu.c; menu_emblem_store.h emblem_racer_set) */
            void app_lobby_racer_emblems(void);
            app_lobby_racer_emblems();
        }
        {   /* the machine the player races (settings.json "racer", the Garage's; none chosen, the default one), as the
             * launcher sends its RacerProfile */
            app_core_build b;
            if (app_settings_racer_get(&b) >= 0) {
                app_lobby_machine m;
                memset(&m, 0, sizeof m);
                m.machine = b.machine, m.stock_colour = b.stock_colour, m.rgb = b.stock_rgb, m.setting = b.setting;
                m.custom = b.custom, m.pilot = b.pilot, m.trail = b.trail;
                for (int i = 0; i < 3; i++)
                    m.part[i] = b.part[i], m.word[i] = b.word[i];
                app_lobby_set_racer(&m);
            }
        }
        /* with the menu, the menus' link: the player picks a lobby on the Online pages (menu_online.h); without it (or
         * with --lobby-queue), into Quick Play's queue at the welcome, as before */
        {   /* the player's key (their tag at every visit) and the emblems' cache and hide list (app_paths.h) */
            char cache[1024], hide[1024];
            if (app_path_file(APP_PATH_CACHE, "emblems", 0, cache, sizeof cache) != 0)
                cache[0] = 0;
            if (app_path_file(APP_PATH_PROGRAM, "hidden-emblems.txt", 0, hide, sizeof hide) != 0)
                hide[0] = 0;
            app_lobby_set_emblem_files(cache, hide);
            app_lobby_set_key(app_settings_player_key());
        }
        if (app_tv_begin() != 0)   /* (Piconet TV: its key to the link, or no start: app_tv.h) */
            return 1;
        app_lobby_pack_judge = app_core_pack_refusal;   /* (a match start's stat pack judged by the race's own reader) */
        app_lobby_rolling_lines = app_core_rolling_lines;   /* (the hello: the rolling start on the racing lines) */
        app_lobby_attention = app_sound_attention;      /* (the lobby's moments: a tone and the window's flash) */
        if (app_lobby_start_with(lobby, lobby_name, (app_menu_fonts || lobby_script) && !lobby_queue) != 0)
            return 1;
        if (lobby_chat)
            app_lobby_chat(lobby_chat);
        if (lobby_script && app_lobby_script(lobby_script) != 0)   /* (the menus' link: the script asks, no queue) */
            return 1;
    }
    ppc_fpenv_enter();
    app_races_template();   /* the race's host state a boot starts from: a background race's (app_races.h) */
    sim_call_on_stack(sim_stack_top(&s_arena), game_main, NULL);
    ppc_fpenv_leave();
    return 0;
}
