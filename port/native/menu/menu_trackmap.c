/* menu_trackmap.c: a course's track drawn in 3D on a card (menu_trackmap.h; README.md "The track on a course card").
 *
 * The old launcher's course map (net/src/Launcher.App/Controls/CourseMap.cs, Launcher.Core/MapCamera.cs) drew a
 * course's road on the GPU, shaded by a light from above, turning once a minute about its middle at 30 to 50 degrees
 * above it. Its picture was the course select's preview model (stage/selstNN.gma), which only the Quick Play courses
 * have; where it was checked against the road it used the course file itself (Launcher.Tests
 * RealDiscCourseMapTests.RoadCentres, fzgx-tools Fzgx.Coli ColiTrackReader): the track nodes at 0x08/0x0C (12 bytes
 * each: checkpoint count, checkpoint pointer, segment), each checkpoint 0x50 bytes with the road's centre where it
 * starts at 0x18, where it ends at 0x34 and the road's width at 0x48. That file is what the game races on, so every
 * course has it (the story's too, and a custom track's); the cards draw from it, with the launcher's light and turn.
 *
 * The shape (once a course, on a thread of its own, in host memory, never the game's): the checkpoints joined into
 * lanes (a checkpoint carries on the lane whose end is where it starts; a split starts new lanes), each lane thinned to
 * what a card can show (Douglas-Peucker to 1/350 of the course's size), then a ribbon of the road's width (kept between
 * 1/24 and 1/11 of the course's size, so a card reads it) level across its way (in a loop that is the road itself),
 * shaded by the launcher's light (0.55 edge-on .. 1 facing it); the same ribbon flat on the ground under the course in
 * a tone a step up from the card's (its shadow: the height reads); a green bar across the start. The lanes go into one
 * strip each kind (joined by repeated vertices), and the three draws into one GX display list (menu_gx_list_put), kept
 * in host memory and drawn from there (menu_gx_list: gfx_host_list; until 2026-11-16 a copy of it went into
 * presentation memory at a card's first draw, given back when Course & Music closed). The fit: how far the shape stands across and down from
 * its middle at every turn (48) and tilt (5), measured once, so the lens at each moment is as large as the card lets it
 * be (the turning card's track keeps inside its frame, a little larger or smaller as it turns, and nothing jumps when a
 * card starts or stops turning). It stands still at the turn the card shows it largest in, its start the nearer way.
 *
 * A card's drawing (each frame: a few calls, nothing worked out per vertex): the frame's box written near in depth
 * (invisible), the frame itself written far (its colour), so the track is cut to the leaning frame and hides itself
 * where it passes behind itself; then the list, depth-tested, through one matrix, its colours times the card's tint.
 * MENU_TRACKMAP_TIME=1 logs what the cards cost the frame.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "menu.h"
#include "menu_internal.h"
#include "menu_gx.h"
#include "menu_trackmap.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif

#define COURSES 128          /* stage numbers 0..127 */
#define TURN_S 60.0          /* once round a minute (MapCamera.WholeCourse) */
#define TILT_S 23.0          /* 40 +- 10 degrees above it, every 23 s */
#define PITCH 40.0f
#define TILT 10.0f
#define DIST 2.6f            /* the camera stands this many course radii from the middle */
#define YAWS 48              /* the fit's turns (7.5 degrees apart) */
#define PITCHES 5            /* ... and tilts (30 .. 50 degrees, 5 apart) */
#define SHADOW 0x2F332FFFu   /* the ground under it: a tone up from the card (Theme.axaml HoverColor) */

enum { ST_NONE, ST_WANTED, ST_READING, ST_READY, ST_FAILED };

typedef struct shape {
    menu_gx_vert *road, *shadow, start[4];   /* (the build's; given back once the list is made) */
    int nroad, nshadow;
    uint8_t *list;           /* the shadow, the road and the start bar as one GX display list (menu_gx_list_put): host */
    uint32_t list_size;
    float r3;                /* the farthest point from the middle (3D) */
    float yaw0;              /* the turn it stands at: the one the card shows it largest in, its start nearer */
    float ext[YAWS][PITCHES][2];   /* the most it stands across and down from its middle, a unit of lens, at each turn
                                    * and tilt: the lens is fitted to the turn of the moment, so it fills the card */
    int checkpoints, points;
    double ms;
} shape;

