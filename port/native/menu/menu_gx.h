/* menu_gx.h: the menu's draw layer for the pages and overlays (menu_gx.c; README.md "The draw layer"). Everything is
 * drawn with the decomp's own GX library into the game's picture, between menu_gx_begin and menu_gx_end (menu.c's
 * overlay) or, for the scene calls, on their own. Plain C types only, so a C++ unit (Dear ImGui's, the overlays') can
 * include it.
 *
 * Spaces: a page draws in 3D (menu_gx_load_projection + menu_gx_load_mtx, the menu's camera) or in 2D (menu_gx_2d:
 * the EFB's pixels, x right, y down). Vertex arrays and the helpers below take points in whichever space is loaded.
 * Clipping, tiles and hit regions are in EFB pixels.
 *
 * On Windows the program's C functions take SysV's convention (tools/winabi.py); a plain Windows C++ unit outside
 * that rewrite calls these through MENU_GX_API's attribute (as app_core.cpp, 051ce414).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_GX_H
#define MENU_GX_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#if defined(_WIN32) && defined(__cplusplus)
#define MENU_GX_API __attribute__((sysv_abi))
#else
#define MENU_GX_API
#endif

/* ---- images: textures the drawing calls sample ----
 * A handle (> 0; 0 none). Host images live in program memory (menu_pres.h host_take) in GX's own tiled formats; Aurora
 * reads them by host address, again after every write (a new version: gfx_host_texture). A game image samples the
 * game's own texture data in place (its own model textures are drawn by its own model draw: a tile, below). A host
 * image's texels are a block of its own, given back when the image is freed (host_give: free once the frames drawn
 * from it are done). */
typedef int menu_gx_image;
enum {
    MENU_GX_RGBA8 = 1,   /* host: written as straight R G B A bytes; GX RGBA8 (4 x 4 tiles, AR then GB) */
    MENU_GX_RGB5A3,      /* host: written as R G B A bytes, kept as GX RGB5A3 (the game's emblems: 64 x 64) */
    MENU_GX_ALPHA8,      /* host: written as one byte a texel, kept as GX I8 and drawn as white with that alpha
                          * (a font atlas: Dear ImGui's, the tuning panel's) */
    MENU_GX_TILED,       /* menu_gx_image_copy's: our copy of texels already in a GX format's tiles (the game's data
                          * read and kept in our own memory: the title's art, the lobby's course pictures) */
};
enum {
    MENU_GX_NEAREST = 1, /* sampled nearest (a canvas's pixels); linear otherwise */
    MENU_GX_REPEAT = 2,  /* wraps (a pattern); clamped otherwise */
};
MENU_GX_API menu_gx_image menu_gx_image_new(int w, int h, int format, unsigned flags);
/* texels x..x+w, y..y+h from `pixels` (rows `stride` bytes apart, in the format's host layout above) */
MENU_GX_API int menu_gx_image_write(menu_gx_image im, int x, int y, int w, int h, const void *pixels, int stride);
/* the game's: a texture of one of its texture sets (fn_80071484's result, e.g. the race's carcmntex.tpl at
 * main.rel .bss 0x6D82C; the headers fn_800718BC reads), sampled where the game loaded it */
MENU_GX_API menu_gx_image menu_gx_image_tpl(uint32_t set, int index, unsigned flags);
/* texture data already in guest memory in a GX format (GX_TF_*: I4 0, I8 1, IA4 2, IA8 3, RGB565 4, RGB5A3 5,
 * RGBA8 6, CMPR 14; no colour-indexed formats) */
MENU_GX_API menu_gx_image menu_gx_image_guest(uint32_t data, int w, int h, int gx_format, unsigned flags);
MENU_GX_API int menu_gx_image_size(menu_gx_image im, int *w, int *h);
MENU_GX_API void menu_gx_image_free(menu_gx_image im);

