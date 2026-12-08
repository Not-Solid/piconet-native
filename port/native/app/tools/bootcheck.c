/* bootcheck: the arena the native boot loads from the disc (app_boot.c) against a recomp snapshot's main memory
 * (the core's debug.dump PREFIX.ram). Per region, the 32-bit words that differ and the first few of them. The
 * recomp runs the image (patched words in main.dol and main.rel) and the snapshot is taken in a race, so .data
 * and .bss differ by what the game wrote; .text and .rodata must differ only where the image patched them.
 *   bootcheck DISC SNAPSHOT.ram
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_boot.h"
#include "sim_facts.h"

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static void region(const char *what, const uint8_t *nat, const uint8_t *ref, uint32_t at, uint32_t size)
{
    unsigned diff = 0;
    for (uint32_t o = 0; o + 4 <= size; o += 4)
        if (memcmp(nat + o, ref + o, 4) != 0) {
            if (diff < 6)
                printf("    0x%08X native %08X recomp %08X\n", at + o, be32(nat + o), be32(ref + o));
            diff++;
        }
    printf("%-28s 0x%08X..0x%08X  %u of %u words differ\n", what, at, at + size, diff, size / 4);
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "bootcheck DISC SNAPSHOT.ram\n");
        return 2;
    }
    app_disc d;
    sim_arena a;
    app_boot_info b;
    if (app_disc_open(&d, argv[1]) != 0 || sim_arena_open(&a) != 0 || app_boot_load(&a, &d, &b) != 0)
        return 1;
    uint8_t *ram = (uint8_t *)malloc(SIM_ARENA_RAM_SIZE);
    FILE *f = fopen(argv[2], "rb");
    if (!f || fread(ram, 1, SIM_ARENA_RAM_SIZE, f) != SIM_ARENA_RAM_SIZE) {
        fprintf(stderr, "bootcheck: %s is not a 24 MiB main memory dump\n", argv[2]);
        return 1;
    }
    fclose(f);
    printf("disc: %u entries; main.rel %u bytes at 0x%08X, .bss 0x%08X..0x%08X, prolog 0x%08X\n", d.count,
           b.rel_size, b.rel_base, b.rel_bss, b.rel_end, b.rel_prolog);
    const uint8_t *n = sim_at(&a, 0x80000000u);
#define R(w, s, e) region(w, n + ((s) - 0x80000000u), ram + ((s) - 0x80000000u), s, (e) - (s))
    R("low memory (disc header)", 0x80000000u, 0x80000020u);
    /* main.dol's sections, from its own header in the file */
    uint32_t sz = 0;
    uint8_t *dol = app_disc_sys_file(&d, "main.dol.orig", &sz);
    if (!dol)
        dol = app_disc_sys_file(&d, "main.dol", &sz);
    for (int i = 0; i < 18; i++) {
        const uint32_t at = be32(dol + 0x48 + 4 * i), len = be32(dol + 0x90 + 4 * i);
        char w[40];
        snprintf(w, sizeof w, "main.dol %s %d", i < 7 ? "text" : "data", i < 7 ? i : i - 7);
        if (len)
            R(w, at, at + len);
    }
    const uint32_t base = b.rel_base;
    R("main.rel header..text", base, base + SIM_REL_TEXT);
    R("main.rel .text", base + SIM_REL_TEXT, base + SIM_REL_RODATA);
    R("main.rel .rodata", base + SIM_REL_RODATA, base + SIM_REL_DATA);
    R("main.rel .data..end of file", base + SIM_REL_DATA, base + b.rel_size);
    R("main.rel .bss", b.rel_bss, b.rel_end);
    printf("module list 0x%08X: native %08X %08X, recomp %08X %08X\n", SIM_MODULE_LIST, be32(n + 0x30C8),
           be32(n + 0x30CC), be32(ram + 0x30C8), be32(ram + 0x30CC));
    return 0;
}
