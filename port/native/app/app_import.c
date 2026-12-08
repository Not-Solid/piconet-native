/* app_import.c: the system's side of the emblem imports (menu/menu_emblem_import.h, README "Emblems: imports"): the
 * clipboard's picture through aurora-present's SDL (looked up in the library that carries it, called in the host
 * library's convention: sim_os.h SIM_HOSTCALL), the system's open dialog, and the program's files opened with it
 * (app_open.h handlers for .png, .jpg, .jpeg and .gci).
 *
 *   clipboard  SDL_GetClipboardData("image/png"): Windows' registered "PNG" format, the one browsers and the Snipping
 *              Tool put there (SDL's video is Aurora's; its own window stays hidden). EMBLEM_TEST_CLIPBOARD=FILE reads
 *              FILE instead (tests: the system's clipboard is the owner's).
 *   browse     the system's open dialog (app_dialog.cpp, the one STORAGE uses) with a PNG / JPG filter (and the game's
 *              .gci), its answer taken by eimp_frame. EMBLEM_TEST_BROWSE=FILE answers FILE instead (tests: no dialog is
 *              ever shown by an agent's run).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#include "app_open.h"
#include "app_paths.h"
#include "app_rt.h"
#include "sim_os.h"
#include "menu_emblem_import.h"

extern const char *app_sound_library;   /* the library that carries SDL3 (app_main.c, from --aurora) */

static void *sdl_fn(const char *name)
{
#ifdef _WIN32
    HMODULE lib = GetModuleHandleA("SDL3.dll");   /* aurora-present.dll's own */
    return lib ? (void *)GetProcAddress(lib, name) : NULL;
#else
    void *lib = app_sound_library ? dlopen(app_sound_library, RTLD_NOW | RTLD_LOCAL | RTLD_NOLOAD) : NULL;
    return lib ? dlsym(lib, name) : NULL;
#endif
}

static int read_test_file(const char *path, uint8_t **out, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = size > 0 ? malloc((size_t)size) : NULL;
    const int ok = b && fread(b, 1, (size_t)size, f) == (size_t)size;
    fclose(f);
    if (!ok) {
        free(b);
        return -1;
    }
    *out = b, *n = (size_t)size;
    return 0;
}

static int clipboard(uint8_t **out, size_t *n)
{
    *out = NULL, *n = 0;
    const char *t = getenv("EMBLEM_TEST_CLIPBOARD");
    if (t && *t)
        return read_test_file(t, out, n);
#ifndef _WIN32
    /* Linux: SDL's clipboard is read on SDL's thread (Aurora's: X's selection is answered by its event pump), which
     * the program's window asked when Ctrl+V went down; this read takes what came (app_window_sdl.c) */
    int app_window_clipboard_png(uint8_t **bytes, size_t *size);
    int app_window_shown(void);
    if (app_window_shown())
        return app_window_clipboard_png(out, n);
#endif
    bool (SIM_HOSTCALL *has)(const char *) = (bool (SIM_HOSTCALL *)(const char *))sdl_fn("SDL_HasClipboardData");
    void *(SIM_HOSTCALL *get)(const char *, size_t *) = (void *(SIM_HOSTCALL *)(const char *, size_t *))sdl_fn("SDL_GetClipboardData");
    void (SIM_HOSTCALL *release)(void *) = (void (SIM_HOSTCALL *)(void *))sdl_fn("SDL_free");
    if (!has || !get || !release) {
        app_say("emblem: no SDL clipboard: nothing pasted");
        return -1;
    }
    if (!has("image/png"))
        return -1;
    size_t size = 0;
    void *d = get("image/png", &size);
    if (!d || !size || size > EIMP_FILE_MAX) {
        if (d)
            release(d);
        return -1;
    }
    uint8_t *b = malloc(size);
    if (b)
        memcpy(b, d, size);
    release(d);
    if (!b)
        return -1;
    *out = b, *n = size;
    return 0;
}

/* the system's open dialog: app_dialog.cpp's, with a picture / .gci filter, in the Emblems folder */
int app_dialog_open(int folder, const char *start);   /* app_dialog.cpp */
int app_dialog_take(char *out, size_t n);
static const char *s_test_browse;   /* EMBLEM_TEST_BROWSE's file, answered at the next take */

static int browse(void)
{
    const char *t = getenv("EMBLEM_TEST_BROWSE");
    if (t && *t) {
        s_test_browse = t;
        return 0;
    }
    return app_dialog_open(2, NULL) == 0 ? 0 : -1;   /* (it opens in the Emblems folder: app_dialog.cpp KindOf) */
}

static int browse_take(char *out, size_t n)
{
    if (s_test_browse) {
        snprintf(out, n, "%s", s_test_browse);
        s_test_browse = NULL;
        return 1;
    }
    return app_dialog_take(out, n);
}

static int open_file(const char *path)   /* (UTF-8: app_open.c reads the command line's wide form) */
{
    eimp_offer_path(path, "open");
    return 0;
}

void app_import_start(void)
{
    eimp_hooks(clipboard, browse, browse_take);
    app_open_handler(".png", open_file);
    app_open_handler(".jpg", open_file);
    app_open_handler(".jpeg", open_file);
    app_open_handler(".gci", open_file);
}
