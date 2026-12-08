/* menu_emblem_import.c: emblems and machines brought in from files (menu_emblem_import.h; README.md "Emblems:
 * imports").
 *
 * One worker thread of ours reads files, lists folders and decodes pictures; it touches no game memory and calls no
 * game function. The game's thread (eimp_frame) checks the game's save files (their checksum is the game's own
 * fn_1_1563E8) and keeps what passes. stb_image is compiled here alone with PNG and JPG only, from memory, its sizes
 * checked before it decodes.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <pthread.h>
#endif
#include "menu_emblem_import.h"
#include "app_paths.h"
#include "menu_emblem_store.h"
#include "menu_emblem_shelf.h"
#include "menu_emblem_canvas.h"
#include "menu_progress.h"
#include "menu_gx.h"
#include "sim_os.h"

/* ---- stb_image: PNG and JPG from memory only ---- */
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_THREAD_LOCALS      /* (one thread decodes: the worker) */
#define STBI_NO_SIMD               /* (the Windows units see MSVC's intrinsics headers, which clang cannot inline) */
#define STBI_MAX_DIMENSIONS EIMP_SIDE_MAX
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include "third_party/stb_image.h"
#pragma clang diagnostic pop


/* ---- small things ---- */
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static float bef(const uint8_t *p)
{
    const uint32_t v = be32(p);
    float f;
    memcpy(&f, &v, 4);
    return f;
}
static int ends_with(const char *s, const char *ext)
{
    const size_t a = strlen(s), b = strlen(ext);
    if (a < b)
        return 0;
    for (size_t i = 0; i < b; i++) {
        char c = s[a - b + i];
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        if (c != ext[i])
            return 0;
    }
    return 1;
}
static const char *base_name(const char *path)
{
    const char *a = strrchr(path, '/'), *b = strrchr(path, '\\');
    const char *c = a > b ? a : b;
    return c ? c + 1 : path;
}
/* a file name's stem, made safe for a file name of ours (ASCII letters, digits, space, - _ . kept: the emblem folder is
 * read in the system's encoding, menu_emblem_shelf.c) */
static void stem_of(const char *path, char *out, size_t n)
{
    const char *b = base_name(path), *dot = strrchr(b, '.');
    size_t k = dot && dot > b ? (size_t)(dot - b) : strlen(b), o = 0;
    for (size_t i = 0; i < k && o + 1 < n && o < 60; i++) {
        const unsigned char c = (unsigned char)b[i];
        out[o++] = ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == ' ' ||
                    c == '-' || c == '_' || c == '.')
                       ? (char)c
                       : '_';
    }
    out[o] = 0;
    if (!o)
        snprintf(out, n, "emblem");
}

/* files by UTF-8 path (Windows: the wide calls, so any name opens) */
static FILE *ufopen(const char *path, const char *mode)
{
#ifdef _WIN32
    wchar_t wp[1100], wm[8];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wp, 1100) || !MultiByteToWideChar(CP_UTF8, 0, mode, -1, wm, 8))
        return NULL;
    return _wfopen(wp, wm);
#else
    return fopen(path, mode);
#endif
}
static int file_exists(const char *path)
{
    FILE *f = ufopen(path, "rb");
    if (f)
        fclose(f);
    return f != NULL;
}
/* a whole file (at most EIMP_FILE_MAX): malloc'd; 0, or -1 and a plain reason */
static int read_file(const char *path, uint8_t **out, size_t *n, char *why, size_t wn)
{
    *out = NULL, *n = 0;
    FILE *f = ufopen(path, "rb");
    if (!f) {
        snprintf(why, wn, "%s cannot be opened.", base_name(path));
        return -1;
    }
    uint8_t *b = NULL;
    size_t got = 0, cap = 0;
    for (;;) {
        if (got == cap) {
            if (cap >= EIMP_FILE_MAX + 1u)
                break;
            cap = cap ? cap * 2 : 1u << 16;
            if (cap > EIMP_FILE_MAX + 1u)
                cap = EIMP_FILE_MAX + 1u;
            uint8_t *nb = realloc(b, cap);
            if (!nb) {
                free(b), fclose(f);
                snprintf(why, wn, "%s is too large to read.", base_name(path));
                return -1;
            }
            b = nb;
        }
        const size_t r = fread(b + got, 1, cap - got, f);
        if (!r)
            break;
        got += r;
    }
    fclose(f);
    if (got > EIMP_FILE_MAX) {
        free(b);
        snprintf(why, wn, "%s is larger than 64 MB.", base_name(path));
        return -1;
    }
    *out = b, *n = got;
    return 0;
}
static int write_file(const char *path, const uint8_t *b, size_t n)
{
    FILE *f = ufopen(path, "wb");
    if (!f)
        return -1;
    const int ok = fwrite(b, 1, n, f) == n;
    return (fclose(f) == 0 && ok) ? 0 : -1;
}
int eimp_utf8_of_system(const char *in, char *out, size_t n)
{
#ifdef _WIN32
    wchar_t w[1100];
    if (!MultiByteToWideChar(CP_ACP, 0, in, -1, w, 1100) || !WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)n, NULL, NULL))
        return -1;
    return 0;
#else
    return snprintf(out, n, "%s", in) < (int)n ? 0 : -1;
#endif
}

/* ---- folders: the game's own only (menu_emblem_import.h) ---- */
int eimp_folder(int which, char *out, size_t n)
{
    char sys[1100];
    if (which == EIMP_DIR_EMBLEMS) {
        if (estore_emblem_dir(sys, sizeof sys) != 0)
            return -1;
    } else if (which == EIMP_DIR_IMPORT) {
        const char *d = app_path_make(APP_PATH_IMPORT);
        if (!d || !*d)
            return -1;
        snprintf(sys, sizeof sys, "%s", d);
    } else
        return -1;
    return eimp_utf8_of_system(sys, out, n);
}

/* ---- pictures ---- */
void eimp_shrink(const uint8_t *in, int w, int h, uint8_t *out, int ow, int oh)
{
    /* each output pixel the alpha-weighted mean of the input pixels its area covers (whole pixels, by their centres) */
    for (int y = 0; y < oh; y++) {
        const int y0 = (int)((long long)y * h / oh), y1 = (int)((long long)(y + 1) * h / oh);
        for (int x = 0; x < ow; x++) {
            const int x0 = (int)((long long)x * w / ow), x1 = (int)((long long)(x + 1) * w / ow);
            double r = 0, g = 0, b = 0, a = 0;
            int c = 0;
            for (int j = y0; j < (y1 > y0 ? y1 : y0 + 1); j++)
                for (int i = x0; i < (x1 > x0 ? x1 : x0 + 1); i++) {
                    const uint8_t *p = in + ((size_t)j * w + i) * 4;
                    r += p[0] * p[3], g += p[1] * p[3], b += p[2] * p[3], a += p[3], c++;
                }
            uint8_t *o = out + ((size_t)y * ow + x) * 4;
            o[0] = a > 0 ? (uint8_t)(r / a + 0.5) : 0, o[1] = a > 0 ? (uint8_t)(g / a + 0.5) : 0;
            o[2] = a > 0 ? (uint8_t)(b / a + 0.5) : 0, o[3] = (uint8_t)(a / (c ? c : 1) + 0.5);
        }
    }
}

