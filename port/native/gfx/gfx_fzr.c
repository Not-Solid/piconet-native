/* fzr's scene packets from the host (Aurora lib/fzr/fzr.hpp; gfx.h "fzr"): a part's ops and their bytes put in the stream at
 * the place the game's own drawing of the part is, in the layer being drawn (GX_AURORA_FZR, GXAurora.h). Each part's host
 * side is a file of its own beside this one (fzr_NAME.c: what the game decided at its draw sites, read by rule rows, put
 * here); nothing in this file knows a part's ops.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "gfx.h"
#include "gfx_internal.h"
#include "portable_devices.h"
#include "sim_inst.h"
#include "sim_arena.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>

#ifndef AURORA_FEATURE_FZR
#define AURORA_FEATURE_FZR 67108864u   /* aurora_present.h (native-render) */
#endif

/* Aurora's parts on (aurora_present_fzr_parts, looked up by name: an older Aurora has none), 0 for the original game */
uint32_t gfx_aurora_fzr_parts(void);   /* gfx_aurora.c */
static uint32_t s_parts;
static int s_parts_known;

uint32_t gfx_fzr_parts(void)
{
    /* (asked once; a view's runner may ask at the same time: the same value either way) */
    if (!__atomic_load_n(&s_parts_known, __ATOMIC_ACQUIRE)) {
        /* (nogxN; nogxC2 B5) the renderer draws by fzr alone: the original game takes the same parts as every other mode
         * (gfx_aurora.c) */
        const uint32_t p = gfx_aurora_on() && (gfx_aurora_features() & AURORA_FEATURE_FZR) ? gfx_aurora_fzr_parts() : 0u;
        __atomic_store_n(&s_parts, p, __ATOMIC_RELAXED);
        __atomic_store_n(&s_parts_known, 1, __ATOMIC_RELEASE);
    }
    return __atomic_load_n(&s_parts, __ATOMIC_RELAXED);
}

void gfx_fzr_put(unsigned part, unsigned op, const void *data, uint32_t size)
{
    if (part >= 16u || !((gfx_fzr_parts() >> part) & 1u))
        return;
    const uint8_t c[9] = {0x50, 0x00, 0x79, (uint8_t)(part & 0xFFu), (uint8_t)(op & 0xFFu), (uint8_t)(size >> 24),
                          (uint8_t)(size >> 16), (uint8_t)(size >> 8), (uint8_t)size};
    gfx_fzr_host(c, sizeof c, data, size);
}
static int pk_put(const void *head, uint32_t nh, const void *body, uint32_t nb);
/* (render1-vk133) a part's op whose bytes are a head and a body apart (the body read where it is: the texels in the race's memory, the
 * given copy): one packet, nothing copied but into the queue */
int gfx_fzr_put_pair(unsigned part, unsigned op, const void *head, uint32_t nh, const void *body, uint32_t nb)
{
    if (part >= 16u || nh > 48u || !((gfx_fzr_parts() >> part) & 1u) || !gfx_fzr_packets_on() || sim_on_worker)
        return 0;
    const uint32_t size = nh + nb;
    uint8_t h[4 + 9 + 48] = {GFX_FZR_PK_HOST, 0, 0, 0, 0x50, 0x00, 0x79, (uint8_t)part, (uint8_t)op, (uint8_t)(size >> 24),
                             (uint8_t)(size >> 16), (uint8_t)(size >> 8), (uint8_t)size};
    if (nh)
        memcpy(h + 13, head, nh);
    if (!pk_put(h, 13u + nh, body, nb))
        return 0;
    gfx_pk_host[0]++;
    return 1;
}


/* ---- (render1 step 2) THE PACKETS' TRANSPORT (Aurora lib/fzr/packet.hpp; agent_docs/render1/step2.md) ----
 * A packet is the host's own data for one draw or one frame / view mark, written on the game thread by a read-only rule row
 * at the game's own function. Its bytes NEVER go into the game's FIFO (a frame's FIFO is 786,432 bytes and the packets of a
 * course frame are about as many again: a FIFO lap loses the draw-done): they wait here, in the race's own queue (SIM_INST:
 * every race instance has its own, as it has its own FIFO), and only a 7-byte MARK goes into the FIFO (0x50 0x007B, u32 the
 * packet's number). The GPU side (gfx_dev.c gpu_read) reads the mark in the game's order and puts the packet in its place:
 * the shown race's as an ENTRY OF ITS OWN KIND in the typed frame list (tlist kPacket), a layer race's into its layer's
 * bytes, a background race's nowhere (as its stream). The wire form (the entry's bytes, a traced run's and a layer's):
 *   0x50 0x00 0x7C, u32 size (big-endian), then `size` bytes: the packet (u8 kind, u8 flags, u16 bytes of its head, ...)
 * A mark whose packet is not first in the queue (a lap cut the marks before it) drops the older ones, counted (`lost`).
 * On whenever Aurora is (its fzr feature: every mode, the original game too); a sim worker's writes are dropped, its packets too. */
