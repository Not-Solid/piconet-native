#pragma once
// fzr::rec: THE RECORDER's KEPT DECODE (rec_decode.cpp; render1-vk30, plan step 10 cut D2(c)). The recorder itself (the register
// shadow fed on the game's thread, its records, ids, rows, writers, arenas, texture sets and starts; rec.cpp and gfx_dev.c's half)
// is deleted: the renderer draws from the packets. Kept: GX register words decoded from what a packet carries (the TEXTURE record
// of a map, the COPY / CLEAR record of a copy, the host words, the form table by key), the fallbacks' one count, and the host's
// stage clocks' entry. The register file's own decode (values_of, state_of, target_of: the one shadow) is shadow.hpp's.
//
// CORE: registers, hashes, ids. No game symbol, address, file format or rule row.
#include <stdint.h>
#include "shadow.hpp"  // (the value groups FZR_REC_*, rec::Shadow / state_of / values_of / Target / target_of: the kept decode)

#if defined(_WIN32)
#define FZR_REC_API __declspec(dllexport)
#else
#define FZR_REC_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif
FZR_REC_API uint32_t aurora_present_stage_cpu_on(void);  // (nogxT) AURORA_STAGE_CPU is on
FZR_REC_API void aurora_present_stage_cpu(const char* what, uint64_t cycles, uint64_t n, uint64_t bytes);  // a host stage's sums of the calling thread
// (rec9; render1-vk27) THE COPY / CLEAR RECORD: a copy command (BP 0x52: an act, the same value or not) as the registers it
// reads stand when it runs, the game's own words (fzr2/CUTOUT.md M4). Every copy, by one rule: nothing of a copy's place, screen
// or purpose. The derived members (rec::CopyRecord) are made from these alone (rec::copy_from). THE COPY PACKET's body
// (stream.cpp kPacketCopy: the host's gfx_fzr_copies.c fills it at the SDK's GXCopyTex / GXCopyDisp from GXData and its rows' words)
typedef struct fzr_rec_copy {
  uint64_t serial;    // every copy's own number, process-wide (0: the START)
  uint64_t id;        // (0: unread)
  uint32_t control;   // BP 0x52 as written (24 bits): clamp top 0 / bottom 1, format 3-6, gamma 7-8, half 9, y invert 10,
                      // clear 11, interlace 12-13, to the display 14, intensity 15
  uint32_t srcPos, srcSize, dest, stride, yScale;  // BP 0x49 (x 0-9, y 10-19), 0x4A (w - 1, h - 1), 0x4B (address >> 5), 0x4D, 0x4E
  uint32_t clearAR, clearGB, clearZ;               // BP 0x4F (R 0-7, A 8-15), 0x50 (B 0-7, G 8-15), 0x51 (24 bits)
  uint32_t filter[6];                              // BP 0x01-0x04 (the sample pattern), 0x53, 0x54 (the vertical filter)
  uint32_t zmode, cmode0, cmode1, peCtrl;          // BP 0x40, 0x41, 0x42, 0x43 (the updates, the pixel and depth formats)
  uint32_t seen;      // 0x1FFF (every word known), | FZR_REC_COPY_START
} fzr_rec_copy;       // (96 bytes: gfx_fzr_copies.c's packet body)
enum {
  FZR_REC_COPY_START = 1u << 31  // (nogx5) the stream's START copy record (the COPY packet's flag 1): no copy command
};
#ifdef __cplusplus
}