/* our own image holding a copy of `tiles` (`bytes` of them, w x h in GX format gx_format, tiled as GX keeps it: I4 0,
 * I8 1, IA4 2, IA8 3, RGB565 4, RGB5A3 5, RGBA8 6, CMPR 14), drawn as menu_gx_image_guest's are; 0 when the tiles are
 * short or there is no room. Freed as the others (its block comes back for the next) */
MENU_GX_API menu_gx_image menu_gx_image_copy(const void *tiles, uint32_t bytes, int w, int h, int gx_format, unsigned flags);
/* the tiled bytes of a host image (program memory, and their size) for a writer of its own: it calls
 * menu_gx_image_written after */
MENU_GX_API void *menu_gx_image_bytes(menu_gx_image im, uint32_t *bytes);
MENU_GX_API void menu_gx_image_written(menu_gx_image im);

/* ---- the image service: one pool of slots, each image counted to an owner (README.md "The image service") ----
 * An image counts to the owner set when it is made (menu_gx_image_owner: set around the making, the one before put
 * back; OTHER otherwise). An owner may have a budget of slots: at it, its next image comes only after it gives one back
 * through its evict (which frees its least recently drawn image and returns 1, or returns 0), else that image fails. A
 * full pool asks the caches (the owners with an evict), the one holding the most first. Failures are counted; an owner
 * that remembers one tries again only once a slot has been given back since (menu_gx_image_frees changed). */
enum {
    MENU_GX_OWN_OTHER,   /* the pages' own few (canvases, Dear ImGui's atlas, the test page) */
    MENU_GX_OWN_ART,     /* menu_art.c's pictures (button glyphs, pads, keys): a cache */
    MENU_GX_OWN_THUMBS,  /* the machine picker's stills (customs and parts, menu_mpick.c) */
    MENU_GX_OWN_EMBLEMS, /* emblems: the shelves (a cache), the slots', the lobby's */
    MENU_GX_OWN_IMPORTS, /* the emblem import's file thumbnails */
    MENU_GX_OWN_VENUES,  /* the lobby's course pictures (menu_titleart.c) */
    MENU_GX_OWN_TITLE,   /* the title's art */
    MENU_GX_OWN_MODS,    /* the Mods page's pictures (menu_create.c) */
    MENU_GX_OWNERS
};
MENU_GX_API int menu_gx_image_owner(int owner);
MENU_GX_API void menu_gx_image_budget(int owner, int slots, int (*evict)(void));
MENU_GX_API unsigned menu_gx_image_frees(void);   /* slots given back so far, + 1 (never 0) */
/* the drawing's count (menu_gx_begin's): a cache never gives back an image drawn in the drawing now (that would make it
 * again in the next, and so on: a pool too small for what is drawn fails some, remembered, instead of remaking all) */
MENU_GX_API unsigned menu_gx_drawing(void);
/* (passes-1) the menu's GX draws (GXBegin) so far: the overlay's counts by piece (menu.c, APP_OVERLAY_PARTS) */
MENU_GX_API unsigned long long menu_gx_begins(void);
typedef struct {
    int pool, in_use;
    int used[MENU_GX_OWNERS], budget[MENU_GX_OWNERS];
    unsigned made[MENU_GX_OWNERS], evicted[MENU_GX_OWNERS], failed[MENU_GX_OWNERS];   /* since the last take */
} menu_gx_image_count;
/* the counts now (take: made, evicted and failed back to 0 after; the health line takes them each frame) */
MENU_GX_API void menu_gx_image_counts(menu_gx_image_count *out, int take);
MENU_GX_API const char *menu_gx_owner_word(int owner);

/* The flat draws that follow (2D, no frame of their own) carry flat slot `slot1` - 1's mark (aurora_present.h AURORA_TAG_FLAT; 0:
 * none, the view mark again): in a picture between they are moved by that slot's correction the program tells (app/app_tags.h:
 * the name tags, each shifted as its machine's place is). Set back to 0 after */
