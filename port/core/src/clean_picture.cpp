// The clean picture (a game mode's `hud clean`; Piconet TV's race): clean_picture.h says what it takes off and why each
// is drawing only.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "clean_picture.h"

#include "files.h"
#include "internal.h"
#include "mode_hud.h"
#include "rollback.h"

#include "fzgx/host.h"

namespace fzgx::clean_picture
{
namespace
{
constexpr u32 VIEWPORTS = 4;  // the Check task's gaps: a float a viewport
}  // namespace

void Frame(Guest& g)
{
  const bool mode_clean = (g.Read32(layout::MODE_HUD + mode::hud::WINDOW_FLAGS) & mode::hud::HUD_CLEAN) != 0;
  const u32 tv = TheHost().TvPicture();
  const bool tv_on = (tv & Host::TV_PICTURE) != 0, tv_tags = (tv & Host::TV_PICTURE_TAGS) != 0;
  if (!mode_clean && !tv_on)
    return;
  // the name tags: no seat has a player name, and no game mode's tag stands
  if (mode_clean || !tv_tags)
    for (u32 seat = 0; seat < static_cast<u32>(limits::SEATS); ++seat)
    {
      g.Write8(boot::NAMES + seat * boot::NAME_SIZE, 0);
      g.Write8(layout::MODE_HUD + mode::hud::WINDOW_TAGS + seat, 0);
    }
  // Piconet TV's: the place icons over the leaders' machines too (the window's RANK word: the mode's HUD pass writes it
  // every frame before this one; with no mode nobody else does)
  if (tv_on && !tv_tags)
    g.Write32(layout::MODE_HUD + mode::hud::WINDOW_RANK, 1);
  // the CHECK sign: every viewport's gap to the rival behind is "none" (main.rel's .bss is there once it is linked)
  if (!g.Ram(net::MODULE_POINTER, 4) || g.Read32(net::MODULE_POINTER) != layout::MAIN_REL)
    return;
  for (u32 vp = 0; vp < VIEWPORTS; ++vp)
    g.Write32(game::CHECK_GAP_AT + vp * 4, 0);  // 0.0f
}
}  // namespace fzgx::clean_picture
