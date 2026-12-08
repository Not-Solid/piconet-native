/* app_input_adapter.c: the GameCube adapter (the Wii U adapter's USB protocol, 057e:0337; the owner's Lossless adapter)
 * over SDL's hidapi (the SDL aurora-present carries: its libusb-backed hidapi, the one SDL's own GameCube driver opens
 * it with).
 *
 *   the scan    while a port is set to the adapter and it is not open: an attempt every half second. This is the
 *               launcher's hand-off: its controller helper holds the adapter while no game runs and lets go as a game
 *               starts (ControllerHelper.HoldForGame); the game keeps trying until it has it.
 *   the reports one input report (0x21, 37 bytes) a poll carries the four channels: each 9 bytes from 1 + 9 x the
 *               channel, its type byte (a controller when bit 4 or 5 is set: bit 4 wired, bit 5 wireless), two button
 *               bytes, the main stick x y, the C-stick x y, L, R. The start is the one byte 0x13, a rumble write 0x11 and
 *               the four channels' motors (SDL's GameCube HIDAPI driver, SDL_hidapi_gamecube.c, zlib: the protocol's
 *               facts; the vectors adapter_reports.tsv and adapter_io.tsv). A controller new in a channel asks for its
 *               origin in that report's status (SPEC-input.md "The GameCube adapter").
 *   a failure   a read that fails closes it; the scan opens it again
 *   the thread  (nogxF) the scan's open, the start byte, the rumble writes and the close are the adapter's own thread's
 *               ("the adapter's thread", below); the game's thread asks and reads
 *   presence    (adapter-scan) "is one plugged in?" (a first start's port 1, app_input_adapter_present) is the thread's
 *               HID enumeration each half second while asked (a second after the last ask), published as not known
 *               yet / no / yes: the game's thread never enumerates (0.7.32 did, every frame of a first start)
 *
 * SDL_JOYSTICK_HIDAPI_GAMECUBE=0 (agents' runs, the house rule: the owner's adapter is never taken) forbids it here too.
 *
 * APP_INPUT_FAKE_ADAPTER (tests; no USB is touched, SDL_JOYSTICK_HIDAPI_GAMECUBE=0 or not): an adapter that is
 * always plugged in, opened and closed as the real one, whose four channels follow a script: "FIELD:CHAN:BUTTONS,..."
 * (CHAN 1-4; BUTTONS the GameCube status word in hex, APP_PAD_*, or - for no controller in that channel), each step
 * from its field (app_frame_number) until the channel's next; a channel never named has no controller. Sticks at rest.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif

#include "app_input_int.h"
#include "entry_cpu.h"   /* (app_start_test_adapter_scan: APP_TEST_ADAPTER_SCAN latched at the start) */

#define VID 0x057e
#define PID 0x0337
#define PAYLOAD 37

int app_input_adapter_forbidden;
static SDL_hid_device *s_dev;   /* (the game's thread) the open adapter it reads, taken from the adapter's thread */
static int s_said_scan, s_said_forbidden;
static char s_error[256];   /* why the last open failed: "" none there */
static uint64_t s_payloads, s_bad;
static app_adapter_stats s_win, s_all;   /* (the game's thread) the read counted: the last 10 s, and since the open */
static char s_way[96];                    /* (the game's thread) the open's driver word */

enum { TYPE_NONE, TYPE_WIRED, TYPE_WIRELESS };
static struct {
    int type;
    int is_new;
    app_gcpad status, origin;
} s_port[4];
static uint8_t s_rumble[4];

