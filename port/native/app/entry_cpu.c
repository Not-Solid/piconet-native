/* entry_cpu.c: what runs before any instruction the program is compiled for, and the build's name.
 *
 * The program is compiled for x86-64-v3 (AVX, AVX2, BMI1, BMI2, F16C, FMA, LZCNT, MOVBE and v2's SSE3 to SSE4.2,
 * POPCNT, CMPXCHG16B, LAHF): on an older processor it would stop at the first such instruction with no word why. This
 * unit alone is compiled for any x86-64 (fastbuild.py, build.sh/build-win.sh ENTRY_SRC: -march=x86-64, outside the
 * Windows ABI rewrite, no stack protector) and its check runs first:
 *
 *   Windows  the process's entry point (lld-link /entry:app_cpu_entry): before the C library's start, its static
 *            initialisers and every C++ constructor; then the C library's own entry (mainCRTStartup, which calls main)
 *   Linux    the program's .preinit_array: before every constructor of the program (the C++ ones included)
 *
 * The test is the launcher's (Launcher.Core HostCpu.cs: every feature of the module's target, AVX's registers saved
 * by the system) and so are the words. A processor without them: the line in the log (standard error), the message
 * box when a window would be shown (app_start_shows: never in a hidden or headless run, nor on WSL's desktop
 * display; Windows MessageBoxW, Linux the desktop's zenity, kdialog or xmessage when one is there: SDL is
 * aurora-present's, itself x86-64-v3 code), and the end (exit 75).
 * APP_TEST_NO_AVX2=1 (a test) takes the failing branch on any processor, and the log says so.
 *
 * AArch64 (L-ARM.4: Linux arm64, Android): the floor is ARMv8.0-A with its floating point and Advanced SIMD (the
 * compiler's default -march=armv8-a; FMA, the one instruction the sim's exactness needs beyond IEEE arithmetic, is
 * part of the base architecture). Nothing above v8.0 is used (no LSE atomics, no FP16, no dot product: the build
 * never asks for them). Every AArch64 Linux and Android system has FP and ASIMD (the ABI assumes them), so the test
 * reads AT_HWCAP for both and is a guard against an odd system, not a market split; the build line says "arm64".
 * APP_TEST_NO_ARMV8=1 (a test) takes the failing branch there, as APP_TEST_NO_AVX2 does on x86-64. On Android the
 * program is a shared library loaded by the app (no .preinit_array): the latch and the check run from a constructor,
 * and the failing branch ends the process with the log line only (the APK's abiFilters already hold arm64-v8a).
 *
 * Also here, as they must be readable from every unit (a host function to all): the build's commit and the line that
 * names the build (app_version.h), and the words that make a player's start (entry_cpu.h).
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stddef.h>
#include <string.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN 1
#include <windows.h>
#include <shellapi.h>
#else
#include <errno.h>
#include <spawn.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#if defined(__aarch64__) && !defined(_WIN32)
#include <sys/auxv.h>
#endif

#include "entry_cpu.h"
#include "app_version.h"
#if defined(__has_include)
#if __has_include("app_build.g.h")
#include "app_build.g.h"   /* (fastbuild.py's build stamp: APP_BUILD_COMMIT, APP_BUILD_SHORT) */
#endif
#endif
#ifndef APP_BUILD_COMMIT
#define APP_BUILD_COMMIT "unknown"
#define APP_BUILD_SHORT "unknown"
#endif

#if defined(_WIN32)
#define APP_PLATFORM "Windows"
#elif defined(__ANDROID__)
#define APP_PLATFORM "Android"
#else
#define APP_PLATFORM "Linux"
#endif
/* the processor the build is compiled for (the build line's last word; the check below holds the processor to it) */
#if defined(__aarch64__)
#define APP_CPU_FLOOR "arm64"
#define APP_CPU_TEST "APP_TEST_NO_ARMV8"
#else
#define APP_CPU_FLOOR "x86-64-v3"
#define APP_CPU_TEST "APP_TEST_NO_AVX2"
#endif

