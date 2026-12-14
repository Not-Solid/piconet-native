/* app_window_sdl.c: the program's own window on Linux (--show), app_window.c's other half (that file keeps the
 * screenshot key's shared part and the Windows window).
 *
 *   --show   a borderless window over the whole primary monitor (_NET_WM_STATE_FULLSCREEN, no decorations), or a normal
 *            window (Options' Display mode Windowed, Alt+Enter: "Display mode" below); Aurora
 *            presents straight into it (AuroraPresentConfig.window: its X window, aurora_present.cpp host_window_size
 *            and BackendBinding.cpp's embedded Xlib surface, as the recomp's Dolphin window was on Linux). Closing it
 *            ends the program. RECOMP_NO_SHOW=1: no window at all (hidden and headless runs are as they were).
 *
 * The design, and why (handbook/app.md "Input and the adapter", "Threads"):
 * - SDL is aurora-present's (one SDL, linked into aurora-present.so). Its video thread is Aurora's (the thread that
 *   started SDL's video), and that thread takes SDL's events at each present (Aurora's window.cpp poll_events). SDL
 *   wants every video call on that thread; a second thread pumping X's events would race the first.
 * - So the window itself is made here with Xlib (the X window must exist before Aurora's start, which takes it), on
 *   the program's own X connection, as the recomp's Dolphin made its own X window and handed it to Aurora. Once
 *   Aurora's SDL is up, the window is given to SDL as an external window (SDL_PROP_WINDOW_CREATE_X11_WINDOW_NUMBER),
 *   on SDL's thread (SDL_RunOnMainThread): from then on SDL reads its keys, typed text (XIM), pointer and focus and
 *   sets its cursor, as for any SDL window; X11 and XWayland. The window manager's close (WM_DELETE_WINDOW) comes to
 *   the window's maker, this program's own X connection, read on the game's thread (own_events). Aurora's present
 *   into a host window is X11 only (BackendBinding.cpp: a Wayland surface takes no host window), so SDL's video
 *   driver is x11 here (SDL_VIDEO_DRIVER left as the player set it, said in the log): a Wayland desktop runs it
 *   through XWayland.
 * - Every SDL call of the window's runs on SDL's thread through SDL_RunOnMainThread, none waited for (the cursor, the
 *   text input's start and stop and its place, the clipboard). The window's events come to the game's thread through
 *   an event watch (SDL_AddEventWatch: called where SDL queues the event, on Aurora's thread) into a queue of their
 *   own, taken once a frame by app_window_pump; Aurora's own poll keeps taking SDL's queue as before.
 * - The game's thread then handles them as app_window.c's window_proc does the window's messages: the menu's keys
 *   (Up/Down or W/S, Enter/Space, Esc/Backspace, ...), the keyboard's pad by DirectInput code (app_input_key: the
 *   game's GCPadNew.ini mapping, app_input_map.c), typing into the menu's fields (menu_text_*: SDL's TEXT_INPUT and
 *   TEXT_EDITING, an IME's composition shown in the field and its lists placed at the caret), the replay bar's keys
 *   (app_replays_key, Windows' key codes), F1's tuning panel, F12's screenshot, Ctrl+V's emblem paste, the pointer
 *   (app_window_mouse), the cursor's look and its rest hide (app_core_pointer_rest), focus loss and the close.
 * - The clipboard: Ctrl+V asks SDL's thread for the text (or, outside a field, the PNG) first; the key reaches the
 *   field (or the emblem import) once it is there, within a second, so the game's thread never waits on Aurora's.
 *
 * Pace: as app_window.c's Windows half: the clock's 59.94 a second when neither sound nor the caller paces.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#if !defined(_WIN32)
#include "app_report.h"
#include "app_pace.h"
#include <dlfcn.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <SDL3/SDL.h>

#include "app_core.h"
#include "app_cursor.h"
#include "app_driver.h"
#include "app_driver_keys.h"
#include "app_hang.h"
#include "app_input.h"
#include "app_input_touch.h"
#include "entry_cpu.h"
#include "menu.h"
#include "menu_emblem_import.h"
#include "menu_tune.h"
#include "menu_ui.h"
#include "sim_os.h"

void app_say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
uint64_t app_frame_number(void);
float app_picture_shape(void);
uint32_t menu_gx_efb_width(void);    /* menu_gx.c */
uint32_t menu_gx_efb_height(void);
void app_replays_key(unsigned vk, int repeat);   /* app_replays.c: a replay that plays takes the viewer's keys */
extern const char *app_sound_library;            /* the library that carries SDL3 (app_main.c, from --aurora) */
extern int app_window_closed;
extern int app_window_width, app_window_height;
/* app_window.c's shared part */
void app_window_linux_shown(void);
void app_window_linux_screenshot(const char *why);
void app_window_linux_screenshot_frame(void);

void app_window_thread_place(int place) { (void)place; }   /* (Windows' priorities and MMCSS: app_window.c) */
const char *app_window_title;   /* --title (the launcher's RecompLaunch Common): the window's name */

static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
static uint32_t now_ms(void) { return (uint32_t)(uint64_t)(now_s() * 1000.0); }

/* ---- the X window (Xlib, looked up in libX11.so.6: the program links no X library; aurora-present.so carries
 * libX11 anyway) ---- */
typedef struct _XDisplay XDisplay;
typedef unsigned long XWin, XAtom;
static struct {
    XDisplay *(*OpenDisplay)(const char *);
    int (*DefaultScreen)(XDisplay *);
    XWin (*RootWindow)(XDisplay *, int);
    int (*DisplayWidth)(XDisplay *, int);
    int (*DisplayHeight)(XDisplay *, int);
    unsigned long (*BlackPixel)(XDisplay *, int);
    XWin (*CreateSimpleWindow)(XDisplay *, XWin, int, int, unsigned, unsigned, unsigned, unsigned long, unsigned long);
    int (*StoreName)(XDisplay *, XWin, const char *);
    XAtom (*InternAtom)(XDisplay *, const char *, int);
    int (*ChangeProperty)(XDisplay *, XWin, XAtom, XAtom, int, int, const unsigned char *, int);
    int (*SetWMProtocols)(XDisplay *, XWin, XAtom *, int);
    int (*MapWindow)(XDisplay *, XWin);
    int (*Sync)(XDisplay *, int);
    int (*Pending)(XDisplay *);
    int (*NextEvent)(XDisplay *, void *);
    int (*SendEvent)(XDisplay *, XWin, int, long, void *);
    int (*MoveResizeWindow)(XDisplay *, XWin, int, int, unsigned, unsigned);
    int (*TranslateCoordinates)(XDisplay *, XWin, XWin, int, int, int *, int *, XWin *);
    int (*GetGeometry)(XDisplay *, XWin, XWin *, int *, int *, unsigned *, unsigned *, unsigned *, unsigned *);
    int (*ConnectionNumber)(XDisplay *);
} X;
/* XClientMessageEvent's layout (Xlib.h, LP64), inside XEvent's 24 longs */
typedef struct {
    int type;
    unsigned long serial;
    int send_event;
    XDisplay *display;
    XWin window;
    XAtom message_type;
    int format;
    long l[5];
} XClientMessage;
#define X_CLIENT_MESSAGE 33
/* XRRGetMonitors (libXrandr.so.2, optional): the primary monitor's place */
typedef struct {
    XAtom name;
    int primary, automatic, noutput, x, y, width, height, mwidth, mheight;
    unsigned long *outputs;
} XRRMonitor;
#define X_ATOM 4          /* XA_ATOM */
#define X_CARDINAL 6      /* XA_CARDINAL */
#define X_STRING 31       /* XA_STRING */
#define X_PROP_REPLACE 0  /* PropModeReplace */

static XDisplay *s_dpy;
static XWin s_xwin;
static XAtom s_wm_delete;

/* ---- before SDL takes the window (the first start's disc screen, app_setup.c): the program's own picture and input on
 * its own X connection (handbook/app.md "The first start"). The picture by XPutImage; keys (XLookupString), the pointer,
 * the focus read here; a paste is the CLIPBOARD selection asked of its owner (UTF8_STRING); the input selection is given
 * back (app_window_early_end, at the latest when SDL is given the window) before SDL selects its own, as X lets only one
 * client select ButtonPress. Drops (XDND) are read here always: the source's messages go to the window's maker, this
 * connection, not SDL's (XSendEvent with no event mask), so SDL never sees them for this window. ---- */
typedef struct {   /* XImage's layout (Xlib.h, LP64) */
    int width, height, xoffset, format;
    char *data;
    int byte_order, bitmap_unit, bitmap_bit_order, bitmap_pad, depth, bytes_per_line, bits_per_pixel;
    unsigned long red_mask, green_mask, blue_mask;
    void *obdata;
    void *f[6];
} XImg;
static struct {
    int (*SelectInput)(XDisplay *, XWin, long);
    void *(*CreateGC)(XDisplay *, XWin, unsigned long, void *);
    int (*FreeGC)(XDisplay *, void *);
    int (*InitImage)(XImg *);
    int (*PutImage)(XDisplay *, XWin, void *, XImg *, int, int, int, int, unsigned, unsigned);
    int (*Flush)(XDisplay *);
    int (*DefaultDepth)(XDisplay *, int);
    int (*LookupString)(void *, char *, int, unsigned long *, void *);
    unsigned long (*LookupKeysym)(void *, int);
    int (*GetInputFocus)(XDisplay *, XWin *, int *);
    int (*ConvertSelection)(XDisplay *, XAtom, XAtom, XAtom, XWin, unsigned long);
    int (*GetWindowProperty)(XDisplay *, XWin, XAtom, long, long, int, XAtom, XAtom *, int *, unsigned long *,
                             unsigned long *, unsigned char **);
    int (*Free)(void *);
} XE;
static int s_xe_ok;          /* XE bound */
static int s_early;          /* the program's own picture and input are on (until app_window_early_end) */
static int s_early_done;     /* given back: never again this run */
static int s_expose;         /* the server lost the picture: the next blit is drawn whatever it holds */
static void *s_gc;
static uint32_t *s_last_pic; /* the picture last put (a blit of the same bytes is skipped) */
static size_t s_last_n;
static struct {
    XAtom clipboard, utf8, clip_prop, aware, enter, position, status, leave, drop, finished, selection, copy, uri_list, dnd_prop;
    XWin source;             /* the drag's source while one is over the window */
    int version, over;
} XD;
static void early_event(long *ev);   /* (below, with the input state) */
void app_window_early_end(void);

static int window_log(void);
static void place_save(const char *why);   /* (Display mode, below) */
/* The program's own X connection's events, on the game's thread: what X sends to a window's maker, which is this
 * connection, not SDL's: the window manager's WM_DELETE_WINDOW (the close button, Alt+F4) and XDND's messages
 * (ClientMessages with no event mask), the selections asked here (SelectionNotify), and before SDL takes the window
 * the input selected for the disc screen (early_event) */
static void own_events(void)
{
    while (X.Pending(s_dpy) > 0) {
        long ev[24];
        X.NextEvent(s_dpy, ev);
        const XClientMessage *m = (const XClientMessage *)ev;
        if (window_log())
            app_say("window: frame %llu: X event %d on the program's own connection", (unsigned long long)app_frame_number(), m->type);
        early_event(ev);
        if (m->type == X_CLIENT_MESSAGE && m->format == 32 && (XAtom)m->l[0] == s_wm_delete && !app_window_closed) {
            place_save("the close");
            app_say("window: frame %llu: closed (the window manager's WM_DELETE_WINDOW)", (unsigned long long)app_frame_number());
            app_window_closed = 1;   /* the program ends at the frame's end (app_frame), the drawing stopped first */
        }
    }
}

/* ---- The end asked by a signal: SIGTERM (a logout, a shutdown, `kill`), SIGINT (Ctrl+C in a terminal), SIGHUP (the
 * terminal or the session gone) end the program as its window's close does: the frame's end, the sound faded, the
 * drawing stopped, the handlers run, exit 0. Until 2026-11-21 SDL's own handlers took SIGTERM and SIGINT (Aurora's SDL
 * is the program's): they became SDL's quit, Aurora stopped drawing ("Aurora's window was closed") and the game ran on
 * with no picture until a SIGKILL. So SDL installs none (SDL_NO_SIGNAL_HANDLERS, set before Aurora starts SDL) and the
 * handler here only notes the signal: the game's thread closes at its next take of the window's messages, a hidden
 * run's too; the same signal again ends the process at once. A signal ignored at the start stays ignored (nohup's SIGHUP, a background job's SIGINT). The hang's
 * clock is told as for a close (app_hang.c: a stuck program still ends) */
#include <signal.h>
static volatile sig_atomic_t s_signal;
static void on_end_signal(int sig)
{
    if (!s_signal)
        s_signal = sig;
    app_hang_close_asked();   /* (a clock read and one atomic store: both safe in a handler) */
}
void app_window_signals(void)
{
    static const int sigs[] = {SIGTERM, SIGINT, SIGHUP};
    setenv("SDL_NO_SIGNAL_HANDLERS", "1", 1);
    for (size_t i = 0; i < sizeof sigs / sizeof sigs[0]; i++) {
        struct sigaction was, mine;
        if (sigaction(sigs[i], NULL, &was) != 0 || (!(was.sa_flags & SA_SIGINFO) && was.sa_handler == SIG_IGN))
            continue;
        memset(&mine, 0, sizeof mine);
        mine.sa_handler = on_end_signal;
        sigemptyset(&mine.sa_mask);
        mine.sa_flags = SA_RESTART | SA_RESETHAND;   /* (no read or wait of the program's fails with EINTR for it; the
                                                       * same signal a second time is the system's own end, at once: a
                                                       * start with no frame loop, or a program that does not come to
                                                       * its frame's end) */
        sigaction(sigs[i], &mine, NULL);
    }
}
/* on the game's thread, at each take of the window's messages (a window or none) */
static void signal_close(void)
{
    const int sig = s_signal;
    if (!sig || app_window_closed)
        return;
    if (s_xwin)
        place_save("the close");
    app_say("window: frame %llu: closed (%s: the program ends as at its window's close)", (unsigned long long)app_frame_number(),
            sig == SIGTERM ? "SIGTERM" : sig == SIGINT ? "SIGINT" : "SIGHUP");
    app_window_closed = 1;
}

/* ---- Display mode (Options > DISPLAY, Alt+Enter), as app_window.c's Windows half: Borderless (the window manager's
 * full screen, _NET_WM_STATE_FULLSCREEN, no decorations: the default) or Windowed (decorated, moved and resized by the
 * window manager) at its kept place, else 2/3 of the primary monitor centred. Here the place kept is the client area's
 * (the window manager's frame is its own), on the primary monitor only (Linux has no Monitor row). The switch on a
 * mapped window: _NET_WM_STATE's change asked of the window manager (EWMH: a ClientMessage to the root), the Motif
 * decorations hint changed, the window moved and resized; Aurora follows its size (XGetGeometry at its next frame). The
 * place is written at the switch to Borderless and at the close (not at each move: X tells this connection no
 * moves). ---- */
