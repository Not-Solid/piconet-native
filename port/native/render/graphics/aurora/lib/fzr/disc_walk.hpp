#pragma once
// fzr::disc_walk: THE PREPARATION WALK FROM THE DISC's GMA FILES (render1 step 3, plan 3; main's decision 21, 2026-11-24 09:00:
// "the walk enumerates GMA parts x the small fixed runtime set"). At the library's load, under the up-front preparation
// (always), a thread of its own reads every model file of the disc (AURORA_FZR_DISC: the ISO the host plays, set
// by the host before the library's load; .gma / .gma.lz and the .arc / .arc.lz archives' .gma files), runs the game's own
// material set-up of every mesh (gma::program_from_gma: default values, and the runtime variants by rule, disc_walk.cpp walk_gma: the
// venue hooks' stages on the course meshes they apply to, the scene's alpha on the 0x100 meshes) and makes, for each drawn
// list, the packet route's pipeline key (packet_gma.cpp mesh_now's fields) for the fixed runtime set the game draws with
// (measured, render1-a3k ebb5630: z compare LEQUAL on, z update on / off, colour and alpha update on, RGBA6, fog range off;
// the destination alpha off / written; the fog type and the destination alpha's value are DATA in the forms' key: gen.cpp
// g_fogData / g_dstData). feed() (the stream thread, before the engine's hand-over) learns each key's form UNDER THE ENTRIES' HEAD (gen::Head::Own:
// models_entry.cpp learns every baked list's form under it, so the walk's forms are the ones the rows draw with; render1-vk89) (gen::prepare, the walk's own entry: never on the kept forms list; its
// pipeline made on the core's makers for the scene's layout; the other Options layouts follow by batch.cpp layout_ahead), then
// tells the cover (prepare_told(4)). walked(): whether a route key's form came from the walk (the route's line counts it).
#include <cstdint>

namespace aurora::gx {
struct PipelineConfig;
struct ShaderConfig;
}
namespace aurora::fzr::material {
struct Records;
}
namespace aurora::fzr::gma {
struct Values;
}
namespace aurora::fzr::disc_walk {
bool on() noexcept;                                      // the walk runs in this process (a disc named)
void feed() noexcept;                                    // (stream thread) the walk's keys learnt once it is read; cheap until then
// (render1-a3s2: told after the lift) diff_of to the nearest walk key (0: walked; ~0u: keys not ready); `file` (render1-vk50): that
// key's first file on the disc, with its variant's tag
uint32_t nearest_diff(const gx::PipelineConfig& key, const char** file = nullptr) noexcept;
bool walked(const gx::PipelineConfig& key) noexcept;     // (stream thread) the key's form is one the walk learnt
bool ready() noexcept;  // (render1-a3s12) the walk's keys are read: walked()'s answer for a key no longer changes (a caller may keep it)
bool probes() noexcept;  // (render1-a3s12) AURORA_FZR_PACKET_CHECK=1 (the packet check's run): the route's per-list / per-mesh probe sets (a3k, a3l, the key compare); off: none
void line() noexcept;
}  // namespace aurora::fzr::disc_walk
