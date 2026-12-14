/* menu_titleart.c: the game's own title screen art on the title view (README.md "The title screen"): F-ZERO GX's logo,
 * its PRESS START and its copyright lines, read from the player's disc and drawn where and as the game's title draws
 * them. Nothing of it is ours and nothing of it is shipped: the pictures are the disc's bitmap files, found by the game's
 * own table.
 *
 * [code] decomp 15729eaa, src/rel/title/title.c fn_8_1C90 (the title module fze.title.rel, the "title" sub-mode's frame;
 * the native program does not have that module) and its .rodata 0x0-0x34 (on the disc: 320, 362, 1, 0, ..., 120, 2,
 * 0.75, 3, 16, 464, 0.01). Each frame it queues four font packets (main.rel font.c fn_1_4F734), which the font queue
 * (fn_1_4FD64) draws far to near (qsort by the packet's z, fn_1_4E0A4) in the game's 640 x 480 screen (fn_1_4EDAC's
 * ortho), each the picture's texels times white (draw_reset's TEV: TEXC x C0, TEXA x A0):
 *   - 0x0302 (bitmap group 3, picture 2: the logo's white surround, I8 584 x 128) at x 320 y 120, z 3, alpha 0.75,
 *     flags 6 (fn_1_4EDAC: (flags & 3) 2 = centred across, (flags >> 2 & 3) 1 = the top on y);
 *   - 0x0300 (group 3, picture 0: the logo, RGB5A3 584 x 128) at the same place, z 2, alpha 1, with fn_8_0 as its draw
 *     callback (flag 0x4000000): a 16 x 16 fire texture the title module animates each frame and subtracts from the
 *     logo's red letters (where red > blue). That callback is the title module's code, generated and linked: below (README.md
 *     "The logo's fire");
 *   - 0x0102 (group 1, picture 2, RGB5A3 324 x 96) cut to its fourth row (fn_1_51678(.., 0, 3 x 24, 324, 24): "PRESS
 *     START/PAUSE") at x 320 y 362, z 1, flags 6, drawn only while the game's frame count (lbl_801A66A0) & 0x18 is not 0
 *     (24 frames of every 32);
 *   - 0x0100 (group 1, picture 0, RGB5A3 248 x 48) cut to (0, 0, 250, 34) (the two copyright lines) at x 16 y 464,
 *     z 0.01, flags 13 (left on x, the bottom on y), in the left Wide Screen group (fn_1_52070(96)); the others are in
 *     the centre group (fn_1_52070(320)).
 * Bitmap groups 1 and 3 are main.rel .data 0xFCD4's records 1 and 3 (0x28 bytes: +4 the file's name in each of nine
 * languages, by lbl_801A66B4), on a US disc bmp_e/bmp_adv.tpl.lz and bmp_e/bmp_advgc.tpl.lz. The game's bitmap loader
 * (bitmap.c fn_1_47AD4) reads one whole, LZ-decoded (fn_1_12F78), and reads it as: +0 the count, +4 16 bytes a
 * picture (+0 the format, +4 the texels' offset from the file's start, +8 width, +A height); a picture with format
 * flag 0x100 or no size gets no texture object.
 *
 * The screen: the menu's 2D space is the game's 640 x 480 laid over the whole picture (menu_gx_2d's ortho), so on a
 * wider picture each game unit is wider than it is tall. The art keeps its true shape (titleaspect, 2026-11-15; the
 * owner: "The F-ZERO GX logo on the title screen is stretched to fit the 16:9"): as the game's Wide Screen draws a
 * group's packet (fn_1_4EDAC: x squeezed by 0.75 about the group's anchor, fn_1_52070's 320 for the centre group, 96 for
 * the left; port/core/src/hud_move.cpp SQUEEZE), x is squeezed about its group's anchor by 4:3 over the picture's
 * shape: 0.75 at 16:9, the game's own number, and 1 (as drawn on a 4:3 TV) at 4:3. Centred pieces stay centred; the
 * copyright keeps the game's Wide Screen place (its left edge at 36 of the 640). The game's sizes stay on y.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "sim_image.h"
#include "sim_mem.h"
#include "gfx.h"
#include "menu.h"
#include "menu_internal.h"
#include "menu_gx.h"
#include "menu_pres.h"
#include "menu_titleart.h"

uint8_t *(*menu_game_file)(const char *path, uint32_t *size);

#define BITMAPS SIM_DATA(0xFCD4)      /* lbl_1_data_FCD4: the bitmap groups' records, 0x28 bytes each */
#define LANGUAGE 0x801A66B4u          /* lbl_801A66B4: the game's language, the name's index in a record */
enum { GROUP_ADV = 1, GROUP_ADVGC = 3, RECORD = 0x28, LANGUAGES = 9 };

