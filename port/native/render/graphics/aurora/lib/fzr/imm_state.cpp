// fzr::imm_state (render1-vk104, STAGE 2 rules 2 and 3: agent_docs/render1/what-made-it-run.md 10.J and 10.N session 2): THE
// IMMEDIATE DRAWS' STATE ON THE GAME THREAD, the renderer's decode called through ONE export (aurora_present_fzr_imm_state) by the
// game thread's capture (port/native/gfx/gfx_fzr_imm.c) at every immediate row's open. CORE: GameCube-generic.
//
// The game thread keeps, by instance, an opaque block of ours (Keep below): the register file (rec::Shadow's layout) as the SDK's
// shadow (__GXData's seven blocks) and our rows' shadows (sim_rules_geom.c: the BP words, the XF registers seen, the XF memory) left
// it, and the host-order values decoded from it (gen::Values). At a row's open only the
// value groups those sources feed are decoded again (rec::values_of by group), and the records the render worker reads are written
// into `out` for the caller to put in the run before the row. The seven blocks are compared HERE against the copy kept (one memcmp
// each); the rows' change bits are the caller's (it clears them after the call):
//   6 SHAPE   (rule 3; render1-vk105: THE SHAPE IS WHAT KEYS THE FORM) u32 its id (1, 2, .. in the frame), u64 its form key's hash
//             (form_key::canonical of the key the words stand for: what picks the shader and the pipeline), then THE 116 STRUCTURAL
//             WORDS of a state of that key (struct_sig: every register word rec::state_of reads, as it reads it, and the command byte |
//             the per-pixel lighting switch): written once a frame, when its key is new to the frame's stream
//   7 VALUES  (rule 2) u32 its version (1, 2, .. in the frame), u64 the PARTS it carries (bit i: k_parts' i; bit 63: the form's data,
//             FormData), then those parts' bytes in order: a part whose source changed and whose decoded bytes differ from the last
//             written (every part at a frame's first)
//   9 PROGRAM (render1-vk105) u32 its id (1, 2, .. in the frame), then the 104 Program words (rec::program_of: the family's structure
//             data the text reads): written once a frame, when its words are new to the frame's stream; the form's data names its id
// The worker keeps each by layer in stream order (models_draw.cpp). A frame's first call (`frame`) writes the values whole.
#include "imm_state.hpp"
#include "rec.hpp"
#include "shadow.hpp"
#include "../gx/gx.hpp"
#include "../gx/shader_info.hpp"
#include "../gfx/hash.hpp"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <unordered_map>
#include <vector>

