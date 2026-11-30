#pragma once
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <source_location>
#include <vector>
#include <memory>
#include <array>
// fzr: Piconet's own renderer, beside Aurora's GX translation, taking the game's drawing over part by part
// (native-render STUDY.md section 4). Aurora's presentation stays as it is (window, HDR, pictures between, CRT, motion blur,
// views, screenshots, texture packs, PPL, the shader cache); a part moved here draws into the same passes, at the place in
// the stream where the game's own drawing of it was, so everything around it is unchanged.
//
// A part (Part below) owns one file pair here (lib/fzr/part_NAME.cpp) and one on the host (port/native/gfx/fzr_NAME.c): the
// host reads the game's decisions at the game's own draw sites (rule rows, never hand-written game code) and puts them in the
// stream as packets of its own (GX_AURORA_FZR: part, op, bytes; the ops and their layouts are the part's own business, written
// down in its two files); the part turns them into GPU draws. Nothing else is shared between parts but what this header gives:
//
// - Parts: every part is on (render1-vk76: the AURORA_FZR mask is gone with the GX path it fell back to; the host asks the
//   same mask, aurora_present_fzr_parts, and sends a part's packets only while its bit is on).
// - Packets (packet() below; GXAurora.h GX_AURORA_FZR): decoded on the stream thread (the FIFO processor), in stream order,
//   inside the layer the host put them in (g_layer: the shown race 0, the live fade's 1 and 2, views 3..10), so a packet sits
//   between the GX commands exactly where the host wrote it. A part's hooks are called on that thread only; nothing here
//   needs a lock. Packets ride in the stream's bytes, so kept layer frames, rollback redraws (a re-simulated frame is just
//   another frame of packets) and views get them with no lifetime of their own.
// - The GX draws a part has taken over: suppress(kind) leaves out the draws under that draw mark kind (AURORA_TAG_*, the
//   game's draw marks) in this layer until the stream frame ends; their GX state is still decoded (the game's state cache and
//   ours stay true). A part calls it when its packet says it drew the thing itself.
// - Retained GPU memory (Mesh): vertices and indices kept in the shared vertex and index buffers' retained regions (beside the
//   frames' own parts, gfx retained_bytes), first fit, given back after mesh_retire once the frame after the one recorded then
//   has ended on the render worker (gfx frame_done_id: frames not yet submitted and the held frame the pictures between replay
//   with its bundles still read them; render1-a3r9, was STALE stream frames). A part keys its meshes by what the game
//   keys them by (a model's address in its race's memory, a list's number) and retires them when the race's memory goes
//   (GX_AURORA_RAM_BASE) or the host says so. At most BUDGET bytes are made a stream frame (budget()).
// - Drawing:
//   (a) under the game's own material: draw_gx_mesh() draws a retained mesh with the GX state now (pipeline, textures,
//       uniforms: Aurora's shader generator, the GX path's own pipelines, so the picture is the GX path's). Its pictures
//       between and motion-blur notes are taken as for a GX draw of the same state.
//   (b) with pipelines of its own: aurora::gfx::register_draw_type and push_custom_draw (include/aurora/gfx.hpp): a command
//       recorded into the pass at the stream's place, called on the render worker with the frame's buffers.
// - Rules every part keeps (owner's, and drawbatch's notes 2026-11-19):
//   * The same picture as the GX path; the oracle is the GX path itself (a part's check compares its output with the GX
//     draws it replaces, per mesh, and leaves a mesh it cannot match to the GX path).
//   * One camera: the game's own (its culling and LOD are read, never redone).
//   * Commands that live many frames: a part's recorded commands must not hold per-frame data. Per-frame values (matrices,
//     colours, the camera) go into per-draw slots of a buffer the commands index (an instance index or a slot number), so a
//     bundle recorded once replays for as long as the set of draws stays the same (drawbatch's native D3D12 bundles pay only
//     for bundles that live across true frames).
//   * Samplers in a bind group of their own, made once per distinct sampler set (one sampler set per texture group thrashes
//     Dawn's sampler heap: decomp-notes/from-drawbatch.md).
//   * Deviations from the game's look are switches; none is on by default without the owner's word.
//   * Portable: everything against Dawn/WebGPU (Linux, Steam Deck, ARM, Android later). Anything around Dawn (native D3D12
//     bundles, D3D12-only features) is an optional fast path with a portable fallback; nothing mobile Vulkan GPUs lack is
//     required. Stable object ids and per-object slots double as the source for ray tracing (a static course BLAS built at
//     load, one instance transform a slot).
#include <cstdint>

namespace aurora::gx {
struct PipelineConfig;
struct ShaderInfo;
}  // namespace aurora::gx
namespace aurora::gfx {
struct TextureBind;
}  // namespace aurora::gfx
namespace aurora::screen {
struct Viewport;  // (gfx::Viewport)
}  // namespace aurora::screen

