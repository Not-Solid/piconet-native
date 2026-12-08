// menu_gx_imgui.cpp: the draw layer's test page, its Dear ImGui part (menu_gx_test.c calls it, MENU_GX_TEST=1): an
// overlay laid out the way the adapter's draw files lay theirs (background draw list, the launcher's two faces, a
// texture made here, rounded panels, polylines, filled circles with rims, a concave fill, a gradient, a clip, the point
// sampler switched as overlay.cpp does), flattened by menu_gx_imgui.h and drawn by menu_gx_ui. Its own ImGui context:
// the tuning panel's is left current as it was. ImGui itself is compiled once, in menu_tune_panel.cpp; this unit
// takes the same switches (menu_imgui_config.h). menu_gx's functions are called with SysV's convention on Windows
// (MENU_GX_API); the test page calls this unit through a SIM_HOSTCALL pointer, one struct pointer.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "menu_imgui_config.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include "imgui.h"
#pragma clang diagnostic pop
#include "menu_gx_imgui.h"

namespace {
ImGuiContext *s_ctx;
ImFont *s_display, *s_reading;
menu_gx_image s_atlas, s_map;
menu_gx_imgui_buffers s_buf;

// the overlay's palette (overlay.h, Direction D)
ImU32 Col(uint32_t rgb, float a)
{
  const int al = (int)(a * 255.0f + 0.5f);
  return IM_COL32(rgb >> 16 & 0xFF, rgb >> 8 & 0xFF, rgb & 0xFF, al < 0 ? 0 : al > 255 ? 255 : al);
}
constexpr uint32_t SURFACE = 0x171917, RAISED = 0x232623, TEXT = 0xFFFFFF, DIM = 0xBCC2BC, FAINT = 0x9BA29B, ACCENT = 0x3DFF6A,
                   GOLD = 0xFFD500, DANGER = 0xFF4D4D, GROUND = 0x000000;
constexpr float LEAN = 0.21256f;

bool Start(const menu_gx_imgui_call *c)
{
  s_ctx = ImGui::CreateContext();
  ImGui::SetCurrentContext(s_ctx);
  ImGuiIO &io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.LogFilename = nullptr;
  char path[1024];
  ImFontConfig cfg;
  cfg.OversampleH = 2;
  snprintf(path, sizeof path, "%s/SairaCondensed-ExtraBold.ttf", c->font_dir ? c->font_dir : ".");
  if (FILE *f = fopen(path, "rb"))
    fclose(f), s_display = io.Fonts->AddFontFromFileTTF(path, 24.0f, &cfg);
  snprintf(path, sizeof path, "%s/SairaSemiCondensed-SemiBold.ttf", c->font_dir ? c->font_dir : ".");
  if (FILE *f = fopen(path, "rb"))
    fclose(f), s_reading = io.Fonts->AddFontFromFileTTF(path, 15.0f, &cfg);
  if (!s_display || !s_reading) {
    ImFontConfig d;
    d.SizePixels = 15.0f;
    ImFont *f = io.Fonts->AddFontDefault(&d);
    s_display = s_display ? s_display : f, s_reading = s_reading ? s_reading : f;
  }
  unsigned char *px = nullptr;
  int w = 0, h = 0;
  io.Fonts->GetTexDataAsAlpha8(&px, &w, &h);
  s_atlas = menu_gx_image_new(w, h, MENU_GX_ALPHA8, 0);
  if (!s_atlas || menu_gx_image_write(s_atlas, 0, 0, w, h, px, w) != 0) {
    fprintf(stderr, "menu_gx_imgui: no font atlas (%dx%d)\n", w, h);
    return false;
  }
  io.Fonts->SetTexID((ImTextureID)(intptr_t)s_atlas);
  // a texture made here (minimap_draw.cpp's road picture's kind): 64 x 64, a ring road with a start mark
  static unsigned char map[64 * 64 * 4];
  for (int y = 0; y < 64; y++)
    for (int x = 0; x < 64; x++) {
      const float dx = (float)x + 0.5f - 32, dy = (float)y + 0.5f - 32, r = sqrtf(dx * dx * 0.7f + dy * dy * 1.3f);
      unsigned char *p = map + 4 * (y * 64 + x);
      const bool road = r > 18 && r < 25, start = road && x >= 30 && x <= 33 && y > 32;
      p[0] = start ? 255 : road ? 200 : 20, p[1] = start ? 213 : road ? 205 : 40, p[2] = start ? 0 : road ? 200 : 30;
      p[3] = road ? 255 : (x + y) & 8 ? 90 : 60;
    }
  s_map = menu_gx_image_new(64, 64, MENU_GX_RGBA8, 0);
  if (s_map)
    menu_gx_image_write(s_map, 0, 0, 64, 64, map, 64 * 4);
  fprintf(stderr, "menu_gx_imgui: the test page's ImGui: atlas %dx%d (image %d), map image %d, fonts %s\n", w, h, s_atlas,
          s_map, s_display != s_reading ? "Saira" : "ImGui's own");
  return true;
}

// a run of text leaning about its foot (overlay.cpp's display role: the vertices sheared after AddText)
void Leaning(ImDrawList *l, ImFont *f, float size, ImVec2 at, ImU32 col, const char *s)
{
  const int first = l->VtxBuffer.Size;
  l->AddText(f, size, at, col, s);
  const float foot = at.y + size;
  for (int i = first; i < l->VtxBuffer.Size; i++)
    l->VtxBuffer[i].pos.x += (foot - l->VtxBuffer[i].pos.y) * LEAN;
}

void Overlay(ImDrawList *l, const menu_gx_imgui_call *c)
{
  const float x0 = c->panel[0], y0 = c->panel[1], x1 = c->panel[2], y1 = c->panel[3];
  const float W = x1 - x0, H = y1 - y0, t = (float)c->frame / 60.0f;
  l->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), Col(SURFACE, 0.92f), 8.0f);
  l->AddRect(ImVec2(x0 + 0.5f, y0 + 0.5f), ImVec2(x1 - 0.5f, y1 - 0.5f), Col(RAISED, 1), 8.0f, 0, 1.0f);
  Leaning(l, s_display, 22.0f, ImVec2(x0 + 10, y0 + 4), Col(TEXT, 1), "OVERLAY  2ND");
  l->AddText(s_reading, 12.0f, ImVec2(x0 + 120, y0 + 12), Col(DIM, 1), "ImGui lists through menu_gx_ui");
  // the course map: the road picture (linear), the line, the racers' dots with their rims
  const ImVec2 m0(x0 + 10, y0 + 34);
  const float side = H - 42 < W * 0.3f ? H - 42 : W * 0.3f;
  l->AddImage((ImTextureID)(intptr_t)s_map, m0, ImVec2(m0.x + side, m0.y + side));
  ImVec2 loop[48];
  for (int i = 0; i < 48; i++) {
    const float a = 6.2831853f * (float)i / 48.0f;
    loop[i] = ImVec2(m0.x + side * (0.5f + 0.36f * cosf(a)), m0.y + side * (0.5f + 0.27f * sinf(a)));
  }
  l->AddPolyline(loop, 48, Col(ACCENT, 0.9f), ImDrawFlags_Closed, 2.0f);
  for (int k = 0; k < 5; k++) {
    const float a = t * (0.6f + 0.13f * (float)k) + (float)k;
    const ImVec2 p(m0.x + side * (0.5f + 0.36f * cosf(a)), m0.y + side * (0.5f + 0.27f * sinf(a)));
    l->AddCircleFilled(p, 4.5f, Col(GROUND, 0.9f), 20);
    l->AddCircleFilled(p, 3.2f, Col(k == 0 ? GOLD : k == 1 ? DANGER : DIM, 1), 20);
    if (k == 0)
      l->AddCircle(p, 6.5f, Col(TEXT, 0.9f), 20, 1.2f);
  }
  // the same picture nearest (overlay.cpp's point sampler), bigger
  const ImVec2 n0(m0.x + side + 8, m0.y);
  menu_gx_imgui_nearest(l, true);
  l->AddImage((ImTextureID)(intptr_t)s_map, n0, ImVec2(n0.x + side * 0.6f, n0.y + side * 0.6f), ImVec2(0.25f, 0.5f), ImVec2(0.6f, 0.85f));
  menu_gx_imgui_nearest(l, false);
  l->AddText(s_reading, 11.0f, ImVec2(n0.x, n0.y + side * 0.6f + 1), Col(FAINT, 1), "nearest");
  // a concave fill (a star), a gradient bar, a clipped list of rows
  const ImVec2 sc(n0.x + side * 0.3f, y1 - 16);
  ImVec2 star[10];
  for (int i = 0; i < 10; i++) {
    const float a = -1.5707963f + 6.2831853f * (float)i / 10.0f + t * 0.5f, r = i & 1 ? 5.0f : 13.0f;
    star[i] = ImVec2(sc.x + r * cosf(a), sc.y + r * sinf(a));
  }
  l->AddConcavePolyFilled(star, 10, Col(GOLD, 1));
  const float gx = n0.x + side * 0.6f + 10, gw = x1 - 10 - gx;
  l->AddRectFilledMultiColor(ImVec2(gx, m0.y), ImVec2(gx + gw, m0.y + 10), Col(GROUND, 1), Col(ACCENT, 1), Col(ACCENT, 1),
                             Col(GROUND, 1));
  const ImVec2 c0(gx, m0.y + 16), c1(gx + gw, y1 - 8);
  l->AddRectFilled(c0, c1, Col(GROUND, 0.8f), 6.0f);
  l->PushClipRect(c0, c1, true);
  const float scroll = fmodf(t * 20.0f, 15.0f * 12.0f);
  for (int r = 0; r < 24; r++) {
    const float y = c0.y + 3 + 15.0f * (float)r - scroll;
    char s[48];
    snprintf(s, sizeof s, "%2d  racer %c", r % 12 + 1, 'A' + r % 12);
    if (r % 12 == 0)
      l->AddRectFilled(ImVec2(c0.x, y - 1), ImVec2(c1.x, y + 14), Col(ACCENT, 1));
    l->AddText(s_reading, 13.0f, ImVec2(c0.x + 6, y), r % 12 == 0 ? Col(GROUND, 1) : Col(TEXT, 1), s);
  }
  l->PopClipRect();
}

