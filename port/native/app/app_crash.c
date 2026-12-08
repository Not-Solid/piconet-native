/* app_crash.c: what a player gets when the program crashes (handbook/app.md "The start").
 *
 * A crash is a fault or a trap nobody handled: the fault reporter (sim/sim_os_win.c, sim_os_posix.c) has taken it and
 * written its line (what, the pc, the address, the stack's return addresses), and the process is about to end with the
 * reporter's exit code (70; 73 for an integer division trap on Windows). Its last call is this unit's hook
 * (sim_os.h sim_os_crash_hook), which adds:
 *
 *   the thread     "crash: ... on the game's thread, frame F" or "on thread T (not the game's)"
 *   the dump       Windows: a minidump beside the log, APP_PATH_LOGS/piconet-crash YYYY-MM-DD HH.MM.SS.dmp, by the
 *                  system's own writer (dbghelp MiniDumpWriteDump: the threads' stacks, the modules, the exception;
 *                  MiniDumpNormal with the threads' and unloaded modules' lists, a few hundred KB), written from
 *                  ANOTHER process: the program itself started again as `--crash-dump PID TID EP FILE`
 *                  (app_crash_dump_main, main's first call), as Microsoft advises and Crashpad does: made at
 *                  the start, suspended, in a job that ends it with the program (`--crash-dump PID ASK`; a second
 *                  piconet-native.exe in the process list, the tools' listings leave it out), so the crash itself
 *                  only fills its ask and resumes it: no allocation, no lock (writer_start). Written from inside
 *                  the crashed process (until 2026-11-19) it stalled in 4 of 7 faults of a test (native/crash-path):
 *                  the writer suspends every other thread, the crashed one with them, and then waits for a lock (the
 *                  heap's) that one of them holds; the dump stayed 0 bytes and the process ran on to its cap. The
 *                  newest five are kept (older ones removed at the start). Linux: a core file is the system's business.
 *   the end        Windows: TerminateProcess (sim_os_exit), never ExitProcess: an exit that runs the DLLs' detach
 *                  with the other threads killed where they stood blocks on what they held. The crashed thread waits
 *                  for the dump at most CRASH_DUMP_WAIT_MS, the writer is given CRASH_DUMP_CHILD_MS, so a crash ends
 *                  in seconds whatever the other threads do (they run on meanwhile, never longer). A crash whose own
 *                  thread is gone (an exit that killed it: since native/r070-fix-a the program's own ends never pass
 *                  through ExitProcess, app_launch.h app_exit) waits for neither the dump nor the box.
 *   the message    the last resort (app_start.h): "Piconet stopped because of an error." and where the log is, in a
 *                  box when a window would be shown, never in a hidden or headless run, never on WSL's desktop
 *                  (Windows MessageBoxW on the crash's thread; Linux SDL's box in a process of its own, app_start.c).
 *
 * Where it runs: on the crashed thread, inside the reporter (Windows: a vectored handler or the unhandled-exception
 * filter; Linux: a signal handler), where the crashed thread may hold any lock (the heap's, the C library's streams',
 * the loader's). So the hook takes none and allocates nothing: its words were made at the start (app_crash_begin),
 * its lines go out by the system's own write, and the work that needs locks, the dump and the box, is done by a
 * thread of its own, made at the start and waiting for this alone (Breakpad's in-process design): the crashed thread
 * wakes it and waits for it (the dump: at most 30 s; the box: until the player closes it). A fault on any thread
 * reaches the same hook (the reporter says one report a run). A fault inside the hook on the crashed thread is the
 * reporter's "a fault while the fault before it was reported" (Windows) or a second report (Linux: the hook unblocks
 * the fault signals first), then the same exit; one on the crash's thread (in dbghelp, in the box) ends the process
 * by the reporter's "second fault" path after its 3 s. The faults handled before the reporter (the rollback worker's
 * and the replay front's in their own arenas, the page guards': app_worker.cpp, port/core page_guard.cpp) never
 * reach it.
 *
 * A hang (Windows; app_hang.c decides when): the same writer, asked from a thread of its own (hang_thread, made at the
 * start beside the crash's) rather than from a crashed one: APP_PATH_LOGS/piconet-hang YYYY-MM-DD HH.MM.SS.dmp, every
 * thread's stack with its state and the process's handles (MiniDumpWithHandleData: what a thread waits on), no
 * exception, a comment saying the hang (CommentStreamA: cdb shows it at the open), and one line "hang: the dump is
 * ...". The writer made at the start is taken by whichever asks first (s_writer_taken): a crash during a hang's dump
 * starts its own (the fallback). Once a hang is over the writer is made again (app_crash_hang_over) and the oldest
 * hang dumps are removed; the newest five are kept, as for crashes.
 *
 * Test (logged): APP_TEST_CRASH=FRAME[,KIND] crashes on purpose at frame FRAME (app_frame): KIND "game" (the
 * default: a write to host address 8 on the game's thread), "thread" (the same write on a thread of its own), "trap"
 * (an integer division by zero on the game's thread), "nested" (the hook itself faults once on the crashed thread),
 * "heaplock" (Windows: another thread holds the process heap's lock for good when the game's thread faults).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#if !defined(_WIN32)
#define _GNU_SOURCE 1   /* (pipe2) */
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN 1
#include <windows.h>
#include <dbghelp.h>
#else
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#endif