const char *app_build_commit(void) { return APP_BUILD_COMMIT; }
const char *app_build_short(void) { return APP_BUILD_SHORT; }
const char *app_build_line(void)
{
    return APP_NAME " " APP_VERSION " (build " APP_BUILD_SHORT ", " APP_PLATFORM " " APP_CPU_FLOOR ")";
}

/* ---- the environment, before the C library has started (Windows: the system's; Linux: the start's envp) ---- */
#if !defined(_WIN32)
extern char **environ;
static char **s_envp;
#endif
static int env_text(const char *name, char *out, size_t n)
{
#if defined(_WIN32)
    const DWORD k = GetEnvironmentVariableA(name, out, (DWORD)n);
    if (k == 0 || k >= n)
        return 0;
    return 1;
#else
    char **e = s_envp ? s_envp : environ;
    const size_t k = strlen(name);
    for (; e && *e; e++)
        if (!strncmp(*e, name, k) && (*e)[k] == '=') {
            size_t i = 0;
            for (const char *v = *e + k + 1; *v && i + 1 < n; v++)
                out[i++] = *v;
            out[i] = 0;
            return 1;
        }
    return 0;
#endif
}
/* a switch's variable: set, not empty and not starting with '0' */
static int env_on(const char *name)
{
    char v[16];
    return env_text(name, v, sizeof v) && v[0] && v[0] != '0';
}

/* The hidden switches, read ONCE at the process's start (app_cpu_entry on Windows, the .preinit_array on Linux: before
 * the C library, every constructor and main) and answered from then on. The live environment is never asked again:
 * gfx_aurora.c sets AURORA_HIDDEN_WINDOW=1 in every run at GXInit for Aurora's own window (the Windows shim's
 * SetEnvironmentVariableA, which GetEnvironmentVariableA then reads), so a live read after it took every player's start
 * for a hidden one: no updates, no Discord status, no controllers (0ba97c07, native/r070-fix-a). A child that
 * inherits this process's environment (Velopack's Update.exe starting the new version after "Restart to update")
 * finds PICONET_AURORA_HIDDEN_OWN=1 beside Aurora's variable (gfx_aurora.c sets both when the start had none) and
 * takes AURORA_HIDDEN_WINDOW as that Aurora switch, not as a hidden run's word.
 * APP_TEST_START_AS_PLAYER=1 (a test, only with RECOMP_NO_SHOW=1): the decisions are a player's start's (the hidden
 * switches taken as not set), the window stays hidden (app_start_no_show_env) and no real controller is opened
 * (app_main.c app_show_asked): the player's path proved without a shown window. */
static int s_latched, s_hidden, s_no_show, s_as_player, s_aurora_at_start, s_test_log;
static int s_test_no_rolling_lines, s_test_roll_no_runup;   /* (the rolling start's two test switches: app_core.cpp) */
static int s_test_screen_hz;   /* APP_TEST_SCREEN_HZ (app_start_test_screen_hz: app_window*.c app_window_screen_hz) */
static int s_test_view_on, s_test_view[4];   /* APP_TEST_VIEW (app_start_test_view: gfx_fzr_world.c): x, y, w, deg in thousandths */
static int s_test_tags;        /* APP_TEST_TAGS (app_start_test_tags: app_tags.c): 1 "0", 2 "all", 3 "probe", 4 "cover", 5 "names" */
static int s_start_gate_off, s_veil_making_cap_ms;    /* APP_START_GATE=0 (app_main.c start_gate) / APP_VEIL_MAKING_CAP (app_menu.c veil_frame) */
static unsigned s_test_scan_vid, s_test_scan_pid;   /* APP_TEST_ADAPTER_SCAN (app_start_test_adapter_scan: app_input_adapter.c) */
/* (amd-5) AURORA_VK_TRY as the process was started (the renderer's try words: Aurora reads the live one; app_main.c vk_try_start
 * says them at the log's top and adds the command line's --vk-try and the file vk-try.txt to them); s_vk_try_long: set, too long */
