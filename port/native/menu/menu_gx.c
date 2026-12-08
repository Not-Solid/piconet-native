/* menu_gx.c: the menu's drawing with the decomp's own GX library (the presentation tree's units, compiled natively),
 * after the game's drawing and into the same picture (gfx's overlay hook). Nothing here writes a register by hand:
 * the GX functions keep the SDK's shadow state, and the game's own GX cache (its fn_80072808, 0x801A6D38) is
 * invalidated at the end, as the game's screen effects do after drawing with GX directly.
 *
 * The passes (README.md, "The drawing"): the game's picture copied sharp (an EFB copy, Aurora's copy texture); the
 * words drawn white on black (the backing's mask) and blurred a little by a separable Gaussian at full size; the sharp
 * picture put back and black laid under the words by the mask (a dark edge hugging each glyph, a little drop down and
 * right); then the menu itself: signed distance field words and filled shapes in 3D, with the camera's perspective.
 * The race itself is never blurred or recoloured (the owner, 2026-11-14).
 *
 * Memory (README.md "The menu's drawing data in program memory"): our own drawing data is program memory (menu_pres.h
 * host_take), never the guest's: the font field (I8), the images' texels and the copies' names (a copy is Aurora's
 * texture by its name: a host key, GX_AURORA_COPY_DEST_HOST; the key's room is what a texture drawn from it before
 * any copy reads). Aurora is told each texture's host address (gfx_host_texture) after the SDK's GXLoadTexObj has set
 * the map's sampling. What stays guest is what the SDK's own functions read by guest address: one small block of
 * presentation memory with the GX objects (texture objects, colours, a matrix, the projection: in the console's byte
 * order), whose base is also the BP image address every host texture and copy is loaded with (no texture of main
 * memory's lies there). With an Aurora that has no host copies (an older runtime) the copies' names are blocks of
 * presentation memory, the way before.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sim_image.h"
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_pres.h"
#include "menu_gx.h"
#include "menu_tree.h"

typedef int32_t s32;
typedef uint32_t u32;
typedef uint16_t u16;
typedef uint8_t u8;
typedef float f32;

/* ---- the decomp's GX library (the tree's units; dol fn_8003xxxx are GX functions by the SDK's order and size) ---- */
extern void GXSetVtxDesc(s32 attr, s32 type);
extern void GXClearVtxDesc(void);
extern void GXSetVtxAttrFmt(s32 fmt, s32 attr, s32 cnt, s32 type, u8 frac);
extern void GXSetNumTexGens(u32 n);
extern void GXSetTexCoordGen2(s32 dst, s32 func, s32 src, u32 mtx, u8 normalize, u32 post);
extern void fn_8003591C(u8 n);                                                            /* GXSetNumChans */
extern void fn_80035960(s32 chan, u32 enable, u32 amb, u32 mat, u32 lights, u32 diff, s32 attn); /* GXSetChanCtrl */
extern void GXSetNumTevStages(u32 n);
extern void GXSetTevOrder(s32 stage, s32 coord, s32 map, s32 color);
extern void fn_800370A0(s32 stage, s32 a, s32 b, s32 c, s32 d);                          /* GXSetTevColorIn */
extern void fn_800370E4(s32 stage, s32 a, s32 b, s32 c, s32 d);                          /* GXSetTevAlphaIn */
extern void fn_80037128(s32 stage, s32 op, s32 bias, s32 scale, u8 clamp, s32 out);      /* GXSetTevColorOp */
extern void fn_80037190(s32 stage, s32 op, s32 bias, s32 scale, u8 clamp, s32 out);      /* GXSetTevAlphaOp */
extern void fn_800371F8(s32 id, u32 color);                                               /* GXSetTevColor (a GXColor's address) */
extern void fn_800372E0(s32 id, u32 color);                                               /* GXSetTevKColor (likewise) */
extern void GXSetTevKColorSel(s32 stage, s32 sel);
extern void GXSetTevKAlphaSel(s32 stage, s32 sel);
extern void GXSetTevSwapMode(s32 stage, s32 ras, s32 tex);
extern void GXSetTevSwapModeTable(s32 table, s32 r, s32 g, s32 b, s32 a);
extern void GXSetTevIndirect(s32 stage, s32 ind, s32 fmt, s32 bias, s32 mtx, s32 ws, s32 wt, u8 add, u8 lod, s32 alpha);
extern void GXSetNumIndStages(u32 n);
extern void GXSetAlphaCompare(s32 c0, u8 r0, s32 op, s32 c1, u8 r1);
extern void fn_80037B14(s32 type, s32 src, s32 dst, s32 op);                             /* GXSetBlendMode */
extern void fn_80037BC0(u8 enable, s32 func, u8 update);                                  /* GXSetZMode */
extern void fn_80037B68(u8 enable);                                                       /* GXSetColorUpdate */
extern void fn_80034890(s32 mode);                                                        /* GXSetCullMode */
extern void GXInitTexObj(void *obj, void *image, u16 w, u16 h, s32 fmt, s32 ws, s32 wt, u8 mip);
extern void GXInitTexObjLOD(void *obj, s32 minf, s32 magf, f32 minlod, f32 maxlod, f32 bias, u8 clamp, u8 edge, s32 aniso);
extern void GXLoadTexObj(void *obj, u32 id);
extern void GXInvalidateTexAll(void);
extern void DCFlushRange(void *addr, u32 size);                                          /* the SDK's */
extern void GXInvalidateVtxCache(void);
extern void GXLoadPosMtxImm(const void *mtx, u32 id);
extern void GXSetCurrentMtx(u32 id);
extern void GXSetProjectionv(f32 *v);
extern void fn_80038EEC(f32 x, f32 y, f32 w, f32 h, f32 n, f32 f);                       /* GXSetViewport */
extern void GXSetScissor(u32 l, u32 t, u32 w, u32 h);
extern void GXGetProjectionv(f32 *v);
extern void fn_80038F10(f32 *v);                                                          /* GXGetViewportv */
extern void GXGetScissor(u32 *l, u32 *t, u32 *w, u32 *h);
extern void GXSetTexCopySrc(u16 l, u16 t, u16 w, u16 h);
extern void fn_80034BB8(u16 w, u16 h, s32 fmt, u8 mip);                                  /* GXSetTexCopyDst */
extern void fn_8003526C(void *dest, u8 clear);                                            /* GXCopyTex */
extern void fn_8003462C(u32 prim, u32 fmt, u32 n);                                        /* GXBegin */
static void mask_stray(int line);
/* (render1-s10l) every GXBegin of the menu past its stray-word mask (render1-vk102: the caller id went with the IMM packet) */
#define fn_8003462C(prim, fmt, n) (mask_stray(__LINE__), fn_8003462C(prim, fmt, n))
extern void fn_80072808(void);                    /* the game's GX cache, all invalid (font.c, screen_effect.c) */
extern void fn_800723F8(void);                    /* the game's vertex descriptor cache (lbl_801A6D28), invalid */
void gfx_wg_put8(uint32_t v);
void gfx_wg_put32(uint32_t v);
/* gfx.h: the host's own drawing data by host address */
void gfx_host_list(const void *list, uint32_t size);
void gfx_host_texture(uint32_t map, const void *texels, uint32_t w, uint32_t h, uint32_t gx_format, uint32_t id,
                      uint32_t version);
void gfx_host_copy_key(uint32_t physical, const void *key);
void gfx_host_forget_copy(const void *key);
int gfx_host_copies(void);
int gfx_render_size(uint32_t out[4]);              /* gfx.h: Aurora's render target and logical sizes (0: unknown) */
uint64_t gfx_aurora_settings_serial(void);         /* gfx.h (passes-1): the picture's settings changed so many times */
void gfx_cover(void);                               /* gfx.h: a full cover (the picture so far never seen again) */
uint32_t gfx_layer_side(uint32_t side, int scale);  /* gfx.h: a layer's picture's side (the one rectangle drawn, kept, cleared) */
__attribute__((weak)) int app_races_may_cover(void);   /* app_races.h (none in the menu's own tests: no cover) */

/* GX's values (the SDK's enums) */
enum { GX_QUADS = 0x80, GX_TRIANGLES = 0x90, GX_VTXFMT = 7 };
enum { GX_VA_POS = 9, GX_VA_CLR0 = 11, GX_VA_TEX0 = 13, GX_NONE = 0, GX_DIRECT = 1 };
enum { GX_POS_XYZ = 1, GX_CLR_RGBA = 1, GX_TEX_ST = 1, GX_F32 = 4, GX_RGBA8 = 5 };
enum { GX_TG_MTX2x4 = 1, GX_TG_TEX0 = 4, GX_IDENTITY = 60, GX_PTIDENTITY = 125 };
enum { GX_COLOR0A0 = 4, GX_COLOR_NULL = 0xFF, GX_TEXCOORD_NULL = 0xFF, GX_TEXMAP_NULL = 0xFF };
enum { CC_CPREV = 0, CC_C0 = 2, CC_C1 = 4, CC_C2 = 6, CC_TEXC = 8, CC_TEXA = 9, CC_RASC = 10, CC_RASA = 11, CC_ONE = 12,
       CC_HALF = 13, CC_KONST = 14, CC_ZERO = 15 };
enum { CA_APREV = 0, CA_A0 = 1, CA_TEXA = 4, CA_RASA = 5, CA_KONST = 6, CA_ZERO = 7 };
enum { TEV_ADD = 0, TEV_SUB = 1, TB_ZERO = 0, TB_SUBHALF = 2, CS_1 = 0, CS_2 = 1, CS_4 = 2, TEVPREV = 0, TEVREG0 = 1, TEVREG1 = 2,
       TEVREG2 = 3 };
enum { KCSEL_1_8 = 7, KCSEL_K0 = 0x0C, KCSEL_K1 = 0x0D, KCSEL_K2 = 0x0E, KCSEL_K3 = 0x0F, KASEL_1 = 0, KASEL_1_8 = 7,
       KASEL_K1_A = 0x1D, KASEL_K2_A = 0x1E, KASEL_K3_A = 0x1F };
enum { BM_NONE = 0, BM_BLEND = 1, BL_ZERO = 0, BL_ONE = 1, BL_SRCALPHA = 4, BL_INVSRCALPHA = 5, LO_CLEAR = 0 };
enum { GX_LEQUAL = 3, GX_ALWAYS = 7, GX_AOP_AND = 0, GX_CULL_NONE = 0 };
enum { TF_I8 = 1, TF_RGB5A3 = 5, TF_RGBA8 = 6, CLAMP = 0, REPEAT = 1, NEAR = 0, LINEAR = 1 };
static u32 tiled_bytes(int tf, int w, int h);
/* A copy's room: the bytes of a w x h RGBA8 texture in whole 4x4 tiles (GX's size: Aurora reads that many from a key whose
 * copy it has not made, as a texture of main memory's). w x h x 4 alone fell short by up to a tile row and column when w or h
 * is not a multiple of 4 (the rectangles' edges are even only): a 58x78 cell's key had 18096 bytes and Aurora read 19200,
 * past the block's end, and an access violation in Aurora's texel hash when that end was the last committed page of the
 * heap (the Garage's CHOOSE at 240 under load, 2026-11-16) */
static u32 copy_room(u32 w, u32 h) { return tiled_bytes(TF_RGBA8, (int)w, (int)h); }

const menu_atlas *menu_gx_atlas;
int menu_gx_mask_pass;

/* an EFB copy's name: a host key (program memory of the copy's size), or with an older Aurora a guest address */
struct name {
    void *host;
    u32 guest;
};
struct menu_gx_key_s {             /* menu_gx.h menu_gx_key: a name of its own */
    struct name n;
    u32 bytes;
};
static struct {
    u32 base;                      /* the GX objects' block (presentation memory: the SDK's functions read it) */
    u32 texobj[8];                 /* 32 bytes each */
    u32 colour;                    /* 8 GXColors */
    u32 mtx;                       /* a 3x4 */
    u32 proj;                      /* 7 floats */
    void *atlas;                   /* the I8 field (program memory) */
    u32 atlas_bytes;
    struct name keys;              /* the copies' names, 64 bytes apart, with two pictures' room after them */
    struct name fade;              /* KEY_FADE's: memory of its own, its copy's size (at the first keep) */
    int host;                      /* 1: copies named by host keys (gfx_host_copies); 0: guest addresses (an older Aurora) */
    int ok;
} B;
enum { KEY_SHARP, KEY_T0, KEY_T1, KEY_T2, KEY_M0, KEY_M1, KEY_RACE, KEY_TILE, KEY_COUNT };   /* 8 fit (0x200..0x400) */
enum { KEY_FADE = KEY_COUNT };   /* the course switch's kept picture: memory of its own (B.fade), as a thumbnail's:
                                  * the other keys' copies, a frame's, overlap their neighbours' bytes */
enum { OBJ_ATLAS, OBJ_COPY, OBJ_PANEL, OBJ_IMAGE, OBJ_COPY2 };
/* our textures' numbers in Aurora (gfx_host_texture: kept by number and version): an image's by its slot and sampling
 * (a number keeps the sampling it was bound with), the font field's, the tuning panel's font's */
enum { TEX_ID = 0x4D000000, TEX_ATLAS = TEX_ID | 0x1000, TEX_PANEL = TEX_ID | 0x1001 };
static u32 s_ver;                      /* the texels' versions: one count for all, so a number never sees one again */
static u32 next_ver(void) { return ++s_ver ? s_ver : ++s_ver; }

static u32 s_w, s_h;                    /* the EFB */
static menu_gx_frame s_f;
static u32 s_vat[3];                    /* the VAT slot's words, as the game left them */
static u32 s_ksel[8];                   /* the swap tables' and konst selections' words */
static u32 s_tev[32], s_cmode[3], s_gen;
static int s_ui_stages = -1;          /* the menu quads' TEV set-up in place (its slope stages), -1 none */
static int s_open;                      /* 1 between menu_gx_begin and menu_gx_end (the game's state put aside) */
static int s_space;                     /* what the loaded projection is: 2 the EFB's pixels, 3 the frame's perspective */
static float s_proj[7];                 /* the loaded projection and position matrix, as sent */
static mtx34 s_mtx;
static int s_tile;                      /* 1 inside menu_gx_tile_begin/_end */
static u32 s_tl[4];                     /* the tile: left, top, width, height (EFB pixels, even) */
static u32 s_tc[4];                     /* the tile's copy (KEY_TILE): s_tl, or around it one that copies 1:1 */
static int s_tc_exact;                  /* s_tc copies 1:1: laid back texel for render pixel (menu_gx_scene_over) */
enum { CLIPS = 16 };
static int s_clips;
static u32 s_clip[CLIPS][4];            /* the clip stack: left, top, right, bottom (EFB pixels) */

#define GX_DATA() sim_g32(0x801A7058u)  /* the SDK's __GXData pointer */

static void *H(u32 a) { return sim_host(a); }

uint32_t menu_gx_efb_width(void) { return s_w; }
uint32_t menu_gx_efb_height(void) { return s_h; }

static void put_f(u32 a, float f) { sim_stf(H(a), f); }

static int name_new(struct name *n, u32 bytes)
{
    memset(n, 0, sizeof *n);
    if (B.host)
        return (n->host = host_take(bytes)) ? 0 : -1;
    return (n->guest = pres_alloc(bytes)) ? 0 : -1;
}
static struct name name_at(const struct name *n, u32 off)
{
    struct name r = *n;
    if (r.host)
        r.host = (u8 *)r.host + off;
    else
        r.guest += off;
    return r;
}
/* a name given up: Aurora lets its copy go (in the stream, at the next drawing's start), then its memory goes (a host
 * key's waits for the frames drawn; a guest one's is the menu zone's) */
enum { FORGET_MOST = 1024 };
static void *s_forget[FORGET_MOST];
static int s_forgets;
static void name_free(struct name *n)
{
    if (n->host) {
        if (s_forgets < FORGET_MOST)
            s_forget[s_forgets++] = n->host;
        else
            fprintf(stderr, "menu_gx: %d copies to forget at once: one kept for good\n", FORGET_MOST);
    } else if (n->guest)
        pres_free(n->guest);
    memset(n, 0, sizeof *n);
}
static void forget_flush(void)
{
    for (int i = 0; i < s_forgets; i++)
        gfx_host_forget_copy(s_forget[i]), host_give(s_forget[i]);
    s_forgets = 0;
}

int menu_gx_init(const menu_atlas *at)
{
    const u32 rm = sim_g32(0x801A6CF4u);           /* the game's render mode: +4 fbWidth, +6 efbHeight */
    s_w = rm ? sim_g16(rm + 4) : 640, s_h = rm ? sim_g16(rm + 6) : 480;
    B.host = gfx_host_copies();
    /* the GX objects: from presentation memory (menu_pres.h), not a heap of the game's (a cell of the game's heaps
     * would be handed out again by a restore of the race) */
    const u32 base = pres_take(0x200, 64);
    B.atlas_bytes = (u32)at->w * (u32)at->h;
    B.atlas = host_take(B.atlas_bytes);
    /* a copy's name must have the copy's whole size after it in memory Aurora reads (a texture drawn from it before
     * the copy is made reads it; nothing is written there): the keys are taken with that room */
    if (!base || !B.atlas || name_new(&B.keys, 0x200u + 2u * copy_room(s_w, s_h)) != 0) {
        fprintf(stderr, "menu: no memory for the menu's drawing: the menu stays off\n");
        return -1;
    }
    B.base = base;
    for (int i = 0; i < 8; i++)
        B.texobj[i] = base + 32u * (u32)i;
    B.colour = base + 0x100;
    B.mtx = base + 0x140;
    B.proj = base + 0x180;
    memset(H(base), 0, 0x200);
    menu_font_tile_i8(at, (unsigned char *)B.atlas);
    menu_gx_atlas = at;
    B.ok = 1;
    fprintf(stderr, "menu: the font field %dx%d in program memory, the copies named %s, the GX objects at %08X, EFB %ux%u\n",
            at->w, at->h, B.host ? "by host keys" : "in presentation memory (this Aurora has no host copies)", B.base, s_w, s_h);
    return 0;
}

/* ---- small GX helpers ---- */
static void colour(int i, uint32_t rgba)
{
    u8 *p = H(B.colour + 4u * (u32)i);
    p[0] = (u8)(rgba >> 24), p[1] = (u8)(rgba >> 16), p[2] = (u8)(rgba >> 8), p[3] = (u8)rgba;
}
static void konst(int k, uint32_t rgba) { colour(k, rgba), fn_800372E0(k, B.colour + 4u * (u32)k); }

static void projection(const float v[7])
{
    for (int i = 0; i < 7; i++)
        put_f(B.proj + 4u * (u32)i, v[i]), s_proj[i] = v[i];
    GXSetProjectionv((f32 *)H(B.proj));
}

void menu_gx_load_projection(const float v[7])
{
    projection(v);
    s_space = 3;
    s_ui_stages = -1;
}

/* The matrix of the draws that follow, and with it the frame they stand in for high refresh's pictures between (menu.h
 * MENU_MARK, menu_host_at): the mark is told here and nowhere else in the pages' drawing, so what a draw is drawn with
 * and what a picture between moves it by are one call and cannot differ. menu_gx_load_mtx: a matrix of the caller's own,
 * in no frame, as the true picture has it (2D, and what is held before the camera); menu_gx_load_in: `m` is the frame's
 * camera times the thing's place in that frame (frame: menu_host_at's kind + 1: 1 the pages'). */
static int s_frame;                                 /* the loaded matrix's frame (0 none) */
static int s_outline_frame;                         /* (an outline's pass: the page's frame put back after it) */
void gfx_draw_mark(uint32_t tag);                   /* gfx.h */
void gfx_keep_frame(void);                          /* gfx.h */
void gfx_keep_tile(int begin);                      /* gfx.h */
static uint32_t s_flat_slot;                        /* menu_gx_flat_slot: the slot + 1 the flat draws are marked with now (0 none) */
static uint32_t mark_now(int frame) { return frame == 0 && s_flat_slot ? (10u << 8) | s_flat_slot : (3u << 8) | (uint32_t)frame; }
void menu_gx_load_in(int frame, const mtx34 *m)
{
    s_mtx = *m, s_frame = frame;
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++)
            put_f(B.mtx + 4u * (u32)(r * 4 + c), m->m[r][c]);
    GXLoadPosMtxImm(H(B.mtx), 0);
    GXSetCurrentMtx(0);
    gfx_draw_mark(mark_now(frame));                   /* menu.h MENU_MARK(frame); a flat slot's while one is set */
}
void menu_gx_flat_slot(uint32_t slot1)
{
    s_flat_slot = slot1 <= 64u ? slot1 : 0u;
    gfx_draw_mark(mark_now(s_frame));
}
void menu_gx_load_mtx(const mtx34 *m)
{
    menu_gx_load_in(0, m);
}

static void ortho(void)
{
    const float v[7] = {1.0f, 2.0f / (float)s_w, -1.0f, -2.0f / (float)s_h, 1.0f, -1.0f, -1.0f};
    projection(v);
    mtx34 id;
    m34_identity(&id);
    menu_gx_load_mtx(&id);
}

/* A texture into map `map` by GX object `slot` (the SDK's GXInitTexObj, GXInitTexObjLOD, GXLoadTexObj: its registers
 * and shadow state), its texels where `t` says: program memory (`host`: Aurora is told the address, the number `id`
 * and the texels' version `ver`; id 0 a copy's name, looked up at each draw), else guest memory at `guest` (the
 * game's own data, or a copy's name with an older Aurora). A host texture's BP address is the GX objects' block (no
 * texture of main memory's is there). */
