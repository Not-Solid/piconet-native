// The classic HUD's moves (hud_move.h).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "hud_move.h"

#include "internal.h"
#include "mode_hud.h"
#include "helpers.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <format>
#include <limits>
#include <numbers>
#include <string_view>
#include <utility>
#include <vector>

#include <picojson.h>

namespace fzgx::hud_move
{
namespace
{
// The game's packet (font.h FontDrawPacket) and its queue (font.c fn_1_4F734, fn_1_4FD64)
constexpr u32 PACKET = 0x58;
constexpr u32 IMAGE = 0, X = 4, Y = 8, SCALE_X = 0x10, SCALE_Y = 0x14, U0 = 0x18, V0 = 0x1C, U1 = 0x20, V1 = 0x24,
              ROT_Z = 0x28, FLAGS = 0x30, ANCHOR = 0x34, PIXELS_W = 0x44, PIXELS_H = 0x46;
constexpr u32 NOT_DRAWN = 0x02000000;  // +0x30: fn_1_4FD64 skips the packet
constexpr u32 SQUEEZED = 0x08000000, GLYPH = 0x400000, PIXELS = 0x800000;  // +0x30: Wide Screen's anchor; the two other paths
constexpr u32 QUEUE = game::REL_DATA_AT + 0x1C504, QUEUED = game::REL_BSS_AT + 0x646D2;
constexpr u32 WIDE = game::REL_BSS_AT + 0x6F5F0;            // fn_1_A6F1C: 1 or 2, the game's Wide Screen
constexpr float SQUEEZE = 0.75f;                               // fn_1_4EDAC's (.rodata 0x2788)
constexpr u32 IMAGES = game::REL_DATA_AT + 0xFCD4, IMAGE_GROUP = 0x28;  // fn_1_4FD64: a group's loaded flag, +0x20 its sizes
constexpr u32 FONTS = game::REL_DATA_AT + 0x1A3B8 + 0xAF0, FONT = 0x38;  // fn_1_48D80: a font's cell, +4 width, +5 height
constexpr u32 SPRITE_STEP = 0x78, LIGHTNING_STEP = game::REL_TEXT_AT + 0xCA218, WRONG_WAY_STEP = game::REL_TEXT_AT + 0xCD6C0;
constexpr u32 WRONG_WAY_IMAGE = 0x9435;
constexpr u32 WINDOW_MOVE = layout::MODE_HUD + 0x300;          // memmap.MODE_HUD_MOVE: 1 on, | FACES_HIDDEN
constexpr u32 FACES_HIDDEN = 2;                                // sites_hudmove.py FACES_HIDDEN
constexpr float MOST_OFFSET = 2000;

// The centre of each part's box, measured with "log" (game units before Wide Screen's squeeze; NaN: not measured)
constexpr float N = std::numeric_limits<float>::quiet_NaN();
struct Pivot
{
  float x, y;
};
// (hmgp2, Mute City Grand Prix, 2026-11-03). Parts that grow keep the pivot of where they start, so a turned part does
// not jump as it grows: LAP_TIMES its first row, SKULLS its first skull (right-anchored at x 616; the row's y slides
// with the lap list), SPEED and RANK their full width.
constexpr std::array<Pivot, PARTS.size()> PIVOTS = [] {
  std::array<Pivot, PARTS.size()> p{};
  for (auto& q : p)
    q = {N, N};
  p[12] = {320.5f, 62};   // RANK 275,24-366,100
  p[13] = {439, 43};      // LAPS 410,24-468,62
  p[14] = {550, 440};     // SPEED 484,424-616,456
  p[15] = {548.5f, 43};   // ENERGY 480,24-617,62
  p[16] = {556.8f, 126.6f};  // LAP_TIMES 495,110-618,143 (the first row and its labels)
  p[17] = {532, 86};      // RACE_TIME 444,67-620,105
  p[18] = {51, 214};      // FACES 0,0-102,428 (the rings)
  p[SPARE] = {56, 444};      // SPARE 24,432-88,456
  p[SKULLS] = {608, 120};    // SKULLS: the first skull, 616 - its width, at y 108
  p[BANNERS] = {320, 150};   // BANNERS: the game's (320, 150)
  p[FINISH] = {320, 240};    // FINISH 120,202-520,278
  p[WRONG_WAY] = {320, 240}; // WRONG_WAY: the game's (320, 240)
  p[CHECK] = {320, 445};     // CHECK: the screen's middle at the sign's row (y 445; its x follows the rival it points at,
                             // so a place moves its row and the sign still slides sideways after that rival)
  p[SCORE] = {552, 86};      // SCORE 486,67-618,105: the label on TIME's row, its right edge at 615 (lined up with ENERGY), and six digits at the
                             // race time's (sites_hudmove.py race_time_score), a fixed box whatever the number's digits or the
                             // label's width, as RANK's full width
  p[TEXT] = {320, 116};      // TEXT: show_text's home, the text centred on it by the game's drawer (sites_hudmove.py
                             // race_time_score): the top of the screen under RANK's box (275,24-366,100), whatever the text's width
  return p;
}();

bool Number(const picojson::object& o, const char* key, float* to, std::string* why)
{
  const auto it = o.find(key);
  if (it == o.end())
    return true;
  if (!it->second.is<double>() || !std::isfinite(it->second.get<double>()))
  {
    *why = std::string(key) + " is not a number";
    return false;
  }
  *to = std::clamp(static_cast<float>(it->second.get<double>()), -MOST_OFFSET, MOST_OFFSET);
  return true;
}

bool ReadMove(const picojson::object& o, Move* m, std::string* why)
{
  for (const auto& [key, value] : o)
    if (key != "dx" && key != "dy" && key != "angle" && key != "flip" && key != "pivot" && key != "hide")
    {
      *why = "no such member " + key;
      return false;
    }
  if (!Number(o, "dx", &m->dx, why) || !Number(o, "dy", &m->dy, why) || !Number(o, "angle", &m->angle, why))
    return false;
  if (const auto it = o.find("flip"); it != o.end())
  {
    const std::string f = it->second.is<std::string>() ? it->second.get<std::string>() : "?";
    if (f != "" && f != "x" && f != "y" && f != "xy" && f != "yx")
    {
      *why = "flip is \"x\", \"y\" or \"xy\"";
      return false;
    }
    m->flip_x = f.find('x') != std::string::npos;
    m->flip_y = f.find('y') != std::string::npos;
  }
  if (const auto it = o.find("pivot"); it != o.end())
  {
    const auto* a = it->second.is<picojson::array>() ? &it->second.get<picojson::array>() : nullptr;
    if (!a || a->size() != 2 || !(*a)[0].is<double>() || !(*a)[1].is<double>())
    {
      *why = "pivot is [x, y]";
      return false;
    }
    m->has_pivot = true;
    m->px = static_cast<float>((*a)[0].get<double>());
    m->py = static_cast<float>((*a)[1].get<double>());
  }
  if (const auto it = o.find("hide"); it != o.end())
  {
    if (!it->second.is<bool>())
    {
      *why = "hide is true or false";
      return false;
    }
    m->hide = it->second.get<bool>();
  }
  m->given = true;
  return true;
}

float F(const Guest& g, u32 a)
{
  return std::bit_cast<float>(g.Read32(a));
}

struct Box
{
  float x0 = std::numeric_limits<float>::max(), y0 = std::numeric_limits<float>::max();
  float x1 = std::numeric_limits<float>::lowest(), y1 = std::numeric_limits<float>::lowest();
  bool Empty() const { return x0 > x1; }
  void Add(float x, float y)
  {
    x0 = std::min(x0, x);
    y0 = std::min(y0, y);
    x1 = std::max(x1, x);
    y1 = std::max(y1, y);
  }
  void Add(const Box& b)
  {
    if (!b.Empty())
    {
      Add(b.x0, b.y0);
      Add(b.x1, b.y1);
    }
  }
};

// The quad's size as the game takes it (fn_1_4FD64): the image's own width and height from its group's table, a
// glyph's cell, or the pixels' size the packet carries. Zero when the group is not loaded.
std::pair<float, float> Size(const Guest& g, u32 packet, u32 flags)
{
  const u32 id = g.Read32(packet + IMAGE);
  if (flags & PIXELS)
    return {static_cast<float>(g.Read16(packet + PIXELS_W)), static_cast<float>(g.Read16(packet + PIXELS_H))};
  if (flags & GLYPH)
  {
    const u32 font = FONTS + ((id >> 16) & 0xFF) * FONT;
    return {static_cast<float>(g.Read8(font + 4)), static_cast<float>(g.Read8(font + 5))};
  }
  const u32 group = IMAGES + ((id >> 8) & 0xFFFF) * IMAGE_GROUP;
  if (!g.Ram(group, IMAGE_GROUP) || g.Read32(group) == 0)
    return {0, 0};
  const u32 sizes = g.Read32(group + 0x20);
  if (!g.Ram(sizes + 4, 4))
    return {0, 0};
  const u32 info = g.Read32(sizes + 4) + (id & 0xFF) * 16;
  if (!g.Ram(info + 8, 4))
    return {0, 0};
  return {static_cast<float>(g.Read16(info + 8)), static_cast<float>(g.Read16(info + 10))};
}

// The packet's four corners as fn_1_4EDAC places them, before Wide Screen's squeeze
Box Corners(const Guest& g, u32 packet)
{
  const u32 flags = g.Read32(packet + FLAGS);
  const auto [w, h] = Size(g, packet, flags);
  const auto span = [](u32 anchor, float size) {
    return anchor == 2 ? std::pair{-size / 2, size / 2} : anchor == 3 ? std::pair{-size, 0.0f} : std::pair{0.0f, size};
  };
  const auto [ax0, ax1] = span(flags & 3, w * F(g, packet + SCALE_X));
  const auto [ay0, ay1] = span((flags >> 2) & 3, h * F(g, packet + SCALE_Y));
  const double r = -static_cast<s16>(g.Read16(packet + ROT_Z)) * (2 * std::numbers::pi / 65536.0);
  const float c = static_cast<float>(std::cos(r)), s = static_cast<float>(std::sin(r));
  const float x = F(g, packet + X), y = F(g, packet + Y);
  Box b;
  for (const float lx : {ax0, ax1})
    for (const float ly : {ay0, ay1})
      b.Add(x + lx * c - ly * s, y + lx * s + ly * c);
  return b;
}

u32 MirrorAnchor(u32 a)
{
  return a == 2 ? 2 : a == 3 ? 1 : 3;
}

struct State
{
  std::array<u32, 16> stack{};
  u32 depth = 0;
  std::vector<std::pair<u32, u32>> marks;  // (the queue's count, the part drawing from it on)
  std::array<Box, PARTS.size()> seen{};    // every box a part has drawn in this start
  u32 flushes = 0;
  bool said = false;
};
State s_state;
ModePlaces s_mode{};
bool s_mode_any = false;

bool AnyMove()
{
  return TheLayout().any || s_mode_any;
}

u32 Top()
{
  return s_state.depth ? s_state.stack[s_state.depth - 1] : NONE;
}

void Mark(const Guest& g)
{
  const u32 at = g.Read16(QUEUED);
  auto& marks = s_state.marks;
  if (!marks.empty() && marks.back().first == at)
    marks.back().second = Top();
  else
    marks.emplace_back(at, Top());
}

void Flush(Guest& g)
{
  const Layout& l = TheLayout();
  const u32 count = g.Read16(QUEUED), queue = g.Read32(QUEUE);
  auto marks = std::move(s_state.marks);
  s_state.marks.clear();
  s_state.marks.emplace_back(0, Top());
  if (count == 0 || !g.Ram(queue, count * PACKET))
    return;
  // each packet's part
  std::vector<u8> part(count, NONE);
  for (std::size_t m = 0; m < marks.size(); ++m)
  {
    const u32 from = marks[m].first, to = m + 1 < marks.size() ? std::min(marks[m + 1].first, count) : count;
    for (u32 i = from; i < to; ++i)
      part[i] = static_cast<u8>(marks[m].second);
  }
  // A packet the game queues undrawn (0x02000000) is only a reference: the faces board's circle mask (0x9437) is one,
  // read through +0x4C by each head (flag 0x01000000, fn_1_4E220) as a texture matrix in the head quad's own frame.
  // Moving it would move the mask off the head, so such packets keep their place and count in no box.
  for (u32 i = 0; i < count; ++i)
    if (g.Read32(queue + i * PACKET + FLAGS) & NOT_DRAWN)
      part[i] = NONE;
  std::array<Box, PARTS.size()> now{};
  for (u32 i = 0; i < count; ++i)
    if (part[i] != NONE)
      now[part[i]].Add(Corners(g, queue + i * PACKET));
  for (std::size_t p = 0; p < PARTS.size(); ++p)
    s_state.seen[p].Add(now[p]);
  // The fork's: while the program holds a game mode's boost off (the block's BOOST_OFF_SEATS with bit 30, which is no
  // seat's: app_step.c), the energy bar is drawn as the game draws it before the boost is given, whatever the lap:
  // the boost's fill (0x9416: the game draws it from lap 2 or under the first-lap rule) is not drawn.
  // (The owner, 2026-12-13: the coloured bar came at the first lap line, before the mode's 45 seconds.)
  if (const u32 block = g.Read32(layout::MODES + 4);
      block >= 0x80000000u && block < 0x81800000u && (g.Read32(block + mode::BOOST_OFF_SEATS) & 0x40000000u))
    for (u32 i = 0; i < count; ++i)
      if (g.Read32(queue + i * PACKET + IMAGE) == 0x9416)
        g.Write32(queue + i * PACKET + FLAGS, g.Read32(queue + i * PACKET + FLAGS) | NOT_DRAWN);
  if (l.faces_hidden)
    for (u32 i = 0; i < count; ++i)
      if (part[i] == FACES)
        g.Write32(queue + i * PACKET + FLAGS, g.Read32(queue + i * PACKET + FLAGS) | NOT_DRAWN);
  const u32 wide = g.Read32(WIDE);
  const bool widescreen = wide == 1 || wide == 2;
  for (std::size_t p = 1; p < PARTS.size(); ++p)
  {
    if (now[p].Empty())
      continue;
    const std::size_t from = p == BOOST && !l.parts[BOOST].given ? ENERGY : p;  // the lightning goes with the meter
    Move m = Effective(l, s_mode, from);
    // (the fork's: the story's speed gauge shown by a game mode, never the story's own, at half its size where it is)
    const bool gauge = PARTS[p] == std::string_view("SPEED_GAUGE") && g.Read32(layout::MODES + 4) >= 0x80000000u;
    // (the fork's Party mode, known by bit 31 of the block's BOOST_OFF_SEATS, which the program sets for it and no
    // seat has (app_step.c): its DISTANCE part a little to the right and a touch lower. The owner, 2026-12-13)
    constexpr float NUDGE_X = 14, NUDGE_Y = 5;
    const bool nudged = PARTS[p] == std::string_view("DISTANCE") && !m.given && [&] {
      const u32 block = g.Read32(layout::MODES + 4);
      return block >= 0x80000000u && block < 0x81800000u && (g.Read32(block + mode::BOOST_OFF_SEATS) & 0x80000000u) != 0;
    }();
    if (!m.given && !gauge && !nudged)
      continue;
    if (gauge)
      m.scale = 0.5f;
    float px = m.px, py = m.py;
    if (!m.has_pivot)
    {
      // (RANK drawn by the AX layout's drawer is elsewhere than its measured place: its box)
      const Pivot at = from == RANK && (g.Read32(layout::MODE_HUD) & mode::hud::HUD_AX) ? Pivot{N, N} : PIVOTS[from];
      const Box& b = s_state.seen[from].Empty() ? s_state.seen[p] : s_state.seen[from];
      px = std::isnan(at.x) ? (b.x0 + b.x1) / 2 : at.x;
      py = std::isnan(at.y) ? (b.y0 + b.y1) / 2 : at.y;
    }
    for (u32 i = 0; i < count; ++i)
    {
      if (part[i] != p)
        continue;
      const u32 a = queue + i * PACKET;
      Packet k{F(g, a + X), F(g, a + Y), static_cast<s16>(g.Read16(a + ROT_Z)), g.Read32(a + FLAGS),
               F(g, a + U0),  F(g, a + V0),  F(g, a + U1), F(g, a + V1), F(g, a + ANCHOR)};
      if (!m.given)   // (the gauge's size alone: its centre stays where it is)
      {
        k.x = px + (k.x - px) * m.scale + (nudged ? NUDGE_X : 0);
        k.y = py + (k.y - py) * m.scale + (nudged ? NUDGE_Y : 0);
      }
      else
        k = Apply(m, px, py, widescreen && (k.flags & SQUEEZED), k);
      if (m.scale != 1)
      {
        g.Write32(a + SCALE_X, std::bit_cast<u32>(F(g, a + SCALE_X) * m.scale));
        g.Write32(a + SCALE_Y, std::bit_cast<u32>(F(g, a + SCALE_Y) * m.scale));
      }
      if (m.to_point && (k.flags & SQUEEZED))
        g.Write32(a + ANCHOR, std::bit_cast<u32>(k.anchor));
      g.Write32(a + X, std::bit_cast<u32>(k.x));
      g.Write32(a + Y, std::bit_cast<u32>(k.y));
      g.Write16(a + ROT_Z, static_cast<u16>(k.rot));
      g.Write32(a + FLAGS, k.flags);
      g.Write32(a + U0, std::bit_cast<u32>(k.u0));
      g.Write32(a + V0, std::bit_cast<u32>(k.v0));
      g.Write32(a + U1, std::bit_cast<u32>(k.u1));
      g.Write32(a + V1, std::bit_cast<u32>(k.v1));
    }
  }
  if (l.log && ++s_state.flushes % 600 == 0)
  {
    std::string line;
    for (std::size_t p = 1; p < PARTS.size(); ++p)
      if (const Box& b = s_state.seen[p]; !b.Empty())
        line += std::format(" {} {:.1f},{:.1f}-{:.1f},{:.1f} centre {:.1f},{:.1f};", PARTS[p], b.x0, b.y0, b.x1, b.y1,
                            (b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2);
    Notice("fzgx: classic HUD boxes (wide {}):{}", wide, line);
  }
}
}  // namespace

Layout FromText(const std::string& text, std::string* why)
{
  why->clear();
  picojson::value v;
  const std::string error = picojson::parse(v, text);
  if (!error.empty() || !v.is<picojson::object>())
  {
    *why = error.empty() ? "not a JSON object" : error;
    return {};
  }
  Layout l;
  for (const auto& [key, value] : v.get<picojson::object>())
  {
    if (key == "log" || key == "about")
    {
      l.log = key == "log" && value.is<bool>() && value.get<bool>();
      continue;
    }
    const auto at = std::find(PARTS.begin() + 1, PARTS.end(), key);
    if (at == PARTS.end() || !value.is<picojson::object>())
    {
      *why = at == PARTS.end() ? "no such part " + key : key + " is not an object";
      return {};
    }
    Move m;
    if (!ReadMove(value.get<picojson::object>(), &m, why))
    {
      *why = key + ": " + *why;
      return {};
    }
    const std::size_t part = at - PARTS.begin();
    if (part == FACES && m.hide)
    {
      // the whole board off: rings, numbers and the 3D heads (their render and copy too)
      l.faces_hidden = true;
      l.any = true;
      continue;
    }
    if (m.hide)
    {
      *why = key + ": only FACES can be hidden";
      return {};
    }
    l.parts[part] = m;
    l.any = true;
  }
  l.any = l.any || l.log;
  return l;
}

const Layout& TheLayout()
{
  static const Layout layout = [] {
    const std::string& path = TheOptions().debug.classic_hud_layout;
    if (path.empty())
      return Layout{};
    std::string text, why;
    if (!ReadFileToString(path, text))
    {
      Warn("fzgx: classic HUD layout: {} cannot be read: nothing moves", path);
      return Layout{};
    }
    Layout l = FromText(text, &why);
    if (!why.empty())
      Warn("fzgx: classic HUD layout: {}: {}: nothing moves", path, why);
    else
    {
      u32 n = 0;
      for (const Move& m : l.parts)
        n += m.given;
      Notice("fzgx: classic HUD layout: {} parts moved{}, from {}", n, l.faces_hidden ? ", the faces board hidden" : "", path);
    }
    return l;
  }();
  return layout;
}

Packet Apply(const Move& m, float px, float py, bool squeezed, const Packet& p)
{
  Packet k = p;
  // a place: the centre (px, py) to (tx, ty), and the squeeze about tx (the anchor), so no division by it
  const float dx = m.to_point ? m.tx - px : squeezed ? m.dx / SQUEEZE : m.dx, dy = m.to_point ? m.ty - py : m.dy;
  if (m.to_point && (p.flags & SQUEEZED))
    k.anchor = m.tx;
  float rx = (p.x - px) * m.scale, ry = (p.y - py) * m.scale;
  if (m.flip_x)
    rx = -rx;
  if (m.flip_y)
    ry = -ry;
  const double t = static_cast<double>(m.angle) * (std::numbers::pi / 180.0);
  const double c = std::cos(t), s = std::sin(t);
  k.x = static_cast<float>(px + rx * c - ry * s + dx);
  k.y = static_cast<float>(py + rx * s + ry * c + dy);
  // the quad: the game turns it by -rot (fn_1_4EDAC's mathutil_mtxA_rotate_z(-rot)); a mirror before it turns the
  // other way, so the packet's own turn changes sign, and the box's side and its texture corners swap
  const s32 units = static_cast<s32>(std::lround(static_cast<double>(m.angle) * (65536.0 / 360.0)));
  const s32 own = m.flip_x != m.flip_y ? -static_cast<s32>(p.rot) : p.rot;
  k.rot = static_cast<s16>(static_cast<u16>(static_cast<u32>(own - units) & 0xFFFF));
  if (m.flip_x)
  {
    k.flags = (k.flags & ~3u) | MirrorAnchor(k.flags & 3);
    std::swap(k.u0, k.u1);
  }
  if (m.flip_y)
  {
    k.flags = (k.flags & ~0xCu) | MirrorAnchor((k.flags >> 2) & 3) << 2;
    std::swap(k.v0, k.v1);
  }
  return k;
}

float ScreenX(const Packet& p, bool widescreen)
{
  return widescreen && (p.flags & SQUEEZED) ? p.anchor + (p.x - p.anchor) * SQUEEZE : p.x;
}

namespace
{
u32 Word(const Layout& l)
{
  return l.any || s_mode_any ? 1 | (l.faces_hidden ? FACES_HIDDEN : 0) : 0;
}
}  // namespace

Move Effective(const Layout& layout, const ModePlaces& places, std::size_t part)
{
  // the mode's part whose packets are this part's: the part itself, else LEADER_GAP's place for the banners (the gap
  // popup is drawn with them)
  const auto place = [&](std::size_t p) {
    Move m;
    m.given = true;
    m.to_point = true;
    m.tx = places[p].x;
    m.ty = places[p].y;
    m.angle = places[p].angle;
    return m;
  };
  if (part >= 1 && part <= places.size() && part != LEADER_GAP && places[part - 1].given)
    return place(part - 1);  // (LEADER_GAP tags no packet of its own: its place is the banners')
  if (part == BANNERS && places[LEADER_GAP - 1].given)
    return place(LEADER_GAP - 1);
  return part < layout.parts.size() ? layout.parts[part] : Move{};
}

namespace
{
// The boxes at rest of the parts that stand on the screen (the measured boxes of PIVOTS' notes; game units before Wide
// Screen's squeeze). LAP_TIMES grows down by a row a lap (to 200: five rows); SKULLS left from 616; TEXT is centred on
// its home whatever its width (a long one's: 240 wide); BOOST is inside ENERGY's.
struct Rest
{
  u32 part;
  float x0, y0, x1, y1;
};
constexpr Rest HOME[] = {{RANK, 275, 24, 366, 100},      {13, 410, 24, 468, 62},         {14, 484, 424, 616, 456},
                         {ENERGY, 480, 24, 617, 62},     {16, 495, 110, 618, 200},       {RACE_TIME, 444, 67, 620, 105},
                         {FACES, 0, 0, 102, 428},        {SPARE, 24, 432, 88, 456},      {SKULLS, 520, 108, 616, 132},
                         {SCORE, 486, 67, 618, 105},     {TEXT, 200, 104, 440, 128}};
static_assert(PARTS[13] == "LAPS" && PARTS[14] == "SPEED" && PARTS[16] == "LAP_TIMES");

// The reserved zones (the owner, 2026-11-19: Now playing's box is one spot that never moves, "Game mode designers must
// design around this"): what the program draws over every race view, in the game's 640 x 480 units at 16:9 (x = 1080ths
// x / 3, y = 1080ths y * 480 / 1080). Now playing: port/native/menu/menu_nowplaying.c mnp_box, 1080ths x 354..754, y
// 24..112. The race chat's feed: menu_social.h MS_RACE_* (native/chatbox), 1080ths x W-551..W-81, y 455..627.
struct Zone
{
  const char* name;
  float x0, y0, x1, y1;
};
constexpr Zone RESERVED[] = {{"Now playing's box", 118, 10.6f, 251.4f, 49.8f},
                             {"the race chat's box", 456.3f, 202.2f, 613, 278.7f}};

// a box through a part's move: its four corners, about the move's pivot (the part's PIVOTS point, else the box's centre)
Box Moved(const Move& m, u32 part, const Box& b)
{
  if (!m.given)
    return b;
  const Pivot at = PIVOTS[part];
  const float px = m.has_pivot ? m.px : std::isnan(at.x) ? (b.x0 + b.x1) / 2 : at.x;
  const float py = m.has_pivot ? m.py : std::isnan(at.y) ? (b.y0 + b.y1) / 2 : at.y;
  Box out;
  for (const float x : {b.x0, b.x1})
    for (const float y : {b.y0, b.y1})
    {
      const Packet k = Apply(m, px, py, false, Packet{x, y, 0, 0, 0, 0, 0, 0});
      out.Add(k.x, k.y);
    }
  return out;
}
}  // namespace

float ClearTop(const Layout& layout, const ModePlaces& places, float half_width, float height, float from)
{
  constexpr float PAD = 4, MIDDLE = 320, FOOT = 480;
  std::vector<Box> boxes;
  std::array<bool, PARTS.size()> done{};
  for (const Rest& r : HOME)
  {
    Box b;
    b.Add(r.x0, r.y0), b.Add(r.x1, r.y1);
    boxes.push_back(Moved(Effective(layout, places, r.part), r.part, b));
    done[r.part] = true;
  }
  // a part a mode places stands where it is placed, but for those that come and go (the story's pictures and digit,
  // the gap popup with the banners, WRONG WAY, FINISH, CHECK)
  for (const u32 p : {3u, 4u, 5u, 6u, 7u, LEADER_GAP, WRONG_WAY, BANNERS, FINISH, CHECK})
    done[p] = true;
  static_assert(PARTS[3] == "DIGIT" && PARTS[4] == "WARNING" && PARTS[7] == "TIME_OVER");
  for (std::size_t p = 1; p <= places.size(); ++p)
    if (places[p - 1].given && !done[p])
    {
      Box b;
      const float x = PIVOTS[p].x, y = PIVOTS[p].y;
      const float cx = std::isnan(x) ? places[p - 1].x : x, cy = std::isnan(y) ? places[p - 1].y : y;
      b.Add(cx - 48, cy - 20), b.Add(cx + 48, cy + 20);
      Move m = Effective(layout, places, p);
      if (std::isnan(x) || std::isnan(y))  // (no point at rest: the box is about its place already)
        m.to_point = false, m.dx = m.dy = 0;
      boxes.push_back(Moved(m, static_cast<u32>(p), b));
    }
  float y = from;
  for (std::size_t round = 0; round <= boxes.size(); ++round)
  {
    float to = y;
    for (const Box& b : boxes)
      if (b.x1 > MIDDLE - half_width - PAD && b.x0 < MIDDLE + half_width + PAD && b.y1 > to - PAD && b.y0 < to + height + PAD)
        to = b.y1 + PAD;
    if (to == y)
      break;
    y = to;
  }
  return y + height <= FOOT ? y : from;
}

float ClearTop(float half_width, float height, float from)
{
  return ClearTop(TheLayout(), s_mode, half_width, height, from);
}

std::vector<std::string> ReservedOverlaps(const Layout& layout, const ModePlaces& places)
{
  std::vector<std::string> out;
  for (std::size_t p = 1; p <= places.size(); ++p)
  {
    if (!places[p - 1].given)
      continue;
    Box b;
    bool home = false;
    for (const Rest& r : HOME)
      if (r.part == p)
        b.Add(r.x0, r.y0), b.Add(r.x1, r.y1), home = true;
    Move m = Effective(layout, places, p);
    const float x = PIVOTS[p].x, y = PIVOTS[p].y;
    if (!home)
    {
      const float cx = std::isnan(x) ? places[p - 1].x : x, cy = std::isnan(y) ? places[p - 1].y : y;
      b.Add(cx - 48, cy - 20), b.Add(cx + 48, cy + 20);
      if (std::isnan(x) || std::isnan(y))  // (no point at rest: the box is about its place already)
        m.to_point = false, m.dx = m.dy = 0;
    }
    const Box at = Moved(m, static_cast<u32>(p), b);
    for (const Zone& z : RESERVED)
      if (at.x1 > z.x0 && at.x0 < z.x1 && at.y1 > z.y0 && at.y0 < z.y1)
        out.push_back(std::format("{} over {}", PARTS[p], z.name));
  }
  return out;
}

void SetMode(const ModePlaces& places)
{
  // a mode's place over a reserved zone: said once a run for each (the part is placed where the mode says: never moved)
  if (places != s_mode)
  {
    static std::vector<std::string> said;
    for (const std::string& o : ReservedOverlaps(TheLayout(), places))
      if (std::find(said.begin(), said.end(), o) == said.end())
      {
        said.push_back(o);
        Notice("fzgx: hud_move: warning: the mode places {} (MODE-REFERENCE.md \"Reserved zones\"): it is drawn there, "
               "under what the program draws in that zone",
               o);
      }
  }
  s_mode = places;
  s_mode_any = std::any_of(places.begin(), places.end(), [](const Place& p) { return p.given; });
}

void Prepare(ModData& data)
{
  data.Write(WINDOW_MOVE, Word(TheLayout()), 4);
}

void Frame(Guest& g)
{
  g.Write32(WINDOW_MOVE, Word(TheLayout()));
}

void Call(Guest& g, u32 op, u32 arg)
{
  if (!AnyMove())
    return;
  switch (op)
  {
  case PUSH:
  case SET:
  case SPRITE:
  {
    u32 part = arg < PARTS.size() ? arg : NONE;
    if (op == SPRITE)
    {
      const u32 step = g.Ram(arg, 0x80) ? g.Read32(arg + SPRITE_STEP) : 0;
      part = step == LIGHTNING_STEP ? BOOST
             : step == WRONG_WAY_STEP || (g.Ram(arg, 0x80) && g.Read32(arg + 8 + IMAGE) == WRONG_WAY_IMAGE) ? WRONG_WAY
                                                                                                             : NONE;
      if (part == NONE && TheLayout().log && !s_state.said && step)
      {
        s_state.said = true;
        Notice("fzgx: classic HUD: a sprite of step {:#010x}, image {:#x}, not a part", step, g.Read32(arg + 8));
      }
    }
    if (op == SET)
    {
      if (!s_state.depth)
        break;  // (a story block outside its drawer's PUSH: none)
      s_state.stack[s_state.depth - 1] = part;
    }
    else if (s_state.depth < s_state.stack.size())
      s_state.stack[s_state.depth++] = part;
    Mark(g);
    break;
  }
  case POP:
    if (s_state.depth)
      --s_state.depth;
    Mark(g);
    break;
  case FLUSH:
    s_state.depth = 0;  // (every part's POP came before the queue is drawn)
    Flush(g);
    break;
  default:
    break;
  }
}
}  // namespace fzgx::hud_move
