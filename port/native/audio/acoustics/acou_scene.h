// acou_scene.h: the acoustic scene of a course, made BY RULE from the course's own data (experiment acoustics-1).
//
// Input: the course file (stage/COLI_COURSEnn, unpacked) and the model files its placements draw from (stage/stNN.gma,
// the venue's bg/bg_*.gma, init/race.gma, unpacked). Nothing keyed by a course or a model name: a custom course or a
// mod's course is read the same way.
// Output: a triangle soup (world metres, the game's axes: +Y up) and listening points along the track.
//
// What goes in (each counted in Census):
//   - the track's own segments, evaluated as the game builds them (curve keys, X then Y then Z rotation, the position
//     scaled by the ancestors' scale): a road leaf as a flat strip of its width with its rails as walls of their
//     heights; a closed pipe or cylinder as its ellipse (0.5 x width, 0.5 x height); an open or capsule tube is left
//     to its drawn model (its kept arc is not read here);
//   - every placement's drawn model (its first level of detail) whose meshes are bodies: the opaque meshes, and the
//     translucent ones unless they add light (destination factor ONE) or are unlit (glows, holograms, beams);
//     skinned and effect-vertex models are left out (counted);
//   - the static collision's triangles and quads of the surface kinds 0..7 (road, recover, wall, dash, jump, ice,
//     dirt, damage), and the walls of the placements' own colliders; kinds 8.. (out of bounds, the falls) left out;
//   - of all that, only the triangles within `reach` metres of a listening point.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace acou
{
struct V3
{
  float x = 0, y = 0, z = 0;
};
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float len(V3 a);
V3 norm(V3 a);

// Where a triangle came from (a later material class could follow from it: STATE2.md's surface kinds).
enum Origin : uint8_t { FROM_ROAD = 0, FROM_RAIL, FROM_TUBE, FROM_MODEL, FROM_COLLISION, FROM_COLLIDER, ORIGINS };

struct Tri
{
  V3 a, b, c;
  uint8_t origin = 0;
};

// A listening point: on the track's centre line (or across it), `height` above the road along the road's own up.
struct Point
{
  V3 pos;
  V3 right, up, forward;  // the track's frame there (unit)
  float lap = 0;          // lap distance (metres)
  int8_t across = 0;      // -1 left, 0 centre, +1 right
  uint8_t enclosed = 0;   // 1: inside a closed pipe, 2: on a cylinder, 3: in an open tube (half pipe)
};

struct Options
{
  float spacing = 10;   // metres between points along the lap
  int across = 1;       // 1: the centre line only; 3: centre and +-across_at of the width
  float across_at = 0.3f;
  float height = 3;     // metres above the road (the game's camera rides above and behind the machine)
  float reach = 250;    // metres: geometry farther from every point is left out
  float step = 5;       // metres between the track's evaluated cross-sections
};

struct Census
{
  int roots = 0, nodes = 0, checkpoints = 0;
  int leaves_road = 0, leaves_pipe = 0, leaves_cylinder = 0, leaves_open = 0, rail_tall = 0;  // per evaluated ring
  int placements_not_one = 0, placements_twice = 0, placements = 0, placements_drawn = 0, placements_skinned = 0, placements_missing = 0, placements_far = 0;
  int meshes_body = 0, meshes_glow = 0, meshes_unknown = 0;
  int coll_tris = 0, coll_quads = 0, coll_left_out = 0, collider_polys = 0;
  long tris_before_reach = 0, tris = 0;
  long size_bins[5] = {};  // triangles by radius: <2, <10, <50, <200, more metres
  long by_origin[ORIGINS] = {};
  float lap_length = 0;
  std::string venue_file;  // the model file most placements were found in (after stNN)
};

struct Scene
{
  std::vector<Tri> tris;
  std::vector<Point> points;
  Census census;
};

struct ModelFile
{
  std::string name;
  std::vector<uint8_t> data;  // unpacked
};

// false and `why` when the course file cannot be read
bool BuildScene(const std::vector<uint8_t>& coli, const std::vector<ModelFile>& models, const Options& o, Scene* out,
                std::string* why);

// The .lz unpacker (the game's own packed files), self-contained.
bool Unpack(const std::vector<uint8_t>& packed, std::vector<uint8_t>* out);
}  // namespace acou
