/* app_presence.c: the player's status on Discord (app_presence.h; handbook/app.md "Discord status"). The launcher's
 * presence ported: the cards and their words are Launcher.Core Presence.cs's PresenceWords (word for word), the brand
 * Launcher.App Branding.cs's (the application 1561510653779255416, its large picture `logo` with the text "Piconet",
 * the button "Get Piconet"), the limits DiscordPresence.cs's (a card only when it changed, at most one every 5 s, the
 * last one wanted sent when the gap is over; without Discord the link tries again quietly; a log line for each change
 * of the connection, never a word to the player). The wire is Discord's local RPC as Lachee's DiscordRichPresence
 * (the launcher's) speaks it: frames of a little-endian opcode and length and a JSON text; the handshake
 * {"v":1,"client_id":ID}, Discord's READY, then SET_ACTIVITY commands; ping answered with pong.
 *
 * Three parts:
 *   the cards     presence_card_of: what the program's state is (presence_in) as Discord's status shows it; pure
 *   the link      its own thread: connects, sends, reads Discord's answers, tries again with a backoff (1 s up to
 *                 15 s); every wait is the thread's (a full pipe or a dead Discord costs the game thread nothing)
 *   the frame     app_presence_frame on the game thread: every quarter second the state read (the core's race, the
 *                 lobby's view, the board's snapshot: read only) and the card handed over under a lock the game thread
 *                 only ever tries (busy: the next quarter second)
 * The exit's stop (app_presence_stop, atexit) reads only file-scope statics (README-rollback.md's rule).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_report.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif
#include "app_presence.h"
#include "../menu/menu_lobby_words.h"   /* (the terms: menu_lobby_words.c; the test takes it too) */
#include "entry_cpu.h"
#include "app_launch.h"   /* app_at_end */
#include "app_tv.h"

/* ---- the brand (Launcher.App Branding.cs) and the words (Launcher.Core PresenceWords) ---- */
#define APPLICATION_ID "1561510653779255416"
#define LARGE_IMAGE "logo"
#define LARGE_TEXT "Piconet"
#define BUTTON_LABEL "Get Piconet"
#define BUTTON_URL "https://piconet.live"
/* the lobby's and a player's terms are the table's (menu_lobby_words.h: one term a thing, the same as Social's and the
 * lobby's screens); the card's own words beside them */
#define W_MENUS lw_word(LW_IN_THE_MENUS)
#define W_IN_A_LOBBY lw_word(LW_IN_A_LOBBY)
#define W_WATCHING lw_word(LW_SPECTATING)
#define W_PRACTISING "Practising"
#define W_REPLAY lw_word(LW_WATCHING_A_REPLAY)
#define W_REPLAY_IMG "Watching"   /* (a replay is watched; a live race is spectated: W_WATCHING) */
#define W_RACING lw_word(LW_RACING)
#define W_SOLO "Racing solo"
#define IMG_RACE "race"
#define IMG_WATCH "watch"
#define IMG_PRACTICE "practice"
#define DOT " \xC2\xB7 "   /* " · " */
#define LEAST_GAP_MS 5000   /* DiscordPresence.LeastGap: Discord takes five changes in twenty seconds */

/* ---- the cards ---- */
enum { PR_MENUS, PR_LOBBY, PR_PRACTICE, PR_REPLAY, PR_RACE, PR_SOLO /* a Solo race from the menu: no mode, no lobby */ };
enum { PR_RACER_RACING, PR_RACER_FINISHED, PR_RACER_OUT };      /* net_lobby.h app_lobby_racer.state */

typedef struct presence_racer {
    int seat, state, lap, place;   /* lap: laps completed; place: the mode's (0 none) */
    uint32_t total_ms;
    float distance;
} presence_racer;

/* what the card is made from (the launcher's PresenceInput, as the native program knows it) */
typedef struct presence_in {
    int game;                  /* PR_* */
    char course[64];           /* the race's course ("Port Town: Aero Dive"; "" none known) */
    int64_t since_ms;          /* when the race started, Unix ms (0 none) */
    /* the lobby (PR_LOBBY): the player's next as the lobby's screens say it (lw_own's `you`: LW_GATHERING, LW_NEXT_RACE,
     * LW_COURSE_VOTE, LW_MACHINES, ...; LW_SPECTATING while they watch its race), its members and seats */
    int you, players, capacity;
    /* the race (PR_RACE): its laps (0 none known) and the board's last snapshot (have 0: none yet) */
    int laps, have, local_seat, count;
    presence_racer racer[30];
} presence_in;

/* the launcher's PresenceCard */
typedef struct presence_card {
    char details[128], state[128], small_image[16], small_text[32];
    int64_t since_ms;
} presence_card;

static void card_set(presence_card *c, const char *details, const char *state, const char *image, const char *text,
                     int64_t since)
{
    memset(c, 0, sizeof *c);
    snprintf(c->details, sizeof c->details, "%s", details);
    snprintf(c->state, sizeof c->state, "%s", state ? state : "");
    snprintf(c->small_image, sizeof c->small_image, "%s", image ? image : "");
    snprintf(c->small_text, sizeof c->small_text, "%s", image && text ? text : "");
    c->since_ms = since;
}

/* ReplayWords.Ordinal */
static void ordinal(int n, char *out, size_t size)
{
    const int t = n % 100, u = n % 10;
    snprintf(out, size, "%d%s", n, t == 11 || t == 12 || t == 13 ? "th" : u == 1 ? "st" : u == 2 ? "nd" : u == 3 ? "rd" : "th");
}