int eimp_decode(const uint8_t *bytes, size_t n, eimp_src *out, char *why, size_t wn)
{
    memset(out, 0, sizeof *out);
    const int kind = eimp_kind(bytes, n);
    if (kind != EIMP_KIND_PICTURE) {
        snprintf(why, wn, "This is not a PNG or JPG picture.");
        return -1;
    }
    int w = 0, h = 0, comp = 0;
    if (n >= 24 && bytes[0] == 0x89 && be32(bytes + 16) && be32(bytes + 20) &&
        (be32(bytes + 16) > EIMP_SIDE_MAX || be32(bytes + 20) > EIMP_SIDE_MAX)) {   /* (the PNG's own size, said) */
        snprintf(why, wn, "This picture is %u x %u: pictures up to %d x %d can be brought in.", be32(bytes + 16),
                 be32(bytes + 20), EIMP_SIDE_MAX, EIMP_SIDE_MAX);
        return -1;
    }
    if (n > 0x7FFFFFFF || !stbi_info_from_memory(bytes, (int)n, &w, &h, &comp)) {
        fprintf(stderr, "emblem: stb_image: %s\n", stbi_failure_reason() ? stbi_failure_reason() : "(no reason)");
        snprintf(why, wn, "This picture cannot be read: it is damaged, or not a PNG or JPG.");
        return -1;
    }
    if (w <= 0 || h <= 0 || w > EIMP_SIDE_MAX || h > EIMP_SIDE_MAX) {
        snprintf(why, wn, "This picture is %d x %d: pictures up to %d x %d can be brought in.", w, h, EIMP_SIDE_MAX,
                 EIMP_SIDE_MAX);
        return -1;
    }
    int dw = 0, dh = 0, dc = 0;
    uint8_t *px = stbi_load_from_memory(bytes, (int)n, &dw, &dh, &dc, 4);
    if (!px || dw != w || dh != h) {
        if (px)
            stbi_image_free(px);
        fprintf(stderr, "emblem: stb_image: %s\n", stbi_failure_reason() ? stbi_failure_reason() : "(no pixels)");
        snprintf(why, wn, "This picture is damaged: part of it is missing or broken.");
        return -1;
    }
    out->file_w = w, out->file_h = h;
    for (size_t i = 0; i < (size_t)w * h && !out->alpha; i++)
        out->alpha = px[i * 4 + 3] != 255;
    int kw = w, kh = h;
    if (w > EIMP_KEEP_MAX || h > EIMP_KEEP_MAX) {
        if (w >= h)
            kw = EIMP_KEEP_MAX, kh = (int)((long long)h * EIMP_KEEP_MAX / w);
        else
            kh = EIMP_KEEP_MAX, kw = (int)((long long)w * EIMP_KEEP_MAX / h);
        kw = kw < 1 ? 1 : kw, kh = kh < 1 ? 1 : kh;
    }
    out->rgba = malloc((size_t)kw * kh * 4);
    if (!out->rgba) {
        stbi_image_free(px);
        snprintf(why, wn, "There is not enough memory for this picture.");
        return -1;
    }
    if (kw == w && kh == h)
        memcpy(out->rgba, px, (size_t)w * h * 4);
    else
        eimp_shrink(px, w, h, out->rgba, kw, kh);
    stbi_image_free(px);
    out->w = kw, out->h = kh;
    return 0;
}

void eimp_src_free(eimp_src *s)
{
    free(s->rgba);
    memset(s, 0, sizeof *s);
}

float eimp_zoom_min(const eimp_src *s)
{
    const int lo = s->w < s->h ? s->w : s->h, hi = s->w < s->h ? s->h : s->w;
    return hi > 0 ? (float)lo / (float)hi : 1.0f;
}

void eimp_opts_default(const eimp_src *s, eimp_opts *o)
{
    memset(o, 0, sizeof *o);
    o->cx = s->w * 0.5f, o->cy = s->h * 0.5f;
    o->zoom = s->alpha ? eimp_zoom_min(s) : 1.0f;
    o->pixel = s->file_w <= 128 && s->file_h <= 128;
    o->dither = !o->pixel;
    o->tolerance = 30;
}

void eimp_square(const eimp_src *s, eimp_opts *o, float *x0, float *y0, float *side)
{
    const float zmin = eimp_zoom_min(s);
    if (!(o->zoom >= zmin))
        o->zoom = zmin;
    if (o->zoom > EIMP_ZOOM_MAX)
        o->zoom = EIMP_ZOOM_MAX;
    const float sd = (float)(s->w < s->h ? s->w : s->h) / o->zoom;
    float c[2] = {o->cx, o->cy};
    const float dim[2] = {(float)s->w, (float)s->h};
    for (int k = 0; k < 2; k++) {
        if (!(c[k] == c[k]))
            c[k] = dim[k] / 2;
        if (sd >= dim[k])
            c[k] = dim[k] / 2;               /* larger than the picture this way: centred, clear around it */
        else if (c[k] < sd / 2)
            c[k] = sd / 2;
        else if (c[k] > dim[k] - sd / 2)
            c[k] = dim[k] - sd / 2;
    }
    o->cx = c[0], o->cy = c[1];
    *x0 = c[0] - sd / 2, *y0 = c[1] - sd / 2, *side = sd;
}

/* the source's pixel (straight alpha; outside: clear) */
static void src_px(const eimp_src *s, int x, int y, float p[4])
{
    if (x < 0 || y < 0 || x >= s->w || y >= s->h) {
        p[0] = p[1] = p[2] = p[3] = 0;
        return;
    }
    const uint8_t *q = s->rgba + ((size_t)y * s->w + x) * 4;
    p[0] = q[0], p[1] = q[1], p[2] = q[2], p[3] = q[3];
}

#define WORK 256                           /* the smooth path's working size (4 x 4 a texel) */
/* the square sampled into an N x N picture: each pixel the area it covers (alpha-weighted), or the nearest pixel */
static void sample(const eimp_src *s, float x0, float y0, float side, int N, int nearest, float *out)
{
    const float step = side / N;
    for (int j = 0; j < N; j++)
        for (int i = 0; i < N; i++) {
            float *o = out + ((size_t)j * N + i) * 4;
            if (nearest || step < 1.0f) {
                float p[4];
                src_px(s, (int)floorf(x0 + (i + 0.5f) * step), (int)floorf(y0 + (j + 0.5f) * step), p);
                memcpy(o, p, sizeof p);
                continue;
            }
            const float ax = x0 + i * step, bx = ax + step, ay = y0 + j * step, by = ay + step;
            double r = 0, g = 0, b = 0, a = 0, wsum = 0;
            for (int y = (int)floorf(ay); y < (int)ceilf(by); y++) {
                const float wy = fminf(by, y + 1.0f) - fmaxf(ay, (float)y);
                if (wy <= 0)
                    continue;
                for (int x = (int)floorf(ax); x < (int)ceilf(bx); x++) {
                    const float wx = fminf(bx, x + 1.0f) - fmaxf(ax, (float)x);
                    if (wx <= 0)
                        continue;
                    float p[4];
                    src_px(s, x, y, p);
                    const double wgt = (double)wx * wy;
                    r += p[0] * p[3] * wgt, g += p[1] * p[3] * wgt, b += p[2] * p[3] * wgt, a += p[3] * wgt, wsum += wgt;
                }
            }
            o[3] = wsum > 0 ? (float)(a / wsum) : 0;
            o[0] = a > 0 ? (float)(r / a) : 0, o[1] = a > 0 ? (float)(g / a) : 0, o[2] = a > 0 ? (float)(b / a) : 0;
        }
}