struct tsrc {
    const void *host;
    u32 guest, id, ver;
};
static void tex_load(int slot, struct tsrc t, u32 w, u32 h, int fmt, int wrap, int filter, u32 map)
{
    void *o = H(B.texobj[slot]);
    GXInitTexObj(o, H(t.host ? B.base : t.guest), (u16)w, (u16)h, fmt, wrap, wrap, 0);
    GXInitTexObjLOD(o, filter, filter, 0.0f, 0.0f, 0.0f, 0, 0, 0);
    GXLoadTexObj(o, map);
    if (t.host)
        gfx_host_texture(map, t.host, w, h, (u32)fmt, t.id, t.ver);
}
static struct tsrc name_src(struct name n) { return (struct tsrc){n.host, n.guest, 0, 0}; }
static void copy_load(int slot, struct name n, u32 w, u32 h, int filter, u32 map)
{
    tex_load(slot, name_src(n), w, h, TF_RGBA8, CLAMP, filter, map);
}

static struct name key(int k) { return k == KEY_FADE ? B.fade : name_at(&B.keys, 64u * (u32)k); }

/* the EFB copy just set up (GXSetTexCopySrc, GXSetTexCopyDst) made to name n (the SDK's GXCopyTex; a host key told
 * Aurora first, for the GX objects' block's address) */
/* MENU_COPY_LOG=1 (tests): the EFB copies of the menu's own drawing by the line that asked (the count and the copy's
 * EFB pixels), the pictures by what drew them (menu_gx_copy_ctx: menu.c's word) and the backing's masks (how many
 * with no word, in a rectangle, over the whole picture), one line every 60 pictures of ours. No clock is read. */
static struct {
    int on, line, n, pics;
    struct { int line, count; u32 w, h; } at[32];
    struct { int ctx, count; } by[8];
    int ctx, masks, none, part, whole;         /* the backing's masks: with no word, in a rectangle, the whole picture */
    int kept;                                  /* (passes-1) masks kept from an earlier picture (menu_gx_halo_end) */
    u32 rect[4];                               /* the last rectangle */
} s_cl = {.on = -1};
static int copy_log_on(void)
{
    if (s_cl.on < 0)
        s_cl.on = getenv("MENU_COPY_LOG") != NULL;
    return s_cl.on;
}
void menu_gx_copy_ctx(int ctx) { s_cl.ctx = ctx; }
static void copy_log(u32 w, u32 h)
{
    if (!copy_log_on())
        return;
    int i = 0;
    while (i < s_cl.n && !(s_cl.at[i].line == s_cl.line && s_cl.at[i].w == w && s_cl.at[i].h == h))
        i++;
    if (i == 32)
        return;
    if (i == s_cl.n)
        s_cl.at[s_cl.n++].line = s_cl.line, s_cl.at[i].w = w, s_cl.at[i].h = h, s_cl.at[i].count = 0;
    s_cl.at[i].count++;
}
static void copy_log_picture(void)
{
    if (!copy_log_on())
        return;
    int i = 0;
    while (i < 8 && s_cl.by[i].count && s_cl.by[i].ctx != s_cl.ctx)
        i++;
    if (i < 8)
        s_cl.by[i].ctx = s_cl.ctx, s_cl.by[i].count++;
    if (++s_cl.pics < 60)
        return;
    fprintf(stderr, "menu: copies in %d pictures of ours, by line:", s_cl.pics);
    for (i = 0; i < s_cl.n; i++)
        fprintf(stderr, " %d x%d (%ux%u)", s_cl.at[i].line, s_cl.at[i].count, s_cl.at[i].w, s_cl.at[i].h);
    fprintf(stderr, "%s; the pictures by what drew them (0x100+page: a page; 1 on, 2 pause, 4 bar, 8 drive, 16 the race's own):",
            s_cl.n ? "" : " none");
    for (i = 0; i < 8 && s_cl.by[i].count; i++)
        fprintf(stderr, " 0x%X x%d", s_cl.by[i].ctx, s_cl.by[i].count);
    fprintf(stderr, "; the backing's mask: %d masks: no word %d, the whole picture %d, a rectangle %d (the last %u %u %ux%u), kept %d\n",
            s_cl.masks, s_cl.none, s_cl.whole, s_cl.part, s_cl.rect[0], s_cl.rect[1], s_cl.rect[2], s_cl.rect[3], s_cl.kept);
    memset(s_cl.at, 0, sizeof s_cl.at), memset(s_cl.by, 0, sizeof s_cl.by);
    s_cl.n = s_cl.pics = s_cl.masks = s_cl.none = s_cl.part = s_cl.whole = s_cl.kept = 0;
}
#define COPY_LINE() (s_cl.line = __LINE__)

static void copy_into(struct name n, int clear)
{
    if (n.host)
        gfx_host_copy_key(B.base & 0x03FFFFE0u, n.host);
    fn_8003526C(H(n.host ? B.base : n.guest), (u8)clear);
}

/* a copy of the EFB's top-left w x h (RGBA8, as Aurora keeps it at the render scale), or of its half: the copy's
 * own 2 x 2 box filter */
static void copy_at(int k, u32 x, u32 y, u32 w, u32 h, int half, int clear)
{
    copy_log(w, h);
    GXSetTexCopySrc((u16)x, (u16)y, (u16)w, (u16)h);
    fn_80034BB8((u16)(half ? w / 2 : w), (u16)(half ? h / 2 : h), TF_RGBA8, (u8)half);
    if (clear)
        fn_80037BC0(1, GX_ALWAYS, 1);                /* a copy's clear clears depth only while depth updates are on */
    copy_into(key(k), clear);
    if (clear)
        fn_80037BC0(0, GX_ALWAYS, 0);
    GXInvalidateTexAll();
}
static void copy_rect(int k, u32 w, u32 h, int half) { copy_at(k, 0, 0, w, h, half, 0); }
static void copy_to(int k, int half) { copy_rect(k, s_w, s_h, half); }
#define copy_at(...) (COPY_LINE(), copy_at(__VA_ARGS__))
#define copy_rect(...) (COPY_LINE(), copy_rect(__VA_ARGS__))
#define copy_to(...) (COPY_LINE(), copy_to(__VA_ARGS__))

static void use_copy_wh(int k, u32 w, u32 h) { copy_load(OBJ_COPY, key(k), w, h, LINEAR, 0); }

/* the vertex layout: position, colour, `tcs` texture coordinates */
static int s_tcs = -1;
static void layout(int tcs)
{
    if (s_tcs == tcs)
        return;
    s_tcs = tcs;
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    for (int i = 0; i < tcs; i++)
        GXSetVtxDesc(GX_VA_TEX0 + i, GX_DIRECT);
    GXSetNumTexGens((u32)tcs);
    for (int i = 0; i < tcs; i++)
        GXSetTexCoordGen2(i, GX_TG_MTX2x4, GX_TG_TEX0 + i, GX_IDENTITY, 0, GX_PTIDENTITY);
}

static void put_f32(float f)
{
    uint32_t v;
    memcpy(&v, &f, 4);
    gfx_wg_put32(v);
}

static void stage_plain(int s)
{
    GXSetTevSwapMode(s, 0, 0);
    GXSetTevKColorSel(s, KCSEL_1_8);
    GXSetTevKAlphaSel(s, KASEL_1);
    fn_80037128(s, TEV_ADD, TB_ZERO, CS_1, 1, TEVPREV);
    fn_80037190(s, TEV_ADD, TB_ZERO, CS_1, 1, TEVPREV);
}

/* a quad over the EFB's w x h pixels at x y, `tcs` texture coordinates each offset by off[i] (texture units) */
static void quad_xy(u32 x, u32 y, u32 w, u32 h, int tcs, const float (*off)[2], uint32_t rgba)
{
    layout(tcs);
    static const float corner[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    fn_8003462C(GX_QUADS, GX_VTXFMT, 4);
    for (int v = 0; v < 4; v++) {
        put_f32(corner[v][0] * (float)w + (float)x), put_f32(corner[v][1] * (float)h + (float)y), put_f32(-0.5f);
        gfx_wg_put32(rgba);
        for (int i = 0; i < tcs; i++)
            put_f32(corner[v][0] + (off ? off[i][0] : 0)), put_f32(corner[v][1] + (off ? off[i][1] : 0));
    }
}
static void quad_rect(u32 w, u32 h, int tcs, const float (*off)[2], uint32_t rgba) { quad_xy(0, 0, w, h, tcs, off, rgba); }

/* copy k (w x h) drawn 1:1 over the EFB's top-left w x h. A copy of the whole picture (copy_to, not half) comes back to
 * the pixel: laid texel for render pixel with nearest sampling where it copies 1:1 (rect_quad, as every rectangle put
 * aside and laid back), so the round trip changes nothing. Laid back filtered it moved the race behind the menu by about
 * a tenth of a pixel (the halo's KEY_SHARP, every menu frame: 34% of the pixels 1 to 20 levels off at 2560x1440), and
 * under HDR the HUD's limit took that as drawn over and held the range above white back in blotches (the owner's
 * "bunching" round the booster, 2026-11-20) */
static int rect_quad(const uint32_t r[4], int tcs, uint32_t rgba);
static int rect_exact(const uint32_t r[4]);
static void apply_view(void);
static void plain_rect(int k, u32 w, u32 h, int whole)
{
    const uint32_t r[4] = {0, 0, w, h};
    const int exact = whole && rect_exact(r);
    copy_load(OBJ_COPY, key(k), w, h, exact ? NEAR : LINEAR, 0);
    GXSetNumTevStages(1);
    GXSetTevOrder(0, 0, 0, GX_COLOR_NULL);
    stage_plain(0);
    fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_TEXC);
    fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_KONST);
    fn_80037B14(BM_NONE, BL_ONE, BL_ZERO, LO_CLEAR);
    if (!exact) {
        quad_rect(w, h, 1, 0, 0xFFFFFFFFu);
        return;
    }
    rect_quad(r, 1, 0xFFFFFFFFu);
    if (s_open)
        apply_view();                                /* (rect_quad's scissor is the whole picture's: the view's again) */
}
static void plain_from(int k, int half) { plain_rect(k, half ? s_w / 2 : s_w, half ? s_h / 2 : s_h, !half); }

/* one direction of a Gaussian (sigma 2 texels, 7 taps at whole texels, so the sampler's filter never shifts a tap):
 * a copy drawn over its own rectangle, then copied again (mask_gauss). The weights 18 33 49 55 49 33 18 / 255 sum
 * to one exactly; the TEV adds them in its 10-bit precision and the EFB keeps 8 bits a channel */
enum { KCSEL_K0_R = 0x10, KCSEL_K0_G = 0x14, KCSEL_K0_B = 0x18, KCSEL_K0_A = 0x1C };
static void fill_xy(u32 x, u32 y, u32 w, u32 h, uint32_t rgba)
{
    GXSetNumTevStages(1);
    GXSetTevOrder(0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    stage_plain(0);
    fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_RASC);
    fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_RASA);
    fn_80037B14(BM_NONE, BL_ONE, BL_ZERO, LO_CLEAR);
    quad_xy(x, y, w, h, 0, 0, rgba);
}
static void fill(uint32_t rgba) { fill_xy(0, 0, s_w, s_h, rgba); }

/* the backing: black laid under the words by their mask, blurred a little (sigma 2 EFB pixels) and read a little
 * down and right (a soft drop shadow): alpha = min(1, 2 mask) x strength, so at a glyph's edge (mask about 0.5) it is
 * the full strength, and it is gone 5 to 6 pixels out: a dark edge hugging each glyph, no box */
static int rect_quad_off(const uint32_t r[4], int tcs, const float (*off)[2], uint32_t rgba);
static void halo_composite(const uint32_t r[4])
{
    use_copy_wh(KEY_M1, r[2], r[3]);
    GXSetTevSwapModeTable(1, 0, 0, 0, 0);
    const uint32_t k = (uint32_t)(255.0f * s_f.halo);
    konst(3, k << 24 | k << 16 | k << 8 | k);
    GXSetNumTevStages(2);
    GXSetTevOrder(0, 0, 0, GX_COLOR_NULL);
    stage_plain(0);
    GXSetTevSwapMode(0, 0, 1);
    fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_ZERO);
    fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_TEXA);
    fn_80037190(0, TEV_ADD, TB_ZERO, CS_2, 1, TEVPREV);
    GXSetTevOrder(1, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
    stage_plain(1);
    GXSetTevKAlphaSel(1, KASEL_K3_A);
    fn_800370A0(1, CC_ZERO, CC_ZERO, CC_ZERO, CC_ZERO);
    fn_800370E4(1, CA_ZERO, CA_APREV, CA_KONST, CA_ZERO);
    fn_80037B14(BM_BLEND, BL_SRCALPHA, BL_INVSRCALPHA, LO_CLEAR);
    const float off[1][2] = {{-0.6f / (float)r[2], -1.0f / (float)r[3]}};
    rect_quad_off(r, 1, off, 0xFFFFFFFFu);
}

static void save_state(void)
{
    const u32 gx = GX_DATA();
    for (int i = 0; i < 3; i++)
        s_vat[i] = sim_g32(gx + 0x1C + 0x20u * (u32)i + 4u * GX_VTXFMT);
    for (int i = 0; i < 8; i++)
        s_ksel[i] = sim_g32(gx + 0x1B0 + 4u * (u32)i);
    for (int i = 0; i < 32; i++)
        s_tev[i] = sim_g32(gx + 0x130 + 4u * (u32)i);
    for (int i = 0; i < 3; i++)
        s_cmode[i] = sim_g32(gx + 0x1D0 + 4u * (u32)i);
    s_gen = sim_g32(gx + 0x204);
}

/* the BP registers the SDK shadows, sent again as the game left them (their words carry their register numbers),
 * and the VAT slot and the shadow put back: the hardware's state is the game's again */
static void restore_state(void)
{
    const u32 gx = GX_DATA();
    for (int i = 0; i < 3; i++)
        sim_s32(gx + 0x1C + 0x20u * (u32)i + 4u * GX_VTXFMT, s_vat[i]);
    *(u8 *)H(gx + 0x4F3) |= (u8)(1u << GX_VTXFMT);   /* dirtyVAT */
    sim_s32(gx + 0x4F4, sim_g32(gx + 0x4F4) | 0x1Fu);   /* every dirty group: sent at the game's next draw */
    for (int i = 0; i < 8; i++)
        sim_s32(gx + 0x1B0 + 4u * (u32)i, s_ksel[i]), gfx_wg_put8(0x61), gfx_wg_put32(s_ksel[i]);
    for (int i = 0; i < 32; i++)
        sim_s32(gx + 0x130 + 4u * (u32)i, s_tev[i]), gfx_wg_put8(0x61), gfx_wg_put32(s_tev[i]);
    for (int i = 0; i < 3; i++)
        sim_s32(gx + 0x1D0 + 4u * (u32)i, s_cmode[i]), gfx_wg_put8(0x61), gfx_wg_put32(s_cmode[i]);
    sim_s32(gx + 0x204, s_gen);
    gfx_wg_put8(0x61), gfx_wg_put32(s_gen);
}

