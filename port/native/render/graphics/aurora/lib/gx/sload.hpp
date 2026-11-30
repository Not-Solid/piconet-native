#pragma once
// THE SCENE LOAD (GX_AURORA_SCENE_LOAD, GXAurora.h; aurora_present.h AURORA_FEATURE_SCENE_LOAD), its CPU side on the Vulkan frame
// walk (render1-vk22; the look is sload_vk.hpp's). Presentation only: nothing the game reads, no shader key, pipeline key or target
// changed; a frame without the command costs nothing.
//
// A new scene "loads like VR" around one machine, the anchor: the world is the void, then a violet glow, then a see-through blue with
// lighter edges, then the real picture, each pixel on its own clock by its distance from the anchor. The host sends its numbers right
// before GX_AURORA_POST; here they become ONE ENCODER TASK of the frame at the world's place (before the motion blur's), which the
// backend draws there (vk frame.hpp set_task_run: sload_vk load) and again in every picture between, with that picture's anchor moved
// by the redraw's own correction and its clock on by the picture's share of a field.
//
// What the frame's stream does around it (render1-vk111: fzr's order rule and its own deferred list, which held the anchor's effects,
// the glows and the HUD's draws before the world's place, are gone: since stage 2 no draw was held by them):
//   - THE HUD's SHARE (the host's `hud` below 1): at the post the picture is kept (a Keep task) and at THE HUD's END (GX_AURORA_HUD_END,
//     render1-vk144: the game's HUD and the host's course map drawn, the host's interface not yet) laid back over what was drawn
//     between by 1 - the share (a Lay task): the HUD fades in as one, and the host's interface after it is never held (main's call,
//     2026-11-29: the hold is the game's HUD's only). A keep with no HUD's end by its frame's end is counted ("keeps not laid": the
//     host's FAILURE, never laid at the display copy any more).
//   - THE ONE REAL THING (render1-vk121): the anchor machine's own draws, known by their marks (BODY, BURNER, EFFECT with 1 + the
//     anchor), are drawn right AFTER the look, real: the stream puts fzr models' late marker after the task (models.hpp
//     Marker::late) and the worker draws there the anchor's rows it kept aside. So the look reads the world's depth without the
//     machine (the road under it, its shadow, build as the rest) in every setting; no box, no geometry test, no motion target.
//   - THE CHANGE OWNS ITS COMMAND (v6, render1-vk165): every command carries the host's world change's number for its whole life and
//     the end of the one before. THE COVER: a frame of a change's that reaches its display copy in the shown stream with no command of
//     its own (a race's frame drawn behind the demo whose tail the cut reads into the shown stream: the new race's first picture) is
//     drawn under the change's newest command there, right before the copy; never whole. THE LOAD's COVER CHECK judges every picture
//     presented in a change (true and between) at its display copy: one with no look drawn, or one past the change's `allow`, is a
//     FAILURE line; the run's end line (say_end) and one at each change's end.
//   - THE MEASURE (v4's extent): while the host waits for it, the farthest drawn thing inside the horizon is measured in the true
//     frames (one compute pass) and read back once its frame is done on the GPU (vk::retire), never waited for.
#include "gx.hpp"
#include "../gfx/types.hpp"

namespace aurora::gx::redraw {
struct Picture;
}

namespace aurora::gx::sload {
// ---- the stream's thread ----
void command(const u8* bytes, u32 size, bool drawingOff) noexcept;  // GX_AURORA_SCENE_LOAD's bytes
void posted() noexcept;  // at GX_AURORA_POST, after it: the HUD's share kept
void hud_end() noexcept;  // at GX_AURORA_HUD_END: the HUD's share laid back
void display_copy() noexcept;  // the shown stream's display copy (drawing on): THE COVER (render1-vk165), a change's frame with no command
void world_moved() noexcept;  // GX_AURORA_RAM_BASE (a cut): THE COVER's frames after it are of the world the change goes to
void frame_end(u64 frameId) noexcept;  // the frame ends (its id: THE LOAD's COVER CHECK's mark)
// ---- the render worker ----
void note_between(const redraw::Picture* picture, u32 machines) noexcept;  // the picture between being drawn (nullptr: none)
// ---- the backend's start (aurora.cpp): the task's run and the preparation (the pass's pipelines made AHEAD, at the first frame
// drawn, under the boot's cover, and again only when the EFB's samples or format change) ----
void attach() noexcept;
// ---- any thread (aurora_present_scene_load_extent): the newest measure (the farthest drawn thing's distance from the anchor) and
// the clock of the frame it was made in; false: none yet
bool extent(float& extent, float& clock) noexcept;
// ---- the run's end (aurora_present_stop): THE LOAD's COVER CHECK's line (render1-vk165) ----
void say_end() noexcept;
u64 changes_begun() noexcept;  // (any thread, a test's trigger: the world changes begun in the stream so far)
} // namespace aurora::gx::sload