static float clamp255(float v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

/* brightness (-100..100: a shift of up to 128) and contrast (-100..100: a slope of 0 .. 3) about the middle grey */
static void tone(float *px, int count, int bright, int contrast)
{
    if (!bright && !contrast)
        return;
    const float k = contrast >= 0 ? 1.0f + contrast * 0.02f : 1.0f + contrast * 0.01f, add = bright * 1.28f;
    for (int i = 0; i < count; i++)
        for (int c = 0; c < 3; c++)
            px[i * 4 + c] = clamp255((px[i * 4 + c] - 128.0f) * k + 128.0f + add);
}

/* the background: the pixels joined to the picture's edge (the square's border, or the edge of the clear around a
 * picture smaller than the square) whose colour is within the tolerance of the edge's colour (each channel's median
 * there) made clear. Soft edges come from the shrink's averaging */
static void remove_bg(float *px, int N, int tolerance)
{
    const int count = N * N;
    uint8_t *mark = calloc((size_t)count, 1);
    int *stack = malloc(sizeof(int) * (size_t)count);
    int hist[3][256];
    if (!mark || !stack) {
        free(mark), free(stack);
        return;
    }
    memset(hist, 0, sizeof hist);
    int seeds = 0;
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            const float *p = px + ((size_t)y * N + x) * 4;
            if (p[3] < 128)
                continue;
            int edge = x == 0 || y == 0 || x == N - 1 || y == N - 1;
            if (!edge)
                edge = px[((size_t)y * N + x - 1) * 4 + 3] < 128 || px[((size_t)y * N + x + 1) * 4 + 3] < 128 ||
                       px[((size_t)(y - 1) * N + x) * 4 + 3] < 128 || px[((size_t)(y + 1) * N + x) * 4 + 3] < 128;
            if (!edge)
                continue;
            for (int c = 0; c < 3; c++)
                hist[c][(int)clamp255(p[c])]++;
            mark[y * N + x] = 2;               /* a seed */
            seeds++;
        }
    if (!seeds) {
        free(mark), free(stack);
        return;
    }
    float key[3];
    for (int c = 0; c < 3; c++) {
        int acc = 0, v = 0;
        while (v < 255 && (acc += hist[c][v]) * 2 < seeds)
            v++;
        key[c] = (float)v;
    }
    const float limit = tolerance * 1.6f, limit2 = limit * limit;
#define NEAR(i) ((px[(i) * 4] - key[0]) * (px[(i) * 4] - key[0]) + (px[(i) * 4 + 1] - key[1]) * (px[(i) * 4 + 1] - key[1]) + \
                 (px[(i) * 4 + 2] - key[2]) * (px[(i) * 4 + 2] - key[2]) <= limit2)
    int sp = 0;
    for (int i = 0; i < count; i++) {
        if (mark[i] == 2 && NEAR(i))
            mark[i] = 1, stack[sp++] = i;
        else if (mark[i] == 2)
            mark[i] = 0;
    }
    while (sp > 0) {
        const int i = stack[--sp], x = i % N, y = i / N;
        const int nb[4] = {x > 0 ? i - 1 : -1, x < N - 1 ? i + 1 : -1, y > 0 ? i - N : -1, y < N - 1 ? i + N : -1};
        for (int k = 0; k < 4; k++)
            if (nb[k] >= 0 && !mark[nb[k]] && px[nb[k] * 4 + 3] >= 128 && NEAR(nb[k]))
                mark[nb[k]] = 1, stack[sp++] = nb[k];
    }
#undef NEAR
    for (int i = 0; i < count; i++)
        if (mark[i] == 1)
            px[i * 4 + 3] = 0;
    free(mark), free(stack);
}

/* the import's alpha rule (README "An emblem's alpha"): the game draws min(1, 2a) */
static int alpha_level(int a) { int l = (int)((a * 0.5f) / (255.0f / 7.0f) + 0.5f); return l > 3 ? 3 : l; }
static uint16_t texel_q(int opaque, int level, int r, int g, int b)
{
    if (opaque)
        return (uint16_t)(0x8000u | (uint32_t)(r >> 3) << 10 | (uint32_t)(g >> 3) << 5 | (uint32_t)(b >> 3));
    return (uint16_t)((uint32_t)level << 12 | (uint32_t)(r >> 4) << 8 | (uint32_t)(g >> 4) << 4 | (uint32_t)(b >> 4));
}
uint16_t eimp_texel(int r, int g, int b, int a)
{
    r = r < 0 ? 0 : r > 255 ? 255 : r, g = g < 0 ? 0 : g > 255 ? 255 : g, b = b < 0 ? 0 : b > 255 ? 255 : b;
    if (a >= 0xE0)
        return texel_q(1, 0, r, g, b);
    const int l = alpha_level(a < 0 ? 0 : a);
    return l ? texel_q(0, l, r, g, b) : 0;
}
/* a channel quantised to the texel's bits and widened back as GX widens it */
static int q_widen(float v, int bits)
{
    const int m = (1 << bits) - 1;
    const int q = (int)(clamp255(v) * m / 255.0f + 0.5f);
    return bits == 5 ? (q << 3 | q >> 2) : q * 17;
}

static uint32_t tiled_at(int x, int y) { return (uint32_t)(((x >> 2) + (y >> 2) * 16) * 32 + ((x & 3) + (y & 3) * 4) * 2); }

void eimp_render(const eimp_src *s, eimp_opts *o, uint8_t pic[EMBLEM_BYTES], uint8_t shown[64 * 64 * 4])
{
    float *work = malloc(sizeof(float) * WORK * WORK * 4), tex[64 * 64 * 4];
    if (!work) {
        memset(pic, 0, EMBLEM_BYTES), memset(shown, 0, 64 * 64 * 4);
        return;
    }
    float x0, y0, side;
    eimp_square(s, o, &x0, &y0, &side);
    const int N = o->pixel ? 64 : WORK;
    sample(s, x0, y0, side, N, o->pixel, work);
    tone(work, N * N, o->bright, o->contrast);
    if (o->remove_bg && !s->alpha)
        remove_bg(work, N, o->tolerance);
    if (N == 64)
        memcpy(tex, work, sizeof tex);
    else {
        const int k = N / 64;
        for (int y = 0; y < 64; y++)
            for (int x = 0; x < 64; x++) {
                double r = 0, g = 0, b = 0, a = 0;
                for (int j = 0; j < k; j++)
                    for (int i = 0; i < k; i++) {
                        const float *p = work + ((size_t)(y * k + j) * N + x * k + i) * 4;
                        r += p[0] * p[3], g += p[1] * p[3], b += p[2] * p[3], a += p[3];
                    }
                float *t = tex + ((size_t)y * 64 + x) * 4;
                t[3] = (float)(a / (k * k));
                t[0] = a > 0 ? (float)(r / a) : 0, t[1] = a > 0 ? (float)(g / a) : 0, t[2] = a > 0 ? (float)(b / a) : 0;
            }
    }
    /* (and the outer ring, clear in every emblem: menu_emblem.h emblem_pic_ring_clear) */
    for (int i = 0; i < 64 * 64; i++)
        if (o->erased[i] || i % 64 == 0 || i % 64 == 63 || i / 64 == 0 || i / 64 == 63)
            tex[i * 4 + 3] = 0;
    /* into texels: the alpha by the rule, the colour to 5 or 4 bits, the error carried on (serpentine) when dithering */
    free(work);
    float err[2][66 * 3];
    memset(err, 0, sizeof err);
    for (int y = 0; y < 64; y++) {
        float *cur = err[y & 1], *next = err[(y + 1) & 1];
        memset(next, 0, sizeof err[0]);
        const int rev = o->dither && (y & 1), dir = rev ? -1 : 1;
        for (int n = 0; n < 64; n++) {
            const int x = rev ? 63 - n : n;
            const float *t = tex + ((size_t)y * 64 + x) * 4;
            const int a = (int)(t[3] + 0.5f), opaque = a >= 0xE0, level = opaque ? 7 : alpha_level(a);
            uint16_t v = 0;
            if (opaque || level) {
                const int bits = opaque ? 5 : 4;
                int q[3];
                for (int c = 0; c < 3; c++) {
                    const float want = t[c] + (o->dither ? cur[(x + 1) * 3 + c] : 0);
                    q[c] = q_widen(want, bits);
                    if (o->dither) {
                        const float e = clamp255(want) - q[c];
                        cur[(x + 1 + dir) * 3 + c] += e * 7 / 16;
                        next[(x + 1 - dir) * 3 + c] += e * 3 / 16;
                        next[(x + 1) * 3 + c] += e * 5 / 16;
                        next[(x + 1 + dir) * 3 + c] += e * 1 / 16;
                    }
                }
                v = texel_q(opaque, level, q[0], q[1], q[2]);
            }
            const uint32_t at = tiled_at(x, y);
            pic[at] = (uint8_t)(v >> 8), pic[at + 1] = (uint8_t)v;
            uint32_t c = ecanvas_rgba(v);
            uint32_t sa = c & 0xFF;
            if (!(v & 0x8000u))
                sa = sa * 2 > 255 ? 255 : sa * 2;   /* as the game draws it */
            uint8_t *sp = shown + ((size_t)y * 64 + x) * 4;
            sp[0] = (uint8_t)(c >> 24), sp[1] = (uint8_t)(c >> 16), sp[2] = (uint8_t)(c >> 8), sp[3] = (uint8_t)sa;
        }
    }
}