/* (render1-s10j, step 10 (a)(ii)) THE QUEUE's FRAME BUFFERS: the packets are put into buffers of the library's pool (gfx_dev.c
 * gfx_tl_buffer), one buffer a frame (closed at the frame's end mark, gfx_fzr_frame_mark; a frame larger than its buffer goes on in a new one, twice
 * as large: never dropped, never held), and NEVER MOVED: the typed frame list carries a packet as a reference into its buffer
 * (tlist kPacketAt: the pointer and the size), so Aurora's drain reads the packet where the game thread put it, with no copy at
 * the mark. A buffer read to its end and closed is given back: by the drain, after the last reference into it (tlist kPacketGive,
 * gfx_dev.c gfx_tl_give_later, written at the next piece's hand-off), or here when nothing of it was handed (a layer's or a
 * background race's packets, the lost ones). */
#define PK_BUFS 16u
struct pk_buf { uint8_t *b; uint32_t n, cap, head; uint8_t closed, refd; };
static SIM_INST struct { struct pk_buf c[PK_BUFS]; uint32_t first, count, seq, last; struct pk_buf *taken; uint8_t *run; } s_pk;
unsigned long long gfx_pk_bufs[4];   /* (s10j) buffers opened, given back by the drain, given back here, the most in use at once */
/* (render1-vk111, THE RUN COPIED ONCE) the models' run is not copied into the queue: gfx_fzr_geom.c builds it in a buffer of the
 * library's pool of its own, behind room for its wire head (GFX_RUN_HEAD), and the queue holds an entry that points there
 * (PK_INDIRECT: u64 the buffer, u32 its wire bytes, u32 0). Taken, s_pk.run is that buffer: the drain's to give back once the
 * typed list references it (gfx_fzr_packet_ref: tlist kPacketGive after the reference), else freed here at the next put or take
 * (a layer race's run is copied into its layer's bytes; a background race's goes nowhere); a run entry dropped or lost is freed
 * where the take passes it. [0] runs put in place, [1] given to the drain, [2] freed here */
#define PK_INDIRECT 0x40000000u
unsigned long long gfx_pk_runs[3];
static void pk_run_release(void)
{
    if (s_pk.run)
        gfx_tl_buffer_free(s_pk.run), s_pk.run = NULL, gfx_pk_runs[2]++;
}
static void pk_release_front(void)
{
    while (s_pk.count) {
        struct pk_buf *c = &s_pk.c[s_pk.first];
        if (!c->closed || c->head + 8u <= c->n)
            return;
        if (c->refd)
            gfx_tl_give_later(c->b), gfx_pk_bufs[1]++;
        else
            gfx_tl_buffer_free(c->b), gfx_pk_bufs[2]++;
        if (s_pk.taken == c)
            s_pk.taken = NULL;
        memset(c, 0, sizeof *c);
        s_pk.first = (s_pk.first + 1u) % PK_BUFS, s_pk.count--;
    }
}
/* gfx_dev.c, right after a take whose packet it hands to the drain as a reference: its buffer is the drain's to give back */
void gfx_fzr_packet_ref(void)
{
    if (s_pk.taken)
        s_pk.taken->refd = 1;
    if (s_pk.run)
        gfx_tl_give_later(s_pk.run), s_pk.run = NULL, gfx_pk_runs[1]++;
}
/* (render1-b5m3) after a loss: dropping up to the first packet after the next frame mark (below, the take); after_mark: the next
 * packet put is that first one (render1-vk111: its queue word's top bit, PK_AFTER_MARK) */
static SIM_INST struct { uint8_t dropping, after_mark; } s_pkl;
#define PK_AFTER_MARK 0x80000000u
static SIM_INST uint32_t s_pk_losses;   /* (render1-vk40) drops begun: gfx_fzr_packet_losses */
uint32_t gfx_fzr_packet_losses(void) { return s_pk_losses; }
static int s_pk_on = -1;
static SIM_INST uint32_t s_pk_frame_marks;   /* (render1 step 5) the frame marks of this race (gfx_fzr_frame_mark) */
uint32_t gfx_pk_frame_marks(void) { return s_pk_frame_marks; }
unsigned long long gfx_pk_counts[8];   /* packets put, bytes put, taken, lost (a mark never read), stale marks, marks dropped (no packet on),
                                       * (render1-b5m3) dropped after a loss up to the next frame mark, losses (events) */
