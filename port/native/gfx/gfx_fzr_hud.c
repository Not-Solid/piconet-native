/* gfx_fzr_hud.c: fzr's 2D part on the host (P4, Part::Hud, bit 4; Aurora lib/fzr/part_hud.cpp). The game's 2D is packets
 * queued by fn_1_4F734 and drawn later in the frame by fn_1_4FD64 (handbook gfx.md "Flat parts"); some screens draw packets
 * at once (fn_1_4E724, fn_1_4F734's flag 0x20000, the text's direct mode) or draw with GX of their own.
 *
 * APP_TEST_2D=1 (a measure, off by default): every GXBegin of the shown frame counted by where it is drawn (rule-sites-2d.tsv,
 * sim_rules_2d.c; reads only):
 *   queue   inside fn_1_4FD64 (the queue's draw): packets (a packet drawer's GXBegin) and other
 *   direct  outside it: packets drawn at once (the same drawers: fn_1_4E724, fn_1_4EB74, fn_1_4EC74, the flag 0x20000, the
 *           text's direct mode) and other GX draws of the game's (menus' own quads, backdrops, models)
 *   host    the host's drawing (the overlay: our menu, pause, minimap)
 * each by the draw mark's kind (gfx_host_mark), and the callers of the other direct draws (an offset into the program: tools/
 * 2dsum.py names them from the PDB). A line `[2d] copies A-B ...` every APP_TEST_2D_EVERY (120) of the shown frames' copies.
 * Changes nothing drawn or stepped.
 *
 * With fzr's 2D part on (gfx_fzr_parts() bit GFX_FZR_HUD; never in Classic: the host sets AURORA_FZR=0 there), the queue's draws go
 * out under the draw mark QUEUE2D (AURORA_TAG_QUEUE2D 13, pushed at fn_1_4FD64's start and ended at its end: sim_rule_mark_kind; the
 * flat parts' FLAT 10 marks nest inside it as before), and a WINDOW packet's draws carry the WINDOW flag in their immediate rows
 * (render1-vk102, stage 2: gfx_hud_window; the part's QUEUE_BEGIN / QUEUE_END / WINDOW / WINDOW_END packets went with the cut). A
 * WINDOW (the owner's HUD rule under HDR, 2026-11-21: "The HUD is something that deliberately allows the background there. It's
 * supposed to be see through. Not the static HUD piece for the position marker."): the portraits' see-through ground (fn_1_C8294's
 * first packet a racer, a black disc of alpha 0x77: image 0x9454 in a race, 0x9734 on the results) and its pulse behind the
 * player's own head (0x944C, 0x972F), from its GXBegin to the next packet's or the queue's end. Every other packet is a piece.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gfx.h"
#include "gfx_internal.h"

extern void (*sim_2d_hook)(int what, uint32_t a, uint32_t b, const void *at);   /* sim_rules_2d.c */
extern __thread int gfx_background;                                            /* gfx_dev.c */
extern void (*sim_draw_mark)(uint32_t tag);                                    /* sim_rules_picture.c: the game's marks */

#if defined(_WIN32)
extern const char __ImageBase;   /* (the program's own image: callers as offsets into it) */
static uintptr_t image_base(void) { return (uintptr_t)&__ImageBase; }
#else
static uintptr_t image_base(void) { return 0; }
#endif

#define KINDS 16u
#define CALLERS 256u
enum { Q_PACKET, Q_OTHER, D_PACKET, D_OTHER, HOST, CLASSES };
static const char *const class_name[CLASSES] = {"queue packets", "queue other", "direct packets", "direct other", "host"};
#define QUEUE2D 13u   /* AURORA_TAG_QUEUE2D (aurora_present.h) */
extern void sim_rule_mark_kind(uint32_t kind);                                 /* sim_rules_picture.c */
extern void sim_rule_mark_end(void);
static __thread int window_open;   /* (a WINDOW packet's draws now: from its GXBegin to the next packet's or the queue's end) */
/* (render1-vk102) the HUD's WINDOW flag now, for the immediate row (gfx_fzr_geom.c) */
int gfx_hud_window(void) { return window_open; }
static int window_image(uint32_t image)
{
    return image == 0x9454u || image == 0x9734u || image == 0x944Cu || image == 0x972Fu;
}
static __thread int marked;   /* (this thread's QUEUE2D mark is on the mark stack: the stack is the thread's own, SIM_THREAD) */
static struct {
    int in_flush, packet_next, count, part;
    uint32_t game_mark;   /* the game's last told mark (sim_draw_mark, chained) */
    void (*told)(uint32_t tag);
    uintptr_t who;        /* a packet drawn at once: its drawer's caller (2d_who) */
    uint64_t from, every;
    uint64_t n[CLASSES][KINDS], verts[CLASSES], flushes, flush_packets_max, flush_now;
    struct { uintptr_t at; uint32_t kind, packet; uint64_t n; } caller[CALLERS];
} s;

static void count_caller(uintptr_t at, uint32_t kind, uint32_t packet)
{
    for (uint32_t i = 0; i < CALLERS; i++) {
        if (s.caller[i].n && s.caller[i].at == at && s.caller[i].kind == kind && s.caller[i].packet == packet) {
            s.caller[i].n++;
            return;
        }
        if (!s.caller[i].n) {
            s.caller[i].at = at, s.caller[i].kind = kind, s.caller[i].packet = packet, s.caller[i].n = 1;
            return;
        }
    }
}