static void payload(const uint8_t *data);
/* the fake adapter (APP_INPUT_FAKE_ADAPTER, above) */
uint64_t app_frame_number(void);
static struct { uint64_t field; int chan; int buttons; } *s_fake;   /* buttons -1: no controller */
static int s_fake_n = -1, s_fake_open;
static int fake_on(void)
{
    if (s_fake_n < 0) {
        s_fake_n = 0;
        const char *t = getenv("APP_INPUT_FAKE_ADAPTER");
        for (const char *c = t; c && *c;) {
            unsigned long long f;
            int ch, n = 0;
            char b[16];
            if (sscanf(c, "%llu:%d:%15[0-9A-Fa-fx-]%n", &f, &ch, b, &n) == 3 && ch >= 1 && ch <= 4) {
                void *m = realloc(s_fake, sizeof *s_fake * (size_t)(s_fake_n + 1));
                if (!m)
                    break;
                s_fake = m;
                s_fake[s_fake_n].field = f, s_fake[s_fake_n].chan = ch - 1;
                s_fake[s_fake_n].buttons = b[0] == '-' ? -1 : (int)strtol(b, NULL, 16);
                s_fake_n++;
            }
            c = strchr(c + (n > 0 ? n : 0), ',');
            c = c ? c + 1 : NULL;
        }
        if (t && *t)
            app_say("input: APP_INPUT_FAKE_ADAPTER: a GameCube adapter of the test's own (%d steps), no USB", s_fake_n);
    }
    return s_fake_n > 0;
}
/* the fake's payload: the channels' states at this field, as a 37-byte payload would give them */
static void fake_payload(void)
{
    const uint64_t field = app_frame_number();
    uint8_t data[PAYLOAD];
    memset(data, 0, sizeof data);
    data[0] = 0x21;
    for (int chan = 0; chan < 4; chan++) {
        int b = -1;
        for (int i = 0; i < s_fake_n; i++)
            if (s_fake[i].chan == chan && s_fake[i].field <= field)
                b = s_fake[i].buttons;
        uint8_t *c = data + 1 + 9 * chan;
        if (b < 0)
            continue;
        c[0] = 0x10;   /* wired */
        static const uint16_t bits1[8] = {APP_PAD_A, APP_PAD_B, APP_PAD_X, APP_PAD_Y,
                                          APP_PAD_LEFT, APP_PAD_RIGHT, APP_PAD_DOWN, APP_PAD_UP};
        static const uint16_t bits2[4] = {APP_PAD_START, APP_PAD_Z, APP_PAD_R, APP_PAD_L};
        for (int i = 0; i < 8; i++)
            if (b & bits1[i])
                c[1] |= (uint8_t)(1u << i);
        for (int i = 0; i < 4; i++)
            if (b & bits2[i])
                c[2] |= (uint8_t)(1u << i);
        c[3] = c[4] = c[5] = c[6] = 0x80;
    }
    payload(data);
}
/* APP_INPUT_FAKE_ADAPTER_STATE="FIELD:WORD,..." (with APP_INPUT_FAKE_ADAPTER; tests of the ports page's adapter card):
 * the fake adapter's state from each field: open (as before), gone (not plugged in), nodriver (plugged in, WinUSB's
 * driver missing: SDL's "not supported"), inuse (another program holds it: "access denied"). 0 open, 1 gone, 2
 * nodriver, 3 inuse */
static int fake_state(void)
{
    static const char *t = (const char *)1;
    if (t == (const char *)1)
        t = getenv("APP_INPUT_FAKE_ADAPTER_STATE");
    int st = 0;
    const uint64_t field = app_frame_number();
    for (const char *c = t; c && *c;) {
        char *e;
        const unsigned long long f = strtoull(c, &e, 10);
        if (e == c || *e != ':')
            break;
        if (f <= field)
            st = !strncmp(e + 1, "gone", 4) ? 1 : !strncmp(e + 1, "nodriver", 8) ? 2 : !strncmp(e + 1, "inuse", 5) ? 3 : 0;
        c = strchr(e, ',');
        c = c ? c + 1 : NULL;
    }
    return st;
}
static int is_open(void) { return s_dev != NULL || (s_fake_open && fake_state() == 0); }

static double now_s(void)
{
#ifdef _WIN32
    LARGE_INTEGER c, f;
    QueryPerformanceCounter(&c);
    QueryPerformanceFrequency(&f);
    return (double)c.QuadPart / (double)f.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
#endif
}

/* APP_TEST_ADAPTER_SCAN (entry_cpu.h app_start_test_adapter_scan): the presence scan in a hidden run, against a VID:PID
 * that is not the adapter's; never an open (app_input_adapter_forbidden stays set) */
static int test_scan(unsigned *vid, unsigned *pid)
{
    static int asked = -1;
    static unsigned v, p;
    if (asked < 0)
        asked = app_start_test_adapter_scan(&v, &p);
    if (vid)
        *vid = asked ? v : VID, *pid = asked ? p : PID;
    return asked;
}


int app_input_adapter_open(void) { return is_open(); }
const char *app_input_adapter_error(void)
{
    if (fake_on() && fake_state() >= 2)
        return fake_state() == 2 ? "not supported" : "access denied";
    return s_error;
}

