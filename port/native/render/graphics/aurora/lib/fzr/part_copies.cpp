// fzr picture copies (part 8, AURORA_FZR=0x100; ~/projects/fzr2-copies/README.md: the inventory of every EFB copy the game
// makes and the design; native port/native/gfx/gfx_fzr_copies.c, the host's side).
//
// The game makes its render-to-texture pictures in a corner of the EFB: it draws there, copies the corner into a texture
// (GXCopyTex) and clears it, in the live frame, before the world. Through the GX path each such copy ends the EFB's pass
// (with MSAA a resolve of the whole EFB) and begins another: 12 passes a true frame in a single-player race for the six
// racers' portraits alone (face.c fn_1_D27B8: copies 2 an entry, 64x64 RGB5A3, source 512,352 128x128).
// Here such a picture is a COPY TARGET of its own: the host tells where the game's drawing of it begins and ends (op 1 BEGIN,
// op 2 END, at the game's own draw site by a rule row); between them every draw and copy goes to an offscreen pass of the
// rectangle's render size (gfx::begin_offscreen: the EFB's pass is set aside whole and taken up again after, not ended),
// with the EFB's logical size and scale and its origin moved to the rectangle's top-left (gx g_copyTargetMap): a draw lands
// on the same pixels it had in the EFB, moved by whole pixels, and the copy (GXCopyTex as the game makes it, converted by
// the GX path's own copy conversion into the same copy texture, named by the game's destination) reads the same pixels.
// What the texture holds and who samples it are unchanged (the HUD's packet samples the portrait by its address).
// The target has the EFB's samples (the owner's MSAA 4: resolved at each pass end as the EFB is, so the copy reads an
// antialiased picture; AURORA_FZR_COPIES_MSAA=0: one sample, the edges then not antialiased in the copy).
// What still differs: a copy smaller than its source (the portraits: 128 units copied to 64x64) is filtered by the copy
// conversion's bilinear sampler at UVs made from the source texture's size and the rectangle's place in it (EFB 2560x1697 at
// y 1131 vs the target 512x412 at 0): the float UVs differ in their last bits and the GPU's filter weights are quantised
// (8 bits of sub-texel position), so a weight now and then falls one step the other way: 1/255 on some texels, never more.
//
// Ops (part 8; the host's order of bytes, read with memcpy):
//   op 1 BEGIN: u32 what (1 the portraits, 3 a silhouette, 4 a select screen's picture, 5 the Story boulders' picture, 6 a
//               projector's depth), i32 x, y, w, h: the EFB rectangle the game draws the
//               picture in, in logical (640x528) units, as the game set its viewport and scissor = 20 bytes
//   op 2 END:   nothing, or u8 cleared (default 1): the game's drawing of it ended, its last copy made; cleared 1 = that copy
//               cleared its rectangle, so the EFB's rectangle is cleared the same way here (the last copy's source rectangle,
//               GXSetTexCopySrc's, with the colour, alpha and depth the GX
//               copy would have left there: with the copy clear colour and z the game set, under its update flags now), and
//               the EFB after the target is the EFB after the game's copies (picture sums equal where nothing else differs)
// A BEGIN while one is open, inside an offscreen pass of someone else's, or with no pass: refused (counted; the GX path draws
// it in the EFB as before). An END with none open: nothing. One still open at the stream frame's end: closed there (counted).
// AURORA_FZR_AB with bit 8: the target in even stream frames, the EFB corner in odd ones (the in-run A/B).
// AURORA_FZR_COPIES_WHAT=MASK (a test; default all): only the targets whose `what` bit is set (bit 1 the portraits, bit 3 the
// silhouettes): the others are left to the EFB (to check one kind on its own).
// A DEPTH picture (what 6: bg_cas.c fn_1_FC760, a projector's depth; the emblems' projection makes the same call for a machine
// that wears emblems, fn_1_FD844) is copied as Z8: its two copies read the target's DEPTH. Since batch 5 it is a target like
// any other: the copy conversion binds the pass's depth as a texture, and an offscreen pass gives it a view of the depth
// aspect alone (the core's recording.cpp start_offscreen, OffscreenCacheEntry::depthRead: recording.hpp
// AURORA_GFX_OFFSCREEN_DEPTH_READ), whatever the scene's depth format. Before that view the attachment's own view was bound:
// with a stencil beside the depth (Depth32FloatStencil8: the motion blur's alpha marks, the owner's settings) it holds two
// aspects, Dawn refuses the bind group ("Multiple aspects (Depth|Stencil) selected", AURORA_DAWN_SAFE=1) and with its checks
// off Direct3D removes the device at the next pipeline (batch 4b: the owner-data menu); such a picture was then left to the EFB.
// So `what` decides NOTHING now: it names the stats and the test masks. A target is its rectangle (the game's own viewport
// and scissor at the draw site) with the EFB's samples; what a copy takes from it (source box, format, destination, filter,
// scale, clear) is the copy command's registers, converted by the GX path's own copy conversion.
// AURORA_FZR_COPIES_DEPTH=0 (a test): depth pictures are left to the EFB (counted in the stats line, said once in the log).
// AURORA_PART_STATS: a line "[fzr] copies: ...".
#include "fzr.hpp"

