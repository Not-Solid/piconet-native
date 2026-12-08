/* app_open.c: files opened with the program and the hand-over to the program running on the same data folder
 * (app_open.h says the design).
 *
 * Why a mapping, not FindWindow: agents' hidden test games and the owner's game are the same program with the same
 * window class; a lookup by class could hand a test's file to the owner's game. The window a path is sent to is only
 * ever the one the folder's first program wrote under the folder's own name, checked again before the send (its PID
 * and its class).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_open.h"
#include "app_rt.h"

enum { QUEUE_MOST = 64, HANDLERS_MOST = 8, PATH_MOST = 32768 };

static char *s_queue[QUEUE_MOST];
static int s_queued;
static struct { char ext[16]; app_open_fn fn; } s_handlers[HANDLERS_MOST];
static int s_handler_n;

static void queue_put(const char *path, const char *from)
{
    if (!path || !*path)
        return;
    if (s_queued >= QUEUE_MOST) {
        app_say("open: %s: the queue is full (%d), not opened", path, QUEUE_MOST);
        return;
    }
    const size_t n = strlen(path);
    char *c = (char *)malloc(n + 1);
    if (!c)
        return;
    memcpy(c, path, n + 1);
    s_queue[s_queued++] = c;
    app_say("open: %s (%s)", c, from);
}

void app_open_handler(const char *ext, app_open_fn fn)
{
    if (!ext || !fn || s_handler_n >= HANDLERS_MOST || strlen(ext) >= sizeof s_handlers[0].ext)
        return;
    snprintf(s_handlers[s_handler_n].ext, sizeof s_handlers[0].ext, "%s", ext);
    s_handlers[s_handler_n++].fn = fn;
}

static int ends_with(const char *p, size_t n, const char *ext)
{
    const size_t e = strlen(ext);
    if (n <= e)
        return 0;
    for (size_t i = 0; i < e; i++) {
        char a = p[n - e + i], b = ext[i];
        a = a >= 'A' && a <= 'Z' ? (char)(a + 32) : a;
        b = b >= 'A' && b <= 'Z' ? (char)(b + 32) : b;
        if (a != b)
            return 0;
    }
    return 1;
}

static void dispatch(void)
{
    for (int i = 0; i < s_queued; i++) {
        const char *p = s_queue[i];
        const size_t n = strlen(p);
        app_open_fn fn = NULL;
        for (int h = 0; h < s_handler_n && !fn; h++)
            if (ends_with(p, n, s_handlers[h].ext))
                fn = s_handlers[h].fn;
        if (!fn)
            app_say("open: %s: no page opens this kind of file", p);
        else if (fn(p) != 0)
            app_say("open: %s: refused", p);
        free(s_queue[i]);
    }
    s_queued = 0;
}

#if defined(_WIN32)
#include <windows.h>
#include <shellapi.h>

#define OPEN_CLASS L"PiconetNativeOpenW"
#define OPEN_TAG 0x50434F50u   /* 'PCOP' */

typedef struct {
    uint32_t magic, pid;
    uint64_t hwnd;
} open_slot;
enum { SLOT_MAGIC = 0x4E50434Fu };

static int s_arg_index[QUEUE_MOST];   /* argv's index of each path the command line gave (the wide form is read) */
static const char *s_arg_path[QUEUE_MOST];
static int s_args;
static HWND s_hwnd;
static HANDLE s_mutex, s_map;

void app_open_arg(int index, const char *path)
{
    if (s_args < QUEUE_MOST)
        s_arg_index[s_args] = index, s_arg_path[s_args++] = path;
}

static void to_utf8(const wchar_t *w, char *out, int cap)
{
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, cap, NULL, NULL))
        out[0] = 0;
}

