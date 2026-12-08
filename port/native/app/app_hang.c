/* app_hang.c: a hang of the game's thread, and a close that always closes (handbook/app.md "The start"; README "A hang:
 * its dump, and the close that always closes").
 *
 * The window answers on a thread of its own (Windows: app_window.c window_thread; Linux: the window manager's close
 * comes to the program's own X connection) and the game's thread takes its messages once a frame (app_window_pump, also
 * in its waits for Aurora). So a game thread that deadlocks leaves a window Windows still counts as answering: never
 * "Not responding", never Windows' own offer to end it, and the close, handed to the game's thread, is never taken (the
 * owner, 2026-11-20: a replay's deadlock in Mtx_lock under fzgx::net::FrontStart, the program closed only by its PID).
 * What browsers and games do (Chromium's hang watcher, Firefox's hang monitor, a game's watchdog): a thread of their own
 * notices, writes a dump, and a close the program cannot take ends the process at once.
 *
 *   The hang     5 s without a pump (no frame) while nothing explains it: one dump of every thread (app_crash.h
 *                app_crash_hang_dump, Windows: data\Logs\piconet-hang DATE.dmp and its line "hang: the dump is ..."; Linux
 *                the line alone: a core file is the system's business). Not a hang: before the first pump; a crash being
 *                reported or the last resort's box (app_crash_crashed, app_last_resort_said: their own end); the
 *                program's end (its own bound, below); work that names itself (app_watch_doing). The waits that last
 *                pump or run frames: the game's loads (frames that show nothing), the first start's disc screen
 *                (app_setup.c pumps), the graphics' preparation (Aurora's compile threads), Aurora's waits
 *                (gfx_config.pump), the system's file dialogs (SDL's own thread). The pumps back: "hang: the game's
 *                thread runs again after N ms without a frame", the writer made ahead again, the oldest hang dumps
 *                removed (five kept).
 *   The close    a close (Windows WM_CLOSE: Alt+F4, the title bar's X, the taskbar's Close; Linux WM_DELETE_WINDOW)
 *                starts a clock on the window's thread (Windows: its timer, every 250 ms; Linux: the watch's look at the
 *                X connection, below). Not taken by the game's thread in 2 s, or asked during a hang: the hang's dump if
 *                none was written for it (5 s at most), the line "hang: the program ends now: WHY", and the process ends
 *                at once (TerminateProcess, as a crash's end; Linux _exit). Exit code 0: the player asked for the end,
 *                and nothing is shown (no box, no words; run.cmd's error pause is for a nonzero code). A close the game
 *                takes is as before: Windowed's place saved, the clean end.
 *   The end      the clean end (app_main.c's "the program ends", app_hang_ending: the sound faded, the drawing stopped,
 *                exit's handlers) gets 5 s with no sign of life (no pump: its waits for Aurora pump, and a software
 *                renderer's end waits for its drawing for longer: lavapipe's healthy close took 7.5 s, so Linux gives
 *                10 s), 30 s in all;
 *                then the dump if none, the line, the same end. A close taken whose end has
 *                not begun 15 s later (a card write's hold is 10 s at most: app_original.c), or a hang after the close
 *                was taken: the same. After exit's handlers there is nothing left to bound: the last of them ends the
 *                process at once (app_launch.h app_exit: TerminateProcess, _exit; until native/r070-fix-a the DLLs'
 *                detach after them, ExitProcess's, was not bounded, as this thread was gone by then).
 *
 * Who watches: Windows app_watch.c's thread (every 200 ms) calls app_hang_watch; Linux a thread of its own made with the
 * window (app_hang_linux_start), which also reads the X connection's waiting bytes without taking them (recv MSG_PEEK:
 * no Xlib call off the game's thread): a WM_DELETE_WINDOW for the window there is a close asked. Lines go out by the
 * system's own write (the hung thread may hold a stream's lock).
 *
 * Test (logged): APP_TEST_HANG=FRAME[,MS], Ns[,MS] or end[,MS]: at frame FRAME, N seconds after the first frame, or at
 * the start of the program's clean end, the game's thread deadlocks on a lock it already holds (for good), or with MS
 * waits MS ms instead (a hang that ends).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN 1
#include <windows.h>
#else
#include <pthread.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#endif

#include "app_crash.h"
#include "app_hang.h"
#include "app_driver.h"
#include "app_start.h"
#include "sim_os.h"

uint64_t app_frame_number(void);   /* app_main.c */
extern int app_window_closed;      /* app_window.c: the close taken (or EXIT chosen) */

