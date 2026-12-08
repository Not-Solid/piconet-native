/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* threadcpu.exe PID SECONDS [TICK_MS]: what each thread of a running Windows process costs and how it
 * waits, over SECONDS (handbook/app.md "Threads", "How a thread waits").
 *
 * For every thread: its id, its name (GetThreadDescription), where it started (its Win32 start address as
 * MODULE+OFFSET), its CPU over the stretch (QueryThreadCycleTime: cycles at the TSC's rate, so a thread that runs in
 * slices shorter than the 15.6 ms tick is counted, where GetThreadTimes' user and kernel times are not), its wakes (the
 * kernel's context switches into it), and how it waited: the thread's state and wait reason read every TICK_MS (25)
 * from the system's process list (NtQuerySystemInformation), counted. A thread that sleeps when it has no work shows
 * a wait reason nearly every tick and few wakes; a poll loop with a sleep shows DelayExecution and a wake rate near
 * its period; a spin (Sleep(0), a yield, a pause loop) shows Running or Ready and CPU.
 *
 * Wait reasons (wdm.h KWAIT_REASON): 4 DelayExecution (Sleep, SleepEx, a std::this_thread::sleep), 6 UserRequest
 * (WaitForSingleObject / ...Multiple: an event, a timer, a handle), 13 WrUserRequest (GetMessage, MsgWait...), 15
 * WrQueue (an I/O completion port, the system's thread pool), 21 WrKeyedEvent and 37 WrAlertByThreadId (SRW locks,
 * condition variables, WaitOnAddress, std::mutex and std::condition_variable). States: 1 Ready, 2 Running, 5
 * Waiting, 7 DeferredReady.
 *
 * Output: one tab-separated line a thread, sorted by CPU, then the process's line. Nothing is written into the
 * process: it is opened for query only (PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, THREAD_QUERY_LIMITED_
 * INFORMATION). Built with the tree's Windows toolchain:
 *   . port/native/tools/win-toolchain.sh && $LLVM_BIN/clang $WIN_T $WIN_INC -O2 -c threadcpu.c -o threadcpu.obj &&
 *   $LLVM_BIN/lld-link /nologo /out:threadcpu.exe /subsystem:console /machine:x64 threadcpu.obj $WIN_LIBPATH
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <intrin.h>

#pragma comment(lib, "kernel32.lib")
#pragma comment(lib, "psapi.lib")

typedef LONG NTSTATUS_T;
typedef struct {
    LARGE_INTEGER KernelTime, UserTime, CreateTime;
    ULONG WaitTime;
    PVOID StartAddress;
    HANDLE UniqueProcess, UniqueThread;
    LONG Priority, BasePriority;
    ULONG ContextSwitches, ThreadState, WaitReason;
} SYS_THREAD;
typedef struct {
    ULONG NextEntryOffset, NumberOfThreads;
    LARGE_INTEGER WorkingSetPrivateSize;
    ULONG HardFaultCount, NumberOfThreadsHighWatermark;
    ULONGLONG CycleTime;
    LARGE_INTEGER CreateTime, UserTime, KernelTime;
    USHORT NameLength, NameMax;
    PWSTR NameBuffer;
    LONG BasePriority;
    HANDLE UniqueProcessId, InheritedFromUniqueProcessId;
    ULONG HandleCount, SessionId;
    ULONG_PTR UniqueProcessKey;
    SIZE_T PeakVirtualSize, VirtualSize;
    ULONG PageFaultCount;
    SIZE_T PeakWorkingSetSize, WorkingSetSize, QuotaPeakPagedPoolUsage, QuotaPagedPoolUsage,
        QuotaPeakNonPagedPoolUsage, QuotaNonPagedPoolUsage, PagefileUsage, PeakPagefileUsage, PrivatePageCount;
    LARGE_INTEGER ReadOperationCount, WriteOperationCount, OtherOperationCount, ReadTransferCount, WriteTransferCount,
        OtherTransferCount;
    SYS_THREAD Threads[1];
} SYS_PROCESS;
typedef NTSTATUS_T(NTAPI *query_system_fn)(ULONG, PVOID, ULONG, PULONG);
typedef NTSTATUS_T(NTAPI *query_thread_fn)(HANDLE, ULONG, PVOID, ULONG, PULONG);
typedef HRESULT(WINAPI *describe_fn)(HANDLE, PWSTR *);

#define MAXT 512
#define NREASON 64
typedef struct {
    DWORD tid;
    int seen_first, seen_last;
    ULONG cs0, cs1;
    ULONGLONG cyc0, cyc1, ut0, ut1;
    int have_cyc0, have_cyc1;
    unsigned running, ready, other_state, ticks;
    unsigned reason[NREASON];
    char name[96];
    char start[128];
} T;
static T s_t[MAXT];
static int s_n;
static query_system_fn s_qsi;
static query_thread_fn s_qit;
static describe_fn s_describe;
static BYTE *s_buf;
static ULONG s_cap = 8u << 20;

static T *find(DWORD tid)
{
    for (int i = 0; i < s_n; i++)
        if (s_t[i].tid == tid)
            return &s_t[i];
    if (s_n == MAXT)
        return NULL;
    memset(&s_t[s_n], 0, sizeof s_t[s_n]);
    s_t[s_n].tid = tid;
    return &s_t[s_n++];
}

static SYS_PROCESS *snapshot(DWORD pid)
{
    for (;;) {
        ULONG need = 0;
        NTSTATUS_T st = s_qsi(5 /* SystemProcessInformation */, s_buf, s_cap, &need);
        if (st == (NTSTATUS_T)0xC0000004L /* STATUS_INFO_LENGTH_MISMATCH */) {
            s_cap = need + (1u << 20);
            free(s_buf);
            s_buf = (BYTE *)malloc(s_cap);
            continue;
        }
        if (st < 0)
            return NULL;
        break;
    }
    for (BYTE *p = s_buf;;) {
        SYS_PROCESS *sp = (SYS_PROCESS *)p;
        if ((DWORD)(ULONG_PTR)sp->UniqueProcessId == pid)
            return sp;
        if (!sp->NextEntryOffset)
            return NULL;
        p += sp->NextEntryOffset;
    }
}

static void cycles(T *t, int last)
{
    HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, t->tid);
    if (!h)
        return;
    ULONG64 c = 0;
    if (QueryThreadCycleTime(h, &c)) {
        if (last)
            t->cyc1 = c, t->have_cyc1 = 1;
        else
            t->cyc0 = c, t->have_cyc0 = 1;
    }
    if (last && !t->name[0] && s_describe) {
        PWSTR w = NULL;
        if (SUCCEEDED(s_describe(h, &w)) && w) {
            WideCharToMultiByte(CP_UTF8, 0, w, -1, t->name, (int)sizeof t->name - 1, NULL, NULL);
            LocalFree(w);
        }
        for (char *q = t->name; *q; q++)
            if (*q == '\t' || *q == '\n')
                *q = ' ';
    }
    CloseHandle(h);
}