int gfx_fzr_packets_on(void)
{
    if (__builtin_expect(s_pk_on >= 0, 1))
        return s_pk_on;
    s_pk_on = gfx_aurora_on() && (gfx_aurora_features() & AURORA_FEATURE_FZR) != 0;
    return s_pk_on;
}
static void pk_be32(uint8_t *p, uint32_t w) { p[0] = (uint8_t)(w >> 24), p[1] = (uint8_t)(w >> 16), p[2] = (uint8_t)(w >> 8), p[3] = (uint8_t)w; }
static int pk_put(const void *head, uint32_t nh, const void *body, uint32_t nb);
/* (render1-s10h) THE MARKS' ORDER GUARD: a put entered while another put writes its mark (its mark would reach the FIFO ahead of
 * the outer one: read as a loss and a stale mark), and a mark written out of its race's seq order. Both 0 by construction; any
 * other count prints the loud line (health.py BAD_WORDS) once, at the first, and stays on the packets' line */
static SIM_INST uint8_t s_pk_in_mark;
static SIM_INST uint32_t s_pk_mark_next;   /* (the seq the race's next mark should carry) */
unsigned long long gfx_pk_mark_order[2];   /* puts inside a mark's write; marks written out of order */
static void pk_mark_order_bad(unsigned what, uint32_t seq)
{
    if (!gfx_pk_mark_order[what]++)
        fprintf(stderr, "gfx: PACKET MARKS OUT OF ORDER: %s (mark %u; render1-s10h's guard: the reader will read a loss)\n",
                what ? "a mark written out of its seq order" : "a packet put inside another packet's mark write", seq);
}
void gfx_fzr_packet(const void *head, uint32_t nh, const void *body, uint32_t nb)
{
    if (!gfx_fzr_packets_on() || sim_on_worker)
        return;
    pk_put(head, nh, body, nb);
}
/* the packet into the queue and its mark into the FIFO: 1 put, 0 not (no room: counted, the race's packets drop to its next
 * frame mark) */
/* (render1-vk105, STAGE 2 rule 8) WHAT CLOSES A RUN: the packet put while a run is open, by its kind (a host command by its
 * sub-command, a part's packet by its part and op): counted, the end's line (gfx_imm_line) says them a frame */
extern int gfx_fzr_rows_open(void);   /* gfx_fzr_geom.c */
uint32_t gfx_run_closers[48][2];      /* (key, count): key = the packet's kind << 24 | (host: sub-command << 8 | part << 4 | op) */
static void run_closer(const uint8_t *h, uint32_t nh)
{
    uint32_t key = nh ? (uint32_t)h[0] << 24 : 0xFF000000u;
    if (nh >= 7u && h[0] == GFX_FZR_PK_HOST)
        key |= (uint32_t)h[5] << 16 | (uint32_t)h[6] << 8 | (nh >= 9u && h[6] == 0x79u ? (uint32_t)(h[7] & 15u) << 4 | (h[8] & 15u) : 0u);
    for (uint32_t i = 0; i < 48; i++)
        if (gfx_run_closers[i][0] == key || gfx_run_closers[i][1] == 0) {
            gfx_run_closers[i][0] = key, gfx_run_closers[i][1]++;
            return;
        }
}
/* (render1-vk111) THE FRAME'S MARKS, with no packet (the FRAME / FRAME_END / VIEW packets had no reader: gone): at the draw
 * half's start (GFX_FRAME_START), the overlay hook's (GFX_FRAME_END, the game's own drawing over) and a view's set-up
 * (GFX_FRAME_VIEW) the open run goes first, as the packet closed it (counted as its closer, by the old kind 1 / 2 / 3); at the
 * frame's two the rows' versions start again (gfx_pk_frame_marks) and the next packet put ends a drop after a loss; at its end
 * the frame's buffer is closed (s10j: the next frame's packets go in a new one) */
void gfx_fzr_frame_mark(int what)
{
    if (!gfx_fzr_packets_on() || sim_on_worker)
        return;
    if (gfx_fzr_rows_open()) {
        const uint8_t h[1] = {(uint8_t)what};
        run_closer(h, 1), gfx_fzr_rows_flush();
    }
    if (what == GFX_FRAME_VIEW)
        return;
    if (what == GFX_FRAME_START)
        gfx_given_frame();   /* (render1-vk133: this race's texture objects asked, in its own stream: gfx_fzr_given.c) */
    const int end = what == GFX_FRAME_END;
    s_pk_frame_marks++, s_pkl.after_mark = 1;
    struct pk_buf *c = s_pk.count ? &s_pk.c[(s_pk.first + s_pk.count - 1u) % PK_BUFS] : NULL;
    if (end && c && !c->closed && c->n)
        c->closed = 1, s_pk.last = c->n;
}
/* (render1-vk105, rule 8 finished) a packet that does NOT close the run: not a pass boundary, and nothing the rows before it must be
 * drawn ahead of: a copy's host name (GX_AURORA_COPY_DEST_HOST 0x78: read by the copy that follows it, which closes the run), a
 * model file set up (the geometry part's LOAD: no row before it reads it). It goes into the queue ahead of the open run. A file
 * FREED still closes it (the rows before it read the file); so do the frame, copy, post and keep marks, and THE SCENE LOAD (0x7A,
 * render1-vk115): its pass reads the world drawn so far (the picture, its depth, the target in force), so the world's run is put
 * before it; let ahead of the run (83bf434), it read an empty frame, built nothing and measured 0 */