/* ---- the game's save files ---- */
#define GCI_ENTRY 0x40u
#define PAYLOAD 0x2060u
#define GARAGE_SAVE 0x24000u
#define REC_BYTES 0x81C0u
#define REC_SLOT 0x20u
#define REC_SLOT_SIZE 0x2060u

int eimp_kind(const uint8_t *h, size_t n)
{
    if (n >= 8 && !memcmp(h, "\x89PNG\r\n\x1a\n", 8))
        return EIMP_KIND_PICTURE;
    if (n >= 3 && h[0] == 0xFF && h[1] == 0xD8 && h[2] == 0xFF)
        return EIMP_KIND_PICTURE;
    if (n >= 0x40 && !memcmp(h, "GFZ", 3)) {
        if (!memcmp(h + 8, "fze", 3))
            return EIMP_KIND_EMBLEM;
        if (!memcmp(h + 8, "fzc", 3))
            return EIMP_KIND_GARAGE;
    }
    return EIMP_KIND_NONE;
}

/* a part's colour from the record's colour word: one of the part's four stock colours when it is one, else its paint */
static void colour_from_word(garage_build *b, int k, uint32_t w)
{
    if (!(w & 0xFFFFFF00u)) {
        garage_part_stock(b, k, 0);
        return;
    }
    for (int n = 0; n < 4; n++)
        if (garage_part_colour(b->part[k], n) == (w & 0xFFFFFF00u)) {
            garage_part_stock(b, k, n);
            return;
        }
    garage_part_paint(b, k, w & 0xFFFFFF00u);
}

static int finite3(const float *v) { return isfinite(v[0]) && isfinite(v[1]) && isfinite(v[2]); }

int eimp_garage_check(const uint8_t *file, size_t n, eimp_machine out[EIMP_GARAGE_MACHINES], char *why, size_t wn)
{
    if (progress_gci_check(file, n, "fzc", GARAGE_SAVE, 3, 1, "garage file", why, wn) != 0)
        return -1;
    const uint8_t *pay = file + GCI_ENTRY + PAYLOAD;
    int got = 0;
    for (int r = 0; r < EIMP_GARAGE_MACHINES; r++) {
        const uint8_t *rec = pay + (size_t)r * REC_BYTES;
        const uint32_t flags = be32(rec);
        if (!(flags & 0x80000000u))
            continue;                               /* an empty stand */
        eimp_machine *m = &out[got];
        memset(m, 0, sizeof *m);
        const char *bad = NULL;
        const int parts = (flags & 0x40000000u) != 0;
        const int id = rec[0x81A0];
        if (flags & 0x3FFFFFFFu)
            bad = "flags the game never sets";
        else if (id > 40)
            bad = parts ? "its pilot is not one of the 41" : "its machine is not one of the 41";
        else if (rec[7] > EMBLEM_SLOTS)
            bad = "more than four emblems";
        m->b.setting = 50;
        if (!bad && parts) {
            m->b.custom = 1, m->b.pilot = id, m->b.machine = id;
            for (int k = 0; k < 3 && !bad; k++) {
                const int part = rec[0x81A4 + 8 * k];
                if (part < 25 * k || part > 25 * k + 24)   /* (the known exploit: a part index of 0x84) */
                    bad = k == 0 ? "its body is not a body part" : k == 1 ? "its cockpit is not a cockpit part"
                                                                            : "its booster is not a booster part";
                else
                    m->b.part[k] = part;
            }
            for (int k = 0; k < 3 && !bad; k++)
                colour_from_word(&m->b, k, be32(rec + 0x81A8 + 8 * k));
        } else if (!bad)
            m->b.machine = id, m->b.stock_colour = 0;
        if (bad) {
            fprintf(stderr, "emblem: garage file: machine %d left out: %s\n", r + 1, bad);
            continue;
        }
        for (int k = 0; k < EMBLEM_SLOTS; k++) {
            const uint8_t *sl = rec + REC_SLOT + (size_t)k * REC_SLOT_SIZE;
            if (!(be32(sl + 4) & 0x80000000u))
                continue;
            const int16_t part = (int16_t)be16(sl);
            float eye[3], target[3];
            for (int c = 0; c < 3; c++)
                eye[c] = bef(sl + 0x28 + 4 * c), target[c] = bef(sl + 0x34 + 4 * c);
            const float w = bef(sl + 0x40), h = bef(sl + 0x44);
            const char *no = NULL;
            if (be32(sl + 4) & 0x7FFFFFFFu)
                no = "flags the game never sets";
            else if (part < 0 || part > 2)
                no = "its part is not 0-2";
            else if (!finite3(eye) || !finite3(target) || !isfinite(w) || !isfinite(h))
                no = "a number that is not one";
            else if (fabsf(eye[0] - target[0]) > 1e-3f || fabsf(eye[1] - target[1]) > 1e-3f ||
                     fabsf(eye[2] - target[2] - 5.0f) > 1e-3f || fabsf(target[2]) > 1e-3f)
                no = "a projector the paste editor never makes";
            else if (fabsf(w - h) > 1e-4f)
                no = "its width and height differ";
            if (no) {
                fprintf(stderr, "emblem: garage file: machine %d's emblem %d left off: %s\n", r + 1, k + 1, no);
                m->refused++;
                continue;
            }
            emblem_slot *s = &m->set.slot[k];
            s->used = 1, s->part = (uint8_t)part, s->flip = 0;
            s->tilt = (int16_t)be16(sl + 8), s->turn = (int16_t)be16(sl + 0xA);
            s->x = target[0], s->y = target[1], s->size = w;
            memcpy(s->pic, sl + 0x60, EMBLEM_BYTES);
        }
        got++;
    }
    if (!got) {
        snprintf(why, wn, "This garage file holds no machine that can be brought in.");
        return -1;
    }
    return got;
}

/* ---- the worker ---- */
enum { J_OPEN, J_BYTES, J_AUTO, J_LIST, J_THUMB, J_SCAN };
typedef struct job {
    int type, folder, index;
    unsigned gen;
    char path[1024];
    char name[96];
    const char *how;
    uint8_t *bytes;
    size_t n;
    /* results */
    int ok, kind;
    char why[256];
    eimp_src src;
    uint8_t pic[EMBLEM_BYTES];
    uint8_t thumb[64 * 64 * 4];
    eimp_entry *list;
    int count;
    struct job *next;
} job;

