/* app_update.c: the program's own updates (app_update.h says the design; the launcher's Updates.cs and
 * UpdateViewModel.cs are the rules ported).
 *
 * Two threads, as the Discord unit: the game thread's app_update_frame only reads the race state, asks for looks and
 * logs the thread's lines (it never waits: the lock is only tried); the update thread does every slow thing: it opens
 * Velopack's library (net/net_update.h: loaded there, not at the start), and its looks and downloads are that
 * library's (which version, delta packages or the full one, the patch, the checksum), fetched by our net_feed. The
 * apply is the game thread's, at the program's end (atexit) or at a "Restart to update": the library hands the
 * package to Velopack's Update.exe.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_report.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#if defined(_WIN32)
#include <windows.h>
#include <tlhelp32.h>
#else
#include <pthread.h>
#include <unistd.h>
#endif

#include "app_update.h"
#include "app_install.h"
#include "app_core.h"
#include "app_crash.h"
#include "app_original.h"
#include "app_paths.h"
#include "app_rt.h"
#include "app_version.h"
#include "entry_cpu.h"
#include "../net/net_update.h"
#include "../net/net_lobby.h"
#include "app_launch.h"   /* app_at_end */
#include "app_tv.h"

/* where the updates are, the one place it is written: the program's own repository piconet-native's latest release.
 * (The 0.6.5 launcher's feed is piconet-launcher's, built into every 0.6.x copy: release.sh --bridge-launcher puts
 * 0.7.0 there once, so a 0.6.5 copy updates into this program, which then looks here; handbook/app.md "The bridge".)
 * Until that repository has a release, a look is answered 404: one log line, "Couldn't check", tried again later */
#define UPDATE_FEED "https://github.com/piconet-live/piconet-native/releases/latest/download"

extern int app_window_width;    /* app_window.c: the program's window (0: none) */
extern int app_window_closed;   /* app_window.c: the window was closed, or EXIT chosen (the player's end) */

static uint64_t mono_ms(void)
{
#if defined(_WIN32)
    return GetTickCount64();
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
#endif
}
static void nap_ms(int ms)
{
#if defined(_WIN32)
    Sleep((DWORD)ms);
#else
    struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&t, NULL);
#endif
}

#if defined(_WIN32)
static SRWLOCK s_lock = SRWLOCK_INIT;
static int lock_try(void) { return TryAcquireSRWLockExclusive(&s_lock) ? 1 : 0; }
static void lock_take(void) { AcquireSRWLockExclusive(&s_lock); }
static void lock_give(void) { ReleaseSRWLockExclusive(&s_lock); }
#else
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static int lock_try(void) { return pthread_mutex_trylock(&s_lock) == 0; }
static void lock_take(void) { pthread_mutex_lock(&s_lock); }
static void lock_give(void) { pthread_mutex_unlock(&s_lock); }
#endif

/* ---- set once by decide (before the thread starts), then read only ---- */
static char s_feed[1024];         /* the feed: UPDATE_FEED or the test's */
static int s_test;                /* PICONET_UPDATE_FEED names it: the apply is only logged */
/* the installed copy's places (net_update_where: Velopack's layout as app_install.h reads it) */
static char s_packages[1100], s_update_exe[1100], s_current[1100], s_manifest[1200];
static char s_agent[64];
static const app_install *s_in;

/* ---- shared (atomics; s_line under s_lock) ---- */
static int s_stage = APP_UPDATE_OFF;   /* app_update_stage: the thread's */
static int s_want;                /* the game thread's: a look is asked */
static int s_hold;                /* the game thread's: a race runs: no look begins, a download holds */
static int s_stop;                /* the exit's */
static char s_version[64];        /* the newer version: written by the thread before DOWNLOADING or READY */
static char s_file[300];          /* its package's file name (the same) */
static char s_line[1400];         /* under s_lock: the thread's newest log line */
static unsigned s_line_seq;       /* under s_lock */

