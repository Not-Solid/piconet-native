// The Aurora switches a start's launch file brings (fzgx/aurora_switches.h).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "fzgx/aurora_switches.h"

#include <algorithm>

namespace fzgx::aurora
{
namespace
{
// (render1-vk76: AURORA_REDRAW_BUNDLES and AURORA_REDRAW_SKIP_OFFSCREEN left the set: nothing reads them)
constexpr Switch HIGH_REFRESH_SET[] = {
    {"AURORA_REDRAW", "1"},          {"AURORA_PACE", "1"},          {"AURORA_PRESENT_OVERLAP", "1"},
    {"AURORA_PRESENT_SLOTS", "1"},   {"AURORA_PRESENT_FIFO", "1"},  {"AURORA_PACE_EVEN", "1"},
};

// v060c-rtx.cmd's order, less its SDL_JOYSTICK_HIDAPI_GAMECUBE (the controller adapter's, no picture's). (render1-vk76) only the
// switches this renderer reads: the rest of 0.6.0's set (the D3D12 live pass's own, its sun, sky, bounce, glow, sheets, the
// capture's thread...) left it with the pass
constexpr Switch RAY_TRACING_SET[] = {
    {"AURORA_RT", "1"},
    {"AURORA_ANISO_GX", "0"},
    {"AURORA_RT_LOOK", "2"},
    {"AURORA_LOOK_RAW", "1"},
    {"AURORA_LOOK_HDR", "1"},
    {"AURORA_RT_GAME_LIGHT", "0"},
    {"AURORA_THREADS_UP", "1"},
    // recompcore gxr/rt-cards (its look checks passed): an effect card hands the blender its colour and alpha in the game's own 0..1, so
    // the raw picture and the glow no longer turn its body into a flat white square (lava haze, fire, sparks)
    {"AURORA_RT_CARDS", "1"},
};

class List
{
public:
  List(std::vector<Setting>& out, const Environment& environment) : out_(out), environment_(environment) {}

  // as asked: over the environment's value
  void Set(const char* name, std::string value)
  {
    const auto at = Find(name);
    if (at != out_.end())
      at->value = std::move(value);
    else
      out_.push_back({name, std::move(value)});
  }

  // brought with a setting: the environment's value, or one this start sets already, stays
  void Bring(const char* name, const char* value)
  {
    if ((environment_ ? environment_(name) : nullptr) == nullptr && Find(name) == out_.end())
      out_.push_back({name, value});
  }

  // what the switch is for this start: this list's value, else the environment's; nullptr when neither sets it
  const char* Value(const char* name) const
  {
    const auto at = std::find_if(out_.begin(), out_.end(), [&](const Setting& s) { return s.name == name; });
    if (at != out_.end())
      return at->value.c_str();
    return environment_ ? environment_(name) : nullptr;
  }

private:
  std::vector<Setting>::iterator Find(const char* name)
  {
    return std::find_if(out_.begin(), out_.end(), [&](const Setting& s) { return s.name == name; });
  }

  std::vector<Setting>& out_;
  const Environment& environment_;
};
}  // namespace

std::span<const Switch> HighRefreshSet()
{
  return HIGH_REFRESH_SET;
}

std::span<const Switch> RayTracingSet()
{
  return RAY_TRACING_SET;
}

std::vector<Setting> Switches(const Options& o, const Environment& environment)
{
  std::vector<Setting> out;
  List list(out, environment);
  if (o.aurora_edges >= 4)  // (1 or 4 are the only counts every graphics card has)
    list.Set("AURORA_MSAA", "4");
  if (o.aurora_textures > 1)
  {
    list.Set("AURORA_ANISO", std::to_string(o.aurora_textures));
    list.Set("AURORA_ANISO_GX", "0");
    list.Set("AURORA_ANISO_ALL", "1");
  }
  if (!o.aurora_colourblind.empty() && o.aurora_colourblind != "off")
    list.Set("AURORA_COLOURBLIND", o.aurora_colourblind);
  // (the step ahead's skip, AURORA_RUNAHEAD_SKIP, is on by default with it: runahead.cpp; a test's 0 stays. The set's
  // AURORA_REDRAW=1 also turns on AURORA_RUNAHEAD_AFTER by default, so there is no step ahead at all; a test's 0 brings it back)
  if (o.aurora_high_refresh != 0)
  {
    list.Set("AURORA_RUNAHEAD", std::to_string(o.aurora_high_refresh));
    for (const Switch& s : HIGH_REFRESH_SET)
      list.Bring(s.name, s.value);
  }
  // Vertical sync ("verticalSync", the Settings page's): Aurora's presents queue to the screen's refreshes (its Fifo
  // present mode, the one way Aurora has of waiting for the refresh; aurora_present.cpp reads it at its start). High
  // refresh's set brings the same switch: with it on, the pictures always wait for the refresh.
  if (o.vertical_sync)
    list.Bring("AURORA_PRESENT_FIFO", "1");
  if (o.aurora_ray_tracing)
    for (const Switch& s : RAY_TRACING_SET)
      list.Bring(s.name, s.value);
  return out;
}

std::string Line(const Options& o, const std::vector<Setting>& set)
{
  std::string line = std::string("fzgx: aurora: ray tracing ") + (o.aurora_ray_tracing ? "on" : "off") + ", switches set:";
  if (set.empty())
    line += " none";
  for (const Setting& s : set)
    line += " " + s.name + "=" + s.value;
  return line;
}
}  // namespace fzgx::aurora
