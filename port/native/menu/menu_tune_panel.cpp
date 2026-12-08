// menu_tune_panel.cpp: the tuning panel (F1) with Dear ImGui, the copy vendored with Aurora (deps/imgui-src, 1.91.9b;
// IMGUI_DIR), built into this one unit. It only lays the panel out: menu_tune.c hands it the entries and the input,
// and draws the triangles it gives back into the game's picture (menu_gx.c). Nothing here calls the program's own
// functions (on Windows they take SysV's convention); the panel's two functions are called through SIM_HOSTCALL
// pointers, one struct pointer each.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "menu_imgui_config.h"   // ImGui's switches, the same in every unit that includes imgui.h
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// ImGui's sorts by our own small sort: the program's link has a qsort of the game's (the tree defines C library names)
static void tune_qsort(void *base, size_t count, size_t size, int (*cmp)(const void *, const void *))
{
    unsigned char *b = static_cast<unsigned char *>(base);
    unsigned char tmp[256];
    if (size > sizeof tmp)
        return;
    for (size_t i = 1; i < count; i++)   // insertion sort: ImGui's lists are short
        for (size_t j = i; j > 0 && cmp(b + (j - 1) * size, b + j * size) > 0; j--) {
            memcpy(tmp, b + j * size, size);
            memcpy(b + j * size, b + (j - 1) * size, size);
            memcpy(b + (j - 1) * size, tmp, size);
        }
}
#define ImQsort tune_qsort
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include "imgui.cpp"
#include "imgui_draw.cpp"
#include "imgui_widgets.cpp"
#include "imgui_tables.cpp"
#pragma clang diagnostic pop

#include "menu_tune.h"

