/* menu_gx_imgui.h: Dear ImGui's draw data into the game's picture, through menu_gx.c (menu_gx_ui). For any ImGui unit
 * of the program: the tuning panel's, the test page's (menu_gx_imgui.cpp) and the overlays' to come (the adapter's
 * emulator-free draw files: observer_hud*, minimap_draw, panel_figure, the bar's and lanes' layout).
 *
 * - Textures: an ImTextureID is a menu_gx image handle (menu_gx_image_new + _write: a font atlas as MENU_GX_ALPHA8,
 *   a picture as MENU_GX_RGBA8; the game's own through menu_gx_image_tpl/_texobj). 0 draws the vertex colour alone.
 * - Clip rectangles become scissors (inside the page's own clip and tile).
 * - Sampling: menu_gx_imgui_nearest(list, true/false) between draws, where overlay.cpp's callbacks switch the
 *   emulator's sampler to point and back.
 * - A list is laid out in a display's pixels and lands on a rectangle of the EFB (menu_gx_ui_list.dest).
 * The C part (the test page's call) is plain data; the C++ part needs imgui.h first.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_GX_IMGUI_H
#define MENU_GX_IMGUI_H
#include "menu_gx.h"
#include "sim_os.h"   /* SIM_HOSTCALL */
#ifdef __cplusplus
extern "C" {
#endif

/* the test page's ImGui part (menu_gx_imgui.cpp), one struct pointer a call (the same registers in every convention) */
enum { MENU_GX_IMGUI_LABELS = 16 };
typedef struct menu_gx_imgui_call {
    int efb_w, efb_h;              /* in: the display is the EFB, pixel for pixel */
    int frame;                     /* in: the test page's frame count (its motion) */
    const char *font_dir;          /* in: the launcher's Saira faces (NULL or missing: ImGui's own font) */
    float panel[4];                /* in: the overlay demo's rectangle (left top right bottom) */
    int labels;                    /* in: the cells' names, white on a dark strip at their places */
    const char *label[MENU_GX_IMGUI_LABELS];
    float label_at[MENU_GX_IMGUI_LABELS][2];
    menu_gx_ui_list out;           /* out: the drawing, valid to the next call */
} menu_gx_imgui_call;
typedef struct menu_gx_imgui_fns {
    void (SIM_HOSTCALL *test)(menu_gx_imgui_call *c);
} menu_gx_imgui_fns;
const menu_gx_imgui_fns *menu_gx_imgui(void);   /* menu_gx_imgui.cpp (no arguments: callable from either side) */

#ifdef __cplusplus
}
#endif

#if defined(__cplusplus) && defined(IMGUI_VERSION)
// The flattening: one vertex list (colours as r g b a from the top byte), indices made absolute, a command per
// texture/clip change. Callbacks: menu_gx_imgui_nearest's two are read as the sampler's switch; any other is skipped.
// (one marker, its data 1 nearest, 2 linear: two empty functions could be folded into one by the linker)
inline void menu_gx_imgui_sampler(const ImDrawList *, const ImDrawCmd *) {}
inline void menu_gx_imgui_nearest(ImDrawList *l, bool on)
{
  l->AddCallback(menu_gx_imgui_sampler, reinterpret_cast<void *>(static_cast<intptr_t>(on ? 1 : 2)));
}

struct menu_gx_imgui_buffers
{
  ImVector<menu_gx_ui_vtx> vtx;
  ImVector<uint32_t> idx;
  ImVector<menu_gx_ui_cmd> cmd;
};

inline void menu_gx_imgui_flatten(const ImDrawData *dd, menu_gx_imgui_buffers &b, menu_gx_ui_list *out)
{
  b.vtx.resize(0), b.idx.resize(0), b.cmd.resize(0);
  uint32_t flags = 0;
  for (int n = 0; dd && n < dd->CmdListsCount; n++) {
    const ImDrawList *l = dd->CmdLists[n];
    const uint32_t base = (uint32_t)b.vtx.Size;
    for (const ImDrawVert &v : l->VtxBuffer) {
      const uint32_t c = v.col;   // IM_COL32: a b g r from the top byte
      b.vtx.push_back(menu_gx_ui_vtx{v.pos.x - dd->DisplayPos.x, v.pos.y - dd->DisplayPos.y, v.uv.x, v.uv.y,
                                     (c & 0xFF) << 24 | (c >> 8 & 0xFF) << 16 | (c >> 16 & 0xFF) << 8 | c >> 24});
    }
    for (const ImDrawCmd &k : l->CmdBuffer) {
      if (k.UserCallback) {
        if (k.UserCallback == menu_gx_imgui_sampler && k.UserCallbackData == reinterpret_cast<void *>(static_cast<intptr_t>(1)))
          flags |= MENU_GX_UI_NEAREST;
        else if (k.UserCallback == menu_gx_imgui_sampler)
          flags &= ~(uint32_t)MENU_GX_UI_NEAREST;
        continue;
      }
      if (k.ElemCount == 0)
        continue;
      menu_gx_ui_cmd o = {{k.ClipRect.x - dd->DisplayPos.x, k.ClipRect.y - dd->DisplayPos.y, k.ClipRect.z - dd->DisplayPos.x,
                           k.ClipRect.w - dd->DisplayPos.y},
                          (uint32_t)b.idx.Size, k.ElemCount, (menu_gx_image)(intptr_t)k.GetTexID(), flags};
      for (unsigned e = 0; e < k.ElemCount; e++)
        b.idx.push_back(base + k.VtxOffset + l->IdxBuffer[(int)(k.IdxOffset + e)]);
      b.cmd.push_back(o);
    }
  }
  out->display_w = dd ? (int)dd->DisplaySize.x : 0, out->display_h = dd ? (int)dd->DisplaySize.y : 0;
  out->vtx = b.vtx.Data, out->idx = b.idx.Data, out->cmd = b.cmd.Data;
  out->vtx_count = b.vtx.Size, out->idx_count = b.idx.Size, out->cmd_count = b.cmd.Size;
}
#endif
#endif