static int s_windowed, s_scr;
#define MODES_MOST 48
static int s_modes[MODES_MOST][2];   /* Options' Resolution: the screen's display modes (modes_take) */
static atomic_int s_nmodes;
static int s_place[4], s_place_kept, s_place_saved[4];
static unsigned s_size_serial;
int app_window_windowed(void) { return s_windowed; }
unsigned app_window_size_serial(void) { return s_size_serial; }
void app_display_mode_toggle(const char *why);   /* app_menu.c */
static void primary_monitor(int screen, int *x, int *y, int *w, int *h);
static void decorations(int on)
{
    const long motif[5] = {2 /* MWM_HINTS_DECORATIONS */, 0, on ? 1 : 0, 0, 0};
    const XAtom motif_atom = X.InternAtom(s_dpy, "_MOTIF_WM_HINTS", 0);
    X.ChangeProperty(s_dpy, s_xwin, motif_atom, motif_atom, 32, X_PROP_REPLACE, (const unsigned char *)motif, 5);
}
/* the client area's place on the screen now */
static int client_place(int out[4])
{
    XWin root = 0, child = 0;
    int x = 0, y = 0;
    unsigned w = 0, h = 0, border = 0, depth = 0;
    if (!X.GetGeometry(s_dpy, s_xwin, &root, &x, &y, &w, &h, &border, &depth) || !w || !h ||
        !X.TranslateCoordinates(s_dpy, s_xwin, root, 0, 0, &x, &y, &child))
        return 0;
    out[0] = x, out[1] = y, out[2] = (int)w, out[3] = (int)h;
    return 1;
}
static void place_save(const char *why)
{
    if (!s_windowed || !s_xwin || !client_place(s_place))
        return;
    s_place_kept = 1;
    if (!memcmp(s_place, s_place_saved, sizeof s_place))
        return;
    memcpy(s_place_saved, s_place, sizeof s_place);
    const int ok = app_settings_put_window(s_place[0], s_place[1], s_place[2], s_place[3], 0, 0) == 0;
    app_say("window: Windowed's place %dx%d at %d,%d (%s)%s", s_place[2], s_place[3], s_place[0], s_place[1], why,
            ok ? "" : " (not written: no settings)");
}
/* Windowed's place: the kept one when most of it is on the primary monitor, else 2/3 of it centred */
static void windowed_place(int out[4])
{
    int x, y, w, h;
    primary_monitor(s_scr, &x, &y, &w, &h);
    const int cx = s_place[0] + s_place[2] / 2, cy = s_place[1] + s_place[3] / 2;
    if (s_place_kept && s_place[2] >= 320 && s_place[3] >= 200 && cx >= x && cx < x + w && cy >= y && cy < y + h) {
        memcpy(out, s_place, sizeof s_place);
        return;
    }
    out[2] = w * 2 / 3, out[3] = h * 2 / 3, out[0] = x + (w - out[2]) / 2, out[1] = y + (h - out[3]) / 2;
}
int app_window_set_mode(int windowed)
{
    windowed = windowed != 0;
    if (!s_xwin || windowed == s_windowed)
        return 0;
    if (!windowed)
        place_save("the switch to Borderless");
    int r[4];
    if (windowed)
        windowed_place(r);
    else
        primary_monitor(s_scr, &r[0], &r[1], &r[2], &r[3]);
    long ev[24];
    memset(ev, 0, sizeof ev);
    XClientMessage *m = (XClientMessage *)ev;
    m->type = X_CLIENT_MESSAGE, m->window = s_xwin, m->format = 32;
    m->message_type = X.InternAtom(s_dpy, "_NET_WM_STATE", 0);
    m->l[0] = windowed ? 0 /* _NET_WM_STATE_REMOVE */ : 1 /* _NET_WM_STATE_ADD */;
    m->l[1] = (long)X.InternAtom(s_dpy, "_NET_WM_STATE_FULLSCREEN", 0), m->l[3] = 1 /* a normal program asks */;
    decorations(windowed);
    X.SendEvent(s_dpy, X.RootWindow(s_dpy, s_scr), 0, (1L << 20) | (1L << 19) /* SubstructureRedirect | SubstructureNotify */, ev);
    X.MoveResizeWindow(s_dpy, s_xwin, r[0], r[1], (unsigned)r[2], (unsigned)r[3]);
    X.Sync(s_dpy, 0);
    s_windowed = windowed;
    app_say("window: Display mode %s: %dx%d at %d,%d asked of the window manager", windowed ? "Windowed" : "Borderless", r[2],
            r[3], r[0], r[1]);
    return 1;
}
/* Options' Resolution (app_menu.c, app_window.c's twin): the screen's display modes, largest first; with `windowed` only the
 * sizes under the primary monitor's (the window manager's frame is its own: a client of the screen's whole height has no room
 * for it). None known yet (SDL not given the window): the monitor's own size alone. Returns how many (0: no window) */
int app_window_modes(int (*out)[2], int max, int windowed)
{
    if (!s_xwin || max < 1)
        return 0;
    int x, y, w, h, n = 0;
    primary_monitor(s_scr, &x, &y, &w, &h);
    const int known = atomic_load(&s_nmodes);
    for (int i = 0; i < known && n < max; i++)
        if (s_modes[i][0] <= w && s_modes[i][1] <= h && (!windowed || (s_modes[i][0] < w && s_modes[i][1] < h)))
            out[n][0] = s_modes[i][0], out[n][1] = s_modes[i][1], n++;
    if (n == 0 && !windowed)
        out[0][0] = w, out[0][1] = h, n = 1;
    return n;
}
/* Windowed's client area set to w x h (Options' Resolution), centred where it was and kept on the primary monitor; kept in
 * settings.json. 1 changed; 0 not Windowed (Borderless is the screen's size) */
int app_window_set_client_size(int w, int h)
{
    int now[4];
    if (!s_xwin || !s_windowed || w <= 0 || h <= 0 || !client_place(now))
        return 0;
    int mx, my, mw, mh;
    primary_monitor(s_scr, &mx, &my, &mw, &mh);
    int x = now[0] + now[2] / 2 - w / 2, y = now[1] + now[3] / 2 - h / 2;
    x = x + w > mx + mw ? mx + mw - w : x, y = y + h > my + mh ? my + mh - h : y;
    x = x < mx ? mx : x, y = y < my ? my : y;
    X.MoveResizeWindow(s_dpy, s_xwin, x, y, (unsigned)w, (unsigned)h);
    X.Sync(s_dpy, 0);
    s_place[0] = x, s_place[1] = y, s_place[2] = w, s_place[3] = h, s_place_kept = 1;
    memcpy(s_place_saved, s_place, sizeof s_place);
    const int ok = app_settings_put_window(x, y, w, h, 0, 0) == 0;
    app_say("window: Resolution: Windowed's client area %dx%d at %d,%d asked of the window manager%s", w, h, x, y,
            ok ? "" : " (not written: no settings)");
    return 1;
}
static void test_toggle(void)
{
    static const char *next;
    static int read;
    if (!read) {
        read = 1;
        next = getenv("APP_TEST_WINDOW_TOGGLE");
    }
    if (!next || !*next || app_frame_number() < (uint64_t)strtoull(next, NULL, 10))
        return;
    const char *comma = strchr(next, ',');
    next = comma ? comma + 1 : NULL;
    app_display_mode_toggle("APP_TEST_WINDOW_TOGGLE");
}

/* the primary monitor (XRandR's primary, else the first; else the whole screen) */
static void primary_monitor(int screen, int *x, int *y, int *w, int *h)
{
    *x = 0, *y = 0, *w = X.DisplayWidth(s_dpy, screen), *h = X.DisplayHeight(s_dpy, screen);
    void *rr = dlopen("libXrandr.so.2", RTLD_NOW | RTLD_LOCAL);
    XRRMonitor *(*get)(XDisplay *, XWin, int, int *) = rr ? (XRRMonitor * (*)(XDisplay *, XWin, int, int *)) dlsym(rr, "XRRGetMonitors") : NULL;
    void (*release)(XRRMonitor *) = rr ? (void (*)(XRRMonitor *))dlsym(rr, "XRRFreeMonitors") : NULL;
    int n = 0;
    XRRMonitor *m = get && release ? get(s_dpy, X.RootWindow(s_dpy, screen), 1, &n) : NULL;
    if (m && n > 0) {
        int k = 0;
        for (int i = 0; i < n; i++)
            if (m[i].primary)
                k = i;
        if (m[k].width > 0 && m[k].height > 0)
            *x = m[k].x, *y = m[k].y, *w = m[k].width, *h = m[k].height;
    }
    if (m)
        release(m);
}

/* ---- SDL (aurora-present's), its functions looked up once Aurora has loaded it ---- */
static struct {
    SDL_InitFlags (*WasInit)(SDL_InitFlags);
    bool (*IsMainThread)(void);
    bool (*RunOnMainThread)(SDL_MainThreadCallback, void *, bool);
    bool (*AddEventWatch)(SDL_EventFilter, void *);
    SDL_PropertiesID (*CreateProperties)(void);
    bool (*SetNumberProperty)(SDL_PropertiesID, const char *, Sint64);
    void (*DestroyProperties)(SDL_PropertiesID);
    SDL_Window *(*CreateWindowWithProperties)(SDL_PropertiesID);
    SDL_WindowID (*GetWindowID)(SDL_Window *);
    bool (*StartTextInput)(SDL_Window *);
    bool (*StopTextInput)(SDL_Window *);
    bool (*SetTextInputArea)(SDL_Window *, const SDL_Rect *, int);
    SDL_Surface *(*CreateSurfaceFrom)(int, int, SDL_PixelFormat, void *, int);
    void (*DestroySurface)(SDL_Surface *);
    SDL_Cursor *(*CreateColorCursor)(SDL_Surface *, int, int);
    bool (*SetCursor)(SDL_Cursor *);
    bool (*ShowCursor)(void);
    bool (*HideCursor)(void);
    char *(*GetClipboardText)(void);
    bool (*SetClipboardText)(const char *);
    bool (*HasClipboardData)(const char *);
    void *(*GetClipboardData)(const char *, size_t *);
    void (*free)(void *);
    SDL_DisplayID (*GetDisplayForWindow)(SDL_Window *);
    const SDL_DisplayMode *(*GetCurrentDisplayMode)(SDL_DisplayID);
    SDL_DisplayMode **(*GetFullscreenDisplayModes)(SDL_DisplayID, int *);
    const char *(*GetDisplayName)(SDL_DisplayID);
    float (*GetWindowDisplayScale)(SDL_Window *);
    bool (*PushEvent)(SDL_Event *);
    const char *(*GetError)(void);
    const char *(*GetCurrentVideoDriver)(void);
    bool (*FlashWindow)(SDL_Window *, SDL_FlashOperation);
} S;
static int s_sdl_bound;   /* 1 bound, -1 cannot be */

static int sdl_bind(void)
{
    if (s_sdl_bound)
        return s_sdl_bound;
    void *lib = app_sound_library ? dlopen(app_sound_library, RTLD_NOW | RTLD_LOCAL | RTLD_NOLOAD) : NULL;
    if (!lib)
        return 0;   /* (Aurora not loaded yet: asked again at the next frame) */
#define BIND(field, name) \
    if (!(*(void **)&S.field = dlsym(lib, name))) return app_say("window: SDL has no %s: the window takes no input", name), s_sdl_bound = -1
    BIND(WasInit, "SDL_WasInit");
    BIND(IsMainThread, "SDL_IsMainThread");
    BIND(RunOnMainThread, "SDL_RunOnMainThread");
    BIND(AddEventWatch, "SDL_AddEventWatch");
    BIND(CreateProperties, "SDL_CreateProperties");
    BIND(SetNumberProperty, "SDL_SetNumberProperty");
    BIND(DestroyProperties, "SDL_DestroyProperties");
    BIND(CreateWindowWithProperties, "SDL_CreateWindowWithProperties");
    BIND(GetWindowID, "SDL_GetWindowID");
    BIND(StartTextInput, "SDL_StartTextInput");
    BIND(StopTextInput, "SDL_StopTextInput");
    BIND(SetTextInputArea, "SDL_SetTextInputArea");
    BIND(CreateSurfaceFrom, "SDL_CreateSurfaceFrom");
    BIND(DestroySurface, "SDL_DestroySurface");
    BIND(CreateColorCursor, "SDL_CreateColorCursor");
    BIND(SetCursor, "SDL_SetCursor");
    BIND(ShowCursor, "SDL_ShowCursor");
    BIND(HideCursor, "SDL_HideCursor");
    BIND(GetClipboardText, "SDL_GetClipboardText");
    BIND(FlashWindow, "SDL_FlashWindow");
    BIND(SetClipboardText, "SDL_SetClipboardText");
    BIND(HasClipboardData, "SDL_HasClipboardData");
    BIND(GetClipboardData, "SDL_GetClipboardData");
    BIND(free, "SDL_free");
    BIND(GetDisplayForWindow, "SDL_GetDisplayForWindow");
    BIND(GetCurrentDisplayMode, "SDL_GetCurrentDisplayMode");
    BIND(GetFullscreenDisplayModes, "SDL_GetFullscreenDisplayModes");
    BIND(GetDisplayName, "SDL_GetDisplayName");
    BIND(GetWindowDisplayScale, "SDL_GetWindowDisplayScale");
    BIND(PushEvent, "SDL_PushEvent");
    BIND(GetError, "SDL_GetError");
    BIND(GetCurrentVideoDriver, "SDL_GetCurrentVideoDriver");
#undef BIND
    return s_sdl_bound = 1;
}

/* ---- the window's events, from SDL's thread to the game's ---- */
typedef struct {
    SDL_Event e;
    char text[256];   /* TEXT_INPUT, TEXT_EDITING, DROP_FILE: the event's string, copied (SDL frees its own) */
} queued_event;
#define QUEUE_SIZE 1024
static queued_event s_queue[QUEUE_SIZE];
static unsigned s_q_head, s_q_tail, s_q_dropped;   /* under s_q_lock */
static pthread_mutex_t s_q_lock = PTHREAD_MUTEX_INITIALIZER;

static _Atomic(SDL_Window *) s_win;      /* the window as SDL's (NULL until given) */
static _Atomic SDL_WindowID s_win_id;
static atomic_int s_attach;              /* 0 not asked, 1 asked of SDL's thread, 2 done, -1 failed */
static char s_attach_error[256];
static _Atomic double s_screen_hz;       /* the window's display's refresh rate (SDL's thread), 0 not known */
static _Atomic float s_display_scale;    /* its content scale (1 at 96 DPI) */
static char s_display_name[128];

