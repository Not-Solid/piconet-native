// acou_tool: the offline bake of one course (experiment acoustics-1), for measuring.
//   acou_tool COLI_COURSEnn.lz MODELS... [--out FILE] [--csv FILE] [--rays N] [--bounces N] [--threads N] [--build-threads N]
//             [--seed N] [--spacing M] [--across 1|3] [--reach M] [--census] [--compare FILE]
// MODELS: stNN.gma.lz first, then the model files the placements may name (bg/*.gma.lz, init/race.gma), packed or not.
// --census: the scene only (no trace). --compare: per-point differences against another bake of the same points.
// Built by hand against Embree's objects (third_party/embree/build-embree.sh linux OUT):
//   clang++ -O2 -march=x86-64-v3 -std=c++17 -fno-pic -no-pie -I third_party/embree/include
//     -I third_party/embree/include/embree4 -I EMBREE_SRC/include acou_tool.cpp acou_bake.cpp acou_scene.cpp
//     OUT/embree/*.o -lpthread
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <sys/resource.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "acou_bake.h"
#include "acou_scene.h"

namespace
{
std::vector<uint8_t> slurp(const std::string& p)
{
  std::vector<uint8_t> d;
  FILE* f = std::fopen(p.c_str(), "rb");
  if (!f)
    return d;
  uint8_t buf[65536];
  for (std::size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;)
    d.insert(d.end(), buf, buf + n);
  std::fclose(f);
  return d;
}
std::vector<uint8_t> unpacked(const std::string& p)
{
  std::vector<uint8_t> d = slurp(p), u;
  if (p.size() > 3 && p.compare(p.size() - 3, 3, ".lz") == 0)
    return acou::Unpack(d, &u) ? u : std::vector<uint8_t>{};
  return d;
}
float db(float x) { return x > 0 ? 10 * std::log10(x) : -99.f; }
}  // namespace