/* ---- the adapter's thread (nogxF; the owner, 2026-11-22: "Hitting the wall sometimes drops the FPS down to 20-30") ----
 * Every USB call that can take time is this thread's, never the game's: the scan's open (two whole HID enumerations when
 * the adapter is not there: 45-57 ms of the game's frame twice a second in the owner's log), the start byte, each rumble
 * write (a synchronous transfer in SDL's hidapi, up to its timeout, at every change of a motor: frame after frame against
 * a wall) and the close with its stop of the motors. The game's thread only asks (what is wanted, the latest four motor
 * bytes, a close) and takes what the thread hands over (the open device, or why an open failed). It still READS the device
 * itself: those reads never waited (hid_read_timeout with 0), so the pad's input is the same payload in the same frame as
 * before. Asleep on its condition while there is nothing to do: until woken when no port wants the adapter or it is open
 * with no motor to change; until the next attempt (half a second, two for the ports page) while it is wanted and not there.
 * SDL's hidapi shares nothing between the two threads here (its errors go through SDL_SetError, a thread's own:
 * hidapi/windows/hid.c register_string_error_to_buffer), and SDL's own rumble thread writes a device its main thread reads. */
#ifdef _WIN32
static CRITICAL_SECTION s_mx;
static CONDITION_VARIABLE s_cv, s_done;
static void mx_init(void) { InitializeCriticalSection(&s_mx), InitializeConditionVariable(&s_cv), InitializeConditionVariable(&s_done); }
static void mx_lock(void) { EnterCriticalSection(&s_mx); }
static void mx_unlock(void) { LeaveCriticalSection(&s_mx); }
static void wake_thread(void) { WakeConditionVariable(&s_cv); }
static void wake_done(void) { WakeAllConditionVariable(&s_done); }
/* (s_mx held) asleep until woken, ms at most (ms < 0: until woken) */
static void sleep_thread(double ms) { SleepConditionVariableCS(&s_cv, &s_mx, ms < 0 ? INFINITE : (DWORD)(ms + 1.0)); }
static void sleep_done(double ms) { SleepConditionVariableCS(&s_done, &s_mx, (DWORD)(ms + 1.0)); }
#else
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_cv = PTHREAD_COND_INITIALIZER, s_done = PTHREAD_COND_INITIALIZER;
static void mx_init(void) {}
static void mx_lock(void) { pthread_mutex_lock(&s_mx); }
static void mx_unlock(void) { pthread_mutex_unlock(&s_mx); }
static void wake_thread(void) { pthread_cond_signal(&s_cv); }
static void wake_done(void) { pthread_cond_broadcast(&s_done); }
static void sleep_on(pthread_cond_t *cv, double ms)
{
    if (ms < 0) {
        pthread_cond_wait(cv, &s_mx);
        return;
    }
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    const long long ns = (long long)t.tv_nsec + (long long)((ms + 1.0) * 1e6);
    t.tv_sec += (time_t)(ns / 1000000000ll), t.tv_nsec = (long)(ns % 1000000000ll);
    pthread_cond_timedwait(cv, &s_mx, &t);
}
static void sleep_thread(double ms) { sleep_on(&s_cv, ms); }
static void sleep_done(double ms) { sleep_on(&s_done, ms); }
#endif
/* what the two threads share (under s_mx) */
static struct {
    int on;                     /* the thread is made (the game's thread's own word) */
    int want;                   /* 0 no port wants the adapter, 1 wanted, 2 the ports page's wait for a press: a slower look */
    int close_ask;              /* the game's thread reads it no longer: its motors stopped, closed */
    SDL_hid_device *dev;        /* open: the thread's to write and to close */
    int handed;                 /* opened and not taken by the game's thread yet */
    int start_bad;              /* (an open's) the start byte was not written: start_why */
    int failed;                 /* an open failed since the game's thread last looked: why, error */
    uint8_t rumble[4], sent[4]; /* the motors' bytes asked, and those last written */
    char why[256], error[256], start_why[256];
    char way[96];               /* (an open's) which driver it was opened through: app_adapter_way */
    double scan_until;          /* (the game's) the presence scan is wanted until then (now_s): app_input_adapter_present */
    double scan_next;           /* the thread's next presence scan (now_s): each half second; the start's scan sets the first */
    int idle;                   /* the thread sleeps with nothing to do (no timeout): a new ask wakes it */
    int present;                /* (the thread's) -1 not known yet, 0 not plugged in, 1 plugged in: its last scan or open */
    uint64_t scans, slow;       /* the thread's HID enumerations, and those over 5 ms */
    double scan_ms, scan_max, slow_last_ms;
} A;
static uint64_t s_g_enums;      /* HID enumerations made on the game's thread after the start's: none (the proof line's 0) */
static int s_at_start;          /* (the game's thread) the start's one scan is being made: counted as the start's */
static uint64_t s_start_enums;  /* the start's scans (app_input_adapter_start_scan: one), and their time */
static double s_start_ms;
static int s_want_g;            /* (the game's thread) what it last asked for */