/* SDL's thread: the event watch. Only the window's own events; their strings copied. Never blocks long. */
static bool SDLCALL event_watch(void *user, SDL_Event *e)
{
    (void)user;
    const SDL_WindowID id = atomic_load_explicit(&s_win_id, memory_order_relaxed);
    if (!id)
        return true;
    SDL_WindowID of = 0;
    const char *text = NULL;
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: of = e->key.windowID; break;
    case SDL_EVENT_TEXT_INPUT: of = e->text.windowID, text = e->text.text; break;
    case SDL_EVENT_TEXT_EDITING: of = e->edit.windowID, text = e->edit.text; break;
    case SDL_EVENT_MOUSE_MOTION: of = e->motion.windowID; break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: of = e->button.windowID; break;
    case SDL_EVENT_MOUSE_WHEEL: of = e->wheel.windowID; break;
    case SDL_EVENT_FINGER_DOWN: case SDL_EVENT_FINGER_MOTION: case SDL_EVENT_FINGER_UP: of = e->tfinger.windowID; break;
    case SDL_EVENT_DROP_FILE: of = e->drop.windowID, text = e->drop.data; break;
    case SDL_EVENT_DID_ENTER_BACKGROUND: case SDL_EVENT_WILL_ENTER_FOREGROUND: of = id; break;   /* (the app's: no window) */
    default:
        if (e->type >= SDL_EVENT_WINDOW_FIRST && e->type <= SDL_EVENT_WINDOW_LAST)
            of = e->window.windowID;
        break;
    }
    if (of != id)
        return true;
    if (e->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
        app_hang_close_asked();   /* (SDL's close, if one comes here: its clock, app_hang.c) */
    pthread_mutex_lock(&s_q_lock);
    if (s_q_head - s_q_tail < QUEUE_SIZE) {
        queued_event *q = &s_queue[s_q_head % QUEUE_SIZE];
        q->e = *e;
        q->text[0] = 0;
        if (text)
            snprintf(q->text, sizeof q->text, "%s", text);
        s_q_head++;
    } else
        s_q_dropped++;
    pthread_mutex_unlock(&s_q_lock);
    if (e->type == SDL_EVENT_WINDOW_DISPLAY_CHANGED || e->type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) {
        SDL_Window *w = atomic_load(&s_win);
        const SDL_DisplayMode *m = w ? S.GetCurrentDisplayMode(S.GetDisplayForWindow(w)) : NULL;
        if (m)
            atomic_store(&s_screen_hz, (double)m->refresh_rate);
        if (w)
            atomic_store(&s_display_scale, S.GetWindowDisplayScale(w));
    }
    return true;
}

/* Options' Resolution: the screen's own display modes, each size once, largest first (SDL's list is so ordered), taken on SDL's
 * thread when the window is given to it */
static void modes_take(SDL_DisplayID d)
{
    int count = 0, n = 0;
    SDL_DisplayMode **list = S.GetFullscreenDisplayModes(d, &count);
    for (int i = 0; list && i < count && n < MODES_MOST; i++) {
        const int w = list[i]->w, h = list[i]->h;
        int k = 0;
        while (k < n && !(s_modes[k][0] == w && s_modes[k][1] == h))
            k++;
        if (k == n && w >= 640 && h >= 480)
            s_modes[n][0] = w, s_modes[n][1] = h, n++;
    }
    if (list)
        S.free(list);
    atomic_store(&s_nmodes, n);
}

/* SDL's thread: the X window given to SDL (an external window: SDL selects its input on SDL's own connection) */
static void SDLCALL attach_on_sdl(void *user)
{
    (void)user;
    S.AddEventWatch(event_watch, NULL);
    SDL_PropertiesID p = S.CreateProperties();
    S.SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_X11_WINDOW_NUMBER, (Sint64)s_xwin);
    SDL_Window *w = S.CreateWindowWithProperties(p);
    S.DestroyProperties(p);
    if (!w) {
        snprintf(s_attach_error, sizeof s_attach_error, "%s", S.GetError());
        atomic_store(&s_attach, -1);
        return;
    }
    const SDL_DisplayID d = S.GetDisplayForWindow(w);
    const SDL_DisplayMode *m = S.GetCurrentDisplayMode(d);
    const char *name = S.GetDisplayName(d);
    snprintf(s_display_name, sizeof s_display_name, "%s", name ? name : "?");
    modes_take(d);
    atomic_store(&s_screen_hz, m ? (double)m->refresh_rate : 0.0);
    atomic_store(&s_display_scale, S.GetWindowDisplayScale(w));
    atomic_store(&s_win, w);
    atomic_store(&s_win_id, S.GetWindowID(w));
    atomic_store(&s_attach, 2);
}

/* the game's thread, each pump: the window given to SDL once Aurora's SDL video is up on Aurora's thread */
static void attach_frame(void)
{
    const int a = atomic_load(&s_attach);
    if (a == 2 || a == -1 || !s_xwin)
        return;
    static int said;
    if (sdl_bind() != 1)
        return;
    if (a == 0 && s_early)
        app_window_early_end();   /* (the disc screen's input given back before SDL selects its own) */
    if (a == 0) {
        /* Aurora's thread is SDL's video thread once it has started SDL's video: only then is the call queued for it
         * (before, SDL_RunOnMainThread would run the call here, on a thread that is not SDL's) */
        if (!(S.WasInit(SDL_INIT_VIDEO) & SDL_INIT_VIDEO) || S.IsMainThread())
            return;
        atomic_store(&s_attach, 1);
        if (!S.RunOnMainThread(attach_on_sdl, NULL, false)) {
            atomic_store(&s_attach, -1);
            snprintf(s_attach_error, sizeof s_attach_error, "SDL_RunOnMainThread: %s", S.GetError());
        }
    }
    if (atomic_load(&s_attach) == -1 && !said++)
        app_say("window: SDL could not take the window (%s): no keys, pointer or cursor", s_attach_error);
}

/* ---- the input state, as app_window.c's (the game's thread) ---- */
static uint32_t s_keys;      /* MENU_BTN_* held */
static uint8_t s_dik[256];   /* every key held, by its DirectInput code */
/* A press is held for the frame after the pump that took it even when its release came in the same pump: the window's
 * events reach the game's thread in batches at Aurora's presents (above), so a short tap can come and go between two
 * of the game's reads (Windows' messages come one by one on the game's thread) */
static uint32_t s_keys_tap;
static uint8_t s_dik_tap[256];
static int s_focus;          /* the window has the keyboard focus */
static int s_mouse_in;       /* the pointer is over the window */
static float s_mouse_x, s_mouse_y;   /* its last place, window pixels */
static int s_mouse_held, s_mouse_pressed, s_mouse_released, s_pointer_wanted;
static app_touch_scroll s_scroll;   /* the menus by touch: a drag scrolls (app_input_touch.h, L-ANDROID.4) */
static int s_scroll_no_click;       /* the drag's press: its release is no click */
static float s_mouse_wheel;
static int s_test_mouse;
static unsigned s_touches;
static float s_touch_x = -1000, s_touch_y = -1000;
unsigned app_window_touches(void) { return s_touches; }
static void look_apply(void);
static void rest_check(int pressed);

/* SDL's scan code (the key's place) as DirectInput's code (DIK_*: set-1 scan code, 0x80 an extended key), 0 none */
static uint8_t dik_of(SDL_Scancode sc)
{
    static const uint8_t letters[26] = {0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32,
                                        0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C};
    if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z)
        return letters[sc - SDL_SCANCODE_A];
    if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_0)
        return (uint8_t)(0x02 + (sc - SDL_SCANCODE_1));   /* 1..9, 0: 0x02..0x0B */
    if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F10)
        return (uint8_t)(0x3B + (sc - SDL_SCANCODE_F1));
    switch (sc) {
    case SDL_SCANCODE_RETURN: return 0x1C;
    case SDL_SCANCODE_ESCAPE: return 0x01;
    case SDL_SCANCODE_BACKSPACE: return 0x0E;
    case SDL_SCANCODE_TAB: return 0x0F;
    case SDL_SCANCODE_SPACE: return 0x39;
    case SDL_SCANCODE_MINUS: return 0x0C;
    case SDL_SCANCODE_EQUALS: return 0x0D;
    case SDL_SCANCODE_LEFTBRACKET: return 0x1A;
    case SDL_SCANCODE_RIGHTBRACKET: return 0x1B;
    case SDL_SCANCODE_BACKSLASH: case SDL_SCANCODE_NONUSHASH: return 0x2B;
    case SDL_SCANCODE_SEMICOLON: return 0x27;
    case SDL_SCANCODE_APOSTROPHE: return 0x28;
    case SDL_SCANCODE_GRAVE: return 0x29;
    case SDL_SCANCODE_COMMA: return 0x33;
    case SDL_SCANCODE_PERIOD: return 0x34;
    case SDL_SCANCODE_SLASH: return 0x35;
    case SDL_SCANCODE_CAPSLOCK: return 0x3A;
    case SDL_SCANCODE_F11: return 0x57;
    case SDL_SCANCODE_F12: return 0x58;
    case SDL_SCANCODE_F13: return 0x64;
    case SDL_SCANCODE_F14: return 0x65;
    case SDL_SCANCODE_F15: return 0x66;
    case SDL_SCANCODE_PRINTSCREEN: return 0xB7;
    case SDL_SCANCODE_SCROLLLOCK: return 0x46;
    case SDL_SCANCODE_PAUSE: return 0xC5;
    case SDL_SCANCODE_INSERT: return 0xD2;
    case SDL_SCANCODE_HOME: return 0xC7;
    case SDL_SCANCODE_PAGEUP: return 0xC9;
    case SDL_SCANCODE_DELETE: return 0xD3;
    case SDL_SCANCODE_END: return 0xCF;
    case SDL_SCANCODE_PAGEDOWN: return 0xD1;
    case SDL_SCANCODE_RIGHT: return 0xCD;
    case SDL_SCANCODE_LEFT: return 0xCB;
    case SDL_SCANCODE_DOWN: return 0xD0;
    case SDL_SCANCODE_UP: return 0xC8;
    case SDL_SCANCODE_NUMLOCKCLEAR: return 0x45;
    case SDL_SCANCODE_KP_DIVIDE: return 0xB5;
    case SDL_SCANCODE_KP_MULTIPLY: return 0x37;
    case SDL_SCANCODE_KP_MINUS: return 0x4A;
    case SDL_SCANCODE_KP_PLUS: return 0x4E;
    case SDL_SCANCODE_KP_ENTER: return 0x9C;
    case SDL_SCANCODE_KP_1: return 0x4F;
    case SDL_SCANCODE_KP_2: return 0x50;
    case SDL_SCANCODE_KP_3: return 0x51;
    case SDL_SCANCODE_KP_4: return 0x4B;
    case SDL_SCANCODE_KP_5: return 0x4C;
    case SDL_SCANCODE_KP_6: return 0x4D;
    case SDL_SCANCODE_KP_7: return 0x47;
    case SDL_SCANCODE_KP_8: return 0x48;
    case SDL_SCANCODE_KP_9: return 0x49;
    case SDL_SCANCODE_KP_0: return 0x52;
    case SDL_SCANCODE_KP_PERIOD: return 0x53;
    case SDL_SCANCODE_KP_EQUALS: return 0x8D;
    case SDL_SCANCODE_KP_COMMA: return 0xB3;
    case SDL_SCANCODE_NONUSBACKSLASH: return 0x56;
    case SDL_SCANCODE_APPLICATION: return 0xDD;
    case SDL_SCANCODE_LCTRL: return 0x1D;
    case SDL_SCANCODE_LSHIFT: return 0x2A;
    case SDL_SCANCODE_LALT: return 0x38;
    case SDL_SCANCODE_LGUI: return 0xDB;
    case SDL_SCANCODE_RCTRL: return 0x9D;
    case SDL_SCANCODE_RSHIFT: return 0x36;
    case SDL_SCANCODE_RALT: return 0xB8;
    case SDL_SCANCODE_RGUI: return 0xDC;
    case SDL_SCANCODE_INTERNATIONAL1: return 0x73;   /* ABNT_C1 */
    case SDL_SCANCODE_INTERNATIONAL3: return 0x7D;   /* YEN */
    case SDL_SCANCODE_MUTE: return 0xA0;
    case SDL_SCANCODE_VOLUMEDOWN: return 0xAE;
    case SDL_SCANCODE_VOLUMEUP: return 0xB0;
    default: return 0;
    }
}

/* the key as Windows' virtual-key code, for the replay bar (fzgx/replay_keys.h's table, app_replays.c), 0 none */
static unsigned vk_of(SDL_Keycode k)
{
    switch (k) {
    case SDLK_SPACE: return 0x20;
    case SDLK_LEFT: return 0x25;
    case SDLK_UP: return 0x26;
    case SDLK_RIGHT: return 0x27;
    case SDLK_DOWN: return 0x28;
    case SDLK_HOME: return 0x24;
    case SDLK_END: return 0x23;
    case SDLK_PERIOD: return 0xBE;
    case SDLK_COMMA: return 0xBC;
    case SDLK_LEFTBRACKET: return 0xDB;
    case SDLK_RIGHTBRACKET: return 0xDD;
    default: return 0;
    }
}

/* the menu's buttons, as app_window.c key_bit (the key's meaning: SDL's key code, as Windows' virtual-key code) */
static uint32_t key_bit(SDL_Keycode k)
{
    switch (k) {
    /* (W A S D and Backspace, the arrows' and Esc's twins, act on no menu: menu.h menu_keys_off) */
    case SDLK_UP: return MENU_BTN_UP;
    case SDLK_DOWN: return MENU_BTN_DOWN;
    case SDLK_RETURN: case SDLK_KP_ENTER: return MENU_BTN_ENTER;   /* (the chat's, never a menu's confirm: menu.h) */
    case SDLK_SPACE: return MENU_BTN_OK;
    case SDLK_ESCAPE: return MENU_BTN_BACK;
    case SDLK_LEFT: return MENU_BTN_LEFT;
    case SDLK_RIGHT: return MENU_BTN_RIGHT;
    case SDLK_Q: return MENU_BTN_L;
    case SDLK_E: return MENU_BTN_R;
    case SDLK_LEFTBRACKET: return MENU_BTN_CLEFT;
    case SDLK_RIGHTBRACKET: return MENU_BTN_CRIGHT;
    case SDLK_X: return MENU_BTN_X;
    case SDLK_Y: return MENU_BTN_Y;
    case SDLK_Z: return MENU_BTN_Z;
    case SDLK_TAB: return MENU_BTN_SOCIAL;
    default: return 0;
    }
}

