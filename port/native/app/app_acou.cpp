// app_acou.cpp: the course's baked acoustics in the program (acoustics-1, combo-1, bake-1; Options' "Acoustics", off by default; app_acou.h says what).
//
// The bake: the course's scene by rule from its own files (its COLI_COURSE file, its stNN models, the venue's bg
// models, race.gma: audio/acoustics/acou_scene.cpp picks the venue file by the most placements' names it holds), traced
// by Embree on a thread of its own at a background priority (audio/acoustics/acou_bake.cpp), kept in memory for the
// race, and kept in the player's cache folder (APP_PATH_CACHE, acoustics-courseNN.bin) under a key of every byte of
// every file it was made from, the bake's version and its settings: a load whose key differs bakes anew and writes the
// file over whole; one whose key is the same reads it and builds only the race's tracer. The look: the two nearest points to the listener (within 60 m of its lap distance when that is known), blended by
// inverse distance, their six early reflections turned from the track's frame into the listener's.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#if defined(_WIN32)
#define APP_PROGRAM_ABI __attribute__((sysv_abi))   // (a host unit's call into the program's: README-windows.md "Calls")
#else
#define APP_PROGRAM_ABI
#endif
#include "app_acou.h"
#include "app_paths.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

extern "C" void app_say(const char* fmt, ...);

// (the bake's units, built here: the experiment adds one unit to the program's lists, not three)
#include "../audio/acoustics/acou_bake.cpp"
#include "../audio/acoustics/acou_scene.cpp"