MENU_GX_API void menu_gx_flat_slot(uint32_t slot1);

/* ---- the space ---- */
MENU_GX_API void menu_gx_2d(void);                   /* EFB pixels from here (an orthographic projection, no matrix) */
MENU_GX_API void menu_gx_3d(void);                   /* the frame's own perspective again (menu_gx_begin's); load a matrix */
/* the frame's perspective, its depth that of a scene drawn under the menu from the same camera with planes `n` `f` (in
 * the loaded space's units: the Garage's room, garage_draw's, GARAGE_NEAR/FAR over its scale): what the menu draws is
 * hidden where the scene's drawing stands in front of it (tested, never written). menu_gx_2d or menu_gx_3d ends it. */
MENU_GX_API void menu_gx_3d_scene(float n, float f);
/* (tags-2) the 2D space with every draw after it at the scene's depth `depth` (0..1, as the depth buffer holds it: 1 the near
 * plane) and hidden where the scene's drawing stands in front of it (tested, never written): the name tags. menu_gx_2d ends it */
MENU_GX_API void menu_gx_2d_at(float depth);
/* (tags-2) a piece of ours between two of the game's draws (gfx.h gfx_set_hud_piece): the game's state put aside and back as
 * menu_gx_begin/_end, its projection, viewport and scissor too, without the frame's bookkeeping (hit regions, the tree, the
 * copies' names). 0: not begun (the menu's own drawing open, or no memory): draw nothing */
MENU_GX_API int menu_gx_piece_begin(void);
MENU_GX_API void menu_gx_piece_end(void);
/* a point of the loaded space onto the EFB (pixels); 0 when it is behind the camera */
MENU_GX_API int menu_gx_to_screen(const float p[3], float out[2]);

/* ---- drawing (between menu_gx_begin and menu_gx_end; nothing in the backing's mask pass) ---- */
typedef struct menu_gx_vert {
    float x, y, z;                 /* in the loaded space */
    uint32_t rgba;                 /* r g b a from the top byte down */
    float s, t;                    /* the image's 0..1 (unused without one) */
} menu_gx_vert;
enum { MENU_GX_TRIANGLES = 0x90, MENU_GX_QUADS = 0x80, MENU_GX_STRIP = 0x98, MENU_GX_FAN = 0xA0 };
/* n vertices of GX primitive `prim`, each its vertex colour times the image's texel (image 0: the colour alone) */
MENU_GX_API void menu_gx_draw(int prim, const menu_gx_vert *v, int n, menu_gx_image im);
/* A display list of our own: a shape made once (a course card's track, menu_trackmap.c) and drawn each frame by one
 * call, the GPU side reading its vertices where they lie (program memory: gfx_host_list). menu_gx_list_put writes n vertices of `prim` as one draw command
 * (GX's bytes, the menu's vertex format: position x y z, colour; no image) at `at` and returns its bytes (at NULL: only
 * counts them); any thread. The list (commands one after another, padded with 0 to a multiple of 32 bytes, 32-aligned)
 * stays as it is in its owner's memory while any frame may draw it; menu_gx_list draws it in the loaded space, each colour times `tint`
 * (r g b a from the top byte down; 0xFFFFFFFF: as made), in the drawing (nothing in the backing's mask pass) */
MENU_GX_API uint32_t menu_gx_list_put(uint8_t *at, int prim, const menu_gx_vert *v, int n);
MENU_GX_API void menu_gx_list(const void *list, uint32_t size, uint32_t tint);
/* depth for what is drawn next: MENU_GX_DEPTH_OFF (none, as every page draws), _WRITE (each pixel drawn writes its depth,
 * passing always), _TEST (drawn where it is as near as or nearer than what is there, and written). The EFB's depth
 * under the menu is the race's: a page lays its own first (_WRITE) where it draws in depth. menu_gx_2d and menu_gx_3d
 * turn it off; nothing in the backing's mask pass */