/* the keys the tuning panel reads (menu_tune.h), as app_window.c tune_key */
static int tune_key(SDL_Keycode k)
{
    switch (k) {
    case SDLK_TAB: return MENU_TUNE_KEY_TAB;
    case SDLK_LEFT: return MENU_TUNE_KEY_LEFT;
    case SDLK_RIGHT: return MENU_TUNE_KEY_RIGHT;
    case SDLK_UP: return MENU_TUNE_KEY_UP;
    case SDLK_DOWN: return MENU_TUNE_KEY_DOWN;
    case SDLK_HOME: return MENU_TUNE_KEY_HOME;
    case SDLK_END: return MENU_TUNE_KEY_END;
    case SDLK_DELETE: return MENU_TUNE_KEY_DELETE;
    case SDLK_BACKSPACE: return MENU_TUNE_KEY_BACKSPACE;
    case SDLK_RETURN: case SDLK_KP_ENTER: return MENU_TUNE_KEY_ENTER;
    case SDLK_ESCAPE: return MENU_TUNE_KEY_ESCAPE;
    case SDLK_LCTRL: case SDLK_RCTRL: return MENU_TUNE_KEY_CTRL;
    case SDLK_LSHIFT: case SDLK_RSHIFT: return MENU_TUNE_KEY_SHIFT;
    case SDLK_A: return MENU_TUNE_KEY_A;
    case SDLK_C: return MENU_TUNE_KEY_C;
    case SDLK_V: return MENU_TUNE_KEY_V;
    case SDLK_X: return MENU_TUNE_KEY_X;
    case SDLK_Z: return MENU_TUNE_KEY_Z;
    default: return 0;
    }
}

/* ---- the clipboard: asked of SDL's thread, the key let through once it is here (above) ---- */
static pthread_mutex_t s_clip_lock = PTHREAD_MUTEX_INITIALIZER;
static char *s_clip_text;              /* the text read (under s_clip_lock) */
static uint8_t *s_clip_png;            /* the PNG read */
static size_t s_clip_png_n;
static atomic_int s_clip_ready;        /* the read asked last is done */
static struct {
    int on, mods, png;                 /* a paste waits: the field's key's mods, or the emblem import's */
    double asked;
} s_paste;
static char *s_clip_given;             /* the text for the field's next mui_clipboard_get */

static void SDLCALL clip_text_on_sdl(void *user)
{
    (void)user;
    char *t = S.GetClipboardText();
    pthread_mutex_lock(&s_clip_lock);
    free(s_clip_text);
    s_clip_text = t && t[0] ? strdup(t) : NULL;
    pthread_mutex_unlock(&s_clip_lock);
    if (t)
        S.free(t);
    atomic_store(&s_clip_ready, 1);
}
static void SDLCALL clip_png_on_sdl(void *user)
{
    (void)user;
    uint8_t *copy = NULL;
    size_t n = 0;
    if (S.HasClipboardData("image/png")) {
        void *d = S.GetClipboardData("image/png", &n);
        if (d && n && n <= EIMP_FILE_MAX && (copy = malloc(n)) != NULL)
            memcpy(copy, d, n);
        if (d)
            S.free(d);
    }
    pthread_mutex_lock(&s_clip_lock);
    free(s_clip_png);
    s_clip_png = copy, s_clip_png_n = copy ? n : 0;
    pthread_mutex_unlock(&s_clip_lock);
    atomic_store(&s_clip_ready, 1);
}
static void SDLCALL clip_set_on_sdl(void *user)
{
    S.SetClipboardText((const char *)user);
    free(user);
}
static int early_paste_ask(void);   /* (below: the CLIPBOARD asked on the program's own connection) */
static void paste_ask(int png, int mods)
{
    if (!s_paste.on && s_early && !png) {   /* (before SDL: the selection asked here, its answer in own_events) */
        atomic_store(&s_clip_ready, 0);
        s_paste.on = 1, s_paste.png = 0, s_paste.mods = mods, s_paste.asked = now_s();
        if (!early_paste_ask())
            s_paste.on = 0;
        return;
    }
    if (s_paste.on || atomic_load(&s_attach) != 2)
        return;
    atomic_store(&s_clip_ready, 0);
    s_paste.on = 1, s_paste.png = png, s_paste.mods = mods, s_paste.asked = now_s();
    if (!S.RunOnMainThread(png ? clip_png_on_sdl : clip_text_on_sdl, NULL, false))
        s_paste.on = 0;
}
static void paste_frame(void)
{
    if (!s_paste.on)
        return;
    if (!atomic_load(&s_clip_ready)) {
        if (now_s() - s_paste.asked > 1.0) {
            s_paste.on = 0;
            app_say("window: the clipboard did not answer within a second: nothing pasted");
        }
        return;
    }
    s_paste.on = 0;
    if (s_paste.png) {
        eimp_paste_key();   /* (its read takes the PNG: app_window_clipboard_png, app_import.c) */
        return;
    }
    pthread_mutex_lock(&s_clip_lock);
    free(s_clip_given);
    s_clip_given = s_clip_text, s_clip_text = NULL;
    pthread_mutex_unlock(&s_clip_lock);
    extern int app_window_typing_early;
    if ((menu_text_active() || app_window_typing_early) && !menu_tune_open())
        menu_text_key(MUI_KEY_V, s_paste.mods);
    free(s_clip_given);   /* (taken by clip_get if the field pasted) */
    s_clip_given = NULL;
}
/* the menu's fields' clipboard (menu_ui.h mui_clipboard_*): the text Ctrl+V asked for, and a copy given to SDL */
static char *SIM_PROGCALL clip_get(void)
{
    char *t = s_clip_given;
    s_clip_given = NULL;
    return t;
}
static void SIM_PROGCALL clip_set(const char *u)
{
    char *copy = u && atomic_load(&s_attach) == 2 ? strdup(u) : NULL;
    if (copy && !S.RunOnMainThread(clip_set_on_sdl, copy, false))
        free(copy);
}
/* app_import.c's clipboard read on Linux: the PNG Ctrl+V asked for (malloc'd, the caller's), 0; -1 none */
int app_window_clipboard_png(uint8_t **out, size_t *n)
{
    pthread_mutex_lock(&s_clip_lock);
    *out = s_clip_png, *n = s_clip_png_n;
    s_clip_png = NULL, s_clip_png_n = 0;
    pthread_mutex_unlock(&s_clip_lock);
    return *out ? 0 : -1;
}

/* ---- the lobby's attention (app_sound.c app_sound_attention; the launcher's Attention.Flash): the window asks the
 * desktop to mark it until it has the focus (SDL_FlashWindow, SDL_FLASH_UNTIL_FOCUSED: the urgency hint on X11), on
 * SDL's thread. Never the focus or a raise; nothing while the window has the focus or when there is none (a hidden
 * run's). 1 flashed ---- */
static void SDLCALL flash_on_sdl(void *user)
{
    (void)user;
    SDL_Window *w = atomic_load(&s_win);
    if (w)
        S.FlashWindow(w, SDL_FLASH_UNTIL_FOCUSED);
}
int app_window_flash(void)
{
    if (!atomic_load(&s_win) || s_focus || s_sdl_bound != 1)
        return 0;
    return S.RunOnMainThread(flash_on_sdl, NULL, false) ? 1 : 0;
}

/* ---- typing (menu_ui.h): as app_window.c's, SDL's text input on while a field or the tuning panel takes the keys ---- */
static void SDLCALL text_on_sdl(void *user)
{
    SDL_Window *w = atomic_load(&s_win);
    if (!w)
        return;
    if (user)
        S.StartTextInput(w);
    else
        S.StopTextInput(w);
}
static _Atomic int s_area[4];   /* the caret's box in window pixels, for the IME's lists */
static void SDLCALL area_on_sdl(void *user)
{
    (void)user;
    SDL_Window *w = atomic_load(&s_win);
    const SDL_Rect r = {atomic_load(&s_area[0]), atomic_load(&s_area[1]), atomic_load(&s_area[2]), atomic_load(&s_area[3])};
    if (w)
        S.SetTextInputArea(w, &r, 0);
}
static void text_key(SDL_Keycode k, SDL_Keymod m)
{
    const int alt = (m & SDL_KMOD_ALT) != 0;
    const int mods = (m & SDL_KMOD_SHIFT ? MUI_MOD_SHIFT : 0) | (m & SDL_KMOD_CTRL && !alt ? MUI_MOD_CTRL : 0);
    int key = 0;
    switch (k) {
    case SDLK_LEFT: key = MUI_KEY_LEFT; break;
    case SDLK_RIGHT: key = MUI_KEY_RIGHT; break;
    case SDLK_HOME: key = MUI_KEY_HOME; break;
    case SDLK_END: key = MUI_KEY_END; break;
    case SDLK_BACKSPACE: key = MUI_KEY_BACKSPACE; break;
    case SDLK_DELETE: key = MUI_KEY_DELETE; break;
    case SDLK_RETURN: case SDLK_KP_ENTER: key = MUI_KEY_ENTER; break;
    case SDLK_ESCAPE: key = MUI_KEY_ESCAPE; break;
    case SDLK_A: key = mods & MUI_MOD_CTRL ? MUI_KEY_A : 0; break;
    case SDLK_C: key = mods & MUI_MOD_CTRL ? MUI_KEY_C : 0; break;
    case SDLK_X: key = mods & MUI_MOD_CTRL ? MUI_KEY_X : 0; break;
    case SDLK_V:
        if (mods & MUI_MOD_CTRL)
            paste_ask(0, mods);   /* (the key once the text is here) */
        return;
    case SDLK_INSERT:
        if (mods & MUI_MOD_SHIFT)
            paste_ask(0, MUI_MOD_CTRL);   /* Shift+Insert pastes too */
        return;
    case SDLK_TAB: key = MUI_KEY_TAB; break;
    case SDLK_PAGEUP: key = MUI_KEY_PAGE_UP; break;
    case SDLK_PAGEDOWN: key = MUI_KEY_PAGE_DOWN; break;
    default: break;
    }
    if (key)
        menu_text_key(key, mods);
}
/* the UTF-8 string's first n code points, in bytes */
static int utf8_bytes(const char *s, int n)
{
    int i = 0;
    while (s[i] && n > 0) {
        i++;
        while ((s[i] & 0xC0) == 0x80)
            i++;
        n--;
    }
    return i;
}
/* the picture's place in the window (the game's shape, centred: app_input.c's pointer_read) */
static void picture_rect(float *x0, float *y0, float *pw, float *ph)
{
    const float W = (float)app_window_width, H = (float)app_window_height, shape = app_picture_shape();
    *pw = W, *ph = H, *x0 = 0, *y0 = 0;
    if (W / H > shape)
        *pw = H * shape, *x0 = (W - *pw) * 0.5f;
    else
        *ph = W / shape, *y0 = (H - *ph) * 0.5f;
}
static void text_frame(void)
{
    static int was = -1;
    const int typing = menu_text_active();
    const int on = typing || menu_tune_open();   /* (the panel's typed values: menu_tune_char) */
    static int was_typing = -1;
    if (typing != was_typing) {
        if (typing)   /* the keys held go up for the menu and the keyboard's pad */
            s_keys = s_keys_tap = 0, memset(s_dik, 0, sizeof s_dik), memset(s_dik_tap, 0, sizeof s_dik_tap);
        else
            menu_text_compose("", 0);
        was_typing = typing;
    }
    if (atomic_load(&s_attach) != 2)
        return;
    if (on != was && S.RunOnMainThread(text_on_sdl, on ? (void *)1 : NULL, false))
        was = on;
    float r[4];
    if (!typing || app_window_width <= 0 || !menu_text_caret(r))
        return;
    const float ew = (float)menu_gx_efb_width(), eh = (float)menu_gx_efb_height();
    float x0, y0, pw, ph;
    picture_rect(&x0, &y0, &pw, &ph);
    const int a[4] = {(int)(x0 + r[0] / (ew > 0 ? ew : 1) * pw), (int)(y0 + r[1] / (eh > 0 ? eh : 1) * ph),
                      (int)((r[2] - r[0]) / (ew > 0 ? ew : 1) * pw), (int)((r[3] - r[1]) / (eh > 0 ? eh : 1) * ph)};
    if (a[0] == atomic_load(&s_area[0]) && a[1] == atomic_load(&s_area[1]) && a[2] == atomic_load(&s_area[2]) &&
        a[3] == atomic_load(&s_area[3]))
        return;
    for (int i = 0; i < 4; i++)
        atomic_store(&s_area[i], a[i]);
    S.RunOnMainThread(area_on_sdl, NULL, false);
}

/* ---- the window's events on the game's thread (app_window.c window_proc's cases) ---- */
static void focus_lost(void)
{
    s_keys = s_keys_tap = 0;
    memset(s_dik, 0, sizeof s_dik);
    memset(s_dik_tap, 0, sizeof s_dik_tap);
    for (int b = 0; b < 3; b++)
        menu_tune_button(b, 0);
    s_mouse_released |= s_mouse_held, s_mouse_held = 0;
}

/* APP_WINDOW_LOG=1 (a test): each key, typed text and button as the window takes it */
static int window_log(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("APP_WINDOW_LOG");
        on = e && e[0] == '1';
    }
    return on;
}

static void key_event(const SDL_KeyboardEvent *k)
{
    const int down = k->down;
    if (window_log())
        app_say("window: frame %llu: key %s: SDL scan code %d, key 0x%x, mods 0x%x%s; DirectInput 0x%02x, menu buttons 0x%x%s",
                (unsigned long long)app_frame_number(), down ? "down" : "up", (int)k->scancode, (unsigned)k->key,
                (unsigned)k->mod, k->repeat ? " (repeat)" : "", dik_of(k->scancode), key_bit(k->key),
                menu_text_active() ? ", a field types" : "");
    if (down && !k->repeat)
        s_touches++;
    if ((k->mod & SDL_KMOD_ALT) && (k->key == SDLK_RETURN || k->key == SDLK_KP_ENTER)) {
        if (down && !k->repeat)   /* Alt+Enter: Display mode switched, the row follows; never the pad's or the menu's Enter */
            app_display_mode_toggle("Alt+Enter");
        return;
    }
    extern int app_window_typing_early;   /* app_window.c: the first start's path field types (app_setup.c) */
    const int typing = (menu_text_active() || app_window_typing_early) && !menu_tune_open();
    extern int app_window_chat_ready, app_window_chat_asked;   /* app_window.c: the race's chat takes its key */
    const uint8_t dik = dik_of(k->scancode);
    static int esc_start;   /* Esc holds the pad's Enter now (app_window.c: presses only; releases always reach the pad) */
    const int chat_enter = !typing && app_window_chat_ready && down && dik && !(k->mod & SDL_KMOD_ALT) &&
                           (dik == 0x1C || dik == 0x9C);   /* (Enter, the keypad's too) */
    if (chat_enter) {
        if (!k->repeat)
            app_window_chat_asked = 1;
        return;
    }
    if (!typing && down && k->key == SDLK_ESCAPE && app_window_chat_ready == 1) {
        esc_start = 1, s_dik[0x1C] = 1, s_dik_tap[0x1C] = 1;   /* Esc does Enter's job on the keyboard's pad */
        return;
    }
    if (esc_start && !down && k->key == SDLK_ESCAPE) {
        esc_start = 0, s_dik[0x1C] = 0;
        return;
    }
    if (!typing && dik) {
        s_dik[dik] = (uint8_t)down;   /* the input module's keyboard (app_input_map.c) */
        if (down)
            s_dik_tap[dik] = 1;
    }
    /* Alt held (not AltGr): Windows' WM_SYSKEYDOWN, which reaches none of the cases below */
    const int sys = (k->mod & SDL_KMOD_LALT) != 0 && k->key != SDLK_F12;
    if (!down) {
        s_keys &= ~key_bit(k->key);
        menu_tune_key(tune_key(k->key), 0);
        return;
    }
    if (sys)
        return;
    if (k->key == SDLK_F1) {
        if (!k->repeat)
            menu_tune_toggle();
        return;
    }
    if (k->key == SDLK_F12) {
        if (!k->repeat)
            app_window_linux_screenshot("F12");
        return;
    }
    if (typing) {
        text_key(k->key, k->mod);
        return;
    }
    if (k->key == SDLK_M && !k->repeat && !(k->mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT)) && !menu_tune_open()) {
        extern int app_window_music_asked;   /* app_window.c: the M key, Music On / Off (app_menu.c music_key_frame) */
        app_window_music_asked = 1;
    }
    if (k->key == SDLK_V && (k->mod & SDL_KMOD_CTRL) && !k->repeat && !menu_tune_open())
        paste_ask(1, 0);   /* Ctrl+V: a picture on the clipboard brought in as an emblem, once SDL has read it */
    const unsigned vk = vk_of(k->key);
    if (!menu_tune_open() && vk)
        app_replays_key(vk, k->repeat);   /* a replay that plays: the viewer's keys (app_replays.c) */
    s_keys |= key_bit(k->key), s_keys_tap |= key_bit(k->key);
    menu_tune_key(tune_key(k->key), 1);
}

