/* app_start.c: a player's start around the game: where its output goes, the log's first line, the message of last
 * resort (handbook/app.md "The start").
 *
 *   The output   a start that was given somewhere to write (a console, a file or a pipe on standard error: a test's
 *                redirect, the start file's last-run.txt, --fzgx-log) keeps it. One that was given nothing (a
 *                double-click: the program is a Windows GUI program, so no console opens) or only the null device
 *                writes its own log, APP_PATH_LOGS/piconet.log, with the 19 before it kept beside it (app_launch.c,
 *                the core's LogFileToWrite: the same rotation as --fzgx-log). Started from a console window with
 *                nothing redirected, the output goes to that console (Windows: AttachConsole). With no folders (a
 *                hidden test without PICONET_DOCUMENTS / PICONET_LOCALAPPDATA) there is no log.
 *   First line   every log's first line names the build (app_version.h app_build_line), and so does --version.
 *   Last resort  a start that cannot go on (main's refusals, app_fail's 46 stops) or a crash (app_crash.c) tells the
 *                player in one short message what happened and where the log is, once a run: a message box when a
 *                window would be shown (app_start_shows), never in a hidden or headless run nor on WSL's desktop
 *                display; there it is only the log's line. The box: Windows MessageBoxW; Linux SDL's simple message
 *                box once aurora-present (which carries SDL) is loaded, in a process of its own (app_start_box),
 *                before it the desktop's zenity, kdialog or xmessage (entry_cpu.c), else the log alone.
 *
 * Launcher.Core LastResort.cs and Files/LogFiles.cs are the reference (one notice a run, the log by its place).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN 1
#include <windows.h>
#include <io.h>
#else
#include <dlfcn.h>
#include <errno.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "entry_cpu.h"
#include "app_launch.h"
#include "app_paths.h"
#include "app_start.h"
#include "app_version.h"

static const char *s_no_box = "a start not begun";   /* why no box may be shown (app_start_no_box; NULL: one may) */
static const char *s_why;         /* what the start could not do, in the player's words (app_start_why) */
static int s_said;                /* the last resort said (app_last_resort_claim) */

/* Where standard error goes: 0 nothing (no handle: a GUI program started without one), 1 somewhere that is read (a
 * console, a file, a pipe), 2 the null device */
static int error_goes(void)
{
#if defined(_WIN32)
    const HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    if (!h || h == INVALID_HANDLE_VALUE)
        return 0;
    const DWORD t = GetFileType(h);
    if (t == FILE_TYPE_DISK || t == FILE_TYPE_PIPE)
        return 1;
    DWORD mode;
    if (t == FILE_TYPE_CHAR)
        return GetConsoleMode(h, &mode) ? 1 : 2;
    return 0;
#else
    struct stat st;
    if (fstat(2, &st) != 0)
        return 0;
    if (isatty(2) || S_ISREG(st.st_mode) || S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode))
        return 1;
    return S_ISCHR(st.st_mode) ? 2 : 0;
#endif
}

#if defined(_WIN32)
/* the console of the program that started this one (a command prompt), when standard error has no handle */
static int to_parent_console(void)
{
    if (!AttachConsole(ATTACH_PARENT_PROCESS))
        return 0;
    if (!freopen("CONOUT$", "w", stdout) || !freopen("CONOUT$", "w", stderr))
        return 0;
    setvbuf(stderr, NULL, _IONBF, 0);
    return 1;
}
#endif

static void box_child(int argc, char **argv);
int app_start_begin(int argc, char **argv)
{
    box_child(argc, argv);
    s_no_box = app_start_no_box(argc, (char *const *)argv);
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--version")) {
#if defined(_WIN32)
            HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
            if (!h || h == INVALID_HANDLE_VALUE)
                to_parent_console();
#endif
            printf("%s\ncommit %s\n", app_build_line(), app_build_commit());
            fflush(stdout);
            return 1;
        }
    if (error_goes() == 1)
        fprintf(stderr, "%s\n", app_build_line());
    return 0;
}

void app_start_output(void)
{
    if (*app_launch_log_file())
        return;   /* (--fzgx-log's file) */
    const int to = error_goes();
    if (to == 1)
        return;
#if defined(_WIN32)
    if (to == 0 && to_parent_console()) {
        fprintf(stderr, "%s\n", app_build_line());
        return;
    }
#endif
    char file[1100];
    if (app_paths_layout() == APP_LAYOUT_NONE || app_path_file(APP_PATH_LOGS, "piconet.log", 1, file, sizeof file) != 0)
        return;
    if (app_launch_output_to(file) == 0)
        fprintf(stderr, "piconet-native: the output is this log (a start with nowhere else to write it)\n");
}

