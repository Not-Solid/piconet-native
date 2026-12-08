// acou_bake.h: the acoustic bake of a course (experiment acoustics-1): for each listening point of acou_scene.h, what
// a renderer needs to put the place around the sounds: early reflections from six directions of the track's own frame
// and the late tail's decay time and level, in three bands.
//
// The tracer: Embree 4 (Apache-2.0, port/native/audio/third_party/embree). The method (sources in the notes, agent_docs/acoustics-1/STATE.md): stochastic ray tracing from the listener (the
// "listener-centric" bake Steam Audio does for reverb; the source is taken at the listener, as for the player's own
// engine and the sounds near the camera), energy in three bands (Steam Audio's: under 800 Hz, 800 Hz to 8 kHz, over
// 8 kHz), one default material (Steam Audio's "Default": absorption .10 / .20 / .30, scattering .05), the air's loss
// (ISO 9613-1 at 20 C, 70 % humidity), the diffusely scattered part sent to the listener at every hit ("diffuse rain",
// Schroeder 2011) and the specular part counted when the ray crosses a receiver sphere (Vorlander 2008); the energy
// histogram's late part (after 80 ms) read for its decay time from its centre time (ISO 3382-1's centre time, solved
// for a cut exponential: far steadier than a slope fit of a sparse curve), the early decay time from the backward
// integral (Schroeder 1965, 0 to -10 dB); the early part (20 to 80 ms) kept as six directional slots (the parametric
// idea of Raghuvanshi and Snyder 2014/2018: a few perceptual numbers per point instead of an impulse response).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "acou_scene.h"

namespace acou
{
constexpr int BANDS = 3, SLOTS = 6;  // slots: +right, -right, +up, -up, +forward, -forward (the track's frame)

struct BakeOptions
{
  int rays = 4096;
  int bounces = 16;
  int threads = 1;
  float absorption[BANDS] = {0.10f, 0.20f, 0.30f};
  float scattering = 0.05f;
  float height = 3.0f;       // metres above the surface under the point (acou_bake.cpp settle)
  float receiver = 2.0f;     // metres: the receiver sphere's radius
  float er_start = 0.020f;   // seconds: the early window; the first bounce off the floor 3 m under the listener (17.5 ms)
                             // comes before it: it is the same everywhere and says nothing of the place
  float er_end = 0.080f;
  float max_time = 2.0f;     // seconds of response
  float max_path = 700.f;    // metres a ray may travel (2 s of sound)
  uint32_t seed = 1;
  const std::atomic<int>* stop = nullptr;  // (set: the bake ends early, its results partial)
  int low_priority = 0;      // 1: the bake's threads ask the system for a background priority (a program's bake)
  int build_threads = 0;     // (bake-1) the tracer's build: Embree's own threads, 0: `threads`. 1: none of Embree's,
                             // the build on the calling thread (whose priority the caller chose: Embree's own threads
                             // run at the usual priority, whatever the calling thread's)
};

struct Slot
{
  float delay_ms = 0;          // energy-weighted mean arrival
  float dir[3] = {0, 0, 0};    // local (right, up, forward), unit; 0 when empty
  float level[BANDS] = {};     // energy relative to the direct sound at 1 m (linear)
};
struct PointResult
{
  float sky = 0;                 // share of first rays that hit nothing
  Slot slot[SLOTS];
  float t60[BANDS] = {};         // seconds (T20 x 3); 0: too little energy to say
  float edt[BANDS] = {};         // seconds (early decay time x 6)
  float late[BANDS] = {};        // energy after the early window relative to the direct sound at 1 m (linear)
  float early[BANDS] = {};       // energy in the early window (all slots)
};

struct BakeStats
{
  double seconds = 0;            // wall time of the trace
  double build_seconds = 0;      // the tree's build
  long long rays_cast = 0;       // every ray (paths' segments and shadow rays)
  bool stopped = false;          // ended by options.stop
  bool over_budget = false;      // (stopped) the tracer's build refused by SetTracerBudget's cap
};

struct Bake
{
  BakeOptions options;
  std::vector<Point> points;
  std::vector<PointResult> results;
  std::vector<uint8_t> place;    // each point's enclosure (Classify's classes), from the bake's own tree
  uint64_t key = 0;              // (the program's cache: what the bake was made from, app/app_acou.cpp)
  BakeStats stats;
};

// The enclosure of each point by rule (for choosing a course with the widest mix; 64 probe rays a point):
// 3 tube (a closed pipe or an open tube from the track data), 2 roofed (over half the rays within 45 degrees of the
// road's up hit something within 100 m), 1 close scenery (over a third of the rays 10 to 45 degrees above the road's
// level, all round, hit within 60 m), 0 open.
enum Enclosure : uint8_t { OPEN = 0, SCENERY, ROOFED, TUBE };
std::vector<uint8_t> Classify(const Scene& scene);

// The scene's tracer kept after a bake for the race's own rays (a rival's sound blocked or not).
struct Blocker;
using BlockerPtr = std::shared_ptr<const Blocker>;
// 1 when something of the scene lies between `from` and `to`
bool Blocked(const Blocker& b, V3 from, V3 to);
// the tracer's memory now (Embree's own, as its memory monitor counts it, and the triangles' normals); `peak`: the
// most it held (its build's)
long long BlockerBytes(const Blocker& b, long long* peak);
// a cap on each tracer's Embree memory from now on (0: none): a build that would pass it fails (BakeStats.over_budget)
void SetTracerBudget(long long bytes);
// the scene's tracer alone (a bake read from a file: the race's rays still need the scene); null: no memory
BlockerPtr MakeBlocker(const Scene& scene, int threads);
// (bake-1) the calling thread asks the system for a background priority (Windows: THREAD_PRIORITY_LOWEST; Linux: its
// niceness +5); the threads it starts later keep it on Linux, not on Windows
void LowerThisThread();

// Trace every point of `scene` (threads from options); `keep`: the tracer kept for Blocked.
Bake BakeScene(const Scene& scene, const BakeOptions& o, BlockerPtr* keep = nullptr);

// The file: little-endian, "PNAC" 2: the head, the cache key, the points and their results, the points' place classes.
bool WriteBake(const Bake& b, const std::string& path, std::string* why);
bool ReadBake(const std::string& path, Bake* b, std::string* why);
bool ReadBakeBytes(const std::vector<uint8_t>& data, Bake* b, std::string* why);
}  // namespace acou
