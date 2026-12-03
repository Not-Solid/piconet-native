/* app_window.c: the program's own window (--show), the picture's place for a player rather than a test.
 *
 *   --show   a borderless window over the whole primary monitor, or a normal window (Options' Display mode Windowed,
 *            Alt+Enter: "Display mode" below); Aurora presents straight into it
 *            (AuroraPresentConfig.window: its swap chain on this HWND, paced to that monitor's refreshes). Closing it
 *            (Alt+F4) ends the program. RECOMP_NO_SHOW=1 keeps it hidden (agents' runs: the same path, never shown,
 *            never focused).
 *
 * The window is made in main before the game starts, on a thread of its own that takes its messages ("The window's own
 * thread" below); the game's thread handles them once a frame (app_window_frame, from app_frame) and in the waits for
 * Aurora (gfx_aurora.c). Its keys
 * while it has the focus are the menu's keyboard (SDL's keyboard state follows SDL's own windows only): Up/Down or
 * W/S move, Enter/Space choose, Esc/Backspace back. F1 opens the menu's tuning panel (menu/menu_tune.c), which takes
 * the mouse (and the keyboard while a value is typed). F12 takes a screenshot (below, "the screenshot key").
 *
 * Without sound to pace it (--mute, or no audio device) a shown window paces the frames on the clock, 59.94 a second,
 * as the speakers do otherwise (app_sound.c).
 *
 * The pointer over the window is Piconet's own (app_cursor.c, the set embedded at build time): the kind a screen takes
 * or asks for this frame (app_input.h app_input_pointer_wanted, app_input_pointer_kind), at the size for the window's
 * DPI (GetDpiForWindow: 32, 48, 64 px for 100, 150, 200 %), each HCURSOR made the first time it is shown. With no
 * screen taking it, it hides once it has rested over the picture for 2 s (app_core_pointer_rest, the recomp's rule);
 * hidden too while the pad's analog cursor is the pointer, and for APP_CURSOR_FREE_CAM. APP_CURSOR_LOG=1 says each
 * change of look (kind, size, shown or hidden and why); APP_CURSOR_DPI=N takes N for the window's DPI (tests).
 *
 * Windows here; Linux's window is app_window_sdl.c (the same calls, through Aurora's SDL), which shares the screenshot
 * key's part below.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "app_report.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "entry_cpu.h"
#include <string.h>

#include <time.h>

#include "app_core.h"
#include "app_cursor.h"
#include "app_driver.h"
#include "app_driver_keys.h"
#include "app_hang.h"
#include "app_input.h"
#include "app_paths.h"
#include "gfx.h"
#include "app_rt.h"
#include "app_pace.h"
#include "menu.h"
#include "menu_tune.h"
#include "menu_ui.h"
#include "menu_emblem_import.h"
#include "sim_os.h"

int app_window_closed;   /* the window was closed: the program ends at the frame's end */
int app_window_width, app_window_height;   /* its client area in pixels, the screen's (0: no window) */
/* The program's window shown to the player (--show without RECOMP_NO_SHOW=1): a player's run, not a test. Never Aurora's
 * AURORA_HIDDEN_WINDOW, which gfx_aurora.c sets in every run (Aurora's own SDL window always stays hidden) */
static int s_shown;
int app_window_shown(void) { return s_shown; }
/* The first start's disc screen (app_setup.c), before the menu runs: its path field takes the window's keys while it is
 * the keyboard's field (mui_focus) and this is 1, as a menu field does while menu_text_active; a dropped file goes to
 * app_window_drop_to when it is set (the disc), else to the emblem import */
int app_window_typing_early;
/* The race's chat (menu.h menu_chat_key, app_menu.c): while `ready` the keyboard's Enter opens its typing line and is
 * never the keyboard's pad's (its Start); `asked` 1 once it was pressed for it (taken by app_menu.c) */
int app_window_chat_ready, app_window_chat_asked;
/* The M key (app_menu.c music_key_frame): Music On / Off anywhere; never while a field or the chat takes the keys (typing),
 * the tuning panel is open, or with Ctrl or Alt; a press, not its repeat. Set by the window's keys (here, app_window_sdl.c) */
int app_window_music_asked;
unsigned app_window_chat_dik = 0x1C;   /* the race chat's key (DIK_*; app_menu.c sets it): RETURN unless changed */
void (*app_window_drop_to)(const char *utf8);

/* ---- the screenshot key (F12): the picture as shown, into the player's Screenshots folder ----
 * F12 on the shown window (window_proc, over menus, races and replays, also while a field takes the keys) asks Aurora for
 * its next true picture (gfx_screenshot: its own readback, HUD and menus as drawn) as "Piconet YYYY-MM-DD HH.MM.SS.png" in
 * APP_PATH_SCREENSHOTS (" (2)" and on for a second one in the same second). Never in a hidden run: the key needs the shown
 * window, and a test asks by its word, APP_TEST_SCREENSHOT_AT=FRAME[,FRAME..] (the program's frame; no key is ever sent in a test;
 * the run still needs PICONET_DOCUMENTS/PICONET_LOCALAPPDATA for a folder). An Aurora without the feature: the key does
 * nothing and the log says so once. app_screenshot_saved: what the menu can show ("Saved"). */
