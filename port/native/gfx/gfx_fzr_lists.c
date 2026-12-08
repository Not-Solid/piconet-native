/* gfx_fzr_lists.c: (render1-vk116) THE DISPLAY LISTS AS KITS AND ROWS, the game thread's side (what-made-it-run.md 10.H's rule for the
 * baked meshes, applied to a list: agent_docs/render1/look-walk.md "Fixes: the lists and the paint"). Aurora's side: lib/fzr/kit.cpp
 * list_made / list_freed (ops 2 / 3 of the Meshes part, part_models.cpp), models_draw.cpp list_row (the R_LIST record, gfx_fzr_geom.c).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sim_image.h"
#include "sim_mem.h"
#include "sim_arena.h"
#include "sim_inst.h"
#include "gfx.h"
#include "gfx_internal.h"

extern uint32_t sim_rule_mark_thing(uint32_t *thing);   /* sim_rules_picture.c */

enum { GXDATA = 0x500 };
static uint32_t be32_at(uint32_t a) { const uint8_t *p = SIM_PA(const uint8_t, a); return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

/* ---- (render1-vk116) THE DISPLAY LISTS: A KIT AT THE FIRST CALL, A ROW AT EACH (what-made-it-run.md 10.H's rule for baked meshes) ----
 * A display list is baked geometry. At a call (gfx_dev.c: the game's fn_80078344, our menu's gfx_host_list), on the race shown (or a
 * layer race: rows_here), the list is known by its bytes' place and length, the vertex layout in force (GXData's vcd and the eight
 * formats' vat words: a list called under two layouts is two kits) and its content (a hash of its bytes, read at every call: a list
 * rebuilt in place is a new kit, the old one retired). At its FIRST call its draws are cut out of it ONCE into a kit (op 2 LIST_KIT
 * of the Meshes part: each draw's command, count and vertex bytes, 4-aligned; Aurora lib/fzr/kit.cpp list_made puts them in the
 * retained vertex region); each call then writes ONE ROW (gfx_fzr_geom.c R_LIST: the immediate row's head under the state in force,
 * the kit's id). The render worker draws a LIST row as an immediate row per draw of the kit (the same shapes, values, textures and
 * forms), its vertices read in the kit's place. Nothing of the list goes to the frame-preparing thread at a call.
 * Left out, counted by why and listed (the first few): a list that nests a call or loads state (CP / XF / BP words) inside itself,
 * a vertex layout with an indexed attribute (its arrays are the call's, not the list's), draws of more than one vertex format or of
 * lines and faces mixed, a command past the list's end or not known, a list with no draw, no room.
 * Cost a call: one pass of the list's bytes (the content check) and one row; a kit's making once. */
enum { LW_DRAWN, LW_NESTED, LW_STATE, LW_INDEXED, LW_MIXED, LW_BAD, LW_EMPTY, LW_NOROW, LW_NOTHERE, LW_N };
static const char *const k_lw[LW_N] = {"drawn", "nested call", "state inside", "indexed attributes", "mixed formats", "bad command",
                                       "no draw", "no row (no room / no state)", "not on the race shown"};
unsigned long long gfx_list_counts[2][LW_N];   /* [0] the game's calls (fn_80078344), [1] the host's (gfx_host_list), by why */
unsigned long long gfx_list_kits[3];           /* kits made, retired (rebuilt in place), their vertex bytes */
typedef struct {
    uint64_t addr, layout, hash;
    uint32_t size, id, cmd, count;
    uint8_t why, used;
} ListKit;
static SIM_INST ListKit *s_lk;
static SIM_INST uint32_t s_lk_cap, s_lk_used;
static uint32_t s_lk_ids;   /* (every instance's kits by one count: the renderer knows a kit by its id alone) */
static uint64_t mix64(uint64_t h) { h ^= h >> 33, h *= 0xFF51AFD7ED558CCDull, h ^= h >> 33, h *= 0xC4CEB9FE1A85EC53ull; return h ^ (h >> 33); }
static uint64_t bytes_hash(const uint8_t *d, uint32_t n)
{
    uint64_t h = 0x9E3779B97F4A7C15ull ^ n;
    uint32_t i = 0;
    for (; i + 8 <= n; i += 8) {
        uint64_t v;
        memcpy(&v, d + i, 8);
        h = (h ^ v) * 0x100000001B3ull, h ^= h >> 29;
    }
    for (; i < n; i++)
        h = (h ^ d[i]) * 0x100000001B3ull;
    return mix64(h);
}
static ListKit *lk_slot(uint64_t addr, uint32_t size, uint64_t layout)
{
    if (s_lk_used * 2u >= s_lk_cap) {   /* (grown at half full: every entry placed again) */
        const uint32_t cap = s_lk_cap ? s_lk_cap * 2u : 256u;
        ListKit *n = (ListKit *)calloc(cap, sizeof *n);
        if (!n)
            return NULL;
        for (uint32_t i = 0; i < s_lk_cap; i++)
            if (s_lk[i].used) {
                uint32_t j = (uint32_t)mix64(s_lk[i].addr ^ s_lk[i].size * 0x9E37ull ^ s_lk[i].layout) & (cap - 1u);
                while (n[j].used)
                    j = (j + 1u) & (cap - 1u);
                n[j] = s_lk[i];
            }
        free(s_lk);
        s_lk = n, s_lk_cap = cap;
    }
    for (uint32_t j = (uint32_t)mix64(addr ^ size * 0x9E37ull ^ layout) & (s_lk_cap - 1u);; j = (j + 1u) & (s_lk_cap - 1u)) {
        ListKit *k = &s_lk[j];
        if (!k->used) {
            memset(k, 0, sizeof *k);
            k->used = 1, k->addr = addr, k->size = size, k->layout = layout, s_lk_used++;
            return k;
        }
        if (k->addr == addr && k->size == size && k->layout == layout)
            return k;
    }
}
static void lk_said(const char *why, uint64_t addr, uint32_t size, int host, uint32_t at, uint8_t op)
{
    static unsigned said;
    if (said++ < 12)
        fprintf(stderr, "gfx: (render1-vk116) display list %s%llx (%u bytes) left out: %s (command %02x at %u)\n", host ? "host " : "",
                (unsigned long long)addr, size, why, op, at);
}
/* the list's draws cut out into a kit (op 2), or why not: LW_DRAWN and the kit's id / command / first count in `k` */
static uint8_t lk_make(ListKit *k, const uint8_t *d, uint32_t size, const uint8_t *g, int host)
{
    const uint32_t lo = be32(g + 0x14), hi = be32(g + 0x18);
    for (uint32_t a = 9; a < 17; a += 2)   /* (POS, NRM, CLR0, CLR1: 2 bits each from bit 9; TEX0-7 in hi) */
        if (((lo >> a) & 3u) >= 2u) {
            lk_said("indexed attributes", k->addr, size, host, 0, 0);
            return LW_INDEXED;
        }
    for (uint32_t t = 0; t < 8; t++)
        if (((hi >> (2 * t)) & 3u) >= 2u) {
            lk_said("indexed attributes", k->addr, size, host, 0, 0);
            return LW_INDEXED;
        }
    uint32_t draws = 0, vbytes = 0, cmd0 = 0, count0 = 0;
    for (int pass = 0; pass < 2; pass++) {   /* (0: checked and sized; 1: written) */
        uint8_t *out = NULL, *v = NULL;
        uint32_t nd = 0, vo = 0;
        if (pass == 1) {
            const uint32_t n = 12u + 8u * draws + vbytes;
            out = (uint8_t *)malloc(n);
            if (!out)
                return LW_NOROW;
            const uint32_t id = ++s_lk_ids;
            memcpy(out, &id, 4), memcpy(out + 4, &draws, 4), memcpy(out + 8, &vbytes, 4);
            v = out + 12u + 8u * draws;
            k->id = id;
        }
        for (uint32_t i = 0; i < size;) {
            const uint8_t op = d[i];
            if (op == 0x00) {   /* (NOP: the padding to 32) */
                i++;
                continue;
            }
            if (op < 0x80) {
                if (pass == 0) {
                    const int nested = op == 0x40, state = op == 0x08 || op == 0x10 || op == 0x61 || op == 0x20 || op == 0x28 ||
                                                         op == 0x30 || op == 0x38 || op == 0x44 || op == 0x48;
                    lk_said(nested ? "nested call" : state ? "state inside" : "bad command", k->addr, size, host, i, op);
                    return nested ? LW_NESTED : state ? LW_STATE : LW_BAD;
                }
                break;
            }
            if (i + 3 > size) {
                lk_said("bad command", k->addr, size, host, i, op);
                return LW_BAD;
            }
            const uint32_t count = (uint32_t)d[i + 1] << 8 | d[i + 2], bytes = gfx_vtx_stride(g, op & 7u) * count;
            if (i + 3u + bytes > size) {
                lk_said("bad command", k->addr, size, host, i, op);
                return LW_BAD;
            }
            const int lines = (op & 0xF8u) >= 0xA8u;
            if (pass == 0) {
                if (draws == 0)
                    cmd0 = op, count0 = count;
                else if ((op & 7u) != (cmd0 & 7u) || lines != ((cmd0 & 0xF8u) >= 0xA8u)) {
                    lk_said("mixed formats", k->addr, size, host, i, op);
                    return LW_MIXED;
                }
                if (count != 0)
                    draws++, vbytes += (bytes + 3u) & ~3u;
            } else if (count != 0) {
                const uint32_t w[2] = {(uint32_t)op | count << 16, vo};
                memcpy(out + 12u + 8u * nd, w, 8);
                memcpy(v + vo, d + i + 3, bytes);
                if (bytes & 3u)
                    memset(v + vo + bytes, 0, 4u - (bytes & 3u));
                vo += (bytes + 3u) & ~3u, nd++;
            }
            i += 3u + bytes;
        }
        if (pass == 0 && draws == 0) {
            lk_said("no draw", k->addr, size, host, 0, 0);
            return LW_EMPTY;
        }
        if (pass == 1) {
            gfx_fzr_put(10u, 2u, out, 12u + 8u * draws + vbytes);   /* (the Meshes part, op 2 LIST_KIT) */
            free(out);
            gfx_list_kits[0]++, gfx_list_kits[2] += vbytes;
        }
    }
    k->cmd = cmd0, k->count = count0;
    return LW_DRAWN;
}
/* gfx_dev.c: a list called (`d` its bytes in host memory, `addr` its key: the guest address, or the host pointer of our own) */
unsigned long long gfx_list_by_kind[2][32];   /* the calls by their draw mark's kind (aurora_present.h AURORA_TAG_*): [0] game, [1] host */
void gfx_fzr_list_call(const uint8_t *d, uint64_t addr, uint32_t size, int host)
{
    unsigned long long *c = gfx_list_counts[host ? 1 : 0];
    if (sim_on_worker)
        return;
    {
        uint32_t thing = 0;
        const uint32_t kind = (sim_rule_mark_thing(&thing) >> 8) & 0xFFu;
        gfx_list_by_kind[host ? 1 : 0][kind < 32 ? kind : 31]++;
    }
    if (!d || !size || (gfx_background && !gfx_layer) || !gfx_fzr_packets_on() || !((gfx_fzr_parts() >> 10) & 1u)) {
        c[LW_NOTHERE]++;
        return;
    }
    const uint32_t gx = be32_at(0x801A7058u);
    if (gx < 0x80000000u || gx + GXDATA > 0x84000000u) {
        c[LW_NOTHERE]++;
        return;
    }
    const uint8_t *g = SIM_PA(const uint8_t, gx);
    const uint64_t layout = bytes_hash(g + 0x14, 4u * 26u), hash = bytes_hash(d, size);
    ListKit *k = lk_slot(addr, size, layout);
    if (!k) {
        c[LW_NOROW]++;
        return;
    }
    if (k->id != 0 && k->hash != hash) {   /* (rebuilt in place: its kit retired, a new one made) */
        const uint32_t id = k->id;
        gfx_fzr_put(10u, 3u, &id, 4);   /* (op 3 LIST_FREE) */
        gfx_list_kits[1]++;
        k->id = 0, k->why = 0;
    }
    if (k->hash != hash || (k->id == 0 && k->why == 0)) {
        k->hash = hash;
        k->why = lk_make(k, d, size, g, host);
    }
    if (k->why != LW_DRAWN) {
        c[k->why]++;
        return;
    }
    c[gfx_fzr_list_row((uint8_t)k->cmd, k->count, k->id) ? LW_DRAWN : LW_NOROW]++;
}
void gfx_list_line(void)
{
    char t[2][512];
    for (int h = 0; h < 2; h++) {
        int n = 0;
        t[h][0] = 0;
        for (int w = 0; w < LW_N; w++)
            if (gfx_list_counts[h][w])
                n += snprintf(t[h] + n, sizeof t[h] - (size_t)n, "%s%s %llu", n ? ", " : "", k_lw[w], gfx_list_counts[h][w]);
    }
    char k[2][400];
    for (int h = 0; h < 2; h++) {
        int n = 0;
        k[h][0] = 0;
        for (int i = 0; i < 32; i++)
            if (gfx_list_by_kind[h][i])
                n += snprintf(k[h] + n, sizeof k[h] - (size_t)n, "%s%d %llu", n ? ", " : "", i, gfx_list_by_kind[h][i]);
    }
    fprintf(stderr, "gfx: (render1-vk116) THE DISPLAY LISTS: the game's calls: %s (by mark kind: %s); the host's calls: %s (by mark kind: %s); "
            "kits made %llu (%llu vertex bytes), retired (rebuilt in place) %llu\n", t[0][0] ? t[0] : "none", k[0][0] ? k[0] : "none",
            t[1][0] ? t[1] : "none", k[1][0] ? k[1] : "none", gfx_list_kits[0], gfx_list_kits[2], gfx_list_kits[1]);
}
