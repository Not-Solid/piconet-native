/* app_driver.c: the driver's connection in the program (app_driver.h; port/native/driver/PROTOCOL.md version 1;
 * handbook/driver.md).
 *
 *   start     --driver PORT and the key latched at the entry (entry_cpu.c app_start_driver_key): the dial to
 *             127.0.0.1:PORT (never a listener), the handshake (HMAC-SHA1, app_driver_proto.c), then the socket's
 *             thread. Any failure: `driver: ...` and the end, exit 78. It never runs undriven when asked to be driven.
 *   thread    the socket's: it only reads, cuts the bytes into lines and checks their framing (a line too long, not
 *             UTF-8, a NUL: the link's `fatal`), and queues them for the game's thread with the reply count they came
 *             after (`busy`: a line that came before the reply to the request before it). The game's thread writes the
 *             replies itself, whole lines, one writer at a time (an atomic flag the crash's and the hang's events try
 *             and never wait on).
 *   frame     app_driver_frame_on, on the game's thread at one place of app_frame: the frame just drawn (the tree's
 *             frame), then the requests. A request runs whole there, or over the frames it asks for (advance, wait,
 *             shot). The held clock: while no request needs frames the game stands here, pumping its window and
 *             named to the hang watch (no hang dump), until the next request. Held only in a lockstep run.
 *   end       the link ended after the handshake (the client closed, died, or sent what the framing cannot recover
 *             from): `driver: the connection ended: WHY` and app_driver_end, so app_frame ends the program its
 *             ordinary way (app_exit). `quit` is the window's own close. At the end (atexit) the `ending` event.
 *
 * What it changes: where input comes from (the pads through app_input.c's SDL virtual gamepads, the keyboard, typing
 * and pointer through the window's own queue) and nothing the program decides; what it reads (the tree, the state) is
 * the program's own state, never the game's memory by address.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE   /* (pthread_setname_np) */
#endif
#include "app_flow.h"
#include "app_report.h"
#include "app_driver.h"
#include "gfx.h"

#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <psapi.h>
typedef SOCKET sock_t;
#define SOCK_NONE INVALID_SOCKET
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
typedef int sock_t;
#define SOCK_NONE (-1)
#endif

#include "app_core.h"
#include "app_music.h"   /* the state's "sound" (app_sound_said) */
#include "app_tags.h"    /* the state's "tags" (app_tags_said) */
#include "app_driver_proto.h"
#include "app_input.h"
#include "app_launch.h"
#include "app_rt.h"
#include "app_sceneload.h"
#include "app_version.h"
#include "entry_cpu.h"
#include "gfx.h"
#include "menu_emblem_import.h"
#include "menu_online.h"
#include "menu_tree.h"
#include "menu_gx.h"
#include "sim_image.h"
#include "../net/net_lobby.h"

/* stb_image, PNG only, this file's own copy (static: its state is not the emblem import worker's, which decodes on its
 * own thread with menu_emblem_import.c's copy; eimp_decode also keeps at most 1024 a side). Shots only */
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_SIMD
#define STBI_MAX_DIMENSIONS 16384
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include "third_party/stb_image.h"
#pragma clang diagnostic pop

int app_driver_on, app_driver_end;

uint64_t app_frame_number(void);
uint64_t app_step_count(void);
int app_frames_on_clock(void);
extern int app_frame_unshown;
extern int app_window_closed;
int app_direct_race_is_practice(void);   /* app_direct.c: the race from the menu is a Practice's */
__attribute__((weak)) int menu_active(void);   /* menu.c: the menu is on (its camera follows the view's seat) */
void app_frame_perf_take(int reset, double *mean_ms, double *max_ms, uint64_t *long_frames, uint64_t *since);   /* app_main.c */
int app_png_write_rgb(FILE *f, const uint8_t *rgb, int w, int h);   /* app_setup.c */
void app_window_pump(void);
const char *app_build_line(void);
const char *app_build_commit(void);

#define HANDSHAKE_MS 10000
#define EXIT_REFUSED 78
enum { LINES = 256, ARENA = 6 << 20 };

/* ---- the log: one write a line, `driver: ` first ---- */
static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    char line[1200];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line + 8, sizeof line - 9, fmt, ap);
    va_end(ap);
    memcpy(line, "driver: ", 8);
    n = n < 0 ? 0 : n > (int)sizeof line - 10 ? (int)sizeof line - 10 : n;
    line[8 + n] = '\n', line[9 + n] = 0;
    fputs(line, stderr);
}

/* ---- a lock and a wake (the socket's thread to the game's) ---- */
#if defined(_WIN32)
static SRWLOCK s_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE s_wake = CONDITION_VARIABLE_INIT;
static void lock(void) { AcquireSRWLockExclusive(&s_lock); }
static void unlock(void) { ReleaseSRWLockExclusive(&s_lock); }
static void wake(void) { WakeAllConditionVariable(&s_wake); }
static void wait_ms(int ms) { SleepConditionVariableSRW(&s_wake, &s_lock, (DWORD)ms, 0); }   /* (locked) */
static double now_s(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
}
static int sock_error(void) { return WSAGetLastError(); }
static void sock_close(sock_t s) { closesocket(s); }
static void nap_ms(int ms) { Sleep((DWORD)ms); }
#else
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_wake = PTHREAD_COND_INITIALIZER;
static void lock(void) { pthread_mutex_lock(&s_lock); }
static void unlock(void) { pthread_mutex_unlock(&s_lock); }
static void wake(void) { pthread_cond_broadcast(&s_wake); }
static void wait_ms(int ms)
{
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_nsec += (long)ms * 1000000L;
    t.tv_sec += t.tv_nsec / 1000000000L, t.tv_nsec %= 1000000000L;
    pthread_cond_timedwait(&s_wake, &s_lock, &t);
}
static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
static int sock_error(void) { return errno; }
static void sock_close(sock_t s) { close(s); }
static void nap_ms(int ms)
{
    struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&t, NULL);
}
#endif

/* ---- the link ---- */
static sock_t s_sock = SOCK_NONE;
static uint8_t s_key[32];
static char s_rbuf[ADP_LINE_MOST + 2 + 65536];   /* the bytes read and not yet a line (the handshake's, then the thread's) */
static size_t s_rhave;
/* the lines read, for the game's thread (under s_lock) */
static struct { char *b; size_t n; uint64_t after; } s_lines[LINES];
static unsigned s_lines_in, s_lines_out;
static int s_dead;                 /* the link ended (under s_lock): s_dead_why says how; s_fatal: the framing's */
static int s_fatal;
static char s_dead_why[300];
static uint64_t s_replies;         /* the replies sent (the game's thread; read by the socket's under s_lock) */
static volatile int s_sending;     /* a writer is in send_line (the atomic flag; never waited on by a crash) */

static int set_timeout(sock_t s, int ms)
{
#if defined(_WIN32)
    DWORD t = (DWORD)ms;
    return setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&t, sizeof t) | setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&t, sizeof t);
#else
    struct timeval t = {ms / 1000, (ms % 1000) * 1000};
    return setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t) | setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t);
#endif
}
/* N bytes out, all of them (the link's own sends: the game's thread, or an event's thread that took the flag) */
static int send_raw(const char *b, size_t n)
{
    while (n) {
#if defined(_WIN32)
        const int k = send(s_sock, b, n > 1 << 20 ? 1 << 20 : (int)n, 0);
#else
        const ssize_t k = send(s_sock, b, n, MSG_NOSIGNAL);
#endif
        if (k <= 0)
            return -1;
        b += k, n -= (size_t)k;
    }
    return 0;
}
static void mark_dead(const char *why)
{
    lock();
    if (!s_dead)
        s_dead = 1, snprintf(s_dead_why, sizeof s_dead_why, "%s", why);
    unlock();
    wake();
}
/* one line to the client (its \n added): the game's thread, waiting for an event's writer to finish if one is in */
static int send_line(adp_out *o)
{
    if (o->over || o->failed) {
        say("a line to the client was %s (%zu bytes kept): not sent", o->over ? "longer than 4 MiB" : "not made (no memory)", o->n);
        return -1;
    }
    ao_raw(o, "\n");
    while (__atomic_exchange_n(&s_sending, 1, __ATOMIC_ACQUIRE))
        nap_ms(1);
    const int r = send_raw(o->b, o->n);
    __atomic_store_n(&s_sending, 0, __ATOMIC_RELEASE);
    if (r != 0) {
        char why[120];
        snprintf(why, sizeof why, "a send to the client failed (error %d)", sock_error());
        mark_dead(why);
    }
    return r;
}