static void say_later(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static unsigned s_logged_seq;     /* (atomic) the game thread's: the last line it logged */
static void say_later(const char *fmt, ...)
{
    va_list ap;
    /* the line before logged first (the game thread looks every quarter second; a second at most, then over it) */
    for (int k = 0; k < 20 && __atomic_load_n(&s_logged_seq, __ATOMIC_ACQUIRE) != __atomic_load_n(&s_line_seq, __ATOMIC_ACQUIRE); k++)
        nap_ms(50);
    lock_take();
    va_start(ap, fmt);
    vsnprintf(s_line, sizeof s_line, fmt, ap);
    va_end(ap);
    s_line_seq++;
    lock_give();
}
static void stage(int st) { __atomic_store_n(&s_stage, st, __ATOMIC_RELEASE); }
static int stage_now(void) { return __atomic_load_n(&s_stage, __ATOMIC_ACQUIRE); }

static void path_in(char *out, size_t n, const char *folder, const char *name)
{
#if defined(_WIN32)
    snprintf(out, n, "%s\\%s", folder, name);
#else
    snprintf(out, n, "%s/%s", folder, name);
#endif
}
/* ---- the thread: a look, then the download ---- */
static void found_keep(const net_update_found *f)
{
    lock_take();
    snprintf(s_version, sizeof s_version, "%s", f->version);
    snprintf(s_file, sizeof s_file, "%s", f->file);
    lock_give();
}

static void look(void)
{
    stage(APP_UPDATE_CHECKING);
    net_update_found f;
    char why[900];
    uint64_t t0 = mono_ms();
    const int r = net_update_look(&f, why, sizeof why);
    if (r < 0) {
        stage(APP_UPDATE_FAILED);
        say_later("updates: the look found no answer (%s); tried again later", why);
        return;
    }
    if (r == 0) {
        stage(APP_UPDATE_UP_TO_DATE);
        say_later("updates: up to date (%s %s, channel %s; %.0f ms)", s_in->id, s_in->version, s_in->channel,
                  (double)(mono_ms() - t0));
        return;
    }
    found_keep(&f);
    const double full_mb = (double)f.full_size / 1048576.0, delta_mb = (double)f.delta_size / 1048576.0;
    if (f.deltas)
        say_later("updates: %s found; downloading %d delta package%s from %s (%.2f MB in place of the full package's %.1f MB)",
                  f.version, f.deltas, f.deltas == 1 ? "" : "s", f.base, delta_mb, full_mb);
    else
        say_later("updates: %s found; downloading the full package (%s, %.1f MB: %s)", f.version, f.file, full_mb,
                  f.base[0] ? "the feed has no delta packages from this version" : "this copy's own package is not in packages");
    stage(APP_UPDATE_DOWNLOADING);
    /* (a race runs: Velopack's download waits inside our fetch for its end, net_update.cpp OnDownload) */
    net_update_done d;
    t0 = mono_ms();
    const int got = net_update_download(&d, why, sizeof why);
    const double secs = (double)(mono_ms() - t0) / 1000.0, mb = (double)d.bytes / 1048576.0;
    char path[1400];
    path_in(path, sizeof path, s_packages, f.file);
    if (got == 0)
        return;   /* (the program ends: at_exit says where the download stood) */
    if (got < 0) {
        stage(APP_UPDATE_FAILED);
        say_later("updates: the download of %s failed (%s); tried again at the next look", f.version, why);
        return;
    }
    stage(APP_UPDATE_READY);
    if (d.deltas && !d.full)
        say_later("updates: %s is ready: built by Velopack from %d delta package%s (%.2f MB downloaded, the full package is %.1f MB) "
                  "and checked, in %.1f s: %s", f.version, d.deltas, d.deltas == 1 ? "" : "s", mb, full_mb, secs, path);
    else if (d.full)
        say_later("updates: %s is ready: the full package downloaded%s and checked by Velopack (%.1f MB) in %.1f s: %s", f.version,
                  d.deltas ? " (its delta packages could not be used)" : "", mb, secs, path);
    else
        say_later("updates: %s is ready (downloaded before): %s", f.version, path);
}

/* the library opened for this copy, then a package downloaded in an earlier run and not applied
 * (UpdateManager.UpdatePendingRestart): ready without a look, kept for the end or for "Restart to update". 0: no
 * library, the updates are off */
static int open_library(void)
{
    char said[256], why[900];
    const net_update_where w = {s_in->root, s_update_exe, s_packages, s_manifest, s_current,
                                s_in->kind == APP_INSTALL_PORTABLE || s_in->kind == APP_INSTALL_APPIMAGE};
    if (net_update_open(s_feed, &w, s_agent, &s_hold, &s_stop, said, sizeof said, why, sizeof why) != 0) {
        stage(APP_UPDATE_OFF);
        say_later("updates: off (%s)", why);
        return 0;
    }
    say_later("updates: Velopack's library reads this copy as %s", said);
    net_update_found f;
    if (net_update_pending(&f)) {
        found_keep(&f);
        stage(APP_UPDATE_READY);
        say_later("updates: %s is ready from an earlier run: %s", f.version, f.file);
    }
    return 1;
}

static void run(void)
{
    if (!open_library())
        return;
    while (!__atomic_load_n(&s_stop, __ATOMIC_ACQUIRE)) {
        if (!__atomic_exchange_n(&s_want, 0, __ATOMIC_ACQ_REL) || stage_now() == APP_UPDATE_READY) {
            nap_ms(200);
            continue;
        }
        while (__atomic_load_n(&s_hold, __ATOMIC_ACQUIRE) && !__atomic_load_n(&s_stop, __ATOMIC_ACQUIRE))
            nap_ms(250);   /* (a look asked as a race began: after it) */
        if (!__atomic_load_n(&s_stop, __ATOMIC_ACQUIRE))
            look();
    }
}

#if defined(_WIN32)
static DWORD WINAPI update_thread(LPVOID unused)
{
    (void)unused;
    run();
    return 0;
}
#else
static void *update_thread(void *unused)
{
    (void)unused;
    run();
    return NULL;
}
#endif

/* (2 MiB of stack, reserved not used: Velopack's library runs on this thread: its zip reader, JSON and checksums) */
enum { UPDATE_STACK = 2 * 1024 * 1024 };

static int thread_start(void)
{
#if defined(_WIN32)
    HANDLE t = CreateThread(NULL, UPDATE_STACK, update_thread, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!t)
        return -1;
    SetThreadPriority(t, THREAD_PRIORITY_BELOW_NORMAL);
    CloseHandle(t);
#else
    pthread_t t;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, UPDATE_STACK);
    const int r = pthread_create(&t, &at, update_thread, NULL);
    pthread_attr_destroy(&at);
    if (r != 0)
        return -1;
    pthread_detach(t);
#endif
    return 0;
}