/* RaceSnapshot.Standings' order: the mode's places first (by place), then finished (by time), racing, out; then the
 * distance covered (most first), then the seat. 1 when a goes before b. */
static int standing_before(const presence_racer *a, const presence_racer *b)
{
    const int pa = a->place > 0 ? 0 : 1, pb = b->place > 0 ? 0 : 1;
    if (pa != pb)
        return pa < pb;
    if (a->place != b->place)
        return a->place < b->place;
    const int sa = a->state == PR_RACER_FINISHED ? 0 : a->state == PR_RACER_RACING ? 1 : 2;
    const int sb = b->state == PR_RACER_FINISHED ? 0 : b->state == PR_RACER_RACING ? 1 : 2;
    if (sa != sb)
        return sa < sb;
    const uint32_t ta = a->state == PR_RACER_FINISHED ? a->total_ms : 0, tb = b->state == PR_RACER_FINISHED ? b->total_ms : 0;
    if (ta != tb)
        return ta < tb;
    if (a->distance != b->distance)
        return a->distance > b->distance;
    return a->seat < b->seat;
}

/* RaceStandings.Places: the seat's place (1 first), 0 none (knocked out, the mode placing no one) */
static int place_of(const presence_in *in, int seat)
{
    int order[30], n = 0, placed = 0;
    for (int i = 0; i < in->count && i < 30; i++) {
        placed |= in->racer[i].place > 0;
        int k = n++;   /* (an insertion: no qsort, handbook/app.md "ABI rules") */
        while (k > 0 && standing_before(&in->racer[i], &in->racer[order[k - 1]]))
            order[k] = order[k - 1], k--;
        order[k] = i;
    }
    int place = 0;
    for (int k = 0; k < n; k++) {
        const presence_racer *r = &in->racer[order[k]];
        if (!placed && r->state == PR_RACER_OUT)
            continue;
        place++;
        if (r->seat == seat)
            return place;
    }
    return 0;
}

static void watched(presence_card *c, const char *course)
{
    card_set(c, W_WATCHING, course[0] ? course : NULL, IMG_WATCH, W_WATCHING, 0);
}

/* PresenceWords.Of */
static void presence_card_of(const presence_in *in, presence_card *c)
{
    char line[128], place[48];
    switch (in->game) {
    case PR_REPLAY:
        card_set(c, W_REPLAY, NULL, IMG_WATCH, W_REPLAY_IMG, 0);
        return;
    case PR_PRACTICE:
        card_set(c, W_PRACTISING, in->course[0] ? in->course : NULL, IMG_PRACTICE, W_PRACTISING, in->since_ms);
        return;
    case PR_SOLO:   /* (main's decision 2026-11-17: "Racing solo" and the course) */
        card_set(c, W_SOLO, in->course[0] ? in->course : NULL, IMG_RACE, W_RACING, in->since_ms);
        return;
    case PR_RACE: {   /* Raced: the course, then the lap and the place ("Lap 2 / 3 · 5th of 30"); knocked out, watching */
        const char *course = in->course[0] ? in->course : W_RACING;
        const presence_racer *me = NULL;
        for (int i = 0; in->have && i < in->count && i < 30; i++)
            if (in->racer[i].seat == in->local_seat)
                me = &in->racer[i];
        if (!me) {
            card_set(c, course, lw_word(LW_RACE_STARTING), IMG_RACE, W_RACING, 0);
            return;
        }
        if (me->state == PR_RACER_OUT) {
            watched(c, in->course);
            return;
        }
        const int p = place_of(in, me->seat);
        place[0] = 0;
        if (p > 0) {
            char o[16];
            ordinal(p, o, sizeof o);
            snprintf(place, sizeof place, DOT "%s of %d", o, in->count);
        }
        if (me->state == PR_RACER_FINISHED)
            snprintf(line, sizeof line, "Finished%s", place);
        else if (in->laps > 0)
            snprintf(line, sizeof line, "Lap %d / %d%s", me->lap + 1 < in->laps ? me->lap + 1 : in->laps, in->laps, place);
        else
            snprintf(line, sizeof line, "Lap %d%s", me->lap + 1, place);
        card_set(c, course, line, IMG_RACE, W_RACING, in->since_ms);
        return;
    }
    case PR_LOBBY: {   /* InLobby: its members and the player's next, as the lobby's screens say it ("14/30 · Course vote");
                        * watching its race: Spectating */
        if (in->you == LW_SPECTATING) {
            watched(c, in->course);
            return;
        }
        snprintf(line, sizeof line, "%d/%d" DOT "%s", in->players, in->capacity, lw_word(in->you));
        card_set(c, W_IN_A_LOBBY, line, NULL, NULL, 0);
        return;
    }
    default:
        card_set(c, W_MENUS, NULL, NULL, NULL, 0);
        return;
    }
}

/* ---- the frames' JSON ---- */
static size_t json_string(char *out, size_t at, size_t size, const char *s)
{
    if (at < size)
        out[at] = '"';
    at++;
    for (; *s; s++) {
        const unsigned char ch = (unsigned char)*s;
        char e[8];
        int n;
        if (ch == '"' || ch == '\\')
            e[0] = '\\', e[1] = (char)ch, n = 2;
        else if (ch < 0x20)
            n = snprintf(e, sizeof e, "\\u%04x", ch);
        else
            e[0] = (char)ch, n = 1;
        for (int k = 0; k < n; k++, at++)
            if (at < size)
                out[at] = e[k];
    }
    if (at < size)
        out[at] = '"';
    return at + 1;
}