/* ---- the handshake (the game's thread, before the first frame) ---- */
static double s_deadline;
static void refuse(const char *fmt, ...) __attribute__((format(printf, 1, 2), noreturn));
static void refuse(const char *fmt, ...)
{
    char w[700];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(w, sizeof w, fmt, ap);
    va_end(ap);
    say("%s; the program ends (exit code %d)", w, EXIT_REFUSED);
    if (s_sock != SOCK_NONE)
        sock_close(s_sock), s_sock = SOCK_NONE;
    memset(s_key, 0, sizeof s_key);
    app_exit(EXIT_REFUSED);
}
/* a line of the handshake, within the deadline: its length, -1 none (WHY says) */
static long hs_line(char *out, size_t cap, char *why, size_t why_n)
{
    for (;;) {
        char *nl = memchr(s_rbuf, '\n', s_rhave);
        if (nl) {
            const size_t n = (size_t)(nl - s_rbuf);
            if (n >= cap) {
                snprintf(why, why_n, "the client's handshake line is longer than %zu bytes", cap - 1);
                return -1;
            }
            memcpy(out, s_rbuf, n), out[n] = 0;
            memmove(s_rbuf, nl + 1, s_rhave - n - 1), s_rhave -= n + 1;
            return (long)n;
        }
        if (s_rhave >= cap) {
            snprintf(why, why_n, "the client's handshake line is longer than %zu bytes", cap - 1);
            return -1;
        }
        const double left = s_deadline - now_s();
        if (left <= 0) {
            snprintf(why, why_n, "the handshake was not done in %d s", HANDSHAKE_MS / 1000);
            return -1;
        }
        set_timeout(s_sock, (int)(left * 1000) + 1);
        const long k = (long)recv(s_sock, s_rbuf + s_rhave, (int)(sizeof s_rbuf - s_rhave), 0);
        if (k == 0) {
            snprintf(why, why_n, "the client closed the connection in the handshake");
            return -1;
        }
        if (k < 0) {
            const int e = sock_error();
#if defined(_WIN32)
            const int timed_out = e == WSAETIMEDOUT;
#else
            const int timed_out = e == EAGAIN || e == EWOULDBLOCK;
#endif
            if (timed_out || now_s() >= s_deadline)
                snprintf(why, why_n, "the handshake was not done in %d s (the client sent no whole line)", HANDSHAKE_MS / 1000);
            else
                snprintf(why, why_n, "the connection failed in the handshake (error %d)", e);
            return -1;
        }
        s_rhave += (size_t)k;
    }
}
static int random_hex(char *out, size_t bytes)
{
    uint8_t b[32];
    if (bytes > sizeof b)
        return -1;
#if defined(_WIN32)
    if (BCryptGenRandom(NULL, b, (ULONG)bytes, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        return -1;
#else
    FILE *f = fopen("/dev/urandom", "rb");
    const size_t got = f ? fread(b, 1, bytes, f) : 0;
    if (f)
        fclose(f);
    if (got != bytes)
        return -1;
#endif
    static const char d[] = "0123456789abcdef";
    for (size_t i = 0; i < bytes; i++)
        out[2 * i] = d[b[i] >> 4], out[2 * i + 1] = d[b[i] & 15];
    out[2 * bytes] = 0;
    return 0;
}
static unsigned long my_pid(void)
{
#if defined(_WIN32)
    return (unsigned long)GetCurrentProcessId();
#else
    return (unsigned long)getpid();
#endif
}
/* the dial: 127.0.0.1:port, bounded by the deadline (a closed port is refused at once; a listener that never answers
 * is the handshake's deadline) */
static void dial(int port)
{
#if defined(_WIN32)
    WSADATA wd;
    if (WSAStartup(MAKEWORD(2, 2), &wd) != 0)
        refuse("the network library did not start (error %d)", WSAGetLastError());
#endif
    s_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s_sock == SOCK_NONE)
        refuse("no socket could be made (error %d)", sock_error());
#if !defined(_WIN32)
    fcntl(s_sock, F_SETFD, FD_CLOEXEC);   /* (no program this one starts inherits it) */
#else
    SetHandleInformation((HANDLE)s_sock, HANDLE_FLAG_INHERIT, 0);
#endif
    const int one = 1;
    setsockopt(s_sock, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET, a.sin_port = htons((unsigned short)port), a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
#if defined(_WIN32)
    u_long nb = 1;
    ioctlsocket(s_sock, FIONBIO, &nb);
    int r = connect(s_sock, (struct sockaddr *)&a, sizeof a);
    if (r != 0 && WSAGetLastError() != WSAEWOULDBLOCK)
        refuse("nobody listens on 127.0.0.1:%d (the dial was refused at once: error %d)", port, WSAGetLastError());
    if (r != 0) {
        fd_set w, x;
        FD_ZERO(&w);
        FD_ZERO(&x);
        FD_SET(s_sock, &w);
        FD_SET(s_sock, &x);
        const double left = s_deadline - now_s();
        struct timeval t = {(long)left, (long)((left - (long)left) * 1e6)};
        r = select(0, NULL, &w, &x, &t);
        if (r == 0)
            refuse("the dial to 127.0.0.1:%d was not answered in %d s", port, HANDSHAKE_MS / 1000);
        int e = 0, el = sizeof e;
        getsockopt(s_sock, SOL_SOCKET, SO_ERROR, (char *)&e, &el);
        if (r < 0 || FD_ISSET(s_sock, &x) || e != 0)
            refuse("nobody listens on 127.0.0.1:%d (the dial was refused: error %d)", port, e ? e : WSAGetLastError());
    }
    nb = 0;
    ioctlsocket(s_sock, FIONBIO, &nb);
#else
    const int fl = fcntl(s_sock, F_GETFL);
    fcntl(s_sock, F_SETFL, fl | O_NONBLOCK);
    int r = connect(s_sock, (struct sockaddr *)&a, sizeof a);
    if (r != 0 && errno != EINPROGRESS)
        refuse("nobody listens on 127.0.0.1:%d (the dial was refused at once: %s)", port, strerror(errno));
    if (r != 0) {
        struct pollfd p = {s_sock, POLLOUT, 0};
        const double left = s_deadline - now_s();
        r = poll(&p, 1, left > 0 ? (int)(left * 1000) : 0);
        if (r == 0)
            refuse("the dial to 127.0.0.1:%d was not answered in %d s", port, HANDSHAKE_MS / 1000);
        int e = 0;
        socklen_t el = sizeof e;
        getsockopt(s_sock, SOL_SOCKET, SO_ERROR, &e, &el);
        if (r < 0 || e != 0)
            refuse("nobody listens on 127.0.0.1:%d (the dial was refused: %s)", port, strerror(e ? e : errno));
    }
    fcntl(s_sock, F_SETFL, fl);
#endif
}

/* ---- the socket's thread: lines in ---- */
static void reader_run(void)
{
    for (;;) {
        /* the whole lines first (the handshake's bytes after the auth line among them) */
        for (;;) {
            char *nl = memchr(s_rbuf, '\n', s_rhave);
            const size_t n = nl ? (size_t)(nl - s_rbuf) : s_rhave;
            const int code = n > ADP_LINE_MOST ? ADP_LINE_LONG : nl ? adp_line_check(s_rbuf, n) : ADP_LINE_OK;
            if (code != ADP_LINE_OK) {
                lock();
                s_fatal = 1;
                unlock();
                mark_dead(adp_line_why(code));
                return;
            }
            if (!nl)
                break;
            char *b = (char *)malloc(n + 1);
            lock();
            const int full = s_lines_in - s_lines_out >= LINES;
            if (b && !full) {
                memcpy(b, s_rbuf, n), b[n] = 0;
                s_lines[s_lines_in % LINES].b = b, s_lines[s_lines_in % LINES].n = n, s_lines[s_lines_in % LINES].after = s_replies;
                s_lines_in++;
            }
            unlock();
            if (!b || full) {
                free(b);
                lock();
                s_fatal = 1;
                unlock();
                mark_dead(full ? "more than 256 lines came with none answered" : "no memory for a line");
                return;
            }
            wake();
            memmove(s_rbuf, nl + 1, s_rhave - n - 1), s_rhave -= n + 1;
        }
        const long k = (long)recv(s_sock, s_rbuf + s_rhave, (int)(sizeof s_rbuf - s_rhave), 0);
        if (k <= 0) {
            char why[120];
            if (k == 0)
                snprintf(why, sizeof why, "the client closed the connection");
            else
                snprintf(why, sizeof why, "the connection failed (error %d)", sock_error());
            mark_dead(why);
            return;
        }
        s_rhave += (size_t)k;
    }
}
#if defined(_WIN32)
static DWORD WINAPI reader_thread(LPVOID unused)
{
    (void)unused;
    reader_run();
    return 0;
}
#else
static void *reader_thread(void *unused)
{
    (void)unused;
    pthread_setname_np(pthread_self(), "piconet-driver");   /* (a check finds it by name: /proc/PID/task/N/comm) */
    reader_run();
    return NULL;
}
#endif

/* ---- the program's state (PROTOCOL.md "State"), from its own state ---- */
/* the menu's images: the image service's slots in use and its pool (menu_gx.h, the health line's counts, read without
 * taking them) */
static void images(adp_out *o)
{
    menu_gx_image_count c;
    memset(&c, 0, sizeof c);
    menu_gx_image_counts(&c, 0);
    ao_raw(o, "\"images\":"), ao_int(o, c.in_use);
    ao_raw(o, ",\"images_pool\":"), ao_int(o, c.pool);
}
static void host_mb(adp_out *o)
{
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS_EX pm;
    memset(&pm, 0, sizeof pm);
    ao_raw(o, ",\"mem\":{");
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pm, sizeof pm)) {
        ao_raw(o, "\"host_mb\":");      /* the working set */
        ao_num(o, round((double)pm.WorkingSetSize / 1048576.0 * 10) / 10);
        ao_raw(o, ",\"commit_mb\":");   /* the private bytes committed (what counts against the commit limit) */
        ao_num(o, round((double)pm.PrivateUsage / 1048576.0 * 10) / 10);
        ao_raw(o, ",");
    }
    images(o);
    ao_raw(o, "}");
#else
    FILE *f = fopen("/proc/self/statm", "r");
    unsigned long size = 0, rss = 0, shared = 0, text = 0, lib = 0, data = 0;
    ao_raw(o, ",\"mem\":{");
    if (f && fscanf(f, "%lu %lu %lu %lu %lu %lu", &size, &rss, &shared, &text, &lib, &data) == 6) {
        const double page = (double)sysconf(_SC_PAGESIZE) / 1048576.0;
        ao_raw(o, "\"host_mb\":");      /* resident */
        ao_num(o, round((double)rss * page * 10) / 10);
        ao_raw(o, ",\"commit_mb\":");   /* data and stack (statm's data: what the process asked for, private) */
        ao_num(o, round((double)data * page * 10) / 10);
        ao_raw(o, ",");
    }
    if (f)
        fclose(f);
    images(o);
    ao_raw(o, "}");
#endif
}
/* the sound path's own numbers (app_music.h app_sound_said, published by app_sound.c from the heard output): Music On /
 * Off as the mixer has it, the music's two gains and the other voices' now, the level handed to the device, the game's
 * music voice's continuity (its advance since the start, the lists measured, stalls, jumps, the track word), a host
 * deck's place and its track's name (app_music_host_track) */
