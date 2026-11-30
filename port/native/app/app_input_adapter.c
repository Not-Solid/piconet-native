/* app_input_adapter.c: the GameCube adapter (Wii U adapter protocol, 057e:0337; the owner's Lossless adapter), as the
 * recomp's Dolphin reads it (forks/recompcore Source/Core/InputCommon/GCAdapter.cpp), over SDL's hidapi in place of
 * libusb: the SDL aurora-present carries has the same libusb-backed hidapi SDL's own GameCube driver opens it with.
 *
 *   the scan    while a port is set to the adapter and it is not open: an attempt every half second
 *               (ScanThreadFunc's Setup, then SleepCurrentThread(500)). This is the launcher's hand-off: its controller
 *               helper holds the adapter while no game runs and lets go as a game starts (ControllerHelper.HoldForGame);
 *               the game keeps trying until it has it.
 *   the start   0x13 written once (the adapter then sends its 37-byte payloads)
 *   the reads   at each poll every payload waiting is taken (non-blocking), the last one kept: ProcessInputPayload
 *               (size 37, first byte 0x21; per channel: the type byte, two button bytes, the sticks, the triggers),
 *               a channel newly connected answers its origin once (PAD_GET_ORIGIN, GCAdapter::Input)
 *   rumble      0x11 and four motor bytes when a channel's command changed, none for a wireless controller
 *               (GCAdapter::Output), all four stopped when the adapter closes (ResetRumble)
 *   a failure   a read that fails closes it; the scan opens it again
 *   the thread  (nogxF) the scan's open, the start byte, the rumble writes and the close are the adapter's own thread's
 *               ("the adapter's thread", below); the game's thread asks and reads
 *
 * SDL_JOYSTICK_HIDAPI_GAMECUBE=0 (agents' runs, the house rule: the owner's adapter is never taken) forbids it here too.
 *
 * APP_INPUT_FAKE_ADAPTER (tests; no USB is touched, SDL_JOYSTICK_HIDAPI_GAMECUBE=0 or not): an adapter that is
 * always plugged in, opened and closed as the real one, whose four channels follow a script: "FIELD:CHAN:BUTTONS,..."
 * (CHAN 1-4; BUTTONS the GameCube status word in hex, APP_PAD_*, or - for no controller in that channel), each step
 * from its field (app_frame_number) until the channel's next; a channel never named has no controller. Sticks at rest.
 * SPDX-License-Identifier: GPL-3.0-or-later */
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

#define VID 0x057e
#define PID 0x0337
#define PAYLOAD 37

int app_input_adapter_forbidden;
static SDL_hid_device *s_dev;   /* (the game's thread) the open adapter it reads, taken from the adapter's thread */
static int s_said_scan, s_said_forbidden;
static char s_error[256];   /* why the last open failed: "" none there */
static uint64_t s_payloads, s_bad;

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

int app_input_adapter_present(void)
{
    if (fake_on())
        return fake_state() != 1;
    if (!app_input_sdl_on || app_input_adapter_forbidden)
        return 0;
    if (s_dev)
        return 1;
    SDL_hid_device_info *list = app_input_sdl_fns.hid_enumerate(VID, PID);
    const int found = list != NULL;
    if (list)
        app_input_sdl_fns.hid_free_enumeration(list);
    return found;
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
} A;
static int s_want_g;            /* (the game's thread) what it last asked for */