enum { MENU_GX_DEPTH_OFF = 0, MENU_GX_DEPTH_WRITE = 1, MENU_GX_DEPTH_TEST = 2 };
MENU_GX_API void menu_gx_depth(int mode);
/* the helpers, in the loaded space at depth z = -0.5 (2D) or z = 0 (3D): */
MENU_GX_API void menu_gx_rect(float x0, float y0, float x1, float y1, uint32_t rgba);
/* the four corners' colours (top-left, top-right, bottom-right, bottom-left), mixed bilinearly over div x div cells
 * (1: one quad, Gouraud's two triangles; more for an exact mix of four different colours, e.g. a saturation-value
 * square) */
MENU_GX_API void menu_gx_rect4(float x0, float y0, float x1, float y1, const uint32_t c[4], int div);
MENU_GX_API void menu_gx_image_rect(float x0, float y0, float x1, float y1, menu_gx_image im, const float uv[4],
                                    uint32_t tint);   /* uv: s0 t0 s1 t1 (NULL: 0 0 1 1) */
/* menu_gx_image_rect with a game function run where the game's font queue runs a packet's draw callback (fn_1_4EDAC,
 * flag 0x4000000): after the image's TEV stage 0 (texture map 0, texture coordinate 0) and before the vertices, so it
 * may add stages, texture maps and coordinates of its own (the title logo's fire, fze.title.rel fn_8_0). The game's
 * GX cache is made all invalid before it, so each of its cached calls is sent, and after it */
MENU_GX_API void menu_gx_image_rect_with(float x0, float y0, float x1, float y1, menu_gx_image im, const float uv[4],
                                         uint32_t tint, void (*callback)(void));
/* a line `width` wide (2D: pixels, its sides smoothed over one more pixel; 3D: the space's units, hard sides) */
MENU_GX_API void menu_gx_line(float x0, float y0, float x1, float y1, float width, uint32_t rgba);
MENU_GX_API void menu_gx_outline(float x0, float y0, float x1, float y1, float width, uint32_t rgba);  /* inside */
/* a rectangle with round corners of radius r (2D: its edge smoothed over an EFB pixel; keys, chips, fields, pills) */
MENU_GX_API void menu_gx_rrect(float x0, float y0, float x1, float y1, float r, uint32_t rgba);
/* a convex quad with round corners of radius r (0: sharp; each corner's as its edges allow), corners in order around
 * (2D: its edge smoothed over an EFB pixel; the pointer's hover tone over a leaning plate, menu.c draw_tone) */
MENU_GX_API void menu_gx_quad_round(const float q[4][2], float r, uint32_t rgba);
/* the colour wheel's parts: a hue disc (saturation outwards, value `val`), a hue ring (full saturation and value),
 * `segments` around; alpha is the colours' (0..255) */
MENU_GX_API void menu_gx_hue_disc(float cx, float cy, float r, float val, int segments, uint32_t alpha);
MENU_GX_API void menu_gx_hue_ring(float cx, float cy, float r0, float r1, int segments, uint32_t alpha);
MENU_GX_API uint32_t menu_gx_hsv(float h, float s, float v, uint32_t alpha);   /* h in turns (0..1): RRGGBBAA */

/* ---- clipping: a scissor in EFB pixels, nested (each one inside the one before) ---- */
MENU_GX_API void menu_gx_clip_push(float x0, float y0, float x1, float y1);
MENU_GX_API void menu_gx_clip_pop(void);

/* ---- 3D inside a tile: between these the viewport and scissor are the tile's (EFB pixels), and the Garage's scene
 * (menu_gx_scene_begin/_end, i.e. garage_draw with the tile's aspect) fills and clears only the tile: a part or a
 * machine drawn small by the game's own model draw. Inside or outside menu_gx_begin/_end. ---- */
MENU_GX_API void menu_gx_tile_begin(float x0, float y0, float x1, float y1);
MENU_GX_API void menu_gx_tile_end(void);
/* inside a tile: what it shows now kept as an image (an EFB copy of its own, its alpha the EFB's; the Garage's
 * thumbnails), 0 none; `into` an image kept so before, the same size, copied over (0: a new one) */