/* the GX state of our 2D passes and quads (the game's own put aside first by save_state) */
static void common_2d(void)
{
    s_tcs = -1;
    GXSetVtxAttrFmt(GX_VTXFMT, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    for (int i = 0; i < 8; i++)
        GXSetVtxAttrFmt(GX_VTXFMT, GX_VA_TEX0 + i, GX_TEX_ST, GX_F32, 0);
    fn_8003591C(1);
    fn_80035960(GX_COLOR0A0, 0, 0, 1, 0, 0, 2);
    GXSetNumIndStages(0);
    for (int s = 0; s < 8; s++)
        GXSetTevIndirect(s, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    fn_80034890(GX_CULL_NONE);
    fn_80037BC0(0, GX_ALWAYS, 0);
    fn_80037B68(1);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    fn_80038EEC(0, 0, (float)s_w, (float)s_h, 0, 1);
    GXSetScissor(0, 0, s_w, s_h);
    GXInvalidateVtxCache();
    ortho();
    GXSetTevSwapModeTable(0, 0, 1, 2, 3);            /* table 0 as RGBA (the game leaves its own there: R R R A seen) */
    s_ui_stages = -1;
}

static void hit_frame(void);

/* the viewport and the scissor as the tile and the clip stack say (common_2d leaves the whole EFB) */
/* what the tile and the clip stack let through: left, top, right, bottom (EFB pixels); 0: nothing */
static int view_box(u32 o[4])
{
    u32 l = 0, t = 0, r = s_w, b = s_h;
    if (s_tile)
        l = s_tl[0], t = s_tl[1], r = s_tl[0] + s_tl[2], b = s_tl[1] + s_tl[3];
    if (s_clips > 0) {
        const u32 *c = s_clip[s_clips - 1];
        l = c[0] > l ? c[0] : l, t = c[1] > t ? c[1] : t;
        r = c[2] < r ? c[2] : r, b = c[3] < b ? c[3] : b;
    }
    o[0] = l, o[1] = t, o[2] = r, o[3] = b;
    return r > l && b > t;
}
static void apply_view(void)
{
    u32 o[4];
    view_box(o);
    u32 l = o[0], t = o[1], r = o[2], b = o[3];
    if (s_tile)
        fn_80038EEC((float)s_tl[0], (float)s_tl[1], (float)s_tl[2], (float)s_tl[3], 0, 1);
    else
        fn_80038EEC(0, 0, (float)s_w, (float)s_h, 0, 1);
    if (r <= l || b <= t)
        r = l + 1, b = t + 1, l = r, t = b;   /* nothing visible: an empty scissor GX can hold (0 x 0 at the corner) */
    GXSetScissor(l, t, r > l ? r - l : 0, b > t ? b - t : 0);
}

static unsigned s_begun;                            /* menu_gx_begin's count (menu_gx_drawing) */
unsigned menu_gx_drawing(void) { return s_begun; }

void menu_gx_begin(const menu_gx_frame *f)
{
    s_begun++;
    copy_log_picture();
    s_frame = 0, s_flat_slot = 0, gfx_draw_mark(3u << 8);   /* the drawing starts in no frame (a load tells one) */
    pres_tick();                                    /* (a frame: blocks given back frames ago are free again) */
    host_tick();
    forget_flush();                                 /* (the copies' names given up since the last frame: let go) */
    s_f = *f;
    s_open = 1;
    s_clips = 0;
    hit_frame();
    if (menu_tree_on)
        menu_tree_drawing();                       /* (the driver's tree: this drawing says what it shows) */
    save_state();
    common_2d();
    s_space = 2;
    if (s_tile)
        apply_view();
    const char *test_fill = getenv("MENU_TEST_FILL");   /* tests: a solid colour (RRGGBB) behind the menu, for legibility */
    if (test_fill)
        fill((uint32_t)strtoul(test_fill, 0, 16) << 8 | 0xFFu);
}

/* The backing's mask, in the part of the picture its words stand in. The mask's words are kept (menu_gx_quads between
 * menu_gx_halo_begin and _end draws nothing), so their box is known before anything is put aside:
 * - no word: nothing is copied or drawn (a race's view with no word of ours on it);
 * - else the box of the words as the screen has them, the blur's and the shadow's reach around it (MASK_REACH), widened
 *   to a rectangle that copies 1:1 (menu_gx_rect_exact): that rectangle alone is put aside (KEY_SHARP), cleared, drawn
 *   with the words, blurred, laid back and darkened. Outside it the mask is black and the backing's alpha 0: the old
 *   whole-picture round trip left those pixels as they were (but for the copy's 8 bits);
 * - the whole picture, as before, when a word stands in a frame a picture between moves (the pages': the box of the
 *   true picture is not the box of a picture between, the renderer moves those draws itself), when a word reaches
 *   behind the camera, or when no such rectangle copies 1:1.
 * Until 2026-11-23 the whole picture was copied four times and drawn over three times in every picture, a Practice
 * race's too, for a hint row of fourteen words (0.30 of 1.28 GPU ms a picture between at 2560x1440, 4x MSAA).
 * (MENU_HALO_REGION=0, the whole picture always, retired 2026-11-23: no test used it.)
 * The rectangle's edges stand on a grid (MASK_GRID EFB pixels, moved outward to it before the widening to one that copies
 * 1:1): words that move a little each picture (a page's change, a row sliding in) gave a new size almost every picture,
 * 72 sizes in one walk of the main page, the Garage and a Practice race, and each size is a texture of its own to the
 * renderer (its copy targets are kept by exact size). On the grid a walk has a few sizes and they repeat. A rectangle the
 * grid moves out to all four edges is the whole picture. (MENU_HALO_GRID, another grid, retired 2026-11-23: no test used it.) */
enum { MASK_REACH = 6 };   /* EFB pixels: the Gaussian's 3 taps each way, the shadow's 0.6 / 1.0 offset, a filtered texel */
enum { MASK_GRID = 32 };   /* EFB pixels: 640 and 448 are whole numbers of it */
struct mask_rec {
    mtx34 mtx;
    float proj[7];
    int frame, stages, first, quads, tile;
    u32 tl[4], box[4];             /* the tile (the viewport), and what the tile and the clips let through */
};
static struct {
    int on, replay, whole, quads, fail;
    float box[4];
    struct mask_rec *rec;
    int recs, rec_room;
    menu_vtx *v;
    int vs, v_room;
    int stray, stray_line, stray_said;
} s_mask;
static unsigned long long s_gx_begins;   /* (passes-1) every GXBegin of the menu's (menu_gx_begins: APP_OVERLAY_PARTS's counts) */
unsigned long long menu_gx_begins(void) { return s_gx_begins; }
static void mask_stray(int line)
{
    s_gx_begins++;
    if (s_mask.on && !s_mask.replay)
        s_mask.stray++, s_mask.stray_line = line;
}
static void quads_draw(const menu_vtx *v, int quads, int slope_stages);
/* a draw of the mask's words, kept; 0: no room (drawn nowhere: the words lose their backing, said once) */
static int mask_keep(const menu_vtx *v, int quads, int stages)
{
    u32 c[4];
    if (!view_box(c))
        return 1;
    float b[4] = {1e9f, 1e9f, -1e9f, -1e9f};
    int whole = s_frame != 0;
    for (int i = 0; i < quads * 4 && !whole; i++) {
        float o[2];
        if (!menu_gx_to_screen(&v[i].x, o))
            whole = 1;
        else
            b[0] = o[0] < b[0] ? o[0] : b[0], b[1] = o[1] < b[1] ? o[1] : b[1], b[2] = o[0] > b[2] ? o[0] : b[2],
            b[3] = o[1] > b[3] ? o[1] : b[3];
    }
    if (!whole) {
        b[0] = b[0] > (float)c[0] ? b[0] : (float)c[0], b[1] = b[1] > (float)c[1] ? b[1] : (float)c[1];
        b[2] = b[2] < (float)c[2] ? b[2] : (float)c[2], b[3] = b[3] < (float)c[3] ? b[3] : (float)c[3];
        if (!(b[2] > b[0] && b[3] > b[1]))
            return 1;                                /* (off the screen, or clipped away whole) */
    }
    if (s_mask.recs == s_mask.rec_room) {
        const int room = s_mask.rec_room ? s_mask.rec_room * 2 : 64;
        struct mask_rec *r = realloc(s_mask.rec, (size_t)room * sizeof *r);
        if (!r)
            return 0;
        s_mask.rec = r, s_mask.rec_room = room;
    }
    if (s_mask.vs + quads * 4 > s_mask.v_room) {
        int room = s_mask.v_room ? s_mask.v_room * 2 : 4096;
        while (room < s_mask.vs + quads * 4)
            room *= 2;
        menu_vtx *n = realloc(s_mask.v, (size_t)room * sizeof *n);
        if (!n)
            return 0;
        s_mask.v = n, s_mask.v_room = room;
    }
    struct mask_rec *r = &s_mask.rec[s_mask.recs++];
    r->mtx = s_mtx, r->frame = s_frame, r->stages = stages, r->first = s_mask.vs, r->quads = quads, r->tile = s_tile;
    memcpy(r->proj, s_proj, sizeof r->proj), memcpy(r->tl, s_tl, sizeof r->tl), memcpy(r->box, c, sizeof r->box);
    memcpy(s_mask.v + s_mask.vs, v, (size_t)quads * 4u * sizeof *v);
    s_mask.vs += quads * 4, s_mask.quads += quads;
    if (whole)
        s_mask.whole = 1;
    else
        s_mask.box[0] = b[0] < s_mask.box[0] ? b[0] : s_mask.box[0], s_mask.box[1] = b[1] < s_mask.box[1] ? b[1] : s_mask.box[1],
        s_mask.box[2] = b[2] > s_mask.box[2] ? b[2] : s_mask.box[2], s_mask.box[3] = b[3] > s_mask.box[3] ? b[3] : s_mask.box[3];
    return 1;
}

void menu_gx_halo_begin(void)
{
    s_cl.masks++;
    s_mask.on = 1, s_mask.replay = 0, s_mask.whole = 0, s_mask.quads = s_mask.recs = s_mask.vs = 0, s_mask.stray = 0;
    s_mask.box[0] = s_mask.box[1] = 1e9f, s_mask.box[2] = s_mask.box[3] = -1e9f;
    projection(s_f.proj);
    s_space = 3;
    s_ui_stages = -1;
    menu_gx_mask_pass = 1;
}

/* the rectangle of the mask: 1 with r, 0 for the whole picture */
static int mask_rect(uint32_t r[4])
{
    r[0] = r[1] = 0, r[2] = s_w, r[3] = s_h;   /* (MENU_HALO_REGION and MENU_HALO_GRID retired 2026-11-23, nogxE2: no user) */
    if (s_mask.whole)
        return 0;
    float b[4] = {s_mask.box[0] - MASK_REACH, s_mask.box[1] - MASK_REACH, s_mask.box[2] + MASK_REACH, s_mask.box[3] + MASK_REACH};
    {
        const float g = (float)MASK_GRID;
        b[0] = floorf(b[0] / g) * g, b[1] = floorf(b[1] / g) * g, b[2] = ceilf(b[2] / g) * g, b[3] = ceilf(b[3] / g) * g;
        if (b[0] <= 0 && b[1] <= 0 && b[2] >= (float)s_w && b[3] >= (float)s_h)
            return 0;                                /* (out to all four edges: the whole picture) */
    }
    uint32_t e[4];
    if (!menu_gx_rect_exact(b[0], b[1], b[2], b[3], e) || !rect_exact(e))
        return 0;
    memcpy(r, e, sizeof e);
    return !(e[0] == 0 && e[1] == 0 && e[2] == s_w && e[3] == s_h);
}

/* one direction of the mask's Gaussian inside r (gauss_pass's weights and taps: r's copy src drawn over r, copied to dst) */
static void mask_gauss(int src, int dst, const uint32_t r[4], int vertical)
{
    static const int sel[4] = {KCSEL_K0_R, KCSEL_K0_G, KCSEL_K0_B, KCSEL_K0_A};
    use_copy_wh(src, r[2], r[3]);
    konst(0, 0x37312112u);                       /* 55 49 33 18 */
    float off[7][2];
    GXSetNumTevStages(7);
    for (int s = 0; s < 7; s++) {
        const int d = s - 3;
        off[s][0] = vertical ? 0 : (float)d / (float)r[2];
        off[s][1] = vertical ? (float)d / (float)r[3] : 0;
        GXSetTevOrder(s, s, 0, GX_COLOR_NULL);
        stage_plain(s);
        GXSetTevKColorSel(s, sel[d < 0 ? -d : d]);
        fn_800370A0(s, CC_ZERO, CC_TEXC, CC_KONST, s == 0 ? CC_ZERO : CC_CPREV);
        fn_800370E4(s, CA_ZERO, CA_ZERO, CA_ZERO, CA_KONST);
    }
    fn_80037B14(BM_NONE, BL_ONE, BL_ZERO, LO_CLEAR);
    rect_quad_off(r, 7, (const float (*)[2])off, 0xFFFFFFFFu);
    copy_at(dst, r[0], r[1], r[2], r[3], 0, 0);
}

/* (passes-1) THE MASK KEPT WHILE IT IS THE SAME.
 * The mask and its blur are drawn into the EFB itself, the picture there put aside first (KEY_SHARP) and laid back after:
 * four copies a picture (the race there, the mask, the blur's two ways), each one ending the EFB's pass (with MSAA a resolve of
 * the whole EFB), in every picture a word of ours stands with its backing: a Practice race's rewind hint (160x32 EFB pixels:
 * four of the race's seven passes; amdperf-1's unnamed "HUD element"), the pages' (the whole picture: four of seven).
 * A mask none of whose words stands in a frame a picture between moves (every word fixed to the view: the rewind hint, the
 * pause menu, the replay bar, a page at rest whose words are all in frame 0) is a function of its words alone: KEPT (KEY_M1,
 * by host key) while the words, their places, r and the picture's size are the same: nothing drawn, nothing copied, only the
 * backing laid over. Made again (the old way) when one changes, and at most HALO_KEEP pictures of ours after it was made.
 * A change of the picture's settings (gfx_aurora_settings_serial: MSAA, HDR, Render scale...) keeps nothing for HALO_KEEP
 * pictures (Aurora takes MSAA's once its pipelines are ready). A mask that will be kept is made as a kept tile
 * (gfx_keep_tile / gfx_keep_frame): in a true frame left out to catch up its making is drawn all the same. The pages' masks
 * move between pictures with their frames: made every picture, as before. MENU_COPY_LOG's lines count them ("... kept K").
 * (Tried and dropped, passes-1 12-05: the mask drawn in a copy target of its own, Aurora part 8's `what` 7. Kept masks and a
 * rectangle's were right, a whole picture's whose words stand in moving frames were not: the page's words after it missing
 * or their backing moved, crops/cmp-menu-b. The same for CHOOSE's captures (dark edges) and outlines (the rim gone). And
 * menu_gx_scene_over's clearing copy and lay-back as a clear of the depth (and the alpha) in place: the focused machine's
 * canopy blended differently, crops/cmp-d22: the pass's break there is part of the picture as drawn.) */
enum { HALO_KEEP = 240 };
static struct {
    int ok;
    uint64_t key;
    unsigned at;                   /* s_begun when it was made */
    uint64_t serial;               /* the picture's settings' count (gfx_aurora_settings_serial) last seen */
    unsigned changed;              /* s_begun when that count last moved: nothing kept for HALO_KEEP pictures after */
} s_hm;
static uint64_t fnv(uint64_t h, const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    for (size_t i = 0; i < n; i++)
        h = (h ^ b[i]) * 0x100000001B3ull;
    return h;
}
/* the mask's whole making, as a number: 0 when it cannot be kept (a word in a frame a picture between moves, guest copies) */
static uint64_t mask_key(const uint32_t r[4])
{
    if (!B.host)
        return 0;
    for (int i = 0; i < s_mask.recs; i++)
        if (s_mask.rec[i].frame != 0)
            return 0;
    uint32_t size[4] = {0, 0, 0, 0};
    (void)gfx_render_size(size);
    uint64_t h = 0xCBF29CE484222325ull;
    h = fnv(h, r, 16), h = fnv(h, size, sizeof size), h = fnv(h, &s_w, sizeof s_w), h = fnv(h, &s_h, sizeof s_h);
    h = fnv(h, s_mask.rec, (size_t)s_mask.recs * sizeof *s_mask.rec);
    h = fnv(h, s_mask.v, (size_t)s_mask.vs * sizeof *s_mask.v);
    return h ? h : 1;
}
/* the words white on black over r (its EFB pixels), each as it was asked */
static void mask_words(const uint32_t r[4])
{
    ortho();
    fn_80038EEC(0, 0, (float)s_w, (float)s_h, 0, 1);
    GXSetNumTevStages(1);
    GXSetTevOrder(0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    stage_plain(0);
    fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_RASC);
    fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_RASA);
    fn_80037B14(BM_NONE, BL_ONE, BL_ZERO, LO_CLEAR);
    rect_quad(r, 0, 0x000000FFu);
    s_ui_stages = -1;
    for (int i = 0; i < s_mask.recs; i++) {
        const struct mask_rec *m = &s_mask.rec[i];
        u32 l = m->box[0] > r[0] ? m->box[0] : r[0], t = m->box[1] > r[1] ? m->box[1] : r[1];
        u32 rt = m->box[2] < r[0] + r[2] ? m->box[2] : r[0] + r[2], b = m->box[3] < r[1] + r[3] ? m->box[3] : r[1] + r[3];
        if (rt <= l || b <= t)
            continue;
        projection(m->proj);
        menu_gx_load_in(m->frame, &m->mtx);
        if (m->tile)
            fn_80038EEC((float)m->tl[0], (float)m->tl[1], (float)m->tl[2], (float)m->tl[3], 0, 1);
        else
            fn_80038EEC(0, 0, (float)s_w, (float)s_h, 0, 1);
        GXSetScissor(l, t, rt - l, b - t);
        quads_draw(s_mask.v + m->first, m->quads, m->stages);
    }
}
/* the mask over r copied (KEY_M1) and blurred both ways into KEY_M1: sigma 2 EFB pixels */
static void mask_blur(const uint32_t r[4])
{
    ortho();
    fn_80038EEC(0, 0, (float)s_w, (float)s_h, 0, 1);
    copy_at(KEY_M1, r[0], r[1], r[2], r[3], 0, 0);
    mask_gauss(KEY_M1, KEY_M0, r, 0);
    mask_gauss(KEY_M0, KEY_M1, r, 1);
}

void menu_gx_halo_end(void)
{
    uint32_t r[4];
    const int words = s_mask.quads;
    const int part = words ? mask_rect(r) : 0;
    if (copy_log_on()) {
        s_cl.none += !words, s_cl.part += part, s_cl.whole += words && !part;
        if (part)
            memcpy(s_cl.rect, r, sizeof r);
        if (s_mask.stray && !s_mask.stray_said)
            s_mask.stray_said = 1,
            fprintf(stderr, "menu: !!! %d draws in the backing's mask that are no words (the last from line %d): they stay in the picture\n",
                    s_mask.stray, s_mask.stray_line);
    }
    if (!words) {                                  /* no word: no backing, nothing put aside */
        menu_gx_mask_pass = 0, s_mask.on = 0;
        projection(s_f.proj);
        s_space = 3;
        s_ui_stages = -1;
        return;
    }
    s_mask.replay = 1;
    const uint64_t k = mask_key(r);
    {   /* (a change of the picture's settings, MSAA's, HDR's: Aurora takes it a little later; nothing kept meanwhile) */
        const uint64_t serial = gfx_aurora_settings_serial();
        if (serial != s_hm.serial)
            s_hm.serial = serial, s_hm.changed = s_begun, s_hm.ok = 0;
    }
    if (k && s_hm.ok && s_hm.key == k && s_begun - s_hm.at < HALO_KEEP) {
        s_cl.kept++;                               /* the mask kept: nothing drawn, nothing copied */
        menu_gx_mask_pass = 0, s_mask.on = 0, s_mask.replay = 0;
        ortho();                                   /* (the composite's space, as the blur leaves it) */
        fn_80038EEC(0, 0, (float)s_w, (float)s_h, 0, 1);
    } else {                                       /* (made: the EFB's rectangle put aside and laid back) */
        s_hm.ok = k != 0 && s_begun - s_hm.changed >= HALO_KEEP, s_hm.key = k, s_hm.at = s_begun;
        ortho();
        fn_80038EEC(0, 0, (float)s_w, (float)s_h, 0, 1);
        /* (a mask that may be kept is a kept tile: in a true frame left out to catch up its making is drawn all the same,
         * GX_AURORA_KEEP, so the frames after it read the mask it says it made) */
        if (s_hm.ok)
            gfx_keep_tile(1);
        copy_at(KEY_SHARP, r[0], r[1], r[2], r[3], 0, 0);   /* the race there, sharp: put back after the mask */
        mask_words(r);
        menu_gx_mask_pass = 0, s_mask.on = 0, s_mask.replay = 0;
        mask_blur(r);
        if (s_hm.ok)
            gfx_keep_frame(), gfx_keep_tile(0);
        copy_load(OBJ_COPY, key(KEY_SHARP), r[2], r[3], rect_exact(r) ? NEAR : LINEAR, 0);   /* (plain_rect's lay-back, in r) */
        GXSetNumTevStages(1);
        GXSetTevOrder(0, 0, 0, GX_COLOR_NULL);
        stage_plain(0);
        fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_TEXC);
        fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_KONST);
        fn_80037B14(BM_NONE, BL_ONE, BL_ZERO, LO_CLEAR);
        if (rect_exact(r))
            rect_quad(r, 1, 0xFFFFFFFFu);
        else
            quad_rect(r[2], r[3], 1, 0, 0xFFFFFFFFu);    /* (the whole picture at a scale it does not copy 1:1 at: as before) */
    }
    halo_composite(r);
    apply_view();
    projection(s_f.proj);
    s_space = 3;
    s_ui_stages = -1;
}

/* a word's colour in the backing's mask: white by its brightness (full from the dim grey up; the hovered word, black
 * on the plate, none), its alpha kept */
static uint32_t mask_rgba(uint32_t rgba)
{
    uint32_t m = rgba >> 24;
    if ((rgba >> 16 & 0xFF) > m)
        m = rgba >> 16 & 0xFF;
    if ((rgba >> 8 & 0xFF) > m)
        m = rgba >> 8 & 0xFF;
    m = m >= 0xB0 ? 255 : m * 255 / 0xB0;
    return m << 24 | m << 16 | m << 8 | (rgba & 0xFF);
}

/* the menu's quads: the distance field's slope stages (4 each: one for small words, more for big ones), the
 * vertex colour, the vertex alpha */
void menu_gx_quads(const menu_vtx *v, int quads, int slope_stages)
{
    if (quads <= 0)
        return;
    if (slope_stages < 1)
        slope_stages = 1;
    if (slope_stages > 3)
        slope_stages = 3;
    if (s_mask.on && !s_mask.replay) {             /* the backing's mask: kept, drawn in menu_gx_halo_end */
        if (!mask_keep(v, quads, slope_stages) && !s_mask.fail)
            s_mask.fail = 1, fprintf(stderr, "menu: no memory for the backing's mask: words without their backing\n");
        return;
    }
    quads_draw(v, quads, slope_stages);
}
static void quads_draw(const menu_vtx *v, int quads, int slope_stages)
{
    if (s_ui_stages != slope_stages || s_tcs != 1) {
        s_ui_stages = slope_stages;
        tex_load(OBJ_ATLAS, (struct tsrc){B.atlas, 0, TEX_ATLAS, 1}, (u32)menu_gx_atlas->w, (u32)menu_gx_atlas->h, TF_I8, CLAMP,
                 LINEAR, 0);
        const int n = slope_stages + 1;
        GXSetNumTevStages((u32)n);
        for (int s = 0; s < n; s++) {
            GXSetTevOrder(s, 0, 0, GX_COLOR0A0);
            stage_plain(s);
            fn_800370A0(s, CC_ZERO, CC_ZERO, CC_ZERO, s == 0 ? CC_RASC : CC_CPREV);
            if (s < slope_stages) {
                /* 4 (t - 0.375): the field's 0.5 stays 0.5, its slope four times steeper */
                GXSetTevKAlphaSel(s, KASEL_1_8);
                fn_800370E4(s, s == 0 ? CA_TEXA : CA_APREV, CA_ZERO, CA_ZERO, CA_KONST);   /* a + 1/8: no register */
                fn_80037190(s, TEV_ADD, TB_SUBHALF, CS_4, 1, TEVPREV);
            } else
                fn_800370E4(s, CA_ZERO, CA_APREV, CA_RASA, CA_ZERO);
        }
        fn_80037B14(BM_BLEND, BL_SRCALPHA, BL_INVSRCALPHA, LO_CLEAR);
        layout(1);
    }
    fn_8003462C(GX_QUADS, GX_VTXFMT, (u32)quads * 4u);
    for (int i = 0; i < quads * 4; i++) {
        put_f32(v[i].x), put_f32(v[i].y), put_f32(v[i].z);
        gfx_wg_put32(menu_gx_mask_pass ? mask_rgba(v[i].rgba) : v[i].rgba);
        put_f32(v[i].s), put_f32(v[i].t);
    }
}

/* the game's state back and its GX cache invalidated: the game's own drawing sends every value it uses again */
static void hand_back(void)
{
    s_ui_stages = -1;
    restore_state();
    fn_80072808();                                   /* the game's GX cache: every value sent again when next used */
    /* ... and its vertex descriptor's (fn_8007245C sets the VCD only when the flags differ from lbl_801A6D28, which
     * fn_80072808 leaves alone): our GXClearVtxDesc/GXSetVtxDesc (layout) went past it, so a game model drawn next with
     * the flags it drew last kept OUR descriptor and its lists were read as commands (the owner's crash 2026-11-18:
     * the stand's emblem shells' depth pass, fn_1_FD844, right after menu_gx_rect_aside, on Golden Fox; Aurora's
     * "Reader overrun" FATAL) */
    fn_800723F8();
    GXInvalidateTexAll();
}

void menu_gx_end(void)
{
    hand_back();
    s_open = 0;
}

/* (tags-2) A PIECE between two of the game's draws (gfx.h gfx_set_hud_piece: the name tags at the post point, before the game's
 * HUD): the game's state put aside as menu_gx_begin does, with its projection, viewport and scissor kept beside it and put back
 * at the end (the frame's own drawing goes on after it: menu_garage.c's projectors' rule), and none of the frame's own
 * bookkeeping (the hit regions, the copies' names given up, the tree: the overlay's drawing of this frame does those).
 * 0: not begun (the menu's drawing is open, or its memory never came) */