namespace
{
using acou::V3;

// the ship setting (agent_docs/acoustics-1/STATE.md "Ship setting chosen")
constexpr int RAYS = 1024, BOUNCES = 8;
constexpr float SPACING = 10.f;
// (combo-1) the one bound on a course's size: the tracer's memory (Embree's, its build's most). A course whose tracer
// would pass it is not baked (the race plays plain and the log says so); the time is bounded at the race's start
// (app_sound_acou.c: the start waits at most so long)
constexpr long long TRACER_BUDGET = 512ll << 20;
// the bake's own version in its cache key: a change to the scene's rules, the trace or the file is a new number
constexpr uint32_t BAKE_VERSION = 3;   // 3: Embree's tracer (2: the experiment's own tree)

// the cache key: FNV-1a 64 over the bake's version and settings, then each file's name, length and bytes as read
struct Key
{
  uint64_t h = 1469598103934665603ull;
  void add(const void* p, size_t n)
  {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    for (size_t i = 0; i < n; ++i)
      h = (h ^ b[i]) * 1099511628211ull;
  }
};

struct Baked
{
  uint32_t course = 0;
  acou::Bake bake;
  acou::BlockerPtr blocker;
  std::vector<uint8_t> place;  // each point's enclosure (acou::Classify)
  float lap_length = 0;
  double seconds = 0;
  int tris = 0;
  long long held = 0, peak = 0;  // bytes: what the bake holds for the race (the tracer and the points' records), its build's most
  float lap_gap = 0, lap_gap_at = 0;  // the widest lap distance between neighbouring points, and where it begins
};

std::mutex s_mu;                       // guards s_job's start and s_ready's swap
std::atomic<int> s_state{APP_ACOU_NONE};
std::shared_ptr<std::atomic<int>> s_stop;   // (under s_mu) the running bake's own stop (a later course sets it)
uint32_t s_gen = 0;                    // (under s_mu) each bake's number: a bake whose number is not the last one's
                                       // publishes nothing (a course changed while it ran)
std::shared_ptr<const Baked> s_ready;  // the finished bake (read by the game's thread under s_mu, then used freely)
uint32_t s_course = 0xFFFFFFFFu;
std::chrono::steady_clock::time_point s_began;
int s_points = 0, s_tris = 0;
double s_seconds = 0;
long long s_held = 0, s_peak = 0;
float s_lap_gap = 0, s_lap_gap_at = 0;

// the listener's frame of the last look
V3 s_lr{1, 0, 0}, s_lu{0, 1, 0}, s_lf{0, 0, -1};
// the last look's six reflections' directions in the world (combo-1: turned into the camera's frame by the caller)
V3 s_slot_w[6] = {};

std::vector<uint8_t> file(const std::string& path, Key* key)
{
  uint32_t n = 0;
  uint8_t* p = app_acou_file(path.c_str(), &n);
  key->add(path.data(), path.size() + 1);
  key->add(&n, sizeof n);
  if (!p)
    return {};
  key->add(p, n);
  std::vector<uint8_t> raw(p, p + n);
  std::free(p);
  if (path.size() > 3 && path.compare(path.size() - 3, 3, ".lz") == 0)
  {
    std::vector<uint8_t> out;
    if (!acou::Unpack(raw, &out))
      return {};
    return out;
  }
  return raw;
}

// (under s_mu) is bake `gen` still the one wanted
bool current(uint32_t gen) { return gen == s_gen; }
void fail(uint32_t gen)
{
  std::lock_guard<std::mutex> g(s_mu);
  if (current(gen))
    s_state = APP_ACOU_FAILED;
}
// what the bake holds and the points' widest lap gap (b->bake and b->blocker made)
void measure(Baked* b)
{
  const acou::Bake& k = b->bake;
  long long peak = 0;
  const long long tracer = b->blocker ? acou::BlockerBytes(*b->blocker, &peak) : 0;
  const long long own = (long long)(k.points.capacity() * sizeof(acou::Point) + k.results.capacity() * sizeof(acou::PointResult) +
                                    k.place.capacity() + b->place.capacity());
  b->held = tracer + own, b->peak = peak + own;
  std::vector<float> laps;
  laps.reserve(k.points.size());
  for (const acou::Point& p : k.points)
    laps.push_back(p.lap);
  std::sort(laps.begin(), laps.end());
  b->lap_gap = 0;
  for (size_t i = 0; i < laps.size(); ++i)
  {
    const float d = i + 1 < laps.size() ? laps[i + 1] - laps[i] : laps[0] + b->lap_length - laps[i];   // (round the lap)
    if (d > b->lap_gap)
      b->lap_gap = d, b->lap_gap_at = laps[i];
  }
}
void publish(uint32_t gen, const std::shared_ptr<Baked>& b)
{
  std::lock_guard<std::mutex> g(s_mu);
  if (!current(gen))
    return;
  s_seconds = b->seconds;
  s_held = b->held, s_peak = b->peak, s_lap_gap = b->lap_gap, s_lap_gap_at = b->lap_gap_at;
  s_ready = b;
  s_state = APP_ACOU_READY;
}

void run(uint32_t course, int threads, uint32_t gen, std::shared_ptr<std::atomic<int>> stop)
{
  // (bake-1) every step of the bake at a background priority: the files, the scene, the tracer's build (on this thread
  // alone: Embree's own threads would run at the usual priority) and the trace's threads (acou_bake.cpp)
  acou::LowerThisThread();
  const auto t0 = std::chrono::steady_clock::now();
  Key key;
  {
    const acou::BakeOptions d;
    const uint32_t v[] = {BAKE_VERSION, uint32_t(RAYS), uint32_t(BOUNCES), uint32_t(RTC_VERSION)};
    key.add(v, sizeof v);
    const float f[] = {SPACING, d.absorption[0], d.absorption[1], d.absorption[2], d.scattering, d.height, d.receiver,
                       d.er_start, d.er_end, d.max_time, d.max_path};
    key.add(f, sizeof f);
    key.add(&d.seed, sizeof d.seed);
  }
  char name[64];
  std::snprintf(name, sizeof name, "/stage/COLI_COURSE%02u.lz", course);
  const std::vector<uint8_t> coli = file(name, &key);
  std::vector<acou::ModelFile> models;
  const auto add = [&](const std::string& path) {
    acou::ModelFile m;
    m.name = path.substr(path.find_last_of('/') + 1);
    m.data = file(path, &key);
    if (!m.data.empty())
      models.push_back(std::move(m));
  };
  std::snprintf(name, sizeof name, "/stage/st%02u.gma.lz", course);
  add(name);
  // the venues' models: every bg file but the shadow sets (_s: drawn for the shadows only)
  static char names[256][64];
  const int nb = app_acou_folder("/bg", names, 256);
  for (int i = 0; i < nb; ++i)
  {
    const std::string f = names[i];
    if (f.size() > 7 && f.compare(f.size() - 7, 7, ".gma.lz") == 0 && f.find("_s.gma") == std::string::npos)
      add("/bg/" + f);
  }
  add("/init/race.gma");
  auto b = std::make_shared<Baked>();
  b->course = course;
  acou::Scene scene;
  std::string why;
  acou::Options so;
  so.spacing = SPACING;
  if (coli.empty() || models.empty() || !acou::BuildScene(coli, models, so, &scene, &why))
  {
    app_say("sound: acoustics: course %u not baked: the race plays without acoustics (%s)", course,
            coli.empty() ? "no course file /stage/COLI_COURSEnn.lz of its number"
                         : models.empty() ? "no model file" : why.c_str());
    fail(gen);
    return;
  }
  models.clear();
  const double read_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  {
    std::lock_guard<std::mutex> g(s_mu);
    if (current(gen))
      s_points = int(scene.points.size()), s_tris = int(scene.tris.size());
  }
  b->lap_length = scene.census.lap_length;
  b->tris = int(scene.tris.size());
  // the kept bake: read whole and used only when its key and its points are this load's; anything else is baked anew
  char kept[1024] = "";
  std::snprintf(name, sizeof name, "acoustics-course%02u.bin", course);
  const bool have_path = app_path_file(APP_PATH_CACHE, name, 1, kept, sizeof kept) == 0 && kept[0];
  std::string miss = "no cache folder";
  acou::Bake k;
  if (have_path && acou::ReadBake(kept, &k, &miss))
  {
    if (k.key != key.h)
      miss = "made from other files or by another version";
    else if (k.points.size() != scene.points.size() || k.place.size() != k.points.size())
      miss = "other points";
    else
    {
      b->bake = std::move(k);
      b->blocker = acou::MakeBlocker(scene, 1);   // (on this thread: its priority)
      b->seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      if (!b->blocker)
      {
        app_say("sound: acoustics: course %u not baked: the race plays without acoustics (its tracer not built: %s)",
                course, "over the tracer's memory budget of 512 MB, or no memory");
        fail(gen);
        return;
      }
      b->place = b->bake.place;
      measure(b.get());
      app_say("sound: acoustics: course %u read from the kept bake in %.2f s (files and scene %.2f s, the race's tracer "
              "%.2f s; %s, %zu points, %d triangles; held %.1f MB, the build's most %.1f MB; the widest lap gap between "
              "points %.1f m at %.0f m)", course, b->seconds, read_s, b->seconds - read_s, kept, b->bake.points.size(),
              b->tris, b->held / 1048576.0, b->peak / 1048576.0, b->lap_gap, b->lap_gap_at);
      publish(gen, b);
      return;
    }
  }
  app_say("sound: acoustics: course %u not kept (%s): baking", course, miss.c_str());
  acou::BakeOptions o;
  o.rays = RAYS, o.bounces = BOUNCES, o.threads = threads, o.stop = stop.get(), o.low_priority = 1, o.build_threads = 1;
  b->bake = acou::BakeScene(scene, o, &b->blocker);
  b->bake.key = key.h;
  b->place = b->bake.place;
  b->seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  if (b->bake.stats.stopped)
  {
    if (b->bake.stats.over_budget || !b->blocker)
    {
      app_say("sound: acoustics: course %u not baked: the race plays without acoustics (%s; %d triangles)", course,
              b->bake.stats.over_budget ? "its tracer over the memory budget of 512 MB" : "its tracer not built", b->tris);
      fail(gen);
    }
    else
      app_say("sound: acoustics: course %u's bake stopped after %.1f s (another course loaded)", course, b->seconds);
    return;
  }
  measure(b.get());
  app_say("sound: acoustics: course %u baked in %.1f s (%d threads, %d rays x %d bounces; scene %d triangles, %zu points, "
          "files and scene %.2f s, tree and classes %.2f s, trace %.1f s, %.1f M rays; held %.1f MB, the build's most "
          "%.1f MB; the widest lap gap between points %.1f m at %.0f m)",
          course, b->seconds, threads, RAYS, BOUNCES, b->tris, b->bake.points.size(), read_s, b->bake.stats.build_seconds,
          b->bake.stats.seconds, double(b->bake.stats.rays_cast) / 1e6, b->held / 1048576.0, b->peak / 1048576.0,
          b->lap_gap, b->lap_gap_at);
  if (have_path)
  {
    std::string werr;
    if (acou::WriteBake(b->bake, kept, &werr))
      app_say("sound: acoustics: course %u's bake kept in %s", course, kept);
    else
      app_say("sound: acoustics: course %u's bake not kept (%s)", course, werr.c_str());
  }
  publish(gen, b);
}

std::shared_ptr<const Baked> ready()
{
  if (s_state.load() != APP_ACOU_READY)
    return nullptr;
  std::lock_guard<std::mutex> g(s_mu);
  return s_ready;
}

float db(float e) { return e > 1e-12f ? 10.f * std::log10(e) : -120.f; }

// the rotation taking unit a onto unit b (Rodrigues), applied to v
V3 turn(V3 a, V3 b, V3 v)
{
  const V3 k = acou::cross(a, b);
  const float s = acou::len(k), c = acou::dot(a, b);
  if (s < 1e-6f)
    return c > 0 ? v : v * -1.f;
  const V3 u = k * (1 / s);
  return v * c + acou::cross(u, v) * s + u * (acou::dot(u, v) * (1 - c));
}
}  // namespace

