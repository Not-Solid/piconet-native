// vk_gpu_choice (hotfix-071c): the GPU choice (lib/vk/gpu_choice.hpp choose_gpu) over made-up lists of devices: NO game, NO device.
// make_device (lib/vk/vk_core.inl, gpu < 0) fills one candidate a device; this program checks the order on the lists a player's PC
// can have (a laptop's built-in graphics listed before its discrete GPU, the reverse, one device, none meeting the requirements).
// Exit 0 and "vk_gpu_choice: PASS" when every case holds; else a FAIL line a case and exit 1. No gtest: a plain main.
#include "vk/gpu_choice.hpp"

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
const char* const kStage = "8,208 textures a shader stage (maxPerStageDescriptorSampledImages)";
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
}  // namespace

int main() {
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