/* ---- the apply: Velopack's Update.exe, handed the package (UpdateManager.WaitExitThenApplyUpdates) ---- */
static int s_handed;   /* (game thread) the apply was handed: once a run */

/* another program runs from this copy's folder (the update replaces it: Updates.AGameRuns): its PID, 0 none */
static unsigned long other_copy_runs(void)
{
#if defined(_WIN32)
    wchar_t mine[1100];
    if (!MultiByteToWideChar(CP_UTF8, 0, s_in->program, -1, mine, 1100))
        return 0;
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return 0;
    PROCESSENTRY32W e;
    e.dwSize = sizeof e;
    unsigned long found = 0;
    const DWORD self = GetCurrentProcessId(), writer = (DWORD)app_crash_writer_pid();
    for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e)) {
        if (e.th32ProcessID == self || (writer && e.th32ProcessID == writer))
            continue;   /* (this program, and the crash dump's writer: made suspended at the start from the same file,
                         * app_crash.c, it ends with this process. Every other child counts: Classic, started by the
                         * main page's CLASSIC from this file as this program ends, runs on and an apply would end it) */
        const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
        if (!h)
            continue;
        wchar_t image[1100];
        DWORD n = 1100;
        if (QueryFullProcessImageNameW(h, 0, image, &n) && CompareStringOrdinal(image, -1, mine, -1, TRUE) == CSTR_EQUAL)
            found = e.th32ProcessID;
        CloseHandle(h);
    }
    CloseHandle(snap);
    return found;
