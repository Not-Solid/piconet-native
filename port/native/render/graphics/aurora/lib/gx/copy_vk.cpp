// The EFB's copies on Vulkan (copy_vk.hpp): tex_copy_conv.cpp's shaders in GLSL.
#include "copy_vk.hpp"

#include "gx.hpp"
#include "texture.hpp"
#include "../screen/screen.hpp"
#include "../vk/pipelines.hpp"
#include "../vk/textures.hpp"

#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <utility>

namespace aurora::gx::copy_vk {
namespace {
using namespace vkpost;
using vkpost::Device;

// The full-screen triangle with the copy's UVs (the rectangle in the source: uv * scale + offset); (0, 0) at the target's top
const char* const kVS = R"(#version 460
layout(push_constant) uniform U { vec2 offset; vec2 scale; } ubuf;
layout(location = 0) out vec2 o_uv;
void main() {
  const vec2 pos[3] = vec2[](vec2(-1.0, -1.0), vec2(-1.0, 3.0), vec2(3.0, -1.0));
  const vec2 uv[3] = vec2[](vec2(0.0, 0.0), vec2(0.0, 2.0), vec2(2.0, 0.0));
  gl_Position = vec4(pos[gl_VertexIndex], 0.0, 1.0);
  o_uv = uv[gl_VertexIndex] * ubuf.scale + ubuf.offset;
}
)";

const char* const kColourHead = R"(#version 460
layout(set = 0, binding = 0) uniform sampler2D src;
layout(push_constant) uniform U { vec2 offset; vec2 scale; uint opaqueAlpha; } ubuf;
layout(location = 0) in vec2 i_uv;
layout(location = 0) out vec4 o_colour;
vec4 sample_efb(vec2 uv) {
  vec4 c = texture(src, uv);
  return vec4(c.rgb, ubuf.opaqueAlpha != 0u ? 1.0 : c.a);
}
float intensity(vec3 rgb) { return dot(rgb, vec3(0.257, 0.504, 0.098)) + 16.0 / 255.0; }  // (ITU-R BT.601)
float quantize4(float v) { return floor(v * 16.0) / 15.0; }
)";

// (efb_wgsl.hpp z24: GX's Z24, far 0xFFFFFF, from the host's depth)
std::string depth_head(bool ms) {
  std::string s = R"(#version 460
layout(set = 0, binding = 0) uniform )";
  s += ms ? "sampler2DMS src;\n" : "sampler2D src;\n";
  s += R"(layout(push_constant) uniform U { vec2 offset; vec2 scale; } ubuf;
layout(location = 0) in vec2 i_uv;
layout(location = 0) out vec4 o_colour;
uint gx_z24_from_depth(float depth) {
)";
  s += UseReversedZ ? "  return min(uint(clamp(1.0 - depth, 0.0, 1.0) * 16777215.0 + 0.5), 0x00ffffffu);\n"
                    : "  return min(uint(clamp(depth, 0.0, 1.0) * 16777215.0 + 0.5), 0x00ffffffu);\n";
  s += "}\n";
  s += ms ? "ivec2 src_size() { return textureSize(src); }\n" : "ivec2 src_size() { return textureSize(src, 0); }\n";
  s += R"(uint gx_z24(vec2 uv) {
  ivec2 size = src_size();
  ivec2 coord = clamp(ivec2(floor(uv * vec2(size))), ivec2(0), size - ivec2(1));
  return gx_z24_from_depth(texelFetch(src, coord, 0).r);  // (MSAA: sample 0)
}
float z_byte(uint z24, uint shift) { return float((z24 >> shift) & 0xFFu) / 255.0; }
)";
  return s;
}

