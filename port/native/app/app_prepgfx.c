/* app_prepgfx.c: the graphics cache's stamp. The renderer makes every pipeline it tells ahead behind the start's cover (the
 * menu's start gate holds the game until it has nothing left to make: app_main.c start_gate), and keeps what it made in
 * Aurora's folder (--aurora-data): the SPIR-V of each stage, keyed by the stage's own text, and the driver's VkPipelineCache.
 * A start on a cache another start filled makes the same pipelines from it in a few seconds; a cold one compiles them (about
 * 35 s on the owner's PC, render1-vk20). Nothing is prepared after the cover, and nothing is ever emptied: both caches are
 * keyed by content (the driver checks its own cache's header).
 *
 * The stamp, pipelines-plain.stamp in Aurora's folder (pipelines-plain-ppl.stamp with Per-pixel lighting on: the lit draws
 * are other pipelines), says that a start of this runtime (aurora-present beside the program: its size and time) on
 * these graphics drivers (Windows' display adapters' names and versions) lifted its cover on this folder: the cache is whole.
 * The tools read it: start-check.sh's whole cache and its fill for Per-pixel lighting, the driver's warm-linux
 * (APP_PREPGFX_EXIT=1: the program ends once the cover has lifted and the stamp is written).
 * (render1-vk20: the walk of the disc while the menu ran, the launcher's pipeline build (--build-pipelines), the screens'
 * lists and the "Preparing graphics" indicator were Dawn's, and went with it.)
 *
 * Switches: APP_PREPGFX_EXIT=1 (above); APP_FRAME_STATS=1 the menu's frame times every 10 s.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN 1
#include <windows.h>
#include <psapi.h>
#else
#include <sys/stat.h>
#endif
#include "gfx.h"
#include "app_prepgfx.h"
#include "app_core.h"

/* the process's commit (as app_races.c's), MiB: the preparation's lines show what the pipelines kept cost */
static double commit_mib(void)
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

void app_say(const char *fmt, ...);

static double now_s(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

/* ---- the stamp: what a cache was made for ---- */
static uint64_t fnv(uint64_t h, const void *p, size_t n)
{
    const unsigned char *b = (const unsigned char *)p;
    for (size_t i = 0; i < n; i++)
        h = (h ^ b[i]) * 1099511628211ull;
    return h;
}

/* a file's size and time into the hash (none: its name alone) */
static uint64_t hash_file(uint64_t h, const char *dir, const char *name)
{
    char path[4096];
    snprintf(path, sizeof path, "%s%s%s", dir, *dir ? "/" : "", name);
    h = fnv(h, name, strlen(name) + 1);
#if defined(_WIN32)
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (GetFileAttributesExA(path, GetFileExInfoStandard, &a)) {
        h = fnv(h, &a.nFileSizeHigh, 4), h = fnv(h, &a.nFileSizeLow, 4);
        h = fnv(h, &a.ftLastWriteTime, sizeof a.ftLastWriteTime);
    }
#else
    struct stat st;
    if (stat(path, &st) == 0) {
        const int64_t size = (int64_t)st.st_size, t = (int64_t)st.st_mtime;
        h = fnv(h, &size, 8), h = fnv(h, &t, 8);
    }
#endif
    return h;
}

/* the display drivers (Windows keeps them under the display adapters' class key), PipelineCache.Drivers */
static uint64_t hash_drivers(void)
{
    uint64_t h = 14695981039346656037ull;
#if defined(_WIN32)
    HKEY display;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}", 0,
                      KEY_READ, &display) != ERROR_SUCCESS)
        return h;
    char name[256];
    for (DWORD i = 0;; i++) {
        DWORD n = sizeof name;
        if (RegEnumKeyExA(display, i, name, &n, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        int digits = n > 0;
        for (DWORD k = 0; k < n; k++)
            digits &= name[k] >= '0' && name[k] <= '9';
        if (!digits)
            continue;
        HKEY adapter;
        if (RegOpenKeyExA(display, name, 0, KEY_READ, &adapter) != ERROR_SUCCESS)
            continue;
        char value[512];
        static const char *const fields[2] = {"DriverDesc", "DriverVersion"};
        for (int f = 0; f < 2; f++) {
            DWORD size = sizeof value - 1, type = 0;
            if (RegQueryValueExA(adapter, fields[f], NULL, &type, (BYTE *)value, &size) == ERROR_SUCCESS && type == REG_SZ) {
                value[size] = 0;
                h = fnv(h, value, strlen(value) + 1);
            }
        }
        RegCloseKey(adapter);
    }
    RegCloseKey(display);
#endif
    return h;
}

static char s_dir[4096];          /* Aurora's folder ("": no stamp asked: not a menu run with Aurora) */
static uint64_t s_aurora, s_drivers;
static int s_ppl;                 /* Per-pixel lighting at the start (the settings': gfx.h gfx_set_per_pixel_lighting) */
static int s_whole;               /* the stamp is this runtime's, these drivers' */
static int s_exit_at_done;        /* APP_PREPGFX_EXIT=1 */

static void stamp_path(char *out, size_t n)
{
    snprintf(out, n, "%s/pipelines-plain%s.stamp", s_dir, s_ppl ? "-ppl" : "");
}

/* the stamp as it would be written now */
static void stamp_text(char *out, size_t n)
{
    snprintf(out, n, "look=plain\naurora=%016llx\ndrivers=%016llx\nmods=none\n", (unsigned long long)s_aurora,
             (unsigned long long)s_drivers);
}

void app_prepgfx_decide(const char *aurora_dir, const char *library)
{
    if (!aurora_dir || !*aurora_dir || !library)
        return;
    snprintf(s_dir, sizeof s_dir, "%s", aurora_dir);
    char beside[4096];
    snprintf(beside, sizeof beside, "%s", library);
    char *slash = strrchr(beside, '/'), *back = strrchr(beside, '\\');
    if (back > slash)
        slash = back;
    if (slash)
        *slash = 0;
    else
        beside[0] = 0;
    static const char *const files[] = {"aurora-present.dll", "libaurora-present.so"};
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < sizeof files / sizeof *files; i++)
        h = hash_file(h, beside, files[i]);
    s_aurora = h;
    s_drivers = hash_drivers();
    s_ppl = 0;
    if (app_settings_on()) {   /* (read before Aurora starts: the start's AURORA_PPL is the same setting, gfx_aurora.c) */
        app_settings st;
        app_settings_get(&st);
        s_ppl = st.per_pixel_lighting != 0;
    }
    char path[4200], want[256], text[512];
    stamp_path(path, sizeof path);
    stamp_text(want, sizeof want);
    FILE *f = fopen(path, "rb");
    size_t n = 0;
    if (f) {
        n = fread(text, 1, sizeof text - 1, f);
        fclose(f);
    }
    text[n] = 0;
    s_whole = !strcmp(text, want);
    const char *leave = getenv("APP_PREPGFX_EXIT");
    s_exit_at_done = leave && leave[0] == '1';
    app_say("prepgfx: the graphics cache in %s%s: plain %s: %s", s_dir, s_ppl ? " (per-pixel lighting)" : "",
            s_whole ? "prepared" : "not prepared", s_whole ? "complete" : "made under the start's cover, then stamped");
}

