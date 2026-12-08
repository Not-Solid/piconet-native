#pragma once
// fzr geom (batch 4b; ~/projects/fzr4-geom/README.md, native-render fzr2/INTERFACE.md "geom"): the game's model geometry known
// from the moment the game loads it. The host tells each model file (GMA) the drawing library sets up and frees (native
// gfx_fzr_geom.c: rule rows at the game's own set-up fn_80078DA8 and free fn_800711A8, read only); every mesh of it is
// converted ONCE into two shared pools and has a stable id until its file is freed. Whatever the game loaded: nothing is keyed
// by a file name or a list of ours. Nothing draws with it yet (batch 4c: the model engine asks find() at its MESH op).
//
// Switch: AURORA_FZR_GEOM=1 (off unless set; =check also compares each mesh's first draw with its load-time conversion: the
// `[fzr] geom check` line). AURORA_FZR_GEOM_LOG=1: a line a file loaded or freed. AURORA_FZR_GEOM_GPU=1 (a test): the pools'
// GPU buffers made and kept up at each frame's end. Stats: the `[fzr] geom:` line with AURORA_PART_STATS.
//
// THE VERTEX FORMAT (decided against material.cpp's vertex fetch as it is today, `at = p.vtxAt + vid * stride`, `ldw`): a list's
// vertices are the GX vertex bytes of its display list, exactly as the list holds them and as the GX path uploads them (every
// attribute direct, big-endian, in GX attribute order), strip after strip, each list starting at a multiple of 4 bytes. So a
// mesh drawn from here needs no other shader than today's: `vtxAt` of the record is List::vtxAt, the stride Mesh::stride, the
// attribute places the engine's own VertexLayout (the same descriptor). The indices are uint32, a triangle list, 0-based in
// their list (vertex v is at vtxAt + v * stride): the GX path's own triangles (prepare_idx_buffer: strip after strip, the same
// order and winding), so one DrawIndexed(indexCount, instances, firstIndex, 0, firstInstance) a list.
// A later ray tracing part takes the same pools: positions (and normals) are read through `stride`, `posAt`, `nrmAt`, `wide`.
//
// Threads: everything on the stream thread (the hooks'), find() and the pools too.
#include <cstdint>
#include <string>
#include <vector>

#include <aurora/gpu.hpp>
#include "sticky_bones.hpp"

