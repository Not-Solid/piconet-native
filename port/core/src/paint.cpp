// Any colour for every racer's machine: lifted from the Dolphin fork (dolphin-fzgx Core/FzgxPaint.cpp at
// 5bdc7c640e). The stock texture files come from the host (the extracted game), not from a disc image: files_disc.cpp
// reads them.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "files.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <span>
#include <vector>
#include <format>
#include <optional>

namespace fzgx::paint
{
namespace
{
constexpr u32 BSS = 0x1BA040;           // main.rel's .bss from its header ([0x800030C8])
constexpr u32 CARS = BSS + 0x6D83C;     // the car objects (0x440 each, racer order)
constexpr u32 CAR_SIZE = 0x440;
constexpr u32 RAM = game::RAM;
constexpr u32 RAM_SIZE = 0x1800000;     // the game's 24 MiB
// tests: control block (0x81810000) +536 machines repainted, +540 skipped, +544 the last racer skipped + 1 and why
// (1 no disc, 2 no stock set, 3 no stock copy, 4 bad machine id) in its top byte
constexpr u32 REPORT = table::PAINT_REPORT_AT;

// main.rel .data 0x1F4FC: the machines' folder names under vehicle/, by machine id
constexpr std::array<const char*, 41> MACHINES = {
    "rgaze", "wcat",  "gfox",  "itiger", "fsting", "wgoose", "bfalcon", "dclaw", "gstar", "lwy",   "mwolf",
    "spira", "danc",  "arobin", "bfang", "sphan",  "gpan",   "hspeed",  "sang",  "kmete", "qmete", "tnori",
    "nthun", "wboar", "hhawk", "wwasp",  "mty",    "mhurr",  "cbear",   "bbull", "darks", "fats",  "scarp",
    "pinks", "mgull", "srat",  "smoon",  "prabbit", "gtaxi", "rrock",   "rainp"};

void Put16(u8* p, u16 v)
{
  p[0] = static_cast<u8>(v >> 8);
  p[1] = static_cast<u8>(v);
}

void Put32(u8* p, u32 v)
{
  p[0] = static_cast<u8>(v >> 24);
  p[1] = static_cast<u8>(v >> 16);
  p[2] = static_cast<u8>(v >> 8);
  p[3] = static_cast<u8>(v);
}

double Lum(double r, double g, double b)
{
  return 0.299 * r + 0.587 * g + 0.114 * b;
}

std::array<double, 3> From565(u16 c)
{
  return {((c >> 11) & 31) * 255.0 / 31, ((c >> 5) & 63) * 255.0 / 63, (c & 31) * 255.0 / 31};
}

u16 To565(const std::array<double, 3>& c)
{
  return static_cast<u16>((std::lround(c[0] * 31 / 255) << 11) | (std::lround(c[1] * 63 / 255) << 5) |
                          std::lround(c[2] * 31 / 255));
}

// The paint is where the set's four files differ; it takes the colour, its
// brightness relative to the paint's mean brightness shading it darker or lighter
Bytes Recolor(const Bytes& stock, const std::vector<const Bytes*>& variants, const Rgb& rgb)
{
  const std::vector<Slot> slots = Slots(stock);
  const auto paint = [&](u32 o, u32 unit) {
    return std::ranges::any_of(variants, [&](const Bytes* v) {
      return v->size() >= o + unit && std::memcmp(v->data() + o, stock.data() + o, unit) != 0;
    });
  };
  double sum = 0;
  size_t count = 0;
  for (const Slot& s : slots)
  {
    if (s.format != 14)
      continue;
    for (u32 o = s.start; o + 8 <= s.end; o += 8)
    {
      if (!paint(o, 8))
        continue;
      const auto c0 = From565(Be16(stock.data() + o)), c1 = From565(Be16(stock.data() + o + 2));
      sum += Lum(c0[0], c0[1], c0[2]) + Lum(c1[0], c1[1], c1[2]);
      count += 2;
    }
  }
  const double mean = count ? sum / count : 128.0;
  const std::array<double, 3> target = {double(rgb.r), double(rgb.g), double(rgb.b)};
  const auto shade = [&](const std::array<double, 3>& c) {
    const double t = std::clamp(0.5 * Lum(c[0], c[1], c[2]) / std::max(mean, 1.0), 0.0, 1.0);
    std::array<double, 3> out;
    for (int i = 0; i < 3; ++i)
      out[i] = t < 0.5 ? target[i] * 2 * t : target[i] + (255 - target[i]) * (2 * t - 1);
    return out;
  };
  Bytes out = stock;
  for (const Slot& s : slots)
  {
    if (s.format == 14)  // CMPR: 8-byte blocks, two RGB565 colours and 2-bit indices
    {
      for (u32 o = s.start; o + 8 <= s.end; o += 8)
      {
        if (!paint(o, 8))
          continue;
        const u16 c0 = Be16(stock.data() + o), c1 = Be16(stock.data() + o + 2);
        u32 idx = Be32(stock.data() + o + 4);
        u16 n0 = To565(shade(From565(c0))), n1 = To565(shade(From565(c1)));
        if (c0 > c1)  // four opaque colours: needs n0 > n1
        {
          if (n0 < n1)
          {
            std::swap(n0, n1);
            idx ^= 0x55555555;
          }
          else if (n0 == n1)
          {
            idx = 0;
          }
        }
        else if (n0 > n1)  // three colours and transparent: needs n0 <= n1
        {
          std::swap(n0, n1);
          u32 remapped = 0;
          for (int b = 0; b < 32; b += 2)
          {
            const u32 v = (idx >> b) & 3;
            remapped |= (v < 2 ? v ^ 1 : v) << b;
          }
          idx = remapped;
        }
        Put16(out.data() + o, n0);
        Put16(out.data() + o + 2, n1);
        Put32(out.data() + o + 4, idx);
      }
    }
    else if (s.format == 5)  // RGB5A3
    {
      for (u32 o = s.start; o + 2 <= s.end; o += 2)
      {
        if (!paint(o, 2))
          continue;
        u16 v = Be16(stock.data() + o);
        if (v & 0x8000)  // opaque RGB555
        {
          const auto c = shade({((v >> 10) & 31) * 255.0 / 31, ((v >> 5) & 31) * 255.0 / 31, (v & 31) * 255.0 / 31});
          v = static_cast<u16>(0x8000 | (std::lround(c[0] * 31 / 255) << 10) | (std::lround(c[1] * 31 / 255) << 5) |
                               std::lround(c[2] * 31 / 255));
        }
        else  // ARGB3444: keep alpha
        {
          const u16 a = (v >> 12) & 7;
          const auto c = shade({((v >> 8) & 15) * 17.0, ((v >> 4) & 15) * 17.0, (v & 15) * 17.0});
          v = static_cast<u16>((a << 12) | (std::lround(c[0] / 17) << 8) | (std::lround(c[1] / 17) << 4) |
                               std::lround(c[2] / 17));
        }
        Put16(out.data() + o, v);
      }
    }
  }
  return out;
}

std::vector<const Bytes*> Others(const std::array<Bytes, 4>& set, int k)
{
  std::vector<const Bytes*> others;
  for (int i = 0; i < 4; ++i)
  {
    if (i != k)
      others.push_back(&set[i]);
  }
  return others;
}

// PaintMachines' steps, in its order.

// A machine's four stock texture files, by machine id and whether it is the local seat's main set.
using Sets = std::map<std::pair<u8, bool>, std::array<Bytes, 4>>;

// A set's file as it stands loaded in memory.
struct Copy
{
  u32 at;
  u8 machine;
  bool main;
  int variant;
  bool used = false;
};

// Every racer's machine id, and the stock sets of those machines as the disc has them.
Sets StockSets(Guest& g, u32 cars, int main_racer, std::array<u8, 30>& machine)
{
  // the stock sets of the racers' machines: opponent sets for everyone, the main set for the local seat
  std::map<std::pair<u8, bool>, std::array<Bytes, 4>> sets;
  for (int racer = 0; racer < 30; ++racer)
  {
    machine[racer] = g.Read8(cars + racer * CAR_SIZE + 0x328);
    if (machine[racer] >= MACHINES.size())
      continue;
    for (const bool main : {false, racer == main_racer})
    {
      const auto key = std::make_pair(machine[racer], main);
      if (sets.contains(key))
        continue;
      if (auto set = ReadSet(MACHINES[machine[racer]], main))
        sets.emplace(key, std::move(*set));
    }
  }
  return sets;
}

// Where those files stand loaded: every loaded copy of those sets, in one pass over the memory (copies start
// 32-aligned), a block taken for a copy's start only when its first 32 bytes are a set file's. The pass reads the
// memory in place (no copy of it) and asks a sorted list of the files' first 8 bytes before the map of their first 32
// (24 MiB a race, 786432 blocks: the map's look-up of every block made the race's paint at step 6 some 20 ms
// natively, RBPERF.md); the copies found, and their order, are the same.
std::vector<Copy> LoadedCopies(const u8* ram, std::size_t size, const Sets& sets)
{
  std::map<std::array<u8, 32>, std::vector<std::pair<std::pair<u8, bool>, int>>> heads;
  std::vector<u64> firsts;
  for (const auto& [key, set] : sets)
  {
    for (int k = 0; k < 4; ++k)
    {
      if (set[k].size() >= 32)
      {
        std::array<u8, 32> head;
        std::memcpy(head.data(), set[k].data(), 32);
        heads[head].emplace_back(key, k);
        u64 first;
        std::memcpy(&first, head.data(), 8);
        firsts.push_back(first);
      }
    }
  }
  std::sort(firsts.begin(), firsts.end());
  firsts.erase(std::unique(firsts.begin(), firsts.end()), firsts.end());
  std::vector<Copy> copies;
  std::array<u8, 32> head;
  for (std::size_t at = 0; at + 32 <= size; at += 32)
  {
    u64 first;
    std::memcpy(&first, ram + at, 8);
    if (!std::binary_search(firsts.begin(), firsts.end(), first))
      continue;
    std::memcpy(head.data(), ram + at, 32);
    const auto it = heads.find(head);
    if (it == heads.end())
      continue;
    for (const auto& [key, k] : it->second)
    {
      const Bytes& f = sets.at(key)[k];
      if (at + f.size() <= size && std::memcmp(ram + at, f.data(), f.size()) == 0)
      {
        copies.push_back({static_cast<u32>(at), key.first, key.second, k});
        break;
      }
    }
  }
  return copies;
}

// Which loaded copy is each wanted racer's own (-1: none found).
std::array<int, 30> OwnCopies(Guest& g, u32 cars, int main_racer, const std::array<u8, 30>& machine,
                              std::vector<Copy>& copies, const auto& wants)
{
  // a racer's opponent model (car +0x330) holds at +0x68 the copy loaded after the racer's own (the copies are
  // loaded in the models' order); the last racer's points past them, and gets its machine's one copy left
  std::array<int, 30> own;
  own.fill(-1);
  std::vector<int> unresolved;
  for (int racer = 0; racer < 30; ++racer)
  {
    if (!wants(racer) || racer == main_racer || machine[racer] >= MACHINES.size())
      continue;
    const u32 model = g.Read32(cars + racer * CAR_SIZE + 0x330);
    const u32 next = model >= RAM && model < RAM + RAM_SIZE - 0x70 ? g.Read32(model + 0x68) : 0;
    const auto it = std::ranges::find_if(copies, [&](const Copy& c) { return !c.main && c.at + RAM == next; });
    int i = -1;
    if (it != copies.end())
    {
      for (int j = static_cast<int>(it - copies.begin()) - 1; j >= 0 && i < 0; --j)
      {
        if (!copies[j].main)
          i = j;
      }
    }
    if (i >= 0 && copies[i].machine == machine[racer] && !copies[i].used)
    {
      own[racer] = i;
      copies[i].used = true;
    }
    else
    {
      unresolved.push_back(racer);
    }
  }
  for (const int racer : unresolved)
  {
    std::vector<int> left;
    for (int j = 0; j < static_cast<int>(copies.size()); ++j)
    {
      if (!copies[j].main && !copies[j].used && copies[j].machine == machine[racer])
        left.push_back(j);
    }
    if (left.size() == 1)
    {
      own[racer] = left[0];
      copies[left[0]].used = true;
    }
  }
  if (main_racer >= 0 && main_racer < 30 && wants(main_racer))
  {
    const auto it = std::ranges::find_if(copies, [&](const Copy& c) { return c.main && c.machine == machine[main_racer]; });
    if (it != copies.end())
      own[main_racer] = static_cast<int>(it - copies.begin());
  }
  return own;
}

// Each wanted racer's copy repainted, or replaced by a stock file; the counts to the log and the mod.
void Repaint(Guest& g, const std::array<std::optional<Rgb>, 30>& colors, const std::array<int, 30>& stock,
             const Sets& sets, const std::vector<Copy>& copies, const std::array<int, 30>& own, const auto& wants)
{
  int painted = 0, skipped = 0;
  for (int racer = 0; racer < 30; ++racer)
  {
    if (!wants(racer))
      continue;
    if (own[racer] < 0)
    {
      Warn("fzgx: colours: racer {}: no copy of its own found", racer);
      g.Write32(REPORT + 8, 3u << 24 | (racer + 1));
      ++skipped;
      continue;
    }
    const Copy& c = copies[own[racer]];
    const auto& set = sets.at({c.machine, c.main});
    if (stock[racer] >= 0 && stock[racer] < 4)
    {
      // a stock colour: that stock file in place of the one loaded (the same size: the set's four files are alike)
      const Bytes& want = set[stock[racer]];
      if (want.size() != set[c.variant].size())
      {
        Warn("fzgx: colours: racer {}: stock colour {} is not the loaded file's size", racer, stock[racer]);
        ++skipped;
        continue;
      }
      if (stock[racer] != c.variant)
        g.CopyTo(RAM + c.at, want.data(), want.size());
      ++painted;
      continue;
    }
    const Bytes out = Recolor(set[c.variant], Others(set, c.variant), *colors[racer]);
    g.CopyTo(RAM + c.at, out.data(), out.size());
    ++painted;
  }
  Notice("fzgx: colours: {} machines repainted, {} skipped ({} copies loaded)", painted, skipped,
                 copies.size());
  g.Write32(REPORT, static_cast<u32>(painted));
  g.Write32(REPORT + 4, static_cast<u32>(skipped));
}
}  // namespace

bool PaintMachines(Guest& g,
                   const std::array<std::optional<Rgb>, 30>& colors, const std::array<int, 30>& stock,
                   int main_racer, bool whole)
{
  const auto wants = [&](int racer) { return colors[racer].has_value() || (stock[racer] >= 0 && stock[racer] < 4); };
  const u8* ram = g.Ram(RAM, RAM_SIZE);  // (read in place: nothing writes it before LoadedCopies is done)
  if (ram == nullptr)
    return false;  // (a host with less main memory than the game's: no race runs on it)
  const u32 module = g.Read32(game::MODULE_LIST);
  const u32 cars = g.Read32(module + CARS);

  std::array<u8, 30> machine{};
  const Sets sets = StockSets(g, cars, main_racer, machine);
  std::vector<Copy> copies = LoadedCopies(ram, RAM_SIZE, sets);
  const std::array<int, 30> own = OwnCopies(g, cars, main_racer, machine, copies, wants);
  if (whole)
  {
    for (int racer = 0; racer < 30; ++racer)
    {
      if (wants(racer) && own[racer] < 0)
        return false;
    }
  }
  Repaint(g, colors, stock, sets, copies, own, wants);
  return true;
}

// The one car (the native Garage's stand and its live swap): one car object's copy, not the race's 30. The copy is
// found as LoadedCopies finds a racer's (a whole stock file, 32-byte aligned) and painted as Repaint paints one
// (Recolor of the copy's own stock file, or a stock file in its place); PaintMachines above is unchanged.
std::optional<CarCopy> FindCarCopy(const u8* mem, size_t size, const std::array<Bytes, 4>& main,
                                   const std::array<Bytes, 4>& opponent)
{
  const Sets sets = {{{0, true}, main}, {{0, false}, opponent}};
  const std::vector<Copy> copies = LoadedCopies(mem, size, sets);
  if (copies.empty())
    return std::nullopt;
  return CarCopy{copies[0].at, copies[0].main, copies[0].variant};
}

bool PaintCarCopy(u8* at, const std::array<Bytes, 4>& set, int variant, const std::optional<Rgb>& rgb, int stock)
{
  if (variant < 0 || variant > 3)
    return false;
  if (stock >= 0 && stock < 4)
  {
    if (set[stock].size() != set[variant].size())
      return false;
    std::memcpy(at, set[stock].data(), set[stock].size());
    return true;
  }
  if (!rgb)
    return false;
  const Bytes out = Recolor(set[variant], Others(set, variant), *rgb);
  std::memcpy(at, out.data(), out.size());
  return true;
}

// StockSwatches' steps, as the launcher's (MachinePaint.Of's painted textures, AvTpl's level 0 decoded by
// GxTextureDecoder, MachinePaint.StockSwatches and Dominant).
namespace
{
using Rgba = std::vector<u8>;  // w x h texels, R G B A

u8 Expand5(int v)
{
  return static_cast<u8>((v << 3) | (v >> 2));
}

// level 0 of a CMPR (14) or RGB5A3 (5) texture at data[o]: 8x8 tiles of four 4x4 blocks, or 4x4 tiles of texels
bool DecodeLevel0(const Bytes& data, u32 format, u32 o, int w, int h, Rgba* out)
{
  const int tw = format == 14 ? 8 : 4, tiles_x = (w + tw - 1) / tw, tiles_y = (h + tw - 1) / tw;
  const size_t size = size_t(tiles_x) * tiles_y * 32;
  if (o + size > data.size())
    return false;
  out->assign(size_t(w) * h * 4, 0);
  const auto set = [&](int x, int y, u8 r, u8 g, u8 b, u8 a) {
    if (x >= w || y >= h)
      return;
    u8* p = out->data() + (size_t(y) * w + x) * 4;
    p[0] = r, p[1] = g, p[2] = b, p[3] = a;
  };
  const u8* src = data.data() + o;
  for (int ty = 0; ty < tiles_y; ++ty)
    for (int tx = 0; tx < tiles_x; ++tx, src += 32)
    {
      if (format == 14)
      {
        for (int block = 0; block < 4; ++block)
        {
          const u8* bl = src + block * 8;
          const u16 c0 = Be16(bl), c1 = Be16(bl + 2);
          const auto rgb = [](u16 v) {
            return std::array<u8, 3>{Expand5((v >> 11) & 31), static_cast<u8>((((v >> 5) & 63) << 2) | (((v >> 5) & 63) >> 4)),
                                     Expand5(v & 31)};
          };
          const auto a0 = rgb(c0), a1 = rgb(c1);
          std::array<std::array<u8, 4>, 4> pal{};
          const auto mix = [&](int wa, int wb, int i) { return static_cast<u8>((a0[i] * wa + a1[i] * wb) / 8); };
          pal[0] = {a0[0], a0[1], a0[2], 255};
          pal[1] = {a1[0], a1[1], a1[2], 255};
          if (c0 > c1)  // the hardware's 3/8 and 5/8
          {
            pal[2] = {mix(5, 3, 0), mix(5, 3, 1), mix(5, 3, 2), 255};
            pal[3] = {mix(3, 5, 0), mix(3, 5, 1), mix(3, 5, 2), 255};
          }
          else
          {
            pal[2] = {mix(4, 4, 0), mix(4, 4, 1), mix(4, 4, 2), 255};
            pal[3] = {0, 0, 0, 0};
          }
          for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 4; ++col)
            {
              const auto& c = pal[(bl[4 + row] >> (6 - 2 * col)) & 3];
              set(tx * 8 + (block % 2) * 4 + col, ty * 8 + (block / 2) * 4 + row, c[0], c[1], c[2], c[3]);
            }
        }
      }
      else
      {
        for (int i = 0; i < 16; ++i)
        {
          const u16 v = Be16(src + 2 * i);
          const int x = tx * 4 + i % 4, y = ty * 4 + i / 4;
          if (v & 0x8000)
            set(x, y, Expand5((v >> 10) & 31), Expand5((v >> 5) & 31), Expand5(v & 31), 255);
          else
          {
            const int a = (v >> 12) & 7;
            set(x, y, static_cast<u8>(((v >> 8) & 15) * 17), static_cast<u8>(((v >> 4) & 15) * 17),
                static_cast<u8>((v & 15) * 17), static_cast<u8>((a << 5) | (a << 2) | (a >> 1)));
          }
        }
      }
    }
  return true;
}

// the colour most of the texels have: bins by hue (12) and saturation and brightness (three steps each, greys by
// brightness alone); the fullest bin with half its neighbours' share wins, its texels' mean lit to ~220 at its
// strongest channel
Rgb Dominant(const std::vector<std::array<u8, 3>>& texels)
{
  const auto bin = [](int r, int g, int b) {
    const double R = r / 255.0, G = g / 255.0, B = b / 255.0, mx = std::max({R, G, B}), mn = std::min({R, G, B}),
                 d = mx - mn;
    double hue = d == 0 ? 0 : mx == R ? 60 * std::fmod((G - B) / d, 6.0) : mx == G ? 60 * ((B - R) / d + 2) : 60 * ((R - G) / d + 4);
    if (hue < 0)
      hue += 360;
    const double s = mx == 0 ? 0 : d / mx;
    const int value = std::min(2, static_cast<int>(mx * 3));
    return s < 0.2 ? 200 + value : static_cast<int>(hue / 30) % 12 * 9 + std::min(2, static_cast<int>((s - 0.2) / 0.8 * 3)) * 3 + value;
  };
  struct Bin
  {
    int count = 0;
    double r = 0, g = 0, b = 0;
  };
  std::map<int, Bin> bins;
  std::vector<int> order;  // first seen first (the launcher's dictionary order, for ties)
  for (const auto& t : texels)
  {
    const int key = bin(t[0], t[1], t[2]);
    auto [it, fresh] = bins.try_emplace(key);
    if (fresh)
      order.push_back(key);
    it->second.count++, it->second.r += t[0], it->second.g += t[1], it->second.b += t[2];
  }
  const auto weight = [&](int key) {
    double w = bins[key].count;
    if (key < 200)
      for (int d : {-1, 1, -3, 3})
      {
        const int n = key + d;
        const auto it = bins.find(n);
        if (n / 9 == key / 9 && it != bins.end())
          w += it->second.count / 2.0;
      }
    return w;
  };
  int best = order[0];
  double best_w = weight(best);
  for (int key : order)
    if (const double w = weight(key); w > best_w)
      best = key, best_w = w;
  const Bin& b = bins[best];
  const double r = b.r / b.count, g = b.g / b.count, bl = b.b / b.count;
  const double gain = std::clamp(220 / std::max(1.0, std::max({r, g, bl})), 1.0, 3.0);
  return Rgb{static_cast<u8>(std::min(255.0, r * gain)), static_cast<u8>(std::min(255.0, g * gain)),
             static_cast<u8>(std::min(255.0, bl * gain))};
}
}  // namespace

