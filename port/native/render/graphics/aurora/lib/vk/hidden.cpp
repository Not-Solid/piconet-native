// THE HIDDEN PIXELS (hidden.hpp says what and why).
#include "hidden.hpp"

#include "frame.hpp"
#include "../gx/gx.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <vector>

namespace aurora::vk::hidden {
namespace {
uint32_t env_u(const char* name, uint32_t dflt) {
  const char* v = std::getenv(name);
  return v != nullptr && *v != 0 ? static_cast<uint32_t>(std::strtoul(v, nullptr, 10)) : dflt;
}
bool dst_factor(VkBlendFactor f) {
  return f == VK_BLEND_FACTOR_DST_COLOR || f == VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR || f == VK_BLEND_FACTOR_DST_ALPHA ||
         f == VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA || f == VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
}
bool plain_op(VkBlendOp op) { return op == VK_BLEND_OP_ADD || op == VK_BLEND_OP_SUBTRACT || op == VK_BLEND_OP_REVERSE_SUBTRACT; }
// the target's written channels take nothing from what is under them
bool whole(const pipes::Att& a) {
  if (!a.blend)
    return true;
  const bool rgb = (a.mask & 7u) != 0, al = (a.mask & 8u) != 0;
  const auto& e = a.eq;
  if (rgb && (e.dstColorBlendFactor != VK_BLEND_FACTOR_ZERO || dst_factor(e.srcColorBlendFactor) || !plain_op(e.colorBlendOp)))
    return false;
  if (al && (e.dstAlphaBlendFactor != VK_BLEND_FACTOR_ZERO || dst_factor(e.srcAlphaBlendFactor) || !plain_op(e.alphaBlendOp)))
    return false;
  return true;
}
// (render1-vk56, with the count on) the depth writers that blend, by their targets' state: one line after 100000 such draws
void note_blend_writer(const pipes::DrawZ& dz, uint32_t count, bool discards) {
  static const bool on = env_u("AURORA_VK_OVERDRAW", 0) != 0;
  if (!on)
    return;
  static std::mutex lock;
  static std::map<std::string, uint64_t> seen;
  static uint64_t n = 0;
  std::lock_guard l{lock};
  if (n > 100000)
    return;
  char b[256];
  int at = std::snprintf(b, sizeof b, "targets %u discards %d:", count, discards ? 1 : 0);
  for (uint32_t i = 0; i < count && i < 4 && at < static_cast<int>(sizeof b); ++i) {
    const auto& a = dz.att[i];
    const auto& e = a.eq;
    at += std::snprintf(b + at, sizeof b - at, " [%u mask %x blend %d c %d*%d op %d a %d*%d op %d]", i, a.mask, a.blend ? 1 : 0,
                        e.srcColorBlendFactor, e.dstColorBlendFactor, e.colorBlendOp, e.srcAlphaBlendFactor, e.dstAlphaBlendFactor, e.alphaBlendOp);
  }
  ++seen[b];
  if (++n == 100000)
    for (const auto& [k, v] : seen)
      std::fprintf(stderr, "[vk] overdraw: depth writers that blend (of 100000): %llu %s\n", (unsigned long long)v, k.c_str());
}
}  // namespace

const char* name(Cls c) noexcept {
  switch (c) {
  case Cls::Barrier: return "barrier";
  case Cls::First: return "first (opaque, LEQUAL (GEQUAL reversed), written)";
  case Cls::AlphaWrite: return "alpha-tested, written";
  case Cls::LessWrite: return "LESS, written";
  case Cls::Blend: return "blended / part, not written";
  case Cls::Alpha: return "alpha-tested, not written";
  case Cls::Plain: return "opaque, not written";
  default: return "?";
  }
}
uint32_t mode() noexcept {
  static const uint32_t m = env_u("AURORA_VK_DEPTH_FIRST", 0);
  return m;
}
bool tiny() noexcept {
  static const bool t = env_u("AURORA_VK_TINY", 0) != 0;
  return t;
}
bool tiny_one() noexcept {
  static const bool t = env_u("AURORA_VK_TINY", 0) == 2;
  return t;
}
bool sort_test() noexcept {
  static const bool t = env_u("AURORA_VK_SORT_TEST", 0) != 0;
  return t;
}

Cls classify(const pipes::Recipe& r, uint32_t z, uint32_t count, bool depthTarget, bool stencilTarget, uint16_t& written, Why& why,
             bool blendOff) noexcept {
  written = 0, why = Why::None;
  const pipes::DrawZ dz = pipes::draw_z(r, z);
  bool all = true;
  for (uint32_t i = 0; i < count && i < 4; ++i) {
    written |= static_cast<uint16_t>((dz.att[i].mask & 0xFu) << (4 * i));
    all = all && ((i == 0 && blendOff) || whole(dz.att[i]));
  }
  const bool test = depthTarget && dz.depth, write = test && dz.depthWrite;
  if (stencilTarget && r.stencilMark)
    return why = Why::Stencil, Cls::Barrier;
  if (!write)  // (Vulkan writes depth only where it tests it)
    return !all ? Cls::Blend : r.discards ? Cls::Alpha : Cls::Plain;
  if (!all) {
    note_blend_writer(dz, count, r.discards);
    if (mode() != 3)
      return why = Why::BlendWrite, Cls::Barrier;
    // (render1-vk56) AURORA_VK_DEPTH_FIRST=3, A MEASUREMENT ONLY (the picture is NOT the game's): the depth writers that blend
    // taken as First, to price the depth first where it cannot be exact (and RADV's answer on a depth pass with colour writes 0)
  }
  // (render1-vk56) the depth is REVERSED (gx::UseReversedZ: near 1, far 0): the game's LEQUAL is drawn as GEQUAL, LESS as GREATER
  constexpr VkCompareOp orEqual = gx::UseReversedZ ? VK_COMPARE_OP_GREATER_OR_EQUAL : VK_COMPARE_OP_LESS_OR_EQUAL;
  constexpr VkCompareOp strict = gx::UseReversedZ ? VK_COMPARE_OP_GREATER : VK_COMPARE_OP_LESS;
  if (dz.compare == orEqual)
    return r.discards ? Cls::AlphaWrite : Cls::First;
  if (dz.compare == strict)
    return Cls::LessWrite;
  return why = Why::Compare, Cls::Barrier;
}

void settle(Cls* cls, const uint16_t* written, uint32_t n, Why* why) noexcept {
  for (bool changed = true; changed;) {
    changed = false;
    for (uint32_t a = 0; a < n;) {
      uint32_t b = a;
      uint16_t u = 0;
      while (b < n && cls[b] != Cls::Barrier)
        u |= written[b++];
      for (uint32_t i = a; i < b; ++i)
        if ((cls[i] == Cls::First || cls[i] == Cls::AlphaWrite || cls[i] == Cls::LessWrite) && (written[i] & u) != u)
          cls[i] = Cls::Barrier, changed = true, why != nullptr ? (void)(why[i] = Why::Settled) : (void)0;
      a = b + 1;
    }
  }
}

// ---- the overdraw count ----
namespace {
constexpr uint32_t kQueries = 4096;
// the count's rows: the classes, then the depth-first draws, then a Barrier by its reason (Why 1..4)
constexpr int kFirstTag = static_cast<int>(Cls::Count), kTags = kFirstTag + 5;
const char* tag_name(int k) {
  static const char* const why[] = {"barrier: a stencil mark", "barrier: writes depth and blends / part", "barrier: compare not LEQUAL / LESS",
                                    "barrier: writes part of its group"};
  return k < kFirstTag ? name(static_cast<Cls>(k)) : k == kFirstTag ? "(the depth first)" : why[k - kFirstTag - 1];
}  // (draws a frame counted: past it, left out and said)
struct Slot {
  VkQueryPool stats = VK_NULL_HANDLE, occl = VK_NULL_HANDLE;
  uint32_t used = 0;
  bool pending = false;
  std::vector<std::pair<uint32_t, uint8_t>> of;  // (each query's pass and class; class Count = a depth-first draw)
  std::vector<std::string> passes;
  std::vector<uint64_t> pixels;
};
struct Row {
  uint64_t draws = 0, inv = 0, passed = 0;
};
struct PassRows {
  uint64_t passes = 0, pixels = 0;
  Row rows[kTags];
};
std::mutex g_lock;
std::map<std::string, PassRows> g_rows;
uint64_t g_frames = 0, g_over = 0;
}  // namespace
struct Count {
  const Dev* d = nullptr;
  bool stats = false;
  Slot slots[kInFlight];
  uint32_t at = 0;
  Slot* cur = nullptr;
  uint32_t pass = 0;
  bool open = false;
};

Count* make_count(const Dev& d) noexcept {
  if (env_u("AURORA_VK_OVERDRAW", 0) == 0)
    return nullptr;
  auto* c = new Count;
  c->d = &d, c->stats = d.pipeStats;
  for (Slot& s : c->slots) {
    VkQueryPoolCreateInfo qc{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    qc.queryCount = kQueries;
    if (c->stats) {
      qc.queryType = VK_QUERY_TYPE_PIPELINE_STATISTICS, qc.pipelineStatistics = VK_QUERY_PIPELINE_STATISTIC_FRAGMENT_SHADER_INVOCATIONS_BIT;
      vkCreateQueryPool(d.dev, &qc, nullptr, &s.stats);
    }
    qc.queryType = VK_QUERY_TYPE_OCCLUSION, qc.pipelineStatistics = 0;
    vkCreateQueryPool(d.dev, &qc, nullptr, &s.occl);
  }
  std::fprintf(stderr, "[vk] overdraw: the count is ON (pipeline statistics %d, precise occlusion %d): GPU times are not timing rows\n",
               c->stats ? 1 : 0, d.occlusionPrecise ? 1 : 0);
  return c;
}

void count_begin(const Dev& d, Count* c, VkCommandBuffer cb) noexcept {
  if (c == nullptr)
    return;
  Slot& s = c->slots[c->at];
  c->at = (c->at + 1) % kInFlight;
  c->cur = &s;
  if (s.pending && s.used != 0) {
    std::vector<uint64_t> inv(s.used, 0), passed(s.used, 0);
    if (c->stats)
      (void)vkGetQueryPoolResults(d.dev, s.stats, 0, s.used, sizeof(uint64_t) * s.used, inv.data(), sizeof(uint64_t), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
    (void)vkGetQueryPoolResults(d.dev, s.occl, 0, s.used, sizeof(uint64_t) * s.used, passed.data(), sizeof(uint64_t), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
    std::lock_guard lock{g_lock};
    for (uint32_t p = 0; p < s.passes.size(); ++p) {
      PassRows& pr = g_rows[s.passes[p]];
      ++pr.passes, pr.pixels += s.pixels[p];
    }
    for (uint32_t i = 0; i < s.used; ++i) {
      Row& r = g_rows[s.passes[s.of[i].first]].rows[s.of[i].second];
      ++r.draws, r.inv += inv[i], r.passed += passed[i];
    }
    ++g_frames;
  }
  s.pending = true, s.used = 0, s.of.clear(), s.passes.clear(), s.pixels.clear();
  if (c->stats)
    vkCmdResetQueryPool(cb, s.stats, 0, kQueries);
  vkCmdResetQueryPool(cb, s.occl, 0, kQueries);
}
void count_pass(Count* c, const std::string& pass, uint64_t pixels) noexcept {
  if (c == nullptr || c->cur == nullptr)
    return;
  c->cur->passes.push_back(pass), c->cur->pixels.push_back(pixels);
  c->pass = static_cast<uint32_t>(c->cur->passes.size() - 1);
}
bool draw_begin(Count* c, VkCommandBuffer cb, Cls cls, Why why, bool first) noexcept {
  if (c == nullptr || c->cur == nullptr || c->cur->passes.empty())
    return false;
  Slot& s = *c->cur;
  if (s.used >= kQueries) {
    ++g_over;
    return false;
  }
  const int tag = first ? kFirstTag : cls == Cls::Barrier && why != Why::None ? kFirstTag + static_cast<int>(why) : static_cast<int>(cls);
  s.of.push_back({c->pass, static_cast<uint8_t>(tag)});
  if (c->stats)
    vkCmdBeginQuery(cb, s.stats, s.used, 0);
  vkCmdBeginQuery(cb, s.occl, s.used, c->d->occlusionPrecise ? VK_QUERY_CONTROL_PRECISE_BIT : 0);
  c->open = true;
  return true;
}
void draw_end(Count* c, VkCommandBuffer cb) noexcept {
  if (c == nullptr || !c->open)
    return;
  Slot& s = *c->cur;
  if (c->stats)
    vkCmdEndQuery(cb, s.stats, s.used);
  vkCmdEndQuery(cb, s.occl, s.used);
  ++s.used, c->open = false;
}
void frame_done() noexcept {
  std::lock_guard lock{g_lock};
  if (g_frames < 600)
    return;
  const double f = static_cast<double>(g_frames);
  std::fprintf(stderr, "[vk] overdraw: %llu frames (queries left out %llu); a frame, by pass and class: draws, shader invocations and samples "
               "passed as layers of the pass's pixels\n",
               (unsigned long long)g_frames, (unsigned long long)g_over);
  for (const auto& [pass, pr] : g_rows) {
    if (pr.pixels == 0)
      continue;
    const double px = static_cast<double>(pr.pixels);
    double inv = 0, passed = 0, draws = 0;
    for (const Row& r : pr.rows)
      inv += static_cast<double>(r.inv), passed += static_cast<double>(r.passed), draws += static_cast<double>(r.draws);
    std::fprintf(stderr, "[vk] overdraw row: %s | (all) | passes %.2f draws %.1f | shaded %.3f layers | passed %.3f layers\n", pass.c_str(),
                 static_cast<double>(pr.passes) / f, draws / f, inv / px, passed / px);
    for (int k = 0; k < kTags; ++k) {
      const Row& r = pr.rows[k];
      if (r.draws == 0)
        continue;
      std::fprintf(stderr, "[vk] overdraw row: %s | %s | passes %.2f draws %.1f | shaded %.3f layers | passed %.3f layers\n", pass.c_str(),
                   tag_name(k), static_cast<double>(pr.passes) / f,
                   static_cast<double>(r.draws) / f, static_cast<double>(r.inv) / px, static_cast<double>(r.passed) / px);
    }
  }
  g_rows.clear(), g_frames = 0, g_over = 0;
}
}  // namespace aurora::vk::hidden
