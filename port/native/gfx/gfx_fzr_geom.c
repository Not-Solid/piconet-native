/* fzr's geometry at load, the host's side (Aurora lib/fzr/geom.hpp; sim/sim_rules_geom.c and rule-sites-geom.tsv, the rows;
 * ~/projects/fzr4-geom/README.md): each model file (GMA) the game's drawing library sets up and frees is told to Aurora at that
 * moment, so its geom module converts the file's meshes once and knows them from their load to their free, whatever the game
 * loaded. Read only: game memory is never written. Sent only while Aurora has the module on (AURORA_FZR_GEOM, an Aurora
 * switch: its bit 9 of the parts' mask); never for the original game (gfx_fzr_parts).
 *
 * Ops (the bytes in the host's own order: Aurora reads them back with memcpy on the same machine):
 *   op 1 LOAD  u64 bias, u32 file, u32 shared lo, hi   fn_80078DA8's end (sim_rule_geom_load): the file's header (guest
 *                                   address), its race's memory (host address = bias + guest address) and the guest range
 *                                   shared by every arena (below)                                                = 20 bytes
 *   op 2 FREE  the same             fn_800711A8's entry (sim_rule_geom_free)                                     = 20 bytes
 *   (op 3 MESH, the check's, went with stage 1's cut: render1-vk82)
 * Told only from the race shown: its stream is the one Aurora draws. A worker's writes are dropped (gfx_wg_put8,
 * sim_on_worker) and a background instance's stream goes to no sink (gfx.h gfx_background: the Garage's instance, which loads
 * the menu's and the Garage's machines into presentation memory; a course switch's coming race; a view): files loaded
 * there, or before Aurora started, wait in sim_rules_geom.c's table and are told at the race shown's next load, free or
 * model draw (the DOL renderer's entries, sim_rule_geom_model: before any record of a model can reach the stream). A file in
 * presentation memory (one block at the same guest address in every arena) carries that block's range, so Aurora knows it by
 * its guest address whichever instance loaded it and whichever race draws it:
 *   LOAD / FREE  u64 bias, u32 file, u32 shared_lo, u32 shared_hi (the presentation block's guest range)  = 20 bytes
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include "sim_image.h"
#include "sim_mem.h"
#include "sim_arena.h"
#include "sim_inst.h"
#include "sim_os.h"   /* (render1-vk104: SIM_HOSTCALL, the renderer's export) */
#include "gfx.h"
#include "gfx_internal.h"

enum { GEOM_PART = GFX_FZR_GEOM };
enum { OP_LOAD = 1, OP_FREE = 2 };

extern void (*sim_fzr_geom_files)(void);                                                      /* sim_rules_geom.c */
extern void *(*sim_fzr_geom_copy)(uint32_t gma, uint32_t *size);
extern void (*sim_fzr_geom_copy_free)(void *copy);
extern void (*sim_fzr_geom_race_gone)(uint64_t bias);
void sim_geom_pending(void (*told)(uint64_t bias, uint32_t gma, void *copy), void (*untold)(uint64_t bias, uint32_t gma));
int sim_geom_untold(void);

static void put_file(unsigned op, uint64_t bias, uint32_t gma)
{
    uint8_t b[20];
    const uint32_t lo = SIM_ARENA_PRES, hi = SIM_ARENA_PRES + SIM_ARENA_PRES_SIZE;
    memcpy(b, &bias, 8), memcpy(b + 8, &gma, 4), memcpy(b + 12, &lo, 4), memcpy(b + 16, &hi, 4);
    gfx_fzr_put(GEOM_PART, op, b, sizeof b);
}

/* (render1-vk133) THE LOAD CARRIES THE FILE's COPY (gfx_fzr_given.c, made at its set-up): the renderer decodes the copy alone. A file
 * with no copy (none could be made: no room) is told with none: the renderer counts it, never reads the file's memory */
static unsigned s_told_n, s_told_again;   /* (render1-vk156) this telling's files told, and copies taken again at it (read set moved) */
static void told(uint64_t bias, uint32_t gma, void *copy)
{
    void *const was = copy;
    copy = gfx_given_load_true(bias, gma, copy);   /* (render1-vk148: taken again if its read set moved since: THE ONE WATCH) */
    s_told_n++, s_told_again += copy != was;
    if (copy && gfx_given_put_load(copy, bias, gma))
        return;
    gfx_given_copy_free(copy);
    put_file(OP_LOAD, bias, gma);
}
static void untold(uint64_t bias, uint32_t gma) { put_file(OP_FREE, bias, gma); }

/* a file set up or freed, and each mesh draw: everything pending goes into the stream, from the race shown only (this
 * file's head: a worker's writes and a background instance's stream reach no one); elsewhere it waits for the race shown */
extern unsigned long long sim_geom_tell_copies[4], sim_geom_start_copies[3];
static void files(void)
{
    if (!(!sim_on_worker && !gfx_background && sim_geom_untold()))
        return;
    /* (render1-vk156) A TELLING OVER 1 ms on the shown race's thread is said: what it took (no-late-reads.md, the cut frame's cost) */
    struct timespec a, b;
    timespec_get(&a, TIME_UTC);
    s_told_n = s_told_again = 0;
    sim_geom_pending(told, untold);
    timespec_get(&b, TIME_UTC);
    const double ms = (double)(b.tv_sec - a.tv_sec) * 1e3 + (double)(b.tv_nsec - a.tv_nsec) / 1e6;
    if (ms > 1.0)
        fprintf(stderr, "gfx: (render1-vk156) THE TELLING took %.2f ms: %u files told, copies still due taken here %llu (its own "
                "%llu, the presentation part's %llu) in %.2f ms, the oldest %.0f ms after its set-up; taken again at the telling %u; "
                "since the last such line the frame starts took %llu copies in %llu calls (%llu stopped at their 1 ms)\n", ms, s_told_n,
                sim_geom_tell_copies[0] + sim_geom_tell_copies[1], sim_geom_tell_copies[0], sim_geom_tell_copies[1],
                (double)sim_geom_tell_copies[2] / 1e6, (double)sim_geom_tell_copies[3] / 1e6, s_told_again, sim_geom_start_copies[0],
                sim_geom_start_copies[2], sim_geom_start_copies[1]);
    if (ms > 1.0) {
        memset(sim_geom_tell_copies, 0, sizeof sim_geom_tell_copies);
        memset(sim_geom_start_copies, 0, sizeof sim_geom_start_copies);
    }
}

