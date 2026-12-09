// render1-vk39: the preparing ring's pass (ring.hpp says what and why).
#include "ring.hpp"

#include "device.hpp"
#include "frame.hpp"
#include "frame_tail.hpp"
#include "present_fns.hpp"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MODULE_H

#if defined(__SSE__) || defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#define AURORA_RING_SSE 1
#endif

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace aurora::vk::ring {
namespace {
// ---- the words' font: the menu's, as Dear ImGui's FreeType builder made it (its atlas at 64 pixels: imgui_freetype.cpp) ----
constexpr float kFontPixels = 64.f;
constexpr char kWords[] = "Preparing graphics";
constexpr uint32_t kOpaque = 0xFF000000u;  // (a colour's alpha: IM_COL32's layout, R in the low byte, the vertex's RGBA8 bytes)
constexpr uint32_t rgba(uint32_t r, uint32_t g, uint32_t b, uint32_t a) { return (a << 24) | (b << 16) | (g << 8) | r; }

struct Glyph {
  unsigned char c = 0;
  bool visible = false;
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // the quad from the pen, at kFontPixels
  float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
  float advance = 0;
};
std::vector<Glyph> g_glyphs;  // (the words' own letters, each once)
float g_white[2]{};           // the atlas's white texel's centre (the ring's and the fade's triangles sample it, as ImGui's)

const Glyph* glyph_of(unsigned char c) {
  for (const auto& g : g_glyphs)
    if (g.c == c)
      return &g;
  return nullptr;
}

uint32_t pow2_at_least(uint32_t v) {
  uint32_t p = 1;
  while (p < v)
    p <<= 1;
  return p;
}

// FreeType as ImGui's builder ran it: its own library (no default properties read), the face's Unicode map, the size asked as a
// real height of 64 pixels, each glyph loaded with no bitmap strikes and the normal hinting target, rendered in 8-bit grey.
// The atlas: RGBA, white with the coverage in alpha (ImGui's GetTexDataAsRGBA32), one zero texel around every glyph, a 3 x 3
// white block. Returns the atlas (w, h set); empty when the font is not read.
void* ft_alloc(FT_Memory, long size) { return std::malloc(static_cast<size_t>(size)); }
void ft_free(FT_Memory, void* block) { std::free(block); }
void* ft_realloc(FT_Memory, long, long size, void* block) { return std::realloc(block, static_cast<size_t>(size)); }

std::vector<uint8_t> rasterize(const char* path, uint32_t& w, uint32_t& h) {
  std::vector<uint8_t> file;
  if (std::FILE* f = std::fopen(path, "rb")) {
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (n > 0) {
      file.resize(static_cast<size_t>(n));
      if (std::fread(file.data(), 1, file.size(), f) != file.size())
        file.clear();
    }
    std::fclose(f);
  }
  if (file.empty())
    return {};
  FT_MemoryRec_ mem{};
  mem.alloc = ft_alloc, mem.free = ft_free, mem.realloc = ft_realloc;
  FT_Library lib = nullptr;
  if (FT_New_Library(&mem, &lib) != 0)
    return {};
  FT_Add_Default_Modules(lib);
  FT_Face face = nullptr;
  struct Bits {
    unsigned char c;
    int w, h, left, top;
    float advance;
    std::vector<uint8_t> a;
  };
  std::vector<Bits> bits;
  float ascent = 0.f;
  if (FT_New_Memory_Face(lib, file.data(), static_cast<FT_Long>(file.size()), 0, &face) == 0 &&
      FT_Select_Charmap(face, FT_ENCODING_UNICODE) == 0) {
    FT_Size_RequestRec req{};
    req.type = FT_SIZE_REQUEST_TYPE_REAL_DIM;
    req.width = 0;
    req.height = static_cast<FT_Long>(static_cast<uint32_t>(kFontPixels) * 64);
    FT_Request_Size(face, &req);
    ascent = static_cast<float>(((face->size->metrics.ascender + 63) & -64) / 64);  // (FT_CEIL)
    for (const char* p = kWords; *p != 0; ++p) {
      const auto c = static_cast<unsigned char>(*p);
      if (std::any_of(bits.begin(), bits.end(), [c](const Bits& b) { return b.c == c; }))
        continue;
      const FT_UInt index = FT_Get_Char_Index(face, c);
      if (index == 0 || FT_Load_Glyph(face, index, FT_LOAD_NO_BITMAP | FT_LOAD_TARGET_NORMAL) != 0 ||
          FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) != 0)
        continue;
      const FT_Bitmap& bm = face->glyph->bitmap;
      Bits b{c, static_cast<int>(bm.width), static_cast<int>(bm.rows), face->glyph->bitmap_left, face->glyph->bitmap_top,
             static_cast<float>(face->glyph->advance.x) / 64.f, {}};
      b.a.resize(static_cast<size_t>(b.w) * b.h);
      for (int y = 0; y < b.h; ++y)  // (grey bitmaps only: the menu's font has no colour or mono glyphs)
        std::memcpy(b.a.data() + static_cast<size_t>(y) * b.w, bm.buffer + static_cast<ptrdiff_t>(y) * bm.pitch, static_cast<size_t>(b.w));
      bits.push_back(std::move(b));
    }
  }
  if (face != nullptr)
    FT_Done_Face(face);
  FT_Done_Library(lib);
  if (bits.empty())
    return {};
  // one row: the white block, then each glyph, a zero texel between and around them all
  uint32_t width = 1 + 3 + 1, rows = 3;
  for (const auto& b : bits)
    width += static_cast<uint32_t>(b.w) + 1, rows = std::max(rows, static_cast<uint32_t>(b.h));
  w = pow2_at_least(width), h = pow2_at_least(rows + 2);
  std::vector<uint8_t> atlas(static_cast<size_t>(w) * h * 4);
  for (size_t i = 0; i < atlas.size(); i += 4)
    atlas[i] = atlas[i + 1] = atlas[i + 2] = 255, atlas[i + 3] = 0;
  const auto alpha = [&](uint32_t x, uint32_t y) -> uint8_t& { return atlas[(static_cast<size_t>(y) * w + x) * 4 + 3]; };
  for (uint32_t y = 1; y < 4; ++y)
    for (uint32_t x = 1; x < 4; ++x)
      alpha(x, y) = 255;
  g_white[0] = 2.5f / static_cast<float>(w), g_white[1] = 2.5f / static_cast<float>(h);
  const float offY = static_cast<float>(static_cast<int>(ascent + 0.5f));  // (IM_ROUND of the font's ascent)
  uint32_t tx = 5;
  g_glyphs.clear();
  for (const auto& b : bits) {
    for (int y = 0; y < b.h; ++y)
      for (int x = 0; x < b.w; ++x)
        alpha(tx + static_cast<uint32_t>(x), 1 + static_cast<uint32_t>(y)) = b.a[static_cast<size_t>(y) * b.w + x];
    Glyph g;
    g.c = b.c;
    g.x0 = static_cast<float>(b.left), g.y0 = static_cast<float>(-b.top) + offY;
    g.x1 = g.x0 + static_cast<float>(b.w), g.y1 = g.y0 + static_cast<float>(b.h);
    g.u0 = static_cast<float>(tx) / static_cast<float>(w), g.v0 = 1.f / static_cast<float>(h);
    g.u1 = static_cast<float>(tx + static_cast<uint32_t>(b.w)) / static_cast<float>(w);
    g.v1 = static_cast<float>(1 + b.h) / static_cast<float>(h);
    g.visible = g.x0 != g.x1 && g.y0 != g.y1;
    g.advance = b.advance;
    g_glyphs.push_back(g);
    tx += static_cast<uint32_t>(b.w) + 1;
  }
  return atlas;
}

// ---- the triangles: ImGui 1.91.9b's ImDrawList calls the ring made (AddRectFilled, AddCircle, PathArcTo + PathStroke, AddText),
// the same arithmetic in the same order, so the same pixels ----
struct Vert {
  float x, y, u, v;
  uint32_t col;
};
static_assert(sizeof(Vert) == 20, "ImDrawVert's layout");
struct P {
  float x, y;
};
struct Geo {
  std::vector<Vert> v;
  std::vector<uint16_t> i;
};

float rsqrt(float x) {
#ifdef AURORA_RING_SSE
  return _mm_cvtss_f32(_mm_rsqrt_ss(_mm_set_ss(x)));  // (ImRsqrt where SSE is: ImGui's normals use the estimate)
#else
  return 1.f / std::sqrt(x);
#endif
}

void rect(Geo& g, P a, P c, uint32_t col) {  // (AddRectFilled with no rounding: PrimRect)
  if ((col & kOpaque) == 0)
    return;
  const auto base = static_cast<uint16_t>(g.v.size());
  g.v.push_back({a.x, a.y, g_white[0], g_white[1], col});
  g.v.push_back({c.x, a.y, g_white[0], g_white[1], col});
  g.v.push_back({c.x, c.y, g_white[0], g_white[1], col});
  g.v.push_back({a.x, c.y, g_white[0], g_white[1], col});
  for (const int k : {0, 1, 2, 0, 2, 3})
    g.i.push_back(static_cast<uint16_t>(base + k));
}

void arc(std::vector<P>& path, P c, float radius, float a0, float a1, int segments) {  // (PathArcTo with a segment count)
  if (radius < 0.5f) {
    path.push_back(c);
    return;
  }
  for (int k = 0; k <= segments; ++k) {
    const float a = a0 + (static_cast<float>(k) / static_cast<float>(segments)) * (a1 - a0);
    path.push_back({c.x + std::cos(a) * radius, c.y + std::sin(a) * radius});
  }
}

// AddPolyline's anti-aliased thick stroke (its core of thickness - 1, a one-pixel fringe to nothing each side). ImGui drew a line
// of a whole-pixel thickness from its baked line texture instead: the ring's thickness is a whole number only when the window's
// shorter side x 0.004 is (500, 750, 1000, 1250 ... points), and there this stroke stands for it
void stroke(Geo& g, const std::vector<P>& pts, uint32_t col, bool closed, float thickness) {
  const int n = static_cast<int>(pts.size());
  if (n < 2 || (col & kOpaque) == 0)
    return;
  constexpr float AA = 1.f;
  const uint32_t trans = col & ~kOpaque;
  const int count = closed ? n : n - 1;
  thickness = std::max(thickness, 1.f);
  std::vector<P> nrm(static_cast<size_t>(n)), tmp(static_cast<size_t>(n) * 4);
  for (int i1 = 0; i1 < count; ++i1) {
    const int i2 = (i1 + 1) == n ? 0 : i1 + 1;
    float dx = pts[i2].x - pts[i1].x, dy = pts[i2].y - pts[i1].y;
    const float d2 = dx * dx + dy * dy;
    if (d2 > 0.f) {
      const float inv = rsqrt(d2);
      dx *= inv, dy *= inv;
    }
    nrm[i1] = {dy, -dx};
  }
  if (!closed)
    nrm[n - 1] = nrm[n - 2];
  const float hi = (thickness - AA) * 0.5f;
  if (!closed) {
    const int l = n - 1;
    tmp[0] = {pts[0].x + nrm[0].x * (hi + AA), pts[0].y + nrm[0].y * (hi + AA)};
    tmp[1] = {pts[0].x + nrm[0].x * hi, pts[0].y + nrm[0].y * hi};
    tmp[2] = {pts[0].x - nrm[0].x * hi, pts[0].y - nrm[0].y * hi};
    tmp[3] = {pts[0].x - nrm[0].x * (hi + AA), pts[0].y - nrm[0].y * (hi + AA)};
    tmp[l * 4 + 0] = {pts[l].x + nrm[l].x * (hi + AA), pts[l].y + nrm[l].y * (hi + AA)};
    tmp[l * 4 + 1] = {pts[l].x + nrm[l].x * hi, pts[l].y + nrm[l].y * hi};
    tmp[l * 4 + 2] = {pts[l].x - nrm[l].x * hi, pts[l].y - nrm[l].y * hi};
    tmp[l * 4 + 3] = {pts[l].x - nrm[l].x * (hi + AA), pts[l].y - nrm[l].y * (hi + AA)};
  }
  const auto base = static_cast<uint32_t>(g.v.size());
  uint32_t idx1 = base;
  for (int i1 = 0; i1 < count; ++i1) {
    const int i2 = (i1 + 1) == n ? 0 : i1 + 1;
    const uint32_t idx2 = (i1 + 1) == n ? base : idx1 + 4;
    float dmx = (nrm[i1].x + nrm[i2].x) * 0.5f, dmy = (nrm[i1].y + nrm[i2].y) * 0.5f;
    const float d2 = dmx * dmx + dmy * dmy;  // (IM_FIXNORMAL2F: the joint's miter, bounded)
    if (d2 > 0.000001f) {
      float inv2 = 1.f / d2;
      if (inv2 > 100.f)
        inv2 = 100.f;
      dmx *= inv2, dmy *= inv2;
    }
    const float ox = dmx * (hi + AA), oy = dmy * (hi + AA), ix = dmx * hi, iy = dmy * hi;
    P* o = &tmp[static_cast<size_t>(i2) * 4];
    o[0] = {pts[i2].x + ox, pts[i2].y + oy};
    o[1] = {pts[i2].x + ix, pts[i2].y + iy};
    o[2] = {pts[i2].x - ix, pts[i2].y - iy};
    o[3] = {pts[i2].x - ox, pts[i2].y - oy};
    const uint32_t t[18] = {idx2 + 1, idx1 + 1, idx1 + 2, idx1 + 2, idx2 + 2, idx2 + 1, idx2 + 1, idx1 + 1, idx1 + 0,
                            idx1 + 0, idx2 + 0, idx2 + 1, idx2 + 2, idx1 + 2, idx1 + 3, idx1 + 3, idx2 + 3, idx2 + 2};
    for (const uint32_t k : t)
      g.i.push_back(static_cast<uint16_t>(k));
    idx1 = idx2;
  }
  for (int k = 0; k < n; ++k) {
    g.v.push_back({tmp[k * 4 + 0].x, tmp[k * 4 + 0].y, g_white[0], g_white[1], trans});
    g.v.push_back({tmp[k * 4 + 1].x, tmp[k * 4 + 1].y, g_white[0], g_white[1], col});
    g.v.push_back({tmp[k * 4 + 2].x, tmp[k * 4 + 2].y, g_white[0], g_white[1], col});
    g.v.push_back({tmp[k * 4 + 3].x, tmp[k * 4 + 3].y, g_white[0], g_white[1], trans});
  }
}

// The words: ImFont::CalcTextSizeA's width, ImFont::RenderText's quads (the pen at a whole pixel, each glyph scaled from 64)
float text_width(float size) {
  const float scale = size / kFontPixels;
  float width = 0.f;
  for (const char* p = kWords; *p != 0; ++p)
    if (const Glyph* gl = glyph_of(static_cast<unsigned char>(*p)))
      width += gl->advance * scale;
  return width;
}
void text(Geo& g, float size, P pos, uint32_t col) {
  if ((col & kOpaque) == 0)
    return;
  float x = static_cast<float>(static_cast<int>(pos.x));
  const float y = static_cast<float>(static_cast<int>(pos.y));
  const float scale = size / kFontPixels;
  for (const char* p = kWords; *p != 0; ++p) {
    const Glyph* gl = glyph_of(static_cast<unsigned char>(*p));
    if (gl == nullptr)
      continue;
    const float w = gl->advance * scale;
    if (gl->visible) {
      const float x1 = x + gl->x0 * scale, x2 = x + gl->x1 * scale, y1 = y + gl->y0 * scale, y2 = y + gl->y1 * scale;
      const auto base = static_cast<uint16_t>(g.v.size());
      g.v.push_back({x1, y1, gl->u0, gl->v0, col});
      g.v.push_back({x2, y1, gl->u1, gl->v0, col});
      g.v.push_back({x2, y2, gl->u1, gl->v1, col});
      g.v.push_back({x1, y2, gl->u0, gl->v1, col});
      for (const int k : {0, 1, 2, 0, 2, 3})
        g.i.push_back(static_cast<uint16_t>(base + k));
    }
    x += w;
  }
}

// aurora.cpp's ring, as its ImGui calls drew it: in the window's points, its centre the picture's, its sizes of the shorter side
void build(Geo& g, const Look& k) {
  const float side = std::min(k.width, k.height);
  if (side <= 0.f)
    return;
  const float alpha = k.alpha;
  const auto a8 = [alpha](float a) { return static_cast<uint32_t>(std::lround(std::clamp(a * alpha, 0.f, 1.f) * 255.f)); };
  if (alpha < 1.f)  // (fading: the cover's black over the picture; while it holds the picture shown is black already)
    rect(g, {0.f, 0.f}, {k.width, k.height}, rgba(0, 0, 0, a8(1.f)));
  const P c{k.width * 0.5f, k.height * 0.5f};
  const float r = side * 0.035f, w = std::max(2.f, side * 0.004f);
  std::vector<P> path;
  {  // the track (AddCircle, 96 segments: the closed path of 96 points at r - 0.5)
    const uint32_t col = rgba(255, 255, 255, a8(40.f / 255.f));
    if ((col & kOpaque) != 0 && r >= 0.5f) {
      constexpr int segments = 96;
      const float aMax = (3.14159265358979323846f * 2.0f) * (static_cast<float>(segments) - 1.0f) / static_cast<float>(segments);
      arc(path, c, r - 0.5f, 0.0f, aMax, segments - 1);
      stroke(g, path, col, true, w);
    }
  }
  if (k.fill > 0.f) {  // the fill, clockwise from the top
    constexpr float kTop = -1.5707963f, kTurn = 6.2831853f;
    path.clear();
    arc(path, c, r, kTop, kTop + kTurn * k.fill, std::max(4, static_cast<int>(96 * k.fill)));
    stroke(g, path, rgba(255, 255, 255, a8(1.f)), false, w);
  }
  if (!g_glyphs.empty()) {  // the words, centred under the ring
    const float px = std::max(14.f, side * 0.026f);
    const float tw = text_width(px);
    text(g, px, {std::floor(c.x - tw * 0.5f), std::floor(c.y + r + px * 0.9f)}, rgba(255, 255, 255, a8(1.f)));
  }
}

// ---- Vulkan: ImGui's renderer's state (imgui_impl_vulkan, render1-vk4's imgui_vk.cpp) ----
const char* const kVS = R"(#version 450 core
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in vec4 aColor;
layout(push_constant) uniform uPushConstant { vec2 uScale; vec2 uTranslate; } pc;
out gl_PerVertex { vec4 gl_Position; };
layout(location = 0) out struct { vec4 Color; vec2 UV; } Out;
void main() {
  Out.Color = aColor;
  Out.UV = aUV;
  gl_Position = vec4(aPos * pc.uScale + pc.uTranslate, 0, 1);
}
)";
const char* const kFS = R"(#version 450 core
layout(location = 0) out vec4 fColor;
layout(set = 0, binding = 0) uniform sampler2D sTexture;
layout(location = 0) in struct { vec4 Color; vec2 UV; } In;
void main() { fColor = In.Color * texture(sTexture, In.UV.st); }
)";