static void line(uint64_t to)
{
    const double f = to > s.from ? (double)(to - s.from) : 1.0;
    char buf[2048];
    int k = snprintf(buf, sizeof buf, "[2d] copies %llu-%llu, a frame:", (unsigned long long)s.from, (unsigned long long)to);
    for (int c = 0; c < CLASSES; c++) {
        uint64_t all = 0;
        for (uint32_t i = 0; i < KINDS; i++)
            all += s.n[c][i];
        k += snprintf(buf + k, sizeof buf - (size_t)k, " %s %.1f (", class_name[c], (double)all / f);
        int first = 1;
        for (uint32_t i = 0; i < KINDS; i++)
            if (s.n[c][i])
                k += snprintf(buf + k, sizeof buf - (size_t)k, "%sk%u %.1f", first ? "" : " ", i, (double)s.n[c][i] / f), first = 0;
        k += snprintf(buf + k, sizeof buf - (size_t)k, ");");
    }
    snprintf(buf + k, sizeof buf - (size_t)k, " flushes %.2f, most packets in one %llu", (double)s.flushes / f,
             (unsigned long long)s.flush_packets_max);
    fprintf(stderr, "%s\n", buf);
    /* the direct draws' callers (p: a packet drawn at once, by its drawer's caller; q: a GXBegin in the queue's draw that is no
     * packet drawer's), most first (at most 12) */
    char cb[1024];
    int ck = snprintf(cb, sizeof cb, "[2d] direct by caller:");
    for (int t = 0; t < 12; t++) {
        int best = -1;
        for (uint32_t i = 0; i < CALLERS; i++)
            if (s.caller[i].n && (best < 0 || s.caller[i].n > s.caller[best].n))
                best = (int)i;
        if (best < 0)
            break;
        ck += snprintf(cb + ck, sizeof cb - (size_t)ck, " 0x%llx %sk%u %.1f;", (unsigned long long)s.caller[best].at,
                       s.caller[best].packet == 1 ? "p " : s.caller[best].packet == 2 ? "q " : "", s.caller[best].kind, (double)s.caller[best].n / f);
        s.caller[best].n = 0;
    }
    if (ck > 30)
        fprintf(stderr, "%s\n", cb);
    memset(s.n, 0, sizeof s.n), memset(s.verts, 0, sizeof s.verts), memset(s.caller, 0, sizeof s.caller);
    s.flushes = 0, s.flush_packets_max = 0;
    s.from = to;
}

static void hook(int what, uint32_t a, uint32_t b, const void *at)
{
    if (s.part && (what == 2 || what == 3 || what == 6)) {   /* (render1-vk102: the WINDOW flag rides in each immediate row, gfx_fzr_geom.c) */
        if (window_open && what != 6)
            window_open = 0;   /* (the next packet's GXBegin, or the queue's end) */
        if (what == 6 && window_image(a))
            window_open = 1;
    }
    if (s.part && (what == 1 || what == 2)) {   /* (every layer) the queue's draws under the QUEUE2D mark */
        if (what == 2 && marked)
            sim_rule_mark_end(), marked = 0;   /* (the QUEUE2D mark's end, before the span's: its draws are all in the span) */
        if (what == 1 && sim_draw_mark && !marked)
            sim_rule_mark_kind(QUEUE2D), marked = 1;
    }
    if (what == 6)
        return;
    if (gfx_background || !s.count)
        return;   /* (the measure: the shown frame's drawing only) */
    if (what == 5) {
        if (!s.who)
            s.who = (uintptr_t)at;   /* (the outermost: fn_1_4E724 calls fn_1_4EB74 / fn_1_4EC74, whose rows tell too) */
        return;
    }
    if (what == 1) {
        s.in_flush = 1, s.flush_now = 0, s.flushes++, s.who = 0;
        return;
    }
    if (what == 2) {
        s.in_flush = 0;
        if (s.flush_now > s.flush_packets_max)
            s.flush_packets_max = s.flush_now;
        return;
    }
    if (what == 3) {
        s.packet_next = 1;
        return;
    }
    const uint64_t copies = gfx_copies_shown();
    if (copies >= s.from + s.every)
        line(copies);
    const uint32_t kind = (gfx_host_drawing() ? gfx_host_mark() : s.game_mark) >> 8 & 0xFFu;
    const int packet = s.packet_next;
    s.packet_next = 0;
    int c;
    if (gfx_host_drawing())
        c = HOST;
    else if (s.in_flush)
        c = packet ? Q_PACKET : Q_OTHER;
    else
        c = packet ? D_PACKET : D_OTHER;
    s.n[c][kind < KINDS ? kind : 0]++;
    s.verts[c] += b;
    if (c == Q_PACKET)
        s.flush_now++;
    if (c == D_OTHER || c == Q_OTHER)
        count_caller((uintptr_t)at - image_base(), kind, c == Q_OTHER ? 2u : 0u);
    else if (c == D_PACKET)
        count_caller(s.who ? s.who - image_base() : 0, kind, 1), s.who = 0;
}

/* the game's marks, chained: noted, then told as before */
static void mark(uint32_t tag)
{
    if (!gfx_background)
        s.game_mark = tag;
    if (s.told)
        s.told(tag);
}

/* gfx_aurora.c, when Aurora starts (after sim_draw_mark is set) */
void gfx_fzr_hud_start(void)
{
    const char *t = getenv("APP_TEST_2D");
    s.count = t && t[0] == '1';
    s.part = ((gfx_fzr_parts() >> GFX_FZR_HUD) & 1u) != 0;
    if (!s.count && !s.part)
        return;
    sim_2d_hook = hook;
    if (!s.count)
        return;
    const char *e = getenv("APP_TEST_2D_EVERY");
    s.every = e && atoi(e) > 0 ? (uint64_t)atoi(e) : 120u;
    s.from = gfx_copies_shown();
    s.told = sim_draw_mark, sim_draw_mark = mark;
    fprintf(stderr, "[2d] counting the game's 2D draws (APP_TEST_2D=1): a line every %llu copies\n", (unsigned long long)s.every);
}