namespace aurora::fzr::imm_state {
namespace {
constexpr uint32_t kBlocks = 7, kGxData = 0x500, kSig = 116;
constexpr uint16_t kAt[kBlocks] = {0x014, 0x07C, 0x100, 0x1B0, 0x204, 0x420, 0x45C};
constexpr uint16_t kN[kBlocks] = {0x68, 0x84, 0xB0, 0x30, 0x04, 0x3C, 0x88};
constexpr uint8_t kShape = 6, kValues = 7, kProgram = 9;
inline uint32_t be(const uint8_t* g, uint32_t at) noexcept {
  return uint32_t(g[at]) << 24 | uint32_t(g[at + 1]) << 16 | uint32_t(g[at + 2]) << 8 | g[at + 3];
}
// (render1-vk105) A STATE's ENTRY, kept for the run by its 116 words: its form key's number (the shape), its Program's number, its form's
// data; made once a state (rec::state_of over the words' register file, as the worker made its entry)
struct SigEnt {
  uint32_t sig[kSig];
  uint64_t canon = 0;
  uint32_t shape = 0, prog = 0;
  FormData fd{};
};
struct Keep {
  uint8_t g[kGxData] = {};
  uint32_t bp[272] = {}, cp[256] = {}, xf[0x1100] = {};
  uint8_t bpSeen[272] = {};
  gen::Values v{}, sent{};  // (sent: the parts as last written)
  FormData sentForm{};
  uint32_t values = 0, op = ~0u;
  bool have = false;
  // the states met (by their words' hash), the form keys' and the Programs' numbers (by key hash / words hash); each number's stamp
  // (the frame it was last written in) and its id in that frame
  std::unordered_map<uint64_t, std::vector<std::unique_ptr<SigEnt>>> sigs;
  size_t sigN = 0;
  std::unordered_map<uint64_t, uint32_t> shapeNo, progNo;
  std::vector<uint32_t> progWords;  // (kProgWords a number)
  std::vector<uint32_t> shapeStamp, shapeId, progStamp, progId;
  uint32_t stamp = 1, shapeIds = 0, progIds = 0;  // (stamp from 1: a number never written has 0)
  const SigEnt* cur = nullptr;
  rec::Shadow shadow() const noexcept { return rec::Shadow{bp, cp, xf, bpSeen}; }
};
// THE REGISTER FILE FROM THE SDK's SHADOW (the GameCube SDK's GXData layout; every BP word the register's 24 bits): the deleted
// packet reader's fill (packet_imm.cpp, git cca65ed), whole
void fill(const uint8_t* g, Keep& f) noexcept {
  const auto bp = [&](uint32_t r, uint32_t at) { f.bp[r] = be(g, at) & 0xFFFFFFu, f.bpSeen[r] = 1; };
  f.cp[0x50] = be(g, 0x14), f.cp[0x60] = be(g, 0x18);
  for (uint32_t i = 0; i < 8; i++)
    f.cp[0x70 + i] = be(g, 0x1C + 4 * i), f.cp[0x80 + i] = be(g, 0x3C + 4 * i), f.cp[0x90 + i] = be(g, 0x5C + 4 * i);
  bp(0x22, 0x7C);
  f.cp[0x30] = f.xf[0x1018] = be(g, 0x80), f.cp[0x40] = f.xf[0x1019] = be(g, 0x84);
  f.xf[0x100A] = be(g, 0xA8), f.xf[0x100B] = be(g, 0xAC), f.xf[0x100C] = be(g, 0xB0), f.xf[0x100D] = be(g, 0xB4);
  for (uint32_t i = 0; i < 8; i++)
    bp(0x30 + 2 * i, 0xB8 + 4 * i), bp(0x31 + 2 * i, 0xD8 + 4 * i);
  bp(0x20, 0xF8), bp(0x21, 0xFC);
  for (uint32_t i = 0; i < 8; i++)
    bp(0x28 + i, 0x100 + 4 * i);
  bp(0x27, 0x120), bp(0x25, 0x128), bp(0x26, 0x12C);
  for (uint32_t i = 0; i < 16; i++)
    bp(0xC0 + 2 * i, 0x130 + 4 * i), bp(0xC1 + 2 * i, 0x170 + 4 * i);
  for (uint32_t i = 0; i < 8; i++)
    bp(0xF6 + i, 0x1B0 + 4 * i);
  bp(0x41, 0x1D0), bp(0x42, 0x1D4), bp(0x40, 0x1D8), bp(0x43, 0x1DC);
  bp(0x00, 0x204);
  const uint32_t gen = f.bp[0x00];
  f.xf[0x103F] = gen & 0xFu, f.xf[0x1009] = gen >> 4 & 7u;
  for (uint32_t i = 0; i < 6; i++)
    f.xf[0x1020 + i] = be(g, 0x424 + 4 * i);
  f.xf[0x1026] = be(g, 0x420);
  {  // the viewport's XF words as the SDK's GXSetViewport(Jitter) makes them from the six it keeps
    const auto fv = [&](uint32_t at) {
      const uint32_t w = be(g, at);
      float v;
      std::memcpy(&v, &w, 4);
      return v;
    };
    const auto put = [&](uint32_t r, float v) { std::memcpy(&f.xf[r], &v, 4); };
    const float left = fv(0x43C), top = fv(0x440), width = fv(0x444), height = fv(0x448), nz = fv(0x44C), fz = fv(0x450);
    const float zmin = 1.6777215e7f * nz, zmax = 1.6777215e7f * fz;
    put(0x101A, width / 2.0f), put(0x101B, -height / 2.0f), put(0x101C, zmax - zmin);
    put(0x101D, 342.0f + (left + (width / 2.0f))), put(0x101E, 342.0f + (top + height / 2.0f)), put(0x101F, zmax);
  }
  f.bp[0x59] = (342u >> 1) | (342u >> 1) << 10, f.bpSeen[0x59] = 1;  // (GXInit's scissor box offset: never moved by a game)
  for (uint32_t i = 0; i < 8; i++) {
    const uint32_t img = i < 4 ? 0x88 + i : 0xA8 + (i - 4), mode = i < 4 ? 0x80 + i : 0xA0 + (i - 4);
    bp(img, 0x45C + 4 * i), bp(mode, 0x47C + 4 * i);
  }
}
// OUR ROWS' SHADOWS laid over it (the deleted VALUES overlay, packet_gma.cpp: what no GXData field keeps): the XF registers our rows
// saw sent, the BP words of the values (indirect matrices, TEV colours and konst, the fog, the alpha compare, the indirect stages)
constexpr uint16_t kBp[54] = {0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15,
                              0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F, 0x59, 0xE0, 0xE1, 0xE2, 0xE3,
                              0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xEB, 0xEC, 0xED, 0xEE, 0xEF, 0xF0, 0xF1, 0xF2,
                              0xF3, 0x100, 0x101, 0x102, 0x103, 0x104, 0x105, 0x106, 0x107};
void overlay_regs(const uint32_t* xf, const uint32_t* seen, Keep& f) noexcept {
  for (uint32_t k = 0; k < 0x60; ++k)
    if (seen[k >> 5] >> (k & 31u) & 1u)
      f.xf[0x1000 + k] = xf[0x680 + k];
}
void overlay_bp(const uint32_t* bp, Keep& f) noexcept {
  for (const uint16_t r : kBp)
    if (bp[r] != 0)
      f.bp[r] = bp[r] & 0xFFFFFFu, f.bpSeen[r] = 1;
}
// THE 116 STRUCTURAL WORDS (the deleted struct_sig, packet_imm.cpp): every register word state_of reads, as it reads it
void struct_sig(const Keep& f, uint8_t op, uint32_t* o) noexcept {
  uint32_t n = 0;
  const uint32_t fmt = op & 7u;
  o[n++] = op | (gx::ppl_on() ? 0x100u : 0u);
  for (const uint32_t r : {0x00u, 0x40u, 0x41u, 0x42u, 0x43u, 0x25u, 0x26u, 0x27u, 0xF3u})
    o[n++] = f.bp[r];
  o[n++] = f.bp[0xF1] >> 20 & 0xFu, o[n++] = f.bp[0xE8] >> 10 & 1u;
  for (uint32_t r = 0x10; r < 0x20; ++r)
    o[n++] = f.bp[r];
  for (uint32_t r = 0x28; r < 0x30; ++r)
    o[n++] = f.bp[r];
  for (uint32_t r = 0xC0; r < 0xE0; ++r)
    o[n++] = f.bp[r];
  for (uint32_t r = 0xF6; r < 0xFE; ++r)
    o[n++] = f.bp[r];
  o[n++] = f.cp[0x50], o[n++] = f.cp[0x60], o[n++] = f.cp[0x70 + fmt], o[n++] = f.cp[0x80 + fmt], o[n++] = f.cp[0x90 + fmt];
  for (uint32_t r = 0xB0; r < 0xBC; ++r)
    o[n++] = f.cp[r] & 0xFFu;
  for (uint32_t r = 0x100E; r < 0x1012; ++r)
    o[n++] = f.xf[r];
  o[n++] = f.xf[0x1018] & ~0x3Fu, o[n++] = f.xf[0x1019], o[n++] = f.xf[0x103F];
  for (uint32_t r = 0x1040; r < 0x1048; ++r)
    o[n++] = f.xf[r];
  for (uint32_t r = 0x1050; r < 0x1058; ++r)
    o[n++] = f.xf[r];
  if (n != kSig) [[unlikely]]
    std::abort();
}
// THE VALUES' PARTS in a VALUES record, in this order (byte ranges of gen::Values, each in the value group its source feeds): a matrix,
// a light, a group's other members. Bit 63 of a record's mask is the form's data (FormData)
struct Range {
  uint32_t group, at, n;
};
const gen::Values g_proto{};
#define FZR_AT(m) static_cast<uint32_t>(reinterpret_cast<const char*>(&g_proto.m) - reinterpret_cast<const char*>(&g_proto))
#define FZR_SPAN(a, b) FZR_AT(a), static_cast<uint32_t>(FZR_AT(b) + sizeof(g_proto.b) - FZR_AT(a))
std::vector<Range> make_parts() {
  std::vector<Range> p;
  p.push_back({FZR_REC_MTX, FZR_SPAN(currentPnMtx, currentPnMtx)});
  for (uint32_t i = 0; i < 10; ++i)
    p.push_back({FZR_REC_MTX, FZR_AT(pn) + i * uint32_t{sizeof g_proto.pn[0]}, uint32_t{sizeof g_proto.pn[0]}});
  for (uint32_t i = 0; i < 10; ++i)
    p.push_back({FZR_REC_MTX, FZR_AT(texMtx) + i * uint32_t{sizeof g_proto.texMtx[0]}, uint32_t{sizeof g_proto.texMtx[0]}});
  for (uint32_t i = 0; i < 20; ++i)
    p.push_back({FZR_REC_POST, FZR_AT(ptTexMtx) + i * uint32_t{sizeof g_proto.ptTexMtx[0]}, uint32_t{sizeof g_proto.ptTexMtx[0]}});
  for (uint32_t i = 0; i < 8; ++i)
    p.push_back({FZR_REC_LIGHT, FZR_AT(lights) + i * uint32_t{sizeof g_proto.lights[0]}, uint32_t{sizeof g_proto.lights[0]}});
  p.push_back({FZR_REC_LIGHT, FZR_SPAN(lightMask, chanAmb)});
  p.push_back({FZR_REC_TEV, FZR_SPAN(tevReg, konst)});
  p.push_back({FZR_REC_FOG, FZR_SPAN(fogType, fogType)});
  p.push_back({FZR_REC_FOG, FZR_SPAN(fogColor, fogRangeK)});
  p.push_back({FZR_REC_TEXV, FZR_SPAN(texScale, indScaleExp)});
  p.push_back({FZR_REC_VIEW, FZR_SPAN(logicalW, logicalLeft)});
  p.push_back({FZR_REC_VIEW, FZR_SPAN(proj, proj)});
  p.push_back({FZR_REC_LINE, FZR_SPAN(pointSize, lineMask)});
  if (p.size() > 63) [[unlikely]]
    std::abort();
  return p;
}
#undef FZR_SPAN
#undef FZR_AT
const std::vector<Range> k_parts = make_parts();
constexpr uint64_t kFormPart = 1ull << 63;
constexpr uint32_t kAllGroups = 1u << FZR_REC_MTX | 1u << FZR_REC_POST | 1u << FZR_REC_LIGHT | 1u << FZR_REC_TEV | 1u << FZR_REC_FOG |
                                1u << FZR_REC_TEXV | 1u << FZR_REC_VIEW | 1u << FZR_REC_LINE;
// the value groups each source feeds: GXData's blocks 0..6, then the rows' change bits (sim_rules_geom.c: 1 BP, 4 the XF registers
// seen, 8 the maps, 16 an XF memory row)
constexpr uint32_t kBlockGroups[kBlocks] = {0, 1u << FZR_REC_LIGHT | 1u << FZR_REC_MTX | 1u << FZR_REC_TEXV | 1u << FZR_REC_LINE,
                                            1u << FZR_REC_TEXV, 0, 0, 1u << FZR_REC_VIEW, 0};
uint32_t changed_groups(uint32_t ch) noexcept {
  return ((ch & 1u) != 0 ? 1u << FZR_REC_TEV | 1u << FZR_REC_FOG | 1u << FZR_REC_TEXV : 0u) |
         ((ch & 4u) != 0 ? 1u << FZR_REC_LIGHT | 1u << FZR_REC_MTX : 0u) |
         ((ch & 16u) != 0 ? 1u << FZR_REC_MTX | 1u << FZR_REC_POST | 1u << FZR_REC_LIGHT : 0u);
}
uint8_t* rec_head(uint8_t* p, uint8_t kind, uint32_t n) noexcept {
  p[0] = kind, p[1] = 0;
  const uint16_t z = static_cast<uint16_t>(n);
  std::memcpy(p + 2, &z, 2);
  return p + 4;
}
// (render1-vk105) a state's entry by its words (made at its first sight in the run: the key they stand for, as the worker made it)
const SigEnt* sig_entry(Keep& k, const uint32_t* sig) {
  const uint64_t h = xxh3_hash_s(sig, sizeof(uint32_t) * kSig, 0x5349474Eull);
  auto& list = k.sigs[h];
  for (const auto& e : list)
    if (std::memcmp(e->sig, sig, sizeof e->sig) == 0)
      return e.get();
  auto e = std::make_unique<SigEnt>();
  std::memcpy(e->sig, sig, sizeof e->sig);
  gx::PipelineConfig key{};
  {
    thread_local uint32_t bp[272], cp[256], xf[0x1100];
    thread_local uint8_t seen[272];
    std::memset(bp, 0, sizeof bp), std::memset(cp, 0, sizeof cp), std::memset(xf, 0, sizeof xf), std::memset(seen, 1, sizeof seen);
    sig_file(sig, bp, cp, xf);
    rec::state_of(rec::Shadow{bp, cp, xf, seen}, sig[0] & 0xFFu, key);
  }
  e->canon = xxh3_hash(form_key::canonical(key));
  if (const auto [it, fresh] = k.shapeNo.try_emplace(e->canon, static_cast<uint32_t>(k.shapeNo.size() + 1)); fresh)
    k.shapeStamp.push_back(0), k.shapeId.push_back(0), e->shape = it->second;
  else
    e->shape = it->second;
  form_key::Data d;
  form_key::data_of(key, d);
  FormData& f = e->fd;
  std::memcpy(f.tgMtx, d.tgMtx, 8), std::memcpy(f.tgPost, d.tgPost, 8);
  f.tgNorm = d.tgNorm, f.fogType = d.fogType, f.alphaRef[0] = d.alphaRef[0], f.alphaRef[1] = d.alphaRef[1];
  f.dstAlpha = d.dstAlpha, f.blend = d.blend, f.z = d.z;
  const gx::ShaderInfo own = gx::build_shader_info(key.shaderConfig, true);
  f.maps = static_cast<uint32_t>((own.sampledTextures | own.sampledIndTextures).to_ulong());
  bool indexed = false;
  for (const auto& a : key.shaderConfig.attrs)
    indexed = indexed || a.attrType == GX_INDEX8 || a.attrType == GX_INDEX16;
  f.flags = (d.reversed ? kFormReversed : 0u) | (indexed ? kFormIndexed : 0u) | (form_key::z_culls_all(d.z) ? kFormCulled : 0u);
  const uint32_t* pw = rec::program_of(key);
  const uint64_t ph = pw != nullptr ? xxh3_hash_s(pw, 4 * kProgWords, 0x50524F47ull) : 0;
  if (const auto [it, fresh] = k.progNo.try_emplace(ph, static_cast<uint32_t>(k.progNo.size() + 1)); fresh) {
    k.progStamp.push_back(0), k.progId.push_back(0);
    k.progWords.resize(k.progWords.size() + kProgWords, 0u);
    if (pw != nullptr)
      std::memcpy(k.progWords.data() + k.progWords.size() - kProgWords, pw, 4 * kProgWords);
    e->prog = it->second;
  } else {
    e->prog = it->second;
  }
  f.prog = 0;
  ++k.sigN;
  list.push_back(std::move(e));
  return list.back().get();
}
}  // namespace
void sig_file(const uint32_t* o, uint32_t* bp, uint32_t* cp, uint32_t* xf) noexcept {
  uint32_t n = 0;
  const uint32_t fmt = o[n++] & 7u;
  for (const uint32_t r : {0x00u, 0x40u, 0x41u, 0x42u, 0x43u, 0x25u, 0x26u, 0x27u, 0xF3u})
    bp[r] = o[n++];
  bp[0xF1] = o[n++] << 20, bp[0xE8] = o[n++] << 10;
  for (uint32_t r = 0x10; r < 0x20; ++r)
    bp[r] = o[n++];
  for (uint32_t r = 0x28; r < 0x30; ++r)
    bp[r] = o[n++];
  for (uint32_t r = 0xC0; r < 0xE0; ++r)
    bp[r] = o[n++];
  for (uint32_t r = 0xF6; r < 0xFE; ++r)
    bp[r] = o[n++];
  cp[0x50] = o[n++], cp[0x60] = o[n++], cp[0x70 + fmt] = o[n++], cp[0x80 + fmt] = o[n++], cp[0x90 + fmt] = o[n++];
  for (uint32_t r = 0xB0; r < 0xBC; ++r)
    cp[r] = o[n++];
  for (uint32_t r = 0x100E; r < 0x1012; ++r)
    xf[r] = o[n++];
  xf[0x1018] = o[n++], xf[0x1019] = o[n++], xf[0x103F] = o[n++];
  for (uint32_t r = 0x1040; r < 0x1048; ++r)
    xf[r] = o[n++];
  for (uint32_t r = 0x1050; r < 0x1058; ++r)
    xf[r] = o[n++];
}
// the worker's side: a VALUES record's parts over `v` and `form` (models_draw.cpp)
bool values_apply(const uint8_t* body, uint32_t size, gen::Values& v, FormData& form) noexcept {
  if (size < 12)
    return false;
  uint64_t mask;
  std::memcpy(&mask, body + 4, 8);
  uint32_t at = 12;
  for (uint32_t i = 0; i < k_parts.size(); ++i) {
    if ((mask >> i & 1u) == 0)
      continue;
    const Range& r = k_parts[i];
    if (at + r.n > size)
      return false;
    std::memcpy(reinterpret_cast<uint8_t*>(&v) + r.at, body + at, r.n);
    at += r.n;
  }
  if ((mask & kFormPart) != 0) {
    if (at + sizeof form > size)
      return false;
    std::memcpy(&form, body + at, sizeof form);
  }
  return true;
}
}  // namespace aurora::fzr::imm_state