static LRESULT CALLBACK open_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_COPYDATA) {
        const COPYDATASTRUCT *cd = (const COPYDATASTRUCT *)lp;
        if (!cd || cd->dwData != OPEN_TAG || !cd->lpData || cd->cbData == 0 || cd->cbData >= PATH_MOST)
            return FALSE;
        char *p = (char *)malloc(cd->cbData + 1);
        if (!p)
            return FALSE;
        memcpy(p, cd->lpData, cd->cbData);
        p[cd->cbData] = 0;
        (void)wp;
        queue_put(p, "handed over by a later program on this data folder");
        free(p);
        return TRUE;
    }
    return DefWindowProcW(w, m, wp, lp);
}

/* the folder's name for the named objects: FNV-1a 64 of its full path, lower case, '\' separated, no trailing '\' */
static int folder_key(const char *dir, wchar_t *out, size_t cap)
{
    wchar_t w[PATH_MOST], full[PATH_MOST];
    if (!MultiByteToWideChar(CP_ACP, 0, dir, -1, w, PATH_MOST))
        return -1;
    const DWORD n = GetFullPathNameW(w, PATH_MOST, full, NULL);
    if (n == 0 || n >= PATH_MOST)
        return -1;
    CharLowerBuffW(full, n);
    size_t len = n;
    for (size_t i = 0; i < len; i++)
        if (full[i] == L'/')
            full[i] = L'\\';
    while (len > 3 && full[len - 1] == L'\\')
        len--;
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint16_t)full[i];
        h *= 0x100000001b3ull;
    }
    _snwprintf(out, cap, L"Local\\PiconetNative-%016llx", (unsigned long long)h);
    out[cap - 1] = 0;
    return 0;
}

/* the window the folder's first program wrote, when it is still that program's hand-over window */
static HWND owner_window(const wchar_t *map_name, DWORD *pid)
{
    HANDLE m = OpenFileMappingW(FILE_MAP_READ, FALSE, map_name);
    if (!m)
        return NULL;
    HWND w = NULL;
    const open_slot *s = (const open_slot *)MapViewOfFile(m, FILE_MAP_READ, 0, 0, sizeof(open_slot));
    if (s) {
        if (s->magic == SLOT_MAGIC && s->hwnd) {
            HWND c = (HWND)(uintptr_t)s->hwnd;
            DWORD at = 0;
            wchar_t cls[64];
            if (GetWindowThreadProcessId(c, &at) && at == s->pid && GetClassNameW(c, cls, 64) && !wcscmp(cls, OPEN_CLASS))
                w = c, *pid = at;
        }
        UnmapViewOfFile(s);
    }
    CloseHandle(m);
    return w;
}

/* this program the folder's first: its hand-over window and the mapping naming it */
static void become_owner(const wchar_t *map_name)
{
    const HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSEXW c;
    memset(&c, 0, sizeof c);
    c.cbSize = sizeof c;
    c.lpfnWndProc = open_proc;
    c.hInstance = inst;
    c.lpszClassName = OPEN_CLASS;
    if (!RegisterClassExW(&c)) {
        app_say("open: RegisterClassEx failed (%lu): no hand-over", GetLastError());
        return;
    }
    /* message-only: never shown, never in the z-order, never focused */
    s_hwnd = CreateWindowExW(0, OPEN_CLASS, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, inst, NULL);
    if (!s_hwnd) {
        app_say("open: CreateWindowEx failed (%lu): no hand-over", GetLastError());
        return;
    }
    s_map = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(open_slot), map_name);
    if (!s_map) {
        app_say("open: CreateFileMapping failed (%lu): no hand-over", GetLastError());
        return;
    }
    open_slot *s = (open_slot *)MapViewOfFile(s_map, FILE_MAP_WRITE, 0, 0, sizeof(open_slot));
    if (!s)
        return;
    s->pid = GetCurrentProcessId();
    s->hwnd = (uint64_t)(uintptr_t)s_hwnd;
    MemoryBarrier();
    s->magic = SLOT_MAGIC;
    UnmapViewOfFile(s);
}

