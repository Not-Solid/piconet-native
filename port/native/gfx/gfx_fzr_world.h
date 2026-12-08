/* (world-s2) THE HELD COURSE's wire: the records the game thread writes into the run (gfx_fzr_world.c) and the render worker
 * reads (Aurora lib/fzr/world.hpp mirrors these structs: the bytes in the host's own order, read back on the same machine).
 * Every record is the run's large form: kind, 0, u16 0, u32 size, then the body below.
 *   11 HELD   a held view (sub 1), a point of the sorted pass (sub 2), the sorted pass's end (sub 3)
 *   12 PIECE  a piece of world, told once: its placements, scene objects' level-of-detail tables, models, meshes, region data
 *   13 DROP   a piece let go (u32 id)
 *   14 FRAME  what changed in a piece since it was told: placements (flags, pose, fade, scroll) and mesh headers' colours
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef GFX_FZR_WORLD_H
#define GFX_FZR_WORLD_H
#include <stdint.h>

enum { WR_HELD = 11, WR_PIECE = 12, WR_DROP = 13, WR_FRAME = 14 };
enum { WH_VIEW = 1, WH_SORT = 2, WH_END = 3, WH_MORE = 4, WH_POSE = 5, WH_POSE_END = 6 };
/* (world-s4) A MACHINE's POSE kept for other views: the rows between WH_POSE and WH_POSE_END are machine `seat`'s at level of detail
 * `lod`, in the game's view's space; the renderer keeps them for the frame (by layer, seat, detail) and draws them in each other view
 * that names them (WHeldMore's list) through that view's camera. flags bit 0: drawn in the game's view too (else kept only) */
enum { WP_MAIN = 1u };
typedef struct { uint32_t sub, seat, lod, flags; } WHeldPose;
/* (world-s3) THE REGION's inputs of a view: the renderer works its mask out from the piece's data (world.cpp region_mask): WRM_ALL
 * the game's word with no followed machine (0x80000000); WRM_AT the trigger volumes holding `pos` (fn_1_1FC98) and Big Blue's water
 * by the eye's height, with the groups `group` and the track node `index`'s group (-1 none). The game's own view: what fn_1_9C724
 * used, read where it uses it (its place, its group and stored totals: gfx_world_region_seen). A view with no track node of its
 * own: group 0x7FFFFFFF (every group: covering; the place alone does not tell the game's node) */
enum { WRM_ALL = 0, WRM_AT = 1 };
typedef struct { int32_t index; float pos[3]; uint32_t mode, group; } WRegion;
enum { W_MAGIC = 0x31435057u /* 'WPC1' */, W_NONE = 0xFFFFFFFFu, W_SOME = 0xFFFFFFFEu /* an entry's resource that is no model */ };

typedef struct {
    uint32_t magic, id, owner, look;   /* look: the piece's look setting (0 the course's own; reserved: venue / cyberspace) */
    uint32_t nPlace, nTable, nEntry, nModel, nMesh, nVol, nNode;
    float lod54, lod70, lod80, lodAC, lodB0, data4;   /* fn_1_79C88 / 79E54 / 7A240's constants (rodata 3278, data 4) */
    float far, volScale, scrollF, v38Track;           /* rodata 4260[0], rodata 708, 41F0+0x5C, 41F0+0x60 */
    uint32_t fadeBase[2];                             /* rodata 41F0+0x40, an f64 */
    uint32_t colDefault;                              /* rodata 41F0+0x4C: the colour of a placement without 0x1000000 */
    uint32_t fx[4];                                   /* the tables fx_27C0, 27E0, 2800, 2830 (table indices) */
    uint32_t mineModel;                               /* the mine's model (model index, W_NONE) */
} WPieceHead;
typedef struct {
    uint32_t loop, rec, flags, groups, table, posed;  /* loop: its index in the course loop; rec: its record's guest address */
    float world[12], maxScale, fade, scroll[8];       /* world: 3x4 rows (fn_1_9BBE4's T Rz Ry Rx S, or R+0x3C) */
    uint32_t smask;                                   /* bit i: scroll i given (R+0x34's pointer i), 0x10: flags & 0x1E000 */
} WPlace;
typedef struct { uint32_t flags, count, first; } WTable;
typedef struct { uint32_t id, model; float time; } WEntry;
typedef struct {
    uint32_t guest, attrs;
    float centre[3], radius;
    uint32_t countA, countB, firstMesh, nMesh;
    uint32_t w[3];                                    /* the first mesh's words +0xC, +0, +0x40 (a row's model words) */
} WModel;
typedef struct { uint32_t keyLo, keyHi; uint8_t hdr[16]; } WMesh;
typedef struct { float m[12]; float half[3]; uint32_t flags; } WVol;   /* m: mtxA as fn_1_1FC98 makes it (the game's calls) */
/* the nodes' group bits follow the volumes: nNode u32 */

typedef struct { uint32_t id, nPlace, nMesh; } WFrameHead;   /* then nPlace x {u32 ix; WPlace}, nMesh x {u32 ix; u8 hdr[16]} */

typedef struct {
    uint32_t sub, id, viewVer, nTpl;
    uint32_t mask, lap, rev, views, v0, bob;
    float clock;
    uint32_t underwater, off, lights[3], colour;
    uint32_t inBase, inCount, fullBase;
    float v38, clamp, K;
    float mtxB[12], planes[12], tan;
    uint32_t mark, rowFlags, venue, course;
    float machine[3];
    uint32_t hasMachine, nSlot, nS, nHook;
    WRegion region;                   /* (world-s3) the inputs of this view's region mask (the game's word is `mask`) */
} WHeldView;   /* then nTpl x {ver, hook, dst, z}, nSlot x {ix, slot}, nS x {ix, S}, nHook x {tpl, keyLo, keyHi, model0, flags} */
typedef struct { uint32_t sub, bucket, node; } WHeldSort;
/* (world-s3) ANOTHER VIEW of the held course in this frame (sub 4), after the view it is taken from (the layer's last WH_VIEW of
 * piece `id`): its camera is that view's times `move` (a world -> world 3x4: the view sees `move` x the world), its region from its
 * own inputs, its picture a RECTANGLE of the frame (flags bit 0: logical EFB units x, y, w, h; cleared first, drawn whole there: the
 * opaque, then the queued meshes far to near) with the same lens. `lod`: the level of detail's projection factor times it (a picture
 * 1 / lod as tall as the frame picks the detail its pixels show). `view` names it from 1; 0 is the game's.
 * (world-s4) then nMach x u32: the machines this view sees, each `seat | lod << 8` (the poses kept: WHeldPose) */
enum { WM_RECT = 1u };
typedef struct {
    uint32_t sub, id, view, flags;
    float move[12];
    WRegion region;
    float rect[4], lod;
    uint32_t nMach, pad[2];
} WHeldMore;
_Static_assert(sizeof(WPieceHead) == 29 * 4 && sizeof(WPlace) == 29 * 4 && sizeof(WHeldView) == 65 * 4 && sizeof(WHeldMore) == 30 * 4 &&
               sizeof(WHeldPose) == 4 * 4, "the wire (Aurora lib/fzr/world.hpp)");
#endif
