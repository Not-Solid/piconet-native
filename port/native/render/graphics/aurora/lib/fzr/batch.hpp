#pragma once
// fzr's core (native-render fzr2/INTERFACE.md v1): batches whose commands live across true frames, per-draw slots with a
// motion class, one camera record a (batch, layer), and pictures between drawn from the same kept commands with only the
// corrections table changed.
//
// - A part's draws go in a Batch (its draw list: pipeline, bind groups, a retained mesh, a slot range a draw). The batch is
//   recorded into a render bundle once and kept across true frames while its draw set stays the same (batch_set with an
//   equal list, the same visible counts); batch_draw puts it at its place in the stream (a custom draw: at its place in the
//   held frame's passes too, so the pictures between execute the same bundle).
// - Everything that changes from frame to frame is data the bundle reads, at fixed places: the slots (a storage buffer, the
//   part writes its slots each true frame: model-view, motion class, its own values), the camera records (the GX projection
//   at the batch's place), the corrections table (a mat4 a motion class: identity in a true frame, a picture between's in
//   it). The core uploads slots and cameras once a true frame on the render worker before that frame's submit, and the
//   corrections once a picture (redraw.cpp draw_picture: the same Picture and corrections the GX path's draws take).
// - Nothing here runs or changes anything until a part makes a batch: no buffer, no
//   draw type, no upload, no write in a picture between.
//
// Threads: batch_*, slots_*, slot, pipeline_register, machine_class: the stream thread (a part's hooks). core_picture, the draw
// callback: the render worker.
#include "fzr.hpp"

#include <aurora/gfx.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace aurora::fzr {

// ---- slots ----
constexpr uint32_t kSlotBytes = 128;
// (the core's slots and data: no total of their own. THE CORE'S TOTALS FROM THE DATA (engine6, batch 13; the session
// coordinator's decision (c), 2026-11-22 04:55): a reserve that finds no range makes the core's room larger there and then
// (doubled until it fits, up to the device's storage binding), the CPU copies first and the GPU's buffers before the render
// worker records the first draw that carries the new size (batch.cpp make_gpu); a pointer from slot() / data() is good until
// the next reserve)
constexpr uint32_t kSlotStill = 1u << 0;   // Slot::flags: no motion (the host holds it still)
constexpr uint32_t kSlotFlat = 1u << 1;    // Slot::flags: not perspective (its motion's share 0, as a flat GX draw's)
constexpr uint32_t kSlotHidden = 1u << 2;  // Slot::flags: not drawn this frame (the prelude's fzr_clip puts it outside the picture;
                                           // the core sets it for instances past an item's batch_visible count)
constexpr uint32_t kSlotOverride = 1u << 3;  // Slot::flags: sload2 (batch 9): the slot has an override code (flags >> kSlotCodeShift):
                                             // in a picture whose header overrides that code (motion_override.hpp) its motion
                                             // is the header's, whatever the picture and whether held still or not
constexpr uint32_t kSlotCodeShift = 8;       // sload2 (batch 9): the code's place in Slot::flags (24 bits)
struct Slot {
  float mv[12];       // model -> the TRUE picture's view space, row-major 3x4 (the GX position matrix as the game set it)
  uint32_t motion;    // motion class (below)
  uint32_t flags;     // kSlotStill, kSlotFlat
  uint32_t user0, user1;
  float data[16];     // the part's own: 4 vec4
};
static_assert(sizeof(Slot) == kSlotBytes);
struct SlotRange {
  uint32_t first = 0, count = 0;
  explicit operator bool() const noexcept { return count != 0; }
};
// the parts' own per-frame data beyond a slot (group 0 binding 4, array<vec4f>), uploaded with the slots
// (batch 6: a generated form's record is the GX block of its state, 112-223 vec4 a draw; only written spans are uploaded; an
// engine's range for generated records grows from what its frames wanted: models.cpp kGenRoom0. engine5, batch 11: with a
// view's own engines the four engines' records, the instances' data and the immediate route's filled 16 MiB; a 32 MiB total
// was its stop-gap. engine6, batch 13: no total; the room grows from what the reserves ask, above)
struct DataRange {
  uint32_t first = 0, count = 0;
  explicit operator bool() const noexcept { return count != 0; }
};
float* data(uint32_t at, uint32_t vec4s) noexcept;
Slot* slot(uint32_t index, uint64_t key) noexcept;

