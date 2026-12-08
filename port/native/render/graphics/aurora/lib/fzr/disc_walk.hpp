#pragma once
// fzr::disc_walk: THE PREPARATION WALK FROM THE DISC's GMA FILES (render1 step 3, plan 3; main's decision 21, 2026-11-24 09:00:
// "the walk enumerates GMA parts x the small fixed runtime set"). At the library's load, under the up-front preparation
// (always), a thread of its own reads every model file of the disc (gpu-1 piece 6: through the host's disc layer, set_reader below,
// so the mods' files laid over the disc's are walked as the disc's; .gma / .gma.lz and the .arc / .arc.lz archives' .gma files;
// gpu-1 C: or takes the last walk's kept result when every file it would read is the same: disc_walk.cpp kept_key), runs the game's own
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
#include <string>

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
// (gpu-1 piece 6) THE DISC: the host's disc layer (aurora_present.h AuroraDiscReader: the mods' files laid over the disc's), told
// once before the start; the walk reads only through it. `build`: the host's build and this library's own file (the kept result's key)
#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
#define FZR_DISC_CALL __vectorcall  // (aurora_present.h AURORA_DISC_CALL: the host's callbacks' convention)
#else
#define FZR_DISC_CALL
#endif
struct Reader {
  void* user = nullptr;
  uint32_t count = 0;
  std::string build;
  int (FZR_DISC_CALL* entry)(void* user, uint32_t n, char* path, uint32_t size, uint32_t* length, int* dir) = nullptr;
  int64_t (FZR_DISC_CALL* read)(void* user, uint32_t n, uint64_t offset, void* buf, uint32_t len) = nullptr;
  int (FZR_DISC_CALL* source)(void* user, uint32_t n, char* id, uint32_t size) = nullptr;
};
void set_reader(const Reader& reader) noexcept;
bool on() noexcept;                                      // the walk runs in this process (a disc told)
void feed() noexcept;                                    // (stream thread) the walk's keys learnt once it is read; cheap until then
// (render1-a3s2: told after the lift) diff_of to the nearest walk key (0: walked; ~0u: keys not ready); `file` (render1-vk50): that
// key's first file on the disc, with its variant's tag
uint32_t nearest_diff(const gx::PipelineConfig& key, const char** file = nullptr) noexcept;
bool walked(const gx::PipelineConfig& key) noexcept;     // (stream thread) the key's form is one the walk learnt
bool ready() noexcept;  // (render1-a3s12) the walk's keys are read: walked()'s answer for a key no longer changes (a caller may keep it)
bool probes() noexcept;  // (render1-a3s12) AURORA_FZR_PACKET_CHECK=1 (the packet check's run): the route's per-list / per-mesh probe sets (a3k, a3l, the key compare); off: none
void line() noexcept;
}  // namespace aurora::fzr::disc_walk
