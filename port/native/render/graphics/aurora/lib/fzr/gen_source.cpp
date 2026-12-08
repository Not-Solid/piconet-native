// THE GENERATOR's TEXT (fzr9-move1 moved it here from lib/gx/shader.cpp; render1-vk20, step C: it writes GLSL itself, the one
// language the Vulkan side compiles, for no other language on the way). build_shader_source writes a form's text from the
// ShaderConfig it is given and reads no GX state. Every config it is given is a FAMILY's (form_key.hpp canon: the draw's
// structure is the record's Program, read where a GX text had literals) with a generated form (gx.hpp GenForm: the values from
// the draw's record): no other text is written. The text is GLSL's top-level declarations and two entries, fzr_vs / fzr_fs;
// fzr::text::stages (text.hpp) makes each stage's source of what its entry reaches.
#include "../gfx/hash.hpp"
#include "../gfx/types.hpp"

#include "../internal.hpp"
#include "../screen/screen.hpp"
#include "../gx/gx.hpp"
#include "../gx/gbuffer.hpp"
#include "../gx/rt_parked.hpp"  // (ray tracing parked: was rt_capture.hpp)
#include "../gx/shader_info.hpp"
#include "gen.hpp"       // (imm9: kAskOwnMark)
#include "form_key.hpp"  // (the families)
#include "uber.hpp"      // (the families: the Program's size)

#include <cstdlib>
#include <dolphin/gx/GXEnum.h>

#include <string_view>
#include <unordered_map>
#include <cctype>
#include <utility>