static int s_piece;
int menu_gx_piece_begin(void)
{
    if (s_open || !B.ok)
        return 0;
    const u32 keep = B.base + 0x1A0;                 /* (projection 7, viewport 6, scissor 4 words: 0x1A0..0x1E4 of the block) */
    GXGetProjectionv((f32 *)H(keep));
    fn_80038F10((f32 *)H(keep + 0x1C));
    GXGetScissor((u32 *)H(keep + 0x34), (u32 *)H(keep + 0x38), (u32 *)H(keep + 0x3C), (u32 *)H(keep + 0x40));
    s_frame = 0, s_flat_slot = 0, gfx_draw_mark(3u << 8);
    s_open = 1, s_piece = 1;
    s_clips = 0;
    save_state();
    common_2d();
    s_space = 2;
    return 1;
}
void menu_gx_piece_end(void)
{
    if (!s_piece)
        return;
    hand_back();
    const u32 keep = B.base + 0x1A0;
    GXSetProjectionv((f32 *)H(keep));
    fn_80038EEC(sim_gf(keep + 0x1C), sim_gf(keep + 0x20), sim_gf(keep + 0x24), sim_gf(keep + 0x28), sim_gf(keep + 0x2C),
                sim_gf(keep + 0x30));
    GXSetScissor(sim_g32(keep + 0x34), sim_g32(keep + 0x38), sim_g32(keep + 0x3C), sim_g32(keep + 0x40));
    s_open = 0, s_piece = 0;
}

/* (tags-2) the 2D space (EFB pixels, as menu_gx_2d) with every draw after it at the scene's depth `depth` (0..1 as the depth buffer
 * holds it: Aurora's reversed depth, 1 the near plane) and tested against what the scene left there (LEQUAL as the game's models,
 * never written). The menu's flat draws all stand at view z -0.5 (depth(); the words' matrix the same), so the projection's depth
 * row alone places them: the renderer's orthographic depth is ClipDepthScale x (z - P23) (Aurora gx.hpp clip_depth_scale,
 * redraw.cpp uniform_proj, with P22 -1 as ortho()'s), so P23 = -0.5 - depth / ClipDepthScale puts z -0.5 at `depth`. A flat
 * slot's correction in a picture between moves that z by its own depth row (app_tags.c app_tags_between: the tag's depth there) */
#define CLIP_DEPTH_SCALE (1.0f - 1e-7f)
void menu_gx_2d_at(float depth)
{
    const float v[7] = {1.0f, 2.0f / (float)s_w, -1.0f, -2.0f / (float)s_h, 1.0f, -1.0f, -0.5f - depth / CLIP_DEPTH_SCALE};
    projection(v);
    mtx34 id;
    m34_identity(&id);
    menu_gx_load_mtx(&id);
    fn_80037BC0(1, GX_LEQUAL, 0);
    s_space = 2;
    s_ui_stages = -1;
}

/* A scene inside the menu's own drawing (a tile's preview between menu_gx_begin and _end): the space the page had
 * loaded, put back after the game's drawing */
static struct {
    int space, frame;
    float proj[7];
    mtx34 mtx;
} s_scene;

static void space_back(void)
{
    if (s_scene.space == 3) {
        projection(s_scene.proj);
        menu_gx_load_in(s_scene.frame, &s_scene.mtx);
    } else
        gfx_draw_mark(3u << 8), s_frame = 0;        /* (the scene's own frames end with it) */
    s_space = s_scene.space ? s_scene.space : 2;
    s_ui_stages = -1;
}

/* The Garage's scene (menu_garage.c), before the menu: the race's picture put aside (a copy that also clears the EFB's
 * colour and depth to the copy's clear values, as the game's own frame end does), the EFB filled with the room's
 * colour (depth left far), and the game's state and GX cache handed back for its own drawing of the scene. Inside a
 * tile (menu_gx_tile_begin) only the tile is put aside, cleared and filled, and the game draws in the tile's viewport
 * and scissor. Inside the menu's drawing (menu_gx_begin) the game's state is the one put aside there.
 * `race`: how much of the race menu_gx_scene_end will lay back (its own argument). Outside a tile, 0 makes this a full
 * cover (gfx_cover): the picture so far is never seen nor read again in the frame, so the renderer leaves its drawing
 * out (the race, and the menu's drawing before this). Any view that covers the whole picture opaquely puts the race
 * aside here with 0 (draw only what is seen: menu/README.md). */
static int s_scene_covered;   /* this scene began as a full cover (menu_gx_scene_end lays nothing back) */
void menu_gx_scene_begin(uint32_t rgba, float race)
{
    if (s_open) {
        s_scene.space = s_space;
        memcpy(s_scene.proj, s_proj, sizeof s_proj);
        s_scene.mtx = s_mtx, s_scene.frame = s_frame;
    } else
        save_state();
    gfx_draw_mark(3u << 8);                         /* a scene starts in no frame (its own frames: the scene's to tell) */
    common_2d();
    if (s_tile) {
        memcpy(s_tc, s_tl, sizeof s_tc), s_tc_exact = 0;
        copy_at(KEY_TILE, s_tl[0], s_tl[1], s_tl[2], s_tl[3], 0, 1);
        fill_xy(s_tl[0], s_tl[1], s_tl[2], s_tl[3], rgba);
        apply_view();
    } else {
        s_scene_covered = race <= 0.0f;
        /* (only when the race allows it: no course switch under way, whose outgoing race keeps its last pictures and
         * copies for the fade, and no one-time picture drawn in this frame, a machine's drop shadow: copies read in
         * later frames, which Aurora's check found left out, 2026-11-16; app_races_may_cover) */
        if (s_scene_covered && app_races_may_cover && app_races_may_cover())
            gfx_cover();                             /* (the copy's clear next: the cover's own) */
        copy_at(KEY_RACE, 0, 0, s_w, s_h, 0, 1);
        fill(rgba);
        if (s_clips > 0)
            apply_view();
    }
    hand_back();
}

/* A scene over what is drawn, in a tile (CHOOSE's live machines, menu_garage.c garage_grid_cell): as
 * menu_gx_scene_begin, but the tile keeps its picture. It is put aside (the copy's clear clears its depth too) and laid
 * back opaque, so the game's drawing stands over the page's; menu_gx_scene_end(1 - a) then shows it at a. Outside a
 * tile: nothing (the scene would cover the picture).
 * The rectangle put aside is one around the tile that copies 1:1 (menu_gx_rect_exact's way: a few EFB pixels wider at
 * most), laid back texel for render pixel, nearest: the picture under the grid comes back as it was, to the pixel. Until
 * 2026-11-20 the tile itself was copied and laid back by a quad a pixel wider each way, filtered, its texture clamped:
 * at a render scale that is no whole number (2560x1440: 4 x 3.214) the background under the focused machine came back
 * resampled, and a band of its last row and column stretched past the box's right and bottom edges (the owner: "some
 * kind of box that messes with the background look ... a visual distortion"). That way stays for a tile no rectangle
 * near it copies 1:1. */
static int render_scale(float sc[2], uint32_t size[4]);
static int exact_axis(u32 *x, u32 *w, u32 most, float sc);
static int rect_quad(const uint32_t r[4], int tcs, uint32_t rgba);
static void lay_back_log(const char *what, const uint32_t r[4]);
void menu_gx_scene_over(void)
{
    if (!s_tile)
        return;
    if (s_open) {
        s_scene.space = s_space;
        memcpy(s_scene.proj, s_proj, sizeof s_proj);
        s_scene.mtx = s_mtx, s_scene.frame = s_frame;
    } else
        save_state();
    gfx_draw_mark(3u << 8);                         /* a scene starts in no frame (its own frames: the scene's to tell) */
    common_2d();
    {
        uint32_t r[4];
        float sc[2];
        memcpy(r, s_tl, sizeof r);
        s_tc_exact = render_scale(sc, 0) && exact_axis(&r[0], &r[2], s_w, sc[0]) && exact_axis(&r[1], &r[3], s_h, sc[1]);
        memcpy(s_tc, s_tc_exact ? r : s_tl, sizeof s_tc);
    }
    copy_at(KEY_TILE, s_tc[0], s_tc[1], s_tc[2], s_tc[3], 0, 1);
    copy_load(OBJ_COPY, key(KEY_TILE), s_tc[2], s_tc[3], s_tc_exact ? NEAR : LINEAR, 0);
    GXSetNumTevStages(1);
    GXSetTevOrder(0, 0, 0, GX_COLOR_NULL);
    stage_plain(0);
    fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_TEXC);
    fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_TEXA);
    fn_80037B14(BM_NONE, BL_ONE, BL_ZERO, LO_CLEAR);
    if (s_tc_exact) {
        rect_quad(s_tc, 1, 0xFFFFFFFFu);
        lay_back_log("over", s_tc);
        apply_view();
        hand_back();
        return;
    }
    lay_back_log("over", s_tc);
    /* a pixel wider each way than the copy, its texture clamped there: at a render scale that is no whole number
     * (2.2) the renderer's copy clears a column its quad of the same rectangle does not cover (black lines down the
     * grid's columns) */
    layout(1);
    const float x = (float)s_tl[0], y = (float)s_tl[1], w = (float)s_tl[2], h = (float)s_tl[3];
    static const float corner[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    fn_8003462C(GX_QUADS, GX_VTXFMT, 4);
    for (int v = 0; v < 4; v++) {
        const float cx = corner[v][0] < 0 ? -1.0f : w + 1.0f, cy = corner[v][1] < 0 ? -1.0f : h + 1.0f;
        put_f32(x + cx), put_f32(y + cy), put_f32(-0.5f);
        gfx_wg_put32(0xFFFFFFFFu);
        put_f32(cx / w), put_f32(cy / h);
    }
    apply_view();
    hand_back();
}

/* Rectangle r's picture put aside (r: EFB pixels, menu_gx_rect_exact's, around the tile the game then draws in) while
 * the game draws alone there (CHOOSE's kept machines: garage_grid_capture), as menu_gx_scene_begin's tile: r copied with
 * the copy's clear and filled with `rgba`, the game's state handed back (the tile's viewport and scissor), and,
 * menu_gx_rect_back, r's picture laid back opaque. Every pixel the copy clears is covered: exactly (r copies 1:1, laid
 * back texel for pixel) or a pixel wider each way kept to r by the scissor (a render scale like 2.2 cleared a column a
 * quad of the rectangle's own did not cover: menu_gx_scene_over's black lines) */
static int rect_quad(const uint32_t r[4], int tcs, uint32_t rgba);
static int rect_exact(const uint32_t r[4]);
static void lay_back_log(const char *what, const uint32_t r[4]);
void menu_gx_rect_aside(const uint32_t r[4], uint32_t rgba)
{
    if (!s_tile || !B.ok || !r[2] || !r[3])
        return;
    if (s_open) {
        s_scene.space = s_space;
        memcpy(s_scene.proj, s_proj, sizeof s_proj);
        s_scene.mtx = s_mtx, s_scene.frame = s_frame;
    } else
        save_state();
    gfx_draw_mark(3u << 8);                         /* a scene starts in no frame (its own frames: the scene's to tell) */
    common_2d();
    copy_at(KEY_TILE, r[0], r[1], r[2], r[3], 0, 1);
    GXSetNumTevStages(1);
    GXSetTevOrder(0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    stage_plain(0);
    fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_RASC);
    fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_RASA);
    fn_80037B14(BM_NONE, BL_ONE, BL_ZERO, LO_CLEAR);
    rect_quad(r, 0, rgba);
    apply_view();
    hand_back();
}
void menu_gx_rect_back(const uint32_t r[4])
{
    if (!s_tile || !B.ok || !r[2] || !r[3])
        return;
    if (!s_open)
        save_state();
    common_2d();
    lay_back_log("tile", r);
    copy_load(OBJ_COPY, key(KEY_TILE), r[2], r[3], rect_exact(r) ? NEAR : LINEAR, 0);
    GXSetNumTevStages(1);
    GXSetTevOrder(0, 0, 0, GX_COLOR_NULL);
    stage_plain(0);
    fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_TEXC);
    fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_TEXA);
    fn_80037B14(BM_NONE, BL_ONE, BL_ZERO, LO_CLEAR);
    rect_quad(r, 1, 0xFFFFFFFFu);
    apply_view();
    if (s_open)
        space_back();
    else
        hand_back();
}

/* The whole picture put aside (menu_gx_picture_keep) and laid back opaque (menu_gx_picture_back) around a drawing of
 * the game's that may reach past its tile: a part's thumbnail (menu_garage.c thumb_draw) left the picture black but for
 * its tile in some pictures (the shots of copies 470 and 530 of a menu run, 2026-11-15), the part's own drawing
 * clearing the EFB outside the tile's scissor */
void menu_gx_picture_keep(void)
{
    if (s_open)
        return;
    save_state();
    common_2d();
    copy_at(KEY_RACE, 0, 0, s_w, s_h, 0, 0);
    hand_back();
}
void menu_gx_picture_back(void)
{
    if (s_open)
        return;
    save_state();
    common_2d();
    plain_from(KEY_RACE, 0);
    hand_back();
}

/* The course switch behind the menu (app_races.h, menu.c): the old race's last picture kept (before the menu's
 * drawing: the race alone) and, over the new race's first pictures, laid back at a falling `amount` (1 the old
 * picture alone). Its copy has a key of its own: the Garage's and the thumbnails' keys stay theirs meanwhile */
void menu_gx_fade_keep(void)
{
    if (s_open || !B.ok)
        return;
    if (!B.fade.host && !B.fade.guest && name_new(&B.fade, copy_room(s_w, s_h)) != 0) {   /* (kept for the session) */
        fprintf(stderr, "menu: no memory for the course switch's picture (%u bytes)\n", copy_room(s_w, s_h));
        return;
    }
    if (getenv("MENU_DEBUG"))
        fprintf(stderr, "menu: the course switch's picture kept at %p / %08X (%ux%u)\n", B.fade.host, B.fade.guest, s_w, s_h);
    save_state();
    common_2d();
    copy_at(KEY_FADE, 0, 0, s_w, s_h, 0, 0);
    hand_back();
}
void menu_gx_fade_lay(float amount)
{
    if (s_open || !B.ok || (!B.fade.host && !B.fade.guest) || !(amount > 0.0f))
        return;
    save_state();
    common_2d();
    use_copy_wh(KEY_FADE, s_w, s_h);
    const uint32_t a = (uint32_t)(255.0f * (amount > 1.0f ? 1.0f : amount) + 0.5f);
    konst(3, 0xFFFFFF00u | a);
    GXSetNumTevStages(1);
    GXSetTevOrder(0, 0, 0, GX_COLOR_NULL);
    stage_plain(0);
    GXSetTevKAlphaSel(0, KASEL_K3_A);
    fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_TEXC);
    fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_KONST);
    fn_80037B14(BM_BLEND, BL_SRCALPHA, BL_INVSRCALPHA, LO_CLEAR);
    quad_xy(0, 0, s_w, s_h, 1, 0, 0xFFFFFFFFu);
    if (s_clips > 0)
        apply_view();
    hand_back();
}

/* The live fade (app_races.c): the outgoing race's frame, drawn at the shown frame's start (Aurora's layer 1, at
 * 1 / `scale` of the picture: its top-left part), copied to the course switch's key and the EFB cleared after it, so
 * the shown race draws on a clear picture; and laid over the shown race at `amount` (that copy stretched over the
 * picture). The coming race's warm-up (layer 2) is copied the same way, never laid. */
int menu_gx_layer_ready(void) { return B.ok && !s_open; }
void menu_gx_layer_keep(int scale)
{
    if (s_open || !B.ok || scale < 1)
        return;
    if (!B.fade.host && !B.fade.guest && name_new(&B.fade, copy_room(s_w, s_h)) != 0)
        return;
    save_state();
    common_2d();
    copy_at(KEY_FADE, 0, 0, gfx_layer_side(s_w, scale), gfx_layer_side(s_h, scale), 0, 1);
    hand_back();
}
void menu_gx_layer_lay(float amount, int scale)
{
    if (s_open || !B.ok || (!B.fade.host && !B.fade.guest) || !(amount > 0.0f) || scale < 1)
        return;
    save_state();
    common_2d();
    use_copy_wh(KEY_FADE, gfx_layer_side(s_w, scale), gfx_layer_side(s_h, scale));
    const uint32_t a = (uint32_t)(255.0f * (amount > 1.0f ? 1.0f : amount) + 0.5f);
    konst(3, 0xFFFFFF00u | a);
    GXSetNumTevStages(1);
    GXSetTevOrder(0, 0, 0, GX_COLOR_NULL);
    stage_plain(0);
    GXSetTevKAlphaSel(0, KASEL_K3_A);
    fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_TEXC);
    fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_KONST);
    fn_80037B14(BM_BLEND, BL_SRCALPHA, BL_INVSRCALPHA, LO_CLEAR);
    quad_xy(0, 0, s_w, s_h, 1, 0, 0xFFFFFFFFu);
    if (s_clips > 0)
        apply_view();
    hand_back();
}

/* Views (app_races.h "Views"; README-views.md): view v's frame is drawn at the shown frame's start as Aurora's layer
 * GFX_VIEW_LAYER + v at 1 / `scale` of the picture (its top-left part), copied here to the view's own key and the EFB
 * cleared after it (as the live fade's layer 1), so the shown race draws on a clear picture; then laid where the menu
 * wants (menu_gx_view_lay). A key has memory of its own (as B.fade), made again only for a larger copy */
enum { VIEW_KEYS = 8 };
static struct { struct name n; u32 bytes, w, h; int kept; } s_vk[VIEW_KEYS];
void menu_gx_view_keep(int v, int scale)
{
    if (s_open || !B.ok || v < 0 || v >= VIEW_KEYS || scale < 1)
        return;
    const u32 w = gfx_layer_side(s_w, scale), h = gfx_layer_side(s_h, scale);   /* (the rectangle Aurora drew it into, whole) */
    if (!w || !h)
        return;
    if (copy_room(w, h) > s_vk[v].bytes) {
        if (s_vk[v].n.host || s_vk[v].n.guest)
            name_free(&s_vk[v].n);
        s_vk[v].bytes = 0, s_vk[v].kept = 0;
        if (name_new(&s_vk[v].n, copy_room(w, h)) != 0) {
            fprintf(stderr, "menu: no memory for view %d's picture (%u bytes)\n", v, copy_room(w, h));
            return;
        }
        s_vk[v].bytes = copy_room(w, h);
    }
    save_state();
    common_2d();
    GXSetTexCopySrc(0, 0, (u16)w, (u16)h);
    fn_80034BB8((u16)w, (u16)h, TF_RGBA8, 0);
    fn_80037BC0(1, GX_ALWAYS, 1);                /* (a copy's clear clears depth only while depth updates are on) */
    COPY_LINE(), copy_log(0, 0);
    copy_into(s_vk[v].n, 1);
    fn_80037BC0(0, GX_ALWAYS, 0);
    GXInvalidateTexAll();
    hand_back();
    s_vk[v].w = w, s_vk[v].h = h, s_vk[v].kept = 1;
}
/* view v's last kept picture over the box x, y, w, h (EFB pixels) at `amount`; 0 when it has none yet. `cover`: cropped
 * to the box's shape about its middle (the live lobby view's card: a wider box than the picture), else stretched whole */
static int view_lay(int v, u32 x, u32 y, u32 w, u32 h, float amount, int cover, u32 lean);
int menu_gx_view_lay(int v, u32 x, u32 y, u32 w, u32 h, float amount) { return view_lay(v, x, y, w, h, amount, 0, 0); }
int menu_gx_view_lay_cover(int v, u32 x, u32 y, u32 w, u32 h, float amount) { return view_lay(v, x, y, w, h, amount, 1, 0); }
/* ... in a leaning frame (the menus' slanted card: menu_coursepick.h cpk_lean_quad's shape): its foot from x to x + w at
 * y + h, its top `lean` to the right; the picture cropped to the frame's box (w + lean across) about its middle and cut
 * along the two slanted edges, never sheared */
int menu_gx_view_lay_lean(int v, u32 x, u32 y, u32 w, u32 h, u32 lean, float amount) { return view_lay(v, x, y, w, h, amount, 1, lean); }
static int view_lay(int v, u32 x, u32 y, u32 w, u32 h, float amount, int cover, u32 lean)
{
    if (v < 0 || v >= VIEW_KEYS || !s_vk[v].kept || !B.ok || !(amount > 0.0f) || !w || !h)
        return 0;
    const int was_open = s_open;
    if (!was_open)
        save_state();
    common_2d();
    copy_load(OBJ_COPY, s_vk[v].n, s_vk[v].w, s_vk[v].h, LINEAR, 0);
    const uint32_t a = (uint32_t)(255.0f * (amount > 1.0f ? 1.0f : amount) + 0.5f);
    konst(3, 0xFFFFFF00u | a);
    GXSetNumTevStages(1);
    GXSetTevOrder(0, 0, 0, GX_COLOR_NULL);
    stage_plain(0);
    GXSetTevKAlphaSel(0, KASEL_K3_A);
    fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_TEXC);
    fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_KONST);
    fn_80037B14(BM_BLEND, BL_SRCALPHA, BL_INVSRCALPHA, LO_CLEAR);
    if (cover) {
        /* the key's part of the box's shape: its texture coordinates scaled about the middle (quad_xy's offsets are per
         * corner: corner + off, so a scale is the corner's own share of it) */
        const float bw = (float)(w + lean), kw = (float)s_vk[v].w, kh = (float)s_vk[v].h, box = bw / (float)h, key = kw / kh;
        const float su = box < key ? box / key : 1.0f, sv = box < key ? 1.0f : key / box;
        layout(1);
        static const float corner[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
        fn_8003462C(GX_QUADS, GX_VTXFMT, 4);
        for (int c = 0; c < 4; c++) {
            /* (the top corners `lean` to the right; each corner's texture coordinate its place in the box) */
            const float px = corner[c][0] * (float)w + (corner[c][1] == 0 ? (float)lean : 0.0f), fx = px / bw;
            put_f32(px + (float)x), put_f32(corner[c][1] * (float)h + (float)y), put_f32(-0.5f);
            gfx_wg_put32(0xFFFFFFFFu);
            put_f32(0.5f + (fx - 0.5f) * su), put_f32(0.5f + (corner[c][1] - 0.5f) * sv);
        }
    } else
        quad_xy(x, y, w, h, 1, 0, 0xFFFFFFFFu);
    if (s_clips > 0 || s_tile)
        apply_view();
    if (was_open)
        space_back();
    else
        hand_back();
    return 1;
}