// each format's body (tex_copy_conv.cpp Frag*)
struct Body {
  GXTexFmt fmt;
  const char* glsl;
};
const Body kColour[] = {
    {GX_TF_I4, "float i = quantize4(intensity(sample_efb(i_uv).rgb)); o_colour = vec4(i);"},
    {GX_TF_I8, "float i = intensity(sample_efb(i_uv).rgb); o_colour = vec4(i);"},
    {GX_TF_IA4, "vec4 c = sample_efb(i_uv); float i = quantize4(intensity(c.rgb)); o_colour = vec4(i, i, i, quantize4(c.a));"},
    {GX_TF_IA8, "vec4 c = sample_efb(i_uv); float i = intensity(c.rgb); o_colour = vec4(i, i, i, c.a);"},
    {GX_TF_RGB565, "o_colour = vec4(sample_efb(i_uv).rgb, 1.0);"},
    {GX_CTF_R4, "float r = quantize4(sample_efb(i_uv).r); o_colour = vec4(r);"},
    {GX_CTF_RA4, "vec4 c = sample_efb(i_uv); float r = quantize4(c.r); o_colour = vec4(r, r, r, quantize4(c.a));"},
    {GX_CTF_RA8, "vec4 c = sample_efb(i_uv); o_colour = vec4(c.r, c.r, c.r, c.a);"},
    {GX_CTF_A8, "o_colour = vec4(sample_efb(i_uv).a);"},
    {GX_CTF_R8, "o_colour = vec4(sample_efb(i_uv).r);"},
    {GX_CTF_G8, "o_colour = vec4(sample_efb(i_uv).g);"},
    {GX_CTF_B8, "o_colour = vec4(sample_efb(i_uv).b);"},
    {GX_CTF_RG8, "vec4 c = sample_efb(i_uv); o_colour = vec4(c.r, c.r, c.r, c.g);"},
    {GX_CTF_GB8, "vec4 c = sample_efb(i_uv); o_colour = vec4(c.g, c.g, c.g, c.b);"},
};
const Body kDepth[] = {
    {GX_CTF_Z4, "o_colour = vec4(float((gx_z24(i_uv) >> 20u) & 0xFu) / 15.0);"},
    {GX_TF_Z8, "o_colour = vec4(z_byte(gx_z24(i_uv), 16u));"},
    {GX_CTF_Z8M, "o_colour = vec4(z_byte(gx_z24(i_uv), 8u));"},
    {GX_CTF_Z8L, "o_colour = vec4(z_byte(gx_z24(i_uv), 0u));"},
    {GX_TF_Z16, "uint z = gx_z24(i_uv); float i = z_byte(z, 16u); o_colour = vec4(i, i, i, z_byte(z, 8u));"},
    {GX_CTF_Z16L, "uint z = gx_z24(i_uv); float i = z_byte(z, 8u); o_colour = vec4(i, i, i, z_byte(z, 0u));"},
    {GX_TF_Z24X8, "uint z = gx_z24(i_uv); o_colour = vec4(z_byte(z, 16u), z_byte(z, 8u), z_byte(z, 0u), 1.0);"},
};

const char* const kBlit = "o_colour = sample_efb(i_uv);";

const char* const kBlitMS = R"(#version 460
layout(set = 0, binding = 0) uniform sampler2DMS src;
layout(push_constant) uniform U { vec2 offset; vec2 scale; uint opaqueAlpha; } ubuf;
layout(location = 0) in vec2 i_uv;
layout(location = 0) out vec4 o_colour;
void main() {
  ivec2 at = clamp(ivec2(floor(i_uv * vec2(textureSize(src)))), ivec2(0), textureSize(src) - 1);  // (amd-6: inside, always)
  int n = textureSamples(src);
  vec4 c = vec4(0.0);
  for (int i = 0; i < n; ++i)
    c += texelFetch(src, at, i);
  c /= float(n);
  o_colour = vec4(c.rgb, ubuf.opaqueAlpha != 0u ? 1.0 : c.a);
}
)";

