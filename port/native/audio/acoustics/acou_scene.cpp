// acou_scene.cpp: the acoustic scene of a course (acou_scene.h). Layouts as the research notes and our own readers
// give them: the course file (fzgx-docs research/course-file.md, track-segments.md; port/native/mods/src/coli.cpp),
// the model file (port/core/src/minimap.cpp's strip reader, the renderer's lib/fzr/material.hpp mesh fields), the
// segment frames as the game builds them (fn_1_18214, as fzgx-tools' ColiTrack.cs describes it).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "acou_scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <unordered_map>

namespace acou
{
float len(V3 a) { return std::sqrt(dot(a, a)); }
V3 norm(V3 a)
{
  const float l = len(a);
  return l > 0 ? a * (1 / l) : V3{0, 1, 0};
}

bool Unpack(const std::vector<uint8_t>& packed, std::vector<uint8_t>* result)
{
  constexpr std::size_t RING = 4096, START = 4078, HEADER = 8;
  if (packed.size() < HEADER)
    return false;
  const auto le = [&](std::size_t i) {
    return uint32_t(packed[i]) | uint32_t(packed[i + 1]) << 8 | uint32_t(packed[i + 2]) << 16 |
           uint32_t(packed[i + 3]) << 24;
  };
  const std::size_t size = le(4);
  if (size > (128u << 20))
    return false;
  std::vector<uint8_t> out;
  out.reserve(size);
  std::array<uint8_t, RING> ring{};
  std::size_t at = START, in = HEADER;
  uint32_t flags = 0;
  while (in < packed.size() && out.size() < size)
  {
    flags >>= 1;
    if ((flags & 0x100) == 0)
      flags = packed[in++] | 0xFF00u;
    if (in >= packed.size())
      break;
    if (flags & 1)
      out.push_back(ring[at++ % RING] = packed[in++]);
    else
    {
      if (in + 1 >= packed.size())
        return false;
      const std::size_t from = ((packed[in + 1] & 0xF0u) << 4) | packed[in], count = (packed[in + 1] & 15u) + 3;
      in += 2;
      for (std::size_t i = 0; i < count && out.size() < size; ++i)
        out.push_back(ring[at++ % RING] = ring[(from + i) % RING]);
    }
  }
  if (out.size() != size)
    return false;
  *result = std::move(out);
  return true;
}

namespace
{
// ---- big-endian reads that never pass the end (0 past it, `ok` false) ----
struct Bytes
{
  const std::vector<uint8_t>& d;
  bool ok = true;
  bool has(std::size_t at, std::size_t n) const { return at <= d.size() && d.size() - at >= n; }
  uint32_t u32(std::size_t at)
  {
    if (!has(at, 4))
      return ok = false, 0;
    return uint32_t(d[at]) << 24 | uint32_t(d[at + 1]) << 16 | uint32_t(d[at + 2]) << 8 | d[at + 3];
  }
  uint16_t u16(std::size_t at)
  {
    if (!has(at, 2))
      return ok = false, 0;
    return uint16_t(d[at] << 8 | d[at + 1]);
  }
  uint8_t u8(std::size_t at)
  {
    if (!has(at, 1))
      return ok = false, 0;
    return d[at];
  }
  float f(std::size_t at)
  {
    const uint32_t v = u32(at);
    float x;
    std::memcpy(&x, &v, 4);
    return std::isfinite(x) ? x : 0.f;
  }
  V3 v3(std::size_t at) { return {f(at), f(at + 4), f(at + 8)}; }
  std::string str(std::size_t at)
  {
    std::string s;
    while (at < d.size() && d[at] && s.size() < 128)
      s += char(d[at++]);
    return s;
  }
};

// ---- a 3x4 transform for column vectors: p' = R p + t ----
struct M34
{
  float m[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
  V3 apply(V3 p) const
  {
    return {m[0][0] * p.x + m[0][1] * p.y + m[0][2] * p.z + m[0][3],
            m[1][0] * p.x + m[1][1] * p.y + m[1][2] * p.z + m[1][3],
            m[2][0] * p.x + m[2][1] * p.y + m[2][2] * p.z + m[2][3]};
  }
  V3 dir(V3 p) const
  {
    return {m[0][0] * p.x + m[0][1] * p.y + m[0][2] * p.z, m[1][0] * p.x + m[1][1] * p.y + m[1][2] * p.z,
            m[2][0] * p.x + m[2][1] * p.y + m[2][2] * p.z};
  }
  V3 origin() const { return {m[0][3], m[1][3], m[2][3]}; }
};
M34 mul(const M34& a, const M34& b)  // a then applied after b: (a b) p = a (b p)
{
  M34 r;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 4; ++j)
    {
      float s = j == 3 ? a.m[i][3] : 0;
      for (int k = 0; k < 3; ++k)
        s += a.m[i][k] * b.m[k][j];
      r.m[i][j] = s;
    }
  return r;
}
// T Rz Ry Rx S (the game's placement and segment order: scale, then X, Y, Z, then translation)
M34 trs(V3 t, V3 rad, V3 s)
{
  const float cx = std::cos(rad.x), sx = std::sin(rad.x), cy = std::cos(rad.y), sy = std::sin(rad.y),
              cz = std::cos(rad.z), sz = std::sin(rad.z);
  M34 rx, ry, rz, sc, tr;
  rx.m[1][1] = cx, rx.m[1][2] = -sx, rx.m[2][1] = sx, rx.m[2][2] = cx;
  ry.m[0][0] = cy, ry.m[0][2] = sy, ry.m[2][0] = -sy, ry.m[2][2] = cy;
  rz.m[0][0] = cz, rz.m[0][1] = -sz, rz.m[1][0] = sz, rz.m[1][1] = cz;
  sc.m[0][0] = s.x, sc.m[1][1] = s.y, sc.m[2][2] = s.z;
  tr.m[0][3] = t.x, tr.m[1][3] = t.y, tr.m[2][3] = t.z;
  return mul(tr, mul(rz, mul(ry, mul(rx, sc))));
}

// ---- the track ----
struct Key
{
  uint32_t mode;
  float t, v, tin, tout;
};
struct Seg
{
  uint8_t kind = 0, prop = 0, perim = 0, pipe = 0;
  std::array<std::vector<Key>, 9> curve;
  V3 fs, fr, fp;
  float rail_l = 0, rail_r = 0;
  std::vector<Seg> kids;
  bool embedded() const { return kind == 0; }
  bool open_tube() const
  {
    for (const Seg& k : kids)
      if (k.embedded() && (k.prop & 0xC0))
        return true;
    return false;
  }
};
float eval(const std::vector<Key>& keys, float t, float fallback)
{
  if (keys.empty())
    return fallback;
  if (t <= keys.front().t)
    return keys.front().v;
  if (t >= keys.back().t)
    return keys.back().v;
  std::size_t i = 0;
  while (keys[i + 1].t < t)
    ++i;
  const Key &a = keys[i], &b = keys[i + 1];
  const float span = b.t - a.t, u = span > 0 ? (t - a.t) / span : 0;
  if (a.mode == 0)
    return a.v;
  if (a.mode == 1)
    return a.v + (b.v - a.v) * u;
  const float u2 = u * u, u3 = u2 * u;
  return (2 * u3 - 3 * u2 + 1) * a.v + (u3 - 2 * u2 + u) * a.tout * span + (-2 * u3 + 3 * u2) * b.v +
         (u3 - u2) * b.tin * span;
}
struct Frame
{
  const Seg* seg;
  M34 pose;  // rotation + translation, no scale
  V3 scale;
};
constexpr float DEG = 3.14159265358979f / 180;
Frame child_frame(const Frame& parent, const Seg& s, float t)
{
  const V3 sc{eval(s.curve[0], t, s.fs.x), eval(s.curve[1], t, s.fs.y), eval(s.curve[2], t, s.fs.z)};
  const V3 rot{eval(s.curve[3], t, s.fr.x) * DEG, eval(s.curve[4], t, s.fr.y) * DEG, eval(s.curve[5], t, s.fr.z) * DEG};
  const V3 pos{eval(s.curve[6], t, s.fp.x) * parent.scale.x, eval(s.curve[7], t, s.fp.y) * parent.scale.y,
               eval(s.curve[8], t, s.fp.z) * parent.scale.z};
  return {&s, mul(parent.pose, trs(pos, rot, {1, 1, 1})), {parent.scale.x * sc.x, parent.scale.y * sc.y, parent.scale.z * sc.z}};
}
void leaves(const Frame& f, float t, std::vector<Frame>& out)
{
  bool any = false;
  for (const Seg& k : f.seg->kids)
    if (!k.embedded())
    {
      any = true;
      leaves(child_frame(f, k, t), t, out);
    }
  if (!any)
    out.push_back(f);
}
std::vector<Frame> frames_at(const Seg& root, float t)
{
  Frame top{&root, M34{}, {1, 1, 1}};
  std::vector<Frame> out;
  leaves(child_frame(top, root, t), t, out);
  return out;
}

bool read_seg(Bytes& b, std::size_t at, int depth, Seg& s)
{
  if (depth > 16 || !b.has(at, 0x50) || at == 0)
    return false;
  s.kind = b.u8(at), s.prop = b.u8(at + 1), s.perim = b.u8(at + 2), s.pipe = b.u8(at + 3);
  const uint32_t curves = b.u32(at + 4), nkids = b.u32(at + 0xC), kids = b.u32(at + 0x10);
  s.fs = b.v3(at + 0x14), s.fr = b.v3(at + 0x20), s.fp = b.v3(at + 0x2C);
  s.rail_r = b.f(at + 0x3C), s.rail_l = b.f(at + 0x40);
  if (curves)
    for (int i = 0; i < 9; ++i)
    {
      const uint32_t n = b.u32(curves + 4 * i), p = b.u32(curves + 36 + 4 * i);
      if (n > 100000 || !b.has(p, std::size_t(n) * 0x14))
        return false;
      for (uint32_t k = 0; k < n; ++k)
        s.curve[i].push_back({b.u32(p + 0x14 * k), b.f(p + 0x14 * k + 4), b.f(p + 0x14 * k + 8),
                              b.f(p + 0x14 * k + 12), b.f(p + 0x14 * k + 16)});
    }
  if (nkids > 64)
    return false;
  s.kids.resize(nkids);
  for (uint32_t k = 0; k < nkids; ++k)
    if (!read_seg(b, kids + 0x50 * k, depth + 1, s.kids[k]))
      return false;
  return b.ok;
}

struct Checkpoint
{
  float t0, t1, d0, d1, width;
  V3 o0, o1;
};
struct TrackNode
{
  int root;
  std::vector<Checkpoint> cps;
};

// ---- the model files ----
struct ModelRef
{
  const ModelFile* file = nullptr;
  std::size_t at = 0;
};
constexpr uint32_t GCMF = 0x47434D46;
constexpr uint32_t MATRIX_INDEX = 0x1, POSITION = 0x200, NORMAL = 0x400, COLOUR = 0x800, UV0 = 0x2000, UV1 = 0x4000,
                   UV2 = 0x8000, NBT = 0x02000000;
constexpr uint32_t KNOWN = MATRIX_INDEX | POSITION | NORMAL | COLOUR | UV0 | UV1 | UV2 | NBT;

// one mesh's strips (local coordinates) into `out`; false: a layout this reader does not know
bool read_mesh(Bytes& b, std::size_t& at, bool shorts, std::vector<V3>& out_tris)
{
  const std::size_t start = at;
  const uint8_t groups = b.u8(start + 0x13);
  const uint32_t flags = b.u32(start + 0x1C);
  std::array<uint32_t, 4> sizes{b.u32(start + 0x28), b.u32(start + 0x2C), 0, 0};
  std::size_t c = start + 0x60;
  if ((flags & ~KNOWN) != 0 || (flags & POSITION) == 0 || !b.ok)
    return false;
  const auto num = [&](std::size_t& p) -> float {
    if (shorts)
    {
      const float v = int16_t(b.u16(p)) / 8191.0f;
      p += 2;
      return v;
    }
    const float v = b.f(p);
    p += 4;
    return v;
  };
  for (int g = 0; g < 4 && b.ok; ++g)
  {
    if (g == 2)
    {
      if ((groups & 0x0F) != 0x0F)
        break;
      sizes[2] = b.u32(c + 8), sizes[3] = b.u32(c + 12);
      c += 0x20;
    }
    if ((groups & (1 << g)) == 0)
      continue;
    const std::size_t end = c + sizes[g];
    if (end > b.d.size())
      return false;
    c += 1;
    while (b.ok && c < end)
    {
      const uint8_t cmd = b.u8(c++);
      if (cmd == 0)
        break;
      if (cmd != 0x98 && cmd != 0x99)
        return false;
      const uint16_t n = b.u16(c);
      c += 2;
      std::vector<V3> strip(n);
      for (uint16_t v = 0; v < n && b.ok; ++v)
      {
        if (flags & MATRIX_INDEX)
          c += 1;
        strip[v].x = num(c), strip[v].y = num(c), strip[v].z = num(c);
        if (flags & NORMAL)
          c += shorts ? 6 : 12;
        if (flags & NBT)
          c += 36;
        if (flags & COLOUR)
          c += 4;
        for (uint32_t uv : {UV0, UV1, UV2})
          if (flags & uv)
            c += shorts ? 4 : 8;
      }
      for (int k = 0; k + 2 < n; ++k)
        out_tris.insert(out_tris.end(), {strip[k], strip[k + 1], strip[k + 2]});
    }
    c = end;
  }
  at = c;
  return b.ok;
}

struct ModelTris
{
  std::vector<V3> body;  // triangles (3 corners each), local
  V3 centre;
  float radius = 0;
  int skinned = 0, glow = 0, unknown = 0, meshes_body = 0;
};
ModelTris read_model(const ModelRef& r)
{
  ModelTris m;
  Bytes b{r.file->data};
  const std::size_t s = r.at;
  if (b.u32(s) != GCMF)
  {
    m.unknown = 1;
    return m;
  }
  const uint32_t attrs = b.u32(s + 4);
  m.centre = b.v3(s + 8), m.radius = b.f(s + 0x14);
  const uint32_t opaque = b.u16(s + 0x1A), translucent = b.u16(s + 0x1C), header = b.u32(s + 0x20);
  if (attrs & (0x08 | 0x10))
  {
    m.skinned = 1;
    return m;
  }
  std::size_t at = s + header;
  for (uint32_t k = 0; k < opaque + translucent && b.ok; ++k)
  {
    const uint32_t rflags = b.u32(at), blend = b.u32(at + 0x40);
    const bool tl = k >= opaque;
    const bool additive = (rflags & 0x40) && ((blend >> 4) & 0xF) == 1;  // destination factor GX_BL_ONE
    const bool unlit = rflags & 0x1;
    std::vector<V3> tris;
    if (!read_mesh(b, at, attrs & 0x01, tris))
    {
      m.unknown++;
      break;
    }
    if (tl && (additive || unlit))
      m.glow++;
    else
    {
      m.meshes_body++;
      m.body.insert(m.body.end(), tris.begin(), tris.end());
    }
  }
  return m;
}

// ---- points within reach: a uniform grid of the listening points ----
struct Grid
{
  float cell;
  std::unordered_map<uint64_t, std::vector<int>> cells;
  static uint64_t key(int x, int y, int z)
  {
    return (uint64_t(uint32_t(x + 0x100000)) & 0x1FFFFF) << 42 | (uint64_t(uint32_t(y + 0x100000)) & 0x1FFFFF) << 21 |
           (uint64_t(uint32_t(z + 0x100000)) & 0x1FFFFF);
  }
  void add(V3 p, int i) { cells[key(int(std::floor(p.x / cell)), int(std::floor(p.y / cell)), int(std::floor(p.z / cell)))].push_back(i); }
  // any point within r of the sphere (c, rad)
  bool close_to(const std::vector<Point>& pts, V3 c, float rad, float r) const
  {
    const float reach = r + rad;
    const int n = int(std::ceil(reach / cell));
    const int cx = int(std::floor(c.x / cell)), cy = int(std::floor(c.y / cell)), cz = int(std::floor(c.z / cell));
    if (n > 8)
      return true;  // a huge body: keep, its triangles are tested one by one
    for (int x = cx - n; x <= cx + n; ++x)
      for (int y = cy - n; y <= cy + n; ++y)
        for (int z = cz - n; z <= cz + n; ++z)
        {
          auto it = cells.find(key(x, y, z));
          if (it == cells.end())
            continue;
          for (int i : it->second)
          {
            const V3 d = pts[i].pos - c;
            if (dot(d, d) <= reach * reach)
              return true;
          }
        }
    return false;
  }
};
}  // namespace

bool BuildScene(const std::vector<uint8_t>& coli, const std::vector<ModelFile>& models, const Options& o, Scene* out,
                std::string* why)
{
  Bytes b{coli};
  Census& cs = out->census;
  if (b.u32(0x20) != 0xE8 || b.u32(0x24) != 0xFC)
    return *why = "not an F-Zero GX course file", false;
  cs.lap_length = b.f(b.u32(0x90));

  // the track: nodes, checkpoints, root segments
  std::vector<Seg> roots;
  std::map<uint32_t, int> root_of;
  std::vector<TrackNode> nodes;
  const uint32_t nn = b.u32(0x08), np = b.u32(0x0C);
  if (nn > 100000 || !b.has(np, std::size_t(nn) * 12))
    return *why = "the track nodes lie outside the file", false;
  for (uint32_t i = 0; i < nn; ++i)
  {
    const uint32_t cc = b.u32(np + 12 * i), cp = b.u32(np + 12 * i + 4), seg = b.u32(np + 12 * i + 8);
    if (cc > 16 || !b.has(cp, std::size_t(cc) * 0x50))
      return *why = "checkpoints outside the file", false;
    auto it = root_of.find(seg);
    if (it == root_of.end())
    {
      Seg s;
      if (!read_seg(b, seg, 0, s))
        return *why = "a track segment cannot be read", false;
      it = root_of.emplace(seg, int(roots.size())).first;
      roots.push_back(std::move(s));
    }
    TrackNode n{it->second, {}};
    for (uint32_t c = 0; c < cc; ++c)
    {
      const std::size_t a = cp + 0x50 * c;
      n.cps.push_back({b.f(a), b.f(a + 4), b.f(a + 0x40), b.f(a + 0x44), b.f(a + 0x48), b.v3(a + 0x8 + 0x10),
                       b.v3(a + 0x24 + 0x10)});
    }
    cs.checkpoints += int(cc);
    nodes.push_back(std::move(n));
  }
  cs.roots = int(roots.size()), cs.nodes = int(nodes.size());

  std::vector<Tri> tris;
  const auto quad = [&](V3 a, V3 b2, V3 c, V3 d, Origin org) {
    tris.push_back({a, b2, c, uint8_t(org)});
    tris.push_back({a, c, d, uint8_t(org)});
  };
  // ---- the track's surfaces and the listening points ----
  for (const TrackNode& n : nodes)
  {
    if (n.cps.empty())
      continue;
    float t0 = n.cps[0].t0, t1 = n.cps[0].t1, d0 = n.cps[0].d0, d1 = n.cps[0].d1;
    for (const Checkpoint& c : n.cps)
      t0 = std::min(t0, c.t0), t1 = std::max(t1, c.t1), d0 = std::min(d0, c.d0), d1 = std::max(d1, c.d1);
    const float length = std::max(d1 - d0, 1.f);
    const int steps = std::max(1, int(std::ceil(length / o.step)));
    std::vector<Frame> prev;
    for (int k = 0; k <= steps; ++k)
    {
      const float u = float(k) / steps, t = t0 + (t1 - t0) * u;
      std::vector<Frame> now = frames_at(roots[size_t(n.root)], t);
      for (std::size_t l = 0; l < now.size(); ++l)
      {
        const Frame& f = now[l];
        const Seg& s = *f.seg;
        const bool open = s.open_tube(), tube = (s.kind & 1) || open, cyl = s.pipe & 1;
        if (k > 0)
        {
          if (open)
            cs.leaves_open++;
          else if (tube && cyl)
            cs.leaves_cylinder++;
          else if (tube)
            cs.leaves_pipe++;
          else
            cs.leaves_road++;
          if (!tube && std::max(s.rail_l * (s.perim & 4 ? 1 : 0), s.rail_r * (s.perim & 8 ? 1 : 0)) >= 10)
            cs.rail_tall++;
        }
        if (k == 0 || l >= prev.size() || prev[l].seg != f.seg)
          continue;
        const Frame& p = prev[l];
        const auto at = [&](const Frame& fr, float x, float y) {
          return fr.pose.apply({x * fr.scale.x, y * fr.scale.y, 0});
        };
        if (tube)
        {
          if (open)
            continue;  // the drawn model gives an open tube's kept arc
          constexpr int FACETS = 24;
          for (int a = 0; a < FACETS; ++a)
          {
            const float a0 = 2 * 3.14159265f * a / FACETS, a1 = 2 * 3.14159265f * (a + 1) / FACETS;
            quad(at(p, 0.5f * std::cos(a0), 0.5f * std::sin(a0)), at(p, 0.5f * std::cos(a1), 0.5f * std::sin(a1)),
                 at(f, 0.5f * std::cos(a1), 0.5f * std::sin(a1)), at(f, 0.5f * std::cos(a0), 0.5f * std::sin(a0)), FROM_TUBE);
          }
        }
        else
        {
          quad(at(p, -0.5f, 0), at(p, 0.5f, 0), at(f, 0.5f, 0), at(f, -0.5f, 0), FROM_ROAD);
          const auto rail = [&](float side, float h) {
            const V3 up_p = p.pose.dir({0, 1, 0}) * h, up_f = f.pose.dir({0, 1, 0}) * h;
            const V3 a = at(p, side, 0), c = at(f, side, 0);
            quad(a, c, c + up_f, a + up_p, FROM_RAIL);
          };
          if ((s.perim & 4) && s.rail_l > 0)
            rail(-0.5f, s.rail_l);
          if ((s.perim & 8) && s.rail_r > 0)
            rail(0.5f, s.rail_r);
        }
      }
      prev = std::move(now);
    }
    // listening points: every `spacing` metres of lap distance inside this node, on each checkpoint (branch)
    for (const Checkpoint& c : n.cps)
    {
      const float first = std::ceil(c.d0 / o.spacing) * o.spacing;
      for (float d = first; d < c.d1; d += o.spacing)
      {
        const float u = (d - c.d0) / std::max(c.d1 - c.d0, 1e-3f), t = c.t0 + (c.t1 - c.t0) * u;
        const V3 guess = c.o0 + (c.o1 - c.o0) * u;
        std::vector<Frame> fr = frames_at(roots[size_t(n.root)], t);
        const Frame* best = nullptr;
        float bd = 1e30f;
        for (const Frame& f : fr)
        {
          const V3 dd = f.pose.origin() - guess;
          if (dot(dd, dd) < bd)
            bd = dot(dd, dd), best = &f;
        }
        if (!best)
          continue;
        const Seg& s = *best->seg;
        Point pt;
        pt.right = norm(best->pose.dir({1, 0, 0}));
        pt.up = norm(best->pose.dir({0, 1, 0}));
        pt.forward = norm(best->pose.dir({0, 0, -1}));
        pt.lap = d;
        V3 base = best->pose.origin();
        float h = o.height;
        if (s.open_tube())
          pt.enclosed = 3;  // an open tube (a half pipe): as a road
        else if ((s.kind & 1) && (s.pipe & 1))
          h += 0.5f * best->scale.y, pt.enclosed = 2;  // on a cylinder: above its top
        else if (s.kind & 1)
          h = 0, pt.enclosed = 1;  // in a pipe: its middle
        for (int a = 0; a < o.across; ++a)
        {
          const int side = o.across == 1 ? 0 : a - 1;
          Point q = pt;
          q.across = int8_t(side);
          q.pos = base + pt.up * h + pt.right * (side * o.across_at * best->scale.x * (pt.enclosed == 1 ? 0.5f : 1.f));
          out->points.push_back(q);
        }
      }
    }
  }
  std::sort(out->points.begin(), out->points.end(), [](const Point& a, const Point& c) {
    return a.lap != c.lap ? a.lap < c.lap : a.across < c.across;
  });

  Grid grid{std::max(o.reach * 0.5f, 10.f), {}};
  for (int i = 0; i < int(out->points.size()); ++i)
    grid.add(out->points[size_t(i)].pos, i);

  // ---- the placements' drawn models ----
  std::map<std::string, ModelRef> by_name;  // stNN first, then each file in the order given
  std::map<std::string, std::vector<ModelRef>> all_names;
  for (const ModelFile& mf : models)
  {
    Bytes g{mf.data};
    const uint32_t count = g.u32(0), base = g.u32(4);
    if (count > 8192 || !g.has(8, std::size_t(count) * 8))
      continue;
    const std::size_t names = 8 + std::size_t(count) * 8;
    for (uint32_t i = 0; i < count; ++i)
    {
      const uint32_t model = g.u32(8 + 8 * i), name_at = g.u32(12 + 8 * i);
      if (model == 0xFFFFFFFF && name_at == 0)
        continue;
      all_names[g.str(names + name_at)].push_back({&mf, std::size_t(base) + model});
    }
  }
  struct Placed
  {
    M34 world;
    std::string name;
    uint32_t collider;
  };
  std::vector<Placed> placed;
  const uint32_t pc = b.u32(0x48), pp = b.u32(0x54);
  if (pc > 100000 || !b.has(pp, std::size_t(pc) * 0x40))
    return *why = "the placements lie outside the file", false;
  const auto name_of = [&](uint32_t so) {
    const uint32_t lc = b.u32(so + 4), lp = b.u32(so + 8);
    return lc && lp ? b.str(b.u32(lp + 4)) : std::string();
  };
  for (uint32_t i = 0; i < pc; ++i)
  {
    const std::size_t a = pp + 0x40 * i;
    const uint32_t so = b.u32(a + 8), mtx = b.u32(a + 0x3C);
    M34 w;
    if (mtx && b.has(mtx, 0x30))
    {
      for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c)
          w.m[r][c] = b.f(mtx + 4 * (4 * r + c));
    }
    else
    {
      const V3 pos = b.v3(a + 0xC);
      const float k = 3.14159265f / 32768;
      const V3 rot{int16_t(b.u16(a + 0x18)) * k, int16_t(b.u16(a + 0x1A)) * k, int16_t(b.u16(a + 0x1C)) * k};
      w = trs(pos, rot, b.v3(a + 0x20));
    }
    if ((b.u16(a + 2) & 1) == 0)
    {
      cs.placements_not_one++;  // not drawn for one player (a 3-4 player stand-in of the same road)
      continue;
    }
    placed.push_back({w, so ? name_of(so) : std::string(), so ? b.u32(so + 0xC) : 0});
  }
  const uint32_t sc = b.u32(0x6C), sp = b.u32(0x70);
  for (uint32_t i = 0; i < sc && i < 4096 && b.has(sp + 4 * i, 4); ++i)
  {
    const uint32_t so = b.u32(sp + 4 * i);
    placed.push_back({M34{}, name_of(so), b.u32(so + 0xC)});
  }
  cs.placements = int(placed.size());
  // the venue file: the model file (other than the first) holding most of the placements' names
  std::map<const ModelFile*, int> hits;
  for (const Placed& p : placed)
    if (auto it = all_names.find(p.name); it != all_names.end())
      for (const ModelRef& r : it->second)
        hits[r.file]++;
  const ModelFile* venue = nullptr;
  int most = 0;
  for (const ModelFile& mf : models)
    if (&mf != &models.front() && hits[&mf] > most)
      most = hits[&mf], venue = &mf;
  cs.venue_file = venue ? venue->name : "";
  const auto find = [&](const std::string& name) -> const ModelRef* {
    auto it = all_names.find(name);
    if (it == all_names.end())
      return nullptr;
    for (const ModelRef& r : it->second)
      if (r.file == &models.front())
        return &r;
    for (const ModelRef& r : it->second)
      if (r.file == venue)
        return &r;
    return &it->second.front();
  };
  std::map<std::pair<const ModelFile*, std::size_t>, ModelTris> cache;
  std::map<std::string, int> seen;  // a model placed twice at the same place (draw-group variants) counts once
  for (const Placed& p : placed)
  {
    if (p.name.empty())
      continue;
    {
      char key[512];
      std::snprintf(key, sizeof key, "%s|%.2f %.2f %.2f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f", p.name.c_str(),
                    p.world.m[0][3], p.world.m[1][3], p.world.m[2][3], p.world.m[0][0], p.world.m[0][1], p.world.m[0][2],
                    p.world.m[1][0], p.world.m[1][1], p.world.m[1][2], p.world.m[2][0], p.world.m[2][1], p.world.m[2][2]);
      if (seen[key]++)
      {
        cs.placements_twice++;
        continue;
      }
    }
    const ModelRef* r = find(p.name);
    if (!r)
    {
      cs.placements_missing++;
      continue;
    }
    auto it = cache.find({r->file, r->at});
    if (it == cache.end())
      it = cache.emplace(std::make_pair(r->file, r->at), read_model(*r)).first;
    const ModelTris& m = it->second;
    if (m.skinned)
    {
      cs.placements_skinned++;
      continue;
    }
    cs.meshes_body += m.meshes_body, cs.meshes_glow += m.glow, cs.meshes_unknown += m.unknown;
    // the placement's world sphere (largest axis scale)
    const float sx = len(p.world.dir({1, 0, 0})), sy = len(p.world.dir({0, 1, 0})), sz = len(p.world.dir({0, 0, 1}));
    if (!grid.close_to(out->points, p.world.apply(m.centre), m.radius * std::max({sx, sy, sz}), o.reach))
    {
      cs.placements_far++;
      continue;
    }
    if (m.body.empty())
      continue;
    cs.placements_drawn++;
    for (std::size_t k = 0; k + 2 < m.body.size(); k += 3)
      tris.push_back({p.world.apply(m.body[k]), p.world.apply(m.body[k + 1]), p.world.apply(m.body[k + 2]), FROM_MODEL});
  }