#ifdef _WIN32
static DWORD s_thread_id;
static int on_thread(void) { return A.on && GetCurrentThreadId() == s_thread_id; }
#else
static pthread_t s_thread_id;
static int on_thread(void) { return A.on && pthread_equal(pthread_self(), s_thread_id); }
#endif
/* one HID enumeration of VID:PID: 1 found (plugged in), 0 not. The thread's (nothing held): counted with its time; one on
 * any other thread is counted as the game's (the proof line: there are none) */
static int enumerate(unsigned vid, unsigned pid)
{
    const int mine = on_thread();
    const double t0 = now_s();
    SDL_hid_device_info *list = app_input_sdl_fns.hid_enumerate((unsigned short)vid, (unsigned short)pid);
    const double ms = (now_s() - t0) * 1e3;
    if (list)
        app_input_sdl_fns.hid_free_enumeration(list);
    if (!mine) {
        if (s_at_start)
            s_start_enums++, s_start_ms += ms;
        else
            s_g_enums++;
        return list != NULL;
    }
    mx_lock();
    A.scans++, A.scan_ms += ms;
    if (ms > A.scan_max)
        A.scan_max = ms;
    if (ms > 5.0)
        A.slow++, A.slow_last_ms = ms;
    mx_unlock();
    return list != NULL;
}

/* One attempt to open it (the thread's, nothing held; 256-byte buffers). Not opened: why = SDL's words, *present = it is
 * listed, error = why when it is there (another program holds it, no driver) else "". Opened: the start byte written
 * once (a failed write said by start_bad, start_why) */
#define CMD_START 0x13
static SDL_hid_device *open_once(char *why, char *error, int *start_bad, char *start_why, int *present, char *way)
{
    SDL_hid_device *dev = app_input_sdl_fns.hid_open(VID, PID, NULL);
    if (!dev) {
        snprintf(why, 256, "%s", app_input_sdl_fns.GetError());
        *present = enumerate(VID, PID);
        snprintf(error, 256, "%s", *present ? why : "");
        return NULL;
    }
    *present = 1;
    const SDL_hid_device_info *info = app_input_sdl_fns.hid_get_device_info ? app_input_sdl_fns.hid_get_device_info(dev) : NULL;
    snprintf(way, 96, "%s", app_adapter_way(info ? info->path : NULL));
    static const unsigned char start[1] = {CMD_START};
    if (app_input_sdl_fns.hid_write(dev, start, sizeof start) < 0) {
        *start_bad = 1;
        snprintf(start_why, 256, "%s", app_input_sdl_fns.GetError());
    }
    return dev;
}
static void adapter_thread_body(void)
{
    double next = 0;
    mx_lock();
    for (;;) {
        if (A.dev && (A.close_ask || (A.handed && !A.want))) {   /* every motor stopped, then closed */
            SDL_hid_device *dev = A.dev;
            mx_unlock();
            const unsigned char stop[5] = {0x11, 0, 0, 0, 0};
            app_input_sdl_fns.hid_write(dev, stop, sizeof stop);
            app_input_sdl_fns.hid_close(dev);
            mx_lock();
            A.dev = NULL, A.handed = 0, A.close_ask = 0;
            memset(A.rumble, 0, sizeof A.rumble), memset(A.sent, 0, sizeof A.sent);
            wake_done();
            continue;
        }
        if (A.close_ask) {   /* (nothing open) */
            A.close_ask = 0;
            wake_done();
            continue;
        }
        if (A.dev && memcmp(A.rumble, A.sent, sizeof A.sent) != 0) {   /* the latest bytes asked: one write */
            SDL_hid_device *dev = A.dev;
            const unsigned char out[5] = {0x11, A.rumble[0], A.rumble[1], A.rumble[2], A.rumble[3]};
            mx_unlock();
            app_input_sdl_fns.hid_write(dev, out, sizeof out);
            mx_lock();
            memcpy(A.sent, out + 1, sizeof A.sent);
            continue;
        }
        if (!A.dev && A.want) {
            const double t = now_s();
            if (t < next) {
                sleep_thread((next - t) * 1000.0);
                continue;
            }
            next = t + (A.want == 2 ? 2.0 : 0.5);   /* (only the ports page's wait for a press: a slower look) */
            char why[256] = "", error[256] = "", start_why[256] = "", way[96] = "";
            int start_bad = 0, present = 0;
            mx_unlock();
            SDL_hid_device *dev = open_once(why, error, &start_bad, start_why, &present, way);
            mx_lock();
            A.present = present;
            if (dev) {
                A.dev = dev, A.handed = 1, A.start_bad = start_bad;
                memcpy(A.start_why, start_why, sizeof A.start_why), memcpy(A.way, way, sizeof A.way);
                memset(A.rumble, 0, sizeof A.rumble), memset(A.sent, 0, sizeof A.sent);
            } else {
                A.failed = 1;
                memcpy(A.why, why, sizeof A.why), memcpy(A.error, error, sizeof A.error);
            }
            continue;
        }
        if (!A.dev && now_s() < A.scan_until) {   /* the presence scan (app_input_adapter_present): each half second */
            const double t = now_s();
            if (t < A.scan_next) {
                sleep_thread((A.scan_next - t) * 1000.0);
                continue;
            }
            A.scan_next = t + 0.5;
            unsigned vid, pid;
            test_scan(&vid, &pid);   /* (a hidden run's APP_TEST_ADAPTER_SCAN: another VID:PID, never opened) */
            mx_unlock();
            const int present = enumerate(vid, pid);
            mx_lock();
            A.present = present;
            continue;
        }
        A.idle = 1;
        sleep_thread(-1);   /* nothing to do: asleep until the game's thread asks */
        A.idle = 0;
    }
}
#ifdef _WIN32
static DWORD WINAPI adapter_thread(LPVOID u)
{
    (void)u;
    adapter_thread_body();
    return 0;
}
#else
static void *adapter_thread(void *u)
{
    (void)u;
    adapter_thread_body();
    return NULL;
}
#endif
/* (the game's thread) the thread made, once: 1 it runs */
static int thread_make(void)
{
    if (A.on)
        return 1;
    static int failed;
    if (failed)
        return 0;
    mx_init();
    A.present = -1;
#ifdef _WIN32
    HANDLE t = CreateThread(NULL, 0, adapter_thread, NULL, CREATE_SUSPENDED, &s_thread_id);
    if (!t) {
        failed = 1;
        return 0;
    }
    A.on = 1;
    ResumeThread(t);
    CloseHandle(t);
#else
    A.on = 1;   /* (before the thread runs: on_thread reads it; the id is set before any enumeration under s_mx) */
    mx_lock();
    if (pthread_create(&s_thread_id, NULL, adapter_thread, NULL) != 0) {
        A.on = 0, failed = 1;
        mx_unlock();
        return 0;
    }
    pthread_detach(s_thread_id);
    mx_unlock();
#endif
    app_say("input: the GameCube adapter's USB work (its presence scan, its open, its start, the motors, its close) on a "
            "thread of its own");
    return 1;
}

