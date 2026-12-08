/* app_boot.c: main.dol and main.rel from the disc into the arena (app_boot.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_boot.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sim_facts.h"

void app_sha1_hex(const void *data, uint64_t size, char hex[41]);

/* the decomp's config/GFZE01/build.sha1: the retail files */
#define RETAIL_DOL_SHA1 APP_DISC_RETAIL_DOL_SHA1
#define RETAIL_REL_SHA1 "df989873851d161218ae283f71ed89ce0a979955"

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static void put32(uint8_t *p, uint32_t v) { p[0] = v >> 24, p[1] = v >> 16, p[2] = v >> 8, p[3] = (uint8_t)v; }
static void put16(uint8_t *p, uint16_t v) { p[0] = v >> 8, p[1] = (uint8_t)v; }

/* ---- main.dol ---- */
/* the hash as host work of its own (app_disc_work: off the game thread for a background race's boot) */
typedef struct sha1_job {
    const void *data;
    uint64_t size;
    char hex[41];
} sha1_job;
static void sha1_now(void *arg)
{
    sha1_job *j = (sha1_job *)arg;
    app_sha1_hex(j->data, j->size, j->hex);
}
static void sha1_hex(const void *data, uint64_t size, char hex[41])
{
    sha1_job j = {data, size, {0}};
    app_disc_work(sha1_now, &j);
    memcpy(hex, j.hex, sizeof j.hex);
}

static int load_dol(sim_arena *a, const app_disc *d, app_boot_info *out)
{
    uint32_t size = 0;
    const char *name = "main.dol.orig";
    uint8_t *f = app_disc_sys_file(d, name, &size);
    if (!f) {
        name = "main.dol";
        f = app_disc_sys_file(d, name, &size);
    }
    if (!f || size < 0x100) {
        fprintf(stderr, "boot: no sys/main.dol in %s\n", d->root);
        free(f);
        return -1;
    }
    char hex[41];
    sha1_hex(f, size, hex);
    if (strcmp(hex, RETAIL_DOL_SHA1) != 0) {
        fprintf(stderr, "boot: sys/%s is not F-Zero GX's retail executable (GFZE01: SHA-1 %s, this file %s)\n", name,
                RETAIL_DOL_SHA1, hex);
        free(f);
        return -1;
    }
    for (int i = 0; i < 18; i++) {
        const uint32_t off = be32(f + 4 * i), at = be32(f + 0x48 + 4 * i), n = be32(f + 0x90 + 4 * i);
        if (!n)
            continue;
        if ((uint64_t)off + n > size || !sim_arena_has(at, n)) {
            fprintf(stderr, "boot: main.dol section %d (0x%08X, 0x%X bytes) is outside the file or memory\n", i, at, n);
            free(f);
            return -1;
        }
        memcpy(sim_at(a, at), f + off, n);
    }
    out->dol_bss = be32(f + 0xD8);
    out->dol_bss_size = be32(f + 0xDC);
    out->dol_entry = be32(f + 0xE0);
    memset(sim_at(a, out->dol_bss), 0, out->dol_bss_size);
    /* .sdata/.sbss sit inside the bss span the header gives; the data sections were copied over it before the
     * clear in the DOL loader's order (the IPL clears bss first, then loads): load the data sections again */
    for (int i = 7; i < 18; i++) {
        const uint32_t off = be32(f + 4 * i), at = be32(f + 0x48 + 4 * i), n = be32(f + 0x90 + 4 * i);
        if (n)
            memcpy(sim_at(a, at), f + off, n);
    }
    free(f);
    return 0;
}

/* ---- main.rel: fze.sample.rel's _prolog, natively ---- */
/* the decomp's tools/linecrypt.py (USA and Europe), the loader's generator: s = s * key1 + key0 */
#define LINE_KEY0 0x000CD8F3u
#define LINE_KEY1 0x9B36BB94u
#define LINE_KEY2 0xAF8910BEu

