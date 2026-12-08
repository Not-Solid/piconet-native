// acou_bake.cpp: the bake (acou_bake.h says the method and its sources) over Embree's tracer.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "acou_bake.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#include <embree4/rtcore.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace acou
{
namespace
{
constexpr float SPEED = 343.f;
constexpr float BIN = 0.002f;  // seconds a histogram bin
constexpr float PI = 3.14159265358979f;
constexpr float MAX_T60 = 8.f;   // seconds: a decay read slower than this is taken as this
// the air's loss, dB a metre, at each band's middle (ISO 9613-1, 20 C, 70 %: ~500 Hz, ~2.5 kHz, ~10 kHz)
constexpr float AIR_DB[BANDS] = {0.002f, 0.012f, 0.11f};

// The tracer: Embree 4 (Apache-2.0; port/native/audio/third_party/embree/README.md says the pin and the build), one
// scene of the course's triangles, its high-quality build (spatial splits), one ray at a time from any thread.
std::atomic<long long> s_budget{0};   // (SetTracerBudget) one tracer's cap on Embree's memory, 0: none

struct Tree
{
  RTCDevice dev = nullptr;
  RTCScene scene = nullptr;
  std::vector<V3> normals;
  std::atomic<long long> bytes{0}, peak{0};   // Embree's memory now and at most (its memory monitor)
  bool over = false;                          // the build refused for the budget
  // (Embree's memory monitor: every allocation and release, from any of its threads)
  static bool monitor(void* p, ssize_t n, bool post)
  {
    Tree* t = static_cast<Tree*>(p);
    const long long cap = s_budget.load();
    if (n > 0 && !post && cap > 0 && t->bytes.load() + n > cap)
    {
      t->over = true;
      return false;
    }
    const long long now = t->bytes += n;
    for (long long m = t->peak.load(); now > m && !t->peak.compare_exchange_weak(m, now);)
      ;
    return true;
  }
  long long held() const { return bytes.load() + (long long)(normals.capacity() * sizeof(V3)); }
  Tree() = default;
  Tree(const Tree&) = delete;
  Tree& operator=(const Tree&) = delete;
  ~Tree()
  {
    if (scene)
      rtcReleaseScene(scene);
    if (dev)
      rtcReleaseDevice(dev);
  }
  // false: Embree could not make the scene (no memory)
  bool build(const std::vector<Tri>& in, int threads)
  {
    char cfg[32];
    std::snprintf(cfg, sizeof cfg, "threads=%d", std::max(1, threads));
    dev = rtcNewDevice(cfg);
    if (!dev)
      return false;
    rtcSetDeviceMemoryMonitorFunction(dev, &Tree::monitor, this);
    scene = rtcNewScene(dev);
    rtcSetSceneBuildQuality(scene, RTC_BUILD_QUALITY_HIGH);
    RTCGeometry g = rtcNewGeometry(dev, RTC_GEOMETRY_TYPE_TRIANGLE);
    float* v = static_cast<float*>(rtcSetNewGeometryBuffer(g, RTC_BUFFER_TYPE_VERTEX, 0, RTC_FORMAT_FLOAT3, 12, in.size() * 3));
    unsigned* ix = static_cast<unsigned*>(rtcSetNewGeometryBuffer(g, RTC_BUFFER_TYPE_INDEX, 0, RTC_FORMAT_UINT3, 12, in.size()));
    if (!v || !ix)
    {
      rtcReleaseGeometry(g);
      return false;
    }
    normals.resize(in.size());
    for (std::size_t i = 0; i < in.size(); ++i)
    {
      const Tri& t = in[i];
      const V3 p[3] = {t.a, t.b, t.c};
      for (int k = 0; k < 3; ++k)
        v[9 * i + 3 * k] = p[k].x, v[9 * i + 3 * k + 1] = p[k].y, v[9 * i + 3 * k + 2] = p[k].z;
      ix[3 * i] = unsigned(3 * i), ix[3 * i + 1] = unsigned(3 * i + 1), ix[3 * i + 2] = unsigned(3 * i + 2);
      normals[i] = norm(cross(t.b - t.a, t.c - t.a));
    }
    rtcCommitGeometry(g);
    rtcAttachGeometry(scene, g);
    rtcReleaseGeometry(g);
    rtcCommitScene(scene);
    return rtcGetDeviceError(dev) == RTC_ERROR_NONE;
  }
  // nearest hit in (1e-3, tmax); false: none. `n` the hit triangle's normal. `any`: any hit (no normal)
  bool hit(V3 o, V3 d, float tmax, float* t_out, V3* n_out, bool any = false) const
  {
    if (any)
    {
      RTCRay r{};
      r.org_x = o.x, r.org_y = o.y, r.org_z = o.z, r.dir_x = d.x, r.dir_y = d.y, r.dir_z = d.z;
      r.tnear = 1e-3f, r.tfar = tmax, r.mask = 0xFFFFFFFFu;
      rtcOccluded1(scene, &r);
      if (r.tfar < 0)
      {
        *t_out = 0, *n_out = {0, 1, 0};
        return true;
      }
      return false;
    }
    RTCRayHit rh{};
    rh.ray.org_x = o.x, rh.ray.org_y = o.y, rh.ray.org_z = o.z, rh.ray.dir_x = d.x, rh.ray.dir_y = d.y, rh.ray.dir_z = d.z;
    rh.ray.tnear = 1e-3f, rh.ray.tfar = tmax, rh.ray.mask = 0xFFFFFFFFu;
    rh.hit.geomID = RTC_INVALID_GEOMETRY_ID;
    rtcIntersect1(scene, &rh);
    if (rh.hit.geomID == RTC_INVALID_GEOMETRY_ID)
      return false;
    *t_out = rh.ray.tfar, *n_out = normals[rh.hit.primID];
    return true;
  }
};

struct Rng
{
  uint64_t s;
  uint32_t next()
  {
    s ^= s << 13, s ^= s >> 7, s ^= s << 17;
    return uint32_t(s >> 11);
  }
  float uni() { return (next() >> 8) * (1.0f / 16777216.0f); }
};

V3 cosine_dir(V3 n, Rng& r)
{
  const float u1 = r.uni(), u2 = r.uni(), rr = std::sqrt(u1), phi = 2 * PI * u2;
  const V3 t = norm(std::fabs(n.x) > 0.5f ? cross(n, {0, 1, 0}) : cross(n, {1, 0, 0}));
  const V3 b = cross(n, t);
  return norm(t * (rr * std::cos(phi)) + b * (rr * std::sin(phi)) + n * std::sqrt(std::max(0.f, 1 - u1)));
}

void trace_point(const Tree& tree, const Point& pt, const BakeOptions& o, uint32_t seed, PointResult& res,
                 long long* rays_cast)
{
  const int bins = int(o.max_time / BIN) + 1;
  std::vector<float> hist(size_t(bins) * BANDS, 0.f);
  Rng rng{0x9E3779B97F4A7C15ull ^ (uint64_t(seed) * 0x2545F4914F6CDD1Dull) ^ 1};
  for (int i = 0; i < 4; ++i)
    rng.next();
  double slot_e[SLOTS][BANDS] = {}, slot_t[SLOTS] = {}, slot_w[SLOTS] = {};
  double slot_dir[SLOTS][3] = {};
  long long cast = 0;
  int escaped = 0;
  const float r2 = o.receiver * o.receiver;
  const float spec_norm = 4.0f / r2;  // a crossing's energy over the sphere's cross-section, against 1/(4 pi) at 1 m
  const float rot = rng.uni() * 2 * PI;
  float air[BANDS];
  for (int b = 0; b < BANDS; ++b)
    air[b] = std::log(10.f) / 10 * AIR_DB[b];  // nepers of energy a metre

  const auto deposit = [&](float time, V3 from_dir, const float* e) {
    const int bin = int(time / BIN);
    if (bin >= bins)
      return;
    for (int b = 0; b < BANDS; ++b)
      hist[size_t(bin) * BANDS + size_t(b)] += e[b];
    if (time >= o.er_start && time < o.er_end)
    {
      const float lx = dot(from_dir, pt.right), ly = dot(from_dir, pt.up), lz = dot(from_dir, pt.forward);
      const float ax = std::fabs(lx), ay = std::fabs(ly), az = std::fabs(lz);
      const int s = ax >= ay && ax >= az ? (lx >= 0 ? 0 : 1) : ay >= az ? (ly >= 0 ? 2 : 3) : (lz >= 0 ? 4 : 5);
      const float w = e[0] + e[1] + e[2];
      for (int b = 0; b < BANDS; ++b)
        slot_e[s][b] += e[b];
      slot_t[s] += double(time) * w, slot_w[s] += w;
      slot_dir[s][0] += lx * w, slot_dir[s][1] += ly * w, slot_dir[s][2] += lz * w;
    }
  };

  for (int ray = 0; ray < o.rays; ++ray)
  {
    // a Fibonacci sphere, turned per point
    const float z = 1 - 2 * (ray + 0.5f) / o.rays, rr = std::sqrt(std::max(0.f, 1 - z * z));
    const float phi = ray * 2.39996323f + rot;
    V3 d{rr * std::cos(phi), z, rr * std::sin(phi)};
    V3 pos = pt.pos;
    float e[BANDS] = {1.f / o.rays, 1.f / o.rays, 1.f / o.rays};
    float path = 0;
    bool specular_seg = false;  // the segment now traced left a specular reflection
    for (int bounce = 0; bounce <= o.bounces; ++bounce)
    {
      float t;
      V3 n;
      ++cast;
      const bool h = tree.hit(pos, d, o.max_path - path, &t, &n);
      const float seg = h ? t : o.max_path - path;
      // the specular part crossing the receiver sphere on this segment
      if (specular_seg)
      {
        const V3 m = pt.pos - pos;
        const float along = dot(m, d);
        if (along > 0 && along < seg && dot(m, m) - along * along <= r2)
        {
          float ee[BANDS];
          for (int b = 0; b < BANDS; ++b)
            ee[b] = e[b] * std::exp(-air[b] * along) * spec_norm;
          deposit((path + along) / SPEED, d * -1.f, ee);
        }
      }
      if (!h)
      {
        if (bounce == 0)
          ++escaped;
        break;
      }
      if (bounce == o.bounces)
        break;
      path += t;
      if (path >= o.max_path)
        break;
      for (int b = 0; b < BANDS; ++b)
        e[b] *= std::exp(-air[b] * t);
      pos = pos + d * t;
      if (dot(n, d) > 0)
        n = n * -1.f;
      pos = pos + n * 1e-3f;
      // the diffusely scattered part sent to the listener (diffuse rain)
      if (o.scattering > 0)
      {
        V3 to = pt.pos - pos;
        const float dist = len(to);
        to = to * (1 / std::max(dist, 1e-3f));
        const float cosl = dot(n, to);
        if (cosl > 0 && dist > 0.1f)
        {
          float tt;
          V3 nn;
          ++cast;
          if (!tree.hit(pos, to, dist - 1e-2f, &tt, &nn, true))
          {
            float ee[BANDS];
            // Lambert: cos / pi a steradian; the receiver's solid angle pi r^2 / d^2 against the direct 1/(4 pi) at 1 m
            const float g = cosl / PI * 4 * PI / std::max(dist * dist, r2);
            for (int b = 0; b < BANDS; ++b)
              ee[b] = e[b] * (1 - o.absorption[b]) * o.scattering * g * std::exp(-air[b] * dist);
            deposit((path + dist) / SPEED, to * -1.f, ee);
          }
        }
      }
      for (int b = 0; b < BANDS; ++b)
        e[b] *= 1 - o.absorption[b];
      if (e[0] + e[1] + e[2] < 1e-7f / o.rays)
        break;
      if (rng.uni() < o.scattering)
        d = cosine_dir(n, rng), specular_seg = false;
      else
        d = norm(d - n * (2 * dot(d, n))), specular_seg = true;
    }
  }
  // the deposit's direction: from the listener toward where the sound comes from
  res.sky = float(escaped) / o.rays;
  for (int s = 0; s < SLOTS; ++s)
  {
    Slot& sl = res.slot[s];
    if (slot_w[s] > 0)
    {
      sl.delay_ms = float(slot_t[s] / slot_w[s] * 1000);
      const double l = std::sqrt(slot_dir[s][0] * slot_dir[s][0] + slot_dir[s][1] * slot_dir[s][1] + slot_dir[s][2] * slot_dir[s][2]);
      for (int k = 0; k < 3; ++k)
        sl.dir[k] = l > 0 ? float(slot_dir[s][k] / l) : 0;
    }
    for (int b = 0; b < BANDS; ++b)
    {
      sl.level[b] = float(slot_e[s][b]);
      res.early[b] += sl.level[b];
    }
  }
  // Schroeder backward integration per band
  const int er_bin = int(o.er_end / BIN);
  for (int b = 0; b < BANDS; ++b)
  {
    std::vector<double> sch(size_t(bins) + 1, 0.0);
    for (int i = bins - 1; i >= 0; --i)
      sch[size_t(i)] = sch[size_t(i) + 1] + hist[size_t(i) * BANDS + size_t(b)];
    double late = 0;
    for (int i = er_bin; i < bins; ++i)
      late += hist[size_t(i) * BANDS + size_t(b)];
    res.late[b] = float(late);
    // regression of 10 log10 of the curve from `start` (normalised there) over [from, to] dB
    const auto fit = [&](int start, double from_db, double to_db) -> float {
      const double total = sch[size_t(start)];
      if (total <= 0)
        return 0;
      double sx = 0, sy = 0, sxx = 0, sxy = 0;
      int n = 0;
      for (int i = start; i < bins; ++i)
      {
        if (sch[size_t(i)] <= 0)
          break;
        const double db = 10 * std::log10(sch[size_t(i)] / total);
        if (db > from_db)
          continue;
        if (db < to_db)
          break;
        const double x = (i + 0.5) * BIN;
        sx += x, sy += db, sxx += x * x, sxy += x * db, ++n;
      }
      if (n < 3)
        return 0;
      const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
      return slope < 0 ? float(std::min(-60 / slope, double(MAX_T60))) : float(MAX_T60);
    };
    // the late decay from the late part's own curve at the receiver (the step from the early part to a sparse late
    // part would otherwise read as a slow decay); the early decay time over the whole curve. (A decay from the energy
    // still in the space, all rays, was tried: on open road it read 5 s from far scenery the listener does not hear.)
    // the late decay time from the late part's centre time (its energy-weighted mean time after the early window):
    // for an exponential decay e^-kt cut at T the mean is 1/k - T/(e^kT - 1); solved for k, T60 = ln(10^6)/k. An
    // integral of the whole late part, far less noisy than a slope fit of a sparse curve (ISO 3382-1's centre time)
    {
      double sum = 0, wsum = 0;
      for (int i = er_bin; i < bins; ++i)
      {
        const double e = hist[size_t(i) * BANDS + size_t(b)];
        sum += e, wsum += e * ((i + 0.5) * BIN - o.er_end);
      }
      const double T = o.max_time - o.er_end;
      if (sum > 0)
      {
        const double m = wsum / sum;
        double lo = 1e-3, hi = 1e4;  // k (1/s)
        if (m >= T / 2)
          res.t60[b] = MAX_T60;
        else
        {
          for (int it = 0; it < 80; ++it)
          {
            const double k = std::sqrt(lo * hi), kt = k * T;
            const double mean = 1 / k - (kt > 600 ? 0 : T / std::expm1(kt));
            (mean > m ? lo : hi) = k;
          }
          res.t60[b] = float(std::min(13.8155 / std::sqrt(lo * hi), double(MAX_T60)));
        }
      }
    }
    res.edt[b] = fit(0, 0, -10);
  }
  *rays_cast += cast;
}
}  // namespace

// Each point `height` above the surface under it along the track's down (a pipe's point starts at its middle and
// comes down to its floor; a road's stays where it is); a cylinder's (above its top) is left.
static void settle(const Tree& tree, std::vector<Point>& pts, float height)
{
  for (Point& p : pts)
  {
    if (p.enclosed == 2)
      continue;
    float t;
    V3 n;
    const V3 from = p.pos + p.up * 1.f;
    if (tree.hit(from, p.up * -1.f, 300.f, &t, &n))
      p.pos = from + p.up * (height - t);
  }
}

// the enclosure of settled points (acou_bake.h Classify)
static std::vector<uint8_t> classify_points(const Tree& tree, const std::vector<Point>& pts)
{
  std::vector<uint8_t> out(pts.size(), OPEN);
  for (std::size_t i = 0; i < pts.size(); ++i)
  {
    const Point& p = pts[i];
    if (p.enclosed == 1 || p.enclosed == 3)
    {
      out[i] = TUBE;
      continue;
    }
    int up_hit = 0, up_n = 0, side_hit = 0, side_n = 0;
    for (int k = 0; k < 32; ++k)
    {
      // a cone of 45 degrees about up
      const float a = k * 2.39996323f, c = 1 - (k + 0.5f) / 32 * (1 - 0.7071f), r = std::sqrt(1 - c * c);
      const V3 d = norm(p.up * c + p.right * (r * std::cos(a)) + p.forward * (r * std::sin(a)));
      float t;
      V3 n;
      up_n++, up_hit += tree.hit(p.pos, d, 100, &t, &n);
      // all round, 10 to 45 degrees up
      const float el = (10 + 35 * ((k * 7) % 32 + 0.5f) / 32) * PI / 180, az = k * 2 * PI / 32;
      const V3 e = norm(p.up * std::sin(el) + (p.right * std::cos(az) + p.forward * std::sin(az)) * std::cos(el));
      side_n++, side_hit += tree.hit(p.pos, e, 60, &t, &n);
    }
    out[i] = up_hit * 2 > up_n ? ROOFED : side_hit * 3 > side_n ? SCENERY : OPEN;
  }
  return out;
}

std::vector<uint8_t> Classify(const Scene& scene)
{
  Tree tree;
  if (!tree.build(scene.tris, 1))
    return {};
  std::vector<Point> pts = scene.points;
  settle(tree, pts, 3.f);
  return classify_points(tree, pts);
}

struct Blocker
{
  Tree tree;
};
BlockerPtr MakeBlocker(const Scene& scene, int threads)
{
  auto b = std::make_shared<Blocker>();
  if (!b->tree.build(scene.tris, threads))
    return nullptr;   // (b->tree.over: the budget's refusal)
  return b;
}
void SetTracerBudget(long long bytes) { s_budget = bytes; }
long long BlockerBytes(const Blocker& b, long long* peak)
{
  if (peak)
    *peak = b.tree.peak.load() + (long long)(b.tree.normals.capacity() * sizeof(V3));
  return b.tree.held();
}
bool Blocked(const Blocker& b, V3 from, V3 to)
{
  V3 d = to - from;
  const float l = len(d);
  if (l < 0.5f)
    return false;
  d = d * (1 / l);
  float t;
  V3 n;
  return b.tree.hit(from, d, l - 0.25f, &t, &n, true);
}

void LowerThisThread()
{
#ifdef _WIN32
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
#else
  if (nice(5) == -1)  // (a thread's own niceness on Linux; refused: it runs at the usual priority)
    return;
#endif
}

Bake BakeScene(const Scene& scene, const BakeOptions& o, BlockerPtr* keep)
{
  Bake bake;
  bake.options = o;
  bake.points = scene.points;
  bake.results.resize(scene.points.size());
  const auto t0 = std::chrono::steady_clock::now();
  auto blocker = std::make_shared<Blocker>();
  Tree& tree = blocker->tree;
  if (!tree.build(scene.tris, o.build_threads > 0 ? o.build_threads : o.threads))
  {
    bake.stats.stopped = true;
    bake.stats.over_budget = tree.over;
    return bake;
  }
  settle(tree, bake.points, o.height);
  bake.place = classify_points(tree, bake.points);
  const auto t1 = std::chrono::steady_clock::now();
  bake.stats.build_seconds = std::chrono::duration<double>(t1 - t0).count();
  std::atomic<int> next{0};
  std::atomic<long long> cast{0};
  const auto work = [&]() {
    if (o.low_priority)
      LowerThisThread();
    long long mine = 0;
    for (int i; (i = next.fetch_add(1)) < int(scene.points.size());)
    {
      if (o.stop && o.stop->load(std::memory_order_relaxed))
        break;
      trace_point(tree, bake.points[size_t(i)], o, o.seed * 7919u + uint32_t(i), bake.results[size_t(i)], &mine);
    }
    cast += mine;
  };
  std::vector<std::thread> pool;
  for (int k = 1; k < std::max(1, o.threads); ++k)
    pool.emplace_back(work);
  work();
  for (auto& t : pool)
    t.join();
  bake.stats.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count();
  bake.stats.rays_cast = cast.load();
  bake.stats.stopped = o.stop && o.stop->load();
  if (keep)
    *keep = blocker;
  return bake;
}

// ---- the file ----
namespace
{
constexpr uint32_t MAGIC = 0x43414E50;  // "PNAC" little-endian
constexpr uint32_t VERSION = 2;  // 2: the cache key after the head, each point's place class after the points
constexpr int FLOATS = 12 + 3 + 1 + SLOTS * (1 + 3 + BANDS) + 4 * BANDS;  // a point's floats
void put(std::vector<uint8_t>& o, const void* p, std::size_t n)
{
  const uint8_t* b = static_cast<const uint8_t*>(p);
  o.insert(o.end(), b, b + n);
}
}  // namespace

bool WriteBake(const Bake& b, const std::string& path, std::string* why)
{
  std::vector<uint8_t> out;
  const uint32_t head[8] = {MAGIC, VERSION, uint32_t(b.points.size()), BANDS, SLOTS, uint32_t(FLOATS),
                            uint32_t(b.options.rays), uint32_t(b.options.bounces)};
  put(out, head, sizeof head);
  put(out, &b.key, sizeof b.key);
  for (std::size_t i = 0; i < b.points.size(); ++i)
  {
    const Point& p = b.points[i];
    const PointResult& r = b.results[i];
    float f[FLOATS];
    int k = 0;
    for (V3 v : {p.pos, p.right, p.up, p.forward})
      f[k++] = v.x, f[k++] = v.y, f[k++] = v.z;
    f[k++] = p.lap, f[k++] = float(p.across), f[k++] = float(p.enclosed);
    f[k++] = r.sky;
    for (const Slot& s : r.slot)
    {
      f[k++] = s.delay_ms;
      for (float d : s.dir)
        f[k++] = d;
      for (float l : s.level)
        f[k++] = l;
    }
    for (const float* a : {r.t60, r.edt, r.late, r.early})
      for (int band = 0; band < BANDS; ++band)
        f[k++] = a[band];
    put(out, f, sizeof f);
  }
  for (std::size_t i = 0; i < b.points.size(); ++i)
    out.push_back(i < b.place.size() ? b.place[i] : uint8_t(0xFF));
  FILE* fp = std::fopen(path.c_str(), "wb");
  if (!fp)
    return *why = "cannot write " + path, false;
  const bool ok = std::fwrite(out.data(), 1, out.size(), fp) == out.size();
  std::fclose(fp);
  if (!ok)
    *why = "short write";
  return ok;
}

bool ReadBakeBytes(const std::vector<uint8_t>& data, Bake* b, std::string* why)
{
  uint32_t head[8];
  if (data.size() < sizeof head)
    return *why = "too short", false;
  std::memcpy(head, data.data(), sizeof head);
  if (head[0] != MAGIC || head[1] != VERSION || head[3] != BANDS || head[4] != SLOTS || head[5] != uint32_t(FLOATS) ||
      data.size() != sizeof head + 8 + std::size_t(head[2]) * (FLOATS * 4 + 1))
    return *why = "not a baked acoustics file of this version", false;
  b->options.rays = int(head[6]), b->options.bounces = int(head[7]);
  std::memcpy(&b->key, data.data() + sizeof head, 8);
  b->points.resize(head[2]), b->results.resize(head[2]);
  const uint8_t* at = data.data() + sizeof head + 8;
  for (uint32_t i = 0; i < head[2]; ++i, at += FLOATS * 4)
  {
    float f[FLOATS];
    std::memcpy(f, at, sizeof f);
    Point& p = b->points[i];
    PointResult& r = b->results[i];
    int k = 0;
    for (V3* v : {&p.pos, &p.right, &p.up, &p.forward})
      v->x = f[k++], v->y = f[k++], v->z = f[k++];
    p.lap = f[k++], p.across = int8_t(f[k++]), p.enclosed = uint8_t(f[k++]);
    r.sky = f[k++];
    for (Slot& s : r.slot)
    {
      s.delay_ms = f[k++];
      for (float& d : s.dir)
        d = f[k++];
      for (float& l : s.level)
        l = f[k++];
    }
    for (float* a : {r.t60, r.edt, r.late, r.early})
      for (int band = 0; band < BANDS; ++band)
        a[band] = f[k++];
  }
  b->place.assign(at, at + head[2]);
  return true;
}

bool ReadBake(const std::string& path, Bake* b, std::string* why)
{
  FILE* fp = std::fopen(path.c_str(), "rb");
  if (!fp)
    return *why = "cannot open " + path, false;
  std::vector<uint8_t> data;
  uint8_t buf[65536];
  for (std::size_t n; (n = std::fread(buf, 1, sizeof buf, fp)) > 0;)
    data.insert(data.end(), buf, buf + n);
  std::fclose(fp);
  return ReadBakeBytes(data, b, why);
}
}  // namespace acou