constexpr int kSlots = 3;                   // (frames the tail records ahead: 2; one more)
constexpr VkDeviceSize kSlotBytes = 64 * 1024, kIndexAt = 48 * 1024;
struct State {
  bool on = false;
  const Dev* dev = nullptr;
  VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
  VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
  VkPipelineLayout layout = VK_NULL_HANDLE;
  VkDescriptorPool pool = VK_NULL_HANDLE;
  VkDescriptorSet set = VK_NULL_HANDLE;
  VkSampler sampler = VK_NULL_HANDLE;
  Img atlas{};
  Commands commands{};  // (the atlas upload's, kept: the device's table has no pool destroy)
  Buf slots[kSlots]{};
  int slot = 0;
  struct Pipe {
    VkFormat format;
    VkPipeline p;
  };
  std::vector<Pipe> pipes;
  bool words = false;
  Look look{};
  Geo geo;
};
State s;

VkPipeline make_pipeline(VkFormat format) {
  VkPipelineShaderStageCreateInfo st[2]{{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}, {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
  st[0].stage = VK_SHADER_STAGE_VERTEX_BIT, st[0].module = s.vs, st[0].pName = "main";
  st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT, st[1].module = s.fs, st[1].pName = "main";
  const VkVertexInputBindingDescription bd{0, sizeof(Vert), VK_VERTEX_INPUT_RATE_VERTEX};
  const VkVertexInputAttributeDescription ad[3] = {{0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vert, x)},
                                                   {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vert, u)},
                                                   {2, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(Vert, col)}};
  VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  vi.vertexBindingDescriptionCount = 1, vi.pVertexBindingDescriptions = &bd, vi.vertexAttributeDescriptionCount = 3, vi.pVertexAttributeDescriptions = ad;
  VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  vp.viewportCount = 1, vp.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  rs.polygonMode = VK_POLYGON_MODE_FILL, rs.cullMode = VK_CULL_MODE_NONE, rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, rs.lineWidth = 1.f;
  VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;  // (the window's targets: single-sampled, output::Target)
  VkPipelineColorBlendAttachmentState ba{};
  ba.blendEnable = VK_TRUE, ba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA, ba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  ba.colorBlendOp = VK_BLEND_OP_ADD, ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE, ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  ba.alphaBlendOp = VK_BLEND_OP_ADD, ba.colorWriteMask = 0xF;
  VkPipelineColorBlendStateCreateInfo cbs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  cbs.logicOpEnable = VK_FALSE, cbs.logicOp = VK_LOGIC_OP_COPY;  // (amd-0731: vk_core.inl's static state rule; was 0 = CLEAR)
  cbs.attachmentCount = 1, cbs.pAttachments = &ba;
  VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  ds.depthCompareOp = VK_COMPARE_OP_ALWAYS, ds.maxDepthBounds = 1.f;  // (no depth target: unread; the rule's values all the same)
  const VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dy.dynamicStateCount = 2, dy.pDynamicStates = dyn;
  VkPipelineRenderingCreateInfo pr{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
  pr.colorAttachmentCount = 1, pr.pColorAttachmentFormats = &format;
  VkGraphicsPipelineCreateInfo gi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  gi.pNext = &pr, gi.stageCount = 2, gi.pStages = st, gi.pVertexInputState = &vi, gi.pInputAssemblyState = &ia, gi.pViewportState = &vp;
  gi.pRasterizationState = &rs, gi.pMultisampleState = &ms, gi.pDepthStencilState = &ds, gi.pColorBlendState = &cbs, gi.pDynamicState = &dy;
  gi.layout = s.layout;
  VkPipeline p = VK_NULL_HANDLE;
  if (vkCreateGraphicsPipelines(s.dev->dev, VK_NULL_HANDLE, 1, &gi, nullptr, &p) != VK_SUCCESS)
    p = VK_NULL_HANDLE;
  s.pipes.push_back({format, p});
  return p;
}
VkPipeline pipeline_for(VkFormat format) {
  for (const auto& p : s.pipes)
    if (p.format == format)
      return p.p;
  // (a target format start did not make: made now, once, said)
  const VkPipeline p = make_pipeline(format);
  std::fprintf(stderr, "[vk-ring] a pipeline for target format %d made at its first frame: %s\n", static_cast<int>(format),
               p != VK_NULL_HANDLE ? "made" : "NOT made: the ring left out there");
  return p;
}

// The tail's draw over: this frame's ring into the target, its own rendering (loadOp LOAD)
void draw_over(VkCommandBuffer cmd, const output::Target& t, void*) {
  if (!s.on || !s.look.on || t.view == VK_NULL_HANDLE || t.extent.width == 0 || t.extent.height == 0)
    return;
  const Look& k = s.look;
  const int fbW = static_cast<int>(k.width * k.scaleX), fbH = static_cast<int>(k.height * k.scaleY);
  if (fbW <= 0 || fbH <= 0)
    return;
  s.geo.v.clear(), s.geo.i.clear();
  build(s.geo, k);
  if (s.geo.i.empty())
    return;
  const VkDeviceSize vBytes = s.geo.v.size() * sizeof(Vert), iBytes = s.geo.i.size() * sizeof(uint16_t);
  if (vBytes > kIndexAt || iBytes > kSlotBytes - kIndexAt)
    return;  // (never: the ring is ~850 vertices)
  const VkPipeline p = pipeline_for(t.format);
  if (p == VK_NULL_HANDLE)
    return;
  Buf& b = s.slots[s.slot];
  s.slot = (s.slot + 1) % kSlots;
  std::memcpy(b.p, s.geo.v.data(), vBytes);
  std::memcpy(static_cast<uint8_t*>(b.p) + kIndexAt, s.geo.i.data(), iBytes);
  VkRenderingAttachmentInfo att{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
  att.imageView = t.view, att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
  ri.renderArea = {{0, 0}, t.extent}, ri.layerCount = 1, ri.colorAttachmentCount = 1, ri.pColorAttachments = &att;
  vkCmdBeginRendering(cmd, &ri);
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
  vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, 0, 1, &s.set, 0, nullptr);
  const VkDeviceSize zero = 0;
  vkCmdBindVertexBuffers(cmd, 0, 1, &b.b, &zero);
  vkCmdBindIndexBuffer(cmd, b.b, kIndexAt, VK_INDEX_TYPE_UINT16);
  const VkViewport vp{0.f, 0.f, static_cast<float>(fbW), static_cast<float>(fbH), 0.f, 1.f};
  swapchain::fns().vkCmdSetViewport(cmd, 0, 1, &vp);
  const float pc[4] = {2.0f / k.width, 2.0f / k.height, -1.0f, -1.0f};
  vkCmdPushConstants(cmd, s.layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof pc, pc);
  const VkRect2D scissor{{0, 0}, {static_cast<uint32_t>(fbW), static_cast<uint32_t>(fbH)}};
  swapchain::fns().vkCmdSetScissor(cmd, 0, 1, &scissor);
  vkCmdDrawIndexed(cmd, static_cast<uint32_t>(s.geo.i.size()), 1, 0, 0, 0);
  vkCmdEndRendering(cmd);
}

bool upload_atlas(const Dev& d, const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h) {
  s.atlas = image(d, VK_FORMAT_R8G8B8A8_UNORM, w, h, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
  Buf up = host_buffer(d, rgba.size());
  std::memcpy(up.p, rgba.data(), rgba.size());
  if (s.commands.pool == VK_NULL_HANDLE)
    s.commands = make_commands(d, "the preparing screen's ring (its atlas upload, waited)");
  VkCommandBuffer cb = begin(d, s.commands);
  barrier(cb, s.atlas.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  VkBufferImageCopy r{};
  r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, r.imageExtent = {w, h, 1};
  vkCmdCopyBufferToImage(cb, up.b, s.atlas.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
  barrier(cb, s.atlas.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  submit_wait(d, s.commands, cb);
  destroy(d, up);
  return true;
}
}  // namespace

void start() noexcept {
  if (s.on)
    return;
  const Dev& d = device();  // (the backend's device: made here when this is its first use)
  if (d.dev == VK_NULL_HANDLE)
    return;
  s.dev = &d;
  uint32_t w = 0, h = 0;
  std::vector<uint8_t> atlas;
  const char* font = std::getenv("AURORA_PREPARE_FONT");
  if (font != nullptr && font[0] != '\0')
    atlas = rasterize(font, w, h);
  s.words = !atlas.empty();
  if (font != nullptr && font[0] != '\0')
    std::fprintf(stderr, "[aurora] the preparing screen's font %s: %s\n", font, s.words ? "loaded" : "NOT read (the ring without words)");
  if (!s.words) {  // (the ring alone: an atlas of the white block only)
    w = h = 4;
    atlas.assign(static_cast<size_t>(w) * h * 4, 255);
    g_white[0] = g_white[1] = 2.5f / 4.f;
  }
  std::string err;
  const auto vs = spirv_of(kVS, Stage::Vertex, err), fs = spirv_of(kFS, Stage::Fragment, err);
  if (vs.empty() || fs.empty()) {
    std::fprintf(stderr, "[vk-ring] the shaders did not compile: %s: no ring\n", err.c_str());
    return;
  }
  s.vs = module_of(d, vs), s.fs = module_of(d, fs);
  const VkDescriptorSetLayoutBinding sb{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
  VkDescriptorSetLayoutCreateInfo sc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  sc.bindingCount = 1, sc.pBindings = &sb;
  vkCreateDescriptorSetLayout(d.dev, &sc, nullptr, &s.setLayout);
  const VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(float) * 4};
  VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  lc.setLayoutCount = 1, lc.pSetLayouts = &s.setLayout, lc.pushConstantRangeCount = 1, lc.pPushConstantRanges = &pcr;
  vkCreatePipelineLayout(d.dev, &lc, nullptr, &s.layout);
  // the pipelines first, for every target the tail hands (the 8-bit window formats; HDR10's float picture)
  for (const VkFormat f : {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R16G16B16A16_SFLOAT})
    make_pipeline(f);
  upload_atlas(d, atlas, w, h);
  s.sampler = make_sampler(d, VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
  const VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
  VkDescriptorPoolCreateInfo pc{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  pc.maxSets = 1, pc.poolSizeCount = 1, pc.pPoolSizes = &ps;
  vkCreateDescriptorPool(d.dev, &pc, nullptr, &s.pool);
  VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  ai.descriptorPool = s.pool, ai.descriptorSetCount = 1, ai.pSetLayouts = &s.setLayout;
  vkAllocateDescriptorSets(d.dev, &ai, &s.set);
  const VkDescriptorImageInfo ii{s.sampler, s.atlas.v, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
  VkWriteDescriptorSet wr{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  wr.dstSet = s.set, wr.dstBinding = 0, wr.descriptorCount = 1, wr.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, wr.pImageInfo = &ii;
  vkUpdateDescriptorSets(d.dev, 1, &wr, 0, nullptr);
  for (auto& b : s.slots)
    b = mapped_buffer(d, kSlotBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
  s.on = true;
  tail::set_draw_over(draw_over, nullptr);
  std::fprintf(stderr, "[vk-ring] the preparing ring's pass: %zu pipelines made at start, atlas %ux%u (%zu letters)\n", s.pipes.size(), w, h,
               g_glyphs.size());
}

bool device_made() noexcept { return device().dev != VK_NULL_HANDLE; }
bool has_words() noexcept { return s.words; }

void set(const Look& look) noexcept { s.look = look; }
bool showing() noexcept { return s.on && s.look.on; }

void stop() noexcept {
  if (!s.on)
    return;
  tail::set_draw_over(nullptr, nullptr);
  const Dev& d = *s.dev;
  device_wait_idle(d);
  for (auto& b : s.slots)
    destroy(d, b);
  for (auto& p : s.pipes)
    if (p.p != VK_NULL_HANDLE)
      vkDestroyPipeline(d.dev, p.p, nullptr);
  s.pipes.clear();
  vkDestroyDescriptorPool(d.dev, s.pool, nullptr);
  vkDestroySampler(d.dev, s.sampler, nullptr);
  destroy(d, s.atlas);
  vkDestroyPipelineLayout(d.dev, s.layout, nullptr);
  vkDestroyDescriptorSetLayout(d.dev, s.setLayout, nullptr);
  vkDestroyShaderModule(d.dev, s.vs, nullptr);
  vkDestroyShaderModule(d.dev, s.fs, nullptr);
  s = State{};
}
}  // namespace aurora::vk::ring