MENU_GX_API menu_gx_image menu_gx_tile_keep(menu_gx_image into);
/* a box's tile in EFB pixels (x y w h, as menu_gx_tile_begin makes it) and its bytes as RGBA8 (0: too small); such a
 * rectangle of the picture now copied to key `k` (a copy's name: menu_gx_key_new of those bytes; freed by
 * menu_gx_key_free, Aurora's copy let go with it), and n drawings kept that way
 * twice, over black and over white, laid back over what is under them now as they would have blended there
 * (CHOOSE's machines at rest: garage_grid_capture) */
/* inside a tile: rectangle r (EFB pixels, around the tile) put aside and filled with rgba, the game's state handed back
 * for a drawing of its own in the tile (as menu_gx_scene_begin's tile, every pixel the copy clears covered), and r's
 * picture laid back */
MENU_GX_API void menu_gx_rect_aside(const uint32_t r[4], uint32_t rgba);
MENU_GX_API void menu_gx_rect_back(const uint32_t r[4]);
/* a box's rectangle grown (by a few pixels at most) to one whose EFB copy is 1:1 at Aurora's render scale
 * (gfx_render_size): copied and laid back pixel for pixel; as menu_gx_rect_of when the scale is not known. The room a key
 * for its copy takes: an RGBA8 texture of that size in whole 4x4 tiles (what Aurora reads from a key not yet copied to).
 * menu_gx_render_key: the render scale's key (kept copies are of one scale) */
MENU_GX_API uint32_t menu_gx_rect_exact(float x0, float y0, float x1, float y1, uint32_t out[4]);
MENU_GX_API uint32_t menu_gx_render_key(void);
MENU_GX_API uint32_t menu_gx_rect_of(float x0, float y0, float x1, float y1, uint32_t out[4]);
typedef struct menu_gx_key_s *menu_gx_key;
MENU_GX_API menu_gx_key menu_gx_key_new(uint32_t bytes);
MENU_GX_API void menu_gx_key_free(menu_gx_key k);
MENU_GX_API void menu_gx_keep_rect(const uint32_t r[4], menu_gx_key k);
MENU_GX_API void menu_gx_lay_kept(int n, const uint32_t (*r)[4], const menu_gx_key *black, const menu_gx_key *white);
/* an outline round a drawing's own shape (the machine pickers' focus and choice, GARAGE.md "The outline"): a mask made
 * in rectangle r (menu_gx_rect_exact's, room round the drawing for the ring) from the drawing's cover, kept while `id`
 * and r stay (`again` 1: made anew, a drawing that moves); laid as a flat ring of colour rgb (alpha: rgba's low byte)
 * before the drawing itself, which covers its inside. From a kept pair (over black, over white: garage_grid_capture)
 * or from an image's alpha where it is drawn (x0 y0 x1 y1, EFB pixels, its uv). 1 when the mask is there */
typedef struct menu_gx_edge {
    menu_gx_key mask;
    uint32_t cap, id, rect[4];
    int ok;
} menu_gx_edge;
MENU_GX_API int menu_gx_edge_kept(menu_gx_edge *o, const uint32_t r[4], menu_gx_key black, menu_gx_key white,
                                     uint32_t id, int again);
MENU_GX_API int menu_gx_edge_image(menu_gx_edge *o, const uint32_t r[4], float x0, float y0, float x1, float y1,
                                      menu_gx_image im, const float uv[4], uint32_t id, int again);
MENU_GX_API void menu_gx_edge_lay(const menu_gx_edge *o, uint32_t rgba);
MENU_GX_API void menu_gx_edge_free(menu_gx_edge *o);

