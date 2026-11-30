#pragma once
// THE HIDDEN PIXELS (render1-vk54): a pass's draws by what their state says of the pixels they leave, so that the pixels the
// final picture hides are not shaded ("the depth first"), and the overdraw count that measures it.
//
// THE DEPTH FIRST (AURORA_VK_DEPTH_FIRST: 0 off (the default until the same-picture test passes), 1 on, 2 also the alpha-tested writers' depth first; 3 A MEASUREMENT ONLY, the picture not the game's: the depth writers that blend taken as First too). A pass with a
// depth target is cut into GROUPS at its BARRIERS (the EFB clears; the depth writers the rule below cannot stand for). In a
// group, the FIRST class's draws (depth tested LEQUAL and written; every channel the group writes written by them, with no
// value from what is under them; no discard; no stencil mark) are drawn twice: first their DEPTH alone (no colour written; in
// any order: the nearest depth is the same whatever the order), then every draw of the group in the game's order, the First
// class's with the depth compare EQUAL and no depth written. Why each pixel ends as the game's, pixel for pixel: at a pixel let
// Z be the group's nearest depth (the one written first and the First class's); the game's last draw there is the LAST of
// the group's draws that reach Z (an or-equal test: of two at one depth, the later shows), and so it is here: the First
// class's draws pass EQUAL exactly where their depth is Z, in the game's order, and the other writers (LEQUAL / LESS, whole,
// drawn as they are) pass exactly as in the game once a First draw has reached Z (before it, a LESS draw at Z loses here and
// there alike, and a nearer one overwrites all that was under it); every draw before the last one at Z is overwritten whole
// in both, and every draw after it is tested against Z in both. The depth left is the same (the nearest). Coplanar pairs
// (decals, road marks, the start line, a machine's shadow on the road) keep the later one on top, as the GameCube's LEQUAL.
// What may not be in a group (BARRIERS, drawn as they are, between groups): a draw that writes depth and blends, writes part of
// what the group writes, or compares other than LEQUAL / LESS (ALWAYS, GEQUAL ...); a stencil mark (its count is kept by every
// pixel it reaches, not only the nearest); the EFB clears.
//
// THE OVERDRAW COUNT (AURORA_VK_OVERDRAW=1, off by default; an instrument: its queries cost GPU time, never in a timing row):
// every draw of a pass with a depth target counted by class: draws, fragment shader invocations and samples passed (a pipeline
// statistics and an occlusion query around each draw), as layers of the pass's pixels; "[vk] overdraw" every 600 frames.
// AURORA_VK_TINY=1 (an instrument): every pass with a depth target drawn into a 16 x 9 corner (its viewports and scissors
// scaled): the pass's cost without its pixels (the vertex side and the draws' own).
#include "device.hpp"
#include "pipelines.hpp"

#include <cstdint>
#include <string>

namespace aurora::vk::hidden {
enum class Cls : uint8_t {
  Barrier,     // keeps its place and ends a group (above)
  First,       // its depth first, then its colour where its depth is the nearest
  AlphaWrite,  // LEQUAL, written whole, discards (alpha test): drawn as it is (its depth first too under AURORA_VK_DEPTH_FIRST=2)
  LessWrite,   // LESS, written whole: drawn as it is
  Blend,       // no depth written; blends or writes part of a target
  Alpha,       // no depth written; discards
  Plain,       // no depth written; writes whole, no discard
  Count
};
const char* name(Cls c) noexcept;
uint32_t mode() noexcept;  // AURORA_VK_DEPTH_FIRST (read once)
bool tiny() noexcept;      // AURORA_VK_TINY=1 (read once)
bool tiny_one() noexcept;
// (render1-vk61) AURORA_VK_SORT_TEST=1, A MEASUREMENT ONLY (the picture is NOT the game's where two of a run meet at one depth): each run
// of consecutive First draws (depth-first off) recorded sorted by pipeline, then by its sets: the most an order-free run could take
bool sort_test() noexcept;  // (render1-vk61) AURORA_VK_TINY=2: also every draw cut to ONE instance of its first triangle (the per-draw cost alone)
// a draw's class by its state as drawn (its recipe; `count` the pass's colour targets); `written` (out): the channels it writes,
// 4 bits a target
// (render1-vk56) `why` (out): a Barrier's reason (Why), for the count
enum class Why : uint8_t { None, Stencil, BlendWrite, Compare, Settled };
// (render1-vk56) `z`: the draw's z word (render1-vk52: its depth test / write / compare travel with it; pipes::draw_z)
// (render1-vk61) `blendOff`: the draw's first target drawn with blending off (vk.cpp identity_blend: its blend an identity)
Cls classify(const pipes::Recipe& r, uint32_t z, uint32_t count, bool depthTarget, bool stencilTarget, uint16_t& written, Why& why,
             bool blendOff = false) noexcept;

// THE GROUPS of a pass's draws (`cls` and `written` per draw, in the game's order; clears are Barrier): a First / AlphaWrite /
// LessWrite draw that does not write every channel its group writes becomes a Barrier (its group cut there), until none is left
void settle(Cls* cls, const uint16_t* written, uint32_t n, Why* why = nullptr) noexcept;

// the overdraw count
struct Count;
Count* make_count(const Dev& d) noexcept;  // (null when AURORA_VK_OVERDRAW is off)
// the slot's results of kInFlight frames ago read (its fence waited) and added; its queries reset on `cb` (outside a pass)
void count_begin(const Dev& d, Count* c, VkCommandBuffer cb) noexcept;
// a pass of `pixels` begun (its role); then each draw between draw_begin and draw_end (`first`: the depth-first draw of it)
void count_pass(Count* c, const std::string& pass, uint64_t pixels) noexcept;
bool draw_begin(Count* c, VkCommandBuffer cb, Cls cls, Why why, bool first) noexcept;
void draw_end(Count* c, VkCommandBuffer cb) noexcept;
void frame_done() noexcept;  // (the walk, once a frame) the table every 600 counted frames
}  // namespace aurora::vk::hidden