static double r4(double v) { return round(v * 10000.0) / 10000.0; }
static void sound(adp_out *o)
{
    app_sound_said d;
    memset(&d, 0, sizeof d);
    app_sound_said_get(&d);
    ao_raw(o, ",\"sound\":{\"music\":"), ao_bool(o, d.music_on);
    ao_raw(o, ",\"music_gain\":"), ao_num(o, r4(d.music));
    ao_raw(o, ",\"host_music_gain\":"), ao_num(o, r4(d.host_music));
    ao_raw(o, ",\"effects_gain\":"), ao_num(o, r4(d.effects));
    ao_raw(o, ",\"level\":"), ao_num(o, round(d.level * 1e6) / 1e6);
    ao_raw(o, ",\"music_voices\":"), ao_int(o, d.music_voices);
    ao_raw(o, ",\"music_track\":"), ao_int(o, d.music_track);
    ao_raw(o, ",\"music_played\":"), ao_int(o, (long long)d.music_played);
    ao_raw(o, ",\"music_lists\":"), ao_int(o, (long long)d.music_lists);
    ao_raw(o, ",\"music_stalls\":"), ao_int(o, (long long)d.music_stalls);
    ao_raw(o, ",\"music_jumps\":"), ao_int(o, (long long)d.music_jumps);
    if (d.deck_heard)
        ao_raw(o, ",\"deck_s\":"), ao_num(o, round(d.deck_s * 100.0) / 100.0);
    ao_raw(o, ",\"game_level\":"), ao_num(o, round(d.game_level * 1e6) / 1e6);
    ao_raw(o, ",\"game_out\":"), ao_num(o, r4(d.game_out));
    ao_raw(o, ",\"game_held\":"), ao_bool(o, d.game_held);
    ao_raw(o, ",\"frames_out\":"), ao_int(o, (long long)d.frames_out);
    ao_raw(o, ",\"host_track\":"), ao_str(o, app_music_host_track());   /* (the host deck's track heard, "" none) */
    ao_raw(o, "}");
}
static void state_json(adp_out *o, int take_perf)
{
    const uint64_t f = app_frame_number();
    ao_raw(o, "{\"frame\":");
    ao_int(o, (long long)f);
    ao_raw(o, ",\"frames\":{\"shown\":");
    ao_int(o, (long long)f);
    ao_raw(o, ",\"steps\":");
    ao_int(o, (long long)app_step_count());
    const int race = app_core_menu_race(), replay = race && app_core_menu_replay();
    app_core_practice_view pv;
    /* (the core's practice: Solo's race and a practice file, once it tells its bar; Practice's race before its GO too) */
    const int practice = race && !replay && (app_direct_race_is_practice() || app_core_practice(&pv));
    ao_raw(o, "},\"scene\":{\"kind\":");
    ao_str(o, !race ? "menu" : replay ? "replay" : practice ? "practice" : "race");
    ao_raw(o, ",\"course\":");
    ao_int(o, (long long)sim_img_race(SIM_IMG_RACE_COURSE));
    ao_raw(o, ",\"loading\":");
    ao_bool(o, app_frame_unshown || app_sceneload_phase() != NULL);
    ao_raw(o, "},\"race\":{\"on\":");
    ao_bool(o, race);
    ao_raw(o, ",\"online\":");
    ao_bool(o, app_core_online_shown());
    ao_raw(o, ",\"paused\":");
    ao_bool(o, race && app_core_race_stands());
    /* the racer: the player's own in a race (the seat routines' own seat: in a race of the lobby the local seat, in a
     * practice or Solo race the player's, out or finished too), the one the picture follows in a replay (the bar's),
     * the machine the menu's camera follows in the demo. Its facts from the shown race's memory through the core's own
     * readers (app_core_race_facts_of); none in a load or with no machines. (Never the lobby board's reader: it is a
     * pointer to a host unit's function, which a program unit's call through a pointer cannot take on Windows,
     * handbook/app.md "ABI rules": it faulted there.) */
    int seat = replay ? -2 : -1;
    const int demo = !race && menu_active && menu_active() ? sim_seat_view() : -1;   /* (the one answer, sim_image.h) */
    if (!race)
        seat = demo;
    app_core_race_facts rf;
    const int loading = app_frame_unshown || app_sceneload_phase() != NULL;
    ao_raw(o, ",\"demo\":");
    ao_bool(o, !race && demo >= 0 && !loading);
    if ((race || demo >= 0) && !loading && app_core_race_facts_of(seat, &rf)) {
        /* the race's laps now: the game's own byte the finish test reads (.bss 0x3C34, R+0x4), which a mode may change
         * during the race (race.laps, api 0.7.60); the race block's 0 in a race of laps unlimited */
        const uint32_t start_laps = sim_img_race(SIM_IMG_RACE_LAPS);
        const uint32_t laps = start_laps == 0 ? 0 : sim_g8(SIM_BSS(0x3C34));
        if (rf.laps_done >= 0) {
            const int32_t lap = laps > 0 && rf.laps_done + 1 > (int32_t)laps ? (int32_t)laps : rf.laps_done + 1;
            ao_raw(o, ",\"lap\":"), ao_int(o, lap);
            ao_raw(o, ",\"laps_done\":"), ao_int(o, rf.laps_done);
        }
        if (laps > 0 && laps < 100)
            ao_raw(o, ",\"laps\":"), ao_int(o, laps);
        ao_raw(o, ",\"seat\":"), ao_int(o, rf.seat);
        /* the machine the seat races, as the race's own block has it (the match start's or the menu's set-up wrote it:
         * a stock machine 0-40, or SIM_IMG_CUSTOM_ID for a custom build, whose entry then says its pilot) */
        if (sim_img_race_on() && rf.seat >= 0 && rf.seat < 30) {
            const uint32_t id = sim_g8(SIM_IMG_RACE + SIM_IMG_RACE_MACHINES + (uint32_t)rf.seat);
            ao_raw(o, ",\"machine\":"), ao_int(o, id);
            const uint32_t entry = SIM_IMG_RACE + SIM_IMG_RACE_CUSTOM + (uint32_t)rf.seat * SIM_IMG_CUSTOM_ENTRY;
            if (id == SIM_IMG_CUSTOM_ID && sim_g32(entry) != 0)
                ao_raw(o, ",\"custom\":true,\"pilot\":"), ao_int(o, sim_g8(entry + 28u));
            else
                ao_raw(o, ",\"custom\":false");
        }
        ao_raw(o, ",\"place\":"), ao_int(o, rf.place);
        ao_raw(o, ",\"racers\":"), ao_int(o, rf.racers);
        ao_raw(o, ",\"speed\":"), ao_num(o, round(rf.speed * 10) / 10);
        ao_raw(o, ",\"pos\":["), ao_num(o, round(rf.x * 10) / 10), ao_raw(o, ","), ao_num(o, round(rf.y * 10) / 10);
        ao_raw(o, ","), ao_num(o, round(rf.z * 10) / 10), ao_raw(o, "]");
        ao_raw(o, ",\"finished\":"), ao_bool(o, rf.finished);
        ao_raw(o, ",\"out\":"), ao_bool(o, rf.out);
        /* the racer's attacks under way: the attack routine's own counters (fn_1_287E8; the facts' names), a spin's
         * rotation left and a side attack's countdown above 1, which an attack refused never starts (sim_rules_mode.c
         * attack_off clears the request in that routine, before it counts): the attack itself, where the request flags
         * (MACHINE_FLAG_SPIN, MACHINE_FLAG_SIDE_ATTACK) also hold a press the routine has not yet taken or refused */
        if (sim_img_race_on() && rf.seat >= 0 && rf.seat < 30) {
            const uint32_t m = sim_img_machine((uint32_t)rf.seat);
            ao_raw(o, ",\"attack\":{\"spin\":"), ao_bool(o, sim_g32(m + SIM_IMG_MACHINE_SPIN_LEFT) != 0);
            ao_raw(o, ",\"side\":"), ao_bool(o, sim_g8(m + SIM_IMG_MACHINE_SIDE_COUNT) > 1), ao_raw(o, "}");
        }
        /* boosts (the lap-1 boost rule, rule flag 0x10, fn_1_331EC): `seat` the racer's energy boost under way (the
         * machine's energy boost countdown, +0x18B, which only an energy boost sets; a dash plate counts in +0x18A);
         * `seats` every racer's the same, a bit a seat, CPUs included; `lap_one` the racers with no lap completed yet
         * (laps done 0), a bit a seat. Read only */
        if (sim_img_race_on() && rf.seat >= 0 && rf.seat < 30) {
            uint32_t seats = 0, lap_one = 0;
            for (int k = 0; k < 30 && (uint32_t)k < rf.machines; k++) {
                app_core_race_facts kf;
                if (sim_g8(sim_img_machine((uint32_t)k) + 0x18Bu) != 0)
                    seats |= 1u << k;
                if (app_core_race_facts_of(k, &kf) && kf.laps_done == 0)
                    lap_one |= 1u << k;
            }
            ao_raw(o, ",\"boost\":{\"seat\":"), ao_bool(o, (seats >> rf.seat & 1u) != 0);
            ao_raw(o, ",\"seats\":"), ao_int(o, (long long)seats), ao_raw(o, ",\"lap_one\":"), ao_int(o, (long long)lap_one);
            ao_raw(o, "}");
        }
        /* every racer now: `speed` its km/h (a tenth; -1 none), `finished` the racers finished (flag 0x10000), `out`
         * the racers out by the game's own verdict, `handed` the racers the mode gives to the CPU (the seat's mode record
         * HAND, sim_seat.c MODE_HAND: hand_to_cpu, or a race the mode ended, api 0.7.60), a bit a seat. Read only */
        if (sim_img_race_on() && rf.seat >= 0 && rf.seat < 30) {
            const uint32_t modes = sim_img_modes();
            uint32_t finished = 0, out = 0, handed = 0;
            ao_raw(o, ",\"seats_now\":{\"speed\":[");
            for (int k = 0; k < 30 && (uint32_t)k < rf.machines; k++) {
                app_core_race_facts kf;
                const int ok = app_core_race_facts_of(k, &kf);
                ao_raw(o, k ? "," : ""), ao_num(o, ok ? round(kf.speed * 10) / 10 : -1);
                if (ok && kf.finished)
                    finished |= 1u << k;
                if (ok && kf.out)
                    out |= 1u << k;
                if (modes && (sim_g32(modes + ((uint32_t)k << 4)) & 32u))
                    handed |= 1u << k;
            }
            ao_raw(o, "],\"finished\":"), ao_int(o, (long long)finished), ao_raw(o, ",\"out\":"), ao_int(o, (long long)out);
            ao_raw(o, ",\"handed\":"), ao_int(o, (long long)handed), ao_raw(o, "}");
        }
        /* lap times in thousandths (sim_rules_results.c sim_img_lap_times): `best` every racer's best lap as the game
         * has it, `given` the mode's results time (-1 none), `column` the results list's time (-1 none written), `list`
         * the player's own lap list (1 to 8 laps ago, as the top right shows them), `shown` the HUD's SCORE as a time
         * (show_time; -1 none), `row` each racer's results state (its place from 0, 255 RUNNING, 254 DISQUALIFIED),
         * `order` the standing's seats row by row (R+0xE: the order the end holds). Read only */
        if (sim_img_race_on() && rf.seat >= 0 && rf.seat < 30) {
            sim_lap_times lt;
            for (int part = 0; part < 5; part++) {
                static const char *const name[5] = {"best", "given", "column", "row", "order"};
                ao_raw(o, part ? ",\"" : ",\"lap_times\":{\""), ao_raw(o, name[part]), ao_raw(o, "\":[");
                for (uint32_t k = 0; k < 30u && k < rf.machines; k++) {
                    const int ok = sim_img_lap_times(k, &lt);
                    ao_raw(o, k ? "," : ""), ao_int(o, !ok ? -1 : part == 0 ? lt.best : part == 1 ? lt.given : part == 2 ? lt.column
                                                    : part == 3 ? lt.row : lt.order);
                }
                ao_raw(o, "]");
            }
            if (sim_img_lap_times((uint32_t)rf.seat, &lt)) {
                ao_raw(o, ",\"list\":[");
                for (int k = 0; k < 8; k++)
                    ao_raw(o, k ? "," : ""), ao_int(o, lt.laps[k]);
                ao_raw(o, "]");
            }
            ao_raw(o, ",\"shown\":"), ao_int(o, sim_img_score_time()), ao_raw(o, "}");
        }
        /* mines that come back (sim_rules_mines.c): how many went off and came back in this race; left out with no
         * countdowns' block (the rule off) */
        uint32_t off, back;
        if (sim_img_mines_counts(&off, &back))
            ao_raw(o, ",\"mines_off\":"), ao_int(o, off), ao_raw(o, ",\"mines_back\":"), ao_int(o, back);
        /* the racer's control record of the last step run (app_step.c app_step_seat_row), six bytes in hex: what the
         * race took of the pad (byte 4 the accelerator, 5 the brake, 1 the steering; 80 at 1 "the AI drives") */
        uint8_t row[6];
        int app_step_seat_row(int seat, uint8_t out[6]);
        if (app_step_seat_row(rf.seat, row)) {
            char hex[13];
            snprintf(hex, sizeof hex, "%02x%02x%02x%02x%02x%02x", row[0], row[1], row[2], row[3], row[4], row[5]);
            ao_raw(o, ",\"record\":"), ao_str(o, hex);
        }
        /* the controller options port 0's record is made by, as the race's game holds them now (app_core.h
         * app_core_pad_options): its button settings, stick calibration and dead zones, each in hex */
        uint8_t po[APP_CORE_PAD_OPTIONS];
        if (app_core_pad_options(po)) {
            static const int part[3] = {0x54, 16, 2};
            static const char *const name[3] = {"bindings", "calibration", "dead_zones"};
            char hex[2 * 0x54 + 1];
            const uint8_t *p = po;
            ao_raw(o, ",\"controls\":{");
            for (int k = 0; k < 3; k++) {
                for (int i = 0; i < part[k]; i++)
                    snprintf(hex + 2 * i, 3, "%02x", p[i]);
                p += part[k];
                ao_raw(o, k ? ",\"" : "\""), ao_raw(o, name[k]), ao_raw(o, "\":"), ao_str(o, hex);
            }
            ao_raw(o, "}");
        }
    }
    /* a live race watched (a lobby's race spectated; a racer out or finished who watches): the seat the picture follows
     * (the spectator's: app_core_watch), beside `seat`, which stays the player's own */
    app_core_replay_view wv;
    if (race && !replay && !loading && app_core_watch(&wv) && wv.follow < 30)
        ao_raw(o, ",\"followed\":"), ao_int(o, wv.follow);
    /* the results' points page while it is open: each row as the page draws it, in its order, the rows it has not
     * scrolled to included (sim_rules_results.c sim_img_points_row), beside the mode's own award of that row's seat */
    if (race && !loading) {
        sim_points_row pr;
        uint32_t i = 0;
        for (; sim_img_points_row(i, &pr); i++) {
            ao_raw(o, i ? ",{\"seat\":" : ",\"points_page\":[{\"seat\":"), ao_int(o, pr.seat);
            ao_raw(o, ",\"place\":"), ao_int(o, pr.place);
            ao_raw(o, ",\"gain\":"), ao_int(o, pr.gain);
            ao_raw(o, ",\"total\":"), ao_int(o, pr.total);
            ao_raw(o, ",\"award\":"), ao_int(o, pr.award), ao_raw(o, "}");
        }
        if (i > 0)
            ao_raw(o, "]");
    }
    double mean, most;
    uint64_t longs, since;
    app_frame_perf_take(take_perf, &mean, &most, &longs, &since);
    ao_raw(o, "},\"flow\":{\"where\":");   /* (where the player is: app_flow.c's line) */
    ao_str(o, app_flow_where());
    /* the chat box (menu_social.h ms_frames_counted): the frames it belonged on the screen, was drawn in and was missing
     * from since the start (its own clock: no page, load or race hides it) */
    {
        void ms_frames_counted(unsigned long long *wanted, unsigned long long *drawn, unsigned long long *missed);
        void ms_scroll_said(int *kept, int *back, int *drawn, int *latest, int *bar);
        unsigned long long cw, cd, cm;
        ms_frames_counted(&cw, &cd, &cm);
        ao_raw(o, "},\"chat\":{\"frames\":"), ao_int(o, (long long)cw);
        ao_raw(o, ",\"drawn\":"), ao_int(o, (long long)cd);
        ao_raw(o, ",\"missed\":"), ao_int(o, (long long)cm);
        int kept, back, drawn, latest, bar;   /* (its scroll: menu_social.h ms_scroll_said) */
        ms_scroll_said(&kept, &back, &drawn, &latest, &bar);
        ao_raw(o, ",\"kept\":"), ao_int(o, kept);
        ao_raw(o, ",\"back\":"), ao_int(o, back);
        ao_raw(o, ",\"lines\":"), ao_int(o, drawn);
        ao_raw(o, ",\"latest\":"), ao_bool(o, latest);
        ao_raw(o, ",\"bar\":"), ao_bool(o, bar);
    }
    /* the name tags (app_tags.h): this frame's (seat, view, name, the mode's text, the anchor in EFB pixels, size, strength,
     * metres from the followed machine and before the camera), the view's viewport, and the last request's places told for
     * the pictures between of its copy (each tag's true place and its place at each picture) */
    ao_raw(o, "},\"tags\":{");
    app_tags_said(o);
    /* the game's own controller options while a visit is under way (app_gameopts.c): its state, the game's sub-mode, and
     * whether the game's 2D (every item and text of its menus) is drawn this frame: the HUD's one answer (gfx_hud_hidden) */
    const char *app_gameopts_said(int *sub);
    int go_sub;
    const char *go = app_gameopts_said(&go_sub);
    if (go) {
        ao_raw(o, "},\"game_options\":{\"state\":"), ao_str(o, go);
        ao_raw(o, ",\"sub\":"), ao_int(o, go_sub);
        ao_raw(o, ",\"game_2d\":"), ao_bool(o, !gfx_hud_hidden());
    }
    ao_raw(o, "},\"perf\":{\"frame_ms_mean\":");
    ao_num(o, round(mean * 100) / 100);
    ao_raw(o, ",\"frame_ms_max\":");
    ao_num(o, round(most * 100) / 100);
    ao_raw(o, ",\"long_frames\":");
    ao_int(o, (long long)longs);
    ao_raw(o, ",\"since\":");
    ao_int(o, (long long)since);
    ao_raw(o, "}");
    sound(o);
    host_mb(o);
    ao_raw(o, "}");
}

