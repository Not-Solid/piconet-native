// fzr order (order.hpp): CORE. The place's target and the layer, as presentation asks them in the stream.
#include "order.hpp"
#include <cstdlib>
#include <cstring>

#include "gen.hpp"
#include "rec.hpp"
#include "fzr.hpp"  // (render1-vk27: draw_layer)
#include "../gfx/recording.hpp"
#include "../gx/gx.hpp"
#include "../gx/pipeline.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace aurora::fzr::order {
// ---- THE PLACE'S TARGET (order.hpp `now`; sload4) ----
namespace {
uint64_t s_now[6] = {};  // (the stream thread's)
bool now_from_record(Now& out, bool withProj) noexcept {
  const TargetNow* tn = target_in_force();  // (render1-vk102, 10.J rule 4: the target row in force at this place)
  if (tn == nullptr)
    return ++s_now[2], false;
  const rec::Target& t = tn->target;
  if (withProj) {
    std::memcpy(out.proj, tn->proj, sizeof out.proj);
    out.perspective = t.projType == GX_PERSPECTIVE;
  }
  out.viewport = gx::map_logical_viewport({.left = t.viewport[0], .top = t.viewport[1], .width = t.viewport[2], .height = t.viewport[3],
                                           .znear = t.viewport[4], .zfar = t.viewport[5]});
  out.scissor = gx::map_logical_scissor({.x = t.scissor[0], .y = t.scissor[1], .width = t.scissor[2], .height = t.scissor[3]});
  out.render = out.viewport;
  return true;
}
} // namespace
void now(Now& out, bool withProj) noexcept {
  // STEP F (nogx4s): the record is the only source, whatever the switch; no record / no row: Now's own defaults, counted
  if (now_from_record(out, withProj))
    return void(++s_now[0]);
  ++s_now[1];
  out = Now{};
  rec::fallback("order now: the viewport, scissor and projection at this place", rec::kNoRecord);
}
uint64_t now_count(int what) noexcept { return what >= 0 && what < 6 ? s_now[what] : 0; }

// ---- THE DRAW'S LAYER (order.hpp `layer_now`; sload5) ----
namespace {
uint64_t s_layer[4] = {};  // (the stream thread's)
} // namespace
bool layer_now(uint32_t& layer) noexcept {
  ++s_layer[0];
  layer = draw_layer();  // (render1-vk27, cut D1: the layer the stream draws now)
  return true;
}
uint64_t layer_count(int what) noexcept { return what >= 0 && what < 4 ? s_layer[what] : 0; }

} // namespace aurora::fzr::order
