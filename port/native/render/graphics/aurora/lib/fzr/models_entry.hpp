#pragma once
// fzr models, THE ENTRIES (render1-vk86, stage 1 rule 6: models.hpp; what-made-it-run.md 10.H rule 6). An ENTRY is one baked mesh drawn
// under one material SHAPE (render1-vk87, main's ruling: keyed by shape, never by values): (the row's mesh, the mesh whose material
// is in force, the state's words that decide the program and the pipeline, the fog's type). Made ONCE, at the first row that names
// it, on the render worker, from what the worker owns (the kits, the frame's STATE / VIEW records): gma::program_from_gma runs
// there and never again while the entry lives; every value that is the same for every row of the entry (the textures' sizes, the
// Program, the key's data, the colours loaded from the records alone) is computed then into the entry's RECORD TEMPLATE and
// CONSTANT BLOCK. A row's record is the template with only what the row carries written over it (its matrices, the texture
// matrices the one ported function computes: texmtx below; the colours that move, by their rule: gma::live_colour from the row's
// header words and its STATE) and what the VIEW carries (the projection, the lights, the fog, the viewport). An entry dies with
// its kit. NO REGISTER IMAGE (gen::Values) is made for a baked model. The shader's interface is the generated form's record (gen.hpp Plan).
#include "gen.hpp"
#include "gma.hpp"
#include "kit.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace aurora::fzr::models {
constexpr uint32_t kStateWords = 143, kViewWords = 156;  // (gfx_fzr_geom.c's records)
// a row as the game thread wrote it (gfx_fzr_geom.c R_ROW)
struct Row {
  uint64_t key = 0, matKey = 0;
  uint32_t mark = 0, thing = 0, flags = 0, layerWord = 0, model[3] = {}, versions = 0;
  uint8_t hdr[16] = {};
  float m0[12] = {}, nrm[9] = {}, mtxA[12] = {};
  uint32_t no = 0;  // (render1-vk93, 10.K) the game thread's number of (the mesh's key, the material's key, the thing): an index
};
constexpr uint32_t kRowBytes = 200;
void row_of(const uint8_t* p, Row& r) noexcept;
// (render1-vk93, 10.K) THE RUN's TAIL (gfx_fzr_geom.c): the records' bytes (the run less its tail) and the tail's places (n of them)
inline uint32_t run_tail(const uint8_t* p, uint32_t size, const uint32_t*& at, uint32_t& n) noexcept {
  n = 0, at = nullptr;
  if (size < 4)
    return 0;
  uint32_t k;
  __builtin_memcpy(&k, p + size - 4, 4);
  if (4ull * k + 4 > size)
    return 0;
  n = k, at = reinterpret_cast<const uint32_t*>(p + size - 4 - 4 * k);
  return size - 4 - 4 * k;
}
// (render1-vk90) THE HOOKS' BLOCK of a STATE (gfx_fzr_geom.c hook_block: [kStateWords] its count, then its words)
struct HookView {
  uint32_t hook = 0, nTex = 0, nMtx = 0, nInd = 0, nSt = 0;
  const uint32_t *tex = nullptr, *mtx = nullptr, *ind = nullptr, *st = nullptr;  // (9, 12, 7 words an entry; the structure)
};
HookView hook_of(const uint32_t* state) noexcept;
// the hook's shape: the hook, its structure, each texture's mode0 / mode1 / image0 (what decides the form and the samplers)
uint64_t hook_shape(const HookView& h) noexcept;
// the game's globals the set-up reads, from a STATE's words (and its hooks' block), for a row of a mesh of that code
gma::Values values_of(const uint32_t* state, const Row& r, uint8_t meshCode) noexcept;
// the key of a hooked mesh's sampler page (kit::hook_places)
inline uint64_t places_key(uint64_t matKey, uint64_t shape) noexcept { return (matKey * 0x9E3779B97F4A7C15ull) ^ shape; }