namespace {
ImGuiContext *s_ctx;
ImVector<menu_tune_vtx> s_vtx;
ImVector<uint32_t> s_idx;
ImVector<menu_tune_cmd> s_cmd;
int s_held[3], s_keys[MENU_TUNE_KEYS];

ImVec4 rgb(uint32_t c, float a = 1.0f)
{
    return ImVec4((float)(c >> 24 & 0xFF) / 255.0f, (float)(c >> 16 & 0xFF) / 255.0f, (float)(c >> 8 & 0xFF) / 255.0f, a);
}

// Direction D's tokens: true black, pure white, the green accent, square corners
void style()
{
    ImGui::StyleColorsDark();
    ImGuiStyle &s = ImGui::GetStyle();
    s.WindowRounding = s.FrameRounding = s.GrabRounding = s.ScrollbarRounding = s.TabRounding = 0;
    s.WindowBorderSize = 0;
    s.FramePadding = ImVec2(6, 3);
    s.ItemSpacing = ImVec2(8, 4);
    ImVec4 *c = s.Colors;
    c[ImGuiCol_Text] = rgb(0xFFFFFF00);
    c[ImGuiCol_TextDisabled] = rgb(0x9BA29B00);
    c[ImGuiCol_WindowBg] = rgb(0x00000000, 0.86f);
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = c[ImGuiCol_TitleBgCollapsed] = rgb(0x00000000, 0.95f);
    c[ImGuiCol_FrameBg] = rgb(0x5C615C00, 0.45f);
    c[ImGuiCol_FrameBgHovered] = rgb(0x5C615C00, 0.75f);
    c[ImGuiCol_FrameBgActive] = rgb(0x5C615C00, 0.95f);
    c[ImGuiCol_SliderGrab] = c[ImGuiCol_CheckMark] = rgb(0x3DFF6A00);
    c[ImGuiCol_SliderGrabActive] = rgb(0xFFFFFF00);
    c[ImGuiCol_Header] = rgb(0x3DFF6A00, 0.22f);
    c[ImGuiCol_HeaderHovered] = rgb(0x3DFF6A00, 0.40f);
    c[ImGuiCol_HeaderActive] = rgb(0x3DFF6A00, 0.60f);
    c[ImGuiCol_Button] = rgb(0x5C615C00, 0.60f);
    c[ImGuiCol_ButtonHovered] = rgb(0x3DFF6A00, 0.45f);
    c[ImGuiCol_ButtonActive] = rgb(0x3DFF6A00, 0.75f);
    c[ImGuiCol_Separator] = rgb(0x5C615C00);
}

void SIM_HOSTCALL panel_font(menu_tune_font_call *c)
{
    if (!s_ctx) {
        s_ctx = ImGui::CreateContext();
        ImGuiIO &io = ImGui::GetIO();
        io.IniFilename = nullptr;   // nothing written: Aurora keeps its own imgui.ini
        io.LogFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        style();
    }
    ImGuiIO &io = ImGui::GetIO();
    io.Fonts->Clear();
    ImFont *f = nullptr;
    if (c->ttf_path) {
        if (FILE *t = fopen(c->ttf_path, "rb")) {
            fclose(t);
            f = io.Fonts->AddFontFromFileTTF(c->ttf_path, c->pixels);
        }
    }
    if (!f) {
        ImFontConfig cfg;
        cfg.SizePixels = c->pixels;
        io.Fonts->AddFontDefault(&cfg);
    }
    unsigned char *px = nullptr;
    int w = 0, h = 0;
    io.Fonts->GetTexDataAsAlpha8(&px, &w, &h);
    io.Fonts->SetTexID((ImTextureID)1);
    c->alpha = px, c->w = w, c->h = h;
}

const ImGuiKey KEYS[MENU_TUNE_KEYS] = {
    ImGuiKey_None, ImGuiKey_Tab, ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow,
    ImGuiKey_Home, ImGuiKey_End, ImGuiKey_Delete, ImGuiKey_Backspace, ImGuiKey_Enter, ImGuiKey_Escape,
    ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiKey_A, ImGuiKey_C, ImGuiKey_V, ImGuiKey_X, ImGuiKey_Z,
};

void input(const menu_tune_input *in)
{
    ImGuiIO &io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)in->display_w, (float)in->display_h);
    io.DeltaTime = (float)in->seconds;
    io.AddMousePosEvent(in->mouse_x, in->mouse_y);
    for (int b = 0; b < 3; b++) {
        // a click that came and went between two frames: down now, up at the next (ImGui trickles its queue)
        if (in->presses[b] > 0 && !in->buttons[b] && !s_held[b])
            io.AddMouseButtonEvent(b, true);
        if ((in->buttons[b] != 0) != (s_held[b] != 0) || (in->presses[b] > 0 && !in->buttons[b]))
            io.AddMouseButtonEvent(b, in->buttons[b] != 0);
        s_held[b] = in->buttons[b];
    }
    if (in->wheel != 0)
        io.AddMouseWheelEvent(0, in->wheel);
    for (int k = 1; k < MENU_TUNE_KEYS; k++) {
        if (in->key_presses[k] > 0 && !in->keys[k] && !s_keys[k])
            io.AddKeyEvent(KEYS[k], true);
        if ((in->keys[k] != 0) != (s_keys[k] != 0) || (in->key_presses[k] > 0 && !in->keys[k]))
            io.AddKeyEvent(KEYS[k], in->keys[k] != 0);
        s_keys[k] = in->keys[k];
    }
    for (int i = 0; i < in->char_count; i++)
        io.AddInputCharacter(in->chars[i]);
}

bool entry(menu_tune_entry *e, const char *label)
{
    bool ch = false;
    if (e->kind == MENU_TUNE_COLOUR) {
        const uint32_t v = (uint32_t)e->v[0];
        float c[4] = {(float)(v >> 24 & 0xFF) / 255.0f, (float)(v >> 16 & 0xFF) / 255.0f, (float)(v >> 8 & 0xFF) / 255.0f,
                      (float)(v & 0xFF) / 255.0f};
        if (ImGui::ColorEdit4(label, c, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_Uint8)) {
            uint32_t o = 0;
            for (int k = 0; k < 4; k++) {
                const float x = c[k] < 0 ? 0 : c[k] > 1 ? 1 : c[k];
                o = o << 8 | (uint32_t)(x * 255.0f + 0.5f);
            }
            e->v[0] = (double)o;
            ch = true;
        }
    } else if (e->n == 1 && e->lo < e->hi)
        ch = ImGui::SliderScalar(label, ImGuiDataType_Double, &e->v[0], &e->lo, &e->hi, "%.4g");
    else {
        const bool lim = e->lo < e->hi;
        ch = ImGui::DragScalarN(label, ImGuiDataType_Double, e->v, e->n, lim ? (float)((e->hi - e->lo) / 400.0) : 0.005f,
                                lim ? &e->lo : nullptr, lim ? &e->hi : nullptr, "%.4g");
    }
    if (e->help)
        ImGui::SetItemTooltip("%s\n%s", e->name, e->help);
    return ch;
}