unsigned long long gfx_run_passed;   /* (the packets put while a run was open that left it open) */
static int closes_run(const uint8_t *h, uint32_t nh)
{
    if (nh < 7u || h[0] != GFX_FZR_PK_HOST || h[5] != 0)
        return 1;
    if (h[6] == 0x78u)
        return 0;
    /* (render1-vk133) nor the texels and objects given (ops 3 and 5: the renderer's own copies, kept by id and object for the rows
     * that name them; no row before them reads them) */
    return !(h[6] == 0x79u && nh >= 9u && h[7] == GFX_FZR_GEOM && (h[8] == 1u || h[8] == 3u || h[8] == 5u));
}
static int pk_put_entry(const void *head, uint32_t nh, const void *body, uint32_t nb, uint8_t *run, uint32_t run_wire);
static int pk_put(const void *head, uint32_t nh, const void *body, uint32_t nb) { return pk_put_entry(head, nh, body, nb, NULL, 0); }
/* (render1-vk111) the models' run in place (gfx_fzr_geom.c gfx_fzr_rows_flush): `buf` from gfx_tl_buffer, the run's n bytes at
 * buf + GFX_RUN_HEAD; its wire head (the 0x007C mark's 7 bytes, the HOST packet's 4, GX_AURORA_FZR's 9: part Meshes, op RUN)
 * written here. 1: the queue owns buf; 0: not put (the part off, no Aurora's packets, no room), buf still the caller's */
int gfx_fzr_put_run(uint8_t *buf, uint32_t n)
{
    if (!((gfx_fzr_parts() >> 10) & 1u) || !gfx_fzr_packets_on() || sim_on_worker)
        return 0;
    buf[0] = 0x50, buf[1] = 0x00, buf[2] = 0x7C, pk_be32(buf + 3, 4u + 9u + n);
    buf[7] = GFX_FZR_PK_HOST, buf[8] = buf[9] = buf[10] = 0;
    buf[11] = 0x50, buf[12] = 0x00, buf[13] = 0x79, buf[14] = 10u, buf[15] = 1u, pk_be32(buf + 16, n);
    if (!pk_put_entry(NULL, 0, NULL, 0, buf, GFX_RUN_HEAD + n))
        return 0;
    gfx_pk_host[0]++, gfx_pk_runs[0]++;
    return 1;
}
/* (render1-vk133) a part's op in a buffer of the library's pool, in place (as the run: gfx_fzr_put_run): `buf` holds GFX_RUN_HEAD
 * bytes of room, then the op's n bytes. 1: the queue owns buf; 0: not put, buf still the caller's */