int main(int argc, char** argv)
{
  std::vector<std::string> files;
  std::string out, csv, compare;
  acou::Options so;
  acou::BakeOptions bo;
  bool census = false;
  std::string tris_out;
  for (int i = 1; i < argc; ++i)
  {
    const std::string a = argv[i];
    const auto next = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
    if (a == "--out") out = next();
    else if (a == "--csv") csv = next();
    else if (a == "--compare") compare = next();
    else if (a == "--rays") bo.rays = std::atoi(next().c_str());
    else if (a == "--bounces") bo.bounces = std::atoi(next().c_str());
    else if (a == "--threads") bo.threads = std::atoi(next().c_str());
    else if (a == "--build-threads") bo.build_threads = std::atoi(next().c_str());
    else if (a == "--seed") bo.seed = uint32_t(std::atoi(next().c_str()));
    else if (a == "--spacing") so.spacing = float(std::atof(next().c_str()));
    else if (a == "--across") so.across = std::atoi(next().c_str());
    else if (a == "--reach") so.reach = float(std::atof(next().c_str()));
    else if (a == "--height") so.height = float(std::atof(next().c_str()));
    else if (a == "--census") census = true;
    else if (a == "--tris") tris_out = next();
    else files.push_back(a);
  }
  if (files.size() < 2)
  {
    std::fprintf(stderr, "acou_tool COLI_COURSEnn.lz stNN.gma.lz [more model files] [options]\n");
    return 2;
  }
  const auto t0 = std::chrono::steady_clock::now();
  const std::vector<uint8_t> coli = unpacked(files[0]);
  std::vector<acou::ModelFile> models;
  for (std::size_t i = 1; i < files.size(); ++i)
  {
    acou::ModelFile m;
    m.name = files[i].substr(files[i].find_last_of('/') + 1);
    m.data = unpacked(files[i]);
    if (!m.data.empty())
      models.push_back(std::move(m));
  }
  const auto t1 = std::chrono::steady_clock::now();
  acou::Scene scene;
  std::string why;
  if (!acou::BuildScene(coli, models, so, &scene, &why))
  {
    std::fprintf(stderr, "scene: %s\n", why.c_str());
    return 1;
  }
  const auto t2 = std::chrono::steady_clock::now();
  const acou::Census& c = scene.census;
  std::printf("course %s: lap %.0f m, %d roots, %d nodes, %d checkpoints; rings road %d pipe %d cylinder %d open %d, "
              "tall-rail rings %d\n",
              files[0].c_str(), c.lap_length, c.roots, c.nodes, c.checkpoints, c.leaves_road, c.leaves_pipe,
              c.leaves_cylinder, c.leaves_open, c.rail_tall);
  std::printf("placements %d: drawn %d, far %d, skinned %d, missing %d; meshes body %d glow %d unknown %d; venue file %s\n",
              c.placements, c.placements_drawn, c.placements_far, c.placements_skinned, c.placements_missing,
              c.meshes_body, c.meshes_glow, c.meshes_unknown, c.venue_file.c_str());
  std::printf("collision: tris %d quads %d (kinds 8+ left out %d); collider polygons %d\n", c.coll_tris, c.coll_quads,
              c.coll_left_out, c.collider_polys);
  std::printf("triangles %ld of %ld within reach: road %ld rail %ld tube %ld model %ld collision %ld collider %ld; "
              "points %zu\n",
              c.tris, c.tris_before_reach, c.by_origin[0], c.by_origin[1], c.by_origin[2], c.by_origin[3],
              c.by_origin[4], c.by_origin[5], scene.points.size());
  std::printf("placements not drawn for one player %d, the same model at the same place again %d; triangle radius (after cutting) <2 m %ld, <10 %ld, <40 %ld\n",
              c.placements_not_one, c.placements_twice, c.size_bins[0], c.size_bins[1], c.size_bins[2]);
  std::printf("time: read+unpack %.3f s, scene %.3f s\n", std::chrono::duration<double>(t1 - t0).count(),
              std::chrono::duration<double>(t2 - t1).count());
  if (!tris_out.empty())
  {
    FILE* f = std::fopen(tris_out.c_str(), "wb");
    for (const acou::Tri& t : scene.tris)
    {
      const float v[10] = {t.a.x, t.a.y, t.a.z, t.b.x, t.b.y, t.b.z, t.c.x, t.c.y, t.c.z, float(t.origin)};
      std::fwrite(v, sizeof v, 1, f);
    }
    std::fclose(f);
  }
  if (census)
  {
    const std::vector<uint8_t> cls = acou::Classify(scene);
    int n[4] = {};
    for (uint8_t k : cls)
      n[k]++;
    const double all = std::max<std::size_t>(1, cls.size());
    std::printf("enclosure: open %d (%.0f%%), close scenery %d (%.0f%%), roofed %d (%.0f%%), tube %d (%.0f%%); "
                "smallest share %.1f%%\n",
                n[0], 100 * n[0] / all, n[1], 100 * n[1] / all, n[2], 100 * n[2] / all, n[3], 100 * n[3] / all,
                100 * std::min({n[0], n[1], n[2], n[3]}) / all);
    if (!csv.empty())
    {
      FILE* f = std::fopen(csv.c_str(), "w");
      std::fprintf(f, "lap,x,y,z,enclosed,class\n");
      for (std::size_t i = 0; i < scene.points.size(); ++i)
      {
        const acou::Point& p = scene.points[i];
        std::fprintf(f, "%.1f,%.1f,%.1f,%.1f,%d,%d\n", p.lap, p.pos.x, p.pos.y, p.pos.z, p.enclosed, cls[i]);
      }
      std::fclose(f);
    }
    return 0;
  }
  acou::BlockerPtr keep;
  const acou::Bake bake = acou::BakeScene(scene, bo, &keep);
  {  // (combo-1) what a program's bake holds for the race, and the points' widest lap gap
    long long peak = 0;
    const long long tracer = keep ? acou::BlockerBytes(*keep, &peak) : 0;
    const double own = double(bake.points.size() * sizeof(acou::Point) + bake.results.size() * sizeof(acou::PointResult) +
                              2 * bake.place.size());
    std::vector<float> laps;
    for (const acou::Point& p : bake.points)
      laps.push_back(p.lap);
    std::sort(laps.begin(), laps.end());
    float gap = 0, at = 0;
    for (std::size_t i = 0; i < laps.size(); ++i)
    {
      const float d = i + 1 < laps.size() ? laps[i + 1] - laps[i] : laps[0] + c.lap_length - laps[i];
      if (d > gap)
        gap = d, at = laps[i];
    }
    std::printf("held: tracer %.1f MB (its build's most %.1f MB), points' records %.2f MB; widest lap gap between "
                "points %.1f m at %.0f m\n", tracer / 1048576.0, peak / 1048576.0, own / 1048576.0, gap, at);
  }
  rusage ru{};
  getrusage(RUSAGE_SELF, &ru);
  std::printf("bake: %d threads, %d rays x %d bounces a point, %zu points: tree and classes %.3f s, trace %.3f s "
              "(%.2f ms a point a thread), %.1f M rays cast (%.2f M a second); peak memory %.0f MB\n",
              bo.threads, bo.rays, bo.bounces, scene.points.size(), bake.stats.build_seconds, bake.stats.seconds,
              bake.stats.seconds * 1000 * bo.threads / std::max<std::size_t>(1, scene.points.size()),
              bake.stats.rays_cast / 1e6, bake.stats.rays_cast / 1e6 / std::max(1e-9, bake.stats.seconds),
              ru.ru_maxrss / 1024.0);
  if (!out.empty())
  {
    if (!acou::WriteBake(bake, out, &why))
      std::fprintf(stderr, "%s\n", why.c_str());
    FILE* f = std::fopen(out.c_str(), "rb");
    std::fseek(f, 0, SEEK_END);
    std::printf("file %s: %ld bytes\n", out.c_str(), std::ftell(f));
    std::fclose(f);
  }
  if (!csv.empty())
  {
    FILE* f = std::fopen(csv.c_str(), "w");
    std::fprintf(f, "lap,across,enclosed,sky,t60_lo,t60_mid,t60_hi,edt_mid,early_db_mid,late_db_lo,late_db_mid,late_db_hi");
    for (int s = 0; s < acou::SLOTS; ++s)
      std::fprintf(f, ",s%d_ms,s%d_db", s, s);
    std::fprintf(f, "\n");
    for (std::size_t i = 0; i < bake.points.size(); ++i)
    {
      const acou::Point& p = bake.points[i];
      const acou::PointResult& r = bake.results[i];
      std::fprintf(f, "%.1f,%d,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.2f,%.2f,%.2f,%.2f", p.lap, p.across, p.enclosed, r.sky,
                   r.t60[0], r.t60[1], r.t60[2], r.edt[1], db(r.early[1]), db(r.late[0]), db(r.late[1]), db(r.late[2]));
      for (const acou::Slot& s : r.slot)
        std::fprintf(f, ",%.1f,%.2f", s.delay_ms, db(s.level[1]));
      std::fprintf(f, "\n");
    }
    std::fclose(f);
  }
  if (!compare.empty())
  {
    acou::Bake ref;
    if (!acou::ReadBake(compare, &ref, &why) || ref.points.size() != bake.points.size())
    {
      std::fprintf(stderr, "compare: %s\n", why.empty() ? "a different number of points" : why.c_str());
      return 1;
    }
    // per band: decay time (relative error), early and late level (dB), over points the reference can say
    for (int b = 0; b < acou::BANDS; ++b)
    {
      std::vector<double> et, ee, el;
      for (std::size_t i = 0; i < bake.points.size(); ++i)
      {
        const acou::PointResult &q = bake.results[i], &r = ref.results[i];
        if (r.t60[b] > 0.05f && q.t60[b] > 0)
          et.push_back(std::fabs(q.t60[b] - r.t60[b]) / r.t60[b]);
        if (r.early[b] > 1e-6f)
          ee.push_back(std::fabs(db(q.early[b]) - db(r.early[b])));
        if (r.late[b] > 1e-6f)
          el.push_back(std::fabs(db(q.late[b]) - db(r.late[b])));
      }
      const auto stat = [](std::vector<double> v, const char* what, const char* unit) {
        if (v.empty())
          return std::printf("  %s: none\n", what), void();
        std::sort(v.begin(), v.end());
        double m = 0;
        for (double x : v)
          m += x;
        std::printf("  %s: mean %.3f, median %.3f, 90%% %.3f, max %.3f %s over %zu points\n", what, m / v.size(),
                    v[v.size() / 2], v[v.size() * 9 / 10], v.back(), unit, v.size());
      };
      std::printf("against %s, band %d:\n", compare.c_str(), b);
      stat(et, "decay time T20 error", "(share)");
      stat(ee, "early level error", "dB");
      stat(el, "late level error", "dB");
    }
  }
  return 0;
}
