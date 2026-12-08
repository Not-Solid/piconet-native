// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// fzr_spirv_pack [OUT]: THE SHIPPED SPIR-V (gpu-1 piece 5), made when the renderer is built and shipped beside the program
// (lib/vk/spirv_pack.hpp), so a player's first start pays only the driver's part for what it holds. NO GAME, NO DISC, NO DEVICE.
// What it holds is what can be known when WE build the program: the immediate seed (gpu-2: the rule over the records fzr_imm_seed.bin
// beside this program, its told keys written beside the pack as fzr_imm_told.bin for the start to read as they are) told through the start's own path for one key
// (imm_forms::tell_form: the canonical form, forms::make, the text back end, the Vulkan backend's tell, the motion twin) on every
// scene layout a player can choose (MSAA off / 4x: the settings' two; the scene's colour SDR (BGRA8, RGBA8) or HDR (RGBA16F)) and the
// copies' layout beside each (batch.hpp copies_layout, as batch.cpp layout_ahead asks it), with the motion twins (AURORA_MBLUR=1:
// a start makes them whenever Motion Blur may be turned on); then every told text's two stages (fzr::text::stages, as the makers
// split them) through the makers' own glslang call (vk::spirv_of), keyed by their sources (spirv_pack::key_of).
// What only the player's PC knows, compiled there at its first start and kept in its own cache (vk_spirv.bin): the disc walk's forms
// (the player's disc and its mods: fzr::disc_walk), the host's own sets and the passes' own small texts, a layout no setting here
// makes. A stage the pack lacks is compiled as before; a stage whose source differs is another key: a pack never gives a stage
// the wrong SPIR-V.
// OUT: the pack's path (default: fzr_spirv.bin beside this program). -j N: the compiling threads (default 4). Exit 0 with a line
// of counts; 1 when the seed's records are missing, the told keys cannot be written or a stage does not compile (the build stops).
#include "fzr/batch.hpp"
#include "fzr/imm_forms.hpp"
#include "fzr/imm_seed.hpp"
#include "fzr/text.hpp"
#include "gfx/resources.hpp"
#include "screen/screen.hpp"
#include "vk/pipelines.hpp"
#include "vk/spirv_pack.hpp"

#include <aurora/gfx.hpp>
#include <SDL3/SDL_filesystem.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace aurora;

int main(int argc, char** argv) {
  const auto t0 = std::chrono::steady_clock::now();
  std::string out;
  unsigned jobs = 4;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "-j") == 0 && i + 1 < argc)
      jobs = static_cast<unsigned>(std::max(1, std::atoi(argv[++i])));
    else
      out = argv[i];
  }
  if (out.empty()) {
    const char* base = SDL_GetBasePath();
    out = std::string(base != nullptr ? base : "") + vk::spirv_pack::kShippedName;
  }
#ifdef _WIN32
  _putenv_s("AURORA_MBLUR", "1");
#else
  setenv("AURORA_MBLUR", "1", 1);