static struct {
    int started;
#ifdef _WIN32
    SRWLOCK lock;
    CONDITION_VARIABLE wake;
#else
    pthread_mutex_t lock;
    pthread_cond_t wake;
#endif
    job *todo, *done;
    int opening;                            /* J_OPEN / J_BYTES jobs not yet taken back */
} W;

#ifdef _WIN32
static void lock(void) { AcquireSRWLockExclusive(&W.lock); }
static void unlock(void) { ReleaseSRWLockExclusive(&W.lock); }
#else
static void lock(void) { pthread_mutex_lock(&W.lock); }
static void unlock(void) { pthread_mutex_unlock(&W.lock); }
#endif

static unsigned s_list_gen[EIMP_LIST_FOLDERS];   /* (read by the worker under the lock) */

/* RGB5A3 tiles to RGBA (a thumbnail of a save file's picture) */
static void pic_rgba(const uint8_t *pic, uint8_t *rgba)
{
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            const uint32_t at = tiled_at(x, y);
            const uint32_t c = ecanvas_rgba((uint16_t)(pic[at] << 8 | pic[at + 1]));
            uint8_t *o = rgba + ((size_t)y * 64 + x) * 4;
            o[0] = (uint8_t)(c >> 24), o[1] = (uint8_t)(c >> 16), o[2] = (uint8_t)(c >> 8), o[3] = (uint8_t)c;
        }
}

static void thumb_of(job *j)
{
    uint8_t *b;
    size_t n;
    memset(j->thumb, 0, sizeof j->thumb);
    if (read_file(j->path, &b, &n, j->why, sizeof j->why) != 0)
        return;
    j->kind = eimp_kind(b, n);
    if (j->kind == EIMP_KIND_PICTURE) {
        eimp_src s;
        if (eimp_decode(b, n, &s, j->why, sizeof j->why) == 0) {
            /* the whole picture fitted in 64 x 64, centred */
            const int tw = s.w >= s.h ? 64 : (int)(64LL * s.w / s.h), th = s.h >= s.w ? 64 : (int)(64LL * s.h / s.w);
            uint8_t *t = malloc((size_t)(tw > 0 ? tw : 1) * (th > 0 ? th : 1) * 4);
            if (t && tw > 0 && th > 0) {
                eimp_shrink(s.rgba, s.w, s.h, t, tw, th);
                for (int y = 0; y < th; y++)
                    memcpy(j->thumb + ((size_t)(y + (64 - th) / 2) * 64 + (64 - tw) / 2) * 4, t + (size_t)y * tw * 4,
                           (size_t)tw * 4);
                j->ok = 1;
            }
            free(t);
            eimp_src_free(&s);
        }
    } else if (j->kind == EIMP_KIND_EMBLEM && n == GCI_ENTRY + 0x6000u) {
        pic_rgba(b + GCI_ENTRY + PAYLOAD, j->thumb), j->ok = 1;
    } else if (j->kind == EIMP_KIND_GARAGE && n == EIMP_GARAGE_BYTES) {
        const uint8_t *pay = b + GCI_ENTRY + PAYLOAD;   /* the first used emblem of the first machine with one */
        for (int r = 0; r < 4 && !j->ok; r++)
            for (int k = 0; k < 4 && !j->ok; k++) {
                const uint8_t *sl = pay + (size_t)r * REC_BYTES + REC_SLOT + (size_t)k * REC_SLOT_SIZE;
                if ((be32(pay + (size_t)r * REC_BYTES) & 0x80000000u) && (be32(sl + 4) & 0x80000000u))
                    pic_rgba(sl + 0x60, j->thumb), j->ok = 1;
            }
        j->ok = 1;                                   /* (a garage file without emblems: a plain tile) */
    }
    free(b);
}

static int newer(const eimp_entry *a, const eimp_entry *b)   /* a before b: newer, then by name */
{
    return a->when != b->when ? a->when > b->when : strcmp(a->name, b->name) <= 0;
}

/* a merge sort of its own: the program's qsort is the game's (app/app_pipebuild.c), and this runs on our worker */
static void sort_newest(eimp_entry *at, int n)
{
    if (n < 2)
        return;
    eimp_entry *t = malloc((size_t)n * sizeof *t);
    if (!t)
        return;
    for (int w = 1; w < n; w *= 2) {
        for (int lo = 0; lo < n; lo += 2 * w) {
            const int mid = lo + w < n ? lo + w : n, hi = lo + 2 * w < n ? lo + 2 * w : n;
            int i = lo, k = mid, o = lo;
            while (i < mid && k < hi)
                t[o++] = newer(&at[i], &at[k]) ? at[i++] : at[k++];
            while (i < mid)
                t[o++] = at[i++];
            while (k < hi)
                t[o++] = at[k++];
        }
        memcpy(at, t, (size_t)n * sizeof *t);
    }
    free(t);
}

/* eimp_list_scan: a folder's pictures and save files (not its subfolders; `pictures`: its pictures only), newest first,
 * at most EIMP_LIST_MAX. The one function behind the station's file list (a shared file list element replaces it) */
static int eimp_list_scan(const char *dir, int pictures, eimp_entry **out)
{
    enum { SEEN_MAX = 4000 };
    eimp_entry *at = calloc(SEEN_MAX, sizeof *at);
    int n = 0;
    *out = at;
    if (!at)
        return 0;
#ifdef _WIN32
    wchar_t pattern[1100];
    char d8[1100];
    snprintf(d8, sizeof d8, "%s\\*", dir);
    if (!MultiByteToWideChar(CP_UTF8, 0, d8, -1, pattern, 1100))
        return 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN))
                continue;
            char name[400];
            if (!WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, sizeof name, NULL, NULL))
                continue;
            if (!ends_with(name, ".png") && !ends_with(name, ".jpg") && !ends_with(name, ".jpeg") && (pictures || !ends_with(name, ".gci")))
                continue;
            eimp_entry *e = &at[n];
            if (snprintf(e->path, sizeof e->path, "%s/%s", dir, name) >= (int)sizeof e->path)
                continue;
            snprintf(e->name, sizeof e->name, "%s", name);
            e->when = (long long)((uint64_t)fd.ftLastWriteTime.dwHighDateTime << 32 | fd.ftLastWriteTime.dwLowDateTime);
            n++;
        } while (n < SEEN_MAX && FindNextFileW(h, &fd));
        FindClose(h);
    }
#else
    DIR *d = opendir(dir);
    if (d) {
        struct dirent *de;
        while (n < SEEN_MAX && (de = readdir(d))) {
            const char *name = de->d_name;
            if (name[0] == '.')
                continue;
            if (!ends_with(name, ".png") && !ends_with(name, ".jpg") && !ends_with(name, ".jpeg") && (pictures || !ends_with(name, ".gci")))
                continue;
            eimp_entry *e = &at[n];
            struct stat st;
            if (snprintf(e->path, sizeof e->path, "%s/%s", dir, name) >= (int)sizeof e->path)
                continue;
            if (stat(e->path, &st) != 0 || !S_ISREG(st.st_mode))
                continue;
            snprintf(e->name, sizeof e->name, "%s", name);
            e->when = (long long)st.st_mtime;
            n++;
        }
        closedir(d);
    }
#endif
    sort_newest(at, n);
    return n < EIMP_LIST_MAX ? n : EIMP_LIST_MAX;
}