void app_start_why(const char *player_words) { s_why = player_words; }

int app_last_resort_claim(void) { return __atomic_exchange_n(&s_said, 1, __ATOMIC_SEQ_CST) == 0; }
int app_last_resort_said(void) { return __atomic_load_n(&s_said, __ATOMIC_RELAXED); }

const char *app_last_resort_words(const char *what, char *line, size_t n, char *text, size_t m)
{
    if (!what)
        what = s_why ? s_why : APP_NAME " stopped because of an error.";
    const char *log = app_launch_log_file();
    if (*log)
        snprintf(text, m, "%s\n\nThe log is %s", what, log);
    else
        snprintf(text, m, "%s", what);
    if (s_no_box)
        snprintf(line, n, "piconet-native: last resort: \"%s\" (no message box: %s)\n", what, s_no_box);
    else
        snprintf(line, n, "piconet-native: last resort: \"%s\" (said in a message box)\n", what);
    return s_no_box;
}

#if !defined(_WIN32)
/* Linux: SDL's box in a process of its own. SDL's box wants SDL's main thread (Aurora's present thread, which pumps
 * SDL's events on the same X connection): called from another thread of this process it races that pump (a shown
 * crash run ended "malloc(): unsorted double linked list corrupted", 2026-11-17). So the program starts itself again
 * with --last-resort-box LIBRARY TEXT (box_child): a fresh process with no other thread, which loads
 * aurora-present (SDL is in it), shows the box (no SDL_Init needed) and ends; this process waits for it. posix_spawn
 * takes no lock of this process's (a vfork-style child that only executes). Before Aurora is loaded: the helpers. */
extern const char *app_sound_library;   /* the library that carries SDL3 (app_main.c, from --aurora) */
static char s_self[4096], s_box_lib[4096];
#endif
void app_start_box_bind(void)
{
#if !defined(_WIN32)
    if (s_box_lib[0] || s_no_box || !app_sound_library || strlen(app_sound_library) >= sizeof s_box_lib)
        return;
    void *lib = dlopen(app_sound_library, RTLD_NOW | RTLD_LOCAL | RTLD_NOLOAD);   /* (only once Aurora is loaded) */
    const ssize_t k = readlink("/proc/self/exe", s_self, sizeof s_self - 1);
    if (!lib || k <= 0 || !dlsym(lib, "SDL_ShowSimpleMessageBox"))
        return;
    s_self[k] = 0;
    strcpy(s_box_lib, app_sound_library);
#endif
}

int app_start_box(const char *text)
{
#if !defined(_WIN32)
    if (s_box_lib[0]) {
        char *const argv[] = {s_self, (char *)"--last-resort-box", s_box_lib, (char *)text, NULL};
        pid_t pid;
        int st = -1;   /* (a wait that failed: not shown) */
        extern char **environ;
        if (posix_spawn(&pid, s_self, NULL, NULL, argv, environ) == 0) {
            while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
                ;
            if (WIFEXITED(st) && WEXITSTATUS(st) == 0) {
                static const char said[] = "piconet-native: last resort: said in SDL's message box (a process of its own)\n";
                (void)!write(2, said, sizeof said - 1);
                return 1;
            }
        }
    }
#endif
    return app_cpu_box(text);
}

/* Linux: a start that is the box's own process (above) shows it and ends here */
static void box_child(int argc, char **argv)
{
#if !defined(_WIN32)
    if (argc != 4 || strcmp(argv[1], "--last-resort-box"))
        return;
    void *lib = dlopen(argv[2], RTLD_NOW | RTLD_LOCAL);
    bool (*box)(uint32_t flags, const char *title, const char *message, void *window) = NULL;
    if (lib)
        *(void **)&box = dlsym(lib, "SDL_ShowSimpleMessageBox");
    /* (SDL_MESSAGEBOX_ERROR, no parent window; SDL's X11 box tries zenity first, then draws its own) */
    _exit(box && box(0x10u, APP_NAME, argv[3], NULL) ? 0 : 1);
#else
    (void)argc, (void)argv;
#endif
}

void app_last_resort(const char *what)
{
    if (!app_last_resort_claim())
        return;
    char line[1800], text[1600];
    const int no_box = app_last_resort_words(what, line, sizeof line, text, sizeof text) != NULL;
    fputs(line, stderr);
    fflush(stderr);
    if (!no_box) {
        app_start_box_bind();
        app_start_box(text);
    }
}
