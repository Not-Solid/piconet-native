/* gfxrun: the native renderer's test tool (README.md, "The check").
 *   gfxrun --snapshot PREFIX --rows ROWS [--symbols FILE] --to STEP [--stream FILE] [--aurora LIB --data DIR
 *          [--shots PREFIX --shot N ...]] [--png PREFIX]
 * The arena from a recomp dump taken before a step (port/native/tools: recomp-dumps.sh), then each step to STEP as
 * a frame: the step natively (stage 2's sim_step), the presentation tasks, the frame's drawing (gfx_draw_frame), the
 * next frame's front half. --stream writes the command stream the GPU read (tools/streamcmp.py), --png each picture
 * Aurora gives back as PREFIX-<copy>.ppm (no PNG library natively; tools/piccmp.py converts).
 * --menu FONTDIR: the start menu over the race (port/native/menu), its buttons from --menu-script FILE (lines
 * "STEP KEYS": from that step on these are held, KEYS of u d a b or - for none; never real keys), its clock 1/60 s a
 * step. --png-every N (with --png): each Nth step's picture from --png-from on, waited for and saved as it comes.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sim_arena.h"
#include "sim_step.h"
#include "sim_image.h"
#include "gfx.h"
#include "gfx_internal.h"
#ifdef GFX_MENU
#include "menu.h"
#endif

void gfx_run_presentation_tasks(sim_arena *a);

static int bind_symbols(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "gfxrun: cannot read %s\n", path);
        return -1;
    }
    char name[128], hex[32];
    int c, bound = 0;
    while ((c = fgetc(f)) != EOF) {
        if (c != '"')
            continue;
        if (fscanf(f, "%127[^\"]\": \"%31[0-9A-Fa-f]\"", name, hex) == 2)
            bound += sim_image_bind(name, (uint32_t)strtoul(hex, 0, 16));
    }
    fclose(f);
    fprintf(stderr, "gfxrun: %d of the image's routines bound from %s\n", bound, path);
    return 0;
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

typedef struct {
    uint32_t first, steps, mask, width;
    uint8_t *rows;
} rows_t;

static int read_rows(const char *path, rows_t *r)
{
    FILE *f = fopen(path, "rb");
    uint8_t h[16];
    if (!f || fread(h, 1, 16, f) != 16 || memcmp(h, "FZRW", 4) != 0) {
        fprintf(stderr, "gfxrun: %s is not a rows file (replay_rows.py)\n", path);
        return -1;
    }
    r->first = be32(h + 4), r->steps = be32(h + 8), r->mask = be32(h + 12);
    r->width = (uint32_t)__builtin_popcount(r->mask) * SIM_RECORD;
    r->rows = malloc((size_t)r->steps * r->width);
    if (fread(r->rows, r->width, r->steps, f) != r->steps) {
        fprintf(stderr, "gfxrun: %s is cut short\n", path);
        return -1;
    }
    fclose(f);
    return 0;
}

static void write_ppm(const char *prefix, const gfx_picture *p)
{
    char path[4096];
    snprintf(path, sizeof path, "%s-%llu.ppm", prefix, (unsigned long long)p->copy);
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%u %u\n255\n", p->width, p->height);
    for (uint32_t i = 0; i < p->width * p->height; i++)
        fwrite(p->rgba + 4 * i, 1, 3, f);
    fclose(f);
    fprintf(stderr, "gfxrun: picture of copy %llu, %ux%u: %s\n", (unsigned long long)p->copy, p->width, p->height, path);
}

/* the five executable frame counters sim_step's frame tail counts (sim_frame.c): the drawing of a frame sees them
 * before that count, as _prolog's loop runs its drawing before counting them */
static const uint32_t counters[5] = {0x801A66A0u, 0x801A66A4u, 0x801A66A8u, 0x801A66C0u, 0x801A66C8u};
/* every picture Aurora made, as PREFIX-<copy>.ppm (write_ppm) */
static void take_pictures(const char *prefix)
{
    gfx_picture p;
    while (gfx_take_picture(&p))
        if (prefix)
            write_ppm(prefix, &p);
}