// The display copy (Dolphin's TextureConverterShaderGen): the copy filter's three rows in 64ths, clamped to 255, then gamma
const char* const kXfbHead = R"(#version 460
layout(set = 0, binding = 0) uniform sampler2D src;
layout(push_constant) uniform X { vec2 offset; vec2 scale; vec4 coef; vec4 clamp_tb; } xf;
layout(location = 0) in vec2 i_uv;
layout(location = 0) out vec4 o_colour;
vec4 texel(vec2 uv, float dy) {
  vec2 ts = vec2(textureSize(src, 0));
  float v = clamp(uv.y + dy * xf.clamp_tb.z, xf.clamp_tb.x, xf.clamp_tb.y);
  ivec2 coord = clamp(ivec2(floor(vec2(uv.x, v) * ts)), ivec2(0), ivec2(ts) - ivec2(1));
  return texelFetch(src, coord, 0);
}
)";
const char* const kXfb = R"(uvec4 row(vec2 uv, float dy) { return uvec4(roundEven(texel(uv, dy) * 255.0)); }
void main() {
  uvec3 c = uvec3(xf.coef.xyz);
  uvec4 prev = row(i_uv, -1.0), cur = row(i_uv, 0.0), next = row(i_uv, 1.0);
  uvec3 sum = prev.rgb * c.x + cur.rgb * c.y + next.rgb * c.z;
  uvec3 rgb = min(sum >> uvec3(6u), uvec3(255u));
  vec3 outc = vec3(rgb) / 255.0;
  if (xf.coef.w != 1.0)
    outc = roundEven(pow(outc, vec3(xf.coef.w)) * 255.0) / 255.0;
  o_colour = vec4(outc, float(cur.a) / 255.0);
}
)";
const char* const kXfbFloat = R"(void main() {
  vec4 cur = texel(i_uv, 0.0);
  vec3 outc = (texel(i_uv, -1.0).rgb * xf.coef.x + cur.rgb * xf.coef.y + texel(i_uv, 1.0).rgb * xf.coef.z) / 64.0;
  if (xf.coef.w != 1.0)
    outc = pow(max(outc, vec3(0.0)), vec3(xf.coef.w));
  o_colour = vec4(outc, cur.a);
}
)";

// a shader's kind: a format's conversion, a depth one (single or MSAA source), the blits, the XFB copy
enum class Kind : uint32_t { Colour, Depth, DepthMS, Blit, BlitMS, Xfb, XfbFloat };

struct State {
  bool failed = false;
  VkSampler nearest = VK_NULL_HANDLE, linear = VK_NULL_HANDLE;
  VkDescriptorSetLayout set = VK_NULL_HANDLE;
  VkPipelineLayout layout = VK_NULL_HANDLE;
  uint64_t madeNow = 0;  // (render1-vk101) pipelines made (or waited for) at a copy: none told ahead for it
};
State s;

const Body* find(const Body* list, size_t n, GXTexFmt fmt) {
  for (size_t i = 0; i < n; ++i)
    if (list[i].fmt == fmt)
      return &list[i];
  return nullptr;
}

