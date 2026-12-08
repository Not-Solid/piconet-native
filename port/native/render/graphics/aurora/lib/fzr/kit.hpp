#pragma once
// fzr::kit: STAGE 1 RULE 4, THE KIT (render1-vk85; agent_docs/render1/what-made-it-run.md 10.H rule 4): everything about a baked
// model that never changes, made ONCE when its file loads and handed to the render worker whole. Made on the stream thread (the
// thread that owns geometry and textures), in stream order, at geom's LOAD (geom.cpp load_file): per mesh its records copied out
// of game memory (material::Records, the layer indices), its lists' vertices baked into the retained vertex region with their
// triangle indices (both windings: a list the game culls FRONT is drawn turned, form_key::reversed), and every texture its
// material loads bound from the model's own texture object (its GXTexObj words) with its sampler's place in the fixed sampler page.
// The layout the bake takes is the one gma::program_from_gma gives with the default state (the vertex format is the records').
// Handed over as EVENTS IN THE FRAME (take(), gfx end_frame; the render worker applies "file made" before the frame's rows are
// expanded and "file freed" after the frame's walk): THE RENDER WORKER NEVER READS GAME MEMORY; it reads kits only. A kit is
// immutable once made; the worker hands a freed kit back (give_back) and the stream thread lets it go at its next take (its
// textures and retained regions are the stream thread's).
// (render1-vk86, render1-vk87) A told write over a kit's texels re-uploads them into the same place when they changed (Live below);
// (render1-vk90) the textures the set-up loads from the game's fixed objects (the specular ramp, the indirect maps) are bound as any.
#include "fzr.hpp"
#include "material.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "geom.hpp"
#include "rec.hpp"
#include "../gfx/texture.hpp"
#include "../gx/texture.hpp"

#include <atomic>