/* ... and after it: the race (or what was under the tile) laid back over the scene at `race` (0 none, 1 the race
 * alone) */
void menu_gx_scene_end(float race)
{
    if (s_scene_covered && race > 0.0f && !s_tile) {
        static int said;
        if (!said++)
            fprintf(stderr, "menu: a scene begun as a full cover lays the race back (%.3f): its picture was left out\n", race);
    }
    if (!s_tile)
        s_scene_covered = 0;
    if (race <= 0.0f && !s_open)
        return;
    if (!s_open)
        save_state();
    common_2d();
    if (race > 0.0f) {
        const u32 x = s_tile ? s_tc[0] : 0, y = s_tile ? s_tc[1] : 0;
        const u32 w = s_tile ? s_tc[2] : s_w, h = s_tile ? s_tc[3] : s_h;
        const int exact = s_tile && s_tc_exact;   /* (menu_gx_scene_over's: texel for render pixel) */
        copy_load(OBJ_COPY, key(s_tile ? KEY_TILE : KEY_RACE), w, h, exact ? NEAR : LINEAR, 0);
        const uint32_t a = (uint32_t)(255.0f * (race > 1.0f ? 1.0f : race) + 0.5f);
        konst(3, 0xFFFFFF00u | a);
        GXSetNumTevStages(1);
        GXSetTevOrder(0, 0, 0, GX_COLOR_NULL);
        stage_plain(0);
        GXSetTevKAlphaSel(0, KASEL_K3_A);
        fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_TEXC);
        fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_KONST);
        fn_80037B14(BM_BLEND, BL_SRCALPHA, BL_INVSRCALPHA, LO_CLEAR);
        if (exact)
            rect_quad(s_tc, 1, 0xFFFFFFFFu);
        else
            quad_xy(x, y, w, h, 1, 0, 0xFFFFFFFFu);
    }
    if (s_tile || s_clips > 0)
        apply_view();
    if (s_open)
        space_back();
    else
        hand_back();
}

/* menu_gx_scene_end(0) after laying the kept tile back over each of n rectangles (EFB pixels: x0 y0 x1 y1, then the
 * scene's alpha there): the scene shows at that alpha in each (CHOOSE's machines fading in, a row sliding in) */
void menu_gx_scene_end_rects(const float (*r)[5], int n)
{
    if (!s_tile || n <= 0) {
        menu_gx_scene_end(0.0f);
        return;
    }
    if (!s_open)
        save_state();
    common_2d();
    /* (menu_gx_scene_end's own way, a konst alpha a rectangle: no pipeline of its own to compile at a first use) */
    /* (the copy's texels over its own render pixels: menu_gx_scene_over's 1:1 copy starts at the render pixel
     * floor(x s) and is lround(w s) texels wide, laid nearest; else the tile's EFB rectangle, filtered) */
    float tx = (float)s_tc[0], ty = (float)s_tc[1], tw = (float)s_tc[2], th = (float)s_tc[3];
    float sc[2];
    const int exact = s_tc_exact && render_scale(sc, 0);
    if (exact) {
        tx = floorf((float)s_tc[0] * sc[0]) / sc[0], tw = (float)lroundf((float)s_tc[2] * sc[0]) / sc[0];
        ty = floorf((float)s_tc[1] * sc[1]) / sc[1], th = (float)lroundf((float)s_tc[3] * sc[1]) / sc[1];
    }
    copy_load(OBJ_COPY, key(KEY_TILE), s_tc[2], s_tc[3], exact ? NEAR : LINEAR, 0);
    GXSetNumTevStages(1);
    GXSetTevOrder(0, 0, 0, GX_COLOR_NULL);
    stage_plain(0);
    GXSetTevKAlphaSel(0, KASEL_K3_A);
    fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_TEXC);
    fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_KONST);
    fn_80037B14(BM_BLEND, BL_SRCALPHA, BL_INVSRCALPHA, LO_CLEAR);
    layout(1);
    for (int i = 0; i < n; i++) {
        const float x0 = fmaxf(r[i][0], tx), y0 = fmaxf(r[i][1], ty), x1 = fminf(r[i][2], tx + tw), y1 = fminf(r[i][3], ty + th);
        const float back = 1.0f - (r[i][4] < 0 ? 0 : r[i][4] > 1 ? 1 : r[i][4]);
        if (x1 <= x0 || y1 <= y0 || back <= 0.0f)
            continue;
        konst(3, 0xFFFFFF00u | (uint32_t)(255.0f * back + 0.5f));
        const float px[4] = {x0, x1, x1, x0}, py[4] = {y0, y0, y1, y1};
        fn_8003462C(GX_QUADS, GX_VTXFMT, 4);
        for (int v = 0; v < 4; v++) {
            put_f32(px[v]), put_f32(py[v]), put_f32(-0.5f);
            gfx_wg_put32(0xFFFFFFFFu);
            put_f32((px[v] - tx) / tw), put_f32((py[v] - ty) / th);
        }
    }
    apply_view();
    if (s_open)
        space_back();
    else
        hand_back();
}

/* ---- the tuning panel (menu_tune.c: Dear ImGui's triangles) ----
 * Drawn into the game's picture like the menu, so the renderer's own captures show it. Its font texture (I8, 8 x 4
 * texel tiles) has its own block from the game's heap, taken when the panel first opens. Each vertex is the display's
 * pixel scaled onto the EFB (the picture fills the window), coloured by its vertex colour, its alpha the texture's
 * times the vertex's; each draw command's clip rectangle is the scissor. */
static struct {
    u8 *tex;                       /* program memory */
    u32 w, h;
} P;

int menu_gx_panel_font(const unsigned char *alpha, int w, int h)
{
    if (P.tex)
        return 0;
    if (!B.ok || w <= 0 || h <= 0 || (w & 7) || (h & 3) || w > 1024 || h > 1024)
        return -1;
    const u32 bytes = (u32)w * (u32)h;
    if (!(P.tex = (u8 *)host_take(bytes)))
        return -1;
    P.w = (u32)w, P.h = (u32)h;
    u8 *out = P.tex;
    for (int ty = 0; ty < h / 4; ty++)
        for (int tx = 0; tx < w / 8; tx++)
            for (int y = 0; y < 4; y++)
                for (int x = 0; x < 8; x++)
                    *out++ = alpha[(size_t)(ty * 4 + y) * (size_t)w + (size_t)(tx * 8 + x)];
    fprintf(stderr, "menu: the tuning panel's font %dx%d in program memory\n", w, h);
    return 0;
}

/* a command's triangles: `count` indices from `first`, each vertex the display's pixel scaled (sx sy) and moved (ox oy)
 * onto the EFB; GXBegin takes at most 65535 vertices: 60000 at a time */
_Static_assert(sizeof(menu_tune_vtx) == sizeof(menu_gx_ui_vtx), "the panel's vertex is the list's");
static void ui_tris(const menu_gx_ui_vtx *vtx, const uint32_t *idx, u32 first, u32 count, float sx, float sy, float ox,
                    float oy)
{
    for (u32 at = 0; at + 3 <= count;) {
        u32 n = count - at;
        if (n > 3 * 20000)
            n = 3 * 20000;
        n -= n % 3;
        fn_8003462C(GX_TRIANGLES, GX_VTXFMT, n);
        for (u32 i = 0; i < n; i++) {
            const menu_gx_ui_vtx *v = &vtx[idx[first + at + i]];
            put_f32(v->x * sx + ox), put_f32(v->y * sy + oy), put_f32(-0.5f);
            gfx_wg_put32(v->rgba);
            put_f32(v->u), put_f32(v->v);
        }
        at += n;
    }
}

void menu_gx_panel(const menu_tune_draw_list *l)
{
    if (!P.tex || l->display_w <= 0 || l->display_h <= 0)
        return;
    ortho();
    tex_load(OBJ_PANEL, (struct tsrc){P.tex, 0, TEX_PANEL, 1}, P.w, P.h, TF_I8, CLAMP, LINEAR, 0);
    GXSetNumTevStages(1);
    GXSetTevOrder(0, 0, 0, GX_COLOR0A0);
    stage_plain(0);
    fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_RASC);
    fn_800370E4(0, CA_ZERO, CA_TEXA, CA_RASA, CA_ZERO);
    fn_80037B14(BM_BLEND, BL_SRCALPHA, BL_INVSRCALPHA, LO_CLEAR);
    layout(1);
    s_ui_stages = -1;
    const float sx = (float)s_w / (float)l->display_w, sy = (float)s_h / (float)l->display_h;
    for (int c = 0; c < l->cmd_count; c++) {
        const menu_tune_cmd *k = &l->cmd[c];
        float x0 = k->clip[0] * sx, y0 = k->clip[1] * sy, x1 = k->clip[2] * sx, y1 = k->clip[3] * sy;
        x0 = x0 < 0 ? 0 : x0, y0 = y0 < 0 ? 0 : y0;
        x1 = x1 > (float)s_w ? (float)s_w : x1, y1 = y1 > (float)s_h ? (float)s_h : y1;
        if (x1 <= x0 || y1 <= y0)
            continue;
        const u32 l0 = (u32)x0, t0 = (u32)y0;
        GXSetScissor(l0, t0, (u32)ceilf(x1) - l0, (u32)ceilf(y1) - t0);
        ui_tris((const menu_gx_ui_vtx *)l->vtx, l->idx, k->first, k->count, sx, sy, 0, 0);
    }
    if (s_tile || s_clips > 0)
        apply_view();
    else
        GXSetScissor(0, 0, s_w, s_h);
    projection(s_f.proj);
    s_space = 3;
    s_ui_stages = -1;
}


/* ======== the draw layer's primitives (menu_gx.h; README.md "The draw layer") ======== */

/* ---- images ----
 * One pool of slots for every image (README.md "The image service"). Each slot counts to the owner set when it was made
 * (menu_gx_image_owner); an owner at its budget gives one back (its evict) before it makes another, and a full pool asks
 * the caches (the owners with an evict) for their least recently drawn one, the one with the most slots first. (Until
 * 2026-11-16: 256 slots, the art cache's own cap the whole of them; once full, an image failed every frame it was asked
 * for, resampled first.) */
enum { IMAGES = 1024 };
enum { KEPT = -1 };                /* an image's format: a kept copy of the picture (menu_gx_tile_keep) */
static struct image {
    void *tex;                     /* our texels (format > 0: program memory, host_take; given back when freed) */
    u32 ver;                       /* ... their version (Aurora's: a new one at each write) */
    u32 data;                      /* the game's texels in guest memory (format 0), sampled in place */
    struct name key;               /* a kept copy's name (format KEPT) */
    u32 bytes;
    int w, h, format, tf;          /* format: MENU_GX_*, 0 the game's data, KEPT a copy */
    unsigned flags;
    int alpha;                     /* drawn as white with the texel's value as alpha (I8 kept as alpha) */
    int owner;                     /* MENU_GX_OWN_* */
    int used;
} I[IMAGES + 1];

static struct {
    int owner;                                       /* the one images are made for now */
    int used[MENU_GX_OWNERS], budget[MENU_GX_OWNERS];  /* budget 0: none but the pool */
    int (*evict[MENU_GX_OWNERS])(void);
    unsigned made[MENU_GX_OWNERS], evicted[MENU_GX_OWNERS], failed[MENU_GX_OWNERS];   /* since the last take */
    int in_use;
    unsigned frees;                                  /* slots given back so far (menu_gx_image_frees) */
    int said;                                        /* the pool's full said (once until a slot is free) */
} S;

static struct image *img(menu_gx_image im) { return im > 0 && im <= IMAGES && I[im].used ? &I[im] : 0; }

/* the pool's slots: IMAGES, fewer with MENU_GX_IMAGES=N (a test of a full pool: its caches asked, its failures kept) */
static int pool(void)
{
    static int n;
    if (!n) {
        const char *e = getenv("MENU_GX_IMAGES");
        n = e && atoi(e) > 0 && atoi(e) < IMAGES ? atoi(e) : IMAGES;
    }
    return n;
}

int menu_gx_image_owner(int owner)
{
    const int was = S.owner;
    S.owner = owner >= 0 && owner < MENU_GX_OWNERS ? owner : MENU_GX_OWN_OTHER;
    return was;
}

void menu_gx_image_budget(int owner, int slots, int (*evict)(void))
{
    if (owner < 0 || owner >= MENU_GX_OWNERS)
        return;
    S.budget[owner] = slots < 0 ? 0 : slots;
    S.evict[owner] = evict;
}

unsigned menu_gx_image_frees(void) { return S.frees + 1u; }

void menu_gx_image_counts(menu_gx_image_count *out, int take)
{
    if (out) {
        memset(out, 0, sizeof *out);
        out->pool = pool(), out->in_use = S.in_use;
        for (int o = 0; o < MENU_GX_OWNERS; o++) {
            out->used[o] = S.used[o], out->budget[o] = S.budget[o];
            out->made[o] = S.made[o], out->evicted[o] = S.evicted[o], out->failed[o] = S.failed[o];
        }
    }
    if (take)
        memset(S.made, 0, sizeof S.made), memset(S.evicted, 0, sizeof S.evicted), memset(S.failed, 0, sizeof S.failed);
}

static const char *const s_owner_word[MENU_GX_OWNERS] = {"other", "art", "thumbnails", "emblems", "imports", "venues", "title", "mods"};
const char *menu_gx_owner_word(int owner) { return owner >= 0 && owner < MENU_GX_OWNERS ? s_owner_word[owner] : "?"; }

/* owner o's cache asked for one back (its evict frees its least recently drawn image: menu_gx_image_free); 1 when one came */
static int ask_back(int o)
{
    if (!S.evict[o] || S.used[o] <= 0)
        return 0;
    const unsigned before = S.frees;
    if (!S.evict[o]() || S.frees == before)
        return 0;
    S.evicted[o]++;
    return 1;
}

/* a free slot for the owner making one now: its budget first, then the pool; 0 (counted as its failure) when none */
static menu_gx_image slot(void)
{
    const int o = S.owner;
    while (S.budget[o] && S.used[o] >= S.budget[o])
        if (!ask_back(o)) {
            S.failed[o]++;
            return 0;
        }
    for (unsigned refused = 0;;) {
        for (int i = 1; i <= pool(); i++)
            if (!I[i].used) {
                memset(&I[i], 0, sizeof I[i]);
                I[i].owner = o;
                return i;
            }
        int most = -1;   /* the pool full: the cache holding the most slots gives one back (one that cannot: the next) */
        for (int c = 0; c < MENU_GX_OWNERS; c++)
            if (S.evict[c] && S.used[c] > 0 && !(refused >> c & 1) && (most < 0 || S.used[c] > S.used[most]))
                most = c;
        if (most < 0)
            break;
        if (!ask_back(most))
            refused |= 1u << most;
    }
    if (!S.said)
        fprintf(stderr, "menu_gx: no image slot left (%d, %s asking)\n", pool(), s_owner_word[o]);
    S.said = 1;
    S.failed[o]++;
    return 0;
}

/* slot im made (its fields set, used = 1): counted to its owner */
static void slot_made(menu_gx_image im)
{
    I[im].used = 1;
    S.used[I[im].owner]++, S.made[I[im].owner]++, S.in_use++;
}

/* image im into map 0 (by the GX object OBJ_IMAGE), sampled nearest when it is so or `nearest` asks */
static void load_image(menu_gx_image im, const struct image *p, int nearest)
{
    const int wrap = p->flags & MENU_GX_REPEAT ? REPEAT : CLAMP;
    const int f = nearest || (p->flags & MENU_GX_NEAREST) ? NEAR : LINEAR;
    struct tsrc t = {0, p->data, 0, 0};
    if (p->format > 0)
        t = (struct tsrc){p->tex, 0, TEX_ID | (u32)im << 1 | (f == NEAR), p->ver};
    else if (p->format == KEPT)
        t = name_src(p->key);
    tex_load(OBJ_IMAGE, t, (u32)p->w, (u32)p->h, p->tf, wrap, f, 0);
}

/* a format's tile: texels across and down, bytes */
static void tile_of(int tf, int *tw, int *th, u32 *tb)
{
    *tw = tf == TF_I8 || tf == 2 /* IA4 */ ? 8 : tf == 0 /* I4 */ || tf == 14 /* CMPR */ ? 8 : 4;
    *th = tf == 0 || tf == 14 ? 8 : 4;
    *tb = tf == TF_RGBA8 ? 64u : 32u;
}

static u32 tiled_bytes(int tf, int w, int h)
{
    int tw, th;
    u32 tb;
    tile_of(tf, &tw, &th, &tb);
    return (u32)((w + tw - 1) / tw) * (u32)((h + th - 1) / th) * tb;
}

/* our own image: zeroed texels in program memory */
static menu_gx_image image_host(int w, int h, int format, int tf, unsigned flags)
{
    const u32 bytes = tiled_bytes(tf, w, h);
    const menu_gx_image im = slot();
    if (!im)
        return 0;
    struct image *p = &I[im];
    if (!(p->tex = host_take(bytes))) {
        fprintf(stderr, "menu_gx: no program memory for a %dx%d image (%u bytes)\n", w, h, bytes);
        S.failed[p->owner]++;
        return 0;
    }
    p->ver = next_ver();
    p->bytes = bytes, p->w = w, p->h = h, p->format = format, p->tf = tf, p->flags = flags;
    p->alpha = format == MENU_GX_ALPHA8;
    slot_made(im);
    return im;
}

menu_gx_image menu_gx_image_new(int w, int h, int format, unsigned flags)
{
    if (!B.ok || w <= 0 || h <= 0 || w > 1024 || h > 1024)
        return 0;
    const int tf = format == MENU_GX_RGBA8 ? TF_RGBA8 : format == MENU_GX_RGB5A3 ? TF_RGB5A3 : format == MENU_GX_ALPHA8 ? TF_I8 : -1;
    return tf < 0 ? 0 : image_host(w, h, format, tf, flags);
}

/* straight R G B A bytes (one byte for ALPHA8) into the tiles */
int menu_gx_image_write(menu_gx_image im, int x, int y, int w, int h, const void *pixels, int stride)
{
    struct image *p = img(im);
    if (!p || p->format <= 0 || p->format == MENU_GX_TILED || !pixels)
        return -1;
    if (x < 0)
        w += x, pixels = (const u8 *)pixels - x * (p->alpha ? 1 : 4), x = 0;
    if (y < 0)
        h += y, pixels = (const u8 *)pixels - (long)y * stride, y = 0;
    if (x + w > p->w)
        w = p->w - x;
    if (y + h > p->h)
        h = p->h - y;
    if (w <= 0 || h <= 0)
        return 0;
    int tw, th;
    u32 tb;
    tile_of(p->tf, &tw, &th, &tb);
    const int across = (p->w + tw - 1) / tw;
    u8 *out = (u8 *)p->tex;
    for (int j = 0; j < h; j++) {
        const u8 *row = (const u8 *)pixels + (long)j * stride;
        const int py = y + j;
        for (int i = 0; i < w; i++) {
            const int px = x + i;
            u8 *t = out + ((u32)(py / th) * (u32)across + (u32)(px / tw)) * tb;
            const int at = (py % th) * tw + px % tw;
            if (p->tf == TF_I8)
                t[at] = row[i];
            else {
                const u8 *c = row + 4 * i;
                if (p->tf == TF_RGBA8) {
                    t[2 * at] = c[3], t[2 * at + 1] = c[0];               /* A R, then G B 32 bytes on */
                    t[32 + 2 * at] = c[1], t[32 + 2 * at + 1] = c[2];
                } else {
                    const u16 v = c[3] == 255 ? (u16)(0x8000u | (u32)(c[0] >> 3) << 10 | (u32)(c[1] >> 3) << 5 | c[2] >> 3)
                                              : (u16)((u32)(c[3] >> 5) << 12 | (u32)(c[0] >> 4) << 8 | (u32)(c[1] >> 4) << 4 | c[2] >> 4);
                    t[2 * at] = (u8)(v >> 8), t[2 * at + 1] = (u8)v;
                }
            }
        }
    }
    p->ver = next_ver();                             /* (Aurora reads them again at their next draw) */
    return 0;
}

void *menu_gx_image_bytes(menu_gx_image im, uint32_t *bytes)
{
    struct image *p = img(im);
    if (bytes)
        *bytes = p && p->format > 0 ? p->bytes : 0;
    return p && p->format > 0 ? p->tex : 0;
}

void menu_gx_image_written(menu_gx_image im)
{
    struct image *p = img(im);
    if (p && p->format > 0)
        p->ver = next_ver();
}

