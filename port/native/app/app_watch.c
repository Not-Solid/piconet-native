/* app_watch.c: the window's watchdog (Windows). A thread of its own notices when the window's thread (the game's: it
 * made the window, app_window.c) has not taken its messages for more than a second, the time after which Windows' own
 * rule (5 s) fades the window white and says "Not responding". It then writes into the log what that thread was doing:
 * its stack, named from the program's .pdb beside it (dbghelp), the frame it was in and the marker it last set
 * (app_watch_doing). A player's "Not responding" report then carries its cause.
 *
 *   app_watch_start(hwnd)   from app_window_open, on the window's thread: the thread watched is the caller
 *   app_watch_pumped()      each time the window's messages are taken (app_window_pump); the first one arms it
 *   app_watch_doing(what)   a literal naming the long work the thread is in now (NULL: none), for the report
 *
 * The watch costs a wake-up every 200 ms and one 64-bit store a pump. A stall is reported at 1 s and, still going, once
 * more at 5 s (its stack again), and its end with its length. Windows' own view is read too: IsHungAppWindow true while
 * the pump ran less than a second ago is said on its own line (the window counted as not answering although its
 * messages are taken). The longest time between two pumps is said at the program's end.
 *
 * The stack: the thread is suspended for as long as its registers and the top of its stack are copied (no lock taken
 * while it is held: only GetThreadContext, VirtualQuery and a copy), resumed, and the copy read afterwards: the
 * instruction pointer first, then the stack's words that are return addresses (a call instruction just before them in
 * a module's code). The game's tree units have no unwind tables (app_os.c app_stack_words), so the words are read, not
 * unwound: stale return addresses can come between the live ones. APP_WATCH=0 turns the watch off; APP_WATCH_MS=N
 * reports at N ms instead of 1000 (a test). Each wake-up also runs app_hang.c's watch: at 5 s without a frame a dump of
 * every thread, and the bounds that end the process when a close is not taken or the end takes too long.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_rt.h"
#include "app_hang.h"

#if defined(_WIN32)
#include <windows.h>
#include <dbghelp.h>
#include "app_launch.h"   /* app_at_end */

uint64_t app_frame_number(void);   /* app_main.c */

static HWND s_hwnd;
static HANDLE s_thread;                       /* the window's thread, for its stack */
static volatile LONG64 s_pumped;              /* GetTickCount64 at the last pump (0: not armed yet) */
static volatile LONG64 s_pumped_frame;        /* the program's frame at that pump */
static const char *volatile s_doing;          /* app_watch_doing */
static LONG64 s_longest, s_longest_frame;     /* the longest time between two pumps, and the frame it ended at */
static volatile LONG64 s_stall;               /* the last time between two pumps of the report's length or more */
static int s_report_ms = 1000;
static DWORD s_thread_id;   /* the thread that made the window (app_watch_start's caller) */
static DWORD s_pump_thread;  /* the thread of the last pump */

void app_watch_pumped(void)
{
    const LONG64 now = (LONG64)GetTickCount64();
    const LONG64 was = s_pumped;
    if (was && now - was > s_longest)   /* (the main thread's own view: exact, not the watch's 200 ms steps) */
        s_longest = now - was, s_longest_frame = (LONG64)app_frame_number();
    if (was && now - was >= s_report_ms)
        s_stall = now - was;
    s_pumped_frame = (LONG64)app_frame_number();
    s_pumped = now;
    s_pump_thread = GetCurrentThreadId();
}

void app_watch_doing(const char *what) { s_doing = what; }

/* ---- the stack: copied while the thread is held, read after ---- */
#define STACK_COPY (48 * 1024)
#define MOST_FRAMES 40
typedef struct {
    uint64_t rip, rsp;
    uint64_t words[STACK_COPY / 8];
    size_t n;
} stack_copy;
static stack_copy s_copy;

static int take_stack(stack_copy *c)
{
    c->n = 0;
    if (SuspendThread(s_thread) == (DWORD)-1)
        return 0;
    CONTEXT x;
    memset(&x, 0, sizeof x);
    x.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    int ok = GetThreadContext(s_thread, &x) != 0;
    if (ok) {
        c->rip = x.Rip, c->rsp = x.Rsp;
        MEMORY_BASIC_INFORMATION m;
        if (VirtualQuery((const void *)(uintptr_t)x.Rsp, &m, sizeof m) == sizeof m && m.State == MEM_COMMIT) {
            const uint64_t end = (uint64_t)(uintptr_t)m.BaseAddress + m.RegionSize;
            uint64_t bytes = end > x.Rsp ? end - x.Rsp : 0;
            if (bytes > STACK_COPY)
                bytes = STACK_COPY;
            memcpy(c->words, (const void *)(uintptr_t)x.Rsp, (size_t)bytes & ~(size_t)7);
            c->n = (size_t)bytes / 8;
        }
    }
    ResumeThread(s_thread);
    return ok;
}

