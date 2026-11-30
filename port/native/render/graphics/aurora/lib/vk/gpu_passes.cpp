// THE GPU's TIME BY PASS (gpu_passes.hpp says what it is).
#include "gpu_passes.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <vector>

namespace aurora::vk::gpu_passes {
namespace {
constexpr uint32_t kMax = 1024;  // (marks a command buffer: past it a frame's further marks are left out, counted)

struct Mark {
  std::string pass, row;
  uint32_t draws = 0, binds = 0, changes = 0;
  uint64_t verts = 0;
};
}  // namespace
struct Stamps {
  VkQueryPool pool = VK_NULL_HANDLE;
  bool walk = false;            // (the walk's: its frames are the table's frames; the tail's rows are a share of its own presents)
  uint32_t used = 0;            // (stamps written: the start + one a mark)
  std::vector<Mark> marks;      // (marks[i] closes at stamp i + 1)
  std::vector<std::string> passes;
  bool pending = false;
};
namespace {
struct Row {
  double ms = 0;
  uint64_t segs = 0, draws = 0, binds = 0, changes = 0, verts = 0;
};
struct PassRow {
  uint64_t passes = 0;
};
std::mutex g_lock;
std::map<std::pair<std::string, std::string>, Row> g_rows;
std::map<std::string, PassRow> g_passes;
uint64_t g_walkFrames = 0, g_tailFrames = 0, g_overflow = 0, g_windowStart = 0;
double g_walkMs = 0, g_tailMs = 0;

void read(const Dev& d, Stamps& s) {
  if (!s.pending || s.used < 2)
    return;
  s.pending = false;
  uint64_t ts[kMax]{};
  if (vkGetQueryPoolResults(d.dev, s.pool, 0, s.used, sizeof(uint64_t) * s.used, ts, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS)
    return;
  const double period = d.props.limits.timestampPeriod / 1e6;
  std::lock_guard lock{g_lock};
  double total = 0;
  for (uint32_t i = 0; i + 1 < s.used && i < s.marks.size(); ++i) {
    const Mark& m = s.marks[i];
    const double ms = ts[i + 1] >= ts[i] ? static_cast<double>(ts[i + 1] - ts[i]) * period : 0.0;
    Row& r = g_rows[{m.pass, m.row}];
    r.ms += ms, ++r.segs, r.draws += m.draws, r.binds += m.binds, r.changes += m.changes, r.verts += m.verts;
    total += ms;
  }
  for (const std::string& p : s.passes)
    ++g_passes[p].passes;
  if (s.walk)
    ++g_walkFrames, g_walkMs += total;
  else
    ++g_tailFrames, g_tailMs += total;
}
}  // namespace

bool on() noexcept {
  static const bool v = [] {
    const char* e = std::getenv("AURORA_GPU_PASSES");
    return e != nullptr && (e[0] == '1' || e[0] == '2');
  }();
  return v;
}
bool by_place() noexcept {
  static const bool v = [] {
    const char* e = std::getenv("AURORA_GPU_PASSES");
    return e != nullptr && e[0] == '2';
  }();
  return v;
}

Stamps* make(const Dev& d, bool walk) noexcept {
  if (!on())
    return nullptr;
  auto* s = new Stamps;
  VkQueryPoolCreateInfo qc{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
  qc.queryType = VK_QUERY_TYPE_TIMESTAMP, qc.queryCount = kMax;
  if (vkCreateQueryPool(d.dev, &qc, nullptr, &s->pool) != VK_SUCCESS) {
    delete s;
    return nullptr;
  }
  s->walk = walk;
  s->marks.reserve(256);
  return s;
}

void begin(const Dev& d, Stamps* s, VkCommandBuffer cb) noexcept {
  if (s == nullptr)
    return;
  read(d, *s);
  s->marks.clear(), s->passes.clear();
  vkCmdResetQueryPool(cb, s->pool, 0, kMax);
  vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, s->pool, 0);
  s->used = 1, s->pending = true;
}

void mark(Stamps* s, VkCommandBuffer cb, const char* pass, const char* row, uint32_t draws, uint32_t binds,
          uint32_t changes, uint64_t verts) noexcept {
  if (s == nullptr || s->used == 0)
    return;
  if (s->used >= kMax) {
    std::lock_guard lock{g_lock};
    ++g_overflow;
    return;
  }
  vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, s->pool, s->used++);
  s->marks.push_back({pass, row, draws, binds, changes, verts});
}

void pass(Stamps* s, const std::string& p) noexcept {
  if (s != nullptr)
    s->passes.push_back(p);
}

void frame_done(uint64_t frameId) noexcept {
  if (!on())
    return;
  std::lock_guard lock{g_lock};
  if (g_walkFrames < 600)
    return;
  const double f = static_cast<double>(g_walkFrames), tf = g_tailFrames != 0 ? static_cast<double>(g_tailFrames) : 1.0;
  std::fprintf(stderr, "[vk] gpu passes: frames %llu..%llu: walk %llu frames, GPU %.3f ms a frame (sum of rows); tail %llu presents, GPU %.3f ms "
               "a present; marks left out %llu\n", (unsigned long long)g_windowStart, (unsigned long long)frameId, (unsigned long long)g_walkFrames,
               g_walkMs / f, (unsigned long long)g_tailFrames, g_tailMs / tf, (unsigned long long)g_overflow);
  // (rows by time, largest first: ms a frame, segments, draws, binds, pipeline changes a frame; the tail's a present)
  std::vector<std::pair<double, const std::pair<const std::pair<std::string, std::string>, Row>*>> order;
  for (const auto& kv : g_rows) {
    const bool tail = kv.first.first.rfind("tail", 0) == 0;
    order.push_back({kv.second.ms / (tail ? tf : f), &kv});
  }
  std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  for (const auto& [ms, kv] : order) {
    const bool tail = kv->first.first.rfind("tail", 0) == 0;
    const double n = tail ? tf : f;
    const Row& r = kv->second;
    const auto pit = g_passes.find(kv->first.first);
    std::fprintf(stderr, "[vk] gpu row: %8.4f ms | %-44s | %-26s | segs %6.2f passes %5.2f draws %7.1f binds %7.1f changes %7.1f verts %10.0f\n", ms,
                 kv->first.first.c_str(), kv->first.second.c_str(), r.segs / n, pit != g_passes.end() ? pit->second.passes / n : 0.0,
                 r.draws / n, r.binds / n, r.changes / n, r.verts / n);
  }
  g_rows.clear(), g_passes.clear();
  g_walkFrames = g_tailFrames = g_overflow = 0, g_walkMs = g_tailMs = 0, g_windowStart = frameId + 1;
}
}  // namespace aurora::vk::gpu_passes