#include "aurora/gfx.hpp"
#include "../gfx/recording.hpp"
#include "../gx/gx.hpp"
#include "../gx/sload.hpp"
#include "../dolphin/gx/copy_rec.hpp"
#include "rec.hpp"
#include "batch.hpp"  // (render1-vk74: copies_layout)
#include "stream.hpp"
#include "../gx/texture.hpp"
#include "../screen/screen.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace aurora::gx::fifo {
extern bool g_drawingOff;  // (lib/gx/pipe.cpp: set_drawing_off, the host's word around a frame it does not draw)
}
namespace aurora::fzr {
// (render1-a4i) stream.cpp copy's counts of copies into textures in a frame not drawn (the stats line below)
uint64_t g_copiesKept = 0, g_copiesLost = 0;
uint64_t g_keepLifts = 0, g_keepKept = 0;  // (render1-a4q, stream.cpp GX_AURORA_KEEP) kept tiles drawn in frames left out; their KEEPs
namespace {
constexpr Part kCopies = Part::Copies;
enum : uint8_t { OpBegin = 1, OpEnd = 2 };
constexpr uint32_t kWhatDepth = 6;  // a projector's depth (and the emblems' projection): the one kind whose copies read DEPTH

struct Stats {
  uint64_t begun = 0, ended = 0, refused = 0, abOff = 0, closedAtEnd = 0, pixels = 0, left = 0, samples = 0, notDrawn = 0;
  uint64_t depthLeft = 0;           // depth pictures left to the EFB: a target's depth could not be read by their copies
  uint64_t beginNs = 0, endNs = 0;  // the stream thread's own time inside BEGIN and END (the target opened, closed)
  uint64_t byWhat[8]{};             // targets begun by kind (`what` 1..6; 0 and 7: any other)
  // (render1-a4i) a frame not drawn: its targets kept (drawn and copied all the same), by kind; refused (no pass open)
  uint64_t offKept = 0, offRefused = 0, offByWhat[8]{};
} g_st;
struct Timed {
  uint64_t& into;
  std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
  explicit Timed(uint64_t& v) noexcept : into(v) {}
  ~Timed() { into += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count()); }
};
bool g_open = false;
bool g_depthSaid = false;
// (render1-a4i) THE PICTURES THE GAME KEEPS ARE DRAWN IN A FRAME NOT DRAWN. A frame the catch-up leaves out (aurora_present
// not_drawn: gx::fifo::g_drawingOff) used to open no target and copy nothing, while the game counts the picture as made: a
// picture it makes ONCE was lost for good (a machine's silhouette, fn_1_568F8, sets its record's "drawn" bit: 18 of 30
// machines raced with an empty shadow after the cut in a4h-own2 and a4h-def1). Now a target begun in such a frame is opened
// and drawing is back on INSIDE it (its draws taken and drawn, its copies into textures made), and off again at its END:
// only the frame's own on-screen picture is left out. Decision 39 holds: outside a target nothing of that frame is taken.
bool g_lifted = false;

// THE PORTRAITS' ATLAS (render1 step 6; plan 5.2, row 6): the six racers' portraits (what 1, FaceDisp fn_1_D27B8) are ONE pass
// of ONE target of 3 x 2 CELLS, each drawn at the EFB's render scale as before (512x412 at 2560x1440: twice the HUD texture's
// size), and each copied out at the pass's end into its texture at the game's copy size (the copy's 64 of 128 units: 256x206)
// by a bilinear blit at 2:1 = the game's 2x2 box filter, in RGBA8 (the RGB5A3 quantising goes).
// Each entry's first copy (the one that only clears: its picture is overwritten by the head's copy at the same destination)
// opens the entry's cell: the origin moves there, its texture is named by the destination and filled from the cell when the
// pass ends (gfx add_cell_copy), and the copy's clear becomes a clear of the cell in the pass. The head's copy (the same
// destination again) is then nothing: the cell is its picture. 12 passes a frame (2 a portrait) become 1.
// (e87ff68 drew the cells at half scale, the HUD's size: main's ruling 23:1x, the heads lost their 2x2 supersampling: a worse
// picture, not allowed; this keeps it.) DECLARED change (review/6/index.md item 1): RGBA8, no RGB5A3 steps.
// A seventh destination (none in the game: at most 6 entries) takes the copy as before, from its cell.
constexpr uint32_t kWhatFaces = 1;
constexpr int32_t kCellsX = 3, kCellsY = 2, kCells = kCellsX * kCellsY;
struct Atlas {
  bool on = false;
  int32_t x0 = 0, y0 = 0, cw = 0, ch = 0;  // the game's rectangle at the cell scale (its top-left in the EFB at that scale), a cell's size
  int32_t used = 0;
  const void* dest[kCells]{};
} g_atlas;
struct AtlasStats {
  uint64_t cells = 0, heads = 0, over = 0, scaleOff = 0;
  uint64_t loadCleared = 0, quadCleared = 0;  // (render1-b6l) the cells' clears held by the pass's load clear / drawn as before
  uint64_t plain = 0, plainLeft = 0, plainSecond = 0;  // the one-copy targets' copies made plain, left (format), a second copy
} g_at;
// THE ONE-COPY TARGETS MADE PLAIN (render1 step 6, row 6's makers): a select screen's picture (what 4, fn_1_8D3F8) and the
// Story boulders' picture (what 5, fn_1_8D210) end in ONE copy right before their END (the rows: END after its
// GXInvalidateTexAll). A colour copy there (RGB565, RGB5A3, RGBA8: the formats whose texture is read as colour) is the
// target's own rectangle at the EFB's render scale, named by its destination and copied 1:1 at the pass's end: no
// conversion, no box filter, no pass break. DECLARED (review/6/index.md item 2): no 5/6-bit steps, the picture at the
// render scale instead of the game's copy size. An intensity or depth copy (I4 / I8 / IA / Z) is made as before.
bool g_plain = false;   // the open target is a one-copy target
bool g_plainTaken = false;
bool plain_kind(uint32_t what) noexcept { return what == 4 || what == 5; }
bool colour_copy(uint32_t fmt) noexcept { return fmt == GX_TF_RGB565 || fmt == GX_TF_RGB5A3 || fmt == GX_TF_RGBA8; }
void atlas_cell(int32_t i) noexcept {
  gx::g_copyTargetMap.originX = g_atlas.x0 - (i % kCellsX) * g_atlas.cw;
  gx::g_copyTargetMap.originY = g_atlas.y0 - (i / kCellsX) * g_atlas.ch;
}
void remap() noexcept;
// (render1-b6m, main's ruling 2026-11-25: a modern-technique cut that keeps the art) THE CELL AT TWICE ITS SHOWN SIZE. The HUD
// shows a head's copy (64 of its rectangle's 128 units) over 50.5 logical units (render1-b6d's sheet: 202 px of 2560): a cell of
// 2 x the shown size at the OUTPUT's resolution keeps the 2x2 box filter's supersampling of the picture as SHOWN (its texture,
// the cell / 2, is shown 1:1), scales up with the output, and is capped at the EFB's render scale (today's cell). Returned: the
// render size the copy target's map uses for the atlas (the heads' viewports and scissors land in the smaller cell by it).
constexpr double kShownOfRect = 50.5 / 128.0;
Vec2<uint32_t> atlas_render_size(Vec2<uint32_t> render, Vec2<uint32_t> logical, const gfx::ClipRect& rect) noexcept {
  const auto& out = screen::g_graphicsConfig.surfaceConfiguration;
  if (rect.width <= 0 || rect.height <= 0 || logical.x == 0 || logical.y == 0 || out.width == 0 || out.height == 0)
    return render;
  // the shown cell in output pixels = kShownOfRect x the rectangle's units x output/logical; twice that, as a render size
  const auto axis = [](uint32_t r, uint32_t o) noexcept {
    return std::min<uint32_t>(r, std::max<uint32_t>(1, static_cast<uint32_t>(std::lround(2.0 * kShownOfRect * o))));
  };
  return {axis(render.x, out.width), axis(render.y, out.height)};
}

uint32_t env_u32(const char* name, uint32_t fallback) noexcept {
  const char* v = std::getenv(name);
  return v != nullptr && v[0] != '\0' ? static_cast<uint32_t>(std::strtoul(v, nullptr, 0)) : fallback;
}
const uint32_t g_whatMask = env_u32("AURORA_FZR_COPIES_WHAT", ~0u);
// (render1-vk74) a copy target's samples for an EFB of `efb` samples: the one rule for the targets and for copies_layout
uint32_t copies_samples(uint32_t efb) noexcept { return std::max(1u, efb); }
// AURORA_FZR_COPIES_FULL=1 (a test): the target is the EFB's whole render size at origin 0 (the same pixels AND the same copy
// UVs as the EFB: what is left of the difference with MSAA off is then not the copy filter's)
const bool g_full = env_u32("AURORA_FZR_COPIES_FULL", 0) != 0;
// Can a copy read the DEPTH of a target made now? The target's depth is made in the scene's depth format (gfx
// get_offscreen_textures). With the core's depth-only view (recording.hpp AURORA_GFX_OFFSCREEN_DEPTH_READ: an offscreen pass's
// copySourceDepthView is a DepthOnly view when the format has a stencil beside the depth) every format is read; without it
// only a format of one aspect can be bound as a texture.
bool target_depth_readable() noexcept {
#ifdef AURORA_GFX_OFFSCREEN_DEPTH_READ
  return true;
#else
  switch (screen::g_graphicsConfig.depthFormat) {
  case gpu::TextureFormat::Depth16Unorm:
  case gpu::TextureFormat::Depth24Plus:
  case gpu::TextureFormat::Depth32Float:
    return true;
  default:  // (a stencil beside the depth, or a format this part does not know: never guessed)
    return false;
  }
#endif
}
// A DEPTH picture gets its target like any other (batch 5: the kind of a picture decides nothing any more; what its copies
// read, colour or depth, is the copy command's format, converted by the GX path's own copy conversion inside the target).

// the GX state's viewport and scissor drawn with again, mapped as they are now (into the target, or back in the EFB).
// AURORA_FZR_COPY_REC (copy1, CUTOUT M4; dolphin/gx/copy_rec.hpp): the logical viewport and scissor of the newest record's
// TARGET (the host packet's own record here: rec::record_newest / target_for), never the GX path's state
void remap() noexcept {
  gfx::Viewport vp{};
  gfx::ClipRect sc{};
  rec::Target t;
  // (render1-vk26: the standing list call's, else the newest record's.) (render1-vk173, flow-map.md session 3) A LAYER WITH NO
  // TARGET IN FORCE YET has drawn nothing with a view (a view's race's first frame: a picture target opened before its
  // layer's first VIEW): nothing to put back, and no draw is made here; its first run of rows brings its own views and
  // its marker takes the mapping in force (part_models.cpp). It was counted as "a draw with no record" at every view boot
  if (!target_now(t))
    return;
  vp = {t.viewport[0], t.viewport[1], t.viewport[2], t.viewport[3], t.viewport[4], t.viewport[5]};
  sc = {t.scissor[0], t.scissor[1], t.scissor[2], t.scissor[3]};
  // (nogx3b, STEP F: the GX path's state is gone) the renderer's viewport and scissor alone: gx::set_render_* also wrote the GX
  // state's render viewport / scissor (and its uniform's dirty bit) for the GX path's own draws, which are gone
  gfx::set_viewport(gx::map_logical_viewport(vp));
  gfx::set_scissor(gx::map_logical_scissor(sc));
}

void close(bool cleared) noexcept {
  const Timed timed(g_st.endNs);
  g_atlas.on = false;
  g_plain = false;
  gx::g_copyTargetMap.on = false;
  gfx::end_offscreen();
  remap();
  if (cleared && !g_lifted) {  // (render1-a4i: a frame not drawn has no on-screen picture to clear)
    // what the game's last copy (GXCopyTex with clear, gx copy_tex) leaves in the EFB's rectangle (AURORA_FZR_COPY_REC: from
    // THE CLEAR RECORD, the newest copy's; copy1, CUTOUT M4)
    gx::copyrec::Clear c;
    const bool fromRecord = gx::copyrec::clear_of_record(c);
    if (!fromRecord)
      gx::copyrec::no_record(1);
    if (fromRecord)
      gfx::push_clear_rect(gx::map_logical_scissor(c.src), c.colorUpdate, c.alphaUpdate && gx::efb_has_alpha(c.pixelFmt),
                           c.depthUpdate, c.clearColor, gx::copyrec::clear_depth(c.clearZ));
  }
  g_open = false;
  ++g_st.ended;
  if (g_lifted) {  // (render1-a4i) the rest of the frame not drawn stays left out
    g_lifted = false;
    gx::fifo::g_drawingOff = true;
  }
}

void begin(const uint8_t* data, uint32_t size) noexcept {
  if (size < 20)
    return;
  // (nogxQ) A FRAME NOT DRAWN OPENS NO TARGET: it draws nothing and copies nothing (stream.cpp copy), so its target was
  // made for nothing; with no frame submitted between, each one's memory stayed (the paced freeze of the original game)
  // (render1-a4i) ... but a target is a picture the game keeps: it is opened all the same (g_lifted below)
  const bool off = gx::fifo::g_drawingOff;
  if (g_open || gfx::is_offscreen() || !gfx::in_render_pass()) {
    ++(off ? g_st.offRefused : g_st.refused);
    return;
  }
  uint32_t what = 0;
  int32_t r[4];
  std::memcpy(&what, data, 4);
  std::memcpy(r, data + 4, 16);
  if (what >= 32 || ((g_whatMask >> what) & 1u) == 0) {
    ++(off ? g_st.notDrawn : g_st.left);
    return;
  }
  if (what == kWhatDepth && !target_depth_readable()) {
    if (g_st.depthLeft++ == 0 && !g_depthSaid) {
      g_depthSaid = true;
      std::fprintf(stderr,
                   "[fzr] copies: a depth picture (what %u) is left to the EFB: the scene's depth has a stencil beside it, which a "
                   "copy cannot read from a target (said once)\n", what);
    }
    if (off)
      ++g_st.notDrawn;
    return;
  }
  const Timed timed(g_st.beginNs);
  // the rectangle in the EFB's render pixels, as the GX path maps the game's scissor of it
  const gfx::ClipRect logical{.x = r[0], .y = r[1], .width = r[2], .height = r[3]};
  gfx::ClipRect px = gx::map_logical_scissor_hardware(logical);
  if (px.width <= 0 || px.height <= 0) {
    ++g_st.refused;
    return;
  }
  const auto logicalSize = gx::logical_fb_size();
  const auto renderSize = gfx::get_render_target_size();
  if (g_full)
    px = {.x = 0, .y = 0, .width = static_cast<int32_t>(renderSize.x), .height = static_cast<int32_t>(renderSize.y)};
  // the EFB's samples (the pass open now is the EFB's): copies_samples, the rule copies_layout prepares by
  const uint32_t samples = copies_samples(gfx::get_render_target_layout().sampleCount);
  // the portraits: the atlas, its cell the rectangle at twice its shown size (atlas_render_size; capped at the render scale)
  const bool faces = what == kWhatFaces && !g_full;
  const Vec2<uint32_t> cellRender = faces ? atlas_render_size(renderSize, logicalSize, logical) : renderSize;
  gfx::ClipRect cell{};
  if (faces) {
    gx::g_copyTargetMap = {.on = true, .logical = logicalSize, .render = cellRender, .originX = 0, .originY = 0};
    cell = gx::map_logical_scissor_hardware(logical);
    gx::g_copyTargetMap.on = false;
  }
  const bool atlas = cell.width > 0 && cell.height > 0;
  if (atlas)
    gfx::begin_offscreen(static_cast<uint32_t>(cell.width * kCellsX), static_cast<uint32_t>(cell.height * kCellsY), samples);
  else
    gfx::begin_offscreen(static_cast<uint32_t>(px.width), static_cast<uint32_t>(px.height), samples);
  g_st.samples = samples;
  if (atlas) {
    g_atlas = {.on = true, .x0 = cell.x, .y0 = cell.y, .cw = cell.width, .ch = cell.height};
    gx::g_copyTargetMap = {.on = true, .logical = logicalSize, .render = cellRender, .originX = cell.x, .originY = cell.y};
  } else {
    gx::g_copyTargetMap = {.on = true, .logical = logicalSize, .render = renderSize, .originX = px.x, .originY = px.y};
  }
  g_plain = !atlas && plain_kind(what);
  g_plainTaken = false;
  remap();
  g_open = true;
  ++g_st.begun;
  ++g_st.byWhat[what < 7 ? what : 7];
  if (off) {
    g_lifted = true;
    gx::fifo::g_drawingOff = false;  // (directly, as stream.cpp's cover does: set_drawing_off drains, and this IS the drain)
    ++g_st.offKept;
    ++g_st.offByWhat[what < 7 ? what : 7];
  }
  g_st.pixels += atlas ? static_cast<uint64_t>(cell.width * kCellsX) * static_cast<uint32_t>(cell.height * kCellsY)
                       : static_cast<uint64_t>(px.width) * static_cast<uint32_t>(px.height);
}

void on_packet(uint8_t op, const uint8_t* data, uint32_t size) noexcept {
  if (op == OpBegin)
    begin(data, size);
  else if (op == OpEnd && g_open)
    close(size < 1 || data[0] != 0);
}

void on_frame_end() noexcept {
  // (the host's END always follows its BEGIN in the same draw task; a target left open would take the next frame's drawing)
  g_atlas.on = false;
  g_plain = false;
  if (g_open) {
    ++g_st.closedAtEnd;
    gx::g_copyTargetMap.on = false;
    g_open = false;
    if (g_lifted) {
      g_lifted = false;
      gx::fifo::g_drawingOff = true;
    }
  }
}

void on_line(double frames) {
  if (frames <= 0)
    return;
  std::fprintf(stderr,
               "[fzr] copies: targets %.2f a frame (%llu begun, %llu ended, %llu refused, %llu left to the EFB by the A/B, %llu "
               "closed at the frame's end, %llu left by AURORA_FZR_COPIES_WHAT), %.0f target pixels a frame, %llu samples; the stream's time "
               "a target: begin %.1f us, end %.1f us; by kind: portraits %llu, silhouettes %llu, select pictures %llu, boulders %llu, "
               "projector depths %llu, other %llu; depth pictures left to the EFB %llu; in a frame not drawn (no target) %llu; "
               "IN A FRAME NOT DRAWN, KEPT (drawn and copied): targets %llu (portraits %llu, silhouettes %llu, select pictures %llu, "
               "boulders %llu, projector depths %llu, other %llu), refused (no pass open) %llu; copies into textures made in a kept "
               "target %llu, LOST (a frame not drawn, outside any target: its source not drawn) %llu\n",
               g_st.begun / frames, (unsigned long long)g_st.begun, (unsigned long long)g_st.ended,
               (unsigned long long)g_st.refused, (unsigned long long)g_st.abOff, (unsigned long long)g_st.closedAtEnd,
               (unsigned long long)g_st.left, g_st.pixels / frames, (unsigned long long)g_st.samples,
               g_st.begun != 0 ? g_st.beginNs / 1e3 / static_cast<double>(g_st.begun) : 0.0,
               g_st.ended != 0 ? g_st.endNs / 1e3 / static_cast<double>(g_st.ended) : 0.0, (unsigned long long)g_st.byWhat[1],
               (unsigned long long)g_st.byWhat[3], (unsigned long long)g_st.byWhat[4], (unsigned long long)g_st.byWhat[5],
               (unsigned long long)g_st.byWhat[6], (unsigned long long)(g_st.byWhat[0] + g_st.byWhat[2] + g_st.byWhat[7]), (unsigned long long)g_st.depthLeft,
               (unsigned long long)g_st.notDrawn, (unsigned long long)g_st.offKept, (unsigned long long)g_st.offByWhat[1],
               (unsigned long long)g_st.offByWhat[3], (unsigned long long)g_st.offByWhat[4], (unsigned long long)g_st.offByWhat[5],
               (unsigned long long)g_st.offByWhat[6],
               (unsigned long long)(g_st.offByWhat[0] + g_st.offByWhat[2] + g_st.offByWhat[7]), (unsigned long long)g_st.offRefused,
               (unsigned long long)g_copiesKept, (unsigned long long)g_copiesLost);
  std::fprintf(stderr,
               "[fzr] copies: the portraits' atlas: %.2f cells a frame (%llu), %llu heads' copies taken by their cell, %llu copies "
               "past its %d cells (made as before), %llu copies not 2:1 (the cell kept); the cells' clears: %llu the pass's load clear, %llu "
               "drawn (a partial clear or another value)\n",
               g_at.cells / frames, (unsigned long long)g_at.cells, (unsigned long long)g_at.heads, (unsigned long long)g_at.over,
               kCells, (unsigned long long)g_at.scaleOff, (unsigned long long)g_at.loadCleared, (unsigned long long)g_at.quadCleared);
  std::fprintf(stderr, "[fzr] copies: one-copy targets (select pictures, boulders): %llu copies made plain, %llu left to the "
               "conversion (not a colour format), %llu second copies (made as before)\n", (unsigned long long)g_at.plain,
               (unsigned long long)g_at.plainLeft, (unsigned long long)g_at.plainSecond);
  g_st = {};
  g_at = {};
  g_copiesKept = g_copiesLost = 0;
  if (g_keepLifts != 0)
    std::fprintf(stderr, "[fzr] keep: %llu tiles drawn in true frames left out to catch up (%llu of them kept by a KEEP)\n",
                 (unsigned long long)g_keepLifts, (unsigned long long)g_keepKept);
  g_keepLifts = g_keepKept = 0;
}
}  // namespace