static struct {
    int tried;
    menu_gx_image logo, surround, prompt, copyright;
    int prompt_w, prompt_h, copyright_w, copyright_h;
} A;

/* a group's file name, by the game's language (the record's +4 + 4 x language), into out; 0 or -1 */
static int group_name(int group, char *out, size_t n)
{
    uint32_t lang = sim_g32(LANGUAGE);
    if (lang >= LANGUAGES)
        lang = 0;
    const uint32_t p = sim_g32(BITMAPS + (uint32_t)group * RECORD + 4 + 4 * lang);
    if (!p)
        return -1;
    size_t i = 0;
    for (; i + 1 < n; i++) {
        const char c = *(const char *)sim_host(p + (uint32_t)i);
        if (!c)
            break;
        out[i] = c;
    }
    out[i] = 0;
    return i > 0 && i + 1 < n ? 0 : -1;
}

/* a disc file's bytes in the host (the caller frees them): ours to read, never put in the game's memory (the owner's
 * rule, 2026-11-15) */
static uint8_t *disc_file(const char *name, uint32_t *size)
{
    if (!menu_game_file)
        return 0;
    char path[100];
    snprintf(path, sizeof path, "/%s", name);
    uint32_t n = 0;
    uint8_t *bytes = menu_game_file(path, &n);
    if (!bytes || n < 8) {
        free(bytes);
        fprintf(stderr, "menu: the disc's art: %s is not on the disc\n", name);
        return 0;
    }
    *size = n;
    return bytes;
}

/* a game module whole into presentation memory (kept for good): its guest address, 0 when it is not there. Only for
 * the game's own code: native OSLink links the module where it lies and the GPU reads its textures from there */
static uint32_t disc_module(const char *name, uint32_t *size)
{
    uint32_t n = 0;
    uint8_t *bytes = disc_file(name, &n);
    if (!bytes)
        return 0;
    const uint32_t at = pres_alloc(n);
    if (!at) {
        free(bytes);
        fprintf(stderr, "menu: the disc's art: no room for %s (%u bytes)\n", name, n);
        return 0;
    }
    memcpy(sim_host(at), bytes, n);
    free(bytes);
    gfx_mem_written(at, n);
    *size = n;
    return at;
}