static void text_event(const char *u)
{
    if (menu_tune_open()) {   /* (the panel's value: each character, as WM_CHAR) */
        for (const unsigned char *p = (const unsigned char *)u; *p;) {
            unsigned c = *p++;
            int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
            c &= more == 3 ? 0x07 : more == 2 ? 0x0F : more == 1 ? 0x1F : 0x7F;
            while (more-- > 0 && (*p & 0xC0) == 0x80)
                c = (c << 6) | (*p++ & 0x3F);
            if (c >= 0x20)
                menu_tune_char(c);
        }
        return;
    }
    extern int app_window_typing_early;
    if (menu_text_active() || app_window_typing_early) {
        menu_text_input(u);
        if (window_log())
            app_say("window: frame %llu: typed \"%s\": the field holds \"%s\"", (unsigned long long)app_frame_number(), u,
                    mui_focused() ? mui_field_text(mui_focused()) : "");
    }
}

static void handle(const queued_event *q)
{
    const SDL_Event *e = &q->e;
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP:
        key_event(&e->key);
        return;
    case SDL_EVENT_TEXT_INPUT:
        text_event(q->text);
        return;
    case SDL_EVENT_TEXT_EDITING:
        if (menu_text_active() && !menu_tune_open())
            menu_text_compose(q->text, e->edit.start >= 0 ? utf8_bytes(q->text, e->edit.start) : -1);
        return;
    case SDL_EVENT_MOUSE_MOTION:
        s_mouse_x = e->motion.x, s_mouse_y = e->motion.y, s_mouse_in = 1;
        if (fabsf(s_mouse_x - s_touch_x) + fabsf(s_mouse_y - s_touch_y) >= 8) {
            if (s_touch_x > -1000)
                s_touches++;
            s_touch_x = s_mouse_x, s_touch_y = s_mouse_y;
        }
        menu_tune_mouse(s_mouse_x, s_mouse_y);
        rest_check(0);   /* back at once on a move */
        return;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: {
        const int button = e->button.button == SDL_BUTTON_LEFT ? 0 : e->button.button == SDL_BUTTON_RIGHT ? 1
                           : e->button.button == SDL_BUTTON_MIDDLE ? 2 : -1;
        if (button < 0)
            return;
        const int down = e->button.down;
        s_mouse_x = e->button.x, s_mouse_y = e->button.y;
        if (down)
            s_touches++;
        menu_tune_mouse(s_mouse_x, s_mouse_y);
        if (!s_pointer_wanted || menu_tune_open())
            menu_tune_button(button, down);   /* (the panel's while it is open; the menu's while it takes the pointer) */
        if (!menu_tune_open() && down)
            s_mouse_held |= 1 << button, s_mouse_pressed |= 1 << button;
        else if (!down && button == 0 && s_scroll_no_click)
            s_mouse_held &= ~1, s_scroll_no_click = 0;   /* (a touch's drag ended: no click) */
        else if (!down && (s_mouse_held >> button & 1))
            s_mouse_held &= ~(1 << button), s_mouse_released |= 1 << button;
        if (down)
            rest_check(1);
        if (window_log())
            app_say("window: frame %llu: button %d %s at %.0f %.0f", (unsigned long long)app_frame_number(), button,
                    down ? "down" : "up", s_mouse_x, s_mouse_y);
        return;
    }
    case SDL_EVENT_MOUSE_WHEEL: {
        const float n = e->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e->wheel.y : e->wheel.y;
        s_touches++;
        if (!s_pointer_wanted || menu_tune_open())
            menu_tune_wheel(n);
        if (!menu_tune_open())
            s_mouse_wheel += n;
        return;
    }
    case SDL_EVENT_FINGER_DOWN: case SDL_EVENT_FINGER_MOTION: case SDL_EVENT_FINGER_UP: {
        /* the menus by touch: SDL makes taps the left button; a drag up or down is the wheel while the menu takes the
           pointer (a race's fingers are the touch pad's, app_input_touch_sdl.c) */
        const int ev = e->type == SDL_EVENT_FINGER_DOWN ? APP_TOUCH_EV_DOWN
                       : e->type == SDL_EVENT_FINGER_UP ? APP_TOUCH_EV_UP : APP_TOUCH_EV_MOVE;
        int n = 0;
        if (app_touch_scroll_step(&s_scroll, ev, (uint64_t)e->tfinger.fingerID, e->tfinger.y, &n) && s_pointer_wanted)
            s_scroll_no_click = 1;
        if (n && s_pointer_wanted && !menu_tune_open())
            s_mouse_wheel += (float)n, s_touches++;
        return;
    }
    case SDL_EVENT_DID_ENTER_BACKGROUND: case SDL_EVENT_WILL_ENTER_FOREGROUND: {
        /* the app's lifecycle (L-ANDROID.7): a practice pauses (app_pause.c), the touch pad rests; SDL pauses the
           audio device itself on Android while the app is away */
        void app_pause_background(int on);
        const int bg = e->type == SDL_EVENT_DID_ENTER_BACKGROUND;
        app_pause_background(bg);
        if (bg)
            focus_lost();
        return;
    }
    case SDL_EVENT_DROP_FILE:   /* a file dropped on the window: an emblem import (menu_emblem_import.h) */
        if (q->text[0])
            eimp_offer_path(q->text, "drop");
        return;
    case SDL_EVENT_WINDOW_MOUSE_ENTER:
        s_mouse_in = 1;
        return;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        s_mouse_in = 0;
        rest_check(0);
        return;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        s_focus = e->type == SDL_EVENT_WINDOW_FOCUS_GAINED;
        app_say("window: frame %llu: %s the keyboard focus", (unsigned long long)app_frame_number(), s_focus ? "has" : "lost");
        if (!s_focus)
            focus_lost();
        return;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        if (e->window.data1 > 0 && e->window.data2 > 0) {
            if (e->window.data1 != app_window_width || e->window.data2 != app_window_height)
                s_size_serial++;   /* (the menu's picture width follows: app_menu.c) */
            app_window_width = e->window.data1, app_window_height = e->window.data2;
            menu_tune_display(app_window_width, app_window_height);
            app_say("window: %dx%d", app_window_width, app_window_height);
        }
        return;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:   /* (SDL's own close of it, if one comes: X sends the WM's to own_events) */
        if (!app_window_closed)
            app_say("window: frame %llu: closed (SDL)", (unsigned long long)app_frame_number()), place_save("the close");
        app_window_closed = 1;
        return;
    default:
        return;
    }
}

/* ---- before SDL: the disc screen's input on the program's own connection, and XDND always (above) ---- */
#define X_KEY_PRESS 2
#define X_KEY_RELEASE 3
#define X_BUTTON_PRESS 4
#define X_BUTTON_RELEASE 5
#define X_MOTION 6
#define X_ENTER 7
#define X_LEAVE 8
#define X_FOCUS_IN 9
#define X_FOCUS_OUT 10
#define X_EXPOSE 12
#define X_SELECTION_NOTIFY 31
/* XKeyEvent, XButtonEvent, XMotionEvent and XCrossingEvent share this head (Xlib.h, LP64) */
typedef struct {
    int type;
    unsigned long serial;
    int send_event;
    XDisplay *display;
    XWin window, root, subwindow;
    unsigned long time;
    int x, y, x_root, y_root;
    unsigned state, code;   /* (the key's keycode, the button's number; a motion's is_hint) */
} XInputHead;
typedef struct {   /* XSelectionEvent */
    int type;
    unsigned long serial;
    int send_event;
    XDisplay *display;
    XWin requestor;
    XAtom selection, target, property;
    unsigned long time;
} XSelection;
#define X_SHIFT 1
#define X_CONTROL 4
#define X_MOD1 8

