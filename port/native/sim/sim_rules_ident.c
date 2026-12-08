/* sim_rules_ident.c: Aurora's draw identities (rule-sites-ident.tsv), what each draw IS by the game's own records, told
 * beside the draw marks (sim_rules_picture.c) as two more words a draw: the material and the object (gfx.h
 * gfx_draw_ident; Aurora's GXAurora.h GX_AURORA_SET_DRAW_IDENT, aurora_present.h AURORA_IDENT_*). Drawing only:
 * memory is read, never written; nothing here is read by a step (a trace is the same with and without). Nothing is
 * told unless Aurora asks for it (AURORA_FEATURE_DRAW_IDENT: the G-buffer or the rays are on), so with both off the
 * stream is byte for byte the one before.
 *
 *   ident_mesh, ident_mesh_end      the model renderer's mesh draw (fn_800789D8, fn_80078360) and the course loop's
 *                                   one-material models (fn_1_9BBE4 before fn_80077E0C): the mesh record's material
 *   ident_place, ident_end          the course loop fn_1_9BBE4, each placement drawn: what the course piece is
 *   ident_part                      a custom machine's part draw (fn_1_151C3C .. fn_1_151C78): body, cockpit, booster
 *   ident_queued, ident_deferred    DrawOrdSys (fn_1_5489C, fn_1_547F8): a deferred draw keeps the object it was
 *                                   queued under (the course's translucent meshes are drawn after the loop)
 *
 * The records (port/native/gfx/README.md "Draw identities from the game's records"; fzgx-docs research/layer-blending.md,
 * course-file.md, track-segments.md):
 *   - the mesh (0x60 bytes, SMB's shape): +0 render flags, +0x12 layer count, +0x16 the layer indices, +0x40 the blend
 *     factors; the layers (0x20 bytes at the model's +0x40): +0 flags (type: 0x1 reflection, 0x2 bump, 0x2000 alpha
 *     mask, 0x8000 world specular, none plain), +8 the texture (null: the game skips the layer), +0xC the reflection
 *     strength, +0x10 the combine word (colour op, alpha op);
 *   - the model (GCMF): +4 attributes (0x1 16-bit vertices, 0xC skinned), +0x14 the radius, +0x1A the opaque meshes,
 *     +0x1C the translucent ones, +0x20 the header's size (the first mesh);
 *   - the placement (0x40): +0 its flags: 0x80000 or 0x10 the track (drawn with destination alpha 128, where the
 *     machines' drop shadows fall: fn_1_9BBE4's fn_1_566EC(1, 128) path), 0x200000 the sky (the dome drawn last, with
 *     no LOD fade), 0x800 depth writes off; +8 the scene object (+0xC its collider: +0 flags 0x4000 a mine); +0xC
 *     place, +0x18 turn, +0x20 scale, +0x30 animation, +0x38 skeleton, +0x3C its own matrix;
 *   - the course header (main.rel .bss 0x3BE0): +0x08/+0x0C the track nodes (0xC: count, checkpoints, segment), a
 *     checkpoint 0x50 bytes (+0x18 the start's centre, +0x34 the end's, +0x40/+0x44 lap distances, +0x48 width);
 *     +0x10/+0x14 the AI areas (0x14: lap distances, across from -0.5 to 0.5, type in the top byte: 1 recover, 3 boost,
 *     4 jump); +0x1C the static collision (+0x24 triangles of 0x58, +0x28 a grid a surface type, +0x60 the grids' box,
 *     +0x78 quads of 0x70, +0x7C their grids).
 * No names and no tables of courses or models: a custom course or machine gets its identities the same way.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stddef.h>

#include "sim_image.h"

/* the renderer's gfx_draw_ident, set when Aurora starts and asks for identities (gfx_aurora.c); none: nothing told */
void (*sim_draw_ident)(uint32_t material, uint32_t object);