int gfx_fzr_put_ref(unsigned part, unsigned op, uint8_t *buf, uint32_t n)
{
    if (part >= 16u || !((gfx_fzr_parts() >> part) & 1u) || !gfx_fzr_packets_on() || sim_on_worker)
        return 0;
    buf[0] = 0x50, buf[1] = 0x00, buf[2] = 0x7C, pk_be32(buf + 3, 4u + 9u + n);
    buf[7] = GFX_FZR_PK_HOST, buf[8] = buf[9] = buf[10] = 0;
    buf[11] = 0x50, buf[12] = 0x00, buf[13] = 0x79, buf[14] = (uint8_t)part, buf[15] = (uint8_t)op, pk_be32(buf + 16, n);
    if (!pk_put_entry(NULL, 0, NULL, 0, buf, GFX_RUN_HEAD + n))
        return 0;
    gfx_pk_host[0]++, gfx_pk_runs[0]++;
    return 1;
}
static int pk_put_entry(const void *head, uint32_t nh, const void *body, uint32_t nb, uint8_t *run, uint32_t run_wire)
{
    pk_run_release();
    if (gfx_fzr_rows_open()) {
        const uint8_t *kh = head ? (const uint8_t *)head : run ? run + 7 : NULL;   /* (render1-vk133: a part's op in place: its head) */
        const uint32_t kn = head ? nh : run ? 9u + 4u : 0u;
        if (closes_run(kh, kn))
            run_closer(kh, kn), gfx_fzr_rows_flush();   /* (render1-vk84: the run before it, in the game's order) */
        else
            gfx_run_passed++;
    }
    const uint32_t wire = run ? run_wire : 7u + nh + nb, need = 8u + (run ? 16u : wire);
    pk_release_front();
    struct pk_buf *c = s_pk.count ? &s_pk.c[(s_pk.first + s_pk.count - 1u) % PK_BUFS] : NULL;
    if (c && !c->closed && !c->refd && c->head == c->n)
        c->head = c->n = 0;   /* (all taken, nothing of it handed over: from the start again) */
    if (!c || c->closed || c->n + need > c->cap) {
        uint32_t cap = c && !c->closed ? c->cap * 2u : s_pk.last + s_pk.last / 4u;   /* (a frame past its buffer: twice as large) */
        if (cap < 256u * 1024u)
            cap = 256u * 1024u;
        while (cap < need)
            cap *= 2u;
        uint32_t got = 0;
        uint8_t *q = s_pk.count < PK_BUFS ? gfx_tl_buffer(cap, &got) : NULL;
        if (!q) {   /* (no mark either: the packet is simply not there; render1-b5m3: the race's packets up to its next frame mark go
                     * with it, as after a loss read at a mark) */
            gfx_pk_drop_sites[2]++, s_pkl.dropping = 1, s_pk_losses++;
            gfx_given_stream_broke();   /* (render1-vk138: what this stream gave may not arrive: a new epoch) */
            return 0;
        }
        if (c)
            c->closed = 1;
        c = &s_pk.c[(s_pk.first + s_pk.count) % PK_BUFS], s_pk.count++;
        memset(c, 0, sizeof *c);
        c->b = q, c->cap = got;
        gfx_pk_bufs[0]++;
        if (s_pk.count > gfx_pk_bufs[3])
            gfx_pk_bufs[3] = s_pk.count;
    }
    uint8_t *p = c->b + c->n;
    const uint32_t seq = s_pk.seq++;
    const uint32_t word = (run ? 16u | PK_INDIRECT : wire) | (s_pkl.after_mark ? PK_AFTER_MARK : 0u);
    s_pkl.after_mark = 0;
    memcpy(p, &seq, 4), memcpy(p + 4, &word, 4);
    if (run) {
        const uint64_t a = (uint64_t)(uintptr_t)run;
        const uint32_t zero = 0;
        memcpy(p + 8, &a, 8), memcpy(p + 16, &run_wire, 4), memcpy(p + 20, &zero, 4);
    } else {
        p[8] = 0x50, p[9] = 0x00, p[10] = 0x7C, pk_be32(p + 11, nh + nb);
        if (nh)
            memcpy(p + 15, head, nh);
        if (nb)
            memcpy(p + 15 + nh, body, nb);
    }
    c->n += need;
    gfx_pk_counts[0]++, gfx_pk_counts[1] += wire;
    if (s_pk_in_mark)
        pk_mark_order_bad(0, seq);
    s_pk_in_mark++;
    gfx_dev_packet_at(seq);   /* (render1-vk46: the mark is an event at its place in the stream, no FIFO bytes: gfx_dev.c) */
    s_pk_in_mark--;
    if (seq != s_pk_mark_next)
        pk_mark_order_bad(1, seq);
    s_pk_mark_next = seq + 1u;
    return 1;
}
/* (render1-s10e, step 10 (a)(i)) A HOST COMMAND RIDES THE QUEUE. Each GX_AURORA_* command our gfx code writes for Aurora (the
 * ones the reader passes on today: GX_AURORA_FZR's part bytes, SCENE_LOAD, POST, MOTION_STILL, COVER, KEEP, SET_DRAWS_BLOCKING,
 * COPY_DEST_HOST, DESTROY_COPY_TEX) is put as a packet of the core's kind HOST (4: u8 4, three 0, the command's bytes, its
 * following bytes) with its mark: at the mark's place the packet goes to Aurora (tlist kPacket, a layer's bytes, a traced file).
 * (render1-vk46: the FIFO copy that rode behind the mark while the reader parsed it is gone with the parse; gfx_pk_host[1..3]
 * stay 0.) The vertex copy's boundary first (gfx_vcap_boundary): a copy whose draw is complete is queued in front.
 * The dead ones (tags, idents, the host scope, host textures) no longer go anywhere: nobody read them. */