bool make_layouts(const Device& d) {
  if (s.layout != VK_NULL_HANDLE)
    return true;
  s.nearest = vk::make_sampler(d, VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
  s.linear = vk::make_sampler(d, VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
  s.set = push_layout(d, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER}, VK_SHADER_STAGE_FRAGMENT_BIT);  // (pushed at each copy)
  s.layout = pipeline_layout(d, {s.set}, 48, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT);
  return s.nearest && s.linear && s.set && s.layout;
}

// (render1-vk101) A COPY's PIPELINE BY ITS NAME in the backend's makers (vk/pipelines.hpp ahead_by / by): the tag, the kind, the GX
// format where the kind's shader has one (a conversion's body; the blits and the display copy have one shader whatever the format)
constexpr uint64_t kTag = 0xC0B9ull << 48;
uint64_t id_of(Kind kind, GXTexFmt fmt) {
  const bool perFormat = kind == Kind::Colour || kind == Kind::Depth || kind == Kind::DepthMS;
  return kTag | static_cast<uint64_t>(kind) << 32 | (perFormat ? static_cast<uint32_t>(fmt) : 0u);
}
vk::Formats formats_of(VkFormat target) {
  vk::Formats f;
  f.count = 1, f.color[0] = target, f.depth = VK_FORMAT_UNDEFINED;
  return f;
}
// the maker (any thread, no lock held; the layouts made before anything is told or drawn)
VkPipeline make_copy_pipeline(const Device& d, uint64_t id, const vk::Formats& f) {
  const auto kind = static_cast<Kind>(id >> 32 & 0xFFFFu);
  const auto fmt = static_cast<GXTexFmt>(id & 0xFFFFFFFFu);
  std::string fs;
  const auto main_of = [](const char* body) { return std::string("void main() {\n  ") + body + "\n}\n"; };
  switch (kind) {
  case Kind::Colour:
    if (const Body* b = find(kColour, std::size(kColour), fmt))
      fs = kColourHead + main_of(b->glsl);
    break;
  case Kind::Depth:
  case Kind::DepthMS:
    if (const Body* b = find(kDepth, std::size(kDepth), fmt))
      fs = depth_head(kind == Kind::DepthMS) + main_of(b->glsl);
    break;
  case Kind::Blit:
    fs = kColourHead + main_of(kBlit);
    break;
  case Kind::BlitMS:
    fs = kBlitMS;
    break;
  case Kind::Xfb:
    fs = std::string(kXfbHead) + kXfb;
    break;
  case Kind::XfbFloat:
    fs = std::string(kXfbHead) + kXfbFloat;
    break;
  }
  VkPipeline p = VK_NULL_HANDLE;
  if (!fs.empty() && s.layout != VK_NULL_HANDLE)
    p = graphics(d, "EFB copy", kVS, fs, s.layout, f.color[0]);
  if (p == VK_NULL_HANDLE)
    std::fprintf(stderr, "aurora: vk EFB copy: no pipeline for format %d (kind %u): the copy left out\n", static_cast<int>(fmt),
                 static_cast<uint32_t>(kind));
  return p;  // (a failed one is not tried again: the makers keep it tried)
}

// the render worker, at a copy: the one made ahead; one not told ahead is made now and counted (madeNow)
VkPipeline pipeline(Kind kind, GXTexFmt fmt, VkFormat target) {
  uint32_t now = 0;
  const VkPipeline p = vk::pipes::by(id_of(kind, fmt), formats_of(target), make_copy_pipeline, now);
  s.madeNow += now;
  return p;
}

// THE DRAW (render1-vk24: its images already moved by the caller, copy_pass_vk's batch: the source in r.src.layout, read; the
// target in COLOR_ATTACHMENT_OPTIMAL, left there): the source read, the target written whole
bool draw(const Device& d, VkCommandBuffer cb, const Request& r, Kind kind, uint32_t pushBytes) {
  if (s.failed || r.uniforms == nullptr || r.src.view == VK_NULL_HANDLE || r.dst.view == VK_NULL_HANDLE)
    return false;
  if (!make_layouts(d)) {
    s.failed = true;
    std::fprintf(stderr, "aurora: vk EFB copy: its layouts NOT made: copies off\n");
    return false;
  }
  const VkPipeline p = pipeline(kind, r.fmt, r.dst.format);
  const VkSampler sampler = r.linear && kind != Kind::Depth && kind != Kind::DepthMS ? s.linear : s.nearest;
  if (p == VK_NULL_HANDLE)
    return false;
  Use target = r.dst;
  target.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, target.samples = VK_SAMPLE_COUNT_1_BIT;
  begin_draw(d, cb, target, p);  // (the triangle covers the target whole: what it had is not kept)
  const bool bound = push_set(d, cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, 0, s.set, {sampled(r.src.view, sampler, r.src.layout)});
  if (bound) {
    uint8_t push[48]{};
    std::memcpy(push, r.uniforms, pushBytes);
    vk::vkCmdPushConstants(cb, s.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 48, push);
    vk::vkCmdDraw(cb, 3, 1, 0, 0);
  }
  end_draw(cb);
  return bound;
}
Kind kind_of(const Request& r, Op op) {
  if (op == Op::Blit)
    return Kind::Blit;
  if (op == Op::BlitMS)
    return Kind::BlitMS;
  if (r.fmt == XfbCopyFormat)
    return r.dst.format == VK_FORMAT_R16G16B16A16_SFLOAT ? Kind::XfbFloat : Kind::Xfb;
  if (is_depth_format(r.fmt))
    return r.src.samples != VK_SAMPLE_COUNT_1_BIT ? Kind::DepthMS : Kind::Depth;
  return Kind::Colour;
}
uint32_t push_bytes(const Request& r, Op op) { return op == Op::Convert && r.fmt == XfbCopyFormat ? 48u : 32u; }
} // namespace