#else
    return 0;
#endif
}

#if defined(_WIN32)
/* a portable copy's apply: Velopack's Update.exe started here with its library's own words (UpdateManager.
 * WaitExitThenApplyUpdates: apply --package --waitPid, --silent --norestart when silent, --rootDir --packageDir) and
 * --log into the copy's Logs: through the library, Velopack 1.2.161 writes its log to %LOCALAPPDATA%\velopack, outside
 * a portable folder (seen in the 2026-11-20 rehearsal) */
static void unslashed(char *out, size_t n, const char *path)
{
    snprintf(out, n, "%s", path);
    for (size_t k = strlen(out); k > 3 && (out[k - 1] == '\\' || out[k - 1] == '/'); k--)
        out[k - 1] = 0;   /* (a backslash before a closing quote would escape it) */
}
static int portable_apply(const char *package, int silent, char *why, size_t n)
{
    char root[1100], packages[1100], logs[1200], cmd[6000];
    unslashed(root, sizeof root, s_in->root);
    unslashed(packages, sizeof packages, s_packages);
    const char *l = app_path_make(APP_PATH_LOGS);
    path_in(logs, sizeof logs, l && *l ? l : root, "velopack.log");
    const int k = snprintf(cmd, sizeof cmd, "\"%s\" apply --package \"%s\" --waitPid %lu%s --rootDir \"%s\" --packageDir \"%s\" --log \"%s\"",
                           s_update_exe, package, (unsigned long)GetCurrentProcessId(), silent ? " --silent --norestart" : "",
                           root, packages, logs);
    static wchar_t wcmd[6000], wdir[1100];
    if (k <= 0 || (size_t)k >= sizeof cmd || !MultiByteToWideChar(CP_UTF8, 0, cmd, -1, wcmd, 6000) ||
        !MultiByteToWideChar(CP_UTF8, 0, root, -1, wdir, 1100))
        return snprintf(why, n, "the command line did not fit"), -1;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessW(NULL, wcmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, wdir, &si, &pi))
        return snprintf(why, n, "Update.exe did not start (error %lu)", (unsigned long)GetLastError()), -1;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
#endif

/* a file or folder of the player's in `folder` (an update replaces Velopack's `current` whole): their folders
 * (app_paths_kept_in) and the disc image the settings name (discPath: a dropped ISO there cannot be made again). 1 and
 * which into why */
static int players_files_in(const char *folder, char *why, size_t n)
{
    if (app_paths_kept_in(folder, why, n))
        return 1;
    static app_storage st;   /* (large: not on the stack) */
    app_settings_get_storage(&st);
    if (st.disc[0] && app_path_lies_in(st.disc, folder)) {
        snprintf(why, n, "game disc (%s)", st.disc);
        return 1;
    }
    return 0;
}

/* the ready package handed to Velopack's Update.exe by its library (UpdateManager.WaitExitThenApplyUpdates: it waits
 * for this program's end, applies, runs the hooks); restart: the new version started after (Restart to update), else
 * only applied, with no window of Update.exe's */