unsigned long long gfx_pk_host[4];   /* [0] host packets put ([1..3], the FIFO copies' counts, stay 0 since render1-vk46) */
void gfx_fzr_host(const uint8_t *cmd, uint32_t len, const void *follow, uint32_t nf)
{
    if (len <= 16u && gfx_fzr_packets_on() && !sim_on_worker) {
        uint8_t h[4 + 16] = {GFX_FZR_PK_HOST, 0, 0, 0};
        memcpy(h + 4, cmd, len);
        if (pk_put(h, 4u + len, follow, nf))
            gfx_pk_host[0]++;
    }
    /* (render1-vk46: the FIFO copy behind the mark is gone: the reader that read it is) */
}
/* (render1-b5m3, P1b) A LOSS NEVER LEAVES A STALE SHADOW. Every packet kind that is sent on change (IMM's blocks, STATE, VALUES,
 * LIGHTS) sends everything again after each frame mark, so each frame's list stands alone. A loss is seen only at a later
 * mark (the packets queued between the loss and that mark are deltas against what never arrived), so after any loss every packet
 * of this race up to its next frame mark is dropped too (counted): the rest of that frame is not drawn (dropping a frame's
 * part is legal), and the whole send after it makes every reader's shadow whole again. The immediate draws' records of the
 * dropped part go with them (an IMM_VTX is the packet after its IMM's: a lost IMM drops its IMM_VTX), so no draw reaches the renderer
 * without its IMM. The drop sites themselves (gfx_dev.c): the game's FIFO lapped (its unread bytes written over: their marks never
 * read), a GXInit with bytes unread, no room in the queue (the packet and its mark never put).
 * (GFX_PK_DROP, the test word that forced such losses, went in render1-a3s9: its proof stands in render1-b5m3's records.) */
unsigned long long gfx_pk_drop_sites[4];   /* FIFO bursts written over unread bytes, GXInits with bytes unread, no room, [3] unused (the test word's forced marks) */
/* gfx_dev.c, at each drop site */
void gfx_fzr_packet_drop_site(unsigned site) { if (site < 4u) gfx_pk_drop_sites[site]++; }
/* gfx_dev.c, at a mark read: the packet's wire bytes (valid until the next put or take, or, handed as a reference
 * (gfx_fzr_packet_ref), until the drain gives its buffer back), or NULL */
const uint8_t *gfx_fzr_packet_take(uint32_t seq, uint32_t *size)
{
    int lost = 0;
    s_pk.taken = NULL;
    pk_run_release();
    for (;;) {
        pk_release_front();   /* (s10j: a closed buffer read to its end goes back; the reading goes on in the next) */
        if (!s_pk.count)
            break;
        struct pk_buf *c = &s_pk.c[s_pk.first];
        if (c->head + 8u > c->n)
            break;   /* (the open buffer read to its end: no packet waits) */
        uint32_t s, z;
        memcpy(&s, c->b + c->head, 4), memcpy(&z, c->b + c->head + 4, 4);
        if ((int32_t)(s - seq) > 0) {
            gfx_pk_counts[4]++;   /* (a mark older than the queue's first: read twice, or its packet already dropped) */
            return NULL;
        }
        const uint8_t *w = c->b + c->head + 8u;
        const int after_mark = (z & PK_AFTER_MARK) != 0, indirect = (z & PK_INDIRECT) != 0;
        z &= ~(PK_AFTER_MARK | PK_INDIRECT);
        c->head += 8u + z;
        uint8_t *run = NULL;
        uint32_t run_wire = 0;
        if (indirect) {   /* (a run in its own buffer: the entry points there) */
            uint64_t a;
            memcpy(&a, w, 8), memcpy(&run_wire, w + 8, 4);
            run = (uint8_t *)(uintptr_t)a;
        }
        if (s == seq) {
            if (lost)
                gfx_pk_counts[7]++, s_pkl.dropping = 1, s_pk_losses++, gfx_given_stream_broke();
            if (s_pkl.dropping) {
                if (!after_mark) {   /* (after a loss: dropped up to the first packet after the next frame mark, which is read) */
                    gfx_pk_counts[6]++;
                    if (run)
                        gfx_tl_buffer_free(run), gfx_pk_runs[2]++;
                    return NULL;
                }
                s_pkl.dropping = 0;
            }
            gfx_pk_counts[2]++;
            if (run) {
                *size = run_wire;
                s_pk.run = run;
                return run;
            }
            *size = z;
            s_pk.taken = c;
            return w;
        }
        if (run)
            gfx_tl_buffer_free(run), gfx_pk_runs[2]++;
        gfx_pk_counts[3]++, lost = 1;
    }
    gfx_pk_counts[4]++;
    return NULL;
}

/* (mem-1) A RACE FREED (app_races_free_state: its state loaded, on the thread that frees its host buffers): its queue's buffers and
 * the runs its entries not taken point to are nobody's now, as the race takes no more. Given back here at once when nothing of them
 * reached the drain; a buffer the drain holds references into (refd: the race was shown) waits for Aurora to decode past them
 * (gfx_fzr_race_buffers_retire, on the game thread at the race's arena's retirement). Before mem-1 they stayed for the process: two
 * buffers of about 8 MiB a race on Windows, found by census of the committed memory (handbook/gfx.md "A freed race's packet queue") */