namespace aurora::gx {
// The raw picture's lighting (no clamp: AURORA_LOOK_RAW=1) by the key itself, never by the look now: a pipeline of the rays' look is
// made ahead while they are off, and the plain one's while they are on (rt_rays.hpp). With the cards (AURORA_RT_CARDS, which ask for
// the raw picture) every key of that look carries a card range and no plain key does; without them, the switch as it is now.
static thread_local bool t_raw = false;
// (render1-vk61, GenForm::VertexIn) the form being written reads its attributes from the baked stream (gpu-1 piece 2: pulled)
static thread_local bool t_vin = false;
// (the families) V word k of the draw's Program (uber.hpp: word kV + k) in the vertex stage's `fam_V` (vec4 17-24 of `prog`)
static std::string fam_vw(u32 k) { return fmt::format("fam_V[{}u][{}u]", k / 4u, k % 4u); }
static bool raw_of(const ShaderConfig& config) noexcept {
  return config.cardRange != 0 || (!look::rays().cards && screen::raw_picture());
}
using namespace fmt::literals;
using namespace std::string_literals;
using namespace std::string_view_literals;

namespace {
constexpr bool is_emboss_texgen(GXTexGenType type) noexcept { return type >= GX_TG_BUMP0 && type <= GX_TG_BUMP7; }

// an attribute's local in the vertex stage, or its default where the draw sends none
std::string vtx_attr(const ShaderConfig& config, GXAttr attr) {
  if (config.attrs[attr].attrType == GX_NONE) {
    if (attr == GX_VA_PNMTXIDX)
      return "imm.current_pnmtx";
    if (attr == GX_VA_NRM)
      return "vec3(1.0, 0.0, 0.0)";
    if (attr == GX_VA_CLR0 || attr == GX_VA_CLR1)
      return "vec4(0.0, 0.0, 0.0, 0.0)";
    if (attr >= GX_VA_TEX0 && attr <= GX_VA_TEX7)
      return "vec2(0.0, 0.0)";  // (a coordinate generated from one the draw does not send: zero, as the emulator reads it)
    invalid_gx_value("unmapped vertex attribute", static_cast<unsigned>(underlying(attr)), "zero");
    return "0.0";
  }
  if (attr == GX_VA_POS)
    return "in_pos";
  if (attr == GX_VA_NRM)
    return "in_nrm";
  if (attr == GX_VA_CLR0 || attr == GX_VA_CLR1)
    return fmt::format("in_clr{}", attr - GX_VA_CLR0);
  if (attr >= GX_VA_TEX0 && attr <= GX_VA_TEX7)
    return fmt::format("in_tex{}_uv", attr - GX_VA_TEX0);
  if (attr == GX_VA_PNMTXIDX)
    return "in_pnmtxidx";
  if (attr >= GX_VA_TEX0MTXIDX && attr <= GX_VA_TEX7MTXIDX)
    return fmt::format("in_texmtxidx{}", attr - GX_VA_TEX0MTXIDX);
  invalid_gx_value("vertex attribute", static_cast<unsigned>(underlying(attr)), "zero");
  return "0.0";
}
std::string_view attr_type(GXAttr attr) noexcept {
  if (attr == GX_VA_POS || attr == GX_VA_NRM)
    return "vec3";
  if (attr == GX_VA_CLR0 || attr == GX_VA_CLR1)
    return "vec4";
  if (attr >= GX_VA_TEX0 && attr <= GX_VA_TEX7)
    return "vec2";
  return "uint";  // (the matrix indices)
}
// an attribute by the Program's V word 1 + attr (its form: direct or through its array, its type and count)
std::string attr_load(const ShaderConfig& config, GXAttr attr, std::string_view vidx) {
  if (config.attrs[attr].attrType == GX_NONE)
    return vtx_attr(config, attr);
  const std::string w = fam_vw(1u + attr);
  if (t_vin) {  // (render1-vk61: THE BAKED STREAM's inputs, vertex_helpers_in; the V word still says the attribute's form)
    if (attr == GX_VA_PNMTXIDX)
      return fmt::format("(fam_vin_u8({}, fzr_a_idx.x & 255u, imm.current_pnmtx * 3u) / 3u)", w);
    if (attr >= GX_VA_TEX0MTXIDX && attr <= GX_VA_TEX7MTXIDX) {
      const u32 b = attr - GX_VA_PNMTXIDX;  // (byte b of the matrix indices' 12: PNMTXIDX 0, TEXnMTXIDX n + 1)
      return fmt::format("fam_vin_u8({}, bitfieldExtract(fzr_a_idx[{}u], {}, 8), 0u)", w, b / 4u, 8u * (b % 4u));
    }
    if (attr == GX_VA_POS)
      return fmt::format("fam_vin({}, fzr_a_pos, vec4(0.0)).xyz", w);
    if (attr == GX_VA_NRM)
      return fmt::format("fam_vin({}, fzr_a_nrm, vec4(1.0, 0.0, 0.0, 0.0)).xyz", w);
    if (attr == GX_VA_CLR0 || attr == GX_VA_CLR1)
      return fmt::format("fam_vin_clr({}, fzr_a_clr{})", w, attr - GX_VA_CLR0);
    return fmt::format("fam_vin({}, vec3(fzr_a_tex{}, 0.0), vec4(0.0)).xy", w, attr - GX_VA_TEX0);
  }
  if (attr == GX_VA_PNMTXIDX)
    return fmt::format("(fam_u8({}, {}, fam_stride, imm.current_pnmtx * 3u) / 3u)", w, vidx);
  if (attr >= GX_VA_TEX0MTXIDX && attr <= GX_VA_TEX7MTXIDX)
    return fmt::format("fam_u8({}, {}, fam_stride, 0u)", w, vidx);
  const auto ld = [&](u32 kind, std::string_view d) {
    return fmt::format("fam_load({}, {}u, {}, fam_stride, 0u, 0u, {}u, {})", w, u32{attr}, vidx, kind, d);
  };
  if (attr == GX_VA_POS)
    return ld(0, "vec4(0.0)") + ".xyz";
  if (attr == GX_VA_NRM)
    return ld(0, "vec4(1.0, 0.0, 0.0, 0.0)") + ".xyz";
  if (attr == GX_VA_CLR0 || attr == GX_VA_CLR1)
    return ld(1, "vec4(0.0)");
  return ld(0, "vec4(0.0)") + ".xy";
}
// the binormal (1) / tangent (2) of the draw's normal: zero where it is no NBT or the draw sends none
std::string attr_load_nbt(const ShaderConfig& config, u32 slice, std::string_view vidx) {
  if (config.attrs[GX_VA_NRM].attrType == GX_NONE)
    return "vec3(0.0)";
  if (t_vin)
    return fmt::format("fam_vin_nbt({}, {})", fam_vw(1u + GX_VA_NRM), slice == 1 ? "fzr_a_binrm"sv : "fzr_a_tangent"sv);
  return fmt::format("fam_nbt({}, {}, fam_stride, {}u)", fam_vw(1u + GX_VA_NRM), vidx, slice);
}

// A channel's lighting (colour or alpha). In the vertex stage it writes the varying vout.cc{i} from the vertex's colour; with
// Per-pixel lighting (perFragment, look_keys.hpp per_pixel_applies) the same equation in the fragment stage writes rast{i} from
// the interpolated vertex colour (vin.cc{i}: the vertex stage then passes the colour itself) and the fragment's own mv_pos and
// mv_nrm. The channel's control is the Program's V word 22 (uber.hpp: lit, material / ambient from the vertex, the diffuse and
// attenuation functions), byte `ch`; its registers are the record's (the family's key has them all)
std::string lighting_func(const ShaderConfig& config, const ColorChannelConfig& cc, u8 i, bool alpha, bool perFragment = false) {
  const std::string_view swizzle = alpha ? ".a"sv : ""sv;
  const std::string outVar = perFragment ? fmt::format("rast{}", i) : fmt::format("vout.cc{}", i);
  const std::string vtxColour = perFragment ? fmt::format("vin.cc{}", i) : vtx_attr(config, static_cast<GXAttr>(GX_VA_CLR0 + i));
  const u32 ch = i + (alpha ? 2u : 0u);
  const std::string reg = fmt::format("ubuf.cc{}{}", i, alpha ? "a"sv : ""sv);
  if (!cc.lightingEnabled)
    return fmt::format("\n    {{ uint fam_fb = (fam_v22 >> {0}u) & 255u; {1}{2} = ((fam_fb & 2u) != 0u ? {4} : {3}_mat){2}; }}", 8u * ch,
                       outVar, swizzle, reg, vtxColour);
  return fmt::format(R"""(
    {{
      uint fam_fb = (fam_v22 >> {0}u) & 255u;
      vec4 fam_mat = (fam_fb & 2u) != 0u ? {2} : {1}_mat;
      if ((fam_fb & 1u) == 0u) {{
        {3}{4} = fam_mat{4};
      }} else {{
        uint fam_df = (fam_fb >> 3u) & 3u;
        uint fam_af = (fam_fb >> 5u) & 3u;
        vec4 lighting = (fam_fb & 4u) != 0u ? {2} : {1}_amb;
        for (uint li = 0u; li < {5}u; li++) {{
          if ((ubuf.lightState{6}{7} & (1u << li)) == 0u) {{ continue; }}
          Light light = ubuf.lights[li];
          vec3 ldir = light.pos - {8};
          float dist2 = dot(ldir, ldir);
          float dist = sqrt(dist2);
          ldir = ldir / dist;
          float attn = 1.0;
          if (fam_af == 1u) {{
            float cosine = max(0.0, dot(ldir, light.dir));
            float cos_attn = dot(light.cos_att, vec3(1.0, cosine, cosine * cosine));
            float dist_attn = dot(light.dist_att, vec3(1.0, dist, dist2));
            attn = max(0.0, cos_attn / dist_attn);
          }} else if (fam_af == 0u) {{
            attn = dot({9}, ldir) >= 0.0 ? max(0.0, dot({9}, light.dir)) : 0.0;
            float cos_attn = dot(light.cos_att, vec3(1.0, attn, attn * attn));
            float dist_attn = fam_df != 0u ? max(0.0, dot(normalize(light.dist_att), vec3(1.0, attn, attn * attn)))
                                           : max(0.0, dot(light.dist_att, vec3(1.0, attn, attn * attn)));
            attn = max(0.0, cos_attn / dist_attn);
          }}
          float diff = 1.0;
          if (fam_df == 1u) {{ diff = dot(ldir, {9}); }} else if (fam_df == 2u) {{ diff = max(0.0, dot(ldir, {9})); }}
          lighting = lighting + (attn * diff * light.color);
        }}
        {3}{4} = (fam_mat * {10}){4};
      }}
    }})""", 8u * ch, reg, vtxColour, outVar, swizzle, GX::MaxLights, i, alpha ? "a"sv : ""sv, "mv_pos"sv, "mv_nrm"sv,
                     t_raw ? "max(lighting, vec4(0.0))"sv : "clamp(lighting, vec4(0.0), vec4(1.0))"sv);
}

// ---- THE RECORD (gx.hpp GenForm): the members of the GX uniform block a form reads, in build_uniform's order ----
// A member's type is GLSL's; `count` 0 a single value, else an array. Its place in the block: GLSL's std140 rules, which are
// build_uniform's (16-byte aligned vec4s and matrices, 8-byte vec2s, 4-byte scalars; arrays of 16-byte elements only)
struct Member {
  std::string name;
  std::string_view type;
  u32 count = 0, at = 0;
  u32 align = 0, size = 0;
};
void member_size(Member& m) noexcept {
  const std::string_view t = m.type;
  if (t == "float"sv || t == "uint"sv)
    m.align = 4, m.size = 4;
  else if (t == "vec2"sv)
    m.align = 8, m.size = 8;
  else if (t == "vec4"sv || t == "uvec4"sv)
    m.align = 16, m.size = 16;
  else if (t == "mat4"sv)
    m.align = 16, m.size = 64;
  else if (t == "mat3x4"sv)
    m.align = 16, m.size = 48;
  else if (t == "mat2x4"sv)
    m.align = 16, m.size = 32;
  else if (t == "Light"sv || t == "Fog"sv)
    m.align = 16, m.size = 80;
}
// a 16-byte-aligned member's value from the record's vec4s; `k`: a GLSL expression of its first vec4's index
std::string gen_value(std::string_view t, const std::string& k) {
  const auto r = [&](u32 i) { return i == 0 ? fmt::format("gen_rd({})", k) : fmt::format("gen_rd({} + {}u)", k, i); };
  if (t == "vec4"sv)
    return r(0);
  if (t == "uvec4"sv)
    return fmt::format("floatBitsToUint({})", r(0));
  if (t == "mat4"sv)
    return fmt::format("mat4({}, {}, {}, {})", r(0), r(1), r(2), r(3));
  if (t == "mat3x4"sv)
    return fmt::format("mat3x4({}, {}, {})", r(0), r(1), r(2));
  if (t == "mat2x4"sv)
    return fmt::format("mat2x4({}, {})", r(0), r(1));
  if (t == "Light"sv)
    return fmt::format("Light({}.xyz, {}.xyz, {}, {}.xyz, {}.xyz)", r(0), r(1), r(2), r(3), r(4));
  if (t == "Fog"sv)
    return fmt::format("Fog({0}, {1}.x, {1}.y, {1}.z, {1}.w, vec4[3]({2}, {3}, {4}))", r(0), r(1), r(2), r(3), r(4));
  return {};
}
// how the text reads an array member: by the draw's current matrix (`[in_pnmtxidx]`), by constant indices, or by anything else
// (per vertex: `dynamic`)
struct GenUse {
  bool cur = false, dynamic = false;
  u64 consts = 0;
};
using GenUses = std::unordered_map<std::string, GenUse>;
// `ubuf.NAME` -> `ub_NAME()`; an array member's `ubuf.NAME[i]` -> `ub_NAME(i)`: the record's accessors
std::string gen_reads(std::string_view in, const std::unordered_map<std::string, bool>& members, GenForm& gen, GenUses& uses) {
  std::string out;
  out.reserve(in.size() + 64);
  size_t at = 0;
  for (;;) {
    const size_t f = in.find("ubuf."sv, at);
    if (f == std::string_view::npos) {
      out.append(in.substr(at));
      break;
    }
    out.append(in.substr(at, f - at));
    size_t e = f + 5;
    while (e < in.size() && (std::isalnum(static_cast<unsigned char>(in[e])) != 0 || in[e] == '_'))
      ++e;
    const std::string name{in.substr(f + 5, e - f - 5)};
    const auto it = members.find(name);
    if (it == members.end()) {
      gen.flags |= GenForm::Layout;
      out.append(in.substr(f, e - f));
      at = e;
      continue;
    }
    out += "ub_" + name;
    if (it->second && e < in.size() && in[e] == '[') {
      int depth = 0;
      size_t c = e;
      for (; c < in.size(); ++c) {
        if (in[c] == '[')
          ++depth;
        else if (in[c] == ']' && --depth == 0)
          break;
      }
      std::string_view inner = in.substr(e + 1, c - e - 1);
      {
        auto& u = uses[name];
        std::string_view d = inner;
        if (!d.empty() && d.back() == 'u')
          d.remove_suffix(1);
        u64 v = 0;
        bool digits = !d.empty() && d.size() <= 2;
        for (const char ch : d) {
          digits = digits && ch >= '0' && ch <= '9';
          v = v * 10 + static_cast<u64>(ch - '0');
        }
        if (inner == "in_pnmtxidx"sv)
          u.cur = true;
        else if (digits && v < 64)
          u.consts |= 1ull << v;
        else
          u.dynamic = true;
      }
      out += "(" + gen_reads(inner, members, gen, uses) + ")";
      at = std::min(c + 1, in.size());
    } else {
      if (it->second)
        gen.flags |= GenForm::Layout;  // (an array read whole: the generator has none)
      out += "()";
      at = e;
    }
  }
  return out;
}

// ---- THE FAMILIES' TEXT (render1 step 10 item 2; fzr/form_key.hpp; lane C's F3: render1/step10-s10z.md) ----
// One text a family: the Program's words (uber.hpp's layout) are the record's `prog` member, read where the GX text had its
// literals. The stages run to the draw's stage count (w0), each stage's swaps, konst selects, coordinate, map, channel and
// indirect form read from its C / D words; the texture of a stage is sampled by its map only where the C word's sample bit is
// set. The vertex side: the attributes' forms (V words 1-21), the channels (V22) and the texgens (V23-30) as data.

// THE VERTEX COLOUR's decode by its V word (every GX colour format), from its first bytes as the list holds them (le false)
constexpr std::string_view kFamClr = R"(vec4 fam_clr(uvec3 r, uint w, bool le) {
  uint ct = (w >> 10u) & 7u;
  if (ct == 0u || ct == 3u) {
    uint v = bswap16(r.x & 0xFFFFu, le);
    if (ct == 0u) {
      return vec4(float((v >> 11u) & 0x1Fu) / float(0x1Fu), float((v >> 5u) & 0x3Fu) / float(0x3Fu), float(v & 0x1Fu) / float(0x1Fu), 1.0);
    }
    return vec4(float((v >> 12u) & 0x0Fu) / float(0x0Fu), float((v >> 8u) & 0x0Fu) / float(0x0Fu), float((v >> 4u) & 0x0Fu) / float(0x0Fu),
                float(v & 0x0Fu) / float(0x0Fu));
  }
  if (ct == 4u) {
    uint raw = r.x & 0x00FFFFFFu;
    uint v = le ? raw : (((raw & 0x0000FFu) << 16u) | (raw & 0x00FF00u) | ((raw & 0xFF0000u) >> 16u));
    return vec4(float((v >> 18u) & 0x3Fu) / float(0x3Fu), float((v >> 12u) & 0x3Fu) / float(0x3Fu), float((v >> 6u) & 0x3Fu) / float(0x3Fu),
                float(v & 0x3Fu) / float(0x3Fu));
  }
  uvec4 u = uvec4(bitfieldExtract(r.x, 0, 8), bitfieldExtract(r.x, 8, 8), bitfieldExtract(r.x, 16, 8), bitfieldExtract(r.x, 24, 8));
  if (ct <= 2u) { return vec4(float(u.x), float(u.y), float(u.z), 255.0) / 255.0; }
  return vec4(u) / 255.0;
}
)";
// THE VERTEX STAGE's helpers. THE ATTRIBUTE's BYTES: its four words read ONCE (from the vertex, ar false, or from its array, ar
// true) and turned to its first byte (an attribute is 12 bytes at most), then its form decoded from those registers, every
// component in its own place. load_word's guard (a word past the buffer reads 0) discourages storage-buffer optimisations some
// drivers got wrong. `arrays`: the head binds `abuf` (GenForm::OwnArrays); else the arrays are read from `vbuf`
std::string vertex_helpers(bool arrays) {
  std::string s = R"(uint load_word_v(uint i) {
  if (i < uint(vbuf.length())) { return vbuf[i]; }
  return 0u;
}
)";
  if (arrays)
    s += R"(uint load_word_a(uint i) {
  if (i < uint(abuf.length())) { return abuf[i]; }
  return 0u;
}
)";
  s += R"(uint bswap32(uint v, bool le) {
  if (le) { return v; }
  return ((v & 0x000000FFu) << 24u) | ((v & 0x0000FF00u) << 8u) | ((v & 0x00FF0000u) >> 8u) | ((v & 0xFF000000u) >> 24u);
}
uint bswap16(uint v, bool le) { return le ? v : (((v & 0xFFu) << 8u) | (v >> 8u)); }
uint load_u8(uint byte_off) {
  uint word = load_word_v(byte_off / 4u);
  uint shift = (byte_off & 3u) * 8u;
  return (word >> shift) & 0xFFu;
}
uint load_u16(uint byte_off, bool le) {
  uint word_idx = byte_off >> 2u;
  uint sub = byte_off & 3u;
  uint word = load_word_v(word_idx);
  if (sub <= 2u) { return bswap16(bitfieldExtract(word, int(sub * 8u), 16), le); }
  uint next = load_word_v(word_idx + 1u);
  return bswap16(bitfieldExtract(word, 24, 8) | (bitfieldExtract(next, 0, 8) << 8u), le);
}
)";
  s += arrays ? "uint fam_word(bool ar, uint i) {\n  if (ar) { return load_word_a(i); }\n  return load_word_v(i);\n}\n"
              : "uint fam_word(bool ar, uint i) { return load_word_v(i); }\n";
  s += R"(uvec3 fam_bytes(bool ar, uint b) {
  uint wi = b >> 2u;
  uvec4 q = uvec4(fam_word(ar, wi), fam_word(ar, wi + 1u), fam_word(ar, wi + 2u), fam_word(ar, wi + 3u));
  uint s = (b & 3u) * 8u;
  if (s == 0u) { return q.xyz; }
  return (q.xyz >> uvec3(s)) | (q.yzw << uvec3(32u - s));
}
vec4 fam_vec(uvec3 r, uint w, bool le, vec4 d) {
  uint ct = (w >> 10u) & 7u;
  if (ct == 5u) { return unpackUnorm4x8(r.x); }
  uint cnt = (w >> 13u) & 15u;
  float sc = 1.0 / float(1u << ((w >> 17u) & 31u));
  vec3 v = vec3(0.0);
  if (ct <= 1u) {
    uvec3 u = uvec3(bitfieldExtract(r.x, 0, 8), bitfieldExtract(r.x, 8, 8), bitfieldExtract(r.x, 16, 8));
    v = (ct == 1u ? vec3((ivec3(u) << uvec3(24u)) >> uvec3(24u)) : vec3(u)) * sc;
  } else if (ct <= 3u) {
    uvec3 u = uvec3(bswap16(r.x & 0xFFFFu, le), bswap16(r.x >> 16u, le), bswap16(r.y & 0xFFFFu, le));
    v = (ct == 3u ? vec3(ivec3(u << uvec3(16u)) >> uvec3(16u)) : vec3(u)) * sc;
  } else {
    v = uintBitsToFloat(uvec3(bswap32(r.x, le), bswap32(r.y, le), bswap32(r.z, le)));
  }
  vec4 o = d;
  o.x = v.x;
  o.y = cnt >= 2u ? v.y : 0.0;
  o.z = cnt >= 3u ? v.z : 0.0;
  return o;
}
)";
  s += kFamClr;
  s += R"(uint fam_astart(uint k) {
  uvec4 v = k >= 8u ? imm.array_start2 : (k >= 4u ? imm.array_start1 : imm.array_start0);
  return v[k & 3u];
}
vec4 fam_load(uint w, uint a, uint vidx, uint stride, uint extra, uint within, uint kind, vec4 d) {
  uint t = w & 3u;
  if (t == 0u) { return d; }
  uint at = imm.vtx_start + vidx * stride + ((w >> 2u) & 255u);
  bool le = false;
  if (t != 1u) {
    uint i = t == 2u ? load_u8(at + extra) : load_u16(at + extra, false);
    at = fam_astart(a - 9u) + i * ((w >> 23u) & 255u);
    le = ((w >> 22u) & 1u) != 0u;
  }
  uvec3 r = fam_bytes(t != 1u, at + within);
  if (kind == 1u) { return fam_clr(r, w, le); }
  return fam_vec(r, w, le, d);
}
uint fam_u8(uint w, uint vidx, uint stride, uint d) {
  if ((w & 3u) == 0u) { return d; }
  return load_u8(imm.vtx_start + vidx * stride + ((w >> 2u) & 255u));
}
vec3 fam_nbt(uint w, uint vidx, uint stride, uint slice) {
  if ((w & 3u) == 0u || ((w >> 13u) & 15u) != 9u) { return vec3(0.0); }
  uint ct = (w >> 10u) & 7u;
  uint cs = ct >= 4u ? 4u : (ct >= 2u ? 2u : 1u);
  uint t = w & 3u;
  uint extra = (w >> 31u) != 0u && t >= 2u ? (t == 2u ? slice : slice * 2u) : 0u;
  return fam_load((w & ~(15u << 13u)) | (3u << 13u), 10u, vidx, stride, extra, slice * 3u * cs, 0u, vec4(0.0)).xyz;
}
)";
  return s;
}
// (render1-vk61) THE BAKED STREAM's helpers (GenForm::VertexIn; fzr geom.hpp "THE BAKED VERTICES"): the attribute's components
// as the list holds them (an integer one as its value, a float one as itself), then the storage decode's own arithmetic from the
// V word: none -> the default, the fraction bits' scale for an integer type, the count's zeroes; a colour from its bytes by
// fam_clr; a matrix index as its byte. (gpu-1 piece 2) PULLED FROM STORAGE, no vertex input: the 15 inputs (0 position, 1 normal,
// 2 binormal, 3 tangent, 4 / 5 the colours' bytes (a u32 each), 6-13 the coordinates, 14 the matrix indices' 12 bytes) are read
// from `vbuf` by the layout's descriptor (geom.hpp: its byte place is the record's head word 0), each integer turned into its
// value as a float as the SCALED fetch did, a missing component 0 (the 4th 1)
std::string vertex_helpers_in() {
  std::string s = R"(uint load_word_v(uint i) {
  if (i < uint(vbuf.length())) { return vbuf[i]; }
  return 0u;
}
uint fzr_vlay = 0u;
uint fzr_vbase = 0u;
void fzr_vin_at(uint vidx, uint lay) {
  fzr_vlay = lay >> 2u;
  fzr_vbase = vidx * (load_word_v(fzr_vlay) & 0xFFFFu);
}
uint fzr_vin_e(uint loc) {
  return bitfieldExtract(load_word_v(fzr_vlay + ((loc + 1u) >> 1u)), int(16u * ((loc + 1u) & 1u)), 16);
}
vec4 fzr_vin_f(uint loc) {
  uint e = fzr_vin_e(loc);
  uint f = e >> 8u;
  uint a = (fzr_vbase + (e & 255u)) >> 2u;
  uint x = load_word_v(a);
  if (f <= 3u) {
    uint y = f >= 2u ? load_word_v(a + 1u) : 0u;
    uint z = f >= 3u ? load_word_v(a + 2u) : 0u;
    return vec4(uintBitsToFloat(uvec3(x, y, z)), 1.0);
  }
  if (f <= 5u) {
    uvec4 u = uvec4(x, x >> 8u, x >> 16u, x >> 24u) & 255u;
    return f == 5u ? vec4((ivec4(u) << 24) >> 24) : vec4(u);
  }
  if (f <= 7u) {
    uvec2 u = uvec2(x & 0xFFFFu, x >> 16u);
    return vec4(f == 7u ? vec2((ivec2(u) << 16) >> 16) : vec2(u), 0.0, 1.0);
  }
  uint y = load_word_v(a + 1u);
  uvec4 u = uvec4(x & 0xFFFFu, x >> 16u, y & 0xFFFFu, y >> 16u);
  return f == 9u ? vec4((ivec4(u) << 16) >> 16) : vec4(u);
}
uvec3 fzr_vin_u(uint loc) {
  uint e = fzr_vin_e(loc);
  uint a = (fzr_vbase + (e & 255u)) >> 2u;
  uint x = load_word_v(a);
  if ((e >> 8u) != 11u) { return uvec3(x, 0u, 0u); }
  return uvec3(x, load_word_v(a + 1u), load_word_v(a + 2u));
}
#define fzr_a_pos (fzr_vin_f(0u).xyz)
#define fzr_a_nrm (fzr_vin_f(1u).xyz)
#define fzr_a_binrm (fzr_vin_f(2u).xyz)
#define fzr_a_tangent (fzr_vin_f(3u).xyz)
#define fzr_a_clr0 (fzr_vin_u(4u).x)
#define fzr_a_clr1 (fzr_vin_u(5u).x)
#define fzr_a_idx (fzr_vin_u(14u))
)";
  for (u32 n = 0; n < 8; ++n)
    s += fmt::format("#define fzr_a_tex{} (fzr_vin_f({}u).xy)\n", n, 6u + n);
  s += "uint bswap16(uint v, bool le) { return le ? v : (((v & 0xFFu) << 8u) | (v >> 8u)); }\n";
  s += kFamClr;
  s += R"(vec4 fam_vin(uint w, vec3 v, vec4 d) {
  if ((w & 3u) == 0u) { return d; }
  uint ct = (w >> 10u) & 7u;
  uint cnt = (w >> 13u) & 15u;
  float sc = 1.0 / float(1u << ((w >> 17u) & 31u));
  vec3 x = ct <= 3u ? v * sc : v;
  vec4 o = d;
  o.x = x.x;
  o.y = cnt >= 2u ? x.y : 0.0;
  o.z = cnt >= 3u ? x.z : 0.0;
  return o;
}
vec3 fam_vin_nbt(uint w, vec3 v) {
  if ((w & 3u) == 0u || ((w >> 13u) & 15u) != 9u) { return vec3(0.0); }
  uint ct = (w >> 10u) & 7u;
  float sc = 1.0 / float(1u << ((w >> 17u) & 31u));
  return ct <= 3u ? v * sc : v;
}
vec4 fam_vin_clr(uint w, uint c) {
  if ((w & 3u) == 0u) { return vec4(0.0); }
  return fam_clr(uvec3(c, 0u, 0u), w, false);
}
uint fam_vin_u8(uint w, uint b, uint d) { return (w & 3u) == 0u ? d : b; }
)";
  return s;
}
// THE FRAGMENT STAGE's helpers: the TEV's 8-bit wrap, the register / component / swap selects, the compare ops, the indirect wrap,
// the alpha compare
constexpr std::string_view kFragmentHelpers = R"(float tev_overflow_f32(float x) {
  float byte_space = x * 255.0;
  return (byte_space - floor(byte_space / 256.0) * 256.0) / 255.0;
}
vec3 tev_overflow_vec3f(vec3 x) {
  vec3 byte_space = x * 255.0;
  return (byte_space - floor(byte_space / 256.0) * 256.0) / 255.0;
}
vec4 f_reg(vec4 r0, vec4 r1, vec4 r2, vec4 r3, uint i) { return (i & 2u) != 0u ? ((i & 1u) != 0u ? r3 : r2) : ((i & 1u) != 0u ? r1 : r0); }
float f_comp(vec4 v, uint i) { return (i & 2u) != 0u ? ((i & 1u) != 0u ? v.w : v.z) : ((i & 1u) != 0u ? v.y : v.x); }
vec4 f_sw(vec4 v, uint t) { return vec4(f_comp(v, t & 3u), f_comp(v, (t >> 2u) & 3u), f_comp(v, (t >> 4u) & 3u), f_comp(v, (t >> 6u) & 3u)); }
bvec3 f_ccmp(uint op, vec3 a, vec3 b) {
  switch (op) {
    case 8u: return bvec3(roundEven(a.r * 255.0) > roundEven(b.r * 255.0));
    case 9u: return bvec3(roundEven(a.r * 255.0) == roundEven(b.r * 255.0));
    case 10u: return bvec3(roundEven(dot(a.rg * 255.0, vec2(1.0, 256.0))) > roundEven(dot(b.rg * 255.0, vec2(1.0, 256.0))));
    case 11u: return bvec3(roundEven(dot(a.rg * 255.0, vec2(1.0, 256.0))) == roundEven(dot(b.rg * 255.0, vec2(1.0, 256.0))));
    case 12u: return bvec3(roundEven(dot(a.rgb * 255.0, vec3(1.0, 256.0, 65536.0))) > roundEven(dot(b.rgb * 255.0, vec3(1.0, 256.0, 65536.0))));
    case 13u: return bvec3(roundEven(dot(a.rgb * 255.0, vec3(1.0, 256.0, 65536.0))) == roundEven(dot(b.rgb * 255.0, vec3(1.0, 256.0, 65536.0))));
    case 14u: return greaterThan(roundEven(a * 255.0), roundEven(b * 255.0));
    default: return equal(roundEven(a * 255.0), roundEven(b * 255.0));
  }
}
float fam_wrap(uint w, float x) {
  if (w == 0u || w > 6u) { return x; }
  if (w == 6u) { return 0.0; }
  float s = float(256u >> (w - 1u));
  return x - s * floor(x / s);
}
bool fam_cmp(uint c, uint a, uint r) {
  switch (c) {
    case 0u: return false;
    case 1u: return a < r;
    case 2u: return a == r;
    case 3u: return a <= r;
    case 4u: return a > r;
    case 5u: return a != r;
    case 6u: return a >= r;
    default: return true;
  }
}
bool fam_pass(uint a, uint w0, uint r0, uint r1) {
  bool p0 = fam_cmp((w0 >> 8u) & 7u, a, r0);
  bool p1 = fam_cmp((w0 >> 13u) & 7u, a, r1);
  switch ((w0 >> 11u) & 3u) {
    case 0u: return p0 && p1;
    case 1u: return p0 || p1;
    case 2u: return p0 != p1;
    default: return p0 == p1;
  }
}
)";