static int hand_over(int restart)
{
    char version[64], file[300], package[1400], why[900];
    lock_take();
    snprintf(version, sizeof version, "%s", s_version);
    snprintf(file, sizeof file, "%s", s_file);
    lock_give();
    path_in(package, sizeof package, s_packages, file);
    const unsigned long other = other_copy_runs();
    if (other) {
        app_say("updates: %s not applied: another %s runs from this folder (PID %lu); kept for its end", version, APP_NAME, other);
        return 0;
    }
    {   /* (a folder of the player's chosen inside `current` since the start: the apply would delete it) */
        char inside[1200];
        if (players_files_in(s_current, inside, sizeof inside)) {
            app_say("updates: %s not applied: the player's %s is inside the program's folder %s, which the update replaces "
                    "whole; kept", version, inside, s_current);
            return 0;
        }
    }
    const char *mode = getenv("PICONET_UPDATE_APPLY");
    if (s_test && !(mode && !strcmp(mode, "run"))) {
        app_say("updates: the apply, not run (a test's feed): Velopack's \"%s\" would get %s (%s)", s_update_exe, package,
                restart ? "then start the new version" : "silent, no restart");
        s_handed = 1;
        return 1;
    }
#if defined(_WIN32)
    if (restart)
        AllowSetForegroundWindow(ASFW_ANY);   /* (Update.exe's progress window, then the new version's) */
#endif
#if defined(_WIN32)
    const int handed = app_paths_portable() == APP_PORTABLE_ZIP ? portable_apply(package, !restart, why, sizeof why)
                                                                : net_update_apply(!restart, restart, why, sizeof why);
#else
    const int handed = net_update_apply(!restart, restart, why, sizeof why);
#endif
    if (handed != 0) {
        app_say("updates: %s not handed to Velopack's Update.exe (%s): %s", version, why, package);
        return 0;
    }
    app_say("updates: %s handed to Velopack's Update.exe, which applies it once this program ends%s: %s", version,
            restart ? " and starts it" : "", package);
    s_handed = 1;
    return 1;
}

static long long fetched_bytes(void);
static int playing(void) { return app_core_menu_race() || (app_lobby_on() && app_lobby_in_lobby()); }
static int auto_on(void)
{
    app_settings s;
    app_settings_get(&s);
    return s.auto_update != 0;
}

static void at_exit(void)
{
    __atomic_store_n(&s_stop, 1, __ATOMIC_RELEASE);
    const int st = stage_now();
    char version[64];
    lock_take();
    snprintf(version, sizeof version, "%s", s_version);
    lock_give();
    if (s_handed)
        return;
    if (st == APP_UPDATE_READY) {
        if (app_original_asked())
            app_say("updates: %s ready, kept: Classic starts in this program's place (applied at a later end)", version);
        else if (!app_window_closed)
            app_say("updates: %s ready, not applied: the program did not end by the player's choice (kept for the next end)", version);
        else if (!auto_on())
            app_say("updates: %s ready, kept (Update automatically is off: Restart to update)", version);
        else
            hand_over(0);   /* (the window closed or EXIT chosen: whatever ran has ended with the program) */
    } else if (st == APP_UPDATE_DOWNLOADING)
        app_say("updates: the download of %s stopped with the program at %lld bytes (again at the next start)", version,
                fetched_bytes());
    else
        app_say("updates: nothing to apply at the end (%s)", st == APP_UPDATE_UP_TO_DATE ? "up to date" : "no package ready");
}

/* the running download's bytes so far */
static long long fetched_bytes(void)
{
    uint64_t have, total;
    net_update_progress(&have, &total);
    return (long long)have;
}

/* ---- the game thread ---- */
static int s_on;                  /* 0 not decided, 1 on, -1 off */
static uint64_t s_next;           /* the next quarter second's read */
static uint64_t s_last_look;      /* when the last look was asked (0 none yet) */
static uint64_t s_next_look;      /* the periodic look's time */
static uint64_t s_every_ms = 7200000, s_after_play_ms = 1800000, s_spread_ms;
static int s_was_playing;