std::optional<std::array<Rgb, 4>> StockSwatches(const std::array<Bytes, 4>& set)
{
  for (const Bytes& f : set)
    if (f.size() != set[0].size() || f.size() < 4)
      return std::nullopt;
  const Bytes& d = set[0];
  // the texture entries: format, offset, width, height, levels; a texture is painted where a CMPR block or an RGB5A3
  // texel differs in any of its levels (its slot: to the next texture's data)
  struct Tex
  {
    u32 format, offset;
    int w, h;
  };
  std::vector<Tex> painted;
  for (const Slot& s : Slots(d))
  {
    const u32 unit = s.format == 14 ? 8 : s.format == 5 ? 2 : 0;
    if (!unit)
      continue;
    bool differs = false;
    for (u32 o = s.start; o + unit <= s.end && !differs; o += unit)
      for (int k = 1; k < 4 && !differs; ++k)
        differs = std::memcmp(set[k].data() + o, d.data() + o, unit) != 0;
    if (!differs)
      continue;
    const u32 n = Be32(d.data());
    for (u32 i = 0; i < n && 4 + i * 16 + 16 <= d.size(); ++i)
    {
      const u8* e = d.data() + 4 + i * 16;
      if (Be32(e + 4) == s.start && Be16(e + 12) != 0)
        painted.push_back({s.format, s.start, Be16(e + 8), Be16(e + 10)});
    }
  }
  std::array<std::vector<std::array<u8, 3>>, 4> paint;
  for (const Tex& t : painted)
  {
    std::array<Rgba, 4> px;
    for (int k = 0; k < 4; ++k)
      if (!DecodeLevel0(set[k], t.format, t.offset, t.w, t.h, &px[k]))
        return std::nullopt;
    for (size_t i = 0; i + 3 < px[0].size(); i += 4)
    {
      // see-through texels show nothing; paint is where any of the four differs
      if (px[0][i + 3] < 128)
        continue;
      bool same = true;
      for (int k = 1; k < 4 && same; ++k)
        same = px[k][i] == px[0][i] && px[k][i + 1] == px[0][i + 1] && px[k][i + 2] == px[0][i + 2];
      if (same)
        continue;
      for (int k = 0; k < 4; ++k)
        paint[k].push_back({px[k][i], px[k][i + 1], px[k][i + 2]});
    }
  }
  if (paint[0].empty())
    return std::nullopt;
  std::array<Rgb, 4> out;
  for (int k = 0; k < 4; ++k)
    out[k] = Dominant(paint[k]);
  return out;
}

bool ReadMachineSets(int machine, std::array<Bytes, 4>* main, std::array<Bytes, 4>* opponent)
{
  if (machine < 0 || machine >= static_cast<int>(MACHINES.size()))
    return false;
  auto m = ReadSet(MACHINES[machine], true), o = ReadSet(MACHINES[machine], false);
  if (!m || !o)
    return false;
  *main = std::move(*m), *opponent = std::move(*o);
  return true;
}
}  // namespace fzgx::paint