static uint64_t s_shot_on_way;      /* Aurora's number of the one asked and not finished (0 none) */
static char s_shot_path[1100];      /* its file (the system's encoding) */
static unsigned s_shots_saved;      /* written since the start */
static char s_shot_saved[1100];     /* the newest written */
static int s_shot_none_said;
static void screenshot_take(const char *why)
{
    if (!gfx_screenshots()) {   /* (before any folder is made for it) */
        if (!s_shot_none_said++)
            app_say("screenshot: %s: this Aurora has no screenshot (AURORA_FEATURE_SCREENSHOT): the key does nothing", why);
        return;
    }
    if (s_shot_on_way) {
        app_say("screenshot: %s: not taken, the one before is still being written", why);
        return;
    }
    const time_t t = time(NULL);
    struct tm tm;
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char name[80], path[1100], utf8[3300];
    for (int k = 1; k < 100; k++) {
        const int n = snprintf(name, sizeof name, "Piconet %04d-%02d-%02d %02d.%02d.%02d", tm.tm_year + 1900, tm.tm_mon + 1,
                               tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
        if (k > 1)
            snprintf(name + n, sizeof name - (size_t)n, " (%d).png", k);
        else
            snprintf(name + n, sizeof name - (size_t)n, ".png");
        if (app_path_file(APP_PATH_SCREENSHOTS, name, 1, path, sizeof path) != 0) {
            app_say("screenshot: %s: no Screenshots folder (the files' layout: %s)", why, app_paths_layout_name());
            return;
        }
        FILE *f = fopen(path, "rb");
        if (!f)
            break;
        fclose(f);
    }
    if (app_path_to_utf8(path, utf8, sizeof utf8) != 0) {
        app_say("screenshot: %s: the file's name could not be told to Aurora: %s", why, path);
        return;
    }
    const int64_t number = gfx_screenshot(utf8);
    if (number <= 0) {
        app_say("screenshot: %s: Aurora took none (one still on its way, or Aurora stopped)", why);
        return;
    }
    s_shot_on_way = (uint64_t)number;
    snprintf(s_shot_path, sizeof s_shot_path, "%s", path);
    uint64_t app_frame_number(void);
    app_say("screenshot %lld: %s at frame %llu: %s", (long long)number, why, (unsigned long long)app_frame_number(), path);
}
/* once a frame (app_window_frame): the test's word, then whether the one on its way is written */
static void screenshot_frame(void)
{
    /* (render1-vk156: a comma list of frames, each taken in turn; one still on its way moves the next ask to the frame after) */
    static const char *list;
    static long long at = -2;
    if (at == -2) {
        list = getenv("APP_TEST_SCREENSHOT_AT");
        at = list && list[0] ? strtoll(list, (char **)&list, 10) : -1;
    }
    uint64_t app_frame_number(void);
    if (at >= 0 && app_frame_number() >= (uint64_t)at && !s_shot_on_way) {
        at = list && *list == ',' ? strtoll(list + 1, (char **)&list, 10) : -1;
        screenshot_take("APP_TEST_SCREENSHOT_AT");
    }
    if (!s_shot_on_way)
        return;
    int ok = 0;
    if (gfx_screenshot_done(&ok) < s_shot_on_way)
        return;
    if (ok) {
        s_shots_saved++;
        snprintf(s_shot_saved, sizeof s_shot_saved, "%s", s_shot_path);
    }
    app_say("screenshot %llu: %s %s", (unsigned long long)s_shot_on_way, ok ? "saved" : "NOT saved (Aurora's log says why):", s_shot_path);
    s_shot_on_way = 0;
}
/* The screenshots written since the start, and the newest one's file into path (when one was); for the menu's "Saved" */
unsigned app_screenshot_saved(char *path, size_t n)
{
    if (path && n)
        snprintf(path, n, "%s", s_shot_saved);
    return s_shots_saved;
}
/* 1 while a screenshot is asked and not yet written (the menu's notice hides: it is never in a picture) */
int app_screenshot_on_way(void) { return s_shot_on_way != 0; }

#if !defined(_WIN32)
/* the shared part for the Linux window (app_window_sdl.c) */
void app_window_linux_shown(void) { s_shown = 1; }
void app_window_linux_screenshot(const char *why)
{
    if (s_shown)   /* (the shown window only, never a hidden run) */
        screenshot_take(why);
}
void app_window_linux_screenshot_frame(void) { screenshot_frame(); }
#endif

#if defined(_WIN32)
#include <windows.h>
#include <imm.h>
#include <shellapi.h>
#include <shlobj.h>

static HWND s_hwnd;
static uint32_t s_keys;   /* MENU_BTN_* held */
static uint8_t s_dik[256];   /* every key held, by its DirectInput code (the scan code, 0x80 for an extended key) */
/* The window has the keyboard focus by its messages: WM_SETFOCUS taken and no WM_KILLFOCUS after it (handle_msg). With
 * GetForegroundWindow's answer it says the keys count (app_window_keys, app_window_key): a window in front has the
 * focus and gets both; the driver's window, hidden and never in front, gets the WM_SETFOCUS a window gets when it
 * takes the focus (app_window_driver_focus), through the same queue, and nothing else of the system's */
static int s_focus_msg;
static int keys_count(void) { return s_hwnd && (GetForegroundWindow() == s_hwnd || s_focus_msg); }
/* the mouse for the input module's pointer (app_input_pointer): the buttons held, the presses and releases since the
 * last read (clicks between two frames kept), the wheel's turns; while a screen takes the pointer (s_pointer_wanted, a
 * kind) its clicks are its own (not the tuning panel's, unless that is open) */
static int s_mouse_held, s_mouse_pressed, s_mouse_released, s_pointer_wanted;
static float s_mouse_wheel;
static void look_apply(void);
static const char *awareness_name(DPI_AWARENESS_CONTEXT c);
static void rest_check(int pressed);
static LARGE_INTEGER s_freq, s_next;
static HANDLE s_timer;   /* a high-resolution waitable timer: Sleep(1) is a 15.6 ms tick by default */
/* what the game's thread has waited in the pace so far, in the clock's counts (app_window_pace_waited_ns) */
static LONGLONG s_pace_waited;
static app_pace_stats s_pace;   /* (app_pace.h: the timer's margin and the end line) */
void app_window_pace_say(void) { app_pace_say(&s_pace, "the timer, then the clock read until the field"); }
static void clock_open(void)
{
    if (s_freq.QuadPart)
        return;
    QueryPerformanceFrequency(&s_freq);
    QueryPerformanceCounter(&s_next);
    s_timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
}
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

void app_replays_key(unsigned vk, int repeat);   /* app_replays.c: a replay that plays takes the viewer's keys */
static uint32_t key_bit(WPARAM vk)
{
    switch (vk) {
    case 'W': case 'S': case 'A': case 'D': case VK_BACK:   /* (the arrows' and Esc's twins: none with a chat style) */
        if (menu_chat_keys)
            return 0;
        return vk == 'W' ? MENU_BTN_UP : vk == 'S' ? MENU_BTN_DOWN : vk == 'A' ? MENU_BTN_LEFT : vk == 'D' ? MENU_BTN_RIGHT
                                                                                                  : MENU_BTN_BACK;
    case VK_UP: return MENU_BTN_UP;
    case VK_DOWN: return MENU_BTN_DOWN;
    case VK_RETURN: return MENU_BTN_OK | MENU_BTN_ENTER;   /* (Enter also opens the chat: menu_online.c) */
    case VK_SPACE: return MENU_BTN_OK;
    case VK_ESCAPE: return MENU_BTN_BACK;
    case VK_LEFT: return MENU_BTN_LEFT;
    case VK_RIGHT: return MENU_BTN_RIGHT;
    case 'Q': return MENU_BTN_L;      /* the Garage's shelves and tabs */
    case 'E': return MENU_BTN_R;
    case VK_OEM_4: return MENU_BTN_CLEFT;    /* [ and ]: the Garage's stations (the C-stick) */
    case VK_OEM_6: return MENU_BTN_CRIGHT;
    case 'X': return MENU_BTN_X;
    case 'Y': return MENU_BTN_Y;
    case 'Z': return MENU_BTN_Z;
    case VK_TAB: return MENU_BTN_SOCIAL;   /* (Social: menu_social.c) */
    default: return 0;
    }
}

/* the keys the tuning panel reads (menu_tune.h) */
static int tune_key(WPARAM vk)
{
    switch (vk) {
    case VK_TAB: return MENU_TUNE_KEY_TAB;
    case VK_LEFT: return MENU_TUNE_KEY_LEFT;
    case VK_RIGHT: return MENU_TUNE_KEY_RIGHT;
    case VK_UP: return MENU_TUNE_KEY_UP;
    case VK_DOWN: return MENU_TUNE_KEY_DOWN;
    case VK_HOME: return MENU_TUNE_KEY_HOME;
    case VK_END: return MENU_TUNE_KEY_END;
    case VK_DELETE: return MENU_TUNE_KEY_DELETE;
    case VK_BACK: return MENU_TUNE_KEY_BACKSPACE;
    case VK_RETURN: return MENU_TUNE_KEY_ENTER;
    case VK_ESCAPE: return MENU_TUNE_KEY_ESCAPE;
    case VK_CONTROL: return MENU_TUNE_KEY_CTRL;
    case VK_SHIFT: return MENU_TUNE_KEY_SHIFT;
    case 'A': return MENU_TUNE_KEY_A;
    case 'C': return MENU_TUNE_KEY_C;
    case 'V': return MENU_TUNE_KEY_V;
    case 'X': return MENU_TUNE_KEY_X;
    case 'Z': return MENU_TUNE_KEY_Z;
    default: return 0;
    }
}

/* the key's DirectInput code from the message's scan code and extended bit (DIK_* = set-1 scan code | 0x80) */
static void dik_key(LPARAM lp, int down)
{
    const unsigned dik = ((unsigned)(lp >> 16) & 0x7Fu) | ((lp >> 24) & 1 ? 0x80u : 0u);
    s_dik[dik] = (uint8_t)down;
}

/* ---- typing (menu_ui.h): while a field of the menu takes the keyboard (menu_text_active) its keys are the field's:
 * none of the menu's buttons and none of the keyboard's pad (s_dik), the characters from WM_CHAR (UTF-16, a pair of
 * surrogates joined) and an IME's composition shown in the field. SDL's text input (SDL_StartTextInput and its
 * TEXT_INPUT/TEXT_EDITING events) is these same messages on Windows: this window is the program's own, not SDL's, so
 * they are read here as SDL reads them (SDL_windowsevents.c, SDL_windowskeyboard.c: WM_CHAR, WM_IME_*, IMM32's
 * ImmAssociateContextEx to turn the IME on and off, the candidate list placed at the caret). ---- */
static int key_held(int vk);
static void text_key(WPARAM vk)
{
    const int alt = key_held(VK_MENU);   /* (AltGr is Ctrl+Alt: its characters come as WM_CHAR) (the keys as the message came) */
    const int mods = (key_held(VK_SHIFT) ? MUI_MOD_SHIFT : 0) | (key_held(VK_CONTROL) && !alt ? MUI_MOD_CTRL : 0);
    int key = 0;
    switch (vk) {
    case VK_LEFT: key = MUI_KEY_LEFT; break;
    case VK_RIGHT: key = MUI_KEY_RIGHT; break;
    case VK_HOME: key = MUI_KEY_HOME; break;
    case VK_END: key = MUI_KEY_END; break;
    case VK_BACK: key = MUI_KEY_BACKSPACE; break;
    case VK_DELETE: key = MUI_KEY_DELETE; break;
    case VK_RETURN: key = MUI_KEY_ENTER; break;
    case VK_ESCAPE: key = MUI_KEY_ESCAPE; break;
    case 'A': key = mods & MUI_MOD_CTRL ? MUI_KEY_A : 0; break;
    case 'C': key = mods & MUI_MOD_CTRL ? MUI_KEY_C : 0; break;
    case 'X': key = mods & MUI_MOD_CTRL ? MUI_KEY_X : 0; break;
    case 'V': key = mods & MUI_MOD_CTRL ? MUI_KEY_V : 0; break;
    case VK_INSERT: key = mods & MUI_MOD_SHIFT ? MUI_KEY_V : 0; break;   /* Shift+Insert pastes too */
    case VK_TAB: key = MUI_KEY_TAB; break;
    case VK_PRIOR: key = MUI_KEY_PAGE_UP; break;
    case VK_NEXT: key = MUI_KEY_PAGE_DOWN; break;
    default: break;
    }
    if (key)
        menu_text_key(key, key == MUI_KEY_V && vk == VK_INSERT ? MUI_MOD_CTRL : mods);
}
static void text_utf16(const wchar_t *w, int n, char *out, int cap)
{
    const int k = n > 0 ? WideCharToMultiByte(CP_UTF8, 0, w, n, out, cap - 1, NULL, NULL) : 0;
    out[k > 0 ? k : 0] = 0;
}
static void text_char(WPARAM wp)
{
    static wchar_t high;
    const wchar_t c = (wchar_t)wp;
    if (c >= 0xD800 && c < 0xDC00) {
        high = c;
        return;
    }
    wchar_t w[2];
    int n = 0;
    if (c >= 0xDC00 && c < 0xE000) {
        if (!high)
            return;
        w[n++] = high, w[n++] = c;
    } else if (c >= 0x20 && c != 0x7F)   /* (Ctrl's letters, Enter, Backspace, Esc: the keys above) */
        w[n++] = c;
    high = 0;
    if (!n)
        return;
    char u[8];
    text_utf16(w, n, u, sizeof u);
    menu_text_input(u);
}
/* IMM32, loaded at run time (the program links no imm32.lib); its functions take Windows' convention */
static struct {
    int tried, ok;
    HIMC(SIM_HOSTCALL *GetContext)(HWND);
    BOOL(SIM_HOSTCALL *ReleaseContext)(HWND, HIMC);
    LONG(SIM_HOSTCALL *GetCompositionStringW)(HIMC, DWORD, LPVOID, DWORD);
    BOOL(SIM_HOSTCALL *AssociateContextEx)(HWND, HIMC, DWORD);
    BOOL(SIM_HOSTCALL *SetCandidateWindow)(HIMC, LPCANDIDATEFORM);
    BOOL(SIM_HOSTCALL *SetCompositionWindow)(HIMC, LPCOMPOSITIONFORM);
} s_imm;
static int imm_on(void)
{
    if (!s_imm.tried) {
        s_imm.tried = 1;
        HMODULE m = LoadLibraryW(L"imm32.dll");
        if (m) {
            *(FARPROC *)&s_imm.GetContext = GetProcAddress(m, "ImmGetContext");
            *(FARPROC *)&s_imm.ReleaseContext = GetProcAddress(m, "ImmReleaseContext");
            *(FARPROC *)&s_imm.GetCompositionStringW = GetProcAddress(m, "ImmGetCompositionStringW");
            *(FARPROC *)&s_imm.AssociateContextEx = GetProcAddress(m, "ImmAssociateContextEx");
            *(FARPROC *)&s_imm.SetCandidateWindow = GetProcAddress(m, "ImmSetCandidateWindow");
            *(FARPROC *)&s_imm.SetCompositionWindow = GetProcAddress(m, "ImmSetCompositionWindow");
            s_imm.ok = s_imm.GetContext && s_imm.ReleaseContext && s_imm.GetCompositionStringW && s_imm.AssociateContextEx &&
                       s_imm.SetCandidateWindow && s_imm.SetCompositionWindow;
        }
        if (!s_imm.ok)
            app_say("window: no IMM32: typing without an input method's composition");
    }
    return s_imm.ok;
}
/* the composition (GCS_COMPSTR, its caret GCS_CURSORPOS) or the result (GCS_RESULTSTR) as UTF-8 */
static void imm_string(HIMC h, DWORD which, char *out, int cap, int *caret_bytes)
{
    wchar_t w[256];
    const LONG bytes = s_imm.GetCompositionStringW(h, which, w, sizeof w - sizeof w[0]);
    const int n = bytes > 0 ? (int)(bytes / (LONG)sizeof(wchar_t)) : 0;
    text_utf16(w, n, out, cap);
    if (caret_bytes) {
        const LONG at = s_imm.GetCompositionStringW(h, GCS_CURSORPOS, NULL, 0);
        char pre[1024];
        text_utf16(w, at > 0 && at <= n ? (int)at : 0, pre, sizeof pre);
        *caret_bytes = at >= 0 && at <= n ? (int)strlen(pre) : -1;
    }
}
/* the picture's rectangle in the window (the game's shape, centred: app_input.c's pointer_read) */
float app_picture_shape(void);
uint32_t menu_gx_efb_width(void);    /* menu_gx.c */
uint32_t menu_gx_efb_height(void);
static void efb_to_window(float ex, float ey, LONG *x, LONG *y)
{
    const float ew = (float)menu_gx_efb_width(), eh = (float)menu_gx_efb_height();
    const float W = (float)app_window_width, H = (float)app_window_height, shape = app_picture_shape();
    float pw = W, ph = H, x0 = 0, y0 = 0;
    if (W / H > shape)
        pw = H * shape, x0 = (W - pw) * 0.5f;
    else
        ph = W / shape, y0 = (H - ph) * 0.5f;
    *x = (LONG)(x0 + ex / (ew > 0 ? ew : 1) * pw), *y = (LONG)(y0 + ey / (eh > 0 ? eh : 1) * ph);
}
/* once a frame: the IME on while a field takes the keys (off otherwise, as SDL_StopTextInput), its lists at the caret */
struct text_state;
static void text_post(int on, const float *caret);
static void text_frame(void)
{
    static int was = -1;
    const int on = menu_text_active();
    if (on != was) {
        if (on)   /* the keys held go up for the menu and the keyboard's pad */
            s_keys = 0, memset(s_dik, 0, sizeof s_dik);
        else
            menu_text_compose("", 0);
        was = on;
    }
    float r[4];
    const int caret = on && s_hwnd && app_window_width > 0 && menu_text_caret(r);
    text_post(on, caret ? r : NULL);
}
/* the clipboard for the menu's fields (menu_ui.h mui_clipboard_*): CF_UNICODETEXT as UTF-8 */
static char *SIM_PROGCALL clip_get(void)
{
    if (!s_hwnd || !OpenClipboard(s_hwnd))
        return NULL;
    char *out = NULL;
    HANDLE d = GetClipboardData(CF_UNICODETEXT);
    const wchar_t *w = d ? (const wchar_t *)GlobalLock(d) : NULL;
    if (w) {
        const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
        if (n > 0 && (out = (char *)malloc((size_t)n)) != NULL)
            WideCharToMultiByte(CP_UTF8, 0, w, -1, out, n, NULL, NULL);
        GlobalUnlock(d);
    }
    CloseClipboard();
    return out;
}
static void SIM_PROGCALL clip_set(const char *u)
{
    if (!s_hwnd || !u)
        return;
    const int n = MultiByteToWideChar(CP_UTF8, 0, u, -1, NULL, 0);
    HGLOBAL g = n > 0 ? GlobalAlloc(GMEM_MOVEABLE, (size_t)n * sizeof(wchar_t)) : NULL;
    if (!g)
        return;
    MultiByteToWideChar(CP_UTF8, 0, u, -1, (wchar_t *)GlobalLock(g), n);
    GlobalUnlock(g);
    if (OpenClipboard(s_hwnd)) {
        EmptyClipboard();
        if (!SetClipboardData(CF_UNICODETEXT, g))
            GlobalFree(g);
        CloseClipboard();
    } else
        GlobalFree(g);
}

/* The window shows from before the game's boot, and Aurora's first picture (its empty copy 0) comes once its device is
 * up, some 0.5-1 s later. Until then the window paints itself black (its class brush, and its erase), so nothing but
 * black shows at the launch; after it Aurora's picture covers the window and the erase does nothing. */
static int s_picture_up;
void app_window_picture_up(void) { s_picture_up = 1; }

/* a test's mouse (app_window_test_mouse): the place of the last mouse message, read instead of the system's cursor */
static int s_test_mouse, s_msg_x, s_msg_y;

/* ---- Display mode (Options > DISPLAY, Alt+Enter): Borderless or Windowed, switched at once ----
 * Borderless (the default): a WS_POPUP window over the whole screen it is on. Windowed: a normal window
 * (WS_OVERLAPPEDWINDOW: a title bar, moved, resized, maximised, minimised) at its kept place (settings.json
 * "windowPlace", its frame in the screen's pixels, and "maximized"); none kept, or a kept one off the window's screen:
 * 2/3 of that screen's width and height, centred in its work area. The switch changes the style and the place
 * (SetWindowPos, SWP_FRAMECHANGED); Aurora follows the client area at its next frame (aurora_present.cpp
 * follow_window: "[aurora-present] at copy N the window is WxH", the swap chain and frame buffer made again). A
 * hidden run's window (RECOMP_NO_SHOW) switches the same way, never shown or activated.
 * The place is written at the end of a move or resize (WM_EXITSIZEMOVE), at a maximise or restore, at the switch to
 * Borderless and at the close, only when it changed; with it the screen it is on becomes Options' Monitor ("display"),
 * so the next start opens there in either mode. While the player drags or resizes the window Windows runs its own
 * loop inside the window's messages, on the window's own thread: the game goes on meanwhile. VRR and CRT simulation need the whole screen: off in Windowed (app_core.cpp app_settings_picture, their rows
 * say so). APP_TEST_WINDOW_TOGGLE=F1,F2,... (tests): Alt+Enter's switch at those frames. */
static int s_windowed;            /* the window's mode now */
static int s_switching;           /* in app_window_set_mode: its own WM_SIZE / WM_MOVE are not the player's place */
static RECT s_place;              /* Windowed's frame, restored (not maximised, not minimised); empty: none yet */
static int s_place_max;           /* Windowed's window maximised */
static RECT s_place_saved;        /* as settings.json has it */
static int s_place_max_saved = -1;
static unsigned s_size_serial;    /* one more at each change of the client area's size (app_window_size_serial) */
int app_window_windowed(void) { return s_windowed; }
unsigned app_window_size_serial(void) { return s_size_serial; }
void app_display_mode_toggle(const char *why);   /* app_menu.c: the setting flipped, written and applied */

/* Options' Monitor's number of a screen: 0 the main one, else n of \\.\DISPLAYn */
static int monitor_number(HMONITOR m)
{
    MONITORINFOEXW info;
    memset(&info, 0, sizeof info);
    info.cbSize = sizeof info;
    if (!m || !GetMonitorInfoW(m, (MONITORINFO *)&info) || (info.dwFlags & MONITORINFOF_PRIMARY))
        return 0;
    return wcsncmp(info.szDevice, L"\\\\.\\DISPLAY", 11) ? 0 : _wtoi(info.szDevice + 11);
}
static RECT monitor_area(HMONITOR m, int work)
{
    MONITORINFO mi;
    mi.cbSize = sizeof mi;
    if (!m || !GetMonitorInfoW(m, &mi))
        SetRect(&mi.rcMonitor, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)), mi.rcWork = mi.rcMonitor;
    return work ? mi.rcWork : mi.rcMonitor;
}
static DWORD mode_style(int windowed) { return windowed ? WS_OVERLAPPEDWINDOW : WS_POPUP; }
/* the frame around a client area of w x h in Windowed's style at the window's DPI */
static void frame_of(int w, int h, RECT *r)
{
    SetRect(r, 0, 0, w, h);
    const UINT dpi = s_hwnd ? GetDpiForWindow(s_hwnd) : 96;
    AdjustWindowRectExForDpi(r, WS_OVERLAPPEDWINDOW, FALSE, (DWORD)GetWindowLongPtrW(s_hwnd, GWL_EXSTYLE), dpi ? dpi : 96);
}
/* Windowed's first place on screen m: a client area of 2/3 of the screen's width and height (1280 x 720 on 1920 x 1080),
 * its frame centred in the work area and kept inside it */