static void ask_look(uint64_t now, const char *why)
{
    const int st = stage_now();
    if (st == APP_UPDATE_CHECKING || st == APP_UPDATE_DOWNLOADING || st == APP_UPDATE_READY || st == APP_UPDATE_OFF)
        return;   /* (OFF once on: the thread found no library and ended) */
    s_last_look = now ? now : 1;
    s_next_look = s_last_look + s_every_ms + s_spread_ms;   /* (UpdateTimes.Next: 2 h and up to 5 min) */
    __atomic_store_n(&s_want, 1, __ATOMIC_RELEASE);
    app_say("updates: a look (%s)", why);
}

static int local_feed(const char *f)
{
    if (!strstr(f, "://"))
        return 1;   /* (a folder) */
    return !strncmp(f, "http://127.0.0.1:", 17) || !strncmp(f, "http://127.0.0.1/", 17) || !strncmp(f, "http://localhost:", 17) ||
           !strncmp(f, "http://localhost/", 17);
}

static void decide(void)
{
    s_on = -1;
    const char *test = getenv("PICONET_UPDATE_FEED");
    /* a hidden or headless run: off. Hidden is the start's (entry_cpu.h app_start_hidden_env, latched at the process's
     * start). Until native/r070-fix-a it was read live at this first frame, after gfx_aurora.c had set Aurora's own
     * AURORA_HIDDEN_WINDOW=1 at GXInit (every run does): the updates were off in every player's start */
    const int off = app_window_width <= 0 || app_start_hidden_env();
    if (app_start_test_log()) {
        const char *now = getenv("AURORA_HIDDEN_WINDOW");   /* (said only: never decided by) */
        app_say("updates: the start is %s; AURORA_HIDDEN_WINDOW now %s; the window %d px wide: a player's rule says %s",
                app_start_latch_words(), now ? now : "unset", app_window_width, off ? "off" : "on");
    }
    if (test && test[0] && !local_feed(test)) {
        app_say("updates: off (PICONET_UPDATE_FEED %s is no folder and no 127.0.0.1 or localhost address: refused)", test);
        app_report("updates", "off", "PICONET_UPDATE_FEED is no folder and no 127.0.0.1 or localhost address: refused");
        return;
    }
    if (app_tv_on()) {   /* Piconet TV (app_tv.h): an unattended watcher is never updated by itself, nor asks */
        app_say("updates: off (Piconet TV: nobody there to restart it)");
        app_report("updates", "off", "Piconet TV (--tv): an unattended watcher is updated by its owner");
        return;
    }
    /* (a test's feed is looked at in any run, a hidden one too: the rehearsals'. APP_TEST_START_AS_PLAYER takes the
     * player's rule first, so the run proves it with the test's feed in place of the real one) */
    if (!(test && test[0]) || app_start_test_as_player()) {
        if (off) {
            if (app_start_test_log())
                app_say("updates: off (a hidden or headless run)");
            if (app_window_width <= 0)
                app_report("updates", "off", "a headless run: no window (its width %d)", app_window_width);
            else
                app_report("updates", "off", "%s", app_start_latch_words());
            return;   /* (a hidden or headless run: off; said in the start report in every run) */
        }
    }
    /* APP_TEST_START_AS_PLAYER with no test's feed: the player's rules all the way (the copy's layout, Velopack, the
     * channel below), and only where the real feed would be taken, no look (until 2026-11-21 it stopped here and said
     * "on by a player's start's rules" for any copy, a dev build's too) */
    const int as_player_no_feed = !(test && test[0]) && app_start_test_as_player();
    if (test && test[0]) {
        s_test = 1;
        snprintf(s_feed, sizeof s_feed, "%s", test);
    } else if (as_player_no_feed)
        s_feed[0] = 0;
    else
        snprintf(s_feed, sizeof s_feed, "%s", UPDATE_FEED);
    s_in = app_install_this();
    const app_layout layout = app_paths_layout();
    /* (a copy that keeps its files in itself is updated only when it is Velopack's: its portable zip, an AppImage with
     * its portable home; --data and portable.txt never, a portable.txt inside Velopack's `current` too: until modeloss-1
     * the test was `!s_in->velopack`, and there every file of the player's sat in the folder each update replaces) */
    if (layout == APP_LAYOUT_DATA || app_paths_portable() == APP_PORTABLE_TXT) {
        app_say("updates: off (%s: a copy that keeps its files in itself is not updated)",
                layout == APP_LAYOUT_DATA ? "--data" : "portable.txt");
        app_report("updates", "off", "%s: a copy that keeps its files in itself is not updated",
                   layout == APP_LAYOUT_DATA ? "--data" : "portable.txt");
        return;
    }
    if (!s_in->velopack) {
#if defined(_WIN32)
        app_say("updates: off (not an installed copy: no Velopack layout around %s)", s_in->program);
        app_report("updates", "off", "not an installed copy: no Velopack layout around the program");
#else
        app_say("updates: off (not an AppImage copy: no Velopack AppImage around %s)", s_in->program);
        app_report("updates", "off", "not an AppImage copy: no Velopack AppImage around the program");
#endif
        return;
    }
    if (!s_in->channel[0]) {
        app_say("updates: off (the package's sq.version names no channel: %s)", s_in->root);
        app_report("updates", "off", "the package's sq.version names no channel");
        return;
    }
    {   /* (Velopack replaces `current` whole at every apply: never while a folder of the player's is in it; hand_over asks
         * again, as Options > Storage may name one later) */
        char inside[1200];
        if (players_files_in(s_in->current, inside, sizeof inside)) {
            app_say("updates: off (the player's %s is inside the program's folder %s, which every update replaces whole)",
                    inside, s_in->current);
            app_report("updates", "off", "a folder of the player's files is inside the program's folder, which an update replaces whole");
            return;
        }
    }
    if (as_player_no_feed) {
        app_say("updates: on by a player's start's rules; the real feed never in a test (APP_TEST_START_AS_PLAYER): "
                "PICONET_UPDATE_FEED names a test's");
        app_report("updates", "off", "on by a player's start's rules (the %s copy on channel %s), but APP_TEST_START_AS_PLAYER "
                   "never takes the real feed (PICONET_UPDATE_FEED names a test's)", app_install_kind_name(s_in->kind), s_in->channel);
        return;
    }
    /* (Velopack's places as app_install.c reads them: Windows' ROOT\current, Update.exe, packages; an AppImage's usr/bin,
     * UpdateNix and /var/tmp/velopack/ID/packages, ROOT the AppImage file UpdateNix replaces) */
    snprintf(s_packages, sizeof s_packages, "%s", s_in->packages);
    snprintf(s_update_exe, sizeof s_update_exe, "%s", s_in->update_exe);
    snprintf(s_current, sizeof s_current, "%s", s_in->current);
    snprintf(s_manifest, sizeof s_manifest, "%s", s_in->manifest);
    snprintf(s_agent, sizeof s_agent, "%s/%s", APP_NAME, APP_VERSION);
    const char *every = getenv("PICONET_UPDATE_EVERY_S"), *after = getenv("PICONET_UPDATE_AFTER_PLAY_S");
    if (every && atoi(every) > 0)
        s_every_ms = (uint64_t)atoi(every) * 1000u;
    if (after && atoi(after) >= 0 && after[0])
        s_after_play_ms = (uint64_t)atoi(after) * 1000u;
    /* (UpdateTimes.Spread: up to 5 minutes, so that copies left open do not all ask at once; from the clock, not rand:
     * the game's tree defines the C library's names) */
    s_spread_ms = s_every_ms >= 7200000 ? (mono_ms() * 2654435761u) % 300000u : 0;
    stage(APP_UPDATE_NOT_CHECKED);   /* (before the thread: its first act may say READY) */
    if (thread_start() != 0) {
        stage(APP_UPDATE_OFF);
        app_say("updates: off (its thread could not be made)");
        app_report("updates", "off", "its thread could not be made");
        return;
    }
    s_on = 1;
    app_at_end(at_exit);
    app_report("updates", "on", "the %s copy on channel %s; the feed %s%s; Update automatically %s", app_install_kind_name(s_in->kind),
               s_in->channel, s_test ? "the test's (PICONET_UPDATE_FEED)" : "the release feed", s_test ? ", the apply only logged" : "",
               auto_on() ? "on" : "off");
    app_say("updates: on: the %s copy %s, %s %s on channel %s; the feed %s%s; Update automatically %s; a look every %llu s",
            app_install_kind_name(s_in->kind), s_in->root, s_in->id, s_in->version, s_in->channel, s_feed,
            s_test ? " (the test's: the apply only logged)" : "", auto_on() ? "on" : "off (no look by itself)",
            (unsigned long long)(s_every_ms / 1000u));
    if (strcmp(s_in->version, APP_VERSION) != 0)
        app_say("updates: the package says %s, the program %s (the package's is compared)", s_in->version, APP_VERSION);
    if (auto_on())
        ask_look(mono_ms(), "the start");
}