/* ---- the requests ---- */
static char *s_arena_mem;
static adp_arena s_ra, s_ta;       /* the request's (lives while it runs), a line's or a condition's (each use) */
static adp_out s_out, s_tmp, s_failed;
static adp_req s_req;
static int s_active;               /* a request runs over frames (advance, wait, shot) */
static uint64_t s_req_frame;       /* the frame it was taken at */
static long long s_left, s_waited;
static int s_held, s_lockstep, s_quit;
static int s_focus_given;          /* the window was given the keyboard focus (once it is up) */
static char s_out_dir[1100];       /* PICONET_DRIVER_OUT ("" none) */
static char s_end_why[300];

static void head(adp_out *o, int has_id, long long id, int ok)
{
    ao_clear(o);
    ao_raw(o, "{\"id\":");
    if (has_id)
        ao_int(o, id);
    else
        ao_raw(o, "null");
    ao_raw(o, ok ? ",\"ok\":true,\"frame\":" : ",\"ok\":false,\"frame\":");
    ao_int(o, (long long)app_frame_number());
}
static void reply(adp_out *o)
{
    lock();
    s_replies++;   /* (before the send: a line read from now on came after this reply began) */
    unlock();
    send_line(o);
}
static void reply_error(int has_id, long long id, const char *code, const char *message)
{
    head(&s_out, has_id, id, 0);
    ao_raw(&s_out, ",\"error\":{\"code\":");
    ao_str(&s_out, code);
    ao_raw(&s_out, ",\"message\":");
    ao_str(&s_out, message);
    ao_raw(&s_out, "}}");
    reply(&s_out);
}
static void reply_ok(const char *more)
{
    head(&s_out, 1, s_req.id, 1);
    if (more)
        ao_raw(&s_out, more);
    ao_raw(&s_out, "}");
    reply(&s_out);
}

