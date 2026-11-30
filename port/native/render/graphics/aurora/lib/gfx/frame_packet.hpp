#pragma once

#include "pipeline_cache.hpp"
#include "types.hpp"
#include "texture.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace aurora::gfx::detail {

struct StagingHighWater {
  uint32_t verts = 0;
  uint32_t uniforms = 0;
  uint32_t indices = 0;
  uint32_t storage = 0;
};

struct CustomDrawCommand {
  DrawTypeId type = 0;
  uint32_t payloadSize = 0;
  alignas(std::max_align_t) std::array<std::byte, InlineDrawPayloadSize> payload{};
};

// (render1-vk17) what a GX draw command is: the Vulkan backend draws the EFB clears itself (vk.cpp draw_clear)
enum class DrawEncoder : uint8_t { None, Gx, Clear };

struct DrawCommand {
  DrawEncoder encoder = DrawEncoder::None;
  alignas(std::max_align_t) std::array<std::byte, InlineDrawPayloadSize> payload{};
};

enum class CommandType {
  SetViewport,
  SetScissor,
  Draw,
  CustomDraw,
  DebugMarker,
};

struct Command {
  CommandType type;
#ifdef AURORA_GFX_DEBUG_GROUPS
  std::vector<std::string> debugGroupStack;
#endif
  union Data {
    Viewport setViewport;
    ClipRect setScissor;
    DrawCommand draw;
    CustomDrawCommand customDraw;
    size_t debugMarkerIndex;
  } data;
};

// Command lists' memory, recycled (P6 copies' stub, asked of the core in REQUESTS.md 2026-11-21). Every pass holds a command
// list (160 bytes a command). A pass begun after a copy reserves 2048 commands (327 KB), the frame's first pass grows step by
// step, and the lists are freed on the render worker's thread when the held frame is replaced: so each stream frame asked the
// heap for 16 fresh 327 KB blocks in the menu (one a copy) and paid for it in page faults: 2.8-5.2 ms of stream decode a frame
// (measured: `[ab-kinds] copy_tex`), plus 1.1-1.8 ms where the world's list grew in the first pass (fzr's copy targets).
// Here a freed block of 16 KB or more is kept (by its exact size: a vector's reserves and growth steps repeat frame after
// frame) and handed out again, warm, newest first; at most 64 MB kept, the oldest let go first. Smaller blocks are the heap's.
// Pictures and command order are not touched.
namespace command_memory {
inline constexpr size_t MinBytes = 16 * 1024;
inline constexpr size_t CapBytes = 64ull * 1024 * 1024;
struct Pool {
  std::mutex mutex;
  std::vector<std::pair<size_t, void*>> kept;  // (size, block), the newest last
  size_t bytes = 0;
  bool on = true;
  std::atomic<uint64_t> taken{0}, fresh{0};  // (blocks of MinBytes or more: handed out from the kept ones, asked of the heap)
};
inline Pool& pool() noexcept {
  // (never destroyed: lists freed by static destructors at exit still find it)
  static Pool* const p = [] {
    return new Pool;
  }();
  return *p;
}
inline void* take(size_t bytes) {
  if (bytes >= MinBytes) {
    auto& p = pool();
    if (p.on) {
      std::lock_guard lock{p.mutex};
      for (size_t i = p.kept.size(); i-- != 0;) {
        if (p.kept[i].first == bytes) {
          void* block = p.kept[i].second;
          p.kept.erase(p.kept.begin() + static_cast<std::ptrdiff_t>(i));
          p.bytes -= bytes;
          p.taken.fetch_add(1, std::memory_order_relaxed);
          return block;
        }
      }
    }
    p.fresh.fetch_add(1, std::memory_order_relaxed);
  }
  return ::operator new(bytes);
}
inline void give(void* block, size_t bytes) noexcept {
  if (bytes >= MinBytes && bytes <= CapBytes) {
    auto& p = pool();
    if (p.on) {
      void* drop[8];
      size_t drops = 0;
      {
        std::lock_guard lock{p.mutex};
        p.kept.emplace_back(bytes, block);
        p.bytes += bytes;
        // (over the cap: the oldest go, a few a call; freed outside the lock)
        while (p.bytes > CapBytes && drops < 8 && p.kept.size() > 1) {
          drop[drops++] = p.kept.front().second;
          p.bytes -= p.kept.front().first;
          p.kept.erase(p.kept.begin());
        }
      }
      for (size_t i = 0; i < drops; ++i)
        ::operator delete(drop[i]);
      return;
    }
  }
  ::operator delete(block);
}
template <class T>
struct Allocator {
  using value_type = T;
  Allocator() noexcept = default;
  template <class U>
  Allocator(const Allocator<U>&) noexcept {}
  T* allocate(size_t n) {
    static_assert(alignof(T) <= __STDCPP_DEFAULT_NEW_ALIGNMENT__);
    return static_cast<T*>(take(n * sizeof(T)));
  }
  void deallocate(T* p, size_t n) noexcept { give(p, n * sizeof(T)); }
  template <class U>
  bool operator==(const Allocator<U>&) const noexcept { return true; }
};
}  // namespace command_memory