/* ---- the words (aurora_present.h AURORA_IDENT_*: the same bits) ---- */
#define M_ON 0x80000000u            /* a mesh record is drawing */
#define M_UNLIT (1u << 2)
#define M_REFLECT (1u << 3)
#define M_REFLECT_MUL (1u << 4)
#define M_SPECULAR (1u << 5)
#define M_MASK (1u << 6)
#define M_BUMP (1u << 7)
#define M_ADD (1u << 8)             /* a plain layer that adds its texture (combine colour op 1: glow, light map) */
#define M_VERTEX (1u << 9)
#define M_DISTORT (1u << 10)
#define M_MATCOLOUR (1u << 11)
#define M_SIMPLE (1u << 12)
#define M_NOFOG (1u << 13)
#define M_TWOSIDED (1u << 14)
#define M_TRANSLUCENT (1u << 15)    /* in the model's second (translucent) mesh list */
#define M_SRC_SHIFT 16              /* 3 bits: the blend's source factor (GX codes) */
#define M_DST_SHIFT 19              /* 3 bits: its destination factor */
#define M_K_SHIFT 22                /* 8 bits: the strongest reflection layer's strength */
#define M_TEXALPHA (1u << 30)       /* a plain layer multiplies in its texture's alpha (alpha op 0) */

enum {
    K_NONE = 0, K_ROAD = 1, K_SIDE = 2, K_TRACK_OTHER = 3, K_GROUND = 4, K_BUILDING = 5, K_SKY = 6, K_TRACK = 7,
    K_MACHINE_BODY = 17, K_MACHINE_COCKPIT = 18, K_MACHINE_BOOSTER = 19,
};
#define O_STRIP_SHIFT 5             /* 5 bits: 1 + a static collision surface type, 16 + an AI area's type */
#define O_TRACKFLAG (1u << 10)
#define O_SKYFLAG (1u << 11)
#define O_NODEPTH (1u << 12)
#define O_ANIMATED (1u << 13)
#define O_COLLIDER (1u << 14)
#define O_MINE (1u << 15)
#define O_INDEX_SHIFT 16

#define COURSE_HEADER_P SIM_BSS(0x3BE0)

static int in_ram(uint32_t a) { return a >= 0x80000000u && a < 0x817FFFC0u; }

/* ---- told only on a change ---- */
static uint32_t id_material, told_material, told_object;
#define OBJ_DEPTH 16u
static struct { uint32_t object, record; } obj_stack[OBJ_DEPTH];
static uint32_t obj_depth;
static uint32_t id_mesh_object;   /* the object refined for the mesh drawing (a track mesh's road or side), 0: the stack's */
static uint32_t obj_now(void) { return obj_depth ? obj_stack[(obj_depth > OBJ_DEPTH ? OBJ_DEPTH : obj_depth) - 1u].object : 0u; }
static uint32_t rec_now(void) { return obj_depth ? obj_stack[(obj_depth > OBJ_DEPTH ? OBJ_DEPTH : obj_depth) - 1u].record : 0u; }
static void tell(void)
{
    if (!sim_draw_ident)
        return;
    const uint32_t o = id_mesh_object ? id_mesh_object : obj_now();
    if (id_material != told_material || o != told_object) {
        told_material = id_material, told_object = o;
        sim_draw_ident(id_material, o);
    }
}
static void obj_push(uint32_t object, uint32_t record)
{
    if (obj_depth < OBJ_DEPTH)
        obj_stack[obj_depth].object = object, obj_stack[obj_depth].record = record;
    obj_depth++;
    tell();
}
void sim_rule_ident_end(void)
{
    if (obj_depth)
        obj_depth--;
    tell();
}

/* ---- a few float helpers (no libc in the rules) ---- */
static float fabs_(float x) { return x < 0 ? -x : x; }
static float sqrt_(float x) { return x > 0 ? __builtin_sqrtf(x) : 0.f; }
/* sine and cosine of a game angle (0x10000 a turn), to a few 1e-4: enough to place a vertex for a classification */
static void sincos_(int32_t a, float *s, float *c)
{
    const float t = (float)(int16_t)(uint16_t)a * (3.14159265f / 32768.f);   /* -pi .. pi */
    const float h = t * 0.5f, h2 = h * h;
    /* half-angle series, then the double-angle forms */
    const float sh = h * (1.f - h2 / 6.f * (1.f - h2 / 20.f * (1.f - h2 / 42.f * (1.f - h2 / 72.f))));
    const float ch = 1.f - h2 / 2.f * (1.f - h2 / 12.f * (1.f - h2 / 30.f * (1.f - h2 / 56.f)));
    *s = 2.f * sh * ch, *c = ch * ch - sh * sh;
}