// texgen i of the draw (V word 23 + i): THE TEXGEN BY STRUCTURE: whether the draw has it, its SOURCE and its KIND (a matrix one,
// an emboss, a colour one: form_key family_config) are the text's; its matrix, normalize, post-matrix, the emboss's light and
// source slot stay the Program's (V word 23 + i) and the record's (TgMtx, Data.x, TgPost)
std::string family_texgen(u32 i, const ShaderInfo& info, const ShaderConfig& config) {
  const auto& g = config.tcgs[i];
  if (g.src == GX_MAX_TEXGENSRC)  // (a texgen the draw has not: its defaults)
    return fmt::format("\n    vec4 tc{0} = vec4(0.0, 0.0, 1.0, 1.0);\n    vec3 tc{0}_proj = vec3(0.0, 0.0, 1.0);", i);
  const u32 src = static_cast<u32>(g.src);
  std::string from = "vec4(0.0, 0.0, 1.0, 1.0)";  // (a source with no case: its default)
  const bool nrm = config.attrs[GX_VA_NRM].attrType != GX_NONE;
  if (src == GX_TG_POS)
    from = "vec4(in_pos, 1.0)";
  else if (src == GX_TG_NRM)
    from = fmt::format("vec4({}, 1.0)", vtx_attr(config, GX_VA_NRM));
  else if (src == GX_TG_BINRM)
    from = nrm ? "vec4(in_binrm, 1.0)" : "vec4(vec3(0.0), 1.0)";
  else if (src == GX_TG_TANGENT)
    from = nrm ? "vec4(in_tangent, 1.0)" : "vec4(vec3(0.0), 1.0)";
  else if (src >= GX_TG_TEX0 && src <= GX_TG_TEX7)
    from = fmt::format("vec4({}, 1.0, 1.0)", vtx_attr(config, static_cast<GXAttr>(GX_VA_TEX0 + (src - GX_TG_TEX0))));
  else if (src >= GX_TG_TEXCOORD0 && src <= GX_TG_TEXCOORD6 && src - GX_TG_TEXCOORD0 < i)
    from = fmt::format("tc{}", src - GX_TG_TEXCOORD0);
  else if (src == GX_TG_COLOR0 || src == GX_TG_COLOR1)
    from = src == GX_TG_COLOR0 ? "vout.cc0" : "vout.cc1";
  const std::string post = fmt::format(R"(
      if ((ubuf.gen_data.x & {1}u) != 0u) {{ fam_tmp = normalize(fam_tmp); }}
      tc{0}_proj = vec4(fam_tmp, 1.0) * ubuf.tg{0}_post;)", i, 1u << i);
  std::string body;
  if (is_emboss_texgen(g.type)) {
    // (an emboss: the text with lighting only; its light (the type) and its source slot are the Program's)
    body = fmt::format("\n      vec3 fam_tmp = vec3(tc{}.xy, 1.0);", i) + post;
    if (info.lightingEnabled) {
      std::string embossCases;
      for (u32 n = 0; n < i; ++n)
        embossCases += fmt::format("\n          case {}u: fam_e = tc{}_proj; break;", n, n);
      const std::string b = nrm ? "in_binrm" : "vec3(0.0)", t = nrm ? "in_tangent" : "vec3(0.0)";
      body += fmt::format(R"(
      if (fam_ty >= 2u && fam_ty <= 9u) {{
        vec3 fam_ld = normalize(ubuf.lights[fam_ty - 2u].pos - mv_pos);
        vec3 fam_tn = vec4({2}, 0.0) * ubuf.nrm_mtx[in_pnmtxidx];
        vec3 fam_bn = vec4({3}, 0.0) * ubuf.nrm_mtx[in_pnmtxidx];
        vec3 fam_e = vec3(0.0, 0.0, 1.0);
        switch ((fam_tg{0} >> 24u) & 7u) {{{1}
          default: break;
        }}
        tc{0}_proj = vec3(fam_e.xy + vec2(dot(fam_ld, fam_tn), dot(fam_ld, fam_bn)), 1.0);
      }})", i, embossCases, b, t);
    }
  } else if (g.type == GX_TG_MTX2x4 || g.type == GX_TG_MTX3x4) {
    const bool idx = config.attrs[GX_VA_TEX0MTXIDX + i].attrType != GX_NONE;
    const std::string mtx = idx ? fmt::format("if (((fam_tg{0} >> 9u) & 3u) == 2u) {{ fam_tmp = tc{0} * ubuf.postex_mtx[in_texmtxidx{0} / 3u]; }} "
                                              "else {{ fam_tmp = tc{0} * ubuf.tg{0}_mtx; }}", i)
                                : fmt::format("fam_tmp = tc{0} * ubuf.tg{0}_mtx;", i);
    body = fmt::format(R"(
      vec3 fam_tmp = vec3(tc{0}.xy, 1.0);
      if (fam_ty <= 1u) {{
        {1}
        if (fam_ty == 1u) {{ fam_tmp.z = 1.0; }}
      }})", i, mtx) + post;
  } else {  // (a colour texgen, SRTG: no matrix)
    body = fmt::format("\n      vec3 fam_tmp = vec3(tc{}.xy, 1.0);", i) + post;
  }
  return fmt::format(R"(
    uint fam_tg{0} = {1};
    vec4 tc{0} = vec4(0.0, 0.0, 1.0, 1.0);
    vec3 tc{0}_proj = vec3(0.0, 0.0, 1.0);
    if ((fam_tg{0} >> 31u) != 0u) {{
      uint fam_ty = (fam_tg{0} >> 5u) & 15u;
      tc{0} = {2};{3}
    }})", i, fam_vw(23 + i), from, body);
}
// THE STAGES (F3): the registers, the indirect stages (I words), then one block a stage of the draw's.
// F1io (THE OWNER 11-25, invariant 0: "F1io ONLY"): the TEV program's STAGE COUNT and each stage's INPUTS and OPS are written here
// as code from the key (form_key family_config keeps them: words A and B, uber.hpp's layout), every argument its candidate by
// name, the op's own branch, the overflow wraps and the normalised registers worked out here; the stage's swaps, konst selects,
// map, coordinate, channel and indirect work are the record's Program words (C, D), as every value is.
// (render1-vk101, what-made-it-run.md 10.M) THE STAGE CLAMP's CEILING: a stage's colour clamp caps at white OR AT THE BRIGHTEST
// TEXEL THE DRAW HAS READ SO FAR, whichever is more (`f_top`: 1.0, raised by each stage's colour sample after its swap, the rgb the
// stage reads; an indirect stage's sample is an offset, not light, and does not raise it). A draw's own colour never passes white,
// so a texel above white is a float copy of light already on screen: laid back through a clamped stage it keeps its light. 8-bit
// textures never pass 1.0, so every other draw is as it was. Alpha's clamp and the unclamped range (-4..4) are unchanged
std::string family_stages(const ShaderInfo& info, const ShaderConfig& config) {
  const bool ind = info.usedIndStages.any();
  std::string s = R"(
    // ---- the stages (the families: the Program's words) ----
    uint fam_w0 = ubuf.prog[0u].x;
    uint fam_sws = ubuf.prog[0u].y;
    vec4 prev = (fam_w0 & 16u) != 0u ? ubuf.tevprev : vec4(0.0);
    vec4 tevreg0 = (fam_w0 & 32u) != 0u ? ubuf.tevreg0 : vec4(0.0);
    vec4 tevreg1 = (fam_w0 & 64u) != 0u ? ubuf.tevreg1 : vec4(0.0);
    vec4 tevreg2 = (fam_w0 & 128u) != 0u ? ubuf.tevreg2 : vec4(0.0);
    vec4 f_k0 = ubuf.kcolor0;
    vec4 f_k1 = ubuf.kcolor1;
    vec4 f_k2 = ubuf.kcolor2;
    vec4 f_k3 = ubuf.kcolor3;
    float f_top = 1.0;
    vec2 fam_uvs[8] = vec2[8](tex0_uv, tex1_uv, tex2_uv, tex3_uv, tex4_uv, tex5_uv, tex6_uv, tex7_uv);
    vec4 fam_sbs[8] = vec4[8](ubuf.tex0_size_bias, ubuf.tex1_size_bias, ubuf.tex2_size_bias, ubuf.tex3_size_bias,
                              ubuf.tex4_size_bias, ubuf.tex5_size_bias, ubuf.tex6_size_bias, ubuf.tex7_size_bias);
)";
  if (ind) {
    s += "\n    vec3 fam_ind[4] = vec3[4](vec3(0.0), vec3(0.0), vec3(0.0), vec3(0.0));\n    vec2 fam_tc = vec2(0.0);";
    for (u32 n = 0; n < 4; ++n)
      s += fmt::format(R"(
    {{
      uint fam_I = ubuf.prog[25u][{0}u];
      if (((fam_I >> 14u) & 1u) != 0u) {{
        uint fam_ic = fam_I & 7u;
        uint fam_m = (fam_I >> 3u) & 7u;
        vec2 fam_s = vec2(1.0 / float(1u << ((fam_I >> 6u) & 15u)), 1.0 / float(1u << ((fam_I >> 10u) & 15u)));
        fam_ind[{0}u] = roundEven(255.0 * gen_sample(fam_m, fam_uvs[fam_ic] * ubuf.texcoord_scale[fam_ic].xy * fam_s / fam_sbs[fam_m].xy, fam_sbs[fam_m].z).abg);
      }}
    }})", n);
  }
  const u32 n = std::clamp<u32>(config.tevStageCount, 1u, MaxTevStages);
  static constexpr std::array<std::string_view, 4> reg{"prev", "tevreg0", "tevreg1", "tevreg2"};
  u32 nm = 0;  // bit r: register r's colour is normalised (clamped) so far; 16 << r: its alpha
  u32 lc = 0, la = 0;
  for (u32 k = 0; k < n; ++k) {
    const auto& st = config.tevStages[k];
    const auto uv = [](auto v) { return static_cast<u32>(v); };
    const u32 c4[4] = {uv(st.colorPass.a) & 15u, uv(st.colorPass.b) & 15u, uv(st.colorPass.c) & 15u, uv(st.colorPass.d) & 15u};
    const u32 a4[4] = {uv(st.alphaPass.a) & 7u, uv(st.alphaPass.b) & 7u, uv(st.alphaPass.c) & 7u, uv(st.alphaPass.d) & 7u};
    const u32 cop = uv(st.colorOp.op) & 15u, cbi = uv(st.colorOp.bias) & 3u, csc = uv(st.colorOp.scale) & 3u, clc = uv(st.colorOp.outReg) & 3u;
    const u32 aop = uv(st.alphaOp.op) & 15u, abi = uv(st.alphaOp.bias) & 3u, asc = uv(st.alphaOp.scale) & 3u, ala = uv(st.alphaOp.outReg) & 3u;
    const bool ccl = st.colorOp.clamp, acl = st.alphaOp.clamp;
    bool tex = false, ras = false, kc = false, ka = false;
    for (u32 x : c4)
      tex |= x == 8u || x == 9u, ras |= x == 10u || x == 11u, kc |= x == 14u;
    for (u32 x : a4)
      tex |= x == 4u, ras |= x == 5u, ka |= x == 6u;
    s += fmt::format("\n    {{ // stage {}\n        uvec4 f_S = ubuf.prog[{}u];\n        uint f_C = f_S.z;\n        uint f_D = f_S.w;", k, 1 + k);
    if (tex || ind)
      s += "\n        uint f_map = (f_C >> 4u) & 7u;\n        vec2 f_uv = fam_uvs[f_C & 7u];";
    if (ind)
      s += R"(
        if (((f_D >> 20u) & 1u) != 0u) {
            uint f_fmt = (f_D >> 2u) & 3u;
            uint f_bs = (f_D >> 4u) & 7u;
            uint f_mt = (f_D >> 9u) & 15u;
            bool f_ap = ((f_D >> 19u) & 1u) != 0u;
            bool f_base = ((f_D >> 22u) & 1u) != 0u;
            bool f_simple = f_mt == 0u && !f_ap;
            uint f_tcid = f_C & 7u;
            vec2 f_off = vec2(0.0);
            bool f_hoff = false;
            if (((f_D >> 21u) & 1u) != 0u) {
                vec3 f_ic = fam_ind[f_D & 3u];
                if (f_fmt != 0u) { f_ic = floor(f_ic / float(4u << f_fmt)); }
                if (f_bs != 0u) { f_ic = f_ic + vec3(float(f_bs & 1u), float((f_bs >> 1u) & 1u), float((f_bs >> 2u) & 1u)) * (f_fmt == 0u ? -128.0 : 1.0); }
                if (f_mt >= 1u && f_mt <= 3u) {
                    mat2x4 f_m = ubuf.ind_mtx[f_mt - 1u];
                    f_off = vec2(dot(vec3(f_m[0].xz, f_m[1].x), f_ic), dot(vec3(f_m[0].yw, f_m[1].y), f_ic)) * f_m[1].z;
                    f_hoff = true;
                } else if (f_mt >= 5u && f_mt <= 7u && f_base) {
                    f_off = fam_uvs[f_tcid] * ubuf.texcoord_scale[f_tcid].xy * f_ic.x * ubuf.ind_mtx[f_mt - 5u][1][2] / 256.0;
                    f_hoff = true;
                } else if (f_mt >= 9u && f_mt <= 11u && f_base) {
                    f_off = fam_uvs[f_tcid] * ubuf.texcoord_scale[f_tcid].xy * f_ic.y * ubuf.ind_mtx[f_mt - 9u][1][2] / 256.0;
                    f_hoff = true;
                }
            }
            vec2 f_wr = vec2(0.0);
            if (f_base) {
                f_wr = f_simple ? fam_uvs[f_tcid] : fam_uvs[f_tcid] * ubuf.texcoord_scale[f_tcid].xy;
                f_wr = vec2(fam_wrap((f_D >> 13u) & 7u, f_wr.x), fam_wrap((f_D >> 16u) & 7u, f_wr.y));
            }
            if ((f_base || f_hoff) && (fam_i0 >> 31u) != 0u) {
                vec2 f_fin = (f_base ? f_wr : vec2(0.0)) + (f_hoff ? f_off : vec2(0.0));
                fam_tc = f_ap ? fam_tc + f_fin : f_fin;
                if (((f_C >> 25u) & 1u) != 0u) { f_uv = f_simple ? fam_tc : fam_tc / fam_sbs[f_map].xy; }
            }
        })";
    if (tex)
      s += R"(
        vec3 f_texc = vec3(1.0);
        float f_texa = 1.0;
        if (((f_C >> 25u) & 1u) != 0u) {
            vec4 f_t = f_sw(gen_sample(f_map, f_uv, fam_sbs[f_map].z), (fam_sws >> (8u * ((f_C >> 13u) & 3u))) & 255u);
            f_texc = f_t.rgb;
            f_texa = f_t.a;
            f_top = max(f_top, max(f_texc.r, max(f_texc.g, f_texc.b)));
        })";
    if (ras) {
      s += R"(
        vec3 f_rasc = vec3(0.0);
        float f_rasa = 0.0;
        uint f_ch = (f_C >> 8u) & 7u;
        if (f_ch <= 1u) {
            vec4 f_rs = f_sw(f_ch == 1u ? rast1 : rast0, (fam_sws >> (8u * ((f_C >> 11u) & 3u))) & 255u);
            f_rasc = f_rs.rgb;
            f_rasa = f_rs.a;
        })";
      if (ind)
        s += R"( else if (f_ch >= 3u && ((f_D >> 23u) & 1u) != 0u) {
            vec3 f_bi = fam_ind[f_D & 3u];
            uint f_sel = (f_D >> 7u) & 3u;
            float f_bv = f_sel == 3u ? f_bi.z : (f_sel == 2u ? f_bi.y : f_bi.x);
            uint f_bf = (f_D >> 2u) & 3u;
            float f_ba = float(uint(f_bv) & (f_bf == 2u ? 0xF0u : (f_bf == 1u ? 0xE0u : 0xF8u))) / 255.0;
            if (f_ch == 4u) { f_ba = f_ba * (255.0 / 248.0); }
            f_rasc = vec3(f_ba);
            f_rasa = f_ba;
        })";
    }
    if (kc)
      s += R"(
        uint f_kcs = (f_C >> 15u) & 31u;
        vec4 f_kk = f_reg(f_k0, f_k1, f_k2, f_k3, f_kcs & 3u);
        vec3 f_kc = f_kcs >= 12u ? (f_kcs < 16u ? f_kk.rgb : vec3(f_comp(f_kk, (f_kcs - 16u) >> 2u))) : vec3(float(8u - min(f_kcs, 8u)) / 8.0);)";
    if (ka)
      s += R"(
        uint f_kas = (f_C >> 20u) & 31u;
        float f_ka = f_kas >= 16u ? f_comp(f_reg(f_k0, f_k1, f_k2, f_k3, f_kas & 3u), (f_kas - 16u) >> 2u) : float(8u - min(f_kas, 8u)) / 8.0;)";
    // the candidates (the families' order), each by name; a / b / c wrap where the register is not normalised
    const auto cand = [&](u32 x) -> std::string {
      static constexpr std::array<std::string_view, 16> c{"prev.rgb", "vec3(prev.a)", "tevreg0.rgb", "vec3(tevreg0.a)", "tevreg1.rgb", "vec3(tevreg1.a)",
                                                         "tevreg2.rgb", "vec3(tevreg2.a)", "f_texc", "vec3(f_texa)", "f_rasc", "vec3(f_rasa)",
                                                         "vec3(1.0)", "vec3(0.5)", "f_kc", "vec3(0.0)"};
      return std::string(c[x]);
    };
    const auto acand = [&](u32 x) -> std::string {
      static constexpr std::array<std::string_view, 8> c{"prev.a", "tevreg0.a", "tevreg1.a", "tevreg2.a", "f_texa", "f_rasa", "f_ka", "0.0"};
      return std::string(c[x]);
    };
    const auto ovf3 = [&](u32 x) {
      const bool norm = ((nm >> ((x & 1u) != 0u ? 4u + (x >> 1u) : x >> 1u)) & 1u) != 0u;
      return x < 8u && !norm ? fmt::format("tev_overflow_vec3f({})", cand(x)) : cand(x);
    };
    const auto ovf1 = [&](u32 x) {
      return x < 4u && ((nm >> (4u + x)) & 1u) == 0u ? fmt::format("tev_overflow_f32({})", acand(x)) : acand(x);
    };
    static constexpr std::array<std::string_view, 4> bias{"0.0", "0.5", "-0.5", "0.0"};
    static constexpr std::array<std::string_view, 4> scale{"1.0", "2.0", "4.0", "0.5"};
    s += fmt::format("\n        vec3 f_ca = {};\n        vec3 f_cb = {};\n        vec3 f_cc = {};\n        vec3 f_cd = {};", ovf3(c4[0]), ovf3(c4[1]),
                     ovf3(c4[2]), cand(c4[3]));
    s += fmt::format("\n        float f_aa = {};\n        float f_ab = {};\n        float f_ac = {};\n        float f_ad = {};", ovf1(a4[0]), ovf1(a4[1]),
                     ovf1(a4[2]), acand(a4[3]));
    if (cop < 2u)
      s += fmt::format("\n        vec3 f_cv = {}mix(f_ca, f_cb, f_cc) + f_cd;\n        f_cv = f_cv + {};\n        f_cv = f_cv * {};", cop == 1u ? "-1.0 * " : "",
                       bias[cbi], scale[csc]);
    else
      s += fmt::format("\n        vec3 f_cv = mix(vec3(0.0), f_cc, f_ccmp({}u, f_ca, f_cb)) + f_cd;", cop);
    s += ccl ? "\n        f_cv = clamp(f_cv, vec3(0.0), vec3(f_top));" : "\n        f_cv = clamp(f_cv, vec3(-4.0), vec3(4.0));";
    if (aop < 2u)
      s += fmt::format("\n        float f_av = {}mix(f_aa, f_ab, f_ac) + f_ad;\n        f_av = f_av + {};\n        f_av = f_av * {};", aop == 1u ? "-1.0 * " : "",
                       bias[abi], scale[asc]);
    else if (aop < 14u)
      s += fmt::format("\n        float f_av = (f_ccmp({}u, f_ca, f_cb).x ? f_ac : 0.0) + f_ad;", aop);
    else
      s += fmt::format("\n        float f_av = (roundEven(f_aa * 255.0) {} roundEven(f_ab * 255.0) ? f_ac : 0.0) + f_ad;", aop == 14u ? ">" : "==");
    s += acl ? "\n        f_av = clamp(f_av, 0.0, 1.0);" : "\n        f_av = clamp(f_av, -4.0, 4.0);";
    if (clc == ala)
      s += fmt::format("\n        {} = vec4(f_cv, f_av);", reg[clc]);
    else
      s += fmt::format("\n        {0} = vec4(f_cv, {0}.a);\n        {1} = vec4({1}.rgb, f_av);", reg[clc], reg[ala]);
    s += "\n    }";
    lc = clc, la = ala;
    nm = (nm & ~(1u << lc)) | ((ccl ? 1u : 0u) << lc);
    nm = (nm & ~(16u << la)) | ((acl ? 1u : 0u) << (4u + la));
  }
  s += fmt::format("\n    prev = vec4({}.rgb, {}.a);\n    bool f_pcn = {};\n    bool f_pan = {};", reg[lc], reg[la],
                   ((nm >> lc) & 1u) != 0u ? "true" : "false", ((nm >> (4u + la)) & 1u) != 0u ? "true" : "false");
  return s;
}
}  // namespace