static RECT default_place(HMONITOR m)
{
    const RECT s = monitor_area(m, 0), wk = monitor_area(m, 1);
    RECT r;
    frame_of((int)(s.right - s.left) * 2 / 3, (int)(s.bottom - s.top) * 2 / 3, &r);
    LONG w = r.right - r.left, h = r.bottom - r.top;
    if (w > wk.right - wk.left)
        w = wk.right - wk.left;
    if (h > wk.bottom - wk.top)
        h = wk.bottom - wk.top;
    r.left = wk.left + (wk.right - wk.left - w) / 2, r.top = wk.top + (wk.bottom - wk.top - h) / 2;
    r.right = r.left + w, r.bottom = r.top + h;
    return r;
}
/* a kept place is used on screen m when most of it is there and it is not tiny */
static int place_fits(const RECT *r, HMONITOR m)
{
    return r->right - r->left >= 320 && r->bottom - r->top >= 200 && MonitorFromRect(r, MONITOR_DEFAULTTONULL) == m;
}
/* the restored frame now, while Windowed (not minimised, not maximised) */
static void place_take(void)
{
    if (!s_windowed || s_switching || !s_hwnd || IsIconic(s_hwnd))
        return;
    s_place_max = IsZoomed(s_hwnd) != 0;
    if (!s_place_max)
        GetWindowRect(s_hwnd, &s_place);
}
/* settings.json's place (and Monitor) when they changed */
static void place_save(const char *why)
{
    if (!s_windowed || s_place.right <= s_place.left)
        return;
    if (EqualRect(&s_place, &s_place_saved) && s_place_max == s_place_max_saved)
        return;
    const int display = monitor_number(MonitorFromRect(&s_place, MONITOR_DEFAULTTOPRIMARY));
    const int ok = app_settings_put_window((int)s_place.left, (int)s_place.top, (int)(s_place.right - s_place.left),
                                           (int)(s_place.bottom - s_place.top), s_place_max, display) == 0;
    s_place_saved = s_place, s_place_max_saved = s_place_max;
    app_say("window: Windowed's place %ldx%ld at %ld,%ld%s on display %d (%s)%s", s_place.right - s_place.left,
            s_place.bottom - s_place.top, s_place.left, s_place.top, s_place_max ? ", maximised," : "", display, why,
            ok ? "" : " (not written: no settings)");
}
static void client_size_say(const char *why)
{
    RECT c;
    if (!GetClientRect(s_hwnd, &c) || c.right <= 0 || c.bottom <= 0)
        return;
    if (c.right != app_window_width || c.bottom != app_window_height)
        s_size_serial++;
    app_window_width = (int)c.right, app_window_height = (int)c.bottom;
    app_say("window: %s: the client area %dx%d", why, app_window_width, app_window_height);
}
/* The mode applied to the window (Options' row and Alt+Enter through app_menu.c, which keeps the setting); 1 changed */
int app_window_set_mode(int windowed)
{
    windowed = windowed != 0;
    if (!s_hwnd || windowed == s_windowed)
        return 0;
    const HMONITOR m = MonitorFromWindow(s_hwnd, MONITOR_DEFAULTTONEAREST);
    if (!windowed) {
        place_take();
        place_save("the switch to Borderless");
    }
    s_switching = 1;
    if (!windowed && IsZoomed(s_hwnd))
        ShowWindow(s_hwnd, SW_SHOWNOACTIVATE);   /* (restored first: a maximised window keeps its maximised frame) */
    const RECT r = windowed ? (place_fits(&s_place, m) ? s_place : default_place(m)) : monitor_area(m, 0);
    const LONG_PTR visible = GetWindowLongPtrW(s_hwnd, GWL_STYLE) & WS_VISIBLE;
    SetWindowLongPtrW(s_hwnd, GWL_STYLE, (LONG_PTR)mode_style(windowed) | visible);
    s_windowed = windowed;
    SetWindowPos(s_hwnd, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top,
                 SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    if (windowed && s_place_max && s_shown)
        ShowWindow(s_hwnd, SW_SHOWMAXIMIZED);   /* (the player's own window, in front: they switched it) */
    s_switching = 0;
    if (windowed)
        place_take();
    app_say("window: Display mode %s: frame %ldx%ld at %ld,%ld", windowed ? "Windowed" : "Borderless", r.right - r.left,
            r.bottom - r.top, r.left, r.top);
    client_size_say("after the switch");
    return 1;
}
/* Options' Resolution (app_menu.c): the screen's own display modes (EnumDisplaySettings of the screen the window is on), each
 * size once, largest first; with `windowed` only the sizes whose Windowed frame fits the screen's work area. Returns how many
 * (0: no window) */
int app_window_modes(int (*out)[2], int max, int windowed)
{
    if (!s_hwnd || max < 1)
        return 0;
    MONITORINFOEXW info;
    memset(&info, 0, sizeof info);
    info.cbSize = sizeof info;
    if (!GetMonitorInfoW(MonitorFromWindow(s_hwnd, MONITOR_DEFAULTTONEAREST), (MONITORINFO *)&info))
        return 0;
    const RECT wk = info.rcWork;
    int n = 0;
    DEVMODEW dm;
    for (DWORD i = 0; n < max; i++) {
        memset(&dm, 0, sizeof dm);
        dm.dmSize = sizeof dm;
        if (!EnumDisplaySettingsW(info.szDevice, i, &dm))
            break;
        const int w = (int)dm.dmPelsWidth, h = (int)dm.dmPelsHeight;
        if (w < 640 || h < 480)
            continue;
        if (windowed) {
            RECT f;
            frame_of(w, h, &f);
            if (f.right - f.left > wk.right - wk.left || f.bottom - f.top > wk.bottom - wk.top)
                continue;
        }
        int k = 0;
        while (k < n && !(out[k][0] == w && out[k][1] == h))
            k++;
        if (k < n)
            continue;
        k = n++;   /* (kept in order: the larger first, by its pixels) */
        while (k > 0 && (long long)out[k - 1][0] * out[k - 1][1] < (long long)w * h)
            out[k][0] = out[k - 1][0], out[k][1] = out[k - 1][1], k--;
        out[k][0] = w, out[k][1] = h;
    }
    return n;
}
/* Windowed's client area set to w x h (Options' Resolution), its frame centred where the window was and kept inside the work
 * area; kept in settings.json as any place of Windowed's. 1 changed; 0 not Windowed (Borderless is the screen's size) */
int app_window_set_client_size(int w, int h)
{
    if (!s_hwnd || !s_windowed || w <= 0 || h <= 0)
        return 0;
    if (IsZoomed(s_hwnd))
        ShowWindow(s_hwnd, SW_SHOWNOACTIVATE);   /* (restored first: a maximised window keeps its maximised frame) */
    RECT now, f;
    GetWindowRect(s_hwnd, &now);
    const RECT wk = monitor_area(MonitorFromWindow(s_hwnd, MONITOR_DEFAULTTONEAREST), 1);
    frame_of(w, h, &f);
    const LONG fw = f.right - f.left, fh = f.bottom - f.top;
    LONG x = (now.left + now.right) / 2 - fw / 2, y = (now.top + now.bottom) / 2 - fh / 2;
    x = x + fw > wk.right ? wk.right - fw : x, y = y + fh > wk.bottom ? wk.bottom - fh : y;
    x = x < wk.left ? wk.left : x, y = y < wk.top ? wk.top : y;
    SetWindowPos(s_hwnd, NULL, x, y, fw, fh, SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE);
    s_place_max = 0;
    place_take();
    place_save("Resolution");
    client_size_say("Resolution");
    return 1;
}
/* APP_TEST_WINDOW_TOGGLE=F1,F2,... (tests): Alt+Enter's switch at those program frames */
static void test_toggle(void)
{
    static const char *next;
    static int read;
    if (!read) {
        read = 1;
        next = getenv("APP_TEST_WINDOW_TOGGLE");
    }
    uint64_t app_frame_number(void);
    if (!next || !*next || app_frame_number() < (uint64_t)strtoull(next, NULL, 10))
        return;
    const char *comma = strchr(next, ',');
    next = comma ? comma + 1 : NULL;
    app_display_mode_toggle("APP_TEST_WINDOW_TOGGLE");
}

/* The window's activation and focus, each change said in the log with the frame (players' logs too): on a loss, the
 * window in front now and its program (PID, path, class, title), the one that took it. Taskbar flickers and a window
 * that "loses focus for a frame" then name what took it. */
static void window_who(HWND h, char *out, size_t n)
{
    DWORD pid = 0;
    if (!h || !GetWindowThreadProcessId(h, &pid)) {
        snprintf(out, n, "none");
        return;
    }
    char exe[MAX_PATH] = "?";
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (p) {
        DWORD len = sizeof exe;
        if (!QueryFullProcessImageNameA(p, 0, exe, &len))
            snprintf(exe, sizeof exe, "?");
        CloseHandle(p);
    }
    char cls[128] = "", text[160] = "";
    GetClassNameA(h, cls, sizeof cls);
    GetWindowTextA(h, text, sizeof text);
    snprintf(out, n, "window %p of PID %lu %s, class \"%s\", title \"%s\"%s", (void *)h, pid, exe, cls, text,
             pid == GetCurrentProcessId() ? " (this program)" : "");
}
static void focus_say(UINT m, WPARAM wp, LPARAM lp)
{
    uint64_t app_frame_number(void);
    const unsigned long long f = (unsigned long long)app_frame_number();
    char who[700];
    switch (m) {
    case WM_ACTIVATEAPP:
        if (wp) {
            app_say("window: frame %llu: the program is active again (thread %lu was)", f, (unsigned long)lp);
            return;
        }
        window_who(GetForegroundWindow(), who, sizeof who);
        app_say("window: frame %llu: the program is no longer active (thread %lu now); in front: %s", f, (unsigned long)lp, who);
        return;
    case WM_ACTIVATE:
        window_who((HWND)lp, who, sizeof who);
        app_say("window: frame %llu: %s; the other: %s", f, LOWORD(wp) == WA_INACTIVE ? "deactivated" : LOWORD(wp) == WA_CLICKACTIVE ?
                "activated by a click" : "activated", who);
        return;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        window_who((HWND)wp, who, sizeof who);
        app_say("window: frame %llu: %s the keyboard focus; the other: %s", f, m == WM_SETFOCUS ? "has" : "lost", who);
        return;
    }
}

/* the keyboard or the mouse touched (app_window_touches): a key pressed (not its repeat), a button, the wheel, the
 * mouse moved 8 pixels from where it was last counted */
static unsigned s_touches;
static int s_touch_x = -1000, s_touch_y = -1000;
unsigned app_window_touches(void) { return s_touches; }
static int over_window(HWND under);
/* ---- The window's own thread (~/projects/inst-threads/DESIGN.md piece F1) ----
 * The window is made and its messages taken on a thread of its own (window_thread: GetMessage, so Windows always sees it
 * answer), never on the game's: Windows' own loop while the player drags or resizes the window (and its title bar's menu)
 * runs there and the game goes on meanwhile, where before the game waited until the button was let go. That thread
 * never waits for the game. What Windows needs answered at once is answered there (the cursor's look, the mouse's
 * capture, the smallest Windowed size, a DPI change's frame, the input method's context and its strings, a drop's
 * paths, the close and its clock, the black erase); every other message is queued as it came, with the modifier keys as they stood
 * then (GetKeyState is the reading thread's), and handled on the game's thread at its next pump (app_window_pump:
 * handle_msg, the handler window_proc was), as app_window_sdl.c's queue does on Linux. The game's thread asks the window
 * for its cursor and its input method's state by a posted message (look_post, text_frame); a switch of Display mode
 * (SetWindowPos from the game's thread) is sent to the window's thread, which answers it at once. APP_WINDOW_THREAD=0:
 * the window on the game's thread, as before (the same handlers, the queue taken at once). APP_TEST_WINDOW_MODAL=F:MS
 * (a test): at frame F the window's thread runs a loop of its own for MS ms, as Windows' does during a drag, and says
 * how many frames the game ran meanwhile. */
enum { WM_APP_LOOK = WM_APP + 1, WM_APP_TEXT, WM_APP_MODAL };
enum { CLOSE_TIMER = 0x7C10 };   /* the close's clock (WM_CLOSE below, app_hang.c) */
enum { QMOD_SHIFT = 1, QMOD_CTRL = 2, QMOD_ALT = 4 };
typedef struct qmsg {
    UINT m;
    WPARAM wp;
    LPARAM lp;
    uint8_t mods, sw;   /* the modifier keys then (QMOD_*); the message came inside app_window_set_mode's switch */
    char *text;         /* a drop's paths (each ended by a 0, the list by a second 0), an IME's result\0composition */
    int caret;          /* the composition's caret (bytes) */
} qmsg;
enum { WQ_SIZE = 2048 };
static qmsg s_wq[WQ_SIZE];
static unsigned s_wq_head, s_wq_tail, s_wq_dropped;
static SRWLOCK s_wq_lock = SRWLOCK_INIT;
static DWORD s_window_tid;          /* the window's thread (0: none yet, or the game's: APP_WINDOW_THREAD=0) */
static volatile LONG s_typing_w;    /* a field takes the keys (the game's thread's word, read by the window's) */
static HCURSOR volatile s_look_w;   /* the look shown over the window (NULL hidden), the game's thread's */
static uint8_t s_hmods;             /* handle_msg: the message's modifier keys */
static void window_queue_mods(UINT m, WPARAM wp, LPARAM lp, char *text, int caret, uint8_t mods)
{
    qmsg q = {m, wp, lp, mods, (uint8_t)(s_switching != 0), text, caret};
    AcquireSRWLockExclusive(&s_wq_lock);
    if (s_wq_head - s_wq_tail < WQ_SIZE)
        s_wq[s_wq_head++ % WQ_SIZE] = q, q.text = NULL;
    else
        s_wq_dropped++;
    ReleaseSRWLockExclusive(&s_wq_lock);
    free(q.text);   /* (dropped: the queue was full) */
}
static void window_queue(UINT m, WPARAM wp, LPARAM lp, char *text, int caret)
{
    window_queue_mods(m, wp, lp, text, caret,
                      (uint8_t)((GetKeyState(VK_SHIFT) < 0 ? QMOD_SHIFT : 0) | (GetKeyState(VK_CONTROL) < 0 ? QMOD_CTRL : 0) |
                                (GetKeyState(VK_MENU) < 0 ? QMOD_ALT : 0)));
}
/* the composition (GCS_COMPSTR, its caret) and the result (GCS_RESULTSTR), read on the window's thread (IMM32 answers
 * only the thread of the window) into one block: result \0 composition \0 */
static void imm_take(HWND w, LPARAM lp)
{
    if (!imm_on())
        return;
    HIMC h = s_imm.GetContext(w);
    if (!h)
        return;
    char res[1024] = "", comp[1024] = "";
    int caret = -1;
    if (lp & GCS_RESULTSTR)
        imm_string(h, GCS_RESULTSTR, res, sizeof res, NULL);
    if (lp & GCS_COMPSTR)
        imm_string(h, GCS_COMPSTR, comp, sizeof comp, &caret);
    s_imm.ReleaseContext(w, h);
    const size_t a = strlen(res), b = strlen(comp);
    char *t = (char *)malloc(a + b + 2);
    if (!t)
        return;
    memcpy(t, res, a + 1), memcpy(t + a + 1, comp, b + 1);
    window_queue(WM_IME_COMPOSITION, 0, lp, t, caret);
}
/* the input method's state the game's thread asked (text_frame): on or off, and its lists at the caret */
static SRWLOCK s_text_lock = SRWLOCK_INIT;
struct text_state { int on, caret; LONG x0, y0, x1, y1; };
static struct text_state s_text_want = {-1, 0, 0, 0, 0, 0}, s_text_done = {-1, 0, 0, 0, 0, 0};
static void text_post(int on, const float *caret)
{
    struct text_state t = {on, caret != NULL, 0, 0, 0, 0};
    if (caret) {
        efb_to_window(caret[0], caret[1], &t.x0, &t.y0);
        efb_to_window(caret[2], caret[3], &t.x1, &t.y1);
    }
    AcquireSRWLockExclusive(&s_text_lock);
    const int changed = memcmp(&t, &s_text_want, sizeof t) != 0;
    s_text_want = t;
    ReleaseSRWLockExclusive(&s_text_lock);
    if (changed && s_hwnd)
        PostMessageW(s_hwnd, WM_APP_TEXT, 0, 0);
}
static void text_apply(HWND w)
{
    AcquireSRWLockShared(&s_text_lock);
    const struct text_state t = s_text_want;
    ReleaseSRWLockShared(&s_text_lock);
    if (!imm_on())
        return;
    if (t.on != s_text_done.on)
        s_imm.AssociateContextEx(w, NULL, t.on ? IACE_DEFAULT : 0);
    if (t.on && t.caret) {
        HIMC h = s_imm.GetContext(w);
        if (h) {
            COMPOSITIONFORM cf;
            memset(&cf, 0, sizeof cf);
            cf.dwStyle = CFS_POINT, cf.ptCurrentPos.x = t.x0, cf.ptCurrentPos.y = t.y0;
            s_imm.SetCompositionWindow(h, &cf);
            CANDIDATEFORM cd;
            memset(&cd, 0, sizeof cd);
            cd.dwIndex = 0, cd.dwStyle = CFS_EXCLUDE, cd.ptCurrentPos.x = t.x0, cd.ptCurrentPos.y = t.y1;
            cd.rcArea.left = t.x0, cd.rcArea.top = t.y0, cd.rcArea.right = t.x1, cd.rcArea.bottom = t.y1;
            s_imm.SetCandidateWindow(h, &cd);
            s_imm.ReleaseContext(w, h);
        }
    }
    s_text_done = t;
}
/* a test's loop of the window's thread's own (APP_TEST_WINDOW_MODAL), as Windows' during a drag: messages taken, the
 * game not waited for */
static void test_modal(DWORD ms)
{
    uint64_t app_frame_number(void);
    const uint64_t f0 = app_frame_number();
    const ULONGLONG t0 = GetTickCount64();
    while (GetTickCount64() - t0 < ms) {
        MsgWaitForMultipleObjectsEx(0, NULL, 10, QS_ALLINPUT, 0);
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    app_say("window: a test's loop of %lu ms on the window's thread (as Windows' own while the window is dragged): "
            "the game ran %llu frames meanwhile", (unsigned long)ms, (unsigned long long)(app_frame_number() - f0));
}

/* the window's procedure, on the window's thread */
static LRESULT CALLBACK window_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    const int typing = s_typing_w != 0;
    switch (m) {
    case WM_KEYDOWN: case WM_KEYUP: case WM_CHAR:
        window_queue(m, wp, lp, NULL, 0);
        return 0;
    case WM_SYSKEYDOWN:
        window_queue(m, wp, lp, NULL, 0);
        if (wp == VK_RETURN && (lp & (1 << 29)))
            return 0;   /* Alt+Enter: Display mode's switch (handle_msg) */
        break;
    case WM_SYSKEYUP:
        window_queue(m, wp, lp, NULL, 0);
        break;
    case WM_SYSCHAR:
        if (wp == VK_RETURN)
            return 0;   /* (Alt+Enter's character: no beep) */
        break;
    case WM_SYSCOMMAND:
        if ((wp & 0xFFF0) == SC_KEYMENU && lp == 0)
            return 0;   /* (Alt or F10 alone: Windowed's title bar menu not entered, the keys stay the game's; Alt+Space still opens it) */
        break;
    case WM_IME_SETCONTEXT:   /* the field shows the composition itself: no composition window of the system's */
        if (typing)
            lp &= ~(LPARAM)ISC_SHOWUICOMPOSITIONWINDOW;
        break;
    case WM_IME_STARTCOMPOSITION:
        if (typing)
            return 0;
        break;
    case WM_IME_COMPOSITION:
        if (typing) {
            imm_take(w, lp);
            return 0;
        }
        break;
    case WM_IME_ENDCOMPOSITION:
        if (typing) {
            window_queue(m, wp, lp, NULL, 0);
            return 0;
        }
        break;
    case WM_MOUSEMOVE: case WM_MOUSEWHEEL:
        window_queue(m, wp, lp, NULL, 0);
        return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_MBUTTONDOWN: case WM_MBUTTONUP:
        if (m == WM_LBUTTONDOWN)
            SetCapture(w);
        else if (m == WM_LBUTTONUP)
            ReleaseCapture();
        window_queue(m, wp, lp, NULL, 0);
        return 0;
    case WM_SIZE: case WM_MOVE: case WM_EXITSIZEMOVE:
    case WM_ACTIVATEAPP: case WM_ACTIVATE: case WM_SETFOCUS: case WM_KILLFOCUS:
        window_queue(m, wp, lp, NULL, 0);
        break;
    case WM_GETMINMAXINFO:
        if (s_windowed) {   /* (Windowed: a client area of 640 x 360 at least) */
            RECT f;
            frame_of(640, 360, &f);
            ((MINMAXINFO *)lp)->ptMinTrackSize.x = f.right - f.left, ((MINMAXINFO *)lp)->ptMinTrackSize.y = f.bottom - f.top;
            return 0;
        }
        break;
    case WM_DPICHANGED:   /* (Windowed moved to a screen of another scale: Windows' suggested frame, as per-monitor v2 asks) */
        if (s_windowed) {
            const RECT *r = (const RECT *)lp;
            SetWindowPos(w, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {   /* the look the game's thread chose (look_apply), or none */
            SetCursor(s_look_w);
            return TRUE;
        }
        break;
    case WM_APP_LOOK: {   /* the look changed: now, not at the next move, while the pointer is over this window */
        POINT p;
        if (GetCursorPos(&p) && over_window(WindowFromPoint(p)))
            SetCursor(s_look_w);
        return 0;
    }
    case WM_APP_TEXT:
        text_apply(w);
        return 0;
    case WM_APP_MODAL:
        test_modal((DWORD)wp);
        return 0;
    case WM_DROPFILES: {   /* files dropped on the window: their paths (UTF-8) to the game's thread */
        HDROP d = (HDROP)wp;
        const UINT n = DragQueryFileW(d, 0xFFFFFFFFu, NULL, 0);
        size_t len = 0, cap = 1;
        char *list = (char *)calloc(1, 1);
        for (UINT i = 0; list && i < n && i < 16; i++) {
            wchar_t wpath[MAX_PATH * 4];
            char path[MAX_PATH * 12];
            if (DragQueryFileW(d, i, wpath, MAX_PATH * 4) &&
                WideCharToMultiByte(CP_UTF8, 0, wpath, -1, path, (int)sizeof path, NULL, NULL) > 0) {
                const size_t k = strlen(path) + 1;
                char *l2 = (char *)realloc(list, cap + k);
                if (!l2)
                    break;
                list = l2, memcpy(list + len, path, k), len += k, cap += k, list[len] = 0;
            }
        }
        DragFinish(d);
        if (list)
            window_queue(m, 0, 0, list, 0);
        return 0;
    }
    case WM_CLOSE:
        window_queue(m, wp, lp, NULL, 0);
        /* its clock here (app_hang.c): not taken by the game's thread in 2 s, or asked during a hang, the program ends
         * at once */
        if (app_hang_close_asked())
            SetTimer(w, CLOSE_TIMER, 250, NULL);
        app_hang_close_tick();
        return 0;   /* the program ends at the frame's end (app_frame), the drawing stopped first */
    case WM_TIMER:
        if (wp == CLOSE_TIMER) {
            if (!app_hang_close_tick())
                KillTimer(w, CLOSE_TIMER);   /* (taken) */
            return 0;
        }
        break;
    case WM_ERASEBKGND:
        if (!s_picture_up) {   /* black until Aurora's first picture (above) */
            RECT r;
            GetClientRect(w, &r);
            FillRect((HDC)wp, &r, (HBRUSH)GetStockObject(BLACK_BRUSH));
        }
        return 1;   /* Aurora's picture covers it */
    }
    return DefWindowProcW(w, m, wp, lp);
}

static int key_held(int vk) { return vk == VK_SHIFT ? (s_hmods & QMOD_SHIFT) != 0 : vk == VK_CONTROL ? (s_hmods & QMOD_CTRL) != 0 : vk == VK_MENU ? (s_hmods & QMOD_ALT) != 0 : 0; }

/* a message of the window's, on the game's thread (app_window_pump) */
static void handle_msg(const qmsg *q)
{
    const UINT m = q->m;
    WPARAM wp = q->wp;
    LPARAM lp = q->lp;
    s_hmods = q->mods;
    if (m == WM_MOUSEMOVE || (m >= WM_LBUTTONDOWN && m <= WM_MBUTTONUP))
        s_msg_x = (short)LOWORD(lp), s_msg_y = (short)HIWORD(lp);
    if (((m == WM_KEYDOWN || m == WM_SYSKEYDOWN) && !(lp & (1 << 30))) || m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN ||
        m == WM_MBUTTONDOWN || m == WM_MOUSEWHEEL)
        s_touches++;
    else if (m == WM_MOUSEMOVE) {
        const int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
        if (abs(x - s_touch_x) + abs(y - s_touch_y) >= 8) {
            if (s_touch_x > -1000)
                s_touches++;
            s_touch_x = x, s_touch_y = y;
        }
    }
    const int typing = (menu_text_active() || app_window_typing_early) && !menu_tune_open();   /* a field takes the keys (above) */
    const int alt_enter = m == WM_SYSKEYDOWN && wp == VK_RETURN && (lp & (1 << 29));   /* (Alt held: bit 29) */
    /* the race's chat while it may open: its key's press opens the typing line, never the keyboard's pad; while that
     * key is Enter, Esc does Enter's job on the pad instead (Start: the race's menu). Releases always reach the pad
     * (a key pressed before the chat could open is never left held). */
    static int esc_start;   /* Esc holds the pad's Enter now */
    const unsigned key_dik = ((unsigned)(lp >> 16) & 0x7Fu) | ((lp >> 24) & 1 ? 0x80u : 0u);
    /* (ready 2: the box's line (menu.h menu_chat_style): the Enter key alone, Esc stays the menu's Back; 3, 4: "rl", T
     * the line in Lobby, Y in Global; 4 the race's: Esc does Start, Enter nothing) */
    const int rl = app_window_chat_ready >= 3;
    const unsigned chat_dik = app_window_chat_ready == 2 ? 0x1Cu : app_window_chat_dik;
    const int rl_key = rl && (key_dik == 0x14 || key_dik == 0x15) ? (key_dik == 0x15 ? 2 : 1) : 0;   /* (T, Y) */
    const int rl_enter_off = app_window_chat_ready == 4 && (key_dik == 0x1C || key_dik == 0x9C);
    const int chat_enter = !typing && app_window_chat_ready && m == WM_KEYDOWN &&
                           !alt_enter && (rl ? rl_key || rl_enter_off : key_dik == chat_dik || (chat_dik == 0x1C && key_dik == 0x9C));
    const int chat_esc = !typing && m == WM_KEYDOWN && wp == VK_ESCAPE &&
                         ((app_window_chat_ready == 1 && app_window_chat_dik == 0x1C) || app_window_chat_ready == 4);
    if (chat_esc)
        esc_start = 1, s_dik[0x1C] = 1;
    else if (esc_start && m == WM_KEYUP && wp == VK_ESCAPE)
        esc_start = 0, s_dik[0x1C] = 0;
    if ((m == WM_KEYDOWN || m == WM_SYSKEYDOWN || m == WM_KEYUP || m == WM_SYSKEYUP) && !typing && !alt_enter && !chat_enter &&
        !chat_esc)
        dik_key(lp, m == WM_KEYDOWN || m == WM_SYSKEYDOWN);   /* the input module's keyboard (app_input_map.c) */
    switch (m) {
    case WM_SYSKEYDOWN:
        if (alt_enter && !(lp & (1 << 30)))   /* Alt+Enter: Display mode switched (Borderless / Windowed), the row follows; never the pad's Enter */
            app_display_mode_toggle("Alt+Enter");
        return;
    case WM_KEYDOWN:
        if (wp == VK_F1) {
            if (!(lp & (1 << 30)))   /* not the key's repeat */
                menu_tune_toggle();
            return;
        }
        if (wp == VK_F12) {
            if (!(lp & (1 << 30)) && s_shown)   /* not the key's repeat; the shown window only (never a hidden run) */
                screenshot_take("F12");
            return;
        }
        if (chat_enter) {   /* the race's chat: its typing line opens (app_menu.c takes it) */
            if (!(lp & (1 << 30)) && !rl_enter_off)
                app_window_chat_asked = rl ? rl_key : 1;
            return;
        }
        if (typing) {
            text_key(wp);
            return;
        }
        if (wp == 'M' && !(lp & (1 << 30)) && !key_held(VK_CONTROL) && !menu_tune_open())
            app_window_music_asked = 1;   /* the M key: Music On / Off (app_menu.c music_key_frame) */
        if (wp == 'V' && key_held(VK_CONTROL) && !(lp & (1 << 30)) && !menu_tune_open())
            eimp_paste_key();   /* Ctrl+V: a picture on the clipboard brought in as an emblem (menu_emblem_import.h) */
        if (!menu_tune_open())
            app_replays_key((unsigned)wp, (int)((lp >> 30) & 1));   /* a replay that plays: the viewer's keys (app_replays.c) */
        s_keys |= key_bit(wp);
        menu_tune_key(tune_key(wp), 1);
        return;
    case WM_KEYUP:
        s_keys &= ~key_bit(wp);
        menu_tune_key(tune_key(wp), 0);
        return;
    case WM_CHAR:
        if (menu_tune_open() && wp >= 0x20)
            menu_tune_char((unsigned)wp);
        else if (typing)
            text_char(wp);
        return;
    case WM_IME_COMPOSITION:   /* (taken on the window's thread: imm_take) */
        if (q->text) {
            if (lp & GCS_RESULTSTR) {
                menu_text_compose("", 0);
                menu_text_input(q->text);
            }
            if (lp & GCS_COMPSTR)
                menu_text_compose(q->text + strlen(q->text) + 1, q->caret);
        }
        return;
    case WM_IME_ENDCOMPOSITION:
        menu_text_compose("", 0);
        return;
    case WM_MOUSEMOVE:
        menu_tune_mouse((float)(short)LOWORD(lp), (float)(short)HIWORD(lp));
        rest_check(0);   /* back at once on a move */
        return;
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_MBUTTONDOWN: case WM_MBUTTONUP: {
        const int button = m == WM_LBUTTONDOWN || m == WM_LBUTTONUP ? 0 : m == WM_RBUTTONDOWN || m == WM_RBUTTONUP ? 1 : 2;
        const int down = m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN || m == WM_MBUTTONDOWN;
        menu_tune_mouse((float)(short)LOWORD(lp), (float)(short)HIWORD(lp));
        if (!s_pointer_wanted || menu_tune_open())
            menu_tune_button(button, down);   /* (the panel's while it is open; the menu's while it takes the pointer) */
        if (!menu_tune_open() && down)
            s_mouse_held |= 1 << button, s_mouse_pressed |= 1 << button;
        else if (!down && (s_mouse_held >> button & 1))
            s_mouse_held &= ~(1 << button), s_mouse_released |= 1 << button;
        if (down)
            rest_check(1);
        return;
    }
    case WM_MOUSEWHEEL:
        if (!s_pointer_wanted || menu_tune_open())
            menu_tune_wheel((float)(short)HIWORD(wp) / (float)WHEEL_DELTA);
        if (!menu_tune_open())
            s_mouse_wheel += (float)(short)HIWORD(wp) / (float)WHEEL_DELTA;
        return;
    case WM_SIZE:
        if (wp == SIZE_MINIMIZED || LOWORD(lp) == 0 || HIWORD(lp) == 0)
            return;   /* (minimised: the sizes stay; Aurora keeps its swap chain: follow_window takes no empty size) */
        if (LOWORD(lp) != app_window_width || HIWORD(lp) != app_window_height)
            s_size_serial++;   /* (the menu's picture width follows: app_menu.c) */
        app_window_width = LOWORD(lp), app_window_height = HIWORD(lp);
        menu_tune_display(LOWORD(lp), HIWORD(lp));
        if (s_windowed && !q->sw) {
            const int was_max = s_place_max;
            place_take();
            if (s_place_max != was_max)
                place_save(s_place_max ? "maximised" : "restored");
        }
        return;
    case WM_MOVE:
        if (!q->sw)
            place_take();
        return;
    case WM_EXITSIZEMOVE:   /* the end of the player's move or resize (Windows' own loop) */
        place_take();
        place_save("moved or resized");
        return;
    case WM_ACTIVATEAPP: case WM_ACTIVATE: case WM_SETFOCUS: case WM_KILLFOCUS:
        focus_say(m, wp, lp);
        if (m == WM_SETFOCUS)
            s_focus_msg = 1;
        if (m != WM_KILLFOCUS)
            return;
        s_focus_msg = 0;
        s_keys = 0;
        memset(s_dik, 0, sizeof s_dik);
        for (int b = 0; b < 3; b++)
            menu_tune_button(b, 0);
        s_mouse_released |= s_mouse_held, s_mouse_held = 0;
        return;
    case WM_DROPFILES:   /* files dropped on the window: emblem imports (menu_emblem_import.h), each by its contents */
        for (const char *p = q->text; p && *p; p += strlen(p) + 1) {
            if (app_window_drop_to) {   /* the first start's disc: the first file of the drop */
                app_window_drop_to(p);
                break;
            }
            eimp_offer_path(p, "drop");
        }
        return;
    case WM_CLOSE:
        place_take();
        place_save("the close");
        app_window_closed = 1;
        return;
    }
}
/* the queued messages, in order (app_window_pump) */
static void window_drain(void)
{
    for (;;) {
        qmsg q;
        unsigned dropped;
        int got = 0;
        AcquireSRWLockExclusive(&s_wq_lock);
        if (s_wq_tail != s_wq_head)
            q = s_wq[s_wq_tail++ % WQ_SIZE], got = 1;
        dropped = s_wq_dropped, s_wq_dropped = 0;
        ReleaseSRWLockExclusive(&s_wq_lock);
        if (dropped)
            app_say("window: %u of the window's messages were dropped (the queue was full)", dropped);
        if (!got)
            return;
        handle_msg(&q);
        free(q.text);
    }
}

/* The mouse for app_input_pointer: where it is in the window's client area (in it and the window in front: 1), the
 * buttons held, and the presses, releases and wheel turns since the last call (then cleared) */
int app_window_mouse(float *x, float *y, int *held, int *pressed, int *released, float *wheel)
{
    *held = s_mouse_held, *pressed = s_mouse_pressed, *released = s_mouse_released, *wheel = s_mouse_wheel;
    s_mouse_pressed = s_mouse_released = 0, s_mouse_wheel = 0;
    POINT p;
    if (s_test_mouse && s_hwnd)   /* a test's: the posted messages' place, the window in front or not */
        p.x = s_msg_x, p.y = s_msg_y;
    else if (!s_hwnd || GetForegroundWindow() != s_hwnd || !GetCursorPos(&p) || !ScreenToClient(s_hwnd, &p))
        return 0;
    *x = (float)p.x + 0.5f, *y = (float)p.y + 0.5f;
    return p.x >= 0 && p.y >= 0 && p.x < app_window_width && p.y < app_window_height;
}
/* ---- the pointer's look (app_input.h; app_cursor.c the images) ---- */
static int s_kind_ask = -1, s_kind_now = -1;   /* the kind asked since the last frame, and the last frame's (-1 none) */
static int s_analog_ask, s_analog_now;         /* the analog cursor was the pointer at a read since the last frame */
static int s_rest_hidden;                      /* at rest over the picture (app_core_pointer_rest) */
static int s_cursor_log = -1, s_cursor_dpi = -1;
static uint64_t s_frames;
static HCURSOR s_cursors[APP_CURSOR_COUNT][APP_CURSOR_SIZES][APP_CURSOR_BUSY_FRAMES];
static struct {
    int kind, size, frame, hidden;   /* the look shown now (-1: none yet) */
    HCURSOR cur;
} s_look = {-1, -1, -1, -1, NULL};

/* the window under the pointer is this one (or one inside it) */
static int over_window(HWND under) { return under && (under == s_hwnd || IsChild(s_hwnd, under)); }

static int window_dpi(void)
{
    if (s_cursor_dpi < 0) {
        const char *e = getenv("APP_CURSOR_DPI");
        s_cursor_dpi = e && atoi(e) > 0 ? atoi(e) : 0;
    }
    if (s_cursor_dpi > 0)
        return s_cursor_dpi;
    const UINT d = s_hwnd ? GetDpiForWindow(s_hwnd) : 0;
    return d ? (int)d : 96;
}

static const char *awareness_name(DPI_AWARENESS_CONTEXT c)
{
    if (!c)
        return "-";
    if (AreDpiAwarenessContextsEqual(c, DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
        return "per-monitor v2";
    switch (GetAwarenessFromDpiAwarenessContext(c)) {
    case DPI_AWARENESS_UNAWARE: return AreDpiAwarenessContextsEqual(c, DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED) ? "unaware (GDI scaled)" : "unaware";
    case DPI_AWARENESS_SYSTEM_AWARE: return "system aware";
    case DPI_AWARENESS_PER_MONITOR_AWARE: return "per-monitor";
    default: return "?";
    }
}

/* the DPI awareness of the thread (the process's default: no thread here sets its own) and of the window, said when
 * either changes (Aurora's SDL starts its video later than the window is made) */
static void dpi_say(int dpi)
{
    static const char *said_t, *said_w;
    static int said_dpi;
    const char *t = awareness_name(GetThreadDpiAwarenessContext());
    const char *w = s_hwnd ? awareness_name(GetWindowDpiAwarenessContext(s_hwnd)) : "no window";
    if (t == said_t && w == said_w && dpi == said_dpi)
        return;
    said_t = t, said_w = w, said_dpi = dpi;
    app_say("window: DPI %d%s; DPI awareness: the thread's %s, the window's %s", dpi,
            s_cursor_dpi > 0 ? " (APP_CURSOR_DPI)" : "", t, w);
}

/* the look wanted now and its cursor (made the first time) */
static void look_apply(void)
{
    if (s_cursor_log < 0) {
        const char *e = getenv("APP_CURSOR_LOG");
        s_cursor_log = e && e[0] == '1';
        const char *miss = "";
        const int n = app_cursor_missing(&miss);
        if (n)
            app_say("cursor: %d of the kinds' images are missing (the first: %s); those show the system's arrow", n, miss);
        else if (s_cursor_log)
            app_say("cursor: %d images embedded, every kind at %d, %d and %d px", app_cursor_image_count,
                    app_cursor_sizes[0], app_cursor_sizes[1], app_cursor_sizes[2]);
    }
    const int panel = menu_tune_open();
    int kind = panel ? APP_CURSOR_POINTER : s_kind_now > 0 ? s_kind_now : s_pointer_wanted > 0 ? s_pointer_wanted : APP_CURSOR_POINTER;
    if (kind >= APP_CURSOR_COUNT)
        kind = APP_CURSOR_POINTER;
    const char *why = "";
    if (menu_tv)
        why = "Piconet TV: no pointer on the stream";
    else if (!panel && kind == APP_CURSOR_FREE_CAM)
        why = "the free camera";
    else if (!panel && s_analog_now)
        why = "the pad's analog cursor is the pointer";
    else if (!panel && !s_pointer_wanted && s_rest_hidden)
        why = "at rest over the picture";
    const int hidden = why[0] != 0;
    const int dpi = window_dpi();
    dpi_say(dpi);
    const int size = app_cursor_size_for_dpi(dpi);
    const int frame = kind == APP_CURSOR_BUSY ? (int)(GetTickCount64() / APP_CURSOR_BUSY_MS % APP_CURSOR_BUSY_FRAMES) : 0;
    if (kind == s_look.kind && size == s_look.size && frame == s_look.frame && hidden == s_look.hidden)
        return;
    HCURSOR *c = &s_cursors[kind][size][frame];
    if (!*c) {
        *c = (HCURSOR)app_cursor_win_make(app_cursor_image_of(kind, size, frame));
        if (!*c)
            app_say("cursor: %s at %d px cannot be made (%lu): the system's arrow", app_cursor_name(kind), app_cursor_sizes[size],
                    GetLastError()), *c = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    }
    const int log = s_cursor_log && !(kind == s_look.kind && size == s_look.size && hidden == s_look.hidden);   /* (not each busy frame) */
    s_look.kind = kind, s_look.size = size, s_look.frame = frame, s_look.hidden = hidden, s_look.cur = *c;
    if (log)
        app_say("cursor: %s at %d px (DPI %d), %s%s, frame %llu", app_cursor_name(kind), app_cursor_sizes[size], dpi,
                hidden ? "hidden: " : "shown", why, (unsigned long long)s_frames);
    s_look_w = hidden ? NULL : *c;   /* the look now, not at the next move (WM_APP_LOOK: on the window's thread, while the
                                     * pointer is over this window) */
    if (s_hwnd)
        PostMessageW(s_hwnd, WM_APP_LOOK, 0, 0);
}

/* the rest rule (app_core_pointer_rest): over the picture is over this window's client area, the window under it */
static void rest_check(int pressed)
{
    POINT p;
    if (!s_hwnd || !GetCursorPos(&p))
        return;
    const int over = over_window(WindowFromPoint(p));
    const int hidden = app_core_pointer_rest((int)p.x, (int)p.y, over, (uint32_t)GetTickCount64(), pressed);
    if (hidden != s_rest_hidden) {
        s_rest_hidden = hidden;
        look_apply();
    }
}

/* once a frame (app_window_frame): the asks since the last frame are this frame's look */
static void look_frame(void)
{
    s_frames++;
    s_kind_now = s_kind_ask, s_kind_ask = -1;
    s_analog_now = s_analog_ask, s_analog_ask = 0;
    rest_check(0);
    look_apply();
}

/* a screen takes the pointer (a kind) or lets it go (APP_CURSOR_NONE) */
void app_window_pointer_wanted(int kind)
{
    if (kind < 0 || kind >= APP_CURSOR_COUNT)
        kind = APP_CURSOR_POINTER;
    if (kind == s_pointer_wanted)
        return;
    s_pointer_wanted = kind;
    look_apply();
}
/* this frame's look under the pointer */
void app_window_pointer_kind(int kind) { s_kind_ask = kind; }
/* the analog cursor is the pointer (app_input.c's read) */
void app_window_pointer_analog(int on) { s_analog_ask |= on; }

const char *app_window_title;   /* --title (the launcher's RecompLaunch Common): the window's name */

/* APP_WINDOW_DISPLAY's display: the monitor whose GDI name is `name`, its whole area */
struct display_pick {
    wchar_t name[40];
    RECT area;
    int found;
};
static BOOL CALLBACK display_pick_one(HMONITOR monitor, HDC dc, LPRECT rect, LPARAM param)
{
    (void)dc, (void)rect;
    struct display_pick *p = (struct display_pick *)param;
    MONITORINFOEXW info;
    info.cbSize = sizeof info;
    if (GetMonitorInfoW(monitor, (MONITORINFO *)&info) && !wcscmp(info.szDevice, p->name))
        p->area = info.rcMonitor, p->found = 1;
    return TRUE;
}
/* The screens for Options' Monitor (app_menu.c): the main screen first (number 0), then each other one by its Windows
 * number (\\.\DISPLAYn), each with its size and refresh rate in `words`; returns how many (1: only the main screen) */
struct display_list {
    int n, max, *number;
    char (*words)[48];
};
static BOOL CALLBACK display_list_one(HMONITOR monitor, HDC dc, LPRECT rect, LPARAM param)
{
    (void)dc, (void)rect;
    struct display_list *l = (struct display_list *)param;
    MONITORINFOEXW info;
    info.cbSize = sizeof info;
    if (!GetMonitorInfoW(monitor, (MONITORINFO *)&info) || l->n >= l->max)
        return TRUE;
    const int primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
    const int number = wcsncmp(info.szDevice, L"\\\\.\\DISPLAY", 11) ? 0 : _wtoi(info.szDevice + 11);
    if (!primary && number <= 0)
        return TRUE;
    DEVMODEW dm;
    memset(&dm, 0, sizeof dm);
    dm.dmSize = sizeof dm;
    const int hz = EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &dm) ? (int)dm.dmDisplayFrequency : 0;
    const int w = (int)(info.rcMonitor.right - info.rcMonitor.left), h = (int)(info.rcMonitor.bottom - info.rcMonitor.top);
    const int at = primary ? 0 : l->n + (l->n == 0);   /* (slot 0 is kept for the main screen) */
    if (at >= l->max)
        return TRUE;
    l->number[at] = primary ? 0 : number;
    if (primary)
        snprintf(l->words[at], 48, hz > 1 ? "Main, %d x %d, %d Hz" : "Main, %d x %d", w, h, hz);
    else
        snprintf(l->words[at], 48, hz > 1 ? "Screen %d, %d x %d, %d Hz" : "Screen %d, %d x %d", number, w, h, hz);
    l->n = at + 1 > l->n ? at + 1 : l->n;
    return TRUE;
}
int app_window_displays(int *number, char (*words)[48], int max)
{
    if (max < 1)
        return 0;
    struct display_list l = {0, max, number, words};
    number[0] = 0, snprintf(words[0], 48, "Main");
    EnumDisplayMonitors(NULL, NULL, display_list_one, (LPARAM)&l);
    return l.n < 1 ? 1 : l.n;
}

/* the window made (app_window_open): on its own thread, which then takes its messages until the program ends */
struct window_make {
    DWORD ex;
    const wchar_t *cls, *title;
    RECT r;
    HINSTANCE inst;
    HANDLE ready;
    DWORD err;
    void *unused;
};
static void window_make_here(struct window_make *mk)
{
    s_hwnd = CreateWindowExW(mk->ex, mk->cls, mk->title, WS_POPUP, mk->r.left, mk->r.top, mk->r.right - mk->r.left,
                             mk->r.bottom - mk->r.top, NULL, NULL, mk->inst, NULL);
    mk->err = s_hwnd ? 0 : GetLastError();
}
static DWORD WINAPI window_thread(LPVOID arg)
{
    struct window_make *mk = (struct window_make *)arg;
    window_make_here(mk);
    const int made = s_hwnd != NULL;
    SetEvent(mk->ready);   /* (mk is the maker's: not read after this) */
    if (!made)
        return 0;
    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
/* a race thread (app_races.c "Race threads": it shows the race in its turn) joins MMCSS's "Games" task as the game's
 * thread did at the window's start (app_window_open), when that one did */
static int s_games;
/* A race thread's place (app_races.c "Race threads"): 2 it shows the race (the game thread's: MMCSS's "Games" when the
 * window's thread is in it, normal priority), 1 the shown race's thread waits for its go (normal priority, no MMCSS),
 * 0 it runs beside the shown frame (below normal: its slices never take a core the frame or Aurora's render worker
 * wants). APP_RACE_PRIORITY=0: every race thread at normal priority, as the game's thread */
static __thread HANDLE t_mm;   /* (this thread's MMCSS task: the game thread's from app_window_open) */
static __thread int t_place = -1;
void app_window_thread_place(int place)
{
    static int keep = -1;
    if (keep < 0)
        keep = getenv("APP_RACE_PRIORITY") && getenv("APP_RACE_PRIORITY")[0] == '0';
    if (keep || place == t_place)
        return;
    t_place = place;
    HMODULE avrt = s_games ? GetModuleHandleW(L"avrt.dll") : NULL;
    if (place == 2 && s_games && !t_mm) {
        typedef HANDLE(SIM_HOSTCALL * set_task_fn)(LPCWSTR, LPDWORD);
        set_task_fn set_task = avrt ? (set_task_fn)(void *)GetProcAddress(avrt, "AvSetMmThreadCharacteristicsW") : NULL;
        DWORD index = 0;
        t_mm = set_task ? set_task(L"Games", &index) : NULL;
    } else if (place != 2 && t_mm) {
        typedef BOOL(SIM_HOSTCALL * revert_fn)(HANDLE);
        revert_fn revert = avrt ? (revert_fn)(void *)GetProcAddress(avrt, "AvRevertMmThreadCharacteristics") : NULL;
        if (revert && revert(t_mm))
            t_mm = NULL;
    }
    SetThreadPriority(GetCurrentThread(), place ? THREAD_PRIORITY_NORMAL : THREAD_PRIORITY_BELOW_NORMAL);
}
void *app_window_open(void)
{
    const HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSEXW c;
    memset(&c, 0, sizeof c);
    c.cbSize = sizeof c;
    c.lpfnWndProc = window_proc;
    c.hInstance = inst;
    c.lpszClassName = L"PiconetNative";
    /* the program's icon (piconet-native.rc: icon group 1 of the .exe) on the taskbar and Alt+Tab; none in a build
     * linked without the .res (NULL: the system's own) */
    c.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    c.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                  GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    c.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);   /* black before Aurora's first picture (s_picture_up) */
    if (!RegisterClassExW(&c)) {
        app_say("window: RegisterClassEx failed (%lu)", GetLastError());
        return NULL;
    }
    /* the primary monitor's whole area (the monitor at the origin); Options' Monitor (settings.json "display": N) or
     * APP_WINDOW_DISPLAY=N (a test's): the whole area of \\.\DISPLAYN instead, when there is one (a second screen with
     * another refresh rate or VRR range); a screen no longer there: the main one */
    MONITORINFO mi;
    mi.cbSize = sizeof mi;
    const POINT origin = {0, 0};
    if (!GetMonitorInfoW(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY), &mi))
        SetRect(&mi.rcMonitor, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    app_settings st;   /* (Options' Monitor and Display mode: settings.json, read before the window: app_main.c) */
    memset(&st, 0, sizeof st);
    if (app_settings_on())
        app_settings_get(&st);
    {
        const char *env = getenv("APP_WINDOW_DISPLAY");
        char own[16];
        snprintf(own, sizeof own, "%d", st.display);
        const char *want = env && atoi(env) > 0 ? env : own;
        if (atoi(want) > 0) {
            struct display_pick pick;
            memset(&pick, 0, sizeof pick);
            _snwprintf(pick.name, sizeof pick.name / sizeof pick.name[0] - 1, L"\\\\.\\DISPLAY%d", atoi(want));
            EnumDisplayMonitors(NULL, NULL, display_pick_one, (LPARAM)&pick);
            if (pick.found)
                mi.rcMonitor = pick.area;
            app_say("window: display %s: %s", want, pick.found ? "the window opens on that display" : "no such display, the primary one");
        }
    }
    const RECT r = mi.rcMonitor;
    /* the window's name: the launcher's --title (app_window_title, the system's code page), else "Piconet" */
    wchar_t title[512] = L"Piconet";
    if (app_window_title && *app_window_title &&
        !MultiByteToWideChar(CP_ACP, 0, app_window_title, -1, title, (int)(sizeof title / sizeof title[0])))
        wcscpy(title, L"Piconet");
    /* A hidden run's window (RECOMP_NO_SHOW=1: an agent's test beside the owner's game) can never become the
     * foreground nor have a taskbar button: no-activate, a tool window, at the bottom of the z-order (the recomp's focus
     * guard, 2026-11-05: Windows handed the foreground to a test's window when another window closed). */
    int app_start_no_show_env(void);   /* entry_cpu.c: RECOMP_NO_SHOW as the process was started (latched) */
    const int hidden = app_start_no_show_env();
    struct window_make mk = {hidden ? WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW : WS_EX_APPWINDOW, c.lpszClassName, title, r, inst,
                             NULL, 0, NULL};
    s_look_w = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);   /* (the arrow until the game's first look: look_apply) */
    const char *own = getenv("APP_WINDOW_THREAD");
    if (own && own[0] == '0') {   /* (the window on the game's thread, as before) */
        window_make_here(&mk);
    } else {
        mk.ready = CreateEventW(NULL, TRUE, FALSE, NULL);
        HANDLE th = mk.ready ? CreateThread(NULL, 256 * 1024, window_thread, &mk, 0, &s_window_tid) : NULL;
        if (th) {
            WaitForSingleObject(mk.ready, INFINITE);
            CloseHandle(th);
        } else
            s_window_tid = 0, window_make_here(&mk);
        if (mk.ready)
            CloseHandle(mk.ready);
    }
    if (!s_hwnd) {
        app_say("window: CreateWindowEx failed (%lu)", mk.err);
        app_report("window", "none", "CreateWindowEx failed (%lu)", (unsigned long)mk.err);
        return NULL;
    }
    app_say("window: its messages are taken %s", s_window_tid ? "on a thread of its own (the game goes on while it is dragged or resized)"
                                                              : "on the game's thread (APP_WINDOW_THREAD=0)");
    if (hidden)
        SetWindowPos(s_hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    /* Display mode Windowed: its kept place when it lies on the chosen screen, else 2/3 of that screen, centred (above) */
    if (st.window_place_kept)
        SetRect(&s_place, st.window_place[0], st.window_place[1], st.window_place[0] + st.window_place[2],
                st.window_place[1] + st.window_place[3]);
    s_place_saved = s_place, s_place_max = s_place_max_saved = st.window_maximized != 0;
    if (getenv("APP_WINDOW_MODE"))   /* (a test's: 0 Borderless, 1 Windowed, over the setting) */
        st.window_mode = atoi(getenv("APP_WINDOW_MODE")) != 0;
    if (st.window_mode)
        app_window_set_mode(1);
    if (!hidden)
        ShowWindow(s_hwnd, s_windowed && s_place_max ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL), s_shown = 1;
    app_report("window", hidden ? "hidden" : "shown", "%s; the screen %ldx%ld; Display mode %s (%s); its messages on %s",
               hidden ? "RECOMP_NO_SHOW when the process started: never shown, never in front" : "a shown start",
               r.right - r.left, r.bottom - r.top, st.window_mode ? "Windowed" : "Borderless",
               getenv("APP_WINDOW_MODE") ? "APP_WINDOW_MODE" : "settings.json", s_window_tid ? "a thread of its own" : "the game's thread");
    /* The process runs above normal priority, so the game's thread, Aurora's presenter and its render worker keep their
     * CPU when other programs load the PC (nativepace2, 2026-11-15: in hidden runs on a PC at 100% CPU the host's
     * hand-overs came up to 97 ms apart and frames queued behind until Aurora skipped some; the game's thread was then
     * waiting, not short of work). Aurora's compile threads stay below the process's normal. And the game's thread (this
     * one: the game runs on it, app_main.c) joins MMCSS's "Games" task (avrt.dll, in every Windows from Vista): Windows's
     * scheduler for game and media threads keeps it running within its period whatever else the PC does.
     * A hidden run (an agent's test, beside the owner's own game) keeps normal priority and no MMCSS: a test never
     * outranks the owner's game, nor do test games outrank each other. A cost measurement asks for a player's
     * (APP_PRIORITY=1: the cost map's online runs at normal priority counted 6.45% of frames over budget against 0.99%
     * above normal under the same load). APP_PRIORITY=0: neither in a shown window; APP_MMCSS=0: the priority without
     * MMCSS. */
    {
        const char *pri = getenv("APP_PRIORITY"), *mm = getenv("APP_MMCSS");
        if ((!hidden && !(pri && pri[0] == '0')) || (pri && pri[0] == '1')) {
            const BOOL ok = SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
            const char *said = "off (APP_MMCSS=0)";
            if (!(mm && mm[0] == '0')) {
                said = "not there";
                HMODULE avrt = LoadLibraryW(L"avrt.dll");
                typedef HANDLE(SIM_HOSTCALL * set_task_fn)(LPCWSTR, LPDWORD);   /* (SIM_HOSTCALL: Windows' convention through the pointer, README-windows.md "Calls") */
                set_task_fn set_task = avrt ? (set_task_fn)(void *)GetProcAddress(avrt, "AvSetMmThreadCharacteristicsW") : NULL;
                DWORD index = 0;
                if (set_task)
                    said = (t_mm = set_task(L"Games", &index)) ? "Games" : "refused";
            }
            app_say("window: the process above normal priority%s; the game's thread in MMCSS: %s", ok ? "" : " refused", said);
            s_games = !strcmp(said, "Games");
        }
    }
    app_window_width = (int)(r.right - r.left), app_window_height = (int)(r.bottom - r.top);
    {
        RECT c;   /* (Windowed: its client area, inside the frame) */
        if (GetClientRect(s_hwnd, &c) && c.right > 0 && c.bottom > 0)
            app_window_width = (int)c.right, app_window_height = (int)c.bottom;
    }
    /* (per-monitor v2 from the start: the recomp's runner.manifest, embedded at the link) */
    app_say("window: made with the thread's DPI awareness %s, its own %s, its DPI %u",
            awareness_name(GetThreadDpiAwarenessContext()), awareness_name(GetWindowDpiAwarenessContext(s_hwnd)),
            GetDpiForWindow(s_hwnd));
    app_say("window: %ldx%ld at %ld,%ld%s, Display mode %s (client area %dx%d)", r.right - r.left, r.bottom - r.top, r.left,
            r.top, hidden ? " (hidden: RECOMP_NO_SHOW)" : "", s_windowed ? "Windowed" : "Borderless",
            app_window_width, app_window_height);
    clock_open();
    mui_clipboard_get = clip_get, mui_clipboard_set = clip_set;   /* the menu's fields' Ctrl+C, X, V */
    DragAcceptFiles(s_hwnd, TRUE);   /* files dropped on it: WM_DROPFILES (emblem imports) */
    app_watch_start(s_hwnd);   /* a second without the messages taken is written into the log (app_watch.c) */
    return s_hwnd;
}

/* A test's mouse (the menu script's pointer, app_menu.c): at (fx, fy) of the picture (0..1 across and down, the bars
 * left out), the buttons held (bit 0 left, bit 1 right) and the wheel's notches (+ up): the messages the system would
 * send for it posted to the program's own window from its own thread, taken at the next pump as a player's are. Never
 * the real mouse, never another window. From the first call on the pointer reads those messages' place. */
void app_window_test_mouse(float fx, float fy, int buttons, int wheel)
{
    static int held, was_x = -1, was_y = -1;
    if (!s_hwnd)
        return;
    s_test_mouse = 1;
    float app_picture_shape(void);
    const float W = (float)app_window_width, H = (float)app_window_height, shape = app_picture_shape();
    float pw = W, ph = H, x0 = 0, y0 = 0;
    if (W / H > shape)
        pw = H * shape, x0 = (W - pw) * 0.5f;
    else
        ph = W / shape, y0 = (H - ph) * 0.5f;
    const int x = (int)(x0 + fx * pw), y = (int)(y0 + fy * ph);
    const LPARAM at = MAKELPARAM((WORD)(short)x, (WORD)(short)y);
    const WPARAM keys = (buttons & 1 ? MK_LBUTTON : 0) | (buttons & 2 ? MK_RBUTTON : 0) | (buttons & 4 ? MK_MBUTTON : 0);
    if (x != was_x || y != was_y)
        PostMessageW(s_hwnd, WM_MOUSEMOVE, (held & 1 ? MK_LBUTTON : 0) | (held & 2 ? MK_RBUTTON : 0) | (held & 4 ? MK_MBUTTON : 0), at);
    was_x = x, was_y = y;
    if ((buttons ^ held) & 1)
        PostMessageW(s_hwnd, buttons & 1 ? WM_LBUTTONDOWN : WM_LBUTTONUP, keys, at);
    if ((buttons ^ held) & 2)
        PostMessageW(s_hwnd, buttons & 2 ? WM_RBUTTONDOWN : WM_RBUTTONUP, keys, at);
    if ((buttons ^ held) & 4)
        PostMessageW(s_hwnd, buttons & 4 ? WM_MBUTTONDOWN : WM_MBUTTONUP, keys, at);
    held = buttons;
    if (wheel) {
        POINT sp = {x, y};
        ClientToScreen(s_hwnd, &sp);
        PostMessageW(s_hwnd, WM_MOUSEWHEEL, MAKEWPARAM((WORD)keys, (WORD)(short)(wheel * WHEEL_DELTA)),
                     MAKELPARAM((WORD)(short)sp.x, (WORD)(short)sp.y));
    }
}

/* A test's key (a menu script's wkey / wtype, app_menu.c): the messages the system sends for a key of the player's
 * keyboard, WM_KEYDOWN and WM_KEYUP, posted to the program's own window and taken at the next pump as a player's are:
 * the pump's TranslateMessage makes the key's WM_CHAR, as for a real key (the typing gate, text_key, text_char, the
 * keyboard's pad). Never another window, never the system's input. Shift and Ctrl are not simulated (GetKeyState and
 * TranslateMessage read the real keyboard's state): letters come lower case, `ch` is not used. `code` a virtual key
 * (app_window_test_key_code). */
int app_window_test_key_code(const char *name)
{
    static const struct { const char *name; int vk; } keys[] = {
        {"left", VK_LEFT}, {"right", VK_RIGHT}, {"up", VK_UP}, {"down", VK_DOWN}, {"home", VK_HOME}, {"end", VK_END},
        {"bksp", VK_BACK}, {"del", VK_DELETE}, {"enter", VK_RETURN}, {"esc", VK_ESCAPE}, {"tab", VK_TAB},
        {"pgup", VK_PRIOR}, {"pgdn", VK_NEXT}, {"space", VK_SPACE}};
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++)
        if (!strcmp(name, keys[i].name))
            return keys[i].vk;
    const int c = name[0] && !name[1] ? (unsigned char)name[0] : 0;
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 'A';
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
        return c;
    if (c == ' ')
        return VK_SPACE;
    return c == '-' ? VK_OEM_MINUS : c == '.' ? VK_OEM_PERIOD : c == ',' ? VK_OEM_COMMA : 0;
}
void app_window_test_key(int code, int mods, int ch)
{
    (void)mods, (void)ch;
    if (!s_hwnd || !code)
        return;
    const UINT scan = MapVirtualKeyW((UINT)code, MAPVK_VK_TO_VSC);
    const int ext = code == VK_LEFT || code == VK_RIGHT || code == VK_UP || code == VK_DOWN || code == VK_HOME ||
                    code == VK_END || code == VK_DELETE || code == VK_PRIOR || code == VK_NEXT || code == VK_INSERT;
    const LPARAM down = (LPARAM)(1u | (scan & 0xFFu) << 16 | (ext ? 1u << 24 : 0u));
    const LPARAM up = down | (LPARAM)(1u << 30) | (LPARAM)(1u << 31);
    PostMessageW(s_hwnd, WM_KEYDOWN, (WPARAM)code, down);
    PostMessageW(s_hwnd, WM_KEYUP, (WPARAM)code, up);
}

/* ---- The driver's input (app_driver.h; handbook/driver.md): the messages a keyboard, a typing and a mouse give the
 * window, put straight into the queue the window's thread fills (window_queue), on the game's thread at the driver's
 * place in the frame, so the next pump (this frame's app_window_frame) takes them as it takes a player's: never the
 * system's input, never a message posted to another thread (that lands at an unknown frame), and with the window hidden
 * too. The modifiers are the driver's own keys (its Shift, Ctrl and Alt), never the PC's keyboard. ---- */
#define K(name, vk, scan, ext, sdlk, sdlscan) {vk, scan, ext},
static const struct { uint8_t vk, scan, ext; } s_drv_keys[] = {APP_DRIVER_KEYS};
#undef K
enum { DRV_KEYS = sizeof s_drv_keys / sizeof s_drv_keys[0] };
static uint8_t s_drv_down[DRV_KEYS];
static uint8_t drv_mods(void)
{
    return (uint8_t)((s_drv_down[APP_DRIVER_KEY_SHIFT] ? QMOD_SHIFT : 0) | (s_drv_down[APP_DRIVER_KEY_CTRL] ? QMOD_CTRL : 0) |
                     (s_drv_down[APP_DRIVER_KEY_ALT] ? QMOD_ALT : 0));
}
int app_window_driver_key(int key, int down)
{
    if (!s_hwnd || key < 0 || key >= DRV_KEYS)
        return -1;
    const int was = s_drv_down[key];
    s_drv_down[key] = (uint8_t)(down != 0);
    /* Alt held (or Alt itself, or F10): the system keys' messages, as Windows sends them (bit 29: Alt is down) */
    const int alt = s_drv_down[APP_DRIVER_KEY_ALT] != 0;
    const int sys = alt || key == APP_DRIVER_KEY_ALT || s_drv_keys[key].vk == 0x79;
    const UINT m = down ? (sys ? WM_SYSKEYDOWN : WM_KEYDOWN) : (sys ? WM_SYSKEYUP : WM_KEYUP);
    const LPARAM lp = (LPARAM)(1u | (unsigned)s_drv_keys[key].scan << 16 | (s_drv_keys[key].ext ? 1u << 24 : 0u) |
                               (alt ? 1u << 29 : 0u) | ((down && was) || !down ? 1u << 30 : 0u) | (!down ? 1u << 31 : 0u));
    window_queue_mods(m, s_drv_keys[key].vk, lp, NULL, 0, drv_mods());
    return 0;
}
int app_window_driver_text(const char *utf8, size_t n)
{
    if (!s_hwnd)
        return -1;
    wchar_t w[600];
    const int k = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, (int)n, w, 600);
    for (int i = 0; i < k; i++)   /* (a pair of surrogates as two WM_CHARs: text_char joins them, as Windows sends them) */
        window_queue_mods(WM_CHAR, (WPARAM)w[i], 1, NULL, 0, drv_mods());
    return k > 0 ? 0 : -1;
}
int app_window_driver_mouse(int has_x, float fx, int has_y, float fy, int has_buttons, unsigned buttons, int wheel, int leave)
{
    static int held, x = -1, y = -1;
    static float last_fx = 0.5f, last_fy = 0.5f;
    if (!s_hwnd)
        return -1;
    s_test_mouse = 1;   /* (the pointer reads the messages' place: the window is not in front) */
    const uint8_t mods = drv_mods();
    const WPARAM keys0 = (held & 1 ? MK_LBUTTON : 0) | (held & 2 ? MK_RBUTTON : 0) | (held & 4 ? MK_MBUTTON : 0);
    if (leave) {   /* off the window: its pointer is in no place of it (app_window_mouse) */
        x = y = -1;
        window_queue_mods(WM_MOUSEMOVE, keys0, MAKELPARAM((WORD)(short)-1, (WORD)(short)-1), NULL, 0, mods);
        return 0;
    }
    if (has_x)
        last_fx = fx;
    if (has_y)
        last_fy = fy;
    float app_picture_shape(void);
    const float W = (float)app_window_width, H = (float)app_window_height, shape = app_picture_shape();
    float pw = W, ph = H, x0 = 0, y0 = 0;
    if (H > 0 && W / H > shape)
        pw = H * shape, x0 = (W - pw) * 0.5f;
    else if (shape > 0)
        ph = W / shape, y0 = (H - ph) * 0.5f;
    int nx = (int)(x0 + last_fx * pw), ny = (int)(y0 + last_fy * ph);
    nx = nx >= (int)W ? (int)W - 1 : nx, ny = ny >= (int)H ? (int)H - 1 : ny;   /* (1.0: the last pixel, still in it) */
    const LPARAM at = MAKELPARAM((WORD)(short)nx, (WORD)(short)ny);
    if (nx != x || ny != y)
        window_queue_mods(WM_MOUSEMOVE, keys0, at, NULL, 0, mods);
    x = nx, y = ny;
    const int b = has_buttons ? (int)buttons : held;
    const WPARAM keys = (b & 1 ? MK_LBUTTON : 0) | (b & 2 ? MK_RBUTTON : 0) | (b & 4 ? MK_MBUTTON : 0);
    if ((b ^ held) & 1)
        window_queue_mods(b & 1 ? WM_LBUTTONDOWN : WM_LBUTTONUP, keys, at, NULL, 0, mods);
    if ((b ^ held) & 2)
        window_queue_mods(b & 2 ? WM_RBUTTONDOWN : WM_RBUTTONUP, keys, at, NULL, 0, mods);
    if ((b ^ held) & 4)
        window_queue_mods(b & 4 ? WM_MBUTTONDOWN : WM_MBUTTONUP, keys, at, NULL, 0, mods);
    held = b;
    if (wheel)   /* (handle_msg reads the turns only: the place stays the client's) */
        window_queue_mods(WM_MOUSEWHEEL, MAKEWPARAM((WORD)keys, (WORD)(short)(wheel * WHEEL_DELTA)), at, NULL, 0, mods);
    return 0;
}
int app_window_driver_focus(void)
{
    if (!s_hwnd)
        return -1;
    window_queue_mods(WM_SETFOCUS, 0, 0, NULL, 0, drv_mods());
    return 0;
}
int app_window_driver_close(void)
{
    if (!s_hwnd)
        return -1;
    window_queue_mods(WM_CLOSE, 0, 0, NULL, 0, drv_mods());
    return 0;
}

/* The refresh rate of the screen the window is on now (its monitor's current mode), 0 when not known */
/* (a test's APP_TEST_SCREEN_HZ=N: the screen said to run at N Hz, the window's rate otherwise unread; driver/SWITCHES.md) */
static double win_test_screen_hz(void)
{
    static int said;
    const int hz = app_start_test_screen_hz();
    if (hz > 0 && !said)
        said = 1, app_say("window: APP_TEST_SCREEN_HZ: the screen said to run at %d Hz (a test's)", hz);
    return hz;
}
double app_window_screen_hz(void)
{
    if (win_test_screen_hz() > 0)
        return win_test_screen_hz();
    if (!s_hwnd)
        return 0;
    MONITORINFOEXW mi;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(MonitorFromWindow(s_hwnd, MONITOR_DEFAULTTOPRIMARY), (MONITORINFO *)&mi))
        return 0;
    DEVMODEW dm;
    memset(&dm, 0, sizeof dm);
    dm.dmSize = sizeof dm;
    if (!EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) || dm.dmDisplayFrequency <= 1)
        return 0;
    static double said;
    if (said != (double)dm.dmDisplayFrequency) {
        said = (double)dm.dmDisplayFrequency;
        char name[64];
        WideCharToMultiByte(CP_UTF8, 0, mi.szDevice, -1, name, sizeof name, NULL, NULL);
        app_say("window: on %s at %lu Hz", name, (unsigned long)dm.dmDisplayFrequency);
    }
    return (double)dm.dmDisplayFrequency;
}

