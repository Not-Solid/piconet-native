/* menu_imgui_config.h: Dear ImGui's switches for every unit of the program that includes it (the tuning panel,
 * menu_tune_panel.cpp, which compiles ImGui itself; menu_gx_imgui.cpp and later the overlays, which call it). They
 * change what imgui.h declares inline, so every unit takes the same ones. SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_IMGUI_CONFIG_H
#define MENU_IMGUI_CONFIG_H
#define _CRT_USE_BUILTIN_OFFSETOF   // the Windows SDK's C++ offsetof is no constant expression without it
#define IM_ASSERT(e) ((void)0)   // never stop the game for the panel's sake
#define IMGUI_DISABLE_OBSOLETE_FUNCTIONS
#define IMGUI_DISABLE_SSE   // no SSE intrinsics: the MSVC headers before clang's declare them as functions to link
#define IMGUI_DISABLE_DEMO_WINDOWS
#define IMGUI_DISABLE_DEBUG_TOOLS
#define IMGUI_DISABLE_WIN32_DEFAULT_IME_FUNCTIONS
#define IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS
#endif
