// fzr::text: the text back end T (text.hpp says what and why). NO gpu:: in this file: the seam is gx::create_pipeline_text.
#include "text.hpp"

#include <cstring>

#include "../gx/gx.hpp"

#include <cctype>
#include <unordered_map>

namespace aurora::fzr::text {
namespace {
using namespace aurora::gx;
// THE DECODE: the Program's words into the stage writer's input, the exact inverse of uber::program_from_gx (uber.hpp's layout).
// What the words leave out is the canonical value the encoder's reductions imply (a texgen's matrix chosen by the vertex's
// index: GX_IDENTITY; a direct attribute's array order: none). PRIVATE: the GX key types end here (step 10 moves the writer)
void state_of(const uber::Program& p, const Class& k, ShaderConfig& c) noexcept {
  c = ShaderConfig{};
  const uint32_t* w = p.w;
  c.fogType = k.fogType != GX_FOG_NONE ? GX_FOG_PERSP_LIN : GX_FOG_NONE;  // (form_key.hpp: the draw's type is the record's)
  c.fogRangeEnabled = k.rangeFog ? 1 : 0;
  c.logicOutput = k.logicOutput & 3u;
  c.perPixelLight = k.perPixelLight ? 1 : 0;
  c.lineMode = k.lineMode & 3u;
  // w0, w1
  c.tevStageCount = (w[0] & 15u) + 1u;
  c.alphaCompare.comp0 = static_cast<GXCompare>(w[0] >> 8 & 7u);
  c.alphaCompare.op = static_cast<GXAlphaOp>(w[0] >> 11 & 3u);
  c.alphaCompare.comp1 = static_cast<GXCompare>(w[0] >> 13 & 7u);
  c.alphaCompare.ref0 = w[0] >> 16 & 255u;
  c.alphaCompare.ref1 = w[0] >> 24 & 255u;
  for (uint32_t t = 0; t < 4 && t < c.tevSwapTable.size(); ++t) {
    const uint32_t b = w[1] >> (8 * t) & 255u;
    c.tevSwapTable[t] = TevSwap{static_cast<GXTevColorChan>(b & 3u), static_cast<GXTevColorChan>(b >> 2 & 3u),
                                static_cast<GXTevColorChan>(b >> 4 & 3u), static_cast<GXTevColorChan>(b >> 6 & 3u)};
  }
  // the stages
  for (uint32_t i = 0; i < c.tevStageCount && i < MaxTevStages; ++i) {
    auto& s = c.tevStages[i];
    const uint32_t A = w[uber::kS + 4 * i], B = w[uber::kS + 4 * i + 1], C = w[uber::kS + 4 * i + 2], D = w[uber::kS + 4 * i + 3];
    s.colorPass.a = static_cast<GXTevColorArg>(A & 15u), s.colorPass.b = static_cast<GXTevColorArg>(A >> 4 & 15u);
    s.colorPass.c = static_cast<GXTevColorArg>(A >> 8 & 15u), s.colorPass.d = static_cast<GXTevColorArg>(A >> 12 & 15u);
    s.colorOp.op = static_cast<GXTevOp>(A >> 16 & 15u), s.colorOp.bias = static_cast<GXTevBias>(A >> 20 & 3u);
    s.colorOp.scale = static_cast<GXTevScale>(A >> 22 & 3u), s.colorOp.clamp = (A >> 24 & 1u) != 0;
    s.colorOp.outReg = static_cast<GXTevRegID>(A >> 25 & 3u);
    s.alphaPass.a = static_cast<GXTevAlphaArg>(B & 7u), s.alphaPass.b = static_cast<GXTevAlphaArg>(B >> 3 & 7u);
    s.alphaPass.c = static_cast<GXTevAlphaArg>(B >> 6 & 7u), s.alphaPass.d = static_cast<GXTevAlphaArg>(B >> 9 & 7u);
    s.alphaOp.op = static_cast<GXTevOp>(B >> 12 & 15u), s.alphaOp.bias = static_cast<GXTevBias>(B >> 16 & 3u);
    s.alphaOp.scale = static_cast<GXTevScale>(B >> 18 & 3u), s.alphaOp.clamp = (B >> 20 & 1u) != 0;
    s.alphaOp.outReg = static_cast<GXTevRegID>(B >> 21 & 3u);
    const uint32_t coord = C & 15u, map = C >> 4 & 15u, chan = C >> 8 & 7u;
    s.texCoordId = coord == 15u ? GX_TEXCOORD_NULL : static_cast<GXTexCoordID>(coord);
    s.texMapId = map == 15u ? GX_TEXMAP_NULL : static_cast<GXTexMapID>(map);
    s.channelId = chan == 0 ? GX_COLOR0A0 : chan == 1 ? GX_COLOR1A1 : chan == 3 ? GX_ALPHA_BUMP : chan == 4 ? GX_ALPHA_BUMPN : GX_COLOR_NULL;
    s.tevSwapRas = static_cast<GXTevSwapSel>(C >> 11 & 3u), s.tevSwapTex = static_cast<GXTevSwapSel>(C >> 13 & 3u);
    s.kcSel = static_cast<GXTevKColorSel>(C >> 15 & 31u), s.kaSel = static_cast<GXTevKAlphaSel>(C >> 20 & 31u);
    s.indTexStage = static_cast<GXIndTexStageID>(D & 3u), s.indTexFormat = static_cast<GXIndTexFormat>(D >> 2 & 3u);
    s.indTexBiasSel = static_cast<GXIndTexBiasSel>(D >> 4 & 7u), s.indTexAlphaSel = static_cast<GXIndTexAlphaSel>(D >> 7 & 3u);
    s.indTexMtxId = static_cast<GXIndTexMtxID>(D >> 9 & 15u), s.indTexWrapS = static_cast<GXIndTexWrap>(D >> 13 & 7u);
    s.indTexWrapT = static_cast<GXIndTexWrap>(D >> 16 & 7u), s.indTexAddPrev = (D >> 19 & 1u) != 0;
  }
  // the indirect stages (I words: each one a stage reads)
  for (uint32_t n = 0; n < 4 && n < MaxIndStages; ++n) {
    const uint32_t I = w[uber::kI + n];
    if ((I >> 14 & 1u) == 0)
      continue;
    c.indStages[n] = IndStage{static_cast<GXTexCoordID>(I & 7u), static_cast<GXTexMapID>(I >> 3 & 7u), static_cast<GXIndTexScale>(I >> 6 & 15u),
                              static_cast<GXIndTexScale>(I >> 10 & 15u)};
    c.numIndStages = n + 1;
  }
  // (an indirect stage that exists but no stage reads it: no I word; the D word's bit 23, "its stage exists and its bump alpha is
  // selected", says it was there: the encoder's hasInd. The text never reads it, the count is kept for the round trip)
  for (uint32_t i = 0; i < c.tevStageCount && i < MaxTevStages; ++i)
    if ((w[uber::kS + 4 * i + 3] >> 23 & 1u) != 0 && c.tevStages[i].indTexStage >= c.numIndStages)
      c.numIndStages = c.tevStages[i].indTexStage + 1u;
  // the vertex side (V words)
  const uint32_t* v = w + uber::kV;
  c.vtxStride = static_cast<u8>(v[0] & 255u);
  for (uint32_t a = 0; a <= GX_VA_TEX7 && a < MaxVtxAttr; ++a) {
    const uint32_t x = v[1 + a];
    if ((x & 3u) == 0)
      continue;
    auto& m = c.attrs[a];
    m.attrType = static_cast<u8>(x & 3u);
    m.offset = static_cast<u8>(x >> 2 & 255u);
    m.compType = static_cast<u8>(x >> 10 & 7u);
    m.cnt = static_cast<u8>(x >> 13 & 15u);
    m.frac = static_cast<u8>(x >> 17 & 31u);
    m.le = (x >> 22 & 1u) != 0;
    m.stride = static_cast<u8>(x >> 23 & 255u);
    m.nbt3 = (x >> 31 & 1u) != 0;
  }
  for (uint32_t i = 0; i < 4 && i < MaxColorChannels; ++i) {
    const uint32_t b = v[22] >> (8 * i) & 255u;
    auto& cc = c.colorChannels[i];
    cc.lightingEnabled = (b & 1u) != 0;
    cc.matSrc = (b & 2u) != 0 ? GX_SRC_VTX : GX_SRC_REG;
    cc.ambSrc = (b & 4u) != 0 ? GX_SRC_VTX : GX_SRC_REG;
    cc.diffFn = static_cast<GXDiffuseFn>(b >> 3 & 3u);
    cc.attnFn = static_cast<GXAttnFn>(b >> 5 & 3u);
  }
  for (uint32_t n = 0; n < 8 && n < MaxTexCoord; ++n) {
    const uint32_t t = v[23 + n];
    auto& g = c.tcgs[n];
    if ((t >> 31 & 1u) == 0)
      continue;
    g.src = static_cast<GXTexGenSrc>(t & 31u);
    g.type = static_cast<GXTexGenType>(t >> 5 & 15u);
    const uint32_t msel = t >> 9 & 3u;
    g.mtx = msel == 1 ? static_cast<GXTexMtx>((t >> 11 & 31u) * 3u) : GX_IDENTITY;
    g.normalize = (t >> 16 & 1u) != 0;
    g.postMtx = (t >> 17 & 1u) != 0 ? static_cast<GXPTTexMtx>(GX_PTTEXMTX0 + (t >> 18 & 31u) * 3u) : GX_PTIDENTITY;
    g.embossSrc = static_cast<u8>(t >> 24 & 7u);
  }
}
DstAlphaMode dst_mode(uint8_t m) noexcept {
  return m == 1 ? DstAlphaMode::Replace : m == 2 ? DstAlphaMode::DualSource : m == 3 ? DstAlphaMode::BlendData : DstAlphaMode::None;
}
uint32_t att(uint8_t a) noexcept { return a == 0xFF ? UINT32_MAX : a; }
}  // namespace

Shape shape_of(const uber::Program& p, const Class& k) {
  ShaderConfig c;
  state_of(p, k, c);
  GenForm g{};
  g.ask = k.ask;
  (void)build_shader_source(c, DstAlphaMode::None, UINT32_MAX, UINT32_MAX, UINT32_MAX, false, &g);
  return Shape{g.maps, g.flags, g.headVec4, g.blockVec4, std::move(g.rec)};
}

std::string text_from_program(const uber::Program& p, const Class& k, std::string_view head, Shape* shape) {
  ShaderConfig c;
  state_of(p, k, c);
  GenForm g{};
  g.head = head;
  g.ask = k.ask;
  std::string s = build_shader_source(c, dst_mode(k.dstAlpha), att(k.normalAttachment), att(k.gbufferAttachment), att(k.motionAttachment),
                                      k.alphaCoverage, &g);
  if (shape != nullptr)
    *shape = Shape{g.maps, g.flags, g.headVec4, g.blockVec4, std::move(g.rec)};
  return s;
}

uber::Program round_trip(const uber::Program& p, const Class& k) {
  ShaderConfig c;
  state_of(p, k, c);
  return uber::program_from_gx(c);
}
}  // namespace aurora::fzr::text

