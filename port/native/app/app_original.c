/* app_original.c: F-ZERO GX as it shipped, Classic (the main page's CLASSIC; owner 2026-11-15 and 2026-11-18: "a small option
 * somewhere to launch the original game ... with none of our changes except for high refresh"). README.md "The
 * original game".
 *
 * It is a start of its own: the program again with the player word --original-game, in a new process. That start is a
 * player's (the window, the player's settings and folders) with no demo race and no menu, so the game boots as on the
 * console: its title, its menus, its modes, from main.rel's own mode machine. Nothing of ours is in its way: the image's
 * MODE word and the session's words stay 0 (no rule site of ours acts, app_direct.c takes no title request), there is no
 * stat pack laid (the disc's car data, or a mod's below), and the Mute City ground fix is off. What stays: high
 * refresh's pictures between (the core's run ahead, which needs no session), the player's picture settings, controller
 * mapping (the adapter's pads raw, as always), sound volume, and the player's mods: the offline set of the mods that are on, every data file
 * of theirs (a changed course, track model, car data, ghosts among them; code never), laid over the disc's at this
 * start (app_mods.h; owner 2026-11-20: single player lives in Classic). The game's memory card is the player's
 * (app_card.c: the Saves folder), so its saves are the player's progression.
 *
 * Why a new process and not the menu's hand-back (as Time Attack's visit): the way back has to work from anywhere in the
 * game's flow (its title, a select screen, a race, a card screen), and in this process every title request is the
 * menu's switching point. A process of its own runs the game untouched; leaving it is the console's reset, which the
 * game makes itself (below), and the program starts again as the player started it.
 *
 * The way back: the game's own reset. Holding X, B and START on a controller (main.rel reset.c fn_1_D332C), or the
 * console's Reset button, which is the keyboard's Escape here (OSGetResetButtonState), makes the game wait for its
 * memory card, black the screen and call OSResetSystem; in this start that starts Piconet again (the player's start
 * without the word) and ends this one. Closing the window waits for a card write of the game's first (bounded).
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <spawn.h>
#include <unistd.h>
extern char **environ;
#endif

#include "app_original.h"
#include "app_rt.h"
#include "app_start.h"
#include "sim_arena.h"
#include "sim_facts.h"
#include "app_launch.h"

#define TEXT(x) (SIM_MAIN_REL + SIM_REL_TEXT + (uint32_t)(x))
#define WORD "--original-game"

int app_original_on;   /* this process is Classic, the original game (app_original.h; app_main.c: --original-game) */
static int s_argc;
static char **s_argv;
static int s_to_original;   /* the menu asked for the original game: started at this program's end */
static unsigned s_close_held;
static int s_b_reset;   /* B at the title: the frames the console's Reset button stays held (app_original_frame) */

uint64_t app_frame_number(void);   /* app_main.c */
int app_window_key(int dik);   /* app_window.c: a key by its DirectInput code, while focused */
int app_window_shown(void);
extern int app_window_closed;

/* The environment the program was started with, kept at the start (before any of the program's own setenv: Aurora's
 * switches, gfx_aurora.c look_switches, set AURORA_HIDDEN_WINDOW=1 in every run for Aurora's own hidden window) and
 * given to the program started again. Inherited as it stands at the end (until 2026-11-19), that switch made the new
 * process a hidden run's (app_start_hidden_env): no box for its refusal, and in a player's start no player's folders
 * (app_paths_init) and no window counted as shown (the way back started nothing) */
#if defined(_WIN32)
static wchar_t *s_env;   /* a copy of the start's block (GetEnvironmentStringsW: NUL-separated, a NUL at its end) */
#else
static char **s_env;     /* a copy of the start's environ */
#endif
static void keep_env(void)
{
#if defined(_WIN32)
    wchar_t *e = GetEnvironmentStringsW();
    if (!e)
        return;
    size_t n = 0;
    while (e[n] || e[n + 1])
        n++;
    n += 2;
    if ((s_env = (wchar_t *)malloc(n * sizeof *s_env)) != NULL)
        memcpy(s_env, e, n * sizeof *s_env);
    FreeEnvironmentStringsW(e);
#else
    size_t n = 0;
    while (environ && environ[n])
        n++;
    if ((s_env = (char **)calloc(n + 1, sizeof *s_env)) == NULL)
        return;
    for (size_t i = 0; i < n; i++)
        if ((s_env[i] = strdup(environ[i])) == NULL) {
            s_env = NULL;   /* (the program's own environment then, as before) */
            return;
        }
#endif
}