static size_t json_raw(char *out, size_t at, size_t size, const char *s)
{
    for (; *s; s++, at++)
        if (at < size)
            out[at] = *s;
    return at;
}

/* DiscordLink.Of as the library sends it: SET_ACTIVITY with the two lines, the pictures and their texts, the elapsed
 * time's start and the button; card NULL: the activity cleared. The text's length (it fits when < size). */
static size_t activity_json(const presence_card *c, unsigned long pid, unsigned nonce, char *out, size_t size)
{
    char num[64];
    size_t at = 0;
    snprintf(num, sizeof num, "%lu", pid);
    at = json_raw(out, at, size, "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":");
    at = json_raw(out, at, size, num);
    if (c) {
        at = json_raw(out, at, size, ",\"activity\":{\"details\":");
        at = json_string(out, at, size, c->details);
        if (c->state[0])
            at = json_raw(out, at, size, ",\"state\":"), at = json_string(out, at, size, c->state);
        if (c->since_ms > 0) {
            snprintf(num, sizeof num, "%lld", (long long)c->since_ms);
            at = json_raw(out, at, size, ",\"timestamps\":{\"start\":"), at = json_raw(out, at, size, num), at = json_raw(out, at, size, "}");
        }
        at = json_raw(out, at, size, ",\"assets\":{\"large_image\":\"" LARGE_IMAGE "\",\"large_text\":\"" LARGE_TEXT "\"");
        if (c->small_image[0]) {
            at = json_raw(out, at, size, ",\"small_image\":"), at = json_string(out, at, size, c->small_image);
            at = json_raw(out, at, size, ",\"small_text\":"), at = json_string(out, at, size, c->small_text);
        }
        at = json_raw(out, at, size, "},\"buttons\":[{\"label\":\"" BUTTON_LABEL "\",\"url\":\"" BUTTON_URL "\"}]}");
    }
    snprintf(num, sizeof num, "%u", nonce);
    at = json_raw(out, at, size, "},\"nonce\":\"");
    at = json_raw(out, at, size, num);
    at = json_raw(out, at, size, "\"}");
    if (at < size)
        out[at] = 0;
    else if (size)
        out[size - 1] = 0;
    return at;
}

/* ---- the link: Discord's local IPC, on the link's thread only ---- */
#define ENDPOINT_MAX 512
static char s_test_endpoint[ENDPOINT_MAX];   /* PICONET_DISCORD_PIPE's (the only endpoint then), "" Discord's own */
#if defined(_WIN32)
static HANDLE s_pipe = INVALID_HANDLE_VALUE;
#else
static int s_fd = -1;
#endif

static uint64_t mono_ms(void)
{
#if defined(_WIN32)
    return GetTickCount64();
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
#endif
}

static int64_t unix_ms(void)
{
#if defined(_WIN32)
    FILETIME f;
    GetSystemTimeAsFileTime(&f);
    const uint64_t t = ((uint64_t)f.dwHighDateTime << 32) | f.dwLowDateTime;   /* 100 ns since 1601 */
    return (int64_t)(t / 10000u) - 11644473600000LL;
#else
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
#endif
}

static void nap_ms(int ms)
{
#if defined(_WIN32)
    Sleep((DWORD)ms);
#else
    struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&t, NULL);
#endif
}

/* The link thread's wake (2026-11-21, handbook/app.md "How a thread waits"): set by the game thread when it hands a new
 * card over (app_presence_frame) and by the stop. Every wait of the thread also waits on it, and on Discord's bytes
 * (Windows: an overlapped read of the pipe; Linux: poll on the socket), so the thread sleeps until a card, an answer,
 * the stop or its own next moment (the next try, the 5 s READY limit, the gap between cards); until then it looked
 * every 100 ms (10 wakes a second for the program's life, with Discord or without). */
#if defined(_WIN32)
static HANDLE s_wake;   /* auto-reset: a wake while the thread works makes its next wait return at once */
static void link_wake(void)
{
    if (s_wake)
        SetEvent(s_wake);
}
static int link_wake_make(void) { return (s_wake = CreateEventW(NULL, FALSE, FALSE, NULL)) ? 0 : -1; }
#else
static int s_wake_fd[2] = {-1, -1};   /* a pipe: link_wake writes a byte, the thread's waits read them all */
static void link_wake(void)
{
    if (s_wake_fd[1] >= 0) {
        const char b = 1;
        const ssize_t r = write(s_wake_fd[1], &b, 1);   /* (full: a wake is waiting already) */
        (void)r;
    }
}
static int link_wake_make(void)
{
    if (pipe(s_wake_fd) != 0)
        return -1;
    for (int k = 0; k < 2; k++)
        fcntl(s_wake_fd[k], F_SETFL, fcntl(s_wake_fd[k], F_GETFL) | O_NONBLOCK), fcntl(s_wake_fd[k], F_SETFD, FD_CLOEXEC);
    return 0;
}
static void link_wake_drain(void)
{
    char b[64];
    while (read(s_wake_fd[0], b, sizeof b) > 0) {
    }
}
#endif
/* the thread's wait with no link: until MS have gone (-1: no end) or a wake */
static void link_nap(int ms)
{
#if defined(_WIN32)
    WaitForSingleObject(s_wake, ms < 0 ? INFINITE : (DWORD)ms);
#else
    struct pollfd q = {s_wake_fd[0], POLLIN, 0};
    if (poll(&q, 1, ms) > 0)
        link_wake_drain();
#endif
}