/* an X key (its keysym without Shift) as SDL's key code and scan code, the keys the screen and its field read */
static int key_of_keysym(unsigned long ks, SDL_Keycode *key, SDL_Scancode *sc)
{
    if (ks >= 'A' && ks <= 'Z')
        ks += 'a' - 'A';
    if (ks >= 'a' && ks <= 'z') {
        *key = (SDL_Keycode)ks, *sc = (SDL_Scancode)(SDL_SCANCODE_A + (int)(ks - 'a'));
        return 1;
    }
    if (ks >= '1' && ks <= '9') {
        *key = (SDL_Keycode)ks, *sc = (SDL_Scancode)(SDL_SCANCODE_1 + (int)(ks - '1'));
        return 1;
    }
    static const struct { unsigned long ks; SDL_Keycode key; SDL_Scancode sc; } t[] = {
        {'0', SDLK_0, SDL_SCANCODE_0}, {' ', SDLK_SPACE, SDL_SCANCODE_SPACE}, {0xFF0D, SDLK_RETURN, SDL_SCANCODE_RETURN},
        {0xFF8D, SDLK_KP_ENTER, SDL_SCANCODE_KP_ENTER}, {0xFF1B, SDLK_ESCAPE, SDL_SCANCODE_ESCAPE},
        {0xFF08, SDLK_BACKSPACE, SDL_SCANCODE_BACKSPACE}, {0xFF09, SDLK_TAB, SDL_SCANCODE_TAB},
        {0xFF51, SDLK_LEFT, SDL_SCANCODE_LEFT}, {0xFF52, SDLK_UP, SDL_SCANCODE_UP}, {0xFF53, SDLK_RIGHT, SDL_SCANCODE_RIGHT},
        {0xFF54, SDLK_DOWN, SDL_SCANCODE_DOWN}, {0xFF50, SDLK_HOME, SDL_SCANCODE_HOME}, {0xFF57, SDLK_END, SDL_SCANCODE_END},
        {0xFF55, SDLK_PAGEUP, SDL_SCANCODE_PAGEUP}, {0xFF56, SDLK_PAGEDOWN, SDL_SCANCODE_PAGEDOWN},
        {0xFFFF, SDLK_DELETE, SDL_SCANCODE_DELETE}, {0xFF63, SDLK_INSERT, SDL_SCANCODE_INSERT},
        {0xFFC9, SDLK_F12, SDL_SCANCODE_F12}, {0xFFE1, SDLK_LSHIFT, SDL_SCANCODE_LSHIFT}, {0xFFE2, SDLK_RSHIFT, SDL_SCANCODE_RSHIFT},
        {0xFFE3, SDLK_LCTRL, SDL_SCANCODE_LCTRL}, {0xFFE4, SDLK_RCTRL, SDL_SCANCODE_RCTRL}, {0xFFE9, SDLK_LALT, SDL_SCANCODE_LALT},
        {0xFF96, SDLK_LEFT, SDL_SCANCODE_LEFT}, {0xFF97, SDLK_UP, SDL_SCANCODE_UP}, {0xFF98, SDLK_RIGHT, SDL_SCANCODE_RIGHT},
        {0xFF99, SDLK_DOWN, SDL_SCANCODE_DOWN}, {'.', SDLK_PERIOD, SDL_SCANCODE_PERIOD}, {',', SDLK_COMMA, SDL_SCANCODE_COMMA},
        {'[', SDLK_LEFTBRACKET, SDL_SCANCODE_LEFTBRACKET}, {']', SDLK_RIGHTBRACKET, SDL_SCANCODE_RIGHTBRACKET},
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
        if (t[i].ks == ks) {
            *key = t[i].key, *sc = t[i].sc;
            return 1;
        }
    return 0;
}
/* a keysym's character as UTF-8 (Latin-1 keysyms are their code points; 0x01000000 + U the Unicode ones) */
static int keysym_utf8(unsigned long ks, char out[8])
{
    unsigned c = ks >= 0x20 && ks <= 0x7E ? (unsigned)ks : ks >= 0xA0 && ks <= 0xFF ? (unsigned)ks
                 : (ks & 0xFF000000ul) == 0x01000000ul ? (unsigned)(ks & 0xFFFFFF) : 0;
    if (c < 0x20 || c == 0x7F || c > 0x10FFFF)
        return 0;
    int n = 0;
    if (c < 0x80) out[n++] = (char)c;
    else if (c < 0x800) out[n++] = (char)(0xC0 | c >> 6), out[n++] = (char)(0x80 | (c & 0x3F));
    else if (c < 0x10000) out[n++] = (char)(0xE0 | c >> 12), out[n++] = (char)(0x80 | (c >> 6 & 0x3F)), out[n++] = (char)(0x80 | (c & 0x3F));
    else out[n++] = (char)(0xF0 | c >> 18), out[n++] = (char)(0x80 | (c >> 12 & 0x3F)), out[n++] = (char)(0x80 | (c >> 6 & 0x3F)), out[n++] = (char)(0x80 | (c & 0x3F));
    out[n] = 0;
    return n;
}

/* XDND (freedesktop.org's drag and drop, version 5): the target's side */
static void xdnd_reply(XWin to, XAtom type, long l1, long l2, long l4)
{
    long ev[24];
    memset(ev, 0, sizeof ev);
    XClientMessage *m = (XClientMessage *)ev;
    m->type = X_CLIENT_MESSAGE, m->display = s_dpy, m->window = to, m->message_type = type, m->format = 32;
    m->l[0] = (long)s_xwin, m->l[1] = l1, m->l[2] = l2, m->l[4] = l4;
    X.SendEvent(s_dpy, to, 0, 0, ev);
    XE.Flush(s_dpy);
}
static int hex_of(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
extern void (*app_window_drop_to)(const char *utf8);   /* app_window.c: the first start's disc takes a drop */
/* the first file:// of a text/uri-list, decoded into out; 1 found */
static int uri_path(const char *list, size_t n, char *out, size_t on)
{
    const char *p = list, *end = list + n;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        const char *le = nl ? nl : end;
        if (le - p > 7 && !memcmp(p, "file://", 7)) {
            const char *q = p + 7;
            if (q < le && *q != '/')   /* file://HOST/PATH: the host left out */
                while (q < le && *q != '/')
                    q++;
            size_t k = 0;
            for (; q < le && *q != '\r' && k + 1 < on; q++) {
                const int hi = q + 2 < le ? hex_of(q[1]) : -1, lo = q + 2 < le ? hex_of(q[2]) : -1;
                if (*q == '%' && hi >= 0 && lo >= 0)
                    out[k++] = (char)(hi << 4 | lo), q += 2;
                else
                    out[k++] = *q;
            }
            out[k] = 0;
            return k > 0;
        }
        p = le + 1;
    }
    return 0;
}
static void xdnd_message(const XClientMessage *m)
{
    if (!XD.aware)
        return;
    const XWin source = (XWin)m->l[0];
    if (m->message_type == XD.enter) {
        XD.source = source, XD.version = (int)((unsigned long)m->l[1] >> 24), XD.over = 1;
        if (window_log())
            app_say("window: frame %llu: a drag came over the window (XDND %d)", (unsigned long long)app_frame_number(), XD.version);
    } else if (m->message_type == XD.position && source == XD.source) {
        xdnd_reply(source, XD.status, 1 /* accepted */, 0, (long)XD.copy);
    } else if (m->message_type == XD.leave && source == XD.source) {
        XD.over = 0, XD.source = 0;
    } else if (m->message_type == XD.drop && source == XD.source) {
        XD.over = 0;
        XE.ConvertSelection(s_dpy, XD.selection, XD.uri_list, XD.dnd_prop, s_xwin, XD.version >= 1 ? (unsigned long)m->l[2] : 0);
        XE.Flush(s_dpy);
    }
}
/* a property this connection asked for (a selection's answer), malloc'd and NUL-ended; NULL none */
static char *property_take(XAtom prop, size_t *n)
{
    XAtom type = 0;
    int format = 0;
    unsigned long items = 0, after = 0;
    unsigned char *data = NULL;
    *n = 0;
    if (XE.GetWindowProperty(s_dpy, s_xwin, prop, 0, 1 << 18, 1 /* delete */, 0 /* AnyPropertyType */, &type, &format,
                             &items, &after, &data) != 0 || !data)
        return NULL;
    char *t = NULL;
    if (format == 8 && items) {
        t = malloc(items + 1);
        if (t)
            memcpy(t, data, items), t[items] = 0, *n = items;
    }
    XE.Free(data);
    return t;
}
static void selection_notify(const XSelection *e)
{
    if (e->selection == XD.selection && XD.aware) {
        size_t n = 0;
        char *t = e->property ? property_take(e->property, &n) : NULL;
        char path[1100];
        const int ok = t && uri_path(t, n, path, sizeof path);
        free(t);
        if (XD.source)
            xdnd_reply(XD.source, XD.finished, ok ? 1 : 0, ok ? (long)XD.copy : 0, 0);
        XD.source = 0;
        if (!ok) {
            app_say("window: a drop with no file in it");
            return;
        }
        app_say("window: frame %llu: a file dropped on the window: %s", (unsigned long long)app_frame_number(), path);
        if (app_window_drop_to)
            app_window_drop_to(path);   /* (the first start's disc) */
        else
            eimp_offer_path(path, "drop");   /* (an emblem import, as SDL's drop) */
        return;
    }
    if (e->selection == XD.clipboard) {
        size_t n = 0;
        char *t = e->property ? property_take(e->property, &n) : NULL;
        pthread_mutex_lock(&s_clip_lock);
        free(s_clip_text);
        s_clip_text = t && t[0] ? t : NULL;
        if (t && !t[0])
            free(t);
        pthread_mutex_unlock(&s_clip_lock);
        atomic_store(&s_clip_ready, 1);
    }
}
static int early_paste_ask(void)
{
    if (!s_xe_ok)
        return 0;
    XE.ConvertSelection(s_dpy, XD.clipboard, XD.utf8, XD.clip_prop, s_xwin, 0 /* CurrentTime */);
    XE.Flush(s_dpy);
    return 1;
}

static void early_event(long *ev)
{
    const int type = (int)ev[0] & 0x7F;
    if (!s_xe_ok)
        return;
    if (type == X_CLIENT_MESSAGE) {
        xdnd_message((const XClientMessage *)ev);
        return;
    }
    if (type == X_SELECTION_NOTIFY) {
        selection_notify((const XSelection *)ev);
        return;
    }
    if (!s_early)
        return;
    const XInputHead *h = (const XInputHead *)ev;
    switch (type) {
    case X_KEY_PRESS: case X_KEY_RELEASE: {
        char latin[16];
        unsigned long typed = 0;
        const int nl = XE.LookupString(ev, latin, (int)sizeof latin - 1, &typed, NULL);
        (void)nl;
        SDL_KeyboardEvent k;
        memset(&k, 0, sizeof k);
        const int known = key_of_keysym(XE.LookupKeysym(ev, 0), &k.key, &k.scancode);
        k.down = type == X_KEY_PRESS;
        k.mod = (SDL_Keymod)((h->state & X_SHIFT ? SDL_KMOD_LSHIFT : 0) | (h->state & X_CONTROL ? SDL_KMOD_LCTRL : 0) |
                             (h->state & X_MOD1 ? SDL_KMOD_LALT : 0));
        if (known)
            key_event(&k);
        char u[8];
        extern int app_window_typing_early;
        if (k.down && app_window_typing_early && !(h->state & (X_CONTROL | X_MOD1)) && keysym_utf8(typed, u))
            text_event(u);
        return;
    }
    case X_BUTTON_PRESS: case X_BUTTON_RELEASE: {
        const int down = type == X_BUTTON_PRESS;
        s_mouse_x = (float)h->x, s_mouse_y = (float)h->y, s_mouse_in = 1;
        if (h->code == 4 || h->code == 5) {   /* the wheel's notches */
            if (down)
                s_mouse_wheel += h->code == 4 ? 1.0f : -1.0f, s_touches++;
            return;
        }
        const int button = h->code == 1 ? 0 : h->code == 3 ? 1 : h->code == 2 ? 2 : -1;
        if (button < 0)
            return;
        if (down)
            s_mouse_held |= 1 << button, s_mouse_pressed |= 1 << button, s_touches++;
        else if (s_mouse_held >> button & 1)
            s_mouse_held &= ~(1 << button), s_mouse_released |= 1 << button;
        if (window_log())
            app_say("window: frame %llu: button %d %s at %d %d (X)", (unsigned long long)app_frame_number(), button,
                    down ? "down" : "up", h->x, h->y);
        return;
    }
    case X_MOTION: case X_ENTER:
        s_mouse_x = (float)h->x, s_mouse_y = (float)h->y, s_mouse_in = 1;
        return;
    case X_LEAVE:
        s_mouse_in = 0;
        return;
    case X_FOCUS_IN: case X_FOCUS_OUT:
        if ((type == X_FOCUS_IN) != s_focus) {
            s_focus = type == X_FOCUS_IN;
            app_say("window: frame %llu: %s the keyboard focus (X)", (unsigned long long)app_frame_number(), s_focus ? "has" : "lost");
            if (!s_focus)
                focus_lost();
        }
        return;
    case X_EXPOSE:
        s_expose = 1;
        return;
    default:
        return;
    }
}

/* the disc screen's start: its input selected on this connection, the focus as it is now */
#define X_EARLY_MASK (1L | 2L | 4L | 8L | 16L | 32L | 64L | (1L << 15) | (1L << 21))   /* keys, buttons, enter/leave, motion, expose, focus */
static int early_begin(void)
{
    if (s_early || s_early_done || !s_xwin || !s_xe_ok || atomic_load(&s_attach) != 0)
        return s_early;
    const int depth = XE.DefaultDepth(s_dpy, s_scr);
    if (depth != 24 && depth != 32) {
        app_say("window: the screen's depth is %d: the disc screen is not drawn into the window", depth);
        s_early_done = 1;
        return 0;
    }
    s_gc = XE.CreateGC(s_dpy, s_xwin, 0, NULL);
    if (!s_gc) {
        s_early_done = 1;
        return 0;
    }
    XE.SelectInput(s_dpy, s_xwin, X_EARLY_MASK);
    XWin f = 0;
    int revert = 0;
    XE.GetInputFocus(s_dpy, &f, &revert);
    s_focus = f == s_xwin || f == 1 /* PointerRoot: the window under the pointer (a display with no window manager) */;
    s_early = 1, s_expose = 1;
    X.Sync(s_dpy, 0);
    app_say("window: the program's own picture and input until SDL takes the window (X%s)", s_focus ? ", focused" : "");
    return 1;
}
void app_window_early_end(void)
{
    if (!s_early)
        return;
    XE.SelectInput(s_dpy, s_xwin, 0);   /* (nothing selected on this connection, as before: SDL selects its own) */
    if (s_gc)
        XE.FreeGC(s_dpy, s_gc), s_gc = NULL;
    X.Sync(s_dpy, 0);
    s_early = 0, s_early_done = 1;
    focus_lost();
    s_mouse_released = 0, s_mouse_pressed = 0;
    free(s_last_pic), s_last_pic = NULL, s_last_n = 0;
    app_say("window: the disc screen's input given back (SDL takes the window at Aurora's start)");
}
/* The first start's disc screen (app_setup.c): its picture (B G R A, the top row first) put into the window by
 * XPutImage before SDL takes it; app_window_blits 1 while it can (the window made, Xlib's calls found, SDL not given the
 * window). A picture the same as the last is not sent again unless the server lost it (Expose). */
int app_window_blits(void) { return early_begin(); }
void app_window_blit(const void *bgra, int w, int h)
{
    if (!s_early || w <= 0 || h <= 0)
        return;
    const size_t n = (size_t)w * (size_t)h;
    if (!s_expose && s_last_pic && s_last_n == n && !memcmp(s_last_pic, bgra, n * 4))
        return;
    XImg img;
    memset(&img, 0, sizeof img);
    img.width = w, img.height = h, img.format = 2 /* ZPixmap */, img.data = (char *)bgra;
    img.byte_order = 0 /* LSBFirst */, img.bitmap_unit = 32, img.bitmap_bit_order = 0, img.bitmap_pad = 32;
    img.depth = XE.DefaultDepth(s_dpy, s_scr), img.bytes_per_line = w * 4, img.bits_per_pixel = 32;
    img.red_mask = 0xFF0000, img.green_mask = 0xFF00, img.blue_mask = 0xFF;
    if (!XE.InitImage(&img))
        return;
    XE.PutImage(s_dpy, s_xwin, s_gc, &img, 0, 0, 0, 0, (unsigned)w, (unsigned)h);
    XE.Flush(s_dpy);
    s_expose = 0;
    if (s_last_n != n) {
        free(s_last_pic);
        s_last_pic = malloc(n * 4);
        s_last_n = s_last_pic ? n : 0;
    }
    if (s_last_pic)
        memcpy(s_last_pic, bgra, n * 4);
}

/* The window's events, taken on the game's thread once a frame and in the waits for Aurora (gfx_config.pump) */
void app_window_pump(void)
{
    signal_close();
    if (!s_xwin)
        return;
    app_hang_pumped();   /* (the hang's clock: app_hang.c) */
    if (s_early) {   /* the disc screen's: its events are this connection's (early_event) */
        s_keys_tap = 0;
        memset(s_dik_tap, 0, sizeof s_dik_tap);
        own_events();
        paste_frame();
        return;
    }
    own_events();
    attach_frame();
    if (atomic_load(&s_attach) != 2)
        return;
    static int said;
    if (!said++)
        app_say("window: SDL (%s) takes the window's input; on display %s at %.2f Hz, scale %.2f", S.GetCurrentVideoDriver(),
                s_display_name, atomic_load(&s_screen_hz), (double)atomic_load(&s_display_scale));
    s_keys_tap = 0;   /* (the taps of the pump before were read in the frame between) */
    memset(s_dik_tap, 0, sizeof s_dik_tap);
    /* One key press a pump: the presses of a batch (Aurora's thread late with its presents) go to the game's frames one
     * after another, each with what came with it before the next press, as they would have come one by one; the rest
     * of a batch waits in the queue for the next frame */
    int pressed = 0;
    for (;;) {
        queued_event q;
        unsigned dropped;
        int got = 0;
        pthread_mutex_lock(&s_q_lock);
        if (s_q_tail != s_q_head) {
            const SDL_Event *e = &s_queue[s_q_tail % QUEUE_SIZE].e;
            if (!(pressed && e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat))
                q = s_queue[s_q_tail++ % QUEUE_SIZE], got = 1;
        }
        dropped = s_q_dropped, s_q_dropped = 0;
        pthread_mutex_unlock(&s_q_lock);
        if (dropped)
            app_say("window: %u of the window's events were dropped (the queue was full)", dropped);
        if (!got)
            break;
        if (q.e.type == SDL_EVENT_KEY_DOWN && !q.e.key.repeat)
            pressed = 1;
        handle(&q);
    }
    paste_frame();
}

/* The mouse for app_input_pointer: where it is in the window (in it and the window focused: 1), the buttons held,
 * and the presses, releases and wheel turns since the last call (then cleared) */
int app_window_mouse(float *x, float *y, int *held, int *pressed, int *released, float *wheel)
{
    *held = s_mouse_held, *pressed = s_mouse_pressed, *released = s_mouse_released, *wheel = s_mouse_wheel;
    s_mouse_pressed = s_mouse_released = 0, s_mouse_wheel = 0;
    if ((!atomic_load(&s_win) && !s_early) || (!s_test_mouse && (!s_focus || !s_mouse_in))) {
        *x = *y = 0;
        return 0;
    }
    *x = s_mouse_x, *y = s_mouse_y;
    return s_mouse_x >= 0 && s_mouse_y >= 0 && s_mouse_x < (float)app_window_width && s_mouse_y < (float)app_window_height;
}

/* the menu's keys (none while the tuning panel takes the keyboard) */
uint32_t app_window_keys(void) { return s_focus && !menu_tune_wants_keys() ? s_keys | s_keys_tap : 0; }
/* a key by its DirectInput code for the input module: while the window has the focus, none while the tuning panel
 * takes the keyboard */
int app_window_key(int dik)
{
    return dik >= 0 && dik < 256 && s_focus && !menu_tune_wants_keys() ? s_dik[dik] | s_dik_tap[dik] : 0;
}

/* ---- the pointer's look (app_input.h; app_cursor.c the images), as app_window.c's: made and set on SDL's thread ---- */
static int s_kind_ask = -1, s_kind_now = -1;
static int s_analog_ask, s_analog_now;
static int s_rest_hidden;
static int s_cursor_log = -1, s_cursor_dpi = -1;
static uint64_t s_frames;
static struct {
    int kind, size, frame, hidden;
} s_look = {-1, -1, -1, -1};
static atomic_int s_cursor_failed;   /* a cursor SDL could not make (kind | size << 8), +1; said on the game's thread */
static SDL_Cursor *s_cursors[APP_CURSOR_COUNT][APP_CURSOR_SIZES][APP_CURSOR_BUSY_FRAMES];   /* SDL's thread's */

static void SDLCALL look_on_sdl(void *user)
{
    const uintptr_t v = (uintptr_t)user;
    const int kind = (int)(v & 0xFF), size = (int)(v >> 8 & 0xF), frame = (int)(v >> 12 & 0xF), hidden = (int)(v >> 16 & 1);
    if (hidden) {
        S.HideCursor();
        return;
    }
    SDL_Cursor **c = &s_cursors[kind][size][frame];
    if (!*c) {
        const app_cursor_image *im = app_cursor_image_of(kind, size, frame);
        SDL_Surface *sf = im ? S.CreateSurfaceFrom(im->size, im->size, SDL_PIXELFORMAT_ARGB8888, (void *)im->argb, im->size * 4) : NULL;
        if (sf) {   /* (the words are 0xAARRGGBB, straight alpha: SDL's ARGB8888) */
            *c = S.CreateColorCursor(sf, im->hot_x, im->hot_y);
            S.DestroySurface(sf);
        }
        if (!*c) {
            atomic_store(&s_cursor_failed, (kind | size << 8) + 1);
            S.ShowCursor();
            return;   /* (the cursor as it was: the system's) */
        }
    }
    S.SetCursor(*c);
    S.ShowCursor();
}

static int window_dpi(void)
{
    if (s_cursor_dpi < 0) {
        const char *e = getenv("APP_CURSOR_DPI");
        s_cursor_dpi = e && atoi(e) > 0 ? atoi(e) : 0;
    }
    if (s_cursor_dpi > 0)
        return s_cursor_dpi;
    const float s = atomic_load(&s_display_scale);
    return s > 0 ? (int)(96.0f * s + 0.5f) : 96;
}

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
    if (atomic_load(&s_attach) != 2)
        return;
    const int failed = atomic_exchange(&s_cursor_failed, 0);
    if (failed)
        app_say("cursor: %s at %d px cannot be made (%s): the system's arrow", app_cursor_name((failed - 1) & 0xFF),
                app_cursor_sizes[(failed - 1) >> 8 & 0xF], S.GetError());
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
    const int size = app_cursor_size_for_dpi(dpi);
    const int frame = kind == APP_CURSOR_BUSY ? (int)((uint64_t)(now_s() * 1000.0) / APP_CURSOR_BUSY_MS % APP_CURSOR_BUSY_FRAMES) : 0;
    if (kind == s_look.kind && size == s_look.size && frame == s_look.frame && hidden == s_look.hidden)
        return;
    const uintptr_t v = (uintptr_t)kind | (uintptr_t)size << 8 | (uintptr_t)frame << 12 | (uintptr_t)hidden << 16;
    if (!S.RunOnMainThread(look_on_sdl, (void *)v, false))
        return;   /* (asked again at the next frame) */
    const int log = s_cursor_log && !(kind == s_look.kind && size == s_look.size && hidden == s_look.hidden);
    s_look.kind = kind, s_look.size = size, s_look.frame = frame, s_look.hidden = hidden;
    if (log)
        app_say("cursor: %s at %d px (DPI %d), %s%s, frame %llu", app_cursor_name(kind), app_cursor_sizes[size], dpi,
                hidden ? "hidden: " : "shown", why, (unsigned long long)s_frames);
}