/* a group's file (the bitmap groups' records, by the game's language) */
static uint8_t *group_file(int group, uint32_t *size)
{
    char name[96];
    return group_name(group, name, sizeof name) == 0 ? disc_file(name, size) : 0;
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
/* picture i of a file read as fn_1_47AD4 reads it, copied into an image of ours (menu_gx_image_copy); 0 when the file
 * has no such picture or it is not drawable */
static menu_gx_image picture(const uint8_t *file, uint32_t size, uint32_t i, int *w, int *h)
{
    if (!file || 4 + 16 * (i + 1) > size || be32(file) <= i)
        return 0;
    const uint8_t *hd = file + 4 + 16 * i;
    const uint32_t fmt = be32(hd), off = be32(hd + 4);
    const int pw = hd[8] << 8 | hd[9], ph = hd[10] << 8 | hd[11];
    if ((fmt & 0x100) || pw == 0 || ph == 0 || off >= size)
        return 0;
    if (w)
        *w = pw;
    if (h)
        *h = ph;
    const int was = menu_gx_image_owner(MENU_GX_OWN_TITLE);
    const menu_gx_image im = menu_gx_image_copy(file + off, size - off, pw, ph, (int)(fmt & 0x1F), 0);
    menu_gx_image_owner(was);
    return im;
}

menu_gx_image title_art_picture(const char *name, uint32_t index, int *w, int *h)
{
    uint32_t n = 0;
    uint8_t *file = disc_file(name, &n);
    if (!file)
        return 0;
    const menu_gx_image im = picture(file, n, index, w, h);
    free(file);
    return im;
}

int title_art_load(void)
{
    if (A.tried)
        return A.logo ? 0 : -1;
    A.tried = 1;
    uint32_t n1 = 0, n3 = 0;
    uint8_t *adv = group_file(GROUP_ADV, &n1), *advgc = group_file(GROUP_ADVGC, &n3);
    int lw = 0, lh = 0, sw = 0, sh = 0;
    A.logo = picture(advgc, n3, 0, &lw, &lh);
    A.surround = picture(advgc, n3, 2, &sw, &sh);
    A.prompt = picture(adv, n1, 2, &A.prompt_w, &A.prompt_h);
    A.copyright = picture(adv, n1, 0, &A.copyright_w, &A.copyright_h);
    free(adv), free(advgc);                            /* (the pictures are copied: the files are not kept) */
    /* the game's own sizes (fn_8_1C90 draws them so): a picture of another size is a disc we do not know */
    if (A.logo && (lw != 584 || lh != 128))
        menu_gx_image_free(A.logo), A.logo = 0;
    if (A.surround && (sw != 584 || sh != 128))
        menu_gx_image_free(A.surround), A.surround = 0;
    if (A.prompt && (A.prompt_w != 324 || A.prompt_h != 96))
        menu_gx_image_free(A.prompt), A.prompt = 0;
    if (A.copyright && (A.copyright_w != 248 || A.copyright_h != 48))
        menu_gx_image_free(A.copyright), A.copyright = 0;
    fprintf(stderr, "menu: the title's art from the disc: logo %s, PRESS START %s, copyright %s\n", A.logo ? "yes" : "no",
            A.prompt ? "yes" : "no", A.copyright ? "yes" : "no");
    return A.logo ? 0 : -1;
}

/* a picture's rectangle of the game's screen (x0 y0 x1 y1, game units) onto the menu's 2D space (W x H over the whole
 * picture): the centre group (left 0) or the left group (left 1), x squeezed about the group's anchor by `squeeze` (the
 * game's Wide Screen, fn_1_4EDAC), then `scale` times the game's size about the picture's middle (the left group's x
 * about its left edge) */
static void place(const float g[4], int left, float squeeze, float scale, float W, float H, float o[4])
{
    const float anchor = left ? 96.0f : 320.0f, ux = W / 640.0f * scale, uy = H / 480.0f * scale;
    for (int k = 0; k < 4; k += 2) {
        const float x = anchor + (g[k] - anchor) * squeeze;
        o[k] = left ? x * ux : 0.5f * W + (x - 320.0f) * ux;
        o[k + 1] = 0.5f * H + (g[k + 1] - 240.0f) * uy;
    }
}

/* ---- the logo's fire (README.md "The title screen"): the title module's own code and data. fn_8_0 is fze.title.rel's
 * function as the generator makes it from the decomp (simset.TITLE); its .bss (the fire's 16 x 16 I8 texture, two
 * buffers at 0x20, and their switch at 0xC) is the module's, read from the disc and linked as the game's loader links it
 * (menu_link_module: the SDK's OSLink natively, app_module.c), in presentation memory. Its .text is never run. ---- */
extern void fn_8_0(void);                 /* the logo packet's draw callback: the fire stepped once, its TEV stages */
int (*menu_link_module)(uint32_t module, uint32_t bss);
enum { TITLE_MODULE = 8, FIRE_AT = 0xC, FIRE_END = 0x224 };   /* .bss lbl_8_bss_C .. the end of lbl_8_bss_20 */
static struct {
    int tried, ok;
    uint32_t bss;
    uint32_t sections[32];                /* the module's sections as linked (sim_module_section's row) */
    uint64_t frame;                       /* the display copy the fire was last stepped for (+1; 0 none) */
    uint8_t before[FIRE_END - FIRE_AT];   /* the fire as it stood before that step */
} F;

static int fire_link(void)
{
    if (F.tried)
        return F.ok;
    F.tried = 1;
    uint32_t n = 0;
    const uint32_t m = menu_link_module ? disc_module("fze.title.rel", &n) : 0;
    if (!m || n < 0x4C || sim_g32(m) != TITLE_MODULE || sim_g32(m + 0x20) < FIRE_END) {
        fprintf(stderr, "menu: the title's art: no title module (the logo without its fire)\n");
        return 0;
    }
    F.bss = pres_alloc(sim_g32(m + 0x20));
    if (!F.bss || !menu_link_module(m, F.bss)) {
        fprintf(stderr, "menu: the title's art: the title module is not linked (the logo without its fire)\n");
        return 0;
    }
    memcpy(F.sections, sim_module_section[TITLE_MODULE], sizeof F.sections);
    /* The fire's two 16 x 16 buffers (lbl_8_bss_20) are held at their frame by the link itself (app_module.c HELD, gfx.h
     * gfx_tex_hold), as the game's own title module's are in Classic: each step writes its seed rows into the buffer the
     * frame before drew (fn_8_0: lbl_8_bss_20 at fire_texel_offset(.., lbl_8_bss_C)), with no flush, while Aurora may
     * still be reading that frame; on the console the GPU had drawn it before the next frame ran */
    F.ok = 1;
    return 1;
}

/* The time base fn_8_0 reads for its seed (app-sites.tsv: its OSGetTick() & 7 picks the row's hot columns). The game
 * reads the console's time base (40.5 MHz, 675675 ticks a field) there, whose low bits are as good as random from one
 * frame to the next. The program's OSGetTick is the race's virtual clock: it moves by 40 at each read (a multiple of 8:
 * the same columns every frame, and the fire stood still in two alternating pictures), and reading it from the menu
 * would move the race's clock. So the fire reads the menu's clock in the time base's units, a sixtieth of a second
 * counted as the console's field (seconds x 60 x 675675): the host's time when playing; in a script's or a lockstep
 * test's fixed steps (two runs draw the same fire) the low bits still move each frame (seconds x 40.5 MHz would not: a
 * script's 1/60 s is 675000 ticks, a multiple of 8, and the fire stood still). One value a frame: a model of the ticks
 * the console's loop takes between reads (17 a column, tried) put the hot columns all on or all off together and
 * blackened the letters every eighth frame; one value gives the columns c and c + 8, moving from frame to frame. */
static double s_clock;
void title_art_clock(double seconds) { s_clock = seconds; }
uint32_t menu_time_base(void);
uint32_t menu_time_base(void) { return (uint32_t)(uint64_t)(s_clock * (60.0 * 675675.0) + 0.5); }

/* the callback, as the game's font queue runs it for the logo's packet: once a game frame (a display copy) the fire
 * steps; a second logo in the same frame (the title's and the main page's) runs it again from the state before, so
 * the fire never steps faster than the game's 60 a second. The pictures between two frames at high refresh are
 * Aurora's redraws of the frame's own draws: they run nothing. */
static void fire(void)
{
    gfx_counts c;
    gfx_get_counts(&c);
    uint8_t *state = sim_host(F.bss + FIRE_AT);
    if (F.frame == c.xfb_copies + 1)
        memcpy(state, F.before, sizeof F.before);
    else
        memcpy(F.before, state, sizeof F.before), F.frame = c.xfb_copies + 1;
    /* the module's sections where fn_8_0 reads them: sim_module_section is each instance's own (its arena's instance page, sim_mem.h),
     * and the module was linked once, in the race that ran when the logo was first drawn. A race after a course switch
     * had the row empty, and fn_8_0 wrote its fire to guest 0 + 0xF0 (the owner's crash, 2026-11-15, the first step
     * after the cut on the main page). The module and its .bss are presentation memory, the same in every instance:
     * the row is put in for the call and the instance's own put back */
    uint32_t own[32];
    memcpy(own, sim_module_section[TITLE_MODULE], sizeof own);
    memcpy(sim_module_section[TITLE_MODULE], F.sections, sizeof F.sections);
    fn_8_0();
    memcpy(sim_module_section[TITLE_MODULE], own, sizeof own);
}

/* the logo (group 3, picture 0) with its fire when the title module is there */
static void logo_rect(float x0, float y0, float x1, float y1, const float uv[4], uint32_t tint)
{
    menu_gx_image_rect_with(x0, y0, x1, y1, A.logo, uv, tint, fire_link() ? fire : 0);
}

static uint32_t white(float a)
{
    a = a < 0 ? 0 : a > 1 ? 1 : a;
    return 0xFFFFFF00u | (uint32_t)(a * 255.0f + 0.5f);
}

void title_art_draw(float show, long frame, float scale, float aspect)
{
    if ((!A.logo && !A.prompt && !A.copyright) || menu_gx_mask_pass || !(show > 0.002f))
        return;
    const float W = (float)menu_gx_efb_width(), H = (float)menu_gx_efb_height();
    float r[4];
    /* 4:3 over the picture's shape; a picture narrower than 4:3 (none the program makes) is drawn as 4:3 */
    const float squeeze = aspect > 4.0f / 3.0f ? (4.0f / 3.0f) / aspect : 1.0f;
    menu_gx_2d();
    /* far to near, as the font queue sorts them: the surround (z 3), the logo (z 2), PRESS START (z 1), the copyright
     * (z 0.01) */
    const float logo[4] = {320.0f - 292.0f, 120.0f, 320.0f + 292.0f, 248.0f};
    if (A.logo && A.surround) {
        place(logo, 0, squeeze, scale, W, H, r);
        menu_gx_image_rect(r[0], r[1], r[2], r[3], A.surround, 0, white(0.75f * show));
    }
    if (A.logo) {
        place(logo, 0, squeeze, scale, W, H, r);
        logo_rect(r[0], r[1], r[2], r[3], 0, white(show));
    }
    if (A.prompt && (frame & 0x18) != 0) {
        const float row = (float)A.prompt_h / 4.0f;     /* fn_8_1C90: the fourth of four rows */
        const float g[4] = {320.0f - 0.5f * (float)A.prompt_w, 362.0f, 320.0f + 0.5f * (float)A.prompt_w, 362.0f + row};
        const float uv[4] = {0, 3.0f * row / (float)A.prompt_h, 1, 4.0f * row / (float)A.prompt_h};
        place(g, 0, squeeze, scale, W, H, r);
        menu_gx_image_rect(r[0], r[1], r[2], r[3], A.prompt, uv, white(show));
    }
    if (A.copyright) {
        const float g[4] = {16.0f, 464.0f - 34.0f, 16.0f + 250.0f, 464.0f};
        const float uv[4] = {0, 0, 250.0f / (float)A.copyright_w, 34.0f / (float)A.copyright_h};
        place(g, 1, squeeze, scale, W, H, r);
        menu_gx_image_rect(r[0], r[1], r[2], r[3], A.copyright, uv, white(show));
    }
    menu_gx_3d();
}

float title_art_prompt_bottom(float scale)
{
    return 0.5f + (362.0f + 24.0f - 240.0f) / 480.0f * scale;   /* PRESS START's lower edge, a share of the picture */
}

int title_art_prompt(void) { return A.prompt != 0; }

int title_art_logo(void) { return A.logo != 0; }

void title_art_logo_rect(float x0, float y0, float x1, float y1, float show)
{
    if (!A.logo || menu_gx_mask_pass || !(show > 0.002f))
        return;
    if (A.surround)   /* as fn_8_1C90: the surround (z 3) at 0.75 under the logo (z 2) */
        menu_gx_image_rect(x0, y0, x1, y1, A.surround, 0, white(0.75f * show));
    logo_rect(x0, y0, x1, y1, 0, white(show));
}

/* ---- the course select's venue pictures (the online vote's cards): bmp_e/stg/bmp_stg_VEN.tpl, read as the game's
 * bitmap loader reads a file (above), picture 0: CMPR 640 x 480, the picture between black bars 44 rows high above and
 * below (the launcher's DiscArt.Venue and WithoutBars; the same rows in all thirteen). Which venue a course shows is
 * the launcher's DiscArt.Venues map (the story's chapters at a cup venue by its picture, chapter 8 by its own). ---- */
static const struct { int course; const char *venue; } VENUES[] = {
    {1, "stg/bmp_stg_mut"}, {3, "stg/bmp_stg_mut"}, {36, "stg/bmp_stg_mut"}, {5, "stg/bmp_stg_tow"},
    {21, "stg/bmp_stg_tow"}, {31, "stg/bmp_stg_tow"}, {7, "stg/bmp_stg_por"}, {13, "stg/bmp_stg_por"},
    {33, "stg/bmp_stg_por"}, {8, "stg/bmp_stg_lig"}, {9, "stg/bmp_stg_lig"}, {34, "stg/bmp_stg_lig"},
    {10, "stg/bmp_stg_for"}, {11, "stg/bmp_stg_for"}, {35, "stg/bmp_stg_for"}, {14, "stg/bmp_stg_big"},
    {27, "stg/bmp_stg_big"}, {15, "stg/bmp_stg_fir"}, {17, "stg/bmp_stg_fir"}, {16, "stg/bmp_stg_cas"},
    {29, "stg/bmp_stg_cas"}, {24, "stg/bmp_stg_ele"}, {25, "stg/bmp_stg_san"}, {26, "stg/bmp_stg_san"},
    {28, "stg/bmp_stg_rai"}, {32, "stg/bmp_stg_met"}, {39, "stg/bmp_stg_cas"}, {43, "stg/bmp_stg_mut"},
    {44, "sstg/bmp_sstg_sto08"}, {45, "stg/bmp_stg_rai"}, {-1, "stg/bmp_stg_com"},   /* -1: Random course */
};
/* Our copy, in our own memory (the owner's rule, 2026-11-15 19:10: our art never in the game's heaps or arena): the
 * file is read into the host, its picture decoded, halved (320 x 196, the bars cut off) and coded again as CMPR into a
 * menu_gx image of 320 x 200 (32000 bytes; the card shows it about 400 pixels wide at most). Kept only while a vote
 * or Course & Music shows (title_art_venues_release at the vote's end and once the picker is gone, mpk_hidden); each
 * image's block (program memory since native/hostdraw) is given back when it is freed (menu_gx_image_free). Until 2026-11-16 a freed
 * image kept its block for a later image that fit, and another image's could not be had: the menu's resampled icons
 * and these took new blocks of pres_take's 5 MiB, never given back, and a long session ran out ("pres: no block of
 * 31 KiB": this picture).
 * (The first version read each whole file, 150 KiB, into the presentation heap with pres_alloc and kept all fourteen
 * for good: 2.1 MiB of the heap the Garage's car loads take from; at 366 KiB left a course switch's car swap failed
 * an allocation in the game's loader, which wrote through it: the owner's crash of 2026-11-15.) */
#define VENUE_KEPT 8
#define VW 320
#define VH 196                    /* the picture's 392 rows between the bars, halved */
#define VH_TILED 200              /* CMPR's 8-row tiles */
static struct { const char *venue; menu_gx_image im; double used; } s_venue[VENUE_KEPT];
#define VENUE_IDLE 0.1            /* a slot not drawn this long gives its block to another venue (Course & Music's list) */

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static void rgb565(uint16_t c, int *o)
{
    o[0] = (c >> 11 & 31) * 255 / 31, o[1] = (c >> 5 & 63) * 255 / 63, o[2] = (c & 31) * 255 / 31;
}
/* a CMPR picture (GX's tiles of 8 x 8, each four 4 x 4 blocks) into RGB, rows y0 .. y0 + h */
static void cmpr_decode(const uint8_t *t, int w, int y0, int h, uint8_t *rgb)
{
    const int across = (w + 7) / 8;
    for (int ty = y0 / 8; ty * 8 < y0 + h; ty++)
        for (int tx = 0; tx < across; tx++)
            for (int b = 0; b < 4; b++) {
                const uint8_t *k = t + ((size_t)(ty * across + tx) * 4 + (size_t)b) * 8;
                const uint16_t c0 = be16(k), c1 = be16(k + 2);
                int pal[4][3];
                rgb565(c0, pal[0]), rgb565(c1, pal[1]);
                for (int i = 0; i < 3; i++)
                    if (c0 > c1)
                        pal[2][i] = (2 * pal[0][i] + pal[1][i]) / 3, pal[3][i] = (pal[0][i] + 2 * pal[1][i]) / 3;
                    else
                        pal[2][i] = (pal[0][i] + pal[1][i]) / 2, pal[3][i] = 0;
                for (int r = 0; r < 4; r++)
                    for (int c = 0; c < 4; c++) {
                        const int x = tx * 8 + (b & 1) * 4 + c, y = ty * 8 + (b >> 1) * 4 + r;
                        if (y < y0 || y >= y0 + h || x >= w)
                            continue;
                        const int *v = pal[k[4 + r] >> (6 - 2 * c) & 3];
                        uint8_t *o = rgb + ((size_t)(y - y0) * (size_t)w + (size_t)x) * 3;
                        o[0] = (uint8_t)v[0], o[1] = (uint8_t)v[1], o[2] = (uint8_t)v[2];
                    }
            }
}
static uint16_t to565(const int *c) { return (uint16_t)((c[0] * 31 + 127) / 255 << 11 | (c[1] * 63 + 127) / 255 << 5 | (c[2] * 31 + 127) / 255); }
/* RGB (w x h, h a multiple of 8) into CMPR tiles: each 4 x 4 block between its box's corners, four colours */
static void cmpr_encode(const uint8_t *rgb, int w, int h, uint8_t *t)
{
    const int across = w / 8;
    for (int ty = 0; ty < h / 8; ty++)
        for (int tx = 0; tx < across; tx++)
            for (int b = 0; b < 4; b++) {
                uint8_t *k = t + ((size_t)(ty * across + tx) * 4 + (size_t)b) * 8;
                int lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0};
                const uint8_t *px[16];
                for (int r = 0; r < 4; r++)
                    for (int c = 0; c < 4; c++) {
                        const int x = tx * 8 + (b & 1) * 4 + c, y = ty * 8 + (b >> 1) * 4 + r;
                        px[r * 4 + c] = rgb + ((size_t)y * (size_t)w + (size_t)x) * 3;
                        for (int i = 0; i < 3; i++)
                            lo[i] = px[r * 4 + c][i] < lo[i] ? px[r * 4 + c][i] : lo[i],
                            hi[i] = px[r * 4 + c][i] > hi[i] ? px[r * 4 + c][i] : hi[i];
                    }
                uint16_t c0 = to565(hi), c1 = to565(lo);
                if (c0 < c1) {
                    const uint16_t s = c0;
                    c0 = c1, c1 = s;
                }
                k[0] = (uint8_t)(c0 >> 8), k[1] = (uint8_t)c0, k[2] = (uint8_t)(c1 >> 8), k[3] = (uint8_t)c1;
                int pal[4][3];
                rgb565(c0, pal[0]), rgb565(c1, pal[1]);
                for (int i = 0; i < 3; i++)   /* (c0 == c1: the three-colour mode, every index 0) */
                    pal[2][i] = (2 * pal[0][i] + pal[1][i]) / 3, pal[3][i] = (pal[0][i] + 2 * pal[1][i]) / 3;
                for (int r = 0; r < 4; r++) {
                    uint8_t row = 0;
                    for (int c = 0; c < 4; c++) {
                        int best = 0, bd = 1 << 30;
                        for (int q = 0; q < (c0 == c1 ? 1 : 4); q++) {
                            int d = 0;
                            for (int i = 0; i < 3; i++)
                                d += (px[r * 4 + c][i] - pal[q][i]) * (px[r * 4 + c][i] - pal[q][i]);
                            if (d < bd)
                                bd = d, best = q;
                        }
                        row |= (uint8_t)(best << (6 - 2 * c));
                    }
                    k[4 + r] = row;
                }
            }
}
/* the venue's file from the disc into the host, its picture 0 checked (CMPR 640 x 480), our small copy made */
static double wall_s(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
static menu_gx_image venue_copy(const char *venue)
{
    const double t0 = wall_s();
    char path[100];
    snprintf(path, sizeof path, "/bmp_e/%s.tpl", venue);
    uint32_t n = 0;
    uint8_t *f = menu_game_file ? menu_game_file(path, &n) : 0;
    menu_gx_image im = 0;
    if (f && n >= 20 && (f[0] << 24 | f[1] << 16 | f[2] << 8 | f[3]) >= 1) {
        const uint32_t fmt = (uint32_t)(f[4] << 24 | f[5] << 16 | f[6] << 8 | f[7]) & 0xFFFF;
        const uint32_t off = (uint32_t)(f[8] << 24 | f[9] << 16 | f[10] << 8 | f[11]);
        const int w = be16(f + 12), h = be16(f + 14);
        if (fmt == 14 && w == 640 && h == 480 && (uint64_t)off + 640u * 480u / 2u <= n) {
            uint8_t *full = malloc((size_t)640 * 392 * 3), *half = calloc((size_t)VW * VH_TILED * 3, 1);
            uint8_t *tiles = malloc((size_t)VW * VH_TILED / 2);
            if (full && half && tiles) {
                cmpr_decode(f + off, 640, 44, 392, full);
                for (int y = 0; y < VH_TILED; y++)
                    for (int x = 0; x < VW; x++)
                        for (int i = 0; i < 3; i++) {
                            const int yy = y < VH ? y : VH - 1;   /* (the tiles' last rows: the picture's last, again) */
                            const uint8_t *a = full + ((size_t)(2 * yy) * 640 + (size_t)(2 * x)) * 3 + i;
                            half[((size_t)y * VW + (size_t)x) * 3 + (size_t)i] =
                                (uint8_t)((a[0] + a[3] + a[640 * 3] + a[640 * 3 + 3] + 2) / 4);
                        }
                cmpr_encode(half, VW, VH_TILED, tiles);
                const int was = menu_gx_image_owner(MENU_GX_OWN_VENUES);
                im = menu_gx_image_copy(tiles, (uint32_t)VW * VH_TILED / 2, VW, VH_TILED, 14, 0);
                menu_gx_image_owner(was);
            }
            free(full), free(half), free(tiles);
        }
    }
    free(f);
    fprintf(stderr, "menu: the course select's picture bmp_e/%s.tpl: %s in %.1f ms\n", venue, im ? "copied (320 x 196, CMPR, ours)" : "none",
            (wall_s() - t0) * 1000.0);
    return im;
}

menu_gx_image title_art_venue(int course, float uv[4])
{
    const char *venue = 0;
    for (size_t i = 0; i < sizeof VENUES / sizeof VENUES[0]; i++)
        if (VENUES[i].course == course)
            venue = VENUES[i].venue;
    if (!venue)
        return 0;
    uv[0] = 0, uv[1] = 0, uv[2] = 1, uv[3] = (float)VH / VH_TILED;
    int slot = -1;
    for (int i = 0; i < VENUE_KEPT; i++)
        if (s_venue[i].venue == venue) {
            s_venue[i].used = s_clock;
            return s_venue[i].im;
        } else if (slot < 0 && !s_venue[i].venue)
            slot = i;
    /* all eight held (a vote has six cards; Course & Music lists fourteen venues, four or five in view): the one drawn
     * longest ago gives its block, if it has not been drawn for VENUE_IDLE (never one the frame being drawn may use) */
    if (slot < 0) {
        int oldest = 0;
        for (int k = 1; k < VENUE_KEPT; k++)
            if (s_venue[k].used < s_venue[oldest].used)
                oldest = k;
        if (s_clock - s_venue[oldest].used >= VENUE_IDLE) {
            if (s_venue[oldest].im)
                menu_gx_image_free(s_venue[oldest].im);
            s_venue[oldest].venue = 0, s_venue[oldest].im = 0;
            slot = oldest;
        }
    }
    if (slot < 0)
        return 0;
    s_venue[slot].venue = venue, s_venue[slot].used = s_clock;
    s_venue[slot].im = venue_copy(venue);
    return s_venue[slot].im;
}

void title_art_venues_release(void)
{
    int n = 0;
    for (int i = 0; i < VENUE_KEPT; i++)
        if (s_venue[i].venue) {
            if (s_venue[i].im)
                menu_gx_image_free(s_venue[i].im), n++;
            s_venue[i].venue = 0, s_venue[i].im = 0;
        }
    if (n)
        fprintf(stderr, "menu: the course select's pictures given back (%d)\n", n);
}
