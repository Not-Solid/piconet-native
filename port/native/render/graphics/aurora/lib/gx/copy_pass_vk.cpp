// THE PASS END ON VULKAN (copy_vk.hpp pass_end; encoding.cpp's decision after a pass, render1-vk6): what a pass's picture is
// copied into, on copy_vk's copies.
#include "copy_vk.hpp"

#include "gx.hpp"
#include "../gfx/frame_packet.hpp"
#include "../vk/textures.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace aurora::gx::copy_vk {
using gfx::ClipRect;
using vkpost::Device;
namespace {
// the last display copy: its texture (asked again at each display_copy: a texture let go is no picture) and its frame
const void* g_display = nullptr;
uint64_t g_displayFrame = 0;
PassCounts g_counts;

vkpost::Use use_of(const vk::tex::TargetImage& t) {
  vkpost::Use u;
  u.image = t.image, u.view = t.drawView, u.layout = t.layout, u.format = t.format, u.width = t.w, u.height = t.h;
  return u;
}
bool uniforms_at(const gfx::Range& r, const uint8_t* bytes, size_t size, size_t want) {
  return bytes != nullptr && r.size >= want && r.offset + want <= size;
}
bool inside(const ClipRect& r, uint32_t w, uint32_t h) {
  return r.x >= 0 && r.y >= 0 && r.width > 0 && r.height > 0 && r.x + r.width <= static_cast<int32_t>(w) &&
         r.y + r.height <= static_cast<int32_t>(h);
}
}  // namespace

bool rect_copy(const gfx::detail::RenderPass& p, uint32_t samples) noexcept {
  static const bool wanted = [] {
    const char* v = std::getenv("AURORA_COPY_RECT");
    return v != nullptr && v[0] == '1';
  }();
  if (!wanted || !p.resolveTarget || samples <= 1 || p.colorAttachmentCount == 0 || needs_conversion(p.resolveFormat) || is_depth_format(p.resolveFormat))
    return false;
  const auto& src = p.colorAttachments[0].size;
  const auto& r = p.resolveRect;
  const bool whole = r.x <= 0 && r.y <= 0 && r.x + r.width >= static_cast<int32_t>(src.width) && r.y + r.height >= static_cast<int32_t>(src.height);
  const bool oneToOne = p.resolveTarget->size.width == static_cast<uint32_t>(r.width) && p.resolveTarget->size.height == static_cast<uint32_t>(r.height);
  const bool blit = !efb_has_alpha(p.resolveSourceFormat) || p.resolveTarget->format != p.colorAttachments[0].format;
  return !whole && inside(r, src.width, src.height) && oneToOne && blit;
}

bool reads_colour(const gfx::detail::RenderPass& p) noexcept {
  return (p.resolveTarget && !is_depth_format(p.resolveFormat)) || !p.cellCopies.empty();
}

// (amd-0731) the display copies since the start, and of them the identities (the EFB shown, no copy made): the probe's
void display_copies(uint64_t& made, uint64_t& identities) noexcept {
  made = g_counts.display, identities = g_counts.direct;
}

namespace {
void say(uint64_t frameId) {
  const PassCounts& c = g_counts;
  if (c.passes <= 3 || c.passes % 2000 == 0)  // (the pass end's proof in the log: the first passes, then now and then)
    std::fprintf(stderr, "aurora: vk pass end: %llu passes (frame %llu): converted %llu, blits %llu, rectangle blits %llu, plain %llu, cells %llu, "
                 "display copies %llu (of them identities, not made: the EFB shown %llu); left out %llu, no target on the backend %llu; (render1-vk99) "
                 "written %.1f MB, of them into float targets %.1f MB\n", (unsigned long long)c.passes,
                 (unsigned long long)frameId, (unsigned long long)c.converted, (unsigned long long)c.blits, (unsigned long long)c.rectBlits,
                 (unsigned long long)c.plain, (unsigned long long)c.cells, (unsigned long long)c.display, (unsigned long long)c.direct, (unsigned long long)c.leftOut,
                 (unsigned long long)c.noTarget, c.bytes / 1048576.0, c.floatBytes / 1048576.0);
}
}  // namespace

