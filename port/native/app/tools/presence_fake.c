/* presence_fake.c: a stand-in for Discord's local IPC, for app_presence.c's tests (handbook/app.md "Discord status").
 *   presence_fake ENDPOINT OUT SECONDS
 * ENDPOINT: Linux a unix socket's path (made, and removed at the end); Windows a pipe's name (\\.\pipe\NAME, never
 * discord-ipc-N: refused). It takes one client at a time: answers the handshake with a READY, each command with an
 * answer of its own, a ping with a pong; and writes every frame it gets to OUT, a line each:
 *   MS OP TEXT     (MS: ms since the fake started; OP: 0 handshake, 1 frame, 2 close, 3 ping)
 * plus "MS connected" and "MS gone" for each client. It ends by itself after SECONDS (no window, no input: stop it
 * only by its exact PID if ever needed). Build: tools/presence-test.sh.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <pthread.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

static FILE *s_out;
static char s_path[512];
static int s_seconds;

static long long ms_now(void)
{
#if defined(_WIN32)
    static ULONGLONG t0;
    if (!t0)
        t0 = GetTickCount64();
    return (long long)(GetTickCount64() - t0);
#else
    static struct timespec t0;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    if (!t0.tv_sec && !t0.tv_nsec)
        t0 = t;
    return (long long)(t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000;
#endif
}

static void note(const char *what, const char *text, uint32_t n)
{
    fprintf(s_out, "%lld %s ", ms_now(), what);
    fwrite(text, 1, n, s_out);
    fputc('\n', s_out);
    fflush(s_out);
}

#if defined(_WIN32)
static HANDLE s_h = INVALID_HANDLE_VALUE;
static int get(void *p, uint32_t n)
{
    uint8_t *b = p;
    while (n) {
        DWORD got = 0;
        if (!ReadFile(s_h, b, n, &got, NULL) || !got)
            return -1;
        b += got, n -= got;
    }
    return 0;
}
static int put(const void *p, uint32_t n)
{
    DWORD w = 0;
    return WriteFile(s_h, p, n, &w, NULL) && w == n ? 0 : -1;
}
static DWORD WINAPI ender(LPVOID u)
{
    (void)u;
    Sleep((DWORD)s_seconds * 1000);
    note("end", "", 0);
    ExitProcess(0);
    return 0;
}
#else
static int s_c = -1;
static int get(void *p, uint32_t n)
{
    uint8_t *b = p;
    while (n) {
        const ssize_t got = recv(s_c, b, n, 0);
        if (got <= 0)
            return -1;
        b += got, n -= (uint32_t)got;
    }
    return 0;
}
static int put(const void *p, uint32_t n) { return send(s_c, p, n, MSG_NOSIGNAL) == (ssize_t)n ? 0 : -1; }
static void *ender(void *u)
{
    (void)u;
    sleep((unsigned)s_seconds);
    note("end", "", 0);
    unlink(s_path);
    _exit(0);
    return NULL;
}
#endif

static int frame(uint32_t op, const char *text)
{
    const uint32_t n = (uint32_t)strlen(text);
    uint8_t head[8];
    for (int k = 0; k < 4; k++)
        head[k] = (uint8_t)(op >> (8 * k)), head[4 + k] = (uint8_t)(n >> (8 * k));
    return put(head, 8) == 0 && put(text, n) == 0 ? 0 : -1;
}

/* one client, until it goes */
static void serve(void)
{
    static char text[1 << 16];
    note("connected", "", 0);
    for (;;) {
        uint8_t head[8];
        if (get(head, 8) != 0)
            break;
        const uint32_t op = head[0] | head[1] << 8 | head[2] << 16 | (uint32_t)head[3] << 24;
        const uint32_t n = head[4] | head[5] << 8 | head[6] << 16 | (uint32_t)head[7] << 24;
        if (n >= sizeof text || get(text, n) != 0)
            break;
        text[n] = 0;
        char what[8];
        snprintf(what, sizeof what, "%u", op);
        note(what, text, n);
        if (op == 0)
            frame(1, "{\"cmd\":\"DISPATCH\",\"data\":{\"v\":1,\"config\":{\"cdn_host\":\"cdn.example\",\"api_endpoint\":\"//example\","
                     "\"environment\":\"test\"},\"user\":{\"id\":\"1\",\"username\":\"fake\",\"discriminator\":\"0\"}},"
                     "\"evt\":\"READY\",\"nonce\":null}");
        else if (op == 1) {
            const char *nonce = strstr(text, "\"nonce\":");
            char reply[256];
            snprintf(reply, sizeof reply, "{\"cmd\":\"SET_ACTIVITY\",\"data\":null,\"evt\":null,%s", nonce ? nonce : "\"nonce\":null}");
            frame(1, reply);
        } else if (op == 3)
            frame(4, text);
        else if (op == 2)
            break;
    }
    note("gone", "", 0);
}

int main(int argc, char **argv)
{
    if (argc != 4) {
        fprintf(stderr, "presence_fake ENDPOINT OUT SECONDS\n");
        return 2;
    }
    if (strstr(argv[1], "discord-ipc-")) {
        fprintf(stderr, "presence_fake: %s is Discord's own name: refused\n", argv[1]);
        return 2;
    }
    s_seconds = atoi(argv[3]);
    if (s_seconds <= 0 || s_seconds > 600 || !(s_out = fopen(argv[2], "ab")))
        return 2;
    ms_now();
#if defined(_WIN32)
    snprintf(s_path, sizeof s_path, "%s%s", strncmp(argv[1], "\\\\.\\pipe\\", 9) == 0 ? "" : "\\\\.\\pipe\\", argv[1]);
    CloseHandle(CreateThread(NULL, 0, ender, NULL, 0, NULL));
    note("listening", s_path, (uint32_t)strlen(s_path));
    for (;;) {
        s_h = CreateNamedPipeA(s_path, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 65536, 65536, 0, NULL);
        if (s_h == INVALID_HANDLE_VALUE) {
            note("refused", s_path, (uint32_t)strlen(s_path));
            return 1;
        }
        if (ConnectNamedPipe(s_h, NULL) || GetLastError() == ERROR_PIPE_CONNECTED)
            serve();
        DisconnectNamedPipe(s_h);
        CloseHandle(s_h);
    }
#else
    snprintf(s_path, sizeof s_path, "%s", argv[1]);
    const int l = socket(AF_UNIX, SOCK_STREAM, 0);
    struct sockaddr_un a;
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    if (l < 0 || strlen(s_path) >= sizeof a.sun_path)
        return 1;
    memcpy(a.sun_path, s_path, strlen(s_path) + 1);
    if (bind(l, (struct sockaddr *)&a, sizeof a) != 0 || listen(l, 1) != 0) {
        note("refused", s_path, (uint32_t)strlen(s_path));
        return 1;
    }
    pthread_t t;
    pthread_create(&t, NULL, ender, NULL);
    note("listening", s_path, (uint32_t)strlen(s_path));
    for (;;) {
        s_c = accept(l, NULL, NULL);
        if (s_c < 0)
            continue;
        serve();
        close(s_c);
        s_c = -1;
    }
#endif
}
