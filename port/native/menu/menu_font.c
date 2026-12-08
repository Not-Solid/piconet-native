/* menu_font.c: the two Saira faces as signed distance fields in one I8 texture (stb_truetype's SDF), for words drawn
 * at any size and slant in 3D. Saira is the OFL font of the launcher's assets, read unchanged from its file.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif
#include "menu_internal.h"

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#include "third_party/stb_truetype.h"
#pragma clang diagnostic pop

#define ATLAS_W 1024                /* (GX takes up to 1024 x 1024) */
#define PAD 6                       /* texels of distance around each glyph */
#define ONEDGE 128                  /* the field's value on the outline */

static unsigned char *read_file(const char *path, long *size)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc((size_t)n);
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(b);
        return 0;
    }
    fclose(f);
    *size = n;
    return b;
}

/* the codepoints each face is baked for: the menu's own words first (the set baked before 2026-11-15, in the same
 * order), then what players type (README.md "Text entry"). The interface face: printable ASCII and the dot, then
 * Latin-1 and Latin Extended-A (every European language written in Latin letters) and a few typographic marks. The
 * display face (headings, always in capitals): its own capitals, digits and marks, then the accented capitals of the
 * same two blocks. Vietnamese (U+1EA0..1EF9, in Saira too) does not fit the atlas's 1024 x 1024 with them. */
static int face_chars(int display, int *out, int *old_n)
{
    int n = 0;
    if (display) {
        const char *s = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-'/+#";
        for (; *s; s++)
            out[n++] = *s;
    } else {
        for (int c = 33; c < 127; c++)
            out[n++] = c;
    }
    out[n++] = 0xB7;   /* · */
    *old_n = n;
    if (display) {
        static const char more[] = "!?&:,()%";
        for (const char *s = more; *s; s++)
            out[n++] = *s;
        for (int c = 0xC0; c <= 0xDE; c++)
            if (c != 0xD7)
                out[n++] = c;
        /* Latin Extended-A's capitals: the even codepoints, but 0x139..0x148 and 0x179..0x17E pair odd-even, and
         * 0x138 (kra) and 0x149 (n preceded by apostrophe) have none */
        for (int c = 0x100; c <= 0x17F; c++) {
            const int odd_pairs = (c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E);
            if (c == 0x138 || c == 0x149 || c == 0x17F)
                continue;
            if (odd_pairs ? (c & 1) : !(c & 1))
                out[n++] = c;
        }
        out[n++] = 0x178;   /* Y with diaeresis (capital of 0xFF) */
    } else {
        for (int c = 0xA1; c <= 0x17F; c++)
            if (c != 0xAD && c != 0xB7)   /* (the soft hyphen draws nothing) */
                out[n++] = c;
        static const int marks[] = {0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x20AC};
        for (int i = 0; i < (int)(sizeof marks / sizeof marks[0]); i++)
            out[n++] = marks[i];
    }
    return n;
}

typedef struct {
    unsigned char *sdf;
    int w, h;
} baked;