/* ============================================================================================================
 * The material: the mesh record and its layers, as fn_80075908 and its layer loop fn_80076CD4 read them
 * ============================================================================================================ */
/* the mesh after `mesh` in its model (fn_800789D8's walk: the two lists, then the secondary block) */
static uint32_t mesh_next(uint32_t mesh)
{
    const uint8_t lists = sim_g8(mesh + 0x13u);
    uint32_t at = mesh + 0x60u + (lists & 1u ? sim_g32(mesh + 0x28u) : 0u) + (lists & 2u ? sim_g32(mesh + 0x2Cu) : 0u);
    if (lists & 0xCu)
        at += 32u + sim_g32(at + 8u) + sim_g32(at + 12u);
    return at;
}
/* 1 when `mesh` is in its model's translucent list (the model's +0x1A opaque meshes come first) */
static int mesh_translucent(uint32_t model, uint32_t mesh)
{
    if (!in_ram(model) || !in_ram(mesh))
        return 0;
    const uint32_t opaque = sim_g16(model + 0x1Au), all = opaque + sim_g16(model + 0x1Cu);
    uint32_t at = model + sim_g32(model + 0x20u);
    for (uint32_t i = 0; i < all && i < 256u && in_ram(at); i++, at = mesh_next(at))
        if (at == mesh)
            return i >= opaque;
    return 0;
}
static uint32_t material_of(uint32_t model, uint32_t mesh, uint32_t layers)
{
    if (!in_ram(mesh))
        return 0;
    const uint32_t rf = sim_g32(mesh);
    uint32_t n = sim_g8(mesh + 0x12u), w = M_ON | (n > 3u ? 3u : n);
    if (rf & 0x1u) w |= M_UNLIT;
    if (rf & 0x2u) w |= M_TWOSIDED;
    if (rf & 0x4u) w |= M_NOFOG;
    if (rf & 0x8u) w |= M_MATCOLOUR;
    if (rf & 0x80u) w |= M_SIMPLE;
    if (rf & 0x100u) w |= M_VERTEX;
    if (rf & 0x200u) w |= M_DISTORT;
    const uint32_t blend = sim_g32(mesh + 0x40u);
    const uint32_t src = rf & 0x20u ? blend & 0xFu : 4u, dst = rf & 0x40u ? blend >> 4 & 0xFu : 5u;
    w |= (src & 7u) << M_SRC_SHIFT | (dst & 7u) << M_DST_SHIFT;
    uint32_t k = 0;
    if (!(rf & 0x80u) && in_ram(layers))
        for (uint32_t i = 0; i < n && i < 3u; i++) {
            const uint16_t idx = sim_g16(mesh + 0x16u + 2u * i);
            if (idx == 0xFFFFu)
                break;
            const uint32_t l = layers + (uint32_t)idx * 0x20u;
            if (!in_ram(l) || sim_g32(l + 8u) == 0)   /* no texture: the layer loop skips it */
                continue;
            const uint32_t lf = sim_g32(l), comb = sim_g32(l + 0x10u);
            if ((lf & 0x50A003u) == 0) {
                if ((comb & 0xFu) == 1u) w |= M_ADD;
                if ((comb >> 4 & 0xFu) == 0u) w |= M_TEXALPHA;
            } else if (lf & 0x2000u)
                w |= M_MASK;
            else if (lf & 0x2u)
                w |= M_BUMP;
            else if (lf & 0x1u) {
                const uint32_t s = lf & 0x100000u ? sim_g8(l + 0xCu) : 0x80u;
                w |= M_REFLECT | (lf & 0x400000u ? M_REFLECT_MUL : 0u);
                k = s > k ? s : k;
            } else
                w |= M_SPECULAR;
        }
    w |= (k & 0xFFu) << M_K_SHIFT;
    if (mesh_translucent(model, mesh))
        w |= M_TRANSLUCENT;
    return w;
}

/* ============================================================================================================
 * The course: what each placement is, and on the track what each of its meshes is, from the course's own data
 * ============================================================================================================ */
#define CP_MOST 2048u
static struct {
    uint32_t header, places, place_count, nodes, key;
    float extent;                              /* the static collision grids' box, its longer side */
    uint32_t cps;
    float s[CP_MOST][3], e[CP_MOST][3], w[CP_MOST], d0[CP_MOST], d1[CP_MOST];
} course;