#endif
  gfx::detail::resources().limits.minUniformBufferOffsetAlignment = 256;  // (as fzr_gen_unit: the record's rounding; not in a text)
  // (gpu-2) THE SEED's TOLD KEYS made here, not at the start: the rule (imm_seed_expand per_caller) over the records beside this
  // program, written beside the pack (fzr_imm_told.bin, imm_seed::all reads it at the first frame)
  const std::vector<uint32_t>* who = nullptr;
  const std::vector<gx::PipelineConfig>& records = fzr::imm_seed::records(&who);
  if (records.empty()) {
    std::fprintf(stderr, "fzr_spirv_pack: no immediate seed's records beside the program (%s)\n", fzr::imm_seed::kRecordsName);
    return 1;
  }
  std::vector<gx::PipelineConfig> seed;
  fzr::imm_seed_expand::PerCaller st{};
  const auto r0 = std::chrono::steady_clock::now();
  fzr::imm_seed::told_of(records, *who, seed, &st);
  const double ruleMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - r0).count();
  {
    const std::string dir = out.substr(0, out.find_last_of("/\\") + 1);
    const std::string told = dir + fzr::imm_seed::kToldName, tmp = told + ".tmp";
    std::remove(told.c_str());
    if (!fzr::imm_seed::write_file(tmp.c_str(), seed) || std::rename(tmp.c_str(), told.c_str()) != 0) {
      std::fprintf(stderr, "fzr_spirv_pack: %s not written\n", told.c_str());
      return 1;
    }
    std::printf("fzr_spirv_pack: %s: %zu told keys of %zu records (%zu with a drawer named) over %zu families and %zu states: the named "
                "drawers' %zu, the records with none %zu; the rule ran %.0f ms\n", told.c_str(), seed.size(), st.records, st.withCaller,
                st.families, st.states, st.named, st.rule, ruleMs);
  }
  // ---- tell: the seed on every scene layout a player can choose, and the copies' layout beside it ----
  const uint32_t samples[] = {1, 4};
  const gpu::TextureFormat colours[] = {gpu::TextureFormat::BGRA8Unorm, gpu::TextureFormat::RGBA8Unorm, gpu::TextureFormat::RGBA16Float};
  size_t layouts = 0, told = 0, none = 0;
  std::vector<uint64_t> seen;
  for (const uint32_t s : samples)
    for (const gpu::TextureFormat c : colours) {
      screen::g_graphicsConfig.msaaSamples = s;
      screen::g_graphicsConfig.gbuffer = screen::g_graphicsConfig.normalBuffer = false;
      screen::g_frameBuffer.format = c;
      const gfx::RenderTargetLayout scene = gfx::scene_render_target_layout_at(s);
      const gfx::RenderTargetLayout copies = fzr::copies_layout(scene);
      for (const gfx::RenderTargetLayout* t : {&scene, &copies}) {
        if (std::find(seen.begin(), seen.end(), t->key) != seen.end())
          continue;
        seen.push_back(t->key), ++layouts;
        for (size_t i = 0; i < seed.size(); ++i) {
          const void* id = nullptr;
          ++(fzr::imm_forms::tell_form(seed[i], *t, i, id) == 1 ? told : none);
        }
      }
    }
  // ---- the stages: every told text's two, once a distinct source ----
  struct Stage {
    vk::spirv_pack::Key key;
    std::string glsl;
    bool vertex;
  };
  std::vector<Stage> stages;
  vk::spirv_pack::Map pack;
  const std::vector<std::string> texts = vk::pipes::told_texts();
  for (const std::string& text : texts) {
    const fzr::text::Stages st = fzr::text::stages(text);
    for (const auto& [glsl, vertex] : {std::pair{&st.vert, true}, std::pair{&st.frag, false}}) {
      if (glsl->empty())
        continue;
      const auto k = vk::spirv_pack::key_of(*glsl, vertex);
      if (pack.try_emplace(k).second)
        stages.push_back({k, *glsl, vertex});
    }
  }
  // ---- compile: the makers' glslang, `jobs` threads ----
  std::atomic<size_t> next{0};
  std::atomic<uint32_t> failed{0};
  std::mutex lock;
  std::vector<std::thread> threads;
  for (unsigned j = 0; j < std::max(1u, jobs); ++j)
    threads.emplace_back([&] {
      for (size_t i; (i = next.fetch_add(1)) < stages.size();) {
        std::string err;
        std::vector<uint32_t> w = vk::spirv_pack::compile(stages[i].glsl, stages[i].vertex, err);
        std::lock_guard g{lock};
        if (w.empty()) {
          if (failed.fetch_add(1) < 4)
            std::fprintf(stderr, "fzr_spirv_pack: a %s stage did not compile: %s\n", stages[i].vertex ? "vertex" : "fragment",
                         err.c_str());
          pack.erase(stages[i].key);
        } else
          pack[stages[i].key] = std::move(w);
      }
    });
  for (auto& t : threads)
    t.join();
  const std::vector<uint8_t> bytes = vk::spirv_pack::bytes(vk::spirv_pack::kShippedMagic, pack);
  const std::string tmp = out + ".tmp";
  FILE* f = std::fopen(tmp.c_str(), "wb");
  const bool wrote = f != nullptr && std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
  if (f != nullptr && std::fclose(f) != 0)
    return 1;
  std::remove(out.c_str());
  if (!wrote || std::rename(tmp.c_str(), out.c_str()) != 0) {
    std::fprintf(stderr, "fzr_spirv_pack: %s not written\n", out.c_str());
    return 1;
  }
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  std::printf("fzr_spirv_pack: %s: %zu stages (%.1f MiB) of %zu texts: the seed's %zu keys on %zu target layouts, %zu forms told, %zu "
              "no form; %u stages failed; %.0f ms on %u threads\n",
              out.c_str(), pack.size(), bytes.size() / 1048576.0, texts.size(), seed.size(), layouts, told, none, failed.load(), ms,
              std::max(1u, jobs));
  return failed.load() == 0 ? 0 : 1;
}
