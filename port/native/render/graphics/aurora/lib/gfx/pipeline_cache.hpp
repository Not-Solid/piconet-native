#pragma once
// WHAT IS LEFT OF THE PIPELINE CACHE (render1-vk17: Dawn deleted). Every pipeline is the Vulkan backend's (lib/vk/pipelines.hpp),
// made up front; Dawn's cache, its seed of named sets and its compile threads are gone. Left: the shader type's number (a part of
// the keys fzr's generated forms are counted by), the boot's clock, and the host's word that a set is about to be drawn, passed
// on to fzr's preparation (its stock and kept lists).
#include <cstddef>
#include <cstdint>

#include "types.hpp"

namespace aurora::gx {
struct PipelineConfig;
} // namespace aurora::gx

namespace aurora::gfx {

enum class ShaderType : uint8_t {
  Clear = 0,
  GX = 1,
};

// The host names a set it is about to draw (aurora_present_pipelines_ahead). The first time, fzr's preparation is told it begins
// (the sink called once, empty: its stock and kept lists are made up front). Any thread.
void pipelines_ahead(const char* set);
using AheadSink = void (*)(const gx::PipelineConfig* configs, size_t count, const char* set);
void set_pipelines_ahead_sink(AheadSink sink);

// Milliseconds since the process started (Windows: its creation time; elsewhere since this library was loaded)
double ms_since_process_start();

} // namespace aurora::gfx