/* main's, before anything sets a variable of the environment: the words and the environment kept */
void app_original_args(int argc, char **argv) { s_argc = argc, s_argv = argv, keep_env(); }

/* APP_ORIGINAL_SPAWN=N (tests only, logged): a test's run (no window shown) starts the program again N times along the
 * chain, each program started with N - 1: 1 the menu's F-ZERO GX starts the original game, 2 and its way back starts
 * the menu again too (the start check's round trip, tools/start-check.sh), whose own pick then starts nothing. The
 * environment given is the start's (keep_env) with that one variable changed */
static const char SPAWN[] = "APP_ORIGINAL_SPAWN";
static int spawns_left(void)
{
    const char *t = getenv(SPAWN);
    return t && *t ? atoi(t) : 0;
}
#if defined(_WIN32)
static wchar_t *env_with_spawns(int n)
{
    if (!s_env)
        return NULL;
    size_t total = 0;
    while (s_env[total] || s_env[total + 1])
        total++;
    wchar_t *b = (wchar_t *)calloc(total + 64, sizeof *b);
    if (!b)
        return NULL;
    size_t k = 0;
    for (const wchar_t *e = s_env; *e; e += wcslen(e) + 1)
        if (wcsncmp(e, L"APP_ORIGINAL_SPAWN=", 19)) {
            memcpy(b + k, e, (wcslen(e) + 1) * sizeof *b);
            k += wcslen(e) + 1;
        }
    char line[40];
    snprintf(line, sizeof line, "%s=%d", SPAWN, n);
    for (const char *c = line; *c; c++)
        b[k++] = (wchar_t)*c;
    b[k++] = 0;
    b[k] = 0;
    return b;
}
#else
static char **env_with_spawns(int n)
{
    if (!s_env)
        return NULL;
    size_t total = 0;
    while (s_env[total])
        total++;
    char **v = (char **)calloc(total + 2, sizeof *v);
    static char line[40];
    if (!v)
        return NULL;
    size_t k = 0;
    for (size_t i = 0; i < total; i++)
        if (strncmp(s_env[i], "APP_ORIGINAL_SPAWN=", 19))
            v[k++] = s_env[i];
    snprintf(line, sizeof line, "%s=%d", SPAWN, n);
    v[k++] = line;
    return v;
}
#endif

/* the program again: these words without --original-game, and with it when `original` */
static int start_again(int original)
{
    const int test = !app_window_shown();
    if (test && spawns_left() <= 0) {
        app_say("original: a test's run (no window shown): no program started (APP_ORIGINAL_SPAWN=1 starts one)");
        return 0;
    }
    if (test)
        app_say("original: %s=%d: a test's run starts the program again (given %d)", SPAWN, spawns_left(), spawns_left() - 1);
#if defined(_WIN32)
    wchar_t exe[4096];
    const DWORD n = GetModuleFileNameW(NULL, exe, 4096);
    if (n == 0 || n >= 4096)
        return -1;
    int wn = 0;
    wchar_t **wv = CommandLineToArgvW(GetCommandLineW(), &wn);
    if (!wv)
        return -1;
    size_t size = 64;
    for (int i = 0; i < wn; i++)
        size += 2 * wcslen(wv[i]) + 4;
    wchar_t *line = (wchar_t *)calloc(size + 32, sizeof *line);
    if (!line) {
        LocalFree(wv);
        return -1;
    }
    size_t k = 0;
    /* each word quoted as the system's own parser reads it back (CommandLineToArgvW's rules: backslashes before a quote
     * doubled, a quote escaped) */
    for (int i = 0; i < wn; i++) {
        if (i > 0 && !wcscmp(wv[i], L"" WORD))
            continue;
        if (k)
            line[k++] = L' ';
        line[k++] = L'"';
        for (const wchar_t *c = wv[i];; c++) {
            size_t bs = 0;
            while (*c == L'\\')
                bs++, c++;
            const size_t times = !*c ? 2 * bs : *c == L'"' ? 2 * bs + 1 : bs;
            for (size_t b = 0; b < times; b++)
                line[k++] = L'\\';
            if (!*c)
                break;
            line[k++] = *c;
        }
        line[k++] = L'"';
    }
    LocalFree(wv);
    if (original) {
        static const wchar_t w[] = L" " WORD;
        memcpy(line + k, w, sizeof w);
    }
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si), si.cb = sizeof si;
    memset(&pi, 0, sizeof pi);
    wchar_t *env = test ? env_with_spawns(spawns_left() - 1) : s_env;
    const BOOL ok = CreateProcessW(exe, line, NULL, NULL, FALSE, env ? CREATE_UNICODE_ENVIRONMENT : 0, env, NULL, &si, &pi);
    free(line);
    if (env != s_env)
        free(env);
    if (!ok) {
        app_say("original: the program could not be started again (error %lu)", (unsigned long)GetLastError());
        return -1;
    }
    app_say("original: the program started again%s (process %lu)", original ? " as the original game" : ", Piconet",
            (unsigned long)pi.dwProcessId);
    CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    return 0;