static struct entry {
    int state;               /* ST_* (the reader's thread writes READY or FAILED) */
    shape s;
    float aspect;            /* the card's room across over down (asked with the first draw: the still turn's choice) */
    float turn;              /* seconds turned */
    double last;
} E[COURSES];
static int s_busy;           /* a read under way */

/* ---- the course file ---- */
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static float bef(const uint8_t *p)
{
    const uint32_t u = be32(p);
    float f;
    memcpy(&f, &u, 4);
    return f;
}
typedef struct pt { float p[3], w; int next; } pt;
typedef struct lane { int head, tail, n; } lane;

static double ms_now(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}
static float len3(const float *a) { return sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }

/* Douglas-Peucker over idx[0..n) (points of P), keep[] marked */
static void thin(const pt *P, const int *idx, int n, float tol, unsigned char *keep, int *stack)
{
    keep[0] = keep[n - 1] = 1;
    int top = 0;
    stack[top++] = 0, stack[top++] = n - 1;
    while (top) {
        const int b = stack[--top], a = stack[--top];
        if (b - a < 2)
            continue;
        const float *A = P[idx[a]].p, *B = P[idx[b]].p;
        const float d[3] = {B[0] - A[0], B[1] - A[1], B[2] - A[2]}, dl = len3(d);
        float worst = -1;
        int at = -1;
        for (int i = a + 1; i < b; i++) {
            const float *Q = P[idx[i]].p, e[3] = {Q[0] - A[0], Q[1] - A[1], Q[2] - A[2]};
            float dist;
            if (dl < 1e-4f)
                dist = len3(e);
            else {
                const float c[3] = {e[1] * d[2] - e[2] * d[1], e[2] * d[0] - e[0] * d[2], e[0] * d[1] - e[1] * d[0]};
                dist = len3(c) / dl;
            }
            if (dist > worst)
                worst = dist, at = i;
        }
        if (worst > tol) {
            keep[at] = 1;
            stack[top++] = a, stack[top++] = at, stack[top++] = at, stack[top++] = b;
        }
    }
}

static const float LIGHT[3] = {-0.3638034f, 0.9095086f, 0.2728526f};   /* (-0.4, 1, 0.3) normalised: the launcher's */

static uint32_t grey(float v, uint32_t a)
{
    const uint32_t g = (uint32_t)(255.0f * (v < 0 ? 0 : v > 1 ? 1 : v) + 0.5f);
    return g << 24 | g << 16 | g << 8 | a;
}
static void put(menu_gx_vert *v, const float p[3], uint32_t c)
{
    v->x = p[0], v->y = p[1], v->z = p[2], v->rgba = c, v->s = v->t = 0;
}