static void course_load(uint32_t header)
{
    course.header = header, course.cps = 0, course.extent = 0;
    course.places = sim_g32(header + 0x54u), course.place_count = sim_g32(header + 0x48u);
    course.nodes = sim_g32(header + 0x0Cu);
    const uint32_t nodes = sim_g32(header + 0x08u);
    for (uint32_t i = 0; i < nodes && i < 4096u && in_ram(course.nodes); i++) {
        const uint32_t node = course.nodes + i * 0xCu, count = sim_g32(node), cp = sim_g32(node + 4u);
        for (uint32_t j = 0; j < count && j < 8u && in_ram(cp) && course.cps < CP_MOST; j++) {
            const uint32_t c = cp + j * 0x50u, n = course.cps++;
            for (int a = 0; a < 3; a++)
                course.s[n][a] = sim_gf(c + 0x18u + 4u * (uint32_t)a), course.e[n][a] = sim_gf(c + 0x34u + 4u * (uint32_t)a);
            course.d0[n] = sim_gf(c + 0x40u), course.d1[n] = sim_gf(c + 0x44u), course.w[n] = sim_gf(c + 0x48u);
        }
    }
    const uint32_t scm = sim_g32(header + 0x1Cu);
    if (in_ram(scm)) {
        const float x = sim_gf(scm + 0x68u) * (float)sim_g32(scm + 0x70u), z = sim_gf(scm + 0x6Cu) * (float)sim_g32(scm + 0x74u);
        course.extent = x > z ? x : z;
    }
}
/* the course this frame draws (its data again when another came: a demo course change, a race from the menu) */
static int course_now(void)
{
    const uint32_t header = sim_g32(COURSE_HEADER_P);
    if (!in_ram(header))
        return 0;
    const uint32_t key = sim_g32(header + 0x54u) ^ sim_g32(header + 0x48u) * 2654435761u ^ sim_g32(header + 0x0Cu) * 40503u;
    if (header != course.header || key != course.key) {
        course_load(header);
        course.key = key;
        extern void sim_ident_cache_clear(void);
        sim_ident_cache_clear();
    }
    return 1;
}

/* the placement's matrix as fn_1_9BBE4 makes it: its own (+0x3C), else place x turn z, y, x x scale (3x4, rows) */
static float place_m[12];
static void place_matrix(uint32_t rec)
{
    const uint32_t own = sim_g32(rec + 0x3Cu);
    if (in_ram(own)) {
        for (uint32_t i = 0; i < 12u; i++)
            place_m[i] = sim_gf(own + 4u * i);
        return;
    }
    float sx, cx, sy, cy, sz, cz;
    sincos_((int16_t)sim_g16(rec + 0x18u), &sx, &cx);
    sincos_((int16_t)sim_g16(rec + 0x1Au), &sy, &cy);
    sincos_((int16_t)sim_g16(rec + 0x1Cu), &sz, &cz);
    /* R = Rz Ry Rx */
    const float r[9] = {cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx,
                        sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx,
                        -sy, cy * sx, cy * cx};
    const float sc[3] = {sim_gf(rec + 0x20u), sim_gf(rec + 0x24u), sim_gf(rec + 0x28u)};
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++)
            place_m[i * 4 + j] = r[i * 3 + j] * sc[j];
        place_m[i * 4 + 3] = sim_gf(rec + 0xCu + 4u * (uint32_t)i);
    }
}