/* a `wait`'s condition at this frame: 1 true; FAILED gets the false leaves (with what was there) when it is not */
static int s_cond_error;
static adp_err s_cond_err;
static adp_out s_cond_extra;       /* the error's matches (ambiguous) or what was there (no-state) */
static const adj *s_state_now;
static int has_state(const adp_cond *c)
{
    if (c->kind == ADC_STATE)
        return 1;
    for (int i = 0; i < c->n_kids; i++)
        if (has_state(&c->kids[i]))
            return 1;
    return 0;
}
static int cond_test(const adp_cond *c, adp_out *failed)
{
    switch (c->kind) {
    case ADC_ALL: {
        int all = 1;
        for (int i = 0; i < c->n_kids; i++)
            all &= cond_test(&c->kids[i], failed);
        return all;
    }
    case ADC_ANY: {
        const size_t mark = failed->n;
        for (int i = 0; i < c->n_kids; i++)
            if (cond_test(&c->kids[i], failed)) {
                failed->n = mark;   /* (one held: the others' failures are not why) */
                if (failed->b)
                    failed->b[mark] = 0;
                return 1;
            }
        return 0;
    }
    case ADC_NOT: {
        adp_out scratch;
        ao_init(&scratch);
        const int kid = cond_test(c->kids, &scratch);
        ao_free(&scratch);
        if (!kid)
            return 1;
        if (failed->n)
            ao_raw(failed, ",");
        ao_raw(failed, "{\"cond\":");
        ao_json(failed, c->src);
        ao_raw(failed, ",\"instead\":");
        ao_str(failed, "the condition inside it holds");
        ao_raw(failed, "}");
        return 0;
    }
    default: {
        ao_clear(&s_tmp);
        int r;
        if (c->kind == ADC_STATE) {
            r = s_state_now ? adp_state_test(c, s_state_now, &s_tmp) : -1;
            if (r < 0 && !s_cond_error) {
                s_cond_error = 1;
                ao_clear(&s_cond_extra);
                ao_rawn(&s_cond_extra, s_tmp.b ? s_tmp.b : "null", s_tmp.b ? s_tmp.n : 4);
                snprintf(s_cond_err.code, sizeof s_cond_err.code, "no-state");
                snprintf(s_cond_err.message, sizeof s_cond_err.message,
                         "the program cannot say \"%.200s\" now (PROTOCOL.md \"State\": a member it cannot say is left out)",
                         c->path);
            }
        } else {
            adp_err e;
            memset(&e, 0, sizeof e);
            r = menu_tree_test(c, &s_tmp, &e);
            if (r < 0 && !s_cond_error) {
                s_cond_error = 1, s_cond_err = e;
                ao_clear(&s_cond_extra);
                ao_rawn(&s_cond_extra, s_tmp.b ? s_tmp.b : "[]", s_tmp.b ? s_tmp.n : 2);
            }
        }
        if (r == 1)
            return 1;
        if (failed->n)
            ao_raw(failed, ",");
        ao_raw(failed, "{\"cond\":");
        ao_json(failed, c->src);
        ao_raw(failed, ",\"instead\":");
        ao_rawn(failed, s_tmp.b ? s_tmp.b : "null", s_tmp.b ? s_tmp.n : 4);
        ao_raw(failed, "}");
        return 0;
    }
    }
}
/* the wait's test at this frame: 1 done (replied), 0 not yet */
static int wait_step(void)
{
    s_state_now = NULL;
    if (has_state(s_req.until)) {
        ao_clear(&s_tmp);
        state_json(&s_tmp, 0);
        static adp_out keep;   /* (the state's text, parsed: the tree points into the arena, not into it) */
        ao_clear(&keep);
        ao_rawn(&keep, s_tmp.b, s_tmp.n);
        adj *v = NULL;
        char why[200];
        s_ta.used = 0;
        if (adj_parse(keep.b, keep.n, &s_ta, &v, why, sizeof why) == 0)
            s_state_now = v;
    }
    ao_clear(&s_failed);
    s_cond_error = 0;
    const int ok = cond_test(s_req.until, &s_failed);
    if (s_cond_error) {
        head(&s_out, 1, s_req.id, 0);
        ao_raw(&s_out, ",\"error\":{\"code\":");
        ao_str(&s_out, s_cond_err.code);
        ao_raw(&s_out, ",\"message\":");
        ao_str(&s_out, s_cond_err.message);
        ao_raw(&s_out, strcmp(s_cond_err.code, "ambiguous") ? ",\"cond\":" : ",\"matches\":");
        ao_rawn(&s_out, s_cond_extra.b ? s_cond_extra.b : "null", s_cond_extra.b ? s_cond_extra.n : 4);
        ao_raw(&s_out, ",\"waited\":");
        ao_int(&s_out, s_waited);
        ao_raw(&s_out, "}}");
        reply(&s_out);
        return 1;
    }
    if (ok) {
        char more[64];
        snprintf(more, sizeof more, ",\"waited\":%lld", s_waited);
        reply_ok(more);
        return 1;
    }
    if (s_waited >= s_req.frames) {
        head(&s_out, 1, s_req.id, 0);
        ao_raw(&s_out, ",\"error\":{\"code\":\"timeout\",\"message\":");
        char m[160];
        snprintf(m, sizeof m, "the condition did not hold in %lld frames", s_req.frames);
        ao_str(&s_out, m);
        ao_raw(&s_out, ",\"until\":");
        ao_json(&s_out, s_req.until->src);
        ao_raw(&s_out, ",\"failed\":[");
        ao_rawn(&s_out, s_failed.b ? s_failed.b : "", s_failed.n);
        ao_raw(&s_out, "],\"waited\":");
        ao_int(&s_out, s_waited);
        ao_raw(&s_out, ",\"tree\":");
        menu_tree_json(&s_out, NULL);
        ao_raw(&s_out, "}}");
        reply(&s_out);
        return 1;
    }
    return 0;
}

