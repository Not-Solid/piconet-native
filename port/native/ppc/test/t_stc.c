/* t_stc.c: the assembly-only stcoli functions (ppc_rel.c) against the recompiled game's closed bodies.
 *   t_stc N FILTER SEED
 * The functions they call outside the matrix library are recorded on the recompiled side and replayed on the
 * native one (callee.h). main.rel's image (REL) gives both sides its constants. */
#include "callee.h"
#include "closed_syms.h"
#include "../ppc_rel.h"
#include "../ppc_mtx.h"

/* fn_1_163BC and fn_1_15578 have the decomp's C since the pin 15729eaa: the native side is the generated units' objects
 * of a native build (build.sh: STC_OBJS), their prototypes as the generated tree has them (vectors and out-parameters
 * host pointers, fn_1_15578's eighth and ninth arguments guest addresses, its tenth the racer, a host pointer) */
int32_t fn_1_163BC(float *pos, float *prev, int32_t mask, int32_t start);
int32_t fn_1_15578(float *pos, float *prev, float *out_t, float *out_nrm, uint32_t flags, int32_t *list, int32_t count,
                   int32_t ctx, int32_t arg6, const void *racer);
/* the generated units' section table of main.rel (sim_mem.h's SIM_REL: the arena's instance page, which harness_init
 * commits), filled from the image's header in main() */
/* the pipe (the native program's units are built with PORTABLE_DEVICES): the stcoli functions never write it */
/* the lanes' serial point at a course object's hit in fn_1_163BC (sim/rule-sites-lanes.tsv): nothing off a lane */
void sim_rule_lane_serial(int why) { (void)why; }
void gfx_wg_put32(uint32_t v) {
    printf("t_stc: a write-gather pipe store %08x\n", v);
    exit(3);
}

static int bad;
#define CALL(addr) bad |= call_guest(0x##addr##u)
#define NP(ea) PPC_PTR(float, ea)

/* ---- main.rel's globals and the functions recorded ---- */
#define REL_DATA_AT 0x80327C60u
#define REL_BSS_AT 0x803746A0u
#define COURSE_COLLISION (REL_BSS_AT + 0x3BE0u) /* lbl_1_bss_3BE0 */
#define COURSE_ID (REL_DATA_AT + 0x1DFA4u + 8u) /* lbl_1_data_1DFA4.unk_8: fn_1_7B054's answer */
#define MATH_SCRATCH 0x801A66CCu                 /* lbl_801A66CC */

WRAP_CALLEE(80235790) /* fn_1_7B054: the course */
WRAP_CALLEE(8025799C) /* fn_1_9D260: the scenery layer mask */
WRAP_CALLEE(801CF654) /* fn_1_14F18 */
WRAP_CALLEE(801CF984) /* fn_1_15248 */
/* fn_1_17098 (the lap-line walls) needs the lap line's whole structure to do anything; fn_1_15578 only reads what
 * it leaves in the scratch block. Its stand-in leaves that: a lap-line contact at W+0x2BC (or none) and the flag
 * word at W+0x1F0, and a result; written to the recompiled side, recorded, replayed to the native side. */
static void gput32(uint32_t ea, uint32_t v) {
    v = __builtin_bswap32(v);
    memcpy(gptr(ea), &v, 4);
}
static long fake_17098_calls;
static PRESERVE_NONE ClosedResult fake_17098(CPUState *c, uint64_t control, uint64_t cycles, uint64_t guard) {
    (void)control;
    uint32_t w = gget32(MATH_SCRATCH);
    if (r32() % 2) {
        for (uint32_t a = w + 0x2BC; a < w + 0x304; a += 4)
            gput32(a, fbits(any_float()));
        gput32(w + 0x2C8, r32() % 4 ? 1 : r32());
        gput32(w + 0x2CC, fbits(r32() % 8 ? (float)unit() : any_float()));
        for (int i = 0; i < 3; i++) /* the contact near pos, a normal */
            gput32(w + 0x2D0 + 4u * (uint32_t)i, fbits((float)(gget32(c->gpr[3] + 4u * (uint32_t)i) ? bitsf(gget32(c->gpr[3] + 4u * (uint32_t)i)) + (unit() - 0.5) : 0)));
    }
    if (r32() % 4 == 0)
        gput32(w + 0x1F0, r32() % 2 ? 1 : r32());
    c->gpr[3] = r32() % 2;
    fake_17098_calls++;
    return (ClosedResult){cycles, guard};
}
WRAP_CALLEE_FAKE(801D17D4, fake_17098) /* fn_1_17098 */

int16_t fn_1_7B054(void) {
    const CallRec *r = replay(0x80235790u);
    return (int16_t)r->r3;
}
uint32_t fn_1_9D260(void) { return replay(0x8025799Cu)->r3; }
int32_t fn_1_14F18(float *pos, float *prev, float *dir, float *out_t, void *poly, int32_t n, uint32_t flags, float radius) {
    const CallRec *r = replay(0x801CF654u);
    replay_arg_buf(r, 0, pos, 12);
    replay_arg_buf(r, 1, prev, 12);
    replay_arg_buf(r, 2, dir, 12);
    replay_arg_out(r, 3, out_t, 4);
    replay_arg_ptr(r, 4, poly);
    replay_arg_u32(r, 5, (uint32_t)n);
    replay_arg_u32(r, 6, flags);
    replay_arg_f(r, 0, radius);
    return (int32_t)r->r3;
}
uint32_t fn_1_17098(float *pos, const float *prev, uint32_t mask, int32_t *list, uint32_t count, void *ctx, void *arg6) {
    const CallRec *r = replay(0x801D17D4u);
    replay_arg_ptr(r, 0, pos);
    replay_arg_ptr(r, 1, prev);
    replay_arg_u32(r, 2, mask);
    replay_arg_ptr(r, 3, list);
    replay_arg_u32(r, 4, count);
    replay_arg_ptr0(r, 5, ctx);
    replay_arg_ptr0(r, 6, arg6);
    return r->r3;
}
int32_t fn_1_15248(float *pos, float *prev, void *poly, int32_t n, float radius) {
    const CallRec *r = replay(0x801CF984u);
    replay_arg_buf(r, 0, pos, 12);
    replay_arg_buf(r, 1, prev, 12);
    replay_arg_ptr(r, 2, poly);
    replay_arg_u32(r, 3, (uint32_t)n);
    replay_arg_f(r, 0, radius);
    return (int32_t)r->r3;
}

