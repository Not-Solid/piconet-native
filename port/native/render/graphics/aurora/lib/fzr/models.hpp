#pragma once
// fzr::models: STAGE 1 RULES 5 AND 6, THE GAME's BAKED MODELS DRAWN FROM ROWS (render1-vk85; agent_docs/render1/what-made-it-run.md
// 10.H rules 5, 6). The game thread writes the models' records (port/native/gfx/gfx_fzr_geom.c "THE MODELS' RECORDS": its head
// comment is the wire format) into ONE RUN PACKET a run of consecutive rows (part Meshes 10, op 1).
// - RULE 5, THE MARKER (part_models.cpp, the stream thread): a run is one packet; its bytes are copied ONCE into the frame's own
//   storage and ONE command is recorded for it (Marker below), at its place in the stream, with what the stream knows there and
//   the rows do not: the layer, the logical -> render mapping of the viewport (the copy target's origin, the layer's scale), the
//   mark kinds the layer culls (a frame left out: every kind; its states are still read), the motion classes of the layer. Nothing
//   is done a row there. The packet's lifetimes are the frame's: a held frame, a replayed layer carry its bytes as they carry it.
// - RULE 6, THE WORKER DRAWS (models_draw.cpp, the render worker): before the frame's walk (gfx end_frame's task, after the core's
//   upload) every marker of the frame is EXPANDED in stream order: the kits handed over (kit.hpp) applied, each row's entry found
//   or made, consecutive rows of one entry become ONE INSTANCED DRAW, each row's record written into the core's worker room
//   (batch.hpp worker_room); the walk (vk.cpp walk_pass) then draws a marker's draws in its place. A frame's freed kits go after
//   its walk (done()).
#include "batch.hpp"
#include "kit.hpp"

#include <cstdint>
#include <memory>

namespace aurora::gfx::detail {
struct FramePacket;
}
namespace aurora::gfx {
struct RenderTargetLayout;
}
namespace aurora::fzr::models {
// THE MARKER's PAYLOAD (a custom draw's; the render worker reads it back)
struct Marker {
  uint32_t id = 0;              // its number (the stream thread's count): the expansion's table
  uint32_t at = 0, bytes = 0;   // the run's bytes in the frame's storage
  uint32_t layer = 0;           // stream::layer_now()
  float scale[2] = {1, 1}, move[2] = {0, 0};  // the viewport's logical -> render mapping now (gx::map_logical_viewport is affine)
  uint32_t culls = 0;           // bit k: the mark kind k is left out here (stream::layer_culls; a frame left out: all)
  uint32_t worldClass = 0, machineClass0 = 0;  // (batch.hpp world_class, machine_class(0) of the layer now)
  uint32_t screenBlock = 0;
  // (render1-vk121) THE SCENE LOAD's ANCHOR: a marker with no run that the stream puts right after the scene load's task (sload.cpp
  // command: the look's pass): 1 + the anchor machine. The worker draws there, after the look, the anchor's own rows of the frame met
  // before it in its layer (anchor_row: BODY, BURNER, EFFECT marked 1 + the anchor), so the look reads the world's depth without them
  // (the road under the machine builds as the rest) and the machine, its flames and effects are drawn real over it. 0: a run's marker.
  // (render1-vk135) Past 255: a VIEW mark (3 << 8 | sub-kind), whose rows are kept aside exactly by it (the machine's own load of the
  // Garage stand's machine, the host's own drawing MENU_MARK(4))
  uint32_t late = 0;
};
static_assert(sizeof(Marker) <= 128);
// (render1-vk121; the stream thread, sload.cpp at the scene load's task) the anchor's marker (Marker::late) put at the stream's place
// now; false: none put (no models' draw type yet, no room)
bool put_late(uint32_t anchorPlusOne) noexcept;
uint64_t draw_type() noexcept;  // (the markers' custom draw type; 0 none yet)
// (render worker, gfx end_frame's task, after core_upload) the frame's kit events applied and its markers expanded
void expand(const gfx::detail::FramePacket& frame, std::shared_ptr<kit::Events>&& events) noexcept;
// (render worker, the walk) a marker's draws, in order: `fn` once a draw with the viewport and scissor (render pixels: x, y, w, h,
// znear, zfar; scissor x0, y0, x1, y1) it is drawn under and its camera record. False: not a marker
struct Draw {
  BatchItemView item;
  float vp[6];
  int32_t sc[4];
  uint32_t record;
};
// (render1-vk104: `target` the pass's layout: the immediate rows' told forms are keyed by it, their twins drawn where it holds them)
bool view(uint64_t drawType, const void* payload, size_t size, const gfx::RenderTargetLayout& target, void (*fn)(void* user, const Draw& d),
          void* user) noexcept;
// (render1-vk104; the stream thread, at a run) the immediate rows' index patterns made once into the retained index region
void imm_patterns() noexcept;
// (render worker, after the frame's walk) the frame's freed kits let go
void done() noexcept;
void line(double frames);
// (render1-vk171, course-missing-with-picture.md) THE HELD CHECK, in every build: what the renderer was told and does not hold, noted
// where it happens (any thread): a model file's LOAD with no copy, a LOAD it could not read, a mesh it could not bake (no room, a
// format the bake does not take), an immediate row's texture it could not bind. With the rows the worker drops for a model it does
// not hold (no kit, no entry, no state), said a second after each cut and every second any is above 0 (done(): FAILURE), and every
// 600 frames (PASS too). (worm-1) StitchedNoBone: a stitched model's list loaded whose vertices name a matrix slot that holds no
// bone of the model (geom's walk: sticky_bones); with the worker's stitched rows drawn with a slot the palette does not hold
enum class Held : uint32_t { NoCopy, Unreadable, NotBaked, ImmFailed, StitchedNoBone, Count };
void held_note(Held what) noexcept;
}  // namespace aurora::fzr::models