static void start_of(T *t, HANDLE proc, HMODULE *mods, int nmods)
{
    HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION | THREAD_QUERY_INFORMATION, FALSE, t->tid);
    if (!h)
        h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, t->tid);
    if (!h)
        return;
    ULONG_PTR a = 0;
    if (s_qit && s_qit(h, 9 /* ThreadQuerySetWin32StartAddress */, &a, sizeof a, NULL) >= 0 && a) {
        snprintf(t->start, sizeof t->start, "0x%llx", (unsigned long long)a);
        for (int i = 0; i < nmods; i++) {
            MODULEINFO mi;
            if (!GetModuleInformation(proc, mods[i], &mi, sizeof mi))
                continue;
            ULONG_PTR b = (ULONG_PTR)mi.lpBaseOfDll;
            if (a >= b && a < b + mi.SizeOfImage) {
                char base[MAX_PATH] = "";
                GetModuleBaseNameA(proc, mods[i], base, sizeof base);
                snprintf(t->start, sizeof t->start, "%s+0x%llx", base, (unsigned long long)(a - b));
                break;
            }
        }
    }
    CloseHandle(h);
}

static const char *reason_name(int r)
{
    switch (r) {
    case 0: return "Executive";
    case 4: return "Delay";
    case 5: return "Suspended";
    case 6: return "UserRequest";
    case 11: return "WrDelay";
    case 13: return "WrUserRequest";
    case 15: return "WrQueue";
    case 16: return "WrLpcReceive";
    case 17: return "WrLpcReply";
    case 21: return "WrKeyedEvent";
    case 27: return "WrResource";
    case 28: return "WrPushLock";
    case 33: return "WrYield";
    case 37: return "WrAlertByThreadId";
    default: return NULL;
    }
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "threadcpu PID SECONDS [TICK_MS]\n");
        return 2;
    }
    const DWORD pid = (DWORD)strtoul(argv[1], NULL, 10);
    const double secs = atof(argv[2]);
    const int tick = argc > 3 ? atoi(argv[3]) : 25;
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    s_qsi = (query_system_fn)(void *)GetProcAddress(nt, "NtQuerySystemInformation");
    s_qit = (query_thread_fn)(void *)GetProcAddress(nt, "NtQueryInformationThread");
    s_describe = (describe_fn)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadDescription");
    s_buf = (BYTE *)malloc(s_cap);
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!proc)
        proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc || !s_qsi) {
        fprintf(stderr, "threadcpu: cannot open process %lu (error %lu)\n", (unsigned long)pid, GetLastError());
        return 1;
    }
    /* the ticks on a high-resolution timer of this process's own (no timeBeginPeriod: the system's timer is left as it is) */
    HANDLE timer = CreateWaitableTimerExW(NULL, NULL, 0x2 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
    LARGE_INTEGER f, q0, q1;
    QueryPerformanceFrequency(&f);
    ULONG64 pc0 = 0, pc1 = 0;
    QueryProcessCycleTime(proc, &pc0);
    FILETIME si0, sk0, su0, si1, sk1, su1;   /* (the PC's load over the stretch: GetSystemTimes, every CPU) */
    GetSystemTimes(&si0, &sk0, &su0);
    SYS_PROCESS *sp = snapshot(pid);
    if (!sp) {
        fprintf(stderr, "threadcpu: process %lu not in the system's list\n", (unsigned long)pid);
        return 1;
    }
    for (ULONG i = 0; i < sp->NumberOfThreads; i++) {
        T *t = find((DWORD)(ULONG_PTR)sp->Threads[i].UniqueThread);
        if (!t)
            continue;
        t->seen_first = 1;
        t->cs0 = sp->Threads[i].ContextSwitches;
        t->ut0 = (ULONGLONG)sp->Threads[i].UserTime.QuadPart + (ULONGLONG)sp->Threads[i].KernelTime.QuadPart;
        cycles(t, 0);
    }
    QueryPerformanceCounter(&q0);
    const unsigned long long tsc0 = __rdtsc();
    int ticks = 0;
    for (;;) {
        LARGE_INTEGER due;
        due.QuadPart = -(LONGLONG)tick * 10000;
        if (timer && SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE))
            WaitForSingleObject(timer, INFINITE);
        else
            Sleep((DWORD)tick);
        QueryPerformanceCounter(&q1);
        const double el = (double)(q1.QuadPart - q0.QuadPart) / (double)f.QuadPart;
        sp = snapshot(pid);
        if (!sp)
            break;
        ticks++;
        for (ULONG i = 0; i < sp->NumberOfThreads; i++) {
            const SYS_THREAD *st = &sp->Threads[i];
            T *t = find((DWORD)(ULONG_PTR)st->UniqueThread);
            if (!t)
                continue;
            t->ticks++;
            if (st->ThreadState == 2)
                t->running++;
            else if (st->ThreadState == 1 || st->ThreadState == 7 || st->ThreadState == 3)
                t->ready++;
            else if (st->ThreadState == 5)
                t->reason[st->WaitReason < NREASON ? st->WaitReason : NREASON - 1]++;
            else
                t->other_state++;
            t->cs1 = st->ContextSwitches;
            t->ut1 = (ULONGLONG)st->UserTime.QuadPart + (ULONGLONG)st->KernelTime.QuadPart;
            t->seen_last = ticks;
        }
        if (el >= secs)
            break;
    }
    QueryPerformanceCounter(&q1);
    const unsigned long long tsc1 = __rdtsc();
    const double el = (double)(q1.QuadPart - q0.QuadPart) / (double)f.QuadPart;
    const double tsc_per_s = (double)(tsc1 - tsc0) / el;
    QueryProcessCycleTime(proc, &pc1);
    GetSystemTimes(&si1, &sk1, &su1);
