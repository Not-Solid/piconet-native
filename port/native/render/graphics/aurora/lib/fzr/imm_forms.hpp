#pragma once
// fzr::imm_forms: THE IMMEDIATE FORMS' PIPELINES (render1-vk31: the table the immediate route kept, moved out whole when the route
// was deleted). A form is a draw's state (rec::state_of's key) drawn by the generated text with the immediate head
// (head_text: the frame's own vertex bytes, the values block in place, the GX texture group); one pipeline a form and target
// layout, made by forms::make on the core's makers. The sets told ahead (the shipped seed: decision 19; the sink's sets) are made
// for the scene's layout before the cover lifts; a layout asked ahead gets them too. CORE: GameCube-generic. Stream thread unless said.
#include <cstddef>
#include <cstdint>
#include <string>

namespace aurora::gx {
struct PipelineConfig;
}
namespace aurora::gfx {
struct RenderTargetLayout;
}
namespace aurora::fzr::imm_forms {
// THE FORMS' HEAD (gx.hpp GenForm::head, GLSL) for the record's head size (render1-vk104: on the core's layout, imm_forms.cpp)
std::string head_text(uint32_t headVec4);
// (render1-vk104, STAGE 2 rule 6; the render worker, any thread) THE PIPELINE of an immediate row's state `key` (rec::state_of's) on
// `target`: its told form; 1 made (`vk` its Vulkan id), 0 being made (a form not in the seed is started now, in play, counted and
// said), < 0 none
int find(const gx::PipelineConfig& key, const gfx::RenderTargetLayout& target, const void*& vk) noexcept;
// THE HDR HUD's TWINS (what-made-it-run.md 10.L; render1-vk110, 10.M fifth session: THE TWIN IS A VALUE): when the picture can hold
// more than SDR white (twins_on: the target's colour is float), a HUD draw that blends with what is under it and is no WINDOW is
// preceded by its TWIN (rule 6's worker, models_draw.cpp): the same geometry through THE SAME FORM AND PIPELINE, its twin word k (the
// head's gen_twin(): word 36 of the draw's camera record, models_draw twin_record; 0 in every other record) asking the form's tail
// (gx GenForm::TwinWord: white where the draw's coverage by kind k is past 0.02, discarded elsewhere), its state the draw's with
// the twin's blend, MIN on the colour alone, every other target and the depth masked (vk/pipelines.hpp twin_of, dynamic state).
// twin_cover: the twin's kind for a draw's blend (what of the picture under it the draw takes the place of); 0: no twin (a replace, a
// draw that leaves the picture as it is, or writes no colour)
enum TwinKind : uint32_t { TwinAlpha = 1, TwinInvAlpha = 2, TwinLight = 3, TwinLightAlpha = 4, TwinWhole = 5 };
bool twins_on(const gfx::RenderTargetLayout& target) noexcept;
uint32_t twin_cover(const gx::PipelineConfig& key) noexcept;
// (any thread) the GX states of a set told ahead (the pipeline cache's named sets): their forms made for the scene's layout and
// the copies' layout beside it (batch.hpp copies_layout)
void told_ahead(const gx::PipelineConfig* configs, size_t count) noexcept;
// (any thread) the same for configs that stay put for the run (the shipped seed, imm_seed::all): kept by pointer
void told_ahead_kept(const gx::PipelineConfig* configs, size_t count) noexcept;
// the states told ahead taken NOW for the scene's layout (the walk: queued before the cover is told)
void told_take_now() noexcept;
// at each stream frame's end: the told makes queued ~1 ms of the stream thread a frame, and a layout asked ahead taken
void ahead_pump_frame_end() noexcept;
// (any thread) A LAYOUT AHEAD: the sets told ahead asked for another target layout before anything is drawn into it (batch.cpp
// layout_ahead: the new scene layout and its copies' layout); pending: an ask not taken yet, or its told makes not all queued
void layout_ahead(const gfx::RenderTargetLayout& next) noexcept;
bool layout_ahead_pending() noexcept;
// (gpu-1 piece 5) ONE IMMEDIATE FORM TOLD, NOT MADE: the seed's path for one key on `target` (the told make's make_gx) up to the
// Vulkan backend's tell (its text and state, vk::tell_pipeline, and its motion twin's), without the making; 1 told (`vk` its id),
// < 0 no form. The start makes after it; the build's SPIR-V pack (render/tools/fzr_spirv_pack) tells the seed through it alone
int tell_form(const gx::PipelineConfig& key, const gfx::RenderTargetLayout& target, uint64_t id, const void*& vk,
              uint32_t* shape = nullptr) noexcept;
// (gpu-2, stream thread) told sets not all queued to the makers yet (the disc walk's hand-over waits for its seed part)
bool told_waiting() noexcept;
// (gpu-2, any thread; imm_seed::add) the seed is complete: the forms asked before it judged (NOT IN THE SEED where it lacks them)
void seed_complete() noexcept;
// (any thread) the forms the complete seed lacks, made in play so far (the lift line says it)
uint64_t not_in_seed() noexcept;
// AURORA_PART_STATS: `[fzr] imm forms:`
void line(double frames);
}  // namespace aurora::fzr::imm_forms