int app_open_start(const char *data_dir, int argc, char **argv)
{
    /* the paths as the system gave them (UTF-16: any name), else as main's argv has them */
    int wn = 0;
    wchar_t **wv = CommandLineToArgvW(GetCommandLineW(), &wn);
    char (*full)[4 * 1024] = (char (*)[4 * 1024])calloc(QUEUE_MOST, sizeof *full);
    if (!full)
        return 0;
    for (int i = 0; i < s_args; i++) {
        wchar_t abs[PATH_MOST];
        const DWORD n = wv && wn == argc ? GetFullPathNameW(wv[s_arg_index[i]], PATH_MOST, abs, NULL) : 0;
        if (n > 0 && n < PATH_MOST)
            to_utf8(abs, full[i], (int)sizeof full[i]);
        if (!full[i][0])
            snprintf(full[i], sizeof full[i], "%s", s_arg_path[i]);
    }
    if (wv)
        LocalFree(wv);
    int handed = 0;
    wchar_t key[96], map_name[112];
    if (data_dir && folder_key(data_dir, key, 96) == 0) {
        _snwprintf(map_name, 112, L"%ls-hwnd", key);
        map_name[111] = 0;
        char key8[96];
        to_utf8(key, key8, sizeof key8);
        s_mutex = CreateMutexW(NULL, FALSE, key);
        const int exists = s_mutex && GetLastError() == ERROR_ALREADY_EXISTS;
        if (s_mutex && !exists) {
            become_owner(map_name);
            app_say("open: the first program on this data folder (%s): files opened later come here", key8);
        } else if (s_mutex) {
            CloseHandle(s_mutex), s_mutex = NULL;   /* (not the folder's first: it holds none) */
            if (s_args == 0)
                app_say("open: another program runs on this data folder (%s); this one runs too", key8);
            else {
                /* the first may still be starting: its window waited for, 10 s at most */
                DWORD pid = 0;
                HWND to = NULL;
                for (int t = 0; t < 100 && !(to = owner_window(map_name, &pid)); t++)
                    Sleep(100);
                int sent = 0;
                for (int i = 0; to && i < s_args; i++) {
                    COPYDATASTRUCT cd;
                    cd.dwData = OPEN_TAG;
                    cd.cbData = (DWORD)strlen(full[i]);
                    cd.lpData = full[i];
                    DWORD_PTR r = 0;
                    if (SendMessageTimeoutW(to, WM_COPYDATA, (WPARAM)NULL, (LPARAM)&cd, SMTO_ABORTIFHUNG, 10000, &r) && r)
                        sent++, app_say("open: %s handed to the program on this data folder (PID %lu)", full[i], (unsigned long)pid);
                    else
                        app_say("open: %s: the program on this data folder (PID %lu) did not take it (%lu)", full[i],
                                (unsigned long)pid, GetLastError());
                }
                if (to && sent == s_args)
                    handed = 1;
                else if (!to)
                    app_say("open: another program runs on this data folder (%s) without its hand-over window: the files open here", key8);
            }
        }
    } else if (s_args)
        app_say("open: no data folder (--data): no hand-over, the files open here");
    if (!handed)
        for (int i = 0; i < s_args; i++)
            queue_put(full[i], "the command line");
    free(full);
    return handed;
}

void app_open_frame(void)
{
    if (s_hwnd) {
        MSG m;
        while (PeekMessageW(&m, s_hwnd, 0, 0, PM_REMOVE))
            DispatchMessageW(&m);
    }
    if (s_queued && s_handler_n)
        dispatch();
}

#else

void app_open_arg(int index, const char *path)
{
    (void)index;
    queue_put(path, "the command line");
}
int app_open_start(const char *data_dir, int argc, char **argv)
{
    (void)data_dir, (void)argc, (void)argv;
    return 0;
}
void app_open_frame(void)
{
    if (s_queued && s_handler_n)
        dispatch();
}

#endif
