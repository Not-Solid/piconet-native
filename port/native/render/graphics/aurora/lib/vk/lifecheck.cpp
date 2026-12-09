// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// (amd-6) THE LIFE CHECK (lifecheck.hpp says what and why).
#include "lifecheck.hpp"

#include "vk.hpp"  // (vk_try)
#include "../gfx/pipeline_cache.hpp"  // (ms_since_process_start)

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace aurora::vk::lifecheck {
namespace {
enum Kind : uint8_t { KBuffer, KImage, KView, KSet, KPipeline, KSampler, KCmd };
const char* kind_name(Kind k) {
  static const char* const n[] = {"buffer", "image", "view", "descriptor set", "pipeline", "sampler", "command buffer"};
  return n[k];
}
struct Obj {
  Kind kind = KBuffer;
  bool dead = false;
  bool uab = false;               // (a set of an update-after-bind layout: the texture table's)
  VkDeviceSize size = 0;          // (a buffer's; 0: not known)
  void* mapped = nullptr;
  uint64_t image = 0;             // (a view's image)
  uint64_t pool = 0;              // (a set's pool)
  uint32_t w = 0, h = 0;          // (an image's)
  const char* what = "";          // (who made it, where known)
  const char* deadBy = nullptr;   // (who let it go)
  uint64_t deadFrame = 0;
  double deadMs = 0;
  uint32_t version = 0;           // (a set's writes)
};
struct Desc {  // (one descriptor a set holds)
  uint64_t h = 0;
  Kind kind = KBuffer;
  bool dynamic = false;
  VkDeviceSize off = 0, range = 0;  // (a buffer's)
};
enum RefKind : uint8_t { RObj, RSet, RIndex, RIndirect, RRange, RExec };
struct Ref {
  RefKind rk = RObj;
  Kind kind = KBuffer;
  bool write = false;      // (RRange: written by a copy)
  uint64_t h = 0;
  VkDeviceSize off = 0, len = 0;  // (RRange / RIndex: the bytes [off, off + len) of h)
  uint32_t dyn = UINT32_MAX;      // (RSet: its dynamic offset)
  uint32_t ver = 0;               // (RSet: its version when bound)
  uint32_t n = 0, stride = 0;     // (RIndirect)
  uint64_t ib = 0;                // (RIndirect: the index buffer bound then)
  VkDeviceSize ibOff = 0;
  uint8_t isz = 2;
  uint64_t hash = 0;              // (RIndirect: its commands at its first submit)
  bool hashed = false;
  uint64_t set0 = 0;              // (RIndirect / RIndex: the set bound at set 0 then: the engine's slots and data, amd-6)
  uint32_t fi = 0, ni = 0;        // (RIndex: its instances [fi, fi + ni))
  int32_t pass = -1;
  const char* call = "";
};
struct CbRec {
  std::vector<Ref> refs;
  uint64_t ib = 0;
  VkDeviceSize ibOff = 0;
  uint8_t isz = 2;
  uint64_t frame = 0;     // (the frame walked when it was begun)
  uint32_t submits = 0;   // (submitted so far: a later submit runs it AGAIN)
  uint64_t bound[4]{};    // (the sets bound now, graphics)
  uint32_t areaW = 0, areaH = 0;          // (the rendering begun last: its area)
  std::vector<uint64_t> pushed;           // (the views the push last made named)
  uint64_t pipe = 0;                      // (the pipeline bound last)
};
// (amd-6) THE ENGINE's BUFFERS (batch.cpp make_gpu: set 0's bindings 2 the slots, 3 the slots before, 4 the data) and what the CPU
// wrote into them (upload.cpp write / copy, in order: the bytes the GPU holds once that frame's staged copies ran)
struct Watched {
  const char* role = "";
  std::vector<uint8_t> shadow;
};
std::unordered_map<uint64_t, Watched> g_watched;
struct Pending {
  VkFence fence = VK_NULL_HANDLE;
  uint64_t frame = 0, serial = 0;
  const char* kind = "";
  double ms = 0;
  std::unordered_set<uint64_t> names;  // (every object and command buffer it names)
};

// ---- the real entry points ----
struct Real {
#define LC_REAL(n) PFN_##n n = nullptr;
  LC_REAL(vkCreateImageView) LC_REAL(vkCreateImage) LC_REAL(vkCreateBuffer) LC_REAL(vkDestroyImageView) LC_REAL(vkDestroyBuffer)
  LC_REAL(vkDestroyImage) LC_REAL(vkFreeMemory) LC_REAL(vkCreateDescriptorSetLayout) LC_REAL(vkAllocateDescriptorSets)
  LC_REAL(vkFreeDescriptorSets) LC_REAL(vkResetDescriptorPool) LC_REAL(vkDestroyDescriptorPool) LC_REAL(vkUpdateDescriptorSets)
  LC_REAL(vkFreeCommandBuffers) LC_REAL(vkBeginCommandBuffer) LC_REAL(vkDestroyPipeline) LC_REAL(vkDestroySampler)
  LC_REAL(vkCmdBindPipeline) LC_REAL(vkCmdBindDescriptorSets) LC_REAL(vkCmdPushDescriptorSetKHR) LC_REAL(vkCmdBindIndexBuffer)
  LC_REAL(vkCmdBindVertexBuffers) LC_REAL(vkCmdDrawIndexed) LC_REAL(vkCmdDrawIndexedIndirect) LC_REAL(vkCmdBeginRendering)
  LC_REAL(vkCmdPipelineBarrier2) LC_REAL(vkCmdCopyBuffer) LC_REAL(vkCmdCopyBufferToImage) LC_REAL(vkCmdCopyImageToBuffer)
  LC_REAL(vkCmdCopyImage) LC_REAL(vkCmdResolveImage) LC_REAL(vkCmdClearColorImage) LC_REAL(vkCmdFillBuffer)
  LC_REAL(vkCmdExecuteCommands) LC_REAL(vkQueueSubmit2) LC_REAL(vkWaitForFences) LC_REAL(vkResetFences) LC_REAL(vkDeviceWaitIdle)
  LC_REAL(vkGetFenceStatus) LC_REAL(vkCmdDraw)
#undef LC_REAL
} g_real;
VkDevice g_dev = VK_NULL_HANDLE;

std::mutex g_lk;
std::unordered_map<uint64_t, Obj> g_objs;
std::unordered_map<uint64_t, std::unordered_map<uint32_t, Desc>> g_sets;  // (a set's contents: binding << 16 | element)
std::unordered_set<uint64_t> g_uabLayouts;
std::unordered_map<VkCommandBuffer, CbRec> g_cbs;
std::deque<Pending> g_pending;
uint64_t g_serial = 0;
std::deque<std::string> g_strings;  // (interned: sites, pass labels; kept for the run)
std::vector<const char*> g_passNames;
std::unordered_map<std::string, int32_t> g_passIds;
std::atomic<uint64_t> g_frame{0};
std::atomic<uint64_t> g_submits{0}, g_named{0};
thread_local const char* t_site = nullptr;
thread_local const char* t_kind = nullptr;
thread_local int32_t t_pass = -1;

// ---- the findings ----
enum Finding : uint32_t {
  FDead, FSetDead, FTableDead, FPast, FLetGoPending, FSetPending, FRecordPending, FIndirect, FSetAfterBind, FIndices, FFence, FDeadUse,
  FSlot, FData, FBase, FTwin, FSmall, FCount
};
const char* const kFindingNames[FCount] = {"a dead object named", "a bound set holds a dead object", "a texture table slot names a dead view",
                                           "past a buffer's end", "let go while a submit not done names it",
                                           "a set written while a submit not done binds it", "a command buffer begun again while a submit not done runs it",
                                           "indirect commands changed since recorded", "a set (not update-after-bind) written after its bind",
                                           "indices rewritten under a draw run again", "a fence reset while its submit is not done",
                                           "a dead object written or begun",
                                           "an instance past the slots (or the slots before)", "a slot's data (user0) past the data buffer",
                                           "a record's base (fzr_data[user0 + 20]) past the data buffer",
                                           "a motion twin's index out of range IF the form is a generated one (gen_prev; often another form's data)",
                                           "a pass samples an image smaller than its target"};
std::atomic<uint64_t> g_found[FCount];
void say(Finding f, const char* fmt, ...) {
  const uint64_t n = g_found[f].fetch_add(1) + 1;
  if (n > 48)
    return;
  char b[1024];
  va_list a;
  va_start(a, fmt);
  std::vsnprintf(b, sizeof b, fmt, a);
  va_end(a);
  std::fprintf(stderr, "[vk-life] FAILURE (%s, #%llu): %s\n", kFindingNames[f], static_cast<unsigned long long>(n), b);
}

const char* intern(std::string s) {  // (g_lk held)
  g_strings.push_back(std::move(s));
  return g_strings.back().c_str();
}
const char* pass_name(int32_t p) { return p >= 0 && static_cast<size_t>(p) < g_passNames.size() ? g_passNames[static_cast<size_t>(p)] : "(no pass)"; }

// an object's words: its kind, handle, size, who made it, and if dead who let it go
std::string words(uint64_t h) {
  char b[512];
  const auto it = g_objs.find(h);
  if (it == g_objs.end()) {
    std::snprintf(b, sizeof b, "0x%llx (not known to the check)", static_cast<unsigned long long>(h));
    return b;
  }
  const Obj& o = it->second;
  int at = std::snprintf(b, sizeof b, "%s 0x%llx", kind_name(o.kind), static_cast<unsigned long long>(h));
  if (o.kind == KBuffer && o.size != 0)
    at += std::snprintf(b + at, sizeof b - at, " (%llu bytes)", static_cast<unsigned long long>(o.size));
  if (o.kind == KImage && o.w != 0)
    at += std::snprintf(b + at, sizeof b - at, " (%ux%u)", o.w, o.h);
  if (o.kind == KView && o.image != 0)
    at += std::snprintf(b + at, sizeof b - at, " (of image 0x%llx)", static_cast<unsigned long long>(o.image));
  if (o.what[0] != 0)
    at += std::snprintf(b + at, sizeof b - at, " made by %s", o.what);
  if (o.dead)
    std::snprintf(b + at, sizeof b - at, "; LET GO by %s, at frame %llu walked, %.0f ms", o.deadBy != nullptr ? o.deadBy : "?",
                  static_cast<unsigned long long>(o.deadFrame), o.deadMs);
  return b;
}
Obj* find(uint64_t h) {
  const auto it = g_objs.find(h);
  return it != g_objs.end() ? &it->second : nullptr;
}
bool dead(uint64_t h) {
  const Obj* o = find(h);
  if (o == nullptr)
    return false;
  if (o->dead)
    return true;
  return o->kind == KView && o->image != 0 && dead(o->image);
}

// ---- pending submits ----
void prune() {  // (g_lk held) the submits whose fences signalled
  for (auto it = g_pending.begin(); it != g_pending.end();) {
    if (it->fence == VK_NULL_HANDLE || g_real.vkGetFenceStatus(g_dev, it->fence) == VK_SUCCESS)
      it = g_pending.erase(it);
    else
      ++it;
  }
}
const Pending* pending_naming(uint64_t h) {  // (g_lk held)
  prune();
  for (const Pending& p : g_pending)
    if (p.names.count(h) != 0)
      return &p;
  return nullptr;
}
const char* site_now(const char* fallback) { return t_site != nullptr ? t_site : fallback; }

void kill(uint64_t h, Kind k, const char* by) {  // (g_lk held)
  Obj& o = g_objs[h];
  if (o.dead)
    return;
  o.kind = k;
  o.dead = true, o.deadBy = by, o.deadFrame = g_frame.load(), o.deadMs = gfx::ms_since_process_start();
  if (const Pending* p = pending_naming(h))
    say(FLetGoPending, "%s; the submit not done: frame %llu (%s, submitted at %.0f ms)", words(h).c_str(),
        static_cast<unsigned long long>(p->frame), p->kind, p->ms);
}

// ---- recording ----
CbRec& rec(VkCommandBuffer cb) { return g_cbs[cb]; }  // (g_lk held)
void ref(VkCommandBuffer cb, Ref r) {  // (g_lk held)
  r.pass = t_pass;
  rec(cb).refs.push_back(r);
}
void obj_ref(VkCommandBuffer cb, Kind k, uint64_t h, const char* call) {
  if (h == 0)
    return;
  Ref r;
  r.rk = RObj, r.kind = k, r.h = h, r.call = call;
  ref(cb, r);
}
void range_ref(VkCommandBuffer cb, uint64_t buf, VkDeviceSize off, VkDeviceSize len, bool write, const char* call) {
  if (buf == 0)
    return;
  Ref r;
  r.rk = RRange, r.kind = KBuffer, r.h = buf, r.off = off, r.len = len, r.write = write, r.call = call;
  ref(cb, r);
}
uint64_t hash_bytes(const void* p, size_t n) {
  uint64_t h = 1469598103934665603ull;
  const auto* b = static_cast<const uint8_t*>(p);
  for (size_t i = 0; i < n; ++i)
    h = (h ^ b[i]) * 1099511628211ull;
  return h;
}

// ---- the check of one ref at a submit ----
struct SubmitCtx {
  uint64_t frame = 0;
  const char* kind = "";
  Pending* p = nullptr;
  std::unordered_set<uint64_t> setsSeen;
};
std::string where(const Ref& r, const CbRec& c, bool again) {
  char b[256];
  std::snprintf(b, sizeof b, "%s in pass %s, recorded at frame %llu%s", r.call, pass_name(r.pass), static_cast<unsigned long long>(c.frame),
                again ? " (RUN AGAIN: a recorded piece executed again)" : "");
  return b;
}
void check_set(SubmitCtx& s, const Ref& r, const CbRec& c, bool again) {
  Obj* so = find(r.h);
  if (so == nullptr)
    return;
  if (so->dead) {
    say(FDead, "frame %llu (%s): %s: %s", static_cast<unsigned long long>(s.frame), s.kind, where(r, c, again).c_str(), words(r.h).c_str());
    return;
  }
  if (!so->uab && so->version != r.ver)
    say(FSetAfterBind, "frame %llu (%s): %s: %s written %u times since its bind", static_cast<unsigned long long>(s.frame), s.kind,
        where(r, c, again).c_str(), words(r.h).c_str(), so->version - r.ver);
  const auto it = g_sets.find(r.h);
  if (it == g_sets.end())
    return;
  const bool first = s.setsSeen.insert(r.h).second;
  for (const auto& [key, d] : it->second) {
    if (first)
      s.p->names.insert(d.h);
    if (first && dead(d.h)) {
      if (so->uab)
        say(FTableDead, "frame %llu (%s): %s: %s slot %u: %s", static_cast<unsigned long long>(s.frame), s.kind, where(r, c, again).c_str(),
            words(r.h).c_str(), key & 0xFFFFu, words(d.h).c_str());
      else
        say(FSetDead, "frame %llu (%s): %s: %s binding %u element %u: %s", static_cast<unsigned long long>(s.frame), s.kind,
            where(r, c, again).c_str(), words(r.h).c_str(), key >> 16, key & 0xFFFFu, words(d.h).c_str());
    }
    if (d.kind == KBuffer) {
      const Obj* b = find(d.h);
      if (b == nullptr || b->size == 0)
        continue;
      const VkDeviceSize end = d.range == VK_WHOLE_SIZE ? d.off : d.off + d.range + (d.dynamic && r.dyn != UINT32_MAX ? r.dyn : 0);
      if (end > b->size || d.off > b->size)
        say(FPast, "frame %llu (%s): %s: %s binding %u: bytes %llu..%llu (dynamic offset %u) of %s", static_cast<unsigned long long>(s.frame),
            s.kind, where(r, c, again).c_str(), words(r.h).c_str(), key >> 16, static_cast<unsigned long long>(d.off),
            static_cast<unsigned long long>(end), r.dyn, words(d.h).c_str());
    }
  }
}
// (amd-6) THE ENGINE's DATA-DRIVEN READS of instances [fi, fi + ni) under set 0 `set0` (fzr/gen.cpp head_of, imm_forms.cpp, the
// prelude): fzr_slots[inst] and fzr_prev[inst]; fzr_data[slot.user0 ..]; the generated forms' record base fzr_data[user0 + 20].w
// (and .z, .y) and the reads from it. Checked against the buffers set 0 names and the bytes the CPU wrote into them
void check_slots(SubmitCtx& s, const Ref& r, const CbRec& c, bool again, uint32_t fi, uint32_t ni) {
  if (r.set0 == 0 || ni == 0)
    return;
  const auto it = g_sets.find(r.set0);
  if (it == g_sets.end())
    return;
  const auto buf = [&](uint32_t binding) -> uint64_t {
    const auto d = it->second.find(binding << 16);
    return d != it->second.end() && d->second.kind == KBuffer ? d->second.h : 0;
  };
  const uint64_t hs = buf(2), hp = buf(3), hd = buf(4);
  const auto ws = g_watched.find(hs), wp = g_watched.find(hp), wd = g_watched.find(hd);
  if (ws == g_watched.end() || wd == g_watched.end())
    return;  // (not the engine's set 0)
  const Obj* os = find(hs);
  const Obj* od = find(hd);
  const Obj* op = find(hp);
  const uint64_t slotsSize = os != nullptr ? os->size : 0, dataSize = od != nullptr ? od->size : 0, prevSize = op != nullptr ? op->size : 0;
  const std::vector<uint8_t>& ss = ws->second.shadow;
  const std::vector<uint8_t>& ds = wd->second.shadow;
  (void)wp;
  for (uint64_t inst = fi; inst < uint64_t{fi} + ni; ++inst) {
    if ((inst + 1) * 128 > slotsSize || (prevSize != 0 && (inst + 1) * 48 > prevSize)) {
      say(FSlot, "frame %llu (%s): %s: instance %llu (instances %u..%u): the slots %s, the slots before %s",
          static_cast<unsigned long long>(s.frame), s.kind, where(r, c, again).c_str(), static_cast<unsigned long long>(inst), fi, fi + ni - 1,
          words(hs).c_str(), words(hp).c_str());
      return;
    }
    if ((inst + 1) * 128 > ss.size())
      continue;
    uint32_t user0 = 0;
    std::memcpy(&user0, ss.data() + inst * 128 + 56, 4);
    if ((uint64_t{user0} + 21) * 16 > dataSize) {
      say(FData, "frame %llu (%s): %s: instance %llu: user0 %u (vec4 %u..%u read) of %s", static_cast<unsigned long long>(s.frame), s.kind,
          where(r, c, again).c_str(), static_cast<unsigned long long>(inst), user0, user0, user0 + 20, words(hd).c_str());
      return;
    }
    if ((uint64_t{user0} + 21) * 16 > ds.size())
      continue;
    uint32_t w[4];
    std::memcpy(w, ds.data() + (uint64_t{user0} + 20) * 16, 16);
    const uint64_t vec4s = dataSize / 16;
    // (the motion twin's place before, gen.cpp gen_prev: fzr_prev[user1 - 1] when user1 != 0; fzr_data[fa - 4 .. fa - 1] with
    // fa = fzr_data[user0 + 19].w: fa < 4 wraps the index under 0; gen_prev_idx's bones base fzr_data[user0].w)
    uint32_t user1 = 0, fa = 0, bs = 0;
    std::memcpy(&user1, ss.data() + inst * 128 + 60, 4);
    std::memcpy(&fa, ds.data() + (uint64_t{user0} + 19) * 16 + 12, 4);
    std::memcpy(&bs, ds.data() + uint64_t{user0} * 16 + 12, 4);
    if ((user1 != 0 && prevSize != 0 && uint64_t{user1} * 48 > prevSize) || fa < 4 || fa > vec4s ||
        (bs != 0 && bs >= vec4s)) {
      say(FTwin, "frame %llu (%s): %s: instance %llu: the motion twin's reads (gen_prev): user1 %u (fzr_prev[user1 - 1] of %llu), "
          "fa = fzr_data[user0 + 19].w %u (fzr_data[fa - 4 .. fa - 1]), bones base fzr_data[user0].w %u, against %llu vec4s of %s "
          "(only a generated form's motion twin reads these)", static_cast<unsigned long long>(s.frame), s.kind, where(r, c, again).c_str(),
          static_cast<unsigned long long>(inst), user1, static_cast<unsigned long long>(prevSize / 48), fa, bs,
          static_cast<unsigned long long>(vec4s), words(hd).c_str());
    }
    if (w[3] >= vec4s || w[2] >= vec4s || w[1] >= vec4s) {
      say(FBase, "frame %llu (%s): %s: instance %llu: user0 %u: fzr_data[user0 + 20] = (y %u, z %u, w %u) against %llu vec4s of %s (a "
          "generated form reads its record from .w, its constants from .z, its scene block from .y; another form's data there is not one)",
          static_cast<unsigned long long>(s.frame), s.kind, where(r, c, again).c_str(), static_cast<unsigned long long>(inst), user0, w[1], w[2],
          w[3], static_cast<unsigned long long>(vec4s), words(hd).c_str());
      return;
    }
  }
}
void check_ref(SubmitCtx& s, Ref& r, const CbRec& c, bool again) {
  ++g_named;
  switch (r.rk) {
  case RExec:
    return;
  case RSet:
    s.p->names.insert(r.h);
    check_set(s, r, c, again);
    return;
  default:
    break;
  }
  s.p->names.insert(r.h);
  if (dead(r.h))
    say(FDead, "frame %llu (%s): %s: %s", static_cast<unsigned long long>(s.frame), s.kind, where(r, c, again).c_str(), words(r.h).c_str());
  const Obj* b = find(r.h);
  const VkDeviceSize size = b != nullptr && b->kind == KBuffer ? b->size : 0;
  if (r.rk == RIndex)
    check_slots(s, r, c, again, r.fi, r.ni);
  if (r.rk == RRange || r.rk == RIndex) {
    if (size != 0 && r.off + r.len > size)
      say(FPast, "frame %llu (%s): %s: bytes %llu..%llu of %s", static_cast<unsigned long long>(s.frame), s.kind, where(r, c, again).c_str(),
          static_cast<unsigned long long>(r.off), static_cast<unsigned long long>(r.off + r.len), words(r.h).c_str());
    return;
  }
  if (r.rk == RIndirect) {
    s.p->names.insert(r.ib);
    if (dead(r.ib))
      say(FDead, "frame %llu (%s): %s: its index buffer %s", static_cast<unsigned long long>(s.frame), s.kind, where(r, c, again).c_str(),
          words(r.ib).c_str());
    const VkDeviceSize end = r.off + VkDeviceSize{r.n} * r.stride;
    if (size != 0 && end > size) {
      say(FPast, "frame %llu (%s): %s: the commands %llu..%llu of %s", static_cast<unsigned long long>(s.frame), s.kind,
          where(r, c, again).c_str(), static_cast<unsigned long long>(r.off), static_cast<unsigned long long>(end), words(r.h).c_str());
      return;
    }
    if (b == nullptr || b->mapped == nullptr)
      return;
    const auto* at = static_cast<const uint8_t*>(b->mapped) + r.off;
    const uint64_t hash = hash_bytes(at, size_t{r.n} * r.stride);
    if (!r.hashed)
      r.hash = hash, r.hashed = true;
    else if (hash != r.hash)
      say(FIndirect, "frame %llu (%s): %s: %u commands at %llu of %s", static_cast<unsigned long long>(s.frame), s.kind, where(r, c, again).c_str(),
          r.n, static_cast<unsigned long long>(r.off), words(r.h).c_str());
    const Obj* ib = find(r.ib);
    const VkDeviceSize ibSize = ib != nullptr ? ib->size : 0;
    for (uint32_t i = 0; i < r.n && ibSize != 0; ++i) {
      VkDrawIndexedIndirectCommand cmd;
      std::memcpy(&cmd, at + size_t{i} * r.stride, sizeof cmd);
      if (cmd.indexCount != 0)
        check_slots(s, r, c, again, cmd.firstInstance, cmd.instanceCount);
      const VkDeviceSize hi = r.ibOff + (VkDeviceSize{cmd.firstIndex} + cmd.indexCount) * r.isz;
      if (cmd.indexCount != 0 && cmd.instanceCount != 0 && hi > ibSize) {
        say(FPast, "frame %llu (%s): %s: command %u of %u: indices %u..%u (bytes ..%llu) of %s", static_cast<unsigned long long>(s.frame),
            s.kind, where(r, c, again).c_str(), i, r.n, cmd.firstIndex, cmd.firstIndex + cmd.indexCount, static_cast<unsigned long long>(hi),
            words(r.ib).c_str());
        break;
      }
    }
  }
}
// THE INDICES OF A DRAW RUN AGAIN: a copy into an index buffer in this primary over the indices a recorded piece executed again here
// reads (its draws read what the copy left, not what they were recorded over)
struct Span {
  uint64_t b;
  VkDeviceSize lo, hi;
};
void index_reads(const CbRec& c, std::vector<Span>& out) {
  for (const Ref& r : c.refs) {
    if (r.rk == RIndex)
      out.push_back({r.h, r.off, r.off + r.len});
    else if (r.rk == RIndirect) {
      const Obj* b = find(r.h);
      if (b == nullptr || b->mapped == nullptr)
        continue;
      const auto* at = static_cast<const uint8_t*>(b->mapped) + r.off;
      for (uint32_t i = 0; i < r.n; ++i) {
        VkDrawIndexedIndirectCommand cmd;
        std::memcpy(&cmd, at + size_t{i} * r.stride, sizeof cmd);
        out.push_back({r.ib, r.ibOff + VkDeviceSize{cmd.firstIndex} * r.isz,
                       r.ibOff + (VkDeviceSize{cmd.firstIndex} + cmd.indexCount) * r.isz});
      }
    }
  }
}
void check_cb(SubmitCtx& s, VkCommandBuffer cb) {
  const auto it = g_cbs.find(cb);
  if (it == g_cbs.end())
    return;
  CbRec& c = it->second;
  s.p->names.insert(reinterpret_cast<uint64_t>(cb));
  if (dead(reinterpret_cast<uint64_t>(cb)))
    say(FDead, "frame %llu (%s): the submitted %s", static_cast<unsigned long long>(s.frame), s.kind, words(reinterpret_cast<uint64_t>(cb)).c_str());
  std::vector<Span> writes;
  for (Ref& r : c.refs) {
    if (r.rk == RRange && r.write)
      writes.push_back({r.h, r.off, r.off + r.len});
    if (r.rk != RExec) {
      check_ref(s, r, c, c.submits != 0);
      continue;
    }
    const VkCommandBuffer sec = reinterpret_cast<VkCommandBuffer>(r.h);
    s.p->names.insert(r.h);
    if (dead(r.h))
      say(FDead, "frame %llu (%s): an executed %s", static_cast<unsigned long long>(s.frame), s.kind, words(r.h).c_str());
    const auto si = g_cbs.find(sec);
    if (si == g_cbs.end())
      continue;
    CbRec& sc = si->second;
    const bool again = sc.submits != 0;
    for (Ref& x : sc.refs)
      check_ref(s, x, sc, again);
    if (again && !writes.empty()) {
      std::vector<Span> reads;
      index_reads(sc, reads);
      for (const Span& w : writes)
        for (const Span& rd : reads)
          if (w.b == rd.b && w.lo < rd.hi && rd.lo < w.hi) {
            say(FIndices, "frame %llu (%s): a copy into %s bytes %llu..%llu, then a piece recorded at frame %llu run again reads bytes %llu..%llu",
                static_cast<unsigned long long>(s.frame), s.kind, words(w.b).c_str(), static_cast<unsigned long long>(w.lo),
                static_cast<unsigned long long>(w.hi), static_cast<unsigned long long>(sc.frame), static_cast<unsigned long long>(rd.lo),
                static_cast<unsigned long long>(rd.hi));
            goto next;
          }
    }
  next:
    ++sc.submits;
  }
  ++c.submits;
}

// ---- the wrappers ----
VKAPI_ATTR VkResult VKAPI_CALL w_vkCreateImageView(VkDevice d, const VkImageViewCreateInfo* ci, const VkAllocationCallbacks* a, VkImageView* v) {
  const VkResult r = g_real.vkCreateImageView(d, ci, a, v);
  if (r == VK_SUCCESS) {
    std::lock_guard lk{g_lk};
    Obj o;
    o.kind = KView, o.image = reinterpret_cast<uint64_t>(ci->image);
    g_objs[reinterpret_cast<uint64_t>(*v)] = o;
  }
  return r;
}
VKAPI_ATTR VkResult VKAPI_CALL w_vkCreateImage(VkDevice d, const VkImageCreateInfo* ci, const VkAllocationCallbacks* a, VkImage* i) {
  const VkResult r = g_real.vkCreateImage(d, ci, a, i);
  if (r == VK_SUCCESS) {
    std::lock_guard lk{g_lk};
    Obj o;
    o.kind = KImage, o.w = ci->extent.width, o.h = ci->extent.height, o.what = "vkCreateImage (a plain image: render target)";
    g_objs[reinterpret_cast<uint64_t>(*i)] = o;
  }
  return r;
}
VKAPI_ATTR VkResult VKAPI_CALL w_vkCreateBuffer(VkDevice d, const VkBufferCreateInfo* ci, const VkAllocationCallbacks* a, VkBuffer* b) {
  const VkResult r = g_real.vkCreateBuffer(d, ci, a, b);
  if (r == VK_SUCCESS) {
    std::lock_guard lk{g_lk};
    Obj o;
    o.kind = KBuffer, o.size = ci->size, o.what = "vkCreateBuffer (a plain host buffer)";
    g_objs[reinterpret_cast<uint64_t>(*b)] = o;
  }
  return r;
}
VKAPI_ATTR void VKAPI_CALL w_vkDestroyImageView(VkDevice, VkImageView v, const VkAllocationCallbacks*) {
  std::lock_guard lk{g_lk};
  kill(reinterpret_cast<uint64_t>(v), KView, site_now("vkDestroyImageView called directly"));
}
VKAPI_ATTR void VKAPI_CALL w_vkDestroyBuffer(VkDevice, VkBuffer b, const VkAllocationCallbacks*) {
  std::lock_guard lk{g_lk};
  kill(reinterpret_cast<uint64_t>(b), KBuffer, site_now("vkDestroyBuffer called directly"));
}
VKAPI_ATTR void VKAPI_CALL w_vkDestroyImage(VkDevice, VkImage i, const VkAllocationCallbacks*) {
  std::lock_guard lk{g_lk};
  kill(reinterpret_cast<uint64_t>(i), KImage, site_now("vkDestroyImage called directly"));
}
VKAPI_ATTR void VKAPI_CALL w_vkFreeMemory(VkDevice, VkDeviceMemory, const VkAllocationCallbacks*) {}  // (kept: its object is kept)
VKAPI_ATTR VkResult VKAPI_CALL w_vkCreateDescriptorSetLayout(VkDevice d, const VkDescriptorSetLayoutCreateInfo* ci, const VkAllocationCallbacks* a,
                                                             VkDescriptorSetLayout* l) {
  const VkResult r = g_real.vkCreateDescriptorSetLayout(d, ci, a, l);
  if (r == VK_SUCCESS && (ci->flags & VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT) != 0) {
    std::lock_guard lk{g_lk};
    g_uabLayouts.insert(reinterpret_cast<uint64_t>(*l));
  }
  return r;
}
VKAPI_ATTR VkResult VKAPI_CALL w_vkAllocateDescriptorSets(VkDevice d, const VkDescriptorSetAllocateInfo* ai, VkDescriptorSet* s) {
  const VkResult r = g_real.vkAllocateDescriptorSets(d, ai, s);
  if (r == VK_SUCCESS) {
    std::lock_guard lk{g_lk};
    for (uint32_t i = 0; i < ai->descriptorSetCount; ++i) {
      Obj o;
      o.kind = KSet, o.pool = reinterpret_cast<uint64_t>(ai->descriptorPool);
      o.uab = g_uabLayouts.count(reinterpret_cast<uint64_t>(ai->pSetLayouts[i])) != 0;
      g_objs[reinterpret_cast<uint64_t>(s[i])] = o;  // (a pool's reset gives handles back: a new object of the same value)
      g_sets.erase(reinterpret_cast<uint64_t>(s[i]));
    }
  }
  return r;
}
VKAPI_ATTR VkResult VKAPI_CALL w_vkFreeDescriptorSets(VkDevice, VkDescriptorPool, uint32_t n, const VkDescriptorSet* s) {
  std::lock_guard lk{g_lk};
  for (uint32_t i = 0; i < n; ++i)
    kill(reinterpret_cast<uint64_t>(s[i]), KSet, site_now("vkFreeDescriptorSets called directly"));
  return VK_SUCCESS;  // (kept: never given back to its pool)
}
void kill_pool(VkDescriptorPool p, const char* by) {  // (g_lk held)
  const uint64_t pool = reinterpret_cast<uint64_t>(p);
  for (auto& [h, o] : g_objs)
    if (o.kind == KSet && !o.dead && o.pool == pool)
      kill(h, KSet, by);
}
VKAPI_ATTR VkResult VKAPI_CALL w_vkResetDescriptorPool(VkDevice d, VkDescriptorPool p, VkDescriptorPoolResetFlags f) {
  {
    std::lock_guard lk{g_lk};
    kill_pool(p, site_now("vkResetDescriptorPool"));
  }
  return g_real.vkResetDescriptorPool(d, p, f);  // (its sets' handles come back: the pool must give again)
}
VKAPI_ATTR void VKAPI_CALL w_vkDestroyDescriptorPool(VkDevice, VkDescriptorPool p, const VkAllocationCallbacks*) {
  std::lock_guard lk{g_lk};
  kill_pool(p, site_now("vkDestroyDescriptorPool"));
}
VKAPI_ATTR void VKAPI_CALL w_vkUpdateDescriptorSets(VkDevice d, uint32_t nw, const VkWriteDescriptorSet* w, uint32_t nc, const VkCopyDescriptorSet* c) {
  {
    std::lock_guard lk{g_lk};
    const auto touched = [&](VkDescriptorSet set) {
      const uint64_t h = reinterpret_cast<uint64_t>(set);
      Obj& o = g_objs[h];
      o.kind = KSet;
      if (o.dead)
        say(FDeadUse, "a write of %s", words(h).c_str());
      if (const Pending* p = pending_naming(h))
        say(FSetPending, "%s written (by %s), the submit not done: frame %llu (%s, submitted at %.0f ms)", words(h).c_str(),
            site_now("its writer"), static_cast<unsigned long long>(p->frame), p->kind, p->ms);
      ++o.version;
      return &g_sets[h];
    };
    for (uint32_t i = 0; i < nw; ++i) {
      const VkWriteDescriptorSet& x = w[i];
      auto& m = *touched(x.dstSet);
      for (uint32_t e = 0; e < x.descriptorCount; ++e) {
        Desc dd;
        switch (x.descriptorType) {
        case VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
        case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:
          dd.kind = KView, dd.h = reinterpret_cast<uint64_t>(x.pImageInfo[e].imageView);
          break;
        case VK_DESCRIPTOR_TYPE_SAMPLER:
          dd.kind = KSampler, dd.h = reinterpret_cast<uint64_t>(x.pImageInfo[e].sampler);
          break;
        case VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER: {
          dd.kind = KView, dd.h = reinterpret_cast<uint64_t>(x.pImageInfo[e].imageView);
          Desc s2;
          s2.kind = KSampler, s2.h = reinterpret_cast<uint64_t>(x.pImageInfo[e].sampler);
          m[(x.dstBinding + 64) << 16 | (x.dstArrayElement + e)] = s2;
          break;
        }
        default:
          dd.kind = KBuffer, dd.h = reinterpret_cast<uint64_t>(x.pBufferInfo[e].buffer), dd.off = x.pBufferInfo[e].offset,
          dd.range = x.pBufferInfo[e].range, dd.dynamic = x.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC ||
                                                          x.descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
          break;
        }
        m[x.dstBinding << 16 | (x.dstArrayElement + e)] = dd;
      }
    }
    for (uint32_t i = 0; i < nc; ++i) {
      const VkCopyDescriptorSet& x = c[i];
      const auto from = g_sets.find(reinterpret_cast<uint64_t>(x.srcSet));
      std::unordered_map<uint32_t, Desc> src = from != g_sets.end() ? from->second : std::unordered_map<uint32_t, Desc>{};
      auto& m = *touched(x.dstSet);
      for (uint32_t e = 0; e < x.descriptorCount; ++e)
        if (const auto it = src.find(x.srcBinding << 16 | (x.srcArrayElement + e)); it != src.end())
          m[x.dstBinding << 16 | (x.dstArrayElement + e)] = it->second;
    }
  }
  g_real.vkUpdateDescriptorSets(d, nw, w, nc, c);
}
VKAPI_ATTR void VKAPI_CALL w_vkFreeCommandBuffers(VkDevice, VkCommandPool, uint32_t n, const VkCommandBuffer* cbs) {
  std::lock_guard lk{g_lk};
  for (uint32_t i = 0; i < n; ++i)
    kill(reinterpret_cast<uint64_t>(cbs[i]), KCmd, site_now("vkFreeCommandBuffers called directly"));
}
VKAPI_ATTR VkResult VKAPI_CALL w_vkBeginCommandBuffer(VkCommandBuffer cb, const VkCommandBufferBeginInfo* bi) {
  {
    std::lock_guard lk{g_lk};
    const uint64_t h = reinterpret_cast<uint64_t>(cb);
    if (const Obj* o = find(h); o != nullptr && o->dead)
      say(FDeadUse, "a begin of %s", words(h).c_str());
    if (const Pending* p = pending_naming(h))
      say(FRecordPending, "command buffer 0x%llx (recorded at frame %llu) begun again at frame %llu; the submit not done: frame %llu (%s, "
          "submitted at %.0f ms)", static_cast<unsigned long long>(h), static_cast<unsigned long long>(rec(cb).frame),
          static_cast<unsigned long long>(g_frame.load()), static_cast<unsigned long long>(p->frame), p->kind, p->ms);
    CbRec& c = rec(cb);
    c = CbRec{};
    c.frame = g_frame.load();
  }
  return g_real.vkBeginCommandBuffer(cb, bi);
}
VKAPI_ATTR void VKAPI_CALL w_vkDestroyPipeline(VkDevice, VkPipeline p, const VkAllocationCallbacks*) {
  std::lock_guard lk{g_lk};
  kill(reinterpret_cast<uint64_t>(p), KPipeline, site_now("vkDestroyPipeline called directly"));
}
VKAPI_ATTR void VKAPI_CALL w_vkDestroySampler(VkDevice, VkSampler s, const VkAllocationCallbacks*) {
  std::lock_guard lk{g_lk};
  kill(reinterpret_cast<uint64_t>(s), KSampler, site_now("vkDestroySampler called directly"));
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdBindPipeline(VkCommandBuffer cb, VkPipelineBindPoint bp, VkPipeline p) {
  {
    std::lock_guard lk{g_lk};
    obj_ref(cb, KPipeline, reinterpret_cast<uint64_t>(p), "vkCmdBindPipeline");
    if (bp == VK_PIPELINE_BIND_POINT_GRAPHICS)
      rec(cb).pipe = reinterpret_cast<uint64_t>(p), rec(cb).pushed.clear();  // (a push names the next pipeline's images)
  }
  g_real.vkCmdBindPipeline(cb, bp, p);
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdBindDescriptorSets(VkCommandBuffer cb, VkPipelineBindPoint bp, VkPipelineLayout l, uint32_t first, uint32_t n,
                                                     const VkDescriptorSet* s, uint32_t nd, const uint32_t* dyn) {
  {
    std::lock_guard lk{g_lk};
    uint32_t di = 0;
    for (uint32_t i = 0; i < n; ++i) {
      Ref r;
      r.rk = RSet, r.kind = KSet, r.h = reinterpret_cast<uint64_t>(s[i]), r.call = "vkCmdBindDescriptorSets";
      if (const Obj* o = find(r.h))
        r.ver = o->version;
      if (const auto it = g_sets.find(r.h); it != g_sets.end())
        for (const auto& [k, d] : it->second)
          if (d.dynamic && di < nd) {
            r.dyn = dyn[di++];
            break;
          }
      ref(cb, r);
      if (bp == VK_PIPELINE_BIND_POINT_GRAPHICS && first + i < 4)
        rec(cb).bound[first + i] = r.h;
    }
  }
  g_real.vkCmdBindDescriptorSets(cb, bp, l, first, n, s, nd, dyn);
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdPushDescriptorSetKHR(VkCommandBuffer cb, VkPipelineBindPoint bp, VkPipelineLayout l, uint32_t set, uint32_t n,
                                                       const VkWriteDescriptorSet* w) {
  {
    std::lock_guard lk{g_lk};
    if (bp == VK_PIPELINE_BIND_POINT_GRAPHICS)
      rec(cb).pushed.clear();
    for (uint32_t i = 0; i < n; ++i)
      for (uint32_t e = 0; e < w[i].descriptorCount; ++e) {
        if (w[i].pImageInfo != nullptr && bp == VK_PIPELINE_BIND_POINT_GRAPHICS && w[i].pImageInfo[e].imageView != VK_NULL_HANDLE &&
            w[i].descriptorType != VK_DESCRIPTOR_TYPE_SAMPLER)
          rec(cb).pushed.push_back(reinterpret_cast<uint64_t>(w[i].pImageInfo[e].imageView));
        if (w[i].pImageInfo != nullptr) {
          obj_ref(cb, KView, reinterpret_cast<uint64_t>(w[i].pImageInfo[e].imageView), "vkCmdPushDescriptorSetKHR (an image)");
          obj_ref(cb, KSampler, reinterpret_cast<uint64_t>(w[i].pImageInfo[e].sampler), "vkCmdPushDescriptorSetKHR (a sampler)");
        }
        if (w[i].pBufferInfo != nullptr) {
          const VkDescriptorBufferInfo& b = w[i].pBufferInfo[e];
          range_ref(cb, reinterpret_cast<uint64_t>(b.buffer), b.offset, b.range == VK_WHOLE_SIZE ? 0 : b.range, false,
                    "vkCmdPushDescriptorSetKHR (a buffer)");
        }
      }
  }
  g_real.vkCmdPushDescriptorSetKHR(cb, bp, l, set, n, w);
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdBindIndexBuffer(VkCommandBuffer cb, VkBuffer b, VkDeviceSize off, VkIndexType t) {
  {
    std::lock_guard lk{g_lk};
    CbRec& c = rec(cb);
    c.ib = reinterpret_cast<uint64_t>(b), c.ibOff = off, c.isz = t == VK_INDEX_TYPE_UINT32 ? 4 : 2;
    obj_ref(cb, KBuffer, c.ib, "vkCmdBindIndexBuffer");
  }
  g_real.vkCmdBindIndexBuffer(cb, b, off, t);
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdBindVertexBuffers(VkCommandBuffer cb, uint32_t first, uint32_t n, const VkBuffer* b, const VkDeviceSize* o) {
  {
    std::lock_guard lk{g_lk};
    for (uint32_t i = 0; i < n; ++i)
      range_ref(cb, reinterpret_cast<uint64_t>(b[i]), o[i], 0, false, "vkCmdBindVertexBuffers");
  }
  g_real.vkCmdBindVertexBuffers(cb, first, n, b, o);
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdDrawIndexed(VkCommandBuffer cb, uint32_t count, uint32_t inst, uint32_t first, int32_t vo, uint32_t fi) {
  {
    std::lock_guard lk{g_lk};
    CbRec& c = rec(cb);
    Ref r;
    r.rk = RIndex, r.kind = KBuffer, r.h = c.ib, r.off = c.ibOff + VkDeviceSize{first} * c.isz, r.len = VkDeviceSize{count} * c.isz;
    r.call = "vkCmdDrawIndexed", r.set0 = c.bound[0], r.fi = fi, r.ni = inst;
    if (r.h != 0 && count != 0 && inst != 0)
      ref(cb, r);
  }
  g_real.vkCmdDrawIndexed(cb, count, inst, first, vo, fi);
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdDrawIndexedIndirect(VkCommandBuffer cb, VkBuffer b, VkDeviceSize off, uint32_t n, uint32_t stride) {
  {
    std::lock_guard lk{g_lk};
    CbRec& c = rec(cb);
    Ref r;
    r.rk = RIndirect, r.kind = KBuffer, r.h = reinterpret_cast<uint64_t>(b), r.off = off, r.n = n, r.stride = stride;
    r.ib = c.ib, r.ibOff = c.ibOff, r.isz = c.isz, r.call = "vkCmdDrawIndexedIndirect", r.set0 = c.bound[0];
    ref(cb, r);
  }
  g_real.vkCmdDrawIndexedIndirect(cb, b, off, n, stride);
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdDraw(VkCommandBuffer cb, uint32_t nv, uint32_t ni, uint32_t fv, uint32_t fi) {
  {
    // (amd-6) a full-screen pass that samples an image smaller than its target: a texelFetch at the pixel reads past that image
    std::lock_guard lk{g_lk};
    const CbRec& c = rec(cb);
    for (uint64_t v : c.pushed) {
      const Obj* vo = find(v);
      const Obj* io = vo != nullptr ? find(vo->image) : nullptr;
      if (io == nullptr || io->w == 0 || c.areaW == 0 || (io->w >= c.areaW && io->h >= c.areaH))
        continue;
      static std::unordered_set<std::string> s_said;
      char key[96];
      std::snprintf(key, sizeof key, "%llx %ux%u %ux%u", static_cast<unsigned long long>(c.pipe), io->w, io->h, c.areaW, c.areaH);
      if (!s_said.insert(key).second)
        continue;
      say(FSmall, "frame %llu: pass %s: pipeline 0x%llx draws over %ux%u and samples %s (a texelFetch at the pixel reads past it; a "
          "texture() by uv does not)", static_cast<unsigned long long>(g_frame.load()), pass_name(t_pass),
          static_cast<unsigned long long>(c.pipe), c.areaW, c.areaH, words(vo->image).c_str());
    }
  }
  g_real.vkCmdDraw(cb, nv, ni, fv, fi);
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdBeginRendering(VkCommandBuffer cb, const VkRenderingInfo* ri) {
  {
    std::lock_guard lk{g_lk};
    rec(cb).areaW = ri->renderArea.extent.width, rec(cb).areaH = ri->renderArea.extent.height;
    for (uint32_t i = 0; i < ri->colorAttachmentCount; ++i) {
      obj_ref(cb, KView, reinterpret_cast<uint64_t>(ri->pColorAttachments[i].imageView), "vkCmdBeginRendering (a colour target)");
      obj_ref(cb, KView, reinterpret_cast<uint64_t>(ri->pColorAttachments[i].resolveImageView), "vkCmdBeginRendering (a resolve target)");
    }
    if (ri->pDepthAttachment != nullptr)
      obj_ref(cb, KView, reinterpret_cast<uint64_t>(ri->pDepthAttachment->imageView), "vkCmdBeginRendering (the depth)");
    if (ri->pStencilAttachment != nullptr)
      obj_ref(cb, KView, reinterpret_cast<uint64_t>(ri->pStencilAttachment->imageView), "vkCmdBeginRendering (the stencil)");
  }
  g_real.vkCmdBeginRendering(cb, ri);
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdPipelineBarrier2(VkCommandBuffer cb, const VkDependencyInfo* di) {
  {
    std::lock_guard lk{g_lk};
    for (uint32_t i = 0; i < di->imageMemoryBarrierCount; ++i)
      obj_ref(cb, KImage, reinterpret_cast<uint64_t>(di->pImageMemoryBarriers[i].image), "vkCmdPipelineBarrier2 (an image)");
    for (uint32_t i = 0; i < di->bufferMemoryBarrierCount; ++i)
      obj_ref(cb, KBuffer, reinterpret_cast<uint64_t>(di->pBufferMemoryBarriers[i].buffer), "vkCmdPipelineBarrier2 (a buffer)");
  }
  g_real.vkCmdPipelineBarrier2(cb, di);
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdCopyBuffer(VkCommandBuffer cb, VkBuffer s, VkBuffer d, uint32_t n, const VkBufferCopy* r) {
  {
    std::lock_guard lk{g_lk};
    for (uint32_t i = 0; i < n; ++i) {
      range_ref(cb, reinterpret_cast<uint64_t>(s), r[i].srcOffset, r[i].size, false, "vkCmdCopyBuffer (its source)");
      range_ref(cb, reinterpret_cast<uint64_t>(d), r[i].dstOffset, r[i].size, true, "vkCmdCopyBuffer (its destination)");
    }
  }
  g_real.vkCmdCopyBuffer(cb, s, d, n, r);
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdCopyBufferToImage(VkCommandBuffer cb, VkBuffer b, VkImage i, VkImageLayout l, uint32_t n, const VkBufferImageCopy* r) {
  {
    std::lock_guard lk{g_lk};
    for (uint32_t k = 0; k < n; ++k)
      range_ref(cb, reinterpret_cast<uint64_t>(b), r[k].bufferOffset, 1, false, "vkCmdCopyBufferToImage (its source)");
    obj_ref(cb, KImage, reinterpret_cast<uint64_t>(i), "vkCmdCopyBufferToImage (its image)");
  }
  g_real.vkCmdCopyBufferToImage(cb, b, i, l, n, r);
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdCopyImageToBuffer(VkCommandBuffer cb, VkImage i, VkImageLayout l, VkBuffer b, uint32_t n, const VkBufferImageCopy* r) {
  {
    std::lock_guard lk{g_lk};
    for (uint32_t k = 0; k < n; ++k)
      range_ref(cb, reinterpret_cast<uint64_t>(b), r[k].bufferOffset, 1, true, "vkCmdCopyImageToBuffer (its destination)");
    obj_ref(cb, KImage, reinterpret_cast<uint64_t>(i), "vkCmdCopyImageToBuffer (its image)");
  }
  g_real.vkCmdCopyImageToBuffer(cb, i, l, b, n, r);
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdCopyImage(VkCommandBuffer cb, VkImage s, VkImageLayout sl, VkImage d, VkImageLayout dl, uint32_t n, const VkImageCopy* r) {
  {
    std::lock_guard lk{g_lk};
    obj_ref(cb, KImage, reinterpret_cast<uint64_t>(s), "vkCmdCopyImage (its source)");
    obj_ref(cb, KImage, reinterpret_cast<uint64_t>(d), "vkCmdCopyImage (its destination)");
  }
  g_real.vkCmdCopyImage(cb, s, sl, d, dl, n, r);
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdResolveImage(VkCommandBuffer cb, VkImage s, VkImageLayout sl, VkImage d, VkImageLayout dl, uint32_t n,
                                               const VkImageResolve* r) {
  {
    std::lock_guard lk{g_lk};
    obj_ref(cb, KImage, reinterpret_cast<uint64_t>(s), "vkCmdResolveImage (its source)");
    obj_ref(cb, KImage, reinterpret_cast<uint64_t>(d), "vkCmdResolveImage (its destination)");
  }
  g_real.vkCmdResolveImage(cb, s, sl, d, dl, n, r);
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdClearColorImage(VkCommandBuffer cb, VkImage i, VkImageLayout l, const VkClearColorValue* c, uint32_t n,
                                                  const VkImageSubresourceRange* r) {
  {
    std::lock_guard lk{g_lk};
    obj_ref(cb, KImage, reinterpret_cast<uint64_t>(i), "vkCmdClearColorImage");
  }
  g_real.vkCmdClearColorImage(cb, i, l, c, n, r);
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdFillBuffer(VkCommandBuffer cb, VkBuffer b, VkDeviceSize off, VkDeviceSize size, uint32_t data) {
  {
    std::lock_guard lk{g_lk};
    range_ref(cb, reinterpret_cast<uint64_t>(b), off, size == VK_WHOLE_SIZE ? 0 : size, true, "vkCmdFillBuffer");
  }
  g_real.vkCmdFillBuffer(cb, b, off, size, data);
}
VKAPI_ATTR void VKAPI_CALL w_vkCmdExecuteCommands(VkCommandBuffer cb, uint32_t n, const VkCommandBuffer* s) {
  {
    std::lock_guard lk{g_lk};
    for (uint32_t i = 0; i < n; ++i) {
      Ref r;
      r.rk = RExec, r.kind = KCmd, r.h = reinterpret_cast<uint64_t>(s[i]), r.call = "vkCmdExecuteCommands";
      ref(cb, r);
    }
  }
  g_real.vkCmdExecuteCommands(cb, n, s);
}
VKAPI_ATTR VkResult VKAPI_CALL w_vkQueueSubmit2(VkQueue q, uint32_t n, const VkSubmitInfo2* si, VkFence f) {
  {
    std::lock_guard lk{g_lk};
    prune();
    if (f != VK_NULL_HANDLE)
      std::erase_if(g_pending, [f](const Pending& p) { return p.fence == f; });  // (its last submit waited: reset before this one)
    Pending p;
    p.fence = f, p.frame = g_frame.load(), p.serial = ++g_serial, p.kind = t_kind != nullptr ? t_kind : "a submit";
    p.ms = gfx::ms_since_process_start();
    SubmitCtx s;
    s.frame = p.frame, s.kind = p.kind, s.p = &p;
    for (uint32_t i = 0; i < n; ++i)
      for (uint32_t k = 0; k < si[i].commandBufferInfoCount; ++k)
        check_cb(s, si[i].pCommandBufferInfos[k].commandBuffer);
    ++g_submits;
    if (f != VK_NULL_HANDLE)
      g_pending.push_back(std::move(p));
    t_kind = nullptr;
  }
  return g_real.vkQueueSubmit2(q, n, si, f);
}
VKAPI_ATTR VkResult VKAPI_CALL w_vkWaitForFences(VkDevice d, uint32_t n, const VkFence* f, VkBool32 all, uint64_t timeout) {
  const VkResult r = g_real.vkWaitForFences(d, n, f, all, timeout);
  if (r == VK_SUCCESS && (all == VK_TRUE || n == 1)) {
    std::lock_guard lk{g_lk};
    for (uint32_t i = 0; i < n; ++i)
      std::erase_if(g_pending, [x = f[i]](const Pending& p) { return p.fence == x; });
  }
  return r;
}
VKAPI_ATTR VkResult VKAPI_CALL w_vkResetFences(VkDevice d, uint32_t n, const VkFence* f) {
  {
    std::lock_guard lk{g_lk};
    prune();
    for (uint32_t i = 0; i < n; ++i)
      for (const Pending& p : g_pending)
        if (p.fence == f[i])
          say(FFence, "fence 0x%llx of frame %llu (%s, submitted at %.0f ms) reset at frame %llu", static_cast<unsigned long long>(reinterpret_cast<uint64_t>(f[i])),
              static_cast<unsigned long long>(p.frame), p.kind, p.ms, static_cast<unsigned long long>(g_frame.load()));
  }
  return g_real.vkResetFences(d, n, f);
}
VKAPI_ATTR VkResult VKAPI_CALL w_vkDeviceWaitIdle(VkDevice d) {
  const VkResult r = g_real.vkDeviceWaitIdle(d);
  if (r == VK_SUCCESS) {
    std::lock_guard lk{g_lk};
    g_pending.clear();
  }
  return r;
}
}  // namespace

bool on() noexcept {
  static const bool s_on = vk_try("lifecheck");
  return s_on;
}

void install(const Dev& d) noexcept {
  if (!on() || g_dev != VK_NULL_HANDLE)
    return;
  g_dev = d.dev;
  g_real.vkGetFenceStatus = reinterpret_cast<PFN_vkGetFenceStatus>(vkGetDeviceProcAddr(d.dev, "vkGetFenceStatus"));
#define LC_SWAP(n)                                                                                                                  \
  g_real.n = n;                                                                                                                     \
  if (n != nullptr)                                                                                                                 \
    n = &w_##n;
  LC_SWAP(vkCreateImageView) LC_SWAP(vkCreateImage) LC_SWAP(vkCreateBuffer) LC_SWAP(vkDestroyImageView) LC_SWAP(vkDestroyBuffer)
  LC_SWAP(vkDestroyImage) LC_SWAP(vkFreeMemory) LC_SWAP(vkCreateDescriptorSetLayout) LC_SWAP(vkAllocateDescriptorSets)
  LC_SWAP(vkFreeDescriptorSets) LC_SWAP(vkResetDescriptorPool) LC_SWAP(vkDestroyDescriptorPool) LC_SWAP(vkUpdateDescriptorSets)
  LC_SWAP(vkFreeCommandBuffers) LC_SWAP(vkBeginCommandBuffer) LC_SWAP(vkDestroyPipeline) LC_SWAP(vkDestroySampler)
  LC_SWAP(vkCmdBindPipeline) LC_SWAP(vkCmdBindDescriptorSets) LC_SWAP(vkCmdPushDescriptorSetKHR) LC_SWAP(vkCmdBindIndexBuffer)
  LC_SWAP(vkCmdBindVertexBuffers) LC_SWAP(vkCmdDrawIndexed) LC_SWAP(vkCmdDrawIndexedIndirect) LC_SWAP(vkCmdBeginRendering)
  LC_SWAP(vkCmdPipelineBarrier2) LC_SWAP(vkCmdCopyBuffer) LC_SWAP(vkCmdCopyBufferToImage) LC_SWAP(vkCmdCopyImageToBuffer)
  LC_SWAP(vkCmdCopyImage) LC_SWAP(vkCmdResolveImage) LC_SWAP(vkCmdClearColorImage) LC_SWAP(vkCmdFillBuffer)
  LC_SWAP(vkCmdExecuteCommands) LC_SWAP(vkQueueSubmit2) LC_SWAP(vkWaitForFences) LC_SWAP(vkResetFences) LC_SWAP(vkDeviceWaitIdle)
  LC_SWAP(vkCmdDraw)
#undef LC_SWAP
  std::fprintf(stderr, "[vk-life] (amd-6) THE LIFE CHECK is on (AURORA_VK_TRY lifecheck): nothing the renderer lets go is destroyed (marked "
               "dead, kept); every object a submitted command names is checked at each submit, a recorded piece's again at each run\n");
}

void made_buffer(VkBuffer b, VkDeviceSize size, void* mapped, const char* what) noexcept {
  if (!on() || b == VK_NULL_HANDLE)
    return;
  std::lock_guard lk{g_lk};
  Obj o;
  o.kind = KBuffer, o.size = size, o.mapped = mapped, o.what = what;
  g_objs[reinterpret_cast<uint64_t>(b)] = o;
}
void made_image(VkImage i, uint32_t w, uint32_t h, const char* what) noexcept {
  if (!on() || i == VK_NULL_HANDLE)
    return;
  std::lock_guard lk{g_lk};
  Obj o;
  o.kind = KImage, o.w = w, o.h = h, o.what = what;
  g_objs[reinterpret_cast<uint64_t>(i)] = o;
}
bool let_go_buffer(VkBuffer b, std::source_location at) noexcept {
  if (!on())
    return false;
  std::lock_guard lk{g_lk};
  const char* by = t_site;
  if (by == nullptr)
    by = intern(std::string("destroy() at ") + at.file_name() + ":" + std::to_string(at.line()) + " (not through the retire list)");
  kill(reinterpret_cast<uint64_t>(b), KBuffer, by);
  return true;
}
bool let_go_image(VkImage i, VkImageView v, std::source_location at) noexcept {
  if (!on())
    return false;
  std::lock_guard lk{g_lk};
  const char* by = t_site;
  if (by == nullptr)
    by = intern(std::string("destroy() at ") + at.file_name() + ":" + std::to_string(at.line()) + " (not through the retire list)");
  if (v != VK_NULL_HANDLE)
    kill(reinterpret_cast<uint64_t>(v), KView, by);
  kill(reinterpret_cast<uint64_t>(i), KImage, by);
  return true;
}
const char* site_of(std::source_location at, const char* how) noexcept {
  std::string f = at.file_name();
  if (const size_t p = f.find("lib/"); p != std::string::npos)
    f = f.substr(p + 4);
  char b[160];
  std::snprintf(b, sizeof b, ":%u (%s, frame %llu walked)", static_cast<unsigned>(at.line()), how, static_cast<unsigned long long>(g_frame.load()));
  std::lock_guard lk{g_lk};
  return intern(f + b);
}
Site::Site(const char* told) noexcept : before_(t_site) { t_site = told; }
Site::~Site() noexcept { t_site = before_; }
void pass_now(int32_t index, const char* label) noexcept {
  if (!on())
    return;
  if (index < 0) {
    t_pass = -1;
    return;
  }
  std::string name = std::to_string(index) + " (" + (label != nullptr ? label : "") + ")";
  std::lock_guard lk{g_lk};
  const auto [it, made] = g_passIds.try_emplace(name, static_cast<int32_t>(g_passNames.size()));
  if (made)
    g_passNames.push_back(intern(std::move(name)));
  t_pass = it->second;
}
void submit_kind(const char* kind) noexcept { t_kind = kind; }
void watch(VkBuffer b, const char* role) noexcept {
  if (!on() || b == VK_NULL_HANDLE)
    return;
  std::lock_guard lk{g_lk};
  const Obj* o = find(reinterpret_cast<uint64_t>(b));
  Watched& w = g_watched[reinterpret_cast<uint64_t>(b)];
  w.role = role;
  w.shadow.assign(o != nullptr ? o->size : 0, 0);
}
void wrote(VkBuffer dst, VkDeviceSize at, const void* bytes, size_t n) noexcept {
  if (!on())
    return;
  std::lock_guard lk{g_lk};
  const auto it = g_watched.find(reinterpret_cast<uint64_t>(dst));
  if (it == g_watched.end() || at >= it->second.shadow.size())
    return;
  std::memcpy(it->second.shadow.data() + at, bytes, std::min<size_t>(n, it->second.shadow.size() - at));
}
void copied(VkBuffer src, VkDeviceSize srcAt, VkBuffer dst, VkDeviceSize dstAt, VkDeviceSize n) noexcept {
  if (!on())
    return;
  std::lock_guard lk{g_lk};
  const auto a = g_watched.find(reinterpret_cast<uint64_t>(src)), b = g_watched.find(reinterpret_cast<uint64_t>(dst));
  if (a == g_watched.end() || b == g_watched.end() || srcAt >= a->second.shadow.size() || dstAt >= b->second.shadow.size())
    return;
  const size_t k = std::min<size_t>({n, a->second.shadow.size() - srcAt, b->second.shadow.size() - dstAt});
  std::memmove(b->second.shadow.data() + dstAt, a->second.shadow.data() + srcAt, k);
}
void walk_now(uint64_t frame) noexcept { g_frame.store(frame); }
void line(const char* when) noexcept {
  if (!on())
    return;
  uint64_t all = 0;
  std::string s;
  for (uint32_t f = 0; f < FCount; ++f) {
    const uint64_t n = g_found[f].load();
    all += n;
    s += std::string(f != 0 ? ", " : "") + kFindingNames[f] + " " + std::to_string(n);
  }
  size_t objs = 0, deadN = 0;
  {
    std::lock_guard lk{g_lk};
    objs = g_objs.size();
    for (const auto& [h, o] : g_objs)
      deadN += o.dead;
  }
  std::fprintf(stderr, "[vk-life] THE LIFE CHECK (%s): submits checked %llu, objects named %llu; objects known %zu (let go and kept %zu); "
               "FAILURES: %s: %s\n", when, static_cast<unsigned long long>(g_submits.load()), static_cast<unsigned long long>(g_named.load()), objs,
               deadN, s.c_str(), all == 0 ? "PASS" : "FAILURE");
}
}  // namespace aurora::vk::lifecheck
