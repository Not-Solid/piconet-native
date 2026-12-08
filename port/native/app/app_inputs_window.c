/* app_inputs_window.c: the Inputs window (Show inputs: "Separate window"), the launcher's InputsWindow and
 * InputsKeeper (release-065 piconet-launcher Views/InputsWindow.axaml.cs, InputsKeeper.cs) in the program: the player's
 * controller as the game reads it, drawn live in a small window of its own beside the game's, as M'Overlay is beside
 * Melee, over the launcher's ground (black: a solid colour a window capture takes as it is). The skin is the picture's
 * (menu/menu_inputs.c), rasterised on the CPU (menu_inputs_raster), 2 to 1 inside a 16 px margin at any size.
 *
 *   - It opens with the program when the setting says so (and at once when Options switches to it); it stays open
 *     between races, at rest while no race reads the pad (the launcher's board has no pad then); it closes when the
 *     setting leaves it, and when the player closes it (the next start opens it again). Its place and size are kept
 *     ("inputsWindow", the launcher's member: {x, y, width, height}, the outer corner and the inside's size) whenever
 *     a move or a size ends and at its close, and used again if the corner is still on a screen.
 *   - It never takes the focus: no activation (WS_EX_NOACTIVATE, shown with SW_SHOWNOACTIVATE, MA_NOACTIVATE for a
 *     click), so the game's window keeps the keyboard (app_window.c reads keys only while it is the foreground) and the
 *     controllers are read as always (SDL's background events). It can be moved and resized by its frame.
 *   - Hidden runs (RECOMP_NO_SHOW=1: agents' tests) never open it; APP_INPUTS_WINDOW_TEST=1 opens it in such a run
 *     (a test that is allowed to show it), and says in the log which window was in front before and after it opened;
 *     APP_INPUTS_WINDOW_DUMP=FILE.bmp writes what it shows.
 *   - It belongs to the game's thread, as the game's window: its messages are taken by app_window_pump (all of the
 *     thread's); drawn again only when the pad or its size changed.
 * Windows only (the program's window is); elsewhere the choice shows nothing.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_core.h"
#include "menu.h"

void app_say(const char *fmt, ...);
extern int app_window_width, app_window_height;

#if defined(_WIN32)
#include <windows.h>

#define GROUND 0x000000u   /* the launcher's GroundColor (Theme.axaml) */
enum { LEAST = 120, MOST = 8192, OWN_W = 480, OWN_H = 256, MIN_W = 200, MIN_H = 112 };

static HWND s_win;
static int s_closed_by_player;      /* until the setting changes or the next start */
static int s_test = -1;
static uint8_t *s_px;               /* the picture drawn, B G R A */
static int s_w, s_h;
static struct menu_pad_view s_shown;
static int s_shown_rest = -1;

static void keep_place(void)
{
    if (!s_win || IsIconic(s_win) || IsZoomed(s_win))
        return;   /* (kept only while it stands as a window: InputsWindow.Kept) */
    RECT r, c;
    if (!GetWindowRect(s_win, &r) || !GetClientRect(s_win, &c))
        return;
    app_settings s;
    app_settings_get(&s);
    const int x = (int)r.left, y = (int)r.top, w = (int)(c.right - c.left), h = (int)(c.bottom - c.top);
    if (s.inputs_window_kept && s.inputs_window[0] == x && s.inputs_window[1] == y && s.inputs_window[2] == w && s.inputs_window[3] == h)
        return;
    const int ok = app_settings_put_inputs_window(x, y, w, h) == 0;
    app_say("inputs window: its place kept, %dx%d at %d,%d%s", w, h, x, y, ok ? "" : " (settings.json not written)");
}

static void paint(HDC dc)
{
    if (!s_px || s_w <= 0 || s_h <= 0)
        return;
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = s_w, bi.bmiHeader.biHeight = -s_h;   /* top row first */
    bi.bmiHeader.biPlanes = 1, bi.bmiHeader.biBitCount = 32, bi.bmiHeader.biCompression = BI_RGB;
    SetDIBitsToDevice(dc, 0, 0, (DWORD)s_w, (DWORD)s_h, 0, 0, 0, (UINT)s_h, s_px, &bi, DIB_RGB_COLORS);
}