/* ---- the scene's areas ---- */
#define HDR 0x80500000u    /* the collision header */
#define GROUPS 0x80500100u /* the group table, 12 bytes a group */
#define RECS 0x80501000u   /* the records, 0x50 bytes each */
#define RECS_END 0x8051F000u
#define GRID 0x80520000u   /* the grid's cells: a list pointer each */
#define LISTS 0x80521000u  /* the lists: s16 group indices, ended by a negative one */
#define LISTS_END 0x8052F000u
#define POS 0x80530000u
#define OUT 0x80530010u
#define SCRATCH 0x80531000u /* the maths scratch block lbl_801A66CC points to */
#define AREA_END 0x80532000u
/* fn_1_163BC's: everything else from a bump allocator */
#define HEAP 0x80540000u
#define HEAP_END 0x80570000u
#define POS2 0x80570000u
#define PREV2 0x80570010u
#define MTX6D00 0x80570100u /* the matrix lbl_801A6D00 points to (fn_1_15248 writes it) */
#define OUTD 0x80570020u    /* fn_1_15578's results and other arguments */
#define OUTN 0x80570030u
#define LIST15 0x80570040u
#define CTX15 0x80570050u
#define ARG6_15 0x80570060u
#define OWNER15 0x80570200u /* +0x584, +0x588 */
#define AREA2_END 0x80571000u
#define SEGMENT_MATRICES (REL_BSS_AT + 0x3BE4u)
#define LAYER_DATA (REL_DATA_AT + 0x2A7E0u)

static uint32_t sync_lo = HDR, sync_hi = AREA2_END;
static long hits163, moved163;
static void resync(void) { memcpy(nptr(sync_lo), gptr(sync_lo), sync_hi - sync_lo); }

/* a value of a record: realistic or, one time in edge_rate, an edge class */
static float rf(float v, int garbage) { return garbage ? any_float() : edge_float(v); }

static int32_t course_pick(void) {
    switch (r32() % 6) {
    case 0: return 0x19;
    case 1: return 0x1D;
    case 2: return 8;
    case 3: return 0x29;
    case 4: return (int16_t)r32();
    default: return (int32_t)(r32() % 45);
    }
}