#include "app_crash.h"
#include "app_driver.h"
#include "app_paths.h"
#include "app_start.h"
#include "app_version.h"
#include "sim_os.h"

uint64_t app_frame_number(void);   /* app_main.c */
const char *app_races_thread_role(void) __attribute__((weak));   /* app_races.c */

static char s_line[1800];   /* the last resort's line in the log (app_last_resort_words), made at the start */
static char s_text[1600];   /* the box's words */
static int s_box;           /* a box may be shown */
static int s_ready;         /* app_crash_begin ran */
static int s_crashed;       /* the hook ran once */
static uint64_t s_test_frame;
static int s_test_kind;     /* 0 none, 1 game, 2 thread, 3 trap, 4 nested */
static int s_test_end;      /* APP_TEST_CRASH=end: 1 a crash at the program's end, 2 (end,gone) its own thread gone first */
static volatile int s_test_nested;
static volatile uintptr_t s_bad = 8;   /* the test's address (a volatile: no compiler takes it for a null pointer) */
static volatile int s_zero, s_seven = 7;   /* the test's division (both volatile: 1 / x would be a select, no idiv) */

/* a line by the system's own write (no stream, no lock): sim_os_say */
#define CRASH_LINE 1400
typedef struct { char b[CRASH_LINE]; size_t n; } line_t;
static void put(line_t *l, const char *s)
{
    while (*s && l->n < CRASH_LINE - 1)
        l->b[l->n++] = *s++;
    l->b[l->n] = 0;
}
static void put_dec(line_t *l, uint64_t v)
{
    char d[21];
    put(l, sim_dec(d, v));
}

#if defined(_WIN32)
/* ---- Windows: the dump and the box on the crash's own thread ---- */
static char s_dir[1100];                 /* APP_PATH_LOGS ("" none: no dump) */
static HANDLE s_go, s_dumped, s_show, s_done;
static EXCEPTION_POINTERS *s_ep;
static DWORD s_crash_tid, s_game_tid;
#define DUMPS_KEPT 5
#define DUMP_PREFIX "piconet-crash "
#define HANG_PREFIX "piconet-hang "

static void two(line_t *l, unsigned v) { char d[3] = {(char)('0' + v / 10 % 10), (char)('0' + v % 10), 0}; put(l, d); }

#define CRASH_DUMP_CHILD_MS 20000   /* the dump's writer, another process, at most */
#define CRASH_DUMP_WAIT_MS 25000    /* the crashed thread's wait for the dump (and its line) */
static char s_exe[MAX_PATH];        /* this program, the dump's writer (made at the start) */
static char s_cmd[MAX_PATH + 1400]; /* its command line (made at the crash, in place: no allocation) */
/* The writer made at the start, suspended (`--crash-dump PID ASK`), in a job that ends it with this process: at a crash
 * nothing is made, the ask below filled and the writer's thread resumed. Made at the crash (CreateProcess, the
 * fallback when there is none) it needs the process heap's lock, and a crash inside the heap or beside a thread
 * holding it (APP_TEST_CRASH=F,heaplock) then had no dump: 2 of 3 such tests, 2026-11-19 */