#else
    char **v = (char **)calloc((size_t)s_argc + 2, sizeof *v);
    if (!v || !s_argv)
        return -1;
    int k = 0;
    for (int i = 0; i < s_argc; i++)
        if (i == 0 || strcmp(s_argv[i], WORD))
            v[k++] = s_argv[i];
    if (original)
        v[k++] = (char *)WORD;
    v[k] = NULL;
    pid_t pid;
    char **env = test ? env_with_spawns(spawns_left() - 1) : s_env;
    const int r = posix_spawn(&pid, "/proc/self/exe", NULL, NULL, v, env ? env : environ);
    free(v);
    if (env != s_env)
        free(env);
    if (r != 0) {
        app_say("original: the program could not be started again (%d)", r);
        return -1;
    }
    app_say("original: the program started again%s (process %d)", original ? " as the original game" : ", Piconet", (int)pid);
    return 0;
#endif
}

/* the main page's CLASSIC (the menu): this program ends at the frame's end, as from the window's close button, and the
 * original game starts in its place */
void app_original_ask(void)
{
    app_say("original: Classic chosen: the program starts again as the game as it shipped");
    s_to_original = 1;
    app_window_closed = 1;
}

int app_original_asked(void) { return s_to_original; }

/* app_main.c's end (the window closed, the frame limit): 1 while the end waits for a card write of the game's (the
 * original game's saves finish before the program goes, at most ~10 s); the original game started when asked */
int app_original_end_held(void)
{
    if (app_original_on && app_window_closed && (((uint32_t (*)(void))sim_fn_host(TEXT(0xB7C00)))() & 0xFFu)) {
        if (s_close_held++ == 0)
            app_say("original: the window was closed while the game writes to its memory card: its end first");
        if (s_close_held < 600)
            return 1;
        app_say("original: the game's card task has not ended after %u frames: the program ends", s_close_held);
    }
    return 0;
}
void app_original_at_end(void)
{
    if (s_to_original) {
        /* Classic reads the Mods list at its own start (app_mods.h): the menu's last switch or move written first */
        void app_mods_settle(int ms);   /* app_mods.cpp */
        app_mods_settle(3000);
        start_again(1);
    }
}

/* app_main.c's frame end, the original game's frames: at the first, the player's settings applied (the picture's,
 * Aurora's switches, the texture packs) and the player's save read, as the menu's start does over its demo race
 * (app_menu.c app_menu_start, its settings start): the game's card then shows the player's save as f_zero.dat (app_card.c),
 * and a save the game makes is the player's progression. Then, as a start with no menu (classic-1), the start hold and the
 * cover asked to show: app_main.c's start gate holds the game two frames later (its 10th frame, the boot's logos
 * already begun under the cover) until every pipeline is made, and the cover lifts at the first frame drawn whole after it (the lift line and its check) */