/* (the game's thread) what is wanted told to the thread, made at the first want */
static void ask(int want)
{
    if (!A.on) {
        if (!want)
            return;
        if (!thread_make())
            return;
    }
    if (want == s_want_g)
        return;
    s_want_g = want;
    mx_lock();
    A.want = want;
    wake_thread();
    mx_unlock();
}
/* (the game's thread) the presence scan kept on for another second (the thread made at the first ask; woken when asleep
 * with nothing to do), and what it last found: -1 not known yet, 0 not plugged in, 1 plugged in. Never waits on USB:
 * the lock is held by the thread only between its calls */
static int keep_scanning(void)
{
    if (!thread_make())
        return -1;
    const double t = now_s();
    mx_lock();
    A.scan_until = t + 1.0;
    if (A.idle)
        wake_thread();
    const int present = A.present;
    mx_unlock();
    return present;
}

/* (the game's thread, at a poll) a scan of the thread's over 5 ms: a [pad-time] line, the first and then one each 10 s at
 * most, with how many since */
static double said_slow(void)   /* (its clock read, the poll's too: 0 when the thread is not made) */
{
    static uint64_t said;
    static double said_at = -1e9;
    if (!A.on)
        return 0;
    mx_lock();
    const uint64_t slow = A.slow, scans = A.scans;
    const double last = A.slow_last_ms, total = A.scan_ms;
    mx_unlock();
    const double t = now_s();
    if (slow == said || t - said_at < 10.0)
        return t;
    app_say("[pad-time] the adapter's thread, field %llu: a presence scan (a HID enumeration) %.2f ms; %llu over 5 ms since "
            "the last such line, the thread's %llu scans %.0f ms in all (none on the game's thread after the start)",
            (unsigned long long)app_frame_number(), last, (unsigned long long)(slow - said), (unsigned long long)scans, total);
    said = slow, said_at = t;
    return t;
}

/* SDL's start at a first start (app_input.c start_sdl, as 0.7.32): ONE presence scan on the game's thread, the answer
 * known from the first frame (SDL's own GameCube driver off before SDL opens anything when the adapter is there; port 1
 * the adapter at once), and the thread's answer seeded with it: every later look is the thread's */