enum { ASK_CRASH = 0, ASK_HANG = 1 };
static struct crash_ask {
    uint32_t tid, kind;              /* the thread the dump is about (a crash's); ASK_CRASH or ASK_HANG */
    uint64_t ep;                     /* this process's EXCEPTION_POINTERS (the writer reads them: ClientPointers) */
    char path[1100];                 /* the dump's file, made (empty) by this process */
    char comment[400];               /* a hang's words, the dump's comment ("" none) */
} s_ask;
static HANDLE s_writer, s_writer_thread, s_writer_job;
static volatile LONG s_writer_taken;   /* the writer made ahead was given a dump to write (a crash's or a hang's) */
static char s_writer_cmd[MAX_PATH + 100];   /* (its own: s_cmd is the crash's fallback's) */
static void put_hex(line_t *l, uint64_t v);
static void writer_start(void)
{
    line_t c = {{0}, 0};
    put(&c, "\"");
    put(&c, s_exe);
    put(&c, "\" --crash-dump ");
    put_dec(&c, GetCurrentProcessId());
    put(&c, " ");
    put_hex(&c, (uint64_t)(uintptr_t)&s_ask);
    memcpy(s_writer_cmd, c.b, c.n + 1);
    if (!s_writer_job) {
        s_writer_job = CreateJobObjectA(NULL, NULL);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
        memset(&li, 0, sizeof li);
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;   /* (it ends with this process) */
        if (!s_writer_job || !SetInformationJobObject(s_writer_job, JobObjectExtendedLimitInformation, &li, sizeof li)) {
            fprintf(stderr, "crash: no dump writer made ahead (no job, error %lu): one is started at a crash\n", GetLastError());
            if (s_writer_job)
                CloseHandle(s_writer_job), s_writer_job = NULL;
            return;
        }
    }
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si), memset(&pi, 0, sizeof pi);
    si.cb = sizeof si;
    if (!CreateProcessA(s_exe, s_writer_cmd, NULL, NULL, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        fprintf(stderr, "crash: no dump writer made ahead (error %lu): one is started at a crash\n", GetLastError());
        return;
    }
    if (!AssignProcessToJobObject(s_writer_job, pi.hProcess)) {   /* (never one left behind: not kept) */
        fprintf(stderr, "crash: no dump writer made ahead (its job, error %lu): one is started at a crash\n", GetLastError());
        TerminateProcess(pi.hProcess, 0);
        CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
        return;
    }
    s_writer_thread = pi.hThread;
    InterlockedExchangePointer((PVOID volatile *)&s_writer, pi.hProcess);
    InterlockedExchange(&s_writer_taken, 0);   /* (published last: free for the next dump) */
}
/* the writer made ahead, for this caller alone (1), if it is there and still waits */
static int writer_take(void)
{
    return s_writer && InterlockedCompareExchange(&s_writer_taken, 1, 0) == 0 && WaitForSingleObject(s_writer, 0) == WAIT_TIMEOUT;
}

static void put_hex(line_t *l, uint64_t v)
{
    char d[17];
    int n = 0;
    do
        d[n++] = "0123456789abcdef"[v & 15], v >>= 4;
    while (v);
    char r[18];
    for (int i = 0; i < n; i++)
        r[i] = d[n - 1 - i];
    r[n] = 0;
    put(l, r);
}

/* A dump into s_dir, named PREFIX + the local time (+ " (2)".. in the same second), written by the writer made ahead
 * when this caller can take it, else by one started now; its line said (prefix "crash: " or "hang: ") and the file's
 * path left in OUT (empty: none written). KIND ASK_CRASH: about thread TID with the exception's pointers EP; ASK_HANG:
 * no exception, COMMENT in the dump. No allocation on the way of the writer made ahead (a crash's thread runs this). */