static int s_dead_lock;
static uint8_t **s_dead;   /* (refd buffers of races freed, for the next retirement; NULL-ended) */
static unsigned s_dead_n, s_dead_cap;
static void dead_lock(void) { while (__atomic_exchange_n(&s_dead_lock, 1, __ATOMIC_ACQUIRE)) {} }
static void dead_unlock(void) { __atomic_store_n(&s_dead_lock, 0, __ATOMIC_RELEASE); }
static void dead_free(void *arg)
{
    for (uint8_t **b = (uint8_t **)arg; *b; b++)
        gfx_tl_buffer_free(*b), gfx_pk_bufs[2]++;
    free(arg);
}
void gfx_fzr_race_free(void)
{
    unsigned now = 0, held = 0, runs = 0;
    uint64_t bytes = 0;
    if (s_pk.run)
        runs++;
    pk_run_release();
    for (uint32_t k = 0; k < s_pk.count; k++) {
        struct pk_buf *c = &s_pk.c[(s_pk.first + k) % PK_BUFS];
        for (uint32_t at = c->head; at + 8u <= c->n;) {   /* (the entries not taken: a run they point to was never handed) */
            uint32_t z;
            memcpy(&z, c->b + at + 4, 4);
            if (z & PK_INDIRECT) {
                uint64_t a;
                memcpy(&a, c->b + at + 8, 8);
                gfx_tl_buffer_free((uint8_t *)(uintptr_t)a), gfx_pk_runs[2]++, runs++;
            }
            at += 8u + (z & ~(PK_AFTER_MARK | PK_INDIRECT));
        }
        bytes += c->cap;
        if (!c->refd) {
            gfx_tl_buffer_free(c->b), gfx_pk_bufs[2]++, now++;
            continue;
        }
        dead_lock();
        if (s_dead_n + 2u > s_dead_cap) {
            const unsigned cap = s_dead_cap ? s_dead_cap * 2u : 16u;
            uint8_t **q = (uint8_t **)realloc(s_dead, cap * sizeof *q);
            if (q)
                s_dead = q, s_dead_cap = cap;
        }
        if (s_dead_n + 2u <= s_dead_cap)
            s_dead[s_dead_n++] = c->b, s_dead[s_dead_n] = NULL, held++;
        else
            fprintf(stderr, "gfx: FAILURE: no room to keep a freed race's packet buffer for its retirement: kept for the run\n");
        dead_unlock();
    }
    gfx_geom_race_free();
    memset(&s_pk, 0, sizeof s_pk);
    if (now + held + runs)
        fprintf(stderr, "gfx: a freed race's packet queue: %u buffers (%.1f MiB) given back, %u once Aurora has decoded past them, "
                "%u runs not taken\n", now + held, bytes / 1048576.0, held, runs);
}
void gfx_fzr_race_buffers_retire(void)
{
    dead_lock();
    uint8_t **list = s_dead_n ? s_dead : NULL;
    if (list)
        s_dead = NULL, s_dead_n = s_dead_cap = 0;
    dead_unlock();
    if (list)
        gfx_retire(dead_free, list, "a freed race's packet buffers");
}

/* (check 3) the packets' own cost: ticks of the time stamp counter (read twice a packet: ~20 cycles), turned into ms by the
 * counter's rate against the clock over the run */