#if defined(_WIN32)
/* the pipe's overlapped I/O (the thread's alone): one read waits at a time, into s_rd_buf, across the thread's waits */
static OVERLAPPED s_rd, s_wr;
static uint8_t s_rd_buf[4096];
static int s_rd_pending;
#endif

static int link_is_open(void)
{
#if defined(_WIN32)
    return s_pipe != INVALID_HANDLE_VALUE;
#else
    return s_fd >= 0;
#endif
}

static void link_close(void)
{
#if defined(_WIN32)
    if (s_pipe != INVALID_HANDLE_VALUE) {
        if (s_rd_pending) {   /* (the read let go before the handle: it writes into s_rd_buf until it ends) */
            DWORD got = 0;
            CancelIoEx(s_pipe, &s_rd);
            GetOverlappedResult(s_pipe, &s_rd, &got, TRUE);
            s_rd_pending = 0;
        }
        CloseHandle(s_pipe), s_pipe = INVALID_HANDLE_VALUE;
    }
#else
    if (s_fd >= 0)
        close(s_fd), s_fd = -1;
#endif
}

static int link_open_at(const char *path)
{
#if defined(_WIN32)
    if (!s_rd.hEvent && !(s_rd.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL)))
        return -1;
    if (!s_wr.hEvent && !(s_wr.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL)))
        return -1;
    HANDLE h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    s_pipe = h;
    return 0;
#else
    struct sockaddr_un a;
    if (strlen(path) >= sizeof a.sun_path)
        return -1;
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISSOCK(st.st_mode))
        return -1;
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return -1;
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    memcpy(a.sun_path, path, strlen(path) + 1);
    if (connect(fd, (struct sockaddr *)&a, sizeof a) != 0) {
        close(fd);
        return -1;
    }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    s_fd = fd;
    return 0;
#endif
}

/* the endpoints in Lachee's order: the test's alone, else discord-ipc-0..9 (Linux: in each of the folders Discord's
 * socket can be in, its Flatpak's and Snap's below them) */
static int link_open(void)
{
    char path[ENDPOINT_MAX + 64];
    if (s_test_endpoint[0])
        return link_open_at(s_test_endpoint);
#if defined(_WIN32)
    for (int n = 0; n < 10; n++) {
        snprintf(path, sizeof path, "\\\\.\\pipe\\discord-ipc-%d", n);
        if (link_open_at(path) == 0)
            return 0;
    }
#else
    const char *dirs[5] = {getenv("XDG_RUNTIME_DIR"), getenv("TMPDIR"), getenv("TMP"), getenv("TEMP"), "/tmp"};
    static const char *const subs[3] = {"", "app/com.discordapp.Discord/", "snap.discord/"};
    for (int d = 0; d < 5; d++)
        for (int s = 0; dirs[d] && dirs[d][0] && s < 3; s++)
            for (int n = 0; n < 10; n++) {
                snprintf(path, sizeof path, "%s/%sdiscord-ipc-%d", dirs[d], subs[s], n);
                if (link_open_at(path) == 0)
                    return 0;
            }
#endif
    return -1;
}

/* all of it written (the thread waits; the game never does): 0, or -1 (the link to be dropped) */
static int link_write(const uint8_t *p, size_t n)
{
#if defined(_WIN32)
    while (n) {
        DWORD w = 0;
        ResetEvent(s_wr.hEvent);
        if (!WriteFile(s_pipe, p, (DWORD)n, NULL, &s_wr) && GetLastError() != ERROR_IO_PENDING)
            return -1;
        if (!GetOverlappedResult(s_pipe, &s_wr, &w, TRUE) || w == 0)   /* (waited for, as the plain write was) */
            return -1;
        p += w, n -= w;
    }
    return 0;
#else
    const uint64_t until = mono_ms() + 2000;
    while (n) {
        const ssize_t w = send(s_fd, p, n, MSG_NOSIGNAL);
        if (w > 0) {
            p += w, n -= (size_t)w;
            continue;
        }
        if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) && mono_ms() < until) {
            struct pollfd q = {s_fd, POLLOUT, 0};
            poll(&q, 1, 100);
            continue;
        }
        return -1;   /* (a pipe full for 2 s: Discord does not read; dropped and made again later) */
    }
    return 0;
#endif
}

/* what has come, waiting for it until WAIT_MS have gone (-1: no end) or a wake: the bytes read, 0 none, -1 the link
 * closed */