static char s_vk_try[256];
static int s_vk_try_long;
/* The driver's one-time key (PICONET_DRIVER_KEY: app_driver.c, PROTOCOL.md "Connection"), latched here with the hidden
 * switches and then taken out of the process's environment, so no program this one starts (the crash's dump writer,
 * Update.exe, Classic's start) inherits it and nothing of ours reads it again: Windows before the C library has made its
 * copy of the environment (SetEnvironmentVariableA's removal), Linux the start's own envp (its bytes wiped, the entry
 * taken out of the array that is environ). Read once by app_driver_start (app_start_driver_key), then wiped there. */
static char s_driver_key[136];
static int s_driver_key_set;   /* 1 set (well formed or not), 2 set and longer than s_driver_key holds */
/* Piconet TV's broadcast key (PICONET_TV_KEY: app_tv.c, the server's broadcaster seat), latched and taken out the same
 * way: the lobby link's hello is its one use, nothing logs it */
static char s_tv_key[264];
static int s_tv_key_set;
static void latch(void);
/* NAME's value into buf (n bytes), then NAME taken out of the process's environment; *set 1 set, 2 set and too long */
static void secret_take(const char *name, char *buf, size_t n, int *set)
{
#if defined(_WIN32)
    SetLastError(0);
    const DWORD k = GetEnvironmentVariableA(name, buf, (DWORD)n);
    if (k == 0 && GetLastError() == ERROR_ENVVAR_NOT_FOUND)
        return;
    *set = k >= n ? 2 : 1;
    if (*set == 2)
        buf[0] = 0;
    SetEnvironmentVariableA(name, NULL);
#else
    char **e = s_envp ? s_envp : environ;
    const size_t k = strlen(name);
    for (char **at = e; at && *at;) {
        if (strncmp(*at, name, k) || (*at)[k] != '=') {
            at++;
            continue;
        }
        char *v = *at + k + 1;
        const size_t len = strlen(v);
        *set = len >= n ? 2 : 1;
        if (len < n)
            memcpy(buf, v, len + 1);
        memset(v, 0, len);   /* (/proc/PID/environ shows the start's bytes: wiped) */
        for (char **m = at; *m; m++)
            m[0] = m[1];   /* (taken out: environ is this array; the next entry is at `at` now) */
    }
#endif
}
static void secrets_take(void)
{
    secret_take("PICONET_DRIVER_KEY", s_driver_key, sizeof s_driver_key, &s_driver_key_set);
    secret_take("PICONET_TV_KEY", s_tv_key, sizeof s_tv_key, &s_tv_key_set);
}
const char *app_start_tv_key(int *set)
{
    latch();
    *set = s_tv_key_set;
    return s_tv_key_set == 1 ? s_tv_key : NULL;
}
void app_start_tv_key_forget(void)
{
    volatile char *p = s_tv_key;
    for (size_t i = 0; i < sizeof s_tv_key; i++)
        p[i] = 0;
}
const char *app_start_driver_key(int *set)
{
    *set = s_driver_key_set;
    return s_driver_key_set == 1 ? s_driver_key : NULL;
}
void app_start_driver_key_forget(void)
{
    volatile char *p = s_driver_key;
    for (size_t i = 0; i < sizeof s_driver_key; i++)
        p[i] = 0;
}
/* "12" or "2.5" seconds as milliseconds (APP_VEIL_MAKING_CAP); 0 for anything else, or over a day */
static int seconds_ms(const char *v)
{
    long ms = 0, scale = 1000;
    int dot = 0, digits = 0;
    for (; *v; v++) {
        if (*v == '.' && !dot) {
            dot = 1;
        } else if (*v >= '0' && *v <= '9') {
            digits++;
            if (!dot)
                ms = ms * 10 + (*v - '0') * 1000L;
            else if (scale > 1)
                scale /= 10, ms += (*v - '0') * scale;
            if (ms > 86400000L)
                return 0;
        } else {
            return 0;
        }
    }
    return digits ? (int)ms : 0;
}
static void latch(void)
{
    if (s_latched)
        return;
    secrets_take();
    const int aurora = env_on("AURORA_HIDDEN_WINDOW") && !env_on("PICONET_AURORA_HIDDEN_OWN");
    s_no_show = env_on("RECOMP_NO_SHOW");
    s_as_player = s_no_show && env_on("APP_TEST_START_AS_PLAYER");
    s_aurora_at_start = aurora;
    s_hidden = (aurora || s_no_show) && !s_as_player;
    s_test_log = s_as_player || env_on("APP_TEST_START_LOG");
    s_test_no_rolling_lines = env_on("FZGX_TEST_NO_ROLLING_LINES");
    s_test_roll_no_runup = env_on("FZGX_TEST_ROLL_NO_RUNUP");
    {
        char v[16];
        s_start_gate_off = env_text("APP_START_GATE", v, sizeof v) && v[0] == '0';
        s_veil_making_cap_ms = env_text("APP_VEIL_MAKING_CAP", v, sizeof v) ? seconds_ms(v) : 0;
        s_test_screen_hz = 0;   /* (a test's screen rate: whole Hz) */
        if (env_text("APP_TEST_SCREEN_HZ", v, sizeof v))
            for (const char *c = v; *c >= '0' && *c <= '9' && s_test_screen_hz < 1000; c++)
                s_test_screen_hz = s_test_screen_hz * 10 + (*c - '0');
        s_test_tags = !env_text("APP_TEST_TAGS", v, sizeof v) ? 0 : v[0] == '0' && !v[1] ? 1
                    : v[0] == 'a' && v[1] == 'l' && v[2] == 'l' && !v[3] ? 2
                    : v[0] == 'p' && v[1] == 'r' && v[2] == 'o' && v[3] == 'b' && v[4] == 'e' && !v[5] ? 3
                    : v[0] == 'c' && v[1] == 'o' && v[2] == 'v' && v[3] == 'e' && v[4] == 'r' && !v[5] ? 4
                    : v[0] == 'n' && v[1] == 'a' && v[2] == 'm' && v[3] == 'e' && v[4] == 's' && !v[5] ? 5 : 0;
        s_test_view_on = 0;   /* (four numbers, commas between: decimals by hand, a minus on the last) */
        if (env_text("APP_TEST_VIEW", v, sizeof v)) {
            int k = 0, neg = 0, frac = -1, n = 0, bad = 0;
            for (const char *c = v;; c++) {
                if (*c == ',' || !*c) {
                    while (frac >= 0 && frac < 3)
                        n *= 10, frac++;
                    if (frac < 0)
                        n *= 1000;
                    if (k < 4)
                        s_test_view[k++] = neg ? -n : n;
                    n = 0, neg = 0, frac = -1;
                    if (!*c)
                        break;
                } else if (*c == '-' && n == 0 && frac < 0)
                    neg = 1;
                else if (*c == '.' && frac < 0)
                    frac = 0;
                else if (*c >= '0' && *c <= '9') {
                    if (frac < 3)
                        n = n * 10 + (*c - '0');
                    if (frac >= 0 && frac < 3)
                        frac++;
                } else
                    bad = 1;
            }
            s_test_view_on = !bad && k >= 3 && s_test_view[2] > 0;
            if (k < 4)
                s_test_view[3] = 0;
        }
        {   /* (amd-5) the renderer's try words the start was given in its environment (a test's or a player's) */
            static char t[sizeof s_vk_try + 2];
            s_vk_try[0] = 0, s_vk_try_long = 0;
            if (env_text("AURORA_VK_TRY", t, sizeof t)) {
                size_t k = 0;
                while (t[k] && k < sizeof s_vk_try)
                    k++;
                if (k < sizeof s_vk_try)
                    for (size_t i = 0; i <= k; i++)
                        s_vk_try[i] = t[i];
                else
                    s_vk_try_long = 1;
            }
        }
        s_test_scan_vid = s_test_scan_pid = 0;   /* (vvvv:pppp in hex; the real adapter's 057e:0337 is never taken) */
        if (env_text("APP_TEST_ADAPTER_SCAN", v, sizeof v)) {   /* (by hand: no C library this early) */
            unsigned id[2] = {0, 0};
            int k = 0, digits = 0, bad = 0;
            for (const char *c = v; *c && !bad; c++) {
                const int d = *c >= '0' && *c <= '9' ? *c - '0' : *c >= 'a' && *c <= 'f' ? *c - 'a' + 10
                            : *c >= 'A' && *c <= 'F' ? *c - 'A' + 10 : -1;
                if (*c == ':' && k == 0 && digits)
                    k = 1, digits = 0;
                else if (d < 0 || ++digits > 4)
                    bad = 1;
                else
                    id[k] = id[k] * 16 + (unsigned)d;
            }
            if (!bad && k == 1 && digits && id[0] && id[1] && !(id[0] == 0x057e && id[1] == 0x0337))
                s_test_scan_vid = id[0], s_test_scan_pid = id[1];
        }
    }
    s_latched = 1;
}
int app_start_hidden_env(void) { return latch(), s_hidden; }
int app_start_no_show_env(void) { return latch(), s_no_show; }
int app_start_test_as_player(void) { return latch(), s_as_player; }
int app_start_aurora_hidden_at_start(void) { return latch(), s_aurora_at_start; }
int app_start_test_log(void) { return latch(), s_test_log; }
int app_start_test_no_rolling_lines(void) { return latch(), s_test_no_rolling_lines; }
int app_start_test_roll_no_runup(void) { return latch(), s_test_roll_no_runup; }
int app_start_gate_off(void) { return latch(), s_start_gate_off; }
int app_start_veil_making_cap_ms(void) { return latch(), s_veil_making_cap_ms; }
int app_start_test_screen_hz(void) { return latch(), s_test_screen_hz > 0 && s_test_screen_hz < 1000 ? s_test_screen_hz : 0; }
int app_start_test_tags(void) { return latch(), s_test_tags; }
int app_start_test_view(float out[4])
{
    latch();
    for (int k = 0; k < 4; k++)
        out[k] = (float)s_test_view[k] / 1000.f;
    return s_test_view_on;
}
const char *app_start_vk_try(int *too_long)
{
    latch();
    if (too_long)
        *too_long = s_vk_try_long;
    return s_vk_try;
}
int app_start_test_adapter_scan(unsigned *vid, unsigned *pid)
{
    latch();
    *vid = s_test_scan_vid, *pid = s_test_scan_pid;
    return s_test_scan_vid != 0 && s_hidden;
}
const char *app_start_latch_words(void)
{
    latch();
    if (s_as_player)
        return "a player's start (APP_TEST_START_AS_PLAYER: the hidden switches set aside, the window hidden)";
    if (!s_hidden)
        return "a player's start (no hidden switch when the process started)";
    if (s_no_show && s_aurora_at_start)
        return "a hidden run (RECOMP_NO_SHOW and AURORA_HIDDEN_WINDOW when the process started)";
    return s_no_show ? "a hidden run (RECOMP_NO_SHOW when the process started)" : "a hidden run (AURORA_HIDDEN_WINDOW when the process started)";
}

