// fzr::rec's KEPT DECODE (render1-vk30, plan step 10 cut D2(c)): what is left of the recorder once its rows, ids, writers,
// arenas, texture sets and starts are deleted (rec.cpp, gone). GX register words decoded on the stream's thread from what the
// packets carry, no record and no shadow of the command stream: the FORM TABLE by key (intern_form / key_of: the packet route's
// form ids), the TEXTURE RECORD of a map from a register file (tex_record_of: its content from texwrite's pages), the COPY / CLEAR
// RECORD of a COPY packet (copy_from, copy_take ..), the host words (host_from_words, ident_from), THE FALLBACKS' ONE COUNT, and
// the host's stage clocks' entry (aurora_present_stage_cpu*). The register shadow's own decode (values_of, state_of, target_of)
// is shadow.cpp's.
#include "rec.hpp"

#include "stagecpu.hpp"
#include "fzr.hpp"
#include "gen.hpp"
#include "imm_seed.hpp"
#include "../gx/gx.hpp"
#include "../gx/gbuffer.hpp"
#include "../gx/mblur.hpp"
#include "../gx/pipeline.hpp"
#include "../gx/shader_info.hpp"
#include "../gx/texture.hpp"
#include "../gfx/hash.hpp"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

extern "C" {
// (nogxT, AURORA_STAGE_CPU) the host's own stages of this thread, summed there (time stamp counter cycles) and handed in once a frame
uint32_t aurora_present_stage_cpu_on(void) { return aurora::fzr::stagecpu::wanted() ? 1u : 0u; }
void aurora_present_stage_cpu(const char* what, uint64_t cycles, uint64_t n, uint64_t bytes) {
  if (aurora::fzr::stagecpu::on())
    aurora::fzr::stagecpu::add(what, cycles, cycles, n, bytes);
}
}