/* the shape from the course file's bytes; 0 when it has no track */
static int build(shape *s, const uint8_t *d, uint32_t n, float aspect)
{
    if (n < 0x10)
        return 0;
    const uint32_t nodes = be32(d + 8), at = be32(d + 12);
    if (nodes == 0 || nodes > 100000 || at < 0x10 || (uint64_t)at + 12ull * nodes > n)
        return 0;
    uint32_t total = 0;
    for (uint32_t i = 0; i < nodes; i++) {
        const uint32_t c = be32(d + at + 12 * i), cp = be32(d + at + 12 * i + 4);
        if (c > 10000 || (c && (cp < 0x10 || (uint64_t)cp + 0x50ull * c > n)))
            return 0;
        total += c;
    }
    if (total < 2 || total > 200000)
        return 0;
    pt *P = malloc(sizeof *P * 2 * total);
    lane *L = malloc(sizeof *L * total);
    int np = 0, nl = 0;
    if (!P || !L) {
        free(P), free(L);
        return 0;
    }
    /* the lanes: a checkpoint carries on the lane that ends where it starts (the newest such), else starts one */
    const float join = 8.0f;
    for (uint32_t i = 0; i < nodes; i++) {
        const uint32_t c = be32(d + at + 12 * i), cp = be32(d + at + 12 * i + 4);
        for (uint32_t k = 0; k < c; k++) {
            const uint8_t *q = d + cp + 0x50 * k;
            const float a[3] = {bef(q + 0x18), bef(q + 0x1C), bef(q + 0x20)}, b[3] = {bef(q + 0x34), bef(q + 0x38), bef(q + 0x3C)};
            const float w = bef(q + 0x48);
            if (!isfinite(a[0] + a[1] + a[2] + b[0] + b[1] + b[2] + w))
                continue;
            int l = -1;
            for (int j = nl - 1; j >= 0; j--) {
                const float *t = P[L[j].tail].p, e[3] = {t[0] - a[0], t[1] - a[1], t[2] - a[2]};
                if (e[0] * e[0] + e[1] * e[1] + e[2] * e[2] < join * join) {
                    l = j;
                    break;
                }
            }
            if (l < 0) {
                l = nl++;
                memcpy(P[np].p, a, sizeof a), P[np].w = w, P[np].next = -1;
                L[l].head = L[l].tail = np++, L[l].n = 1;
            }
            memcpy(P[np].p, b, sizeof b), P[np].w = w, P[np].next = -1;
            P[L[l].tail].next = np, L[l].tail = np++, L[l].n++;
        }
    }
    s->checkpoints = (int)total;
    /* the middle (of the extent), the size across the ground and in all */
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (int i = 0; i < np; i++)
        for (int k = 0; k < 3; k++)
            lo[k] = fminf(lo[k], P[i].p[k]), hi[k] = fmaxf(hi[k], P[i].p[k]);
    const float C[3] = {(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2};
    float R = 1, R3 = 1;
    for (int i = 0; i < np; i++) {
        float *p = P[i].p;
        p[0] -= C[0], p[1] -= C[1], p[2] -= C[2];
        R = fmaxf(R, sqrtf(p[0] * p[0] + p[2] * p[2])), R3 = fmaxf(R3, len3(p));
    }
    const float floor_y = lo[1] - C[1] - R * 0.03f, wmin = R / 24.0f, wmax = R / 11.0f, tol = R / 350.0f;
    /* each lane thinned; the ribbon and its shadow, a strip a lane joined by repeated vertices */
    int *idx = malloc(sizeof *idx * (size_t)np), *stack = malloc(sizeof *stack * 4 * (size_t)np);
    unsigned char *keep = malloc((size_t)np);
    menu_gx_vert *road = malloc(sizeof *road * (2 * (size_t)np + 4 * (size_t)nl)),
                 *shad = malloc(sizeof *shad * (2 * (size_t)np + 4 * (size_t)nl));
    if (!idx || !stack || !keep || !road || !shad) {
        free(P), free(L), free(idx), free(stack), free(keep), free(road), free(shad);
        return 0;
    }
    int nr = 0, ns = 0, kept = 0;
    float prev_lat[3] = {1, 0, 0};
    for (int l = 0; l < nl; l++) {
        int m = 0;
        for (int i = L[l].head; i >= 0; i = P[i].next)
            idx[m++] = i;
        if (m < 2)
            continue;
        memset(keep, 0, (size_t)m);
        thin(P, idx, m, tol, keep, stack);
        int k = 0;
        for (int i = 0; i < m; i++)
            if (keep[i])
                idx[k++] = idx[i];
        m = k, kept += m;
        float lat[3] = {prev_lat[0], prev_lat[1], prev_lat[2]};
        int have = 0;
        for (int i = 0; i < m; i++) {
            const float *p = P[idx[i]].p, *pa = P[idx[i > 0 ? i - 1 : i]].p, *pb = P[idx[i < m - 1 ? i + 1 : i]].p;
            float dir[3] = {pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2]};
            const float dl = len3(dir);
            if (dl > 1e-4f)
                dir[0] /= dl, dir[1] /= dl, dir[2] /= dl;
            const float flat = sqrtf(dir[0] * dir[0] + dir[2] * dir[2]);
            if (flat > 0.15f) {   /* level across the way (cross(dir, up)), turned the way it was (a loop's top) */
                float nl3[3] = {-dir[2] / flat, 0, dir[0] / flat};
                if (have && nl3[0] * lat[0] + nl3[2] * lat[2] < 0)
                    nl3[0] = -nl3[0], nl3[2] = -nl3[2];
                memcpy(lat, nl3, sizeof lat), have = 1;
            }
            float w = P[idx[i]].w;
            w = (w < wmin ? wmin : w > wmax ? wmax : w) * 0.5f;
            /* the ribbon's face: across x along; its shade under the light, either side up */
            float nrm[3] = {lat[1] * dir[2] - lat[2] * dir[1], lat[2] * dir[0] - lat[0] * dir[2], lat[0] * dir[1] - lat[1] * dir[0]};
            const float nn = len3(nrm);
            const float lit = nn > 1e-4f ? fabsf(nrm[0] * LIGHT[0] + nrm[1] * LIGHT[1] + nrm[2] * LIGHT[2]) / nn : 0.5f;
            const uint32_t c = grey(0.55f + 0.45f * lit, 0xFF);
            const float a[3] = {p[0] + lat[0] * w, p[1] + lat[1] * w, p[2] + lat[2] * w},
                        b[3] = {p[0] - lat[0] * w, p[1] - lat[1] * w, p[2] - lat[2] * w};
            const float sa[3] = {a[0], floor_y, a[2]}, sb[3] = {b[0], floor_y, b[2]};
            if (i == 0 && nr > 0) {   /* the join: the last vertex again, then this lane's first twice */
                road[nr] = road[nr - 1], nr++;
                put(&road[nr++], a, c);
                shad[ns] = shad[ns - 1], ns++;
                put(&shad[ns++], sa, SHADOW);
            }
            put(&road[nr++], a, c), put(&road[nr++], b, c);
            put(&shad[ns++], sa, SHADOW), put(&shad[ns++], sb, SHADOW);
        }
        memcpy(prev_lat, lat, sizeof lat);
    }
    /* the start: a green bar across the first checkpoint's start, a little over the road */
    if (be32(d + at) > 0) {   /* (its checkpoints were checked inside the file above) */
        const uint8_t *q = d + be32(d + at + 4);
        const float a[3] = {bef(q + 0x18) - C[0], bef(q + 0x1C) - C[1], bef(q + 0x20) - C[2]},
                    b[3] = {bef(q + 0x34) - C[0], bef(q + 0x38) - C[1], bef(q + 0x3C) - C[2]};
        float dir[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        const float dl = len3(dir), flat = sqrtf(dir[0] * dir[0] + dir[2] * dir[2]);
        if (dl > 1e-3f && flat > 1e-3f) {
            dir[0] /= dl, dir[1] /= dl, dir[2] /= dl;
            const float lat[3] = {-dir[2] * dl / flat, 0, dir[0] * dl / flat};
            float w = bef(q + 0x48);
            w = (w < wmin ? wmin : w > wmax ? wmax : w) * 0.5f * 2.4f;
            const float t = fmaxf(w * 0.3f, R / 50.0f), up = R / 250.0f;
            const float nrm[3] = {lat[1] * dir[2] - lat[2] * dir[1], lat[2] * dir[0] - lat[0] * dir[2], lat[0] * dir[1] - lat[1] * dir[0]};
            const float u = nrm[1] < 0 ? -up : up;
            float c4[4][3];
            for (int k = 0; k < 4; k++) {
                const float sx = k == 0 || k == 3 ? w : -w, sz = k < 2 ? -t : t;
                for (int j = 0; j < 3; j++)
                    c4[k][j] = a[j] + lat[j] * sx + dir[j] * sz + nrm[j] * u;
            }
            for (int k = 0; k < 4; k++)
                put(&s->start[k], c4[k], 0x3DFF6AFFu);
        }
    }
    free(P), free(L), free(idx), free(stack), free(keep);
    if (nr < 4) {
        free(road), free(shad);
        return 0;
    }
    s->road = road, s->nroad = nr, s->shadow = shad, s->nshadow = ns, s->points = kept, s->r3 = R3;
    /* the fit: at each turn and tilt the most it stands across and down from its middle */
    const float D = DIST * R3;
    for (int yi = 0; yi < YAWS; yi++)
        for (int pi = 0; pi < PITCHES; pi++) {
            const float yaw = (float)yi * 6.2831853f / YAWS, pitch = (PITCH - TILT + 2 * TILT * (float)pi / (PITCHES - 1)) * 0.017453293f;
            const float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
            float mx = 1e-6f, my = 1e-6f;
            for (int pass = 0; pass < 2; pass++) {
                const menu_gx_vert *v = pass ? shad : road;
                const int nv = pass ? ns : nr;
                for (int i = 0; i < nv; i++) {
                    const float x1 = cy * v[i].x + sy * v[i].z, z1 = -sy * v[i].x + cy * v[i].z;
                    const float y2 = cp * v[i].y - sp * z1, z2 = sp * v[i].y + cp * z1 - D;
                    if (z2 > -1e-3f)
                        continue;
                    mx = fmaxf(mx, fabsf(x1 / -z2)), my = fmaxf(my, fabsf(y2 / -z2));
                }
            }
            s->ext[yi][pi][0] = mx, s->ext[yi][pi][1] = my;
        }
    /* the turn it stands at: the one (at the middle tilt) the card shows it largest in; of those within 3%, the one
     * with the start nearer */
    float best = 0;
    for (int yi = 0; yi < YAWS; yi++) {
        const float *e = s->ext[yi][PITCHES / 2];
        best = fmaxf(best, fminf(aspect / e[0], 1.0f / e[1]));
    }
    float pick = -1e30f;
    for (int yi = 0; yi < YAWS; yi++) {
        const float *e = s->ext[yi][PITCHES / 2], yaw = (float)yi * 6.2831853f / YAWS;
        const float k = fminf(aspect / e[0], 1.0f / e[1]);
        const float z1 = -sinf(yaw) * s->start[0].x + cosf(yaw) * s->start[0].z;   /* (the camera's way is +z) */
        const float score = (k >= best * 0.97f ? 2.0f : 0.0f) + k / best + (z1 > 0 ? 0.5f : 0.0f);
        if (score > pick)
            pick = score, s->yaw0 = yaw;
    }
    /* the list: the shadow first, then the road, then the start bar (drawn in that order, depth-tested) */
    const int has_start = s->start[0].rgba != 0;
    const uint32_t size = menu_gx_list_put(NULL, MENU_GX_STRIP, shad, ns) + menu_gx_list_put(NULL, MENU_GX_STRIP, road, nr) +
                          (has_start ? menu_gx_list_put(NULL, MENU_GX_QUADS, s->start, 4) : 0);
    s->list_size = (size + 31u) & ~31u;
    s->list = calloc(1, s->list_size);   /* (the pad: GX's no-operation, 0) */
    if (!s->list) {
        free(road), free(shad);
        return 0;
    }
    uint32_t o = 0;
    o += menu_gx_list_put(s->list + o, MENU_GX_STRIP, shad, ns);
    o += menu_gx_list_put(s->list + o, MENU_GX_STRIP, road, nr);
    if (has_start)
        menu_gx_list_put(s->list + o, MENU_GX_QUADS, s->start, 4);
    free(road), free(shad);
    s->road = s->shadow = NULL;
    return 1;
}

/* ---- the reader: one course at a time, on a thread of its own ---- */
static void job_run(uint32_t course)
{
    struct entry *e = &E[course];
    const double t0 = ms_now();
    char path[64];
    snprintf(path, sizeof path, "/stage/COLI_COURSE%02u.lz", course);
    uint32_t n = 0;
    uint8_t *bytes = menu_game_file ? menu_game_file(path, &n) : NULL;
    shape s;
    memset(&s, 0, sizeof s);
    const int had = bytes != NULL, ok = had && build(&s, bytes, n, e->aspect > 0.1f ? e->aspect : 1.6f);
    free(bytes);
    s.ms = ms_now() - t0;
    if (ok) {
        e->s = s;
        fprintf(stderr, "menu: the track of course %u (%s): %d checkpoints, %d points drawn, %d + %d vertices, %.1f ms (its own thread)\n",
                course, path + 1, s.checkpoints, s.points, s.nroad, s.nshadow, s.ms);
    } else
        fprintf(stderr, "menu: the track of course %u: %s %s (%.1f ms)\n", course, path + 1, had ? "has no track to draw" : "is not on the disc", s.ms);
    __atomic_store_n(&e->state, ok ? ST_READY : ST_FAILED, __ATOMIC_RELEASE);
    __atomic_store_n(&s_busy, 0, __ATOMIC_RELEASE);
}
#ifdef _WIN32
static DWORD WINAPI job_thread(LPVOID j) { job_run((uint32_t)(uintptr_t)j); return 0; }
#else
static void *job_thread(void *j) { job_run((uint32_t)(uintptr_t)j); return NULL; }
#endif
static void pump(void)
{
    if (__atomic_load_n(&s_busy, __ATOMIC_ACQUIRE))
        return;
    for (uint32_t c = 0; c < COURSES; c++) {
        if (E[c].state != ST_WANTED)
            continue;
        E[c].state = ST_READING;
        __atomic_store_n(&s_busy, 1, __ATOMIC_RELEASE);
        void *arg = (void *)(uintptr_t)c;
#ifdef _WIN32
        HANDLE h = CreateThread(NULL, 256 * 1024, job_thread, arg, 0, NULL);
        if (!h)
            job_run(c);
        else
            CloseHandle(h);
#else
        pthread_t th;
        if (pthread_create(&th, NULL, job_thread, arg) != 0)
            job_run(c);
        else
            pthread_detach(th);
#endif
        return;
    }
}

/* (render1-vk125) the courses' tracks read ahead (menu_trackmap.h): each frame of the menu, the reader one course at a
 * time on its own thread, so a card has its track from its first frame */
void trackmap_prepare(const uint32_t *courses, int n)
{
    for (int i = 0; i < n; i++)
        if (courses[i] < COURSES && __atomic_load_n(&E[courses[i]].state, __ATOMIC_ACQUIRE) == ST_NONE)
            E[courses[i]].state = ST_WANTED;
    pump();
}

/* ---- MENU_TRACKMAP_TIME=1: what the cards' drawing costs the frame (the CPU's: the calls and their vertices), logged
 * every 600 frames that drew one ---- */
static struct { int on; double frame_now, us, us_sum, us_max; long frames, cards, verts; } T = {.on = -1};
static void time_frame(double now)
{
    if (now == T.frame_now)
        return;
    if (T.frame_now != 0) {
        T.us_sum += T.us, T.us_max = fmax(T.us_max, T.us), T.frames++;
        if (T.frames == 600) {
            fprintf(stderr, "menu: the cards' tracks: %.1f us a frame on average, %.1f at most, %.1f cards and %.0f vertices a frame (600 frames)\n",
                    T.us_sum / 600, T.us_max, (double)T.cards / 600, (double)T.verts / 600);
            T.us_sum = T.us_max = 0, T.frames = T.cards = T.verts = 0;
        }
    }
    T.frame_now = now, T.us = 0;
}

/* ---- a card ---- */
static void card_quad(menu_gx_vert *v, const float (*p)[2], const trackmap_card *c, float depth, float fx, float fy,
                      uint32_t rgba)
{
    for (int k = 0; k < 4; k++) {
        v[k].x = (p[k][0] - c->cx) * depth / fx, v[k].y = -(p[k][1] - c->cy) * depth / fy, v[k].z = -depth;
        v[k].rgba = rgba, v[k].s = v[k].t = 0;
    }
}

static int draw(uint32_t course, const trackmap_card *c);
int trackmap_draw(uint32_t course, const trackmap_card *c)
{
    if (menu_gx_mask_pass || course >= COURSES)
        return course >= COURSES ? -1 : 1;
    if (T.on < 0) {
        const char *t = getenv("MENU_TRACKMAP_TIME");
        T.on = t && t[0] == '1';
    }
    if (!T.on)
        return draw(course, c);
    time_frame(c->now);
    const double t0 = ms_now();
    const int r = draw(course, c);
    T.us += (ms_now() - t0) * 1000.0, T.cards++;
    if (r > 0)
        T.verts += 8 + E[course].s.nroad + E[course].s.nshadow + 4;   /* (the list's are the GPU's to read) */
    return r;
}
static int draw(uint32_t course, const trackmap_card *c)
{
    struct entry *e = &E[course];
    int st = __atomic_load_n(&e->state, __ATOMIC_ACQUIRE);
    if (st == ST_NONE)
        e->aspect = c->half_w / fmaxf(c->half_h, 1.0f), e->state = st = ST_WANTED;
    pump();
    if (st == ST_FAILED)
        return -1;
    const float W = (float)menu_gx_efb_width(), H = (float)menu_gx_efb_height();
    if (st != ST_READY) {   /* the frame alone, flat */
        menu_gx_2d();
        menu_gx_vert v[4];
        for (int k = 0; k < 4; k++)
            v[k].x = c->corner[k][0], v[k].y = c->corner[k][1], v[k].z = -0.5f, v[k].rgba = c->ground, v[k].s = v[k].t = 0;
        menu_gx_draw(MENU_GX_QUADS, v, 4, 0);
        return 0;
    }
    const shape *s = &e->s;
    /* the turn: only while looked at (a long gap, a frame not drawn: no jump) */
    if (c->turning && e->last > 0 && c->now > e->last && c->now - e->last < 0.25)
        e->turn += (float)(c->now - e->last);
    e->last = c->turning ? c->now : 0;
    const double tt = e->turn;
    const float yaw = s->yaw0 + (float)(tt / TURN_S * 6.283185307), pitch_deg = PITCH + TILT * sinf((float)(tt / TILT_S * 6.283185307));
    /* the lens: as large as the room lets it be at this turn and tilt (the table's, between its steps), at the EFB's
     * pixel shape */
    float u = (yaw / 6.2831853f - floorf(yaw / 6.2831853f)) * YAWS, w = (pitch_deg - (PITCH - TILT)) / (2 * TILT) * (PITCHES - 1);
    w = w < 0 ? 0 : w > PITCHES - 1 ? PITCHES - 1 : w;
    const int y0 = (int)u % YAWS, y1 = (y0 + 1) % YAWS, p0 = (int)w < PITCHES - 1 ? (int)w : PITCHES - 2;
    u -= floorf(u), w -= (float)p0;
    float ex[2];
    for (int k = 0; k < 2; k++)
        ex[k] = (s->ext[y0][p0][k] * (1 - u) + s->ext[y1][p0][k] * u) * (1 - w) +
                (s->ext[y0][p0 + 1][k] * (1 - u) + s->ext[y1][p0 + 1][k] * u) * w;
    const float F = fminf(c->half_w / ex[0], c->half_h / ex[1]), fx = F * c->ax, fy = F * c->ay;
    const float D = DIST * s->r3, n = fmaxf(D - 1.6f * s->r3, D * 0.05f), f = D + 1.6f * s->r3;
    const float proj[7] = {0, 2 * fx / W, 1 - 2 * c->cx / W, 2 * fy / H, 2 * c->cy / H - 1, -n / (f - n), -(f * n) / (f - n)};
    menu_gx_load_projection(proj);
    mtx34 m;
    m34_identity(&m);
    menu_gx_load_mtx(&m);
    /* the frame's box near in depth (nothing drawn), the frame far (its colour): the track inside it only. The box
     * takes in the track's room too (with a margin for the lens's steps), so a frame cut short (the picker's list
     * cuts a card at its edges) still hides the track beyond the cut */
    float lo[2] = {c->cx - 1.25f * c->half_w * fabsf(c->ax), c->cy - 1.25f * c->half_h * fabsf(c->ay)},
          hi[2] = {c->cx + 1.25f * c->half_w * fabsf(c->ax), c->cy + 1.25f * c->half_h * fabsf(c->ay)};
    for (int k = 0; k < 4; k++)
        for (int j = 0; j < 2; j++)
            lo[j] = fminf(lo[j], c->corner[k][j]), hi[j] = fmaxf(hi[j], c->corner[k][j]);
    const float box[4][2] = {{lo[0] - 1, lo[1] - 1}, {hi[0] + 1, lo[1] - 1}, {hi[0] + 1, hi[1] + 1}, {lo[0] - 1, hi[1] + 1}};
    menu_gx_vert v[4];
    menu_gx_depth(MENU_GX_DEPTH_WRITE);
    card_quad(v, box, c, n * 1.02f, fx, fy, 0x00000000u);
    menu_gx_draw(MENU_GX_QUADS, v, 4, 0);
    card_quad(v, c->corner, c, f * 0.98f, fx, fy, c->ground);
    menu_gx_draw(MENU_GX_QUADS, v, 4, 0);
    /* the track: turned, tilted, stood back */
    const float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch_deg * 0.017453293f), sp = sinf(pitch_deg * 0.017453293f);
    /* (Mirror mode: the course as it is raced, left and right swapped: the track's x negated; the list is drawn with no culling) */
    const float mx = menu_mirrored && menu_mirrored() ? -1.0f : 1.0f;
    const mtx34 t = {{{mx * cy, 0, sy, 0}, {mx * sp * sy, cp, -sp * cy, 0}, {-mx * cp * sy, sp, cp * cy, -D}}};
    menu_gx_load_mtx(&t);
    menu_gx_depth(MENU_GX_DEPTH_TEST);
    menu_gx_list(s->list, s->list_size, c->tint);   /* (the shape's own list: kept for the program's life) */
    menu_gx_depth(MENU_GX_DEPTH_OFF);
    menu_gx_2d();
    return 1;
}
