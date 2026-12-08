/* app_cursor.c: Piconet's cursor set (app_cursor.h): the kinds' images among the embedded ones, the size for a DPI,
 * and on Windows an HCURSOR made from an image.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdlib.h>
#include <string.h>

#include "app_cursor.h"
#include "app_input.h"

const int app_cursor_sizes[APP_CURSOR_SIZES] = {64, 96, APP_CURSOR_SIZE_MAX};

/* enum app_cursor's order (app_input.h): the images' names */
static const char *const k_names[APP_CURSOR_COUNT] = {
    "none", "pointer",
    "pointer_active", "text", "not_allowed", "busy", "grab", "grabbing",
    "cross", "eyedropper", "rotate", "scale_ew", "scale_ns", "scale_nwse", "scale_nesw",
    "zoom_in", "zoom_out", "orbit",
    "cross_ticks", "add_point", "remove_point", "move_axis_x", "move_axis_y", "move_height", "curve_handle",
    "pan", "select_box", "select_add", "select_remove", "snap", "measure",
    "scrub", "trim_in", "trim_out", "split", "keyframe_add", "target_pick", "speed_drag", "bookmark", "slip",
    "free_cam",
};
_Static_assert(sizeof k_names / sizeof k_names[0] == APP_CURSOR_COUNT, "a name for every kind");

const char *app_cursor_name(int kind) { return kind >= 0 && kind < APP_CURSOR_COUNT ? k_names[kind] : "?"; }

int app_cursor_size_for_dpi(int dpi)
{
    const int want = app_cursor_sizes[0] * (dpi > 0 ? dpi : 96);   /* the size wanted, times 96 (100 %: the first) */
    int best = 0;
    for (int i = 1; i < APP_CURSOR_SIZES; i++)
        if (abs(app_cursor_sizes[i] * 96 - want) <= abs(app_cursor_sizes[best] * 96 - want))
            best = i;
    return best;
}

const app_cursor_image *app_cursor_image_of(int kind, int size_index, int frame)
{
    if (kind <= APP_CURSOR_NONE || kind >= APP_CURSOR_COUNT || size_index < 0 || size_index >= APP_CURSOR_SIZES)
        return NULL;
    char name[32];
    const char *want = k_names[kind];
    if (kind == APP_CURSOR_BUSY && frame > 0 && frame < APP_CURSOR_BUSY_FRAMES) {
        memcpy(name, "busy_f0", 8);
        name[6] = (char)('0' + frame);
        want = name;
    }
    const int size = app_cursor_sizes[size_index];
    for (int i = 0; i < app_cursor_image_count; i++)
        if (app_cursor_images[i].size == size && !strcmp(app_cursor_images[i].name, want))
            return &app_cursor_images[i];
    return NULL;
}

int app_cursor_missing(const char **first)
{
    int n = 0;
    for (int k = APP_CURSOR_POINTER; k < APP_CURSOR_COUNT; k++)
        for (int s = 0; s < APP_CURSOR_SIZES; s++)
            for (int f = 0; f < (k == APP_CURSOR_BUSY ? APP_CURSOR_BUSY_FRAMES : 1); f++)
                if (!app_cursor_image_of(k, s, f)) {
                    if (!n && first)
                        *first = k_names[k];
                    n++;
                }
    return n;
}

#ifdef _WIN32
#include <windows.h>

void *app_cursor_win_make(const app_cursor_image *im)
{
    if (!im)
        return NULL;
    const int n = im->size;
    BITMAPV5HEADER h;
    memset(&h, 0, sizeof h);
    h.bV5Size = sizeof h;
    h.bV5Width = n, h.bV5Height = -n;   /* top-down: the images' row order */
    h.bV5Planes = 1, h.bV5BitCount = 32, h.bV5Compression = BI_BITFIELDS;
    h.bV5RedMask = 0x00FF0000u, h.bV5GreenMask = 0x0000FF00u, h.bV5BlueMask = 0x000000FFu, h.bV5AlphaMask = 0xFF000000u;
    void *bits = NULL;
    HDC dc = GetDC(NULL);
    HBITMAP colour = CreateDIBSection(dc, (BITMAPINFO *)&h, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, dc);
    if (!colour || !bits) {
        if (colour)
            DeleteObject(colour);
        return NULL;
    }
    memcpy(bits, im->argb, (size_t)n * (size_t)n * 4);   /* 0xAARRGGBB little-endian: the DIB's B, G, R, A bytes */
    enum { MASK_MAX = APP_CURSOR_SIZE_MAX };              /* the largest mask: 128 rows of 128 bits (rows WORD-aligned,
                                                             16 bytes: no padding), the 200 % size */
    static const uint8_t zeros[MASK_MAX * MASK_MAX / 8];
    HBITMAP mask = n <= MASK_MAX ? CreateBitmap(n, n, 1, 1, zeros) : NULL;   /* all zero: the colour bitmap's alpha decides */
    ICONINFO ii;
    memset(&ii, 0, sizeof ii);
    ii.fIcon = FALSE, ii.xHotspot = im->hot_x, ii.yHotspot = im->hot_y, ii.hbmMask = mask, ii.hbmColor = colour;
    HCURSOR c = mask ? (HCURSOR)CreateIconIndirect(&ii) : NULL;   /* (it copies both bitmaps) */
    if (mask)
        DeleteObject(mask);
    DeleteObject(colour);
    return c;
}
#endif