void app_prepgfx_start_over(void)
{
    static int done;
    if (done || !s_dir[0] || !gfx_prepared_up_front() || gfx_prepare_waiting())
        return;
    done = 1;
    if (!s_whole) {
        char path[4200], text[256];
        stamp_path(path, sizeof path);
        stamp_text(text, sizeof text);
        FILE *f = fopen(path, "wb");
        if (f) {
            fputs(text, f);
            fclose(f);
        }
        app_say("prepgfx: the graphics are prepared (the start's cover lifted): %s written", path);
    }
    /* APP_PREPGFX_EXIT=1 (start-check.sh's fill for Per-pixel lighting, the driver's warm-linux): the program ends here, as
     * when its window is closed (the renderer writes what it made as it goes: its caches are on disk) */
    if (s_exit_at_done) {
        extern int app_window_closed;   /* app_window.c */
        app_say("prepgfx: done: the program ends (APP_PREPGFX_EXIT=1)");
        app_window_closed = 1;
    }
}

/* ---- APP_FRAME_STATS=1: the menu's frame times every 10 s ---- */
static double s_frame_last, s_win_t0, s_win_sum, s_win_max;
static uint32_t s_win_n, s_win_slow;

void app_prepgfx_frame(void)
{
    const double t = now_s();
    static int on = -1;
    if (on < 0)
        on = getenv("APP_FRAME_STATS") != NULL;
    if (!on)
        return;
    if (s_frame_last > 0) {
        const double dt = (t - s_frame_last) * 1000.0;
        s_win_sum += dt, s_win_n++;
        if (dt > s_win_max)
            s_win_max = dt;
        if (dt > 25.0)
            s_win_slow++;
    }
    s_frame_last = t;
    if (s_win_t0 <= 0)
        s_win_t0 = t;
    if (t - s_win_t0 >= 10.0) {
        if (s_win_n)
            app_say("prepgfx: frames %u, mean %.2f ms, longest %.1f ms, %u over 25 ms; %.0f MiB", s_win_n,
                    s_win_sum / s_win_n, s_win_max, s_win_slow, commit_mib());
        s_win_t0 = t, s_win_sum = 0, s_win_max = 0, s_win_n = 0, s_win_slow = 0;
    }
}