menu_gx_image menu_gx_image_guest(uint32_t data, int w, int h, int gx_format, unsigned flags)
{
    if (!B.ok || !data || w <= 0 || h <= 0 || w > 1024 || h > 1024)
        return 0;
    if (gx_format < 0 || (gx_format > TF_RGBA8 && gx_format != 14))
        return 0;                                        /* the colour-indexed formats need their palette */
    const menu_gx_image im = slot();
    if (!im)
        return 0;
    struct image *p = &I[im];
    p->data = data, p->bytes = tiled_bytes(gx_format, w, h), p->w = w, p->h = h, p->format = 0, p->tf = gx_format;
    p->flags = flags, p->alpha = 0;
    slot_made(im);
    return im;
}

menu_gx_image menu_gx_image_copy(const void *tiles, uint32_t bytes, int w, int h, int gx_format, unsigned flags)
{
    if (!B.ok || !tiles || w <= 0 || h <= 0 || w > 1024 || h > 1024 || gx_format < 0 || (gx_format > TF_RGBA8 && gx_format != 14))
        return 0;
    const u32 need = tiled_bytes(gx_format, w, h);
    if (bytes < need)
        return 0;
    const menu_gx_image im = image_host(w, h, MENU_GX_TILED, gx_format, flags);
    if (im)
        memcpy(I[im].tex, tiles, need);
    return im;
}

/* fn_80071484's texture set: +0 the count, +4 the headers (16 bytes each: +0 the format and flags, +4 the data's
 * offset from +8's file, +8 width, +A height), +8 the file (fn_800718BC reads them so) */
menu_gx_image menu_gx_image_tpl(uint32_t set, int index, unsigned flags)
{
    if (!set || (!pres_has(set, 16) && (set & 0x3FFFFFFFu) >= 0x01800000u))
        return 0;                                        /* neither main memory nor presentation memory */
    if (index < 0 || (u32)index >= sim_g32(set))
        return 0;
    const u32 hd = sim_g32(set + 4) + 16u * (u32)index;
    const u32 fmt = sim_g32(hd);
    if (fmt & 0x100)                                    /* the game's own refusal (fn_800718BC) */
        return 0;
    return menu_gx_image_guest(sim_g32(set + 8) + sim_g32(hd + 4), sim_g16(hd + 8), sim_g16(hd + 0xA), (int)(fmt & 0x1F), flags);
}

int menu_gx_image_size(menu_gx_image im, int *w, int *h)
{
    struct image *p = img(im);
    if (w)
        *w = p ? p->w : 0;
    if (h)
        *h = p ? p->h : 0;
    return p ? 0 : -1;
}

void menu_gx_image_free(menu_gx_image im)
{
    struct image *p = img(im);
    if (!p)
        return;
    p->used = 0;
    if (p->format > 0)
        host_give(p->tex);                              /* our own texels back (a game image's are the game's) */
    else if (p->format == KEPT)
        name_free(&p->key);
    p->tex = 0, p->data = 0;
    S.used[p->owner]--, S.in_use--, S.frees++, S.said = 0;
}

/* ---- the TEV for an image (or none) ---- */
static void use_image(menu_gx_image im, int nearest)
{
    const struct image *p = img(im);
    GXSetNumTevStages(1);
    if (p) {
        load_image(im, p, nearest);
        GXSetTevOrder(0, 0, 0, GX_COLOR0A0);
    } else
        GXSetTevOrder(0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    stage_plain(0);
    if (!p || p->alpha)
        fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_RASC);
    else
        fn_800370A0(0, CC_ZERO, CC_TEXC, CC_RASC, CC_ZERO);
    if (!p)
        fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_RASA);
    else
        fn_800370E4(0, CA_ZERO, CA_TEXA, CA_RASA, CA_ZERO);
    fn_80037B14(BM_BLEND, BL_SRCALPHA, BL_INVSRCALPHA, LO_CLEAR);
    layout(p ? 1 : 0);
    s_ui_stages = -1;
}

/* ---- the space ---- */
void menu_gx_2d(void)
{
    fn_80037BC0(0, GX_ALWAYS, 0);                    /* (a scene's depth test ended: menu_gx_3d_scene) */
    ortho();
    s_space = 2;
    s_ui_stages = -1;
}

void menu_gx_3d(void)
{
    fn_80037BC0(0, GX_ALWAYS, 0);
    projection(s_f.proj);
    s_space = 3;
    s_ui_stages = -1;
}

/* the frame's perspective with the scene's own near and far planes, so a point's depth is the one the scene's drawing
 * gave it there, and each pixel tested against what the scene left (LEQUAL, as the game's models), never written */
void menu_gx_3d_scene(float n, float f)
{
    float v[7];
    memcpy(v, s_f.proj, sizeof v);
    v[5] = -n / (f - n), v[6] = -(f * n) / (f - n);
    projection(v);
    fn_80037BC0(1, GX_LEQUAL, 0);
    s_space = 3;
    s_ui_stages = -1;
}

int menu_gx_to_screen(const float p[3], float out[2])
{
    float e[3], xn, yn;
    m34_apply(&s_mtx, p, e);
    if (s_proj[0] == 0.0f) {                            /* perspective: w = -z */
        const float w = -e[2];
        if (w <= 1e-6f)
            return 0;
        xn = (s_proj[1] * e[0] + s_proj[2] * e[2]) / w;
        yn = (s_proj[3] * e[1] + s_proj[4] * e[2]) / w;
    } else
        xn = s_proj[1] * e[0] + s_proj[2], yn = s_proj[3] * e[1] + s_proj[4];
    const float vx = s_tile ? (float)s_tl[0] : 0, vy = s_tile ? (float)s_tl[1] : 0;
    const float vw = s_tile ? (float)s_tl[2] : (float)s_w, vh = s_tile ? (float)s_tl[3] : (float)s_h;
    out[0] = vx + (xn + 1.0f) * 0.5f * vw;
    out[1] = vy + (1.0f - yn) * 0.5f * vh;
    return 1;
}

/* ---- drawing ---- */
static float depth(void) { return s_space == 3 ? 0.0f : -0.5f; }

static void be32_at(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v; }
uint32_t menu_gx_list_put(uint8_t *at, int prim, const menu_gx_vert *v, int n)
{
    if (n <= 0 || n > 0xFFFF)
        return 0;
    const uint32_t bytes = 3u + 16u * (uint32_t)n;
    if (!at)
        return bytes;
    at[0] = (uint8_t)(prim | GX_VTXFMT), at[1] = (uint8_t)(n >> 8), at[2] = (uint8_t)n;
    uint8_t *p = at + 3;
    for (int i = 0; i < n; i++, p += 16) {
        uint32_t w[3];
        memcpy(w, &v[i].x, 12);
        be32_at(p, w[0]), be32_at(p + 4, w[1]), be32_at(p + 8, w[2]), be32_at(p + 12, v[i].rgba);
    }
    return bytes;
}

/* GXCallDisplayList as the SDK's (the dirty state sent, a flush primitive when one is due, then the call: a list in
 * program memory, gfx_host_list): the SDK's own is not in the program's tree (nothing of the game's reaches it) */
extern void fn_8003458C(void);                        /* __GXSetDirtyState */
extern void __GXSendFlushPrim(void);
void menu_gx_list(const void *list, uint32_t size, uint32_t tint)
{
    if (menu_gx_mask_pass || !list || !size || (size & 31u) || !(tint & 0xFFu))
        return;
    use_image(0, 0);
    if (tint != 0xFFFFFFFFu) {                         /* the vertex colour times K3 */
        konst(3, tint);
        GXSetTevKColorSel(0, KCSEL_K3), GXSetTevKAlphaSel(0, KASEL_K3_A);
        fn_800370A0(0, CC_ZERO, CC_RASC, CC_KONST, CC_ZERO);
        fn_800370E4(0, CA_ZERO, CA_RASA, CA_KONST, CA_ZERO);
    }
    const u32 gx = GX_DATA();
    if (sim_g32(gx + 0x4F4))
        fn_8003458C();
    if (sim_g32(gx) == 0)
        __GXSendFlushPrim();
    gfx_host_list(list, size);                         /* (read where the call stands: gfx_dev.c, as a list in main memory) */
    s_ui_stages = -1;
}

void menu_gx_depth(int mode)
{
    if (menu_gx_mask_pass)
        return;
    if (mode == MENU_GX_DEPTH_WRITE)
        fn_80037BC0(1, GX_ALWAYS, 1);
    else if (mode == MENU_GX_DEPTH_TEST)
        fn_80037BC0(1, GX_LEQUAL, 1);
    else
        fn_80037BC0(0, GX_ALWAYS, 0);
}

static void draw_with(int prim, const menu_gx_vert *v, int n, menu_gx_image im, void (*callback)(void))
{
    if (menu_gx_mask_pass || n <= 0 || n > 60000)
        return;
    use_image(im, 0);
    if (callback) {
        fn_80072808();                               /* the game's GX cache: what the callback asks is sent */
        callback();
    }
    const int tex = img(im) != 0;
    fn_8003462C((u32)prim, GX_VTXFMT, (u32)n);
    for (int i = 0; i < n; i++) {
        put_f32(v[i].x), put_f32(v[i].y), put_f32(v[i].z);
        gfx_wg_put32(v[i].rgba);
        if (tex)
            put_f32(v[i].s), put_f32(v[i].t);
    }
    if (callback) {
        fn_80072808();                               /* (the cache holds the callback's values, the menu writes past it) */
        s_tcs = -1;                                  /* its texture coordinates and stages: ours set again at the next draw */
        s_ui_stages = -1;
    }
}

void menu_gx_draw(int prim, const menu_gx_vert *v, int n, menu_gx_image im) { draw_with(prim, v, n, im, 0); }

static menu_gx_vert vert(float x, float y, uint32_t rgba, float s, float t)
{
    menu_gx_vert o = {x, y, depth(), rgba, s, t};
    return o;
}

void menu_gx_rect(float x0, float y0, float x1, float y1, uint32_t rgba)
{
    const menu_gx_vert v[4] = {vert(x0, y0, rgba, 0, 0), vert(x1, y0, rgba, 1, 0), vert(x1, y1, rgba, 1, 1), vert(x0, y1, rgba, 0, 1)};
    menu_gx_draw(MENU_GX_QUADS, v, 4, 0);
}

static uint32_t mix4(const uint32_t c[4], float u, float w)
{
    uint32_t o = 0;
    for (int sh = 24; sh >= 0; sh -= 8) {
        const float a = (float)(c[0] >> sh & 0xFF), b = (float)(c[1] >> sh & 0xFF), cc = (float)(c[2] >> sh & 0xFF),
                    d = (float)(c[3] >> sh & 0xFF);
        const float top = a + (b - a) * u, bot = d + (cc - d) * u, m = top + (bot - top) * w;
        o |= (uint32_t)(m + 0.5f) << sh;
    }
    return o;
}

void menu_gx_rect4(float x0, float y0, float x1, float y1, const uint32_t c[4], int div)
{
    if (div < 1)
        div = 1;
    if (div > 64)
        div = 64;
    menu_gx_vert v[4 * 64];
    for (int j = 0; j < div; j++) {
        int n = 0;
        for (int i = 0; i < div; i++) {
            const float u0 = (float)i / (float)div, u1 = (float)(i + 1) / (float)div;
            const float w0 = (float)j / (float)div, w1 = (float)(j + 1) / (float)div;
            const float xa = x0 + (x1 - x0) * u0, xb = x0 + (x1 - x0) * u1, ya = y0 + (y1 - y0) * w0, yb = y0 + (y1 - y0) * w1;
            v[n++] = vert(xa, ya, mix4(c, u0, w0), 0, 0);
            v[n++] = vert(xb, ya, mix4(c, u1, w0), 0, 0);
            v[n++] = vert(xb, yb, mix4(c, u1, w1), 0, 0);
            v[n++] = vert(xa, yb, mix4(c, u0, w1), 0, 0);
        }
        menu_gx_draw(MENU_GX_QUADS, v, n, 0);
    }
}

void menu_gx_image_rect(float x0, float y0, float x1, float y1, menu_gx_image im, const float uv[4], uint32_t tint)
{
    static const float whole[4] = {0, 0, 1, 1};
    const float *t = uv ? uv : whole;
    const menu_gx_vert v[4] = {vert(x0, y0, tint, t[0], t[1]), vert(x1, y0, tint, t[2], t[1]), vert(x1, y1, tint, t[2], t[3]),
                               vert(x0, y1, tint, t[0], t[3])};
    menu_gx_draw(MENU_GX_QUADS, v, 4, im);
}

void menu_gx_image_rect_with(float x0, float y0, float x1, float y1, menu_gx_image im, const float uv[4], uint32_t tint,
                             void (*callback)(void))
{
    static const float whole[4] = {0, 0, 1, 1};
    const float *t = uv ? uv : whole;
    const menu_gx_vert v[4] = {vert(x0, y0, tint, t[0], t[1]), vert(x1, y0, tint, t[2], t[1]), vert(x1, y1, tint, t[2], t[3]),
                               vert(x0, y1, tint, t[0], t[3])};
    draw_with(MENU_GX_QUADS, v, 4, im, callback);
}

void menu_gx_line(float x0, float y0, float x1, float y1, float width, uint32_t rgba)
{
    const float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
    if (len <= 0 || width <= 0)
        return;
    const float nx = -dy / len, ny = dx / len;            /* across the line, unit */
    if (s_space == 3) {
        const float h = 0.5f * width;
        const menu_gx_vert v[4] = {vert(x0 + nx * h, y0 + ny * h, rgba, 0, 0), vert(x1 + nx * h, y1 + ny * h, rgba, 0, 0),
                                   vert(x1 - nx * h, y1 - ny * h, rgba, 0, 0), vert(x0 - nx * h, y0 - ny * h, rgba, 0, 0)};
        menu_gx_draw(MENU_GX_QUADS, v, 4, 0);
        return;
    }
    /* 2D: a core of the width less one pixel, a pixel's fringe on each side going to nothing (ImGui's anti-aliased
     * lines' way); under a pixel wide, the core is nothing and the fringe's alpha the width's share */
    float core = 0.5f * (width - 1.0f), a = 1.0f;
    if (core < 0)
        a = width, core = 0;
    const uint32_t c = (rgba & ~0xFFu) | (uint32_t)((float)(rgba & 0xFF) * a + 0.5f), z = rgba & ~0xFFu;
    const float o = core + 1.0f;
    const menu_gx_vert v[12] = {
        vert(x0 + nx * o, y0 + ny * o, z, 0, 0), vert(x1 + nx * o, y1 + ny * o, z, 0, 0),
        vert(x1 + nx * core, y1 + ny * core, c, 0, 0), vert(x0 + nx * core, y0 + ny * core, c, 0, 0),
        vert(x0 + nx * core, y0 + ny * core, c, 0, 0), vert(x1 + nx * core, y1 + ny * core, c, 0, 0),
        vert(x1 - nx * core, y1 - ny * core, c, 0, 0), vert(x0 - nx * core, y0 - ny * core, c, 0, 0),
        vert(x0 - nx * core, y0 - ny * core, c, 0, 0), vert(x1 - nx * core, y1 - ny * core, c, 0, 0),
        vert(x1 - nx * o, y1 - ny * o, z, 0, 0), vert(x0 - nx * o, y0 - ny * o, z, 0, 0)};
    menu_gx_draw(MENU_GX_QUADS, v, 12, 0);
}

void menu_gx_outline(float x0, float y0, float x1, float y1, float width, uint32_t rgba)
{
    if (x1 - x0 < 2 * width || y1 - y0 < 2 * width) {
        menu_gx_rect(x0, y0, x1, y1, rgba);
        return;
    }
    menu_gx_rect(x0, y0, x1, y0 + width, rgba);
    menu_gx_rect(x0, y1 - width, x1, y1, rgba);
    menu_gx_rect(x0, y0 + width, x0 + width, y1 - width, rgba);
    menu_gx_rect(x1 - width, y0 + width, x1, y1 - width, rgba);
}

void menu_gx_rrect(float x0, float y0, float x1, float y1, float r, uint32_t rgba)
{
    if (x1 <= x0 || y1 <= y0)
        return;
    const float rmax = fminf(x1 - x0, y1 - y0) / 2;
    r = r > rmax ? rmax : r < 0 ? 0 : r;
    const int per = 9;                       /* segments a corner */
    menu_gx_vert v[4 * (per + 1) + 2], rim[4 * (per + 1) * 4];
    const float cx[4] = {x1 - r, x0 + r, x0 + r, x1 - r}, cy[4] = {y1 - r, y1 - r, y0 + r, y0 + r};
    const float mx = (x0 + x1) / 2, my = (y0 + y1) / 2, z = depth();
    const uint32_t c0 = rgba & 0xFFFFFF00u;
    float p[4 * (per + 1)][2], d[4 * (per + 1)][2];
    int n = 0;
    for (int c = 0; c < 4; c++)
        for (int i = 0; i <= per; i++) {
            const float a = ((float)c + (float)i / (float)per) * 1.5707963f;
            d[n][0] = cosf(a), d[n][1] = sinf(a);
            p[n][0] = cx[c] + r * d[n][0], p[n][1] = cy[c] + r * d[n][1], n++;
        }
    int m = 0;
    v[m++] = vert(mx, my, rgba, 0, 0);
    for (int i = 0; i <= n; i++)
        v[m++] = vert(p[i % n][0], p[i % n][1], rgba, 0, 0);
    (void)z;
    menu_gx_draw(MENU_GX_FAN, v, m, 0);
    if (s_space != 2)
        return;
    /* (2D: a soft rim under an EFB pixel outside the edge) */
    const float e = 0.55f;
    m = 0;
    for (int i = 0; i < n; i++) {
        const int j = (i + 1) % n;
        rim[m++] = vert(p[i][0], p[i][1], rgba, 0, 0);
        rim[m++] = vert(p[i][0] + d[i][0] * e, p[i][1] + d[i][1] * e, c0, 0, 0);
        rim[m++] = vert(p[j][0] + d[j][0] * e, p[j][1] + d[j][1] * e, c0, 0, 0);
        rim[m++] = vert(p[j][0], p[j][1], rgba, 0, 0);
    }
    menu_gx_draw(MENU_GX_QUADS, rim, m, 0);
}

/* a convex quad with round corners (corners in order around, either way; each corner's radius r or less, as its
 * edges allow): each corner an arc tangent to its two edges, its edge smoothed as menu_gx_rrect's in 2D */
void menu_gx_quad_round(const float q[4][2], float r, uint32_t rgba)
{
    enum { PER = 9 };
    menu_gx_vert v[4 * (PER + 1) + 2], rim[4 * (PER + 1) * 4];
    float p[4 * (PER + 1)][2], d[4 * (PER + 1)][2];
    int n = 0;
    float mx = 0, my = 0;
    for (int i = 0; i < 4; i++)
        mx += q[i][0] / 4, my += q[i][1] / 4;
    for (int i = 0; i < 4; i++) {
        const float *pv = q[(i + 3) % 4], *c = q[i], *nx = q[(i + 1) % 4];
        float ax = pv[0] - c[0], ay = pv[1] - c[1], bx = nx[0] - c[0], by = nx[1] - c[1];
        const float la = sqrtf(ax * ax + ay * ay), lb = sqrtf(bx * bx + by * by);
        if (!(la > 1e-3f) || !(lb > 1e-3f))
            return;                          /* (a degenerate quad: nothing) */
        ax /= la, ay /= la, bx /= lb, by /= lb;
        const float th = acosf(fmaxf(-1.0f, fminf(1.0f, ax * bx + ay * by)));   /* the corner's inside angle */
        const float tn = tanf(th / 2);
        float rr = r > 0.5f ? r : 0.5f, t = rr / tn;                             /* (0.5: sharp, its edge still smoothed) */
        const float tmax = fminf(la, lb) / 2;
        if (t > tmax)
            t = tmax, rr = t * tn;
        float hx = ax + bx, hy = ay + by;
        const float hl = sqrtf(hx * hx + hy * hy);
        hx /= hl, hy /= hl;
        const float cx = c[0] + hx * rr / sinf(th / 2), cy = c[1] + hy * rr / sinf(th / 2);
        const float a1 = atan2f(c[1] + ay * t - cy, c[0] + ax * t - cx), a2 = atan2f(c[1] + by * t - cy, c[0] + bx * t - cx);
        float da = a2 - a1;
        while (da > 3.14159265f)
            da -= 6.2831853f;
        while (da < -3.14159265f)
            da += 6.2831853f;
        for (int k = 0; k <= PER; k++) {
            const float a = a1 + da * (float)k / PER;
            d[n][0] = cosf(a), d[n][1] = sinf(a);
            p[n][0] = cx + rr * d[n][0], p[n][1] = cy + rr * d[n][1], n++;
        }
    }
    int m = 0;
    v[m++] = vert(mx, my, rgba, 0, 0);
    for (int i = 0; i <= n; i++)
        v[m++] = vert(p[i % n][0], p[i % n][1], rgba, 0, 0);
    menu_gx_draw(MENU_GX_FAN, v, m, 0);
    if (s_space != 2)
        return;
    const float e = 0.55f;   /* (2D: a soft rim under an EFB pixel outside the edge) */
    const uint32_t c0 = rgba & 0xFFFFFF00u;
    m = 0;
    for (int i = 0; i < n; i++) {
        const int j = (i + 1) % n;
        rim[m++] = vert(p[i][0], p[i][1], rgba, 0, 0);
        rim[m++] = vert(p[i][0] + d[i][0] * e, p[i][1] + d[i][1] * e, c0, 0, 0);
        rim[m++] = vert(p[j][0] + d[j][0] * e, p[j][1] + d[j][1] * e, c0, 0, 0);
        rim[m++] = vert(p[j][0], p[j][1], rgba, 0, 0);
    }
    menu_gx_draw(MENU_GX_QUADS, rim, m, 0);
}