// THE VIEW's values (once a VIEW record and marker mapping a frame): the record's own members a view decides
struct ViewVals {
  float proj[16];             // the projection's rows as the shaders read them (the depth row for the host's range)
  float lights[8][20];        // position, direction, colour, angle and distance attenuation, as the game loaded them
  float fog[20];              // colour; a, b, c, the range centre; the range table (gen.cpp fog_vecs)
  float viewport[4];          // the render viewport's w, h, the game's own w, h
  float vp[6];                // the render viewport (x, y, w, h, znear, zfar)
  int32_t sc[4];              // the render scissor (x0, y0, x1, y1)
  uint32_t fog3 = 0, fogR = 0;  // the fog registers' type and range words (BP 0xF1, 0xE8)
};
void view_vals(const uint32_t* view, const float scale[2], const float move[2], ViewVals& out) noexcept;

// THE TEXTURE MATRICES of a row (the one ported function, models_entry.cpp: what the deleted body loaded, from the row's mtxA, the
// model's sphere, the eye vector and the STATE): TEXMTX i (GX_TEXMTX0 + 3 i) and PTTEXMTX i, 3 rows of 4. `want` bit i: TEXMTX i asked;
// `indirect`: the mesh's indirect stage ran (render flag 0x200 with lbl_801A6D54); returns the asked ones not ported (identity: counted)
struct TexMtx {
  float tex[10][12];
  float post[20][12];
  uint32_t have = 0, havePost = 0;
};
struct Entry;
uint32_t texmtx(const Entry& e, const Row& r, const uint32_t* state, const kit::MeshKit& geo, bool indirect, uint32_t want, uint32_t wantPost,
                TexMtx& out) noexcept;

struct Entry {
  struct List {
    const kit::List* l = nullptr;  // (the geometry's list)
    const gen::Form* form = nullptr;
    uint32_t pipeline = 0;
    uint32_t recVec4 = 0, constVec4 = 0;
    std::vector<float> tmpl, cblock;   // the record's template (head, block, moving slot matrices); the constant block
    struct Patch {
      uint16_t dst;  // (the record's vec4)
      uint8_t member, index, sub, from;  // from: 0 the row, 1 the view, 2 a colour that moves (sub: its rule, gma::Src)
    };
    // (render1-vk93, 10.K) `patches` the members the same for every row under one STATE and VIEW (the PREPARED record's: prepare);
    // `rowPatches` what the row alone decides (its matrices, the texture matrices made from its mtxA / eye, its colours that move)
    std::vector<Patch> patches, rowPatches;
    bool live = false;  // (a row patch from 2)
    uint32_t wantTex = 0, wantPost = 0, wantTexRow = 0, wantPostRow = 0;
    uint32_t z = 0, dstAlpha = UINT32_MAX;
    bool reversed = false;
    // (render1-vk98) its order among other such lists does not change the picture: no blend (or ONE / ZERO), no logic op, depth
    // tested LESS or LEQUAL and written (the nearest wins whatever the order: models_draw.cpp draw_put's look-back)
    bool opaque = false;
    struct Vk {
      uint64_t target = 0;
      const void* vk = nullptr;
      uint8_t part = 0;
      void* kept = nullptr;
    };
    mutable std::vector<Vk> vk;  // (by target layout: the render worker's)
    mutable uint32_t constAt = 0;  // (this frame's place of the constant block; constFrame its frame)
    mutable uint64_t constFrame = 0;
    // (render1-vk93) the prepared record now: made for (the frame, its STATE record, its view slot) at the first row of them
    mutable uint64_t prepFrame = 0;
    mutable const uint32_t* prepState = nullptr;
    mutable uint32_t prepView = 0, prepAt = 0;
    mutable bool prepReady = false;
  };
  const kit::MeshKit* geo = nullptr;
  const kit::MeshKit* mat = nullptr;
  uint8_t lists = 0;
  bool shared = false;  // every list reads one record layout (one slot a row draws them all)
  List list[4];
  uint64_t samplers = 0;  // (the sampler page's content as the kit had it; render1-vk171: the vertices' set is read at the draw, it moves when the buffer grows)
  uint32_t page = 0;                    // (render1-vk93: the sampler page: a draw binds its newest content, material::vk_sampler_newest)
  const kit::Live* tex[8] = {};   // (the textures by GX map)
  uint32_t slot[8] = {};          // (render1-vk93: their slots in the texture table: the record's map words)
  uint8_t hookMap[8] = {};        // (render1-vk90) a map's texture the hooks' block's slot + 1, resolved by row (0: the kit's)
  uint8_t hookTexMtx[10] = {}, hookPost[20] = {}, hookInd[3] = {};  // (gma::Out's: the block's matrix slots + 1)
  bool hooked = false;            // (a map from the block)
  uint32_t places = 0;
  // (render1-vk93) a live list's records: the kit's, a row's header colours written into them; the STATE's values once a STATE
  struct LiveRec {
    material::Records rec;
    gma::Values vals;
    const uint32_t* state = nullptr;
    uint64_t frame = 0;
  };
  mutable std::unique_ptr<LiveRec> live;
  const char* why = nullptr;  // (not drawn: why)
  // (shopfix-1) what of the records the program does not draw: no texture stage and why (0 textured; 1 the mesh's flag 0x80; 2 the game's
  // simple switch lbl_801A6D58; 3 layers in the records and none set up: every layer's texture object 0 in the kit's records), and the
  // material hook the STATE names that is not ported (its stages left out; 0 none)
  uint8_t plainWhy = 0;
  uint32_t hookNotPorted = 0;
};
// (render1-vk93, 10.K: once a STATE / VIEW record, never a row) the number of what a STATE's words decide of an entry's form (its
// shape: the set-up's choices, the GX words of the pipeline, the scene alpha's side of 1, the fog unit, the hooks' shape), and a
// VIEW's (its fog's type and range switch)
uint32_t state_shape(const uint32_t* state) noexcept;
uint32_t view_shape(const uint32_t* view) noexcept;
// (render worker) the entry of (the meshes, the state's and the view's shapes): found by its key (a hash and a map: counted), made at
// its first ask; null: none can be made (`why` counted by the caller). The worker asks it at a row number's first sight only
const Entry* entry_of(const Row& r, const kit::MeshKit& geo, const kit::MeshKit& mat, uint32_t ss, uint32_t vs, const uint32_t* state,
                      const ViewVals& v, const char** why) noexcept;