/* The words that say what a start runs (a test's, a tool's, the menu-dev start file's). A start with none of them is a
 * player's: the menu over the demo race in a shown window (app_main.c). Any other word may come with it: files to
 * open, --frames, --mute, --log, --lobby, --aurora, --data, --title, --hfr ... */
static const char *const s_run_words[] = {
    "--disc", "--game", "--disc-default", "--disc-probe", "--race-from", "--config", "--mode-file", "--demo", "--menu",
    "--bundle", "--rows", "--trace", "--dump", "--stream", "--show", "--controllers", "--user-dir",
    0,
};
const char *app_start_run_word(int argc, char *const *argv)
{
    for (int i = 1; i < argc; i++)
        for (int k = 0; s_run_words[k]; k++)
            if (argv[i] && !strcmp(argv[i], s_run_words[k]))
                return s_run_words[k];
    return 0;
}
int app_start_is_player(int argc, char *const *argv)
{
    for (int i = 1; i < argc; i++)
        for (int k = 0; s_run_words[k]; k++)
            if (argv[i] && !strcmp(argv[i], s_run_words[k]))
                return 0;
    return 1;
}
/* Under WSL the desktop's display is WSLg's: the Windows desktop of whoever sits at the PC, where a window or a box takes
 * the focus. Only PICONET_WSLG=1 allows it; a display of the run's own (a test's Xvfb: another display number, WSLg's
 * Wayland not named) is free. The window's guard (app_window_sdl.c) and the box's (below) are this one test. */