gfx::RenderTargetLayout copies_layout(const gfx::RenderTargetLayout& scene) noexcept {
  return gfx::offscreen_target_layout(scene, copies_samples(scene.sampleCount));
}

bool copies_take(const TargetCopy& c) noexcept {
  if (g_open && g_plain && c.dest != nullptr) {
    if (!colour_copy(c.format)) {
      ++g_at.plainLeft;
      return false;
    }
    if (g_plainTaken) {  // (none expected: the target ends at its one copy)
      ++g_at.plainSecond;
      return false;
    }
    const gfx::ClipRect r = gx::map_logical_scissor(c.src);
    const auto fmt = gfx::offscreen_color_format();
    if (r.width <= 0 || r.height <= 0 || fmt == gpu::TextureFormat::Undefined)
      return false;
    const auto tex = gx::texture::resolve_target_texture(c.dest, static_cast<uint32_t>(r.width), static_cast<uint32_t>(r.height), fmt);
    gfx::add_cell_copy(tex.handle, r);
    g_plainTaken = true;
    ++g_at.plain;
    return true;  // (its clear: the EFB's rectangle at END, close)
  }
  if (!g_open || !g_atlas.on || c.dest == nullptr)
    return false;
  for (int32_t i = 0; i < g_atlas.used; ++i)
    if (g_atlas.dest[i] == c.dest) {
      // the head's copy: its cell is its picture (copied out at the pass's end); its clear is the EFB's at END (close)
      ++g_at.heads;
      return true;
    }
  if (g_atlas.used >= kCells) {
    ++g_at.over;
    return false;
  }
  if (c.dstWidth * 2 != static_cast<uint32_t>(c.src.width) || c.dstHeight * 2 != static_cast<uint32_t>(c.src.height))
    ++g_at.scaleOff;
  const int32_t i = g_atlas.used++;
  g_atlas.dest[i] = c.dest;
  atlas_cell(i);
  remap();
  const gfx::ClipRect r = gx::map_logical_scissor(c.src);
  if (r.width <= 0 || r.height <= 0 || c.src.width <= 0 || c.src.height <= 0)
    return false;
  // the texture at the copy's own size (its destination's units of its source's: 64 of 128), in the target's format (1:1: a plain
  // copy) or the blit's: texture::copy_format's (render1-vk99: a float target's blit is float, the copy keeps its range)
  const auto tw = std::max<uint32_t>(1, static_cast<uint32_t>(r.width) * c.dstWidth / static_cast<uint32_t>(c.src.width));
  const auto th = std::max<uint32_t>(1, static_cast<uint32_t>(r.height) * c.dstHeight / static_cast<uint32_t>(c.src.height));
  const bool same = tw >= static_cast<uint32_t>(r.width) && th >= static_cast<uint32_t>(r.height);
  const auto picture = gfx::offscreen_color_format();
  if (picture == gpu::TextureFormat::Undefined)
    return false;
  const auto fmt = same ? picture : gx::texture::copy_format(GX_TF_RGBA8, picture);
  const auto tex = gx::texture::resolve_target_texture(c.dest, same ? r.width : tw, same ? r.height : th, fmt);
  gfx::add_cell_copy(tex.handle, r);
  // (render1-b6l, measured on the Vega 11 at 2560x1440: the six cells' clear draws cost 0.35 ms of the atlas's 1.3) a cell's
  // whole-colour clear is the pass's own load clear: nothing draws into a cell before its open (the cells are disjoint; each
  // head's draws are mapped into its own cell), so the pass's clear already holds it when the value is the same (the first
  // cell sets it); a partial clear or another value is drawn as before
  if (c.clearColor || c.clearAlpha || c.clearDepth) {
    if (c.clearColor && c.clearAlpha && gfx::offscreen_load_clear(c.clearValue, c.clearDepth, c.clearDepthValue))
      ++g_at.loadCleared;
    else
      gfx::push_clear_rect(r, c.clearColor, c.clearAlpha, c.clearDepth, c.clearValue, c.clearDepthValue), ++g_at.quadCleared;
  }
  ++g_at.cells;
  return true;
}

// (render1-a4i) a target of a frame not drawn is open (drawing back on inside it): stream.cpp copy counts its copies
bool copies_kept_open() noexcept { return g_lifted; }

void part_copies_init() noexcept {
  Hooks h;
  h.packet = on_packet;
  h.frameEnd = on_frame_end;
  h.line = on_line;
  set_hooks(kCopies, h);
}
}  // namespace aurora::fzr
