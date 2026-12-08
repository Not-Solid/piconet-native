// vk_gpu_choice (hotfix-071c): the GPU choice (lib/vk/gpu_choice.hpp choose_gpu) over made-up lists of devices: NO game, NO device.
// make_device (lib/vk/vk_core.inl, gpu < 0) fills one candidate a device; this program checks the order on the lists a player's PC
// can have (a laptop's built-in graphics listed before its discrete GPU, the reverse, one device, none meeting the requirements).
// (intel-1) And the requirements' one list (lib/vk/requirements.hpp req::first_unmet) over made-up devices: Intel's Windows UHD
// driver by its published numbers (vulkan.gpuinfo.org 30486 / 38533), refused by 0.7.33's plain rows and met by the list now.
// Exit 0 and "vk_gpu_choice: PASS" when every case holds; else a FAIL line a case and exit 1. No gtest: a plain main.
#include "vk/gpu_choice.hpp"
#include "vk/requirements.hpp"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <vector>

using aurora::vk::choose_gpu;
using aurora::vk::GpuCandidate;
using aurora::vk::GpuChoice;
using aurora::vk::GpuKind;

namespace {
constexpr GpuKind D = GpuKind::Discrete, I = GpuKind::Integrated, O = GpuKind::Other;
const char* const kStage = "8,208 textures a shader stage (maxPerStageDescriptorUpdateAfterBindSampledImages)";
const char* const kMdi = "multi-draw indirect (multiDrawIndirect)";
int g_failed = 0, g_cases = 0;

// one case: the devices, the device to be used (-1: none), and when none the device whose lack is named
void expect(const char* name, std::initializer_list<GpuCandidate> list, int use, int named = -1) {
  const std::vector<GpuCandidate> c(list);
  const GpuChoice r = choose_gpu(c.data(), c.size());
  ++g_cases;
  const bool ok = r.use == use && (use >= 0 || r.named == named) && r.why != nullptr;
  std::printf("%s %s: use %d named %d (%s)\n", ok ? "ok  " : "FAIL", name, r.use, r.named, r.why != nullptr ? r.why : "(no why)");
  if (!ok) {
    std::printf("     expected use %d named %d\n", use, named);
    ++g_failed;
  }
}

// ---- (intel-1) the requirements' list ----
using aurora::vk::req::DeviceFacts;
// a device that has every feature of the list, with update-after-bind limits `uab` (all three)
DeviceFacts device(uint32_t uab) {
  DeviceFacts f;
  f.api13 = f.dynamicRendering = f.synchronization2 = f.demote = f.presents = true;
  f.arrayDynamicIndexing = f.sampledImageUpdateAfterBind = true;
  f.uabStageSampledImages = f.uabSetSampledImages = f.uabStageResources = uab;
  f.multiDrawIndirect = f.drawIndirectFirstInstance = f.dualSourceBlend = true;
  return f;
}
// one case: the facts and the requirement named (nullptr: all met)
void need(const char* name, const DeviceFacts& f, const char* unmet) {
  const char* r = aurora::vk::req::first_unmet(f);
  ++g_cases;
  const bool ok = unmet == nullptr ? r == nullptr : r != nullptr && std::strcmp(r, unmet) == 0;
  std::printf("%s %s: %s\n", ok ? "ok  " : "FAIL", name, r != nullptr ? r : "meets the requirements");
  if (!ok) {
    std::printf("     expected %s\n", unmet != nullptr ? unmet : "meets the requirements");
    ++g_failed;
  }
}
// 0.7.33's three texture rows (vk_core.inl before intel-1): the PLAIN limits, the table's set counted against them
const char* before_073(uint32_t stageSampled, uint32_t setSampled, uint32_t stageResources) {
  if (stageSampled < aurora::vk::req::kSampledImagesNeeded)
    return "8,208 textures a shader stage (maxPerStageDescriptorSampledImages)";
  if (setSampled < aurora::vk::req::kSampledImagesNeeded)
    return "8,208 textures a descriptor set (maxDescriptorSetSampledImages)";
  if (stageResources < aurora::vk::req::kStageResourcesNeeded)
    return "8,256 resources a shader stage (maxPerStageResources)";
  return nullptr;
}
void requirements() {
  // Intel(R) UHD Graphics on Windows (driver 101.5518 / UHD 770 101.6464): plain 200 sampled images and 200 resources a stage,
  // 1,800 sampled images a set; update-after-bind 1,048,576 each; every feature of the list true
  const DeviceFacts intel = device(1048576);
  {
    const char* b = before_073(200, 1800, 200);
    ++g_cases;
    const bool ok = b != nullptr && std::strcmp(b, "8,208 textures a shader stage (maxPerStageDescriptorSampledImages)") == 0;
    std::printf("%s Intel UHD by 0.7.33's plain rows -> refused: %s\n", ok ? "ok  " : "FAIL", b != nullptr ? b : "(met)");
    g_failed += ok ? 0 : 1;
  }
  need("Intel UHD (Windows driver's numbers) -> meets the list", intel, nullptr);
  need("RTX 4090-like (update-after-bind 1,048,576 or more) -> meets the list", device(1048576 * 4), nullptr);
  DeviceFacts noUab = intel;
  noUab.sampledImageUpdateAfterBind = false;
  need("no update-after-bind for sampled images -> refused naming the feature", noUab,
       "a texture table in an update-after-bind set (descriptorBindingSampledImageUpdateAfterBind)");
  need("update-after-bind limits of 0 (a driver without descriptor indexing's limits) -> refused naming the stage's textures",
       device(0), kStage);
  DeviceFacts set = intel;
  set.uabSetSampledImages = 8207;
  need("one texture short a set -> refused naming the set's limit", set,
       "8,208 textures a descriptor set (maxDescriptorSetUpdateAfterBindSampledImages)");
  DeviceFacts res = intel;
  res.uabStageResources = 8208;
  need("textures enough but not every resource a stage -> refused naming the resources", res,
       "8,256 resources a shader stage (maxPerStageUpdateAfterBindResources)");
  need("exactly the numbers needed -> meets the list", [] {
    DeviceFacts f = device(aurora::vk::req::kSampledImagesNeeded);
    f.uabStageResources = aurora::vk::req::kStageResourcesNeeded;
    return f;
  }(), nullptr);
  DeviceFacts mdi = intel;
  mdi.multiDrawIndirect = false;
  need("no multi-draw indirect (AURORA_TEST_UNMET's case) -> refused naming it", mdi, kMdi);
  DeviceFacts dual = intel;
  dual.dualSourceBlend = false;
  need("no dual-source blending -> refused naming it (gpu-1: the one blend state U)", dual, "dual-source blending (dualSrcBlend)");
  std::size_t n = 0;
  aurora::vk::req::first_unmet(intel, &n);
  ++g_cases;
  std::printf("%s the list has %zu requirements (13: gpu-1 piece 1 took the blend per draw out and dual-source blending in, piece 2 "
              "the vertex input per draw out, piece 3 the pipeline libraries out)\n", n == 13 ? "ok  " : "FAIL", n);
  g_failed += n == 13 ? 0 : 1;
}
}  // namespace