/* the rest rule (app_core_pointer_rest): over the picture is over this window */
static void rest_check(int pressed)
{
    if (!atomic_load(&s_win))
        return;
    const int hidden = app_core_pointer_rest((int)s_mouse_x, (int)s_mouse_y, s_mouse_in, now_ms(), pressed);
    if (hidden != s_rest_hidden) {
        s_rest_hidden = hidden;
        look_apply();
    }
}

static void look_frame(void)
{
    s_frames++;
    s_kind_now = s_kind_ask, s_kind_ask = -1;
    s_analog_now = s_analog_ask, s_analog_ask = 0;
    rest_check(0);
    look_apply();
}

void app_window_pointer_wanted(int kind)
{
    if (kind < 0 || kind >= APP_CURSOR_COUNT)
        kind = APP_CURSOR_POINTER;
    if (kind == s_pointer_wanted)
        return;
    s_pointer_wanted = kind;
    look_apply();
}
void app_window_pointer_kind(int kind) { s_kind_ask = kind; }
void app_window_pointer_analog(int on) { s_analog_ask |= on; }

/* ---- the window ---- */
void app_window_picture_up(void) {}

/* Options' Monitor (app_window.c): the main screen only here (no row) */
int app_window_displays(int *number, char (*words)[48], int max)
{
    if (max < 1)
        return 0;
    number[0] = 0, snprintf(words[0], 48, "Main");
    return 1;
}

void *app_window_open(void)
{
    if (app_start_no_show_env()) {   /* (RECOMP_NO_SHOW as the process was started: entry_cpu.h) */
        app_say("window: hidden (RECOMP_NO_SHOW): no window on Linux; the picture is Aurora's own, hidden");
        app_report("window", "hidden", "RECOMP_NO_SHOW when the process started: no window of ours on Linux, Aurora's own hidden");
        return NULL;
    }
    /* Under WSL the desktop's display is WSLg's: the Windows desktop of whoever sits at the PC, and a full-screen
     * window there takes its focus. A window is made on it only when asked (PICONET_WSLG=1); a display of the run's
     * own (a test's Xvfb: another display number, WSLg's Wayland not named) is free. The test is the message box's
     * too (entry_cpu.h app_start_wsl_desktop). */
    if (app_start_wsl_desktop()) {
        const char *dpy = getenv("DISPLAY");
        app_say("window: WSL's desktop display (DISPLAY %s): no window there unless PICONET_WSLG=1; the picture stays hidden",
                dpy ? dpy : "not set");
        app_report("window", "hidden", "WSL's desktop display (DISPLAY %s): no window there unless PICONET_WSLG=1", dpy ? dpy : "not set");
        return NULL;
    }
    void *x11 = dlopen("libX11.so.6", RTLD_NOW | RTLD_GLOBAL);
#define XF(field, name) \
    if (!x11 || !(*(void **)&X.field = dlsym(x11, name))) return app_say("window: no libX11 (%s): the picture stays hidden", name), \
        app_report("window", "hidden", "no libX11 (%s)", name), NULL
    XF(OpenDisplay, "XOpenDisplay");
    XF(DefaultScreen, "XDefaultScreen");
    XF(RootWindow, "XRootWindow");
    XF(DisplayWidth, "XDisplayWidth");
    XF(DisplayHeight, "XDisplayHeight");
    XF(BlackPixel, "XBlackPixel");
    XF(CreateSimpleWindow, "XCreateSimpleWindow");
    XF(StoreName, "XStoreName");
    XF(InternAtom, "XInternAtom");
    XF(ChangeProperty, "XChangeProperty");
    XF(SetWMProtocols, "XSetWMProtocols");
    XF(MapWindow, "XMapWindow");
    XF(Sync, "XSync");
    XF(Pending, "XPending");
    XF(NextEvent, "XNextEvent");
    XF(SendEvent, "XSendEvent");
    XF(MoveResizeWindow, "XMoveResizeWindow");
    XF(TranslateCoordinates, "XTranslateCoordinates");
    XF(GetGeometry, "XGetGeometry");
    XF(ConnectionNumber, "XConnectionNumber");
#undef XF
    /* the disc screen's picture and input, and drops (above): optional, the window works without them */
    s_xe_ok = 1;
#define XO(field, name) if (!(*(void **)&XE.field = dlsym(x11, name))) s_xe_ok = 0
    XO(SelectInput, "XSelectInput");
    XO(CreateGC, "XCreateGC");
    XO(FreeGC, "XFreeGC");
    XO(InitImage, "XInitImage");
    XO(PutImage, "XPutImage");
    XO(Flush, "XFlush");
    XO(DefaultDepth, "XDefaultDepth");
    XO(LookupString, "XLookupString");
    XO(LookupKeysym, "XLookupKeysym");
    XO(GetInputFocus, "XGetInputFocus");
    XO(ConvertSelection, "XConvertSelection");
    XO(GetWindowProperty, "XGetWindowProperty");
    XO(Free, "XFree");
#undef XO
    if (!s_xe_ok)
        app_say("window: libX11 lacks a call the disc screen and drops need: neither is in the window");
    const char *driver = getenv("SDL_VIDEO_DRIVER");
    if (driver && *driver && strcmp(driver, "x11"))
        app_say("window: SDL_VIDEO_DRIVER=%s: Aurora draws into the window only through X11 (XWayland on Wayland)", driver);
    else
        setenv("SDL_VIDEO_DRIVER", "x11", 1);   /* (Aurora's SDL: the window's input is X's) */
    /* the program ends at its window's close (app_window_closed), not at SDL's quit for its last window: Aurora's own
     * window is hidden, so SDL counts this one as the last and would stop Aurora first */
    setenv(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0", 1);
    s_dpy = X.OpenDisplay(NULL);
    if (!s_dpy) {
        app_say("window: no X display (DISPLAY %s): the picture stays hidden", getenv("DISPLAY") ? getenv("DISPLAY") : "not set");
        app_report("window", "hidden", "no X display (DISPLAY %s)", getenv("DISPLAY") ? getenv("DISPLAY") : "not set");
        return NULL;
    }
    const int screen = X.DefaultScreen(s_dpy);
    s_scr = screen;
    int x, y, w, h;
    primary_monitor(screen, &x, &y, &w, &h);
    app_settings st;   /* Display mode (settings.json, read before the window: app_main.c); APP_WINDOW_MODE a test's */
    memset(&st, 0, sizeof st);
    if (app_settings_on())
        app_settings_get(&st);
    if (getenv("APP_WINDOW_MODE"))
        st.window_mode = atoi(getenv("APP_WINDOW_MODE")) != 0;
    if (st.window_place_kept)
        memcpy(s_place, st.window_place, sizeof s_place), memcpy(s_place_saved, s_place, sizeof s_place), s_place_kept = 1;
    if (st.window_mode) {
        int r[4];
        windowed_place(r);
        x = r[0], y = r[1], w = r[2], h = r[3];
        s_windowed = 1;
    }
    s_xwin = X.CreateSimpleWindow(s_dpy, X.RootWindow(s_dpy, screen), x, y, (unsigned)w, (unsigned)h, 0,
                                  X.BlackPixel(s_dpy, screen), X.BlackPixel(s_dpy, screen));   /* black until Aurora's picture */
    if (!s_xwin) {
        app_say("window: XCreateSimpleWindow failed");
        app_report("window", "none", "XCreateSimpleWindow failed");
        return NULL;
    }
    const char *title = app_window_title && *app_window_title ? app_window_title : "Piconet";
    X.StoreName(s_dpy, s_xwin, title);
    X.ChangeProperty(s_dpy, s_xwin, X.InternAtom(s_dpy, "_NET_WM_NAME", 0), X.InternAtom(s_dpy, "UTF8_STRING", 0), 8,
                     X_PROP_REPLACE, (const unsigned char *)title, (int)strlen(title));
    static const char wm_class[] = "piconet\0Piconet";   /* WM_CLASS: instance, class */
    X.ChangeProperty(s_dpy, s_xwin, X.InternAtom(s_dpy, "WM_CLASS", 0), X_STRING, 8, X_PROP_REPLACE,
                     (const unsigned char *)wm_class, (int)sizeof wm_class);
    const long pid = (long)getpid();
    X.ChangeProperty(s_dpy, s_xwin, X.InternAtom(s_dpy, "_NET_WM_PID", 0), X_CARDINAL, 32, X_PROP_REPLACE,
                     (const unsigned char *)&pid, 1);
    /* Borderless over the whole monitor: the window manager's full screen and no decorations (as SDL's own borderless
     * full screen sets them before the map); Windowed: decorated, no state */
    decorations(s_windowed);
    if (!s_windowed) {
        const long full = (long)X.InternAtom(s_dpy, "_NET_WM_STATE_FULLSCREEN", 0);
        X.ChangeProperty(s_dpy, s_xwin, X.InternAtom(s_dpy, "_NET_WM_STATE", 0), X_ATOM, 32, X_PROP_REPLACE,
                         (const unsigned char *)&full, 1);
    }
    s_wm_delete = X.InternAtom(s_dpy, "WM_DELETE_WINDOW", 0);   /* the close: to this connection (own_events) */
    X.SetWMProtocols(s_dpy, s_xwin, &s_wm_delete, 1);
    if (s_xe_ok) {
        static const char *const names[] = {"CLIPBOARD", "UTF8_STRING", "PICONET_CLIP", "XdndAware", "XdndEnter", "XdndPosition",
                                            "XdndStatus", "XdndLeave", "XdndDrop", "XdndFinished", "XdndSelection",
                                            "XdndActionCopy", "text/uri-list", "PICONET_DND"};
        XAtom *a[] = {&XD.clipboard, &XD.utf8, &XD.clip_prop, &XD.aware, &XD.enter, &XD.position, &XD.status, &XD.leave,
                      &XD.drop, &XD.finished, &XD.selection, &XD.copy, &XD.uri_list, &XD.dnd_prop};
        for (size_t i = 0; i < sizeof a / sizeof a[0]; i++)
            *a[i] = X.InternAtom(s_dpy, names[i], 0);
        const long version = 5;   /* drops taken (XDND 5): the messages come to this connection (above) */
        X.ChangeProperty(s_dpy, s_xwin, XD.aware, X_ATOM, 32, X_PROP_REPLACE, (const unsigned char *)&version, 1);
    }
    X.MapWindow(s_dpy, s_xwin);
    X.Sync(s_dpy, 0);   /* (made on the server before Aurora's surface takes it) */
    /* the hang's watch (app_hang.c): it reads the close waiting on this connection without taking it, so a close the
     * game's thread never takes still ends the program */
    app_hang_linux_start(X.ConnectionNumber(s_dpy), s_xwin, s_wm_delete);
    app_window_linux_shown();
    app_window_width = w, app_window_height = h;
    menu_tune_display(w, h);
    app_say("window: %dx%d at %d,%d (X window 0x%lx on %s), Display mode %s", w, h, x, y, s_xwin, getenv("DISPLAY") ? getenv("DISPLAY") : "?",
            s_windowed ? "Windowed" : "Borderless");
    mui_clipboard_get = clip_get, mui_clipboard_set = clip_set;   /* the menu's fields' Ctrl+C, X, V */
    app_report("window", "shown", "an X display (DISPLAY %s); %dx%d; Display mode %s (%s); its events on the game's thread",
               getenv("DISPLAY") ? getenv("DISPLAY") : "?", w, h, s_windowed ? "Windowed" : "Borderless",
               getenv("APP_WINDOW_MODE") ? "APP_WINDOW_MODE" : "settings.json");
    return (void *)(uintptr_t)s_xwin;
}

extern void (*app_window_drop_to)(const char *utf8);
void app_window_post_drop(const char *utf8)
{
    if (app_window_drop_to)
        app_window_drop_to(utf8);
}

/* A test's mouse (the menu script's pointer, app_menu.c): at (fx, fy) of the picture, the buttons held (bit 0 left,
 * bit 1 right) and the wheel's notches: SDL events pushed for the program's own window (SDL_PushEvent), taken through
 * the same watch and queue as the system's. Never the real pointer. From the first call on the pointer reads them. */
void app_window_test_mouse(float fx, float fy, int buttons, int wheel)
{
    static int held, was_x = -1, was_y = -1;
    const SDL_WindowID id = atomic_load(&s_win_id);
    if (!id)
        return;
    s_test_mouse = 1;
    float x0, y0, pw, ph;
    picture_rect(&x0, &y0, &pw, &ph);
    const float x = (float)(int)(x0 + fx * pw), y = (float)(int)(y0 + fy * ph);
    SDL_Event e;
    if ((int)x != was_x || (int)y != was_y) {
        memset(&e, 0, sizeof e);
        e.motion.type = SDL_EVENT_MOUSE_MOTION, e.motion.windowID = id, e.motion.x = x, e.motion.y = y;
        S.PushEvent(&e);
    }
    was_x = (int)x, was_y = (int)y;
    for (int b = 0; b < 3; b++)
        if ((buttons ^ held) >> b & 1) {
            memset(&e, 0, sizeof e);
            e.button.type = buttons >> b & 1 ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            e.button.windowID = id, e.button.button = b == 2 ? SDL_BUTTON_MIDDLE : b ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
            e.button.down = (buttons >> b & 1) != 0, e.button.clicks = 1, e.button.x = x, e.button.y = y;
            S.PushEvent(&e);
        }
    held = buttons;
    if (wheel) {
        memset(&e, 0, sizeof e);
        e.wheel.type = SDL_EVENT_MOUSE_WHEEL, e.wheel.windowID = id, e.wheel.y = (float)wheel;
        e.wheel.direction = SDL_MOUSEWHEEL_NORMAL, e.wheel.mouse_x = x, e.wheel.mouse_y = y;
        S.PushEvent(&e);
    }
}

/* A test's key (a menu script's wkey / wtype, app_menu.c): the events SDL makes for a key of the player's keyboard,
 * KEY_DOWN, TEXT_INPUT (the character it types: `ch`, else the key's own) and KEY_UP, pushed for the program's own
 * window as the test mouse's are (the event watch takes them, the pump handles them). `code` an SDL key code
 * (app_window_test_key_code); `mods` SDL's shift / ctrl (MUI_MOD_SHIFT 1, MUI_MOD_CTRL 2). */
int app_window_test_key_code(const char *name)
{
    static const struct { const char *name; int key; } keys[] = {
        {"left", SDLK_LEFT}, {"right", SDLK_RIGHT}, {"up", SDLK_UP}, {"down", SDLK_DOWN}, {"home", SDLK_HOME},
        {"end", SDLK_END}, {"bksp", SDLK_BACKSPACE}, {"del", SDLK_DELETE}, {"enter", SDLK_RETURN},
        {"esc", SDLK_ESCAPE}, {"tab", SDLK_TAB}, {"pgup", SDLK_PAGEUP}, {"pgdn", SDLK_PAGEDOWN}, {"space", SDLK_SPACE}};
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++)
        if (!strcmp(name, keys[i].name))
            return keys[i].key;
    const int c = name[0] && !name[1] ? (unsigned char)name[0] : 0;
    if (c >= 'A' && c <= 'Z')
        return c - 'A' + 'a';
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '.' || c == ',' ? c : 0;
}
static SDL_Scancode test_scan(int key)
{
    if (key >= 'a' && key <= 'z')
        return (SDL_Scancode)(SDL_SCANCODE_A + (key - 'a'));
    if (key >= '1' && key <= '9')
        return (SDL_Scancode)(SDL_SCANCODE_1 + (key - '1'));
    switch (key) {
    case '0': return SDL_SCANCODE_0;
    case ' ': return SDL_SCANCODE_SPACE;
    case '-': return SDL_SCANCODE_MINUS;
    case '.': return SDL_SCANCODE_PERIOD;
    case ',': return SDL_SCANCODE_COMMA;
    case SDLK_LEFT: return SDL_SCANCODE_LEFT;
    case SDLK_RIGHT: return SDL_SCANCODE_RIGHT;
    case SDLK_UP: return SDL_SCANCODE_UP;
    case SDLK_DOWN: return SDL_SCANCODE_DOWN;
    case SDLK_HOME: return SDL_SCANCODE_HOME;
    case SDLK_END: return SDL_SCANCODE_END;
    case SDLK_BACKSPACE: return SDL_SCANCODE_BACKSPACE;
    case SDLK_DELETE: return SDL_SCANCODE_DELETE;
    case SDLK_RETURN: return SDL_SCANCODE_RETURN;
    case SDLK_ESCAPE: return SDL_SCANCODE_ESCAPE;
    case SDLK_TAB: return SDL_SCANCODE_TAB;
    case SDLK_PAGEUP: return SDL_SCANCODE_PAGEUP;
    case SDLK_PAGEDOWN: return SDL_SCANCODE_PAGEDOWN;
    default: return SDL_SCANCODE_UNKNOWN;
    }
}
void app_window_test_key(int code, int mods, int ch)
{
    const SDL_WindowID id = atomic_load(&s_win_id);
    if (!id || !code)
        return;
    static char texts[16][8];   /* (the event watch copies a text at the push; a few kept all the same) */
    static int next;
    const SDL_Keymod m = (SDL_Keymod)((mods & 1 ? SDL_KMOD_LSHIFT : 0) | (mods & 2 ? SDL_KMOD_LCTRL : 0));
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.key.type = SDL_EVENT_KEY_DOWN, e.key.windowID = id, e.key.key = (SDL_Keycode)code, e.key.scancode = test_scan(code);
    e.key.mod = m, e.key.down = true;
    S.PushEvent(&e);
    if (!ch && !(mods & 2))
        ch = (code >= 'a' && code <= 'z') || (code >= '0' && code <= '9') || code == ' ' ? code : 0;
    if (ch) {
        char *t = texts[next++ & 15];
        t[0] = (char)ch, t[1] = 0;
        memset(&e, 0, sizeof e);
        e.text.type = SDL_EVENT_TEXT_INPUT, e.text.windowID = id, e.text.text = t;
        S.PushEvent(&e);
    }
    memset(&e, 0, sizeof e);
    e.key.type = SDL_EVENT_KEY_UP, e.key.windowID = id, e.key.key = (SDL_Keycode)code, e.key.scancode = test_scan(code);
    e.key.mod = m, e.key.down = false;
    S.PushEvent(&e);
}