uint32_t menu_gx_hsv(float h, float s, float v, uint32_t alpha)
{
    h -= floorf(h);
    const float k[3] = {5.0f, 3.0f, 1.0f};
    uint32_t o = alpha & 0xFF;
    for (int i = 0; i < 3; i++) {
        float t = fmodf(k[i] + h * 6.0f, 6.0f);
        float m = fminf(t, 4.0f - t);
        m = m < 0 ? 0 : m > 1 ? 1 : m;
        const float c = v - v * s * m;
        o |= (uint32_t)(c * 255.0f + 0.5f) << (24 - 8 * i);
    }
    return o;
}

enum { RING_MAX = 256 };
void menu_gx_hue_disc(float cx, float cy, float r, float val, int segments, uint32_t alpha)
{
    if (segments < 3)
        segments = 3;
    if (segments > RING_MAX)
        segments = RING_MAX;
    menu_gx_vert v[RING_MAX + 2];
    const uint32_t g = (uint32_t)(val * 255.0f + 0.5f);
    v[0] = vert(cx, cy, g << 24 | g << 16 | g << 8 | (alpha & 0xFF), 0, 0);
    for (int i = 0; i <= segments; i++) {
        const float a = 6.28318531f * (float)i / (float)segments;
        v[i + 1] = vert(cx + r * cosf(a), cy - r * sinf(a), menu_gx_hsv((float)i / (float)segments, 1, val, alpha), 0, 0);
    }
    menu_gx_draw(MENU_GX_FAN, v, segments + 2, 0);
}

void menu_gx_hue_ring(float cx, float cy, float r0, float r1, int segments, uint32_t alpha)
{
    if (segments < 3)
        segments = 3;
    if (segments > RING_MAX)
        segments = RING_MAX;
    menu_gx_vert v[2 * RING_MAX + 2];
    for (int i = 0; i <= segments; i++) {
        const float a = 6.28318531f * (float)i / (float)segments, c = cosf(a), sn = sinf(a);
        const uint32_t col = menu_gx_hsv((float)i / (float)segments, 1, 1, alpha);
        v[2 * i] = vert(cx + r1 * c, cy - r1 * sn, col, 0, 0);
        v[2 * i + 1] = vert(cx + r0 * c, cy - r0 * sn, col, 0, 0);
    }
    menu_gx_draw(MENU_GX_STRIP, v, 2 * segments + 2, 0);
}

/* ---- clipping ---- */
void menu_gx_clip_push(float x0, float y0, float x1, float y1)
{
    if (s_clips >= CLIPS)
        return;
    float l = x0 < 0 ? 0 : x0, t = y0 < 0 ? 0 : y0;
    float r = x1 > (float)s_w ? (float)s_w : x1, b = y1 > (float)s_h ? (float)s_h : y1;
    u32 *c = s_clip[s_clips];
    c[0] = (u32)l, c[1] = (u32)t, c[2] = r > l ? (u32)ceilf(r) : c[0], c[3] = b > t ? (u32)ceilf(b) : c[1];
    if (s_clips > 0) {
        const u32 *o = s_clip[s_clips - 1];
        c[0] = c[0] > o[0] ? c[0] : o[0], c[1] = c[1] > o[1] ? c[1] : o[1];
        c[2] = c[2] < o[2] ? c[2] : o[2], c[3] = c[3] < o[3] ? c[3] : o[3];
    }
    s_clips++;
    apply_view();
}

void menu_gx_clip_pop(void)
{
    if (s_clips > 0)
        s_clips--;
    apply_view();
}

/* ---- tiles ---- */
/* a tile's EFB pixels (x y w h) for the box x0 y0 x1 y1: its copy's room (copy_room), 0 when too small */
uint32_t menu_gx_rect_of(float x0, float y0, float x1, float y1, uint32_t out[4])
{
    float l = x0 < 0 ? 0 : x0, t = y0 < 0 ? 0 : y0;
    const float r = x1 > (float)s_w ? (float)s_w : x1, b = y1 > (float)s_h ? (float)s_h : y1;
    if (r - l < 2 || b - t < 2)
        return 0;
    /* even edges: a copy's source rectangle takes them */
    out[0] = (u32)l & ~1u, out[1] = (u32)t & ~1u;
    out[2] = ((u32)ceilf(r) - out[0] + 1u) & ~1u, out[3] = ((u32)ceilf(b) - out[1] + 1u) & ~1u;
    if (out[0] + out[2] > s_w)
        out[2] = (s_w - out[0]) & ~1u;
    if (out[1] + out[3] > s_h)
        out[3] = (s_h - out[1]) & ~1u;
    return out[2] && out[3] ? copy_room(out[2], out[3]) : 0;
}
/* Copies 1:1 at the render scale (the owner sees a kept CHOOSE machine at 1440p: a copy resampled once was softer than the
 * live one). Aurora draws the EFB at a render scale s (render width / logical width, in float; y alike): a copy of x..x+w
 * reads its render pixels floor(x s) .. ceil((x + w) s) into a texture lround(w s) wide (gfx_render_size). Where those agree
 * the copy is 1:1, and laid back over exactly those render pixels (x0 = floor(x s) / s ..) with its texels at theirs and
 * nearest sampling it gives back the very pixels. exact_axis: such an x, w at or around x, w (even, inside 0..most). */
static int render_scale(float sc[2], uint32_t size[4])
{
    uint32_t r[4];
    if (!gfx_render_size(r) || !r[0] || !r[1] || !r[2] || !r[3])
        return 0;
    sc[0] = (float)r[0] / (float)r[2], sc[1] = (float)r[1] / (float)r[3];
    if (size)
        memcpy(size, r, sizeof r);
    return 1;
}
static int copies_whole(u32 x, u32 w, float sc)
{
    const long lo = (long)floorf((float)x * sc), hi = (long)ceilf((float)(x + w) * sc);
    const long texels = lroundf((float)w * sc);
    return hi - lo == (texels < 1 ? 1 : texels);
}
static int exact_axis(u32 *x, u32 *w, u32 most, float sc)
{
    for (u32 grow = 0; grow <= 24; grow += 2)
        for (u32 left = 0; left <= grow; left += 2) {
            if (left > *x)
                break;
            const u32 nx = *x - left, nw = *w + grow;
            if (nx + nw > most)
                continue;
            if (copies_whole(nx, nw, sc)) {
                *x = nx, *w = nw;
                return 1;
            }
        }
    return 0;
}
uint32_t menu_gx_rect_exact(float x0, float y0, float x1, float y1, uint32_t out[4])
{
    if (!menu_gx_rect_of(x0, y0, x1, y1, out))
        return 0;
    float sc[2];
    if (render_scale(sc, 0)) {
        uint32_t r[4];
        memcpy(r, out, sizeof r);
        if (exact_axis(&r[0], &r[2], s_w, sc[0]) && exact_axis(&r[1], &r[3], s_h, sc[1]))
            memcpy(out, r, sizeof r);
    }
    return copy_room(out[2], out[3]);
}
uint32_t menu_gx_render_key(void)
{
    uint32_t r[4] = {0, 0, 0, 0};
    gfx_render_size(r);
    return r[0] * 2654435761u ^ r[1] * 40503u ^ r[2] << 7 ^ r[3] << 19;
}
/* a quad over rectangle r's render pixels exactly (its texture coordinates 0 to 1 there, `tcs` of them, each offset by
 * off[i] in texture units) when r copies 1:1, else a pixel wider each way (its texture clamped there: menu_gx_scene_over's
 * reason) kept to r by the scissor; the scissor is r's either way. 1: exact. Either way every render pixel the scissor
 * lets through is covered whole: a quad of r's own EFB edges ends inside a render pixel at a render scale that is no
 * whole number (330 x 3.214 = 1060.6), and with 4x MSAA that pixel's samples past the edge keep what was under it (the
 * outline's mask, r_quad: the owner's line under the picker's focused machine, 2026-11-20) */
static int rect_quad_off(const uint32_t r[4], int tcs, const float (*off)[2], uint32_t rgba)
{
    GXSetScissor(r[0], r[1], r[2], r[3]);
    layout(tcs);
    float sc[2];
    const int exact = render_scale(sc, 0) && copies_whole(r[0], r[2], sc[0]) && copies_whole(r[1], r[3], sc[1]);
    float x0, y0, x1, y1, u0, v0, u1, v1;
    if (exact) {
        x0 = floorf((float)r[0] * sc[0]) / sc[0], x1 = ceilf((float)(r[0] + r[2]) * sc[0]) / sc[0];
        y0 = floorf((float)r[1] * sc[1]) / sc[1], y1 = ceilf((float)(r[1] + r[3]) * sc[1]) / sc[1];
        u0 = v0 = 0, u1 = v1 = 1;
    } else {
        const float w = (float)r[2], h = (float)r[3];
        x0 = (float)r[0] - 1, y0 = (float)r[1] - 1, x1 = (float)r[0] + w + 1, y1 = (float)r[1] + h + 1;
        u0 = -1 / w, v0 = -1 / h, u1 = 1 + 1 / w, v1 = 1 + 1 / h;
    }
    const float px[4] = {x0, x1, x1, x0}, py[4] = {y0, y0, y1, y1}, pu[4] = {u0, u1, u1, u0}, pv[4] = {v0, v0, v1, v1};
    fn_8003462C(GX_QUADS, GX_VTXFMT, 4);
    for (int v = 0; v < 4; v++) {
        put_f32(px[v]), put_f32(py[v]), put_f32(-0.5f);
        gfx_wg_put32(rgba);
        for (int t = 0; t < tcs; t++)
            put_f32(pu[v] + (off ? off[t][0] : 0)), put_f32(pv[v] + (off ? off[t][1] : 0));
    }
    return exact;
}
static int rect_quad(const uint32_t r[4], int tcs, uint32_t rgba) { return rect_quad_off(r, tcs, 0, rgba); }
static int rect_exact(const uint32_t r[4])
{
    float sc[2];
    return render_scale(sc, 0) && copies_whole(r[0], r[2], sc[0]) && copies_whole(r[1], r[3], sc[1]);
}
/* GARAGE_OUTLINE_LOG=1 (tests): each rectangle of the picture put aside and laid back, what laid it, whether it copies 1:1 */
static void lay_back_log(const char *what, const uint32_t r[4])
{
    static int on = -1;
    if (on < 0)
        on = getenv("GARAGE_OUTLINE_LOG") != NULL;
    if (!on)
        return;
    float sc[2] = {0, 0};
    uint32_t size[4] = {0, 0, 0, 0};
    render_scale(sc, size);
    fprintf(stderr, "outline: field %u %s r %u %u %u %u exact %d scale %.4f %.4f render %ux%u efb %ux%u\n",
            sim_g32(0x801A66A0u), what, r[0], r[1], r[2], r[3], rect_exact(r), sc[0], sc[1], size[0], size[1],
            size[2], size[3]);
}

void menu_gx_tile_begin(float x0, float y0, float x1, float y1)
{
    uint32_t r[4];
    if (!menu_gx_rect_of(x0, y0, x1, y1, r))
        return;
    memcpy(s_tl, r, sizeof s_tl);
    s_tile = 1;
    apply_view();
    gfx_keep_tile(1);                       /* (render1-a4q: what a kept tile draws, drawn in a frame left out to catch up) */
}

/* the tile as it stands now, kept as an image: an EFB copy (RGBA8, the EFB's alpha with it) to a key of its own in
 * program memory (presentation memory with an Aurora without host copies; as big as its texels, so a renderer that reads memory there reads only ours); the renderer keeps
 * the copy at its render scale. `into`: an image kept so before, of the tile's size, copied over (its image returned);
 * 0: new memory. 0 outside a tile or when full. */
menu_gx_image menu_gx_tile_keep(menu_gx_image into)
{
    if (!s_tile || !B.ok)
        return 0;
    const u32 w = s_tl[2], h = s_tl[3];
    const struct image *o = img(into);
    const int reuse = o && o->format == KEPT && (u32)o->w == w && (u32)o->h == h;
    menu_gx_image im = into;
    if (!reuse) {
        if (!(im = slot()))
            return 0;
        struct image *p = &I[im];
        if (name_new(&p->key, copy_room(w, h)) != 0) {
            S.failed[p->owner]++;
            return 0;
        }
        p->bytes = copy_room(w, h), p->w = (int)w, p->h = (int)h, p->format = KEPT, p->tf = TF_RGBA8;
        slot_made(im);
    }
    GXSetTexCopySrc((u16)s_tl[0], (u16)s_tl[1], (u16)w, (u16)h);
    fn_80034BB8((u16)w, (u16)h, TF_RGBA8, 0);
    COPY_LINE(), copy_log(0, 0);
    copy_into(I[im].key, 0);
    GXInvalidateTexAll();
    gfx_keep_frame();                       /* (made once, drawn in later frames: drawn even in a frame left out) */
    return im;
}

/* Rectangles of the picture kept and laid back over what is under them later (CHOOSE's machines at rest:
 * menu_garage_ui.c, garage_grid_capture). menu_gx_keep_rect: an EFB copy (RGBA8, as menu_gx_tile_keep's) of rectangle
 * r (menu_gx_rect_of's EFB pixels) to key `k` (menu_gx_key_new of r's bytes). menu_gx_lay_kept: n drawings each kept twice, over black
 * and over white, laid over their rectangles as the drawing would have blended there: black + under x (white - black)
 * (white - black: how much of what is under shows through; its green channel, the drawing's own blending by alpha
 * being the same for the three), one quad each, in order (a later one over an earlier one where they overlap) */
menu_gx_key menu_gx_key_new(uint32_t bytes)
{
    struct menu_gx_key_s *k = B.ok ? (struct menu_gx_key_s *)calloc(1, sizeof *k) : NULL;
    if (k && name_new(&k->n, bytes) != 0)
        free(k), k = NULL;
    if (k)
        k->bytes = bytes;
    return k;
}
void menu_gx_key_free(menu_gx_key k)
{
    if (!k)
        return;
    name_free(&k->n);
    free(k);
}
void menu_gx_keep_rect(const uint32_t r[4], menu_gx_key k)
{
    if (!B.ok || !k || !r[2] || !r[3])
        return;
    GXSetTexCopySrc((u16)r[0], (u16)r[1], (u16)r[2], (u16)r[3]);
    fn_80034BB8((u16)r[2], (u16)r[3], TF_RGBA8, 0);
    COPY_LINE(), copy_log(0, 0);
    copy_into(k->n, 0);
    GXInvalidateTexAll();
    gfx_keep_frame();                       /* (CHOOSE's cell at rest, kept: as menu_gx_tile_keep's) */
}
enum { BL_SRCCLR = 2 };
void menu_gx_lay_kept(int n, const uint32_t (*r)[4], const menu_gx_key *black, const menu_gx_key *white)
{
    if (!B.ok || n <= 0)
        return;
    /* (inside the menu's drawing: its space, projection and matrix put back after, as menu_gx_scene_end does) */
    const int space = s_space;
    float proj[7];
    memcpy(proj, s_proj, sizeof proj);
    const mtx34 mtx = s_mtx;
    const int frame = s_frame;
    if (!s_open)
        save_state();
    common_2d();
    GXSetTevSwapModeTable(1, 0, 1, 2, 1);            /* table 1: a texture's green read as its alpha too */
    GXSetNumTevStages(2);
    GXSetTevOrder(0, 0, 0, GX_COLOR_NULL);           /* white */
    GXSetTevOrder(1, 1, 1, GX_COLOR_NULL);           /* black */
    stage_plain(0);
    stage_plain(1);
    GXSetTevSwapMode(0, 0, 1);
    GXSetTevSwapMode(1, 0, 1);
    fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_ZERO);
    fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_TEXA);     /* white's green */
    fn_800370A0(1, CC_ZERO, CC_ZERO, CC_ZERO, CC_TEXC);     /* black's colour */
    fn_800370E4(1, CA_TEXA, CA_ZERO, CA_ZERO, CA_APREV);    /* white's green - black's */
    fn_80037190(1, TEV_SUB, TB_ZERO, CS_1, 1, TEVPREV);
    fn_80037B14(BM_BLEND, BL_ONE, BL_SRCALPHA, LO_CLEAR);   /* black + under x that */
    for (int i = 0; i < n; i++) {
        if (!black[i] || !white[i] || !r[i][2] || !r[i][3])
            continue;
        /* (a rectangle that copies 1:1: its texels laid on their own render pixels, nearest; else as menu_gx_scene_over) */
        const int filter = rect_exact(r[i]) ? NEAR : LINEAR;
        copy_load(OBJ_COPY, white[i]->n, r[i][2], r[i][3], filter, 0);
        copy_load(OBJ_COPY2, black[i]->n, r[i][2], r[i][3], filter, 1);
        rect_quad(r[i], 2, 0xFFFFFFFFu);
    }
    GXSetTevSwapMode(0, 0, 0);
    GXSetTevSwapMode(1, 0, 0);
    GXSetTevSwapModeTable(1, 0, 1, 2, 3);
    apply_view();
    if (s_open) {
        projection(proj);
        menu_gx_load_in(frame, &mtx);
        s_space = space;
        s_ui_stages = -1;
    } else
        hand_back();
}

/* ---- an outline round a drawing's own shape (the machine pickers' focus and choice: GARAGE.md "The outline") ----
 * The drawing's cover M in rectangle r (from a kept pair, 1 - (white - black); or an image's alpha), blurred a little
 * (the backing's Gaussian, its taps OUTLINE_STEP EFB pixels apart, one pass a way) and kept as a mask; laid as a ring:
 * alpha = clamp(16 k (blur(M) - t)), the colour flat. Laid before the drawing, which covers the inside: what shows is a
 * band OUTLINE_STEP x about 2.3 wide round the very silhouette, its outer edge anti-aliased, on thin parts as on wide
 * ones. Made in r itself: r's picture put aside first and laid back after (nothing of the passes shows). The mask is
 * kept (o->id: what it was made from) until the caller asks again with another id. */
static float s_ol[3] = {-1, 0, 0};              /* the step (EFB pixels), t, k; GARAGE_OUTLINE=step,t,k (tests) */
static void outline_params(void)
{
    if (s_ol[0] >= 0)
        return;
    s_ol[0] = 0.85f, s_ol[1] = 0.09f, s_ol[2] = 0.6f;
    const char *e = getenv("GARAGE_OUTLINE");
    float a, b, c;
    if (e && sscanf(e, "%f,%f,%f", &a, &b, &c) == 3 && a > 0 && a < 8 && b > 0 && b < 1 && c > 0 && c <= 1)
        s_ol[0] = a, s_ol[1] = b, s_ol[2] = c;
}
static int outline_ready(menu_gx_edge *o, const uint32_t r[4], uint32_t id, int again)
{
    const uint32_t bytes = copy_room(r[2], r[3]);
    if (!B.ok || !bytes || menu_gx_mask_pass)
        return 0;
    if (!again && o->ok && o->id == id && !memcmp(o->rect, r, sizeof o->rect))
        return 2;                                /* (kept) */
    if (!o->mask || o->cap < bytes) {           /* (room for twice: a rectangle growing, as at a page's fold, takes a
                                                 * new name once, not one a frame) */
        const uint32_t whole = copy_room(s_w, s_h), room = bytes * 2u < whole ? bytes * 2u : bytes > whole ? bytes : whole;
        menu_gx_key_free(o->mask);
        o->mask = menu_gx_key_new(room);
        o->cap = o->mask ? room : 0;
        if (!o->mask)
            return 0;
    }
    o->ok = 0;
    return 1;
}
static void outline_space(int *space, float proj[7], mtx34 *mtx)
{
    *space = s_space, *mtx = s_mtx, s_outline_frame = s_frame;
    memcpy(proj, s_proj, sizeof s_proj);
    if (!s_open)
        save_state();
    common_2d();
}
static void outline_space_back(int space, const float proj[7], const mtx34 *mtx)
{
    apply_view();
    if (s_open) {
        projection(proj);
        menu_gx_load_in(s_outline_frame, mtx);
        s_space = space;
        s_ui_stages = -1;
    } else
        hand_back();
}
static void copy_r(const uint32_t r[4], struct name n)
{
    GXSetTexCopySrc((u16)r[0], (u16)r[1], (u16)r[2], (u16)r[3]);
    fn_80034BB8((u16)r[2], (u16)r[3], TF_RGBA8, 0);
    COPY_LINE(), copy_log(0, 0);
    copy_into(n, 0);
    GXInvalidateTexAll();
}
/* a quad over r (its scissor r's), `tcs` texture coordinates 0..1 over it each offset by off[i] (texture units): every
 * render pixel of r covered whole (rect_quad_off; r's copies laid texel for render pixel when r copies 1:1) */
