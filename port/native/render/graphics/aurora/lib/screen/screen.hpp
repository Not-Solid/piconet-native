#pragma once
// THE RENDERER's TARGETS AND HOST STATE (render1-vk17: Dawn deleted). The window is the Vulkan backend's (lib/vk/present.hpp,
// frame_tail.hpp); what stays here is plain state: the scene's targets as identities (the recorder names a pass's attachments by
// them; the Vulkan backend holds each one's image: vk.cpp target_for), their formats and sample count, the host's asks (MSAA, the
// motion attachment, HDR, the scene's format, vsync) taken between two frames, the present's fit.
#include <aurora/math.hpp>

#include <aurora/gpu.hpp>

#include <atomic>
#include <cstdint>
#include <functional>

namespace aurora::screen {
inline constexpr gpu::TextureFormat NormalBufferFormat = gpu::TextureFormat::RGB10A2Unorm;
inline constexpr gpu::TextureFormat IdBufferFormat = gpu::TextureFormat::RGBA32Uint;
inline constexpr gpu::TextureFormat MotionBufferFormat = gpu::TextureFormat::RGBA16Float;
// AURORA_MBLUR=1 (the motion blur on Vulkan, lib/gx/mblur_vk.hpp): the surface's motion alone, two channels, at the scene's samples
inline constexpr gpu::TextureFormat MotionOnlyFormat = gpu::TextureFormat::RG16Float;

struct SurfaceConfiguration {
  gpu::TextureFormat format = gpu::TextureFormat::BGRA8Unorm;  // (the window's 8-bit picture: the Vulkan swap chain's own)
  uint32_t width = 0, height = 0;
};
struct GraphicsConfig {
  SurfaceConfiguration surfaceConfiguration;
  gpu::TextureFormat depthFormat = gpu::TextureFormat::Depth32Float;
  uint32_t msaaSamples = 1;
  uint16_t textureAnisotropy = 16;
  bool normalBuffer = false;
  bool gbuffer = false;  // AURORA_GBUF=1: g_idBuffer and g_motionBuffer are the scene's attachments 1 and 2
  bool motion = false;   // g_motionBuffer is an attachment of the scene's passes (the G-buffer's or the motion blur's)
};
struct TextureWithSampler {
  gpu::Texture texture;
  gpu::TextureView view;
  gpu::Extent3D size;
  gpu::TextureFormat format = gpu::TextureFormat::Undefined;
  gpu::Sampler sampler;
};
struct Viewport {
  float left;
  float top;
  float width;
  float height;
  float znear;
  float zfar;

  bool operator==(const Viewport& rhs) const {
    return left == rhs.left && top == rhs.top && width == rhs.width && height == rhs.height && znear == rhs.znear &&
           zfar == rhs.zfar;
  }
  bool operator!=(const Viewport& rhs) const { return !(*this == rhs); }
};

extern GraphicsConfig g_graphicsConfig;
extern TextureWithSampler g_frameBuffer;
extern TextureWithSampler g_frameBufferResolved;
extern TextureWithSampler g_depthBuffer;
extern TextureWithSampler g_normalBuffer;
extern TextureWithSampler g_idBuffer;
extern TextureWithSampler g_motionBuffer;
// what the Vulkan device has (lib/vk/device.cpp asks for each: the backend runs only where they are)
inline constexpr bool g_hasCoreFeatures = true;
inline constexpr bool g_bcTexturesSupported = true;
inline constexpr bool g_astcTexturesSupported = false;
inline constexpr bool g_textureComponentSwizzleSupported = true;
inline constexpr bool g_dualSourceBlendingSupported = true;
extern uint64_t g_deviceLocalBytes;  // the GPU's own memory (0: not known)

bool initialize();
void shutdown();
// the host's own window (aurora_present's), the Vulkan surface's when there is one
void set_host_window(void* window) noexcept;
void* host_window() noexcept;
bool vsync_enabled() noexcept;
bool refresh_surface(bool recreate = true);
void resize_swapchain(uint32_t width, uint32_t height, uint32_t nativeWidth, uint32_t nativeHeight, bool force = false);
// MSAA while running (aurora_present_settings, Aurora's thread): `samples` taken at the next surface refresh, between two frames
void request_msaa(uint32_t samples) noexcept;
void request_vsync(bool on) noexcept;
uint64_t targets_made() noexcept;  // (a frame held for pictures between is drawn again only on the targets it was made on)
bool scene_gbuffer_at(uint32_t samples) noexcept;
bool scene_motion_at(uint32_t samples) noexcept;
bool scene_motion_at(uint32_t samples, bool asked) noexcept;
bool motion_wanted() noexcept;   // AURORA_MBLUR=1 at the start
bool motion_shaders() noexcept;  // the shaders and uniforms carry each draw's motion
void request_motion(bool on) noexcept;
bool motion_asked() noexcept;
// (gpu-1 piece 4) the scene's depth: Depth32Float, Motion Blur on or off (its motion has a pass of its own: no motion target in the
// scene's layout, so no alpha marks' stencil beside the depth: one colour target takes dual-source blending)
gpu::TextureFormat scene_depth_format() noexcept;
bool scene_normals_at(uint32_t samples) noexcept;
bool raw_picture() noexcept;       // AURORA_LOOK_RAW=1
bool raw_picture_asked() noexcept;
bool float_picture() noexcept;     // AURORA_LOOK_RAW=1 or 2, or HDR on: the scene in float
gpu::TextureFormat scene_format() noexcept;
gpu::TextureFormat wanted_scene_format() noexcept;
gpu::TextureFormat rays_scene_format() noexcept;
gpu::TextureFormat plain_scene_format() noexcept;
void request_scene_format() noexcept;
void request_hdr(bool on) noexcept;
bool hdr_pending() noexcept;
gpu::TextureFormat scene_format_with_hdr(bool on) noexcept;
gpu::TextureFormat present_format() noexcept;
bool enable_normal_buffer();
const TextureWithSampler& present_source() noexcept;
void set_present_override(const gpu::Texture& texture, const gpu::TextureView& view, gpu::Extent3D size, gpu::TextureFormat format) noexcept;
TextureWithSampler present_override() noexcept;
void restore_present_override(const TextureWithSampler& saved) noexcept;
Viewport calculate_present_viewport(uint32_t surface_width, uint32_t surface_height, uint32_t content_width,
                                    uint32_t content_height) noexcept;

// Set by an embedding program whose process ends right after the core's stop (Piconet's runner, at a game's stop)
extern std::atomic_bool g_processEnding;

} // namespace aurora::screen