#define HANG_MS 5000          /* no frame for this long: a hang */
#define CLOSE_MS 2000         /* a close not taken for this long: the end at once */
#if defined(_WIN32)
#define END_MS 5000           /* the clean end, at most, without a pump */
#else
#define END_MS 10000          /* (Linux: lavapipe's healthy end, Aurora's stop behind its compiles, took 7.5 s unpumped) */
#endif
#define END_MAX_MS 30000      /* the clean end, at most */
#define CLOSED_MS 15000       /* a close taken whose end has not begun */
#define DUMP_WAIT_MS 5000     /* an end's wait for its hang dump */

static volatile int64_t s_pump;        /* the last pump (ms; 0 none yet) */
static volatile int64_t s_pump_first;  /* the first */
static volatile uint64_t s_pump_frame; /* the frame at it */
static volatile int64_t s_close_at;    /* the first close asked (0 none) */
static volatile int64_t s_closed_seen; /* when the watch first saw the close taken */
static volatile int64_t s_end_at;      /* the clean end's start (0 not begun) */
static volatile int64_t s_hang;        /* the hang now: the pump it follows (0 none) */
static volatile int64_t s_back;        /* the first pump after it (0 none yet) */
static volatile uint64_t s_back_frame;
static volatile int s_ending;          /* an end forced (once) */
static volatile int64_t s_dump_id;     /* the stall whose dump was asked last (its pump; 0 none since) */
static int s_over_pending;             /* a stall over whose dump's writer is not made again yet (the watch's) */
static int64_t s_watch_last;           /* the watch's last look */
static long long s_test_wait_ms;       /* APP_TEST_HANG's MS (0: for good) */

static int64_t now_ms(void)
{
#if defined(_WIN32)
    return (int64_t)GetTickCount64();
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
#endif
}

/* a line by the system's own write, in one piece */
static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    char line[1200];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line - 1, fmt, ap);
    va_end(ap);
    n = n < 0 ? 0 : n > (int)sizeof line - 2 ? (int)sizeof line - 2 : n;
    line[n++] = '\n';
#if defined(_WIN32)
    DWORD w;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), line, (DWORD)n, &w, NULL);
#else
    (void)!write(2, line, (size_t)n);
#endif
}

void app_hang_pumped(void)
{
    const int64_t now = now_ms();
    __atomic_store_n(&s_pump_frame, app_frame_number(), __ATOMIC_RELAXED);
    if (!s_pump_first)
        __atomic_store_n(&s_pump_first, now, __ATOMIC_RELEASE);
    if (__atomic_load_n(&s_hang, __ATOMIC_RELAXED) && !__atomic_load_n(&s_back, __ATOMIC_RELAXED))
        __atomic_store_n(&s_back_frame, app_frame_number(), __ATOMIC_RELAXED), __atomic_store_n(&s_back, now, __ATOMIC_RELEASE);
    __atomic_store_n(&s_pump, now, __ATOMIC_RELEASE);
}