/* APP_INPUTS_WINDOW_DUMP=FILE.bmp (tests): the picture the window shows, written as a BMP at most once a second (the
 * program's own picture, no screen capture) */
static void dump(void)
{
    const char *path = getenv("APP_INPUTS_WINDOW_DUMP");
    static DWORD last;
    if (!path || !*path || !s_px || (last && GetTickCount() - last < 1000))
        return;
    last = GetTickCount();
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    const uint32_t bytes = (uint32_t)s_w * (uint32_t)s_h * 4;
    uint8_t h[54];
    memset(h, 0, sizeof h);
    const uint32_t v[] = {54 + bytes, 0, 54, 40, (uint32_t)s_w, (uint32_t)-s_h};
    h[0] = 'B', h[1] = 'M';
    memcpy(h + 2, &v[0], 4), memcpy(h + 10, &v[2], 4), memcpy(h + 14, &v[3], 4), memcpy(h + 18, &v[4], 4), memcpy(h + 22, &v[5], 4);
    h[26] = 1, h[28] = 32;
    memcpy(h + 34, &bytes, 4);
    fwrite(h, 1, sizeof h, f);
    fwrite(s_px, 1, bytes, f);
    fclose(f);
}

static void draw(const struct menu_pad_view *pad)
{
    RECT c;
    if (!s_win || !GetClientRect(s_win, &c))
        return;
    const int w = (int)(c.right - c.left), h = (int)(c.bottom - c.top);
    const int same_pad = pad ? s_shown_rest == 0 && !memcmp(pad, &s_shown, sizeof s_shown) : s_shown_rest == 1;
    if (w <= 0 || h <= 0 || (same_pad && w == s_w && h == s_h && s_px))
        return;
    if (w != s_w || h != s_h || !s_px) {
        free(s_px);
        s_px = malloc((size_t)w * (size_t)h * 4);
        s_w = s_px ? w : 0, s_h = s_px ? h : 0;
        if (!s_px)
            return;
    }
    if (pad)
        s_shown = *pad, s_shown_rest = 0;
    else
        s_shown_rest = 1;
    const UINT dpi = GetDpiForWindow(s_win);
    menu_inputs_raster(pad, w, h, (int)(16 * (dpi ? dpi : 96) / 96), GROUND, s_px);
    HDC dc = GetDC(s_win);
    if (dc) {
        paint(dc);
        ReleaseDC(s_win, dc);
    }
    dump();
}

static LRESULT CALLBACK inputs_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;   /* a click never brings it in front */
    case WM_GETMINMAXINFO: {
        RECT r = {0, 0, MIN_W, MIN_H};
        AdjustWindowRectEx(&r, WS_OVERLAPPEDWINDOW, FALSE, WS_EX_NOACTIVATE);
        ((MINMAXINFO *)lp)->ptMinTrackSize.x = r.right - r.left, ((MINMAXINFO *)lp)->ptMinTrackSize.y = r.bottom - r.top;
        return 0;
    }
    case WM_SIZE:
        if (s_win) {
            const struct menu_pad_view keep = s_shown;   /* (the same pad at the new size) */
            draw(s_shown_rest == 0 ? &keep : NULL);
        }
        break;
    case WM_EXITSIZEMOVE:
        keep_place();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        if (dc)
            paint(dc);
        EndPaint(w, &ps);
        return 0;
    }
    case WM_CLOSE:
        keep_place();
        s_closed_by_player = 1;
        app_say("inputs window: closed by the player (the next start, or Show inputs changed, opens it again)");
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        if (w == s_win)
            s_win = NULL;
        return 0;
    default: break;
    }
    return DefWindowProcW(w, m, wp, lp);
}

