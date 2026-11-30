// THE RENDERER's TARGETS AND HOST STATE (render1-vk17: Dawn deleted; gpu.hpp). Nothing here touches a GPU: the scene's targets
// are identities the recorder names a pass's attachments by and the Vulkan backend holds the images of (lib/vk/vk.cpp target_for:
// made again when a target's format, size or samples change).
#include "screen.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "../gfx/frame.hpp"
#include "../gx/rt_parked.hpp"  // (ray tracing parked: was rt_rays.hpp)
#include "../core.hpp"
#include "../internal.hpp"
#include "../window.hpp"
#include "hdr.hpp"
#include "vrr.hpp"

namespace aurora::screen {
std::atomic_bool g_processEnding = false;
GraphicsConfig g_graphicsConfig;
TextureWithSampler g_frameBuffer;
TextureWithSampler g_frameBufferResolved;
TextureWithSampler g_depthBuffer;
gpu::TextureView g_depthOnlyView;
TextureWithSampler g_normalBuffer;
TextureWithSampler g_idBuffer;
TextureWithSampler g_motionBuffer;
uint64_t g_deviceLocalBytes = 0;

namespace {
void* g_hostWindow = nullptr;
TextureWithSampler g_presentOverride;
std::atomic_bool g_vsyncEnabled = true;
// the host's asks while running, taken at the next surface refresh between two frames (refresh_surface)
std::atomic<uint32_t> g_msaaAsked{0};
std::atomic<uint64_t> g_targetsMade{0};
std::atomic<int> g_hdrAsked{-1};  // 1 on, 0 off, -1 nothing asked
std::atomic_bool g_sceneFormatAsked{false};
std::atomic<int> g_motionAsked{-1};  // 1 on, 0 off, -1 the start's
std::atomic_bool g_motionAskedNew{false};
bool g_normalBufferKept = false;  // (the normal buffer was on before an MSAA count without it: back with MSAA off)

bool env_is(const char* name, char c) {
  const char* v = std::getenv(name);
  return v != nullptr && v[0] == c;
}
bool float_asked() {
  const char* v = std::getenv("AURORA_LOOK_RAW");
  return v != nullptr && (v[0] == '1' || v[0] == '2');
}
bool gbuffer_wanted() {
  static const bool on = env_is("AURORA_GBUF", '1');
  return on;
}
TextureWithSampler target(uint32_t width, uint32_t height, gpu::TextureFormat format, uint32_t samples, gpu::TextureUsage usage) {
  const gpu::TextureDescriptor d{.usage = usage, .size = {width, height, 1}, .format = format, .sampleCount = samples};
  TextureWithSampler t{.texture = gpu::make_texture(d), .size = {width, height, 1}, .format = format};
  const gpu::TextureViewDescriptor v{.dimension = gpu::TextureViewDimension::e2D};
  t.view = t.texture.CreateView(&v);
  t.sampler = gpu::make_sampler({.addressModeU = gpu::AddressMode::ClampToEdge, .addressModeV = gpu::AddressMode::ClampToEdge,
                                 .addressModeW = gpu::AddressMode::ClampToEdge, .magFilter = gpu::FilterMode::Linear,
                                 .minFilter = gpu::FilterMode::Linear, .mipmapFilter = gpu::MipmapFilterMode::Linear,
                                 .lodMaxClamp = 1000.f});
  return t;
}
constexpr gpu::TextureUsage kTargetUsage = gpu::TextureUsage::RenderAttachment | gpu::TextureUsage::TextureBinding |
                                           gpu::TextureUsage::CopySrc | gpu::TextureUsage::CopyDst;

// the scene's targets made at the sizes and asks now (the Vulkan backend makes their images at their first pass)
void make_targets(uint32_t width, uint32_t height, uint32_t nativeWidth, uint32_t nativeHeight, bool force) {
  if (width == 0 || height == 0 || nativeWidth == 0 || nativeHeight == 0)
    return;
  const bool sizeChanged = g_graphicsConfig.surfaceConfiguration.width != nativeWidth || g_graphicsConfig.surfaceConfiguration.height != nativeHeight ||
                           g_frameBuffer.size.width != width || g_frameBuffer.size.height != height;
  if (!force && !sizeChanged)
    return;
  g_graphicsConfig.surfaceConfiguration.width = nativeWidth;
  g_graphicsConfig.surfaceConfiguration.height = nativeHeight;
  g_targetsMade.fetch_add(1, std::memory_order_acq_rel);
  const uint32_t samples = g_graphicsConfig.msaaSamples;
  const gpu::TextureFormat format = wanted_scene_format();
  g_frameBuffer = target(width, height, format, samples, kTargetUsage);
  g_presentOverride = {};
  g_frameBufferResolved = target(width, height, format, 1, kTargetUsage);
  g_graphicsConfig.depthFormat = scene_depth_format(!(gbuffer_wanted() && samples == 1) && scene_motion_at(samples));
  g_depthBuffer = target(width, height, g_graphicsConfig.depthFormat, samples, gpu::TextureUsage::RenderAttachment | gpu::TextureUsage::TextureBinding);
  g_depthOnlyView = {};
  if (g_graphicsConfig.depthFormat == gpu::TextureFormat::Depth32FloatStencil8) {
    const gpu::TextureViewDescriptor depthOnly{.dimension = gpu::TextureViewDimension::e2D, .aspect = gpu::TextureAspect::DepthOnly};
    g_depthOnlyView = g_depthBuffer.texture.CreateView(&depthOnly);
  }
  if (g_graphicsConfig.normalBuffer)
    g_normalBuffer = target(width, height, NormalBufferFormat, 1, gpu::TextureUsage::RenderAttachment | gpu::TextureUsage::CopySrc);
  g_graphicsConfig.gbuffer = gbuffer_wanted() && samples == 1;
  g_graphicsConfig.motion = g_graphicsConfig.gbuffer || scene_motion_at(samples);
  g_idBuffer = g_graphicsConfig.gbuffer ? target(width, height, IdBufferFormat, 1, kTargetUsage) : TextureWithSampler{};
  g_motionBuffer = g_graphicsConfig.gbuffer   ? target(width, height, MotionBufferFormat, 1, kTargetUsage)
                   : g_graphicsConfig.motion ? target(width, height, MotionOnlyFormat, samples, kTargetUsage)
                                             : TextureWithSampler{};
}
} // namespace

void set_host_window(void* window) noexcept { g_hostWindow = window; }
void* host_window() noexcept { return g_hostWindow; }
bool vsync_enabled() noexcept { return g_vsyncEnabled.load(std::memory_order_acquire); }

bool raw_picture_asked() noexcept {
  static const bool on = env_is("AURORA_LOOK_RAW", '1');
  return on;
}
bool raw_picture() noexcept { return gx::rt::with_rays(raw_picture_asked()); }
gpu::TextureFormat present_format() noexcept {
  return hdr::on() ? gpu::TextureFormat::RGBA16Float : g_graphicsConfig.surfaceConfiguration.format;
}
bool float_picture() noexcept {
  static const bool on = float_asked();
  return gx::rt::with_rays(on) || hdr::on();
}
gpu::TextureFormat rays_scene_format() noexcept {
  return float_asked() ? gpu::TextureFormat::RGBA16Float : g_graphicsConfig.surfaceConfiguration.format;
}
gpu::TextureFormat plain_scene_format() noexcept {
  return (hdr::on() || (float_asked() && !gx::rt::g_rays.host)) ? gpu::TextureFormat::RGBA16Float : g_graphicsConfig.surfaceConfiguration.format;
}
gpu::TextureFormat scene_format_with_hdr(bool on) noexcept {
  return gx::rt::with_rays(float_asked()) || on ? gpu::TextureFormat::RGBA16Float : g_graphicsConfig.surfaceConfiguration.format;
}
gpu::TextureFormat wanted_scene_format() noexcept {
  return float_picture() ? gpu::TextureFormat::RGBA16Float : g_graphicsConfig.surfaceConfiguration.format;
}
gpu::TextureFormat scene_format() noexcept { return g_frameBuffer.texture ? g_frameBuffer.format : wanted_scene_format(); }

void set_present_override(const gpu::Texture& texture, const gpu::TextureView& view, gpu::Extent3D size, gpu::TextureFormat format) noexcept {
  g_presentOverride = {.texture = texture, .view = view, .size = size, .format = format, .sampler = g_frameBuffer.sampler};
}
TextureWithSampler present_override() noexcept { return g_presentOverride; }
void restore_present_override(const TextureWithSampler& saved) noexcept { g_presentOverride = saved; }
const TextureWithSampler& present_source() noexcept {
  if (g_presentOverride.texture)
    return g_presentOverride;
  return g_graphicsConfig.msaaSamples > 1 ? g_frameBufferResolved : g_frameBuffer;
}


Viewport calculate_present_viewport(uint32_t surface_width, uint32_t surface_height, uint32_t content_width,
                                    uint32_t content_height) noexcept {
  if (surface_width == 0 || surface_height == 0 || content_width == 0 || content_height == 0)
    return {};
  const auto fit = [](uint32_t side, uint32_t num, uint32_t den, uint32_t most) {
    return std::min<uint32_t>(most, std::max<uint32_t>(1u, static_cast<uint32_t>(std::lround(static_cast<double>(side) * num / den))));
  };
  uint32_t w = surface_width, h = fit(w, content_height, content_width, surface_height);
  if (h == surface_height)
    w = fit(h, content_width, content_height, surface_width);
  return {.left = static_cast<float>((surface_width - w) / 2), .top = static_cast<float>((surface_height - h) / 2),
          .width = static_cast<float>(w), .height = static_cast<float>(h), .znear = 0.f, .zfar = 1.f};
}

bool motion_wanted() noexcept {
  static const bool on = env_is("AURORA_MBLUR", '1');
  return on;
}
bool motion_asked() noexcept {
  static const bool start = !env_is("AURORA_MBLUR_TARGET", '0');
  const int asked = g_motionAsked.load(std::memory_order_acquire);
  return motion_wanted() && (asked < 0 ? start : asked != 0);
}
bool scene_gbuffer_at(uint32_t samples) noexcept { return gbuffer_wanted() && samples == 1; }
bool scene_motion_at(uint32_t samples, bool asked) noexcept { return motion_wanted() && asked && !scene_gbuffer_at(samples); }
bool scene_motion_at(uint32_t samples) noexcept { return scene_motion_at(samples, motion_asked()); }
bool motion_shaders() noexcept { return motion_wanted(); }
bool alpha_marks() noexcept {
  static const bool on = motion_shaders();
  return on;
}
gpu::TextureFormat scene_depth_format(bool motion) noexcept {
  return motion && alpha_marks() ? gpu::TextureFormat::Depth32FloatStencil8 : gpu::TextureFormat::Depth32Float;
}
bool scene_normals_at(uint32_t samples) noexcept { return samples == 1 && (g_graphicsConfig.normalBuffer || g_normalBufferKept); }
bool enable_normal_buffer() {
  if (g_graphicsConfig.normalBuffer)
    return true;
  if (g_graphicsConfig.msaaSamples != 1 || g_frameBuffer.size.width == 0 || g_frameBuffer.size.height == 0)
    return false;
  g_normalBuffer = target(g_frameBuffer.size.width, g_frameBuffer.size.height, NormalBufferFormat, 1,
                          gpu::TextureUsage::RenderAttachment | gpu::TextureUsage::CopySrc);
  g_graphicsConfig.normalBuffer = true;
  return true;
}

bool initialize() {
  g_vsyncEnabled.store(core::config().fifo, std::memory_order_release);
  vrr::start(true);  // (the present modes are the Vulkan swap chain's: lib/vk/present.cpp)
  const auto size = window::get_window_size();
  g_graphicsConfig.surfaceConfiguration = {.width = size.native_fb_width, .height = size.native_fb_height};
  g_graphicsConfig.msaaSamples = core::config().msaa;
  g_graphicsConfig.textureAnisotropy = core::config().anisotropy;
  g_graphicsConfig.depthFormat = scene_depth_format(false);
  hdr::choose();
  make_targets(size.fb_width, size.fb_height, size.native_fb_width, size.native_fb_height, true);
  return true;
}

void shutdown() {
  gfx::gpu_synchronize();
  vrr::shutdown();
  hdr::shutdown();
  g_frameBuffer = {}, g_frameBufferResolved = {}, g_depthBuffer = {}, g_depthOnlyView = {}, g_normalBuffer = {}, g_idBuffer = {};
  g_motionBuffer = {}, g_presentOverride = {};
  g_graphicsConfig.normalBuffer = g_graphicsConfig.gbuffer = g_graphicsConfig.motion = false;
}

bool refresh_surface(bool) {
  gfx::gpu_synchronize();
  const auto size = window::get_window_size();
  bool remake = false;
  if (const int asked = g_hdrAsked.exchange(-1, std::memory_order_acq_rel); asked >= 0 && (asked != 0) != hdr::on()) {
    hdr::set(asked != 0);
    remake |= wanted_scene_format() != g_frameBuffer.format;
  }
  if (g_sceneFormatAsked.exchange(false, std::memory_order_acq_rel))
    remake |= wanted_scene_format() != g_frameBuffer.format;
  if (g_motionAskedNew.exchange(false, std::memory_order_acq_rel))
    remake |= !g_graphicsConfig.gbuffer && scene_motion_at(g_graphicsConfig.msaaSamples) != g_graphicsConfig.motion;
  if (const uint32_t asked = g_msaaAsked.exchange(0, std::memory_order_acq_rel); asked != 0 && asked != g_graphicsConfig.msaaSamples) {
    if (asked > 1 && g_graphicsConfig.normalBuffer)
      g_graphicsConfig.normalBuffer = false, g_normalBuffer = {}, g_normalBufferKept = true;
    else if (asked == 1 && g_normalBufferKept)
      g_graphicsConfig.normalBuffer = true, g_normalBufferKept = false;
    std::fprintf(stderr, "[aurora] MSAA %u -> %u: the scene's targets made again\n", g_graphicsConfig.msaaSamples, asked);
    g_graphicsConfig.msaaSamples = asked;
    remake = true;
  }
  make_targets(size.fb_width, size.fb_height, size.native_fb_width, size.native_fb_height, remake);
  return true;
}

void resize_swapchain(uint32_t width, uint32_t height, uint32_t nativeWidth, uint32_t nativeHeight, bool force) {
  gfx::gpu_synchronize();
  make_targets(width, height, nativeWidth, nativeHeight, force);
}
void request_msaa(uint32_t samples) noexcept {
  g_msaaAsked.store(samples, std::memory_order_release);
  window::request_surface_refresh();
}
void request_motion(bool on) noexcept {
  g_motionAsked.store(on ? 1 : 0, std::memory_order_release);
  g_motionAskedNew.store(true, std::memory_order_release);
  window::request_surface_refresh();
}
void request_hdr(bool on) noexcept {
  g_hdrAsked.store(on ? 1 : 0, std::memory_order_release);
  window::request_surface_refresh();
}
bool hdr_pending() noexcept { return g_hdrAsked.load(std::memory_order_acquire) >= 0; }
void request_scene_format() noexcept {
  g_sceneFormatAsked.store(true, std::memory_order_release);
  window::request_surface_refresh();
}
void request_vsync(bool on) noexcept { g_vsyncEnabled.store(on, std::memory_order_release); }
uint64_t targets_made() noexcept { return g_targetsMade.load(std::memory_order_acquire); }
} // namespace aurora::screen