// ---- motion classes (redraw.cpp's corrections, one table) ----
namespace motion {
constexpr uint32_t None = 0;
constexpr uint32_t World = 1;
constexpr uint32_t Machine0 = 2;   // + i, 0..29
constexpr uint32_t Icon0 = 32;     // + i
constexpr uint32_t Host0 = 62;     // + j, 0..7
constexpr uint32_t Flat0 = 70;     // + s, 0..63
constexpr uint32_t Object0 = 134;  // + s, 0..254
constexpr uint32_t LayerWorld = 389;
constexpr uint32_t LayerMachine0 = 390;  // + i
constexpr uint32_t Count = 420;  // one screen's classes
// Versus's split screen (render1 decision 47): screen v's own World, machines and icons are its classes + v * Count (the rest of its
// classes the same as screen 0's); the table holds every screen's (a request of one screen fills screens 1 to 3 with screen 0's)
constexpr uint32_t Screens = 4;
constexpr uint32_t Table = Count * Screens;
}  // namespace motion
uint32_t machine_class(uint32_t i) noexcept;  // machine i's in the layer decoded now (layer 1: its own; layer 0: its screen's)
uint32_t world_class() noexcept;
// The screen of the draw decoded now (the stream thread): its record's viewport in the frame, by top then left (0: the first, the
// one screen's; a draw with no record 0): gx::redraw::screen_of
uint32_t draw_screen() noexcept;
// (the stream thread) draw_screen as the draw's class block (layer 0's world and machines): the core's corrections are bound as far
// as the highest block given (one in a one-screen race)
uint32_t screen_block() noexcept;
// (render worker) the corrections' blocks bound now (1 to motion::Screens): a picture between's table is made for these alone
uint32_t core_blocks() noexcept;