using CommandList = std::vector<Command, command_memory::Allocator<Command>>;

struct RenderPass {
  struct ColorAttachment {
    ColorAttachmentSemantic semantic = ColorAttachmentSemantic::Auxiliary;
    gpu::TextureFormat format = gpu::TextureFormat::Undefined;
    gpu::Extent3D size;
    gpu::TextureView view;
    gpu::TextureView resolveView;
    Vec4<float> clearValue{0.f, 0.f, 0.f, 0.f};
    gpu::LoadOp loadOp = gpu::LoadOp::Undefined;
    gpu::StoreOp storeOp = gpu::StoreOp::Store;
    bool clear = true;
  };

  std::string label;
  std::array<ColorAttachment, MaxColorAttachments> colorAttachments;
  uint32_t colorAttachmentCount = 0;
  gpu::TextureView depthStencilView;
  gpu::TextureFormat depthStencilFormat = gpu::TextureFormat::Undefined;
  gpu::Texture copySourceTexture;
  gpu::TextureView copySourceView;
  gpu::TextureView copySourceDepthView;
  gpu::Texture copySourceNormalTexture;
  uint32_t msaaSamples = 1;

  TextureHandle resolveTarget;
  GXTexFmt resolveFormat = GX_TF_RGBA8;
  GXPixelFmt resolveSourceFormat = GX_PF_RGBA6_Z24;
  ClipRect resolveRect;
  Range resolveUniformRange;
  float clearDepthValue = 1.f;
  gpu::LoadOp depthLoadOp = gpu::LoadOp::Undefined;
  gpu::StoreOp depthStoreOp = gpu::StoreOp::Store;
  gpu::LoadOp stencilLoadOp = gpu::LoadOp::Undefined;
  gpu::StoreOp stencilStoreOp = gpu::StoreOp::Undefined;
  uint32_t stencilClearValue = 0;
  CommandList commands;
  bool clearDepth = true;
  bool hasDepth = true;
  bool hasStencil = false;
  bool hasDraws = false;
  bool discardable = false;
  bool sealed = false;
  // (render1-b8, the output chain) this pass ends in the display copy and the copy is an identity: the whole EFB, 1:1, the copy
  // filter's rows summed to 64 in the middle, gamma 1, the copy's format the same kind as the EFB's (float into float, 8-bit into
  // 8-bit): its texture would be the EFB's own pixels. (render1-vk79, D1) Read: such a copy is not made (copy_pass_vk.cpp), the EFB
  // (its resolve) is the frame's picture (vk.cpp g_direct); recording.cpp finish() turns it off for a frame drawn after its copy
  bool displayIdentity = false;
  // (render1 step 6, THE ONE COPY SYSTEM: a picture's target) rectangles of this pass's own colour copied 1:1, as they are
  // at its end (after its resolve), each into its texture (the same format: a plain copy, no conversion): the portraits' atlas,
  // ONE pass whose cells are the HUD's textures (lib/fzr/part_copies.cpp)
  struct CellCopy {
    TextureHandle dst;
    ClipRect rect;
    Range uniformRange;   // (a texture smaller than the rectangle: the blit's UVs, tex_copy_conv::Uniforms)
    bool scaled = false;  // the texture is smaller: a bilinear blit (2:1 = the box filter of 2x2 texels), else a plain copy
  };
  std::vector<CellCopy> cellCopies;