/* ---- hit regions: a page names what it drew where (in the loaded space, through the scissor), and asks next frame
 * which one is under a point (EFB pixels, e.g. the pointer's). The last region named on top wins; u v are the point's
 * place inside it (0..1 from its first corner along its edges; exact under perspective, a plane's homography). ---- */
MENU_GX_API void menu_gx_hit_rect(int id, float x0, float y0, float x1, float y1);
MENU_GX_API void menu_gx_hit_quad(int id, const float p[4][3]);   /* corners in order around */
MENU_GX_API int menu_gx_hit(float x, float y, float *u, float *v);  /* the id, 0 none (last frame's regions) */
/* The look of region `id`, named just before (its hit_rect or hit_quad, in the same space): the shape the item itself
 * shows, which the pointer's hover tone takes (menu.c draw_tone), when it is not the region's own: a leaning plate
 * under an upright region, a chip smaller than its region's padding for the click. Corners in order around, in the
 * loaded space at the helpers' depth (as menu_gx_hit_rect's); round the corners' radius in EFB pixels (0 sharp).
 * Nothing when the region named last is not `id` (it was not named: the mask pass, off the screen, a page's own
 * condition). */
MENU_GX_API void menu_gx_hit_look(int id, const float p[4][2], float round);
/* as menu_gx_hit: the id, and the region's shape for its tone: its look (menu_gx_hit_look) or else its own quad,
 * EFB pixels, corners in order around; *round its look's radius (-1: none given, the quad is the region's own); clip
 * the region's scissor (x0 y0 x1 y1, EFB pixels) */
MENU_GX_API int menu_gx_hit_shape(float x, float y, float q[4][2], float *round, float clip[4]);
/* The regions named in the drawing now or just made (since menu_gx_begin: the tree's reader, menu/menu_tree.c): their
 * count, and region i's id and its box on the screen (x0 y0 x1 y1, EFB pixels: its quad's bounds inside its scissor).
 * Read only; nothing of the drawing's or the pointer's changes */
MENU_GX_API int menu_gx_hits_drawn(void);
/* a box in the space loaded now (as menu_gx_hit_rect's) on the screen through the scissor: x0 y0 x1 y1, EFB pixels;
 * 0 when nothing of it shows (the driver's tree: menu_tree.h mt_rect) */
MENU_GX_API int menu_gx_screen_box(float x0, float y0, float x1, float y1, float box[4]);
MENU_GX_API int menu_gx_hit_drawn(int i, int *id, float box[4]);

/* ---- triangle lists in a display's pixels (Dear ImGui's draw data, flattened: menu_gx_imgui.h) ---- */
typedef struct menu_gx_ui_vtx {
    float x, y, u, v;              /* the display's pixels; the image's 0..1 */
    uint32_t rgba;                 /* r g b a from the top byte down */
} menu_gx_ui_vtx;
enum { MENU_GX_UI_NEAREST = 1 };   /* a command's image sampled nearest (overlay.cpp's point-sampler callback) */
typedef struct menu_gx_ui_cmd {
    float clip[4];                 /* left, top, right, bottom, the display's pixels */
    uint32_t first, count;         /* into the index list, a multiple of 3 */
    menu_gx_image image;           /* 0: the vertex colour alone */
    uint32_t flags;
} menu_gx_ui_cmd;
typedef struct menu_gx_ui_list {
    int display_w, display_h;      /* the display the list was laid out in */
    float dest[4];                 /* where it lands, EFB pixels (left top right bottom); all 0: the whole EFB */
    const menu_gx_ui_vtx *vtx;
    const uint32_t *idx;
    const menu_gx_ui_cmd *cmd;
    int vtx_count, idx_count, cmd_count;
} menu_gx_ui_list;
MENU_GX_API void menu_gx_ui(const menu_gx_ui_list *l);

/* ---- the test page (menu_gx_test.c): every primitive, MENU_GX_TEST=1; drawn by menu.c's overlay ---- */
void menu_gx_test_draw(void);

#ifdef __cplusplus
}
#endif
#endif