int main() {
  requirements();
  // the player's laptop (2026-11-30): Windows lists the built-in graphics first; it lacks the texture table, the discrete GPU meets all
  expect("integrated first and lacking, discrete meeting -> the discrete", {{I, true, kStage}, {D, true, nullptr}}, 1);
  expect("discrete lacking, integrated meeting -> the integrated", {{D, true, kMdi}, {I, true, nullptr}}, 1);
  expect("discrete first and lacking, integrated meeting -> the integrated", {{I, true, nullptr}, {D, true, kMdi}}, 0);
  expect("both meeting, integrated first -> the discrete", {{I, true, nullptr}, {D, true, nullptr}}, 1);
  expect("both meeting, discrete first -> the discrete", {{D, true, nullptr}, {I, true, nullptr}}, 0);
  expect("two discrete meeting -> the first", {{I, true, nullptr}, {D, true, nullptr}, {D, true, nullptr}}, 1);
  expect("none meeting, integrated first -> fails naming the discrete", {{I, true, kStage}, {D, true, kMdi}}, -1, 1);
  expect("none meeting, discrete first -> fails naming the discrete", {{D, true, kMdi}, {I, true, kStage}}, -1, 0);
  expect("none meeting, no discrete -> fails naming the first integrated", {{O, true, kMdi}, {I, true, kStage}, {I, true, kMdi}}, -1, 1);
  expect("one discrete meeting -> it", {{D, true, nullptr}}, 0);
  expect("one discrete lacking -> fails naming it", {{D, true, kMdi}}, -1, 0);
  expect("one integrated meeting -> it", {{I, true, nullptr}}, 0);
  expect("one integrated lacking -> fails naming it", {{I, true, kStage}}, -1, 0);
  // a device that cannot present to the game's window is never chosen
  expect("discrete meeting but not presenting, integrated meeting -> the integrated", {{D, false, nullptr}, {I, true, nullptr}}, 1);
  expect("only device meets but cannot present -> fails naming it", {{D, false, nullptr}}, -1, 0);
  expect("integrated not presenting, discrete lacking -> fails naming the discrete", {{I, false, nullptr}, {D, true, kMdi}}, -1, 1);
  expect("other meeting but not presenting, nothing else -> fails naming it", {{O, false, nullptr}}, -1, 0);
  // other kinds (lavapipe, a virtual GPU): only when no discrete or integrated GPU presents, as before
  expect("only a CPU device (lavapipe), meeting -> it", {{O, true, nullptr}}, 0);
  expect("a real GPU not presenting, CPU meeting -> the CPU", {{D, false, nullptr}, {O, true, nullptr}}, 1);
  expect("integrated lacking, CPU meeting -> fails naming the integrated (never the CPU in place of a real GPU)",
         {{O, true, nullptr}, {I, true, kStage}}, -1, 1);
  expect("discrete meeting, CPU first -> the discrete", {{O, true, nullptr}, {D, true, nullptr}}, 1);
  expect("other lacking, presenting second -> fails naming the presenting one", {{O, false, kMdi}, {O, true, kMdi}}, -1, 1);
  expect("no device -> fails, nothing named", {}, -1, -1);
  if (g_failed != 0) {
    std::printf("vk_gpu_choice: FAIL (%d of %d cases)\n", g_failed, g_cases);
    return 1;
  }
  std::printf("vk_gpu_choice: PASS (%d cases)\n", g_cases);
  return 0;
}