namespace aurora::fzr {
namespace rec {
struct Host;
struct Target;
}  // namespace rec

enum class Part : uint8_t {
  // (render1-vk92: 0 Course, 3 Machines and 7 Scene, the baked models' engines stage 1's cut deleted, removed; the models are part 10.
  // render1-vk111: 1 Effects, 2 Burners, 5 Menu and 6 Shadows, parts with no hooks and nothing the host reads of their bits, removed)
  Hud = 4,       // the race HUD and the game's 2D (no hooks here: the host reads its bit, gfx_fzr_hud.c, for the QUEUE2D / WINDOW marks)
  Copies = 8,    // picture copies: EFB copies (monitors, mirrors, blurs, silhouettes, faces) as fzr render targets
  Geom = 9,      // geometry at load: meshes converted at the game's model load and free (geom.cpp; AURORA_FZR_GEOM set and not 0 turns its bit on)
  Meshes = 10,   // (render1-vk82) THE GAME's MODELS (part_models.cpp): the model marks' claimer; stage 1's rows and kits draw here
  // (render1-vk79: 14 Core and 15 Probe, the tests only the gone part mask reached, removed; ids 11-15 unused)
};
constexpr uint32_t kParts = 16;
const char* name(Part part) noexcept;

// (nogxC2 B0/B6: every part; render1-vk82: and the models' part 10; render1-vk92: 0, 3, 7 gone; render1-vk111: 1, 2, 5, 6 gone)
constexpr uint32_t kDefaultParts = 1u << 4 | 1u << 8 | 1u << 9 | 1u << 10;
// the parts on: every one (kDefaultParts); the parts' set-ups made at the first ask
uint32_t parts() noexcept;
inline bool on(Part part) noexcept { return ((parts() >> static_cast<uint32_t>(part)) & 1u) != 0; }

// ---- packets ----

struct Hooks {
  // a packet of this part, at its place in the stream (the stream thread)
  void (*packet)(uint8_t op, const uint8_t* data, uint32_t size) noexcept = nullptr;
  // the stream frame ended (fifo end_frame, after the drain: the stream thread is between frames)
  void (*frameEnd)() noexcept = nullptr;
  // AURORA_PART_STATS=N: a line every N stream frames, `frames` the frames it covers
  void (*line)(double frames) = nullptr;
};
// A part's hooks, set from its file's `void part_NAME_init() noexcept` (called once by fzr.cpp's init_parts, where each part
// adds its line: aurora_gx is a static library and a file with only a static initializer would be left out): replaces what was set
void set_hooks(Part part, const Hooks& hooks) noexcept;

// (stream.cpp) GX_AURORA_FZR, the stream frame's end, the stats line
void packet(uint8_t part, uint8_t op, const uint8_t* data, uint32_t size) noexcept;
void frame_end() noexcept;
void lines(double frames);
uint64_t stream_frame() noexcept;  // stream frames ended so far
// THE DRAW'S HOST GROUPS (engine11, rec9b's step 7 API): the layer's members from THE LAYER THE STREAM DRAWS NOW (stream::layer_now /
// layer_flags, rec::host_from_words' arithmetic). (render1-vk102, stage 2: the newest draw state is gone with the IMM packet: the
// mark, the ident and the scope ride in each row; here they are 0.)
// The stream's thread. draw_host's reference is the thread's own, valid to the next call (members: rec.hpp's rec::Host)
const rec::Host& draw_host(std::source_location at = std::source_location::current()) noexcept;
uint32_t draw_layer(std::source_location at = std::source_location::current()) noexcept;  // (= stream::layer_now(), as draw_host().layer)

// ---- retained GPU memory ----
struct Mesh {
  uint32_t vtxAt = 0, vtxBytes = 0, idxAt = 0, idxBytes = 0;  // offsets into the shared vertex / index buffers
  explicit operator bool() const noexcept { return vtxBytes != 0; }
};
constexpr uint32_t STALE = 16;  // stream frames before a retired core slot / record is used again (batch.cpp; meshes: gfx's count)
// Whether `bytes` more may be made in this stream frame (BUDGET a frame: AURORA_RETAIN_BUDGET=BYTES, a test; 0 no limit)
bool budget(uint64_t bytes) noexcept;
// Vertices and indices into the retained regions (each padded to 4 bytes); false: no room, or no regions (the device has
// no lock, AURORA_RETAIN=0), and nothing was taken
// (render1-vk96) `vtxAlign`: the vertices placed at a multiple of it in the buffer (a baked list: its vertex size, so that one
// buffer bound at 0 draws every list by its vertex offset)
bool mesh_make(const void* verts, uint32_t vtxBytes, const void* idx, uint32_t idxBytes, Mesh& out, uint32_t vtxAlign = 4) noexcept;
// Given back once the frame after the one recorded now has ended on the render worker (gfx frame_done_id); `mesh` is cleared
void mesh_retire(Mesh& mesh) noexcept;
// (nogxE2, item B) THE MESHES' WRITES GATHERED: mesh_make's bytes kept on the stream thread, one queue write per run of
// neighbouring places, made by the render worker at the frame's start (gfx end_frame: mesh_take_writes on the stream thread,
// mesh_upload in the worker's end-frame task, before the frame's submit, as core_take / core_upload). Before, each list's
// conversion made two queue writes on the game's thread under Dawn's device lock, ~740 at a course's cut frame, each waiting
// behind the makers' pipelines. The bytes and their places are the same; only who writes them and when (before the first submit
// that can read them; a retired place is given again STALE frames later only). AURORA_FZR_MESH_GATHER=0: the writes as before
struct MeshWrites {
  struct Run {
    uint32_t at = 0, off = 0, bytes = 0;
  };
  std::vector<uint8_t> bytes[2];  // [0] vertices, [1] indices
  std::vector<Run> runs[2];
  bool empty() const noexcept { return runs[0].empty() && runs[1].empty(); }
};
std::shared_ptr<MeshWrites> mesh_take_writes() noexcept;
void mesh_upload(std::shared_ptr<MeshWrites>&& writes) noexcept;
struct MemoryStats {
  uint64_t vtxUsed, vtxSize, idxUsed, idxSize, stale, made, madeBytes, full;
};
MemoryStats memory_stats() noexcept;

// ---- drawing under the game's material (command_processor.cpp) ----
// A mesh's material memo (AURORA_MAT_MEMO, as each retained list has one): its last two settled pipelines by material key.
// A part keeps one per mesh it draws with draw_gx_mesh and passes it (GxMesh::memo); zero-initialised; opaque.
struct MatMemo {
  uint64_t key[2]{};
  const void* cfg[2]{};
  uint32_t gen[2]{};
};
struct GxMesh {
  Mesh mesh;
  uint8_t prim = 0, fmt = 0;  // GXPrimitive (TRIANGLES, TRIANGLESTRIP, TRIANGLEFAN, QUADS: the indices made from it), GXVtxFmt
  uint32_t vtxCount = 0, numIndices = 0;
  uint32_t gxDraws = 1;                  // the GX draws it stands for (counts only)
  const uint8_t* head = nullptr;         // its first GX draw's vertices in host memory and their count (the pictures
  uint32_t headBytes = 0, firstCount = 0;  // between's and the motion blur's note of the draw, as the GX path takes it)
  MatMemo* memo = nullptr;               // (the mesh's material memo, the part's; none: the pipeline is settled whole)
};
// The mesh drawn now under the GX state as it is (the vertex descriptor and format must be the ones its vertices were
// made under: the caller's check). False: the GX path must draw it (its note would read positions from host vertices).
// A draw left out (GX_CULL_ALL, suppressed, the partstats drop) is true with nothing drawn.
bool draw_gx_mesh(const GxMesh& draw) noexcept;

// AURORA_PART_STATS (a test; never in a paced or perf run): THE ONE READ of the stats switch (command_processor.cpp partstats::g_every);
// every reader of the stats switch asks this (engine9, CUTOUT row 6). Any thread, after the library's load
bool partstats_on() noexcept;
// THE TARGET IN FORCE NOW (render1-vk102, STAGE 2 rule 4: what-made-it-run.md 10.J): the newest TARGET record of the layer the stream
// draws now, as the runs that came before this place in the stream carried it (part_models.cpp; the game thread's gfx_fzr_geom.c).
// The stream thread. False: none yet
bool target_now(rec::Target& t) noexcept;
// the same with the projection in force (GX's packed six as values_of's VIEW group makes the 4 x 4; TargetNow: shadow.hpp); null:
// none yet
struct TargetNow;
const TargetNow* target_in_force() noexcept;
// ---- a part's own draws of materials the GX path made (stream thread) ----
// (render1-b5m: material_key, state_epoch and texture_of went with the sprite engine, their only reader)
// A part's recorded state commands decoded now as the stream's own (the GX path's decoders: shadow registers, dirty bits, the
// pipeline register hash, uniform parts and texture generations come out as they would): only NOP, BP, CP and XF register
// loads, and no BP that draws, copies, syncs or loads texture memory (0x45 draw done, 0x47/0x48 tokens, 0x52 copy, 0x64-0x67
// TLUT/TMEM/perf). The part patches its per-frame values into its own copy of the bytes before. False: refused whole (a
// command not allowed, or a truncated one), nothing decoded.
bool replay_state(const uint8_t* bytes, uint32_t size) noexcept;
}  // namespace aurora::fzr