static int bake(const char *dir, menu_atlas *at)
{
    static const char *files[2] = {"SairaCondensed-ExtraBold.ttf", "SairaSemiCondensed-SemiBold.ttf"};
    static const float em_px[2] = {64.0f, 40.0f};
    static baked bk[2][MENU_GLYPHS];
    memset(at, 0, sizeof *at);
    int x = 0, y = 0, shelf = 0;
    for (int f = 0; f < 2; f++) {
        char path[1024];
        snprintf(path, sizeof path, "%s/%s", dir, files[f]);
        long size = 0;
        unsigned char *ttf = read_file(path, &size);
        if (!ttf) {
            fprintf(stderr, "menu: cannot read the font %s\n", path);
            return -1;
        }
        stbtt_fontinfo fi;
        if (!stbtt_InitFont(&fi, ttf, stbtt_GetFontOffsetForIndex(ttf, 0))) {
            fprintf(stderr, "menu: %s is not a font stb_truetype reads\n", path);
            return -1;
        }
        menu_face *fc = &at->face[f];
        const float scale = stbtt_ScaleForMappingEmToPixels(&fi, em_px[f]);
        int asc, desc, gap;
        stbtt_GetFontVMetrics(&fi, &asc, &desc, &gap);
        const float units_per_em = em_px[f] / scale;
        /* Blender's text size is the font's ascender to descender (the prototype's sizes are Blender's) */
        fc->em_per_size = units_per_em / (float)(asc - desc);
        int x0, y0, x1, y1;
        stbtt_GetCodepointBox(&fi, 'H', &x0, &y0, &x1, &y1);
        fc->cap = (float)y1 / units_per_em;
        int chars[MENU_GLYPHS], old_n = 0;
        int n = face_chars(f == 0, chars, &old_n), kept = 0;
        for (int i = 0; i < n; i++)   /* (only what the face has: a codepoint it lacks draws as its '?') */
            if (i < old_n || stbtt_FindGlyphIndex(&fi, chars[i]))
                chars[kept++] = chars[i];
        n = kept;
        fc->count = n;
        fc->missing = -1;
        for (int i = 0; i < n; i++) {
            if (chars[i] == '?')
                fc->missing = i;
            if (chars[i] < 0x180)
                fc->low[chars[i]] = (int16_t)(i + 1);
            else if (fc->high_n < 64)
                fc->high[fc->high_n][0] = chars[i], fc->high[fc->high_n++][1] = i;
            menu_glyph *g = &fc->g[i];
            g->cp = chars[i];
            int adv, lsb;
            stbtt_GetCodepointHMetrics(&fi, chars[i], &adv, &lsb);
            g->advance = (float)adv / units_per_em;
            int w = 0, h = 0, xo = 0, yo = 0;
            unsigned char *sdf = stbtt_GetCodepointSDF(&fi, scale, chars[i], PAD, ONEDGE, (float)ONEDGE / PAD, &w, &h, &xo, &yo);
            bk[f][i].sdf = sdf, bk[f][i].w = w, bk[f][i].h = h;
            if (!sdf || !w || !h)
                continue;
            if (x + w + 1 > ATLAS_W)
                x = 0, y += shelf + 1, shelf = 0;
            g->ax = x, g->ay = y, g->aw = w, g->ah = h;
            g->x0 = (float)xo / em_px[f];
            g->y0 = -(float)(yo + h) / em_px[f];    /* the quad's bottom, up from the baseline */
            g->x1 = (float)(xo + w) / em_px[f];
            g->y1 = -(float)yo / em_px[f];
            x += w + 1;
            if (h > shelf)
                shelf = h;
        }
        /* kerning pairs among the baked printable ASCII glyphs, as a table by codepoint (the words are short) */
        for (int i = 0; i < n; i++)
            for (int j = 0; j < n; j++)
                if (chars[i] > ' ' && chars[i] < 127 && chars[j] > ' ' && chars[j] < 127)
                    fc->kern[chars[i] - MENU_KERN_FIRST][chars[j] - MENU_KERN_FIRST] =
                        (float)stbtt_GetCodepointKernAdvance(&fi, chars[i], chars[j]) / units_per_em;
        int sx0, sy0, sx1, sy1;
        (void)sx0, (void)sy0, (void)sx1, (void)sy1;
        int sadv, slsb;
        stbtt_GetCodepointHMetrics(&fi, ' ', &sadv, &slsb);
        fc->space = (float)sadv / units_per_em;
        free(ttf);
    }
    /* a white block for the filled shapes (the plate, the dot): every texel inside */
    if (x + 9 > ATLAS_W)
        x = 0, y += shelf + 1, shelf = 0;
    at->white_x = x + 4, at->white_y = y + 4;
    const int solid_x = x, solid_y = y;
    if (8 > shelf)
        shelf = 8;
    const int height = (y + shelf + 1 + 3) & ~3;
    at->w = ATLAS_W, at->h = height;
    unsigned char *lin = calloc((size_t)ATLAS_W * height, 1);
    for (int f = 0; f < 2; f++)
        for (int i = 0; i < at->face[f].count; i++) {
            const menu_glyph *g = &at->face[f].g[i];
            if (!bk[f][i].sdf)
                continue;
            for (int r = 0; r < g->ah; r++)
                memcpy(lin + (size_t)(g->ay + r) * ATLAS_W + g->ax, bk[f][i].sdf + (size_t)r * g->aw, (size_t)g->aw);
            stbtt_FreeSDF(bk[f][i].sdf, 0);
        }
    for (int r = 0; r < 8; r++)
        memset(lin + (size_t)(solid_y + r) * ATLAS_W + solid_x, 255, 8);
    at->linear = lin;
    return 0;
}

/* ---- the bake ahead (prep4, 2026-11-22): the same bake on a thread of its own from the program's start, so the menu's
 * start (menu_init at the demo's gate) takes the finished field instead of baking it on the game's thread: the bake is
 * ~0.3-0.5 s of CPU on this PC and grew to seconds on a loaded one (int-9's smoke: one 4.4 s frame at the menu's start,
 * the window's messages not taken). The field is the same bytes: the same function, the same files. ---- */
static struct {
    char dir[1024];
    menu_atlas at;
    int rc, started;
    double t0, took;
#ifdef _WIN32
    HANDLE thread;
#else
    pthread_t thread;
#endif
} A;