/* dbghelp (linked: the build's winabi converts direct calls only, never a call through GetProcAddress's pointer), set
 * up at the first report: the program's .pdb (and Aurora's) from the program's folder */
static struct {
    int tried, ok;
} D;

static void sym_open(void)
{
    if (D.tried)
        return;
    D.tried = 1;
    char dir[MAX_PATH];
    const DWORD n = GetModuleFileNameA(NULL, dir, sizeof dir);
    if (n == 0 || n >= sizeof dir)
        return;
    for (char *p = dir + n; p > dir; p--)
        if (p[-1] == '\\' || p[-1] == '/') {
            *p = 0;
            break;
        }
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
    D.ok = SymInitialize(GetCurrentProcess(), dir, TRUE) != 0;
}

/* a return address: in a module's executable pages, a call instruction just before it */
static int is_code(uint64_t a)
{
    MEMORY_BASIC_INFORMATION m;
    if (a < 0x10000 || VirtualQuery((const void *)(uintptr_t)a, &m, sizeof m) != sizeof m || m.State != MEM_COMMIT ||
        m.Type != MEM_IMAGE)
        return 0;
    return (m.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
}
static int after_call(uint64_t a)
{
    if (!is_code(a) || !is_code(a - 7))
        return 0;
    const uint8_t *p = (const uint8_t *)(uintptr_t)a;
    if (p[-5] == 0xE8)                                       /* call rel32 */
        return 1;
    if (p[-2] == 0xFF && (p[-1] & 0x38) == 0x10)             /* call r/m (register) */
        return 1;
    if (p[-3] == 0xFF && (p[-2] & 0x38) == 0x10)             /* call [r+disp8] */
        return 1;
    if (p[-6] == 0xFF && (p[-5] & 0x38) == 0x10)             /* call [rip+disp32], [r+disp32] */
        return 1;
    if (p[-7] == 0xFF && (p[-6] & 0x38) == 0x10)             /* (with a SIB byte) */
        return 1;
    return 0;
}

static void say_address(int i, uint64_t a)
{
    char name[MAX_PATH] = "?";
    HMODULE mod = NULL;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)(uintptr_t)a, &mod) && mod) {
        char path[MAX_PATH];
        const DWORD n = GetModuleFileNameA(mod, path, sizeof path);
        if (n && n < sizeof path) {
            const char *b = path + n;
            while (b > path && b[-1] != '\\' && b[-1] != '/')
                b--;
            snprintf(name, sizeof name, "%s", b);
        }
    }
    char line[640];
    int k = snprintf(line, sizeof line, "  #%-2d 0x%010llX %s", i, (unsigned long long)a, name);
    if (D.ok) {
        union {
            SYMBOL_INFO s;
            char b[sizeof(SYMBOL_INFO) + 256];
        } u;
        memset(&u, 0, sizeof u);
        u.s.SizeOfStruct = sizeof(SYMBOL_INFO);
        u.s.MaxNameLen = 255;
        DWORD64 off = 0;
        if (SymFromAddr(GetCurrentProcess(), a, &off, &u.s) && k > 0 && k < (int)sizeof line)
            k += snprintf(line + k, sizeof line - (size_t)k, "!%s+0x%llX", u.s.Name, (unsigned long long)off);
        IMAGEHLP_LINE64 l;
        memset(&l, 0, sizeof l);
        l.SizeOfStruct = sizeof l;
        DWORD lo = 0;
        if (SymGetLineFromAddr64(GetCurrentProcess(), a, &lo, &l) && l.FileName && k > 0 && k < (int)sizeof line) {
            const char *f = l.FileName + strlen(l.FileName);
            while (f > l.FileName && f[-1] != '\\' && f[-1] != '/')
                f--;
            snprintf(line + k, sizeof line - (size_t)k, " (%s:%lu)", f, (unsigned long)l.LineNumber);
        }
    }
    app_say("%s", line);
}


