/* menu_2d.h: the menu's flat drawing in the picture's 1080ths (x right, y down; the width 1080 x the picture's shape),
 * fixed to the view: the Garage's stations' helpers (menu_garage_ui.c, where they are defined) for the other 2D pages
 * (menu_options.c). Between menu_gx_begin and menu_gx_end, in both of the menu's passes (the words' backing mask, then
 * the picture): words draw in both, shapes in the picture's only.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_2D_H
#define MENU_2D_H
#include <stdint.h>

/* the frame: menu_gx_2d, the picture's shape and its pixels across on the screen (the words' edges); the width in 1080ths */
float m2_frame(float aspect, uint32_t picture_width);
float m2_width(void);                      /* the last m2_frame's width in 1080ths */
/* what follows folds toward x0 by f (1 open, 0 shut) at alpha a (0..1) */
void m2_group(float x0, float f, float a);
float m2_tw(int face, const char *s, float size);                                 /* a text's width */
/* a text, its caps' middle on y; align 0 left, 1 right, 2 centre; MENU_DISPLAY leans */
void m2_tx(float x, float y, int face, const char *s, float size, int align, uint32_t rgba);
void m2_poly(const float (*p)[2], int n, uint32_t rgba);                         /* convex, a soft rim */
void m2_plate(float x, float y, float w, float h, uint32_t rgba);                 /* D's leaning plate: x its left at mid-height, y its middle */
void m2_disc(float cx, float cy, float r, uint32_t rgba);
void m2_rrect(float x0, float y0, float x1, float y1, float r, uint32_t rgba);    /* round corners */
void m2_ring(float x0, float y0, float x1, float y1, float r, float w, uint32_t rgba);   /* a round-cornered outline, w inside */
void m2_line(float x0, float y0, float x1, float y1, float w, uint32_t rgba);
/* an n x n checkerboard (n 1..8) over the box, square (i, j) `odd` where i + j is odd, else `even` (alpha 0: left
 * clear): two quads, however many squares (a picture's clear texels shown over it) */
void m2_checker(float x0, float y0, float x1, float y1, int n, uint32_t odd, uint32_t even);
void m2_hit(int id, float x0, float y0, float x1, float y1);                      /* a hit region (menu_gx_hit) */
/* the driver's tree: the last node's rect (menu_tree.h mt_rect) as this frame's box, folded with the group; off: nothing */
void m2_tree_rect(float x0, float y0, float x1, float y1);
/* the look of region id, named just before: the shape the item shows, which the pointer's hover tone takes when it
 * is not the region's own box (menu_gx_hit_look): D's leaning plate (m2_plate's x y w h), a round-cornered box */
void m2_hit_look_plate(int id, float x, float y, float w, float h);
void m2_hit_look_rrect(int id, float x0, float y0, float x1, float y1, float r);
float m2_x_efb(float x);                                                          /* 1080ths to EFB pixels (folded) */
float m2_y_efb(float y);

#endif