unsigned long long gfx_pk_cyc[2];
int gfx_pk_timed;   /* (render1-vk63, gfx.h: GFX_ROW_TSC=1 only) */
static unsigned long long s_tsc0;
static struct timespec s_ts0;
unsigned long long gfx_pk_tsc(void)
{
#if defined(__x86_64__) || defined(_M_X64)
    const unsigned long long t = __builtin_ia32_rdtsc();
#else
    const unsigned long long t = 0;
#endif
    if (__builtin_expect(!s_tsc0, 0))
        s_tsc0 = t, timespec_get(&s_ts0, TIME_UTC);
    return t;
}
void gfx_pk_clock_start(void) { (void)gfx_pk_tsc(); }
void gfx_pk_line(unsigned long long frames)
{
    if (!s_tsc0 || !frames)
        return;
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    const unsigned long long n = gfx_pk_tsc() - s_tsc0;
    const double s = (double)(t.tv_sec - s_ts0.tv_sec) + 1e-9 * (double)(t.tv_nsec - s_ts0.tv_nsec);
    const double hz = s > 0 ? (double)n / s : 0;
    if (hz <= 0)
        return;
    fprintf(stderr, "gfx: (render1-s10h) the marks' order: puts inside a mark's write %llu, marks written out of order %llu%s\n",
            gfx_pk_mark_order[0], gfx_pk_mark_order[1], gfx_pk_mark_order[0] || gfx_pk_mark_order[1] ? " (PACKET MARKS OUT OF ORDER)" : "");
    fprintf(stderr, "gfx: (render1-s10e, step 10 (a)(i)) THE HOST COMMANDS AS PACKETS: put %llu (render1-vk46: no FIFO copy)\n",
            gfx_pk_host[0]);
    { extern void gfx_imm_line(unsigned long long frames, double hz); gfx_imm_line(frames, hz); }   /* (render1 step 5, gfx_fzr_imm.c) */
    gfx_given_line();   /* (render1-vk133, gfx_fzr_given.c) */
    { extern void gfx_copy_line(void); gfx_copy_line(); }   /* (render1-vk27, gfx_fzr_copies.c) */
    {   /* (render1-vk84, gfx_fzr_geom.c) the models' records */
        extern unsigned long long gfx_rows_counts[8], gfx_imm_state_counts[10];
        const double fr = (double)frames;
        fprintf(stderr, "gfx: (render1-vk84) the models' rows: %llu (%.1f a frame) in %llu runs (%.1f a frame, %.0f bytes a frame); records STATE %llu, "
                "VIEW %llu, PALETTE %llu; (render1-vk102) immediate rows opened %llu (%.1f a frame)\n", gfx_rows_counts[0],
                (double)gfx_rows_counts[0] / fr, gfx_rows_counts[1], (double)gfx_rows_counts[1] / fr,
                (double)gfx_rows_counts[5] / fr, gfx_rows_counts[2], gfx_rows_counts[3], gfx_rows_counts[4], gfx_rows_counts[6],
                (double)gfx_rows_counts[6] / fr);
        extern unsigned long long gfx_rows_notex[2];
        fprintf(stderr, "gfx: (shopfix-1) the models' rows of meshes with layers, by the game's own layer records at the draw: every "
                "texture object 0 (drawn with the no-texture stage, as the game's layers loop does) %llu, a texture object set %llu\n",
                gfx_rows_notex[0], gfx_rows_notex[1]);
        fprintf(stderr, "gfx: (render1-vk104, stage 2 rules 2 / 3 / 5; render1-vk105: by kind) the immediate rows' records a frame: states asked %.1f; "
                "SHAPE %.1f (%.0f bytes), PROGRAM %.1f (%.0f bytes), VALUES %.1f (%.0f bytes); %.0f bytes of the three; TEX %.1f (%.0f bytes); "
                "VIEW (all rows) %.1f\n", (double)gfx_imm_state_counts[0] / fr,
                (double)gfx_imm_state_counts[1] / fr, (double)gfx_imm_state_counts[6] / fr, (double)gfx_imm_state_counts[8] / fr,
                (double)gfx_imm_state_counts[9] / fr, (double)gfx_imm_state_counts[2] / fr, (double)gfx_imm_state_counts[7] / fr,
                (double)gfx_imm_state_counts[3] / fr, (double)gfx_imm_state_counts[4] / fr, (double)gfx_imm_state_counts[5] / fr,
                (double)gfx_rows_counts[3] / fr);
    }
    fprintf(stderr, "gfx: the packets (render1 step 2): put %llu (%llu bytes: %.0f a frame over %llu frames), taken at their marks %llu, "
            "lost %llu, stale marks %llu (render1-b5m3: losses %llu, then dropped up to the next frame mark %llu; the drop sites: FIFO "
            "bursts written over unread bytes %llu, GXInits with bytes unread %llu, no room %llu, forced marks %llu; THE LAP GUARD read ahead %llu, could not %llu (by cause: no FIFO %llu, CPU's = GP's %llu, display list %llu, "
            "GP FIFO not read %llu, base not the PI's %llu, pointers outside %llu)); THE GAME THREAD: the rows' packets %.3f ms a frame, the marks' "
            "%.3f ms a frame (the counter at %.2f GHz)%s\n", gfx_pk_counts[0], gfx_pk_counts[1], (double)gfx_pk_counts[1] / (double)frames,
            frames, gfx_pk_counts[2], gfx_pk_counts[3], gfx_pk_counts[4], gfx_pk_counts[7], gfx_pk_counts[6], gfx_pk_drop_sites[0],
            gfx_pk_drop_sites[1], gfx_pk_drop_sites[2], gfx_pk_drop_sites[3], gfx_fifo_lap_guarded[0], gfx_fifo_lap_guarded[1],
            gfx_fifo_lap_guarded[2], gfx_fifo_lap_guarded[3], gfx_fifo_lap_guarded[4], gfx_fifo_lap_guarded[5], gfx_fifo_lap_guarded[6],
            gfx_fifo_lap_guarded[7],
            1e3 * (double)gfx_pk_cyc[0] / hz / (double)frames, 1e3 * (double)gfx_pk_cyc[1] / hz / (double)frames, hz / 1e9,
            gfx_pk_timed ? "" : " (GFX_ROW_TSC off: not timed)");
}
