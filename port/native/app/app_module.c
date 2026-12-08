/* app_module.c: the SDK's module linker (main.dol OSLink, OSLinkFixed, OSUnlink) natively, for the modules the game
 * loads itself: every fze.*.rel whose code the program holds (sim_fntab_has_module: fze.option.rel, the game's Options,
 * README.md "The game's own controller options"), and fze.title.rel for its logo's fire, which the menu links itself
 * (app_menu.c link_module, port/native/menu/README.md "The title screen"). main.rel is linked by the boot
 * (app_boot.c link_fixed, the same arithmetic).
 *
 * The game reads a module from the disc into its heap and links it (main.rel fn_1_A5AA0: OSLinkFixed when its .bss
 * fits after fixSize in the block it read it into, else OSLink with a .bss of its own), then calls its _prolog through
 * the header. Here, as the SDK's Link does (port/image/relink.py has the same arithmetic): the module joins the module
 * list (OSModuleList at 0x800030C8), the header's offsets become addresses, the sections' offsets become addresses
 * (the .bss the place given), the relocations against main.dol, the module itself and the modules already loaded are
 * applied (the import table's entries for main.dol, main.rel and itself), and the .bss is cleared. With OSLinkFixed
 * the resolved import entries leave the table and fixSize becomes the address it stood for, as app_boot.c's.
 *
 * Natively the module's code is the generated C (simset.OPT, simset.TITLE): the relocations into its .text are applied to bytes
 * nothing runs, and what matters is where its data went. So the module's sections are given to the generated code
 * (sim_mem.h sim_module_section[id], SIM_RELM) and its functions join the function table at its .text
 * (sim_fntab_module): the _prolog's address in the header, the handlers it stores, the tables of its .data the game
 * relocated all reach the native functions. OSUnlink takes the module out of the list, the table and the sections.
 * A module with no generated code (another id) is refused: the game's loader then panics with the module's name.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <string.h>

#include "app_rt.h"
#include "sim_facts.h"

#define MODULE_LIST SIM_MODULE_LIST   /* OSModuleList: head, tail */

static uint32_t r32(uint32_t g) { return app_r32(g); }
static uint16_t r16(uint32_t g) { return app_r16(g); }
static void w32(uint32_t g, uint32_t v) { app_w32(g, v); }
static void w16(uint32_t g, uint16_t v) { app_w16(g, v); }

/* the address of section s of a module already linked (its section table holds addresses, bit 0 the exec flag) */
static uint32_t section_of(uint32_t module, uint32_t s)
{
    if (!module || s >= r32(module + 0x0C))
        return 0;
    return r32(r32(module + 0x10) + 8 * s) & ~1u;
}

/* the module with this id in the module list (0: none) */
static uint32_t loaded(uint32_t id)
{
    for (uint32_t m = r32(MODULE_LIST); m; m = r32(m + 4))
        if (r32(m) == id)
            return m;
    return 0;
}

/* The textures a module's code writes again after their frame is handed over, held at their frame while the module is
 * linked (gfx.h gfx_tex_hold): Aurora reads a frame's textures when it decodes it, after the hand-over, while the
 * console's GPU had read them before the next frame ran; unheld, the picture hung on how far Aurora was behind (two
 * Classic walks of one build differed at the title and at Select Machine: render1 step 6, agent_docs/render1/step6.md).
 * By the module's .bss (its section table's, the decomp's symbols): */
static const struct {
    uint32_t id, off, size;
} HELD[] = {
    {8, 0x20u, 0x200u},     /* title: the logo's fire, two 16 x 16 I8 buffers (lbl_8_bss_20): fn_8_0 seeds the one the
                             * frame before drew, with no flush (menu_titleart.c links this module for Piconet's title) */
    {10, 0x556C0u, 0x400u}, /* sel: Select Machine's warp band, IA8 4 x 128 (lbl_10_bss_55698 + 0x28): fn_10_12E34
                             * fills it at its draw each frame */
};
static void held_textures(uint32_t module, int on)
{
    const uint32_t id = r32(module), bss = section_of(module, *app_g(module + 0x33));
    for (unsigned k = 0; bss && k < sizeof HELD / sizeof HELD[0]; k++)
        if (HELD[k].id == id) {
            if (on)
                gfx_tex_hold(bss + HELD[k].off, HELD[k].size);
            else
                gfx_tex_unhold(bss + HELD[k].off, HELD[k].size);
        }
}