/* GCAdapter.cpp Setup: one attempt (the thread's, nothing held) */
static SDL_hid_device *open_once(char *why, char *error, int *start_bad, char *start_why)
{
    SDL_hid_device *dev = app_input_sdl_fns.hid_open(VID, PID, NULL);
    *start_bad = 0;
    if (!dev) {
        snprintf(why, 256, "%s", app_input_sdl_fns.GetError());
        /* (as app_input_adapter_present: plugged in and not opened = in use or no driver, its reason kept; else "") */
        SDL_hid_device_info *list = app_input_sdl_fns.hid_enumerate(VID, PID);
        snprintf(error, 256, "%s", list ? why : "");
        if (list)
            app_input_sdl_fns.hid_free_enumeration(list);
        return NULL;
    }
    const unsigned char start = 0x13;   /* the adapter's begin: payloads from here */
    if (app_input_sdl_fns.hid_write(dev, &start, 1) < 0) {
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
        if (A.dev && (A.close_ask || (A.handed && !A.want))) {   /* ResetRumble, then closed */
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
            char why[256] = "", error[256] = "", start_why[256] = "";
            int start_bad = 0;
            mx_unlock();
            SDL_hid_device *dev = open_once(why, error, &start_bad, start_why);
            mx_lock();
            if (dev) {
                A.dev = dev, A.handed = 1, A.start_bad = start_bad;
                memcpy(A.start_why, start_why, sizeof A.start_why);
                memset(A.rumble, 0, sizeof A.rumble), memset(A.sent, 0, sizeof A.sent);
            } else {
                A.failed = 1;
                memcpy(A.why, why, sizeof A.why), memcpy(A.error, error, sizeof A.error);
            }
            continue;
        }
        sleep_thread(-1);   /* nothing to do: asleep until the game's thread asks */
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
/* (the game's thread) what is wanted told to the thread, made at the first want */
static void ask(int want)
{
    if (!A.on) {
        if (!want)
            return;
        mx_init();
#ifdef _WIN32
        HANDLE t = CreateThread(NULL, 0, adapter_thread, NULL, 0, NULL);
        if (!t)
            return;
        CloseHandle(t);
#else
        pthread_t t;
        if (pthread_create(&t, NULL, adapter_thread, NULL) != 0)
            return;
        pthread_detach(t);
#endif
        A.on = 1;
        app_say("input: the GameCube adapter's USB work (its scan, its start, the motors, its close) on a thread of its own");
    }
    if (want == s_want_g)
        return;
    s_want_g = want;
    mx_lock();
    A.want = want;
    wake_thread();
    mx_unlock();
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
        app_say("input: the GameCube adapter closed (%llu payloads, %llu not read)", (unsigned long long)s_payloads,
                (unsigned long long)s_bad);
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
        memcpy(start_why, A.start_why, sizeof start_why);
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
    app_say("input: the GameCube adapter is open");
}

/* GCAdapter.cpp ProcessInputPayload */
static void payload(const uint8_t *data)
{
    for (int chan = 0; chan < 4; chan++) {
        const uint8_t *c = data + 1 + 9 * chan;
        const int type = (c[0] >> 4) & 1 ? TYPE_WIRED : (c[0] >> 5) & 1 ? TYPE_WIRELESS : TYPE_NONE;
        app_gcpad pad;
        memset(&pad, 0, sizeof pad);
        pad.connected = 1;
        pad.stick_x = pad.stick_y = pad.substick_x = pad.substick_y = 0x80;
        if (type != TYPE_NONE) {
            const uint8_t b1 = c[1], b2 = c[2];
            static const uint16_t bits1[8] = {APP_PAD_A, APP_PAD_B, APP_PAD_X, APP_PAD_Y,
                                              APP_PAD_LEFT, APP_PAD_RIGHT, APP_PAD_DOWN, APP_PAD_UP};
            static const uint16_t bits2[4] = {APP_PAD_START, APP_PAD_Z, APP_PAD_R, APP_PAD_L};
            for (int i = 0; i < 8; i++)
                if (b1 >> i & 1)
                    pad.button |= bits1[i];
            for (int i = 0; i < 4; i++)
                if (b2 >> i & 1)
                    pad.button |= bits2[i];
            pad.stick_x = c[3], pad.stick_y = c[4], pad.substick_x = c[5], pad.substick_y = c[6];
            pad.trigger_l = c[7], pad.trigger_r = c[8];
        } else
            pad.button = APP_PAD_ERR_STATUS;   /* not WantsDeterminism: no controller in that channel */
        if (type != TYPE_NONE && s_port[chan].type == TYPE_NONE) {
            app_say("input: GameCube adapter: a controller on port %d (type %02x)", chan + 1, c[0]);
            pad.button |= APP_PAD_GET_ORIGIN;
            s_port[chan].origin = pad;
            s_port[chan].is_new = 1;
        }
        s_port[chan].type = type;
        s_port[chan].status = pad;
    }
}

void app_input_adapter_poll(int wanted)
{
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
    int got = 0, n;
    while ((n = app_input_sdl_fns.hid_read_timeout(s_dev, buf, sizeof buf, 0)) > 0) {
        if (n != PAYLOAD || buf[0] != 0x21) {   /* "This can occur for a few frames on initialization" */
            s_bad++;
            continue;
        }
        memcpy(last, buf, PAYLOAD);
        got = 1;
        s_payloads++;
    }
    if (n < 0) {
        app_say("input: the GameCube adapter's read failed (%s): closed, to be opened again", app_input_sdl_fns.GetError());
        let_go(0, wanted);   /* (the thread closes it and, still wanted, looks for it again) */
        return;
    }
    if (got)
        payload(last);
}

void app_input_adapter_input(int chan, app_gcpad *out)
{
    memset(out, 0, sizeof *out);
    out->connected = 1;
    out->stick_x = out->stick_y = out->substick_x = out->substick_y = 0x80;
    if (!is_open() || chan < 0 || chan > 3)
        return;
    if (s_port[chan].is_new) {   /* "Return the origin state for the first input on a new connection" */
        s_port[chan].is_new = 0;
        *out = s_port[chan].origin;
        return;
    }
    *out = s_port[chan].status;
}

int app_input_adapter_connected(int chan) { return is_open() && chan >= 0 && chan < 4 && s_port[chan].type != TYPE_NONE; }
/* a channel's buttons now (APP_PAD_*, 0 none or no controller), without taking its origin (a press on the ports page) */
uint16_t app_input_adapter_buttons(int chan)
{
    return app_input_adapter_connected(chan) ? (uint16_t)(s_port[chan].status.button & 0x1F7Fu) : 0;
}

void app_input_adapter_output(int chan, int on, int allowed)
{
    if (!s_dev || !allowed || chan < 0 || chan > 3)
        return;
    const uint8_t command = on ? 1 : 0;
    if (command == s_rumble[chan] || s_port[chan].type == TYPE_WIRELESS)
        return;
    s_rumble[chan] = command;
    /* (nogxF) the latest bytes posted: the adapter's thread writes them (the write is a transfer that is waited for) */
    mx_lock();
    memcpy(A.rumble, s_rumble, sizeof A.rumble);
    wake_thread();
    mx_unlock();
}
