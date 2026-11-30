#pragma once
// rt_parked.hpp: ray tracing is PARKED (owner, 2026-11-22: left in recompcore's and piconet-runner's histories, rebuilt
// later on fzr's scene data). This one header stands in for the left-out rt_capture.hpp, rt_rays.hpp, rt_scene.hpp,
// rt_live.hpp, rt_ident.hpp and soft_cards.hpp: every name the rest of the renderer still uses, with the value the
// native program's start gives it today (app_core.cpp: AURORA_RT dropped, AURORA_RT_SHOWN=0, so the host owns the rays
// and they are never wanted nor shown). The call sites stay as they were and compile to nothing.
// rt_format.hpp (the draw marks: mblur, sload, redraw) and gbuffer.* (the motion blur's per-draw block) are NOT ray
// tracing and stay as they are.
#include "gx.hpp"
#include "look_keys.hpp"  // rt::neutralise (rt_capture.hpp brought it in)
#include "rt_format.hpp"  // the marks (rt_scene.hpp / rt_ident.hpp brought them in)
#include "../gfx/types.hpp"

#include <aurora/gpu.hpp>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace aurora::gx::rt {
// rt_rays.hpp: the host's word (AURORA_RT_SHOWN set: host) with the rays neither wanted nor shown
struct Rays {
  std::atomic<bool> wanted{false}, shown{false};
  bool host = true;
  bool shownAtStart = false;
};
inline Rays g_rays;
inline thread_local bool t_raysLook = false;
inline bool rays_shown() noexcept { return false; }
inline bool rays_wanted() noexcept { return false; }
// a switch of the ray set acts only while the rays are shown: never
inline bool with_rays(bool) noexcept { return false; }

// rt_capture.hpp
inline bool g_neutral = false;
inline bool g_gameLightOff = false;
inline bool g_noVertexColour = false;
inline float g_ambientWarmth = 0.f;
inline bool g_gameLit[2]{};
inline bool g_capturing = false;
inline bool g_noHud = false;
inline bool g_live = false;
inline bool g_hook = false;
inline bool skip_draw() noexcept { return false; }
inline void note_draw(u16, GXPrimitive, GXVtxFmt, const u8*) noexcept {}
inline void start() noexcept {}
inline bool configured() noexcept { return false; }
inline void set_shown(bool) noexcept {}
inline int live_state() noexcept { return -1; }  // no live pass: aurora_present_rays / _rays_compiled answer "off"
inline void let_go_live() noexcept {}
inline int warm_live() noexcept { return 2; }
inline void textures_cut() noexcept {}
inline std::uint32_t texture_gen() noexcept { return 0; }
inline void before_draw() noexcept {}
inline void efb_cleared() noexcept {}
inline void capture_draw(GXPrimitive, GXVtxFmt, u16, const u8*, size_t) noexcept {}
inline void capture_sum_rows() noexcept {}
inline void frame_end() noexcept {}
inline void begin_copy(std::uint64_t) noexcept {}
inline void copy_step(std::uint64_t, std::uint32_t) noexcept {}
inline std::uint32_t step_of(std::uint64_t) noexcept { return 0; }

// rt_scene.hpp. WHAT A REBUILD NEEDS (render1-vk25): the course's scene came from the disc's files the host fed in
// (app_dvd.c tell_models / app_dvd_models_again -> gfx_aurora.c -> aurora_present_model_file -> scene::add_file / add_course: every
// file that might hold models whole once, the course's collision file at each load, and the race loaded behind the shown one
// as `later`); that feed is deleted. A rebuild takes its scene from fzr's own scene data (the retained course and model
// batches), not from the files again.
namespace scene {
struct Scene;
inline bool on() noexcept { return false; }
inline void clear() {}
inline std::shared_ptr<Scene> current() { return {}; }
} // namespace scene

// rt_live.hpp
namespace live {
template <class Request>
inline void between_set(const Request&, std::size_t) noexcept {}
} // namespace live
} // namespace aurora::gx::rt

// rt_ident.hpp
namespace aurora::gx::ident_stats {
inline void told() noexcept {}
} // namespace aurora::gx::ident_stats

// soft_cards.hpp: the soft cards were a ray-tracing look (AURORA_RT_SOFT_CARDS, only while the rays are shown): never on
namespace aurora::gx::soft {
inline bool on() noexcept { return false; }
inline bool asked() noexcept { return false; }
inline u8 kind(GXPrimitive) noexcept { return 0; }
inline void before_draw(GXPrimitive) noexcept {}
inline void efb_cleared() noexcept {}
inline gfx::BindGroupRef bind_group() noexcept { return {}; }
inline float share() noexcept { return 0.03f; }  // soft_cards.cpp ShareDefault: a value the shader info still writes
inline void shutdown() noexcept {}
} // namespace aurora::gx::soft