std::string build_shader_source(const ShaderConfig& config, DstAlphaMode dstAlphaMode, uint32_t normalAttachment, uint32_t gbufferAttachment,
                                uint32_t motionAttachment, bool alphaCoverage, GenForm* gen) noexcept {
  if (gen == nullptr || !fzr::form_key::is_family(config))
    return {};  // (every text is a family's generated form: form_key.hpp canon; there is no other)
  t_raw = raw_of(config);
  t_vin = (gen->ask & GenForm::VertexIn) != 0 && config.lineMode == 0;
  const auto info = build_shader_info(config, true);  // (a texgen's colour channel counts as sampled, F1)

  // THE RECORD's MEMBERS (build_uniform's block, in its order) and the text's pieces
  std::vector<Member> ms;
  const auto member = [&](std::string name, std::string_view type, u32 count = 0) { ms.push_back(Member{std::move(name), type, count}); };
  member("render_viewport_size", "vec2");
  member("logical_viewport_size", "vec2");
  std::string vary;  // the vertex stage's outputs, the fragment stage's inputs (one location each, in order)
  std::string vPre, vXfr;        // the vertex stage: the attributes, the position; then the channels, texgens, fog
  std::string fPre, fFn, fRet;   // the fragment stage: its inputs as locals; the stages, fog, tests; its outputs
  std::string fOut;              // the fragment stage's output declarations
  const auto out_var = [&](std::string_view type, std::string_view name) {
    vary += fmt::format("  {} {};\n", type, name);
  };

  // the vertex stage: the Program's V words, the vertex's stride, the channels' controls
  vPre += "\n    uvec4 fam_V[8] = uvec4[8](ubuf.prog[17u], ubuf.prog[18u], ubuf.prog[19u], ubuf.prog[20u], ubuf.prog[21u], "
          "ubuf.prog[22u], ubuf.prog[23u], ubuf.prog[24u]);"
          "\n    uint fam_stride = fam_V[0u].x & 255u;"
          "\n    uint fam_v22 = fam_V[5u].z;";
  std::string_view vidxAttr = "vidx"sv;
  if (config.lineMode != 0) {
    member("line_width", "float");
    member("line_aspect_y", "float");
    member("line_tex_offset", "float");
    member("line_texcoord_mask", "uint");
    // (the generated form with GenForm::LineHead: the head says which line or point of its draw an instance is)
    const std::string_view lineOf = (gen->ask & GenForm::LineHead) != 0 ? "gen_line(iidx)"sv : "iidx"sv;
    if (config.lineMode == 3) {
      // GX_POINTS: each instance = one vertex, expanded to a quad
      vPre += fmt::format("\n    uint in_vidx = {};"
                          "\n    vec3 in_pos = {};"
                          "\n    uint in_pnmtxidx = {};"
                          "\n    vec3 mv_pos = vec4(in_pos, 1.0) * ubuf.postex_mtx[in_pnmtxidx];",
                          lineOf, attr_load(config, GX_VA_POS, "in_vidx"sv), attr_load(config, GX_VA_PNMTXIDX, "in_vidx"sv));
    } else {
      // GX_LINES / GX_LINESTRIP: each instance = two vertices, expanded to a quad
      vPre += fmt::format("\n    bool use_b = vidx >= 2u;"
                          "\n    uint vidx_a = {} * {}u;"
                          "\n    uint vidx_b = vidx_a + 1u;"
                          "\n    uint in_vidx = use_b ? vidx_b : vidx_a;"
                          "\n    vec3 pos_a = {};"
                          "\n    vec3 pos_b = {};"
                          "\n    vec3 in_pos = use_b ? pos_b : pos_a;"
                          "\n    uint pnmtxidx_a = {};"
                          "\n    uint pnmtxidx_b = {};"
                          "\n    uint in_pnmtxidx = use_b ? pnmtxidx_b : pnmtxidx_a;"
                          "\n    vec3 mv_pos_a = vec4(pos_a, 1.0) * ubuf.postex_mtx[pnmtxidx_a];"
                          "\n    vec3 mv_pos_b = vec4(pos_b, 1.0) * ubuf.postex_mtx[pnmtxidx_b];"
                          "\n    vec3 mv_pos = use_b ? mv_pos_b : mv_pos_a;",
                          lineOf, config.lineMode == 1 ? 2 : 1, attr_load(config, GX_VA_POS, "vidx_a"sv), attr_load(config, GX_VA_POS, "vidx_b"sv),
                          attr_load(config, GX_VA_PNMTXIDX, "vidx_a"sv), attr_load(config, GX_VA_PNMTXIDX, "vidx_b"sv));
    }
    vidxAttr = "in_vidx"sv;
    gen->flags |= GenForm::Lines;  // (the instance is the line here, not a record's: a form only with GenForm::LineHead)
  } else if (config.attrs[GX_VA_PNMTXIDX].attrType == GX_NONE) {
    vPre += "\n    uint in_pnmtxidx = imm.current_pnmtx;";
  }
  // the vertex attributes (in_pnmtxidx and in_pos written above for lines and points)
  for (GXAttr attr = GX_VA_PNMTXIDX; attr <= GX_VA_TEX7; attr = static_cast<GXAttr>(attr + 1)) {
    if (config.attrs[attr].attrType == GX_NONE)
      continue;
    if ((attr != GX_VA_PNMTXIDX && attr != GX_VA_POS) || config.lineMode == 0)
      vPre += fmt::format("\n    {} {} = {};", attr_type(attr), vtx_attr(config, attr), attr_load(config, attr, vidxAttr));
  }
  // (render1-vk1 1b: the binormal and tangent only where a texgen of the draw reads them: its source, an emboss)
  bool nbt = false;
  for (const auto& g : config.tcgs)
    nbt = nbt || (config.attrs[GX_VA_NRM].attrType != GX_NONE && (g.src == GX_TG_BINRM || g.src == GX_TG_TANGENT || is_emboss_texgen(g.type)));
  bool needsBinrm = nbt, needsTangent = nbt;
  for (u32 i = 0; i < info.sampledTexCoords.size(); ++i) {
    if (!info.sampledTexCoords.test(i))
      continue;
    const bool emboss = is_emboss_texgen(config.tcgs[i].type);
    needsBinrm = needsBinrm || config.tcgs[i].src == GX_TG_BINRM || emboss;
    needsTangent = needsTangent || config.tcgs[i].src == GX_TG_TANGENT || emboss;
  }
  if (needsBinrm)
    vPre += fmt::format("\n    vec3 in_binrm = {};", attr_load_nbt(config, 1, vidxAttr));
  if (needsTangent)
    vPre += fmt::format("\n    vec3 in_tangent = {};", attr_load_nbt(config, 2, vidxAttr));

  if (config.lineMode == 0) {
    // The view-space position by the record's own matrix (lighting, texgens and fog read it); the clip position by the head's
    // gen_clip (a mesh without matrix indices: its model-space position) / gen_clip_view (matrix-indexed vertices: the view-space
    // one), or with OwnClip the record's own projection
    const bool indexed = config.attrs[GX_VA_PNMTXIDX].attrType != GX_NONE;
    if (indexed)
      gen->flags |= GenForm::MatrixIndexed;
    vPre += fmt::format("\n    vec3 mv_pos = vec4({}, 1.0) * ubuf.postex_mtx[in_pnmtxidx];", vtx_attr(config, GX_VA_POS));
    if ((gen->ask & GenForm::OwnClip) != 0)  // (render1-vk105, STAGE 2 rule 7: through the row's motion class, the head's gen_own_clip)
      vPre += "\n    gl_Position = gen_own_clip(iidx, mv_pos, ubuf.proj);";
    else
      vPre += fmt::format("\n    gl_Position = {};", indexed ? "gen_clip_view(iidx, mv_pos)"s : fmt::format("gen_clip(iidx, {})", vtx_attr(config, GX_VA_POS)));
  } else if (config.lineMode == 3) {
    // GX_POINTS: the vertex expanded to an axis-aligned screen-space square
    vPre += (gen->ask & GenForm::OwnClip) != 0 ? "\n    vec4 clip = gen_own_clip(iidx, mv_pos, ubuf.proj);"s : "\n    vec4 clip = vec4(mv_pos, 1.0) * ubuf.proj;"s;
    vPre += "\n    vec2 viewport_scale = ubuf.render_viewport_size / max(ubuf.logical_viewport_size, vec2(1.0));"
            "\n    float point_size = ubuf.line_width * min(viewport_scale.x, viewport_scale.y);"
            "\n    float x_sign = (vidx & 1u) != 0u ? 1.0 : -1.0;"
            "\n    float y_sign = vidx >= 2u ? 1.0 : -1.0;"
            "\n    vec2 offset_px = vec2(x_sign, y_sign) * (point_size / 2.0);"
            "\n    vec2 offset_ndc = (offset_px * 2.0) / ubuf.render_viewport_size;"
            "\n    gl_Position = vec4(clip.xy + offset_ndc * clip.w, clip.zw);";
  } else {
    // GX_LINES / GX_LINESTRIP: the segment expanded across its direction
    vPre += (gen->ask & GenForm::OwnClip) != 0
                ? "\n    vec4 clip_a = gen_own_clip(iidx, mv_pos_a, ubuf.proj);\n    vec4 clip_b = gen_own_clip(iidx, mv_pos_b, ubuf.proj);"s
                : "\n    vec4 clip_a = vec4(mv_pos_a, 1.0) * ubuf.proj;\n    vec4 clip_b = vec4(mv_pos_b, 1.0) * ubuf.proj;"s;
    vPre += "\n    vec2 ndc_a = clip_a.xy / clip_a.w;"
            "\n    vec2 ndc_b = clip_b.xy / clip_b.w;"
            "\n    vec2 viewport_scale = ubuf.render_viewport_size / max(ubuf.logical_viewport_size, vec2(1.0));"
            "\n    vec2 delta_px = (ndc_b - ndc_a) / 2.0 * ubuf.render_viewport_size;"
            "\n    vec2 dir_px = dot(delta_px, delta_px) > 1e-10 ? normalize(delta_px) : vec2(1.0, 0.0);"
            "\n    vec2 perp_px = vec2(-dir_px.y, dir_px.x);"
            "\n    float line_width = ubuf.line_width * min(viewport_scale.x, viewport_scale.y);"
            "\n    vec2 offset_px = perp_px * (line_width / 2.0) * ((vidx & 1u) != 0u ? 1.0 : -1.0);"
            "\n    vec2 offset_ndc = (offset_px * 2.0) / ubuf.render_viewport_size;"
            "\n    vec4 clip_base = use_b ? clip_b : clip_a;"
            "\n    gl_Position = vec4(clip_base.xy + offset_ndc * clip_base.w, clip_base.zw);";
  }
  // AURORA_GBUF (gbuffer.hpp) / AURORA_MBLUR: this picture's clip position and the picture before's
  if (gbufferAttachment != UINT32_MAX || motionAttachment != UINT32_MAX) {
    out_var("vec4", "gb_cur");
    out_var("vec4", "gb_prev");
    if (config.lineMode == 0 && (gen->ask & GenForm::OwnClip) == 0) {
      // (the place in the picture before: the head's, by the instance: gen_prev(instance, model position, view position, clip);
      // matrix-indexed vertices: gen_prev_idx(instance, model position, the vertex's matrix, view position, clip))
      if (config.attrs[GX_VA_PNMTXIDX].attrType != GX_NONE)
        vPre += fmt::format("\n    vout.gb_cur = gl_Position;\n    vout.gb_prev = gen_prev_idx(iidx, {}, in_pnmtxidx, mv_pos, gl_Position);",
                            vtx_attr(config, GX_VA_POS));
      else
        vPre += fmt::format("\n    vout.gb_cur = gl_Position;\n    vout.gb_prev = gen_prev(iidx, {}, mv_pos, gl_Position);", vtx_attr(config, GX_VA_POS));
    } else if ((gen->ask & GenForm::OwnClip) != 0) {
      // (render1-vk105, STAGE 2 rule 7) the place before by the row's slot (the head's gen_own_prev: in a picture between its class's
      // correction before; in a true frame the row's own matrix of the true frame before over the vertex, when the vertex is the row's
      // current matrix's; the projection before alone otherwise), carried with the line's or point's offset
      vPre += "\n    vout.gb_cur = gl_Position;"
              "\n    vout.gb_prev = gl_Position + (gen_own_prev(iidx, in_pos, in_pnmtxidx == imm.current_pnmtx, mv_pos, ubuf.proj, ubuf.gb_prev_proj)"
              " - gen_own_clip(iidx, mv_pos, ubuf.proj));";
    } else {
      vPre += "\n    vec4 gb_base = vec4(mv_pos, 1.0);"
              "\n    vout.gb_cur = gl_Position;"
              "\n    vout.gb_prev = gl_Position + (gb_base * ubuf.gb_prev_proj - gb_base * ubuf.proj);";
    }
  }
  // Pixel centre: the GX rasteriser samples at 7/12 of a pixel, the host GPU at 1/2. Moving every vertex up and left by 1/12
  // pixel puts primitives on the pixels the hardware covers (Dolphin's pixelcentercorrection in VertexShaderManager). Without it,
  // edges and sprites at exact half-pixel positions land one pixel off, and point-sampled minified texels flip. Always.
  vPre += "\n    gl_Position = vec4(gl_Position.xy + vec2(-1.0, 1.0) * (2.0 / 12.0) / max(ubuf.render_viewport_size, vec2(1.0)) * gl_Position.w, "
            "gl_Position.zw);";
  vPre += fmt::format("\n    vec3 nrm_tmp = vec4({}, 0.0) * ubuf.nrm_mtx[in_pnmtxidx];"
                      "\n    vec3 mv_nrm = dot(nrm_tmp, nrm_tmp) > 1e-10 ? normalize(nrm_tmp) : nrm_tmp;",
                      vtx_attr(config, GX_VA_NRM));
  const bool useNormalTarget = normalAttachment != UINT32_MAX;
  if (useNormalTarget && !info.lightingEnabled) {
    out_var("vec3", "mv_nrm");
    vPre += "\n    vout.mv_nrm = mv_nrm;";
  }

  member("proj", "mat4");
  member("postex_mtx", "mat3x4", MaxPnMtx + MaxTexMtx);
  member("nrm_mtx", "mat3x4", MaxPnMtx);
  fPre += "\n    uint fam_i0 = ubuf.prog[0u].z;\n    uint fam_v22 = ubuf.prog[22u].z;";
  fFn += family_stages(info, config);

  // the registers (the families: declared with the stages, family_stages)
  if (info.loadsTevReg.test(0))
    member("tevprev", "vec4");
  for (u32 i = 1 /* Skip TEVPREV */; i < info.loadsTevReg.size(); ++i)
    if (info.loadsTevReg.test(i))
      member(fmt::format("tevreg{}", i - 1), "vec4");
  if (info.lightingEnabled) {
    member("lights", "Light", GX::MaxLights);
    member("lightState0", "uint");
    member("lightState1", "uint");
    member("lightState0a", "uint");
    member("lightState1a", "uint");
  }
  if (config.perPixelLight != 0) {
    // Per-pixel lighting (as Dolphin's: its WorldPos and Normal varyings, which are in view space): the view-space position and
    // the normal as the vertex stage has them (normalised there, as for the vertex's lighting), the normal normalised again for
    // each fragment (an interpolated unit normal is shorter between the vertices), a zero normal kept zero as the vertex's is
    out_var("vec3", "ppl_pos");
    out_var("vec3", "ppl_nrm");
    vXfr += "\n    vout.ppl_pos = mv_pos;\n    vout.ppl_nrm = mv_nrm;";
    fPre += "\n    vec3 mv_pos = vin.ppl_pos;"
            "\n    vec3 mv_nrm = dot(vin.ppl_nrm, vin.ppl_nrm) > 1e-10 ? normalize(vin.ppl_nrm) : vin.ppl_nrm;";
  }
  for (u32 i = 0; i < info.sampledColorChannels.size(); ++i) {
    if (!info.sampledColorChannels.test(i))
      continue;
    const auto& cc = config.colorChannels[i];
    const auto& cca = config.colorChannels[i + GX_ALPHA0];
    if (info.lightingEnabled && cc.ambSrc == GX_SRC_REG)
      member(fmt::format("cc{}_amb", i), "vec4");
    if (cc.matSrc == GX_SRC_REG)
      member(fmt::format("cc{}_mat", i), "vec4");
    if (info.lightingEnabled && cca.ambSrc == GX_SRC_REG)
      member(fmt::format("cc{}a_amb", i), "vec4");
    if (cca.matSrc == GX_SRC_REG)
      member(fmt::format("cc{}a_mat", i), "vec4");
    out_var("vec4", fmt::format("cc{}", i));
    if (config.perPixelLight != 0 && (cc.lightingEnabled || cca.lightingEnabled)) {
      // Per-pixel lighting (look_keys.hpp per_pixel_applies): the vertex's colour interpolated, the channel lit per fragment
      vXfr += fmt::format("\n    vout.cc{} = {};", i, vtx_attr(config, static_cast<GXAttr>(GX_VA_CLR0 + i)));
      fPre += fmt::format("\n    vec4 rast{} = vec4(0.0);", i);
      fPre += lighting_func(config, cc, static_cast<u8>(i), false, true);
      fPre += lighting_func(config, cca, static_cast<u8>(i), true, true);
      continue;
    }
    vXfr += lighting_func(config, cc, static_cast<u8>(i), false);
    vXfr += lighting_func(config, cca, static_cast<u8>(i), true);
    fPre += fmt::format("\n    vec4 rast{0} = vin.cc{0};", i);
  }
  for (u32 i = 0; i < info.sampledKColors.size(); ++i)
    if (info.sampledKColors.test(i))
      member(fmt::format("kcolor{}", i), "vec4");
  for (u32 i = 0; i < info.sampledTexCoords.size(); ++i) {
    if (!info.sampledTexCoords.test(i))
      continue;
    const auto& tcg = config.tcgs[i];
    out_var(tcg.type == GX_TG_MTX3x4 ? "vec3" : "vec2", tcg.type == GX_TG_MTX3x4 ? fmt::format("tex{}_uvw", i) : fmt::format("tex{}_uv", i));
    vXfr += family_texgen(i, info, config);
    // the line / point texture offset
    if (config.lineMode == 3) {
      // GX_POINTS: S offset for the right columns, T for the bottom rows
      vXfr += fmt::format("\n    if ((ubuf.line_texcoord_mask & (1u << {0}u)) != 0u) {{"
                          "\n        if ((vidx & 1u) != 0u) {{ tc{0}_proj.x += ubuf.line_tex_offset; }}"
                          "\n        if (vidx >= 2u) {{ tc{0}_proj.y += ubuf.line_tex_offset; }}"
                          "\n    }}",
                          i);
    } else if (config.lineMode != 0) {
      // GX_LINES / GX_LINESTRIP: one axis offset for the perpendicular side
      vXfr += fmt::format("\n    if ((ubuf.line_texcoord_mask & (1u << {0}u)) != 0u && (vidx & 1u) != 0u) {{"
                          "\n        tc{0}_proj.y += ubuf.line_tex_offset;"
                          "\n    }}",
                          i);
    }
    if (tcg.type == GX_TG_MTX3x4) {
      vXfr += fmt::format("\n    vout.tex{0}_uvw = tc{0}_proj.xyz;", i);
      // (the divide where the draw's texgen is a 3x4 one: the Program's i0 bit)
      fPre += fmt::format("\n    vec2 tex{0}_uv = ((fam_i0 >> {0}u) & 1u) != 0u ? vin.tex{0}_uvw.xy / vin.tex{0}_uvw.z : vin.tex{0}_uvw.xy;", i);
    } else {
      vXfr += fmt::format("\n    vout.tex{0}_uv = tc{0}_proj.xy;", i);
      fPre += fmt::format("\n    vec2 tex{0}_uv = vin.tex{0}_uv.xy;", i);
    }
  }
  if (info.usesPTTexMtx.any())
    member("postmtx", "mat3x4", MaxPTTexMtx);
  // THE KEY's DATA (fzr/form_key.hpp; gen.cpp block_pass's TgMtx / TgPost by data slot, then the Data vec4)
  for (u32 i = 0; i < MaxTexCoord; ++i)
    if ((info.tgData >> i & 1u) != 0) {
      member(fmt::format("tg{}_mtx", i), "mat3x4");
      member(fmt::format("tg{}_post", i), "mat3x4");
    }
  if (info.usesData)
    member("gen_data", "uvec4");
  if (info.usesProg)  // (the families: gen.cpp block_pass's Prog)
    member("prog", "uvec4", fzr::uber::ProgramVec4);
  if (info.usesFog) {
    member("fog", "Fog");
    // (render1 step 9) fog's depth from a varying the vertex writes, not the pixel's own depth read: the clip z and w as ONE
    // perspective-correct vec2 divided at the pixel (agent_docs/render1/step9.md "ITEM 1")
    out_var("vec2", "fog_zw");
    vXfr += "\n    vout.fog_zw = gl_Position.zw;";
    const std::string_view fogDepth = UseReversedZ ? "(1.0 - vin.fog_zw.x / vin.fog_zw.y)" : "(vin.fog_zw.x / vin.fog_zw.y)";
    // THE FOG TYPE IS DATA (fzr/form_key.hpp): the draw's type from the record's Data vec4 (.y), its curve picked at the pixel;
    // 0: no fog
    fFn += fmt::format("\n    uint gen_fty = ubuf.gen_data.y & 15u;"
                       "\n    float fogBase = 0.0;"
                       "\n    if ((gen_fty & 8u) != 0u) {{ fogBase = ubuf.fog.a * {0}; }} else {{ fogBase = ubuf.fog.a / (ubuf.fog.b - {0}); }}",
                       fogDepth);
    if (config.fogRangeEnabled) {
      // (range fog: the GX path's table (command_processor.cpp build_fog_range_lut, a factor a pixel column) computed at the
      // pixel with the table's own formula, from the record's Fog (range_center, range_k) and the render viewport's width)
      gen->flags |= GenForm::RangeFog;
      fFn += "\n    {"
             "\n        float gen_fx = ((floor(gl_FragCoord.x) + 0.5) / max(ubuf.render_viewport_size.x, 1.0)) * 2.0 - 1.0;"
             "\n        float gen_fo = gen_fx - ubuf.fog.range_center;"
             "\n        float gen_fi = clamp(9.0 - abs(gen_fo) * 9.0, 0.0, 9.0);"
             "\n        uint gen_fl = uint(gen_fi);"
             "\n        uint gen_fh = min(gen_fl + 1u, 9u);"
             "\n        float gen_ft = gen_fi - float(gen_fl);"
             "\n        vec4 gen_fk[3] = ubuf.fog.range_k;"
             "\n        float gen_k = max(gen_fk[gen_fl / 4u][gen_fl % 4u] * (1.0 - gen_ft) + gen_fk[gen_fh / 4u][gen_fh % 4u] * gen_ft, 0.000001);"
             "\n        fogBase *= sqrt(gen_fo * gen_fo + gen_k * gen_k) / gen_k;"
             "\n    }";
    }
    fFn += "\n    float fogF = clamp(fogBase - ubuf.fog.c, 0.0, 1.0);"
           "\n    float fogZ = fogF;"
           "\n    switch (gen_fty & 7u) {"
           "\n        case 4u: fogZ = 1.0 - exp2(-8.0 * fogF); break;"
           "\n        case 5u: fogZ = 1.0 - exp2(-8.0 * fogF * fogF); break;"
           "\n        case 6u: fogZ = exp2(-8.0 * (1.0 - fogF)); break;"
           "\n        case 7u: fogF = 1.0 - fogF; fogZ = exp2(-8.0 * fogF * fogF); break;"
           "\n        default: break;"
           "\n    }"
           "\n    if (gen_fty != 0u) {"
           "\n        prev = vec4(mix(prev.rgb, ubuf.fog.color.rgb, clamp(fogZ, 0.0, 1.0)), prev.a);"
           "\n    }";
  }
  member("texcoord_scale", "vec4", MaxTexCoord);
  if (info.usedIndTexMtxs.any())
    member("ind_mtx", "mat2x4", MaxIndTexMtxs);
  for (u32 i = 0; i < info.sampledTextures.size(); ++i)
    if (info.sampledTextures.test(i))
      member(fmt::format("tex{}_size_bias", i), "vec4");
  if (config.softCard != 0)
    gen->flags |= GenForm::SoftCard;  // (no form: a soft card reads the depth behind it)
  if (gbuffer::on()) {
    // AURORA_GBUF (gbuffer.hpp Block): every uniform's last 80 bytes, whatever the pass writes
    member("gb_prev_proj", "mat4");
    member("gb_id", "uvec4");
  }

  // the last register's clamp as the stages left it
  fFn += "\n    if (!f_pcn) { prev = vec4(tev_overflow_vec3f(prev.rgb), prev.a); }"
         "\n    if (!f_pan) { prev.a = tev_overflow_f32(prev.a); }";
  bool coverageMask = false;  // the fragment writes its sample mask (the alpha compare below)
  if (config.alphaCompare) {
    // the alpha compare's tests and op are the Program's w0, its references the record's Data (.z, .w)
    if (alphaCoverage) {
      // The test's edge by coverage (alpha_coverage, pipeline.cpp: 4x MSAA): the game's own test at each of the pixel's four
      // samples in place of once at its centre, a sample's alpha being the centre's carried there along its screen gradient. The
      // offsets are the standard 4-sample places from the pixel's centre, y down as dFdy's.
      coverageMask = true;
      fFn += "\n    // Alpha compare, a sample at a time (AURORA_A2C)"
             "\n    float a2c_a = clamp(prev.a, 0.0, 1.0);"
             "\n    vec2 a2c_g = vec2(dFdx(a2c_a), dFdy(a2c_a));"
             "\n    uint a2c_mask = 0u;";
      static constexpr std::array<std::string_view, 4> offsets{"-0.125, -0.375"sv, "0.375, -0.125"sv, "-0.375, 0.125"sv, "0.125, 0.375"sv};
      for (size_t i = 0; i < offsets.size(); ++i)
        fFn += fmt::format("\n    {{ uint alphaCompare = uint(roundEven(clamp(a2c_a + dot(a2c_g, vec2({})), 0.0, 1.0) * 255.0));"
                           " if (fam_pass(alphaCompare, fam_w0, ubuf.gen_data.z, ubuf.gen_data.w)) {{ a2c_mask |= {}u; }} }}",
                           offsets[i], 1u << i);
      fFn += "\n    if (a2c_mask == 0u) { discard; }";
    } else {
      fFn += "\n    // Alpha compare"
             "\n    uint alphaCompare = uint(roundEven(clamp(prev.a, 0.0, 1.0) * 255.0));"
             "\n    if (!fam_pass(alphaCompare, fam_w0, ubuf.gen_data.z, ubuf.gen_data.w)) { discard; }";
    }
  }
  if (config.logicOutput == 1)
    fFn += "\n    prev = vec4(1.0, 1.0, 1.0, prev.a);";
  else if (config.logicOutput == 2)
    fFn += "\n    prev = vec4(1.0 - clamp(prev.rgb, vec3(0.0), vec3(1.0)), prev.a);";
  if (config.cardRange != 0)  // AURORA_RT_CARDS (gx.cpp card_range): what reaches the blender in the game's own range
    fFn += config.cardRange == 2 ? "\n    prev = clamp(prev, vec4(0.0), vec4(1.0));"sv : "\n    prev.a = clamp(prev.a, 0.0, 1.0);"sv;
  // (render1-vk110) THE HDR HUD's TWIN IS A VALUE (gx.hpp GenForm::TwinWord; what-made-it-run.md 10.L): the draw's twin word (the
  // head's gen_twin()), 0 the draw as it is; k its twin: white where the draw's coverage by kind k is past 0.02, nothing elsewhere.
  // `prev` here is what the draw's blender takes (after its alpha compare: the same samples where it has one), before a fixed
  // destination alpha replaces its alpha. Kinds (fzr/imm_forms.hpp TwinKind): 1 its alpha (INVSRCALPHA), 2 one minus it (SRCALPHA),
  // 3 the light it adds (ONE / ONE: its brightest channel), 4 the same times its alpha (SRCALPHA / ONE), 5 and else whole. A branch
  // on a word the draw holds, at the end: a draw's own output is the same
  const bool motionOnly = (gen->ask & GenForm::MotionOnly) != 0;  // (gpu-1 piece 4: the motion twin, gx.hpp GenForm::MotionOnly)
  if ((gen->ask & GenForm::TwinWord) != 0 && !motionOnly) {
    fFn += "\n    uint gen_tw = gen_twin();"
           "\n    if (gen_tw != 0u) {"
           "\n        float gen_ta = clamp(prev.a, 0.0, 1.0);"
           "\n        float gen_tl = max(prev.r, max(prev.g, prev.b));"
           "\n        float gen_tc = gen_tw == 1u ? gen_ta : gen_tw == 2u ? 1.0 - gen_ta : gen_tw == 3u ? clamp(gen_tl, 0.0, 1.0)"
           " : gen_tw == 4u ? clamp(gen_tl * gen_ta, 0.0, 1.0) : 1.0;"
           "\n        if (!(gen_tc > 0.02)) { discard; }"
           "\n        fo_color = vec4(1.0);";
    if (dstAlphaMode == DstAlphaMode::DualSource || dstAlphaMode == DstAlphaMode::BlendData)
      fFn += "\n        fo_blend = vec4(1.0);";
    if (coverageMask)
      fFn += "\n        gl_SampleMask[0] = int(a2c_mask);";
    fFn += "\n        return;"
           "\n    }";
  }
  if (dstAlphaMode == DstAlphaMode::Replace)
    fFn += "\n    prev.a = 1.0;";  // (GX destination alpha is set via the blend constant)

  // the outputs
  const auto out_decl = [&](u32 location, std::string_view type, std::string_view name, int index = -1) {
    fOut += index < 0 ? fmt::format("layout(location = {}) out {} {};\n", location, type, name)
                      : fmt::format("layout(location = {}, index = {}) out {} {};\n", location, index, type, name);
  };
  const std::string_view normalOut = "\n    float nrm_len_sq = dot(vin.mv_nrm, vin.mv_nrm);"
                                     "\n    vec3 unit_nrm = nrm_len_sq > 1e-10 ? normalize(vin.mv_nrm) : vec3(0.0);"
                                     "\n    fo_normal = vec4(unit_nrm * 0.5 + 0.5, nrm_len_sq > 1e-10 ? 1.0 : 0.0);";
  out_decl(0, "vec4", "fo_color");
  constexpr std::string_view kColorRet = "\n    fo_color = prev;";
  fRet = kColorRet;
  if (gbufferAttachment != UINT32_MAX) {
    // AURORA_GBUF (gbuffer.hpp): the identity, and the motion in render pixels (x right, y down), the same for the surface's
    // channels and the top draw's (the pipeline's write masks choose which this draw writes)
    out_decl(gbufferAttachment, "uvec4", "fo_gb_id");
    out_decl(gbufferAttachment + 1, "vec4", "fo_gb_motion");
    fRet += "\n    fo_gb_id = uvec4(ubuf.gb_id.x, ubuf.gb_id.x, ubuf.gb_id.y, ubuf.gb_id.z);"
            "\n    vec2 gb_now = vin.gb_cur.xy / vin.gb_cur.w;"
            "\n    vec2 gb_then = vin.gb_prev.xy / vin.gb_prev.w;"
            "\n    vec2 gb_px = (gb_then - gb_now) * vec2(0.5, -0.5) * ubuf.render_viewport_size;"
            "\n    fo_gb_motion = vec4(gb_px, gb_px);";
  } else if (motionAttachment != UINT32_MAX) {
    // AURORA_MBLUR (mblur.hpp, gbuffer.hpp): the surface's motion alone, in render pixels (x right, y down), blended in by its
    // share: 1 for a draw in perspective, 0 for a flat one; a draw the host holds still (the uniform's flags bit 0) moves none
    out_decl(motionAttachment, "vec4", "fo_gb_motion");
    // (the motion as the head's: the instance's flags hold "still" and "flat"; render1-vk105, rule 7: the immediate rows' too)
    if ((gen->ask & GenForm::OwnClip) == 0 || (gen->ask & aurora::fzr::gen::kAskOwnMark) == 0)
      fRet += "\n    fo_gb_motion = gen_motion(vin.gb_cur, vin.gb_prev, vin.gen_inst);";
    else
      // (imm9, W4 (c): the slot-level override from the picture's header by the draw's code in the head, gen.hpp kAskOwnMark;
      // overridden: its place before is its place now + base + code * step, and it moves, whatever the block says)
      fRet += "\n    vec2 gb_now = vin.gb_cur.xy / vin.gb_cur.w;"
              "\n    vec2 gb_then = vin.gb_prev.xy / vin.gb_prev.w;"
              "\n    vec4 gb_mk = gen_mark();"
              "\n    vec2 gb_d = gb_mk.z != 0.0 ? gb_mk.xy : gb_then - gb_now;"
              "\n    vec2 gb_px = gb_d * vec2(0.5, -0.5) * ubuf.render_viewport_size;"
              "\n    float gb_moves = gb_mk.z != 0.0 ? 1.0 : ((ubuf.gb_id.w & 1u) != 0u ? 0.0 : 1.0);"
              "\n    fo_gb_motion = vec4(gb_px * gb_moves, 0.0, any(notEqual(ubuf.proj[3].xyz, vec3(0.0))) ? 1.0 : 0.0);";
  }
  if (useNormalTarget) {
    out_decl(normalAttachment, "vec4", "fo_normal");
    fRet += normalOut;
  }
  if (coverageMask)
    fRet += "\n    gl_SampleMask[0] = int(a2c_mask);";  // (the sample mask beside whatever the draw's targets take)
  if (motionOnly) {
    // (gpu-1 piece 4) THE MOTION TWIN's outputs: the motion alone at its place (the motion pass's one target), the sample mask of an
    // alpha compare by coverage beside it; no colour (the TEV's work the compiler keeps is what the discards read)
    fOut.clear();
    out_decl(motionAttachment, "vec4", "fo_gb_motion");
    fRet.erase(0, kColorRet.size());  // (the colour's line, always fRet's first: the motion's and the sample mask's stay)
  } else if (dstAlphaMode == DstAlphaMode::DualSource || dstAlphaMode == DstAlphaMode::BlendData) {
    fOut.clear();
    out_decl(0, "vec4", "fo_color", 0);
    out_decl(0, "vec4", "fo_blend", 1);
  }
  if (!motionOnly && dstAlphaMode == DstAlphaMode::DualSource) {
    fRet = "\n    fo_color = vec4(prev.rgb, 1.0);\n    fo_blend = prev;";
  } else if (!motionOnly && dstAlphaMode == DstAlphaMode::BlendData) {
    // THE BLEND AS DATA (gx.hpp DstAlphaMode::BlendData; gpu-1 piece 1: the one U state, form_key.hpp (6) u_codes / blend_word):
    // the word is the record's Data.y: bits 4-6 the source code, 7-9 the destination code, 10 own, 11 the fixed alpha written,
    // 12-19 its value, 20 the colour kept, 21 the alpha kept. U's pipeline: colour {One, OneMinusSrc1}, alpha {One,
    // OneMinusSrc1Alpha}: out = src0 + dst x (1 - src1). src0 = the colour times the source factor (0, 1, its alpha, 1 - its alpha),
    // src1 = 1 - the destination factor, written as the value it is (0, 1, 1 - a, a, 1 - c, c: no 1 - (1 - x) rounding); per channel,
    // the alpha's from the alpha. The fixed alpha: src0.a = its value, src1.a = 1. A channel kept: src0 = 0, src1 = 0. Own: src0 =
    // the colour (its alpha 1 where the fixed alpha is written: the blend constant's), src1 = the colour, the pipeline's own factors
    // (SRC_ALPHA read as SRC1_ALPHA)
    fRet = "\n    uint gen_bw = ubuf.gen_data.y;"
           "\n    bool gen_fx = (gen_bw & 2048u) != 0u;"
           "\n    if ((gen_bw & 1024u) != 0u) {"
           "\n        fo_color = vec4(prev.rgb, gen_fx ? 1.0 : prev.a);"
           "\n        fo_blend = prev;"
           "\n    } else {"
           "\n        uint gen_s = (gen_bw >> 4u) & 7u, gen_d = (gen_bw >> 7u) & 7u;"
           "\n        vec4 gen_sf = gen_s == 0u ? vec4(0.0) : gen_s == 1u ? vec4(1.0) : gen_s == 2u ? vec4(prev.a) : vec4(1.0 - prev.a);"
           "\n        vec4 gen_k = gen_d == 0u ? vec4(1.0) : gen_d == 1u ? vec4(0.0) : gen_d == 2u ? vec4(1.0 - prev.a) : gen_d == 3u ? "
           "vec4(prev.a) : gen_d == 4u ? vec4(1.0) - prev : prev;"
           "\n        vec4 gen_o = prev * gen_sf;"
           "\n        if (gen_fx) { gen_o.a = float((gen_bw >> 12u) & 255u) / 255.0; gen_k.a = 1.0; }"
           "\n        if ((gen_bw & 1048576u) != 0u) { gen_o.rgb = vec3(0.0); gen_k.rgb = vec3(0.0); }"
           "\n        if ((gen_bw & 2097152u) != 0u) { gen_o.a = 0.0; gen_k.a = 0.0; }"
           "\n        fo_color = gen_o;"
           "\n        fo_blend = gen_k;"
           "\n    }";
    if (coverageMask)
      fRet += "\n    gl_SampleMask[0] = int(a2c_mask);";  // (gpu-1: an alpha compare by coverage on the U state too)
  }
  // ---- THE GENERATED FORM (gx.hpp GenForm; fzr's model engine, gen.hpp): every `ubuf` value is the draw's RECORD in the head's
  // storage, found by the instance: each `ubuf.NAME` becomes a call `ub_NAME()` (an array member's `ubuf.NAME[i]`: `ub_NAME(i)`)
  // that reads only that member's vec4s. The record: GenForm::headVec4 vec4s (the vertex bytes' start, the current matrix index,
  // the maps' sampler places, a spare; the 8 maps' texture words; the indexed attributes' array starts when the draw has any),
  // then the record's block: the vec4s of the GX uniform block the form reads, in the block's order (GenForm::rec says which; a
  // matrix array holds only the matrices read; ask Whole: all). The textures: gen_sample(N, uv, bias), the map's word and its
  // sampler's place from the record, the texel through the head's gen_tex ----
  const bool indexed = info.indexAttr.any();
  if (indexed)
    gen->flags |= GenForm::IndexedAttrs;
  gen->headVec4 = indexed ? 6 : 3;
  gen->maps = static_cast<u32>(info.sampledTextures.to_ulong());
  gen->rec.clear();
  gen->mtxSlots = 0;
  std::unordered_map<std::string, bool> members;
  u32 at = 0;
  for (Member& m : ms) {
    member_size(m);
    at = (at + m.align - 1) / m.align * m.align;
    m.at = at;
    members.emplace(m.name, m.count != 0);
    at += m.size * (m.count != 0 ? m.count : 1);
  }
  at = (at + 15) / 16 * 16;
  // (ShaderInfo's size is the same sum rounded up to the device's uniform alignment, 256 at most: the members and build_uniform
  // disagreeing by one shows; such a form is never drawn)
  if (at > info.uniformSize || info.uniformSize - at >= 256)
    gen->flags |= GenForm::Layout;
  // the bodies first: their reads say which matrices of an array the form needs
  GenUses uses;
  const auto body = [&](const std::string& in) { return gen_reads(in, members, *gen, uses); };
  const std::string vBody = body(vPre) + body(vXfr), fBody = body(fPre) + body(fFn) + body(fRet);
  // the record's block: one accessor a member; a matrix array compacted to the matrices read (gx.hpp GenForm::rec)
  const bool perVertex = (gen->flags & GenForm::MatrixIndexed) != 0 || info.indexAttr.test(GX_VA_PNMTXIDX) || info.lineMode != 0;
  const bool compact = (gen->ask & GenForm::Whole) == 0;
  std::string accessors;
  u32 cat = 0;
  const auto src = [&](u32 dstVec4, u32 from) {
    if (gen->rec.size() <= dstVec4)
      gen->rec.resize(dstVec4 + 1, from);
  };
  // (render1-vk69, GenForm::ConstBlock) THE WAY's MEMBERS from the constant block: its place words first (a texgen data slot's matrix:
  // word 2 x slot + (0 mtx, 1 post)), then `gen_data` and `prog` in the block's order
  const bool split = (gen->ask & GenForm::ConstBlock) != 0;
  gen->crec.clear(), gen->tgAt.fill(UINT32_MAX);
  gen->constPlaces = split && info.tgData != 0 ? 4u : 0u;
  gen->sceneVec4 = 0;
  u32 ccat = 16 * gen->constPlaces;
  for (const Member& m : ms) {
    // (render1-vk73, GenForm::sceneVec4) THE SCENE TIER: the projection and the lights from the scene block (fzr gen.hpp kSceneVec4:
    // the projection's rows at vec4 0, light i at 4 + 5 i), by their writer (the scene's set-up), never from the draw's record
    if (split && (m.name == "proj"sv || m.name == "lights"sv)) {
      if (m.name == "proj"sv) {
        if (m.type != "mat4"sv || m.count != 0)
          gen->flags |= GenForm::Layout;
        accessors += fmt::format("mat4 ub_proj() {{ return {}; }}\n", gen_value("mat4"sv, "gen_s"));
        gen->sceneVec4 = std::max<u32>(gen->sceneVec4, 4u);
      } else {
        if (m.type != "Light"sv || m.size != 80 || m.count != 8)
          gen->flags |= GenForm::Layout;
        accessors += fmt::format("Light ub_lights(uint i) {{ uint k = gen_s + 4u + 5u * i; return {}; }}\n", gen_value("Light"sv, "k"));
        gen->sceneVec4 = 44u;
      }
      continue;
    }
    if (split && (m.name == "gen_data"sv || m.name == "prog"sv)) {
      const u32 n = m.count != 0 ? m.count : 1;
      if (m.count != 0)
        accessors += fmt::format("{} ub_{}(uint i) {{ uint k = gen_c + {}u + {}u * i; return {}; }}\n", m.type, m.name, ccat / 16, m.size / 16,
                                 gen_value(m.type, "k"));
      else
        accessors += fmt::format("{} ub_{}() {{ return {}; }}\n", m.type, m.name, gen_value(m.type, fmt::format("gen_c + {}u", ccat / 16)));
      for (u32 v = m.at / 16; v <= (m.at + m.size * n - 1) / 16; ++v)
        gen->crec.push_back(v);
      ccat += 16 * (((m.at + m.size * n - 1) / 16) - m.at / 16 + 1);
      continue;
    }
    if (split && m.count == 0 && m.type == "mat3x4"sv && m.name.size() > 4 && m.name[0] == 't' && m.name[1] == 'g' &&
        (m.name.ends_with("_mtx"sv) || m.name.ends_with("_post"sv))) {
      const u32 slot = static_cast<u32>(m.name[2] - '0'), q = 2 * slot + (m.name.ends_with("_post"sv) ? 1u : 0u);
      gen->tgAt[q & 15u] = m.at / 16;
      accessors += fmt::format("mat3x4 ub_{}() {{ uint p = floatBitsToUint(gen_rd(gen_c + {}u))[{}u]; uint k = (p & 0x80000000u) != 0u ? "
                               "gen_c + (p & 0xFFFFu) : gen_u + p; return {}; }}\n",
                               m.name, q / 4, q % 4, gen_value("mat3x4"sv, "k"));
      continue;
    }
    const auto ui = uses.find(m.name);
    const GenUse u = ui != uses.end() ? ui->second : GenUse{};
    const u32 n = m.count != 0 ? m.count : 1;
    if (compact && m.count != 0 && m.type == "mat3x4"sv && !u.dynamic && !(u.cur && perVertex)) {
      std::string chain;
      u32 s = 0;
      const u32 base = cat / 16;
      if (u.cur) {
        for (u32 k = 0; k < 3; ++k)
          src(base + k, (m.at / 16 + k) | 0x80000000u);
        s = 1;
      }
      for (u32 c = 0; c < m.count && c < 64; ++c) {
        if (((u.consts >> c) & 1ull) == 0)
          continue;
        chain += fmt::format("if (i == {}u) {{ s = {}u; }} ", c, s);
        for (u32 k = 0; k < 3; ++k)
          src(base + 3 * s + k, m.at / 16 + 3 * c + k);
        ++s;
      }
      accessors += fmt::format("mat3x4 ub_{}(uint i) {{ uint s = 0u; {}uint k = gen_u + {}u + 3u * s; return {}; }}\n", m.name, chain, base,
                               gen_value("mat3x4"sv, "k"));
      cat += 48 * s;
      gen->mtxSlots += s;
      gen->flags |= GenForm::Compact;
      continue;
    }
    cat = (cat + m.align - 1) / m.align * m.align;
    if (m.count != 0)
      accessors += fmt::format("{} ub_{}(uint i) {{ uint k = gen_u + {}u + {}u * i; return {}; }}\n", m.type, m.name, cat / 16, m.size / 16,
                               gen_value(m.type, "k"));
    else if (m.align == 16)
      accessors += fmt::format("{} ub_{}() {{ return {}; }}\n", m.type, m.name, gen_value(m.type, fmt::format("gen_u + {}u", cat / 16)));
    else if (m.size == 8)
      accessors += fmt::format("vec2 ub_{}() {{ return gen_rd(gen_u + {}u).{}; }}\n", m.name, cat / 16, cat % 16 == 0 ? "xy" : "zw");
    else {
      const std::string v = fmt::format("gen_rd(gen_u + {}u)[{}]", cat / 16, (cat % 16) / 4);
      accessors += fmt::format("{} ub_{}() {{ return {}; }}\n", m.type, m.name, m.type == "uint"sv ? fmt::format("floatBitsToUint({})", v) : v);
    }
    // (cat and m.at are the same modulo 16: what a compacted array takes out or leaves is whole vec4s)
    for (u32 v = m.at / 16; v <= (m.at + m.size * n - 1) / 16; ++v)
      src(cat / 16 + (v - m.at / 16), v);
    cat += m.size * n;
  }
  cat = (cat + 15) / 16 * 16;
  gen->rec.resize(cat / 16, 0);
  gen->blockVec4 = cat / 16;
  u32 none = GenForm::SoftCard | GenForm::Layout;
  if ((gen->ask & GenForm::LineHead) == 0)
    none |= GenForm::Lines;
  if ((gen->flags & none) != 0)
    return {};

  // the text: the head, the record's state, its accessors, the stages' helpers, the varyings, the outputs and the two entries
  std::string s{gen->head};
  s += "struct Immediate {\n  uint vtx_start;\n  uint current_pnmtx;\n  uint fog_range_base;\n  uint _pad;\n  uvec4 array_start0;\n"
       "  uvec4 array_start1;\n  uvec4 array_start2;\n};\n"
       "Immediate imm = Immediate(0u, 0u, 0u, 0u, uvec4(0u), uvec4(0u), uvec4(0u));\n"
       "uint gen_at = 0u;\n"
       "uint gen_u = 0u;\n";
  // (render1-vk69: the way's constant block, GenForm::ConstBlock: the head's gen_cbase reads the same vec4 of the engine's record as
  // gen_base, so the second base costs no read of its own)
  if (split)
    s += "uint gen_c = 0u;\nuint gen_s = 0u;\n";  // (render1-vk73: gen_s, the scene block, the same vec4's .y)
  const auto cbase = [split](std::string_view inst, std::string_view pad) {
    return split ? fmt::format("\n{0}gen_c = gen_cbase({1});\n{0}gen_s = gen_sbase({1});", pad, inst) : std::string{};
  };
  s += "struct Light {\n  vec3 pos;\n  vec3 dir;\n  vec4 color;\n  vec3 cos_att;\n  vec3 dist_att;\n};\n";
  s += "struct Fog {\n  vec4 color;\n  float a;\n  float b;\n  float c;\n  float range_center;\n  vec4 range_k[3];\n};\n";
  s += accessors;
  s += t_vin ? vertex_helpers_in() : vertex_helpers((gen->ask & GenForm::OwnArrays) != 0);
  s += kFragmentHelpers;
  s += "vec4 gen_sample(uint n, vec2 uv, float bias) {\n"
       "  uint w = floatBitsToUint(gen_rd(gen_at + 1u + (n >> 2u)))[n & 3u];\n"
       "  uint place = (floatBitsToUint(gen_rd(gen_at)).z >> (4u * n)) & 15u;\n"
       "  return gen_tex(n, w, place, uv, bias);\n"
       "}\n";
  vary += "  flat uint gen_inst;\n";
  s += "layout(location = 0) out FzrVary {\n" + vary + "} vout;\n";
  s += "layout(location = 0) in FzrVary {\n" + vary + "} vin;\n";
  s += fOut;
  s += fmt::format("void fzr_vs() {{\n    uint vidx = uint(gl_VertexIndex);\n    uint iidx = uint(gl_InstanceIndex);"
                   "\n    gen_at = gen_base(iidx);\n    gen_u = gen_at + {}u;\n    uvec4 gen_h = floatBitsToUint(gen_rd(gen_at));"
                   "\n    imm.vtx_start = gen_h.x;\n    imm.current_pnmtx = gen_h.y;\n    vout.gen_inst = iidx;{}",
                   gen->headVec4, t_vin ? "\n    fzr_vin_at(vidx, gen_h.x);"sv : ""sv);
  s += cbase("iidx", "    ");
  if (indexed)
    s += "\n    imm.array_start0 = floatBitsToUint(gen_rd(gen_at + 3u));\n    imm.array_start1 = floatBitsToUint(gen_rd(gen_at + 4u));"
         "\n    imm.array_start2 = floatBitsToUint(gen_rd(gen_at + 5u));";
  s += vBody + "\n}\n";
  if (aurora::fzr::gen::text_forms().wave) {
    // THE WAVE's RECORD (render1-vk38; gen.hpp TextForms): the fragment stage's record read by ONE instance a pass: a wave takes
    // its first lane's instance, the lanes of that instance run the stage text, the others the next pass (a quad is one
    // primitive's: one instance). The record's reads and the texture arrays' index are then wave-uniform (scalar loads); a wave of
    // one instance (most) passes once
    s += "void gen_fs_body() {" + fBody + "\n}\n";
    s += fmt::format("void fzr_fs() {{\n    uint gen_i = vin.gen_inst;\n    for (;;) {{\n        uint gen_w = subgroupBroadcastFirst(gen_i);"
                     "\n        if (gen_w == gen_i) {{\n            gen_at = gen_base(gen_w);\n            gen_u = gen_at + {}u;{}"
                     "\n            gen_fs_body();\n            break;\n        }}\n    }}\n}}\n",
                     gen->headVec4, cbase("gen_w", "            "));
    return s;
  }
  s += fmt::format("void fzr_fs() {{\n    gen_at = gen_base(vin.gen_inst);\n    gen_u = gen_at + {}u;", gen->headVec4) + cbase("vin.gen_inst", "    ");
  s += fBody + "\n}\n";
  return s;
}