void app_original_frame(void)
{
    static int s_started, s_cpu = -1;
    /* APP_ORIG_CPU=1 (tests only, logged): the game's CPU driver takes seat 0 at each race's GO in MD_GAME (app_solo.h
     * app_solo_cpu_drives, Grand Prix's and Time Attack's test switch), so a headless run plays a cup or a chapter
     * through to its end with no hands */
    if (app_original_on && s_cpu < 0 && (s_cpu = getenv("APP_ORIG_CPU") && *getenv("APP_ORIG_CPU") == '1') != 0)
        app_say("original: APP_ORIG_CPU=1: the game's CPU driver drives seat 0 in every race (a test's switch)");
    const int mode = (int16_t)app_r16(SIM_MAIN_REL + SIM_REL_BSS + 0x960u), sub = (int16_t)app_r16(SIM_MAIN_REL + SIM_REL_BSS + 0x962u);
    /* the game's mode in the log at each change (.bss 0x960 the mode, 0x962 its sub-mode: MD_TITLE 10, MD_GAME 2 ..),
     * and the title screen's PRESS START once it takes START (title.c fn_8_954's test: the title module's state byte
     * 2 set): what the start check's original-game case reads (tools/start-check.sh) */
    if (app_original_on) {
        static int s_mode = -2, s_sub = -2, s_title;
        if (mode != s_mode || sub != s_sub)
            app_say("original: the game's mode %d.%d at frame %llu", mode, sub, (unsigned long long)app_frame_number());
        s_mode = mode, s_sub = sub;
        const int title = mode == 10 && sim_module_section[8][6] && *app_g(sim_module_section[8][6] + 2u) != 0;
        if (title && !s_title)
            app_say("original: the title screen takes START (frame %llu)", (unsigned long long)app_frame_number());
        s_title = title;
        /* Classic's one change (owner 2026-11-19: "if you press B at the title screen you return to the Piconet
         * menu"): B where the title takes START, by the game's own test for START (title.c fn_8_954: no mode change
         * asked, .bss 0x968 and 0x96A -1; the title's state byte 2 set and 0x23D clear, START not taken yet; port 1's
         * pad with no error, .bss 0x9C8 + 0xA; newly pressed, the pad record .bss 0x9F8 + 8) with B (0x200) for
         * START (0x1000). It presses the console's Reset button (app_original_reset_button) for two frames and lets
         * it go: the game's own reset (reset.c fn_1_D332C takes the button at its release) waits for its card,
         * blacks the screen and calls OSResetSystem, which starts Piconet again (app_original_reset), as X + B +
         * START held and Escape do. In vanilla B does nothing on the title screen */
        if (s_b_reset > 0)
            s_b_reset--;
        else if (title && app_r16(SIM_MAIN_REL + SIM_REL_BSS + 0x968u) == 0xFFFFu &&
                 app_r16(SIM_MAIN_REL + SIM_REL_BSS + 0x96Au) == 0xFFFFu && *app_g(sim_module_section[8][6] + 0x23Du) == 0 &&
                 *app_g(SIM_MAIN_REL + SIM_REL_BSS + 0x9C8u + 0xAu) == 0 &&
                 (app_r16(SIM_MAIN_REL + SIM_REL_BSS + 0x9F8u + 8u) & 0x0200u)) {
            s_b_reset = 2;
            app_say("original: B at the title screen (frame %llu): back to Piconet, by the game's own reset",
                    (unsigned long long)app_frame_number());
        }
    }
    if (app_original_on && s_cpu > 0 && (mode == 2 || (mode == 9 && sub == 140))) {   /* (MD_GAME; a Story chapter's race) */
        void app_solo_cpu_drives(int phase);
        app_solo_cpu_drives((uint16_t)app_r16(SIM_MAIN_REL + SIM_REL_BSS + 0x3C2Au));
    }
    /* APP_ORIG_WIN=1 (tests only, logged; off by default, never set by a player's start): seat 0 comes first in every
     * race, so a cup's winner's ceremony (the podium) and interview fit one short test run (render1 step 7, main
     * 2026-11-25). Each frame of MD_GAME's race phase 0x29 the others are held back to half seat 0's speed (app_solo.h
     * app_solo_hold_back_others). Unset: nothing read or written */
    static int s_win = -1;
    if (app_original_on && s_win < 0) {
        const char *t = getenv("APP_ORIG_WIN");   /* (one read: switches-reads.max) */
        if ((s_win = t && *t == '1') != 0)
            app_say("original: APP_ORIG_WIN=1: the others held back to half seat 0's speed in every race (a test's switch)");
    }
    if (app_original_on && s_win > 0 && mode == 2 && (uint16_t)app_r16(SIM_MAIN_REL + SIM_REL_BSS + 0x3C2Au) == 0x29u) {
        void app_solo_hold_back_others(void);
        app_solo_hold_back_others();
    }
    /* APP_ORIG_GP_RACE=N (tests only, a throwaway --data's run; logged), N 3..6: in a Grand Prix race N of the cup follows
     * race 1 (the race block's race index, .bss 0x3C30 + 0xA7, set to N - 2 during race 1's results: race_result's exit
     * counts on; app_grandprix.c's "race=N" for Solo's); 6: race 1 is the cup's last (the index 4 on its results, so the
     * results' exit ends the cup). So a cup's ceremony and interview fit one short test run (the fzr walks of the original
     * game's screens: five races are ~55000 frames, Ruby's fifth alone ~11000) */
    if (app_original_on && mode == 2) {
        static int s_gp_race = -1;
        if (s_gp_race < 0) {
            const char *t = getenv("APP_ORIG_GP_RACE");
            s_gp_race = t ? atoi(t) : 0;
        }
        uint8_t *index = app_g(SIM_MAIN_REL + SIM_REL_BSS + 0x3C30u + 0xA7u);
        if (s_gp_race > 2 && s_gp_race <= 6 && (uint16_t)app_r16(SIM_MAIN_REL + SIM_REL_BSS + 0x3C2Au) == 0x2Au && *index == 0) {
            *index = (uint8_t)(s_gp_race - 2);
            app_say(s_gp_race == 6 ? "original: APP_ORIG_GP_RACE=%d: this race is the cup's last (a test's switch)"
                                   : "original: APP_ORIG_GP_RACE=%d: race %d of the cup after this one (a test's switch)", s_gp_race, s_gp_race);
        }
    }
    /* APP_ORIG_SEED (tests only, a throwaway --data's save; logged), words joined by commas: at the first SELECT MODE
     * (mode 1, the title has loaded the save) the game's own setters open what a test needs, as a player's progress
     * would: "story" the prologue and the nine chapters of the Story's Normal (spline.c fn_1_F9CD0(0, 0..9), story.rel's own
     * call when a chapter is cleared),
     * "master" the Master class (fn_1_F9FB4, the interview's unlock), "diamond" the Diamond cup (fn_1_FA038). The
     * game's next save writes them to the card */
    static int s_seeded;
    if (app_original_on && !s_seeded && app_r16(SIM_MAIN_REL + SIM_REL_BSS + 0x960u) == 1) {
        s_seeded = 1;
        const char *t = getenv("APP_ORIG_SEED");
        if (t && *t) {
            extern void fn_1_F9CD0(uint8_t difficulty, uint8_t chapter);
            extern void fn_1_F9FB4(void), fn_1_FA038(void);
            if (strstr(t, "story"))
                for (int c = 0; c <= 9; c++)   /* (0 the prologue, 1..9 the chapters) */
                    fn_1_F9CD0(0, (uint8_t)c);
            if (strstr(t, "master"))
                fn_1_F9FB4();
            if (strstr(t, "diamond"))
                fn_1_FA038();
            app_say("original: APP_ORIG_SEED=%s: opened by the game's own setters (a test's switch)", t);
        }
    }
    /* (once the game's heaps are made: main.rel's start runs OSInitAlloc, whose heap context word lbl_801A6730 is -1
     * from then on; before it, while the disc's boot shows its logos, OSCreateHeap under menu_pres.c's words would
     * switch to a context of nothing. The card is read later, at the title) */
    if (!app_original_on || s_started || app_r32(0x801A6730u) != 0xFFFFFFFFu)
        return;
    s_started = 1;
    void app_menu_start(void);
    app_menu_start();   /* (no menu in Classic: the settings start, then the start hold and the cover's show) */
}