/* The window's messages, taken on the game's thread (the window's) once a frame and in the waits for Aurora
 * (gfx_config.pump). Windows counts a window as not answering ("Not responding", the picture faded white and the
 * offer to close it) when its thread has neither waited for input nor taken a message for 5 s; a PeekMessage that
 * finds the queue empty is no such wait (2026-11-15: hidden runs with no input, IsHungAppWindow true from ~5 s on and
 * for the rest of the run with the pump running every frame; the owner's visible window the same while the mouse
 * stood still, so a click went to Windows' ghost of it). The recomp's window gets messages all the time (its own
 * thread's loop every millisecond, its timers twice and four times a second: moderngekko frame.cpp, Dolphin's
 * PlatformWin32::MainLoop); here the window stays on the game's thread (everything the window procedure touches,
 * the menu's and the tuning panel's input, is that thread's, and the program has no other), so each pump first
 * waits for input with no time to wait: the wait Windows counts, and the window answers as long as the frames run. */
void app_window_pump(void)
{
    if (!s_hwnd)
        return;
    app_watch_pumped();   /* (the watchdog's clock: app_watch.c) */
    app_hang_pumped();    /* (the hang's: app_hang.c) */
    s_typing_w = (menu_text_active() || app_window_typing_early) && !menu_tune_open();
    /* this thread's own windows (the Inputs window; the program's window too with APP_WINDOW_THREAD=0) */
    MsgWaitForMultipleObjectsEx(0, NULL, 0, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    MSG m;
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    window_drain();   /* the program's window's messages, as they came (handle_msg) */
}

/* the menu's keys (none while the tuning panel takes the keyboard) */
uint32_t app_window_keys(void) { return keys_count() && !menu_tune_wants_keys() ? s_keys : 0; }
/* the lobby's attention (app_sound.c app_sound_attention; the launcher's Attention.Flash): the taskbar's button flashes
 * until the window is in front (FlashWindowEx, FLASHW_TRAY | FLASHW_TIMERNOFG). It never takes the focus or raises the
 * window; nothing while the window is in front, or when it is not shown (a hidden run's). 1 flashed */
int app_window_flash(void)
{
    if (!s_hwnd || !IsWindowVisible(s_hwnd) || GetForegroundWindow() == s_hwnd)
        return 0;
    FLASHWINFO f;
    memset(&f, 0, sizeof f);
    f.cbSize = sizeof f, f.hwnd = s_hwnd, f.dwFlags = FLASHW_TRAY | FLASHW_TIMERNOFG;
    FlashWindowEx(&f);
    return 1;
}
/* a key by its DirectInput code for the input module: while the window has the focus (DInputKeyboardMouse.cpp: the
 * keyboard counts only while the game's window has it), none while the tuning panel takes the keyboard */
int app_window_key(int dik)
{
    return dik >= 0 && dik < 256 && keys_count() && !menu_tune_wants_keys() ? s_dik[dik] : 0;
}

/* once a frame (app_frame): the window's messages, then the clock's pace (59.94 a second) unless the caller says the
 * frames are not paced; the clock with no window too (sound alone: the recomp's emulator keeps the console's speed by
 * its clock, CoreTiming::Throttle, and the sound follows the frames, nax/fifo.h) */
/* The clock's schedule starts again from now: the frames after a wait the program chose (app_main.c's start hold) are
 * not run back to back to make that time up, which would queue them at Aurora again. FIELD_PACED: the field ahead was
 * already paced (the start gate's loop: its last turn waited it out), so the next pace's deadline is that field's end, or
 * now if the wait ran past it: that pace does not wait, and the frame after it is due one field later (one pace a field) */
void app_window_pace_restart(int field_paced)
{
    clock_open();
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (field_paced) {
        const LONGLONG field = s_freq.QuadPart * 1001 / 60000;   /* (as app_window_frame's: 59.94 a second) */
        s_next.QuadPart = (now.QuadPart > s_next.QuadPart ? now.QuadPart : s_next.QuadPart) - field;
    } else
        s_next = now;
}

/* A test's drop of PATH (UTF-8) on the program's own window, as the shell would post it (a DROPFILES block,
 * WM_DROPFILES), taken by the window's handler at the next pump. Never another window. Without a window: given to
 * app_window_drop_to at once. */
void app_window_post_drop(const char *utf8)
{
    if (!s_hwnd) {
        if (app_window_drop_to)
            app_window_drop_to(utf8);
        return;
    }
    wchar_t w[MAX_PATH * 4];
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, MAX_PATH * 4);
    HGLOBAL g = n > 0 ? GlobalAlloc(GHND, sizeof(DROPFILES) + ((size_t)n + 1) * sizeof(wchar_t)) : NULL;
    DROPFILES *df = g ? (DROPFILES *)GlobalLock(g) : NULL;
    if (!df)
        return;
    df->pFiles = sizeof(DROPFILES), df->fWide = TRUE;
    memcpy((char *)df + sizeof(DROPFILES), w, (size_t)n * sizeof(wchar_t));   /* (and the list's second 0: GHND) */
    GlobalUnlock(g);
    app_say("window: test drop of %s", utf8);
    if (!PostMessageW(s_hwnd, WM_DROPFILES, (WPARAM)g, 0))
        GlobalFree(g);
}
/* APP_TEST_DROP=FRAME:PATH (tests): at that frame a drop of PATH on the program's own window (app_window_post_drop) */
static void test_drop(void)
{
    static int done, looked;
    static const char *t;   /* (read once: a test's switch) */
    if (!looked)
        t = getenv("APP_TEST_DROP"), looked = 1;
    if (done)
        return;
    const char *colon = t ? strchr(t, ':') : NULL;
    uint64_t app_frame_number(void);
    if (!colon || !s_hwnd || app_frame_number() < (uint64_t)strtoull(t, NULL, 10))
        return;
    done = 1;
    app_window_post_drop(colon + 1);
}
/* APP_TEST_WINDOW_MODAL=FRAME:MS (tests): at that frame the window's thread runs a loop of its own for MS ms (test_modal) */
static void test_modal_ask(void)
{
    static int done;
    const char *t = done ? NULL : getenv("APP_TEST_WINDOW_MODAL");
    const char *colon = t ? strchr(t, ':') : NULL;
    uint64_t app_frame_number(void);
    if (!colon || app_frame_number() < (uint64_t)strtoull(t, NULL, 10))
        return;
    done = 1;
    app_say("window: APP_TEST_WINDOW_MODAL: the window's thread in a loop of its own for %s ms", colon + 1);
    PostMessageW(s_hwnd, WM_APP_MODAL, (WPARAM)strtoul(colon + 1, NULL, 10), 0);
}
/* APP_TEST_WINDOW_CLOSE=FRAME (tests): at that frame the window's close, as the system sends it (Alt+F4, the title bar's
 * X: WM_CLOSE to the program's own window); the program ends at the frame's end after it is handled */