// (render1-vk24) THE PASS END's COPIES AS ONE BATCH: every copy of the pass (its GX copy, its cells) is decided first; then ONE
// barrier moves the sources to be read (READ_ONLY for draws, TRANSFER_SRC for plain copies, GENERAL when one source feeds both)
// and every target to be written, the copies are recorded with no barrier of their own, and ONE barrier gives the targets to the
// shaders and the sources back. Before: four barriers a copy, each a GPU wait and a cache flush (~12-14 us each on the 4090:
// 0.29 ms for the race's six portrait cells, ~0.06 ms for each small GX copy). A target met twice starts a second round.
namespace {
struct Job {
  bool plain = false;  // (an image copy of `rect`; else a draw: op)
  Op op = Op::Blit;
  Request q;
  ClipRect rect{};
  const void* name = nullptr;  // (the target's texture: told written)
  bool xfb = false, cell = false;
};
VkImageLayout read_layout(bool draws, bool plains) {
  return draws && plains ? VK_IMAGE_LAYOUT_GENERAL : plains ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
}
// one round: jobs [from, to) (no target twice), recorded between the two barriers
void round(const Device& d, VkCommandBuffer cb, std::vector<Job>& jobs, size_t from, size_t to, bool& ok, uint64_t frameId) {
  // the sources (at most the colour, the MSAA colour and the depth): each read in one layout for the round
  struct Src {
    VkImage img;
    VkImageAspectFlags aspect;
    VkImageLayout own, read;
    bool draws, plains;
  };
  Src srcs[4]{};
  uint32_t ns = 0;
  for (size_t i = from; i < to; ++i) {
    const vkpost::Use& u = jobs[i].q.src;
    uint32_t k = 0;
    while (k < ns && srcs[k].img != u.image)
      ++k;
    if (k == ns) {
      if (ns == 4)
        continue;
      srcs[ns++] = {u.image, u.aspect, u.layout, u.layout, false, false};
    }
    (jobs[i].plain ? srcs[k].plains : srcs[k].draws) = true;
  }
  vk::Move in[16 + 4], out[16 + 4];
  uint32_t ni = 0, no = 0;
  for (uint32_t k = 0; k < ns; ++k) {
    Src& x = srcs[k];
    x.read = x.own == VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL && !x.plains ? x.own : read_layout(x.draws, x.plains);
    in[ni++] = {x.img, x.aspect, x.own, x.read};
  }
  for (size_t i = from; i < to; ++i) {
    Job& j = jobs[i];
    for (uint32_t k = 0; k < ns; ++k)
      if (srcs[k].img == j.q.src.image)
        j.q.src.layout = srcs[k].read;
    const VkImageLayout w = j.plain ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    if (ni < 20)
      in[ni++] = {j.q.dst.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, w};
    if (no < 20)
      out[no++] = {j.q.dst.image, VK_IMAGE_ASPECT_COLOR_BIT, w, j.q.dstAfter};
  }
  vk::barriers(cb, in, ni);
  for (size_t i = from; i < to; ++i) {
    Job& j = jobs[i];
    bool done = true;
    if (j.plain) {
      VkImageCopy c{};
      c.srcSubresource = c.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
      c.srcOffset = {j.rect.x, j.rect.y, 0};
      c.extent = {static_cast<uint32_t>(j.rect.width), static_cast<uint32_t>(j.rect.height), 1};
      vk::vkCmdCopyImage(cb, j.q.src.image, j.q.src.layout, j.q.dst.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    } else {
      done = draw_moved(d, cb, j.q, j.op);
    }
    if (done) {
      vk::tex::written(j.name, j.q.dstAfter);
      const bool wide = j.q.dst.format == VK_FORMAT_R16G16B16A16_SFLOAT;
      const uint64_t b = (j.plain ? uint64_t(j.rect.width) * uint64_t(j.rect.height) : uint64_t(j.q.dst.width) * j.q.dst.height) * (wide ? 8u : 4u);
      g_counts.bytes += b, g_counts.floatBytes += wide ? b : 0u;
      if (j.cell)
        ++g_counts.cells, g_counts.cellsScaled += !j.plain;
      if (j.xfb)
        g_display = j.name, g_displayFrame = frameId, ++g_counts.display;
    } else {
      ++g_counts.leftOut, ok = false;
    }
  }
  for (uint32_t k = 0; k < ns; ++k)
    if (no < 20)
      out[no++] = {srcs[k].img, srcs[k].aspect, srcs[k].read, srcs[k].own};
  vk::barriers(cb, out, no);
}
}  // namespace

bool pass_end(const Device& d, VkCommandBuffer cb, const gfx::detail::RenderPass& p, const uint8_t* uniforms, size_t uniformsSize,
              const PassImages& io, uint64_t frameId) noexcept {
  ++g_counts.passes;
  struct Say {
    uint64_t f;
    ~Say() { say(f); }
  } sayAtEnd{frameId};
  bool ok = true;
  thread_local std::vector<Job> jobs;  // (the render worker's; kept for its room)
  jobs.clear();
  if (p.resolveTarget && p.resolveFormat == XfbCopyFormat && p.displayIdentity) {
    // (render1-vk79, D1) an identity display copy is not made: the picture is the EFB's own single-sampled colour, which nothing
    // draws into until the next frame's first pass (recording.cpp finish: its trailing pass left out); vk.cpp's direct picture
    g_display = nullptr, ++g_counts.display, ++g_counts.direct;
  } else if (p.resolveTarget) {
    const void* name = p.resolveTarget->texture.Get();
    vk::tex::TargetImage t;
    const bool isDepth = is_depth_format(p.resolveFormat);
    const bool xfb = p.resolveFormat == XfbCopyFormat;
    const vkpost::Use& src = isDepth ? io.depth : io.color.image != VK_NULL_HANDLE ? io.color : io.colorMS;
    if (!vk::tex::target_of(name, t)) {
      ++g_counts.noTarget, ok = false;
    } else if (src.image == VK_NULL_HANDLE || !uniforms_at(p.resolveUniformRange, uniforms, uniformsSize, xfb ? 48 : 32)) {
      ++g_counts.leftOut, ok = false;
    } else {
      const ClipRect& r = p.resolveRect;
      const bool scaled = t.w != static_cast<uint32_t>(r.width) || t.h != static_cast<uint32_t>(r.height);
      Job j;
      j.q.fmt = p.resolveFormat, j.q.srcFmt = p.resolveSourceFormat, j.q.src = src, j.q.dst = use_of(t);
      j.q.dstAfter = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
      j.q.uniforms = uniforms + p.resolveUniformRange.offset, j.q.linear = scaled;
      j.name = name, j.xfb = xfb, j.rect = r;
      const bool opaque = !isDepth && !efb_has_alpha(p.resolveSourceFormat);
      bool take = true;
      if (needs_conversion(p.resolveFormat)) {
        j.op = Op::Convert, ++g_counts.converted;
      } else if (io.color.image == VK_NULL_HANDLE) {  // (rect_copy: the pass did not resolve)
        j.op = Op::BlitMS, ++g_counts.rectBlits;
      } else if (scaled || opaque || t.format != io.color.format) {
        j.op = Op::Blit, ++g_counts.blits;
      } else if (inside(r, io.color.width, io.color.height)) {
        j.plain = true, j.q.src = io.color, ++g_counts.plain;  // (the resolved colour, as the plain copy always read)
      } else {
        take = false, ++g_counts.leftOut, ok = false;
      }
      if (take)
        jobs.push_back(j);
    }
  }
  // (render1 step 6) a picture target's cells, each into its texture: plain copies of the resolved colour, or a smaller texture's blit
  for (const auto& c : p.cellCopies) {
    vk::tex::TargetImage t;
    if (!c.dst || io.color.image == VK_NULL_HANDLE || !inside(c.rect, io.color.width, io.color.height))
      continue;
    if (!vk::tex::target_of(c.dst->texture.Get(), t)) {
      ++g_counts.noTarget, ok = false;
      continue;
    }
    if (t.w > static_cast<uint32_t>(c.rect.width) || t.h > static_cast<uint32_t>(c.rect.height))
      continue;
    Job j;
    j.cell = true, j.name = c.dst->texture.Get(), j.rect = c.rect;
    j.q.fmt = GX_TF_RGBA8, j.q.srcFmt = GX_PF_RGBA6_Z24, j.q.src = io.color, j.q.dst = use_of(t);
    j.q.dstAfter = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    if (c.scaled) {
      j.op = Op::Blit, j.q.linear = true;
      j.q.uniforms = uniforms_at(c.uniformRange, uniforms, uniformsSize, 32) ? uniforms + c.uniformRange.offset : nullptr;
      if (j.q.uniforms == nullptr) {  // (as the blit refused it before)
        ++g_counts.leftOut, ok = false;
        continue;
      }
    } else {
      j.plain = true;
    }
    jobs.push_back(j);
  }
  // the rounds: as many jobs as meet no target twice (and at most 16 targets) in one
  for (size_t from = 0; from < jobs.size();) {
    size_t to = from;
    while (to < jobs.size() && to - from < 16) {
      bool twice = false;
      for (size_t k = from; k < to; ++k)
        twice |= jobs[k].q.dst.image == jobs[to].q.dst.image;
      if (twice)
        break;
      ++to;
    }
    round(d, cb, jobs, from, to, ok, frameId);
    from = to;
  }
  return ok;
}

bool display_copy(vk::FramePicture& out) noexcept {
  vk::tex::TargetImage t;
  if (g_display == nullptr || !vk::tex::target_of(g_display, t)) {
    g_display = nullptr;
    return false;
  }
  out = vk::FramePicture{vk::Img{t.image, VK_NULL_HANDLE, t.drawView}, {t.w, t.h}, t.format, t.layout, g_displayFrame};
  return true;
}
PassCounts pass_counts() noexcept { return g_counts; }
}  // namespace aurora::gx::copy_vk