#define FT(x) ((double)(((ULONGLONG)(x).dwHighDateTime << 32) | (x).dwLowDateTime))
    const double busy = (FT(sk1) - FT(sk0)) + (FT(su1) - FT(su0)) - (FT(si1) - FT(si0)), all = (FT(sk1) - FT(sk0)) + (FT(su1) - FT(su0));
    SYSTEM_INFO sys;
    GetSystemInfo(&sys);
    HMODULE mods[1024];
    DWORD got = 0;
    int nmods = 0;
    if (EnumProcessModulesEx(proc, mods, sizeof mods, &got, LIST_MODULES_ALL))
        nmods = (int)(got / sizeof(HMODULE));
    for (int i = 0; i < s_n; i++) {
        if (s_t[i].seen_last == ticks)
            cycles(&s_t[i], 1);
        start_of(&s_t[i], proc, mods, nmods);
    }
    /* sort by cycles over the stretch (a thread born inside it counts from 0) */
    for (int i = 0; i < s_n; i++)
        for (int j = i + 1; j < s_n; j++) {
            const ULONGLONG a = s_t[i].have_cyc1 ? s_t[i].cyc1 - s_t[i].cyc0 : 0, b = s_t[j].have_cyc1 ? s_t[j].cyc1 - s_t[j].cyc0 : 0;
            if (b > a) {
                T x = s_t[i];
                s_t[i] = s_t[j], s_t[j] = x;
            }
        }
    printf("# threadcpu pid %lu: %.2f s, %d ticks of %d ms, TSC %.0f MHz\n", (unsigned long)pid, el, ticks, tick, tsc_per_s / 1e6);
    printf("tid\tname\tstart\tcpu_ms_per_s\ttimes_ms_per_s\twakes_per_s\trun%%\tready%%\twaits\n");
    double sum = 0;
    for (int i = 0; i < s_n; i++) {
        T *t = &s_t[i];
        const double cyc = t->have_cyc1 ? (double)(t->cyc1 - t->cyc0) : 0;
        const double ms = cyc / tsc_per_s * 1000.0 / el;
        sum += ms;
        const double times = (double)(t->ut1 - t->ut0) / 1e4 / el;
        const double wakes = (double)(t->cs1 - t->cs0) / el;
        char waits[512] = "";
        size_t w = 0;
        for (int r = 0; r < NREASON; r++) {
            if (!t->reason[r])
                continue;
            const char *n = reason_name(r);
            char nb[16];
            if (!n)
                snprintf(nb, sizeof nb, "r%d", r), n = nb;
            w += (size_t)snprintf(waits + w, sizeof waits - w, "%s%s %.0f%%", w ? ", " : "", n,
                                  100.0 * t->reason[r] / (t->ticks ? t->ticks : 1));
            if (w >= sizeof waits)
                break;
        }
        printf("%lu\t%s\t%s\t%.2f\t%.1f\t%.0f\t%.0f\t%.0f\t%s%s\n", (unsigned long)t->tid, t->name[0] ? t->name : "-",
               t->start[0] ? t->start : "-", ms, times, wakes, 100.0 * t->running / (t->ticks ? t->ticks : 1),
               100.0 * t->ready / (t->ticks ? t->ticks : 1), waits, t->seen_first ? "" : " (born in the stretch)");
    }
    printf("# process: %.2f ms CPU a second (cycles), threads summed %.2f; %d threads\n",
           (double)(pc1 - pc0) / tsc_per_s * 1000.0 / el, sum, s_n);
    printf("# load: the PC's CPUs %.0f%% busy over the stretch (%lu logical CPUs: %.1f of them)\n", all > 0 ? 100.0 * busy / all : 0.0,
           (unsigned long)sys.dwNumberOfProcessors, all > 0 ? busy / all * sys.dwNumberOfProcessors : 0.0);
    return 0;
}
