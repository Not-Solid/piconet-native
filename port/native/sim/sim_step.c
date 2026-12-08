/* sim_step.c: sim_init, sim_step and the function table's lookups (sim_step.h, sim_fntab.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_step.h"
#include "sim_facts.h"
#include "sim_fntab.h"
#include "sim_os.h"
#include "sim_image.h"

/* mklink.py's: the data stubs' names for the fault reporter */
extern const char *const sim_data_stub_names[];
extern const unsigned sim_data_stub_count;
extern const unsigned long sim_data_stub_base;

static sim_arena *s_arena;

/* ---- the function table ---- */
typedef struct {
    uint32_t retail;
    sim_fn_any fn;
} pair;
/* Two tables: the one the lookups read, and the spare the next build fills before the lookups are handed it. A step
 * looks an address up at every call through a pointer, on the game's thread and on the rollback worker's threads at the
 * same time (sim_inst.h), and a module's link builds the table again on the game's thread (sim_fntab_module): a lookup
 * under way keeps the whole table it began with. */
/* `hash`: by_retail again, open addressing on the retail address (a slot from its bits, then the next free one), so a
 * call through a pointer finds its function in a line or two rather than a binary search of ~6000 (the step profile,
 * 2026-11-21: 1.8-3.5% of a step). Built with the table and checked against its binary search at every build. */
#define HASH_BITS 14u
#define HASH_SLOTS (1u << HASH_BITS)
typedef struct {
    pair by_retail[8192], by_fn[8192];
    pair hash[HASH_SLOTS];  /* retail 0: a free slot (0 is never looked up: sim_fn_host) */
    unsigned count;
} fn_table;
static fn_table s_tables[2];
static const fn_table *s_table;   /* read and written whole (__atomic); NULL before sim_fntab_init */

static unsigned hash_slot(uint32_t retail)
{
    return (uint32_t)((retail >> 2) * 0x9E3779B1u) >> (32u - HASH_BITS);
}

/* the row of `retail` by the hash; NULL: none */
static const pair *hash_find(const fn_table *t, uint32_t retail)
{
    for (unsigned s = hash_slot(retail);; s = (s + 1u) & (HASH_SLOTS - 1u)) {
        if (t->hash[s].retail == retail)
            return &t->hash[s];
        if (t->hash[s].retail == 0)
            return 0;
    }
}

/* the row of `retail` by the binary search of by_retail (the first of equal addresses); NULL: none */
static const pair *search_find(const fn_table *t, uint32_t retail)
{
    unsigned lo = 0, hi = t->count;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (t->by_retail[mid].retail < retail)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < t->count && t->by_retail[lo].retail == retail ? &t->by_retail[lo] : 0;
}

static void sort(pair *p, unsigned n, int by_fn)
{
    /* Shell sort (no C library in the sim) */
    for (unsigned gap = n / 2; gap > 0; gap /= 2)
        for (unsigned i = gap; i < n; i++) {
            pair t = p[i];
            unsigned j = i;
            while (j >= gap && (by_fn ? (uintptr_t)p[j - gap].fn > (uintptr_t)t.fn : p[j - gap].retail > t.retail)) {
                p[j] = p[j - gap];
                j -= gap;
            }
            p[j] = t;
        }
}

/* mklink.py's: the stubs named by a retail address (a function outside the sim set whose address the set's code
 * stores: a presentation task, a callback). Their rows let the address reach memory as the retail one; a call through
 * it reaches the stub, which stops with the name */
extern const sim_fn_row sim_fn_stub_rows[] __attribute__((weak));
extern const unsigned sim_fn_stub_row_count __attribute__((weak));

/* each module's .text: 1 main.rel (sim_fntab_init), another module's while it is loaded (sim_fntab_module); 0: its rows
 * are left out (a module not loaded has no code to call) */
static uint32_t s_text[SIM_MODULES];