/* --feed STREAM with --snapshot: no step; the recorded stream (a recomp frame's, tools/gxstream.py frame) read by the
 * GPU over the dump's memory, drawn by Aurora: the recomp's picture through the same library as the native one's */
static int run_feed(const char *snapshot, const char *stream, gfx_config *cfg, const char *png)
{
    static sim_arena arena;
    if (sim_arena_open(&arena) != 0 || sim_arena_load_snapshot(&arena, snapshot) != 0 || sim_init(&arena) != 0)
        return 1;
    cfg->from_dump = 0;
    cfg->stream_path = 0;
    if (gfx_init(&arena, cfg) != 0)
        return 1;
    FILE *f = fopen(stream, "rb");
    if (!f) {
        fprintf(stderr, "gfxrun: cannot read %s\n", stream);
        return 1;
    }
    static uint8_t buf[1 << 20];
    unsigned char h[5];
    uint64_t total = 0;
    while (fread(h, 1, 5, f) == 5) {
        const uint32_t n = (uint32_t)h[1] | (uint32_t)h[2] << 8 | (uint32_t)h[3] << 16 | (uint32_t)h[4] << 24;
        if (h[0] == 'M') {
            if (fread(buf, 1, 4, f) != 4)
                break;
            continue;
        }
        if (h[0] != 'B' || n > sizeof buf || fread(buf, 1, n, f) != n) {
            fprintf(stderr, "gfxrun: %s: not a stream file\n", stream);
            return 1;
        }
        gfx_dev_feed(buf, n);
        total += n;
    }
    fclose(f);
    gfx_counts c;
    gfx_get_counts(&c);
    fprintf(stderr, "gfxrun: fed %llu bytes: %llu draws, %llu copies to the display\n", (unsigned long long)total,
            (unsigned long long)c.draws, (unsigned long long)c.xfb_copies);
    if (cfg->aurora_library) {
        if (!gfx_wait_pictures(120000))
            fprintf(stderr, "gfxrun: Aurora did not draw every frame in 120 s\n");
        take_pictures(png);
    }
    gfx_shutdown();
    return 0;
}

/* --dump-at STEP --dump F: main memory as the recomp dumps it (F: 24 MiB from 0x80000000) at that step's hook,
 * before its step: the moment of the recomp's dump of that step (its frame's front half has run) */
static int write_ram(const char *path, sim_arena *a, uint32_t step)
{
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(a->bias + 0x80000000u, 1, 0x01800000u, f) != 0x01800000u) {
        fprintf(stderr, "gfxrun: cannot write %s\n", path);
        if (f)
            fclose(f);
        return -1;
    }
    fclose(f);
    fprintf(stderr, "gfxrun: main memory at step %u's hook written: %s\n", step, path);
    return 0;
}

static void count_back(int by)
{
    for (unsigned i = 0; i < 5; i++)
        sim_s32(counters[i], sim_g32(counters[i]) + (uint32_t)by);
}

/* the loop's own work between the drawing's calls that draws nothing (gfx_frame.c): the heap's delayed frees
 * fn_1_4928, on the sim's stack in the race's float mode. The sound's frame fn_1_A0214 is left out: no sound here. */
extern void fn_1_4928(void);
void ppc_fpenv_enter(void);
void ppc_fpenv_leave(void);
static void delayed_frees(void *unused)
{
    (void)unused;
    fn_1_4928();
}
static void loop_rest(sim_arena *a)
{
    ppc_fpenv_enter();
    sim_call_on_stack(sim_stack_top(a), delayed_frees, 0);
    ppc_fpenv_leave();
}

#ifdef GFX_MENU
/* the menu's script: from each line's step on, its keys are held */
static uint32_t script_steps[256], script_keys[256];
static int script_n;
static int read_script(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "gfxrun: cannot read the menu script %s\n", path);
        return -1;
    }
    char keys[32];
    unsigned st;
    while (script_n < 256 && fscanf(f, "%u %31s", &st, keys) == 2) {
        uint32_t b = 0;
        for (const char *k = keys; *k; k++)
            b |= *k == 'u' ? MENU_BTN_UP : *k == 'd' ? MENU_BTN_DOWN : *k == 'a' ? MENU_BTN_OK : *k == 'b' ? MENU_BTN_BACK : 0;
        script_steps[script_n] = st, script_keys[script_n++] = b;
    }
    fclose(f);
    return 0;
}
static uint32_t script_held(uint32_t step)
{
    uint32_t b = 0;
    for (int i = 0; i < script_n; i++)
        if (script_steps[i] <= step)
            b = script_keys[i];
    return b;
}
#endif