static void open_window(void)
{
    static int registered;
    const HINSTANCE inst = GetModuleHandleW(NULL);
    if (!registered) {
        WNDCLASSEXW c;
        memset(&c, 0, sizeof c);
        c.cbSize = sizeof c;
        c.lpfnWndProc = inputs_proc;
        c.hInstance = inst;
        c.lpszClassName = L"PiconetInputs";
        c.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
        c.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
        if (!RegisterClassExW(&c)) {
            app_say("inputs window: RegisterClassEx failed (%lu)", GetLastError());
            return;
        }
        registered = 1;
    }
    app_settings s;
    app_settings_get(&s);
    int cw = OWN_W, ch = OWN_H, x = CW_USEDEFAULT, y = CW_USEDEFAULT, placed = 0;
    if (s.inputs_window_kept && s.inputs_window[2] >= LEAST && s.inputs_window[2] <= MOST && s.inputs_window[3] >= LEAST / 2 &&
        s.inputs_window[3] <= MOST)
        cw = s.inputs_window[2], ch = s.inputs_window[3];
    if (s.inputs_window_kept) {   /* the corner still on a screen (24 px in), else its own place */
        const POINT in = {s.inputs_window[0] + 24, s.inputs_window[1] + 24};
        HMONITOR mon = MonitorFromPoint(in, MONITOR_DEFAULTTONULL);
        MONITORINFO mi;
        mi.cbSize = sizeof mi;
        if (mon && GetMonitorInfoW(mon, &mi) && PtInRect(&mi.rcWork, in))
            x = s.inputs_window[0], y = s.inputs_window[1], placed = 1;
    }
    RECT r = {0, 0, cw, ch};
    AdjustWindowRectEx(&r, WS_OVERLAPPEDWINDOW, FALSE, WS_EX_NOACTIVATE);
    if (!placed) {   /* centred on the primary screen's work area */
        MONITORINFO mi;
        mi.cbSize = sizeof mi;
        const POINT origin = {0, 0};
        if (GetMonitorInfoW(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY), &mi)) {
            x = (int)(mi.rcWork.left + mi.rcWork.right - (r.right - r.left)) / 2;
            y = (int)(mi.rcWork.top + mi.rcWork.bottom - (r.bottom - r.top)) / 2;
        }
    }
    const HWND before = GetForegroundWindow();
    s_win = CreateWindowExW(WS_EX_NOACTIVATE, L"PiconetInputs", L"Inputs", WS_OVERLAPPEDWINDOW, x, y, r.right - r.left,
                            r.bottom - r.top, NULL, NULL, inst, NULL);
    if (!s_win) {
        app_say("inputs window: CreateWindowEx failed (%lu)", GetLastError());
        return;
    }
    s_shown_rest = -1;
    ShowWindow(s_win, SW_SHOWNOACTIVATE);
    draw(NULL);
    const HWND after = GetForegroundWindow();
    /* (no other program's title in the log: only whether the window in front stayed the same) */
    app_say("inputs window: open, %dx%d inside at %d,%d%s; the window in front %s", cw, ch, x, y,
            placed ? " (its kept place)" : "",
            before == after ? "the same before and after (no focus taken)" : after == s_win ? "CHANGED to this one" : "CHANGED");
}

void app_inputs_window_frame(int wanted, const struct menu_pad_view *pad)
{
    if (s_test < 0) {
        int app_start_no_show_env(void);   /* entry_cpu.c: RECOMP_NO_SHOW as the process was started (latched) */
        const char *t = getenv("APP_INPUTS_WINDOW_TEST");
        s_test = t && t[0] == '1' ? 1 : app_start_no_show_env() ? 0 : 2;   /* 1 a test's, 0 a hidden run: never, 2 a player's */
    }
    static int was_wanted = -1;
    if (wanted != was_wanted) {
        if (!wanted)
            s_closed_by_player = 0;   /* (Show inputs changed: the next "Separate window" opens it again) */
        was_wanted = wanted;
    }
    const int can = s_test == 1 || (s_test == 2 && app_window_width > 0);   /* a player's: only with the program's window */
    if (!wanted || !can || s_closed_by_player) {
        if (s_win) {
            keep_place();
            DestroyWindow(s_win);
            s_win = NULL;
            app_say("inputs window: closed (Show inputs is not \"Separate window\")");
        }
        return;
    }
    if (!s_win)
        open_window();
    draw(pad);
}

#else
void app_inputs_window_frame(int wanted, const struct menu_pad_view *pad)
{
    (void)pad;
    static int said;
    if (wanted && !said)
        app_say("inputs window: Windows only for now (the program's own window is)"), said = 1;
}
#endif