int app_start_wsl_desktop(void)
{
#if defined(_WIN32)
    return 0;
#else
    char wsl[256], dpy[256], wl[256];
    if (!env_text("WSL_DISTRO_NAME", wsl, sizeof wsl) || !wsl[0] || env_on("PICONET_WSLG"))
        return 0;
    const int has_dpy = env_text("DISPLAY", dpy, sizeof dpy);
    return (env_text("WAYLAND_DISPLAY", wl, sizeof wl) && wl[0]) || !has_dpy || !strcmp(dpy, ":0") || !strcmp(dpy, ":0.0");
#endif
}

const char *app_start_no_box(int argc, char *const *argv)
{
    static const char hidden[] = "a hidden or headless start";
    if (app_start_hidden_env() || app_start_no_show_env())   /* (the window hidden: APP_TEST_START_AS_PLAYER's too) */
        return hidden;
    int shown = 0;
    for (int i = 1; i < argc; i++)
        if (argv[i] && !strcmp(argv[i], "--show"))
            shown = 1;
    if (!shown && !app_start_is_player(argc, argv))
        return hidden;
#if !defined(_WIN32)
    if (app_start_wsl_desktop())
        return "WSL's desktop display (PICONET_WSLG=1 allows it)";
    char v[256];
    if (!(env_text("DISPLAY", v, sizeof v) && v[0]) && !(env_text("WAYLAND_DISPLAY", v, sizeof v) && v[0]))
        return hidden;   /* (no display at all) */
#endif
    return 0;
}
int app_start_shows(int argc, char *const *argv) { return app_start_no_box(argc, argv) == 0; }