/* sample.rel's fn_18_444: LZSS, N 4096, F 18, threshold 2, the header's two little-endian words */
static uint8_t *lz_decode(const uint8_t *src, uint32_t src_size, uint32_t *size_out)
{
    enum { N = 4096, F = 18, THRESHOLD = 2 };
    if (src_size < 8)
        return NULL;
    const uint32_t end = (uint32_t)(src[0] | src[1] << 8 | src[2] << 16 | (uint32_t)src[3] << 24) + 8;
    const uint32_t size = (uint32_t)(src[4] | src[5] << 8 | src[6] << 16 | (uint32_t)src[7] << 24);
    if (end > src_size || size == 0)
        return NULL;
    uint8_t *out = (uint8_t *)calloc(1, size + N), *dst = out;
    uint8_t text[N + F - 1];
    memset(text, 0, sizeof text);
    uint32_t r = N - F, flags = 0, p = 8;
    for (;;) {
        if (((flags >>= 1) & 0x100) == 0) {
            if (p >= end)
                break;
            flags = src[p++] | 0xFF00u;
        }
        if (flags & 1) {
            if (p >= end)
                break;
            const uint8_t c = src[p++];
            if ((uint32_t)(dst - out) < size)
                *dst++ = c;
            text[r++] = c;
            r &= N - 1;
        } else {
            if (p >= end)
                break;
            uint32_t i = src[p];
            if (p + 1 >= end)
                break;
            uint32_t j = src[p + 1];
            p += 2;
            i |= (j & 0xF0) << 4;
            j = (j & 0x0F) + THRESHOLD;
            for (uint32_t k = 0; k <= j; k++) {
                const uint8_t c = text[(i + k) & (N - 1)];
                if ((uint32_t)(dst - out) < size)
                    *dst++ = c;
                text[r++] = c;
                r &= N - 1;
            }
        }
    }
    *size_out = size;
    return out;
}

uint8_t *app_boot_lz_decode(const uint8_t *src, uint32_t src_size, uint32_t *size_out)
{
    return lz_decode(src, src_size, size_out);
}

/* line__.bin's XOR stream and LZ, as host work of its own (app_disc_work) */
typedef struct rel_job {
    uint8_t *enc;
    uint32_t len, words, size;
    uint8_t *rel;
} rel_job;
static void rel_now(void *arg)
{
    rel_job *j = (rel_job *)arg;
    uint32_t s = LINE_KEY2;
    for (uint32_t i = 0; i < j->words; i++) {
        s = s * LINE_KEY1 + LINE_KEY0;
        put32(j->enc + 4 * i, be32(j->enc + 4 * i) ^ s);
    }
    j->rel = lz_decode(j->enc, j->len, &j->size);
}

uint8_t *app_boot_main_rel(const app_disc *d, uint32_t *size)
{
    const int32_t n = app_disc_entry_of(d, "/enemy_line/line__.bin");
    if (n < 0) {
        fprintf(stderr, "boot: the disc has no enemy_line/line__.bin (main.rel)\n");
        return NULL;
    }
    const uint32_t len = d->e[n].length, words = (len + 3) / 4;
    uint8_t *enc = (uint8_t *)calloc(1, (size_t)words * 4);
    if (app_disc_read(d, (uint32_t)n, 0, enc, len) != (int64_t)len) {
        fprintf(stderr, "boot: enemy_line/line__.bin not read\n");
        free(enc);
        return NULL;
    }
    rel_job j = {enc, len, words, 0, NULL};
    app_disc_work(rel_now, &j);
    uint8_t *rel = j.rel;
    *size = j.size;
    free(enc);
    if (!rel) {
        fprintf(stderr, "boot: enemy_line/line__.bin does not decompress\n");
        return NULL;
    }
    char hex[41];
    sha1_hex(rel, *size, hex);
    if (strcmp(hex, RETAIL_REL_SHA1) != 0) {
        fprintf(stderr, "boot: main.rel from line__.bin is not the retail module (SHA-1 %s, this one %s)\n",
                RETAIL_REL_SHA1, hex);
        free(rel);
        return NULL;
    }
    return rel;
}

/* OSLinkFixed (main.dol 0x8000E334 -> Link 0x8000E030) for a module in memory at base with its .bss at bss: the
 * module list, the header's offsets made addresses, the sections' offsets made addresses, the relocations against
 * main.dol and the module itself applied (port/image/relink.py: the same arithmetic) */