  // ---- the static collision (kinds 0..7) and the placements' wall colliders ----
  const uint32_t mgr = b.u32(0x1C);
  if (mgr && b.has(mgr, 0x100))
  {
    const uint32_t tl = b.u32(mgr + 0x24), ql = b.u32(mgr + 0x78);
    for (int pass = 0; pass < 2; ++pass)
    {
      const uint32_t list = pass ? ql : tl, grids = mgr + (pass ? 0x7C : 0x28), size = pass ? 0x70 : 0x58;
      std::vector<int> kind_of;  // polygon -> its kind (first grid it is in)
      for (int kind = 0; kind < 14; ++kind)
      {
        const uint32_t g = b.u32(grids + 4 * kind);
        if (!g)
          continue;
        for (int cell = 0; cell < 256; ++cell)
        {
          uint32_t l = b.u32(g + 4 * cell);
          if (!l)
            continue;
          for (int guard = 0; guard < 65536 && b.ok; ++guard, l += 2)
          {
            const uint16_t ix = b.u16(l);
            if (ix == 0xFFFF)
              break;
            if (ix >= kind_of.size())
              kind_of.resize(ix + 1u, -1);
            if (kind_of[ix] < 0)
              kind_of[ix] = kind;
          }
        }
      }
      for (std::size_t i = 0; i < kind_of.size(); ++i)
      {
        const std::size_t a = list + size * i;
        if (kind_of[i] < 0 || !b.has(a, size))
          continue;
        if (kind_of[i] >= 8)
        {
          cs.coll_left_out++;
          continue;
        }
        const V3 c0 = b.v3(a + 0x10), c1 = b.v3(a + 0x1C), c2 = b.v3(a + 0x28);
        if (pass)
        {
          quad(c0, c1, c2, b.v3(a + 0x34), FROM_COLLISION);
          cs.coll_quads++;
        }
        else
        {
          tris.push_back({c0, c1, c2, FROM_COLLISION});
          cs.coll_tris++;
        }
      }
    }
  }
  for (const Placed& p : placed)
  {
    if (!p.collider || !b.has(p.collider, 0x24))
      continue;
    const uint32_t flags = b.u32(p.collider);
    if (!(flags & 0x1000) || (flags & 0x4000))
      continue;  // walls only (not mines)
    const uint32_t nt = b.u32(p.collider + 0x14), nq = b.u32(p.collider + 0x18), lt = b.u32(p.collider + 0x1C),
                   lq = b.u32(p.collider + 0x20);
    for (uint32_t i = 0; i < nt && i < 65536 && b.has(lt + 0x58 * i, 0x58); ++i, cs.collider_polys++)
      tris.push_back({p.world.apply(b.v3(lt + 0x58 * i + 0x10)), p.world.apply(b.v3(lt + 0x58 * i + 0x1C)),
                      p.world.apply(b.v3(lt + 0x58 * i + 0x28)), FROM_COLLIDER});
    for (uint32_t i = 0; i < nq && i < 65536 && b.has(lq + 0x70 * i, 0x70); ++i, cs.collider_polys++)
      quad(p.world.apply(b.v3(lq + 0x70 * i + 0x10)), p.world.apply(b.v3(lq + 0x70 * i + 0x1C)),
           p.world.apply(b.v3(lq + 0x70 * i + 0x28)), p.world.apply(b.v3(lq + 0x70 * i + 0x34)), FROM_COLLIDER);
  }