namespace aurora::fzr::rec {
namespace {
inline uint32_t rg(uint32_t v, uint32_t n, uint32_t at) noexcept { return v >> at & ((1u << n) - 1u); }  // (a register's field)
inline uint64_t mix64(uint64_t a, uint64_t b) noexcept {
  uint64_t x = a ^ (b + 0x9E3779B97F4A7C15ull + (a << 6) + (a >> 2));
  x ^= x >> 33, x *= 0xFF51AFD7ED558CCDull, x ^= x >> 33;
  return x;
}
// THE FORM TABLE: a key the packets' readers met (intern_form), by its id, for the run
struct FormRow {
  gx::PipelineConfig key;
  uint64_t gen = 0;
  uint8_t maps = 0;  // the GX maps the key's stages sample (gx build_shader_info)
};
std::mutex g_tableLock;
std::unordered_map<uint64_t, std::unique_ptr<FormRow>> g_forms;
std::atomic<uint64_t> g_formsBuilt{0};
uint32_t tex_bytes(uint32_t w, uint32_t h, uint32_t fmt, uint32_t levels) noexcept {  // GX's tiling: blocks of 32 bytes (RGBA8: 64)
  uint32_t bw = 4, bh = 4, bb = 32;
  if (fmt == GX_TF_I4 || fmt == GX_TF_C4 || fmt == GX_TF_CMPR)
    bw = 8, bh = 8;
  else if (fmt == GX_TF_I8 || fmt == GX_TF_IA4 || fmt == GX_TF_C8)
    bw = 8, bh = 4;
  else if (fmt == GX_TF_RGBA8)
    bb = 64;
  uint64_t total = 0;
  for (uint32_t l = 0; l < levels; l++) {
    total += uint64_t{(w + bw - 1) / bw} * ((h + bh - 1) / bh) * bb;
    w = w > 1 ? w >> 1 : 1, h = h > 1 ? h >> 1 : 1;
  }
  return total > 0x02000000u ? 0x02000000u : static_cast<uint32_t>(total);
}
// THE STREAM'S CONTENT (cut D2(a)): texwrite's 1 KiB pages (gx::texture::content_serial), fed by the host's MEM_WRITTEN
uint64_t content_of(uint32_t phys, uint32_t bytes) noexcept { return gx::texture::content_serial(phys, bytes); }
}  // namespace

const gx::PipelineConfig* key_of(uint64_t form, uint64_t* genForm) noexcept {
  const std::lock_guard lock{g_tableLock};
  const auto it = g_forms.find(form);
  if (it == g_forms.end() || it->second == nullptr)
    return nullptr;
  if (genForm != nullptr)
    *genForm = it->second->gen;
  return &it->second->key;
}

// ---- THE COPY / CLEAR RECORD (rec9; the COPY packet's since render1-vk27) ----
void copy_from(const fzr_rec_copy& raw, CopyRecord& c) noexcept {
  c = CopyRecord{};
  c.raw = raw;
  const uint32_t v = raw.control;
  c.toDisplay = rg(v, 1, 14) != 0, c.clear = rg(v, 1, 11) != 0, c.halfScale = rg(v, 1, 9) != 0, c.intensity = rg(v, 1, 15) != 0;
  c.clampTop = rg(v, 1, 0) != 0, c.clampBottom = rg(v, 1, 1) != 0, c.yInvert = rg(v, 1, 10) != 0, c.gamma = rg(v, 2, 7);
  c.src[0] = static_cast<int32_t>(rg(raw.srcPos, 10, 0)), c.src[1] = static_cast<int32_t>(rg(raw.srcPos, 10, 10));
  c.src[2] = static_cast<int32_t>(rg(raw.srcSize, 10, 0) + 1), c.src[3] = static_cast<int32_t>(rg(raw.srcSize, 10, 10) + 1);
  c.destPhys = (raw.dest & 0x001FFFFFu) << 5;
  // the pixel format: gx regs.cpp decode_pixel_fmt (BP 0x43, and BP 0x42's YUV kind)
  switch (rg(raw.peCtrl, 3, 0)) {
  case 0: c.pixelFmt = GX_PF_RGB8_Z24; break;
  case 1: c.pixelFmt = GX_PF_RGBA6_Z24; break;
  case 2: c.pixelFmt = GX_PF_RGB565_Z16; break;
  case 3: c.pixelFmt = GX_PF_Z24; break;
  case 4: {
    const uint32_t k = rg(raw.cmode1, 2, 9);
    c.pixelFmt = k == 1 ? GX_PF_U8 : k == 2 ? GX_PF_V8 : GX_PF_Y8;
    break;
  }
  case 5: c.pixelFmt = GX_PF_YUV420; break;
  default: c.pixelFmt = GX_PF_RGB8_Z24; break;
  }
  c.zFmt = rg(raw.peCtrl, 3, 3);
  c.colorUpdate = rg(raw.cmode0, 1, 3) != 0, c.alphaUpdate = rg(raw.cmode0, 1, 4) != 0, c.depthUpdate = rg(raw.zmode, 1, 4) != 0;
  c.clearColor = c.clear && c.colorUpdate;
  c.clearAlpha = c.clear && c.alphaUpdate && c.pixelFmt == GX_PF_RGBA6_Z24;
  c.clearDepth = c.clear && c.depthUpdate;
  c.clearRGBA[0] = static_cast<float>(rg(raw.clearAR, 8, 0)) / 255.f, c.clearRGBA[3] = static_cast<float>(rg(raw.clearAR, 8, 8)) / 255.f;
  c.clearRGBA[2] = static_cast<float>(rg(raw.clearGB, 8, 0)) / 255.f, c.clearRGBA[1] = static_cast<float>(rg(raw.clearGB, 8, 8)) / 255.f;
  c.clearZ = rg(raw.clearZ, 24, 0);
  // the vertical filter's rows and the y scale (the display copy's, as the GX path's copy_xfb makes them)
  const auto k = [&](uint32_t i) {
    return static_cast<float>((i < 4 ? raw.filter[4] >> (6 * i) : raw.filter[5] >> (6 * (i - 4))) & 0x3Fu);
  };
  c.filterRows[0] = k(0) + k(1), c.filterRows[1] = k(2) + k(3) + k(4), c.filterRows[2] = k(5) + k(6);
  const uint32_t ys = raw.yScale & 0x1FFu;
  if (ys != 0)
    c.yScale = c.yInvert ? 256.f / static_cast<float>(ys) : static_cast<float>(ys) / 256.f;
  if (c.toDisplay) {
    c.width = static_cast<uint32_t>(c.src[2] > 1 ? c.src[2] : 1);
    const float lines = 1.f + static_cast<float>(c.src[3] - 1) * c.yScale;
    c.height = lines > 1.f ? static_cast<uint32_t>(lines) : 1u;
    c.format = 0;
    return;
  }
  // a texture copy: its size (gx regs.cpp resolve_tex_copy_destination_from_bp) and format (decode_tex_copy_format)
  uint32_t w = static_cast<uint32_t>(c.src[2] > 1 ? c.src[2] : 1), h = static_cast<uint32_t>(c.src[3] > 1 ? c.src[3] : 1);
  if (c.halfScale)
    w = (w + 1u) / 2u > 1u ? (w + 1u) / 2u : 1u, h = (h + 1u) / 2u > 1u ? (h + 1u) / 2u : 1u;
  c.width = w, c.height = h;
  const uint32_t t = rg(v, 4, 3), real = t / 2 + (t & 1u) * 8u;
  if (c.pixelFmt == GX_PF_Z24) {
    switch (real) {
    case 0x0: c.format = GX_CTF_Z4; return;
    case 0x1: case 0x8: c.format = GX_TF_Z8; return;
    case 0x6: c.format = GX_TF_Z24X8; return;
    case 0x9: c.format = GX_CTF_Z8M; return;
    case 0xA: c.format = GX_CTF_Z8L; return;
    case 0xB: c.format = GX_TF_Z16; return;
    case 0xC: c.format = GX_CTF_Z16L; return;
    default: break;
    }
  }
  switch (real) {
  case 0x0: c.format = c.intensity ? GX_TF_I4 : GX_CTF_R4; break;
  case 0x1: c.format = GX_TF_I8; break;
  case 0x2: c.format = c.intensity ? GX_TF_IA4 : GX_CTF_RA4; break;
  case 0x3: c.format = c.intensity ? GX_TF_IA8 : GX_CTF_RA8; break;
  case 0x4: c.format = GX_TF_RGB565; break;
  case 0x5: c.format = GX_TF_RGB5A3; break;
  case 0x6: c.format = GX_TF_RGBA8; break;
  case 0x7: c.format = GX_CTF_A8; break;
  case 0x8: c.format = c.intensity ? GX_TF_I8 : GX_CTF_R8; break;
  case 0x9: c.format = GX_CTF_G8; break;
  case 0xA: c.format = GX_CTF_B8; break;
  case 0xB: c.format = GX_CTF_RG8; break;
  case 0xC: c.format = GX_CTF_GB8; break;
  default: c.format = GX_TF_RGBA8; break;
  }
}
namespace {
CopyRecord g_copy;            // the newest copy record in the stream
bool g_copyNow = false;       // ... and its copy being made (copy_now: from copy_take to copy_done)
bool g_copyStart = false;     // (nogx5) the stream's start copy record taken (copy_newest: the clear in force before any copy)
std::unordered_map<uint32_t, CopyRecord> g_copyAt;  // IS THIS ADDRESS A COPY TARGET: the newest copy to a texture by destination
}  // namespace
const CopyRecord* copy_now() noexcept { return g_copyNow ? &g_copy : nullptr; }
const CopyRecord* copy_newest() noexcept { return g_copy.raw.serial != 0 || g_copyStart ? &g_copy : nullptr; }
const CopyRecord* copy_at(uint32_t phys) noexcept {
  const auto it = g_copyAt.find(phys);
  return it != g_copyAt.end() ? &it->second : nullptr;
}
// (render1-vk27) THE COPY PACKET's record (stream.cpp packet_in): the newest copy, and the copy being made until copy_done
void copy_take(const fzr_rec_copy& raw) noexcept {
  if ((raw.seen & FZR_REC_COPY_START) != 0) {  // (nogx5) THE STREAM'S START COPY RECORD: the clear in force, no copy command
    copy_from(raw, g_copy);
    g_copyStart = true;
    return;
  }
  copy_from(raw, g_copy);
  if (!g_copy.toDisplay) {
    if (g_copyAt.size() >= 4096)
      g_copyAt.clear();  // (a bound: the table starts again)
    g_copyAt[g_copy.destPhys] = g_copy;
  }
  g_copyNow = true;
}
void copy_done() noexcept { g_copyNow = false; }

// ---- (nogx4) THE FALLBACKS' ONE COUNT (rec.hpp) ----
namespace {
struct Fall {
  std::atomic<const char*> who{nullptr};
  std::atomic<uint32_t> line{0};
  std::atomic<uint64_t> n[kFallWhys]{};
  std::atomic<uint64_t> after{0};  // (nogx10) of them, after the cover lifted
};
std::atomic<bool> g_fallLifted{false};
std::atomic<bool> g_fallUnder{false};  // (nogx11: fallback_under)
constexpr size_t kFalls = 48;
Fall g_falls[kFalls];
std::atomic<uint64_t> g_fallsFull{0};  // (fallbacks of a reader beyond the table: counted, named as such)
const char* const kFallWhy[kFallWhys] = {"(from the record)", "no record", "no row", "not drawn"};
}  // namespace
std::mutex g_fallClaim;  // (a new entry's who and line together; a fallback is rare: 0 a run at F)
void fallback(const char* who, uint32_t why, uint64_t n, uint32_t line) noexcept {
  if (why == kFromRecord || why >= kFallWhys || n == 0)
    return;
  for (Fall& f : g_falls) {
    const char* w = f.who.load(std::memory_order_acquire);
    if (w == nullptr) {
      std::lock_guard lk(g_fallClaim);
      w = f.who.load(std::memory_order_acquire);
      if (w == nullptr) {
        f.line.store(line, std::memory_order_relaxed);
        f.who.store(who, std::memory_order_release);
        w = who;
      }
    }
    if ((w != who && std::strcmp(w, who) != 0) || f.line.load(std::memory_order_relaxed) != line)
      continue;
    if (f.n[why].fetch_add(n, std::memory_order_relaxed) == 0)
      std::fprintf(stderr, "[fzr-nogx] FAILURE at %s:%u: a draw with %s (stream frame %llu): no fallback is allowed\n", who,
                   line, kFallWhy[why], static_cast<unsigned long long>(fzr::stream_frame()));
    if (g_fallLifted.load(std::memory_order_relaxed) && !g_fallUnder.load(std::memory_order_relaxed) &&
        f.after.fetch_add(n, std::memory_order_relaxed) == 0)
      std::fprintf(stderr, "[fzr-nogx] FAILURE AFTER THE COVER at %s:%u: a draw with %s (stream frame %llu)\n", who, line, kFallWhy[why],
                   static_cast<unsigned long long>(fzr::stream_frame()));
    return;
  }
  if (g_fallsFull.fetch_add(n, std::memory_order_relaxed) == 0)
    std::fprintf(stderr, "[fzr-nogx] FAILURE at %s: a draw with %s (the table is full)\n", who, kFallWhy[why]);
}
void fallback_cover_lifted() noexcept { g_fallLifted.store(true, std::memory_order_relaxed); }
bool fallback_lifted() noexcept { return g_fallLifted.load(std::memory_order_relaxed); }
void fallback_under(bool under) noexcept { g_fallUnder.store(under, std::memory_order_relaxed); }
void fallback_line(const char* what) noexcept {
  std::string s;
  uint64_t total = g_fallsFull.load(std::memory_order_relaxed), after = 0;
  size_t readers = 0;
  char b[256];
  for (const Fall& f : g_falls) {
    const char* w = f.who.load(std::memory_order_acquire);
    if (w == nullptr)
      break;
    ++readers;
    uint64_t t = 0;
    for (uint32_t k = 1; k < kFallWhys; k++)
      t += f.n[k].load(std::memory_order_relaxed);
    if (t == 0)
      continue;
    total += t;
    const uint64_t a = f.after.load(std::memory_order_relaxed);
    after += a;
    std::snprintf(b, sizeof b, "; %s:%u: no record %llu, no row %llu, not drawn %llu (after the cover %llu)", w, f.line.load(std::memory_order_relaxed),
                  static_cast<unsigned long long>(f.n[kNoRecord].load(std::memory_order_relaxed)),
                  static_cast<unsigned long long>(f.n[kNoRow].load(std::memory_order_relaxed)),
                  static_cast<unsigned long long>(f.n[kNotDrawn].load(std::memory_order_relaxed)), static_cast<unsigned long long>(a));
    s += b;
  }
  if (const uint64_t full = g_fallsFull.load(std::memory_order_relaxed); full != 0) {
    std::snprintf(b, sizeof b, "; readers beyond the table %llu", static_cast<unsigned long long>(full));
    s += b;
  }
  std::fprintf(stderr, "[fzr-nogx] record fallbacks (%s): %s %llu at %zu readers met; AFTER THE COVER %s %llu%s\n", what,
               total == 0 ? "PASS" : "FAILURE",
               static_cast<unsigned long long>(total), readers, after == 0 ? "PASS" : "FAILURE", static_cast<unsigned long long>(after),
               s.c_str());
}
namespace {
struct FallAtExit {
  ~FallAtExit() { fallback_line("the whole run"); }
} g_fallAtExit;
}  // namespace
// ---- (render1-b5d, step 5) THE IMMEDIATE PACKET's reader's decodes (rec.hpp): the same arithmetic as the record's, from words ----
void host_from_words(uint32_t mark, uint32_t material, uint32_t object, uint32_t scope, bool haveLayer, uint32_t to, uint32_t flags,
                     Host& h) noexcept {
  h = Host{};
  h.mark = mark, h.material = material, h.object = object, h.hostScope = scope != 0;
  if (haveLayer) {  // (host_of's: layer_switch's arithmetic, gx.cpp)
    h.layer = to, h.layerFlags = flags;
    h.layerScale = to == 0 ? 1u : ((flags >> 16) & 0xFu) > 1u ? (flags >> 16) & 0xFu : 1u;
    h.layerHost = to == 1 && ((flags >> 8) & 0xFFu) != 0 ? static_cast<int32_t>(((flags >> 8) & 0xFFu) - 1) : -1;
    h.layerFollowed = to == 1 && (flags >> 24) != 0xFFu ? static_cast<int32_t>(flags >> 24) : -1;
  }
}
void ident_from(uint32_t mark, uint32_t material, uint32_t object, uint64_t genForm, uint32_t ident[4]) noexcept {
  ident[0] = ident[1] = ident[2] = ident[3] = 0;
  if (!gx::gbuffer::on())
    return;
  if (gx::gbuffer::ids()) {  // (ident_of's)
    const uint32_t m = static_cast<uint32_t>(genForm ^ genForm >> 16 ^ genForm >> 32 ^ genForm >> 48) & 0xFFFFu;
    ident[0] = gx::gbuffer::identity(mark, m != 0 ? m : 1u);
    ident[1] = material, ident[2] = object;
  }
  ident[3] = gx::mblur::draw_flags(mark);
}
uint64_t packet_form_id(const gx::PipelineConfig& key) noexcept {
  return xxh3_hash(key) ^ 0x494D4D5041434B31ull;  // ("IMMPACK1": the packet's own id space beside the recorder's form hashes)
}
uint64_t intern_form(const gx::PipelineConfig& key, uint64_t* genForm) noexcept {
  // (render1-b5e) THE ROW's ID IS THE WHOLE KEY, as the recorder's form id is its form's registers whole: gen::form_id leaves out
  // what the generator takes as a VALUE (the fog type, the destination alpha's class), so two keys apart only there shared one row
  // and its FIRST key (Classic from frame 376: a fog-off draw drew by a fog-on key's row, its block 80 bytes longer, the picture
  // 1 apart). The generator's id (genForm) stays gen::form_id: the ident and the forms the generator makes are its
  const uint64_t gen = gen::form_id(key);
  const uint64_t id = packet_form_id(key);
  if (genForm != nullptr)
    *genForm = gen;
  thread_local std::unordered_map<uint64_t, bool> met;  // (a thread's memo: the mutex only at a first sight)
  if (met.contains(id))
    return id;
  {
    const std::lock_guard lock{g_tableLock};
    const auto [it, fresh] = g_forms.try_emplace(id);
    if (fresh) {
      it->second = std::make_unique<FormRow>();
      it->second->key = key, it->second->gen = gen;
      imm_seed::met(key);  // (decision 19: the seed's collection and its count)
      const auto sampled = gx::build_shader_info(key.shaderConfig).sampledTextures;
      for (uint32_t m = 0; m < 8; m++)
        it->second->maps |= static_cast<uint8_t>((sampled.test(m) ? 1u : 0u) << m);
      g_formsBuilt.fetch_add(1, std::memory_order_relaxed);
    }
  }
  if (met.size() > 65536)
    met.clear();
  met.emplace(id, true);
  return id;
}
TexRecord tex_record_of(const Shadow& s, uint32_t m, const HostTexWords* host) noexcept {
  TexRecord u;
  const uint32_t q = m & 3u, b = m < 4 ? 0x80u : 0xA0u;
  constexpr uint32_t k24 = 0xFFFFFFu;  // (the 24 bits, as the TEXTURE record's words hold them: no register byte)
  const auto reg = [&](uint32_t at) { return s.bp[b + at] & k24; };
  u.map = m, u.mode0 = reg(q), u.mode1 = reg(4 + q), u.image0 = reg(8 + q), u.image3 = reg(0x14 + q), u.palette = reg(0x18 + q);
  u.address = (u.image3 & k24) << 5;
  u.width = (u.image0 & 0x3FFu) + 1, u.height = ((u.image0 >> 10) & 0x3FFu) + 1, u.format = (u.image0 >> 20) & 0xFu;
  const uint32_t minf = (u.mode0 >> 5) & 7u;  // (upload_of's levels)
  u.levels = (minf & 3u) == 0 ? 1u : ((u.mode1 >> 8) & 0xFFu) / 16u + 1u;
  u.levels = u.levels > 11 ? 11 : u.levels;
  uint64_t id = mix64(uint64_t{u.image0 & k24} << 32 | (u.image3 & k24), uint64_t{u.mode0 & k24} << 32 | (u.mode1 & k24));
  id = mix64(id, uint64_t{u.palette & k24} + m);
  if (host != nullptr) {
    u.host = 1, u.hostAddress = host->address, u.hostWidth = host->width, u.hostHeight = host->height, u.hostFormat = host->format;
    u.hostTlut = host->tlut, u.hostFlags = host->flags, u.hostId = host->id, u.hostVersion = host->version;
    id = mix64(id, mix64(host->address, uint64_t{host->id} << 32 | host->version));
    id = mix64(id, uint64_t{host->width} << 40 | uint64_t{host->height} << 16 | host->format);
  }
  u.bytes = tex_bytes(u.width, u.height, u.format, u.levels);
  u.id = id;
  u.content = content_of(u.address, u.bytes);  // (textures_for's join; no palette: the packet's formats have none)
  u.resolved = mix64(u.id, u.content * 0x9E3779B97F4A7C15ull + 3u);
  return u;
}
}  // namespace aurora::fzr::rec