int app_input_adapter_start_scan(void)
{
    if (fake_on())
        return fake_state() != 1;
    unsigned vid, pid;
    const int test = test_scan(&vid, &pid);   /* (a hidden run's APP_TEST_ADAPTER_SCAN: its VID:PID, never the adapter's) */
    if (!app_input_sdl_on || (app_input_adapter_forbidden && !test))
        return 0;
    if (s_dev)
        return 1;
    s_at_start = 1;
    const int found = enumerate(vid, pid);
    s_at_start = 0;
    if (thread_make()) {
        const double t = now_s();
        mx_lock();
        A.present = found;
        A.scan_until = t + 1.0, A.scan_next = t + 0.5;
        if (A.idle)
            wake_thread();
        mx_unlock();
    }
    return found;
}

/* StandardLayouts.FirstStart's question, "is an adapter plugged in?", after SDL's start: answered from the adapter's
 * thread's last scan (adapter_thread_body; the start's scan seeds it): the game's thread never enumerates. "Not known
 * yet" (only when SDL's start made no scan) is answered "no"; first_start asks every frame and moves port 1 to the
 * adapter when the thread's "yes" arrives */
int app_input_adapter_present(void)
{
    if (fake_on())
        return fake_state() != 1;
    if (!app_input_sdl_on || (app_input_adapter_forbidden && !test_scan(NULL, NULL)))
        return 0;
    if (s_dev)
        return 1;
    return keep_scanning() == 1;
}

void app_input_adapter_report(void)
{
    uint64_t scans = 0, slow = 0;
    double ms = 0, longest = 0;
    if (A.on) {
        mx_lock();
        scans = A.scans, slow = A.slow, ms = A.scan_ms, longest = A.scan_max;
        mx_unlock();
    }
    app_say("input: the GameCube adapter's presence scans (HID enumerations): the start's %llu (%.0f ms); the game's thread "
            "after the start %llu; the adapter's thread %llu (%.0f ms in all, the longest %.2f ms, %llu over 5 ms)%s",
            (unsigned long long)s_start_enums, s_start_ms, (unsigned long long)s_g_enums,
            (unsigned long long)scans, ms, longest, (unsigned long long)slow,
            test_scan(NULL, NULL) ? "; APP_TEST_ADAPTER_SCAN: a VID:PID that is not the adapter's" : "");
}

/* (the game's thread) the adapter read no longer: the thread stops its motors and closes it. `wait`: until it is closed
 * (the program's end, the helper's hand-over: three seconds at most), else not waited for (in play) */
static void let_go(int wait, int want_after)
{
    const int had = s_dev != NULL;
    s_dev = NULL;
    if (A.on) {
        s_want_g = want_after;
        mx_lock();
        A.want = want_after;
        if (A.dev) {
            A.close_ask = 1;
            wake_thread();
            const double until = now_s() + 3.0;
            while (wait && A.dev) {
                const double t = now_s();
                if (t >= until)
                    break;
                sleep_done((until - t) * 1000.0);
            }
        } else
            wake_thread();
        mx_unlock();
    }
    if (had) {
        memset(s_port, 0, sizeof s_port);
        memset(s_rumble, 0, sizeof s_rumble);
        char text[512];
        app_adapter_stats_text(&s_all, now_s(), s_way, text, sizeof text);
        app_say("input: the GameCube adapter closed (%llu payloads, %llu not read); while it was open: %s",
                (unsigned long long)s_payloads, (unsigned long long)s_bad, text);
    }
}

void app_input_adapter_close(void)
{
    if (s_fake_open) {
        s_fake_open = 0;
        memset(s_port, 0, sizeof s_port);
        app_say("input: the GameCube adapter closed (the test's own)");
        return;
    }
    let_go(1, 0);
}

/* (the game's thread, a poll with no open adapter) what the thread hands over: why its last attempt failed, the open device */
static void take(void)
{
    SDL_hid_device *dev = NULL;
    int failed = 0, start_bad = 0;
    char why[256], error[256], start_why[256];
    mx_lock();
    if (A.failed) {
        failed = 1, A.failed = 0;
        memcpy(why, A.why, sizeof why), memcpy(error, A.error, sizeof error);
    }
    if (A.dev && A.handed && !A.close_ask) {
        dev = A.dev, A.handed = 0, start_bad = A.start_bad;
        memcpy(start_why, A.start_why, sizeof start_why), memcpy(s_way, A.way, sizeof s_way);
    }
    mx_unlock();
    if (failed) {
        snprintf(s_error, sizeof s_error, "%s", error);
        if (!s_said_scan)
            app_say("input: the GameCube adapter is not there or in use (%s); trying every half second", why);
        s_said_scan = 1;
    }
    if (!dev)
        return;
    s_dev = dev;
    if (start_bad)
        app_say("input: the GameCube adapter's start was not written (%s)", start_why);
    memset(s_port, 0, sizeof s_port);
    memset(s_rumble, 0, sizeof s_rumble);
    s_said_scan = 0;
    s_error[0] = 0;
    memset(&s_win, 0, sizeof s_win), memset(&s_all, 0, sizeof s_all);
    s_win.since = s_all.since = now_s();
    app_say("input: the GameCube adapter is open (through %s)", s_way);
}