std::string build_shader_source(const ShaderConfig& config, const gfx::RenderTargetLayout& layout, DstAlphaMode dstAlphaMode,
                                bool alphaCoverage, u64* hashOut, GenForm* gen) noexcept {
  uint32_t normalAttachment = UINT32_MAX, gbufferAttachment = UINT32_MAX, motionAttachment = UINT32_MAX;
  for (uint32_t i = 0; i < layout.colorAttachmentCount; ++i) {
    if (layout.colorAttachments[i].semantic == gfx::ColorAttachmentSemantic::Normal)
      normalAttachment = i;
    if (layout.colorAttachments[i].semantic == gfx::ColorAttachmentSemantic::ObjectId && i + 1 < layout.colorAttachmentCount &&
        layout.colorAttachments[i + 1].semantic == gfx::ColorAttachmentSemantic::Motion)
      gbufferAttachment = i;
  }
  // (gpu-1 piece 4) no colour text writes the motion blur's motion: its own pass's twin does (gx.hpp GenForm::MotionOnly)
  if (hashOut != nullptr)
    *hashOut = xxh3_hash(alphaCoverage, xxh3_hash(motionAttachment,
                         xxh3_hash(gbufferAttachment, xxh3_hash(dstAlphaMode, xxh3_hash(normalAttachment, xxh3_hash(config))))));
  return build_shader_source(config, dstAlphaMode, normalAttachment, gbufferAttachment, motionAttachment, alphaCoverage, gen);
}

} // namespace aurora::gx