static void work(job *j)
{
    switch (j->type) {
    case J_OPEN:
    case J_AUTO: {
        uint8_t *b;
        size_t n;
        if (read_file(j->path, &b, &n, j->why, sizeof j->why) != 0)
            break;
        j->kind = eimp_kind(b, n);
        snprintf(j->name, sizeof j->name, "%s", base_name(j->path));
        if (j->kind == EIMP_KIND_PICTURE) {
            j->ok = eimp_decode(b, n, &j->src, j->why, sizeof j->why) == 0;
            free(b);
            if (j->ok) {
                snprintf(j->src.name, sizeof j->src.name, "%s", j->name);
                if (j->type == J_AUTO) {       /* the watched folder's: the screen's first settings, kept at once */
                    eimp_opts o;
                    uint8_t shown[64 * 64 * 4];
                    eimp_opts_default(&j->src, &o);
                    eimp_render(&j->src, &o, j->pic, shown);
                    eimp_src_free(&j->src);
                }
            }
        } else if (j->kind == EIMP_KIND_EMBLEM || j->kind == EIMP_KIND_GARAGE) {
            j->bytes = b, j->n = n, j->ok = 1;   /* checked on the game's thread (the game's checksum) */
        } else {
            free(b);
            snprintf(j->why, sizeof j->why, "%s is not a picture, an emblem file or a garage file.", j->name);
        }
        break;
    }
    case J_BYTES:
        j->kind = eimp_kind(j->bytes, j->n);
        j->ok = eimp_decode(j->bytes, j->n, &j->src, j->why, sizeof j->why) == 0;
        if (j->ok)
            snprintf(j->src.name, sizeof j->src.name, "%s", j->name);
        free(j->bytes), j->bytes = NULL;
        break;
    case J_LIST:
    case J_SCAN: {
        char dir[1100];
        if (eimp_folder(j->folder, dir, sizeof dir) == 0)
            j->count = eimp_list_scan(dir, j->type == J_LIST && j->folder == EIMP_DIR_EMBLEMS, &j->list), j->ok = 1;
        break;
    }
    case J_THUMB: {
        lock();
        const int stale = j->gen != s_list_gen[j->folder];
        unlock();
        if (!stale)
            thumb_of(j);
        break;
    }
    }
}

#ifdef _WIN32
static DWORD WINAPI eimp_worker_main(LPVOID arg)
#else
static void *eimp_worker_main(void *arg)
#endif
{
    (void)arg;
    for (;;) {
        lock();
        while (!W.todo)
#ifdef _WIN32
            SleepConditionVariableSRW(&W.wake, &W.lock, INFINITE, 0);
#else
            pthread_cond_wait(&W.wake, &W.lock);
#endif
        job *j = W.todo;
        W.todo = j->next;
        unlock();
        work(j);
        lock();
        j->next = NULL;
        job **end = &W.done;               /* in order of finishing */
        while (*end)
            end = &(*end)->next;
        *end = j;
        unlock();
    }
#ifdef _WIN32
    return 0;
#else
    return NULL;
#endif
}

static int start(void)
{
    if (W.started)
        return W.started > 0 ? 0 : -1;
#ifdef _WIN32
    InitializeSRWLock(&W.lock);
    InitializeConditionVariable(&W.wake);
    HANDLE t = CreateThread(NULL, 1u << 20, eimp_worker_main, NULL, 0, NULL);
    W.started = t ? 1 : -1;
    if (t)
        CloseHandle(t);
#else
    pthread_mutex_init(&W.lock, NULL);
    pthread_cond_init(&W.wake, NULL);
    pthread_t t;
    W.started = pthread_create(&t, NULL, eimp_worker_main, NULL) == 0 ? 1 : -1;
    if (W.started > 0)
        pthread_detach(t);
#endif
    if (W.started < 0)
        fprintf(stderr, "emblem: the import worker cannot start: nothing can be brought in\n");
    return W.started > 0 ? 0 : -1;
}

/* a job queued (`first`: ahead of the thumbnails) */
static void post(job *j, int first)
{
    if (start() != 0) {
        free(j->bytes), free(j);
        return;
    }
    lock();
    if (j->type == J_OPEN || j->type == J_BYTES)
        W.opening++;
    if (first) {
        j->next = W.todo, W.todo = j;
    } else {
        job **end = &W.todo;
        while (*end)
            end = &(*end)->next;
        j->next = NULL, *end = j;
    }
#ifdef _WIN32
    WakeConditionVariable(&W.wake);
#else
    pthread_cond_signal(&W.wake);
#endif
    unlock();
}

static job *new_job(int type)
{
    job *j = calloc(1, sizeof *j);
    if (j)
        j->type = type;
    return j;
}

void eimp_offer_path(const char *path, const char *how)
{
    job *j = path && *path ? new_job(J_OPEN) : NULL;
    if (!j)
        return;
    snprintf(j->path, sizeof j->path, "%s", path);
    j->how = how;
    fprintf(stderr, "emblem: %s: %s\n", how, path);
    post(j, 1);
}

void eimp_offer_bytes(uint8_t *bytes, size_t n, const char *name, const char *how)
{
    job *j = new_job(J_BYTES);
    if (!j) {
        free(bytes);
        return;
    }
    j->bytes = bytes, j->n = n, j->how = how;
    snprintf(j->name, sizeof j->name, "%s", name);
    fprintf(stderr, "emblem: %s: %zu bytes\n", how, n);
    post(j, 1);
}

/* ---- the game's thread ---- */
static struct {
    eimp_clipboard_fn clipboard;
    eimp_browse_fn browse;
    eimp_browse_take_fn browse_take;
    int browsing;
    int paste;
    eimp_src pic;                          /* the picture waiting for the screen */
    int has_pic;
    char notice[200];
    double notice_t;
    int notice_new;
    uint32_t mine_changes;
    uint8_t mine_last[EMBLEM_BYTES];
    int mine_has;
    job *held;                             /* results waiting for the Garage (a garage file) */
    /* the file list */
    eimp_entry *list[EIMP_LIST_FOLDERS];
    int count[EIMP_LIST_FOLDERS], state[EIMP_LIST_FOLDERS];   /* 0 not read, 1 reading, 2 read */
    menu_gx_image *thumb[EIMP_LIST_FOLDERS];
    uint8_t *asked[EIMP_LIST_FOLDERS];
    /* the watched folder */
    double scan_t;
    int scanning;
    eimp_entry *seen;
    int seen_n;
} G;

void eimp_hooks(eimp_clipboard_fn clipboard, eimp_browse_fn browse, eimp_browse_take_fn browse_take)
{
    G.clipboard = clipboard, G.browse = browse, G.browse_take = browse_take;
}
void eimp_paste_key(void) { G.paste = 1; }
int eimp_browse(void)
{
    const int r = G.browse && G.browse_take ? G.browse() : -1;
    G.browsing = r == 0;
    return r;
}

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(G.notice, sizeof G.notice, fmt, ap);
    va_end(ap);
    G.notice_new = 1;
    fprintf(stderr, "emblem: %s\n", G.notice);
}
const char *eimp_notice(double now, double secs)
{
    if (G.notice_new)
        G.notice_new = 0, G.notice_t = now;
    return G.notice[0] && now - G.notice_t < secs ? G.notice : NULL;
}
uint32_t eimp_mine_changes(void) { return G.mine_changes; }
int eimp_mine_last(uint8_t pic[EMBLEM_BYTES])
{
    if (G.mine_has)
        memcpy(pic, G.mine_last, EMBLEM_BYTES);
    return G.mine_has ? 0 : -1;
}
int eimp_picture_waiting(void) { return G.has_pic; }
int eimp_picture_take(eimp_src *out)
{
    if (!G.has_pic)
        return -1;
    *out = G.pic, G.has_pic = 0;
    memset(&G.pic, 0, sizeof G.pic);
    return 0;
}
int eimp_busy(void)
{
    if (W.started <= 0)
        return 0;
    lock();
    const int n = W.opening;
    unlock();
    return n > 0;
}