/* ---- The driver's input (app_driver.h; handbook/driver.md): the events SDL makes for a keyboard, a typing and a
 * mouse, put straight into the queue the event watch fills (s_queue), on the game's thread at the driver's place in the
 * frame: the next pump takes them as it takes a player's (one key press a pump, as for a batch of SDL's). Never SDL's
 * own queue, never the X server's input; the modifiers are the driver's own keys. ---- */
#define K(name, vk, scan, ext, sdlk, sdlscan) {sdlk, sdlscan},
static const struct { SDL_Keycode key; SDL_Scancode scan; } s_drv_keys[] = {APP_DRIVER_KEYS};
#undef K
enum { DRV_KEYS = sizeof s_drv_keys / sizeof s_drv_keys[0] };
static uint8_t s_drv_down[DRV_KEYS];
static void drv_push(const SDL_Event *e, const char *text, size_t n)
{
    pthread_mutex_lock(&s_q_lock);
    if (s_q_head - s_q_tail < QUEUE_SIZE) {
        queued_event *q = &s_queue[s_q_head % QUEUE_SIZE];
        q->e = *e;
        q->text[0] = 0;
        if (text) {
            n = n < sizeof q->text - 1 ? n : sizeof q->text - 1;
            memcpy(q->text, text, n), q->text[n] = 0;
        }
        s_q_head++;
    } else
        s_q_dropped++;
    pthread_mutex_unlock(&s_q_lock);
}
static SDL_Keymod drv_mods(void)
{
    return (SDL_Keymod)((s_drv_down[APP_DRIVER_KEY_SHIFT] ? SDL_KMOD_LSHIFT : 0) | (s_drv_down[APP_DRIVER_KEY_CTRL] ? SDL_KMOD_LCTRL : 0) |
                        (s_drv_down[APP_DRIVER_KEY_ALT] ? SDL_KMOD_LALT : 0));
}
int app_window_driver_key(int key, int down)
{
    if (!s_xwin || key < 0 || key >= DRV_KEYS)
        return -1;
    const int was = s_drv_down[key];
    s_drv_down[key] = (uint8_t)(down != 0);
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.key.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    e.key.windowID = atomic_load(&s_win_id), e.key.key = s_drv_keys[key].key, e.key.scancode = s_drv_keys[key].scan;
    e.key.mod = drv_mods(), e.key.down = down != 0, e.key.repeat = down && was;
    drv_push(&e, NULL, 0);
    return 0;
}
int app_window_driver_text(const char *utf8, size_t n)
{
    if (!s_xwin)
        return -1;
    for (size_t i = 0; i < n;) {   /* (one event a code point, as the Windows window gets one WM_CHAR a character) */
        size_t k = 1;
        while (i + k < n && ((unsigned char)utf8[i + k] & 0xC0) == 0x80)
            k++;
        SDL_Event e;
        memset(&e, 0, sizeof e);
        e.text.type = SDL_EVENT_TEXT_INPUT, e.text.windowID = atomic_load(&s_win_id);
        drv_push(&e, utf8 + i, k);
        i += k;
    }
    return 0;
}
int app_window_driver_mouse(int has_x, float fx, int has_y, float fy, int has_buttons, unsigned buttons, int wheel, int leave)
{
    static int held;
    static float last_fx = 0.5f, last_fy = 0.5f, x = -1, y = -1;
    if (!s_xwin)
        return -1;
    const SDL_WindowID id = atomic_load(&s_win_id);
    SDL_Event e;
    if (leave) {
        memset(&e, 0, sizeof e);
        e.window.type = SDL_EVENT_WINDOW_MOUSE_LEAVE, e.window.windowID = id;
        drv_push(&e, NULL, 0);
        x = y = -1;
        return 0;
    }
    if (has_x)
        last_fx = fx;
    if (has_y)
        last_fy = fy;
    float x0, y0, pw, ph;
    picture_rect(&x0, &y0, &pw, &ph);
    float nx = (float)(int)(x0 + last_fx * pw), ny = (float)(int)(y0 + last_fy * ph);
    nx = nx >= (float)app_window_width ? (float)app_window_width - 1 : nx;   /* (1.0: the last pixel, still in it) */
    ny = ny >= (float)app_window_height ? (float)app_window_height - 1 : ny;
    if (nx != x || ny != y) {
        memset(&e, 0, sizeof e);
        e.motion.type = SDL_EVENT_MOUSE_MOTION, e.motion.windowID = id, e.motion.x = nx, e.motion.y = ny;
        drv_push(&e, NULL, 0);
    }
    x = nx, y = ny;
    const int b = has_buttons ? (int)buttons : held;
    for (int k = 0; k < 3; k++)
        if ((b ^ held) >> k & 1) {
            memset(&e, 0, sizeof e);
            e.button.type = b >> k & 1 ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            e.button.windowID = id, e.button.button = k == 2 ? SDL_BUTTON_MIDDLE : k ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
            e.button.down = (b >> k & 1) != 0, e.button.clicks = 1, e.button.x = nx, e.button.y = ny;
            drv_push(&e, NULL, 0);
        }
    held = b;
    if (wheel) {
        memset(&e, 0, sizeof e);
        e.wheel.type = SDL_EVENT_MOUSE_WHEEL, e.wheel.windowID = id, e.wheel.y = (float)wheel;
        e.wheel.direction = SDL_MOUSEWHEEL_NORMAL, e.wheel.mouse_x = nx, e.wheel.mouse_y = ny;
        drv_push(&e, NULL, 0);
    }
    return 0;
}
int app_window_driver_focus(void)
{
    if (!s_xwin)
        return -1;
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.window.type = SDL_EVENT_WINDOW_FOCUS_GAINED, e.window.windowID = atomic_load(&s_win_id);
    drv_push(&e, NULL, 0);
    return 0;
}
int app_window_driver_close(void)
{
    if (!s_xwin)
        return -1;
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.window.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED, e.window.windowID = atomic_load(&s_win_id);
    drv_push(&e, NULL, 0);
    return 0;
}

/* The refresh rate of the window's display (SDL's current mode), 0 when not known */
/* (a test's APP_TEST_SCREEN_HZ=N: the screen said to run at N Hz; driver/SWITCHES.md) */
static double sdl_test_screen_hz(void)
{
    static int said;
    const int hz = app_start_test_screen_hz();
    if (hz > 0 && !said)
        said = 1, app_say("window: APP_TEST_SCREEN_HZ: the screen said to run at %d Hz (a test's)", hz);
    return hz;
}
double app_window_screen_hz(void)
{
    if (sdl_test_screen_hz() > 0)
        return sdl_test_screen_hz();
    const double hz = atomic_load(&s_screen_hz);
    static double said;
    if (hz > 0 && hz != said) {
        said = hz;
        app_say("window: on %s at %.2f Hz", s_display_name, hz);
    }
    return hz;
}

/* ---- the pace, as Windows' (59.94 a second; a stall starts it again from now) ---- */
static double s_pace_next;
/* (FIELD_PACED needs nothing here: from 0 the next pace's deadline is now, so a pace after a paced field never waits) */
void app_window_pace_restart(int field_paced) { (void)field_paced; s_pace_next = 0; }
static uint64_t s_pace_waited_ns;
static app_pace_stats s_pace;   /* (app_pace.h: only its measure; no margin, no spin here) */
void app_window_pace_say(void) { app_pace_say(&s_pace, "nanosleep until the field, no spin"); }
uint64_t app_window_pace_waited_ns(void) { return s_pace_waited_ns; }

void app_window_frame(int paced)
{
    signal_close();   /* (a run with no window takes no messages: here) */
    if (s_xwin)
        test_toggle(), app_window_pump();
    app_window_linux_screenshot_frame();
    if (s_xwin) {
        look_frame();
        text_frame();
    }
    if (paced)
        return;
    const double now = now_s(), field = 1001.0 / 60000.0;
    s_pace_next = s_pace_next == 0 || now - (s_pace_next + field) > 4 * field ? now : s_pace_next + field;
    if (s_pace_next > now) {
        const double left = s_pace_next - now;
        struct timespec d = {(time_t)left, (long)((left - (double)(time_t)left) * 1e9)};
        nanosleep(&d, NULL);
        const double woke = now_s();
        s_pace_waited_ns += (uint64_t)((woke - now) * 1e9);
        app_pace_woke(&s_pace, (woke - s_pace_next) * 1e6);   /* (no spin: the wake's lateness is the field's) */
        app_pace_ended(&s_pace, 0, (woke - s_pace_next) * 1e6);
    }
}
#endif