static int fntab_build(void)
{
    const unsigned stubs = &sim_fn_stub_row_count ? sim_fn_stub_row_count : 0;
    fn_table *t = &s_tables[__atomic_load_n(&s_table, __ATOMIC_ACQUIRE) == &s_tables[0]];
    t->count = 0;
    for (unsigned i = 0; i < sim_fn_row_count + stubs; i++) {
        const sim_fn_row *r = i < sim_fn_row_count ? &sim_fn_rows[i] : &sim_fn_stub_rows[i - sim_fn_row_count];
        if (r->module >= SIM_MODULES || (r->module && !s_text[r->module]))
            continue;
        if (t->count == sizeof t->by_retail / sizeof t->by_retail[0]) {
            sim_os_say("sim: the function table has more rows than sim_step.c keeps");
            return -1;
        }
        t->by_retail[t->count].retail = t->by_fn[t->count].retail = r->module ? s_text[r->module] + r->offset : r->offset;
        t->by_retail[t->count].fn = t->by_fn[t->count].fn = r->fn;
        t->count++;
    }
    sort(t->by_retail, t->count, 0);
    sort(t->by_fn, t->count, 1);
    for (unsigned s = 0; s < HASH_SLOTS; s++)
        t->hash[s] = (pair){0, 0};
    for (unsigned i = 0; i < t->count; i++) {
        /* (in by_retail's order, the first of equal addresses kept: what the binary search finds) */
        const pair *p = &t->by_retail[i];
        if (p->retail == 0 || hash_find(t, p->retail))
            continue;
        unsigned s = hash_slot(p->retail);
        while (t->hash[s].retail != 0)
            s = (s + 1u) & (HASH_SLOTS - 1u);
        t->hash[s] = *p;
    }
    for (unsigned i = 0; i < t->count; i++)
        if (t->by_retail[i].retail != 0 && hash_find(t, t->by_retail[i].retail)->fn != search_find(t, t->by_retail[i].retail)->fn) {
            sim_os_say("sim: the function table's hash and its binary search disagree");
            return -1;
        }
    __atomic_store_n(&s_table, t, __ATOMIC_RELEASE);
    return 0;
}

int sim_fntab_init(uint32_t text)
{
    s_text[1] = text;
    return fntab_build();
}

int sim_fntab_has_module(uint32_t module)
{
    for (unsigned i = 0; i < sim_fn_row_count; i++)
        if (sim_fn_rows[i].module == module)
            return 1;
    return 0;
}

int sim_fntab_module(uint32_t module, uint32_t text)
{
    if (module < 2 || !SIM_MODULE_ROW_FREE(module))
        return -1;
    s_text[module] = text;
    return fntab_build();
}

sim_fn_any sim_fn_host(uint32_t retail)
{
    if (retail == 0)  /* a null function pointer stays null (as SIM_P(T, 0)): `if (fn) fn()` tests it */
        return 0;
    /* the image's routines installed in the arena (CM+0x30, CM+0x150, R+0xCC: sim_image.c) */
    if (retail >= SIM_IMG_IMAGE && retail < SIM_IMG_IMAGE + 0x10000u) {
        sim_fn_any f = sim_image_fn(retail);
        if (!f)
            sim_mem_fault("a call through an image address with no C routine bound (sim_image.c)", retail);
        return f;
    }
    const fn_table *t = __atomic_load_n(&s_table, __ATOMIC_ACQUIRE);
    const pair *p = t ? hash_find(t, retail) : 0;
    if (p)
        return p->fn;
    sim_mem_fault("a call through a retail code address with no native function (sim_fntab.c)", retail);
    return 0;
}

uint32_t sim_fn_guest(sim_fn_any fn)
{
    if (!fn)
        return 0;
    const uint32_t img = sim_image_guest(fn);
    if (img)
        return img;
    const fn_table *t = __atomic_load_n(&s_table, __ATOMIC_ACQUIRE);
    unsigned lo = 0, hi = t ? t->count : 0;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if ((uintptr_t)t->by_fn[mid].fn < (uintptr_t)fn)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (t && lo < t->count && t->by_fn[lo].fn == fn)
        return t->by_fn[lo].retail;
    sim_mem_fault("a native function with no retail address stored to memory (sim_fntab.c)", (uint64_t)(uintptr_t)fn);
    return 0;
}

uint32_t sim_fn_guest_at(const void *at)
{
    /* (render1 step 10 (3)) the generated function a host code address lies in: the table's last function at or below it (the
     * generated code is one file a function). Diagnostics only (the draw's caller named in the renderer's lines) */
    const fn_table *t = __atomic_load_n(&s_table, __ATOMIC_ACQUIRE);
    if (!t || !at)
        return 0;
    unsigned lo = 0, hi = t->count;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if ((uintptr_t)t->by_fn[mid].fn <= (uintptr_t)at)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (!lo)
        return 0;
    /* the NAME of the generated function: main.dol's by its address (fn_800xxxxx), a module's by its number and its offset from
     * the module's .text (fn_M_XXXXX: (M << 24) | offset), as the generated tree names its files */
    const uint32_t retail = t->by_fn[lo - 1].retail;
    uint32_t best = 0;
    for (uint32_t m = 1; m < SIM_MODULES; m++)
        if (s_text[m] && s_text[m] <= retail && (!best || s_text[m] > s_text[best]))
            best = m;
    return best ? best << 24 | (retail - s_text[best]) : retail;
}