static int link_read(uint8_t *buf, int room, int wait_ms)
{
#if defined(_WIN32)
    if (!s_rd_pending) {
        const DWORD ask = room < (int)sizeof s_rd_buf ? (DWORD)room : (DWORD)sizeof s_rd_buf;
        if (!ask)
            return 0;
        ResetEvent(s_rd.hEvent);
        s_rd.Offset = s_rd.OffsetHigh = 0;
        if (!ReadFile(s_pipe, s_rd_buf, ask, NULL, &s_rd) && GetLastError() != ERROR_IO_PENDING)
            return -1;
        s_rd_pending = 1;   /* (done at once or later: its event says so) */
    }
    const HANDLE both[2] = {s_rd.hEvent, s_wake};
    const DWORD r = WaitForMultipleObjects(2, both, FALSE, wait_ms < 0 ? INFINITE : (DWORD)wait_ms);
    if (r != WAIT_OBJECT_0)
        return r == WAIT_OBJECT_0 + 1 || r == WAIT_TIMEOUT ? 0 : -1;
    DWORD got = 0;
    s_rd_pending = 0;
    if (!GetOverlappedResult(s_pipe, &s_rd, &got, FALSE) || (int)got > room)
        return -1;   /* (the pipe broken: Discord gone) */
    memcpy(buf, s_rd_buf, got);
    return (int)got;
#else
    struct pollfd q[2] = {{s_fd, POLLIN, 0}, {s_wake_fd[0], POLLIN, 0}};
    const int r = poll(q, 2, wait_ms);
    if (r <= 0)
        return r < 0 && errno != EINTR ? -1 : 0;
    if (q[1].revents)
        link_wake_drain();
    if (!q[0].revents)
        return 0;
    const ssize_t got = recv(s_fd, buf, (size_t)room, 0);
    if (got == 0)
        return -1;
    if (got < 0)
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? 0 : -1;
    return (int)got;
#endif
}

enum { OP_HANDSHAKE, OP_FRAME, OP_CLOSE, OP_PING, OP_PONG };

static int link_send(uint32_t op, const char *text, size_t n)
{
    uint8_t head[8];
    for (int k = 0; k < 4; k++)
        head[k] = (uint8_t)(op >> (8 * k)), head[4 + k] = (uint8_t)((uint32_t)n >> (8 * k));
    return link_write(head, sizeof head) == 0 && link_write((const uint8_t *)text, n) == 0 ? 0 : -1;
}

/* ---- the hand-over between the game thread and the link's ---- */
#if defined(_WIN32)
static SRWLOCK s_lock = SRWLOCK_INIT;
static int lock_try(void) { return TryAcquireSRWLockExclusive(&s_lock) ? 1 : 0; }
static void lock_take(void) { AcquireSRWLockExclusive(&s_lock); }
static void lock_give(void) { ReleaseSRWLockExclusive(&s_lock); }
static HANDLE s_thread;
#else
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static int lock_try(void) { return pthread_mutex_trylock(&s_lock) == 0; }
static void lock_take(void) { pthread_mutex_lock(&s_lock); }
static void lock_give(void) { pthread_mutex_unlock(&s_lock); }
#endif
static presence_card s_wanted;   /* under s_lock: the card the game's state makes now */
static int s_have_wanted;        /* under s_lock */
static int s_stop;               /* (atomics) the game thread's: stop now */
static int s_done;               /* the link's: its thread has ended */
static int s_heard;              /* the link's: its last word (HEARD_*), for the game thread's log */
static int s_started;            /* the game thread's: the thread was made (the exit's stop waits for it) */
static int s_gap_ms = LEAST_GAP_MS;
enum { HEARD_NONE, HEARD_READY, HEARD_NOT_FOUND, HEARD_LOST };

static void heard(int what) { __atomic_store_n(&s_heard, what, __ATOMIC_RELEASE); }

/* the link's thread: connect, the handshake, READY; then each card wanted that differs from the last sent, at most one
 * every s_gap_ms; Discord's ping answered; a close, an error or no READY within 5 s drops the link, which is made again
 * after the backoff. At the stop the card is cleared first. */
static void link_run(void)
{
    static uint8_t buf[1 << 16];   /* (the thread's alone: Discord's answers) */
    static char text[4096];
    presence_card sent, want;
    int have = 0, ready = 0, sent_any = 0;
    unsigned nonce = 1;
    uint64_t next_try = 0, opened_at = 0, sent_at = 0, backoff = 1000;
    uint64_t due = 0;   /* the thread's next moment of its own while the link is open (0: none; a card or bytes wake it) */
    const unsigned long pid =
#if defined(_WIN32)
        (unsigned long)GetCurrentProcessId();
#else
        (unsigned long)getpid();
#endif
    while (!__atomic_load_n(&s_stop, __ATOMIC_ACQUIRE)) {
        uint64_t now = mono_ms();
        if (!link_is_open()) {
            if (now < next_try) {
                link_nap((int)(next_try - now));   /* (or the stop) */
                continue;
            }
            if (link_open() != 0) {
                heard(HEARD_NOT_FOUND);
                next_try = now + backoff, backoff = backoff * 2 > 15000 ? 15000 : backoff * 2;
                continue;
            }
            static const char hello[] = "{\"v\":1,\"client_id\":\"" APPLICATION_ID "\"}";
            have = 0, ready = 0, sent_any = 0, opened_at = now, due = now + 5001;
            if (link_send(OP_HANDSHAKE, hello, sizeof hello - 1) != 0)
                goto lost;
        }
        now = mono_ms();
        const int got = link_read(buf + have, (int)sizeof buf - have, !due ? -1 : due <= now ? 0 : (int)(due - now));
        if (got < 0)
            goto lost;
        have += got;
        while (have >= 8) {   /* the frames come whole or in parts: each one taken once all of it is here */
            const uint32_t op = buf[0] | buf[1] << 8 | buf[2] << 16 | (uint32_t)buf[3] << 24;
            const uint32_t n = buf[4] | buf[5] << 8 | buf[6] << 16 | (uint32_t)buf[7] << 24;
            if (n > sizeof buf - 8)
                goto lost;
            if ((uint32_t)have < 8 + n)
                break;
            if (op == OP_CLOSE)
                goto lost;
            if (op == OP_PING && link_send(OP_PONG, (const char *)buf + 8, n) != 0)
                goto lost;
            if (op == OP_FRAME && !ready) {
                const uint32_t look = n < 4096 ? n : 4096;
                for (uint32_t k = 0; k + 13 <= look; k++)   /* {"cmd":"DISPATCH",...,"evt":"READY",...} */
                    if (memcmp(buf + 8 + k, "\"evt\":\"READY\"", 13) == 0) {
                        ready = 1, backoff = 1000;
                        heard(HEARD_READY);
                        break;
                    }
            }
            memmove(buf, buf + 8 + n, (size_t)have - 8 - n);
            have -= 8 + (int)n;
        }
        if (have == (int)sizeof buf)
            goto lost;
        if (!ready) {
            if (mono_ms() - opened_at > 5000)
                goto lost;
            due = opened_at + 5001;   /* (READY's limit) */
            continue;
        }
        due = 0;
        lock_take();   /* (the game thread only tries this lock: it never waits on the link) */
        const int wanted = s_have_wanted;
        if (wanted)
            want = s_wanted;
        lock_give();
        now = mono_ms();
        if (wanted && (!sent_any || memcmp(&want, &sent, sizeof want) != 0)) {
            if (sent_at && now < sent_at + (uint64_t)s_gap_ms) {
                due = sent_at + (uint64_t)s_gap_ms;   /* (the gap's end: then the newest card wanted) */
                continue;
            }
            const size_t len = activity_json(want.details[0] ? &want : NULL, pid, nonce++, text, sizeof text);
            sent_at = now;
            if (len >= sizeof text || link_send(OP_FRAME, text, len) != 0)
                goto lost;
            sent = want, sent_any = 1;
        }
        continue;
    lost:
        if (link_is_open())
            heard(HEARD_LOST);
        link_close();
        have = 0, ready = 0, sent_any = 0, due = 0;
        next_try = mono_ms() + backoff, backoff = backoff * 2 > 15000 ? 15000 : backoff * 2;
    }
    if (link_is_open() && ready && sent_any) {   /* the stop: the card cleared, as DiscordPresence's Close(clear) */
        const size_t len = activity_json(NULL, pid, nonce++, text, sizeof text);
        if (len < sizeof text)
            link_send(OP_FRAME, text, len);
    }
    link_close();
}

