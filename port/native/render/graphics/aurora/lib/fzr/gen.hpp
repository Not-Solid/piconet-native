#pragma once
// fzr::gen: GENERATED materials for fzr's model engine (owner decision 2026-11-21 23:15: "generated materials should be what
// is used regardless"; fzr2/COMMON.md "BATCH 5"). A material here is not written from a GMA mesh's records (lib/fzr/material.*:
// that module stays as a measured speed layer) but GENERATED from the GX state the game set at the draw: Aurora's own GX shader
// generator (lib/gx/shader.cpp build_shader_source) in its second output form (gx.hpp GenForm), so whatever state a model, a
// custom track, a Garage machine, an emblem, a texture pack or a mod sets, the form draws it with the GX path's own math:
// - the per-draw values (the GX uniform block of the state's ShaderInfo) are the draw's RECORD in the core's storage array,
//   read by the instance, filled by build_uniform's own fill (gx::uniform_block);
// - textures through the core's table (a word a map in the record) and the fixed sampler page, up to 8 maps;
// - vertices: the retained list's GX bytes through the generator's own fetch (the attribute forms are in ShaderConfig);
// - ONE pipeline layout for every form: the core's group 0, the table, the sampler page, the vertex bytes;
// - the pipeline itself is the GX path's own for the state (fzr::forms::make, T, render1 step 10: blend, depth, cull, masks, the
//   destination alpha's mode, coverage, stencil), so the key is the draw's whole PipelineConfig.
// AURORA_FZR_GEN=1 turns it on (off by default: nothing here runs and no GX shader source changes).
//
// THE SEAM with the engine (models.cpp, the engine worker's; fzr2/REQUESTS.md "gen -> engine: the seam"): the engine calls
// learn() at a mesh's first real draw (the GX state settled or populated: GxDraw::config), keeps the Form with the mesh, and
// at each draw gives the instance a record of shape().recordVec4 vec4s at fzr_slots[i].user0, filled by fill(); its item
// names shape().pipeline with groups {table, sampler page, vertices} as material::table_pipeline's items do.
// Status (batch 6): learn() and the pipelines are proven for every GX state a run meets and for the runtime's whole seed
// (AURORA_FZR_GEN_SEED: 2153 ShaderConfigs in five classes, 0 refused). DRAWING: a STUB in models.cpp (the engine's; marked
// GEN STUB; AURORA_FZR_GEN_DRAW=N) draws the course's table draws by their generated form inside the engine's own batches, the
// record found through the engine record's last word. The record is COMPACT (gx.hpp GenForm::rec: 28-85 vec4 on Loop Cross).
// The own-group head (Head::Own) compiles for the whole seed; the stub does not ask it yet (the engine's three lines).
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "aurora/gfx.hpp"

#include <aurora/gpu.hpp>

#include "../gx/pipeline.hpp"  // (gx::PipelineConfig: the KEY part's type; it moves here with the generator, PLAN step B)
#include "shadow.hpp"  // (gen::Values / gen::State)