/* an emblem file into the emblem folder as it came (its own name, or that name and a number); `dest_stem` names it */
static int mine_add_file(const uint8_t *b, size_t n, const uint8_t pic[EMBLEM_BYTES], const char *dest_stem,
                         char *made, size_t mn)
{
    char dir[1100], path[1300];
    if (eimp_folder(EIMP_DIR_EMBLEMS, dir, sizeof dir) != 0)
        return -1;
    for (int k = 1; k < 100; k++) {
        if (k == 1)
            snprintf(path, sizeof path, "%s/%s.gci", dir, dest_stem);
        else
            snprintf(path, sizeof path, "%s/%s-%d.gci", dir, dest_stem, k);
        if (file_exists(path))
            continue;
        if (write_file(path, b, n) != 0)
            return -1;
        snprintf(made, mn, "%s", path);
        memcpy(G.mine_last, pic, EMBLEM_BYTES), G.mine_has = 1, G.mine_changes++;
        return 0;
    }
    return -1;
}
static int in_mine(const uint8_t pic[EMBLEM_BYTES])
{
    int shelf, i;
    return eshelf_find(pic, &shelf, &i) == 0 && shelf == ESHELF_MINE;
}
static int mine_add_pic(const uint8_t pic[EMBLEM_BYTES], const char *stem)
{
    static uint8_t file[EMBLEM_GCI_BYTES];
    char made[1300];
    emblem_gci_make(pic, (uint32_t)time(NULL), file);
    return mine_add_file(file, sizeof file, pic, stem, made, sizeof made);
}

static void take_emblem(job *j)
{
    uint8_t pic[EMBLEM_BYTES];
    char why[256], made[1300], stem[80];
    if (emblem_gci_check(j->bytes, j->n, pic, why, sizeof why) != 0) {
        say("%s", why);
        return;
    }
    eshelf_refresh();
    if (in_mine(pic)) {
        if (strcmp(j->how, "folder"))
            say("This emblem is already in MINE.");
        return;
    }
    stem_of(j->path, stem, sizeof stem);
    if (mine_add_file(j->bytes, j->n, pic, stem, made, sizeof made) != 0) {
        say("The emblem cannot be saved: there is no emblem folder.");
        return;
    }
    eshelf_refresh();
    say("Emblem %s added to MINE.", stem);
}

static int same_set(const emblem_set *a, const emblem_set *b)
{
    for (int k = 0; k < EMBLEM_SLOTS; k++) {
        const emblem_slot *x = &a->slot[k], *y = &b->slot[k];
        if (x->used != y->used)
            return 0;
        if (x->used && (x->part != y->part || x->flip != y->flip || x->tilt != y->tilt || x->turn != y->turn ||
                        x->x != y->x || x->y != y->y || x->size != y->size || memcmp(x->pic, y->pic, EMBLEM_BYTES)))
            return 0;
    }
    return 1;
}

/* a garage file's machines kept: each a saved build (unless the same one is saved), its emblems kept for it where
 * none are kept yet (else its pictures go to MINE, the player's own placement staying) */
static void take_garage(job *j)
{
    static eimp_machine m[EIMP_GARAGE_MACHINES];
    char why[256];
    const int n = eimp_garage_check(j->bytes, j->n, m, why, sizeof why);
    if (n < 0) {
        say("%s", why);
        return;
    }
    int added = 0, known = 0, emblems = 0, kept_own = 0, refused = 0;
    eshelf_refresh();
    for (int i = 0; i < n; i++) {
        garage_build *b = &m[i].b;
        uint8_t ids[3] = {(uint8_t)b->part[0], (uint8_t)b->part[1], (uint8_t)b->part[2]};
        refused += m[i].refused;
        for (int k = 0; k < EMBLEM_SLOTS; k++) {
            emblem_slot *s = &m[i].set.slot[k];
            char no[96];
            if (s->used && emblem_slot_check(s, b->custom ? 0x32 : b->machine, b->custom, b->custom ? ids : NULL, no,
                                             sizeof no) != 0) {
                fprintf(stderr, "emblem: garage file: machine %d's emblem %d left off: %s\n", i + 1, k + 1, no);
                memset(s, 0, sizeof *s);
                refused++;
            }
        }
        int saved = 0;
        for (int k = 0; k < garage_saved_count() && !saved; k++)
            saved = garage_same(&garage_saved_at(k)->build, b);
        if (saved)
            known++;
        else if (garage_save(b) == 0)
            added++;
        if (!emblem_set_used(&m[i].set))
            continue;
        char key[ESTORE_KEY];
        emblem_set have;
        estore_key(b, key);
        if (!estore_get(key, &have)) {
            if (estore_put(key, &m[i].set) == 0)
                emblems += emblem_set_used(&m[i].set);
        } else if (!same_set(&have, &m[i].set)) {
            kept_own++;
            for (int k = 0; k < EMBLEM_SLOTS; k++)
                if (m[i].set.slot[k].used && !in_mine(m[i].set.slot[k].pic) && mine_add_pic(m[i].set.slot[k].pic, "garage") == 0)
                    eshelf_refresh();
        }
    }
    if (!added && !emblems && !kept_own && !strcmp(j->how, "folder"))
        return;                                      /* (the folder's file again at the next start: nothing new) */
    char more[160] = "";
    if (known)
        snprintf(more + strlen(more), sizeof more - strlen(more), " %d %s already saved.", known,
                 known == 1 ? "was" : "were");
    if (kept_own)
        snprintf(more + strlen(more), sizeof more - strlen(more), " %d kept %s own emblems (the file's are in MINE).",
                 kept_own, kept_own == 1 ? "its" : "their");
    if (refused)
        snprintf(more + strlen(more), sizeof more - strlen(more), " %d %s left off.", refused,
                 refused == 1 ? "emblem was" : "emblems were");
    say("Garage file: %d %s added with %d %s.%s", added, added == 1 ? "machine" : "machines", emblems,
        emblems == 1 ? "emblem" : "emblems", more);
}

static void set_picture(eimp_src *s)
{
    if (G.has_pic)
        eimp_src_free(&G.pic);
    G.pic = *s, G.has_pic = 1;
    memset(s, 0, sizeof *s);
}

static void list_result(job *j);
static void thumb_result(job *j);
static void scan_result(job *j);

static int done_take(job *j)
{
    switch (j->type) {
    case J_OPEN:
    case J_BYTES:
        if (!j->ok) {
            say("%s", j->why);
            break;
        }
        if (j->kind == EIMP_KIND_PICTURE)
            set_picture(&j->src);
        else if (j->kind == EIMP_KIND_EMBLEM)
            take_emblem(j);
        else if (j->kind == EIMP_KIND_GARAGE) {
            if (!garage_ready())
                return 0;                            /* (kept until the Garage's data is there) */
            take_garage(j);
        }
        break;
    case J_AUTO:
        if (!j->ok)
            say("%s", j->why);
        else if (j->kind == EIMP_KIND_PICTURE) {
            char stem[80];
            stem_of(j->path, stem, sizeof stem);
            eshelf_refresh();
            if (in_mine(j->pic))
                break;
            if (mine_add_pic(j->pic, stem) == 0) {
                eshelf_refresh();
                say("%s added to MINE.", j->name);
            }
        } else if (j->kind == EIMP_KIND_EMBLEM)
            take_emblem(j);
        else if (j->kind == EIMP_KIND_GARAGE) {
            if (!garage_ready())
                return 0;
            take_garage(j);
        }
        break;
    case J_LIST: list_result(j); break;
    case J_THUMB: thumb_result(j); break;
    case J_SCAN: scan_result(j); break;
    }
    return 1;
}