/* ---- the read counted (the coordinator's ask, 2026-12-06: a player's input delay with the adapter in Wii U mode).
 * Per poll of the game's (a field): how many new input reports it found. The adapter sends 125 a second, so a poll at
 * 59.94 a second finds two most of the time; a poll that finds none hands the game the previous report again (the stick
 * on screen older than the frame). Counted with no clock read of its own (said_slow's), no wait, no thread. ---- */
#define STATS_EVERY_S 10.0
void app_adapter_stats_poll(app_adapter_stats *s, int reports, int bad)
{
    s->polls++, s->reports += (uint64_t)reports, s->bad += (uint64_t)bad;
    if (reports == 0) {
        s->none++;
        if (++s->run > s->longest)
            s->longest = s->run;
    } else {
        s->run = 0;
        if (reports == 1)
            s->one++;
        else if (reports == 2)
            s->two++;
        else
            s->more++;
    }
}
void app_adapter_stats_text(const app_adapter_stats *s, double now, const char *way, char *out, size_t size)
{
    const double secs = now - s->since;
    snprintf(out, size,
             "%.1f reports a second (%llu in %.1f s); of %llu polls %llu found no new report (the pad state repeated), "
             "%llu exactly one, %llu two, %llu more than two; the longest run with no new report %llu polls; %llu "
             "reports refused as malformed; opened through %s",
             secs > 0 ? (double)s->reports / secs : 0.0, (unsigned long long)s->reports, secs, (unsigned long long)s->polls,
             (unsigned long long)s->none, (unsigned long long)s->one, (unsigned long long)s->two,
             (unsigned long long)s->more, (unsigned long long)s->longest, (unsigned long long)s->bad,
             way && way[0] ? way : "unknown");
}
/* which driver the adapter was opened through, from the device path SDL's hidapi gives: Windows' own HID driver's paths
 * are \\?\HID#...; the generic USB driver a player may have installed (WinUSB, read through libusb) gives a bus and
 * port path; Linux's hidraw /dev/hidraw*. Anything else, or no path: unknown */
const char *app_adapter_way(const char *path)
{
    if (!path || !path[0])
        return "unknown";
    if (!strncmp(path, "\\\\?\\", 4) && (strstr(path, "HID#") || strstr(path, "hid#")))
        return "Windows' own HID driver";
    if (!strncmp(path, "/dev/hidraw", 11))
        return "Linux's hidraw driver";
    if (path[0] >= '0' && path[0] <= '9' && strchr(path, ':') && !strchr(path, '\\'))
        return "the generic USB driver (WinUSB or libusb, installed for other programs)";
    return "unknown";
}

/* One input report into s_port's four channels (the game's thread) */
static void payload(const uint8_t *data)
{
    static const uint16_t bits1[8] = {APP_PAD_A, APP_PAD_B, APP_PAD_X, APP_PAD_Y,
                                      APP_PAD_LEFT, APP_PAD_RIGHT, APP_PAD_DOWN, APP_PAD_UP};
    static const uint16_t bits2[4] = {APP_PAD_START, APP_PAD_Z, APP_PAD_R, APP_PAD_L};
    for (int chan = 0; chan < 4; chan++) {
        const uint8_t *c = data + 1 + 9 * chan;
        const int type = (c[0] & 0x10) ? TYPE_WIRED : (c[0] & 0x20) ? TYPE_WIRELESS : TYPE_NONE;
        app_gcpad *st = &s_port[chan].status;
        memset(st, 0, sizeof *st);
        st->connected = 1;
        if (type == TYPE_NONE) {   /* app_pad.c makes this the console's "no controller" read */
            st->button = APP_PAD_ERR_STATUS;
            st->stick_x = st->stick_y = st->substick_x = st->substick_y = 0x80;
        } else {
            for (int i = 0; i < 8; i++)
                if (c[1] & (1u << i))
                    st->button |= bits1[i];
            for (int i = 0; i < 4; i++)
                if (c[2] & (1u << i))
                    st->button |= bits2[i];
            st->stick_x = c[3], st->stick_y = c[4], st->substick_x = c[5], st->substick_y = c[6];
            st->trigger_l = c[7], st->trigger_r = c[8];
        }
        /* a controller new in the channel (none there before): this report's reads ask for its origin */
        s_port[chan].is_new = type != TYPE_NONE && s_port[chan].type == TYPE_NONE;
        if (s_port[chan].is_new) {
            s_port[chan].origin = *st;
            app_say("input: GameCube adapter: a controller on port %d (type %02X)", chan + 1, c[0]);
        }
        s_port[chan].type = type;
    }
}

