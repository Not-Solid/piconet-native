/* app_cursor.h: Piconet's cursor set in the program. The images are app/cursors/set (make_cursors.py draws them;
 * hotspots.txt is its table), made into C data at build time by tools/mkcursors.py (app_cursor_data.c in the build's
 * folder): no file is read for them at run time. The kinds are enum app_cursor (app_input.h); the window shows them
 * (app_window.c). Nothing here keeps state: the window keeps what it made.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_CURSOR_H
#define APP_CURSOR_H
#include <stdint.h>

/* one image of one cursor at one size (tools/mkcursors.py's table) */
typedef struct {
    const char *name;        /* hotspots.txt's name ("pointer", "pointer_active", ...; "busy_f1".."busy_f3" the frames) */
    uint16_t size;           /* 64, 96 or 128: the 100, 150 and 200 % sizes, square */
    uint16_t hot_x, hot_y;   /* the hotspot, pixels from the top left */
    const uint32_t *argb;    /* size * size words 0xAARRGGBB, straight alpha, the top row first */
} app_cursor_image;
extern const app_cursor_image app_cursor_images[];   /* app_cursor_data.c (generated) */
extern const int app_cursor_image_count;

#define APP_CURSOR_SIZES 3
#define APP_CURSOR_SIZE_MAX 128                        /* the largest size: app_cursor_sizes' last; the Windows mask's bound */
extern const int app_cursor_sizes[APP_CURSOR_SIZES];   /* 64, 96, 128: 2x the system's 32 at 100 % (owner 11-15) */
#define APP_CURSOR_BUSY_FRAMES 4
#define APP_CURSOR_BUSY_MS 110                         /* each busy frame's time, in a loop */

/* the kind's name, as the images name it ("pointer", ...); "none" for APP_CURSOR_NONE, "?" outside the enum */
const char *app_cursor_name(int kind);
/* the size index (into app_cursor_sizes) for a window's DPI: 96 (100 %) the 64 px, 144 (150 %) 96, 192 (200 %) 128;
 * any other DPI the nearest of them to 64 * dpi / 96 (a tie the larger) */
int app_cursor_size_for_dpi(int dpi);
/* the image of a kind at a size index, frame 0..APP_CURSOR_BUSY_FRAMES-1 for APP_CURSOR_BUSY (others: frame 0);
 * NULL for APP_CURSOR_NONE or a kind with no image */
const app_cursor_image *app_cursor_image_of(int kind, int size_index, int frame);
/* how many of the enum's kinds (APP_CURSOR_POINTER..COUNT-1) lack an image at some size or frame; the first is named */
int app_cursor_missing(const char **first);

#ifdef _WIN32
/* An HCURSOR of the image (CreateIconIndirect: a 32-bit top-down DIB section of the straight-alpha pixels and an
 * all-zero mask), NULL on failure; DestroyCursor it when done */
void *app_cursor_win_make(const app_cursor_image *im);
#endif

#endif