  // ---- within reach only; a large triangle is cut in four until it is under 40 m (a sky dome's or a sea's
  // triangles are kilometres across: kept whole they would stand in every branch of the tracer's tree) ----
  cs.tris_before_reach = long(tris.size());
  std::vector<Tri> work;
  for (const Tri& t0 : tris)
  {
    work.assign(1, t0);
    while (!work.empty())
    {
      const Tri t = work.back();
      work.pop_back();
      const V3 c = (t.a + t.b + t.c) * (1.f / 3);
      const float r = std::max({len(t.a - c), len(t.b - c), len(t.c - c)});
      if (!std::isfinite(r) || len(cross(t.b - t.a, t.c - t.a)) < 1e-8f)
        continue;
      if (r > 1e5f || !grid.close_to(out->points, c, r, o.reach))
        continue;
      if (r > 40)
      {
        const V3 ab = (t.a + t.b) * 0.5f, bc = (t.b + t.c) * 0.5f, ca = (t.c + t.a) * 0.5f;
        work.push_back({t.a, ab, ca, t.origin});
        work.push_back({ab, t.b, bc, t.origin});
        work.push_back({ca, bc, t.c, t.origin});
        work.push_back({ab, bc, ca, t.origin});
        continue;
      }
      cs.size_bins[r < 2 ? 0 : r < 10 ? 1 : 2]++;
      out->tris.push_back(t);
      cs.by_origin[t.origin]++;
    }
  }
  cs.tris = long(out->tris.size());
  return true;
}
}  // namespace acou
