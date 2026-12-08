/* gfx_internal.h: between the renderer's own files. SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef GFX_INTERNAL_H
#define GFX_INTERNAL_H
#include <stdint.h>

typedef struct gfx_dev_stats {
    uint64_t bursts, unlinked_bursts, gp_bursts, draws, xfb_copies, draw_done, tokens, unknown_opcodes, no_handler,
        lists;   /* display lists read at their calls (gfx_dev.c dl_expand; their draws are not in draws) */
} gfx_dev_stats;
/* The shown race's command stream in write-gather bursts (gfx_dev.c): written by its CPU, read by its GPU. High
 * refresh's places (gfx_aurora.c gfx_written_position, gfx_copy_position) are these: a background race's bursts are
 * never in them, and the cut (gfx_move_ram) sets the read count to the new race's own unread bursts behind what was
 * written. */
extern uint64_t gfx_shown_written, gfx_shown_read;
/* per thread (a view's runner counts its own: DESIGN.md piece B); the shown race's copies to the display, any thread's
 * read: gfx_copies_shown() */
extern __thread gfx_dev_stats gfx_dev_counts;
uint64_t gfx_copies_shown(void);
/* the host's last draw mark (gfx_frame.c gfx_draw_mark) and whether its drawing (the overlay) is under way: for logs */
uint32_t gfx_host_mark(void);
int gfx_host_drawing(void);
/* GFX_TEX_WRITES (gfx_dev.c): the writes heard (gfx_mem_written), the ranges told Aurora and their bytes, the ranges
 * widened for want of room */
typedef struct gfx_tex_write_stats {
    uint64_t calls, told, told_bytes, widened;
} gfx_tex_write_stats;
extern gfx_tex_write_stats gfx_tex_write_counts;
extern volatile uint64_t *gfx_given_held;   /* (render1-vk138) THE RECEIPTS: what the renderer holds (aurora_present_given_held; null: none) */
/* Worker textures held at their frame (gfx_dev.c): the ranges, the copies made, the texture addresses pointed at one,
 * the frames that kept the one before, a copy made over a frame Aurora may not have drawn yet, ranges with no room */
typedef struct gfx_worker_tex_stats {
    uint64_t ranges, range_bytes, copies, redirects, kept, over_undrawn, no_room;
    uint64_t lookups, copy_ns;   /* wt_held's calls on a held range's address; the copies' own time (two clock reads a copy) */
} gfx_worker_tex_stats;
extern gfx_worker_tex_stats gfx_worker_tex_counts;

int gfx_dev_open(void);
void gfx_dev_reset(uint32_t cpu_fifo, uint32_t gp_fifo);
void gfx_dev_finish_outstanding(void);
void gfx_gpu_run(void);
void gfx_dev_feed(const uint8_t *p, unsigned n);
void gfx_dev_read_ahead(const uint8_t *p);   /* a burst of the CPU FIFO read ahead (gfx_frame.c gfx_fifo_catch_up) */
void gfx_dev_read_ahead_run(const uint8_t *p, unsigned blocks);   /* ... `blocks` bursts in a row, as one run */
int gfx_fifo_lap_guard(uint32_t wp_virt, uint32_t base_phys, uint64_t unread);   /* (render1-b5m3) gfx_frame.c: the CPU FIFO read before a lap */
extern unsigned long long gfx_fifo_lap_guarded[8];   /* [0] read ahead, [1] could not, [2..7] by cause (gfx_frame.c) */
void gfx_dev_read_ahead_done(void);
/* (render1-vk46) events at their place in the race's stream, for what the GPU side does when its read count passes it (gfx_dev.c
 * "THE COMMAND ROUND TRIP WITHOUT THE PARSE"): a packet's (gfx_fzr.c pk_put), the coming race's shadow-picture frame (gfx_frame.c) */
