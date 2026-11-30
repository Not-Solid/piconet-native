// vk_post (render1-vk4): the post / scene passes on Vulkan, run headless on a test picture. A TEST PROGRAM ONLY: no game, no
// window. render1-vk2's headless device (lib/vk/device.hpp), a made-up scene (a colour picture, its motion and its depth), each pass recorded into one command buffer, and the
// pictures before and after written as PNG files.
//
// Usage: vk_post --out DIR [--gpu N] [--pass mblur|hook|sload|gbuf|filter|copy] [--show 1] [--mode N]
#include "gx/copy_vk.hpp"
#include "gx/gbuffer_vk.hpp"
#include "gx/mblur_vk.hpp"
#include "gx/overlay_vk.hpp"
#include "gx/sload_vk.hpp"
#include "gx/post_vk.hpp"
#include "vk/device.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {
using namespace aurora;


#define VKCHECK(x)                                                                                    \
  do {                                                                                                \
    const VkResult r_ = (x);                                                                          \
    if (r_ != VK_SUCCESS) {                                                                           \
      std::fprintf(stderr, "vk_post: %s failed: %d (line %d)\n", #x, static_cast<int>(r_), __LINE__); \
      std::exit(3);                                                                                   \
    }                                                                                                 \
  } while (0)

// ---- PNG (stored deflate: no library)
uint32_t crc_table[256];
void crc_init() {
  for (uint32_t n = 0; n < 256; ++n) {
    uint32_t c = n;
    for (int k = 0; k < 8; ++k)
      c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    crc_table[n] = c;
  }
}
uint32_t crc(const uint8_t* p, size_t n, uint32_t c = 0xFFFFFFFFu) {
  for (size_t i = 0; i < n; ++i)
    c = crc_table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
  return c;
}
void be32(std::vector<uint8_t>& v, uint32_t x) {
  for (int s = 24; s >= 0; s -= 8)
    v.push_back(static_cast<uint8_t>(x >> s));
}
void chunk(FILE* f, const char* type, const std::vector<uint8_t>& data) {
  std::vector<uint8_t> c;
  be32(c, static_cast<uint32_t>(data.size()));
  c.insert(c.end(), type, type + 4);
  c.insert(c.end(), data.begin(), data.end());
  be32(c, crc(c.data() + 4, c.size() - 4) ^ 0xFFFFFFFFu);
  std::fwrite(c.data(), 1, c.size(), f);
}
// `bgra`: 4 bytes a pixel, B G R A (the target's order); written as RGB
bool write_png(const std::string& path, const uint8_t* bgra, uint32_t w, uint32_t h) {
  FILE* f = std::fopen(path.c_str(), "wb");
  if (f == nullptr)
    return false;
  static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  std::fwrite(sig, 1, 8, f);
  std::vector<uint8_t> hdr;
  be32(hdr, w), be32(hdr, h);
  hdr.insert(hdr.end(), {8, 2, 0, 0, 0});
  chunk(f, "IHDR", hdr);
  std::vector<uint8_t> raw;
  raw.reserve(static_cast<size_t>(h) * (1 + w * 3));
  for (uint32_t y = 0; y < h; ++y) {
    raw.push_back(0);
    for (uint32_t x = 0; x < w; ++x) {
      const uint8_t* p = bgra + (static_cast<size_t>(y) * w + x) * 4;
      raw.push_back(p[2]), raw.push_back(p[1]), raw.push_back(p[0]);
    }
  }
  std::vector<uint8_t> z = {0x78, 0x01};
  uint32_t a = 1, b = 0;
  for (uint8_t c : raw)
    a = (a + c) % 65521, b = (b + a) % 65521;
  for (size_t at = 0; at < raw.size(); at += 65535) {
    const size_t n = std::min<size_t>(65535, raw.size() - at);
    z.push_back(at + n == raw.size() ? 1 : 0);
    z.push_back(static_cast<uint8_t>(n)), z.push_back(static_cast<uint8_t>(n >> 8));
    z.push_back(static_cast<uint8_t>(~n)), z.push_back(static_cast<uint8_t>(~n >> 8));
    z.insert(z.end(), raw.begin() + static_cast<ptrdiff_t>(at), raw.begin() + static_cast<ptrdiff_t>(at + n));
  }
  be32(z, (b << 16) | a);
  chunk(f, "IDAT", z);
  chunk(f, "IEND", {});
  return std::fclose(f) == 0;
}

uint16_t half_of(float v) {
  uint32_t x;
  std::memcpy(&x, &v, 4);
  const uint32_t sign = (x >> 16) & 0x8000u;
  const int e = static_cast<int>((x >> 23) & 0xFF) - 127 + 15;
  uint32_t m = x & 0x7FFFFFu;
  if (((x >> 23) & 0xFF) == 0xFF)
    return static_cast<uint16_t>(sign | 0x7C00u | (m ? 0x200u : 0));
  if (e >= 31)
    return static_cast<uint16_t>(sign | 0x7C00u);
  if (e <= 0) {
    if (e < -10)
      return static_cast<uint16_t>(sign);
    m |= 0x800000u;
    return static_cast<uint16_t>(sign | (m >> (14 - e)));
  }
  return static_cast<uint16_t>(sign | (static_cast<uint32_t>(e) << 10) | (m >> 13));
}

// ---- the made-up scene: a road of coloured squares turning round the middle, a still machine (a disc nearer the eye) in it
constexpr uint32_t W = 2560, H = 1440;
void scene(uint8_t* bgra, uint16_t* motion, float* depth) {
  const float cx = W * 0.5f, cy = H * 0.55f;
  for (uint32_t y = 0; y < H; ++y)
    for (uint32_t x = 0; x < W; ++x) {
      const size_t i = static_cast<size_t>(y) * W + x;
      const float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
      const bool disc = dx * dx + dy * dy < 180.f * 180.f;
      float r, g, b;
      if (disc) {
        const bool stripe = (static_cast<int>((dx + dy + 1000.f) / 24.f) & 1) != 0;
        r = stripe ? 0.95f : 0.15f, g = stripe ? 0.9f : 0.1f, b = stripe ? 0.2f : 0.1f;
      } else {
        const int cell = (static_cast<int>(x / 80) + static_cast<int>(y / 80)) & 1;
        const float hue = static_cast<float>(x) / W * 6.f;
        r = 0.5f + 0.5f * std::cos(hue), g = 0.5f + 0.5f * std::cos(hue - 2.1f), b = 0.5f + 0.5f * std::cos(hue + 2.1f);
        if (cell)
          r *= 0.25f, g *= 0.25f, b *= 0.25f;
        if (x % 320 < 6)
          r = g = b = 1.f;
      }
      bgra[i * 4 + 0] = static_cast<uint8_t>(std::clamp(b, 0.f, 1.f) * 255.f + 0.5f);
      bgra[i * 4 + 1] = static_cast<uint8_t>(std::clamp(g, 0.f, 1.f) * 255.f + 0.5f);
      bgra[i * 4 + 2] = static_cast<uint8_t>(std::clamp(r, 0.f, 1.f) * 255.f + 0.5f);
      bgra[i * 4 + 3] = 255;
      // motion: the world turning round the middle (render pixels, where it was less where it is), the machine still
      const float k = 0.03f;
      motion[i * 2 + 0] = half_of(disc ? 0.f : dy * k);
      motion[i * 2 + 1] = half_of(disc ? 0.f : -dx * k);
      // (reversed: nearer is larger; the top band nothing drawn: the sky)
      depth[i] = disc ? 0.6f : y < H / 8 ? 0.f : 0.02f + 0.08f * (y / static_cast<float>(H));
    }
}
} // namespace