extern "C" int app_acou_state(void) { return s_state.load(); }

extern "C" uint32_t app_acou_course(void)
{
  std::lock_guard<std::mutex> g(s_mu);
  return s_course;
}

extern "C" void app_acou_bake_memory(double* held_mb, double* peak_mb, float* lap_gap)
{
  std::lock_guard<std::mutex> g(s_mu);
  *held_mb = s_held / 1048576.0, *peak_mb = s_peak / 1048576.0, *lap_gap = s_lap_gap;
}

extern "C" int app_acou_bake(uint32_t course, int threads)
{
  if (threads <= 0)   // (the load's: half the processor's threads, 2 to 8)
    threads = int(std::max(2u, std::min(8u, std::thread::hardware_concurrency() / 2)));
  std::lock_guard<std::mutex> g(s_mu);
  if (course == s_course)
    return s_state.load();
  if (s_stop)
    *s_stop = 1;  // (the old bake ends at its next point; its thread then quits without a result)
  s_course = course;
  s_ready.reset();
  s_state = APP_ACOU_BAKING;
  s_began = std::chrono::steady_clock::now();
  s_held = s_peak = 0, s_lap_gap = s_lap_gap_at = 0, s_points = s_tris = 0;
  const uint32_t gen = ++s_gen;
  acou::SetTracerBudget(TRACER_BUDGET);
  s_stop = std::make_shared<std::atomic<int>>(0);
  std::thread([course, threads, gen, stop = s_stop] { run(course, threads, gen, stop); }).detach();
  return APP_ACOU_BAKING;
}