static void r_quad(const uint32_t r[4], int tcs, const float (*off)[2], uint32_t rgba) { rect_quad_off(r, tcs, off, rgba); }
/* one direction of the blur over r: copy src (r's size) drawn in r, then copied to n */
static void outline_gauss(const uint32_t r[4], struct name src, struct name n, int vertical)
{
    static const int sel[4] = {KCSEL_K0_R, KCSEL_K0_G, KCSEL_K0_B, KCSEL_K0_A};
    copy_load(OBJ_COPY, src, r[2], r[3], LINEAR, 0);
    konst(0, 0x37312112u);                       /* 55 49 33 18 (gauss_pass's weights) */
    float off[7][2];
    GXSetNumTevStages(7);
    for (int s = 0; s < 7; s++) {
        const float d = (float)(s - 3) * s_ol[0];
        off[s][0] = vertical ? 0 : d / (float)r[2];
        off[s][1] = vertical ? d / (float)r[3] : 0;
        GXSetTevOrder(s, s, 0, GX_COLOR_NULL);
        stage_plain(s);
        GXSetTevKColorSel(s, sel[s < 3 ? 3 - s : s - 3]);
        fn_800370A0(s, CC_ZERO, CC_TEXC, CC_KONST, s == 0 ? CC_ZERO : CC_CPREV);
        fn_800370E4(s, CA_ZERO, CA_ZERO, CA_ZERO, CA_KONST);
    }
    fn_80037B14(BM_NONE, BL_ONE, BL_ZERO, LO_CLEAR);
    r_quad(r, 7, (const float (*)[2])off, 0xFFFFFFFFu);
    copy_r(r, n);
}
/* r holds M (grey, opaque): blurred both ways into o's mask, r's picture (KEY_T0) laid back */
static void outline_finish(menu_gx_edge *o, const uint32_t r[4], uint32_t id)
{
    copy_r(r, key(KEY_T1));
    outline_gauss(r, key(KEY_T1), key(KEY_T2), 0);
    outline_gauss(r, key(KEY_T2), o->mask->n, 1);
    lay_back_log("edge", r);
    copy_load(OBJ_COPY, key(KEY_T0), r[2], r[3], rect_exact(r) ? NEAR : LINEAR, 0);
    GXSetNumTevStages(1);
    GXSetTevOrder(0, 0, 0, GX_COLOR_NULL);
    stage_plain(0);
    fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_TEXC);
    fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_TEXA);
    fn_80037B14(BM_NONE, BL_ONE, BL_ZERO, LO_CLEAR);
    rect_quad(r, 1, 0xFFFFFFFFu);
    memcpy(o->rect, r, sizeof o->rect);
    o->id = id, o->ok = 1;
}
int menu_gx_edge_kept(menu_gx_edge *o, const uint32_t r[4], menu_gx_key black, menu_gx_key white, uint32_t id,
                         int again)
{
    if (!black || !white)
        return 0;
    const int st = outline_ready(o, r, id, again);
    if (st != 1)
        return st != 0;
    outline_params();
    int space;
    float proj[7];
    mtx34 mtx;
    outline_space(&space, proj, &mtx);
    gfx_keep_tile(1);                           /* (render1-a4s: a rim made once and kept: drawn in a frame left out) */
    copy_r(r, key(KEY_T0));                     /* r's picture, aside */
    /* M = 1 - white + black, each read by its green (the drawing's own blending by alpha), as grey */
    GXSetTevSwapModeTable(2, 1, 1, 1, 1);
    copy_load(OBJ_COPY, white->n, r[2], r[3], LINEAR, 0);
    copy_load(OBJ_COPY2, black->n, r[2], r[3], LINEAR, 1);
    GXSetNumTevStages(2);
    GXSetTevOrder(0, 0, 0, GX_COLOR_NULL);
    GXSetTevOrder(1, 0, 1, GX_COLOR_NULL);
    stage_plain(0);
    stage_plain(1);
    GXSetTevSwapMode(0, 0, 2);
    GXSetTevSwapMode(1, 0, 2);
    fn_800370A0(0, CC_TEXC, CC_ZERO, CC_ZERO, CC_ONE);       /* 1 - white */
    fn_80037128(0, TEV_SUB, TB_ZERO, CS_1, 1, TEVPREV);
    fn_800370A0(1, CC_TEXC, CC_ZERO, CC_ZERO, CC_CPREV);     /* + black */
    fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_KONST);
    fn_800370E4(1, CA_ZERO, CA_ZERO, CA_ZERO, CA_KONST);
    fn_80037B14(BM_NONE, BL_ONE, BL_ZERO, LO_CLEAR);
    r_quad(r, 1, 0, 0xFFFFFFFFu);
    GXSetTevSwapMode(0, 0, 0);
    GXSetTevSwapMode(1, 0, 0);
    GXSetTevSwapModeTable(2, 0, 1, 2, 3);
    outline_finish(o, r, id);
    gfx_keep_frame();                           /* (the mask is made once (o->ok) and kept: as menu_gx_tile_keep's) */
    gfx_keep_tile(0);
    outline_space_back(space, proj, &mtx);
    return 1;
}
int menu_gx_edge_image(menu_gx_edge *o, const uint32_t r[4], float x0, float y0, float x1, float y1,
                          menu_gx_image im, const float uv[4], uint32_t id, int again)
{
    const struct image *p = img(im);
    if (!p)
        return 0;
    const int st = outline_ready(o, r, id, again);
    if (st != 1)
        return st != 0;
    outline_params();
    int space;
    float proj[7];
    mtx34 mtx;
    outline_space(&space, proj, &mtx);
    gfx_keep_tile(1);                           /* (render1-a4s: a rim made once and kept: drawn in a frame left out) */
    copy_r(r, key(KEY_T0));
    GXSetNumTevStages(1);                       /* (fill_xy's, over r's render pixels whole: r_quad's reason) */
    GXSetTevOrder(0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    stage_plain(0);
    fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_RASC);
    fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_RASA);
    fn_80037B14(BM_NONE, BL_ONE, BL_ZERO, LO_CLEAR);
    rect_quad(r, 0, 0x000000FFu);
    /* M = the image's alpha where it is drawn, as grey */
    load_image(im, p, 0);
    GXSetNumTevStages(1);
    GXSetTevOrder(0, 0, 0, GX_COLOR_NULL);
    stage_plain(0);
    fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_TEXA);
    fn_800370E4(0, CA_ZERO, CA_ZERO, CA_ZERO, CA_KONST);
    fn_80037B14(BM_NONE, BL_ONE, BL_ZERO, LO_CLEAR);
    layout(1);
    static const float whole[4] = {0, 0, 1, 1};
    const float *t = uv ? uv : whole;
    const float px[4] = {x0, x1, x1, x0}, py[4] = {y0, y0, y1, y1}, pu[4] = {t[0], t[2], t[2], t[0]},
                pv[4] = {t[1], t[1], t[3], t[3]};
    fn_8003462C(GX_QUADS, GX_VTXFMT, 4);
    for (int v = 0; v < 4; v++) {
        put_f32(px[v]), put_f32(py[v]), put_f32(-0.5f);
        gfx_wg_put32(0xFFFFFFFFu);
        put_f32(pu[v]), put_f32(pv[v]);
    }
    outline_finish(o, r, id);
    gfx_keep_frame();                           /* (the mask is made once (o->ok) and kept: as menu_gx_tile_keep's) */
    gfx_keep_tile(0);
    outline_space_back(space, proj, &mtx);
    return 1;
}
void menu_gx_edge_lay(const menu_gx_edge *o, uint32_t rgba)
{
    if (!B.ok || !o->ok || !o->mask || menu_gx_mask_pass || !(rgba & 0xFFu))
        return;
    outline_params();
    int space;
    float proj[7];
    mtx34 mtx;
    outline_space(&space, proj, &mtx);
    const uint32_t *r = o->rect;
    copy_load(OBJ_COPY, o->mask->n, r[2], r[3], LINEAR, 0);
    GXSetTevSwapModeTable(2, 1, 1, 1, 1);
    konst(0, rgba | 0xFFu);
    const uint32_t t = (uint32_t)(255.0f * s_ol[1] + 0.5f), k = (uint32_t)(255.0f * s_ol[2] + 0.5f);
    konst(1, t), konst(2, k), konst(3, rgba & 0xFFu);
    GXSetNumTevStages(3);
    GXSetTevOrder(0, 0, 0, GX_COLOR_NULL);
    GXSetTevOrder(1, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
    GXSetTevOrder(2, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
    for (int s = 0; s < 3; s++)
        stage_plain(s);
    GXSetTevSwapMode(0, 0, 2);
    GXSetTevKColorSel(0, KCSEL_K0);
    fn_800370A0(0, CC_ZERO, CC_ZERO, CC_ZERO, CC_KONST);
    fn_800370A0(1, CC_ZERO, CC_ZERO, CC_ZERO, CC_CPREV);
    fn_800370A0(2, CC_ZERO, CC_ZERO, CC_ZERO, CC_CPREV);
    GXSetTevKAlphaSel(0, KASEL_K1_A);                         /* blur(M) - t, x 4 */
    fn_800370E4(0, CA_KONST, CA_ZERO, CA_ZERO, CA_TEXA);
    fn_80037190(0, TEV_SUB, TB_ZERO, CS_4, 1, TEVPREV);
    GXSetTevKAlphaSel(1, KASEL_K2_A);                         /* x 4 k */
    fn_800370E4(1, CA_ZERO, CA_APREV, CA_KONST, CA_ZERO);
    fn_80037190(1, TEV_ADD, TB_ZERO, CS_4, 1, TEVPREV);
    GXSetTevKAlphaSel(2, KASEL_K3_A);                         /* x the caller's alpha */
    fn_800370E4(2, CA_ZERO, CA_APREV, CA_KONST, CA_ZERO);
    fn_80037B14(BM_BLEND, BL_SRCALPHA, BL_INVSRCALPHA, LO_CLEAR);
    r_quad(r, 1, 0, 0xFFFFFFFFu);
    GXSetTevSwapMode(0, 0, 0);
    GXSetTevSwapModeTable(2, 0, 1, 2, 3);
    outline_space_back(space, proj, &mtx);
}
void menu_gx_edge_free(menu_gx_edge *o)
{
    menu_gx_key_free(o->mask);
    memset(o, 0, sizeof *o);
}

void menu_gx_tile_end(void)
{
    if (!s_tile)
        return;
    s_tile = 0;
    gfx_keep_tile(0);
    apply_view();
}

/* ---- hit regions ---- */
enum { HITS = 512 };
typedef struct {
    int id;
    float q[4][2];                 /* EFB pixels */
    u32 clip[4];
    float look[4][2], round;       /* the shape the item shows (menu_gx_hit_look; EFB pixels), its corners' radius */
    int has_look;
} hit_t;
static hit_t s_hits[2][HITS];
static int s_hit_n[2], s_hit_cur;
static hit_t *s_hit_last;          /* the region named last in this frame (NULL: the last naming was refused) */

static void hit_frame(void)
{
    s_hit_cur ^= 1;
    s_hit_n[s_hit_cur] = 0;
    s_hit_last = NULL;
}

void menu_gx_hit_quad(int id, const float p[4][3])
{
    s_hit_last = NULL;
    if (menu_gx_mask_pass || id == 0 || s_hit_n[s_hit_cur] >= HITS)
        return;
    hit_t *h = &s_hits[s_hit_cur][s_hit_n[s_hit_cur]];
    h->has_look = 0, h->round = -1;
    for (int i = 0; i < 4; i++)
        if (!menu_gx_to_screen(p[i], h->q[i]))
            return;
    u32 l = 0, t = 0, r = s_w, b = s_h;
    if (s_tile)
        l = s_tl[0], t = s_tl[1], r = l + s_tl[2], b = t + s_tl[3];
    if (s_clips > 0) {
        const u32 *c = s_clip[s_clips - 1];
        l = c[0] > l ? c[0] : l, t = c[1] > t ? c[1] : t, r = c[2] < r ? c[2] : r, b = c[3] < b ? c[3] : b;
    }
    h->clip[0] = l, h->clip[1] = t, h->clip[2] = r, h->clip[3] = b;
    h->id = id;
    s_hit_n[s_hit_cur]++;
    s_hit_last = h;
}

void menu_gx_hit_look(int id, const float p[4][2], float round)
{
    hit_t *h = s_hit_last;
    if (!h || h->id != id || menu_gx_mask_pass)
        return;
    const float z = depth();
    for (int i = 0; i < 4; i++) {
        const float c[3] = {p[i][0], p[i][1], z};
        if (!menu_gx_to_screen(c, h->look[i]))
            return;
    }
    h->has_look = 1, h->round = round;
}

void menu_gx_hit_rect(int id, float x0, float y0, float x1, float y1)
{
    const float z = depth();
    const float p[4][3] = {{x0, y0, z}, {x1, y0, z}, {x1, y1, z}, {x0, y1, z}};
    menu_gx_hit_quad(id, p);
}

/* the unit square onto the quad (Heckbert's projective mapping), inverted: the point's u v */
static int quad_uv(const float q[4][2], float x, float y, float *u, float *v)
{
    const double x0 = q[0][0], y0 = q[0][1], x1 = q[1][0], y1 = q[1][1], x2 = q[2][0], y2 = q[2][1], x3 = q[3][0], y3 = q[3][1];
    const double sx = x0 - x1 + x2 - x3, sy = y0 - y1 + y2 - y3;
    double a, b, c, d, e, f, g, h;
    if (fabs(sx) < 1e-9 && fabs(sy) < 1e-9) {
        a = x1 - x0, b = x3 - x0, c = x0, d = y1 - y0, e = y3 - y0, f = y0, g = 0, h = 0;
    } else {
        const double dx1 = x1 - x2, dx2 = x3 - x2, dy1 = y1 - y2, dy2 = y3 - y2, det = dx1 * dy2 - dx2 * dy1;
        if (fabs(det) < 1e-12)
            return 0;
        g = (sx * dy2 - dx2 * sy) / det, h = (dx1 * sy - sx * dy1) / det;
        a = x1 - x0 + g * x1, b = x3 - x0 + h * x3, c = x0, d = y1 - y0 + g * y1, e = y3 - y0 + h * y3, f = y0;
    }
    /* the inverse of [[a b c] [d e f] [g h 1]] by its adjugate */
    const double A = e - f * h, Bq = c * h - b, C = b * f - c * e;
    const double D = f * g - d, E = a - c * g, F = c * d - a * f;
    const double G = d * h - e * g, Hq = b * g - a * h, K = a * e - b * d;
    const double w = G * x + Hq * y + K;
    if (fabs(w) < 1e-12)
        return 0;
    const double uu = (A * x + Bq * y + C) / w, vv = (D * x + E * y + F) / w;
    if (uu < 0 || uu > 1 || vv < 0 || vv > 1)
        return 0;
    *u = (float)uu, *v = (float)vv;
    return 1;
}

/* the topmost of the last frame's regions under an EFB point, and the point's place inside it */
static const hit_t *hit_find(float x, float y, float *u, float *v)
{
    const int last = s_hit_cur ^ 1;
    for (int i = s_hit_n[last] - 1; i >= 0; i--) {
        const hit_t *h = &s_hits[last][i];
        if (x < (float)h->clip[0] || y < (float)h->clip[1] || x >= (float)h->clip[2] || y >= (float)h->clip[3])
            continue;
        if (quad_uv(h->q, x, y, u, v))
            return h;
    }
    return NULL;
}

int menu_gx_hit(float x, float y, float *u, float *v)
{
    float uu, vv;
    const hit_t *h = hit_find(x, y, &uu, &vv);
    if (!h)
        return 0;
    if (u)
        *u = uu;
    if (v)
        *v = vv;
    return h->id;
}

int menu_gx_screen_box(float x0, float y0, float x1, float y1, float box[4])
{
    const float z = depth();
    const float p[4][3] = {{x0, y0, z}, {x1, y0, z}, {x1, y1, z}, {x0, y1, z}};
    float q[4][2];
    for (int i = 0; i < 4; i++)
        if (!menu_gx_to_screen(p[i], q[i]))
            return 0;
    float l = 0, t = 0, r = (float)s_w, b = (float)s_h;
    if (s_tile)
        l = (float)s_tl[0], t = (float)s_tl[1], r = l + (float)s_tl[2], b = t + (float)s_tl[3];
    if (s_clips > 0) {
        const u32 *c = s_clip[s_clips - 1];
        l = fmaxf(l, (float)c[0]), t = fmaxf(t, (float)c[1]), r = fminf(r, (float)c[2]), b = fminf(b, (float)c[3]);
    }
    float bx0 = q[0][0], by0 = q[0][1], bx1 = bx0, by1 = by0;
    for (int k = 1; k < 4; k++)
        bx0 = fminf(bx0, q[k][0]), bx1 = fmaxf(bx1, q[k][0]), by0 = fminf(by0, q[k][1]), by1 = fmaxf(by1, q[k][1]);
    box[0] = fmaxf(bx0, l), box[1] = fmaxf(by0, t), box[2] = fminf(bx1, r), box[3] = fminf(by1, b);
    return box[2] > box[0] && box[3] > box[1];
}

int menu_gx_hits_drawn(void) { return s_hit_n[s_hit_cur]; }
int menu_gx_hit_drawn(int i, int *id, float box[4])
{
    if (i < 0 || i >= s_hit_n[s_hit_cur])
        return 0;
    const hit_t *h = &s_hits[s_hit_cur][i];
    float x0 = h->q[0][0], y0 = h->q[0][1], x1 = x0, y1 = y0;
    for (int k = 1; k < 4; k++) {
        x0 = h->q[k][0] < x0 ? h->q[k][0] : x0, x1 = h->q[k][0] > x1 ? h->q[k][0] : x1;
        y0 = h->q[k][1] < y0 ? h->q[k][1] : y0, y1 = h->q[k][1] > y1 ? h->q[k][1] : y1;
    }
    box[0] = x0 > (float)h->clip[0] ? x0 : (float)h->clip[0], box[1] = y0 > (float)h->clip[1] ? y0 : (float)h->clip[1];
    box[2] = x1 < (float)h->clip[2] ? x1 : (float)h->clip[2], box[3] = y1 < (float)h->clip[3] ? y1 : (float)h->clip[3];
    *id = h->id;
    return 1;
}

int menu_gx_hit_shape(float x, float y, float q[4][2], float *round, float clip[4])
{
    float uu, vv;
    const hit_t *h = hit_find(x, y, &uu, &vv);
    if (!h)
        return 0;
    memcpy(q, h->has_look ? h->look : h->q, sizeof h->q);
    *round = h->has_look ? h->round : -1;
    for (int k = 0; k < 4; k++)
        clip[k] = (float)h->clip[k];
    return h->id;
}

/* ---- triangle lists (Dear ImGui's, flattened: menu_gx_imgui.h) ---- */
void menu_gx_ui(const menu_gx_ui_list *l)
{
    if (!l || l->display_w <= 0 || l->display_h <= 0 || menu_gx_mask_pass)
        return;
    const int space = s_space;
    float keep_proj[7];
    const mtx34 keep_mtx = s_mtx;
    const int keep_frame = s_frame;
    memcpy(keep_proj, s_proj, sizeof keep_proj);
    ortho();
    const int whole = l->dest[2] <= l->dest[0] || l->dest[3] <= l->dest[1];
    const float ox = whole ? 0 : l->dest[0], oy = whole ? 0 : l->dest[1];
    const float sx = (whole ? (float)s_w : l->dest[2] - l->dest[0]) / (float)l->display_w;
    const float sy = (whole ? (float)s_h : l->dest[3] - l->dest[1]) / (float)l->display_h;
    /* each command's scissor inside the page's (the tile's, the clip stack's) */
    u32 L = 0, T = 0, R = s_w, Bm = s_h;
    if (s_tile)
        L = s_tl[0], T = s_tl[1], R = L + s_tl[2], Bm = T + s_tl[3];
    if (s_clips > 0) {
        const u32 *c = s_clip[s_clips - 1];
        L = c[0] > L ? c[0] : L, T = c[1] > T ? c[1] : T, R = c[2] < R ? c[2] : R, Bm = c[3] < Bm ? c[3] : Bm;
    }
    if (s_tile)
        fn_80038EEC(0, 0, (float)s_w, (float)s_h, 0, 1);   /* the list is in EFB pixels */
    int bound = -1;
    u32 bound_flags = 0;
    for (int c = 0; c < l->cmd_count; c++) {
        const menu_gx_ui_cmd *k = &l->cmd[c];
        float x0 = k->clip[0] * sx + ox, y0 = k->clip[1] * sy + oy, x1 = k->clip[2] * sx + ox, y1 = k->clip[3] * sy + oy;
        x0 = x0 < (float)L ? (float)L : x0, y0 = y0 < (float)T ? (float)T : y0;
        x1 = x1 > (float)R ? (float)R : x1, y1 = y1 > (float)Bm ? (float)Bm : y1;
        if (x1 <= x0 || y1 <= y0 || k->count < 3)
            continue;
        if (k->image != bound || k->flags != bound_flags) {
            use_image(k->image, (k->flags & MENU_GX_UI_NEAREST) != 0);
            layout(1);                                      /* the list's vertices always carry u v */
            bound = k->image, bound_flags = k->flags;
        }
        const u32 l0 = (u32)x0, t0 = (u32)y0;
        GXSetScissor(l0, t0, (u32)ceilf(x1) - l0, (u32)ceilf(y1) - t0);
        ui_tris(l->vtx, l->idx, k->first, k->count, sx, sy, ox, oy);
    }
    apply_view();
    if (space == 3) {
        projection(keep_proj);
        menu_gx_load_in(keep_frame, &keep_mtx);
    }
    s_space = space;
    s_ui_stages = -1;
}