namespace aurora::fzr::kit {
struct List {
  Mesh m;                  // the baked vertices and the indices (normal order, then turned) in the retained regions
  uint32_t count = 0;      // indices of one winding (the turned ones follow at index `count`)
  uint16_t layout = 0;     // geom::layout id of the baked vertices
  uint32_t lay = 0;        // (gpu-1 piece 2) the layout's descriptor's byte place in the vertex buffer (its record's head word 0)
  uint8_t which = 0;       // geom List::which (0 the front list, 1 the back, 2 / 3 the stitched pair)
  uint16_t slots = 0;      // (worm-1) geom List::slots: a stitched list's matrix slots its vertices name
  // (render1-vk96) where a draw finds it with both buffers bound at 0: its first index (16-bit) and its first vertex
  uint32_t first = 0;
  int32_t vertexOffset = 0;
};
// A KIT's TEXTURE, live (render1-vk86): the texture its object names, bound at the load and bound again by the stream thread when what
// it stands on moved; the render worker reads only `view` (the texture's sample view: vk::tex::view_of makes its Vulkan view once the
// texture is ready) and `serial` (moved at each bind again).
// (render1-vk133, no-late-reads.md) IT STANDS ON WHAT THE GAME THREAD GAVE, never on game memory: its object's words (the file's copy;
// newer words a race's frame start found changed: gfx_fzr_given.c op 3, the start monitors pointed at the movie) and its texels by
// their given id (the copy's, or TEXELS given again after a write: written again into the kit's OWN place when the bytes differ, made at
// the first change: the content cache's texture may be another's), or the copy made at its texels' place (`at`: an address the copies
// are known by, never read). Every race's, the shown one, behind or in a preview alike
struct Live {
  gfx::TextureBind bind;     // (the stream thread's; holds the texture while the kit lives)
  rec::TexRecord rec{};
  uint64_t hash = 0;         // the given texels' bytes bound now (0: a copy's, or none)
  gfx::TextureHandle own;    // (the kit's own place, made at the texels' first change)
  uint32_t map = 0;
  const void* base = nullptr;  // (render1-vk96) its race's memory (physical 0's host address: the copies' place); null the shown race's
  std::atomic<const void*> view{nullptr};
  std::atomic<uint32_t> serial{0};
  bool loose = false;  // (render1-vk93: loose()'s: shared by every kit, never let go; the worker's table slot outlives any kit)
  // (render1-vk114) an immediate row's texture (imm_tex): ONE texture for good, never bound again in place (another texture under its
  // identity is another Live)
  bool imm = false;
  bool atCopy = false;       // (render1-vk133) bound to the copy standing at its place
  uint32_t obj = 0;          // (its object's guest address; 0: loose, immediate)
  uint64_t objBias = 0, objKey = 0;  // (its file's memory; the object's key: geom key_of_obj)
  uint32_t words[4] = {};    // (the words it stands on)
  uint32_t given = 0;        // (its texels' given id; 0: none)
  uint64_t givenVersion = 0, copySerial = 0;  // (an immediate row's: the store's version and the place's copy serial it was bound at)
  const void* at = nullptr;  // (its texels' place)
};
struct Tex {
  uint32_t obj = 0;        // the GXTexObj's guest address (what the set-up's LoadTexObj names)
  std::shared_ptr<Live> live;
  gpu::SamplerDescriptor sampler{};
  float sizeBias[4] = {};  // (gx::size_bias_of)
};
struct MeshKit {
  uint64_t key = 0;        // geom Mesh::key: the row's mesh key
  uint32_t id = 0, gen = 0, file = 0;
  material::Records rec{};
  std::array<uint16_t, 3> layerIndex{0xFFFF, 0xFFFF, 0xFFFF};
  uint32_t modelSpec = 0;  // the model's first mesh's +0xC (lbl_801A3220 +0x10 at fn_800756B0)
  float centre[3] = {}, radius = 0;
  uint8_t bones[3][8] = {};  // (a stitched model's matrix slots 1..8 from the palette: geom Mesh::bones)
  uint64_t vertexKey = 0;  // the vertex format the bake was made for (the default program's attrs and stride, hashed)
  uint8_t code = 0;        // the mesh header's +0x15 (the venue hooks' mesh code)
  uint8_t lists = 0;
  List list[4];
  std::vector<Tex> tex;    // the textures the default program loads
  uint32_t mapObj[8] = {}; // the texture object the default program loads into each GX map (0: none)
  uint32_t places = 0;     // the maps' samplers' places in the fixed sampler page (material::sampler_places: 4 bits a map)
  uint64_t samplerSet = 0; // that page's Vulkan content (material::vk_sampler_set)
  uint32_t page = 0;       // (render1-vk93) that page (the worker binds its newest content: material::vk_sampler_newest)
  bool baked = false;      // false: the lists are not baked (a format the bake does not take, no room): never drawn
};
struct FileKit {
  uint32_t file = 0;
  std::vector<MeshKit> meshes;
};
// (render1-vk90) A TEXTURE NO KIT HOLDS (a ported hook's: the hooks' block in the STATE names its GXTexObj and its words): bound like a
// kit's (bind_of's bind from the object's words, its own place at the texels' first change, written again at a told write) by
// loose(), on the stream thread when it meets the block; handed to the worker in the events, keyed by loose_key (the object's
// address and words). A hooked mesh's SAMPLER PAGE (its kit maps and the hook's in one page): made on the stream thread for the
// mesh and the hook's shape (hook_places), keyed by places_key
struct Places {
  uint64_t key = 0;
  uint32_t places = 0, page = 0;
  uint64_t samplerSet = 0;
};
// (render1-vk116) A DISPLAY LIST's KIT (the host's gfx_fzr_lists.c gfx_fzr_list_call: made at the list's first call, op 2 LIST_KIT of the
// Meshes part): its draws' vertex bytes as the list holds them (GX's, big-endian, by the layout in force at the call: an immediate
// row's), each draw's 4-aligned, in the retained vertex region; a LIST row (models_draw.cpp) draws each as an immediate row
struct ListKit {
  struct Draw {
    uint32_t cmd = 0, count = 0, at = 0;  // the primitive | vertex format, the vertex count, its first byte in the vertex buffer
  };
  uint32_t id = 0;
  Mesh m;
  std::vector<Draw> draws;
};
struct Events {
  std::vector<std::shared_ptr<const FileKit>> made;
  std::vector<std::shared_ptr<const FileKit>> freed;
  std::vector<std::pair<uint64_t, std::shared_ptr<const Tex>>> loose;
  std::vector<Places> places;
  // (render1-vk114) the immediate rows' textures their identity left this frame (imm_tex): their slots given back once the frames
  // that may name them are drawn, then handed back to the stream thread (give_back)
  std::vector<std::shared_ptr<const Tex>> gone;
  std::vector<std::shared_ptr<const ListKit>> listsMade;  // (render1-vk116)
  std::vector<uint32_t> listsFreed;                       // (render1-vk116: the worker lets them go after the frame's walk)
  bool empty() const noexcept {
    return made.empty() && freed.empty() && loose.empty() && places.empty() && gone.empty() && listsMade.empty() && listsFreed.empty();
  }
};
// (render1-vk116; stream thread, part_models.cpp's ops 2 / 3) a list's kit made from its packet (u32 id, draws, vertex bytes; per draw
// u32 cmd | count << 16, u32 its bytes' place; the vertex bytes): once an id (a frame replayed meets it again); a kit retired
void list_made(const uint8_t* data, uint32_t size) noexcept;
void list_freed(uint32_t id) noexcept;
// the key of a hook's texture: its guest address and its eight words (the hooks' block's)
uint64_t loose_key(const uint32_t* objWords9) noexcept;
// (stream thread) the texture of a hooks' block's entry (bound at its first meeting); null: not bound
const Tex* loose(const uint32_t* objWords9) noexcept;
// (stream thread) the kit mesh of a key (null: none held)
const MeshKit* mesh_of(uint64_t key) noexcept;
// (stream thread) the sampler page of a hooked mesh: its maps' samplers (kit textures and the hook's, by kHookTex0 + slot) as
// the program for that mesh under that hook loads them; told once a (mesh, shape) in the events
void hook_places(uint64_t key, const MeshKit& mat, const uint32_t* objWords9, uint32_t nTex, const std::array<uint32_t, 8>& texObj) noexcept;
// (stream thread, geom.cpp load_file / drop) a file's meshes are known now / its file is gone
void file_loaded(uint32_t file, uint64_t bias, const std::vector<uint32_t>& meshIds, const geom::Copy& copy) noexcept;
// (render1-vk133; stream thread, geom.cpp's part ops 5 TEXELS and 3 TEX: gfx_fzr_given.c) texels given by id; a kit object's new words
void texels_given(const uint8_t* data, uint32_t size) noexcept;
void object_changed(const uint8_t* data, uint32_t size) noexcept;
// (render1-vk138; stream thread, geom.cpp's part op 6 GONE: gfx_fzr_given.c) ids whose game memory died (a race's memory closed, a range
// given back): the store lets them go and their receipts are cleared
void given_gone(const uint8_t* data, uint32_t size) noexcept;
// (render1-vk138) THE RECEIPTS (aurora_present.h aurora_present_given_held): the table the host reads
volatile uint64_t* given_held() noexcept;
// (render1-vk138) the store's size now (the window's line every 600 frames and the stop's: ids, bytes)
void given_size(size_t& ids, size_t& bytes) noexcept;
void file_freed(uint32_t file) noexcept;
// (stream thread, gfx end_frame) the frame's events, in stream order; the kits given back since the last take are let go here
std::shared_ptr<Events> take() noexcept;
// (stream thread, gfx end_frame before the frame's recording ends: an upload is recorded into it) the kit textures that moved are bound
// again (render1-vk133: objects changed, texels given again, a copy at their place; kit.cpp rebind_all)
void rebind() noexcept;
// (render1-vk167) rebind's time summed from the start, ms (the cut's line, core.cpp)
double rebind_ms() noexcept;
// (render1-vk167) the kits made, timed from the start (ms): the records and the program, the texture binds, the bake, the meshes' uploads
struct MakeClock {
  double programMs = 0, texMs = 0, bakeMs = 0, meshMs = 0;
};
const MakeClock& make_clock() noexcept;
// (render worker) a kit no longer held (its file freed and the frame's walk done): back to the stream thread
void give_back(std::shared_ptr<const FileKit>&& k) noexcept;
// (render1-vk114; render worker) immediate rows' textures no frame names any more: back to the stream thread (let go at its next take)
void give_back(std::vector<std::shared_ptr<const Tex>>&& t) noexcept;
// (render1-vk104, STAGE 2 rule 5: what-made-it-run.md 10.N session 2; the stream thread) AN IMMEDIATE ROW's TEXTURE BY IDENTITY, from its
// TEXTURE record (rec::tex_record_of of the row's TEX words). The identity: (a) the texture object's words (the map's registers, its
// palette word included: the record's id); (b) a copy's, at its address; (c) a host texture's, by (map, id), by (map, address) when the
// id is 0 (our menu's copies, named by their key). (render1-vk114) THE ANSWER IS THE TEXTURE THE RECORD STANDS ON, AT THE RECORD: an
// identity holds one Live a texture, never re-pointed (a frame's earlier rows keep what they were answered while a later record of the
// same identity stands on another texture: two copies of one key at two sizes, the next frame's while the worker draws this one).
// Asked again: a host texture of an id at a new version; a guest texture when its ticket dies (a told write, a copy at its texels);
// at EVERY record what nothing tells (a copy named by a host key, a texture whose writes are not told): as the draw-time bind did.
// The Live an identity leaves is in the events' `gone`. Null: not bound now (its next record asks again; counted)
const Tex* imm_tex(const rec::TexRecord& t, uint32_t given) noexcept;  // (render1-vk133: `given` the map's texels' id, the TEX record's)
// the kit's id of a texture object in a mesh (null: the kit holds none)
const Tex* tex_of(const MeshKit& m, uint32_t obj) noexcept;
// AURORA_PART_STATS: files made, meshes, baked, textures bound, not bound
void line(double frames);
}  // namespace aurora::fzr::kit