// (render1-vk104; render worker) a live texture's slot in the texture table (taken at its first ask; its view put there when ready,
// refreshed by entries_frame and, while not ready, by entries_walk; a loose one's kept for the run, an immediate row's until its
// identity leaves it: kit::Events::gone): the immediate rows' map words
uint32_t table_slot(const kit::Live* l) noexcept;
// (render1-vk114; render worker, the walk, at each marker) THE VIEW AT THE DRAW's PLACE: a slot whose texture was not ready at the
// frame's preparation (written first in this frame: a copy, an upload) takes its view as soon as it is, so a draw after the copy or the
// upload in the frame's order samples it, as the draw-time bind did; a draw before it samples the stand-in, as then
void entries_walk() noexcept;
// (render worker, once a frame before the rows) the frame's number; the textures' slots refreshed (a texture ready now or bound again)
void entries_frame(uint64_t frame, bool clock = false) noexcept;
uint64_t entries_made() noexcept;     // (entries made since the start)
double entries_texmtx_ms() noexcept;  // (render1-vk93, `clock` on: ms in the rows' texture matrices since the last entries_line)
// (render worker, render1-vk90) the events' hooks' textures and sampler pages
void hook_events(const kit::Events& ev) noexcept;
// (render1-vk93) THE PREPARED RECORD of list `l` under a STATE and a VIEW into `dst` (l.recVec4 vec4s): the template, the view's and
// the state's members, the maps' words (their texture slots); `r` a row of them (no member of its own is read). False: a hook's
// map has no texture or it is not bound (its rows wait); a bound one whose texels are not uploaded yet is drawn, its view put at the
// walk (ltflick-1)
bool prepare(const Entry& e, const Entry::List& l, const Row& r, const uint32_t* state, const ViewVals& v, float* dst) noexcept;
// a row's record of list `l` into `dst`: the prepared record copied, the row's own members written over it; `bones` (null: not
// stitched): position matrices 0..9 as the console held them at the list's draw (1..8 a stitched model's slots from the palette)
void record_row(const Entry& e, const Entry::List& l, const Row& r, const uint32_t* state, const float* prep, const float* const* bones,
                float* dst) noexcept;
// (the counts line) entries made, made in this period, not made by why, texture matrices not ported; the lookups; the table
void entries_line(double frames) noexcept;
// (a kit freed) its entries let go, its textures' slots given back (after the frame's walk)
void entries_forget(const kit::FileKit& k) noexcept;
}  // namespace aurora::fzr::models