int main(int argc, char** argv) {
  std::string out, pass = "mblur";
  int gpu = -1;
  bool show = false;
  uint32_t mode = 3;
  for (int i = 1; i + 1 < argc; i += 2) {
    const std::string a = argv[i];
    if (a == "--out")
      out = argv[i + 1];
    else if (a == "--gpu")
      gpu = std::atoi(argv[i + 1]);
    else if (a == "--pass")
      pass = argv[i + 1];
    else if (a == "--show")
      show = argv[i + 1][0] == '1';
    else if (a == "--mode")
      mode = static_cast<uint32_t>(std::atoi(argv[i + 1]));
  }
  if (out.empty()) {
    std::fprintf(stderr, "vk_post: --out DIR is needed\n");
    return 2;
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // (every line out before anything goes wrong)
  crc_init();
  if (!vk::open_loader()) {
    std::fprintf(stderr, "vk_post: no Vulkan loader\n");
    return 3;
  }
  const vk::Dev dv = vk::make_device(gpu);  // (headless; exits 4 without GPL / dynamic rendering)
  std::printf("vk_post: GPU %s (api %u.%u.%u)\n", dv.props.deviceName, VK_API_VERSION_MAJOR(dv.props.apiVersion),
              VK_API_VERSION_MINOR(dv.props.apiVersion), VK_API_VERSION_PATCH(dv.props.apiVersion));
  const auto now = [] { return std::chrono::steady_clock::now(); };
  const auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };

  // the scene's images, as a frame has them
  constexpr VkFormat Colour = VK_FORMAT_B8G8R8A8_UNORM, Motion = VK_FORMAT_R16G16_SFLOAT, Depth = VK_FORMAT_D32_SFLOAT;
  constexpr auto Attach = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
  vk::Img target = vk::image(dv, Colour, W, H, Attach | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
  vk::Img motion = vk::image(dv, Motion, W, H, Attach | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
  vk::Img depth = vk::image(dv, Depth, W, H, Attach | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
  const size_t px = static_cast<size_t>(W) * H;
  vk::Buf up = vk::host_buffer(dv, px * 12), before = vk::host_buffer(dv, px * 4), after = vk::host_buffer(dv, px * 4);
  auto* bytes = static_cast<uint8_t*>(up.p);
  scene(bytes, reinterpret_cast<uint16_t*>(bytes + px * 4), reinterpret_cast<float*>(bytes + px * 8));

  vk::Commands cmds = vk::make_commands(dv);
  VkQueryPoolCreateInfo qpc{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
  qpc.queryType = VK_QUERY_TYPE_TIMESTAMP, qpc.queryCount = 2;
  VkQueryPool qp;
  VKCHECK(vk::vkCreateQueryPool(dv.dev, &qpc, nullptr, &qp));

  const auto t0 = now();
  VkCommandBuffer cb = vk::begin(dv, cmds);
  const auto copy_in = [&](const vk::Img& img, VkDeviceSize offset, VkImageAspectFlags aspect, VkImageLayout to) {
    vk::barrier(cb, img.i, aspect, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy r{};
    r.bufferOffset = offset, r.imageSubresource = {aspect, 0, 0, 1}, r.imageExtent = {W, H, 1};
    vk::vkCmdCopyBufferToImage(cb, up.b, img.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
    vk::barrier(cb, img.i, aspect, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, to);
  };
  const auto copy_out = [&](const vk::Buf& to) {
    vk::barrier(cb, target.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy r{};
    r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, r.imageExtent = {W, H, 1};
    vk::vkCmdCopyImageToBuffer(cb, target.i, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to.b, 1, &r);
    vk::barrier(cb, target.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
  };
  copy_in(target, 0, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
  copy_in(motion, px * 4, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
  copy_in(depth, px * 8, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
  copy_out(before);
  vk::vkCmdResetQueryPool(cb, qp, 0, 2);
  vk::vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, qp, 0);
  const auto use = [](const vk::Img& i, VkFormat f, VkImageLayout layout, VkImageAspectFlags aspect) {
    vkpost::Use u;
    u.image = i.i, u.view = i.v, u.layout = layout, u.aspect = aspect, u.format = f, u.width = W, u.height = H;
    return u;
  };
  bool recorded = false;
  if (pass == "mblur") {
    gx::mblur_vk::Inputs in;
    in.target = use(target, Colour, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_COLOR_BIT);
    in.motion = use(motion, Motion, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_COLOR_BIT);
    in.depth = use(depth, Depth, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
    gx::mblur_vk::Params p;
    p.tile = gx::mblur_vk::tile_for(H, 448);
    p.most = static_cast<float>(p.tile);
    p.scale = 0.5f;  // (a shutter of half the picture's time)
    p.frame = 1;
    p.rect[2] = static_cast<float>(W), p.rect[3] = static_cast<float>(H);
    p.size[0] = W, p.size[1] = H;
    p.show = show ? 1u : 0u;
    std::printf("vk_post: motion blur: tile %u, scale %.2f, taps %u a side\n", p.tile, p.scale, p.taps);
    recorded = gx::mblur_vk::record(dv, cb, in, p);
  } else if (pass == "hook") {
    // the same blur through the frame's hook (WorldDrawn): the EFB as vk2's frame hands it, the numbers a true frame sets
    vk::EfbView efb;
    efb.color = target, efb.depth = depth, efb.extent = {W, H}, efb.colorFormat = Colour, efb.depthFormat = Depth;
    efb.colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, efb.depthLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    efb.motion = motion, efb.motionFormat = Motion, efb.motionLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, efb.samples = 1;
    efb.post.posted = true, efb.post.cut = false, efb.post.fields = 1.f;
    efb.post.shutter = static_cast<float>(1001.0 / 60000.0);  // (scale 0.5, as --pass mblur)
    recorded = gx::mblur_vk::on_world_drawn(dv, cb, efb, 448);
  } else if (pass == "copy") {
    // an EFB copy (copy_vk) of the scene into a target, then that target blitted back over the whole picture to be seen. --mode:
    // 0 I8 at half size (smooth), 1 IA4, 2 RG8, 3 Z8 (the depth), 4 Z24X8, 5 the XFB copy (a blur filter, gamma 1/1.4),
    // 6 the same into a float target, 7 a rectangle (the middle quarter) as RGB565 at its own size
    struct Uni {
      float offset[2], scale[2];
      uint32_t opaque, pad[3];
    };
    struct Xfb {
      float offset[2], scale[2], coef[4], clamp[4];
    };
    static const GXTexFmt fmts[] = {GX_TF_I8, GX_TF_IA4, GX_CTF_RG8, GX_TF_Z8, GX_TF_Z24X8, gx::copy_vk::XfbCopyFormat,
                                    gx::copy_vk::XfbCopyFormat, GX_TF_RGB565};
    const uint32_t m = std::min<uint32_t>(mode, 7);
    const bool half = m == 0, quarter = m == 7;
    const uint32_t dw = half ? W / 2 : quarter ? W / 2 : W, dh = half ? H / 2 : quarter ? H / 2 : H;
    const VkFormat df = m == 6 ? VK_FORMAT_R16G16B16A16_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM;
    static vk::Img dst = vk::image(dv, df, dw, dh, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    gx::copy_vk::Request r;
    r.fmt = fmts[m];
    r.srcFmt = GX_PF_RGB8_Z24;
    r.src = m == 3 || m == 4 ? use(depth, Depth, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT)
                             : use(target, Colour, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_COLOR_BIT);
    r.dst = use(dst, df, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_ASPECT_COLOR_BIT);
    r.dst.width = dw, r.dst.height = dh;
    r.linear = half;
    Uni u{{quarter ? 0.25f : 0.f, quarter ? 0.25f : 0.f}, {quarter ? 0.5f : 1.f, quarter ? 0.5f : 1.f}, 1u, {}};
    Xfb x{{0, 0}, {1, 1}, {16.f, 32.f, 16.f, 1.f / 1.4f}, {0.5f / H, (H - 0.5f) / H, 1.f / H, 0}};
    r.uniforms = m == 5 || m == 6 ? static_cast<const void*>(&x) : static_cast<const void*>(&u);
    std::printf("vk_post: EFB copy, format %d into %ux%u (target format %d)\n", static_cast<int>(r.fmt), dw, dh, static_cast<int>(df));
    const bool made = gx::copy_vk::needs_conversion(r.fmt) ? gx::copy_vk::convert(dv, cb, r) : gx::copy_vk::blit(dv, cb, r);
    // (seen: the copy's texture blitted back over the whole picture)
    gx::copy_vk::Request back;
    back.src = use(dst, df, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_ASPECT_COLOR_BIT);
    back.src.width = dw, back.src.height = dh;
    back.dst = use(target, Colour, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_ASPECT_COLOR_BIT);
    back.dstAfter = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    Uni whole{{0, 0}, {1, 1}, 0u, {}};
    back.uniforms = &whole;
    recorded = made && gx::copy_vk::blit(dv, cb, back);
  } else if (pass == "sload") {
    // a load half way: the near world violet to blue, the far one still the void with its floor points, the sky the void, the
    // machine (the host's box round the disc) real
    gx::sload_vk::Inputs in;
    in.target = use(target, Colour, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_COLOR_BIT);
    in.depth = use(depth, Depth, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT);
    gx::sload_vk::Params p{};
    const float p0 = 1.7f * 9.f / 16.f, p2 = 1.7f;
    const float vp[4] = {0, 0, 1.f / W, 1.f / H}, pxy[4] = {1.f / p0, 0, 1.f / p2, 0}, pz[4] = {0, -1, 0, 1};
    std::memcpy(p.vp, vp, sizeof vp), std::memcpy(p.pxy, pxy, sizeof pxy), std::memcpy(p.pz, pz, sizeof pz);
    const float body[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 2}, {0, 0, 1, 0}}, world[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    std::memcpy(p.body, body, sizeof body), std::memcpy(p.world, world, sizeof world);
    const float anchor[4] = {0, -0.1f, -1.67f, 1.f / 60.f}, bmin[4] = {-1.2f, 0.f, -3.f, 0}, bmax[4] = {1.2f, 3.f, -1.f, 0};
    std::memcpy(p.anchorAt, anchor, sizeof anchor), std::memcpy(p.boxMin, bmin, sizeof bmin), std::memcpy(p.boxMax, bmax, sizeof bmax);
    const float time[4] = {1.2f, 1.f, 1.f, 0.07f}, steps[4] = {0.5f, 0.5f, 1.f, 0.f}, misc[4] = {1.f, 1.f, 64.f, 3.f};
    std::memcpy(p.time, time, sizeof time), std::memcpy(p.steps, steps, sizeof steps), std::memcpy(p.misc, misc, sizeof misc);
    const float violet[4] = {0.690f, 0.486f, 0.984f, 0}, blue[4] = {0.030f, 0.068f, 0.270f, 0}, travel[4] = {0, 0, 3.f, 1.f};
    std::memcpy(p.toneViolet, violet, sizeof violet), std::memcpy(p.toneBlue, blue, sizeof blue), std::memcpy(p.travel, travel, sizeof travel);
    p.sky[0] = 1.f;
    p.flags[0] = 4u;  // (no marks: the host's box)
    recorded = gx::sload_vk::load(dv, cb, in, p, 0) && gx::sload_vk::measure(dv, cb, in, 0, 0);
  } else if (pass == "gbuf") {
    // the G-buffer's view: identities (a machine's body in the disc, the course and scenery in bands, the HUD's kind on top in
    // the sky band) and the turning world's motion; --mode N is its view (gbuffer.hpp: 1 objects .. 5 materials)
    constexpr VkFormat Ids = VK_FORMAT_R32G32B32A32_UINT, Mo = VK_FORMAT_R16G16B16A16_SFLOAT;
    static vk::Img ids = vk::image(dv, Ids, W, H, Attach | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    static vk::Img mo = vk::image(dv, Mo, W, H, Attach | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    static vk::Buf g = vk::host_buffer(dv, px * 24);
    auto* id = static_cast<uint32_t*>(g.p);
    auto* mv = reinterpret_cast<uint16_t*>(static_cast<uint8_t*>(g.p) + px * 16);
    for (uint32_t y = 0; y < H; ++y)
      for (uint32_t x = 0; x < W; ++x) {
        const size_t i = static_cast<size_t>(y) * W + x;
        const float dx = x + 0.5f - W * 0.5f, dy = y + 0.5f - H * 0.55f;
        const bool disc = dx * dx + dy * dy < 180.f * 180.f;
        const uint32_t band = x / 320;
        const uint32_t surface = disc ? (1u << 8) | 3u : y < H / 8 ? 0u : ((band & 1u) ? 5u : 4u) << 8 | (band << 16);
        const uint32_t top = y < H / 8 && x < W / 2 ? 8u << 8 : surface;
        const uint32_t object = disc ? 18u : y < H / 8 ? 0u : (band % 7u) + 1u + (((band * 3u) % 9u) << 5);
        const uint32_t material = disc ? 0x80000008u | (200u << 22) : y < H / 8 ? 0u : 0x80000000u | ((band & 3u) == 1u ? 0x20u : (band & 3u) == 2u ? 4u : 0u);
        id[i * 4 + 0] = surface, id[i * 4 + 1] = top, id[i * 4 + 2] = material, id[i * 4 + 3] = object;
        const float k = 0.03f;
        mv[i * 4 + 0] = mv[i * 4 + 2] = half_of(disc ? 0.f : dy * k);
        mv[i * 4 + 1] = mv[i * 4 + 3] = half_of(disc ? 0.f : -dx * k);
      }
    const auto load_in = [&](const vk::Img& img, VkDeviceSize offset) {
      vk::barrier(cb, img.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
      VkBufferImageCopy r{};
      r.bufferOffset = offset, r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, r.imageExtent = {W, H, 1};
      vk::vkCmdCopyBufferToImage(cb, g.b, img.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
      vk::barrier(cb, img.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    };
    load_in(ids, 0);
    load_in(mo, px * 16);
    gx::gbuffer_vk::Inputs in;
    in.target = use(target, Colour, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_COLOR_BIT);
    in.ids = use(ids, Ids, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_COLOR_BIT);
    in.motion = use(mo, Mo, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_COLOR_BIT);
    std::printf("vk_post: G-buffer view, mode %u\n", mode);
    recorded = gx::gbuffer_vk::record(dv, cb, in, mode);
  } else if (pass == "filter") {
    // the colour filter's source (the scene's picture, read only)
    static vk::Img copy = vk::image(dv, Colour, W, H, Attach, VK_IMAGE_ASPECT_COLOR_BIT);
    copy_in(copy, 0, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL);
    // red and blue swapped in linear light: the scene's colours swapped, its greys the same
    const float rows[12] = {0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 0};
    vkpost::Use src = use(copy, Colour, VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL, VK_IMAGE_ASPECT_COLOR_BIT);
    gx::overlay_vk::set_filter(rows);  // (as the host gives its kind's matrix; the output chain's one call below)
    recorded = gx::overlay_vk::filter_on() &&
               gx::overlay_vk::filter(dv, cb, src, use(target, Colour, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_COLOR_BIT));
  } else {
    std::fprintf(stderr, "vk_post: no pass %s\n", pass.c_str());
  }
  vk::vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, qp, 1);
  copy_out(after);
  const auto t1 = now();
  vk::submit_wait(dv, cmds, cb);
  const auto t2 = now();
  uint64_t ts[2]{};
  vk::vkGetQueryPoolResults(dv.dev, qp, 0, 2, sizeof ts, ts, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
  std::printf("vk_post: %s %s; recorded (pipelines made) %.1f ms, submitted and waited %.1f ms; the pass on the GPU %.3f ms\n",
              pass.c_str(), recorded ? "recorded" : "NOT recorded", ms(t0, t1), ms(t1, t2),
              static_cast<double>(ts[1] - ts[0]) * dv.props.limits.timestampPeriod / 1e6);
  const std::string a = out + "/" + pass + "-before.png", b = out + "/" + pass + (show ? "-show.png" : pass == "gbuf" || pass == "copy" ? "-mode" + std::to_string(mode) + ".png" : "-after.png");
  const bool okA = write_png(a, static_cast<const uint8_t*>(before.p), W, H), okB = write_png(b, static_cast<const uint8_t*>(after.p), W, H);
  std::printf("vk_post: wrote %s (%s) and %s (%s)\n", a.c_str(), okA ? "ok" : "FAILED", b.c_str(), okB ? "ok" : "FAILED");
  if (pass == "sload")
    std::printf("vk_post: scene load: the farthest drawn thing %.2f from the anchor (the scene's farthest inside the horizon: ~48)\n",
                gx::sload_vk::measured(0));
  vk::vkDeviceWaitIdle(dv.dev);
  gx::mblur_vk::shutdown(dv);
  gx::sload_vk::shutdown(dv);
  gx::gbuffer_vk::shutdown(dv);
  gx::overlay_vk::shutdown(dv);
  gx::copy_vk::shutdown(dv);
  return recorded && okA && okB ? 0 : 1;
}