/* ---- the message box of last resort (app_start.c's too) ---- */
#if !defined(_WIN32)
/* a desktop's own helper program, found on PATH and waited for: 1 when it ran and ended (0 or 1: OK or closed) */
static int helper(const char *const *args)
{
    char path[4096], file[4352];
    if (!env_text("PATH", path, sizeof path))
        return 0;
    for (char *dir = path, *end; dir && *dir; dir = end ? end + 1 : 0) {
        end = strchr(dir, ':');
        if (end)
            *end = 0;
        const size_t k = strlen(dir), m = strlen(args[0]);
        if (!k || k + 1 + m + 1 > sizeof file)
            continue;
        memcpy(file, dir, k), file[k] = '/', memcpy(file + k + 1, args[0], m + 1);
        if (access(file, X_OK) != 0)
            continue;
        pid_t pid;
        if (posix_spawn(&pid, file, NULL, NULL, (char *const *)args, s_envp ? s_envp : environ) != 0)
            return 0;
        int st = -1;   /* (a wait that failed: not shown) */
        while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
            ;
        return WIFEXITED(st) && WEXITSTATUS(st) <= 1;
    }
    return 0;
}
#endif
static void say(const char *text);
#ifdef __ANDROID__
int __android_log_write(int prio, const char *tag, const char *text);   /* (liblog: the shell links it) */
#endif
int app_cpu_box(const char *utf8)
{
#if defined(_WIN32)
    static wchar_t text[2048], title[64];
    if (!MultiByteToWideChar(CP_UTF8, 0, utf8, -1, text, (int)(sizeof text / sizeof text[0])) ||
        !MultiByteToWideChar(CP_UTF8, 0, APP_NAME, -1, title, (int)(sizeof title / sizeof title[0])))
        return 0;
    /* (no owner: the program's window may be gone or never made; above a full-screen window: MB_TOPMOST. Never in a
     * hidden run: the callers ask app_start_shows) */
    MessageBoxW(NULL, text, title, MB_OK | MB_ICONERROR | MB_TOPMOST);
    return 1;
#else
    /* Linux: the desktop's helpers, as SDL's own box tries zenity first; never installed by us. None: standard error
     * (the log) has the words already */
    static char zt[2100];
    const size_t n = strlen(utf8);
    memcpy(zt, "--text=", 7), memcpy(zt + 7, utf8, n < sizeof zt - 8 ? n + 1 : sizeof zt - 8), zt[sizeof zt - 1] = 0;
    const char *const zenity[] = {"zenity", "--error", "--no-markup", "--title=" APP_NAME, zt, 0};
    const char *const kdialog[] = {"kdialog", "--title", APP_NAME, "--error", utf8, 0};
    const char *const xmessage[] = {"xmessage", "-title", APP_NAME, "-center", "-buttons", "OK:0", "-default", "OK", utf8, 0};
    const char *const *const tries[] = {zenity, kdialog, xmessage};
    for (int i = 0; i < 3; i++)
        if (helper(tries[i])) {
            say("piconet-native: last resort: said by ");
            say(tries[i][0]);
            say("\n");
            return 1;
        }
    say("piconet-native: last resort: no zenity, kdialog or xmessage showed it (standard error has it)\n");
    return 0;
#endif
}