static void test_close_ask(void)
{
    static int done;
    const char *t = done ? NULL : getenv("APP_TEST_WINDOW_CLOSE");
    uint64_t app_frame_number(void);
    if (!t || app_frame_number() < (uint64_t)strtoull(t, NULL, 10))
        return;
    done = 1;
    app_say("window: APP_TEST_WINDOW_CLOSE: the window's close posted at frame %llu", (unsigned long long)app_frame_number());
    PostMessageW(s_hwnd, WM_CLOSE, 0, 0);
}
/* The program's own picture (B G R A, the top row first) into the window, before Aurora draws there (the first
 * start's disc screen, app_setup.c); stretched to the client area when its size differs. app_window_blits: 1 when the
 * window shows such a picture (and takes its keys, pointer and drops before Aurora's start) */
int app_window_blits(void) { return s_hwnd != NULL; }
void app_window_early_end(void) {}   /* (Linux gives its own input back to SDL here; Windows' window is one for both) */
void app_window_blit(const void *bgra, int w, int h)
{
    if (!s_hwnd)
        return;
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w, bi.bmiHeader.biHeight = -h, bi.bmiHeader.biPlanes = 1, bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    HDC dc = GetDC(s_hwnd);
    if (!dc)
        return;
    if (w == app_window_width && h == app_window_height)
        SetDIBitsToDevice(dc, 0, 0, (DWORD)w, (DWORD)h, 0, 0, 0, (UINT)h, bgra, &bi, DIB_RGB_COLORS);
    else
        StretchDIBits(dc, 0, 0, app_window_width, app_window_height, 0, 0, w, h, bgra, &bi, DIB_RGB_COLORS, SRCCOPY);
    ReleaseDC(s_hwnd, dc);
}