/* the nearest checkpoint's centre line: distance from it, its width, the lap distance there, the signed across */
static int track_at(const float p[3], float *dist, float *width, float *lap, float *across, float off[3])
{
    float best = 1e30f;
    uint32_t bi = 0;
    float bt = 0;
    for (uint32_t i = 0; i < course.cps; i++) {
        const float *s = course.s[i], *e = course.e[i];
        const float d[3] = {e[0] - s[0], e[1] - s[1], e[2] - s[2]}, q[3] = {p[0] - s[0], p[1] - s[1], p[2] - s[2]};
        const float dd = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
        float t = dd > 0 ? (q[0] * d[0] + q[1] * d[1] + q[2] * d[2]) / dd : 0;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        const float r[3] = {q[0] - d[0] * t, q[1] - d[1] * t, q[2] - d[2] * t};
        const float l = r[0] * r[0] + r[1] * r[1] + r[2] * r[2];
        if (l < best)
            best = l, bi = i, bt = t;
    }
    if (best >= 1e30f)
        return 0;
    *dist = sqrt_(best), *width = course.w[bi], *lap = course.d0[bi] + (course.d1[bi] - course.d0[bi]) * bt;
    /* across: along the right of the centre line by the world's up (none where the line runs nearly upright) */
    const float *s = course.s[bi], *e = course.e[bi];
    float f[3] = {e[0] - s[0], e[1] - s[1], e[2] - s[2]};
    for (int i = 0; i < 3; i++)   /* the centre line's nearest point out to p */
        off[i] = p[i] - (s[i] + f[i] * bt);
    const float fl = sqrt_(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    *across = 9.f;
    if (fl > 0 && fabs_(f[1] / fl) < 0.9f && *width > 0) {
        const float right[3] = {-f[2], 0, f[0]};   /* forward x up */
        const float rl = sqrt_(right[0] * right[0] + right[2] * right[2]);
        const float c[3] = {s[0] + f[0] * bt, s[1] + f[1] * bt, s[2] + f[2] * bt};
        *across = ((p[0] - c[0]) * right[0] + (p[2] - c[2]) * right[2]) / rl / *width;
    }
    return 1;
}

/* 1 + the static collision surface type the point lies on (within a metre of the plane, inside its edges), 0 none */
static uint32_t surface_at(const float p[3])
{
    const uint32_t scm = sim_g32(course.header + 0x1Cu);
    if (!in_ram(scm))
        return 0;
    const float cw = sim_gf(scm + 0x68u), cl = sim_gf(scm + 0x6Cu);
    const uint32_t nx = sim_g32(scm + 0x70u), nz = sim_g32(scm + 0x74u);
    if (!(cw > 0) || !(cl > 0) || nx == 0 || nz == 0 || nx * nz > 256u)
        return 0;
    const float fx = (p[0] - sim_gf(scm + 0x60u)) / cw, fz = (p[2] - sim_gf(scm + 0x64u)) / cl;
    if (fx < 0 || fz < 0 || fx >= (float)nx || fz >= (float)nz)
        return 0;
    const uint32_t cell = (uint32_t)fz * nx + (uint32_t)fx;
    for (uint32_t pass = 0; pass < 2u; pass++) {
        const uint32_t list = sim_g32(scm + (pass ? 0x78u : 0x24u)), corners = pass ? 4u : 3u, size = pass ? 0x70u : 0x58u;
        for (uint32_t t = 0; t < 14u; t++) {
            const uint32_t grid = sim_g32(scm + (pass ? 0x7Cu : 0x28u) + 4u * t);
            if (!in_ram(grid) || !in_ram(list))
                continue;
            uint32_t at = sim_g32(grid + 4u * cell);
            for (uint32_t k = 0; in_ram(at) && k < 512u; k++, at += 2u) {
                const uint16_t idx = sim_g16(at);
                if (idx == 0xFFFFu)
                    break;
                const uint32_t f = list + (uint32_t)idx * size;
                const float n[3] = {sim_gf(f + 4u), sim_gf(f + 8u), sim_gf(f + 12u)};
                if (fabs_(n[0] * p[0] + n[1] * p[1] + n[2] * p[2] + sim_gf(f)) > 1.f)
                    continue;
                int inside = 1;
                for (uint32_t c = 0; c < corners && inside; c++) {
                    const uint32_t v = f + 0x10u + 12u * c, en = f + 0x10u + 12u * corners + 12u * c;
                    const float q[3] = {p[0] - sim_gf(v), p[1] - sim_gf(v + 4u), p[2] - sim_gf(v + 8u)};
                    const float m[3] = {sim_gf(en), sim_gf(en + 4u), sim_gf(en + 8u)};
                    const float ml = sqrt_(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
                    inside = ml > 0 && (q[0] * m[0] + q[1] * m[1] + q[2] * m[2]) >= -0.5f * ml;
                }
                if (inside)
                    return 1u + t;
            }
        }
    }
    return 0;
}

/* the AI area's type the point lies in (on the road, by lap distance and across: 1 recover, 3 boost, 4 jump), 0 none */
static uint32_t area_at(float lap, float across)
{
    const uint32_t n = sim_g32(course.header + 0x10u), list = sim_g32(course.header + 0x14u);
    if (across > 1.f || !in_ram(list))
        return 0;
    for (uint32_t i = 0; i < n && i < 1024u; i++) {
        const uint32_t a = list + i * 0x14u;
        const float d0 = sim_gf(a), d1 = sim_gf(a + 4u), lo = sim_gf(a + 8u), hi = sim_gf(a + 12u);
        const uint32_t type = sim_g8(a + 16u);
        if (type != 0 && lap >= d0 && lap <= d1 && across >= lo - 0.02f && across <= hi + 0.02f)
            return type;
    }
    return 0;
}

/* A track mesh's kind and strip, from up to SAMPLES of its vertices placed by its placement: on the road (within
 * the nearest checkpoint's half width, a metre's grace for the trims, and facing as the road's surface: the vertex
 * normal across the line out from the centre line) for most of them, its side (rails, curbs, walls: within 15 m
 * more), else the track's other parts (girders, undersides further off); a strip where most lie on one static
 * collision surface type, else in one AI area. Vertices are read from the mesh's display lists in the model's float
 * format (an attribute word as GX's vertex descriptor; 16-bit and skinned models are left whole: K_TRACK). */
#define SAMPLES 24u
static uint32_t track_mesh(uint32_t model, uint32_t mesh)
{
    if (!in_ram(model) || !in_ram(mesh) || (sim_g32(model + 4u) & 0xDu) || course.cps == 0)
        return K_TRACK;
    const uint32_t attr = sim_g32(mesh + 0x1Cu);
    uint32_t pos = 0, size = 0;
    for (uint32_t b = 0; b <= 8u; b++)
        if (attr & 1u << b) size += 1;   /* matrix indices */
    pos = size;
    size += 12u;                                                  /* the position */
    if (attr & 0x2000000u) size += 36u; else if (attr & 0x400u) size += 12u;
    if (attr & 0x800u) size += 4u;
    if (attr & 0x1000u) size += 4u;
    for (uint32_t b = 13; b <= 20u; b++)
        if (attr & 1u << b) size += 8u;
    if (!(attr & 0x200u))
        return K_TRACK;
    /* the vertices, both lists */
    const uint8_t lists = sim_g8(mesh + 0x13u);
    uint32_t total = 0;
    float vs[SAMPLES][3], ns[SAMPLES][3];
    uint32_t got = 0;
    const uint32_t has_normal = (attr & 0x2000400u) != 0;
    for (uint32_t pass = 0; pass < 2u; pass++) {
        uint32_t at = mesh + 0x60u + (pass ? (lists & 1u ? sim_g32(mesh + 0x28u) : 0u) : 0u);
        const uint32_t len = (lists & (1u << pass)) ? sim_g32(mesh + 0x28u + 4u * pass) : 0u, end = at + len;
        if (len > 0x400000u || !in_ram(end))
            continue;
        while (at + 3u <= end) {
            const uint8_t op = sim_g8(at);
            if (op == 0) { at++; continue; }
            if ((op & 0x80u) == 0 || (op & 7u) != 0)
                break;
            const uint32_t count = sim_g16(at + 1u);
            at += 3u;
            if (at + count * size > end)
                break;
            for (uint32_t v = 0; v < count; v++, total++) {
                /* every 7th vertex, the samples spread over the mesh (the first SAMPLES of them, then by replacement) */
                if (total % 7u)
                    continue;
                const uint32_t slot = got < SAMPLES ? got++ : (total / 7u) % SAMPLES;
                const uint32_t va = at + v * size + pos;
                const float x = sim_gf(va), y = sim_gf(va + 4u), z = sim_gf(va + 8u);
                for (int i = 0; i < 3; i++)
                    vs[slot][i] = place_m[i * 4] * x + place_m[i * 4 + 1] * y + place_m[i * 4 + 2] * z + place_m[i * 4 + 3];
                if (has_normal) {   /* the normal right after the position (a plain normal, or NBT's first) */
                    const float a = sim_gf(va + 12u), b = sim_gf(va + 16u), c = sim_gf(va + 20u);
                    for (int i = 0; i < 3; i++)
                        ns[slot][i] = place_m[i * 4] * a + place_m[i * 4 + 1] * b + place_m[i * 4 + 2] * c;
                }
            }
            at += count * size;
        }
    }
    if (got == 0)
        return K_TRACK;
    uint32_t on = 0, near = 0, surf[16] = {0}, area[8] = {0};
    for (uint32_t i = 0; i < got; i++) {
        float d, w, lap, across, off[3];
        if (!track_at(vs[i], &d, &w, &lap, &across, off))
            continue;
        /* lying in the road's surface: the normal across the line from the centre line out to the vertex (a rail's
         * faces that line; no up vector needed, so loops and walls too); near the centre line, or no normals: by
         * distance only */
        int flat = 1;
        if (has_normal && d > 2.f) {
            const float *n = ns[i];
            const float nl = sqrt_(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            flat = nl > 0 && fabs_(n[0] * off[0] + n[1] * off[1] + n[2] * off[2]) < 0.5f * nl * d;
        }
        const int inside = d <= w * 0.5f + 1.f && flat;
        on += inside ? 1u : 0u;
        near += d <= w * 0.5f + 16.f ? 1u : 0u;
        const uint32_t s = surface_at(vs[i]);
        surf[s < 16u ? s : 0]++;
        if (inside) {
            const uint32_t a = area_at(lap, across);
            area[a < 8u ? a : 0]++;
        }
    }
    const uint32_t kind = on * 10u >= got * 6u ? K_ROAD : near * 10u >= got * 6u ? K_SIDE : K_TRACK_OTHER;
    uint32_t strip = 0;
    for (uint32_t s = 1; s < 16u; s++)
        if (surf[s] * 2u >= got)
            strip = s;
    for (uint32_t a = 1; a < 8u && strip == 0; a++)
        if (area[a] * 2u >= got)
            strip = 16u + a;
    return kind | strip << O_STRIP_SHIFT;
}

/* the cache of track meshes' kinds, by placement and mesh, for the course being drawn */
#define CACHE 8192u
static struct { uint32_t rec, mesh, check, value; } cache[CACHE];
void sim_ident_cache_clear(void)
{
    for (uint32_t i = 0; i < CACHE; i++)
        cache[i].rec = cache[i].mesh = 0;
}
static uint32_t track_mesh_cached(uint32_t rec, uint32_t model, uint32_t mesh)
{
    const uint32_t check = sim_g32(mesh) ^ sim_g32(mesh + 0x1Cu) * 31u ^ sim_g32(mesh + 0x28u) * 131u ^ model;
    uint32_t h = (mesh * 2654435761u ^ rec * 40503u) >> 19 & (CACHE - 1u);
    for (uint32_t probe = 0; probe < 16u; probe++, h = (h + 1u) & (CACHE - 1u)) {
        if (cache[h].mesh == mesh && cache[h].rec == rec && cache[h].check == check)
            return cache[h].value;
        if (cache[h].mesh == 0 || probe == 15u) {
            place_matrix(rec);
            const uint32_t v = track_mesh(model, mesh);
            cache[h].rec = rec, cache[h].mesh = mesh, cache[h].check = check, cache[h].value = v;
            return v;
        }
    }
    return K_TRACK;
}

/* ident_place (fn_1_9BBE4, each placement drawn after its culling: `rec` the record, `model` the model it draws) */
void sim_rule_ident_place(const void *record, uint32_t model)
{
    if (!sim_draw_ident)
        return;
    const uint32_t rec = SIM_A(record);
    uint32_t o = 0;
    if (course_now() && in_ram(rec)) {
        const uint32_t fl = sim_g32(rec), so = sim_g32(rec + 8u);
        if (fl & 0x200000u)
            o = K_SKY;
        else if (fl & 0x80010u)
            o = K_TRACK;
        else {
            const float sx = sim_gf(rec + 0x20u), sy = sim_gf(rec + 0x24u), sz = sim_gf(rec + 0x28u);
            const float s = sx > sy ? (sx > sz ? sx : sz) : (sy > sz ? sy : sz);
            const float r = in_ram(model) ? sim_gf(model + 0x14u) * s : 0.f;
            o = course.extent > 0 && r >= course.extent * 0.25f ? K_GROUND : K_BUILDING;
        }
        o |= fl & 0x80010u ? O_TRACKFLAG : 0u;
        o |= fl & 0x200000u ? O_SKYFLAG : 0u;
        o |= fl & 0x800u ? O_NODEPTH : 0u;
        o |= sim_g32(rec + 0x30u) || sim_g32(rec + 0x38u) ? O_ANIMATED : 0u;
        if (in_ram(so) && in_ram(sim_g32(so + 0xCu))) {
            o |= O_COLLIDER;
            o |= sim_g32(sim_g32(so + 0xCu)) & 0x4000u ? O_MINE : 0u;
        }
        if (rec >= course.places && course.places)
            o |= ((rec - course.places) / 0x40u & 0xFFFFu) << O_INDEX_SHIFT;
    }
    obj_push(o, o ? rec : 0u);
}

/* ident_part (fn_1_151C3C: a custom machine's part about to draw, `kind` 0 body, 1 cockpit, 2 booster; `part` its id) */
void sim_rule_ident_part(uint32_t kind, uint32_t part)
{
    if (!sim_draw_ident)
        return;
    obj_push((kind < 3u ? K_MACHINE_BODY + kind : 0u) | (part & 0xFFFFu) << O_INDEX_SHIFT, 0);
}
/* (fn_1_151C78, the part's draw done) */
void sim_rule_ident_part_end(void)
{
    if (sim_draw_ident)
        sim_rule_ident_end();
}

/* ident_mesh (a mesh's draw: fn_800789D8 / fn_80078360, `model` its model, `mesh` its record, `layers` the model's
 * layer records): its material, and on the track the mesh's own kind */
static void ident_mesh(uint32_t mo, uint32_t me, uint32_t layers)
{
    id_material = material_of(mo, me, layers);
    id_mesh_object = 0;
    const uint32_t o = obj_now(), rec = rec_now();
    if ((o & 0x1Fu) == K_TRACK && rec && course.header) {
        const uint32_t v = track_mesh_cached(rec, mo, me);
        id_mesh_object = (o & ~0x3FFu) | v;
    }
    tell();
}
/* (fn_80078360: the layer records as a pointer) */
void sim_rule_ident_mesh2(const void *model, const void *mesh, const void *layers)
{
    if (sim_draw_ident)
        ident_mesh(SIM_A(model), SIM_A(mesh), SIM_A(layers));
}
void sim_rule_ident_mesh_end(void)
{
    if (!sim_draw_ident)
        return;
    id_material = 0, id_mesh_object = 0;
    tell();
}
/* the course loop's one-material model (fn_1_9BBE4 before fn_80077E0C, then fn_1_55678 draws all its lists): its first
 * mesh's record, standing until the placement's end */
void sim_rule_ident_model(uint32_t model)
{
    if (!sim_draw_ident || !in_ram(model))
        return;
    ident_mesh(model, model + sim_g32(model + 0x20u), model + 0x40u);
}
/* ident_place's end (fn_1_9BBE4 before `next:`): the material too */
void sim_rule_ident_place_end(void)
{
    if (!sim_draw_ident)
        return;
    id_material = 0, id_mesh_object = 0;
    sim_rule_ident_end();
}

/* ---- DrawOrdSys: a deferred draw keeps the object it was queued under ---- */
#define QUEUED 2048u
static struct { uint32_t node, object, record; } queued[QUEUED];
void sim_rule_ident_queued(const void *node)
{
    if (!sim_draw_ident || !node)
        return;
    const uint32_t at = SIM_A(node);
    uint32_t h = (at >> 3) * 2654435761u >> 21;
    for (uint32_t probe = 0; probe < 8u; probe++, h = (h + 1u) & (QUEUED - 1u))
        if (queued[h].node == at || queued[h].node == 0 || probe == 7u) {
            queued[h].node = at, queued[h].object = obj_now(), queued[h].record = rec_now();
            return;
        }
}
/* (fn_1_547F8's call of a node: pushed, and sim_rule_ident_end after the call) */
void sim_rule_ident_deferred(const void *node)
{
    if (!sim_draw_ident)
        return;
    const uint32_t at = SIM_A(node);
    uint32_t h = (at >> 3) * 2654435761u >> 21;
    for (uint32_t probe = 0; probe < 8u; probe++, h = (h + 1u) & (QUEUED - 1u))
        if (queued[h].node == at) {
            obj_push(queued[h].object, queued[h].record);
            return;
        }
    obj_push(0, 0);
}
void sim_rule_ident_deferred_end(void)
{
    if (sim_draw_ident)
        sim_rule_ident_end();
}