/* fn_1_20A5C: a course of n checkpoint groups, each of 0..4 stretches of the lap line, the grid or none */
static void t_fn_1_20A5C(void) {
    int garbage = case_index % 4 == 0;
    int32_t course = course_pick();
    put16(COURSE_ID, (uint16_t)course);
    put32(MATH_SCRATCH, SCRATCH);
    for (uint32_t a = SCRATCH + 0xD0u; a < SCRATCH + 0xE0u; a += 4)
        putf(a, any_float());
    int32_t n;
    switch (r32() % 8) {
    case 0: n = 0x100 + (int32_t)(r32() % 0x40); break; /* past course 0x1D's skipped ranges */
    case 1: n = (int32_t)(r32() % 3); break;
    default: n = 1 + (int32_t)(r32() % 40); break;
    }
    put32(COURSE_COLLISION, r32() % 64 ? HDR : 0);
    for (uint32_t a = HDR; a < HDR + 0x100u; a += 4)
        put32(a, r32());
    put32(HDR + 0x8, (uint32_t)n);
    put32(HDR + 0xC, GROUPS);
    for (uint32_t a = HDR + 0x7C; a < HDR + 0x80; a++)
        put8(a, r32() % 3 ? 0 : (uint8_t)(1 + r32() % 255));
    /* the groups and their stretches */
    uint32_t rec = RECS;
    float cx = (float)((unit() * 2 - 1) * 2000), cz = (float)((unit() * 2 - 1) * 2000);
    for (int32_t g = 0; g < n; g++) {
        int32_t count = r32() % 8 == 0 ? (int32_t)(r32() % 3) - 1 : 1 + (int32_t)(r32() % 4);
        int32_t m = count > 1 ? count - 1 : 1; /* the records the walk reads */
        if (rec + (uint32_t)m * 0x50u > RECS_END)
            count = 0, m = 1, rec = RECS;
        put32(GROUPS + (uint32_t)g * 12u, (uint32_t)count);
        put32(GROUPS + (uint32_t)g * 12u + 4, rec);
        put32(GROUPS + (uint32_t)g * 12u + 8, r32());
        for (int32_t k = 0; k < m; k++, rec += 0x50u) {
            /* a stretch from s to e; the planes through s and e facing each other along it */
            float s[3] = {cx + (float)((unit() * 2 - 1) * 300), (float)((unit() * 2 - 1) * 100), cz + (float)((unit() * 2 - 1) * 300)};
            float d[3] = {(float)((unit() * 2 - 1) * 80), (float)((unit() * 2 - 1) * 20), (float)((unit() * 2 - 1) * 80)};
            if (r32() % 16 == 0)
                d[0] = d[1] = d[2] = 0; /* no length: t is not a number */
            float len = __builtin_sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            float u[3] = {0, 0, 1};
            if (len > 0)
                u[0] = d[0] / len, u[1] = d[1] / len, u[2] = d[2] / len;
            float e[3] = {s[0] + d[0], s[1] + d[1], s[2] + d[2]};
            for (uint32_t a = rec; a < rec + 0x50u; a += 4)
                put32(a, r32());
            putf(rec + 0x8, rf(-(u[0] * s[0] + u[1] * s[1] + u[2] * s[2]), garbage));
            putf(rec + 0xC, rf(u[0], garbage));
            putf(rec + 0x10, rf(u[1], garbage));
            putf(rec + 0x14, rf(u[2], garbage));
            putf(rec + 0x18, rf(s[0], garbage));
            putf(rec + 0x1C, rf(s[1], garbage));
            putf(rec + 0x20, rf(s[2], garbage));
            putf(rec + 0x24, rf(u[0] * e[0] + u[1] * e[1] + u[2] * e[2], garbage));
            putf(rec + 0x28, rf(-u[0], garbage));
            putf(rec + 0x2C, rf(-u[1], garbage));
            putf(rec + 0x30, rf(-u[2], garbage));
            putf(rec + 0x34, rf(e[0], garbage));
            putf(rec + 0x38, rf(e[1], garbage));
            putf(rec + 0x3C, rf(e[2], garbage));
            putf(rec + 0x48, rf((float)(unit() * 30), garbage));
        }
    }
    /* the grid: nx by nz cells over the course, each a list of groups (or none) */
    if (r32() % 2) {
        int32_t nx = 1 + (int32_t)(r32() % 6), nz = 1 + (int32_t)(r32() % 6);
        float sx = (float)(100 + unit() * 800), sz = (float)(100 + unit() * 800);
        put32(HDR + 0xBC, GRID);
        putf(HDR + 0xC0, rf(cx - sx * (float)nx / 2, garbage));
        putf(HDR + 0xC4, rf(cz - sz * (float)nz / 2, garbage));
        putf(HDR + 0xC8, garbage ? any_float() : edge_float(sx));
        putf(HDR + 0xCC, garbage ? any_float() : edge_float(sz));
        put32(HDR + 0xD0, (uint32_t)nx);
        put32(HDR + 0xD4, (uint32_t)nz);
        uint32_t l = LISTS;
        for (int32_t c = 0; c < nx * nz; c++) {
            if (r32() % 16 == 0) {
                put32(GRID + 4u * (uint32_t)c, 0);
                continue;
            }
            put32(GRID + 4u * (uint32_t)c, l);
            int32_t k = (int32_t)(r32() % 12);
            for (int32_t i = 0; i < k && n > 0; i++, l += 2)
                put16(l, (uint16_t)(r32() % (uint32_t)n));
            put16(l, (uint16_t)(-1 - (int32_t)(r32() % 3)));
            l += 2;
            if (l & 2) /* lists start on a word */
                put16(l, 0), l += 2;
        }
    } else {
        put32(HDR + 0xBC, 0);
    }
    /* the position: near a stretch, or anywhere */
    float p[3];
    if (n > 0 && r32() % 4) {
        int32_t g = (int32_t)(r32() % (uint32_t)n);
        uint32_t r = gget32(GROUPS + (uint32_t)g * 12u + 4);
        float t = (float)(unit() * 1.6 - 0.3);
        for (int i = 0; i < 3; i++) {
            float s = bitsf(gget32(r + 0x18u + 4u * (uint32_t)i)), e = bitsf(gget32(r + 0x34u + 4u * (uint32_t)i));
            p[i] = s + (e - s) * t + (float)((unit() * 2 - 1) * 10);
        }
        if (r32() % 8 == 0)
            p[r32() % 3] = bitsf(gget32(r + 0x18u + 4u * (r32() % 3))); /* exactly on the start */
    } else {
        p[0] = cx + (float)((unit() * 2 - 1) * 3000);
        p[1] = (float)((unit() * 2 - 1) * 300);
        p[2] = cz + (float)((unit() * 2 - 1) * 3000);
    }
    for (int i = 0; i < 3; i++)
        putf(POS + 4u * (uint32_t)i, edge_float(p[i]));
    uint32_t out = r32() % 8 ? OUT : POS + 4u * (r32() % 3); /* out may be one of pos's own components */
    putf(OUT, any_float());

    calls_reset();
    G.gpr[3] = POS;
    G.gpr[4] = out;
    CALL(801DB198);
    int32_t r;
    ncalls_used = 0;
    NATIVE(r = fn_1_20A5C(NP(POS), NP(out)));
    bad |= calls_check();
    bad |= cmp_u(G.gpr[3], (uint32_t)r, "r3");
    bad |= cmp_mem(POS, 0x20, "pos and out") | cmp_mem(SCRATCH + 0xD0u, 0x10, "scratch +0xD0");
    if (bad && failures < 20)
        printf("  course %d, n %d, grid %d, garbage %d, out %08x, calls %d\n", course, n, gget32(HDR + 0xBC) != 0, garbage,
               out, ncalls);
}


/* ---- fn_1_163BC ---- */
static uint32_t heap;
static uint32_t alloc(uint32_t n) {
    uint32_t a = heap;
    heap += (n + 15u) & ~15u;
    if (heap > HEAP_END) {
        printf("t_stc: the scene outgrew its heap\n");
        exit(2);
    }
    return a;
}
static void put3(uint32_t ea, const float *v) {
    for (int i = 0; i < 3; i++)
        putf(ea + 4u * (uint32_t)i, v[i]);
}
static float near_f(float c, double r) { return (float)(c + (unit() * 2 - 1) * r); }
/* a polygon of n corners (fn_1_15248's record: a normal at +4, the corners from +0x10, then one inward normal per
 * edge) around c: mostly flat and facing up, so that a point near c is inside it; or any floats */
/* fn_1_15578's polygons: when poly_dir is set, the plane faces against it (the way the point moves) and passes
 * through c, and +0 holds the plane's offset (-n.c) */