// ---- pipelines ----
// A maker makes the Vulkan side's pipeline for `target` (forms::make) and returns its id (null: failed); the core keeps the id
// by target layout (made = the id is not null). pipeline_vk: that id for an item's pipeline on a target (null: none / failed)
using PipelineMaker = const void* (*)(const gfx::RenderTargetLayout& target, uint32_t id, void* user);
const void* pipeline_vk(uint32_t id, uint64_t targetKey, uint8_t* part = nullptr) noexcept;  // (part: its Part, render1-vk24)
// (render1-vk5, the render worker) A BATCH DRAW AS DATA for the Vulkan backend: `fn` is called once a drawn item of the version
// the draw names, in its recording order: its Vulkan pipeline on `targetKey` (null: none made), its draw's numbers and its mesh's
// places in the frame's vertex / index buffers. `record`: the camera record the draw binds. False: not a batch draw
// (render1-vk93, what-made-it-run.md 10.K) ONE DRAW OF SEVERAL MESHES: a sub-draw of an item, drawn in order under the item's one
// pipeline, sets and state. (render1-vk96) IN THE ORDER OF AN INDEXED INDIRECT DRAW's COMMAND (VkDrawIndexedIndirectCommand), so the
// item's sub-draws are its one indirect draw's commands as they are: the shared index buffer bound at 0 (16-bit indices: firstIndex
// counts from its start), the shared vertex buffer bound at 0 (vertexOffset: the list's first vertex, its place a whole vertex),
// the record by the instance (firstSlot: the first instance's slot)
struct BatchSub {
  uint32_t count = 0, instances = 0, firstIndex = 0;
  int32_t vertexOffset = 0;
  uint32_t firstSlot = 0;
};
static_assert(sizeof(BatchSub) == 20, "an indexed indirect draw's command");
struct BatchItemView {
  const void* vkPipeline = nullptr;
  bool indexed = true;
  bool index32 = false;
  uint32_t count = 0, firstIndex = 0, firstSlot = 0, instances = 0, dstAlpha = UINT32_MAX;
  uint32_t z = 0;  // (render1-vk52) BatchItem::z
  int32_t baseVertex = 0;
  uint32_t vtxAt = 0, vtxBytes = 0, idxAt = 0, idxBytes = 0, vertexStride = 0;
  // (render1-vk61) BatchItem::vlayout / vtxBase: its baked vertices through the fixed vertex input (geom::layout(vlayout): the
  // vertex input; the shared vertex buffer bound at vtxBase); 0: none (its text reads no vertex input)
  uint32_t vtxBase = 0;
  uint16_t vlayout = 0;
  bool blendOff = false;  // (render1-vk61) BatchItem::blendOff
  bool twin = false;      // (render1-vk110) the HDR HUD's twin of the draw (its pipeline): drawn with the twin's state (vk pipes::twin_of)
  // (render1-vk93) the item's sub-draws (render1-vk96: the walk draws them as ONE indirect draw, in order; the item's own count /
  // firstIndex / idxAt / vtxBase / firstSlot / instances are unused then); null: none (the item is one draw)
  const BatchSub* subs = nullptr;
  uint32_t nSubs = 0;
  bool table = false;  // its textures through a texture table (pool arrays) rather than a group of its own
  uint8_t part = 0;    // (render1-vk24) its pipeline's Part (the GPU time by pass names a pass's segments by it)
  // (render1-vk7) sets 1..3's contents (vk/sets.hpp ids; 0: nothing bound there): the item's own vkSets, and at its table's
  // set the Classes form's 8 pool arrays (pool::vk_view of its classes; 0 where a class has no array yet: the stand-in)
  uint64_t sets[3] = {0, 0, 0};
  // (render1-vk77, C3) the backend's kept handles for this item (its snapshot's slot, the render worker's): null until the backend
  // resolves its pipeline, layout and recipe for the pass's target; kept with the snapshot's version
  void** kept = nullptr;
};
// (render1-vk7, the render worker) THE CORE's BUFFERS ON VULKAN for set 0 (a sets.hpp content: 0 the camera records, a dynamic
// uniform of kRecordBytes; 1 the corrections; 2 the slots; 3 the slots before; 4 the data); `shadow`: binding 1 the shadow's
// 0: no core made yet
uint64_t core_vk_set() noexcept;
constexpr uint32_t kRecordBytesVk = 256;  // (= batch.cpp kRecordBytes: the dynamic offset's unit)
// THE SCENE's LAYOUTS (render1-vk74; the owner's try copy: Motion Blur on, then the Garage: 57 draws left out after the lift on
// the copies' layout, which nothing had been made for): a screen draws on the scene's layout and on the copies' targets' beside
// it (part_copies.cpp: gfx::offscreen_target_layout at the copies' samples: the scene's colour alone and its depth; another
// layout while the scene has the motion target or the normals). WHAT IS MADE AHEAD FOR ONE IS MADE FOR THE OTHER: registration,
// the route's told sets (imm_forms ahead_take) and layout_ahead ask both. Equal to `scene` when it has the colour alone
gfx::RenderTargetLayout copies_layout(const gfx::RenderTargetLayout& scene) noexcept;
// the id (0: failed) names it in BatchItem::pipeline; made ahead for the scene's layout and copies_layout(it)
uint32_t pipeline_register(Part part, PipelineMaker make, void* user) noexcept;
// (stream thread) also made ahead on a thread for `target` (e.g. gfx::layer_target_layout(): a layer pass's); its state as above,
// -2 not prepared (batch_ready_for prepares it then)
void pipeline_prepare(uint32_t id, const gfx::RenderTargetLayout& target) noexcept;
int pipeline_state_for(uint32_t id, const gfx::RenderTargetLayout& target) noexcept;
// THE MAKERS (nogx6p; the owner's rule: a frame never waits seconds on a pipeline): every pipeline is made on the core's maker
// threads from ONE queue, never a thread each. Registration and pipeline_prepare queue it in the BACKGROUND (below normal, in
// the order asked: the forms told ahead, the kept list's); a draw's need moves it to the FRONT at once (pipeline_need): taken out
// of the background queue and made on a maker at normal priority (one maker serves only such asks), or, being made already, that
// maker raised. `boundUs` bounds the caller's wait (UINT32_MAX: until made, as pipeline_wait); 1 made, -1 failed, 0 not made
// within the bound (the caller leaves the draw out of this frame and asks again in the next; a pipeline asked to the front once
// is not asked again: the next asks only read its state)
int pipeline_need(uint32_t id, const gfx::RenderTargetLayout& target, uint32_t boundUs) noexcept;
// THE COVER (nogx6v, main's (a): "the pipelines are made BEFORE the screen that needs them shows"): fzr's say in the start's veil
// (gfx::set_veil_ready, registered at the library's load; AURORA_FZR_COVER=0: none). The veil lifts only on a true frame the GX
// path's count calls whole AND with nothing of fzr's left out of a frame since the frame before AND nothing on the makers (the
// screen's told-ahead sets and kept forms, every pipeline its draws asked: all made). Counted from the first shown frame: the
// engine's flush and the immediate route tell each item left out (cover_left_out); cover_line() says it (the engine's line)
// (nogx6y, main's (3)) `who` (a drawer's name), `what` (its form or pipeline key) and `why`: each left-out after the lift is told
// in the log (the first 48), so every one is found by its form and drawer
void cover_left_out(uint64_t n, const char* who = nullptr, uint64_t what = 0, const char* why = nullptr) noexcept;
bool cover_telling() noexcept;  // (whether a left-out would be told now: the cover lifted, fewer than 48 told)
std::string cover_line();
// (render1-a3l probe) THE PIPELINES BY SOURCE: the source a pipeline registered on this thread now is counted under (0 other: the
// route's draws, the engine's batches; 1 the disc walk; 2 the kept list; 3 its other-cull twin; 6 the told seed's sets; a maker
// job of the immediate route's is 5 by itself); returns the one before. source_line(): the counts, at the lift
uint8_t pipeline_source(uint8_t src) noexcept;
uint8_t pipeline_source_now() noexcept;
std::string source_line();
// (nogx10) THE OWNER'S UP-FRONT PREPARATION (2026-11-22: "every shader is prepared up front, on the first start, behind one
// preparing screen, and kept"): every named set of the seed is told at the start (gfx pipelines_ahead) and every job the makers
// take holds THE COVER, so nothing told is made after it (the only way). prepare_progress: jobs made / asked so far (the
// preparing screen's ring)
void prepare_progress(uint64_t& made, uint64_t& asked) noexcept;
// A LAYOUT AHEAD (nogxF; main 2026-11-22, after the owner's first run of a build that draws only by fzr: Anti-aliasing and Motion
// Blur changed in Options left 111,319 draws out while their forms were made for the new target layout: "a picture setting takes
// effect only once the new layout's forms are made"). The host's presenter asks BEFORE it changes the scene's targets:
// layout_ahead(from, next): every pipeline of the core known for `from` (made or in the making: the engines' forms) is
// queued for `next` and for copies_layout(next) in the background, and the route is asked the same for both
// (imm_forms::layout_ahead). Any thread. layout_ahead_waiting(): what
// is still to make (the makers' queues and work, + an ask the route has not taken): the
// presenter switches at 0, or past its bound, said loudly. Nothing is covered and nothing waits in the frame: the picture
// stays as it was until then.
void layout_ahead(const gfx::RenderTargetLayout& from, const gfx::RenderTargetLayout& next) noexcept;
size_t layout_ahead_waiting() noexcept;
bool cover_holding() noexcept;  // (nogxF) the start's cover still holds for fzr's forms (the up-front preparation under way)
// (nogxG, the owner 2026-11-23: "ALL the Options layouts are made UNDER the ring at first start; NOTHING is made in the background
// after the lift") cover_more(true): the host has more to ask of the makers under the cover (its other target layouts, one
// layout_ahead after another): the cover does not lift until cover_more(false). Taken only while the cover holds; its lift clears
// it. prepare_handed_over(): both drawers have handed their forms over (the engine's and the route's: every pipeline of the
// scene's layout is known to the core from then, so a layout_ahead asked now is complete)
void cover_more(bool more) noexcept;
bool prepare_handed_over() noexcept;
// THE LAYOUT COVER (render1 step 3 P5 part 2; main's decision 26: "a layout change in Options shows the cover and prepares the new
// layout before the picture returns, as modern games do"). The presenter (aurora_present.cpp) raises it when an Options change of
// the scene's target layout (MSAA, the motion target, HDR) begins after the start's cover lifted, with the veil held (gfx::veil(1):
// the cover's black and its ring are the picture, the game going on under it), and asks the veil to show once the switch is made:
// it lifts on the first true frame drawn whole with nothing of fzr's left out and nothing on the makers (the start's own rule).
// layout_cover_up(next, from): raised (the makers at normal priority and the draws' own maker on the background too, as under the
// start's; the ring counts the jobs from here); layout_cover_switched(): the change is made (the ring full); layout_cover_holding():
// raised and not lifted yet. Its lift says "lifted: N made under it"; cover_line() (the engine's line) says what was made and
// left out after the last lift (each 0 when the cover did its work)
void layout_cover_up(uint64_t next, uint64_t from) noexcept;
void layout_cover_switched() noexcept;
bool layout_cover_holding() noexcept;
std::string layout_cover_line();  // (the counts above, in words)
// (nogxD2, THE START GATE) true while the up-front preparation still has work under the start's cover: the hand-overs not both in,
// a job queued or being made (cover_waits_for_makers), or the host's other layouts still to ask (cover_more). False with no
// up-front preparation and once the cover lifted. The host's gate (aurora_present_prepare_waiting) holds the game while it is true
bool prepare_waiting() noexcept;
// (render1-a3r6, THE LIFT LINE: the owner's rule "everything prepared up front, nothing made after the lift") the lift is the first
// of the start gate's opening (prepare_waiting turned false: nothing left to make) and the cover's lift (the picture shown);
// lift_mark keeps what was made by then and says lift_line once (true: this call marked it). lift_line: the makers' pipelines made
// of those wanted, by kind (forms, the route's jobs), what waits now, and after the lift what was made since it, by kind
// (0 on a sound start). Said at the lift, at the cover's lift and at the run's end (aurora_present_stop). Any thread
bool lift_mark(const char* why) noexcept;
bool lifted() noexcept;  // (render1 step 10 (2)) whether THE LIFT was marked: a form made after it is UNPREPARED (forms.cpp)
std::string lift_line(const char* when);
// (render1-vk155) THE LIFT CHECK (the owner's bar: 0 pipelines made in play, 0 forms made after the cover lifts): a form or a pipeline
// made after the lift with no layout cover up is a FAILURE: lift_failing() says whether one made now would be; lift_failure(form)
// counts it (a form: gen.cpp learn; a pipeline: the makers here) and gives the count so far. Each is told by ONE line holding "THE
// LIFT CHECK FAILURE" (the first 64 of a kind), and lift_line says "THE LIFT CHECK FAILURE: forms N, pipelines M" or "THE LIFT
// CHECK PASS" (the walks' counts read it). Any thread
bool lift_failing() noexcept;
uint64_t lift_failure(bool form) noexcept;
// (nogxD2, ONE BAR) the preparing screen's one fill: `made` of `whole`, the whole estimated from what is asked so far and the other
// layouts still to come (prepare_plan: the host's count, told once before its first layout_ahead), each as large as the largest
// asked. The screen draws it monotone (aurora.cpp). Any thread
void prepare_plan(uint32_t otherLayouts) noexcept;
void prepare_whole(uint64_t& made, uint64_t& whole) noexcept;
// (nogx11) the preparation's hand-overs done: (bit 1 the engine's: gone with the engine, render1-vk89) bit 2 the route's
// (imm ahead_take / its kept and stock forms, or none to come). Until both, the cover holds even with no job queued yet (a warm
// start under load lifted it at 3.2 s, before the told forms were queued: 67 made after it, one draw not drawn)
void prepare_told(uint32_t bit) noexcept;
// Any other pipeline making on the same makers (e.g. the immediate route's forms): `run(user)` on a maker thread, in front of the
// background (`front`: a draw needs it now) or behind it
void pipeline_job(void (*run)(void* user), void* user, bool front) noexcept;
// (nogx6y) the same, for a LATER screen (a form told ahead that no draw needs yet): made after everything else, and it holds no
// cover; pipeline_job_front(user) moves it in front when a draw needs it (then it holds, as any draw's ask)
void pipeline_job_ahead(void (*run)(void* user), void* user) noexcept;
void pipeline_job_front(void* user) noexcept;
// (nogx6p) whether a draw waits for its pipeline until made (lockstep / draws-blocking runs: pictures compared) or not past
// pipeline_need's bound (play): AURORA_TEST_LOCKSTEP=1, AURORA_DRAWS_BLOCKING=1 or the host's draws-blocking command
bool draws_wait_for_pipelines() noexcept;
const char* glsl_prelude() noexcept;          // the GLSL of group 0 and its helpers (INTERFACE.md section 5)