#if defined(_WIN32)
static DWORD WINAPI link_thread(LPVOID unused)
{
    (void)unused;
    link_run();
    __atomic_store_n(&s_done, 1, __ATOMIC_RELEASE);
    return 0;
}
#else
static void *link_thread(void *unused)
{
    (void)unused;
    link_run();
    __atomic_store_n(&s_done, 1, __ATOMIC_RELEASE);
    return NULL;
}
#endif

/* the exit's stop: the thread told, at most half a second given to clear the card and close (then the process ends) */
void app_presence_stop(void)
{
    if (!s_started)
        return;
    __atomic_store_n(&s_stop, 1, __ATOMIC_RELEASE);
    link_wake();
    for (int k = 0; k < 50 && !__atomic_load_n(&s_done, __ATOMIC_ACQUIRE); k++)
        nap_ms(10);
}

static int link_start(void)
{
    if (link_wake_make() != 0)
        return -1;
#if defined(_WIN32)
    s_thread = CreateThread(NULL, 256 * 1024, link_thread, NULL, 0, NULL);
    if (!s_thread)
        return -1;
    SetThreadPriority(s_thread, THREAD_PRIORITY_BELOW_NORMAL);
#else
    pthread_t t;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 256 * 1024);
    const int r = pthread_create(&t, &at, link_thread, NULL);
    pthread_attr_destroy(&at);
    if (r != 0)
        return -1;
    pthread_detach(t);
#endif
    s_started = 1;
    app_at_end(app_presence_stop);
    return 0;
}

/* ---- settings.json's "showOnDiscord": a top-level member, read at the start; Options' "Discord status" tells its
 * changes (app_presence_setting) ---- */