static const float *poly_dir;
static uint32_t poly_at(uint32_t rec, const float *c, int n) {
    for (uint32_t a = rec; a < rec + (n == 4 ? 0x70u : 0x58u); a += 4)
        put32(a, r32());
    if (r32() % 16 == 0) {
        for (uint32_t a = rec + (poly_dir ? 0 : 4); a < rec + (n == 4 ? 0x70u : 0x58u); a += 4)
            putf(a, any_float());
        return rec;
    }
    double nx = (unit() - 0.5) * 0.4, ny = 1, nz = (unit() - 0.5) * 0.4;
    if (r32() % 4 == 0)
        nx = unit() * 2 - 1, ny = unit() * 2 - 1, nz = unit() * 2 - 1;
    if (poly_dir && r32() % 6) {
        nx = -poly_dir[0] + (unit() - 0.5) * 0.3, ny = -poly_dir[1] + (unit() - 0.5) * 0.3, nz = -poly_dir[2] + (unit() - 0.5) * 0.3;
        if (nx * nx + ny * ny + nz * nz < 1e-6)
            ny = 1;
    }
    double l = __builtin_sqrt(nx * nx + ny * ny + nz * nz);
    nx /= l, ny /= l, nz /= l;
    /* a basis in the plane */
    double tx = ny, ty = -nx, tz = 0;
    if (__builtin_fabs(nz) > 0.9)
        tx = 0, ty = nz, tz = -ny;
    l = __builtin_sqrt(tx * tx + ty * ty + tz * tz);
    tx /= l, ty /= l, tz /= l;
    double ux = ny * tz - nz * ty, uy = nz * tx - nx * tz, uz = nx * ty - ny * tx;
    double off = poly_dir ? (r32() % 4 ? 0 : (unit() * 2 - 1) * 0.5) : (unit() * 2 - 1) * 4, size = 1 + unit() * 15;
    double v[4][3];
    for (int i = 0; i < n; i++) {
        double an = (i + (unit() - 0.5) * 0.3) * 6.283185307179586 / n, rr = size * (0.6 + unit() * 0.6);
        double cu = __builtin_cos(an) * rr, su = __builtin_sin(an) * rr;
        v[i][0] = c[0] - nx * off + tx * cu + ux * su;
        v[i][1] = c[1] - ny * off + ty * cu + uy * su;
        v[i][2] = c[2] - nz * off + tz * cu + uz * su;
    }
    float nn[3] = {(float)nx, (float)ny, (float)nz};
    if (poly_dir) /* the plane's offset: through c, or a little off */
        putf(rec, edge_float((float)(-(nx * c[0] + ny * c[1] + nz * c[2]) + (r32() % 4 ? 0 : (unit() - 0.5)))));
    for (int k = 0; k < 3; k++)
        putf(rec + 4 + 4u * (uint32_t)k, edge_float(nn[k]));
    for (int i = 0; i < n; i++) {
        float f[3] = {edge_float((float)v[i][0]), edge_float((float)v[i][1]), edge_float((float)v[i][2])};
        put3(rec + 0x10u + 12u * (uint32_t)i, f);
        /* the edge from v[i] to v[i+1]: its normal in the plane, toward the middle */
        const double *a = v[i], *b = v[(i + 1) % n];
        double ex = b[0] - a[0], ey = b[1] - a[1], ez = b[2] - a[2];
        double mx = ny * ez - nz * ey, my = nz * ex - nx * ez, mz = nx * ey - ny * ex;
        double cx = c[0] - a[0], cy = c[1] - a[1], cz = c[2] - a[2];
        if (mx * cx + my * cy + mz * cz < 0)
            mx = -mx, my = -my, mz = -mz;
        l = __builtin_sqrt(mx * mx + my * my + mz * mz);
        float m[3] = {(float)(mx / l), (float)(my / l), (float)(mz / l)};
        put3(rec + 0x10u + 12u * (uint32_t)(n + i), m);
    }
    return rec;
}
/* a 3x4 matrix: identity, a translation, or a rotation and translation */
static uint32_t matrix_at(uint32_t ea, int kind, const float *t) {
    float m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    if (kind >= 1)
        m[3] = t[0], m[7] = t[1], m[11] = t[2];
    if (kind == 2) {
        double a = unit() * 6.283185307179586, ca = __builtin_cos(a), sa = __builtin_sin(a);
        m[0] = (float)ca, m[2] = (float)sa, m[8] = (float)-sa, m[10] = (float)ca;
    }
    for (int i = 0; i < 12; i++)
        putf(ea + 4u * (uint32_t)i, kind == 3 ? any_float() : edge_float(m[i]));
    return ea;
}
static void t_fn_1_163BC(void) {
    heap = HEAP;
    float p[3] = {near_f(0, 500), near_f(0, 50), near_f(0, 500)}, q[3];
    for (int i = 0; i < 3; i++)
        q[i] = r32() % 4 ? p[i] + near_f(0, 3) : near_f(0, 500);
    put3(POS2, (float[3]){edge_float(p[0]), edge_float(p[1]), edge_float(p[2])});
    put3(PREV2, (float[3]){edge_float(q[0]), edge_float(q[1]), edge_float(q[2])});
    put32(MATH_SCRATCH, SCRATCH);
    put32(0x801A6D00u, MTX6D00); /* lbl_801A6D00 */
    uint32_t mask = 0;
    for (int k = (int)(r32() % 5); k > 0; k--)
        mask |= 1u << (r32() % 11);
    if (r32() % 3)
        mask |= r32() % 2 ? 0x4000u : 0x80u;
    if (r32() % 8 == 0)
        mask = r32();
    put32(LAYER_DATA + 0x88, r32() % 4 ? 1 + r32() % 4 : r32() % 8); /* fn_1_9D260's mode */
    put16(LAYER_DATA + 0xA0, (uint16_t)(r32() % 4 ? 0xFFFF : r32()));
    uint32_t h = HDR;
    for (uint32_t a = h; a < h + 0x100u; a += 4)
        put32(a, r32());
    put32(COURSE_COLLISION, h);
    /* the segments */
    int32_t nseg = r32() % 8 == 0 ? 0 : 1 + (int32_t)(r32() % 3);
    uint32_t segs = alloc(0x4B0u * (uint32_t)(nseg ? nseg : 1)), pairs = alloc(0xA0u * (uint32_t)(nseg ? nseg : 1));
    put32(h + 0x18, (uint32_t)nseg);
    put32(h + 0x1C, segs);
    put32(SEGMENT_MATRICES, pairs);
    for (int32_t i = 0; i < nseg; i++) {
        uint32_t seg = segs + 0x4B0u * (uint32_t)i, pair = pairs + 0xA0u * (uint32_t)i;
        for (uint32_t a = seg; a < seg + 0xB0u; a += 4)
            put32(a, r32());
        for (uint32_t a = pair; a < pair + 0xA0u; a += 4)
            put32(a, r32());
        /* the segment's frame: pos and prev move by -t (a translation), or anything */
        float t[3] = {near_f(0, 20), near_f(0, 5), near_f(0, 20)};
        int kind = i == 0 ? 0 : (int)(r32() % 4) == 3 ? (int)(r32() % 2) + 2 : (int)(r32() % 2);
        matrix_at(pair + 0x2C, kind, t);
        matrix_at(pair + 0x5C, kind, t);
        float a[3] = {p[0], p[1], p[2]}, b[3] = {q[0], q[1], q[2]};
        if (kind == 1)
            for (int k = 0; k < 3; k++)
                a[k] -= t[k], b[k] -= t[k];
        /* the grid: prev's cell inside it mostly */
        int32_t nx = 1 + (int32_t)(r32() % 4), nz = 1 + (int32_t)(r32() % 4);
        float sx = (float)(5 + unit() * 60), sz = (float)(5 + unit() * 60);
        int32_t cx = (int32_t)(r32() % (uint32_t)nx), cz = (int32_t)(r32() % (uint32_t)nz);
        float ox = b[0] - sx * ((float)cx + (float)unit()), oz = b[2] - sz * ((float)cz + (float)unit());
        if (r32() % 8 == 0)
            ox += sx * (float)(r32() % 2 ? nx + 1 : -2); /* outside */
        if (r32() % 16 == 0)
            put32(seg + 0x70, (uint32_t)(-(int32_t)(r32() % 2))), nx = 1;
        else
            put32(seg + 0x70, (uint32_t)nx);
        put32(seg + 0x74, (uint32_t)nz);
        putf(seg + 0x60, edge_float(ox));
        putf(seg + 0x64, edge_float(oz));
        putf(seg + 0x68, edge_float(sx));
        putf(seg + 0x6C, edge_float(sz));
        for (int pass = 0; pass < 2; pass++) {
            int n = pass == 0 ? 4 : 3;
            uint32_t stride = n == 4 ? 0x70u : 0x58u, recs = alloc(16u * stride), nrec = 0;
            put32(seg + (pass == 0 ? 0x78u : 0x24u), recs);
            uint32_t tables = seg + (pass == 0 ? 0x7Cu : 0x28u);
            for (uint32_t bit = 0; bit < 11; bit++) {
                if (!(mask & (1u << bit)))
                    continue; /* a table retail never reads keeps its noise */
                uint32_t tab = alloc(4u * (uint32_t)(nx * nz));
                put32(tables + 4u * bit, tab);
                for (int32_t c = 0; c < nx * nz; c++) {
                    if (r32() % 6 == 0) {
                        put32(tab + 4u * (uint32_t)c, 0);
                        continue;
                    }
                    int32_t len = (int32_t)(r32() % 3);
                    uint32_t l = alloc(2u * (uint32_t)len + 2u);
                    put32(tab + 4u * (uint32_t)c, l);
                    for (int32_t k = 0; k < len; k++) {
                        /* a new polygon near pos, or one listed already */
                        uint32_t idx = nrec < 16 && (nrec == 0 || r32() % 4) ? nrec++ : r32() % nrec;
                        if (idx == nrec - 1u)
                            poly_at(recs + idx * stride, a, n);
                        put16(l + 2u * (uint32_t)k, (uint16_t)idx);
                    }
                    put16(l + 2u * (uint32_t)len, (uint16_t)(-1 - (int32_t)(r32() % 3)));
                }
            }
        }
    }
    /* the objects */
    int32_t k0 = (int32_t)(r32() % 3), nobj = (int32_t)(r32() % 5);
    put32(h + 0x50, (uint32_t)k0);
    put32(h + 0x48, (uint32_t)(k0 + nobj - (r32() % 8 == 0 ? 3 : 0)));
    uint32_t objs = alloc(0x40u * (uint32_t)(k0 + nobj + 1));
    put32(h + 0x54, objs);
    for (int32_t k = k0; k < k0 + nobj; k++) {
        uint32_t o = objs + 0x40u * (uint32_t)k;
        for (uint32_t a = o; a < o + 0x40u; a += 4)
            put32(a, r32());
        uint32_t model = alloc(0x10), c = alloc(0x30), second = alloc(0x30);
        put32(o + 0x8, model);
        put32(model + 0xC, r32() % 32 ? c : 0);
        put32(c, (r32() % 24 ? 0x4000u : 0) | (r32() & ~0x4000u));
        put32(o, (r32() & 0x9FFFFFF0u) | (r32() % 16) | (r32() % 3 == 0 ? 0x40000000u : 0));
        put16(o + 0x1E, (uint16_t)(r32() % 4 ? 0xFFFF : r32()));
        float op[3] = {p[0] + near_f(0, 15), p[1] + near_f(0, 5), p[2] + near_f(0, 15)};
        put3(o + 0xC, (float[3]){edge_float(op[0]), edge_float(op[1]), edge_float(op[2])});
        int plain = r32() % 2;
        for (int i = 0; i < 3; i++) {
            put16(o + 0x18 + 2u * (uint32_t)i, plain || r32() % 2 ? 0 : (uint16_t)r32());
            putf(o + 0x20 + 4u * (uint32_t)i, plain || r32() % 2 ? 1.0f : r32() % 6 == 0 ? bitsf(case_nan) : edge_float((float)(0.2 + unit() * 3)));
        }
        put32(o + 0x34, second);
        put32(o + 0x3C, r32() % 6 == 0 ? matrix_at(alloc(0x30), (int)(r32() % 4), op) : 0);
        for (uint32_t a = second; a < second + 0x30u; a += 4)
            put32(a, r32());
        put3(second + 0x10, r32() % 2 ? op : (float[3]){near_f(op[0], 3), near_f(op[1], 3), near_f(op[2], 3)});
        for (int i = 0; i < 3; i++) {
            put16(second + 0x1C + 2u * (uint32_t)i, plain || r32() % 2 ? 0 : (uint16_t)r32());
            putf(second + 0x24 + 4u * (uint32_t)i, plain || r32() % 2 ? 1.0f : edge_float((float)(0.2 + unit() * 3)));
        }
        /* the collider: a sphere around pos (in the object's frame) and its polygons */
        float a[3] = {p[0] - op[0], p[1] - op[1], p[2] - op[2]};
        put3(c + 0x4, (float[3]){near_f(a[0], 4), near_f(a[1], 4), near_f(a[2], 4)});
        putf(c + 0x10, edge_float((float)(r32() % 8 ? 3 + unit() * 30 : unit() * 2)));
        int32_t n3 = (int32_t)(r32() % 3), n4 = (int32_t)(r32() % 3);
        put32(c + 0x14, (uint32_t)n3);
        put32(c + 0x18, (uint32_t)n4);
        uint32_t r3s = alloc(0x58u * (uint32_t)(n3 + 1)), r4s = alloc(0x70u * (uint32_t)(n4 + 1));
        put32(c + 0x1C, r3s);
        put32(c + 0x20, r4s);
        for (int32_t j = 0; j < n3; j++)
            poly_at(r3s + 0x58u * (uint32_t)j, a, 3);
        for (int32_t j = 0; j < n4; j++)
            poly_at(r4s + 0x70u * (uint32_t)j, a, 4);
    }
    int32_t value = (int32_t)r32();
    uint32_t pos_was[3];
    for (int i = 0; i < 3; i++)
        pos_was[i] = gget32(POS2 + 4u * (uint32_t)i);

    calls_reset();
    G.gpr[3] = POS2;
    G.gpr[4] = PREV2;
    G.gpr[5] = mask;
    G.gpr[6] = (uint32_t)value;
    CALL(801D0AF8);
    int32_t r;
    ncalls_used = 0;
    NATIVE(r = fn_1_163BC(NP(POS2), NP(PREV2), (int32_t)mask, value));
    bad |= calls_check();
    bad |= cmp_u(G.gpr[3], (uint32_t)r, "r3");
    bad |= cmp_mem(POS2, 0x20, "pos and prev") | cmp_lc() | cmp_mem(SCRATCH + 0xD0u, 0x10, "scratch +0xD0") |
           cmp_mem(MTX6D00, 0x30, "lbl_801A6D00's matrix") | cmp_mem(objs, 0x40u * (uint32_t)(k0 + nobj + 1), "objects");
    hits163 += G.gpr[3] != 0;
    moved163 += gget32(POS2) != pos_was[0] || gget32(POS2 + 4) != pos_was[1] || gget32(POS2 + 8) != pos_was[2];
    if (bad && failures < 20)
        printf("  segments %d, objects %d..%d, mask %08x, calls %d\n", nseg, k0, k0 + nobj, mask, ncalls);
}