// A READER THAT TOOK THE RECORD'S DEFAULTS (no record / no row; any thread): counted by its site (file:line, from the compiler:
// no list). Folded into rec::fallback (rec.hpp): each site's first one prints a FAILURE line at once, and the program's exit
// prints the sum; never a silent fallback
void gone_default(std::source_location at = std::source_location::current()) noexcept;

// ---- (render1-vk85) THE WORKER's ROOM: the game's baked models' rows expanded on the render worker (models.hpp, stage 1 rule 6) ----
// (render worker) the room's first slot, data vec4 and camera record this frame: past the
// stream thread's own room at its last upload, and the top kWorkerRecords camera records (the stream thread's batches take the rest)
constexpr uint32_t kWorkerRecords = 256;
struct WorkerBase {
  uint32_t slot = 0, data = 0, record = 0;
};
WorkerBase worker_base() noexcept;
// (render worker) the room's contents for this true frame, staged as the core's own uploads (written at the frame's head): `n` slots
// from base.slot (each one's before its own), `vec4s` of data from base.data, `records` camera records (kRecordBytesVk each: the
// projection as the shaders read it, the one before, the render viewport w h 1/w 1/h) from base.record; `maxClass` the highest motion
// class a slot has (the corrections a picture between writes reach it)
// (render1-vk87) `before`: each slot's model-view of the true frame before (12 floats a slot; its own where the row is new)
void worker_put(const Slot* slots, const float* before, uint32_t n, const float* data, uint32_t vec4s, const float* cameras,
                uint32_t records, uint32_t maxClass) noexcept;

// ---- the core's pictures between (redraw.cpp) ----
// (render worker, redraw draw_picture) a picture between's corrections table: `cur` and `before` each motion::Count
// row-major mat4 (clip = proj * m * view); index, fraction of the picture. Written before the picture's submit.
bool core_wants_pictures() noexcept;
// (render1-vk118, the render worker) a true frame's corrections back to the identity and its header a true frame's, before its walk
void core_true_frame() noexcept;
void core_picture(const float (*cur)[16], const float (*before)[16], uint32_t index, float fraction) noexcept;

}  // namespace aurora::fzr