/* (a pointer read from memory: main memory, or the locked cache: the matrix library's at 0xE0000000) */
static int guest_ok(uint32_t a, uint32_t n)
{
    if (a + n < a)
        return 0;
    return (a >= 0x80000000u && a + n <= 0x84000000u) || (a >= SIM_ARENA_LC && a + n <= SIM_ARENA_LC + SIM_ARENA_LC_SIZE);
}
static uint32_t be32_at(uint32_t a) { const uint8_t *p = SIM_PA(const uint8_t, a); return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
/* the GX library's shadow (__GXData *0x801A7058), when the pointer is sane */
static uint32_t gx_shadow(void) { const uint32_t gx = be32_at(0x801A7058u); return guest_ok(gx, 0x460u) ? gx : 0u; }
/* ---- (render1-vk84, STAGE 1 RULES 2 AND 3: agent_docs/render1/what-made-it-run.md 10.H) THE MODELS' RECORDS ----
 * The DOL model renderer's emitters record what they were asked and return (sim_rules_geom.c, the cut); what they were asked is
 * written HERE, on the game thread, into host memory: the race's RUN, the records of consecutive model draws in the game's order,
 * put as ONE packet (part Meshes 10, op 1 RUN; Aurora lib/fzr/part_models.cpp) when anything else is put (gfx_fzr.c pk_put calls
 * gfx_fzr_rows_flush first: an IMM, a list call, a copy, a part packet, a frame mark) or the run is full. A FRAME's ROWS STAND ALONE,
 * NOT A RUN's (render1-vk85, main's ruling): the frame's first row is preceded by the STATE and VIEW in force; after that a STATE or
 * a VIEW is written only when its bytes changed (before the first row that reads it), each with its VERSION (1, 2, .. within the
 * frame: it starts again at every frame mark, gfx_pk_frame_marks), and a row names the versions in force. The reader
 * keeps a frame's versions by layer from the records it meets in stream order, whatever run they rode in. A palette the same way:
 * written when it changed (a stitched model's draw), the stitched rows after it in the frame read the newest.
 * Records, in the host's order (each: u8 kind, u8 0, u16 its bytes with this head, then words):
 *   1 STATE    the model's state block (rule 2: compared at fn_800756B0 with the last one written, one memcmp; written before the
 *              first row that reads it): u32 its version, then STATE_WORDS words, the game's own words as host-order u32 (a float's bits):
 *              [0..23) lbl_801A6D40 .. lbl_801A6D98 (the DOL renderer's globals: hooks, the reflections' switch, the indirect
 *              stage, the blend override, the specular scale, the light mask, K2 / K3, the batch word, the cull base),
 *              [23..27) lbl_8019F130 +0 .. +0xC (the scene colour and alpha), [27..30) its +0x10 (the eye vector by default),
 *              [30..42) lbl_8019E250 (the fog unit's cache), [42..53) lbl_8019F14C (0x2C), [53..65) lbl_8019F040 +0x20 (the
 *              scroll matrix TEXMTX2), [65..101) +0x50 (TEXMTX7..9), [101..104) +0xE0 (their switches), [104..116) lbl_8019F158
 *              +0x20 (the identity scroll), [116..128) __GXData +0x1B0 (the swap tables, cmode0, cmode1, zmode, peCtrl),
 *              [128] __GXData +0x204 (genMode), [129..143) lbl_8019F008 .. +0x38 (the indirect stage's projection),
 *              [143] the hooks' block's word count, then its words (hook_block: a ported hook's state; 0 none)
 *   2 VIEW     the view the rows are drawn in (compared at each row with the last one written; written when it differs):
 *              u32 its version, then VIEW_WORDS words: [0..15) __GXData +0x420 (projType, projMtx[6], the viewport's six, zOffset, zScale), [15..17)
 *              +0xF8 (suScis0, suScis1), [17..145) the XF light memory 0x600 .. 0x67F as sent (sim_rules_geom.c's shadow),
 *              [145..156) the fog registers BP 0xE8 .. 0xF2 as sent (the range fog's six, the fog's five)
 *   3 PALETTE  a stitched model's bones (fn_80078C28: lbl_801A6D00's matrix times *lbl_801A6DA4[i], i < model +0x1E): u32 count,
 *              then count x 12 floats (row-major 3x4); the stitched rows after it read it
 *   4 ROW      a mesh's draw (rule 3, fn_800789D8): u64 the mesh's key (geom.hpp Mesh::key: the header's host address; in the
 *              presentation memory its guest address | 1 << 63), u64 the key of the mesh whose material is in force (the mesh
 *              itself, under a mesh hook too; a batched run's first mesh, fn_80077E0C's; 0 none), u32 the draw mark, u32 the thing (sim_rule_mark_thing),
 *              u32 flags (1 a stitched model, 2 a batched run: lbl_801A6D94, 4 a mesh hook: lbl_801A6D90, 8 16-bit vertices),
 *              u32 the layer word fn_800789D8 was given, u32 x 3 the model's words fn_800756B0 read (its first mesh's +0xC, +0,
 *              +0x40: the specular colour, the flags, the blend bits), u32 the versions in force (STATE's | VIEW's << 16), 16 bytes the mesh header's +4 .. +0x13 as they are now
 *              (big-endian: the colours the hooks rewrite), floats: matrix 0 (12, XF 0 .. 11 as sent), its normal matrix (9, XF
 *              0x400 .. 0x408), mtxA (12, *lbl_801A6D00), then (render1-vk93, 10.K) u32 THE ROW's NUMBER (row_no below)
 *   5 IMM      (render1-vk102, STAGE 2 rule 1: 10.J) AN IMMEDIATE DRAW (gfx_fzr_imm.c: a GXBegin's): a LARGE record: its u16 is 0
 *              and the u32 after the head its bytes (head included); u32 the draw mark, the thing (sim_rule_mark_thing), the host words
 *              (gfx_host_told: material, object, scope), u32 flags (1 the HUD's WINDOW, gfx_fzr_hud.c ops 3 .. 4; 2 the host's drawing;
 *              render1-vk105: bits 8-21 its motion, imm_motion below),
 *              u32 the maps whose host texture stands (gfx_fzr_imm_host_maps), u8 the command (primitive | vertex format), u8 0, u16
 *              the vertex count, u32 the vertex bytes, u32 the versions in force (render1-vk104: VALUES' | VIEW's << 16), u32 (render1-vk104)
 *              SHAPE's id | TEX's version << 16, u32 (render1-vk105) THE ROW's NUMBER (row_no: its "before" by it), then the vertices
 *              as the game put them (big-endian, by the vertex layout in force),
 *              padded to 4. Kind 0 while its vertices come (and for good when broken off: every reader steps over a kind 0)
 *   6 SHAPE    (render1-vk104, STAGE 2 rule 3; render1-vk105: THE SHAPE IS WHAT KEYS THE FORM) u32 its id (1, 2, .. in the frame),
 *              u64 its form key's hash, the 116 structural words of a state of that key (Aurora fzr/imm_state.cpp struct_sig): written by
 *              the renderer's export (aurora_present_fzr_imm_state) at an immediate row's open when its key is new to the frame's stream
 *   7 VALUES   (render1-vk104, STAGE 2 rule 2) u32 its version (1, 2, .. in the frame), u64 the parts it carries (render1-vk105: a matrix,
 *              a light, a group's other members, bit 63 the form's data: imm_state.cpp k_parts), then those parts' host-order values:
 *              only the parts whose source changed and whose bytes differ from the last written
 *   9 PROGRAM  (render1-vk105) u32 its id (1, 2, .. in the frame), the 104 Program words a row's form data names: once a frame a Program
 *              (every group at a frame's first); the same export
 *   8 TEX      (render1-vk104, STAGE 2 rule 5) THE ROW's TEXTURES BY IDENTITY: u32 its version (1, 2, .. in the frame), u32 the maps
 *              described (bit m: map m is sampled by the stages in force), u32 x 2 room for the stream thread's answers (the sampler
 *              places, 4 bits a map, and their page), then a map each, in map order: u32 mode0, mode1, image0, image3, the palette
 *              word (BP 0x98 + : rule-sites-geom.tsv's palette row), host (1: a host texture stands on the map: its words follow), u32 x 2
 *              the host's texels' address, u32 width, height, format, id, version, (render1-vk133) u32 THE TEXELS' GIVEN ID (gfx_fzr_given.c:
 *              given before the record when new or written since; 0 none: a host map, a palette); then room for the answers (u64 the stream
 *              thread's live texture, 0 none; f32 x 4 its size and LOD bias): written when its words differ from the last, named in
 *              the run's tail (the stream thread makes each map's texture before the frame's rows reach the worker)
 *  10 LIST     (render1-vk116) A DISPLAY LIST's CALL (gfx_fzr_lists.c gfx_fzr_list_call): an IMM record's head (its u16 0, its u32 bytes,
 *              the same 13 words; the command the kit's draws', the count the first draw's, the vertex bytes 0), then u32 the list's KIT
 *              (op 2 LIST_KIT of the Meshes part: its draws' vertices, made once at the list's first call): drawn as an IMM row per
 *              draw of the kit, its vertices in the kit's place
 * THE RUN's TAIL (render1-vk93, 10.K: the stream thread does nothing per row): after the records, u32 x n the places (byte
 * offsets in the run) of the records the stream thread reads, then u32 n: every VIEW (render1-vk102, rule 4), every STATE whose hooks' block is not empty (its
 * textures are bound there) and the first ROW of each (material key, STATE version) under such a STATE in the run (its sampler
 * page is made there). A reader of the rows stops at the tail.
 * Host memory only: the rollback worker writes none (sim_on_worker), a background race with no layer none (nothing draws it). */
enum { MESHES_PART = 10 };   /* (its op 1, RUN: gfx_fzr.c gfx_fzr_put_run) */
enum { R_STATE = 1, R_VIEW = 2, R_PALETTE = 3, R_ROW = 4, R_IMM = 5, R_SHAPE = 6, R_VALUES = 7, R_TEX = 8, R_PROGRAM = 9, R_LIST = 10 };
enum { IMM_HEAD = 56 };   /* (an IMM record's bytes before its vertices) */
extern SIM_INST uint32_t sim_geom_xf[0x6E0];
extern SIM_INST uint32_t sim_geom_bp[272];
enum { STATE_WORDS = 143, VIEW_WORDS = 156, ROW_BYTES = 4 + 8 + 8 + 4 * 8 + 16 + 4 * 34 };
/* (render1-vk111, THE RUN COPIED ONCE) the run is built in a buffer of the library's pool (s_run_buf, gfx.h gfx_tl_buffer) behind
 * GFX_RUN_HEAD bytes of room for its wire head; s_run its first byte (the rows' places count from there). Put, the buffer is the
 * queue's (gfx_fzr.c gfx_fzr_put_run: the drain reads it where it was built and gives it back) and the next run takes a new one,
 * sized by the last (s_run_last) */
static SIM_INST uint8_t *s_run_buf, *s_run;
static SIM_INST uint32_t s_run_n, s_run_cap, s_run_last;
static SIM_INST int s_run_flushing;
/* (mem-1) a race freed (gfx_fzr.c gfx_fzr_race_free, its state loaded): the run it was building, never put, goes back */
void gfx_geom_race_free(void)
{
    extern void gfx_world_race_free(void);   /* gfx_fzr_world.c (world-s2) */
    gfx_world_race_free();
    gfx_tl_buffer_free(s_run_buf);
    s_run_buf = s_run = NULL, s_run_n = s_run_cap = 0;
}
enum { HOOK_WORDS = 760 };   /* (the hooks' block after the STATE's words: its count, then its words) */
static SIM_INST uint32_t s_state[STATE_WORDS + 1 + HOOK_WORDS], s_state_n, s_view[VIEW_WORDS], s_model_w[3];
static SIM_INST uint8_t s_state_ok, s_state_in, s_view_ok, s_view_in, s_pal_in;   /* (made once; written in this frame now) */
static SIM_INST uint32_t s_rows_frame, s_state_ver, s_view_ver;   /* (the frame marks the versions count in; the versions in force) */
static SIM_INST uint64_t s_mat_key;
static SIM_INST uint32_t *s_pal, s_pal_n;
unsigned long long gfx_rows_notex[2];   /* (shopfix-1) rows of meshes with layers: every texture object 0 at the draw, some set */
unsigned long long gfx_rows_counts[8];   /* rows, runs, STATE, VIEW, PALETTE records, bytes, (render1-vk102) IMM rows opened, (render1-vk104) TEX records */
static void words_be(uint32_t *out, uint32_t at, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        out[i] = be32_at(at + 4u * i);
}
static uint64_t mesh_key(uint32_t guest)
{
    extern int sim_geom_shared(uint32_t gma);
    return sim_geom_shared(guest) ? (1ull << 63) | guest : (uint64_t)(uintptr_t)ppc_mem_bias + guest;
}
/* (render1-vk93, 10.K) THE ROW's NUMBER: the place of (the mesh's key, the material's key, the thing) in this thread's table, + 1:
 * the same three get the same number while the table lives, so the render worker finds the row's entry and its motion's "before"
 * by an index (Aurora models_draw.cpp), never a hash. The table is cleared whole when half full (every number then a first sight
 * again). A number says nothing by itself: the worker checks the three it was given with it */
enum { NO_BITS = 13, NO_N = 1 << NO_BITS };
typedef struct {
    uint64_t key, mat;
    uint32_t thing, used;
} RowNo;
static SIM_THREAD RowNo *s_no;
static SIM_THREAD uint32_t s_no_used;
static uint32_t row_no(uint64_t key, uint64_t mat, uint32_t thing)
{
    if (!s_no && !(s_no = (RowNo *)calloc(NO_N, sizeof *s_no)))
        return 0;
    if (s_no_used >= NO_N / 2)
        memset(s_no, 0, NO_N * sizeof *s_no), s_no_used = 0;
    const uint64_t h = key * 0x9E3779B97F4A7C15ull ^ (mat + 0x632BE59BD9B4E019ull) * 0xC2B2AE3D27D4EB4Full ^ (uint64_t)thing * 0x165667B19E3779F9ull;
    for (uint32_t i = (uint32_t)(h >> (64 - NO_BITS));; i = (i + 1u) & (NO_N - 1u)) {
        RowNo *s = &s_no[i];
        if (!s->used) {
            s->key = key, s->mat = mat, s->thing = thing, s->used = 1, s_no_used++;
            return i + 1u;
        }
        if (s->key == key && s->mat == mat && s->thing == thing)
            return i + 1u;
    }
}
/* (render1-vk93) THE RUN's TAIL (the head comment): the records the stream thread reads, by their place in the run */
/* (render1-vk104, STAGE 2 rule 8) ONLY A PASS BOUNDARY CLOSES A RUN: the run and its tail grow as the frame needs; neither closes
 * it when full (the 256 KB room and the 128-place tail did, cutting a pass in pieces). What closes a run is a packet put (pk_put:
 * the frame and view marks, a copy, a host command) and the frame's end */
static SIM_INST uint32_t *s_hk, s_hk_n, s_hk_cap, s_hk_ver;
static SIM_INST uint64_t s_hk_mat;
/* (the run's room; false: none, the record is not written) */
static uint8_t *run_take(uint32_t n)
{
    if (s_run_n + n > s_run_cap) {
        uint32_t cap = s_run_cap ? s_run_cap * 2u : s_run_last + s_run_last / 4u;
        if (cap < 16384u)
            cap = 16384u;
        if (cap < s_run_n + n)
            cap = s_run_n + n;
        uint32_t got = 0;
        uint8_t *g = gfx_tl_buffer(GFX_RUN_HEAD + cap, &got);
        if (!g || got < GFX_RUN_HEAD + s_run_n + n) {
            gfx_tl_buffer_free(g);
            return NULL;
        }
        if (s_run_n)
            memcpy(g + GFX_RUN_HEAD, s_run, s_run_n);
        gfx_tl_buffer_free(s_run_buf);
        s_run_buf = g, s_run = g + GFX_RUN_HEAD, s_run_cap = got - GFX_RUN_HEAD;
    }
    uint8_t *p = s_run + s_run_n;
    s_run_n += n;
    return p;
}
/* (the record's place in the run; UINT32_MAX: not written) */
static uint32_t rec_put(uint8_t kind, const void *a, uint32_t na, const void *b, uint32_t nb)
{
    const uint32_t n = 4u + na + nb;
    uint8_t *p = run_take(n);
    if (!p)
        return UINT32_MAX;
    p[0] = kind, p[1] = 0;
    const uint16_t z = (uint16_t)n;
    memcpy(p + 2, &z, 2);
    if (na)
        memcpy(p + 4, a, na);
    if (nb)
        memcpy(p + 4 + na, b, nb);
    gfx_rows_counts[kind == R_STATE ? 2 : kind == R_VIEW ? 3 : kind == R_PALETTE ? 4 : kind == R_ROW ? 0 : 7]++;
    return (uint32_t)(p - s_run);
}
int gfx_fzr_rows_open(void) { return s_run_n != 0 && !s_run_flushing; }
/* gfx_fzr.c pk_put, before anything else is put (and at the frame marks): the run so far as one packet, in its place, its tail last */
void gfx_fzr_rows_flush(void)
{
    if (!s_run_n || s_run_flushing)
        return;
    gfx_vcap_cut();   /* (render1-vk102: an immediate row still taking its vertices is broken off: it stays kind 0) */
    s_run_flushing = 1;
    uint8_t *t = run_take(4u * s_hk_n + 4u);
    if (t)
        memcpy(t, s_hk, 4u * s_hk_n), memcpy(t + 4u * s_hk_n, &s_hk_n, 4);
    s_hk_n = 0, s_hk_mat = 0, s_hk_ver = 0;
    const uint32_t n = s_run_n;
    s_run_n = 0;
    if (t && gfx_fzr_put_run(s_run_buf, n))   /* (the buffer is the queue's now: the next run takes a new one) */
        s_run_buf = s_run = NULL, s_run_cap = 0, s_run_last = n;
    gfx_rows_counts[1]++, gfx_rows_counts[5] += n;
    s_run_flushing = 0;
}
/* (render1-vk93) a record the stream thread reads, into the run's tail (render1-vk104 rule 8: the list grows, it closes nothing) */
static void hk_put(uint32_t at)
{
    if (at == UINT32_MAX)
        return;
    if (s_hk_n == s_hk_cap) {
        const uint32_t cap = s_hk_cap ? s_hk_cap * 2u : 256u;
        uint32_t *g = (uint32_t *)realloc(s_hk, 4u * cap);
        if (!g)
            return;
        s_hk = g, s_hk_cap = cap;
    }
    s_hk[s_hk_n++] = at;
}
static int rows_here(void) { return !sim_on_worker && !(gfx_background && !gfx_layer); }
/* THE VIEW (records' 2) as it stands now: s_view, made dirty (s_view_in 0) when it differs from the last one */
static void view_take(void)
{
    uint32_t view[VIEW_WORDS];
    const uint32_t gx = gx_shadow();
    if (gx) {
        words_be(view, gx + 0x420u, 15);
        words_be(view + 15, gx + 0xF8u, 2);
    } else {
        memset(view, 0, 17 * 4);
    }
    memcpy(view + 17, sim_geom_xf + 0x600, 128 * 4);
    for (uint32_t r = 0; r < 11; r++)
        view[145 + r] = sim_geom_bp[0xE8 + r];
    if (!s_view_ok || memcmp(view, s_view, sizeof view) != 0)
        memcpy(s_view, view, sizeof view), s_view_ok = 1, s_view_in = 0;
}
/* the records a row reads, before it in its frame: written once a frame (a game frame's first record: the versions start again),
 * and again only when they changed */
static void frame_versions(void)
{
    extern uint32_t gfx_pk_frame_marks(void);
    const uint32_t f = gfx_pk_frame_marks();
    if (f != s_rows_frame)
        s_rows_frame = f, s_state_in = s_view_in = s_pal_in = 0, s_state_ver = s_view_ver = 0;
}
/* (render1-vk102, STAGE 2 rule 4: 10.J) THE VIEW written when dirty, and named in the run's tail: the stream thread keeps the
 * layer's newest as THE TARGET IN FORCE (Aurora part_models.cpp target_in_force: the frame's start, the copies' remap, the screen
 * block read it there). One record serves both: the rows draw by its version, the stream thread reads its target words */
static void view_put(void)
{
    if (s_view_in)
        return;
    const uint32_t v = ++s_view_ver;
    hk_put(rec_put(R_VIEW, &v, 4, s_view, sizeof s_view)), s_view_in = 1;
}
/* (render1-vk102, 10.J rule 1) AN IMMEDIATE ROW opened (gfx_fzr_imm.c at a GXBegin): its head written, room for `bytes` vertex bytes
 * taken, its kind 0 until gfx_fzr_imm_row_close; its place in the run (UINT32_MAX: not here, no room) and the vertices' offset in it */
uint8_t *gfx_fzr_run_base(void) { return s_run; }
extern uint32_t gfx_fzr_imm_host_maps(void);   /* gfx_fzr_imm.c */
extern int gfx_hud_window(void);               /* gfx_fzr_hud.c */
extern uint32_t sim_rule_mark_thing(uint32_t *thing);   /* sim_rules_picture.c */
/* (render1-vk104, STAGE 2 rules 2 and 3: what-made-it-run.md 10.N session 2) THE ROW's STATE: the renderer's decode, through ONE export
 * (Aurora fzr/imm_state.cpp aurora_present_fzr_imm_state, looked up once by name): the SDK's shadow (__GXData) and our rows' shadows
 * (sim_rules_geom.c) handed in, the SHAPE / VALUES records due written back into the run before the row, the ids in force kept for
 * the row's head. Its block of state (the register file, the values) is the instance's own (s_imm_keep, made by the export) */
extern SIM_INST uint32_t sim_geom_xf_dirty[(0x6E0 / 4 + 31) / 32], sim_geom_xfr_seen[3], sim_geom_changed;
extern void *gfx_aurora_rec_sym(const char *name);   /* gfx_aurora.c */
typedef uint32_t (SIM_HOSTCALL *ImmStateFn)(void **, const uint8_t *, const uint32_t *, const uint32_t *, uint32_t *, const uint32_t *,
                                             uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t, uint32_t *);
static ImmStateFn s_imm_state;
static int s_imm_state_looked;
static SIM_INST void *s_imm_keep;
static SIM_INST uint32_t s_imm_frame, s_imm_ids[2];   /* (the frame mark the ids count in; SHAPE's id and VALUES' version in force) */
unsigned long long gfx_imm_state_counts[10];   /* (rows' states asked, SHAPE records, VALUES records, the three kinds' bytes, TEX records,
                                                * their bytes; render1-vk105: SHAPE bytes, VALUES bytes, PROGRAM records, their bytes) */
static int imm_state(uint32_t gx, uint8_t cmd)
{
    if (!s_imm_state_looked) {
        void *f = gfx_aurora_rec_sym("aurora_present_fzr_imm_state");
        if (!f)
            return 0;   /* (the renderer not loaded yet) */
        *(void **)&s_imm_state = f, s_imm_state_looked = 1;
    }
    extern uint32_t gfx_pk_frame_marks(void);
    const uint32_t f = gfx_pk_frame_marks(), first = f != s_imm_frame;
    s_imm_frame = f;
    static SIM_INST uint8_t out[16384];
    const uint32_t n = s_imm_state(&s_imm_keep, SIM_PA(const uint8_t, gx), sim_geom_bp, sim_geom_xf, sim_geom_xf_dirty, sim_geom_xfr_seen,
                                   sim_geom_changed, cmd, first, out, sizeof out, s_imm_ids);
    sim_geom_changed = 0;
    gfx_imm_state_counts[0]++;
    for (uint32_t at = 0; at + 4 <= n;) {   /* (the records as the export wrote them: kind, 0, u16 bytes, the body) */
        uint16_t z;
        memcpy(&z, out + at + 2, 2);
        if (z < 4 || at + z > n)
            break;
        uint8_t *p = run_take(z);
        if (!p)
            return 0;
        memcpy(p, out + at, z);
        const unsigned k = out[at] == R_SHAPE ? 0u : out[at] == R_PROGRAM ? 2u : 1u;   /* (render1-vk105: by kind) */
        gfx_imm_state_counts[k == 0 ? 1 : k == 1 ? 2 : 8]++, gfx_imm_state_counts[k == 0 ? 6 : k == 1 ? 7 : 9] += z, gfx_imm_state_counts[3] += z;
        at += z;
    }
    return 1;
}
/* (render1-vk104, STAGE 2 rule 5) THE ROW's TEXTURES BY IDENTITY (the head comment's TEX): the maps the stages in force sample (GXData's
 * genMode, tref and iref), each map's registers from our rows' shadow (the map's six words, rule-sites-geom.tsv; its palette word) and
 * the host texture standing on it (gfx_fzr_imm.c) */
enum { TEX_HEAD = 4, TEX_MAP = 14, TEX_ANS = 6 };
static SIM_INST uint32_t s_tex[TEX_HEAD + 8 * (TEX_MAP + TEX_ANS)], s_tex_n, s_tex_ver, s_tex_frame, s_tex_ok;
static SIM_INST uint32_t s_gv_w[8][4], s_gv_id[8];   /* (render1-vk133) each map's words and the id they were given under, at the epoch */
static SIM_INST uint64_t s_gv_epoch[8];
extern int gfx_fzr_imm_host_words(uint32_t map, uint32_t w[7]);   /* gfx_fzr_imm.c */
static uint32_t be32p(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void imm_tex(uint32_t gx)
{
    const uint8_t *g = SIM_PA(const uint8_t, gx);
    const uint32_t gen = be32p(g + 0x204), stages = ((gen >> 10) & 0xFu) + 1u, ind = (gen >> 16) & 7u;
    uint32_t maps = 0;
    for (uint32_t s = 0; s < stages; s++) {   /* (a stage's map: tref's half for it, its enable bit) */
        const uint32_t t = be32p(g + 0x100 + 4 * (s >> 1)) >> ((s & 1u) ? 12u : 0u);
        if ((t >> 6) & 1u)
            maps |= 1u << (t & 7u);
    }
    const uint32_t iref = be32p(g + 0x120);
    for (uint32_t k = 0; k < ind; k++)
        maps |= 1u << ((iref >> (6u * k)) & 7u);
    uint32_t w[TEX_HEAD + 8 * (TEX_MAP + TEX_ANS)];
    uint32_t n = TEX_HEAD;
    w[0] = 0, w[1] = maps, w[2] = 0, w[3] = 0;
    for (uint32_t m = 0; m < 8; m++) {
        if (!((maps >> m) & 1u))
            continue;
        const uint32_t b = m < 4 ? 0x80u : 0xA0u, q = m & 3u;
        uint32_t *o = w + n;
        o[0] = sim_geom_bp[b + q] & 0xFFFFFFu, o[1] = sim_geom_bp[b + 4 + q] & 0xFFFFFFu, o[2] = sim_geom_bp[b + 8 + q] & 0xFFFFFFu;
        /* (render1-vk114) image 3 as the draw names it: inside a held range (gfx_tex_held: the title logo's fire, written again
         * by the game after its draw) this frame's copy of the range, as the VALUES words of the build before the cut were */
        o[3] = gfx_tex_held(sim_geom_bp[b + 0x14 + q]) & 0xFFFFFFu, o[4] = sim_geom_bp[b + 0x18 + q] & 0xFFFFFFu;
        uint32_t h[7];
        uint64_t addr = 0;
        o[5] = (uint32_t)gfx_fzr_imm_host_words(m, h);
        if (o[5]) {
            extern uint64_t gfx_fzr_imm_host_address(uint32_t map);   /* gfx_fzr_imm.c */
            addr = gfx_fzr_imm_host_address(m);
            o[6] = (uint32_t)addr, o[7] = (uint32_t)(addr >> 32), o[8] = h[0], o[9] = h[1], o[10] = h[2], o[11] = h[5], o[12] = h[6];
            o[13] = 0;
        } else {
            memset(o + 6, 0, 7 * 4);
            /* (render1-vk133: the renderer binds the texels it was given, never memory; asked again when the map's words or anything
             * written moved) */
            extern volatile uint64_t gfx_given_epoch;
            if (s_gv_epoch[m] != gfx_given_epoch || memcmp(s_gv_w[m], o, 16) != 0 || !s_gv_id[m])
                s_gv_id[m] = gfx_given_map(o[0], o[1], o[2], o[3]), memcpy(s_gv_w[m], o, 16), s_gv_epoch[m] = gfx_given_epoch;
            o[13] = s_gv_id[m];
        }
        memset(o + TEX_MAP, 0, TEX_ANS * 4);
        n += TEX_MAP + TEX_ANS;
    }
    extern uint32_t gfx_pk_frame_marks(void);
    const uint32_t f = gfx_pk_frame_marks();
    if (f != s_tex_frame)
        s_tex_frame = f, s_tex_ver = 0, s_tex_ok = 0;
    if (s_tex_ok && n == s_tex_n && memcmp(w + 1, s_tex + 1, (n - 1) * 4) == 0)
        return;
    w[0] = ++s_tex_ver;
    memcpy(s_tex, w, n * 4), s_tex_n = n, s_tex_ok = 1;
    const uint32_t at = rec_put(R_TEX, w, n * 4, 0, 0);
    hk_put(at);
    gfx_imm_state_counts[4]++, gfx_imm_state_counts[5] += 4 + n * 4;
}
/* (render1-vk105, STAGE 2 rule 7: what-made-it-run.md 10.J) THE ROW's MOTION, decided here from its mark (aurora_present.h AURORA_TAG_*):
 * how a picture between moves it and whether the motion blur takes it. Bits 0-3 the kind: 0 still (the HUD and the game's 2D, its
 * screens, the host's drawing fixed to the view: as the true picture has it), 1 the world's (the course, its scenery and glows, the
 * effects: the camera's move), 2 machine i's (its body, its burners, its shadow: that machine's move), 3 object slot s's, 4 flat slot s's
 * (AURORA_TAG_FLAT: the 2D part with a slot of its own), 5 the host's kind j (AURORA_TAG_VIEW's sub-kind over a perspective draw), 6
 * machine i's icon (render1-vk119: a HUD mark naming a machine, its place icon, sim_rules_picture.c mark_icon: carried on the machine's
 * place, not turned with it); bits 4-11 i / s / j; bit 12 no blur (a burner: it moves with its machine, its flames are never smeared); bit 13 flat (not perspective: its
 * motion's share 0). (render1-vk141) THE CLASS COMES FROM THE MARK, WHATEVER THE PROJECTION: a flat draw takes its mark's class as a
 * perspective one does, and its flat bit is the property that gives it no view motion in a picture between (models_draw.cpp
 * imm_motion_of); only a flat slot's kind (AURORA_TAG_FLAT) moves a flat draw. Before, a flat draw was still whatever its mark said: a race's
 * first frame flushes the ordered draws (the burners, the road decals) under the 2D projection the HUD left, and those rows of machines'
 * marks were classed still: THE MARK CHECK's FAILURE on every start. The render worker adds only the marker's class bases.
 * (tags-1) The host's own flat drawing may carry a flat slot's mark too: the name tags (app/app_tags.h), each one's draws under the
 * slot the program gives it after the game's own parts' (app_flat.c), its shift told for each picture between (app_core.cpp Redraw).
 * Inside the host's scope no game mark is told (sim_rule_mark_host), so a flat slot's mark there is the host's own */
static uint32_t imm_motion(uint32_t mark, int host, int persp)
{
    const uint32_t kind = mark >> 8 & 0xFFu, low = mark & 0xFFu;
    uint32_t mo = 0, idx = 0, noblur = 0;
    if (host && kind == 10u) {
        if (!persp && low >= 1u && low <= 64u)
            mo = 4u, idx = low - 1u;
    } else if (kind == 3u || host) {
        if (kind == 3u && persp && low >= 1u && low <= 8u)
            mo = 5u, idx = low - 1u;
    } else if (kind == 10u) {
        if (!persp && low >= 1u && low <= 64u)
            mo = 4u, idx = low - 1u;
    } else if (kind == 1u || kind == 2u || kind == 7u || kind == 6u) {
        if (low >= 1u && low <= 30u)
            mo = 2u, idx = low - 1u;
        else
            mo = 1u;
        noblur = kind == 2u;
    } else if (kind == 9u) {
        mo = low >= 1u ? 3u : 1u, idx = low >= 1u ? low - 1u : 0u;
    } else if (kind == 8u) {
        if (low >= 1u && low <= 30u)
            mo = 6u, idx = low - 1u;
    } else if (kind != 11u && kind != 13u && kind != 14u) {
        mo = 1u;
    }
    return mo | idx << 4 | noblur << 12 | (persp ? 0u : 1u << 13);
}
/* an immediate row's head (IMM's and LIST's alike: the head comment's 5 and 10) at a place `n` bytes long, its kind 0; null: not here, no room */
static uint8_t *row_head(uint8_t cmd, uint32_t count, uint32_t bytes, uint32_t n)
{
    if (!rows_here() || !gfx_fzr_packets_on() || !((gfx_fzr_parts() >> MESHES_PART) & 1u))
        return NULL;
    frame_versions();   /* (rule 4: the view it is drawn in, a record before it; its version in the row) */
    view_take();
    view_put();
    const uint32_t gx = gx_shadow();
    if (!gx || !guest_ok(gx, 0x500u) || !imm_state(gx, cmd))
        return NULL;
    imm_tex(gx);
    uint8_t *p = run_take(n);
    if (!p)
        return NULL;
    uint32_t h[4], thing = 0;
    gfx_host_told(h);
    (void)sim_rule_mark_thing(&thing);
    /* (render1-vk105, rule 7) its motion (imm_motion, in the flags' bits 8-21) and its NUMBER (row_no over its mark, material,
     * object and thing: the same draw site's rows get the same number frame to frame; the render worker finds its "before" by it and
     * its count among the frame's rows of it, as a model row's) */
    const int host = gfx_host_drawing() != 0, persp = be32p(SIM_PA(const uint8_t, gx) + 0x420u) == 0u;
    if (host || (h[0] >> 8 & 0xFFu) == 3u)
        gfx_hud_row();   /* (THE HUD CHECK, gfx.h: a host row, or one marked as the host's view, inside the game's HUD's pass) */
    const uint32_t no = row_no((1ull << 62) | (uint64_t)h[0] << 32 | h[1], (uint64_t)h[2] << 32 | h[3], thing);
    const uint32_t w[13] = {n, h[0], thing, h[1], h[2], h[3],
                            (gfx_hud_window() ? 1u : 0u) | (host ? 2u : 0u) | imm_motion(h[0], host, persp) << 8, gfx_fzr_imm_host_maps(),
                            (uint32_t)cmd | count << 16, bytes, (s_imm_ids[1] & 0xFFFFu) | s_view_ver << 16,
                            (s_imm_ids[0] & 0xFFFFu) | (s_tex_ver & 0xFFFFu) << 16, no};
    p[0] = 0, p[1] = 0, p[2] = 0, p[3] = 0;
    memcpy(p + 4, w, sizeof w);
    return p;
}
uint32_t gfx_fzr_imm_row_open(uint8_t cmd, uint32_t count, uint32_t bytes, uint32_t *vtx_at)
{
    const uint32_t n = IMM_HEAD + ((bytes + 3u) & ~3u);
    uint8_t *p = row_head(cmd, count, bytes, n);
    if (!p)
        return UINT32_MAX;
    if (n > IMM_HEAD + bytes)
        memset(p + IMM_HEAD + bytes, 0, n - IMM_HEAD - bytes);
    gfx_rows_counts[6]++;
    *vtx_at = IMM_HEAD;
    return (uint32_t)(p - s_run);
}
/* (render1-vk116) A LIST CALL's ROW (the head comment's 10, gfx_fzr_lists.c gfx_fzr_list_call): the immediate row's head under the state
 * in force at the call (`cmd` the kit's draws' primitive and vertex format), then the kit's id; written whole. 0: not written */
int gfx_fzr_list_row(uint8_t cmd, uint32_t count, uint32_t kit)
{
    uint8_t *p = row_head(cmd, count, 0, IMM_HEAD + 4u);
    if (!p)
        return 0;
    memcpy(p + IMM_HEAD, &kit, 4);
    p[0] = R_LIST;
    gfx_rows_counts[6]++;
    return 1;
}
void gfx_fzr_imm_row_close(uint32_t at) { s_run[at] = R_IMM; }
/* THE STATE IN FORCE (rule 2): the words, compared with the last ones written (a new version when they differ). Taken where the
 * game sets the model's state up (fn_800756B0) and, under a MESH HOOK, at the mesh's draw: the entries (fn_800781B8, fn_800780A4,
 * fn_80077E0C, ...) skip fn_800756B0 while lbl_801A6D90 is set and fn_800789D8 calls the hook in place of fn_80075908, so the state
 * in force is the hook's caller's (the silhouettes' pass, CarShadowPreRend; the emblems) and the material the hook's */
/* THE HOOKS' STATE (render1-vk90; 10.H rule 2): the words a ported hook reads where the DOL renderer would call it (the emitters
 * record and return: no hook runs), one block after the STATE's words, in the STATE's compare and version: [0] the hook (the
 * mesh hook in force, else the material hook), [1] textures, [2] matrices, [3] indirect matrices, [4] structure words, then
 * each texture (its guest address, then the GXTexObj's eight words), each matrix (3 x 4 floats), each indirect matrix (2 x 3
 * floats and the scale's exponent), the structure (what decides the stages: never a value). Ported (lib/fzr/gma.cpp): fn_1_D523C
 * (Lightning's haze), fn_1_FBFE4 (Big Blue's palettes), fn_1_E87FC (Sand Ocean's light map), fn_1_103B00 (the warp, at its
 * resting value: its random pull is the effect's, not re-created), fn_1_FCF50 / fn_1_FCA10 (the emblems' mesh hook) */
enum { HK_TEX = 16, HK_MTX = 32, HK_IND = 16, HK_ST = 80 };
typedef struct {
    uint32_t tex[HK_TEX][9], mtx[HK_MTX][12], ind[HK_IND][7], st[HK_ST];
    uint32_t nTex, nMtx, nInd, nSt;
} HookOut;
static uint32_t fbits(float f) { uint32_t v; memcpy(&v, &f, 4); return v; }
static float flt_at(uint32_t a) { const uint32_t v = be32_at(a); float f; memcpy(&f, &v, 4); return f; }
static SIM_INST struct { uint32_t w[4]; uint64_t epoch; } s_hk_gv[16];   /* (render1-vk133: the hooks' textures given, by object) */
static void hk_tex(HookOut *h, uint32_t obj)
{
    uint32_t *t = h->tex[h->nTex++];
    memset(t, 0, 36);
    if (!guest_ok(obj, 0x20))
        return;
    t[0] = obj;
    words_be(t + 1, obj, 8);
    /* (render1-vk133, no-late-reads.md) its texels given to the renderer now (by their place: the STATE's words carry no id), again
     * when the words or anything written moved */
    extern volatile uint64_t gfx_given_epoch;
    const unsigned k = (obj >> 5) & 15u;
    if (s_hk_gv[k].epoch != gfx_given_epoch + 1u || memcmp(s_hk_gv[k].w, t + 1, 16) != 0) {
        (void)gfx_given_map(t[1], t[2], t[3], t[4]);
        memcpy(s_hk_gv[k].w, t + 1, 16), s_hk_gv[k].epoch = gfx_given_epoch + 1u;
    }
}
static float *hk_mtx(HookOut *h) { return (float *)h->mtx[h->nMtx++]; }
static void hk_mtx_at(HookOut *h, uint32_t a, int rows)
{
    float *m = hk_mtx(h);
    static const float id[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    memcpy(m, id, 48);
    if (guest_ok(a, 48))
        for (int k = 0; k < 4 * rows; k++)
            m[k] = flt_at(a + 4u * k);
}
static void hk_ind(HookOut *h, const float m[6], int32_t e)
{
    uint32_t *o = h->ind[h->nInd++];
    memcpy(o, m, 24), memcpy(o + 6, &e, 4);
}
static uint32_t hook_block(uint32_t *o)
{
    const uint32_t mat = be32_at(0x801A6D40u), meshHook = be32_at(0x801A6D90u);
    const uint32_t hook = meshHook == SIM_TEXT(0xFCF50u) ? meshHook : meshHook ? 0u : mat;
    HookOut h;
    h.nTex = h.nMtx = h.nInd = h.nSt = 0;
    if (hook == SIM_TEXT(0xD523Cu)) {   /* fn_1_D523C: fn_1_5910's port, the block lbl_1_data_2A7E0.unk_3C + 0xC140 */
        const uint32_t pobj = be32_at(SIM_BSS(0xF68u));
        const uint32_t port = !guest_ok(pobj, 0x4C) || (be32_at(pobj) & 0x80000000u) != 0 ? 0u : *SIM_PA(const uint8_t, pobj + 0x4Au);
        const uint32_t obj = be32_at(SIM_DATA(0x2A7E0u + 0x3Cu)), tex = obj + 0xC140u;
        int32_t sel = -1;
        if (guest_ok(obj, 0xC140u + 0x2640u) && port < 4) {
            const uint8_t *q = SIM_PA(const uint8_t, tex + 0x2630u + 2u * port);
            sel = (int16_t)((uint16_t)q[0] << 8 | q[1]);
        }
        h.st[h.nSt++] = (uint32_t)sel;
        if (sel >= 0) {
            hk_tex(&h, tex);
            hk_tex(&h, tex + (uint32_t)sel * 0x900u + ((be32_at(0x801A66A0u) >> 1) & 7u) * 0x120u + 0x320u);
            float *m = hk_mtx(&h);
            const uint8_t *q = SIM_PA(const uint8_t, tex + 0x2638u);
            const float a = (float)(int16_t)((uint16_t)q[0] << 8 | q[1]), b = (float)(int16_t)((uint16_t)q[2] << 8 | q[3]);
            float sc = flt_at(obj + 4u * port);
            sc = 1.0f - (sc < 23.0f ? sc : 23.0f) / 24.0f;
            const float mm[12] = {a, 0, 0, flt_at(tex + 0x2620u), 0, b * sc, 0, flt_at(tex + 0x2624u), 0, 0, 1, 0};
            memcpy(m, mm, 48);
            const float k = 16.0f * flt_at(0x801A7470u), z = flt_at(0x801A7474u);   /* fn_80073E8C(.., 0x10, 0x10, ..): matrix 0, scale 10 */
            const float im[6] = {k, z, z, z, k, z};
            hk_ind(&h, im, 10);
        }
    } else if (hook == SIM_TEXT(0xFBFE4u)) {   /* fn_1_FBFE4: the five entries lbl_1_bss_84454, the palettes lbl_1_bss_85088 */
        uint8_t b[0x128];
        memset(b, 0, sizeof b);
        const uint8_t *e0 = SIM_PA(const uint8_t, SIM_BSS(0x84454u));
        for (unsigned i = 0; i < 5; i++) {
            const uint8_t *e = e0 + 0x270u * i;
            const uint32_t ea = SIM_BSS(0x84454u) + 0x270u * i;
            uint8_t *q = b + 48u * i;
            q[0] = (e[0] | e[1] | e[2] | e[3]) != 0, q[1] = e[4];
            for (unsigned j = 0; j < 3; j++) {
                const uint8_t *f = e + 8u + 4u * j;
                q[2] |= (uint8_t)(((f[0] | f[1] | f[2] | f[3]) != 0) << j);
                q[4 + j] = e[0x254u + j];
                const float im[6] = {flt_at(ea + 0x258u + 4u * j), 0, 0, 0, flt_at(ea + 0x264u + 4u * j), 0};
                hk_ind(&h, im, 0);
            }
            for (unsigned L = 0; L < 6; L++) {
                const uint32_t la = ea + (L < 3 ? 0x134u + 0x60u * L : 0x14u + 0x60u * (L - 3));
                const uint8_t *l = SIM_PA(const uint8_t, la);
                uint8_t *r = q + 8u + 6u * L;
                r[0] = (l[0] | l[1] | l[2] | l[3]) != 0, r[1] = l[0x5B];
                memcpy(r + 2, l + 0x5C, 4);
                hk_mtx_at(&h, la + 0x28u, 2);
            }
        }
        for (unsigned k = 0; k < 14; k++)
            hk_tex(&h, be32_at(SIM_BSS(0x85088u) + 4u * k));
        memcpy(h.st, b, sizeof b), h.nSt = sizeof b / 4u;
    } else if (hook == SIM_TEXT(0xE87FCu)) {   /* fn_1_E87FC: lbl_1_bss_7AEB8's light frustum times its last entry's matrix */
        const uint32_t g = SIM_BSS(0x7AEB8u);
        hk_tex(&h, g + 0x274u);
        const int16_t n = (int16_t)(be32_at(g + 0x1E4u) >> 16);
        h.st[h.nSt++] = n > 0;
        float *m = hk_mtx(&h);
        static const float id[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
        memcpy(m, id, 48);
        if (n > 0) {   /* C_MTXLightFrustum(t, b, l, r, n, scaleS, scaleT, transS, transT), then PSMTXConcat(it, entry + 4) */
            const float t = flt_at(g + 0x1ECu), bo = flt_at(g + 0x1F0u), l = flt_at(g + 0x1F4u), r = flt_at(g + 0x1F8u);
            const float nr = flt_at(g + 0x1FCu), ss = flt_at(g + 0x200u), st = flt_at(g + 0x204u), ts = flt_at(g + 0x208u), tt = flt_at(g + 0x20Cu);
            const float x = 1.0f / (r - l), y = 1.0f / (t - bo);
            const float a[12] = {2.0f * nr * x * ss, 0, (r + l) * x * ss - ts, 0, 0, 2.0f * nr * y * st, (t + bo) * y * st - tt, 0, 0, 0, -1.0f, 0};
            float e[12];
            const uint32_t ea = g + 0x30u * (uint32_t)(n - 1) + 4u;
            for (int k = 0; k < 12; k++)
                e[k] = flt_at(ea + 4u * k);
            for (int rr = 0; rr < 3; rr++)
                for (int c = 0; c < 4; c++)
                    m[4 * rr + c] = a[4 * rr] * e[c] + a[4 * rr + 1] * e[4 + c] + a[4 * rr + 2] * e[8 + c] + (c == 3 ? a[4 * rr + 3] : 0.f);
        }
    } else if (hook == SIM_TEXT(0x103B00u)) {   /* fn_1_103B00: lbl_1_bss_38458->unk_8 +0xD8 -> +0x24; the warp at rest (0) */
        const uint32_t a = be32_at(SIM_BSS(0x38458u)), b = guest_ok(a, 12) ? be32_at(a + 8u) : 0u;
        const uint32_t c = guest_ok(b, 0xDC) ? be32_at(b + 0xD8u) : 0u, obj = guest_ok(c, 0x28) ? be32_at(c + 0x24u) : 0u;
        hk_tex(&h, obj);
        const float im[6] = {0, 0, 0, 0, 0, 0};
        hk_ind(&h, im, 1);
    } else if (hook == SIM_TEXT(0xFCF50u)) {   /* fn_1_FCA10: its four textures and matrices (lbl_1_data_3EFA8's block) */
        const uint32_t base = be32_at(SIM_DATA(0x3EFA8u));
        hk_tex(&h, SIM_BSS(0x85224u)), hk_tex(&h, base), hk_tex(&h, base + 0x20u), hk_tex(&h, SIM_BSS(0x85204u));
        hk_mtx_at(&h, base + 0x70u, 3), hk_mtx_at(&h, base + 0x40u, 3), hk_mtx_at(&h, base + 0xA0u, 3);
        {   /* TEXMTX2: that matrix scaled by -1, no translation */
            float *m = (float *)h.mtx[2];
            for (int k = 0; k < 12; k++)
                m[k] = (k & 3) == 3 ? 0.f : -m[k];
        }
        hk_mtx_at(&h, be32_at(0x801A6D00u), 3);   /* PTTEXMTX2: the current matrix with the view's place (CAS_VIEW +0x10 / +0x14, clamped) */
        float *m = (float *)h.mtx[h.nMtx - 1];
        const uint32_t v = guest_ok(base, 0x40F4) ? be32_at(base + 0x40F0u) : 0u;
        float vx = guest_ok(v, 0x18) ? flt_at(v + 0x10u) : 0.5f, vy = guest_ok(v, 0x18) ? flt_at(v + 0x14u) : 0.5f;
        if (vx < 0.5f || vx >= 1.0f)
            vx = 0.5f;
        if (vy <= 0.0f || vy > 0.5f)
            vy = 0.5f;
        m[0] = 0.f, m[2] = vx, m[3] = vy, m[5] = 0.f, m[10] = 0.f, m[11] = 1.f;
    } else {
        return 0;
    }
    uint32_t n = 0;
    o[n++] = hook, o[n++] = h.nTex, o[n++] = h.nMtx, o[n++] = h.nInd, o[n++] = h.nSt;
    memcpy(o + n, h.tex, h.nTex * 36u), n += h.nTex * 9u;
    memcpy(o + n, h.mtx, h.nMtx * 48u), n += h.nMtx * 12u;
    memcpy(o + n, h.ind, h.nInd * 28u), n += h.nInd * 7u;
    memcpy(o + n, h.st, h.nSt * 4u), n += h.nSt;
    return n;
}
static void state_take(void)
{
    uint32_t w[STATE_WORDS + 1 + HOOK_WORDS];
    words_be(w, 0x801A6D40u, 23);
    words_be(w + 23, 0x8019F130u, 7);
    words_be(w + 30, 0x8019E250u, 12);
    words_be(w + 42, 0x8019F14Cu, 11);
    words_be(w + 53, 0x8019F060u, 12);
    words_be(w + 65, 0x8019F090u, 36);
    words_be(w + 101, 0x8019F120u, 3);
    words_be(w + 104, 0x8019F178u, 12);
    const uint32_t gx = gx_shadow();
    if (gx) {
        words_be(w + 116, gx + 0x1B0u, 12);
        w[128] = be32_at(gx + 0x204u);
    } else {
        memset(w + 116, 0, 13 * 4);
    }
    words_be(w + 129, 0x8019F008u, 14);
    w[STATE_WORDS] = hook_block(w + STATE_WORDS + 1);
    const uint32_t n = STATE_WORDS + 1 + w[STATE_WORDS];
    if (!s_state_ok || n != s_state_n || memcmp(w, s_state, n * 4u) != 0)
        memcpy(s_state, w, n * 4u), s_state_n = n, s_state_ok = 1, s_state_in = 0;
}
static void dol_state(const uint8_t *mesh)
{
    state_take();
    const uint32_t m = SIM_A(mesh);
    s_model_w[0] = be32_at(m + 0xCu), s_model_w[1] = be32_at(m), s_model_w[2] = be32_at(m + 0x40u);
    s_mat_key = 0;
}
static SIM_INST uint32_t s_pal_count;
static void dol_palette(const uint8_t *model)
{
    const uint32_t count = model[0x1E];
    s_pal_count = 0, s_pal_in = 0;
    if (s_pal_n < count) {
        uint32_t *g = (uint32_t *)realloc(s_pal, (size_t)count * 48u);
        if (!g)
            return;
        s_pal = g, s_pal_n = count;
    }
    const uint32_t a = be32_at(0x801A6D00u), table = be32_at(0x801A6DA4u);
    if (!guest_ok(a, 48) || !guest_ok(table, 4u * count))
        return;
    float ma[12];
    for (uint32_t k = 0; k < 12; k++) {
        const uint32_t v = be32_at(a + 4u * k);
        memcpy(&ma[k], &v, 4);
    }
    for (uint32_t i = 0; i < count; i++) {   /* (PSMTXConcat(mtxA, bone, out), row-major 3x4: lbl_8006DFFC's product) */
        const uint32_t b = be32_at(table + 4u * i);
        float mb[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}, o[12];
        if (guest_ok(b, 48))
            for (uint32_t k = 0; k < 12; k++) {
                const uint32_t v = be32_at(b + 4u * k);
                memcpy(&mb[k], &v, 4);
            }
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 4; c++)
                o[4 * r + c] = ma[4 * r] * mb[c] + ma[4 * r + 1] * mb[4 + c] + ma[4 * r + 2] * mb[8 + c] + (c == 3 ? ma[4 * r + 3] : 0.f);
        memcpy(s_pal + 12u * i, o, 48);
    }
    s_pal_count = count;
}
extern uint32_t sim_rule_mark_thing(uint32_t *thing);   /* sim_rules_picture.c */
static void dol_mesh(const uint8_t *model, const uint8_t *mesh, uint32_t layers)
{
    const int hooked = be32_at(0x801A6D90u) != 0;
    if (hooked)
        state_take(), s_mat_key = mesh_key(SIM_A(mesh));   /* (under a mesh hook: the state in force here; no material but the hook's) */
    if (!s_state_ok)
        return;   /* (no state written yet in this instance: a model's draw always follows its state) */
    view_take();
    gfx_given_drawn(SIM_A(model));   /* (render1-vk151: its file's watch; the model entry's rule tells it first, cached a frame) */
    const uint32_t attrs = be32_at(SIM_A(model) + 4u);
    const uint32_t flags = (attrs & 4u ? 1u : 0u) | (be32_at(0x801A6D94u) ? 2u : 0u) | (hooked ? 4u : 0u) | (attrs & 1u ? 8u : 0u);
    /* the records a row reads, before it in its frame: written once a frame, and again only when they changed */
    frame_versions();
    if (!s_state_in) {
        const uint32_t v = ++s_state_ver;
        const uint32_t at = rec_put(R_STATE, &v, 4, s_state, s_state_n * 4u);
        s_state_in = 1;
        if (s_state[STATE_WORDS] != 0)
            hk_put(at);
    }
    view_put();
    if ((flags & 1u) && !s_pal_in) {
        rec_put(R_PALETTE, &s_pal_count, 4, s_pal, s_pal_count * 48u), s_pal_in = 1;
    }
    uint32_t rw[(ROW_BYTES - 4) / 4];
    uint8_t *r = (uint8_t *)rw;
    const uint32_t ma = be32_at(0x801A6D00u);
    uint32_t thing = 0;
    const uint32_t mark = sim_rule_mark_thing(&thing);
    const uint64_t key = mesh_key(SIM_A(mesh));
    uint32_t at = 0;
    memcpy(r + at, &key, 8), at += 8;
    memcpy(r + at, &s_mat_key, 8), at += 8;
    const uint32_t w8[8] = {mark, thing, flags, layers, s_model_w[0], s_model_w[1], s_model_w[2], (s_state_ver & 0xFFFFu) | s_view_ver << 16};
    memcpy(r + at, w8, 32), at += 32;
    memcpy(r + at, mesh + 4, 16), at += 16;
    memcpy(r + at, sim_geom_xf, 48), at += 48;
    memcpy(r + at, sim_geom_xf + 0x400, 36), at += 36;
    if (guest_ok(ma, 48))
        words_be(rw + at / 4u, ma, 12);
    else
        memset(r + at, 0, 48);
    at += 48;
    const uint32_t no = row_no(key, s_mat_key, thing);
    memcpy(r + at, &no, 4), at += 4;
    const uint32_t put = rec_put(R_ROW, r, at, 0, 0);   /* (counted there: render1-vk96, a second count here made the line twice the rows) */
    {   /* (shopfix-1) the game's own layer records at this draw: a mesh with layers whose every texture object is 0 (the DOL layers loop
         * skips each such layer, so the mesh draws with the no-texture stage, as the renderer's records say: THE HELD CHECK's "every
         * layer's texture object 0") */
        const uint32_t nl = mesh[0x12] < 3 ? mesh[0x12] : 3u, mdl = SIM_A(model);
        uint32_t named = 0, objs = 0;
        for (uint32_t l = 0; l < nl; l++) {
            const uint32_t index = (uint32_t)mesh[0x16 + 2u * l] << 8 | mesh[0x17 + 2u * l];
            if (index == 0xFFFFu)
                break;
            named++;
            objs += be32_at(mdl + 0x40u + 0x20u * index + 8u) != 0;
        }
        if (named && !(be32_at(SIM_A(mesh)) & 0x80u))
            gfx_rows_notex[objs == 0 ? 0 : 1]++;
    }
    if (s_state[STATE_WORDS] != 0) {   /* (a row under a hooked STATE: its sampler page, once a material and version in the run) */
        const uint64_t mk = s_mat_key ? s_mat_key : key;
        if (mk != s_hk_mat || s_state_ver != s_hk_ver)
            s_hk_mat = mk, s_hk_ver = s_state_ver, hk_put(put);
    }
}
static void dol_record(uint32_t what, const void *model, const void *mesh, uint32_t arg)
{
    if (!rows_here())
        return;
    if (what == 1u)
        dol_state((const uint8_t *)mesh);
    else if (what == 2u)
        s_mat_key = mesh_key(SIM_A(mesh));
    else if (what == 3u) {
        if (gfx_vertex_tap_on()) {   /* (render1-vk92: what reads the drawing hears the row: gfx_dev.c gfx_vertex_tap_row) */
            float m0[12];
            memcpy(m0, sim_geom_xf, 48);
            gfx_vertex_tap_row((const uint8_t *)model, (const uint8_t *)mesh, m0, s_pal, s_pal_count);
        }
        dol_mesh((const uint8_t *)model, (const uint8_t *)mesh, arg);
    }
    else if (what == 4u)
        dol_palette((const uint8_t *)model);
}
extern void (*sim_fzr_dol)(uint32_t what, const void *model, const void *mesh, uint32_t arg);   /* sim_rules_geom.c */
/* ==== (world-s2) THE HELD COURSE's records (gfx_fzr_world.c; Aurora lib/fzr/world.cpp): the run's writer lends them ====
 * whether rows are written here (the rows' path on, the race drawn, not the rollback worker) */
int gfx_fzr_rows_here(void) { return sim_fzr_dol != 0 && rows_here(); }
uint64_t gfx_fzr_mesh_key(uint32_t guest) { return mesh_key(guest); }
/* a STATE template: the state in force now (the game's setters have just run) written as a STATE record with its version, named in
 * the run's tail when hooked; the next row writes the state in force again (s_state_in 0) */
uint32_t gfx_fzr_state_template(uint32_t *hooked)
{
    frame_versions();
    state_take();
    const uint32_t v = ++s_state_ver;
    const uint32_t at = rec_put(R_STATE, &v, 4, s_state, s_state_n * 4u);
    *hooked = s_state[STATE_WORDS] != 0;
    if (*hooked)
        hk_put(at);
    s_state_in = 0;
    return at == UINT32_MAX ? 0u : v;
}
/* the VIEW in force now, written when it changed; its version */
uint32_t gfx_fzr_view_now(void)
{
    frame_versions();
    view_take();
    view_put();
    return s_view_ver;
}
/* (world-s3) the viewport in force now (the VIEW's words 7..10: left, top, width, height in logical EFB units) */
void gfx_fzr_view_rect(float out[4])
{
    view_take();
    memcpy(out, s_view + 7, 16);
}
/* a world record (kinds 11..14): always the large form (u16 0, then its u32 size), `tail` names it in the run's tail */
int gfx_fzr_world_rec(uint8_t kind, const void *a, uint32_t na, int tail)
{
    const uint32_t n = 8u + na;
    uint8_t *p = run_take(n);
    if (!p)
        return 0;
    p[0] = kind, p[1] = 0, p[2] = p[3] = 0;
    memcpy(p + 4, &n, 4);
    if (na)
        memcpy(p + 8, a, na);
    if (tail)
        hk_put((uint32_t)(p - s_run));
    gfx_rows_counts[7]++;
    return 1;
}
/* gfx_aurora.c, when Aurora starts: the hooks set while the module is on (else the rows tell nothing) */
void gfx_fzr_geom_start(void)
{
    const int on = (gfx_fzr_parts() >> GEOM_PART) & 1u;
    sim_fzr_geom_files = on ? files : 0;
    sim_fzr_geom_copy = on ? gfx_given_file_copy : 0;   /* (render1-vk133) */
    sim_fzr_geom_copy_free = on ? gfx_given_copy_free : 0;
    sim_fzr_geom_race_gone = on ? gfx_given_gone : 0;
    { extern void (*sim_fzr_geom_file_gone)(uint64_t bias, uint32_t gma); sim_fzr_geom_file_gone = on ? gfx_given_file_gone : 0; }
    { extern void (*sim_fzr_geom_range_gone)(uint64_t bias, uint32_t lo, uint32_t hi); sim_fzr_geom_range_gone = on ? gfx_given_range_gone : 0; }
    { extern void (*sim_fzr_geom_drawn)(uint32_t model); sim_fzr_geom_drawn = on ? gfx_given_drawn : 0; }   /* (render1-vk151) */
    if (on) {   /* (the files set up before now: their copies made here) */
        extern void sim_geom_copy_untold(void);
        sim_geom_copy_untold();
    }
    sim_fzr_dol = gfx_fzr_packets_on() && ((gfx_fzr_parts() >> MESHES_PART) & 1u) ? dol_record : 0;   /* (render1-vk84: the rows) */
}