namespace aurora::fzr::text {
// (the seam's own: gx::create_pipeline_text builds the fixed state's PipelineConfig around the decoded state; declared there only)
void seam_state(const uber::Program& p, const Class& k, gx::ShaderConfig& c) noexcept { state_of(p, k, c); }
}  // namespace aurora::fzr::text

// ---- THE TWO STAGES OF A TEXT (text.hpp stages; render1-vk20) ----
namespace aurora::fzr::text {
namespace {
bool id_char(char c) noexcept { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; }
// the identifier that ends at or before `end` (spaces, `[...]` sizes and `;` skipped back over)
std::string_view ident_before(std::string_view s, size_t end) noexcept {
  size_t e = std::min(end, s.size());
  while (e > 0 && !id_char(s[e - 1])) {
    if (s[e - 1] == ']') {
      while (e > 0 && s[e - 1] != '[')
        --e;
    }
    if (e > 0)
      --e;
  }
  size_t b = e;
  while (b > 0 && id_char(s[b - 1]))
    --b;
  return s.substr(b, e - b);
}
struct Decl {
  std::string_view text;
  std::vector<std::string_view> names;
};
// one declaration's names: a function's or a struct's or a constant's own, a global's, a binding's (an anonymous block's: its
// members, which are global names in GLSL; a block with an instance: the instance)
void name_decl(Decl& d) {
  const std::string_view t = d.text;
  const std::string_view first = t.substr(0, t.find('\n'));
  if (t.starts_with("struct ")) {
    size_t b = 7, e = b;
    while (e < t.size() && id_char(t[e]))
      ++e;
    d.names.push_back(t.substr(b, e - b));
  } else if (t.starts_with("const ")) {
    d.names.push_back(ident_before(t, t.find('=')));
  } else if (t.starts_with("layout(")) {
    const size_t open = t.find('{');
    if (open == std::string_view::npos) {
      d.names.push_back(ident_before(t, t.rfind(';')));
    } else {
      const size_t close = t.rfind('}');
      const std::string_view inst = ident_before(t, t.rfind(';'));
      if (t.find_first_not_of(" ;\n", close + 1) != std::string_view::npos && !inst.empty() && inst.data() > t.data() + close) {
        d.names.push_back(inst);
      } else {
        for (size_t at = open + 1; at < close;) {
          const size_t semi = t.find(';', at);
          if (semi == std::string_view::npos || semi > close)
            break;
          const std::string_view member = t.substr(at, semi - at);
          d.names.push_back(ident_before(member, member.find('[') != std::string_view::npos ? member.find('[') : member.size()));
          at = semi + 1;
        }
      }
    }
  } else {
    const size_t paren = first.find('('), eq = first.find('=');
    if (paren != std::string_view::npos && (eq == std::string_view::npos || paren < eq))
      d.names.push_back(ident_before(first, paren));
    else
      d.names.push_back(ident_before(first, eq != std::string_view::npos ? eq : first.find(';')));
  }
}
}  // namespace

Stages stages(std::string_view text) {
  // the declarations: a new one at each line that starts at the first column (a closing brace's line continues the one before)
  std::vector<Decl> decls;
  for (size_t at = 0; at < text.size();) {
    size_t end = text.find('\n', at);
    end = end == std::string_view::npos ? text.size() : end + 1;
    const char c = text[at];
    const bool starts = c != ' ' && c != '\t' && c != '}' && c != '\n' && c != '\r';
    if (starts || decls.empty())
      decls.push_back(Decl{text.substr(at, end - at), {}});
    else
      decls.back().text = std::string_view(decls.back().text.data(), static_cast<size_t>(text.data() + end - decls.back().text.data()));
    at = end;
  }
  std::unordered_map<std::string_view, size_t> by;
  for (size_t i = 0; i < decls.size(); ++i) {
    if (decls[i].text.starts_with("//")) 
      continue;  // (a comment: no names, never reached)
    name_decl(decls[i]);
    for (const auto n : decls[i].names)
      if (!n.empty())
        by.emplace(n, i);
  }
  const auto one = [&](std::string_view entry) -> std::string {
    const auto it = by.find(entry);
    if (it == by.end())
      return {};
    std::vector<uint8_t> on(decls.size(), 0);
    std::vector<size_t> work{it->second};
    on[it->second] = 1;
    while (!work.empty()) {
      const std::string_view t = decls[work.back()].text;
      work.pop_back();
      for (size_t i = 0; i < t.size();) {
        if (!id_char(t[i])) {
          ++i;
          continue;
        }
        size_t e = i;
        while (e < t.size() && id_char(t[e]))
          ++e;
        // (a member after '.', or a number, names no declaration)
        if (std::isdigit(static_cast<unsigned char>(t[i])) == 0 && (i == 0 || t[i - 1] != '.'))
          if (const auto f = by.find(t.substr(i, e - i)); f != by.end() && on[f->second] == 0)
            on[f->second] = 1, work.push_back(f->second);
        i = e;
      }
    }
    std::string out = "#version 460\n";
    for (size_t i = 0; i < decls.size(); ++i) {
      if (on[i] == 0)
        continue;
      if (i != it->second) {
        out += decls[i].text;
        continue;
      }
      std::string_view t = decls[i].text;  // (the entry: its name main's)
      const size_t p = t.find(entry);
      out.append(t.substr(0, p)).append("main").append(t.substr(p + entry.size()));
    }
    // (render1-vk38) the extensions a stage's text uses: the texture arrays' index qualifier, the wave's operations
    std::string ext;
    if (out.find("nonuniformEXT(") != std::string::npos)
      ext += "#extension GL_EXT_nonuniform_qualifier : require\n";
    if (out.find("subgroup") != std::string::npos)
      ext += "#extension GL_KHR_shader_subgroup_ballot : require\n";
    if (!ext.empty())
      out.insert(std::strlen("#version 460\n"), ext);
    return out;
  };
  return Stages{one("fzr_vs"), one("fzr_fs")};
}
}  // namespace aurora::fzr::text