void app_window_frame(int paced)
{
    if (s_hwnd)
        test_drop(), test_toggle(), test_modal_ask(), test_close_ask(), app_window_pump();
    screenshot_frame();
    look_frame();
    text_frame();
    {
        /* APP_TEST_FRAME_HOLD=A-B:MS (a test): the program's frames A to B each wait MS ms here, at their end, so that
         * Aurora has the time to draw and shoot every picture between of the frame before (AURORA_REDRAW_SHOTS with
         * AURORA_REDRAW_SHOTS_ALL=1: a film of a transition, tools/film.sh). Nothing of the game's reads the clock. */
        static long a = -2, b, hold_ms;
        if (a == -2) {
            const char *e = getenv("APP_TEST_FRAME_HOLD");
            if (!e || sscanf(e, "%ld-%ld:%ld", &a, &b, &hold_ms) != 3 || hold_ms <= 0 || hold_ms > 5000)
                a = -1;
        }
        uint64_t app_frame_number(void);
        const long f = (long)app_frame_number();
        if (a >= 0 && f >= a && f <= b)
            Sleep((DWORD)hold_ms);
    }
    if (paced)
        return;
    clock_open();
    const LONGLONG field = s_freq.QuadPart * 1001 / 60000;   /* 59.94 a second */
    s_next.QuadPart += field;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (now.QuadPart - s_next.QuadPart > 4 * field)   /* far behind (a stall): start again from now */
        s_next = now;
    const LONGLONG wait_from = now.QuadPart;
    /* the timer to within its margin of the field (0.6 ms: app_pace.h says why), then the clock itself */
    app_pace_open(&s_pace);
    const LONGLONG left_us = (s_next.QuadPart - now.QuadPart) * 1000000 / s_freq.QuadPart;
    const LONGLONG ask_us = left_us - s_pace.margin_us;
    if (s_timer && ask_us > 500) {   /* (as before: the timer only for a wait past the margin by more than 0.5 ms) */
        LARGE_INTEGER due;
        due.QuadPart = -ask_us * 10;   /* relative, in 100 ns */
        if (SetWaitableTimer(s_timer, &due, 0, NULL, NULL, FALSE) && WaitForSingleObject(s_timer, 100) == WAIT_OBJECT_0) {
            QueryPerformanceCounter(&now);
            app_pace_woke(&s_pace, (double)(now.QuadPart - wait_from) * 1e6 / (double)s_freq.QuadPart - (double)ask_us);
        }
        QueryPerformanceCounter(&now);
    }
    const LONGLONG spin_from = now.QuadPart;
    while (now.QuadPart < s_next.QuadPart) {
        Sleep(0);
        QueryPerformanceCounter(&now);
    }
    app_pace_ended(&s_pace, (double)(now.QuadPart - spin_from) * 1e6 / (double)s_freq.QuadPart,
                   (double)(now.QuadPart - s_next.QuadPart) * 1e6 / (double)s_freq.QuadPart);
    /* APP_PACE_JITTER_MS=N (a test): each frame up to N ms late, at random, on the same schedule (the next one catches
     * up): uneven ticks as a frame loop paced by something else gets them, for the pictures between */
    static int jitter = -1;
    static uint32_t seed = 12345u;
    if (jitter < 0) {
        const char *e = getenv("APP_PACE_JITTER_MS");
        jitter = e ? atoi(e) : 0;
    }
    if (jitter > 0) {
        seed = seed * 1664525u + 1013904223u;
        Sleep((DWORD)((seed >> 8) % (uint32_t)(jitter + 1)));
        QueryPerformanceCounter(&now);
    }
    s_pace_waited += now.QuadPart - wait_from;
}

/* The time the game's thread has waited in the clock's pace (above) since the program's start, in nanoseconds: the
 * recomp's count of its emulator's throttle sleeps (port/moderngekko replay_host.cpp GameThreadClocks), for the
 * core's Host::ThreadClocks (app_core.cpp). The replay scrubber takes it out of a frame's own work
 * (port/core/src/scrub_budget.cpp): without it the wait for the next field counted as work, no frame had room for
 * its steps ahead, and a replay buffered a step a frame. Read on the game's thread, which is the one that waits. */
uint64_t app_window_pace_waited_ns(void)
{
    return s_freq.QuadPart ? (uint64_t)((double)s_pace_waited * 1e9 / (double)s_freq.QuadPart) : 0;
}

#endif