static void write_dump_as(int kind, const char *prefix, DWORD tid, uint64_t ep, const char *comment, char *out, size_t out_n)
{
    const char *say = kind == ASK_HANG ? "hang: " : "crash: ";
    if (out_n)
        out[0] = 0;
    SYSTEMTIME t;
    GetLocalTime(&t);
    line_t path = {{0}, 0};
    put(&path, s_dir);
    put(&path, "\\");
    put(&path, prefix);
    put_dec(&path, t.wYear);
    put(&path, "-"), two(&path, t.wMonth), put(&path, "-"), two(&path, t.wDay), put(&path, " ");
    two(&path, t.wHour), put(&path, "."), two(&path, t.wMinute), put(&path, "."), two(&path, t.wSecond);
    const size_t stem = path.n;
    HANDLE f = INVALID_HANDLE_VALUE;
    for (int k = 1; k <= 9 && f == INVALID_HANDLE_VALUE; k++) {
        path.n = stem;
        if (k > 1) {
            char s[6] = {' ', '(', (char)('0' + k), ')', 0};
            put(&path, s);
        }
        put(&path, ".dmp");
        f = CreateFileA(path.b, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_EXISTS)
            break;
    }
    line_t l = {{0}, 0};
    if (f == INVALID_HANDLE_VALUE) {
        put(&l, say);
        put(&l, "no dump: cannot make a file in ");
        put(&l, s_dir);
        put(&l, " (error ");
        put_dec(&l, GetLastError());
        put(&l, ")");
        sim_os_say(l.b);
        return;
    }
    CloseHandle(f);   /* (the name is ours; the writer opens it again) */
    const DWORD t0 = GetTickCount();
    DWORD code = 1, err = 0;
    int waited_out = 0, ahead = 0;
    if (path.n < sizeof s_ask.path && writer_take()) {
        ahead = 1;
        s_ask.tid = tid, s_ask.kind = (uint32_t)kind, s_ask.ep = ep;
        memcpy(s_ask.path, path.b, path.n + 1);
        s_ask.comment[0] = 0;
        for (size_t i = 0; comment && comment[i] && i + 1 < sizeof s_ask.comment; i++)
            s_ask.comment[i] = comment[i], s_ask.comment[i + 1] = 0;
        if (ResumeThread(s_writer_thread) == (DWORD)-1)
            code = 5;
        else if (WaitForSingleObject(s_writer, CRASH_DUMP_CHILD_MS) != WAIT_OBJECT_0) {
            waited_out = 1;
            TerminateProcess(s_writer, 1);
            WaitForSingleObject(s_writer, 2000);
        }
        if (code != 5)
            GetExitCodeProcess(s_writer, &code);
    } else {
        /* the writer: this program again, `--crash-dump PID TID EP FILE` (app_crash_dump_main); EP is this process's
         * address of the exception's pointers, read by the writer (ClientPointers); a hang's adds its COMMENT */
        static char cmd[MAX_PATH + 1900];   /* (a crash's and a hang's at once: each its own, s_cmd the crash's) */
        line_t c = {{0}, 0};
        put(&c, "\"");
        put(&c, s_exe);
        put(&c, "\" --crash-dump ");
        put_dec(&c, GetCurrentProcessId());
        put(&c, " ");
        put_dec(&c, tid);
        put(&c, " ");
        put_hex(&c, ep);
        put(&c, " \"");
        put(&c, path.b);
        put(&c, "\"");
        if (kind == ASK_HANG) {
            put(&c, " \"");
            for (size_t i = 0; comment && comment[i] && i < 300; i++) {
                const char ch[2] = {comment[i] == '"' ? '\'' : comment[i], 0};
                put(&c, ch);
            }
            put(&c, "\"");
        }
        char *line = kind == ASK_HANG ? cmd : s_cmd;
        memcpy(line, c.b, c.n + 1);
        STARTUPINFOA si;
        PROCESS_INFORMATION pi;
        memset(&si, 0, sizeof si), memset(&pi, 0, sizeof pi);
        si.cb = sizeof si;
        if (!CreateProcessA(s_exe, line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
            err = GetLastError();
        else {
            if (WaitForSingleObject(pi.hProcess, CRASH_DUMP_CHILD_MS) != WAIT_OBJECT_0) {
                waited_out = 1;
                TerminateProcess(pi.hProcess, 1);
                WaitForSingleObject(pi.hProcess, 2000);
            }
            GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
        }
    }
    LARGE_INTEGER size = {{0}};
    HANDLE r = CreateFileA(path.b, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (r != INVALID_HANDLE_VALUE)
        GetFileSizeEx(r, &size), CloseHandle(r);
    put(&l, say);
    if (code != 0 || size.QuadPart == 0) {
        DeleteFileA(path.b);
        put(&l, "no dump: ");
        if (err) {
            put(&l, "its writer could not be started (error ");
            put_dec(&l, err);
            put(&l, ")");
        } else if (waited_out) {
            put(&l, "its writer took longer than ");
            put_dec(&l, CRASH_DUMP_CHILD_MS / 1000);
            put(&l, " s and was stopped");
        } else {
            put(&l, "its writer failed (exit code ");
            put_dec(&l, code);
            put(&l, ")");
        }
    } else {
        put(&l, "the dump is ");
        put(&l, path.b);
        put(&l, " (");
        put_dec(&l, (uint64_t)size.QuadPart);
        put(&l, ahead ? " bytes, written by the writer made at the start in " : " bytes, written by another process in ");
        put_dec(&l, GetTickCount() - t0);
        put(&l, " ms)");
        if (kind == ASK_HANG && comment && *comment) {
            put(&l, ": ");
            put(&l, comment);
        }
        if (out_n > path.n)
            memcpy(out, path.b, path.n + 1);
    }
    sim_os_say(l.b);
}

static void write_dump(void) { write_dump_as(ASK_CRASH, DUMP_PREFIX, s_crash_tid, (uint64_t)(uintptr_t)s_ep, NULL, NULL, 0); }

/* the writer's own process: process PID's dump into FILE (ASK_CRASH: with the exception of thread TID at EP when EP is
 * not 0; ASK_HANG: no exception, COMMENT as the dump's comment, the process's handles too) */
static int write_of(HANDLE p, DWORD pid, HANDLE f, int kind, DWORD tid, uint64_t ep, const char *comment)
{
    MINIDUMP_EXCEPTION_INFORMATION e = {tid, (PEXCEPTION_POINTERS)(uintptr_t)ep, TRUE};
    MINIDUMP_TYPE type = (MINIDUMP_TYPE)(MiniDumpNormal | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);
    MINIDUMP_USER_STREAM us;
    MINIDUMP_USER_STREAM_INFORMATION ui = {0, NULL};
    if (kind == ASK_HANG) {
        type = (MINIDUMP_TYPE)(type | MiniDumpWithHandleData | MiniDumpWithProcessThreadData);
        if (comment && *comment) {
            us.Type = CommentStreamA, us.BufferSize = (ULONG)strlen(comment) + 1, us.Buffer = (PVOID)comment;
            ui.UserStreamCount = 1, ui.UserStreamArray = &us;
        }
    }
    return MiniDumpWriteDump(p, pid, f, type, ep ? &e : NULL, ui.UserStreamCount ? &ui : NULL, NULL) ? 0 : 4;
}

int app_crash_dump_main(int argc, char **argv)
{
    if (argc < 2 || strcmp(argv[1], "--crash-dump") != 0)
        return -1;
    if (argc == 4) {   /* the writer made at the start: PID and the address of its ask (struct crash_ask) */
        const DWORD pid = (DWORD)strtoul(argv[2], NULL, 10);
        const uint64_t at = strtoull(argv[3], NULL, 16);
        HANDLE p = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_DUP_HANDLE, FALSE, pid);
        if (!p)
            return 2;
        struct crash_ask a;
        SIZE_T got = 0;
        if (!ReadProcessMemory(p, (LPCVOID)(uintptr_t)at, &a, sizeof a, &got) || got != sizeof a || !a.path[0])
            return 6;
        a.path[sizeof a.path - 1] = 0, a.comment[sizeof a.comment - 1] = 0;
        HANDLE f = CreateFileA(a.path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f == INVALID_HANDLE_VALUE)
            return 3;
        const int rc = write_of(p, pid, f, a.kind == ASK_HANG ? ASK_HANG : ASK_CRASH, a.tid, a.ep, a.comment);
        CloseHandle(f), CloseHandle(p);
        return rc;
    }
    if (argc != 6 && argc != 7)   /* (7: a hang's, its comment last) */
        return 7;
    const DWORD pid = (DWORD)strtoul(argv[2], NULL, 10), tid = (DWORD)strtoul(argv[3], NULL, 10);
    const uint64_t ep = strtoull(argv[4], NULL, 16);
    HANDLE p = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_DUP_HANDLE, FALSE, pid);
    if (!p)
        return 2;
    HANDLE f = CreateFileA(argv[5], GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return 3;
    const int rc = write_of(p, pid, f, argc == 7 ? ASK_HANG : ASK_CRASH, tid, ep, argc == 7 ? argv[6] : NULL);
    CloseHandle(f), CloseHandle(p);
    return rc;
}

/* the crash's own thread, kept (its handle is signalled once it is gone: an ExitProcess kills it with every other
 * thread before the DLLs' detach, and a fault there found nobody to answer: 25 s, then a wait for a box for good) */
static HANDLE s_crash_thread;
static int crash_thread_alive(void) { return s_crash_thread && WaitForSingleObject(s_crash_thread, 0) == WAIT_TIMEOUT; }
static DWORD WINAPI crash_thread(LPVOID unused)
{
    (void)unused;
    WaitForSingleObject(s_go, INFINITE);
    if (s_dir[0])
        write_dump();
    SetEvent(s_dumped);
    if (s_box) {
        WaitForSingleObject(s_show, INFINITE);
        app_start_box(s_text);
        SetEvent(s_done);
    }
    return 0;
}

/* the newest DUMPS_KEPT - 1 dumps named PREFIX... kept (the next crash or hang makes DUMPS_KEPT): names sort by their
 * time. Never at a crash: at the start (the game's thread), and after a hang (the watch's thread) */
static void prune(const char *prefix)
{
    static char names[64][MAX_PATH];
    int n = 0;
    line_t pat = {{0}, 0};
    put(&pat, s_dir);
    put(&pat, "\\");
    put(&pat, prefix);
    put(&pat, "*.dmp");
    WIN32_FIND_DATAA d;
    HANDLE h = FindFirstFileA(pat.b, &d);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        if (!(d.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) && n < 64)
            snprintf(names[n++], MAX_PATH, "%s", d.cFileName);
    } while (FindNextFileA(h, &d));
    FindClose(h);
    for (int i = 1; i < n; i++)   /* (insertion sort: never the C library's qsort, handbook/app.md "ABI rules") */
        for (int j = i; j > 0 && strcmp(names[j - 1], names[j]) > 0; j--) {
            char t[MAX_PATH];
            memcpy(t, names[j], MAX_PATH), memcpy(names[j], names[j - 1], MAX_PATH), memcpy(names[j - 1], t, MAX_PATH);
        }
    for (int i = 0; i + (DUMPS_KEPT - 1) < n; i++) {
        char file[1400];
        snprintf(file, sizeof file, "%s\\%s", s_dir, names[i]);
        if (DeleteFileA(file))
            fprintf(stderr, "%s: an old dump removed (the newest %d are kept): %s\n", strcmp(prefix, HANG_PREFIX) ? "crash" : "hang",
                    DUMPS_KEPT, file);
    }
}

/* ---- a hang's dump (app_hang.c asks; app_crash.h) ----
 * Its own thread, made at the start, writes it: the callers (the watch's thread at 5 s, the window's thread at a close
 * that is not taken) only ask and wait as long as they choose. One dump a hang: a hang is named by the time of the
 * game thread's last frame (its id), and an id asked again is not written again. */
static HANDLE s_hang_go;
static SRWLOCK s_hang_lock = SRWLOCK_INIT;   /* (the askers': never the game's thread) */
static volatile LONG64 s_hang_asked, s_hang_done;   /* the id asked, the id whose dump was tried (written or not) */
static char s_hang_words[400], s_hang_path[1100];
static DWORD WINAPI hang_thread(LPVOID unused)
{
    (void)unused;
    for (;;) {
        WaitForSingleObject(s_hang_go, INFINITE);
        char words[sizeof s_hang_words];
        AcquireSRWLockExclusive(&s_hang_lock);
        const LONG64 id = s_hang_asked;
        memcpy(words, s_hang_words, sizeof words);
        ReleaseSRWLockExclusive(&s_hang_lock);
        if (!id || id == s_hang_done)
            continue;
        if (!s_crashed)   /* (a crash meanwhile: its own dump) */
            write_dump_as(ASK_HANG, HANG_PREFIX, 0, 0, words, s_hang_path, sizeof s_hang_path);
        InterlockedExchange64(&s_hang_done, id);
    }
    return 0;
}

int app_crash_hang_dump(uint64_t id, const char *words, unsigned wait_ms)
{
    if (!s_hang_go || !id)
        return -1;
    if ((uint64_t)s_hang_done == id)
        return s_hang_path[0] ? 1 : 0;
    AcquireSRWLockExclusive(&s_hang_lock);
    if ((uint64_t)s_hang_asked != id) {
        snprintf(s_hang_words, sizeof s_hang_words, "%s", words ? words : "");
        s_hang_path[0] = 0;
        InterlockedExchange64(&s_hang_asked, (LONG64)id);
        SetEvent(s_hang_go);
    }
    ReleaseSRWLockExclusive(&s_hang_lock);
    const ULONGLONG t0 = GetTickCount64();
    while ((uint64_t)s_hang_done != id && GetTickCount64() - t0 < wait_ms)
        Sleep(20);
    return (uint64_t)s_hang_done != id ? -2 : s_hang_path[0] ? 1 : 0;
}

const char *app_crash_hang_path(void) { return s_hang_path; }

int app_crash_hang_over(void)
{
    if (!s_hang_go)
        return 1;
    if (s_hang_done != s_hang_asked)
        return 0;   /* (one still being written: its thread uses the writer; asked again later) */
    if (s_writer_taken && !s_crashed && WaitForSingleObject(s_writer, 0) == WAIT_OBJECT_0) {
        CloseHandle(s_writer_thread), CloseHandle(s_writer);
        s_writer = NULL, s_writer_thread = NULL;
        writer_start();   /* (a crash from here on is written by a writer made ahead again) */
    }
    prune(HANG_PREFIX);
    return 1;
}

static DWORD WINAPI test_thread(LPVOID unused)
{
    (void)unused;
    *(volatile int *)s_bad = 1;
    return 0;
}
/* APP_TEST_CRASH=F,heaplock: a thread holds the process heap's lock (the C runtime's malloc is on it) for good, then the
 * game's thread faults: a crash while another thread is inside the heap, the dump's hardest case */
static HANDLE s_test_held;
static DWORD WINAPI test_heap_holder(LPVOID unused)
{
    (void)unused;
    HeapLock(GetProcessHeap());
    SetEvent(s_test_held);
    Sleep(INFINITE);
    return 0;
}
#else
int app_crash_dump_main(int argc, char **argv)
{
    (void)argc, (void)argv;
    return -1;
}
int app_crash_hang_dump(uint64_t id, const char *words, unsigned wait_ms)
{
    (void)id, (void)words, (void)wait_ms;
    return -1;   /* (Linux: a core file is the system's business, as a crash's) */
}
const char *app_crash_hang_path(void) { return ""; }
int app_crash_hang_over(void) { return 1; }
/* ---- Linux: the box on the crash's own thread (a pipe wakes it: write and read are safe in a signal handler) ---- */
static int s_go[2] = {-1, -1}, s_done[2] = {-1, -1};
static long s_game_tid;

static void *crash_thread(void *unused)
{
    (void)unused;
    char c;
    while (read(s_go[0], &c, 1) != 1)
        ;
    app_start_box(s_text);
    (void)!write(s_done[1], "x", 1);
    return NULL;
}
static void *test_thread(void *unused)
{
    (void)unused;
    *(volatile int *)s_bad = 1;
    return NULL;
}
#endif

static void SIM_PROGCALL on_crash(void *exception)
{
    if (!s_ready || __atomic_exchange_n(&s_crashed, 1, __ATOMIC_SEQ_CST))
        return;
#if !defined(_WIN32)
    {   /* a fault in what follows is reported again rather than ending the process silently (the signal is blocked
         * while its handler runs) */
        sigset_t f;
        sigemptyset(&f);
        sigaddset(&f, SIGSEGV), sigaddset(&f, SIGBUS), sigaddset(&f, SIGFPE), sigaddset(&f, SIGILL);
        pthread_sigmask(SIG_UNBLOCK, &f, NULL);
    }
#endif
    if (s_test_nested) {
        s_test_nested = 0;
        sim_os_say("crash: APP_TEST_CRASH nested: a fault inside the crash's hook (a test)");
        *(volatile int *)s_bad = 2;
    }
    line_t l = {{0}, 0};
    put(&l, "crash: the program stopped on the fault above, ");
#if defined(_WIN32)
    const DWORD tid = GetCurrentThreadId();
    const int game = tid == s_game_tid;
#else
    const long tid = syscall(SYS_gettid);
    const int game = tid == s_game_tid;
#endif
    const char *role = app_races_thread_role ? app_races_thread_role() : NULL;
    if (game)
        put(&l, "on the game's thread");
    else {
        put(&l, "on thread ");
        put_dec(&l, (uint64_t)tid);
        put(&l, " (not the game's)");
    }
    if (role) {   /* (the race threads: the shown race's role moves to a race thread at a course switch's cut) */
        put(&l, " [");
        put(&l, role);
        put(&l, strcmp(role, "the thread showing the race") ? " thread]" : "]");
    }
    put(&l, ", frame ");
    put_dec(&l, app_frame_number());
    sim_os_say(l.b);
    app_driver_crash(l.b);   /* (its driver told, when one is attached: no lock, no allocation; app_driver.h) */
    const int said = app_last_resort_claim();   /* (a stop that said it already, app_fail, then crashed: not twice) */
#if defined(_WIN32)
    if (!s_dir[0])
        sim_os_say("crash: no dump: no Logs folder (a run without folders)");
    const int alive = s_go && crash_thread_alive();
    if (s_go && !alive)
        sim_os_say("crash: no dump and no box: the crash's thread is gone (the process's end killed it)");
    else if (s_go) {
        s_ep = (EXCEPTION_POINTERS *)exception, s_crash_tid = tid;
        SetEvent(s_go);
        HANDLE w[2] = {s_dumped, s_crash_thread};   /* (the thread's end ends the wait too) */
        const DWORD r = WaitForMultipleObjects(2, w, FALSE, CRASH_DUMP_WAIT_MS);
        if (r == WAIT_OBJECT_0 + 1)
            sim_os_say("crash: no dump: the crash's thread ended before it was written");
        else if (r != WAIT_OBJECT_0)
            sim_os_say("crash: no dump: the crash's thread did not answer in 25 s (given up)");
    } else if (s_dir[0])
        sim_os_say("crash: no dump: the crash's thread could not be made at the start");
    if (said) {
        DWORD w;
        WriteFile(GetStdHandle(STD_ERROR_HANDLE), s_line, (DWORD)strlen(s_line), &w, NULL);
        if (s_box && alive && crash_thread_alive()) {
            SetEvent(s_show);
            HANDLE w[2] = {s_done, s_crash_thread};
            WaitForMultipleObjects(2, w, FALSE, INFINITE);   /* (until the player closes it, or its thread is gone) */
        }
    }
#else
    (void)exception;
    if (said) {
        (void)!write(2, s_line, strlen(s_line));
        if (s_box && s_go[1] >= 0) {
            (void)!write(s_go[1], "x", 1);
            char c;
            while (read(s_done[0], &c, 1) < 0)   /* (until the player closes it) */
                ;
        }
    }
#endif
}

int app_crash_crashed(void) { return __atomic_load_n(&s_crashed, __ATOMIC_RELAXED); }

unsigned long app_crash_writer_pid(void)
{
#if defined(_WIN32)
    const HANDLE w = (HANDLE)InterlockedCompareExchangePointer((PVOID volatile *)&s_writer, NULL, NULL);
    return w ? (unsigned long)GetProcessId(w) : 0;
#else
    return 0;
#endif
}

void app_crash_begin(void)
{
    /* (the crash's own words: app_start_why's name a start's refusal, never a crash) */
    s_box = app_last_resort_words(APP_NAME " stopped because of an error.", s_line, sizeof s_line, s_text, sizeof s_text) == NULL;
#if defined(_WIN32)
    s_game_tid = GetCurrentThreadId();
    {
        const DWORD n = GetModuleFileNameA(NULL, s_exe, sizeof s_exe);
        if (n == 0 || n >= sizeof s_exe)
            s_exe[0] = 0;
    }
    if (app_paths_layout() != APP_LAYOUT_NONE && s_exe[0]) {
        const char *d = app_path_make(APP_PATH_LOGS);
        if (*d && strlen(d) < sizeof s_dir) {
            strcpy(s_dir, d);
            prune(DUMP_PREFIX);
            prune(HANG_PREFIX);
            writer_start();
            s_hang_go = CreateEventA(NULL, FALSE, FALSE, NULL);
            HANDLE t = s_hang_go ? CreateThread(NULL, 128 * 1024, hang_thread, NULL, 0, NULL) : NULL;
            if (t)
                CloseHandle(t);
            else if (s_hang_go)
                CloseHandle(s_hang_go), s_hang_go = NULL;
        }
    }
    if (s_dir[0] || s_box) {
        s_go = CreateEventA(NULL, TRUE, FALSE, NULL), s_dumped = CreateEventA(NULL, TRUE, FALSE, NULL);
        s_show = CreateEventA(NULL, TRUE, FALSE, NULL), s_done = CreateEventA(NULL, TRUE, FALSE, NULL);
        HANDLE t = s_go && s_dumped && s_show && s_done ? CreateThread(NULL, 256 * 1024, crash_thread, NULL, 0, NULL) : NULL;
        if (t)
            s_crash_thread = t;   /* (kept: the crash asks whether it is still there) */
        else
            s_go = NULL;   /* (no thread: no dump, no box; the lines still) */
    }
#else
    s_game_tid = syscall(SYS_gettid);
    if (s_box && pipe2(s_go, O_CLOEXEC) == 0 && pipe2(s_done, O_CLOEXEC) == 0) {
        pthread_t t;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
        if (pthread_create(&t, &a, crash_thread, NULL) != 0)
            s_go[1] = -1;
        pthread_attr_destroy(&a);
    } else
        s_go[1] = -1;
#endif
    s_ready = 1;
    sim_os_crash_hook = on_crash;
    const char *t = getenv("APP_TEST_CRASH");
    if (t && !strncmp(t, "end", 3) && (!t[3] || !strcmp(t + 3, ",gone"))) {
        s_test_end = t[3] ? 2 : 1;
        fprintf(stderr, "crash: APP_TEST_CRASH=%s: the program crashes on purpose at its end, after its handlers%s (a test)\n", t,
                s_test_end == 2 ? ", the crash's own thread ended first (as an ExitProcess ends it)" : "");
    } else if (t && *t) {
        s_test_frame = strtoull(t, NULL, 10);
        const char *k = strchr(t, ',');
        s_test_kind = !k || !strcmp(k + 1, "game") ? 1 : !strcmp(k + 1, "thread") ? 2 : !strcmp(k + 1, "trap") ? 3
                    : !strcmp(k + 1, "nested") ? 4 : !strcmp(k + 1, "heaplock") ? 5 : 0;
        if (!s_test_kind || !s_test_frame)
            fprintf(stderr, "crash: APP_TEST_CRASH=%s: not FRAME[,game|thread|trap|nested|heaplock]: no crash\n", t), s_test_kind = 0;
        else
            fprintf(stderr, "crash: APP_TEST_CRASH=%s: the program crashes on purpose at frame %llu (a test)\n", t,
                    (unsigned long long)s_test_frame);
    }
}

void app_crash_test_end(void)
{
    if (!s_test_end)
        return;
    fprintf(stderr, "crash: APP_TEST_CRASH=end: the crash made on purpose now, at the program's end\n");
#if defined(_WIN32)
    if (s_test_end == 2 && s_crash_thread) {
        TerminateThread(s_crash_thread, 0);   /* (a test: what ExitProcess does to it before the DLLs' detach) */
        WaitForSingleObject(s_crash_thread, 2000);
        fprintf(stderr, "crash: APP_TEST_CRASH=end,gone: the crash's thread ended\n");
    }
#endif
    fflush(stderr);
    *(volatile int *)s_bad = 1;
}

void app_crash_frame(uint64_t frame)
{
#if !defined(_WIN32)
    if (s_box && (frame & 63) == 1)
        app_start_box_bind();   /* (SDL's box looked up while nothing is wrong: no dlopen at a crash) */
#endif
    if (!s_test_kind || frame != s_test_frame)
        return;
    static const char *const kinds[] = {"", "game", "thread", "trap", "nested", "heaplock"};
    fprintf(stderr, "crash: APP_TEST_CRASH: the crash made on purpose now, at frame %llu (%s)\n", (unsigned long long)frame,
            kinds[s_test_kind]);
    fflush(stderr);
    switch (s_test_kind) {
    case 4:
        s_test_nested = 1;
        /* fall through */
    case 1:
        *(volatile int *)s_bad = 1;
        break;
    case 3:
        s_zero = s_seven / s_zero;
        break;
    case 5:
#if defined(_WIN32)
        s_test_held = CreateEventA(NULL, TRUE, FALSE, NULL);
        if (s_test_held && CreateThread(NULL, 64 * 1024, test_heap_holder, NULL, 0, NULL))
            WaitForSingleObject(s_test_held, 5000);
#endif
        *(volatile int *)s_bad = 1;
        break;
    case 2: {
#if defined(_WIN32)
        HANDLE h = CreateThread(NULL, 64 * 1024, test_thread, NULL, 0, NULL);
        if (h)
            WaitForSingleObject(h, 30000);
#else
        pthread_t th;
        if (pthread_create(&th, NULL, test_thread, NULL) == 0) {
            struct timespec w = {30, 0};
            nanosleep(&w, NULL);
        }
#endif
        break;
    }
    }
    fprintf(stderr, "crash: APP_TEST_CRASH: the crash did not come (frame %llu)\n", (unsigned long long)frame);
}
