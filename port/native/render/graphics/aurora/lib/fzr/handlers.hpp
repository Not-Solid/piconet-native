#pragma once
// fzr::handlers: THE HANDLERS' TABLE (render1 step 10 (3a)): every caller of the draw entry points (GXBegin fn_8003462C, the
// list call fn_80078344), listed mechanically from the generated tree by port/native/app/tools/handlers-census.py, each with
// its RUN-TIME AXES (the draw states its own code or the code up its call paths sets from values or from more than one
// constant: dst alpha, z, cull, blend, colour / alpha write, texture-matrix slots, alpha compare) or none ("no run-time
// axes"). The rows: handlers_table.inc (generated, never edited by hand). A caller is named as the exe sends it
// (sim_fn_guest_at): fn_800xxxxx's address, or (M << 24) | offset for fn_M_XXXXX.
#include <cstddef>
#include <cstdint>
#include <string>

namespace aurora::fzr::handlers {
struct Row {
  uint32_t name;    // the caller (above)
  uint32_t axes;    // bit per axis (handlers_table.inc's head)
  uint32_t up;      // the axes that come from up its call paths
  uint32_t placed;  // (render1 step 10 (3b)) the course loop fn_1_9BBE4 is up its call paths: its placements' destination alpha
  uint32_t combo, combos;  // (render1 step 10 (3b)) its per-path combos: the first in kCombos, the count
};
// (render1 step 10 (3b)) ONE PER-PATH STATE COMBO of a caller (handlers_combos.inc): the values one call path's first setters give
// the caller's run-time axes, each field -1 where the path leaves the key's own value (a run-time value, or an axis it does not set)
struct Combo {
  enum : int { ZCompare, ZFunc, ZWrite, Cull, BlendType, BlendSrc, BlendDst, BlendOp, ColourWrite, AlphaWrite, TexMtx0,
               AlphaComp0 = TexMtx0 + 8, AlphaRef0, AlphaOp, AlphaComp1, AlphaRef1, Fields };
  int16_t v[Fields];
};
const Row* find(uint32_t name) noexcept;  // the caller's row; nullptr: NOT IN TABLE
const Row* rows(size_t& count) noexcept;   // (gpu-seed-1) every row, in name order (the seed's keys with no drawer named)
const Combo* combos(const Row& row) noexcept;  // the row's first combo (row.combos of them)
std::string name_of(uint32_t name);       // "fn_800xxxxx" / "fn_M_XXXXX"
// (render1-vk155) THE LIST CALL's WRITE STATES: every (colour write, alpha write) pair the game's code can hold at a baked model's
// list draw (fn_80078344's callers, the census's FZR_HANDLERS_LIST_CALLERS: each per-path combo's colour / alpha write, -1 the state
// as the game leaves it otherwise: on, as __GXInitGX sets both), as bits: bit (colour << 1 | alpha). The disc walk tells each baked
// key under every one of them (disc_walk.cpp keys_of): bg_common's fn_1_103FCC and Sand Ocean's fn_1_DC204 draw models with the
// alpha write off; the host's hidden-HUD span (gfx/gfx_frame.c gfx_hud_layer_begin, the census's HOST_SETTERS) draws the HUD's layers
// (the face board, the viewport banners: a race's results) with both off
uint32_t list_writes() noexcept;
std::string line();                       // "callers found N / in table N / no run-time axes M"
}  // namespace aurora::fzr::handlers