static double now_ms(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

static void ahead_run(void)
{
    A.rc = bake(A.dir, &A.at);
    A.took = now_ms() - A.t0;
}
#ifdef _WIN32
static DWORD WINAPI ahead_main(LPVOID p) { (void)p; ahead_run(); return 0; }
#else
static void *ahead_main(void *p) { (void)p; ahead_run(); return NULL; }
#endif

void menu_font_bake_ahead(const char *dir)
{
    if (A.started || !dir)
        return;
    snprintf(A.dir, sizeof A.dir, "%s", dir);
    A.t0 = now_ms();
#ifdef _WIN32
    A.thread = CreateThread(NULL, 0, ahead_main, NULL, 0, NULL);
    A.started = A.thread != NULL;
#else
    A.started = pthread_create(&A.thread, NULL, ahead_main, NULL) == 0;
#endif
}

int menu_font_bake(const char *dir, menu_atlas *at)
{
    if (A.started) {   /* (taken once: a later bake, a test's, bakes here) */
        const double w0 = now_ms();
#ifdef _WIN32
        WaitForSingleObject(A.thread, INFINITE);
        CloseHandle(A.thread);
#else
        pthread_join(A.thread, NULL);
#endif
        A.started = 0;
        const double waited = now_ms() - w0;
        if (!strcmp(A.dir, dir)) {
            fprintf(stderr, "menu: the font field baked ahead on a thread of its own in %.0f ms; the menu's start waited %.1f ms "
                    "for it\n", A.took, waited);
            *at = A.at;
            return A.rc;
        }
        free(A.at.linear);
    }
    return bake(dir, at);
}

/* GX's I8: 8 x 4 texel blocks of 32 bytes, rows of blocks left to right, top to bottom */
void menu_font_tile_i8(const menu_atlas *at, unsigned char *out)
{
    size_t o = 0;
    for (int by = 0; by < at->h; by += 4)
        for (int bx = 0; bx < at->w; bx += 8)
            for (int r = 0; r < 4; r++)
                for (int c = 0; c < 8; c++)
                    out[o++] = at->linear[(size_t)(by + r) * at->w + bx + c];
}

uint32_t menu_utf8_next(const char **pp)
{
    const unsigned char *p = (const unsigned char *)*pp;
    const uint32_t c = p[0];
    if (!c)
        return 0;
    int n = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
    if (n < 0) {
        *pp += 1;
        return 0xFFFD;
    }
    uint32_t cp = n == 0 ? c : c & (0x3Fu >> n);
    for (int i = 1; i <= n; i++) {
        if ((p[i] & 0xC0) != 0x80) {
            *pp += 1;
            return 0xFFFD;
        }
        cp = cp << 6 | (p[i] & 0x3Fu);
    }
    if ((n == 2 && (cp < 0x800 || (cp >= 0xD800 && cp < 0xE000))) || (n == 3 && (cp < 0x10000 || cp > 0x10FFFF))) {
        *pp += 1;
        return 0xFFFD;
    }
    *pp += n + 1;
    return cp;
}

const menu_glyph *menu_font_glyph(const menu_face *f, int cp, int *index)
{
    int i = -1;
    if (cp >= 0 && cp < 0x180)
        i = f->low[cp] - 1;
    else {
        int lo = 0, hi = f->high_n - 1;
        while (lo <= hi) {
            const int mid = (lo + hi) / 2;
            if (f->high[mid][0] == cp) {
                i = f->high[mid][1];
                break;
            }
            if (f->high[mid][0] < cp)
                lo = mid + 1;
            else
                hi = mid - 1;
        }
    }
    if (i < 0 && cp >= 0x80)   /* a codepoint the face lacks: its '?' (ASCII it lacks stays blank, as before) */
        i = f->missing;
    if (i < 0) {
        if (index)
            *index = -1;
        return 0;
    }
    if (index)
        *index = i;
    return &f->g[i];
}

/* the width of a text in em, at character spacing `spacing` (Blender's space_character: the advance times it) */
float menu_font_width(const menu_face *f, const char *s, float spacing)
{
    float w = 0;
    int prev = -1;
    for (const char *p = s; *p;) {
        const int cp = (int)menu_utf8_next(&p);
        int idx = -1;
        const menu_glyph *g = cp == ' ' ? 0 : menu_font_glyph(f, cp, &idx);
        if (prev >= 0 && idx >= 0)
            w += menu_font_kern(f, prev, g->cp);
        w += (g ? g->advance : f->space) * spacing;
        prev = idx >= 0 ? g->cp : -1;
    }
    return w;
}