void SIM_HOSTCALL Test(menu_gx_imgui_call *c)
{
  ImGuiContext *prev = ImGui::GetCurrentContext();
  if (!s_ctx && !Start(c)) {
    ImGui::SetCurrentContext(prev);
    c->out.cmd_count = 0;
    return;
  }
  ImGui::SetCurrentContext(s_ctx);
  ImGuiIO &io = ImGui::GetIO();
  io.DisplaySize = ImVec2((float)c->efb_w, (float)c->efb_h);
  io.DeltaTime = 1.0f / 60.0f;
  ImGui::NewFrame();
  ImDrawList *l = ImGui::GetBackgroundDrawList();
  for (int i = 0; i < c->labels && i < MENU_GX_IMGUI_LABELS; i++) {
    const ImVec2 at(c->label_at[i][0], c->label_at[i][1]);
    const ImVec2 sz = s_reading->CalcTextSizeA(13.0f, 1e9f, 0, c->label[i]);
    l->AddRectFilled(ImVec2(at.x - 3, at.y - 1), ImVec2(at.x + sz.x + 3, at.y + sz.y), Col(GROUND, 0.85f));
    l->AddText(s_reading, 13.0f, at, Col(TEXT, 1), c->label[i]);
  }
  if (c->panel[2] > c->panel[0])
    Overlay(l, c);
  ImGui::Render();
  menu_gx_imgui_flatten(ImGui::GetDrawData(), s_buf, &c->out);
  c->out.dest[0] = c->out.dest[1] = c->out.dest[2] = c->out.dest[3] = 0;
  ImGui::SetCurrentContext(prev);
}

const menu_gx_imgui_fns s_fns = {Test};
}  // namespace

extern "C" const menu_gx_imgui_fns *menu_gx_imgui(void) { return &s_fns; }