static int link_fixed(sim_arena *a, uint32_t base, uint32_t bss)
{
    uint8_t *m = sim_at(a, base);
    const uint32_t id = be32(m), nsec = be32(m + 0x0C), sec_off = be32(m + 0x10), imp_off = be32(m + 0x28),
                   imp_size = be32(m + 0x2C), version = be32(m + 0x1C);
    if (version < 3 || nsec > 32) {
        fprintf(stderr, "boot: main.rel's header is not a version-3 module (version %u, %u sections)\n", version, nsec);
        return -1;
    }
    /* sections: [offset | exec, size]; the address of section s (bss: the given place) */
    uint32_t sec_addr[32] = {0};
    for (uint32_t i = 0; i < nsec; i++) {
        const uint32_t off = be32(m + sec_off + 8 * i), size = be32(m + sec_off + 8 * i + 4);
        sec_addr[i] = (off & ~1u) ? base + (off & ~1u) : (size ? bss : 0);
    }
    /* the relocations, from the file's offsets (before the header's are made addresses) */
    for (uint32_t k = 0; k < imp_size / 8; k++) {
        const uint32_t target = be32(m + imp_off + 8 * k), off0 = be32(m + imp_off + 8 * k + 4);
        if (target != 0 && target != id)
            continue;
        uint32_t off = off0, where = 0;
        for (;;) {
            const uint8_t *r = m + off;
            const uint16_t skip = be16(r);
            const uint8_t type = r[2], sec = r[3];
            const uint32_t addend = be32(r + 4);
            off += 8;
            if (type == 203) /* R_DOLPHIN_END */
                break;
            where += skip;
            if (type == 201 || type == 0) /* R_DOLPHIN_NOP, R_PPC_NONE */
                continue;
            if (type == 202) { /* R_DOLPHIN_SECTION */
                where = sec_addr[sec] - base;
                continue;
            }
            const uint32_t sym = target == 0 ? addend : sec_addr[sec] + addend, P = base + where;
            uint8_t *w = m + where;
            switch (type) {
            case 1: put32(w, sym); break;                                                     /* ADDR32 */
            case 2: put32(w, (be32(w) & ~0x03FFFFFCu) | (sym & 0x03FFFFFCu)); break;          /* ADDR24 */
            case 3: case 4: put16(w, (uint16_t)sym); break;                                   /* ADDR16, _LO */
            case 5: put16(w, (uint16_t)(sym >> 16)); break;                                   /* ADDR16_HI */
            case 6: put16(w, (uint16_t)((sym + 0x8000) >> 16)); break;                        /* ADDR16_HA */
            case 7: case 8: case 9: put32(w, (be32(w) & ~0xFFFCu) | (sym & 0xFFFCu)); break;  /* ADDR14 */
            case 10: put32(w, (be32(w) & ~0x03FFFFFCu) | ((sym - P) & 0x03FFFFFCu)); break;   /* REL24 */
            case 11: case 12: case 13: put32(w, (be32(w) & ~0xFFFCu) | ((sym - P) & 0xFFFCu)); break; /* REL14 */
            default:
                fprintf(stderr, "boot: main.rel relocation type %u at +0x%X\n", type, where);
                return -1;
            }
        }
    }
    /* the header: offsets made addresses (Link: sectionInfoOffset, nameOffset, impOffset, relOffset; the section
     * table; prolog/epilog/unresolved from their sections), then the module list (OSModuleList at 0x800030C8) */
    for (uint32_t i = 0; i < nsec; i++) {
        const uint32_t off = be32(m + sec_off + 8 * i), size = be32(m + sec_off + 8 * i + 4);
        if (off & ~1u)
            put32(m + sec_off + 8 * i, base + off);
        else if (size)
            put32(m + sec_off + 8 * i, bss);
    }
    put32(m + 0x10, base + sec_off);
    if (be32(m + 0x14))
        put32(m + 0x14, base + be32(m + 0x14));
    for (uint32_t k = 0; k < imp_size / 8; k++)
        put32(m + imp_off + 8 * k + 4, base + be32(m + imp_off + 8 * k + 4));
    put32(m + 0x24, base + be32(m + 0x24));
    put32(m + 0x28, base + imp_off);
    /* fixed: the import entries resolved here (main.dol's, the module's own) leave the table, the others close up at
     * its front, and fixSize becomes the address it stood for (a dump of the recomp's boot has both so) */
    uint32_t kept = 0;
    for (uint32_t k = 0; k < imp_size / 8; k++) {
        const uint32_t target = be32(m + imp_off + 8 * k);
        if (target == 0 || target == id)
            continue;
        if (kept != k)
            memmove(m + imp_off + 8 * kept, m + imp_off + 8 * k, 8);
        kept++;
    }
    put32(m + 0x2C, 8 * kept);
    put32(m + 0x48, base + be32(m + 0x48));
    for (int i = 0; i < 3; i++) {
        const uint8_t s = m[0x30 + i];
        if (s)
            put32(m + 0x34 + 4 * i, (be32(m + sec_off + 8 * s) & ~1u) + be32(m + 0x34 + 4 * i));
    }
    for (uint32_t i = 0; i < nsec; i++)
        if (sec_addr[i] == bss && bss)
            m[0x33] = (uint8_t)i;
    const uint32_t head = sim_r32(a, SIM_MODULE_LIST), tail = sim_r32(a, SIM_MODULE_LIST + 4);
    put32(m + 4, 0);
    put32(m + 8, tail);
    if (tail)
        sim_w32(a, tail + 4, base);
    else
        sim_w32(a, SIM_MODULE_LIST, base);
    sim_w32(a, SIM_MODULE_LIST + 4, base);
    (void)head;
    return 0;
}