/* ---- `shot`: the renderer's own capture (the screenshot's: gfx_screenshot), of the next picture drawn ---- */
static uint64_t s_shot_number;
static long long s_shot_frames;
static char s_shot_tmp[1300], s_shot_final[1300];
static int path_is_link(const char *p, int *exists)
{
#if defined(_WIN32)
    const DWORD a = GetFileAttributesA(p);
    *exists = a != INVALID_FILE_ATTRIBUTES;
    return *exists && (a & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    struct stat st;
    *exists = lstat(p, &st) == 0;
    return *exists && S_ISLNK(st.st_mode);
#endif
}
static int dir_ok(const char *p)
{
#if defined(_WIN32)
    const DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    struct stat st;
    return lstat(p, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}
static FILE *open_new(const char *p)
{
#if defined(_WIN32)
    return fopen(p, "wb");   /* (its name checked not to be a link: shot_start) */
#else
    const int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
    return fd >= 0 ? fdopen(fd, "wb") : NULL;
#endif
}
static void shot_fail(const char *code, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void shot_fail(const char *code, const char *fmt, ...)
{
    char m[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m, sizeof m, fmt, ap);
    va_end(ap);
    if (s_shot_tmp[0])
        remove(s_shot_tmp);
    s_shot_tmp[0] = 0, s_active = 0;
    reply_error(1, s_req.id, code, m);
}
static void shot_start(void)
{
    if (!s_out_dir[0] || !dir_ok(s_out_dir)) {
        reply_error(1, s_req.id, "bad-path", !s_out_dir[0] ? "the start named no PICONET_DRIVER_OUT folder: no shot is written"
                                                           : "PICONET_DRIVER_OUT is not a folder (or it is a link): no shot is written");
        return;
    }
    snprintf(s_shot_final, sizeof s_shot_final, "%s/%s", s_out_dir, s_req.file);
    snprintf(s_shot_tmp, sizeof s_shot_tmp, "%s/.driver-shot-%lu.png", s_out_dir, my_pid());
    int exists, tmp_exists;
    if (path_is_link(s_shot_final, &exists) || path_is_link(s_shot_tmp, &tmp_exists)) {
        s_shot_tmp[0] = 0;
        reply_error(1, s_req.id, "bad-path", "the file is a link: links are not followed");
        return;
    }
    if (tmp_exists)
        remove(s_shot_tmp);
    if (!gfx_screenshots()) {
        s_shot_tmp[0] = 0;
        reply_error(1, s_req.id, "shot-failed", "this Aurora has no screenshot (AURORA_FEATURE_SCREENSHOT)");
        return;
    }
    gfx_wait_pictures(10000);   /* (every frame handed over drawn: the shot is the next frame's, in every run) */
    const int64_t n = gfx_screenshot(s_shot_tmp);
    if (n <= 0) {
        s_shot_tmp[0] = 0;
        reply_error(1, s_req.id, "shot-failed", "Aurora took no screenshot (one still on its way, or Aurora stopped)");
        return;
    }
    s_shot_number = (uint64_t)n, s_shot_frames = 0, s_active = 1;
}
static void shot_finish(void)
{
    int w = 0, h = 0;
    if (!s_req.width) {
        remove(s_shot_final);
        if (rename(s_shot_tmp, s_shot_final) != 0) {
            shot_fail("shot-failed", "the picture could not be put in its place: %s", strerror(errno));
            return;
        }
        /* its size from the PNG's own header */
        FILE *f = fopen(s_shot_final, "rb");
        uint8_t hd[24];
        if (f && fread(hd, 1, 24, f) == 24)
            w = hd[16] << 24 | hd[17] << 16 | hd[18] << 8 | hd[19], h = hd[20] << 24 | hd[21] << 16 | hd[22] << 8 | hd[23];
        if (f)
            fclose(f);
    } else {
        FILE *f = fopen(s_shot_tmp, "rb");
        uint8_t *bytes = NULL;
        long size = 0;
        if (f && fseek(f, 0, SEEK_END) == 0 && (size = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0 &&
            (bytes = (uint8_t *)malloc((size_t)size)) != NULL && fread(bytes, 1, (size_t)size, f) != (size_t)size)
            size = 0;
        if (f)
            fclose(f);
        int sw = 0, sh = 0, sc = 0;
        uint8_t *px = bytes && size > 0 ? stbi_load_from_memory(bytes, (int)size, &sw, &sh, &sc, 4) : NULL;
        free(bytes);
        if (!px) {
            shot_fail("shot-failed", "Aurora's picture could not be read back: %s", size > 0 ? stbi_failure_reason() : "no file");
            return;
        }
        for (size_t i = 0; i < (size_t)sw * sh; i++)   /* (opaque, as a player's screenshot: the kept cells' alpha dropped) */
            px[4 * i + 3] = 255;
        w = s_req.width < sw ? s_req.width : sw;
        h = (int)lround((double)sh * w / sw);
        h = h < 1 ? 1 : h;
        uint8_t *shrunk = (uint8_t *)malloc((size_t)w * h * 4), *rgb = (uint8_t *)malloc((size_t)w * h * 3);
        FILE *o = shrunk && rgb ? open_new(s_shot_final) : NULL;
        int ok = 0;
        if (o) {
            if (w == sw)
                memcpy(shrunk, px, (size_t)w * h * 4);
            else
                eimp_shrink(px, sw, sh, shrunk, w, h);
            for (size_t i = 0; i < (size_t)w * h; i++)
                rgb[3 * i] = shrunk[4 * i], rgb[3 * i + 1] = shrunk[4 * i + 1], rgb[3 * i + 2] = shrunk[4 * i + 2];
            ok = app_png_write_rgb(o, rgb, w, h) == 0;
            ok &= fclose(o) == 0;
        }
        free(shrunk), free(rgb);
        stbi_image_free(px);
        remove(s_shot_tmp);
        if (!ok) {
            shot_fail("shot-failed", "the picture could not be written in PICONET_DRIVER_OUT (%s)", strerror(errno));
            return;
        }
    }
    s_shot_tmp[0] = 0, s_active = 0;
    head(&s_out, 1, s_req.id, 1);
    ao_raw(&s_out, ",\"file\":");
    ao_str(&s_out, s_req.file);
    ao_raw(&s_out, ",\"width\":");
    ao_int(&s_out, w);
    ao_raw(&s_out, ",\"height\":");
    ao_int(&s_out, h);
    ao_raw(&s_out, "}");
    reply(&s_out);
}
/* a frame of the shot's: once a frame that showed a picture has passed, its file is waited for (the game stands) */
static void shot_step(void)
{
    if (app_frame_unshown) {
        if (++s_shot_frames > 600)
            shot_fail("shot-failed", "600 frames showed no picture (a load): no shot");
        return;
    }
    const double until = now_s() + 20.0;
    for (;;) {
        int ok = 0;
        if (gfx_screenshot_done(&ok) >= s_shot_number) {
            if (!ok)
                shot_fail("shot-failed", "Aurora's screenshot was not written (its log says why)");
            else
                shot_finish();
            return;
        }
        if (now_s() > until) {
            shot_fail("shot-failed", "Aurora wrote no picture in 20 s");
            return;
        }
        app_watch_doing("the driver's shot: Aurora writes the picture");
        app_window_pump();
        nap_ms(2);
    }
}

/* ---- `pad.plug`: replied once the input module has opened the pad (frames pass, PLUG_FRAMES at most) ---- */
enum { PLUG_FRAMES = 120 };
static char s_plug_name[128];
static int plug_step(void)
{
    if (app_input_driver_attached(s_req.pad - 1)) {
        head(&s_out, 1, s_req.id, 1);
        ao_raw(&s_out, ",\"name\":");
        ao_str(&s_out, s_plug_name);
        ao_raw(&s_out, ",\"frames\":");
        ao_int(&s_out, s_waited);
        ao_raw(&s_out, "}");
        reply(&s_out);
        return 1;
    }
    if (s_waited >= PLUG_FRAMES) {
        char m[200];
        snprintf(m, sizeof m, "pad %d was attached as \"%s\" but the input module had not opened it after %d frames", s_req.pad,
                 s_plug_name, PLUG_FRAMES);
        reply_error(1, s_req.id, "no-pad", m);
        return 1;
    }
    return 0;
}

/* ---- a request taken ---- */
static const char *mode_word(void) { return s_held ? "held" : "free"; }
static void run(void)
{
    char more[300];
    const adp_req *r = &s_req;
    switch (r->cmd) {
    case ADP_PING:
        reply_ok(NULL);
        return;
    case ADP_CLOCK:
        if (r->held && !s_lockstep) {
            reply_error(1, r->id, "not-lockstep", "the held clock needs a lockstep run (AURORA_TEST_LOCKSTEP=1 or --no-pace, and no "
                                                  "lobby): this run's frames follow the clock");
            return;
        }
        s_held = r->held;
        snprintf(more, sizeof more, ",\"clock\":\"%s\"", mode_word());
        reply_ok(more);
        return;
    case ADP_ADVANCE:
        s_left = r->frames, s_active = 1;
        return;
    case ADP_PAD_PLUG:
        snprintf(s_plug_name, sizeof s_plug_name, "%s", app_input_driver_plug(r->pad - 1, adp_pad_type_name(r->pad_type)));
        s_waited = 0;
        if (!plug_step())   /* (a pad is of no use until the input module has opened it: frames pass until it has) */
            s_active = 1;
        return;
    case ADP_PAD_UNPLUG:
    case ADP_PAD:
        if (!app_input_driver_plugged(r->pad - 1)) {
            snprintf(more, sizeof more, "pad %d is not plugged in (pad.plug first)", r->pad);
            reply_error(1, r->id, "no-pad", more);
            return;
        }
        if (r->cmd == ADP_PAD_UNPLUG)
            app_input_driver_unplug(r->pad - 1);
        else
            app_input_driver_set(r->pad - 1, r->has_buttons, r->buttons, r->axes_given, r->axes);
        reply_ok(NULL);
        return;
    case ADP_KEY:
        if (app_window_driver_key(r->key, r->down) != 0) {
            reply_error(1, r->id, "no-window", "this run has no window to take keys (a player's start has one)");
            return;
        }
        reply_ok(NULL);
        return;
    case ADP_TEXT:
        if (app_window_driver_text(r->text, r->text_len) != 0) {
            reply_error(1, r->id, "no-window", "this run has no window to take typing (a player's start has one)");
            return;
        }
        reply_ok(NULL);
        return;
    case ADP_MOUSE:
        if (app_window_driver_mouse(r->has_x, r->x, r->has_y, r->y, r->has_mbuttons, r->mbuttons, r->wheel, r->leave) != 0) {
            reply_error(1, r->id, "no-window", "this run has no window to take the pointer (a player's start has one)");
            return;
        }
        reply_ok(NULL);
        return;
    case ADP_TREE:
        if (r->under && !menu_tree_has(r->under)) {
            snprintf(more, sizeof more, "no node \"%.200s\" in this frame's tree (frame %llu)", r->under,
                     (unsigned long long)app_frame_number());
            reply_error(1, r->id, "no-node", more);
            return;
        }
        head(&s_out, 1, r->id, 1);
        ao_raw(&s_out, ",\"tree\":");
        menu_tree_json(&s_out, r->under);
        ao_raw(&s_out, "}");
        reply(&s_out);
        return;
    case ADP_WAIT:
        s_waited = 0;
        if (!wait_step())
            s_active = 1;
        return;
    case ADP_STATE:
        head(&s_out, 1, r->id, 1);
        ao_raw(&s_out, ",\"state\":");
        state_json(&s_out, 1);
        ao_raw(&s_out, "}");
        reply(&s_out);
        return;
    case ADP_REPORT:
    {   /* the start report's rows as the units said them (app_report.h); its own buffer: no allocation */
        static char rows[65536];
        const size_t need = app_report_json(rows, sizeof rows);
        if (need >= sizeof rows) {
            reply_error(1, r->id, "bad-value", "the start report does not fit its reply buffer (app_driver.c, 64 KiB)");
            return;
        }
        head(&s_out, 1, r->id, 1);
        ao_raw(&s_out, ",\"report\":");
        ao_raw(&s_out, rows);
        ao_raw(&s_out, "}");
        reply(&s_out);
        return;
    }
    case ADP_SHOT:
        shot_start();
        return;
    case ADP_QUIT:
        s_quit = 1;
        reply_ok(NULL);
        if (app_window_driver_close() != 0) {   /* (no window: the end at this frame all the same) */
            snprintf(s_end_why, sizeof s_end_why, "quit (a run with no window)");
            app_driver_end = 1;
        }
        return;
    default:
        reply_error(1, r->id, "unknown-cmd", "no such command");
        return;
    }
}

/* the frames a running request waits for: one frame has passed */
static void frame_passed(void)
{
    if (!s_active)
        return;
    switch (s_req.cmd) {
    case ADP_ADVANCE:
        if (--s_left <= 0)
            s_active = 0, reply_ok(NULL);
        return;
    case ADP_WAIT:
        s_waited++;
        if (wait_step())
            s_active = 0;
        return;
    case ADP_SHOT:
        shot_step();
        return;
    case ADP_PAD_PLUG:
        s_waited++;
        if (plug_step())
            s_active = 0;
        return;
    default:
        s_active = 0;
        return;
    }
}

/* the lines waiting: each is a request (the one before answered), `busy` (it came before that answer) or an error */
static void take_lines(void)
{
    for (;;) {
        lock();
        if (s_lines_out == s_lines_in) {
            unlock();
            return;
        }
        char *b = s_lines[s_lines_out % LINES].b;
        const size_t n = s_lines[s_lines_out % LINES].n;
        const uint64_t after = s_lines[s_lines_out % LINES].after;
        s_lines_out++;
        unlock();
        adj *v = NULL;
        char why[240];
        long long id = 0;
        s_ta.used = 0;
        const int parsed = adj_parse(b, n, &s_ta, &v, why, sizeof why) == 0;
        const int has_id = parsed && adp_peek_id(v, &id);
        if (s_active || after != s_replies) {
            reply_error(has_id, id, "busy", s_active ? "a request is still running: one request at a time"
                                                     : "it came before the reply to the request before it: one request at a time");
        } else if (s_quit) {
            reply_error(has_id, id, "ending", "the program is ending (quit)");
        } else if (!parsed) {
            char m[300];
            snprintf(m, sizeof m, "not JSON: %s", why);
            reply_error(0, 0, "bad-json", m);
        } else {
            /* the request's own arena: its strings and condition live while it runs */
            s_ra.used = 0;
            adj *rv = NULL;
            adj_parse(b, n, &s_ra, &rv, why, sizeof why);
            adp_err e;
            if (adp_decode(rv, &s_ra, &s_req, &e) != 0)
                reply_error(s_req.has_id, s_req.id, e.code, e.message);
            else {
                s_req_frame = app_frame_number();
                run();
            }
        }
        free(b);
    }
}

/* the requests queued since the last turn, and the link's end (dead: said once, app_driver_end) */
static void take_requests(void)
{
    lock();
    const int dead = s_dead, fatal = s_fatal;
    char why[300];
    memcpy(why, s_dead_why, sizeof why);
    unlock();
    take_lines();
    if (dead && !app_driver_end) {
        if (fatal) {
            ao_clear(&s_out);
            ao_raw(&s_out, "{\"fatal\":{\"code\":\"framing\",\"message\":");
            ao_str(&s_out, why);
            ao_raw(&s_out, "}}");
            send_line(&s_out);
        }
        say("the connection ended: %s", why);
        snprintf(s_end_why, sizeof s_end_why, "the connection ended: %s", why);
        app_driver_end = 1;
    }
}

double app_driver_frame_on(void)
{
    double stood = 0;
    if (!s_focus_given)   /* the keyboard's focus, as a player's window takes it when it shows: once, once the window is up */
        s_focus_given = app_window_driver_focus() == 0;
    menu_tree_frame(app_frame_number());   /* (the frame just drawn: what the requests read) */
    void ms_frame_said(void);              /* (menu_social.h: the chat box's frames counted, the state's "chat") */
    ms_frame_said();
    if (s_active && s_req_frame < app_frame_number())
        frame_passed();
    for (;;) {
        take_requests();
        if (!s_held || s_active || s_quit || app_driver_end)
            break;
        /* the held clock: the game stands, its window answered, the hang watch told why */
        const double t0 = now_s();
        app_watch_doing("the driver's held clock: the game waits for its driver's next request");
        app_window_pump();
        lock();
        if (s_lines_out == s_lines_in && !s_dead)
            wait_ms(4);
        unlock();
        stood += now_s() - t0;
    }
    app_watch_doing(NULL);
    return stood;
}

/* (render1-vk47) the start gate's turn (app_main.c start_gate: the game held under the preparing screen, no frame of the game's
 * drawn): the requests as app_driver_frame_on takes them, so a `quit` (or the link's end) under the cover is read there and
 * ends the start at once. A request that needs frames (advance, wait, shot) runs from the first frame after the gate, as it
 * waits for frames anyway; no held clock (the gate paces its own turns) and no tree (no new frame was drawn) */
void app_driver_gate_turn(void)
{
    if (!s_focus_given)
        s_focus_given = app_window_driver_focus() == 0;
    take_requests();
}

/* ---- the end: the `ending` event (atexit: after every handler registered after it, before the core's end) ---- */
static void at_end(void)
{
    if (!app_driver_on || s_sock == SOCK_NONE)
        return;
    const char *why = s_end_why[0] ? s_end_why : app_window_closed ? (s_quit ? "quit: the window's close" : "the window was closed")
                                                                   : "the program's end";
    adp_out o;
    ao_init(&o);
    ao_raw(&o, "{\"event\":\"ending\",\"why\":");
    ao_str(&o, why);
    ao_raw(&o, ",\"exit\":");
    ao_int(&o, app_launch_exit_code());
    ao_raw(&o, "}");
    lock();
    const int dead = s_dead;   /* (the client closed or the link failed: nobody to tell) */
    unlock();
    const int sent = !dead && send_line(&o) == 0;
    ao_free(&o);
    say("the end: %s (%s)", why, sent ? "the ending told to the client" : "the link is closed: no ending sent");
#if defined(_WIN32)
    shutdown(s_sock, SD_BOTH);
#else
    shutdown(s_sock, SHUT_RDWR);
#endif
}

/* ---- events from other threads: no lock, no allocation, nothing waited on ---- */
static char s_event[2600];
static void event_send(const char *a, const char *text, const char *b)
{
    if (!app_driver_on || s_sock == SOCK_NONE || __atomic_exchange_n(&s_sending, 1, __ATOMIC_ACQUIRE))
        return;   /* (another line on its way: this event is left out) */
    size_t k = 0;
    for (const char *p = a; *p && k < sizeof s_event - 8; p++)
        s_event[k++] = *p;
    s_event[k++] = '"';
    for (const unsigned char *p = (const unsigned char *)text; p && *p && k < sizeof s_event - 300; p++) {
        if (*p == '"' || *p == '\\')
            s_event[k++] = '\\', s_event[k++] = (char)*p;
        else if (*p >= 0x20 && *p < 0x7F)
            s_event[k++] = (char)*p;
        else
            s_event[k++] = '?';   /* (the line's words are ASCII; anything else is not worth a UTF-8 check here) */
    }
    s_event[k++] = '"';
    for (const char *p = b; *p && k < sizeof s_event - 2; p++)
        s_event[k++] = *p;
    s_event[k++] = '\n';
    send_raw(s_event, k);
    __atomic_store_n(&s_sending, 0, __ATOMIC_RELEASE);
}
void app_driver_crash(const char *line) { event_send("{\"event\":\"crash\",\"line\":", line, ",\"dump\":null}"); }
void app_driver_hang(long long ms)
{
    char tail[80];
    snprintf(tail, sizeof tail, ",\"ms\":%lld,\"dump\":null}", ms);
    event_send("{\"event\":\"hang\",\"why\":", "the game's thread has run no frame", tail);
}

/* (render1-a3r15) the alive event, about every 500 ms: the presents that reached the window and the game's frame. A start held
 * under the cover (the start gate: the game's frame stands while every pipeline is made) answers no request, but its ring
 * presents: the driver waits on while presents move (conn.py), and still ends a game whose presents stop for 2 s or whose
 * frame stands for 120 s. None when the renderer counts no presents (-1: the headless build, an Aurora without it) */
void app_driver_alive(unsigned long long frame, long long now_ms)
{
    static long long last;
    if (!app_driver_on || s_sock == SOCK_NONE || (last && now_ms - last < 500))
        return;
    const long long presents = gfx_presents_shown();
    if (presents < 0)
        return;
    last = now_ms;
    char line[96];
    const int n = snprintf(line, sizeof line, "{\"event\":\"alive\",\"presents\":%lld,\"frame\":%llu}\n", presents, frame);
    if (n <= 0 || (size_t)n >= sizeof line || __atomic_exchange_n(&s_sending, 1, __ATOMIC_ACQUIRE))
        return;   /* (another line on its way: this one is left out, the next comes 500 ms later) */
    send_raw(line, (size_t)n);
    __atomic_store_n(&s_sending, 0, __ATOMIC_RELEASE);
}

/* ---- the start ---- */
void app_driver_start(int argc, char **argv)
{
    const char *port_word = NULL;
    for (int i = 1; i + 1 < argc; i++)
        if (!strcmp(argv[i], "--driver"))
            port_word = argv[i + 1];
    int key_set;
    const char *key = app_start_driver_key(&key_set);
    if (!port_word && !key_set)
        return;   /* (no driver: nothing of this exists) */
    s_deadline = now_s() + HANDSHAKE_MS / 1000.0;
    if (!port_word)
        refuse("PICONET_DRIVER_KEY is set but the program was not started with --driver PORT: a key with no driver");
    char *end = NULL;
    const long port = strtol(port_word, &end, 10);
    if (!end || *end || port < 1 || port > 65535)
        refuse("--driver %.40s: not a port (1..65535)", port_word);
    if (!key_set)
        refuse("--driver %ld with no PICONET_DRIVER_KEY: the client makes a key for each start", port);
    if (!key || adp_key_parse(key, s_key) != 0)
        refuse("--driver %ld: PICONET_DRIVER_KEY is not 64 hex digits", port);
    app_start_driver_key_forget();
    const char *out = getenv("PICONET_DRIVER_OUT");
    if (out && *out) {
        int ascii = strlen(out) < sizeof s_out_dir;
        for (const char *p = out; *p && ascii; p++)
            ascii = (unsigned char)*p < 0x80;
        if (ascii)
            snprintf(s_out_dir, sizeof s_out_dir, "%s", out);
        else
            say("PICONET_DRIVER_OUT is not an ASCII path: no shot will be written");
    }
    s_arena_mem = (char *)malloc(2 * (size_t)ARENA);
    if (!s_arena_mem)
        refuse("no memory for the driver");
    s_ra.mem = s_arena_mem, s_ra.cap = ARENA, s_ta.mem = s_arena_mem + ARENA, s_ta.cap = ARENA;
    ao_init(&s_out), ao_init(&s_tmp), ao_init(&s_failed);

    dial((int)port);
    char line[4096], why[300];
    long n = hs_line(line, sizeof line, why, sizeof why);
    if (n < 0)
        refuse("%s", why);
    int proto;
    char nonce[33];
    s_ta.used = 0;
    if (adp_hello_parse(line, (size_t)n, &s_ta, &proto, nonce, why, sizeof why) != 0)
        refuse("the client's hello: %s", why);
    if (proto != ADP_PROTO) {
        ao_clear(&s_out);
        char m[200];
        snprintf(m, sizeof m, "this program speaks the driver's protocol %d, the client %d", ADP_PROTO, proto);
        ao_raw(&s_out, "{\"refused\":{\"code\":\"proto\",\"speaks\":[1],\"build\":");
        ao_str(&s_out, app_build_line());
        ao_raw(&s_out, ",\"commit\":");
        ao_str(&s_out, app_build_commit());
        ao_raw(&s_out, ",\"message\":");
        ao_str(&s_out, m);
        ao_raw(&s_out, "}}");
        send_line(&s_out);
        refuse("%s", m);
    }
    char mine[33];
    if (random_hex(mine, 16) != 0)
        refuse("no random number for the nonce");
    const unsigned long pid = my_pid();
    char msg[200], mac[41];
    snprintf(msg, sizeof msg, "game\n%s\n%s\n%lu\n%d", nonce, mine, pid, ADP_PROTO);
    adp_hmac_hex(s_key, msg, strlen(msg), mac);
    ao_clear(&s_out);
    ao_raw(&s_out, "{\"hello\":{\"proto\":1,\"build\":");
    ao_str(&s_out, app_build_line());
    ao_raw(&s_out, ",\"commit\":");
    ao_str(&s_out, app_build_commit());
    ao_raw(&s_out, ",\"pid\":");
    ao_int(&s_out, (long long)pid);
#if defined(_WIN32)
    ao_raw(&s_out, ",\"platform\":\"windows\",\"nonce\":");
#else
    ao_raw(&s_out, ",\"platform\":\"linux\",\"nonce\":");
#endif
    ao_str(&s_out, mine);
    ao_raw(&s_out, ",\"mac\":");
    ao_str(&s_out, mac);
    ao_raw(&s_out, "}}");
    if (send_line(&s_out) != 0)
        refuse("the hello could not be sent (error %d)", sock_error());
    n = hs_line(line, sizeof line, why, sizeof why);
    if (n < 0)
        refuse("%s", why);
    char theirs[41];
    s_ta.used = 0;
    if (adp_auth_parse(line, (size_t)n, &s_ta, theirs, why, sizeof why) != 0)
        refuse("the client's auth: %s", why);
    snprintf(msg, sizeof msg, "client\n%s\n%s", mine, nonce);
    adp_hmac_hex(s_key, msg, strlen(msg), mac);
    if (!adp_equal_ct(mac, theirs, 40)) {
        ao_clear(&s_out);
        ao_raw(&s_out, "{\"refused\":{\"code\":\"key\",\"message\":\"the client's MAC is not made with this start's key\"}}");
        send_line(&s_out);
        refuse("the client's MAC is not made with this start's key: refused");
    }
    memset(s_key, 0, sizeof s_key);   /* (proved: not needed again) */
    set_timeout(s_sock, 0);           /* (from here the thread waits for lines with no bound) */
    {
        const int sndt = 30000;   /* (a client that stops reading: a send ends after 30 s, and with it the link) */
#if defined(_WIN32)
        DWORD t = (DWORD)sndt;
        setsockopt(s_sock, SOL_SOCKET, SO_SNDTIMEO, (const char *)&t, sizeof t);
#else
        struct timeval t = {sndt / 1000, 0};
        setsockopt(s_sock, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t);
#endif
    }
    /* the clock: held when the run is lockstep (the frames follow no clock: AURORA_TEST_LOCKSTEP=1 or --no-pace, and no
     * lobby), free otherwise */
    {
        const char *ls = getenv("AURORA_TEST_LOCKSTEP");
        int no_pace = 0, lobby = getenv("PICONET_SERVER") && *getenv("PICONET_SERVER");
        for (int i = 1; i < argc; i++)
            no_pace |= !strcmp(argv[i], "--no-pace"), lobby |= !strcmp(argv[i], "--lobby");
        s_lockstep = ((ls && ls[0] == '1') || no_pace) && !lobby;
        s_held = s_lockstep;
    }
#if defined(_WIN32)
    HANDLE t = CreateThread(NULL, 256 * 1024, reader_thread, NULL, 0, NULL);
    if (!t)
        refuse("the driver's thread could not be made (error %lu)", (unsigned long)GetLastError());
    CloseHandle(t);
#else
    pthread_t t;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 256 * 1024);
    const int r = pthread_create(&t, &at, reader_thread, NULL);
    pthread_attr_destroy(&at);
    if (r != 0)
        refuse("the driver's thread could not be made (%s)", strerror(r));
    pthread_detach(t);
#endif
    app_driver_on = 1, menu_tree_on = 1;
    app_at_end(at_end);
    ao_clear(&s_out);
    ao_raw(&s_out, "{\"ready\":{\"frame\":");
    ao_int(&s_out, (long long)app_frame_number());
    ao_raw(&s_out, ",\"clock\":\"");
    ao_raw(&s_out, mode_word());
    ao_raw(&s_out, "\",\"lockstep\":");
    ao_bool(&s_out, s_lockstep);
    ao_raw(&s_out, "}}");
    reply(&s_out);
    say("attached: 127.0.0.1:%ld, protocol %d, the clock %s (%s), shots %s", port, ADP_PROTO, mode_word(),
        s_lockstep ? "a lockstep run" : "the frames follow the clock", s_out_dir[0] ? s_out_dir : "not written (no PICONET_DRIVER_OUT)");
}