static void test_hang_now(const char *where);
static int s_test_at_end;   /* APP_TEST_HANG=end */
void app_hang_ending(void)
{
    int64_t zero = 0;
    __atomic_compare_exchange_n(&s_end_at, &zero, now_ms(), 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    if (s_test_at_end)
        s_test_at_end = 0, test_hang_now("at the program's end");
}

/* the hang's dump for the hang ID (the pump it follows), WHY in its words; waited for WAIT_MS at most */
static int dump_ask(uint64_t id, const char *why, unsigned wait_ms)
{
    char words[400];
    snprintf(words, sizeof words, "Piconet hang: the game's thread has run no frame for %lld ms (frame %llu)%s%s",
             (long long)(now_ms() - (int64_t)id), (unsigned long long)__atomic_load_n(&s_pump_frame, __ATOMIC_RELAXED),
             why ? "; " : "", why ? why : "");
    __atomic_store_n(&s_dump_id, (int64_t)id, __ATOMIC_RELEASE);
    return app_crash_hang_dump(id, words, wait_ms);
}

/* the end at once: the hang's dump if none was written for it, the line, the process ended */
static void force_end(const char *why)
{
    if (__atomic_exchange_n(&s_ending, 1, __ATOMIC_SEQ_CST)) {
        for (;;)   /* (another thread ends it) */
#if defined(_WIN32)
            Sleep(1000);
#else
            sleep(1);
#endif
    }
    const int64_t now = now_ms(), pump = __atomic_load_n(&s_pump, __ATOMIC_ACQUIRE);
    const int64_t hang = __atomic_load_n(&s_hang, __ATOMIC_ACQUIRE);
    const uint64_t frame = __atomic_load_n(&s_pump_frame, __ATOMIC_RELAXED);
    const int dumped = app_crash_crashed() ? -1 : dump_ask((uint64_t)(hang ? hang : pump), why, DUMP_WAIT_MS);
    say("hang: the program ends now: %s; %lld ms since the game's last frame (frame %llu)%s%s", why, (long long)(now - pump),
        (unsigned long long)frame, dumped == 1 ? "; its dump: " : dumped == -2 ? "; its dump was not written in time" : "",
        dumped == 1 ? app_crash_hang_path() : "");
    sim_os_exit(0);
}

int app_hang_close_asked(void)
{
    int64_t zero = 0;
    return __atomic_compare_exchange_n(&s_close_at, &zero, now_ms(), 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

/* nothing of ours to judge: a crash or the last resort (their own end), or no frame yet */
static int not_ours(void) { return app_crash_crashed() || app_last_resort_said() || !__atomic_load_n(&s_pump, __ATOMIC_ACQUIRE); }

int app_hang_close_tick(void)
{
    int64_t at = __atomic_load_n(&s_close_at, __ATOMIC_ACQUIRE);
    const int64_t first = __atomic_load_n(&s_pump_first, __ATOMIC_ACQUIRE);
    if (at && first > at)
        at = first;   /* (asked before the first pump, at the start: its 2 s from the game's first take) */
    if (!at || __atomic_load_n((volatile int *)&app_window_closed, __ATOMIC_ACQUIRE))
        return 0;   /* (taken: the end's own bound from here) */
    if (not_ours())
        return 1;
    if (__atomic_load_n(&s_hang, __ATOMIC_ACQUIRE))
        force_end("a close while the game's thread hangs");
    const int64_t now = now_ms(), pump = __atomic_load_n(&s_pump, __ATOMIC_ACQUIRE);
    if (now - pump >= 1000 && now - at < CLOSE_MS)   /* (a close while the game stalls: its dump begun now, so the end
                                                      * at 2 s need not wait for it) */
        dump_ask((uint64_t)pump, "a close asked", 0);
    if (now - at >= CLOSE_MS)
        force_end("the close was not taken in 2 s");
    return 1;
}

void app_hang_watch(const char *doing)
{
    const int64_t now = now_ms(), pump = __atomic_load_n(&s_pump, __ATOMIC_ACQUIRE);
    const int64_t gap = s_watch_last ? now - s_watch_last : 0;
    s_watch_last = now;
    app_driver_alive((unsigned long long)__atomic_load_n(&s_pump_frame, __ATOMIC_RELAXED), (long long)now);   /* (its driver told the presents: app_driver.h) */
    if (!pump)
        return;
    if (gap > 2000)   /* (the watch itself woke late: the PC slept, the clock jumped; nothing is judged this time) */
        return;
    const int64_t hang = s_hang;
    if (hang && pump != hang) {
        const int64_t back = __atomic_load_n(&s_back, __ATOMIC_ACQUIRE);
        say("hang: the game's thread runs again after %lld ms without a frame (to frame %llu)", (long long)((back ? back : pump) - hang),
            (unsigned long long)(back ? __atomic_load_n(&s_back_frame, __ATOMIC_RELAXED) : __atomic_load_n(&s_pump_frame, __ATOMIC_RELAXED)));
        __atomic_store_n(&s_hang, 0, __ATOMIC_RELEASE);
        __atomic_store_n(&s_back, 0, __ATOMIC_RELEASE);
    }
    const int64_t dumped = __atomic_load_n(&s_dump_id, __ATOMIC_ACQUIRE);
    if (dumped && pump != dumped)   /* (a stall whose dump was asked is over: the writer made again) */
        __atomic_store_n(&s_dump_id, 0, __ATOMIC_RELEASE), s_over_pending = 1;
    if (s_over_pending && !s_hang && app_crash_hang_over())
        s_over_pending = 0;
    if (not_ours())
        return;
    const int closed = __atomic_load_n((volatile int *)&app_window_closed, __ATOMIC_ACQUIRE) != 0;
    if (closed && !s_closed_seen)
        s_closed_seen = now;
    const int64_t end = __atomic_load_n(&s_end_at, __ATOMIC_ACQUIRE);
    if (!s_hang && !end && !doing && now - pump >= HANG_MS) {
        __atomic_store_n(&s_hang, pump, __ATOMIC_RELEASE);
        const uint64_t frame = __atomic_load_n(&s_pump_frame, __ATOMIC_RELAXED);
        app_driver_hang((long long)(now - pump));   /* (its driver told, when one is attached: app_driver.h) */
        if (dump_ask((uint64_t)pump, NULL, 0) == -1)   /* (written on its own thread, its line from there) */
            say("hang: the game's thread has run no frame for %lld ms (frame %llu); no dump (%s)", (long long)(now - pump),
                (unsigned long long)frame,
#if defined(_WIN32)
                "no Logs folder"
#else
                "Linux: a core file is the system's business"
#endif
            );
    }
    app_hang_close_tick();   /* (the window's thread's own clock does it too: whichever comes first) */
    if (closed && !end && s_hang)
        force_end("the game's thread hangs after the close was taken");
    if (closed && !end && now - s_closed_seen >= CLOSED_MS)
        force_end("the end has not begun 15 s after the close was taken");
    /* the end: 5 s with no sign of life (no pump since the end began or since its last wait for Aurora pumped: a
     * software renderer's end waits for its drawing, pumping, for longer), or 30 s in all */
    if (end && now - (pump > end ? pump : end) >= END_MS)
        force_end(END_MS == 5000 ? "the program's end has not moved for 5 s" : "the program's end has not moved for 10 s");
    if (end && now - end >= END_MAX_MS)
        force_end("the program's end took over 30 s");
}

/* ---- Linux: the watch's own thread, and the close read off the X connection without taking it ---- */
#if !defined(_WIN32)
static int s_x_fd = -1;
static unsigned long s_x_win, s_x_delete;
static uint32_t u32(const unsigned char *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
/* the bytes waiting on the program's own X connection, peeked: X's events are 32 bytes each (the client's byte order:
 * this PC's, little-endian); a ClientMessage (33, +128 when sent by another client) of format 32 for the window whose
 * first word is WM_DELETE_WINDOW is the window manager's close. A reply (1) or a generic event (35) has a length of its
 * own: the look stops there */
static void x_peek(void)
{
    unsigned char b[32 * 32];
    const ssize_t n = recv(s_x_fd, b, sizeof b, MSG_PEEK | MSG_DONTWAIT);
    for (ssize_t at = 0; at + 32 <= n; at += 32) {
        const unsigned type = b[at] & 0x7Fu;
        if (type == 1 || type == 35)
            break;
        if (type == 33 && b[at + 1] == 32 && u32(b + at + 4) == (uint32_t)s_x_win && u32(b + at + 12) == (uint32_t)s_x_delete) {
            app_hang_close_asked();
            break;
        }
    }
}
static void *linux_watch(void *unused)
{
    (void)unused;
    for (;;) {
        const struct timespec d = {0, 200 * 1000000L};
        nanosleep(&d, NULL);
        if (s_x_fd >= 0)
            x_peek();
        app_hang_watch(NULL);
    }
    return NULL;
}
void app_hang_linux_start(int x_fd, unsigned long window, unsigned long wm_delete)
{
    static int started;
    if (started++)
        return;
    const char *off = getenv("APP_WATCH");
    if (off && off[0] == '0')
        return;
    s_x_fd = x_fd, s_x_win = window, s_x_delete = wm_delete;
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);   /* (the default stack: the program's thread-local
                                                                   * data is larger than a small one, EINVAL) */
    const int err = pthread_create(&t, &a, linux_watch, NULL);
    if (err)
        say("hang: no watch (its thread could not be made: error %d)", err);
    pthread_attr_destroy(&a);
}
#endif

/* ---- the test: APP_TEST_HANG ---- */
#if defined(_WIN32)
static SRWLOCK s_test_lock = SRWLOCK_INIT;
#else
static pthread_mutex_t s_test_lock;
#endif
__attribute__((noinline)) static void test_hang_deadlock(void)
{
#if defined(_WIN32)
    AcquireSRWLockExclusive(&s_test_lock);
    AcquireSRWLockExclusive(&s_test_lock);   /* (an SRW lock is not recursive: this thread waits for itself, for good) */
#else
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_NORMAL);
    pthread_mutex_init(&s_test_lock, &a);
    pthread_mutex_lock(&s_test_lock);
    pthread_mutex_lock(&s_test_lock);   /* (a normal mutex: the second lock waits for good) */
#endif
}

static void test_hang_now(const char *where)
{
    say("hang: APP_TEST_HANG: the game's thread hangs now, %s, frame %llu (a test)", where, (unsigned long long)app_frame_number());
    if (s_test_wait_ms) {
#if defined(_WIN32)
        Sleep((DWORD)s_test_wait_ms);
#else
        const struct timespec d = {(time_t)(s_test_wait_ms / 1000), (long)(s_test_wait_ms % 1000) * 1000000L};
        nanosleep(&d, NULL);
#endif
        say("hang: APP_TEST_HANG: the test's wait of %lld ms is over", s_test_wait_ms);
        return;
    }
    test_hang_deadlock();
}

void app_hang_frame(uint64_t frame)
{
    static int looked;
    static long long at_frame = -1, at_s = -1;
    static int64_t t0;
    if (!looked) {
        looked = 1;
        t0 = now_ms();
        const char *t = getenv("APP_TEST_HANG");
        if (t && *t) {
            char *e;
            long long v = 1;
            int end = 0;
            if (!strncmp(t, "end", 3))
                end = 1, e = (char *)t + 3;
            else {
                v = strtoll(t, &e, 10);
                if (*e == 's')
                    at_s = v, e++;
                else
                    at_frame = v;
            }
            if (*e == ',')
                s_test_wait_ms = strtoll(e + 1, &e, 10);
            if (v <= 0 || *e || s_test_wait_ms < 0) {
                say("hang: APP_TEST_HANG=%s: not FRAME[,MS], Ns[,MS] or end[,MS]: no hang", t);
                at_frame = at_s = -1, s_test_wait_ms = 0;
            } else {
                s_test_at_end = end;
                say("hang: APP_TEST_HANG=%s: the game's thread hangs on purpose %s (a test), %s", t,
                    end ? "at the program's end" : at_s >= 0 ? "seconds after the first frame" : "at its frame",
                    s_test_wait_ms ? "for the given milliseconds" : "for good");
            }
        }
    }
    if (!((at_frame >= 0 && frame >= (uint64_t)at_frame) || (at_s >= 0 && now_ms() - t0 >= at_s * 1000)))
        return;
    at_frame = at_s = -1;
    test_hang_now("in its frame");
}