using namespace aurora::fzr;
// THE EXPORT (the game thread, gfx_fzr_imm.c): `keep` the caller's instance's block (made at its first call); `gx` __GXData's 0x500
// bytes; `bp` / `xf` / `xfDirty` / `xfrSeen` sim_rules_geom.c's shadows (xfDirty's bits taken and cleared here); `changed` its change
// bits; `op` the row's command byte; `frame` 1 at a game frame's first row (everything again, the ids from 1). Writes the SHAPE, PROGRAM
// and VALUES records due into `out` (at most `cap` bytes), returns their bytes; ids[0] the shape in force (its id in the frame),
// ids[1] the values' version
extern "C" FZR_REC_API uint32_t aurora_present_fzr_imm_state(void** keep, const uint8_t* gx, const uint32_t* bp, const uint32_t* xf,
                                                             uint32_t* xfDirty, const uint32_t* xfrSeen, uint32_t changed, uint32_t op,
                                                             uint32_t frame, uint8_t* out, uint32_t cap, uint32_t* ids) {
  using namespace aurora::fzr::imm_state;
  if (*keep == nullptr)
    *keep = new (std::nothrow) Keep();
  auto* k = static_cast<Keep*>(*keep);
  if (k == nullptr)
    return 0;
  const bool whole = frame != 0 || !k->have;
  uint32_t blocks = 0;
  for (uint32_t b = 0; b < kBlocks; ++b)
    if (whole || std::memcmp(k->g + kAt[b], gx + kAt[b], kN[b]) != 0)
      std::memcpy(k->g + kAt[b], gx + kAt[b], kN[b]), blocks |= 1u << b;
  if (!k->have)
    changed |= 0x1Fu;
  if (blocks != 0 || (changed & 1u) != 0) {  // (the SDK's shadow and our BP words: the whole file again, cheap; the overlay over it)
    fill(k->g, *k);
    overlay_regs(xf, xfrSeen, *k);
    overlay_bp(bp, *k);
  } else if ((changed & 20u) != 0) {  // (an XF register new or changed: its words ride in the XF rows 0x1A0 .. 0x1B7 too)
    overlay_regs(xf, xfrSeen, *k);
  }
  if ((changed & 16u) != 0 || whole) {  // (the XF memory rows written since: those rows alone; every row at a frame's first: a
                                         // rollback's restore between frames moves the rows with no row bit)
    for (uint32_t w = 0; w < (0x6E0u / 4u + 31u) / 32u; ++w) {
      uint32_t m = whole ? ~0u : xfDirty[w];
      xfDirty[w] = 0;
      for (; m != 0; m &= m - 1u) {
        const uint32_t row = 32u * w + static_cast<uint32_t>(__builtin_ctz(m));
        if (row < 0x680u / 4u)
          std::memcpy(k->xf + 4 * row, xf + 4 * row, 16);
      }
    }
  }
  uint32_t groups = whole ? kAllGroups : changed_groups(changed);
  for (uint32_t b = 0; b < kBlocks; ++b)
    if ((blocks >> b & 1u) != 0)
      groups |= kBlockGroups[b];
  if (frame != 0) {  // (a frame's first: ids and versions from 1; the run's tables cleared past their bound, here where no id is held)
    ++k->stamp, k->values = 0, k->shapeIds = 0, k->progIds = 0;
    if (k->sigN > 8192) {
      k->sigs.clear(), k->shapeNo.clear(), k->progNo.clear(), k->progWords.clear();
      k->shapeStamp.clear(), k->shapeId.clear(), k->progStamp.clear(), k->progId.clear();
      k->sigN = 0, k->cur = nullptr;
    }
  }
  if (whole || k->cur == nullptr || blocks != 0 || (changed & 21u) != 0 || op != k->op) {
    uint32_t sig[kSig];
    struct_sig(*k, static_cast<uint8_t>(op), sig);
    k->op = op;
    if (k->cur == nullptr || std::memcmp(sig, k->cur->sig, sizeof sig) != 0)
      k->cur = sig_entry(*k, sig);
  }
  const SigEnt& e = *k->cur;
  uint32_t n = 0;
  // THE SHAPE (rule 3): its key new to the frame's stream
  const uint32_t si = e.shape - 1, pi = e.prog - 1;
  if (k->shapeStamp[si] != k->stamp) {
    k->shapeStamp[si] = k->stamp, k->shapeId[si] = ++k->shapeIds;
    const uint32_t bytes = 4 + 4 + 8 + 4 * kSig;
    if (n + bytes <= cap) {
      uint8_t* q = rec_head(out + n, kShape, bytes);
      std::memcpy(q, &k->shapeId[si], 4), std::memcpy(q + 4, &e.canon, 8), std::memcpy(q + 12, e.sig, sizeof e.sig);
      n += bytes;
    }
  }
  // THE PROGRAM: its words new to the frame's stream
  if (k->progStamp[pi] != k->stamp) {
    k->progStamp[pi] = k->stamp, k->progId[pi] = ++k->progIds;
    const uint32_t bytes = 4 + 4 + 4 * kProgWords;
    if (n + bytes <= cap) {
      uint8_t* q = rec_head(out + n, kProgram, bytes);
      std::memcpy(q, &k->progId[pi], 4), std::memcpy(q + 4, k->progWords.data() + size_t{pi} * kProgWords, 4 * kProgWords);
      n += bytes;
    }
  }
  // THE VALUES (rule 2): the parts whose source changed and whose bytes differ from the last written; the form's data when it differs
  if (groups != 0)
    rec::values_of(k->shadow(), groups, k->v);
  FormData form = e.fd;
  form.prog = k->progId[pi];
  uint64_t mask = 0;
  uint32_t body = 12;
  const auto* vb = reinterpret_cast<const uint8_t*>(&k->v);
  auto* sb = reinterpret_cast<uint8_t*>(&k->sent);
  for (uint32_t i = 0; i < k_parts.size(); ++i) {
    const Range& r = k_parts[i];
    if (whole || ((groups >> r.group & 1u) != 0 && std::memcmp(vb + r.at, sb + r.at, r.n) != 0))
      mask |= 1ull << i, body += r.n;
  }
  if (whole || std::memcmp(&form, &k->sentForm, sizeof form) != 0)
    mask |= kFormPart, body += sizeof form;
  if (mask != 0) {
    ++k->values;
    const uint32_t bytes = (4 + body + 3u) & ~3u;
    if (n + bytes <= cap) {
      uint8_t* q = rec_head(out + n, kValues, bytes);
      std::memcpy(q, &k->values, 4), std::memcpy(q + 4, &mask, 8);
      uint32_t at = 12;
      for (uint32_t i = 0; i < k_parts.size(); ++i)
        if ((mask >> i & 1u) != 0) {
          const Range& r = k_parts[i];
          std::memcpy(q + at, vb + r.at, r.n), std::memcpy(sb + r.at, vb + r.at, r.n), at += r.n;
        }
      if ((mask & kFormPart) != 0)
        std::memcpy(q + at, &form, sizeof form), std::memcpy(&k->sentForm, &form, sizeof form), at += sizeof form;
      if (4 + at < bytes)
        std::memset(q + at, 0, bytes - 4 - at);
      n += bytes;
    }
  }
  k->have = true;
  ids[0] = k->shapeId[si], ids[1] = k->values;
  return n;
}
