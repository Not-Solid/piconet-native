#pragma once
// THE GPU THE RENDERER USES (hotfix-071c): the choice among a PC's devices, apart from Vulkan so that it is tested with no device
// (tests/vk_gpu_choice). vk_core.inl make_device (gpu < 0) fills one candidate a device: its kind, whether it presents to the
// game's window, and the first requirement of the renderer's one list it lacks (none: it meets them). Before, the first device
// that presented and was a discrete or an integrated GPU was taken and only then checked: a laptop whose built-in graphics come
// first in Windows' list failed to start while its discrete GPU would have run the game.
// Included by vk_core.inl's two users before their namespaces (lib/vk/device.cpp, tests/vk_bench/vk_device.inl).
#include <cstddef>

namespace aurora::vk {

enum class GpuKind { Discrete, Integrated, Other };  // Other: a virtual GPU, a CPU (lavapipe), or a device of no kind

struct GpuCandidate {
  GpuKind kind;
  bool presents;      // to the game's window (true for every device when there is no window)
  const char* unmet;  // the first requirement it lacks; nullptr: it meets them all
};

struct GpuChoice {
  int use;          // the device to make; -1: none meets the requirements (the start fails)
  int named;        // use < 0: the device whose lack the start's message names (-1: there is no device)
  const char* why;  // in words, for the log
};

// The order: a discrete GPU that presents and meets the requirements, else an integrated one, else (only when no discrete or
// integrated GPU presents at all, as before: lavapipe or a virtual GPU on a test machine, never the CPU in place of a player's
// real GPU) any other device that does. Of each kind, the first in the system's list. None: the device a player would expect
// to be used is named: the first discrete GPU, else the first integrated one, else the first that presents, else the first.
inline GpuChoice choose_gpu(const GpuCandidate* c, std::size_t n) noexcept {
  const auto first = [&](GpuKind kind, bool meeting) -> int {
    for (std::size_t i = 0; i < n; ++i)
      if (c[i].kind == kind && (!meeting || (c[i].presents && c[i].unmet == nullptr)))
        return static_cast<int>(i);
    return -1;
  };
  int i = first(GpuKind::Discrete, true);
  if (i >= 0)
    return {i, -1, "the first discrete GPU that meets the requirements"};
  i = first(GpuKind::Integrated, true);
  if (i >= 0)
    return {i, -1, "no discrete GPU meets the requirements: the first integrated GPU that does"};
  bool realPresents = false;
  for (std::size_t k = 0; k < n; ++k)
    realPresents = realPresents || (c[k].presents && c[k].kind != GpuKind::Other);
  i = realPresents ? -1 : first(GpuKind::Other, true);
  if (i >= 0)
    return {i, -1, "no discrete or integrated GPU presents: the first other device that meets the requirements"};
  int named = first(GpuKind::Discrete, false);
  if (named >= 0)
    return {-1, named, "no device meets the requirements: the first discrete GPU's lack is named"};
  named = first(GpuKind::Integrated, false);
  if (named >= 0)
    return {-1, named, "no device meets the requirements: the first integrated GPU's lack is named"};
  for (std::size_t k = 0; k < n; ++k)
    if (c[k].presents)
      return {-1, static_cast<int>(k), "no device meets the requirements: the first that presents is named"};
  return {-1, n > 0 ? 0 : -1, n > 0 ? "no device meets the requirements: the first is named" : "no device"};
}

}  // namespace aurora::vk