void app_update_frame(void)
{
    if (!s_on)
        decide();
    if (s_on < 0)
        return;
    const uint64_t now = mono_ms();
    if (now < s_next)
        return;
    s_next = now + 250;
    const int play = playing();
    __atomic_store_n(&s_hold, play, __ATOMIC_RELEASE);
    if (s_was_playing != play && stage_now() == APP_UPDATE_DOWNLOADING)
        app_say("updates: the download %s (%lld bytes so far)", play ? "held while the race runs" : "goes on", fetched_bytes());
    if (s_was_playing && !play && auto_on() && (!s_last_look || now - s_last_look > s_after_play_ms))
        ask_look(now, "a race ended");   /* (UpdateTimes.AfterPlayDue) */
    s_was_playing = play;
    if (!play && s_last_look && now >= s_next_look && auto_on())
        ask_look(now, "every 2 hours");
    if (lock_try()) {   /* (the thread's line: busy, again next time) */
        if (s_line_seq != s_logged_seq) {
            app_say("%s", s_line);
            __atomic_store_n(&s_logged_seq, s_line_seq, __ATOMIC_RELEASE);
        }
        lock_give();
    }
}

void app_update_state(app_update_info *out)
{
    memset(out, 0, sizeof *out);
    out->stage = s_on > 0 ? (app_update_stage)stage_now() : APP_UPDATE_OFF;
    if (out->stage == APP_UPDATE_DOWNLOADING || out->stage == APP_UPDATE_READY) {
        if (lock_try()) {
            snprintf(out->version, sizeof out->version, "%s", s_version);
            lock_give();
        }
        uint64_t have, total;
        net_update_progress(&have, &total);
        /* (all fetched and still downloading: Velopack builds the package from the deltas and checks it) */
        out->percent = out->stage == APP_UPDATE_READY ? 100 : total ? (int)(have >= total ? 100 : have * 100u / total) : 0;
    }
    out->can_restart = out->stage == APP_UPDATE_READY && !s_handed && !playing();
}

int app_update_check_now(void)
{
    if (s_on <= 0 || playing())
        return 0;
    const int st = stage_now();
    if (st == APP_UPDATE_CHECKING || st == APP_UPDATE_DOWNLOADING || st == APP_UPDATE_READY || st == APP_UPDATE_OFF)
        return 0;
    ask_look(mono_ms(), "asked");
    return 1;
}

int app_update_restart_now(void)
{
    app_update_info i;
    app_update_state(&i);
    return i.can_restart ? hand_over(1) : 0;
}