namespace aurora::fzr::geom {
struct List {
  uint32_t vtxAt = 0;       // its first vertex's byte offset in the vertex pool (a multiple of 4)
  uint32_t vtxCount = 0;
  uint32_t firstIndex = 0;  // in the index pool
  uint32_t indexCount = 0;  // (as the GX path's numIndices for the list: a strip shorter than 3 leaves its 1-2 indices in)
  uint32_t strips = 0;  // (its GX draws)
  uint8_t prim = 0, fmt = 0;  // GXPrimitive and GXVtxFmt of its first draw command
  uint8_t which = 0;          // 0 the first list (fn_80078D60: the front side), 1 the second (the back), 2 and 3 the stitched pair
  uint8_t mixed = 0;          // 1: its draw commands are not all of one primitive kind and format (the GX path never retains such)
  uint16_t slots = 0;         // (worm-1) a stitched mesh's: the position matrix slots its vertices name (bit s: PNMTXIDX / 3 == s)
};
struct Mesh {
  uint32_t id = 0;       // stable from the file's load to its free (by_id); given again afterwards with another `gen`
  uint32_t gen = 0;
  uint32_t file = 0;     // its file's number (counts up from 1; never reused)
  uint16_t model = 0;    // the model's index in the file's entries
  uint16_t index = 0;    // the mesh's index in the model (opaque meshes first, then the translucent ones)
  uint32_t modelAt = 0, meshAt = 0, layersAt = 0;  // guest addresses, as fn_800789D8 and the MESH op carry them
  uint64_t key = 0;      // the mesh header's host address (what find() looks up: one for every race's memory); in the memory
                         // every race shares (the host's presentation memory) its guest address | 1 << 63: one for every race
  uint32_t modelAttrs = 0, vtxAttrs = 0, renderFlags = 0;  // model +4, mesh +0x1C, mesh +0
  uint8_t stride = 0;    // bytes a vertex
  uint8_t lists = 0;     // 1..4
  uint8_t wide = 0;      // 1: 16-bit positions, normals and coordinates (model attribute 1); 0: floats
  uint8_t translucent = 0;  // in the model's translucent list
  uint8_t posAt = 0, nrmAt = 0xFF, clrAt = 0xFF, texAt = 0xFF;  // byte offsets in a vertex (0xFF: none); texAt: the first UV set
  float centre[3] = {0, 0, 0};  // the model's bounding sphere (model +8, +0x14)
  float radius = 0;
  // (render1-vk87) a stitched model's matrix slots 1..8 (0xFF: not loaded): [0] the model's (+0x28, fn_80078C28's upload), [1] the
  // bone in each slot while the mesh's two lists draw, [2] while the stitched pair's draw. (worm-1) [1] and [2] are what the slots
  // HOLD there, not the tables' bytes: GX keeps a matrix slot until it is loaded again and a table's 0xFF loads nothing, so a slot
  // the mesh's table leaves out holds what the mesh before it loaded (sticky_bones, in the game's draw order)
  uint8_t bones[3][8] = {};
  List list[4];
};

// (render1-vk133, no-late-reads.md) A MODEL FILE's COPY: the bytes the game thread took at the file's set-up (gfx_fzr_given.c), carried by
// its LOAD: what the decode reads (this file, kit.cpp), never the file's memory. Its ranges (guest address, size) and its textures (an
// object, its four words, its texels' given id and range, the texels' place in the copy). at(): [guest, guest + n) inside one range,
// else null (counted: a read the walk loses)
struct Copy {
  struct Tex {
    uint32_t obj, w[4], id, phys, bytes, at, gen;  // (render1-vk138: gen, the generation of its texels: gfx_fzr_given.c)
  };
  static_assert(sizeof(Tex) == 40);
  const uint8_t* p = nullptr;
  uint32_t ranges = 0, textures = 0, size = 0;
  bool open(const uint8_t* data, uint32_t n) noexcept;
  const uint8_t* at(uint32_t guest, uint32_t n) const noexcept;
  const Tex* tex(uint32_t obj) const noexcept;
  const Tex* tex_at(uint32_t i) const noexcept;
  const uint8_t* texels(const Tex& t) const noexcept;
};
// an object's key (as a mesh's: its host address, or in the block every race shares its guest address | 1 << 63)
uint64_t key_of_obj(uint64_t bias, uint32_t guest) noexcept;

// The mesh the MESH op names (guest addresses, read in the layer being decoded as material::read does); nullptr: not registered
const Mesh* find(uint32_t model, uint32_t mesh) noexcept;
const Mesh* find_host(const void* meshHeader) noexcept;  // (not for a mesh in the shared memory: its key is not a host address)
const Mesh* by_id(uint32_t id) noexcept;  // nullptr: free
uint32_t id_limit() noexcept;             // ids are below it (the table grows)

// The pools (host memory; they grow, so the pointers hold only until the next file is loaded: `version` moves at every load and free)
struct Pools {
  const uint8_t* vertices = nullptr;
  uint64_t vertexBytes = 0;
  const uint32_t* indices = nullptr;
  uint64_t indexCount = 0;
  uint64_t version = 0;
};
Pools pools() noexcept;

// ---- THE BAKED VERTICES (render1-vk61; what-made-it-run.md 3.1, 5.2) ----
// A list's GX vertex bytes are converted ONCE (models.cpp route_span: at the list's first draw, kept by content, for every model
// whatever loaded it: the course, a machine, a custom track, a mod) into a native stream the baked text pulls from storage
// (gen_source.cpp vertex_helpers_in; gx GenForm::VertexIn): a vertex is, in GX attribute order, each attribute the draw's vertex
// format has (its form: the draw's ShaderConfig attrs, the very words its record's Program carries as V words) at a 4-byte
// aligned place, its components as the list holds them, little-endian:
// - position, normal (NBT: binormal and tangent after it), coordinates: f32 as they are; u16 / s16 as 16-bit integers (2 or 4,
//   the 4th 0), u8 / s8 as 4 bytes; the text's pull turns each integer into its value as a float (exact, as the SCALED fetch
//   did before gpu-1 piece 2). The fraction bits' scale, the count's zeroes and the defaults stay the text's: the V word's, the
//   same arithmetic the storage decode did
// - a colour: its 2-4 bytes as the list holds them, in a u32 (fam_clr decodes them by the V word, as before)
// - the matrix indices: 12 bytes, byte 0 PNMTXIDX, byte n + 1 TEXnMTXIDX (stitched meshes: the vertices stay, the bones move)
// THE LAYOUT (gpu-1 piece 2: PULLED, no vertex input): the stride and the 15 locations' format and place; a location the mesh
// lacks reads its vertex's first word (the text keeps that attribute's default by its V word). Interned once (ids 1..; 0 none),
// read by id on any thread. Its DESCRIPTOR (`descriptor`: word 0 the stride, then location L's (format << 8 | place) in the
// 16-bit half (L + 1) & 1 of word (L + 1) / 2) is put once in the vertex buffer (kit.cpp layout_place); a baked list's record
// head word 0 names its byte place, and the baked text reads its inputs from `vbuf` by it (gen_source.cpp vertex_helpers_in).
enum class VFmt : uint8_t { None, F32x1, F32x2, F32x3, U8x4, S8x4, U16x2, S16x2, U16x4, S16x4, U32x1, U32x3 };
constexpr uint32_t kVertexInputs = 15;  // (0 position, 1-3 normal / binormal / tangent, 4-5 colours, 6-13 coordinates, 14 indices)
struct VertexLayout {
  uint16_t stride = 0;
  struct At {
    VFmt f = VFmt::None;
    uint8_t off = 0;
  } at[kVertexInputs];
};
// an attribute's form as the draw's vertex format has it (gx::AttrConfig's words; index GXAttr 0..20)
struct AttrForm {
  uint8_t attrType = 0, offset = 0, compType = 0, cnt = 0;
};
// the layout of `attrs` (21: PNMTXIDX .. TEX7) for vertices of `stride` bytes: its id, 0 not bakeable (an indexed attribute, a
// component type or count no GX list holds, a place past the vertex)
uint16_t bake_layout(const AttrForm* attrs, uint32_t stride) noexcept;
// `n` vertices of `stride` bytes at `src` baked by layout `id` (bake_layout's for the same attrs and stride), appended to `out`
void bake(const uint8_t* src, uint32_t n, uint32_t stride, const AttrForm* attrs, uint16_t id, std::vector<uint8_t>& out) noexcept;
const VertexLayout* layout(uint16_t id) noexcept;  // (null: 0 or unknown)
constexpr uint32_t kDescriptorWords = 8;
void descriptor(uint16_t id, uint32_t out[kDescriptorWords]) noexcept;  // (zeros for an unknown id)

// (worm-1) THE STICKY SLOTS: sticky_bones.hpp (the walk's rule for Mesh::bones)

struct Stats {
  uint64_t files = 0, models = 0, meshes = 0, lists = 0;  // loaded now
  uint64_t vertexBytes = 0, indices = 0;                   // in use now
  uint64_t loads = 0, frees = 0, replaced = 0;             // since the start
  uint64_t freesUnknown = 0;                               // frees of a file not loaded now (told before it, or never told)
  uint64_t notConverted = 0;                               // models with skinned / effect vertices (indexed arrays) loaded now
  uint64_t badLists = 0;                                   // lists that did not parse (since the start)
  double loadMs = 0, maxLoadMs = 0;                        // the stream thread's time in loads: the sum, and the longest one
  double parseMs = 0, kitMs = 0;                           // (render1-vk167) of loadMs: the lists parsed, the kits made (kit::file_loaded)
  uint64_t noCopy = 0, outside = 0;                        // (render1-vk133) loads told with no copy (not decoded); reads outside a copy
  // (worm-1) stitched lists loaded now whose vertices name a matrix slot that holds no bone of their model (no table loaded it, or a
  // bone past the model's count): drawn with matrix 0 there, not as the game draws them (THE HELD CHECK fails on a load of one)
  uint64_t stitchedLists = 0, stitchedNoBone = 0;
};
Stats stats() noexcept;
bool on() noexcept;
void stop_line();  // (render1-vk133: the window's line once at the stop, gfx/frame.cpp)
}  // namespace aurora::fzr::geom