bool needs_conversion(GXTexFmt fmt) noexcept {
  return fmt == XfbCopyFormat || find(kColour, std::size(kColour), fmt) != nullptr || find(kDepth, std::size(kDepth), fmt) != nullptr;
}

bool keeps_range(GXTexFmt fmt) noexcept {
  if (fmt == XfbCopyFormat || is_depth_format(fmt))
    return false;
  const Body* b = find(kColour, std::size(kColour), fmt);
  return b == nullptr || std::strstr(b->glsl, "quantize4") == nullptr;  // (none: a blit, RGBA8 / RGB5A3; else its body's own stepping)
}

bool draw_moved(const Device& d, VkCommandBuffer cb, const Request& r, Op op) noexcept { return draw(d, cb, r, kind_of(r, op), push_bytes(r, op)); }

void tell_ahead(const Device& d) noexcept {
  if (!make_layouts(d)) {
    s.failed = true;
    std::fprintf(stderr, "aurora: vk EFB copy: its layouts NOT made: copies off\n");
    return;
  }
  std::set<std::pair<uint64_t, VkFormat>> told;
  uint32_t by[7]{};
  const auto tell = [&](Kind kind, GXTexFmt fmt, gpu::TextureFormat target) {
    const VkFormat t = vk::format_of_wgpu(static_cast<uint32_t>(target));
    if (told.emplace(id_of(kind, fmt), t).second)
      vk::pipes::ahead_by(id_of(kind, fmt), formats_of(t), make_copy_pipeline), ++by[static_cast<uint32_t>(kind)];
  };
  // every body the code has, for the two pictures a copy reads (the window's 8-bit and the float one), into the target
  // texture::copy_format gives it there; the display copy's two forms
  const gpu::TextureFormat surface = screen::g_graphicsConfig.surfaceConfiguration.format;
  for (const gpu::TextureFormat picture : {surface, gpu::TextureFormat::RGBA16Float}) {
    for (const Body& b : kColour)
      tell(Kind::Colour, b.fmt, texture::copy_format(b.fmt, picture));
    for (const Body& b : kDepth)
      for (const Kind k : {Kind::Depth, Kind::DepthMS})
        tell(k, b.fmt, texture::copy_format(b.fmt, picture));
    for (const Kind k : {Kind::Blit, Kind::BlitMS})
      tell(k, GX_TF_RGBA8, texture::copy_format(GX_TF_RGBA8, picture));
  }
  tell(Kind::Xfb, XfbCopyFormat, surface);
  tell(Kind::XfbFloat, XfbCopyFormat, gpu::TextureFormat::RGBA16Float);
  std::fprintf(stderr, "[vk] EFB copies: %zu pipelines told ahead (conversions %u, depth %u, blits %u, display %u)\n", told.size(),
               by[static_cast<uint32_t>(Kind::Colour)], by[static_cast<uint32_t>(Kind::Depth)] + by[static_cast<uint32_t>(Kind::DepthMS)],
               by[static_cast<uint32_t>(Kind::Blit)] + by[static_cast<uint32_t>(Kind::BlitMS)],
               by[static_cast<uint32_t>(Kind::Xfb)] + by[static_cast<uint32_t>(Kind::XfbFloat)]);
}

uint64_t pipelines_made_now() noexcept { return s.madeNow; }

} // namespace aurora::gx::copy_vk