bool differs(const menu_tune_entry *e)
{
    for (int k = 0; k < e->n; k++)
        if (e->v[k] != e->def[k])
            return true;
    return false;
}

void SIM_HOSTCALL panel_frame(menu_tune_frame_call *c)
{
    if (!s_ctx)
        return;
    input(c->in);
    ImGui::NewFrame();
    const float W = (float)c->in->display_w, H = (float)c->in->display_h;
    ImGui::SetNextWindowPos(ImVec2(W - W * 0.3f - 24, 24), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(W * 0.3f, H - 48), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Menu tuning  (F1)")) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextDisabled("%s", c->status ? c->status : "");
        ImGui::PopTextWrapPos();
        if (ImGui::Button("Reset all"))
            c->ask = 1;
        ImGui::SameLine();
        if (ImGui::Button("Write the file"))
            c->ask = 2;
        ImGui::SameLine();
        ImGui::TextDisabled("(x: back to the default)");
        ImGui::Separator();
        ImGui::PushItemWidth(-ImGui::GetFontSize() * 7.5f);
        bool open = false;
        char group[48] = "";
        for (int i = 0; i < c->count; i++) {
            menu_tune_entry *e = &c->entries[i];
            const char *dot = strchr(e->name, '.');
            const size_t gl = dot ? (size_t)(dot - e->name) : strlen(e->name);
            if (strlen(group) != gl || strncmp(group, e->name, gl) != 0) {
                snprintf(group, sizeof group, "%.*s", (int)gl, e->name);
                ImGui::SetNextItemOpen(strcmp(group, "motion") == 0 || strcmp(group, "colour") == 0, ImGuiCond_FirstUseEver);
                open = ImGui::CollapsingHeader(group);
            }
            if (!open)
                continue;
            ImGui::PushID(i);
            if (differs(e)) {
                if (ImGui::SmallButton("x")) {
                    memcpy(e->v, e->def, sizeof e->v);
                    c->changed = 1;
                }
                ImGui::SameLine();
            }
            if (entry(e, dot ? dot + 1 : e->name))
                c->changed = 1;
            ImGui::PopID();
        }
        ImGui::PopItemWidth();
    }
    ImGui::End();
    ImGui::Render();
    c->wants_keys = ImGui::GetIO().WantTextInput ? 1 : 0;

    // the lists flattened: one vertex list, indices made absolute, a command per clip rectangle
    s_vtx.resize(0), s_idx.resize(0), s_cmd.resize(0);
    const ImDrawData *dd = ImGui::GetDrawData();
    for (int n = 0; dd && n < dd->CmdListsCount; n++) {
        const ImDrawList *l = dd->CmdLists[n];
        const uint32_t base = (uint32_t)s_vtx.Size;
        for (const ImDrawVert &v : l->VtxBuffer) {
            const uint32_t col = v.col;   // IM_COL32: a b g r from the top byte
            menu_tune_vtx o = {v.pos.x - dd->DisplayPos.x, v.pos.y - dd->DisplayPos.y, v.uv.x, v.uv.y,
                               (col & 0xFF) << 24 | (col >> 8 & 0xFF) << 16 | (col >> 16 & 0xFF) << 8 | col >> 24};
            s_vtx.push_back(o);
        }
        for (const ImDrawCmd &k : l->CmdBuffer) {
            if (k.UserCallback || k.ElemCount == 0)
                continue;
            menu_tune_cmd o = {{k.ClipRect.x - dd->DisplayPos.x, k.ClipRect.y - dd->DisplayPos.y, k.ClipRect.z - dd->DisplayPos.x,
                                k.ClipRect.w - dd->DisplayPos.y},
                               (uint32_t)s_idx.Size, k.ElemCount};
            for (unsigned e = 0; e < k.ElemCount; e++)
                s_idx.push_back(base + k.VtxOffset + l->IdxBuffer[(int)(k.IdxOffset + e)]);
            s_cmd.push_back(o);
        }
    }
    c->out.display_w = c->in->display_w, c->out.display_h = c->in->display_h;
    c->out.vtx = s_vtx.Data, c->out.idx = s_idx.Data, c->out.cmd = s_cmd.Data;
    c->out.vtx_count = s_vtx.Size, c->out.idx_count = s_idx.Size, c->out.cmd_count = s_cmd.Size;
}

const menu_tune_panel_fns s_fns = {panel_font, panel_frame};
}   // namespace

extern "C" const menu_tune_panel_fns *menu_tune_panel(void) { return &s_fns; }
