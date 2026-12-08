// coli.h: what ModGuard.WhatDiffers reads of a course file (an unpacked stage/COLI_COURSENN.lz), as the stage
// editor's readers read it (the launcher's external/fzgx-coli: ColiSceneReader, ColiTrackReader): the header, the
// placed objects, the track's nodes, checkpoints and segment trees. The same reads in the same order, so the same
// file fails the same way: a Bad (InvalidDataException, NotSupportedException, an index out of range: "not
// readable") or a PastEnd (BigEndianReader's EndOfStreamException, which the launcher's guard does not catch: the
// import then fails, "Not imported: " and its words).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace mods::coli
{
struct Bad : std::runtime_error
{
  using std::runtime_error::runtime_error;
};
struct PastEnd : std::runtime_error
{
  using std::runtime_error::runtime_error;
};

struct Vec3
{
  float x = 0, y = 0, z = 0;
};

struct SceneObject
{
  std::string name;
  bool is_static = false, is_animated = false;
  bool has_matrix = false;
  std::array<float, 12> matrix{};  // the stored 3x4, when has_matrix
  Vec3 position, scale;
  std::array<std::int16_t, 3> rotation{};
};

struct Scene
{
  float track_length = 0, track_min_height = 0;
  bool open = false;
  std::vector<SceneObject> objects;
};

struct Key
{
  std::uint32_t mode = 0;
  float time = 0, value = 0, tangent_in = 0, tangent_out = 0;
};

struct Segment
{
  std::uint8_t kind = 0, property = 0, perimeter = 0, pipe = 0;
  std::array<std::vector<Key>, 9> curves;
  Vec3 fallback_scale, fallback_rotation, fallback_position;
  std::uint16_t unknown38 = 0, unknown3a = 0;
  float rail_left = 0, rail_right = 0;
  std::int32_t branch_index = 0;
  bool has_corner = false;
  std::vector<Segment> children;
};

struct Plane
{
  float distance = 0;
  Vec3 normal, origin;
};

struct Checkpoint
{
  float time_start = 0, time_end = 0;
  Plane start, end;
  float distance_start = 0, distance_end = 0, width = 0;
  bool connects_in = false, connects_out = false;
};

struct Node
{
  int root = 0;
  std::vector<Checkpoint> checkpoints;
};

struct Track
{
  std::vector<Segment> roots;
  std::vector<Node> nodes;
};

Scene ReadScene(const std::vector<std::uint8_t>& data);
Track ReadTrack(const std::vector<std::uint8_t>& data);

// The comparisons WhatDiffers makes (.NET's equality: a record's float fields by float.Equals, NaN equal to NaN;
// Vector3's == by IEEE).
bool SameTrack(const Track& a, const Track& b);
bool SameObjects(const std::vector<SceneObject>& a, const std::vector<SceneObject>& b);
}  // namespace mods::coli