/* OSGetResetButtonState: the console's Reset button, the keyboard's Escape (the original game only: Escape is never a
 * game control, app_input.c) */
uint32_t app_original_reset_button(void) { return app_original_on && (app_window_key(0x01) || s_b_reset > 0) ? 1u : 0u; }

/* the original game asked for a module of the disc that has no native code (app_module.c). Every module the original
 * game loads is generated (simset.py ORIGINAL, the movies' fze.movie.rel and movie_module among them since
 * native/origmovies), so this is a guard: rather than run into a module with no functions here, the player is told and
 * Piconet starts again, as from the game's reset */
void app_original_unsupported(uint32_t id)
{
    if (!app_original_on)
        return;
    app_say("original: the game asked for module %u, which has no native code: back to Piconet", id);
    app_last_resort("This part of F-Zero GX doesn't run in Piconet yet. Piconet starts again.");
    void app_sound_end(void), app_step_finish(void), app_gfx_end(void);
    app_sound_end();
    app_step_finish();
    app_gfx_end();
    start_again(0);
    fflush(stderr);
    app_exit(0);
}

/* OSResetSystem in the original game: the game's own reset (it has waited for its card and blacked the screen):
 * Piconet again, this program ends. 1 taken (never returns), 0 not the original game */
int app_original_reset(void)
{
    if (!app_original_on)
        return 0;
    app_say("original: the game reset itself (X + B + START held, or Escape): back to Piconet");
    fflush(stderr);
    void app_sound_end(void), app_step_finish(void), app_gfx_end(void);
    app_sound_end();
    app_step_finish();
    app_gfx_end();
    start_again(0);
    fflush(stderr);
    app_exit(0);
}