extern "C" void app_acou_bake_facts(double* seconds, int* points, int* tris)
{
  std::lock_guard<std::mutex> g(s_mu);
  *seconds = s_state.load() == APP_ACOU_READY ? s_seconds
                                              : std::chrono::duration<double>(std::chrono::steady_clock::now() - s_began).count();
  *points = s_points, *tris = s_tris;
}

extern "C" int app_acou_look(const float pos[3], const float up[3], float lap, float ref_m, int flags,
                             nax_rnd_acou* out, app_acou_where* w)
{
  std::memset(out, 0, sizeof *out);
  w->point = -1;
  const auto b = ready();
  if (!b || b->bake.points.empty())
    return 0;
  const std::vector<acou::Point>& pts = b->bake.points;
  const V3 p{pos[0], pos[1], pos[2]};
  // the two nearest points (by place; within 60 m of the lap distance when it is known: a crossing's other road is
  // not taken)
  int best[2] = {-1, -1};
  float bd[2] = {1e30f, 1e30f};
  for (int pass = 0; pass < 2 && best[0] < 0; ++pass)
    for (int i = 0; i < int(pts.size()); ++i)
    {
      if (pass == 0 && lap >= 0 && b->lap_length > 0)
      {
        float d = std::fabs(pts[size_t(i)].lap - lap);
        d = std::min(d, b->lap_length - d);
        if (d > 60)
          continue;
      }
      const V3 dd = pts[size_t(i)].pos - p;
      const float e = acou::dot(dd, dd);
      if (e < bd[0])
        bd[1] = bd[0], best[1] = best[0], bd[0] = e, best[0] = i;
      else if (e < bd[1])
        bd[1] = e, best[1] = i;
    }
  if (best[0] < 0)
    return 0;
  float wt[2] = {1, 0};
  if (best[1] >= 0)
  {
    const float a = 1 / (std::sqrt(bd[0]) + 1), c = 1 / (std::sqrt(bd[1]) + 1);
    wt[0] = a * a / (a * a + c * c), wt[1] = c * c / (a * a + c * c);
  }
  const acou::Point& p0 = pts[size_t(best[0])];
  // the listener's frame: the nearest point's track frame turned so its up is the machine's
  V3 lu = p0.up, lr = p0.right, lf = p0.forward;
  if (up)
  {
    const V3 u = acou::norm(V3{up[0], up[1], up[2]});
    if (acou::len(u) > 0.5f)
      lr = acou::norm(turn(p0.up, u, p0.right)), lf = acou::norm(turn(p0.up, u, p0.forward)), lu = u;
  }
  s_lr = lr, s_lu = lu, s_lf = lf;
  // the blend
  float slot_e[acou::SLOTS][acou::BANDS] = {}, slot_t[acou::SLOTS] = {}, slot_tw[acou::SLOTS] = {};
  V3 slot_d[acou::SLOTS] = {};
  float t60[acou::BANDS] = {}, late[acou::BANDS] = {}, early = 0;
  for (int k = 0; k < 2; ++k)
  {
    if (best[k] < 0 || wt[k] <= 0)
      continue;
    const acou::Point& q = pts[size_t(best[k])];
    const acou::PointResult& r = b->bake.results[size_t(best[k])];
    for (int s = 0; s < acou::SLOTS; ++s)
    {
      const acou::Slot& sl = r.slot[s];
      for (int band = 0; band < acou::BANDS; ++band)
        slot_e[s][band] += wt[k] * sl.level[band];
      if (sl.level[1] > 0)
      {
        slot_t[s] += wt[k] * sl.level[1] * sl.delay_ms, slot_tw[s] += wt[k] * sl.level[1];
        // (the slot's direction into the world by that point's own frame)
        slot_d[s] = slot_d[s] + (q.right * sl.dir[0] + q.up * sl.dir[1] + q.forward * sl.dir[2]) * (wt[k] * sl.level[1]);
      }
    }
    const bool open = b->place.size() == pts.size() && b->place[size_t(best[k])] == acou::OPEN;
    const float tail_w = (flags & APP_ACOU_NO_OPEN_TAIL) && open ? 0.f : 1.f;
    for (int band = 0; band < acou::BANDS; ++band)
      t60[band] += wt[k] * r.t60[band], late[band] += wt[k] * r.late[band] * tail_w;
    early += wt[k] * r.early[1];
  }
  const float ref2 = ref_m * ref_m;
  for (int s = 0; s < acou::SLOTS; ++s)
    s_slot_w[s] = V3{0, 0, 0};
  for (int s = 0; s < acou::SLOTS; ++s)
  {
    const float e = slot_e[s][1];
    if (e <= 0 || slot_tw[s] <= 0)
      continue;
    out->er_ms[s] = slot_t[s] / slot_tw[s];
    out->er_amp[s] = std::sqrt(e * ref2);
    out->er_tilt[s] = std::min(2.f, std::sqrt(slot_e[s][2] / e));
    const V3 d = acou::norm(slot_d[s]);
    s_slot_w[s] = d;
    const float x = acou::dot(d, lr), y = acou::dot(d, lu), z = acou::dot(d, lf);
    out->er_az[s] = std::atan2(x, z);
    out->er_el[s] = std::asin(std::max(-1.f, std::min(1.f, y)));
  }
  for (int band = 0; band < acou::BANDS; ++band)
    out->t60[band] = std::max(0.1f, t60[band]);
  out->tail_amp = late[1] > 0 ? std::sqrt(late[1] * ref2) : 0;
  out->tail_tilt = late[1] > 0 ? std::min(2.f, std::sqrt(late[2] / late[1])) : 1;
  out->ref_m = ref_m;
  out->on = 1;
  w->point = best[0];
  w->lap = p0.lap;
  w->gap = std::sqrt(bd[0]);
  w->enclosed = p0.enclosed;
  w->place = b->place.size() == pts.size() ? b->place[size_t(best[0])] : -1;
  w->early_db = db(early), w->late_db = db(late[1]), w->t60_mid = t60[1];
  return 1;
}

extern "C" void app_acou_slot_world(int s, float out[3])
{
  const V3 d = s >= 0 && s < 6 ? s_slot_w[s] : V3{0, 0, 0};
  out[0] = d.x, out[1] = d.y, out[2] = d.z;
}

extern "C" void app_acou_to_listener(const float world[3], float out[3])
{
  const V3 v{world[0], world[1], world[2]};
  out[0] = acou::dot(v, s_lr), out[1] = acou::dot(v, s_lu), out[2] = acou::dot(v, s_lf);
}

extern "C" int app_acou_blocked(const float a[3], const float b[3])
{
  const auto r = ready();
  if (!r || !r->blocker)
    return 0;
  return acou::Blocked(*r->blocker, {a[0], a[1], a[2]}, {b[0], b[1], b[2]}) ? 1 : 0;
}