void gfx_dev_packet_at(uint32_t seq);
void gfx_dev_shadow_mark(void);
void gfx_dev_direct(int on);                 /* 1: the pipe's bursts straight to the command processor (our drawing) */
void gfx_dev_debug(const char *where);
unsigned gfx_wg_pending(void);
/* (render1-vk102, stage 2: gfx_fzr_imm.c "THE VERTEX COPY") gfx_dev.c's puts hand each value to gfx_vcap_put while the copy is
 * armed (gfx_vcap_set), before the value enters the pipe; the copy writes into the run's IMM row (gfx_fzr_geom.c gfx_fzr_imm_row_open /
 * _close, gfx_fzr_run_base); gfx_vcap_cut: the run is about to be flushed (a row still taking vertices is broken off) */
void gfx_vcap_set(int on);
void gfx_vcap_put(uint32_t v, unsigned bytes);
void gfx_vcap_cut(void);
uint8_t *gfx_fzr_run_base(void);
uint32_t gfx_fzr_imm_row_open(uint8_t cmd, uint32_t count, uint32_t bytes, uint32_t *vtx_at);
void gfx_fzr_imm_row_close(uint32_t at);
/* (render1-vk116) a display list's call: its kit (made at its first call) and its row (gfx_fzr_lists.c; gfx_fzr_geom.c R_LIST) */
void gfx_fzr_list_call(const uint8_t *d, uint64_t addr, uint32_t size, int host);
int gfx_fzr_list_row(uint8_t cmd, uint32_t count, uint32_t kit);
uint32_t gfx_vtx_stride(const uint8_t *gxdata, uint32_t fmt);   /* (gfx_fzr_imm.c: a vertex's bytes by the SDK's layout in force) */
/* (render1-vk92) gfx_dev.c: the vertex tap (gfx.h gfx_vertex_tap_begin) told a baked mesh's draw from its row (gfx_fzr_geom.c):
 * model and mesh in host memory, matrix 0, the stitched palette (pal_n row-major 3x4 float matrices) */
int gfx_vertex_tap_on(void);
void gfx_vertex_tap_row(const uint8_t *model, const uint8_t *mesh, const float m0[12], const void *pal, unsigned pal_n);

/* the stream's sinks (gfx_stream.c): the bytes the GPU reads, and the marks the command processor finds in them */
enum { GFX_MARK_DRAW_DONE = 1, GFX_MARK_TOKEN = 2, GFX_MARK_XFB_COPY = 3 };
void gfx_stream_file_bytes(const uint8_t *p, unsigned n);   /* (nogxC2 B2p: the test file only; Aurora takes the typed list) */
void gfx_stream_count(unsigned n);   /* (nogxW: the typed frame list's bytes, counted as the stream's) */
void gfx_stream_mark(int kind, uint32_t value);
int gfx_stream_open(const char *path);
void gfx_stream_close(void);
uint64_t gfx_stream_total(void);
int gfx_stream_has_file(void);   /* a test file takes the stream (gfx_dev.c: then lists go in place, never by number) */

/* aurora-present (gfx_aurora.c) */
int gfx_aurora_start(const void *config);   /* a gfx_config */
unsigned gfx_aurora_features(void);         /* aurora_present_features (0: an Aurora without it, or none) */
void gfx_aurora_frame(uint64_t copy);
int gfx_aurora_take(const uint8_t **rgba, uint32_t *w, uint32_t *h, uint64_t *copy);
int gfx_aurora_wait(uint32_t ms);
void gfx_aurora_wait_drawn(void);
uint64_t gfx_aurora_behind(void);   /* frames handed over and not yet decoded by Aurora (0: no Aurora) */
void gfx_aurora_stop(void);
void gfx_aurora_pipelines_ahead(const char *set);
long long gfx_aurora_presents_shown(void);   /* aurora_present_shown, any thread (-1 when the library has none) */
int gfx_aurora_veil(int ask);   /* aurora_present_veil, when the library has it (-1 when not) */
#endif