namespace aurora::gx {
struct GenForm;
struct ShaderInfo;
}
namespace aurora::fzr::gen {
// (imm9, CUTOUT W4 (c): THE ROUTE'S BODIES' LOAD MARK) one more bit of gx::GenForm::ask beside OwnClip: the head gives
// `vec4 gen_mark()` (GLSL; called in the fragment stage after gen_base): xy the place before minus the place now (clip units
// after the divide, x right, y up), z 1 when the draw's slot-level override code is overridden in this picture (0: none, the
// record's own motion as before). The motion line then takes xy and moves (motion_override.hpp: the engine's fzr_motion_px rule)
constexpr uint32_t kAskOwnMark = 32u;

// THE HEADS (batch 6). Table: every map through the core's table (group 1), ONE pipeline layout for every form. Own: the
// OWN-GROUP head for a draw with a texture the pool refuses (a texture pack's replacement, an EFB copy, a live emblem, a host
// texture, a movie frame): its maps are plain bindings of group 1 (own_layout(): eight 2D textures, binding n = GX map n; a
// form declares the ones it samples; own_group() fills the rest), the samplers still the page (group 2) by the record's
// places, the vertices group 3: one SECOND pipeline layout for every such form. The record, fill() and the body are the same;
// the map words are unused (0).
enum class Head : uint8_t { Table = 0, Own = 1 };
struct Form;  // one a key (a draw's whole PipelineConfig and its head), kept for the run

// THE STATE STRUCT (gen::Values, gen::State) is in shadow.hpp (render1 step 10 item 3: the kept decode's file).
// THE FORM ID: the hash of the state's key part under a head (Shape::key of the form learn() gives for it)
uint64_t form_id(const gx::PipelineConfig& key, Head head = Head::Table) noexcept;
// THE ONE ADAPTER (gen.cpp, the file's last function: the ONLY place of this module that reads gx::g_gxState or the GX path's
// texture state): the values part from the GX state as the draw has it; `maps`: the GX maps whose size and bias are read
// from the GX state's own textures (a client that binds other textures writes values.sizeBias itself and passes 0).
// state_from_gx: the key part = `config` (the GX path's populate_pipeline_config made it from the same state) + the values
void values_from_gx(Values& v, uint32_t maps = 0xFF) noexcept;
void state_from_gx(State& s, const gx::PipelineConfig& config, uint32_t maps = 0xFF) noexcept;
struct Shape {
  uint32_t headVec4 = 0;    // the record's head (3; 6 with indexed vertex attributes)
  uint32_t blockVec4 = 0;   // the record's block: the GX uniform block's vec4s the form reads (gx.hpp GenForm::rec: compacted)
  uint32_t recordVec4 = 0;  // head + block: an instance's record
  uint32_t maps = 0;        // bit n: GX map n is sampled (its word at record vec4 1 + n / 4, component n % 4)
  uint32_t flags = 0;       // gx::GenForm's flags (Lines, SoftCard, Layout: no form, never drawn)
  uint32_t pipeline = 0;    // its id with the core (BatchItem::pipeline); 0: none (no form, or the table has no form here)
  uint64_t key = 0;
  uint32_t constVec4 = 0;   // (render1-vk69) the constant block's form part (place words + the way's members; gx.hpp ConstBlock): a
                            // way's block is this and then the texgen slot matrices it holds (Copies::constVec4)
  uint32_t constPlaces = 0; // (of them the place words' vec4s)
  uint32_t sceneVec4 = 0;   // (render1-vk73) the scene block's vec4s the form reads from gen_s (gx.hpp GenForm::sceneVec4; 0: none)
};
// (render1-vk73, what-made-it-run.md 5.1d) THE SCENE TIER: ONE block per scene version, read by every engine form from its third base
// (the engine record's vec4 20 .y: gen.cpp gen_sbase): the members written by the scene's set-up, never by a draw: vec4 0-3 the
// projection as the shaders read it (block_pass's proj rows), vec4 4 + 5 i light i (the XF light memory in view space, as decoded).
// The renderer makes it from its copy of the row image when a row moved those bytes (packet_gma), so it is the image's, exactly
constexpr uint32_t kSceneVec4 = 44, kSceneProjVec4 = 4;
// (stream thread; inside a claimed GX draw's call) the form of this draw's GX state: made at its first ask (its shape and its
// pipeline for the scene's layout, compiled on the core's own thread), the same pointer for every later ask. Null: off
// THE VERIFY (batch 6): an ask whose config is one of the last eight forms' is answered by one compare each (no hash, no
// map); an engine that keeps the Form with its mesh asks same() first: true = the mesh's state is the form's, go on to fill().
// THE SLOT-FREE KEY (nogxB2, gen.cpp): a config that differs from a form already made only in its texgens' matrix slots
// (GX_TEXMTXn, GX_PTTEXMTXn) or in texgens no stage samples gets an ALIAS Form: its own config, info and record map, the
// made form's pipeline (shape().pipeline the same id); fill() / member_at() / same() work on it as on any form
const Form* learn(const gx::PipelineConfig& config, Head head = Head::Table) noexcept;
extern thread_local const char* t_who;  // (render1-a3s2: told after the lift) the caller of learn(), for the after-the-lift line
// THE WALK's OWN ENTRY (render1-a3i, main's decision 26 P1; lib/fzr/disc_walk.cpp feed): learn(). (render1-a3s, step 3 (c): the
// kept forms list it once stayed out of is deleted; the walk makes the forms from the disc at every start)
const Form* prepare(const gx::PipelineConfig& config, Head head = Head::Table) noexcept;
// (render1-a3s12, step 2 (a)) THE WALK's FORMS SHAPED AHEAD, OFF THE STREAM THREAD: any thread (the walk's own); each key's form
// shaped (its record map, info and places: shape_form's whole work, the shader text built once for the shape) and its slot-free
// key worked out, kept by its form id; learn() / prepare() of that key later takes the shaped form in place of shaping it on the
// stream thread. Returns how many it shaped (keys already learnt or shaped are left)
size_t shape_ahead(const gx::PipelineConfig* keys, size_t n, Head head = Head::Table) noexcept;
// (render1-a3l probe) the forms learnt by source (batch.hpp pipeline_source): asks, new forms, aliases, and the new pipelines' runtime
// parts (blend mode x z update x the destination alpha written x cull x fog on), for the lift's line
std::string parts_line();
bool same(const Form& f, const gx::PipelineConfig& config) noexcept;
const Shape& shape(const Form& f) noexcept;
// a draw's own group (stream thread; kept by the eight views; a null view: the
// 1x1 filler). own_groups_forget(): at the race's memory change (the views die with their textures)
gpu::BindGroup own_group(const gpu::TextureView* viewsByMap) noexcept;
void own_groups_forget() noexcept;
// THE TEXT FORMS THE DEVICE TAKES (render1-vk38; ONE switch, set at the device's start before any text is made): `wave` the
// fragment stage reads its record by the wave's one instance (a loop over the instances a wave holds; the record's reads and the
// texture arrays' index wave-uniform: scalar loads), which needs the fragment stage's subgroup ballot; without it each pixel reads
// its own record (today's form before render1-vk38). `nonUniform`: the arrays' index carries nonuniformEXT (the device's
// shaderSampledImageArrayNonUniformIndexing); without it the index is plain (wave-uniform under `wave`)
struct TextForms {
  bool wave = true, nonUniform = true;
};
void set_text_forms(TextForms f) noexcept;
TextForms text_forms() noexcept;
// ---- for ANOTHER client of the generator (the immediate route): fzr::forms::make with its own head ----
// gen_tex over group `texGroup`'s TEXTURE TABLE (render1-vk93: `gtab[vk::table::kSlots]`, binding 0, element = the map's word in the
// record: the texture's slot), the samplers the caller's `fsamp[16]` (the record's places)
std::string head_maps_own(uint32_t texGroup);
// THE SAME for the GX path's own texture group: binding 0 the 8 maps' textures, binding 1 their samplers, element n = GX map n
std::string head_maps_pairs(uint32_t group);
std::string head_text(uint32_t maps, Head kind);  // (the engine's head: the bench's)
// a record's block from a GX block made elsewhere (gx::uniform_block of gx::build_shader_info(config, true); a settled draw's
// own block where that info's uniformSize is the GX path's): shape.rec.size() vec4s into dstBlock
void pack(const gx::GenForm& shape, const uint8_t* block, uint32_t currentPnMtx, float* dstBlock) noexcept;
// its pipeline for a target layout: 1 made, 0 being made, -1 failed, -2 not asked for that layout yet (asks it)
int state(const Form& f, const gfx::RenderTargetLayout& target) noexcept;
// (stream thread; the GX state as the draw has it) the instance's record into `dst` (shape().recordVec4 vec4s): `vtxAt` the
// list's first vertex byte in the vertex buffer, `words` the 8 GX maps' table words (table::word; unused 0), `places` their
// samplers' places in the page (4 bits a map), `spare` the engine's own word (record vec4 0 .w; with the fog type as data,
// always, that word's low 8 bits are the form's own and `spare` sits above them), `arrays` the indexed
// attributes' array starts (12 words, Immediate's array_start0-2; null: none). Returns the vec4s written
// `sizeBias` (8, by GX map; null: the GX state's textures as they are): each sampled map's size and LOD bias (gx::size_bias_of of
// the texture the engine binds: in an unsettled draw the GX state's own texture is not resolved)
// THE ENTRIES ON THE STATE STRUCT (no GX state read): the record from the values; the same learn / same by the key part
// (learn(key) and same(form, key) above read only their argument: they ARE the entries on the key part)
uint32_t fill(const Form& f, const Values& v, float* dst, uint32_t vtxAt, const uint32_t* words, uint32_t places, uint32_t spare,
              const uint32_t* arrays = nullptr) noexcept;
// (render1-vk45, handles.md step 4) THE RECORD BY COPIES: a form's record as a list of copies, made once (a way's: the form, its key's
// data `kd`, the Program's neutral K2 / K3 bits `neutralTail`, packet_gma values_now): each run of a record vec4 from the HELD values
// (the decode's groups, read in place; kCur: + the draw's current matrix), the draw's EXTRA values (renderW / renderH / renderLeft,
// sizeBias, ident, the key's data), a constant, a COMPUTED member (the projection's rows, the fog's, the viewport vec4, the texture
// scales, the indirect matrices, the data vec4, the line vec4: block_pass's own helpers) or zero. fill_copies then makes the same
// record fill() makes from a Values of held + extras (render1-vk81: its compare with fill, AURORA_FZR_FILL_VERIFY, is gone)
struct Copies {
  enum : uint8_t { kHeld = 0, kExtra = 1, kConst = 2, kComputed = 3, kZero = 4, kCur = 8 };
  struct Op {
    uint16_t dst = 0, n = 0;  // (record block bytes)
    uint32_t src = 0;         // (the Values offset; the constants' offset; the computed member's byte)
    uint8_t base = 0, member = 0, index = 0, pad = 0;
  };
  std::vector<Op> ops;
  std::vector<uint8_t> consts;
  std::vector<uint16_t> host;  // (render1-vk65: the ops the host makes: the extras but the key's data, the viewport vec4, the fog: fill_host)
  uint32_t computed = 0;  // (bit per Member: computed at a draw)
  bool ok = false;
  // (render1-vk69, what-made-it-run.md 5.1c) THE SPLIT BY WHAT MOVES: `ops` make the draw's record (its head, the form's block, then
  // the texgen slot matrices of this way that move: recVec4 vec4s in all); `cops` the way's CONSTANT BLOCK (constVec4 vec4s: the
  // place words, the form's constant members, the slot matrices of this way that are constants), made once (const_block). Decided by
  // the rule of the members' sources: a constant op (the Program's words, the key's data, an identity, the neutral K2 / K3, a zero)
  // or the key's data vec4; a slot matrix is the block's when each of its bytes is one, else it moves with the record
  std::vector<Op> cops;
  uint32_t recVec4 = 0, constVec4 = 0;
  std::array<uint32_t, 16> places{};  // (the slot matrices' place words, gx.hpp GenForm::ConstBlock)
};
bool copy_list(const Form& f, const form_key::Data& kd, uint8_t neutralTail, Copies& out) noexcept;
// (render1-vk69) the way's constant block (c.constVec4 vec4s) into `dst`: its ops over the key's data `kd` alone (no held value)
void const_block(const Form& f, const Copies& c, const form_key::Data& kd, float* dst) noexcept;
uint32_t fill_copies(const Form& f, const Copies& c, const Values& held, const Values& extras, float* dst, uint32_t vtxAt,
                     const uint32_t* words, uint32_t places, uint32_t spare) noexcept;
// (render1-vk65, what-made-it-run.md 5.1b) THE RECORD WRITTEN ON THE GAME THREAD (row.cpp): fill_copies there with the host's extras 0
// and vtxAt 0; the renderer then lays in its own part: head word 0 = `vtxAt`, every op of c.host from `held` and `x` (fill_copies'
// bytes exactly). (The game thread asks learn() and copy_list() too: learn()'s tables are under one lock; copy_list's scratch is the
// thread's own.) t_gameSide: set by the game thread's caller around its asks (learn's first ask reads the stream's pass otherwise)
void fill_host(const Form& f, const Copies& c, const Values& held, const Values& x, float* dst, uint32_t vtxAt) noexcept;
extern thread_local bool t_gameSide;
inline const Form* learn(const State& s, Head head = Head::Table) noexcept { return learn(s.key, head); }
inline bool same(const Form& f, const State& s) noexcept { return same(f, s.key); }
// the GX-layout block of a ShaderInfo (gx::build_shader_info(config, true)) from the values: the bytes the GX path's
// build_uniform lays out for that info, made from `v` alone (gx::MaxUniformSize bytes of room); the bytes written. For a
// client with a head of its own (the immediate route, the sweep, the uber form): block() then pack()
uint32_t block(const gx::ShaderInfo& info, const gx::ShaderConfig& config, const Values& v, uint8_t* dst) noexcept;
// ---- THE ONE RECORD (batch 8; the session coordinator: "ONE record layout for both forms, so a draw changes form with no
// refill") ----
// A draw's record is filled ONCE, by fill(form, values, ...), in the SPECIALISED form's own layout: the head (shape().headVec4
// vec4s: word 0 the vertex bytes' start, 1 the current matrix index, 2 the samplers' places, 3 the fog type | the PROGRAM WORD
// << 8 (set_program); the 8 maps' words; the array starts), then the form's block (shape().blockVec4 vec4s: gx.hpp
// GenForm::rec, Compact). EVERY OTHER FORM OF THE SAME STATE (the uber form) READS THAT RECORD: member_at() gives each
// member's place in the record's block as DATA (the uber program holds the places), so changing a draw's form changes its
// pipeline and nothing else: no refill, no second layout, no "every member on" record.
// THE CONTROLS THE RECORD FOLLOWS (uber's FIND 1): which members a record holds is decided by THE FORM'S OWN KEY and nothing
// live: `State::key.shaderConfig` as learn() kept it (populate_pipeline_config's: a channel no stage and no texgen reads has
// default controls, whatever the game's live channel controls are) and the ShaderInfo built from it
// (gx::build_shader_info(key, true)). block(), fill() and member_at() are ONE pass over that (info, config): member_at is
// block()'s own dry pass (the same lines, the places noted) + the inverse of GenForm::rec, so no form's text can disagree
// with the record. A form of another text reads a channel register (ChanAmb / ChanMat) ONLY where member_at gives a place:
// kAbsent = the form's key does not use that register (lighting off or the source is the vertex), read nothing.
// (The GX path's own fill_uniform lays the channel registers out by the LIVE controls; equal for every state it draws.)
enum class Member : uint8_t {
  Proj,       // 4 vec4: the projection's rows (the depth row as the shaders read it)
  PnPos,      // [0..9] 3 vec4 each: position matrix i; index kCurrentMtx: the draw's current one
  TexMtx,     // [0..9] 3 vec4 each: texgen matrix i (GX_TEXMTX0 + 3 x i)
  PnNrm,      // [0..9] 3 vec4 each: normal matrix i; index kCurrentMtx: the draw's current one
  TevReg,     // [0..3] 1 vec4: TEVPREV, TEVREG0-2 (only a register the form loads)
  Lights,     // [0..7] 5 vec4 each: position, direction, colour, angle and distance attenuation
  LightMask,  // 1 vec4: four u32, by channel (COLOR0, COLOR1, ALPHA0, ALPHA1)
  ChanAmb,    // [0..3] 1 vec4: the channel's ambient register (COLOR0, COLOR1, ALPHA0, ALPHA1)
  ChanMat,    // [0..3] 1 vec4: the channel's material register
  Konst,      // [0..3] 1 vec4: konst colour i
  PtTexMtx,   // [0..19] 3 vec4 each: post-transform matrix i
  Fog,        // 5 vec4: colour; a, b, c, the range centre; the range table (12 floats)
  TexScale,   // [0..7] 1 vec4: texture coordinate i's scale (.xy)
  IndMtx,     // [0..2] 2 vec4 each: indirect matrix i (6 floats, then its scale 2^exp)
  SizeBias,   // [0..7] 1 vec4: GX map i's width, height, LOD bias
  Ident,      // 1 vec4: the draw's identity words (four u32; with the motion target)
  Viewport,   // 1 vec4: .xy the render viewport's size, .zw the game's own viewport's size (block vec4 0 of every form)
  Line,       // 1 vec4: (lines / points) width or size, aspect, texture offset, the offset's coordinate mask (u32)
  PrevProj,   // 4 vec4: the picture before's projection (with the motion target)
  // THE KEY's DATA (form_key.hpp; Values::kd): what canon() leaves out of the key, read by the text from the record
  TgMtx,      // [0..7] 3 vec4 each: data slot i's own matrix (the position / texture matrix its index names; identity)
  TgPost,     // [0..7] 3 vec4 each: data slot i's own post-matrix (identity for GX_PTIDENTITY)
  Data,       // 1 vec4u (ShaderInfo::usesData): .x bit i texgen i normalizes, .y the fog type, .z / .w the alpha references
  Prog,       // 26 vec4u (ShaderInfo::usesProg, the families: form_key.hpp): the draw's Program words (uber.hpp's layout)
  Count
};
inline constexpr uint32_t kCurrentMtx = 0xFF;  // (member_at's index) the draw's current position / normal matrix
inline constexpr uint32_t kAbsent = 0xFFFF;    // (member_at's answer) the record does not hold it: read nothing
// a member's index range and one element's size in vec4s (data for a loop over a form's places)
struct MemberDim {
  uint8_t count, vec4;
};
MemberDim member_dim(Member m) noexcept;
// THE PLACE OF A MEMBER IN A FORM'S RECORD: the first vec4 of member `m`'s element `index` IN THE RECORD'S BLOCK (the record's
// vec4 shape().headVec4 + the answer; its member_dim(m).vec4 vec4s follow each other), or kAbsent. One table lookup (made
// once at learn). THE MATRIX ARRAYS (PnPos, TexMtx, PnNrm, PtTexMtx) under Compact hold only the matrices the specialised
// form reads: member_at(f, PnPos, i) = the slot that holds matrix i at a FIXED place (the array kept whole: every i; a
// matrix the form names by a constant: that one; else kAbsent); member_at(f, PnPos / PnNrm, kCurrentMtx) = the ONE slot
// that holds "the draw's current matrix" (the mesh has no matrix indices: fill() put matrix `values.currentPnMtx` there), or
// kAbsent: then, if the array is whole (member_at(f, PnPos, 0) != kAbsent), the current one is at member_at(f, PnPos, 0) +
// 3 x the record head's word 1.
uint32_t member_at(const Form& f, Member m, uint32_t index = 0) noexcept;
// (render1-vk86, stage 1 rule 6) THE RECORD AS THE FORM's INTERFACE, for a client that fills a form's record and its constant
// block from its OWN sources, member by member (the baked models: what-made-it-run.md 10.H rule 6; no Values is made): what each
// vec4 of the record's block (after the head) and of the constant block (after its place words) holds, as (member, element,
// the vec4 inside the element). The texgen slot matrices (tg[q], q = 2 x slot + 0 its matrix / 1 its post-matrix: the form
// reads it) are placed by the client: each 3 vec4 after the record's block or the constant block's members, its place word at
// constant block word q (bit 31: in the constant block at the low 16 bits; else in the record's block at the word), as
// copy_list places them. word3: the head's word 3 (the blend word with FogData; the client's own bits above 8). ok false: a
// vec4 no member names (the client draws nothing of the form)
struct Place {
  uint8_t member, index, sub, pad;
};
struct Plan {
  uint32_t headVec4 = 0, constPlaces = 0, word3 = 0;
  std::vector<Place> rec, cst;
  std::array<uint8_t, 16> tg{};
  bool ok = false;
};
bool plan_of(const Form& f, Plan& out) noexcept;
// THE UNIT PASS (no game, no device; tests/fzr_gen_unit): over every distinct ShaderConfig of `seed` (the immediate forms' seed's
// keys, fzr_imm_seed.bin, as imm_seed::read_file gives them, canon'd as every key site: form_key.hpp), for each of its forms (the engine's ask, the plain head's ask, ask Whole): a record filled by
// fill(form, values, ...) from values that are all different (the key's data and the Program words too), then every member
// block() writes looked up by member_at and compared with the record at that place, and every vec4 of the record's block accounted for. Returns the line
// `[fzr-gen] member_at: ... N mismatches, M record vec4s unexplained`; *mismatches (may be null) = N + M (0 = PASS; -1: no seed)
// `selfTest`: two members' places are exchanged in each form's table first: the pass must then count mismatches
std::string member_check(const std::vector<gx::PipelineConfig>& seed, int* mismatches = nullptr, bool selfTest = false);
// (the engine's stub counts: 0 a draw drawn by its generated form, 1 not drawn for its maps or no pipeline, 2 its pipeline not
// made yet, 3 no room)
void note(uint32_t what) noexcept;
// a line of the module's counts for AURORA_PART_STATS: forms learnt, by flag, pipelines made / failed / pending, record sizes
std::string stats_line();
// (render1 step 10, the families) the records made with no Program since the start (each a Values no rec::data_of filled: drawn wrong)
uint64_t no_program_blocks() noexcept;
}  // namespace aurora::fzr::gen