/* ---- the check ---- */
static void say(const char *text)
{
#if defined(_WIN32)
    const HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    DWORD done;
    if (h && h != INVALID_HANDLE_VALUE)
        WriteFile(h, text, (DWORD)strlen(text), &done, NULL);
#else
#ifdef __ANDROID__
    __android_log_write(6 /* ANDROID_LOG_ERROR */, "piconet", text);   /* (an app's standard error goes nowhere) */
#endif
    size_t n = strlen(text);
    while (n > 0) {
        const ssize_t k = write(2, text, n);
        if (k <= 0)
            break;
        text += k, n -= (size_t)k;
    }
#endif
}

#if defined(__aarch64__)
/* the features of the arm64 floor the processor lacks ("" when none): AT_HWCAP's FP (bit 0) and ASIMD (bit 1) */
static void missing(char *out, size_t n)
{
    out[0] = 0;
    const unsigned long hw = getauxval(AT_HWCAP);
    if (!(hw & (1ul << 0)))
        strncat(out, "FP", n - 1);
    if (!(hw & (1ul << 1))) {
        if (out[0])
            strncat(out, ", ", n - strlen(out) - 1);
        strncat(out, "ASIMD", n - strlen(out) - 1);
    }
}
static const char s_no_avx2[] = APP_NAME " can't run on this device: its processor doesn't have ARMv8 floating point.";
#elif defined(__x86_64__) || defined(_M_X64)
static void cpuid(unsigned leaf, unsigned sub, unsigned r[4])
{
    __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(leaf), "c"(sub));
}

