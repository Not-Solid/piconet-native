/* app_boot.h: the arena from the player's disc, as the console's boot leaves it before main.rel's prolog runs.
 *
 *   main.dol        sys/main.dol.orig when a hand-extracted folder has it (the retail file the image was made from),
 *                   else sys/main.dol (in a 0.6.5 launcher's prepared folder read with its written words put back to
 *                   the stock ones: app_disc.h); refused unless it is the retail executable (its SHA-1)
 *   main.rel        files/enemy_line/line__.bin: the sample loader's work done natively (fze.sample.rel's _prolog:
 *                   the word stream XORed with the loader's generator, its LZ decoder, OSLinkFixed), placed where the
 *                   pin places it in every recomp boot (SIM_MAIN_REL), its .bss after it as the loader computes
 *   low memory      the disc header's first 32 bytes and the boot information the IPL and apploader leave
 *
 * Everything else the boot does (OSInit and the rest of main.dol's init, main.rel's prolog) is the game's own code,
 * run natively.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_BOOT_H
#define APP_BOOT_H
#include <stdint.h>
#include "app_disc.h"
#include "sim_arena.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct app_boot_info {
    uint32_t dol_entry;            /* __start */
    uint32_t dol_bss, dol_bss_size;
    uint32_t rel_base, rel_bss, rel_end; /* main.rel's header, its .bss, the first byte after it */
    uint32_t rel_size;             /* main.rel decompressed */
    uint32_t rel_prolog;           /* main.rel's _prolog (absolute) */
} app_boot_info;

/* Loads main.dol and main.rel from the disc into a (open, zeroed). 0, or -1 with a message on stderr. */
int app_boot_load(sim_arena *a, const app_disc *d, app_boot_info *out);
/* The two halves: main.dol and low memory; main.rel placed and linked (its bytes depend on no word the boot writes). */
int app_boot_load_dol(sim_arena *a, const app_disc *d, app_boot_info *out);
int app_boot_load_rel(sim_arena *a, const app_disc *d, app_boot_info *out);

/* main.rel decrypted and decompressed (the module file as the decomp builds it: SHA-1 df989873...), malloc'd. */
uint8_t *app_boot_main_rel(const app_disc *d, uint32_t *size);
/* The game's LZ files (".lz": the header's compressed and plain sizes, little-endian, then LZSS N 4096 F 18
 * threshold 2; sample.rel's fn_18_444, the same as main.rel's loader decodes the bitmaps with) decoded, malloc'd (the
 * plain size in *size_out), or NULL when the header does not fit the bytes. */
uint8_t *app_boot_lz_decode(const uint8_t *src, uint32_t src_size, uint32_t *size_out);

#ifdef __cplusplus
}
#endif
#endif