/* ---- fn_1_15578: the point moves from prev to pos; segments and objects as for fn_1_163BC, the polygons across
 * the way (so that the plane test and fn_1_14F18 meet them) ---- */
static long hits155, moved155;
static void t_fn_1_15578(void) {
    heap = HEAP;
    float p[3] = {near_f(0, 500), near_f(0, 50), near_f(0, 500)}, q[3];
    for (int i = 0; i < 3; i++)
        q[i] = r32() % 6 ? p[i] + near_f(0, 8) : near_f(0, 500);
    put3(POS2, (float[3]){edge_float(p[0]), edge_float(p[1]), edge_float(p[2])});
    put3(PREV2, (float[3]){edge_float(q[0]), edge_float(q[1]), edge_float(q[2])});
    for (uint32_t a = OUTD; a < OUTD + 0x20u; a += 4)
        put32(a, r32());
    float dir[3] = {p[0] - q[0], p[1] - q[1], p[2] - q[2]};
    {
        float l = __builtin_sqrtf(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
        for (int i = 0; i < 3; i++)
            dir[i] = l > 0 ? dir[i] / l : 0;
    }
    put32(MATH_SCRATCH, SCRATCH);
    put32(0x801A6D00u, MTX6D00);
    for (uint32_t a = SCRATCH + 0x1B0u; a < SCRATCH + 0x340u; a += 4) /* what the last call left (fn_1_15578 reads some) */
        putf(a, r32() % 4 ? near_f(0, 100) : any_float());
    uint32_t mask = 0;
    for (int k = (int)(r32() % 5); k > 0; k--)
        mask |= 1u << (r32() % 11);
    if (r32() % 3)
        mask |= (uint32_t)(r32() % 8) << 11; /* the objects' kinds */
    if (r32() % 3 == 0)
        mask |= r32() % 2 ? 1u : 4u; /* the lap line */
    if (r32() % 8 == 0)
        mask |= 0x04000000u;
    if (r32() % 16 == 0)
        mask = r32();
    int32_t course = r32() % 4 == 0 ? 0xA : r32() % 4 == 0 ? 0xF : (int32_t)(r32() % 45);
    put16(COURSE_ID, (uint16_t)course);
    put32(LIST15, (uint32_t)(0x70 + (int32_t)(r32() % 0x30)));
    put32(LAYER_DATA + 0x88, r32() % 4 ? 1 + r32() % 4 : r32() % 8);
    uint32_t owner = r32() % 2 ? OWNER15 : 0;
    putf(OWNER15 + 0x584, r32() % 8 ? edge_float((float)(0.5 + unit() * 4)) : bitsf(case_nan)); /* the sphere's radius */
    putf(OWNER15 + 0x588, any_float());
    uint32_t h = HDR;
    for (uint32_t a = h; a < h + 0x100u; a += 4)
        put32(a, r32());
    put32(COURSE_COLLISION, h);
    poly_dir = dir;
    int32_t nseg = r32() % 8 == 0 ? 0 : 1 + (int32_t)(r32() % 3);
    uint32_t segs = alloc(0x4B0u * (uint32_t)(nseg ? nseg : 1)), pairs = alloc(0xA0u * (uint32_t)(nseg ? nseg : 1));
    put32(h + 0x18, (uint32_t)nseg);
    put32(h + 0x1C, segs);
    put32(SEGMENT_MATRICES, pairs);
    for (int32_t i = 0; i < nseg; i++) {
        uint32_t seg = segs + 0x4B0u * (uint32_t)i, pair = pairs + 0xA0u * (uint32_t)i;
        for (uint32_t a = seg; a < seg + 0xB8u; a += 4)
            put32(a, r32());
        for (uint32_t a = pair; a < pair + 0xA0u; a += 4)
            put32(a, r32());
        float t[3] = {near_f(0, 20), near_f(0, 5), near_f(0, 20)};
        int kind = i == 0 ? 0 : (int)(r32() % 4) == 3 ? (int)(r32() % 2) + 2 : (int)(r32() % 2);
        matrix_at(pair + 0x2C, kind, t);
        matrix_at(pair + 0x5C, kind, t);
        float a[3] = {p[0], p[1], p[2]}, b[3] = {q[0], q[1], q[2]};
        if (kind == 1)
            for (int k = 0; k < 3; k++)
                a[k] -= t[k], b[k] -= t[k];
        int32_t nx = 1 + (int32_t)(r32() % 4), nz = 1 + (int32_t)(r32() % 4);
        float sx = (float)(5 + unit() * 60), sz = (float)(5 + unit() * 60);
        int32_t cx = (int32_t)(r32() % (uint32_t)nx), cz = (int32_t)(r32() % (uint32_t)nz);
        float ox = b[0] - sx * ((float)cx + (float)unit()), oz = b[2] - sz * ((float)cz + (float)unit());
        if (r32() % 8 == 0)
            ox += sx * (float)(r32() % 2 ? nx + 1 : -2);
        put32(seg + 0x70, (uint32_t)nx);
        put32(seg + 0x74, (uint32_t)nz);
        putf(seg + 0x60, edge_float(ox));
        putf(seg + 0x64, edge_float(oz));
        putf(seg + 0x68, edge_float(sx));
        putf(seg + 0x6C, edge_float(sz));
        for (int pass = 0; pass < 2; pass++) {
            int n = pass == 0 ? 4 : 3;
            uint32_t stride = n == 4 ? 0x70u : 0x58u, recs = alloc(16u * stride), nrec = 0;
            put32(seg + (pass == 0 ? 0x78u : 0x24u), recs);
            uint32_t tables = seg + (pass == 0 ? 0x7Cu : 0x28u);
            for (uint32_t ti = 0; ti < 14; ti++) { /* layer 10 reads table 11..13 by the scenery layer */
                if (!(mask & (1u << (ti < 10 ? ti : 10))))
                    continue;
                uint32_t tab = alloc(4u * (uint32_t)(nx * nz));
                put32(tables + 4u * ti, tab);
                for (int32_t c = 0; c < nx * nz; c++) {
                    if (r32() % 6 == 0) {
                        put32(tab + 4u * (uint32_t)c, 0);
                        continue;
                    }
                    int32_t len = (int32_t)(r32() % 3);
                    uint32_t l = alloc(2u * (uint32_t)len + 2u);
                    put32(tab + 4u * (uint32_t)c, l);
                    for (int32_t k = 0; k < len; k++) {
                        uint32_t idx = nrec < 16 && (nrec == 0 || r32() % 4) ? nrec++ : r32() % nrec;
                        if (idx == nrec - 1u) { /* across the way from b to a */
                            float u = (float)(unit() * 1.2 - 0.1), cc[3];
                            for (int m = 0; m < 3; m++)
                                cc[m] = b[m] + (a[m] - b[m]) * u + (r32() % 3 ? 0 : near_f(0, 2));
                            poly_at(recs + idx * stride, cc, n);
                        }
                        put16(l + 2u * (uint32_t)k, (uint16_t)idx);
                    }
                    put16(l + 2u * (uint32_t)len, (uint16_t)(-1 - (int32_t)(r32() % 3)));
                }
            }
        }
    }
    /* the objects (from H+0x4C) */
    int32_t k0 = (int32_t)(r32() % 3), nobj = (int32_t)(r32() % 5);
    put32(h + 0x4C, (uint32_t)k0);
    put32(h + 0x48, (uint32_t)(k0 + nobj - (r32() % 8 == 0 ? 3 : 0)));
    uint32_t objs = alloc(0x40u * (uint32_t)(k0 + nobj + 1));
    put32(h + 0x54, objs);
    for (int32_t k = k0; k < k0 + nobj; k++) {
        uint32_t o = objs + 0x40u * (uint32_t)k;
        for (uint32_t a = o; a < o + 0x40u; a += 4)
            put32(a, r32());
        uint32_t model = alloc(0x10), c = alloc(0x30), second = alloc(0x30);
        put32(o + 0x8, model);
        put32(model + 0xC, r32() % 32 ? c : 0);
        put32(c, (r32() & ~0x3800u) | (r32() % 4 ? (uint32_t)(r32() % 8) << 11 : 0));
        put32(o, (r32() & 0xFFFFFFF0u) | (r32() % 16));
        float op[3] = {p[0] + near_f(0, 15), p[1] + near_f(0, 5), p[2] + near_f(0, 15)};
        put3(o + 0xC, (float[3]){edge_float(op[0]), edge_float(op[1]), edge_float(op[2])});
        int plain = r32() % 2;
        for (int i = 0; i < 3; i++) {
            put16(o + 0x18 + 2u * (uint32_t)i, plain || r32() % 2 ? 0 : (uint16_t)r32());
            putf(o + 0x20 + 4u * (uint32_t)i, plain || r32() % 2 ? 1.0f : r32() % 6 == 0 ? bitsf(case_nan) : edge_float((float)(0.2 + unit() * 3)));
        }
        put16(o + 0x1E, (uint16_t)r32());
        put32(o + 0x34, second);
        put32(o + 0x3C, r32() % 6 == 0 ? matrix_at(alloc(0x30), (int)(r32() % 4), op) : 0);
        for (uint32_t a = second; a < second + 0x30u; a += 4)
            put32(a, r32());
        put3(second + 0x10, r32() % 2 ? op : (float[3]){near_f(op[0], 3), near_f(op[1], 3), near_f(op[2], 3)});
        for (int i = 0; i < 3; i++) {
            put16(second + 0x1C + 2u * (uint32_t)i, plain || r32() % 2 ? 0 : (uint16_t)r32());
            putf(second + 0x24 + 4u * (uint32_t)i, plain || r32() % 2 ? 1.0f : r32() % 6 == 0 ? bitsf(case_nan) : edge_float((float)(0.2 + unit() * 3)));
        }
        float a[3] = {p[0] - op[0], p[1] - op[1], p[2] - op[2]}, b[3] = {q[0] - op[0], q[1] - op[1], q[2] - op[2]};
        put3(c + 0x4, (float[3]){near_f(a[0], 4), near_f(a[1], 4), near_f(a[2], 4)});
        putf(c + 0x10, edge_float((float)(r32() % 8 ? 3 + unit() * 30 : unit() * 2)));
        int32_t n3 = (int32_t)(r32() % 3), n4 = (int32_t)(r32() % 3);
        put32(c + 0x14, (uint32_t)n3);
        put32(c + 0x18, (uint32_t)n4);
        uint32_t r3s = alloc(0x58u * (uint32_t)(n3 + 1)), r4s = alloc(0x70u * (uint32_t)(n4 + 1));
        put32(c + 0x1C, r3s);
        put32(c + 0x20, r4s);
        for (int32_t j = 0; j < n3 + n4; j++) {
            float u = (float)(unit() * 1.2 - 0.1), cc[3];
            for (int m = 0; m < 3; m++)
                cc[m] = b[m] + (a[m] - b[m]) * u;
            poly_at(j < n3 ? r3s + 0x58u * (uint32_t)j : r4s + 0x70u * (uint32_t)(j - n3), cc, j < n3 ? 3 : 4);
        }
    }
    poly_dir = NULL;
    uint32_t count = r32() % 4, ctx = r32() % 2 ? CTX15 : 0, arg6 = r32() % 2 ? ARG6_15 : 0;
    uint32_t pos_was[3];
    for (int i = 0; i < 3; i++)
        pos_was[i] = gget32(POS2 + 4u * (uint32_t)i);

    calls_reset();
    G.gpr[3] = POS2;
    G.gpr[4] = PREV2;
    G.gpr[5] = OUTD;
    G.gpr[6] = OUTN;
    G.gpr[7] = mask;
    G.gpr[8] = LIST15;
    G.gpr[9] = count;
    G.gpr[10] = ctx;
    put32(G.gpr[1] + 8, arg6); /* the ninth and tenth arguments, in the caller's frame */
    put32(G.gpr[1] + 12, owner);
    CALL(801CFCB4);
    int32_t r;
    ncalls_used = 0;
    NATIVE(r = fn_1_15578(NP(POS2), NP(PREV2), NP(OUTD), NP(OUTN), mask, PPC_PTR(int32_t, LIST15), count,
                          (int32_t)ctx, (int32_t)arg6, owner ? PPC_PTR(const void, owner) : NULL));
    bad |= calls_check();
    bad |= cmp_u(G.gpr[3], (uint32_t)r, "r3");
    bad |= cmp_mem(POS2, 0x40, "pos, prev and the results") | cmp_lc() | cmp_mem(SCRATCH, 0x1000, "scratch block") |
           cmp_mem(MTX6D00, 0x30, "lbl_801A6D00's matrix") | cmp_mem(objs, 0x40u * (uint32_t)(k0 + nobj + 1), "objects");
    hits155 += G.gpr[3] != 0;
    moved155 += gget32(POS2) != pos_was[0] || gget32(POS2 + 4) != pos_was[1] || gget32(POS2 + 8) != pos_was[2];
    if (bad && failures < 20)
        printf("  segments %d, objects %d..%d, mask %08x, course %d, owner %08x, calls %d\n", nseg, k0, k0 + nobj, mask, course, owner, ncalls);
}

/* the coverage points of each function (ppc_stcoli.c's PPC_COVER numbers) */
static const struct { const char *name; int first, count; } cover[] = {{"fn_1_20A5C", 0, 18}}; /* fn_1_163BC, fn_1_15578: generated */

#include "t_stc_list.h"

int main(int argc, char **argv) {
    long n = argc > 1 ? atol(argv[1]) : 100000;
    const char *filter = argc > 2 ? argv[2] : "all";
    harness_init(argc, argv, getenv("DOL") ? getenv("DOL") : "main.dol");
    load_rel(getenv("REL") ? getenv("REL") : "main_rel.bin");
    {   /* the section addresses as OSLink leaves them: the header's offsets from the load address, .bss after the image */
        uint32_t count = nget32(REL_LOAD_AT + 0x0Cu), table = REL_LOAD_AT + nget32(REL_LOAD_AT + 0x10u);
        for (uint32_t k = 0; k < count && k < 32; k++) {
            uint32_t off = nget32(table + 8u * k) & ~1u, size = nget32(table + 8u * k + 4u);
            sim_rel_section[k] = off ? REL_LOAD_AT + off : size ? REL_BSS_AT : 0;
        }
        if (sim_rel_section[5] != REL_DATA_AT) {
            printf("t_stc: main.rel's .data at %08x, not %08x\n", sim_rel_section[5], REL_DATA_AT);
            return 2;
        }
    }
    closed_enable_all();
    ppc_mtx_sin_table = host_table(0x80132820u, 0x4001);
    ppc_mtx_tan_table = host_table(0x80142840u, 0x4001);
    ppc_mtx_atan_table = host_table(0x80152860u, 0x2000);
    /* what the recorded callees may write: the locked cache's matrices and its matrix stack, the scratch block,
     * the matrix lbl_801A6D00 points to */
    watch_range(0xE0000000u, 0xE0000098u);
    watch_range(0xE0000800u, 0xE0001000u);
    watch_range(SCRATCH, SCRATCH + 0x1000u);
    watch_range(MTX6D00, MTX6D00 + 0x30u);
    long total_fail = 0, total = 0;
    for (size_t t = 0; t < sizeof tests / sizeof tests[0]; t++) {
        if (strcmp(filter, "all") && !strstr(tests[t].name, filter))
            continue;
        failures = 0;
        case_what = tests[t].name;
        long i;
        for (i = 0; i < n && failures < 5; i++) {
            case_index = i;
            new_case_nan();
            noise_registers();
            bad = 0;
            native_mode_bad = 0;
            tests[t].one();
            bad |= native_mode_bad;
            if ((i & 0xFFFF) == 0xFFFF || i == n - 1)
                bad |= cmp_all();
            if (bad) {
                failures++;
                lc_reset();
                resync();
            }
        }
        report(tests[t].name, i);
        for (size_t c = 0; c < sizeof cover / sizeof cover[0]; c++)
            if (!strcmp(cover[c].name, tests[t].name))
                print_cover(cover[c].first, cover[c].count);
        total_fail += failures;
        total += i;
    }
    print_classes();
    printf("  callee calls recorded: %ld (%ld words written)\n", calls_recorded, call_writes);
    if (hits155)
        printf("  fn_1_15578: %ld cases found a contact, %ld moved pos; the lap-line stand-in ran %ld times\n", hits155, moved155, fake_17098_calls);
    if (hits163)
        printf("  fn_1_163BC: %ld cases touched something, %ld moved pos\n", hits163, moved163);
    printf("  recompiled bodies run: %ld closed (%ld of them left for the ordinary bodies part way), %ld ordinary only\n", ran_closed, ran_escaped, ran_ordinary);
    printf("t_stc: %ld cases, %ld differences\n", total, total_fail);
    return total_fail != 0;
}