static void report(const char *what, LONG64 since_ms)
{
    const char *doing = s_doing;
    const DWORD owner = GetWindowThreadProcessId(s_hwnd, NULL);
    if (owner != s_thread_id || s_pump_thread != s_thread_id)
        app_say("window: the window's thread is %lu, the pump's %lu, the one that made it %lu", owner, s_pump_thread,
                s_thread_id);
    app_say("window: %s: the window's thread has not taken its messages for %lld ms (frame %llu at its last pump, "
            "frame %llu now)%s%s", what, (long long)since_ms, (unsigned long long)s_pumped_frame,
            (unsigned long long)app_frame_number(), doing ? "; in: " : "", doing ? doing : "");
    if (!take_stack(&s_copy)) {
        app_say("window: its stack cannot be read (%lu)", GetLastError());
        fflush(stderr);
        return;
    }
    sym_open();
    app_say("window: its stack (the instruction, then the return addresses on the stack, newest first; stale ones can "
            "come between)%s:", D.ok ? "" : ", no names (dbghelp or the .pdb is missing)");
    int i = 0;
    say_address(i++, s_copy.rip);
    for (size_t w = 0; w < s_copy.n && i < MOST_FRAMES; w++)
        if (after_call(s_copy.words[w]))
            say_address(i++, s_copy.words[w]);
    fflush(stderr);
}

static DWORD WINAPI watch_thread(LPVOID unused)
{
    (void)unused;
    LONG64 stall_from = 0;   /* the pump the stall reported follows (0: none) */
    int said5 = 0, hung_said = 0;
    for (;;) {
        Sleep(200);
        const LONG64 at = s_pumped;
        if (!at)
            continue;
        const LONG64 now = (LONG64)GetTickCount64(), since = now - at;
        if (stall_from && at != stall_from) {
            app_say("window: the window answers again: %lld ms without its messages taken (to frame %llu)",
                    (long long)s_stall, (unsigned long long)s_pumped_frame);
            fflush(stderr);
            stall_from = 0, said5 = 0;
        }
        if (!stall_from && since >= s_report_ms) {
            stall_from = at;
            report("stall", since);
        } else if (stall_from && !said5 && since >= 5000) {
            said5 = 1;
            report("still stalled (Windows says Not responding from 5 s)", since);
        }
        /* Windows' own view (the rule it ghosts the window by) */
        const int hung = IsHungAppWindow(s_hwnd) != 0;
        if (hung && !hung_said) {
            hung_said = 1;
            app_say("window: Windows counts the window as not answering (IsHungAppWindow), its messages last taken %lld ms "
                    "ago", (long long)since);
            if (since < s_report_ms)
                report("Windows' not answering with the pump running", since);
            fflush(stderr);
        } else if (!hung && hung_said) {
            hung_said = 0;
            app_say("window: Windows counts the window as answering again");
            fflush(stderr);
        }
        app_hang_watch(s_doing);   /* a hang's dump at 5 s, and the close's and the end's bounds (app_hang.c) */
    }
    return 0;
}

static void at_end(void)
{
    if (s_pumped)
        app_say("window: the longest time between two takes of the window's messages: %lld ms (at frame %llu)",
                (long long)s_longest, (unsigned long long)s_longest_frame);
}

void app_watch_start(void *hwnd)
{
    const char *off = getenv("APP_WATCH");
    if (s_hwnd || !hwnd || (off && off[0] == '0'))
        return;
    const char *ms = getenv("APP_WATCH_MS");
    if (ms && atoi(ms) > 0)
        s_report_ms = atoi(ms);
    if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &s_thread,
                         THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0)) {
        app_say("window: no watch (the thread's handle: %lu)", GetLastError());
        return;
    }
    s_hwnd = (HWND)hwnd;
    s_thread_id = GetCurrentThreadId();
    HANDLE t = CreateThread(NULL, 64 * 1024, watch_thread, NULL, 0, NULL);
    if (!t) {
        app_say("window: no watch (its thread: %lu)", GetLastError());
        return;
    }
    SetThreadPriority(t, THREAD_PRIORITY_ABOVE_NORMAL);
    CloseHandle(t);
    app_at_end(at_end);
}

/* the thread that takes the window's messages to the game from here (a race thread's, at a cut to its race:
 * app_races.c "Race threads"): its handle made once a thread and never closed, as the watch may be in its stack's copy */
void app_watch_follow(void)
{
    static __thread HANDLE mine;
    if (!s_hwnd)
        return;
    if (!mine && !DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &mine,
                                  THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0)) {
        mine = NULL;
        return;
    }
    InterlockedExchangePointer((PVOID volatile *)&s_thread, mine);
    s_thread_id = GetCurrentThreadId();
}
#else
void app_watch_follow(void) {}
void app_watch_start(void *hwnd) { (void)hwnd; }
void app_watch_pumped(void) {}
void app_watch_doing(const char *what) { (void)what; }
#endif