static const char *js_ws(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    return p;
}
static const char *js_string_end(const char *p)   /* p at the opening quote: past the closing one, NULL none */
{
    for (p++; *p; p++) {
        if (*p == '\\' && p[1])
            p++;
        else if (*p == '"')
            return p + 1;
    }
    return NULL;
}
static const char *js_value_end(const char *p)
{
    p = js_ws(p);
    if (*p == '"')
        return js_string_end(p);
    if (*p == '{' || *p == '[') {
        int depth = 0;
        for (; *p; p++) {
            if (*p == '"') {
                if (!(p = js_string_end(p)))
                    return NULL;
                p--;
            } else if (*p == '{' || *p == '[')
                depth++;
            else if ((*p == '}' || *p == ']') && --depth == 0)
                return p + 1;
        }
        return NULL;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n')
        p++;
    return p;
}
/* the member `key` of the object in text: 1 true, 0 false, -1 absent or another kind of value (the default then) */
static int json_top_bool(const char *text, const char *key)
{
    const char *p = js_ws(text);
    if (*p != '{')
        return -1;
    p = js_ws(p + 1);
    const size_t kn = strlen(key);
    while (*p == '"') {
        const char *k = p + 1, *e = js_string_end(p);
        if (!e)
            return -1;
        const int match = (size_t)(e - 1 - k) == kn && memcmp(k, key, kn) == 0;
        p = js_ws(e);
        if (*p != ':')
            return -1;
        p = js_ws(p + 1);
        if (match)
            return strncmp(p, "true", 4) == 0 ? 1 : strncmp(p, "false", 5) == 0 ? 0 : -1;
        if (!(p = js_value_end(p)))
            return -1;
        p = js_ws(p);
        if (*p != ',')
            return -1;
        p = js_ws(p + 1);
    }
    return -1;
}

#ifndef APP_PRESENCE_TEST
/* ---- the frame: the program's state, read only ---- */
#include "app_core.h"
#include "app_paths.h"
#include "app_rt.h"
#include "menu_online.h"
#include "../net/net_lobby.h"
#include "sim_os.h"
#include "sim_image.h"

void menu_course_words(uint32_t course, char *venue, size_t vn, char *track, size_t tn);   /* menu_coursepick.c */
extern int app_window_width;   /* app_window.c: the program's window (0: none) */

static int s_on;                 /* 0 not decided, 1 on, -1 off */
static int s_setting = -1;       /* "showOnDiscord" as last known: -1 not read yet, 0 off, 1 on */
static int s_off_by_setting;     /* the start decided off for the setting alone (turned on later: decided again) */
int app_direct_race_is_practice(void);   /* app_direct.c: the race from the menu is a Practice's (else a Solo race) */
static uint64_t s_next_look;     /* the next quarter second's state read */
static presence_card s_made;     /* the last card made (handed over or still to hand) */
static int s_made_any, s_handed; /* one made; it is the one the link holds */
static int s_logged;             /* the last link word written to the log */
static int s_was = -1;           /* the last state's PR_* */
static int64_t s_since;          /* the race's start (Unix ms), kept while the same race shows */
static menu_online_view s_view;  /* (statics, not the game stack's: the race's sim stack runs this frame) */
static app_lobby_snapshot s_snap;
static presence_in s_in;
typedef int(SIM_HOSTCALL *board_reader)(app_lobby_snapshot *out);   /* app_core.cpp's ReadBoard: a host unit's */

static void course_text(uint32_t course, char *out, size_t n)
{
    char venue[32], track[48];
    menu_course_words(course, venue, sizeof venue, track, sizeof track);
    if (track[0])
        snprintf(out, n, "%s: %s", venue, track);
    else
        snprintf(out, n, "%s", venue);
}

/* the player's setting (Launcher.Core Settings ShowOnDiscord, true by default) */
static int setting_on(void)
{
    char path[1024];
    if (app_path_file(APP_PATH_PROGRAM, "settings.json", 0, path, sizeof path) != 0)
        return 1;
    FILE *f = fopen(path, "rb");
    if (!f)
        return 1;
    static char text[1 << 20];
    const size_t n = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[n] = 0;
    return json_top_bool(text, "showOnDiscord") != 0;
}

static void decide(void)
{
    s_on = -1;
    const char *test = getenv("PICONET_DISCORD_PIPE"), *gap = getenv("PICONET_DISCORD_GAP_MS");
    /* a hidden or headless run: off. Hidden is the start's (entry_cpu.h app_start_hidden_env, latched at the process's
     * start): read live here, at the first frame, AURORA_HIDDEN_WINDOW is Aurora's own switch, which gfx_aurora.c sets
     * in every run at GXInit, and every player's start was taken for a hidden one (until native/r070-fix-a) */
    const int off = app_window_width <= 0 || app_start_hidden_env();
    if (app_tv_on()) {   /* Piconet TV (app_tv.h): the stream's machine has no player's status */
        app_report("discord", "off", "Piconet TV (--tv)");
        return;
    }
    if (app_start_test_log()) {
        const char *now = getenv("AURORA_HIDDEN_WINDOW");   /* (said only: never decided by) */
        app_say("Discord status: the start is %s; AURORA_HIDDEN_WINDOW now %s; the window %d px wide: a player's rule says %s",
                app_start_latch_words(), now ? now : "unset", app_window_width, off ? "off" : "on");
    }
    if (test && test[0]) {
        if (strstr(test, "discord-ipc-")) {   /* a test never reaches the player's own Discord */
            app_say("Discord status: off (PICONET_DISCORD_PIPE names Discord's own endpoint: refused)");
            app_report("discord", "off", "PICONET_DISCORD_PIPE names Discord's own endpoint: refused");
            return;
        }
#if defined(_WIN32)
        snprintf(s_test_endpoint, sizeof s_test_endpoint, "%s%s", strncmp(test, "\\\\.\\pipe\\", 9) == 0 ? "" : "\\\\.\\pipe\\", test);
#else
        snprintf(s_test_endpoint, sizeof s_test_endpoint, "%s", test);
#endif
        if (gap && atoi(gap) > 0)
            s_gap_ms = atoi(gap);
    } else if (off) {
        if (app_start_test_log())
            app_say("Discord status: off (a hidden or headless run)");
        if (app_window_width <= 0)
            app_report("discord", "off", "a headless run: no window (its width %d)", app_window_width);
        else
            app_report("discord", "off", "%s", app_start_latch_words());
        return;   /* (a hidden or headless run: off; said in the start report in every run) */
    }
    if (s_setting < 0)
        s_setting = setting_on();
    if (!s_setting) {
        s_off_by_setting = 1;
        app_say("Discord status: off (settings.json showOnDiscord false)");
        app_report("discord", "off", "settings.json showOnDiscord false (Options)");
        return;
    }
    /* APP_TEST_START_AS_PLAYER with no test's endpoint: the player's rules all the way (the setting above), and only the
     * link to the player's own Discord never made (until 2026-11-21 it stopped before the setting was read) */
    if (!s_test_endpoint[0] && app_start_test_as_player()) {
        app_say("Discord status: on by a player's start's rules; never linked in a test (APP_TEST_START_AS_PLAYER): "
                "PICONET_DISCORD_PIPE names a test's endpoint");
        app_report("discord", "off", "on by a player's start's rules (settings.json showOnDiscord on), but "
                                     "APP_TEST_START_AS_PLAYER never links Discord (PICONET_DISCORD_PIPE names a test's endpoint)");
        return;
    }
    if (link_start() != 0) {
        app_say("Discord status: off (its thread could not be made)");
        app_report("discord", "off", "its thread could not be made");
        return;
    }
    s_on = 1;
    app_report("discord", "on", "%s", s_test_endpoint[0] ? "linked to the test's endpoint only (PICONET_DISCORD_PIPE)"
                                                         : "by rule: a shown window and settings.json showOnDiscord on");
    if (s_test_endpoint[0])
        app_say("Discord status: on, the test's endpoint %s only (a card at most every %d ms)", s_test_endpoint, s_gap_ms);
    else
        app_say("Discord status: on");
}

/* the state as the card's input (the launcher's PresenceNow) */
static void look(presence_in *in)
{
    memset(in, 0, sizeof *in);
    in->game = PR_MENUS;
    const int64_t now = unix_ms();
    if (app_core_menu_race()) {
        const board_reader board = (board_reader)app_lobby_board_reader;
        in->game = app_core_menu_replay() ? PR_REPLAY : board ? PR_RACE : app_direct_race_is_practice() ? PR_PRACTICE : PR_SOLO;
        course_text(sim_img_race(SIM_IMG_RACE_COURSE), in->course, sizeof in->course);
        if (in->game != s_was)
            s_since = in->game == PR_PRACTICE || in->game == PR_SOLO ? now : 0;   /* (a practice, a Solo race: the time it has been shown) */
        if (in->game == PR_RACE) {
            if (app_lobby_on()) {
                app_lobby_view(&s_view);
                in->laps = s_view.laps > 0 ? s_view.laps : 0;
            }
            if (board(&s_snap) && s_snap.count > 0) {
                in->have = 1, in->local_seat = (int)s_snap.local_seat, in->count = s_snap.count < 30 ? (int)s_snap.count : 30;
                for (int i = 0; i < in->count; i++) {
                    const app_lobby_racer *r = &s_snap.racers[i];
                    presence_racer *o = &in->racer[i];
                    o->seat = r->seat, o->state = r->state, o->lap = r->lap, o->place = r->place;
                    o->total_ms = r->total_ms, o->distance = r->distance;
                    /* AppState.HeardGo: the race's start, once a race: its clock at its first count, back from now */
                    if (o->seat == in->local_seat && r->total_ms > 0 && !s_since)
                        s_since = now - (int64_t)r->total_ms;
                }
            }
        }
        in->since_ms = s_since;
    } else if (app_lobby_on() && app_lobby_in_lobby()) {
        app_lobby_view(&s_view);
        in->game = PR_LOBBY;
        lw_record r;
        lw_own(&s_view, -1, &r);
        in->you = s_view.watch_race == 2 ? LW_SPECTATING : r.you.term, in->capacity = s_view.capacity;
        in->players = s_view.nplayer;
        if (s_view.course >= 0)
            course_text((uint32_t)s_view.course, in->course, sizeof in->course);
        else
            snprintf(in->course, sizeof in->course, "%s", s_view.course_name);
    }
    if (in->game != PR_RACE && in->game != PR_PRACTICE && in->game != PR_SOLO)
        s_since = 0;
    s_was = in->game;
}

void app_presence_setting(int on)
{
    on = on != 0;
    if (!s_on || s_setting == on)   /* (not decided yet: decide reads the file; or as it was) */
        return;
    s_setting = on;
    if (on && s_on < 0 && s_off_by_setting)
        s_on = 0, s_off_by_setting = 0;   /* off at the start for the setting alone: decided again at the next frame */
    s_made_any = 0;   /* (the card made again: none while off) */
    if (s_on >= 0)
        app_say("Discord status: %s (Options)", on ? "on" : "off, the card cleared");
}

void app_presence_frame(void)
{
    if (!s_on)
        decide();
    if (s_on < 0)
        return;
    const int word = __atomic_load_n(&s_heard, __ATOMIC_ACQUIRE);
    if (word != s_logged) {   /* (DiscordPresence.Heard: each change of the connection, once) */
        s_logged = word;
        app_say("%s", word == HEARD_READY ? "Discord status: connected"
                    : word == HEARD_NOT_FOUND ? "Discord status: no Discord found (trying again quietly)"
                                              : "Discord status: connection lost (trying again quietly)");
    }
    const uint64_t now = mono_ms();
    if (now >= s_next_look) {
        s_next_look = now + 250;
        look(&s_in);
        presence_card c;
        presence_card_of(&s_in, &c);
        if (!s_setting)
            memset(&c, 0, sizeof c);   /* Options turned the status off: no card (the link clears it) */
        if (!s_made_any || memcmp(&c, &s_made, sizeof c) != 0)
            s_made = c, s_made_any = 1, s_handed = 0;
    }
    if (s_made_any && !s_handed && lock_try()) {   /* busy: again next frame, never a wait */
        s_wanted = s_made, s_have_wanted = 1;
        lock_give();
        s_handed = 1;
        link_wake();
    }
}
#endif
