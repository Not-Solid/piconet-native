// coli.cpp: coli.h, a port of fzgx-coli's ColiSceneReader and ColiTrackReader (only what WhatDiffers compares; the
// objects' world matrices are compared by what makes them, the stored matrix or the position, angles and scale,
// rather than by the matrix the C# composes with the platform's sinf: the same answer but for degenerate objects).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "coli.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>

namespace mods::coli
{
namespace
{
// A segment tree deeper than this is refused as not readable (the C# would run out of stack long before a real
// course's depth, a handful, becomes a danger; the C++ worker's stack is smaller).
constexpr int DEEPEST = 512;

std::string HexOf(std::int32_t v)
{
  char b[16];
  std::snprintf(b, sizeof b, "%X", static_cast<std::uint32_t>(v));
  return b;
}

std::int32_t Add(std::int32_t a, std::int64_t b)
{
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}

// BigEndianReader: sequential big-endian reads; past the end throws PastEnd naming the offset.
struct Reader
{
  const std::vector<std::uint8_t>& data;
  std::int32_t position = 0;

  std::int32_t Length() const { return static_cast<std::int32_t>(data.size()); }
  const std::uint8_t* Take(int count)
  {
    if (count < 0 || position < 0 || position > Length() - count)
      throw PastEnd("Reading " + std::to_string(count) + " bytes at offset 0x" + HexOf(position) + " passes the end (0x" +
                    HexOf(Length()) + ").");
    const std::uint8_t* p = data.data() + position;
    position += count;
    return p;
  }
  std::uint8_t U8() { return Take(1)[0]; }
  std::uint16_t U16()
  {
    const std::uint8_t* p = Take(2);
    return static_cast<std::uint16_t>((p[0] << 8) | p[1]);
  }
  std::int16_t I16() { return static_cast<std::int16_t>(U16()); }
  std::uint32_t U32()
  {
    const std::uint8_t* p = Take(4);
    return (std::uint32_t{p[0]} << 24) | (std::uint32_t{p[1]} << 16) | (std::uint32_t{p[2]} << 8) | p[3];
  }
  std::int32_t I32() { return static_cast<std::int32_t>(U32()); }
  float F32()
  {
    const std::uint32_t u = U32();
    float f;
    std::memcpy(&f, &u, 4);
    return f;
  }
  Vec3 V3()
  {
    Vec3 v;
    v.x = F32();
    v.y = F32();
    v.z = F32();
    return v;
  }
  std::string CString()
  {
    // the span from Position: out of the buffer an ArgumentOutOfRangeException (caught: not readable)
    if (position < 0 || position > Length())
      throw Bad("a string outside the file");
    const auto begin = data.begin() + position;
    const auto end = std::find(begin, data.end(), std::uint8_t{0});
    if (end == data.end())
      throw PastEnd("Unterminated string at offset 0x" + HexOf(position) + ".");
    std::string s;
    for (auto it = begin; it != end; ++it)
      s.push_back(*it < 0x80 ? static_cast<char>(*it) : '?');  // Encoding.ASCII
    position += static_cast<std::int32_t>(end - begin) + 1;
    return s;
  }
  Reader& At(std::int32_t offset)
  {
    position = offset;
    return *this;
  }
};

Reader& Pointed(Reader& r, std::int32_t pointer_offset)
{
  const std::uint32_t target = r.At(pointer_offset).U32();
  if (target == 0 || target >= static_cast<std::uint32_t>(r.Length()))
    throw Bad("a header pointer outside the file");
  return r.At(static_cast<std::int32_t>(target));
}

void SceneArray(std::size_t length, std::int32_t count, std::int32_t start, int size)
{
  if (count < 0 || (count > 0 && (start <= 0 || start + static_cast<std::int64_t>(count) * size > static_cast<std::int64_t>(length))))
    throw Bad("an array outside the file");
}

void TrackArray(std::int64_t length, std::int32_t count, std::int32_t start, int size)
{
  if (count < 0 || (count > 0 && (start <= 0 || static_cast<std::int64_t>(start) + static_cast<std::int64_t>(count) * size > length)))
    throw Bad("an array outside the file");
}

std::string ReadName(Reader& r, std::int32_t scene_object)
{
  const std::int32_t lod_count = r.At(Add(scene_object, 0x04)).I32();
  const std::int32_t lods = static_cast<std::int32_t>(r.U32());
  if (lod_count <= 0 || lods == 0)
    return "";
  const std::int32_t name = static_cast<std::int32_t>(r.At(Add(lods, 0x04)).U32());
  return name == 0 ? "" : r.At(name).CString();
}

SceneObject ReadDynamic(Reader& r, std::int32_t start)
{
  SceneObject o;
  const std::int32_t scene_object = static_cast<std::int32_t>(r.At(start + 0x08).U32());
  o.position = r.V3();
  for (auto& a : o.rotation)
    a = r.I16();
  r.position += 2;  // two option bytes
  o.scale = r.V3();
  const std::uint32_t animation = r.At(start + 0x30).U32();
  const std::uint32_t matrix = r.At(start + 0x3C).U32();
  if (matrix != 0)
  {
    o.has_matrix = true;
    r.position = static_cast<std::int32_t>(matrix);
    for (auto& m : o.matrix)
      m = r.F32();
  }
  o.name = ReadName(r, scene_object);
  o.is_animated = animation != 0;
  return o;
}

Segment ReadSegment(Reader& r, std::int32_t start, std::set<std::int32_t>& ancestors, int depth)
{
  constexpr int SEGMENT = 0x50, KEY = 0x14, CURVES = 9;
  if (start <= 0 || start > r.Length() - SEGMENT)
    throw Bad("a track segment outside the file");
  if (!ancestors.insert(start).second)
    throw Bad("a track segment inside itself");
  if (depth > DEEPEST)
    throw Bad("a track segment tree too deep");
  Segment s;
  r.position = start;
  s.kind = r.U8();
  s.property = r.U8();
  s.perimeter = r.U8();
  s.pipe = r.U8();
  const std::int32_t curve_block = static_cast<std::int32_t>(r.U32());
  const std::uint32_t corner = r.U32();
  const std::int32_t child_count = r.I32();
  const std::int32_t child_start = static_cast<std::int32_t>(r.U32());
  s.fallback_scale = r.V3();
  s.fallback_rotation = r.V3();
  s.fallback_position = r.V3();
  s.unknown38 = r.U16();
  s.unknown3a = r.U16();
  s.rail_right = r.F32();
  s.rail_left = r.F32();
  r.position += 8;  // two zero words
  s.branch_index = r.I32();
  if (curve_block != 0)
  {
    TrackArray(r.Length(), 1, curve_block, CURVES * 8);
    std::array<std::int32_t, CURVES> counts{}, pointers{};
    r.position = curve_block;
    for (auto& c : counts)
      c = r.I32();
    for (auto& p : pointers)
      p = static_cast<std::int32_t>(r.U32());
    for (int i = 0; i < CURVES; ++i)
    {
      if (counts[i] == 0)
        continue;
      TrackArray(r.Length(), counts[i], pointers[i], KEY);
      r.position = pointers[i];
      s.curves[i].reserve(static_cast<std::size_t>(counts[i]));
      for (std::int32_t k = 0; k < counts[i]; ++k)
      {
        Key key;
        key.mode = r.U32();
        key.time = r.F32();
        key.value = r.F32();
        key.tangent_in = r.F32();
        key.tangent_out = r.F32();
        s.curves[i].push_back(key);
      }
    }
  }
  TrackArray(r.Length(), child_count, child_start, SEGMENT);
  s.children.reserve(static_cast<std::size_t>(child_count));
  for (std::int32_t i = 0; i < child_count; ++i)
    s.children.push_back(ReadSegment(r, child_start + i * SEGMENT, ancestors, depth + 1));
  ancestors.erase(start);
  s.has_corner = corner != 0;
  return s;
}

Checkpoint ReadCheckpoint(Reader& r, std::int32_t start)
{
  auto plane = [&] {
    Plane p;
    p.distance = r.F32();
    p.normal = r.V3();
    p.origin = r.V3();
    return p;
  };
  Checkpoint c;
  r.position = start;
  c.time_start = r.F32();
  c.time_end = r.F32();
  c.start = plane();
  c.end = plane();
  c.distance_start = r.F32();
  c.distance_end = r.F32();
  c.width = r.F32();
  c.connects_in = r.U8() != 0;
  c.connects_out = r.U8() != 0;
  return c;
}

// float.Equals (a record's field), and Vector3's == (IEEE)
bool Eq(float a, float b)
{
  return a == b || (std::isnan(a) && std::isnan(b));
}
bool Eq(const Vec3& a, const Vec3& b)
{
  return Eq(a.x, b.x) && Eq(a.y, b.y) && Eq(a.z, b.z);
}
bool Op(const Vec3& a, const Vec3& b)
{
  return a.x == b.x && a.y == b.y && a.z == b.z;
}

bool SameSegment(const Segment& a, const Segment& b)
{
  if (!(a.kind == b.kind && a.property == b.property && a.perimeter == b.perimeter && a.pipe == b.pipe &&
        Op(a.fallback_scale, b.fallback_scale) && Op(a.fallback_rotation, b.fallback_rotation) &&
        Op(a.fallback_position, b.fallback_position) && a.unknown38 == b.unknown38 && a.unknown3a == b.unknown3a &&
        Eq(a.rail_left, b.rail_left) && Eq(a.rail_right, b.rail_right) && a.branch_index == b.branch_index &&
        a.has_corner == b.has_corner))
    return false;
  for (std::size_t c = 0; c < a.curves.size(); ++c)
  {
    const auto& x = a.curves[c];
    const auto& y = b.curves[c];
    if (x.size() != y.size())
      return false;
    for (std::size_t k = 0; k < x.size(); ++k)
      if (!(x[k].mode == y[k].mode && Eq(x[k].time, y[k].time) && Eq(x[k].value, y[k].value) &&
            Eq(x[k].tangent_in, y[k].tangent_in) && Eq(x[k].tangent_out, y[k].tangent_out)))
        return false;
  }
  if (a.children.size() != b.children.size())
    return false;
  for (std::size_t i = 0; i < a.children.size(); ++i)
    if (!SameSegment(a.children[i], b.children[i]))
      return false;
  return true;
}

bool SamePlane(const Plane& a, const Plane& b)
{
  return Eq(a.distance, b.distance) && Eq(a.normal, b.normal) && Eq(a.origin, b.origin);
}

bool SameCheckpoint(const Checkpoint& a, const Checkpoint& b)
{
  return Eq(a.time_start, b.time_start) && Eq(a.time_end, b.time_end) && SamePlane(a.start, b.start) && SamePlane(a.end, b.end) &&
         Eq(a.distance_start, b.distance_start) && Eq(a.distance_end, b.distance_end) && Eq(a.width, b.width) &&
         a.connects_in == b.connects_in && a.connects_out == b.connects_out;
}
}  // namespace

Scene ReadScene(const std::vector<std::uint8_t>& data)
{
  Reader r{data};
  if (data.size() < 0xE8)
    throw Bad("Too short for a course file header.");
  const std::uint32_t format_a = r.At(0x20).U32();
  const std::uint32_t format_b = r.U32();
  if (format_a == 0xE4 && format_b == 0xF8)
    throw Bad("This is an F-Zero AX course file; only F-Zero GX is supported.");
  if (format_a != 0xE8 || format_b != 0xFC)
    throw Bad("Not an F-Zero GX course file.");
  Scene scene;
  scene.track_min_height = Pointed(r, 0x24).F32();
  scene.open = r.At(0x7C).U32() == 0x10000;
  scene.track_length = Pointed(r, 0x90).F32();

  const std::int32_t dynamic_count = r.At(0x48).I32();
  const std::int32_t dynamic_start = static_cast<std::int32_t>(r.At(0x54).U32());
  SceneArray(data.size(), dynamic_count, dynamic_start, 0x40);
  for (std::int32_t i = 0; i < dynamic_count; ++i)
    scene.objects.push_back(ReadDynamic(r, dynamic_start + i * 0x40));

  const std::int32_t static_count = r.At(0x6C).I32();
  const std::int32_t static_start = static_cast<std::int32_t>(r.U32());
  SceneArray(data.size(), static_count, static_start, 4);
  for (std::int32_t i = 0; i < static_count; ++i)
  {
    const std::int32_t scene_object = static_cast<std::int32_t>(r.At(static_start + i * 4).U32());
    SceneObject o;
    o.name = ReadName(r, scene_object);
    o.is_static = true;
    scene.objects.push_back(std::move(o));
  }
  return scene;
}

Track ReadTrack(const std::vector<std::uint8_t>& data)
{
  ReadScene(data);  // the header identifies an F-Zero GX course file
  Reader r{data};
  r.position = 0x08;
  const std::int32_t node_count = r.I32();
  const std::int32_t node_start = static_cast<std::int32_t>(r.U32());
  TrackArray(static_cast<std::int64_t>(data.size()), node_count, node_start, 0x0C);
  Track track;
  std::map<std::int32_t, int> root_index;
  track.nodes.reserve(static_cast<std::size_t>(node_count));
  for (std::int32_t i = 0; i < node_count; ++i)
  {
    r.position = node_start + i * 0x0C;
    const std::int32_t checkpoint_count = r.I32();
    const std::int32_t checkpoint_start = static_cast<std::int32_t>(r.U32());
    const std::int32_t segment = static_cast<std::int32_t>(r.U32());
    TrackArray(static_cast<std::int64_t>(data.size()), checkpoint_count, checkpoint_start, 0x50);
    int root;
    if (auto it = root_index.find(segment); it != root_index.end())
      root = it->second;
    else
    {
      root = static_cast<int>(track.roots.size());
      root_index[segment] = root;
      std::set<std::int32_t> ancestors;
      track.roots.push_back(ReadSegment(r, segment, ancestors, 0));
    }
    Node node;
    node.root = root;
    for (std::int32_t c = 0; c < checkpoint_count; ++c)
      node.checkpoints.push_back(ReadCheckpoint(r, checkpoint_start + c * 0x50));
    track.nodes.push_back(std::move(node));
  }
  return track;
}

bool SameTrack(const Track& a, const Track& b)
{
  if (a.roots.size() != b.roots.size() || a.nodes.size() != b.nodes.size())
    return false;
  for (std::size_t i = 0; i < a.roots.size(); ++i)
    if (!SameSegment(a.roots[i], b.roots[i]))
      return false;
  for (std::size_t i = 0; i < a.nodes.size(); ++i)
  {
    const auto& x = a.nodes[i];
    const auto& y = b.nodes[i];
    if (x.root != y.root || x.checkpoints.size() != y.checkpoints.size())
      return false;
    for (std::size_t c = 0; c < x.checkpoints.size(); ++c)
      if (!SameCheckpoint(x.checkpoints[c], y.checkpoints[c]))
        return false;
  }
  return true;
}

bool SameObjects(const std::vector<SceneObject>& a, const std::vector<SceneObject>& b)
{
  if (a.size() != b.size())
    return false;
  for (std::size_t i = 0; i < a.size(); ++i)
  {
    const auto& x = a[i];
    const auto& y = b[i];
    if (x.name != y.name || x.is_static != y.is_static || x.is_animated != y.is_animated || x.has_matrix != y.has_matrix)
      return false;
    if (x.is_static)
      continue;  // both at the origin
    if (x.has_matrix)
    {
      for (std::size_t k = 0; k < x.matrix.size(); ++k)
        if (!Eq(x.matrix[k], y.matrix[k]))
          return false;
    }
    else if (!Eq(x.position, y.position) || x.rotation != y.rotation || !Eq(x.scale, y.scale))
      return false;
  }
  return true;
}
}  // namespace mods::coli