/* ---- the matrix library's tables (stage 1's ppc_mtx.h: "the embedder sets them", in host order) ----
 * sine 0x80132820 and tangent 0x80142840 (0x4001 floats each), arc tangent 0x80152860 (pairs of floats: the
 * library's offsets reach 0x7FF8 + 4 bytes). main.dol's constant data, copied out of the arena once and swapped. */
void ppc_fpenv_enter(void);
void ppc_fpenv_leave(void);
extern const float *ppc_mtx_sin_table, *ppc_mtx_tan_table, *ppc_mtx_atan_table;
static float s_sin[0x4001], s_tan[0x4001], s_atan[0x2000];

static void host_floats(const sim_arena *a, float *out, uint32_t guest, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        out[i] = sim_ldf(sim_at(a, guest + 4 * i));
}

static void mtx_tables(const sim_arena *a)
{
    host_floats(a, s_sin, 0x80132820u, 0x4001);
    host_floats(a, s_tan, 0x80142840u, 0x4001);
    host_floats(a, s_atan, 0x80152860u, 0x2000);
    ppc_mtx_sin_table = s_sin;
    ppc_mtx_tan_table = s_tan;
    ppc_mtx_atan_table = s_atan;
}

/* ---- init and step ---- */
uint32_t sim_step_word(const sim_arena *a) { return sim_r32(a, SIM_CONTROL + SIM_STEP); }

int sim_init(sim_arena *a)
{
    if (!a->bias || (!a->module && sim_arena_read_sections(a) != 0)) {
        sim_os_say("sim: sim_init needs an arena holding a race (sim_arena_load_snapshot or the loader)");
        return -1;
    }
    sim_arena_use(a);
    s_arena = a;
    mtx_tables(a);
    if (sim_fntab_init(SIM_MAIN_REL + SIM_REL_TEXT) != 0)
        return -1;
    sim_os_fault_reporter(a->bias, 0x100000000ull, sim_data_stub_names, sim_data_stub_count, sim_data_stub_base);
    return 0;
}

typedef struct {
    sim_step_body body;
    uint32_t step;
    void *ctx;
} on_stack;

static void run_body(void *p)
{
    on_stack *o = (on_stack *)p;
    o->body(s_arena, o->step, o->ctx);
}

static void step(const sim_inputs *in, sim_step_body body, void *ctx, int own_stack);

void sim_step_with(const sim_inputs *in, sim_step_body body, void *ctx) { step(in, body, ctx, 1); }

/* The same step on the caller's stack: for a caller that already runs on the sim's stack (stage 3's game loop, which
 * calls the step from inside its own frames: a switch to the stack's top would overwrite them) */
void sim_step_here(const sim_inputs *in, sim_step_body body, void *ctx) { step(in, body, ctx, 0); }

static void step(const sim_inputs *in, sim_step_body body, void *ctx, int own_stack)
{
    sim_arena *a = s_arena;
    if (!a)
        sim_missing("sim_step before sim_init");
    if (sim_step_word(a) != in->step) {
        char w[21], g[21];
        sim_os_say("sim: the arena's step word and the step given differ (word, then step):");
        sim_os_say(sim_dec(w, sim_step_word(a)));
        sim_os_say(sim_dec(g, in->step));
        sim_missing("sim_step: inputs for another step than the arena is at");
    }
    /* the records into the input ring at the step's slot: Rollback::UseInputs */
    for (uint32_t seat = 0; seat < 30; seat++)
        if (in->seats >> seat & 1)
            __builtin_memcpy(sim_at(a, SIM_INPUTS + ((in->step & 1023u) * 30u + seat) * SIM_INPUT_SLOT), in->record[seat],
                             SIM_RECORD);
    extern SIM_THREAD uint32_t sim_step_extra;
    sim_step_extra = in->extra;
    on_stack o = {body, in->step, ctx};
    /* the step runs in the race's float mode: FPSCR[NI] as the recomp runs it (stage 1's ppc_fp.c: round to
     * nearest, flush-to-zero and denormals-are-zero), the caller's mode put back after */
    ppc_fpenv_enter();
    if (own_stack)
        sim_call_on_stack(sim_stack_top(a), run_body, &o);
    else
        run_body(&o);
    ppc_fpenv_leave();
    sim_w32(a, SIM_CONTROL + SIM_STEP, in->step + 1);
}

void sim_step(const sim_inputs *in) { sim_step_with(in, sim_race_step, 0); }