static int link_module(uint32_t base, uint32_t bss, int fixed, const char *how)
{
    const uint32_t id = r32(base), nsec = r32(base + 0x0C), sec_off = r32(base + 0x10), imp_off = r32(base + 0x28),
                   imp_size = r32(base + 0x2C), version = r32(base + 0x1C), bss_size = r32(base + 0x20);
    if (version < 1 || version > 3 || nsec > 32) {
        app_say("%s: the module at 0x%08X is no module (version %u, %u sections)", how, base, version, nsec);
        return 0;
    }
    if (id < 2 || !SIM_MODULE_ROW_FREE(id) || !sim_fntab_has_module(id)) {
        app_say("%s: module %u at 0x%08X has no native code (the generator takes in simset.MODULE_NUMBER's)", how, id, base);
        void app_original_unsupported(uint32_t id);
        app_original_unsupported(id);   /* (the original game: told, then Piconet again; app_original.c) */
        return 0;
    }
    if (loaded(id)) {
        app_say("%s: module %u is linked already", how, id);
        return 0;
    }
    uint32_t sec_addr[32] = {0};
    for (uint32_t i = 0; i < nsec; i++) {
        const uint32_t off = r32(base + sec_off + 8 * i), size = r32(base + sec_off + 8 * i + 4);
        sec_addr[i] = (off & ~1u) ? base + (off & ~1u) : (size ? bss : 0);
    }
    /* the relocations, by the file's offsets (before the header's become addresses): against main.dol (0), the module
     * itself and the modules in the list; another's stay in the table for when it comes (none here) */
    for (uint32_t k = 0; k < imp_size / 8; k++) {
        const uint32_t target = r32(base + imp_off + 8 * k), off0 = r32(base + imp_off + 8 * k + 4);
        const uint32_t exporter = target == 0 || target == id ? 0 : loaded(target);
        if (target != 0 && target != id && !exporter)
            continue;
        uint32_t off = off0, where = 0;
        for (;;) {
            const uint32_t r = base + off;
            const uint16_t skip = r16(r);
            const uint8_t type = *app_g(r + 2), sec = *app_g(r + 3);
            const uint32_t addend = r32(r + 4);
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
            const uint32_t S = target == 0 ? 0 : target == id ? sec_addr[sec] : section_of(exporter, sec);
            const uint32_t sym = S + addend, P = base + where, w = base + where;
            switch (type) {
            case 1: w32(w, sym); break;                                                       /* ADDR32 */
            case 2: w32(w, (r32(w) & ~0x03FFFFFCu) | (sym & 0x03FFFFFCu)); break;              /* ADDR24 */
            case 3: case 4: w16(w, (uint16_t)sym); break;                                     /* ADDR16, _LO */
            case 5: w16(w, (uint16_t)(sym >> 16)); break;                                     /* ADDR16_HI */
            case 6: w16(w, (uint16_t)((sym + 0x8000) >> 16)); break;                          /* ADDR16_HA */
            case 7: case 8: case 9: w32(w, (r32(w) & ~0xFFFCu) | (sym & 0xFFFCu)); break;    /* ADDR14 */
            case 10: w32(w, (r32(w) & ~0x03FFFFFCu) | ((sym - P) & 0x03FFFFFCu)); break;     /* REL24 */
            case 11: case 12: case 13: w32(w, (r32(w) & ~0xFFFCu) | ((sym - P) & 0xFFFCu)); break; /* REL14 */
            default:
                app_say("%s: module %u: relocation type %u at +0x%X", how, id, type, where);
                return 0;
            }
        }
    }
    /* the header: offsets made addresses (sectionInfoOffset, nameOffset, impOffset, relOffset, the section table,
     * prolog/epilog/unresolved from their sections), the .bss section noted */
    for (uint32_t i = 0; i < nsec; i++) {
        const uint32_t off = r32(base + sec_off + 8 * i), size = r32(base + sec_off + 8 * i + 4);
        if (off & ~1u)
            w32(base + sec_off + 8 * i, base + off);
        else if (size)
            w32(base + sec_off + 8 * i, bss);
    }
    w32(base + 0x10, base + sec_off);
    if (r32(base + 0x14))
        w32(base + 0x14, base + r32(base + 0x14));
    for (uint32_t k = 0; k < imp_size / 8; k++)
        w32(base + imp_off + 8 * k + 4, base + r32(base + imp_off + 8 * k + 4));
    w32(base + 0x24, base + r32(base + 0x24));
    w32(base + 0x28, base + imp_off);
    if (fixed) {
        /* the import entries resolved here leave the table, the others close up at its front; fixSize becomes the
         * address it stood for (app_boot.c's, from a dump of the recomp's boot) */
        uint32_t kept = 0;
        for (uint32_t k = 0; k < imp_size / 8; k++) {
            const uint32_t t = r32(base + imp_off + 8 * k);
            if (t == 0 || t == id || loaded(t))
                continue;
            if (kept != k)
                memmove(app_g(base + imp_off + 8 * kept), app_g(base + imp_off + 8 * k), 8);
            kept++;
        }
        w32(base + 0x2C, 8 * kept);
        if (version >= 3)
            w32(base + 0x48, base + r32(base + 0x48));
    }
    for (int i = 0; i < 3; i++) {
        const uint8_t s = *app_g(base + 0x30 + i);
        if (s)
            w32(base + 0x34 + 4 * i, (r32(base + sec_off + 8 * s) & ~1u) + r32(base + 0x34 + 4 * i));
    }
    for (uint32_t i = 0; i < nsec; i++)
        if (sec_addr[i] == bss && bss)
            *app_g(base + 0x33) = (uint8_t)i;
    /* the module list: at its tail */
    const uint32_t tail = r32(MODULE_LIST + 4);
    w32(base + 4, 0);
    w32(base + 8, tail);
    if (tail)
        w32(tail + 4, base);
    else
        w32(MODULE_LIST, base);
    w32(MODULE_LIST + 4, base);
    if (bss && bss_size)
        memset(app_g(bss), 0, bss_size);
    gfx_mem_written(base, 0x4C);
    /* the generated code's view of it */
    for (uint32_t k = 0; k < 32; k++)
        sim_module_section[id][k] = k < nsec ? sec_addr[k] : 0;
    if (sim_fntab_module(id, sec_addr[1]) != 0)
        app_fail("%s: module %u's functions do not fit the function table", how, id);
    held_textures(base, 1);
    app_say("%s: module %u linked at 0x%08X (.text 0x%08X, .data 0x%08X, .bss 0x%08X)", how, id, base, sec_addr[1],
            sec_addr[5], bss);
    return 1;
}

int32_t OSLink(uintptr_t module, uintptr_t bss) { return link_module(app_ga(module), app_ga(bss), 0, "OSLink"); }
int32_t OSLinkFixed(uintptr_t module, uintptr_t bss) { return link_module(app_ga(module), app_ga(bss), 1, "OSLinkFixed"); }

int32_t OSUnlink(uintptr_t module)
{
    const uint32_t m = app_ga(module), id = r32(m);
    if (!m || loaded(id) != m)
        return 0;
    held_textures(m, 0);
    const uint32_t next = r32(m + 4), prev = r32(m + 8);
    if (prev)
        w32(prev + 4, next);
    else
        w32(MODULE_LIST, next);
    if (next)
        w32(next + 8, prev);
    else
        w32(MODULE_LIST + 4, prev);
    w32(m + 4, 0);
    w32(m + 8, 0);
    if (SIM_MODULE_ROW_FREE(id)) {
        memset(sim_module_section[id], 0, sizeof sim_module_section[id]);
        sim_fntab_module(id, 0);
    }
    app_say("OSUnlink: module %u at 0x%08X unlinked", id, m);
    return 1;
}