/* the features of x86-64-v3 the processor or the system lacks, as a list of names ("" when none) */
static void missing(char *out, size_t n)
{
    out[0] = 0;
    unsigned r[4], max, ext;
    cpuid(0, 0, r);
    max = r[0];
    cpuid(0x80000000u, 0, r);
    ext = r[0];
    unsigned c1 = 0, b7 = 0, ce = 0;
    if (max >= 1)
        cpuid(1, 0, r), c1 = r[2];
    if (max >= 7)
        cpuid(7, 0, r), b7 = r[1];
    if (ext >= 0x80000001u)
        cpuid(0x80000001u, 0, r), ce = r[2];
    /* AVX's registers saved by the system: OSXSAVE, then XCR0's SSE and AVX state */
    int os_avx = 0;
    if (c1 & (1u << 27)) {
        unsigned lo, hi;
        __asm__ volatile("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
        os_avx = (lo & 6u) == 6u;
    }
    static const struct { const char *name; int bit; int reg; } need[] = {
        {"SSE3", 0, 1}, {"SSSE3", 9, 1}, {"FMA", 12, 1}, {"CMPXCHG16B", 13, 1}, {"SSE4.1", 19, 1}, {"SSE4.2", 20, 1},
        {"MOVBE", 22, 1}, {"POPCNT", 23, 1}, {"AVX", 28, 1}, {"F16C", 29, 1},
        {"BMI1", 3, 7}, {"AVX2", 5, 7}, {"BMI2", 8, 7},
        {"LAHF", 0, 8}, {"LZCNT", 5, 8},
    };
    for (size_t i = 0; i < sizeof need / sizeof need[0]; i++) {
        const unsigned w = need[i].reg == 1 ? c1 : need[i].reg == 7 ? b7 : ce;
        if (!(w & (1u << need[i].bit))) {
            if (out[0])
                strncat(out, ", ", n - strlen(out) - 1);
            strncat(out, need[i].name, n - strlen(out) - 1);
        }
    }
    if (!os_avx && (c1 & (1u << 28))) {
        if (out[0])
            strncat(out, ", ", n - strlen(out) - 1);
        strncat(out, "AVX state saved by the system", n - strlen(out) - 1);
    }
}

/* The player's words (as the launcher's play buttons said it: HostCpu.NotSupported) */
static const char s_no_avx2[] = APP_NAME " can't run on this PC: its processor doesn't have AVX2.";
#else
#error "entry_cpu.c: no processor check for this target"
#endif

static int check(int argc, char *const *argv)
{
    char lacks[256];
    missing(lacks, sizeof lacks);
#if defined(__aarch64__)
    const int forced = env_on("APP_TEST_NO_ARMV8");
#else
    const int forced = env_on("APP_TEST_NO_AVX2");
#endif
    if (!lacks[0] && !forced)
        return 0;
    say("piconet-native: the processor check: ");
    say(forced ? "made to fail by " APP_CPU_TEST "=1 (a test)" : "this processor lacks ");
    if (!forced)
        say(lacks);
    say(" (the program is compiled for " APP_CPU_FLOOR "): \"");
    say(s_no_avx2);
    say("\"\n");
#if defined(__ANDROID__)
    (void)argc, (void)argv;
    return 1;   /* (no box: the app's own window is not up yet; the log line is logcat's) */
#endif
    const char *no = app_start_no_box(argc, argv);
    if (!no)
        app_cpu_box(s_no_avx2);
    else {
        say("piconet-native: no message box (");
        say(no);
        say(")\n");
    }
    return 1;
}

#if defined(_WIN32)
/* the C library's entry for a program with main (vcruntime's exe_main.cpp) */
extern unsigned long mainCRTStartup(void *);
/* the arguments as words, for app_start_shows only (ASCII is all the words need: other characters become '?') */
static int words(char **out, int most)
{
    static char text[8192];
    int n = 0;
    LPWSTR *w = CommandLineToArgvW(GetCommandLineW(), &n);
    size_t at = 0;
    int k = 0;
    for (int i = 0; w && i < n && k < most; i++) {
        out[k++] = text + at;
        for (const wchar_t *c = w[i]; *c && at + 1 < sizeof text; c++)
            text[at++] = *c < 128 ? (char)*c : '?';
        if (at < sizeof text)
            text[at++] = 0;
    }
    if (w)
        LocalFree(w);
    return k;
}
unsigned long app_cpu_entry(void *peb)
{
    latch();   /* (the hidden switches as the process was started: before anything of the program's can set them) */
    char lacks[256];
    missing(lacks, sizeof lacks);
    if (lacks[0] || env_on("APP_TEST_NO_AVX2")) {
        static char *argv[256];
        const int argc = words(argv, 256);
        if (check(argc, argv))
            ExitProcess(75);
    }
    return mainCRTStartup(peb);
}
#elif defined(__ANDROID__)
/* a shared library: no .preinit_array; the first constructor of the library instead (before SDL_main) */
__attribute__((constructor(101))) static void preinit(void)
{
    latch();
    if (check(0, NULL))
        _exit(75);
}
#else
static void preinit(int argc, char **argv, char **envp)
{
    s_envp = envp;
    latch();   /* (the hidden switches as the process was started) */
    if (check(argc, argv))
        _exit(75);
}
__attribute__((section(".preinit_array"), used)) static void (*const s_preinit)(int, char **, char **) = preinit;
#endif