void app_input_adapter_input(int chan, app_gcpad *out)
{
    memset(out, 0, sizeof *out);
    out->connected = 1;
    out->stick_x = out->stick_y = out->substick_x = out->substick_y = 0x80;
    if (!is_open() || chan < 0 || chan > 3)
        return;
    if (!s_port[chan].status.connected) {   /* (no report yet: no controller) */
        out->button = APP_PAD_ERR_STATUS;
        return;
    }
    *out = s_port[chan].status;
    if (s_port[chan].is_new)
        out->button |= APP_PAD_GET_ORIGIN;
}

void app_input_adapter_output(int chan, int on, int allowed)
{
    if (!is_open() || !allowed || chan < 0 || chan > 3 || s_port[chan].type == TYPE_WIRELESS)
        return;
    const uint8_t v = on ? 1 : 0;
    if (s_rumble[chan] == v)
        return;
    s_rumble[chan] = v;
    if (!s_dev || !A.on)
        return;   /* (the fake adapter: no USB) */
    mx_lock();
    memcpy(A.rumble, s_rumble, sizeof A.rumble);
    wake_thread();
    mx_unlock();
}

void app_input_adapter_poll(int wanted)
{
    const double now = said_slow();
    if (fake_on()) {
        if (!wanted) {
            app_input_adapter_close();
            return;
        }
        if (!s_fake_open) {
            s_fake_open = 1;
            memset(s_port, 0, sizeof s_port);
            app_say("input: the GameCube adapter is open (the test's own)");
        }
        fake_payload();
        return;
    }
    if (!app_input_sdl_on)
        return;
    if (app_input_adapter_forbidden) {
        if (wanted && !s_said_forbidden)
            app_say("input: a port is set to the GameCube adapter, but SDL_JOYSTICK_HIDAPI_GAMECUBE=0: it is not opened");
        s_said_forbidden = 1;
        return;
    }
    if (!wanted) {
        if (s_dev || s_want_g)
            let_go(0, 0);   /* (not waited for: the thread stops the motors and closes it) */
        return;
    }
    ask(wanted);
    if (!A.on)
        return;
    if (!s_dev) {
        take();
        if (!s_dev)
            return;
    }
    uint8_t buf[64], last[PAYLOAD];
    int got = 0, bad = 0, n;
    while ((n = app_input_sdl_fns.hid_read_timeout(s_dev, buf, sizeof buf, 0)) > 0) {
        if (n != PAYLOAD || buf[0] != 0x21) {   /* (not an input report: not read) */
            s_bad++, bad++;
            continue;
        }
        memcpy(last, buf, PAYLOAD);
        got++;
        s_payloads++;
    }
    app_adapter_stats_poll(&s_win, got, bad), app_adapter_stats_poll(&s_all, got, bad);
    if (now - s_win.since >= STATS_EVERY_S) {   /* (the clock said_slow read above: none more) */
        char text[512];
        app_adapter_stats_text(&s_win, now, s_way, text, sizeof text);
        app_say("input: the GameCube adapter, the last %.0f s: %s", now - s_win.since, text);
        memset(&s_win, 0, sizeof s_win);
        s_win.since = now;
    }
    if (n < 0) {
        app_say("input: the GameCube adapter's read failed (%s): closed, to be opened again", app_input_sdl_fns.GetError());
        let_go(0, wanted);   /* (the thread closes it and, still wanted, looks for it again) */
        return;
    }
    if (got)
        payload(last);
}

int app_input_adapter_connected(int chan) { return is_open() && chan >= 0 && chan < 4 && s_port[chan].type != TYPE_NONE; }
/* a channel's buttons now (APP_PAD_*, 0 none or no controller), without taking its origin (a press on the ports page) */
uint16_t app_input_adapter_buttons(int chan)
{
    return app_input_adapter_connected(chan) ? (uint16_t)(s_port[chan].status.button & 0x1F7Fu) : 0;
}