void eimp_frame(double now)
{
    if (G.paste) {                                   /* Ctrl+V: the clipboard's PNG */
        G.paste = 0;
        uint8_t *b = NULL;
        size_t n = 0;
        if (G.clipboard && G.clipboard(&b, &n) == 0 && b && n)
            eimp_offer_bytes(b, n, "Pasted picture", "paste");
        else
            say("The clipboard holds no PNG picture to bring in.");
    }
    if (G.browsing) {                                /* the system's open dialog's answer */
        char sys[1100], path[1100];
        const int r = G.browse_take(sys, sizeof sys);
        if (r)
            G.browsing = 0;
        if (r > 0 && eimp_utf8_of_system(sys, path, sizeof path) == 0)
            eimp_offer_path(path, "browse");
    }
    /* the watched folder: every 2 s */
    if (!G.scanning && now - G.scan_t >= 2.0 && *app_path(APP_PATH_IMPORT)) {
        job *j = new_job(J_SCAN);
        if (j) {
            j->folder = EIMP_DIR_IMPORT;
            G.scanning = 1, G.scan_t = now;
            post(j, 0);
        }
    }
    if (W.started <= 0)
        return;
    /* the results, in order; one held for the Garage's data goes again next frame */
    lock();
    job *list = W.done;
    W.done = NULL;
    for (job *j = list; j; j = j->next)
        if (j->type == J_OPEN || j->type == J_BYTES)
            W.opening--;
    unlock();
    if (G.held) {
        job *h = G.held;
        G.held = NULL;
        h->next = list, list = h;
    }
    while (list) {
        job *j = list;
        list = j->next;
        if (!done_take(j)) {
            j->next = NULL;
            if (!G.held)
                G.held = j;
            else {
                job **end = &G.held;
                while (*end)
                    end = &(*end)->next;
                *end = j;
            }
            continue;
        }
        free(j->bytes);
        eimp_src_free(&j->src);
        free(j->list);
        free(j);
    }
}

/* ---- the watched Import folder: each file new to this run (name, time) taken once ---- */
static void scan_result(job *j)
{
    G.scanning = 0;
    for (int i = 0; i < j->count; i++) {
        const eimp_entry *e = &j->list[i];
        int seen = 0;
        for (int k = 0; k < G.seen_n && !seen; k++)
            seen = G.seen[k].when == e->when && !strcmp(G.seen[k].name, e->name);
        if (seen)
            continue;
        eimp_entry *grown = realloc(G.seen, sizeof *G.seen * (size_t)(G.seen_n + 1));
        if (!grown)
            break;
        G.seen = grown, G.seen[G.seen_n++] = *e;
        if (ends_with(e->name, ".gci")) {
            job *o = new_job(J_AUTO);
            if (o)
                snprintf(o->path, sizeof o->path, "%s", e->path), o->how = "folder", post(o, 0);
            continue;
        }
        /* a picture: fitted with the first settings and kept as "<its name>.gci", unless that is there already */
        char dir[1100], stem[80], dest[1300];
        stem_of(e->path, stem, sizeof stem);
        if (eimp_folder(EIMP_DIR_EMBLEMS, dir, sizeof dir) != 0)
            continue;
        snprintf(dest, sizeof dest, "%s/%s.gci", dir, stem);
        if (file_exists(dest))
            continue;
        job *o = new_job(J_AUTO);
        if (o)
            snprintf(o->path, sizeof o->path, "%s", e->path), o->how = "folder", post(o, 0);
    }
}

/* ---- the file list ---- */
/* the list's folders: Import, then Emblems' pictures (its emblem files are MINE's: menu_emblem_shelf.c) */
static const char *const s_list_word[EIMP_LIST_FOLDERS] = {"IMPORT", "EMBLEMS"};
static int list_dir(int f) { return f == 0 ? EIMP_DIR_IMPORT : EIMP_DIR_EMBLEMS; }
const char *eimp_list_word(int folder) { return folder >= 0 && folder < EIMP_LIST_FOLDERS ? s_list_word[folder] : ""; }

static void list_drop(int f)
{
    for (int i = 0; i < G.count[f]; i++)
        if (G.thumb[f] && G.thumb[f][i])
            menu_gx_image_free(G.thumb[f][i]);
    free(G.list[f]), free(G.thumb[f]), free(G.asked[f]);
    G.list[f] = NULL, G.thumb[f] = NULL, G.asked[f] = NULL, G.count[f] = 0, G.state[f] = 0;
    lock();
    s_list_gen[f]++;
    unlock();
}

void eimp_list_refresh(void)
{
    for (int f = 0; f < EIMP_LIST_FOLDERS; f++)
        if (G.state[f] == 2)
            list_drop(f);
}
void eimp_list_close(void)
{
    for (int f = 0; f < EIMP_LIST_FOLDERS; f++)
        if (G.state[f] == 2)
            list_drop(f);
}

static void list_result(job *j)
{
    const int f = j->folder == EIMP_DIR_IMPORT ? 0 : 1;
    if (f < 0 || f >= EIMP_LIST_FOLDERS || G.state[f] != 1)
        return;                                       /* (a list read again meanwhile: eimp_frame frees this one) */
    G.list[f] = j->list, G.count[f] = j->count, G.state[f] = 2;
    G.thumb[f] = calloc((size_t)(j->count ? j->count : 1), sizeof(menu_gx_image));
    G.asked[f] = calloc((size_t)(j->count ? j->count : 1), 1);
    j->list = NULL;                                   /* (kept: the job itself is freed by eimp_frame) */
}

int eimp_list(int f, const eimp_entry **at, int *count)
{
    *at = NULL, *count = 0;
    if (f < 0 || f >= EIMP_LIST_FOLDERS)
        return 1;
    if (G.state[f] == 0) {
        job *j = new_job(J_LIST);
        if (!j)
            return 1;
        j->folder = list_dir(f);
        G.state[f] = 1;
        post(j, 1);
    }
    if (G.state[f] != 2)
        return 0;
    *at = G.list[f], *count = G.count[f];
    return 1;
}

int eimp_list_thumb(int f, int i)
{
    if (f < 0 || f >= EIMP_LIST_FOLDERS || G.state[f] != 2 || i < 0 || i >= G.count[f])
        return 0;
    if (G.thumb[f][i])
        return G.thumb[f][i];
    if (!G.asked[f][i]) {
        job *j = new_job(J_THUMB);
        if (j) {
            G.asked[f][i] = 1;
            j->folder = f, j->index = i;
            lock();
            j->gen = s_list_gen[f];
            unlock();
            snprintf(j->path, sizeof j->path, "%s", G.list[f][i].path);
            post(j, 0);
        }
    }
    return 0;
}

static void thumb_result(job *j)
{
    const int f = j->folder, i = j->index;
    lock();
    const int stale = j->gen != s_list_gen[f];
    unlock();
    if (stale || G.state[f] != 2 || i >= G.count[f])
        return;
    G.list[f][i].kind = j->kind;
    G.list[f][i].bad = !j->ok;
    if (!j->ok)
        return;
    const int was = menu_gx_image_owner(MENU_GX_OWN_IMPORTS);
    const menu_gx_image im = menu_gx_image_new(64, 64, MENU_GX_RGBA8, 0);
    menu_gx_image_owner(was);
    if (im)
        menu_gx_image_write(im, 0, 0, 64, 64, j->thumb, 64 * 4);
    G.thumb[f][i] = im;
}