int main(int argc, char **argv)
{
    const char *menu_fonts = 0, *menu_script = 0;
    uint32_t png_every = 0, png_from = 0;
    const char *snapshot = 0, *rows_path = 0, *symbols = 0, *png = 0;
    gfx_config cfg;
    memset(&cfg, 0, sizeof cfg);
    uint64_t shots[64];
    uint32_t to = 0, dump_at = 0;
    const char *dump = 0, *feed = 0;
    int no_draw = 0;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--snapshot")) snapshot = argv[i + 1];
        else if (!strcmp(argv[i], "--rows")) rows_path = argv[i + 1];
        else if (!strcmp(argv[i], "--symbols")) symbols = argv[i + 1];
        else if (!strcmp(argv[i], "--to")) to = (uint32_t)strtoul(argv[i + 1], 0, 10);
        else if (!strcmp(argv[i], "--stream")) cfg.stream_path = argv[i + 1];
        else if (!strcmp(argv[i], "--aurora")) cfg.aurora_library = argv[i + 1];
        else if (!strcmp(argv[i], "--data")) cfg.aurora_data_dir = argv[i + 1];
        else if (!strcmp(argv[i], "--shots")) cfg.shot_prefix = argv[i + 1];
        else if (!strcmp(argv[i], "--shot") && cfg.shot_count < 64) shots[cfg.shot_count++] = strtoull(argv[i + 1], 0, 10);
        else if (!strcmp(argv[i], "--png")) png = argv[i + 1];
        else if (!strcmp(argv[i], "--scale")) cfg.scale = (uint32_t)strtoul(argv[i + 1], 0, 10);
        else if (!strcmp(argv[i], "--dump-at")) dump_at = (uint32_t)strtoul(argv[i + 1], 0, 10);
        else if (!strcmp(argv[i], "--dump")) dump = argv[i + 1];
        else if (!strcmp(argv[i], "--no-draw")) no_draw = argv[i + 1][0] == '1';
        else if (!strcmp(argv[i], "--feed")) feed = argv[i + 1];
        else if (!strcmp(argv[i], "--menu")) menu_fonts = argv[i + 1];
        else if (!strcmp(argv[i], "--menu-script")) menu_script = argv[i + 1];
        else if (!strcmp(argv[i], "--png-every")) png_every = (uint32_t)strtoul(argv[i + 1], 0, 10);
        else if (!strcmp(argv[i], "--png-from")) png_from = (uint32_t)strtoul(argv[i + 1], 0, 10);
        else { fprintf(stderr, "gfxrun: unknown %s\n", argv[i]); return 2; }
    }
    cfg.shots = shots;
    cfg.from_dump = 1;
    if (snapshot && feed)
        return run_feed(snapshot, feed, &cfg, png);
    if (!snapshot || !rows_path || !to) {
        fprintf(stderr, "usage: gfxrun --snapshot PREFIX --rows ROWS --to STEP [--symbols F] [--stream F] [--aurora LIB --data DIR]\n"
                        "              [--shots PREFIX --shot COPY...] [--png F] [--dump-at STEP --dump F.ram] [--no-draw 1]\n");
        return 2;
    }
    static sim_arena arena;
    rows_t rows;
    if (sim_arena_open(&arena) != 0 || sim_arena_load_snapshot(&arena, snapshot) != 0 || sim_init(&arena) != 0)
        return 1;
    if (symbols && bind_symbols(symbols) != 0)
        return 1;
    if (read_rows(rows_path, &rows) != 0)
        return 1;
    const uint32_t from = sim_step_word(&arena);
    if (from < rows.first || to > rows.first + rows.steps || to <= from) {
        fprintf(stderr, "gfxrun: steps %u..%u are not all in the rows\n", from, to);
        return 1;
    }
    if (gfx_init(&arena, &cfg) != 0)
        return 1;
    if (menu_fonts) {
#ifdef GFX_MENU
        if (menu_script && read_script(menu_script) != 0)
            return 1;
        const menu_config mc = {.font_dir = menu_fonts, .seat = 0, .status = 0};
        if (menu_init(&arena, &mc) != 0) {
            fprintf(stderr, "gfxrun: the menu did not start\n");
            return 1;
        }
        gfx_set_view_hook(menu_view, 0);
        gfx_set_overlay_hook(menu_overlay, 0);
#else
        fprintf(stderr, "gfxrun: built without the menu (GFX_MENU)\n");
        return 2;
#endif
    }
    for (uint32_t step = from; step < to; step++) {
        if (step != from && !no_draw)
            gfx_frame_begin();   /* the dump is taken at the step: its frame's front half has run in the recomp */
        if (png_every && png && cfg.aurora_library && step != from) {
            /* the step before's picture: drawn once its FIFO went to the GPU (just now) */
            if (!gfx_wait_pictures(60000))
                fprintf(stderr, "gfxrun: Aurora did not draw step %u's frame in 60 s\n", step - 1);
            gfx_picture p;
            if (gfx_take_picture(&p) && step - 1 >= png_from && (step - 1 - png_from) % png_every == 0) {
                char name[1024];
                snprintf(name, sizeof name, "%s-s%u", png, step - 1);
                write_ppm(name, &p);
            }
        }
#ifdef GFX_MENU
        if (menu_fonts) {
            menu_input(script_held(step));
            menu_update(1.0 / 60.0);
            menu_state ms;
            menu_get_state(&ms);
            fprintf(stderr, "gfxrun: step %u menu page %d hover %d%s\n", step, ms.page, ms.hover, ms.moving ? " moving" : "");
        }
#endif
        sim_inputs in = {.step = step, .seats = rows.mask};
        const uint8_t *row = rows.rows + (size_t)(step - rows.first) * rows.width;
        for (uint32_t seat = 0, k = 0; seat < 30; seat++)
            if (rows.mask >> seat & 1)
                memcpy(in.record[seat], row + SIM_RECORD * k++, SIM_RECORD);
        /* fn_1_37AA8 makes the simulation manager the current one before the step (fn_1_435C(.bss 0x25B88)); the
         * drawing left the draw manager current. (Its system manager at .bss 0x5100 before that is the loop's.) */
        sim_s32(SIM_BSS(0xDAC), sim_g32(SIM_BSS(0x25B88)));
        if (dump && step == dump_at && write_ram(dump, &arena, step) != 0)
            return 1;
        sim_step(&in);
        if (!no_draw) {
            count_back(-1);
            gfx_run_presentation_tasks(&arena);
            gfx_draw_frame();
            loop_rest(&arena);
            count_back(+1);
        }
        gfx_counts c;
        gfx_get_counts(&c);
        fprintf(stderr, "gfxrun: step %u drawn: %llu stream bytes, %llu draws, %llu copies to the display, %llu draw-dones, "
                "%llu tokens, %llu CPU FIFO bursts, %llu GP FIFO reads, %llu unknown opcodes\n", step,
                (unsigned long long)c.stream_bytes, (unsigned long long)c.draws, (unsigned long long)c.xfb_copies,
                (unsigned long long)c.draw_done, (unsigned long long)c.tokens, (unsigned long long)c.bursts,
                (unsigned long long)c.gp_bursts, (unsigned long long)c.unknown_opcodes);
    }
    /* the last frame's FIFO goes to the GPU at the next frame's start (fn_8006FD1C's GXSetGPFifo) */
    if (!no_draw)
        gfx_frame_begin();
    {
        gfx_counts c;
        gfx_get_counts(&c);
        fprintf(stderr, "gfxrun: after the next frame's start: %llu stream bytes, %llu draws, %llu copies to the display\n",
                (unsigned long long)c.stream_bytes, (unsigned long long)c.draws, (unsigned long long)c.xfb_copies);
    }
    if (cfg.aurora_library) {
        if (!gfx_wait_pictures(60000))
            fprintf(stderr, "gfxrun: Aurora did not draw every frame in 60 s\n");
        take_pictures(png);
    }
    gfx_shutdown();
    return 0;
}