static int load_rel(sim_arena *a, const app_disc *d, app_boot_info *out)
{
    uint32_t size = 0;
    uint8_t *rel = app_boot_main_rel(d, &size);
    if (!rel)
        return -1;
    const uint32_t base = SIM_MAIN_REL;
    /* the sample loader's .bss: ((module + 31) + fixSize) & ~31 */
    const uint32_t bss = (base + 31 + be32(rel + 0x48)) & ~31u, bss_size = be32(rel + 0x20);
    if (!sim_arena_has(base, size) || !sim_arena_has(bss, bss_size)) {
        fprintf(stderr, "boot: main.rel does not fit at 0x%08X\n", base);
        free(rel);
        return -1;
    }
    memcpy(sim_at(a, base), rel, size);
    free(rel);
    /* the relocations lie past fixSize, where the .bss goes: Link clears the .bss after it has applied them */
    if (link_fixed(a, base, bss) != 0)
        return -1;
    memset(sim_at(a, bss), 0, bss_size);
    out->rel_base = base;
    out->rel_bss = bss;
    out->rel_size = size;
    out->rel_end = bss + bss_size;
    out->rel_prolog = sim_r32(a, base + 0x34);
    if (bss != SIM_MAIN_REL + SIM_REL_BSS) {
        fprintf(stderr, "boot: main.rel's .bss at 0x%08X, the facts table says 0x%08X\n", bss, SIM_MAIN_REL + SIM_REL_BSS);
        return -1;
    }
    return 0;
}

/* ---- low memory: what the IPL and the apploader leave (the disc header's first 32 bytes, the boot info) ---- */
static int low_memory(sim_arena *a, const app_disc *d)
{
    uint32_t size = 0;
    uint8_t *h = app_disc_sys_file(d, "boot.bin", &size);
    if (!h || size < 0x20) {
        fprintf(stderr, "boot: no sys/boot.bin (the disc header)\n");
        free(h);
        return -1;
    }
    memcpy(sim_at(a, 0x80000000u), h, 0x20);
    /* the apploader puts the file system table at the top of memory, its largest size (the header's 0x42C) below
     * 0x81800000, the disc's bi2 0x2000 bytes under it; the boot information's arena top is the table (the recomp's
     * low memory in a race: 0x80000034 = 0x80000038 = 0x817E0660, 0x8000003C = 0x1F99D, 0x800000F4 = 0x817DE660) */
    const uint32_t fst_max = size >= 0x430 ? ((uint32_t)h[0x42C] << 24 | h[0x42D] << 16 | h[0x42E] << 8 | h[0x42F]) : 0;
    free(h);
    const uint32_t fst_at = (0x81800000u - fst_max) & ~0x1Fu, bi2_at = fst_at - 0x2000u;
    uint32_t fst_size = 0, bi2_size = 0;
    uint8_t *fst = app_disc_sys_file(d, "fst.bin", &fst_size), *bi2 = app_disc_sys_file(d, "bi2.bin", &bi2_size);
    if (!fst || !bi2 || fst_max == 0 || fst_size > fst_max || bi2_size != 0x2000) {
        fprintf(stderr, "boot: no sys/fst.bin or sys/bi2.bin as the header says\n");
        free(fst), free(bi2);
        return -1;
    }
    memcpy(sim_at(a, fst_at), fst, fst_size);
    memcpy(sim_at(a, bi2_at), bi2, bi2_size);
    free(fst), free(bi2);
    sim_w32(a, 0x80000020u, 0x0D15EA5Eu);  /* boot magic */
    sim_w32(a, 0x80000024u, 1);            /* version */
    sim_w32(a, 0x80000028u, 0x01800000u);  /* physical memory size */
    sim_w32(a, 0x8000002Cu, 0x10000006u);  /* console type, as the recomp's boot writes it */
    sim_w32(a, 0x80000034u, fst_at);       /* the boot information's arena top */
    sim_w32(a, 0x80000038u, fst_at);       /* the file system table */
    sim_w32(a, 0x8000003Cu, fst_max);
    sim_w32(a, 0x800000ECu, 0x81800000u);  /* the top of memory */
    sim_w32(a, 0x800000F4u, bi2_at);
    sim_w32(a, 0x800000F0u, 0x01800000u);  /* simulated memory size */
    sim_w32(a, 0x800000F8u, 162000000u);   /* bus clock */
    sim_w32(a, 0x800000FCu, 486000000u);   /* core clock */
    return 0;
}

int app_boot_load_dol(sim_arena *a, const app_disc *d, app_boot_info *out)
{
    memset(out, 0, sizeof *out);
    return load_dol(a, d, out) != 0 || low_memory(a, d) != 0 ? -1 : 0;
}

int app_boot_load_rel(sim_arena *a, const app_disc *d, app_boot_info *out) { return load_rel(a, d, out); }

int app_boot_load(sim_arena *a, const app_disc *d, app_boot_info *out)
{
    return app_boot_load_dol(a, d, out) != 0 || app_boot_load_rel(a, d, out) != 0 ? -1 : 0;
}