  RenderTargetLayout target_layout() const noexcept;
  RenderTargetLayout target_layout_unhashed() const noexcept;  // the same with no key (recording.cpp's memo compares these)
  bool has_consumer() const { return resolveTarget || !cellCopies.empty(); }
  bool has_content() const {
    if (hasDraws || clearDepth) {
      return true;
    }
    for (uint32_t i = 0; i < colorAttachmentCount; ++i) {
      if (colorAttachments[i].clear) {
        return true;
      }
    }
    return false;
  }
};

inline void finalize_render_target_layout(RenderTargetLayout& layout) noexcept {
  Hasher hasher{};
  hasher.update(layout.colorAttachmentCount);
  for (uint32_t i = 0; i < layout.colorAttachmentCount; ++i) {
    hasher.update(layout.colorAttachments[i].semantic);
    hasher.update(layout.colorAttachments[i].format);
  }
  hasher.update(static_cast<uint32_t>(layout.depthStencilFormat));
  hasher.update(layout.sampleCount);
  layout.key = hasher.digest();
}

inline RenderTargetLayout RenderPass::target_layout() const noexcept {
  RenderTargetLayout layout = target_layout_unhashed();
  finalize_render_target_layout(layout);
  return layout;
}

inline RenderTargetLayout RenderPass::target_layout_unhashed() const noexcept {
  RenderTargetLayout layout{
      .colorAttachmentCount = colorAttachmentCount,
      .depthStencilFormat = hasDepth || hasStencil ? depthStencilFormat : gpu::TextureFormat::Undefined,
      .sampleCount = msaaSamples,
  };
  for (uint32_t i = 0; i < colorAttachmentCount; ++i) {
    layout.colorAttachments[i] = {
        .semantic = colorAttachments[i].semantic,
        .format = colorAttachments[i].format,
        .width = colorAttachments[i].size.width,
        .height = colorAttachments[i].size.height,
    };
  }
  return layout;
}

struct TextureCopy {
  gpu::TexelCopyTextureInfo src;
  gpu::TexelCopyTextureInfo dst;
  gpu::Extent3D size;
};

struct EncoderTask {
  EncoderTaskId type = InvalidEncoderTask;
  std::array<uint8_t, InlineDrawPayloadSize> payload{};
  uint32_t payloadSize = 0;
};

enum class FrameOpType : uint8_t {
  RenderPass,
  TextureCopy,
  EncoderTask,
};

struct FrameOp {
  FrameOpType type = FrameOpType::RenderPass;
  uint32_t index = 0;
  RenderPass* renderPass = nullptr;
  TextureCopy* textureCopy = nullptr;
  EncoderTask* encoderTask = nullptr;
  StagingHighWater highWater;
};

using RenderPassList = std::deque<RenderPass>;

struct FramePacket {
  RenderPassList renderPasses;
  std::deque<TextureCopy> textureCopies;
  std::deque<EncoderTask> encoderTasks;
  std::deque<FrameOp> ops;
#ifdef AURORA_GFX_DEBUG_GROUPS
  std::vector<std::string> debugMarkers;
#endif
  ByteBuffer verts;
  ByteBuffer uniforms;
  ByteBuffer indices;
  ByteBuffer storage;
  // (render1-vk17) the frame's own host memory the buffers above are placed in (frame.cpp take_host): given back when the packet goes
  std::shared_ptr<uint8_t> host;
  std::vector<AfterSubmitCallback> afterSubmitCallbacks;
  uint64_t frameId = 0;
  uint32_t frameIndex = 0;
  StagingHighWater copied;
  AuroraStats stats{};
};

} // namespace aurora::gfx::detail