namespace aurora::gx {
struct PipelineConfig;
}
namespace aurora::fzr::rec {
// THE FORM TABLE: a key the packets' readers met, interned by intern_form, by its id (any thread; the pointer stands for the run).
// Null: an id no reader has met.
const gx::PipelineConfig* key_of(uint64_t form, uint64_t* genForm = nullptr) noexcept;
// ---- THE TEXTURE RECORD of a map (fzr2/CUTOUT.md M3's record): its registers, its host texture, its content (the stream's newest
// write serial told over its texels: texwrite's pages) ----
struct TexRecord {
  uint64_t id = 0;          // the TEXTURE id (the registers', the palette load's, the sampler's, the copy's)
  uint64_t content = 0;     // the stream's newest write serial over the texels and the palette (0: none told since the start)
  uint64_t resolved = 0;    // mix of the two: equal <=> the same texture, the same texels
  uint64_t copySerial = 0;  // the last copy to a texture into its address (0: none)
  uint64_t tlutSerial = 0;  // a paletted map: the serial of the palette's load into its TMEM place (0: none / not paletted)
  uint32_t map = 0;         // the GX map (0-7)
  uint32_t image0 = 0, image3 = 0, mode0 = 0, mode1 = 0, palette = 0;  // the registers as written (image3: the address >> 5)
  uint32_t address = 0;     // physical (image3 << 5)
  uint32_t width = 0, height = 0, format = 0, levels = 1;  // from image0, mode1's maximum LOD
  uint32_t bytes = 0;       // the texels' bytes, every level (GX's tiling)
  uint32_t tlutSrc = 0, tlutCount = 0;  // a paletted map: the palette's physical source and its entries (BP 0x64 / 0x65 at its load)
  uint32_t tlutFormat = 0;  // the palette register's format (IA8, RGB565, RGB5A3)
  // (rec10, tex1's ask 3) A HOST TEXTURE (GX_AURORA_LOAD_TEXOBJ after the map's registers, standing until the map's image0 or
  // image3 is written again): its words as the host wrote them; its hash is in `id`. host 0: none (the texels at `address`)
  uint32_t host = 0;
  uint64_t hostAddress = 0;  // the host's pointer to the texels
  uint32_t hostWidth = 0, hostHeight = 0, hostFormat = 0, hostTlut = 0, hostFlags = 0, hostId = 0, hostVersion = 0;
  // (rec13) a PALETTED host texture's palette: its LOAD_TLUT slot (hostTlut) as the host loaded it (GX_AURORA_LOAD_TLUT; its
  // hash is in `id`). hostTlutLoaded 0: no host palette at that slot (the GX path's slot with no data)
  uint32_t hostTlutLoaded = 0;
  uint64_t hostTlutAddress = 0;
  uint32_t hostTlutFormat = 0, hostTlutEntries = 0, hostTlutId = 0, hostTlutVersion = 0;
};
// ---- (worker rec9; render1-vk27) THE COPY / CLEAR RECORD (fzr2/CUTOUT.md M4). Nothing here reads the GX path's state. The
// COPY packet (stream.cpp kPacketCopy, in front of the copy command) carries each copy's record (fzr_rec_copy: the registers the copy
// reads); the stream's thread takes it (copy_take) and makes the copy at once (stream.cpp). THE MEMBERS a copy is made from,
// every copy by the same rule (copy_from):
struct CopyRecord {
  fzr_rec_copy raw{};          // the registers as written (serial, id)
  bool toDisplay = false;      // BP 0x52 bit 14: the copy to the display (XFB); else a copy to a texture
  bool clear = false;          // bit 11: the EFB's rectangle cleared after the copy
  bool clearColor = false, clearAlpha = false, clearDepth = false;  // what the clear writes: clear && the update on (alpha: and an
                                                                    // EFB with alpha, GX_PF_RGBA6_Z24), as the GX path clears
  bool colorUpdate = false, alphaUpdate = false, depthUpdate = false;  // BP 0x41 bits 3 / 4, BP 0x40 bit 4 (as written)
  bool halfScale = false, intensity = false, clampTop = false, clampBottom = false, yInvert = false;
  int32_t src[4] = {};         // the source rectangle in the game's own (logical) EFB: x, y, width, height (BP 0x49 / 0x4A)
  uint32_t destPhys = 0;       // a copy to a texture: its physical address (BP 0x4B << 5)
  uint32_t width = 0, height = 0;  // the destination's size: a texture copy the source's (halved with bit 9, rounded up); the
                                   // display copy the source's width and 1 + (height - 1) x the y scale lines (the logical EFB's)
  uint32_t format = 0;         // a texture copy: its GXTexFmt (the control's format and intensity bits; a depth copy when the
                               // pixel format is Z24); the display copy: 0
  uint32_t pixelFmt = 0, zFmt = 0;  // GXPixelFmt (BP 0x43 bits 0-2, BP 0x42 bits 9-10 for the YUV kinds), GXZFmt16 (0x43 bits 3-5)
  float clearRGBA[4] = {};     // the clear colour as the GX path holds it (each channel / 255)
  uint32_t clearZ = 0;         // the clear depth (24 bits, as written: the drawing side maps it to its depth range)
  float yScale = 1.f;          // the display copy's vertical scale (BP 0x4E: 256 / v with bit 10, v / 256 without; 1 when 0)
  uint32_t gamma = 0;          // bits 7-8 (the display copy's gamma: 1.0, 1.7, 2.2)
  float filterRows[3] = {};    // the vertical filter's seven 6-bit coefficients (BP 0x53: 0-3, 0x54: 4-6) summed into the rows
                               // above, at and below (as the GX path's display copy sums them)
};
// the derived members from a record's registers alone (the same arithmetic as gx regs.cpp's copy registers and
// decode_tex_copy_format / decode_pixel_fmt)
void copy_from(const fzr_rec_copy& raw, CopyRecord& out) noexcept;
// THE COPY BEING MADE NOW (the stream's thread: inside the GX copy, GXFrameBuffer.cpp copy_tex / copy_xfb: the COPY packet's,
// from its copy_take to its copy_done). Null: none
const CopyRecord* copy_now() noexcept;
// (render1-vk27) the COPY packet's record taken (the START too: copy_newest's, no copy) and the copy made from it
void copy_take(const fzr_rec_copy& raw) noexcept;
void copy_done() noexcept;
// THE CLEAR RECORD: the newest copy's record (the clear colour and depth, the updates, the rectangle it cleared), until the
// next copy (the stream's thread). Null: none yet
const CopyRecord* copy_newest() noexcept;
// IS THIS ADDRESS A COPY TARGET (the stream's thread): the newest copy TO A TEXTURE whose destination is `phys` (its serial,
// size, format, pixel format), from the records alone. Null: no copy record has written there (since the start, or the bound
// of 4096 destinations: then the table starts again)
const CopyRecord* copy_at(uint32_t phys) noexcept;
struct Host {
  uint32_t mark = 0;                  // gx::g_drawTag
  uint32_t material = 0, object = 0;  // gx::g_drawMaterial / g_drawObject (GX_AURORA_SET_DRAW_IDENT)
  bool hostScope = false;             // gx::g_hostScope (GX_AURORA_HOST_SCOPE)
  uint32_t layer = 0;                 // gx::g_layer (GX_AURORA_LAYER's layer; 0 the shown race)
  uint32_t layerFlags = 0;            // its flags word as written
  uint32_t layerScale = 1;            // gx::g_layerScale
  int32_t layerHost = -1;             // gx::g_layerHost
  int32_t layerFollowed = -1;         // gx::g_layerFollowed
};
// (render1-b5d, step 5: THE IMMEDIATE PACKET's reader, packet_imm.cpp) the same decodes from words the packet carries, no record:
// the host groups from the TAG kinds' words (mark, ident's material / object, scope; the last layer switch's layer and flags when
// `haveLayer`), by host_of's own arithmetic
void host_from_words(uint32_t mark, uint32_t material, uint32_t object, uint32_t scope, bool haveLayer, uint32_t layer, uint32_t flags,
                     Host& h) noexcept;
// the fallbacks' kinds: kFromRecord none; kNoRecord a draw with no state to take its defaults from; kNoRow no row; kNotDrawn not drawn
enum : uint32_t { kFromRecord = 0, kNoRecord = 1, kNoRow = 2, kNotDrawn = 3, kFallWhys = 4 };
// ---- (nogx4, main 13:3x decision 1) THE FALLBACKS, ONE COUNT: every place where a draw takes the record's defaults (no record
// kNoRecord, no row kNoRow) or is not drawn for want of one (kNotDrawn) says so here, by `who` (a string literal; any thread).
// Each is a FAILURE (STEP F, now always): the first of each (who, why) prints `[fzr-nogx] FAILURE ...` at once, and
// the program's exit prints the whole table (`[fzr-nogx] record fallbacks: PASS 0 at N readers` or `FAILURE ...`): never a silent
// fallback.
// `line`: a site's line when `who` is its file (std::source_location's; 0: `who` names the reader)
void fallback(const char* who, uint32_t why, uint64_t n = 1, uint32_t line = 0) noexcept;
// the table's line now (also at exit): `what` names the window
void fallback_line(const char* what) noexcept;
// (nogx10) the cover lifted (batch.cpp cover_ready): from here each fallback is also counted AFTER THE COVER, its first of each
// (who, why) said as `[fzr-nogx] FAILURE AFTER THE COVER ...`, and fallback_line says the after-the-cover total
void fallback_cover_lifted() noexcept;
// (nogx11) whether the cover has lifted (the fallbacks after it counted apart); fallback_under(true): the fallbacks told now are of
// a stretch that began under the cover (stream.cpp's dead hooks of the window the lift fell in), not counted after it
bool fallback_lifted() noexcept;
void fallback_under(bool under) noexcept;
// (render1-b5d) ident_of's words from the mark, the ident's material / object and the key's gen::form_id (the packet's reader)
void ident_from(uint32_t mark, uint32_t material, uint32_t object, uint64_t genForm, uint32_t ident[4]) noexcept;
// (render1-b5d) THE FORM TABLE BY KEY: a key met by the packet's reader (rec::state_of of its register file) interned as a form id
// key_of answers (its own id space: gen::form_id of the key, salted); `genForm` its gen::form_id. Any thread
uint64_t intern_form(const gx::PipelineConfig& key, uint64_t* genForm = nullptr) noexcept;
// (render1-a3s3) the packet route's form id of a key (intern_form's, without the table): the row's lookup id, never a pipeline's key
uint64_t packet_form_id(const gx::PipelineConfig& key) noexcept;
// (render1-b5d) A HOST TEXTURE's words as the host sent them (GX_AURORA_LOAD_TEXOBJ, gfx_host_texture), carried by the packet
struct HostTexWords {
  uint64_t address = 0;
  uint32_t width = 0, height = 0, format = 0, tlut = 0, flags = 0, id = 0, version = 0;
};
// (render1-b5d) THE TEXTURE RECORD OF A MAP from a register file (upload_of's fields from the file's map registers; `host` the
// host texture's words or null), the content joined by the stream's write serials (texwrite's pages). The
// id: the registers' and the host words' (no writer's running hash; a copy is resolved by its address, not by this id)
TexRecord tex_record_of(const Shadow& s, uint32_t map, const HostTexWords* host) noexcept;
}  // namespace aurora::fzr::rec
#endif
