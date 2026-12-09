// fzr models, the render worker's side (models.hpp; stage 1 rule 6). render1-vk85: the kits handed over in the frame are held here (a
// file's kit from its "made" event; its "freed" event lets it go after the frame's walk, given back to the stream thread).
// render1-vk86, RULE 6, THE WORKER DRAWS: every marker of the frame is expanded in stream order before the walk. Its run's records:
// STATE / VIEW kept by version in the frame's table of their layer (a version 1 STATE starts a game frame's again), PALETTE (the
// newest: a stitched row's slots 1..8, render1-vk87 bones_of), ROW: the row's entry, its slot (model-view, motion class by its tag),
// its record and the engine record the generated form's head reads (gen.cpp gen_base / gen_cbase / gen_sbase). The frame's slots,
// data and camera records go into the core's worker room (batch.hpp worker_put); the walk (vk.cpp walk_pass) draws a marker's draws
// in its place (view).
// (render1-vk93, what-made-it-run.md 10.K) THE WORKER DOES PER ROW ONLY WHAT THE ROW ALONE DECIDES:
// - THE ENTRY BY AN INDEX: the row's number (the game thread's, gfx_fzr_geom.c row_no: one a (mesh, material, thing)) is the place
//   of its slot in g_no, checked by the three; the slot holds the kits and the entries met under each (state shape, view shape),
//   the shapes worked out once a STATE / VIEW record (models_entry.hpp state_shape / view_shape). A hash and a map only at a
//   number's first sight (counted: "found by their key").
// - THE RECORD's SHARED PART ONCE: a list's prepared record (template, the view's and the state's members, the maps' texture
//   slots) is made once a (list, STATE record, view) in the frame; a row copies it and writes its own members (record_row).
// - MOTION's BEFORE BY THE SLOT: the row's count among the frame's rows of its number indexes the number's two kept model-views (this
//   frame's, the frame before's): no hash.
// - A TEXTURE IS A SLOT IN THE ONE TABLE (vk/table.hpp), written in the record: textures never split a draw.
// - CONSECUTIVE ROWS OF ONE PIPELINE ARE ONE DRAW (a Group): whatever their meshes and textures, the same pipeline, vertex layout,
//   z word, fixed alpha, view and sampler page make one item of sub-draws (batch.hpp BatchSub: a mesh's list, its first slot and
//   instances; a row of the list just before at the next slot only adds an instance), recorded in row order: the game's order.
// - No allocation, resize or map insert a row: every table keeps its room across frames.
#include "models.hpp"

#include "fzr.hpp"
#include "form_key.hpp"
#include "imm_forms.hpp"
#include "imm_state.hpp"
#include "material.hpp"
#include "models_entry.hpp"
#include "rec.hpp"
#include "tri_emit.hpp"
#include "world.hpp"
#include "../gfx/frame_packet.hpp"
#include "../gfx/hash.hpp"
#include "../gx/recomp.hpp"  // (render1-vk171: the cuts, THE HELD CHECK)
#include "../gx/redraw.hpp"
#include "../gx/shader_info.hpp"
#include "../vk/vk.hpp"
#include "../vk/gx_buffers.hpp"  // (render1-vk116: a LIST row's kit vertices)

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace aurora::fzr::models {
namespace {
std::unordered_map<uint32_t, std::shared_ptr<const kit::FileKit>> g_files;  // (render worker) the kits in force, by file
std::unordered_map<uint64_t, const kit::MeshKit*> g_byKey;                 // their meshes by the row's mesh key
std::vector<std::shared_ptr<const kit::FileKit>> g_freed;                  // the frame's freed: let go after its walk
std::atomic<uint32_t> g_heldFiles{0}, g_heldMeshes{0};
uint64_t g_frame = 0;

constexpr uint8_t kState = 1, kView = 2, kPalette = 3, kRow = 4, kImm = 5, kList = 10;  // (gfx_fzr_geom.c R_*; render1-vk116: LIST)
constexpr uint8_t kShape = 6, kValues = 7, kTex = 8, kProgram = 9;  // (render1-vk104, STAGE 2 rules 2, 3, 5: the immediate rows' records;
                                                                    // render1-vk105: PROGRAM)
constexpr uint32_t kEngineVec4 = 21;  // (the engine record the form's head reads: vec4 0 .w bones, 19 .w the projection before + 4, 20 .yzw)
constexpr uint32_t kNumbers = (1u << 13) + 1;  // (gfx_fzr_geom.c NO_N + 1: a number is its table's place + 1)

struct ImmShape;
// THE FRAME's TABLES, by layer: each STATE / VIEW version's record, its shape, a VIEW's slot under a marker's mapping
struct ViewAt {
  uint64_t frame = 0;
  uint32_t slot = 0;
  float scale[2] = {}, move[2] = {};
};
struct LayerTab {
  std::vector<const uint32_t*> states, views;  // (by version - 1)
  std::vector<uint32_t> shapes, viewShapes;
  std::vector<ViewAt> viewAt;
  const float* pal = nullptr;  // (the frame's newest PALETTE: a stitched model's bones, 12 floats each; the rows after it read it)
  uint32_t palCount = 0;
  // (render1-vk104, STAGE 2) THE IMMEDIATE ROWS' RECORDS by layer: each SHAPE id's entry, the values in force (each VALUES record laid
  // over them in stream order: its version), each TEX version's record; the last block made (its place, while the same rows follow)
  std::vector<ImmShape*> immShape;
  gen::Values vals{};
  imm_state::FormData form{};  // (render1-vk105: the form's data in force, VALUES' part 63)
  std::vector<const uint32_t*> progs;  // (render1-vk105: each PROGRAM id's words)
  uint32_t valsVer = 0;
  std::vector<const uint8_t*> tex;
  std::vector<uint32_t> texBytes;
  struct Blk {
    const ImmShape* s = nullptr;
    uint64_t frame = 0;
    uint32_t vals = 0, tex = 0, view = 0, mark = 0, mat = 0, obj = 0, at = 0;
  } blk;
  // (render1-vk105) the textures read for the newest (TEX version, maps) in the frame: the rows that follow with the same take them
  struct Tex {
    uint64_t frame = 0;
    uint32_t tv = 0, maps = 0, why = 0;  // (why: 0 read, else 1 + the reason the rows are left out)
    uint32_t words[8] = {}, tw[4] = {};
    float sizeBias[8][4] = {};
    uint64_t samplers = 0;
  } texc;
};
// (render1-vk87) a stitched row's position matrices 0..9 for its lists (`pair`: the stitched pair's): 0 the row's matrix 0, slot i
// (1..8) the palette's bone the slot holds while the list draws (geom Mesh::bones: worm-1, what the game's uploads leave in each slot,
// mesh after mesh: sticky_bones), else the row's matrix 0. (worm-1) A slot the list's vertices name (`slots`) that holds no bone
// the palette has is counted (THE HELD CHECK): drawn there with matrix 0, not as the game draws it
std::atomic<uint64_t> g_stitchedMiss{0};
void bones_of(const Row& r, const kit::MeshKit& geo, const LayerTab& tab, bool pair, uint16_t slots, const float* out[10]) noexcept {
  for (uint32_t i = 0; i < 10; ++i)
    out[i] = r.m0;
  bool miss = (slots & 0xFC00u) != 0;
  for (uint32_t i = 0; i < 8; ++i) {
    const uint8_t b = geo.bones[pair ? 2 : 1][i];
    if (b != 0xFF && b < tab.palCount)
      out[i + 1] = tab.pal + 12u * b;
    else if ((slots >> (i + 1)) & 1u)
      miss = true;
  }
  if (miss)
    g_stitchedMiss.fetch_add(1, std::memory_order_relaxed);
}
std::unordered_map<uint32_t, LayerTab> g_tabs;
// (amd-5) the frame's markers in the stream's order (expand): the id's distance from the first, the pass, the command; the frames
// whose passes held them out of it (THE HELD CHECK line)
struct InOrder {
  int32_t key = 0;
  uint32_t pass = 0;
  const gfx::detail::CustomDrawCommand* cd = nullptr;
};
std::vector<InOrder> g_order;
uint64_t g_outOfOrder = 0;

// THE ROW NUMBERS (render1-vk93): a slot by the game thread's number, checked by (the mesh's key, the material's key, the thing)
struct Ref {
  uint32_t ss = 0, vs = 0;
  const Entry* e = nullptr;
};
struct Mv {
  float m[2][12];
  uint64_t at[2] = {0, 0};  // (the frame each half was written in: half g_frame & 1 this frame's)
  uint64_t place = 0;       // (start-1) the picture place its rows were drawn into (place_of: the render viewport)
  uint32_t k = 0;           // (its count among the frame's rows of its number in that place)
};
struct Number {
  uint64_t key = 0, mat = 0;
  uint32_t thing = 0;
  bool known = false;
  const kit::MeshKit* geo = nullptr;
  const kit::MeshKit* matKit = nullptr;
  std::vector<Ref> refs;
  uint64_t countFrame = 0;
  std::vector<Mv> mv;  // (by the row's place and its count among the frame's rows of this number there)
  std::vector<std::pair<uint64_t, uint32_t>> counts;  // (this frame's: the rows of this number so far, by place)
};
std::vector<Number> g_no(kNumbers + (1u << 14));  // (world-s2: and the held course's rows' numbers after the game thread's)
void forget_number(Number& n) noexcept { n.known = false, n.geo = n.matKit = nullptr, n.refs.clear(), n.countFrame = 0, n.counts.clear(); }

struct ViewSlot {
  const uint32_t* w = nullptr;
  float scale[2], move[2];
  ViewVals v;
  uint32_t sceneAt = 0, prevAt = 0, record = 0;
  uint32_t twinRecord[8] = {};  // (render1-vk110: its HDR HUD twins' camera records by kind, twin_record; 0 none yet)
};
std::vector<ViewSlot> g_views;
// ONE DRAW: the lists of one key (pipeline, z word, fixed alpha, view, sampler page, vertices' set; gpu-1 piece 2: no vertex
// layout, a list's record names its own): consecutive
// ones, and (render1-vk98) inside a span of opaque lists every one of the key wherever it stands in the span
struct Key {
  uint32_t pipeline = 0, z = 0, dstAlpha = 0, view = 0;
  uint64_t samplers = 0, vertices = 0;
  uint32_t anchor = 0;  // (render1-vk121: 1 a row of the scene load's anchor, kept for its late marker: never one draw with another's)
  bool operator==(const Key&) const noexcept = default;
};
struct Group {
  const Entry::List* l = nullptr;  // (the first list: its pipeline per target)
  ImmShape* imm = nullptr;  // (render1-vk104: an immediate rows' group: their shape's entry, its pipeline per target)
  bool twin = false;               // (its HDR HUD twins: drawn only on a target twins_on holds)
  Key k;
  uint32_t firstSub = 0, nSubs = 0, lastSub = 0;  // (lastSub: its newest sub-draw, while the run is put)
};
std::vector<Group> g_groups;
std::vector<BatchSub> g_subs, g_subsTmp;
std::vector<uint32_t> g_subNext;  // (while a run is put: a group's next sub-draw, UINT32_MAX none; made contiguous at the run's end)
// (render1-vk98) THE SPAN's KEYS: open addressing by key, a group's index + 1, valid where its stamp is the span's
std::vector<uint32_t> g_spanAt, g_spanStamp;
uint32_t g_spanGen = 0, g_spanFirst = 0, g_spanN = 0;
bool g_runMoved = false;  // (a list put into a group before the newest in this run: its sub-draws to be gathered)
struct MarkerAt {
  uint32_t id = 0, first = 0, count = 0;
};
std::vector<MarkerAt> g_markers;
std::vector<uint32_t> g_markerIndex;  // (open addressing by marker id: index + 1 into g_markers; its room kept)
// (render1-vk121) THE SCENE LOAD's ANCHOR (models.hpp Marker::late): the frame's late marker as found before the expansion (1 + the
// anchor machine, its layer); until the expansion reaches it, the anchor's rows of that layer are put into draws of their own and
// kept aside (g_parked, in their order), then drawn as the late marker's draws
// THE ROWS KEPT ASIDE are those drawn into the picture the look reads: the passes before the late marker's that draw into its depth
// (the same EFB) with no copy taken between (a pass with a copy at its end, an offscreen picture, another target: their rows stay)
struct Late {
  uint32_t anchor = 0, layer = 0;
  size_t pass = 0, chainFirst = 0;  // (the late marker's pass; the first pass of its chain)
  bool on = false;                  // (a late marker in the frame, not reached yet)
} g_late;
bool g_passParks = false;  // (the pass being expanded is in the late marker's chain)
bool g_layerRun = false, g_parkRun = false, g_parkedNow = false;  // (the run: of the late marker's layer; in its chain; a row kept aside)
std::vector<Group> g_parked;
struct LateStats {
  uint64_t frames = 0, rows = 0, draws = 0, outside = 0;  // (outside: the anchor's rows before the marker in another pass: left there)
} g_lt;
// a row of the anchor: its own BODY 1 (body, pilot, parts, emblems), BURNER 2 or EFFECT 6, marked 1 + the anchor (the pictures
// between's machine kinds, gfx_fzr_geom.c imm_motion, less SHADOW 7: the machine's shadow lies on the road and builds with it), the
// host's own drawing never. (render1-vk135) THE ROWS BY THEIR MARK: a late marker that names a VIEW mark (3 << 8 | sub-kind, past
// 255: the Garage stand's machine, MENU_MARK(4), the host's own drawing) takes every row with exactly that kind and sub-kind
inline bool anchor_row(uint32_t mark, bool host) noexcept {
  if (!g_layerRun)
    return false;
  const uint32_t kind = mark >> 8 & 0xFFu;
  if (g_late.anchor > 0xFFu) {
    if ((mark & 0xFFFFu) != g_late.anchor)  // (its kind and sub-kind: the words above them are the row's own)
      return false;
  } else if (host || (kind != 1 && kind != 2 && kind != 6) || (mark & 0xFFu) != g_late.anchor)
    return false;
  if (!g_parkRun)
    ++g_lt.outside;
  return g_parkRun;
}
std::vector<Slot> g_slots;
std::vector<float> g_before;  // (each slot's model-view of the true frame before: 12 floats a slot)
std::vector<float> g_data, g_prep, g_cams;
uint32_t g_dataN = 0, g_prepN = 0;  // (vec4s used: the vectors keep their room, never zero-filled a frame)
struct Stats {
  uint64_t markers = 0, rows = 0, drawn = 0, draws = 0, subs = 0, merged = 0, culled = 0, hook = 0, noKit = 0, noState = 0, noEntry = 0,
           stitched = 0, noRecord = 0, bad = 0, frames = 0, hookNotReady = 0, firstSights = 0, noNumber = 0, back = 0, spans = 0,
           blended = 0;
} g_st;
// (render1-vk93, AURORA_PART_STATS only) THE EXPANSION's CLOCK: ms in the period by part, and the frame that took longest
bool g_clock = false;
struct Clock {
  double all = 0, events = 0, find = 0, prepare = 0, record = 0, palette = 0;
  double imm = 0;  // (render1-vk105) the immediate rows and their SHAPE / PROGRAM / VALUES / TEX records
  uint64_t made = 0;
};
Clock g_ck, g_frameCk, g_worst;
inline double now_ms() noexcept { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
std::atomic<uint64_t> g_noPipeline{0};
// (render1-vk171) THE HELD CHECK (models.hpp): rows dropped (the worker's: no kit, no entry, no state, a list row's no kit) and the notes
// of what was told and is not held (any thread), totals since the start
uint64_t g_drop[4] = {}, g_dropLayer[3] = {};   // (by layer: the shown race 0; the outgoing 1 or the coming race 2; a view 3..)
uint32_t layer_group(uint32_t layer) noexcept { return layer == 0 ? 0u : layer < 3 ? 1u : 2u; }
std::atomic<uint64_t> g_held[static_cast<uint32_t>(Held::Count)]{};
std::mutex g_lock;  // (the counts: the worker writes them, the stream thread's line reads them)
// (shopfix-1) a row dropped for "no state" says which record it named is missing: its STATE, its VIEW or both (totals since the
// start), and the first such row since the line before (its layer, the versions it named, the layer's table sizes, its mark), so the
// line names the record a reader should have kept. An immediate row (IMM or a LIST's draw) whose VIEW is missing is a dropped row too
// (imm_draw's "no view"): counted here, said by the line (before shopfix-1 only the stats line counted it)
uint64_t g_missS = 0, g_missV = 0, g_missImmV = 0;
struct Missing {
  bool any = false;
  bool s = false, v = false;
  bool imm = false;
  uint32_t layer = 0, sv = 0, vv = 0, states = 0, views = 0, mark = 0;
} g_miss1;
// (shopfix-1) the rows drawn by less than their records ask (Entry::plainWhy, hookNotPorted): counted by kind, the first since the
// line before named (its mesh key, its layers' texture objects as the kit read them, the hook)
uint64_t g_plain[4] = {}, g_hookNP = 0;
struct Lesser {
  bool any = false;
  uint8_t why = 0;
  uint32_t hook = 0, layers = 0, flags = 0, tex[3] = {};
  uint64_t key = 0;
} g_lesser1;
void lesser_note(const Entry& e, const Row& r) noexcept {
  if (e.plainWhy == 0 && e.hookNotPorted == 0)
    return;
  ++g_plain[e.plainWhy], g_hookNP += e.hookNotPorted != 0;
  if (g_lesser1.any || (e.plainWhy != 3 && e.hookNotPorted == 0))
    return;
  const material::Records& rec = e.mat->rec;
  g_lesser1 = Lesser{true, e.plainWhy, e.hookNotPorted, rec.layerCount, rec.renderFlags, {rec.layer[0].texObj, rec.layer[1].texObj, rec.layer[2].texObj}, r.key};
}
void held_missing(bool s, bool v, bool imm, uint32_t layer, uint32_t sv, uint32_t vv, uint32_t states, uint32_t views, uint32_t mark) noexcept {
  if (imm)
    ++g_missImmV;
  else
    g_missS += s, g_missV += v;
  if (!g_miss1.any)
    g_miss1 = Missing{true, s, v, imm, layer, sv, vv, states, views, mark};
}

uint32_t take(std::vector<float>& v, uint32_t& n, uint32_t vec4s) noexcept {
  const uint32_t at = n;
  n += vec4s;
  if (size_t{n} * 4 > v.size())
    v.resize(std::max<size_t>(size_t{n} * 4, v.size() * 2));  // (growth only: kept across frames)
  return at;
}
uint32_t data_take(uint32_t vec4s) noexcept { return take(g_data, g_dataN, vec4s); }
// the view slot of a VIEW record under a marker's mapping (made at its first row in the frame); UINT32_MAX: no camera record left
uint32_t view_make(const uint32_t* w, const Marker& m, WorkerBase base) noexcept {
  const uint32_t rec = static_cast<uint32_t>(g_cams.size() / 64);
  if (rec >= kWorkerRecords)
    return ++g_st.noRecord, UINT32_MAX;
  ViewSlot s;
  s.w = w, std::memcpy(s.scale, m.scale, 8), std::memcpy(s.move, m.move, 8);
  view_vals(w, m.scale, m.move, s.v);
  // the scene block (gen.hpp kSceneVec4: the projection's rows, the 8 lights) and the projection before (gen.cpp gen_prev: the 4
  // vec4 before its place word): this frame's own (no motion from the projection)
  s.sceneAt = data_take(gen::kSceneVec4);
  std::memset(g_data.data() + size_t{s.sceneAt} * 4, 0, size_t{gen::kSceneVec4} * 16);
  std::memcpy(g_data.data() + size_t{s.sceneAt} * 4, s.v.proj, 64);
  std::memcpy(g_data.data() + size_t{s.sceneAt + gen::kSceneProjVec4} * 4, s.v.lights, sizeof s.v.lights);
  s.prevAt = data_take(4);
  std::memcpy(g_data.data() + size_t{s.prevAt} * 4, s.v.proj, 64);
  s.sceneAt += base.data, s.prevAt += base.data;
  // the camera record (batch.cpp's: the projection, the one before, the render viewport w h 1/w 1/h)
  g_cams.resize(g_cams.size() + 64, 0.f);
  float* c = g_cams.data() + size_t{rec} * 64;
  std::memcpy(c, s.v.proj, 64), std::memcpy(c + 16, s.v.proj, 64);
  c[32] = s.v.vp[2], c[33] = s.v.vp[3], c[34] = s.v.vp[2] != 0 ? 1.f / s.v.vp[2] : 0.f, c[35] = s.v.vp[3] != 0 ? 1.f / s.v.vp[3] : 0.f;
  s.record = base.record + rec;
  g_views.push_back(s);
  return static_cast<uint32_t>(g_views.size() - 1);
}
// (render1-vk110) THE HDR HUD's TWIN WORD (imm_forms.hpp): view `view`'s camera record again with word 36 (the prelude's
// fzr_camera._pad[0].x, the immediate head's gen_twin()) = `kind`, once a (view, kind) in the frame; every other record holds 0 there.
// The twin draws with it: its draw's pipeline, another dynamic offset. false: no camera record left
bool twin_record(uint32_t view, uint32_t kind, WorkerBase base) noexcept {
  ViewSlot& s = g_views[view];
  if (kind >= std::size(s.twinRecord) || s.twinRecord[kind] != 0)
    return kind < std::size(s.twinRecord);
  const uint32_t rec = static_cast<uint32_t>(g_cams.size() / 64);
  if (rec >= kWorkerRecords)
    return ++g_st.noRecord, false;
  g_cams.resize(g_cams.size() + 64, 0.f);
  float* c = g_cams.data() + size_t{rec} * 64;
  std::memcpy(c, g_cams.data() + size_t{s.record - base.record} * 64, 64 * sizeof(float));
  c[36] = static_cast<float>(kind);
  s.twinRecord[kind] = base.record + rec;
  return true;
}
// (render1-vk93) a VIEW version's slot, kept with the version (a marker of another mapping makes its own)
uint32_t view_slot(LayerTab& tab, uint32_t vv, const Marker& m, WorkerBase base) noexcept {
  ViewAt& a = tab.viewAt[vv - 1];
  if (a.frame == g_frame && a.scale[0] == m.scale[0] && a.scale[1] == m.scale[1] && a.move[0] == m.move[0] && a.move[1] == m.move[1])
    return a.slot;
  const uint32_t s = view_make(tab.views[vv - 1], m, base);
  if (s != UINT32_MAX)
    a.frame = g_frame, a.slot = s, std::memcpy(a.scale, m.scale, 8), std::memcpy(a.move, m.move, 8);
  return s;
}
// (render1-vk119) machine i's icon class in the marker's screen (layer 0: its machines' classes less Machine0 are the screen's block)
uint32_t icon_class(const Marker& m, uint32_t i) noexcept { return m.machineClass0 - motion::Machine0 + motion::Icon0 + std::min<uint32_t>(i, 29); }
// a row's motion class and slot flags, by its tag (as the deleted engines had them): the view-fixed kinds held still, a machine's
// body its machine's, a slotted object its slot's, the rest the world's. (render1-vk119) A HUD mark naming a machine (its place
// icon: sim_rules_picture.c mark_icon) that machine's icon class: carried on its place, not turned with it, as the old build's Icon
void motion_of(uint32_t mark, const Marker& m, uint32_t& cls, uint32_t& flags) noexcept {
  const uint32_t kind = mark >> 8 & 0xFFu, low = mark & 0xFFu;
  flags = 0;
  if (kind == 8 && low != 0 && m.layer == 0)
    cls = icon_class(m, low - 1);
  else if (kind == 8 || kind == 3 || kind == 10 || kind == 13 || kind == 14)
    cls = motion::None, flags = kSlotStill;
  else if (m.layer >= 2)
    cls = motion::None;
  else if ((kind == 1 || kind == 2 || kind == 6 || kind == 7) && low >= 1 && low <= 30)  // (render1-vk141: every mark naming a machine, as imm_motion)
    cls = m.machineClass0 + (low - 1);
  else if (kind == 9 && low != 0 && m.layer == 0)
    cls = motion::Object0 + (low - 1);
  else
    cls = m.worldClass;
}
// (start-1, 2026-12-02) A NUMBER NOW ANOTHER THING's HAS NO "BEFORE": the game thread's numbers are one thread's table (cleared
// when half full) and a cut hands the shown stream to another thread's, so one number names one thing in a frame and another in
// the next. Its kept model-views were the other thing's: taken as this one's "before" they give a row another thing's place and
// turn (at a lobby race's cut: 15-70 rows in the frame the stream changed hands, a frame with no blur of its own). Forgotten with
// the thing, as an immediate row's (imm_before). The first frames where it happened are told (THE ROW BEFORE CHECK: no motion)
uint64_t g_otherFrame = 0, g_otherFrames = 0;
uint32_t g_otherRows = 0;
void another_thing_told() noexcept {
  if (g_otherRows != 0 && g_otherFrames <= 12)
    std::fprintf(stderr, "[fzr] THE ROW BEFORE CHECK: frame %llu: %u rows' numbers named another thing the frame before: no motion "
                 "for them (its place, taken as theirs, smeared them)\n", (unsigned long long)g_otherFrame, g_otherRows);
  g_otherRows = 0;
}
void another_thing(Number& n) noexcept {
  bool fresh = false;
  for (const Mv& v : n.mv)
    fresh = fresh || v.at[0] + 1 >= g_frame || v.at[1] + 1 >= g_frame;
  n.mv.clear();
  if (!fresh)
    return;
  if (g_otherFrame != g_frame)
    another_thing_told(), g_otherFrame = g_frame, ++g_otherFrames;
  ++g_otherRows;
}
// the row's number's slot, checked by its three (a first sight: the kits by their keys); null: no kit
Number* number_of(const Row& r) noexcept {
  if (r.no == 0 || r.no >= g_no.size())
    return ++g_st.noNumber, nullptr;
  Number& n = g_no[r.no];
  if (!n.known || n.key != r.key || n.mat != r.matKey || n.thing != r.thing) {
    if (n.key != r.key || n.mat != r.matKey || n.thing != r.thing)
      another_thing(n);
    forget_number(n);
    ++g_st.firstSights;
    n.key = r.key, n.mat = r.matKey, n.thing = r.thing, n.known = true;
    const auto gi = g_byKey.find(r.key);
    const auto mi = r.matKey != 0 ? g_byKey.find(r.matKey) : gi;
    if (gi != g_byKey.end() && mi != g_byKey.end())
      n.geo = gi->second, n.matKit = mi->second;
    else
      n.known = false;
  }
  return n.geo != nullptr ? &n : nullptr;
}
// the row's model-view of the true frame before (by its place and its count among this frame's rows of its number there); this
// frame's kept. (start-1, 2026-12-02) BY ITS PLACE: one number is drawn into more than one picture place in a frame when the game
// draws a machine again for a picture of its own (its drop shadow's silhouette, shadowmap.c CarShadowPreRend: once, the frame its
// record asks for it; after a lobby race's cut for every machine, app_races.c shown_shadows_again). Counted with the machine's own
// rows, that drawing was the first row of the number in its frame, and the machine's body the next frame took the silhouette's
// model-view as its "before": the anchor machine smeared, as if spun, for one picture (THE ROW BEFORE CHECK tells such frames)
uint64_t place_of(const ViewVals& v) noexcept {
  uint64_t h = 0x9E3779B97F4A7C15ull;
  for (int i = 0; i < 4; ++i) {
    uint32_t b;
    std::memcpy(&b, &v.vp[i], 4);
    h = (h ^ b) * 0xFF51AFD7ED558CCDull;
  }
  return h ^ h >> 29;
}
uint64_t g_placesFrame = 0, g_placesFrames = 0;
uint32_t g_placesRows = 0;
void places_told() noexcept {
  if (g_placesRows != 0 && g_placesFrames <= 12)
    std::fprintf(stderr, "[fzr] THE ROW BEFORE CHECK: frame %llu: %u rows of a number drawn into a second picture place (a machine's "
                 "shadow picture): each place's rows matched to its own of the frame before\n", (unsigned long long)g_placesFrame, g_placesRows);
  g_placesRows = 0;
}
const float* before_of(Number& n, const Row& r, uint64_t place) noexcept {
  if (n.countFrame != g_frame)
    n.countFrame = g_frame, n.counts.clear();
  uint32_t k = 0;
  bool found = false;
  for (auto& [p, c] : n.counts)
    if (p == place)
      k = c++, found = true;
  if (!found) {
    n.counts.emplace_back(place, 1u);
    if (n.counts.size() == 2) {  // (a second place of this number in the frame)
      if (g_placesFrame != g_frame)
        places_told(), g_placesFrame = g_frame, ++g_placesFrames;
      ++g_placesRows;
    }
  }
  Mv* v = nullptr;
  for (Mv& x : n.mv)
    if (x.place == place && x.k == k) {
      v = &x;
      break;
    }
  if (v == nullptr)
    v = &n.mv.emplace_back(), v->place = place, v->k = k;  // (growth only: a number's places are few)
  const uint32_t h = static_cast<uint32_t>(g_frame & 1u);
  std::memcpy(v->m[h], r.m0, 48), v->at[h] = g_frame;
  return v->at[h ^ 1u] == g_frame - 1 ? v->m[h ^ 1u] : r.m0;
}
uint64_t key_hash(const Key& k) noexcept {
  uint64_t h = (uint64_t{k.pipeline} << 32 | k.z) * 0x9E3779B97F4A7C15ull;
  h = (h ^ (uint64_t{k.dstAlpha} << 32 | uint64_t{k.view} << 16)) * 0xFF51AFD7ED558CCDull;
  h = (h ^ k.samplers) * 0xC4CEB9FE1A85EC53ull;
  h = (h ^ k.vertices ^ k.anchor) * 0x9E3779B97F4A7C15ull;
  return h ^ h >> 31;
}
// the key's place in the span's table: its group's, else the empty place it would take
size_t span_slot(const Key& k) noexcept {
  const size_t mask = g_spanAt.size() - 1;
  for (size_t h = key_hash(k) & mask;; h = (h + 1) & mask)
    if (g_spanStamp[h] != g_spanGen || g_groups[g_spanAt[h] - 1].k == k)
      return h;
}
void span_grow() noexcept {  // (growth only: its room kept across frames)
  const size_t n = g_spanAt.empty() ? 256 : g_spanAt.size() * 2;
  g_spanAt.assign(n, 0), g_spanStamp.assign(n, 0), g_spanGen = 1;
  for (uint32_t i = g_spanFirst; i < g_groups.size(); ++i) {
    const size_t h = span_slot(g_groups[i].k);
    g_spanAt[h] = i + 1, g_spanStamp[h] = g_spanGen;
  }
}
// a new span of opaque lists from the groups' count now (the keys before it forgotten)
void span_open() noexcept {
  g_spanFirst = static_cast<uint32_t>(g_groups.size()), g_spanN = 0;
  if (++g_spanGen == 0)
    std::fill(g_spanStamp.begin(), g_spanStamp.end(), 0u), g_spanGen = 1;
  ++g_st.spans;
}
// a list's draw into the run's groups (render1-vk98): an OPAQUE list joins the group of its key in the span (the order between opaque
// lists does not change the picture); a BLENDED one the group just before when it has its key, and it closes the span (the game's
// order holds across it); the sub-draw before in the group when it is the same list at the slot just before (one more instance)
void put_sub(const Key& k, const BatchSub& u, bool opaque, const Entry::List* l, ImmShape* imm, bool twin, uint32_t runFirst) noexcept;
void draw_put(const Entry& e, const Entry::List& L, uint32_t view, uint64_t samplers, uint32_t firstSlot, uint32_t runFirst,
              uint32_t anchor) noexcept {
  BatchSub u;
  u.count = L.l->count, u.firstIndex = L.l->first + (L.reversed ? L.l->count : 0u), u.vertexOffset = L.l->vertexOffset;
  u.firstSlot = firstSlot, u.instances = 1;
  Key k;
  k.pipeline = L.pipeline, k.z = L.z, k.dstAlpha = L.dstAlpha, k.view = view, k.samplers = samplers;
  k.vertices = vk::gxbuf::vertices_set(), k.anchor = anchor;  // (render1-vk171: the buffer's set now: it moves when the buffer grows)
  put_sub(k, u, L.opaque, &L, nullptr, false, runFirst);
}
// (render1-vk104) a sub-draw into the run's groups by its key (draw_put's rule, the immediate rows' too: never opaque)
void put_sub(const Key& k, const BatchSub& u, bool opaque, const Entry::List* l, ImmShape* imm, bool twin, uint32_t runFirst) noexcept {
  const uint32_t firstSlot = u.firstSlot;
  Group* g = nullptr;
  size_t at = 0;
  if (opaque) {
    if (2 * (g_spanN + 1) > g_spanAt.size())
      span_grow();
    at = span_slot(k);
    if (g_spanStamp[at] == g_spanGen)
      g = &g_groups[g_spanAt[at] - 1];
  } else {
    ++g_st.blended;
    if (g_groups.size() > runFirst && g_groups.back().k == k && g_groups.back().imm == imm && g_groups.back().twin == twin)
      g = &g_groups.back();
  }
  const uint32_t s = static_cast<uint32_t>(g_subs.size());
  if (g != nullptr) {
    BatchSub& b = g_subs[g->lastSub];
    if (b.count == u.count && b.firstIndex == u.firstIndex && b.vertexOffset == u.vertexOffset && b.firstSlot + b.instances == firstSlot) {
      b.instances += u.instances, ++g_st.merged;
      return;
    }
    if (g != &g_groups.back())
      g_runMoved = true, ++g_st.back;
    g_subs.push_back(u), g_subNext.push_back(UINT32_MAX);
    g_subNext[g->lastSub] = s, g->lastSub = s, ++g->nSubs;
    return;
  }
  Group n;
  n.l = l, n.imm = imm, n.twin = twin, n.k = k, n.firstSub = n.lastSub = s, n.nSubs = 1;
  g_subs.push_back(u), g_subNext.push_back(UINT32_MAX);
  g_groups.push_back(n);
  if (opaque)
    g_spanAt[at] = static_cast<uint32_t>(g_groups.size()), g_spanStamp[at] = g_spanGen, ++g_spanN;
  else
    span_open();
}
// (the run's end) each group's sub-draws made contiguous, in their order, where a list joined a group before the newest
void gather(uint32_t first, uint32_t subFirst) noexcept {
  g_subsTmp.clear();
  for (uint32_t i = first; i < g_groups.size(); ++i) {
    Group& g = g_groups[i];
    const uint32_t at = subFirst + static_cast<uint32_t>(g_subsTmp.size());
    for (uint32_t s = g.firstSub; s != UINT32_MAX; s = g_subNext[s])
      g_subsTmp.push_back(g_subs[s]);
    g.firstSub = at;
  }
  std::copy(g_subsTmp.begin(), g_subsTmp.end(), g_subs.begin() + subFirst);
}
// ---- (render1-vk104, STAGE 2 rules 3, 5, 6 and the twin: what-made-it-run.md 10.N session 2) THE IMMEDIATE ROWS DRAWN ----
// A SHAPE's ENTRY (render1-vk105: THE SHAPE IS WHAT KEYS THE FORM): made once a form key (kept for the run, found by the key's hash a
// SHAPE record names, never a row): a key of it (rec::state_of over struct_sig's inverse of the record's words), its canonical key
// (the form's: form_key canon), the form's ShaderInfo (the block's layout), its HDR HUD twin's cover; its pipelines by target layout
// (the told forms: imm_forms::find; render1-vk110: its twin's the same). What of a row's state is not its key (the key's data, its z word, its
// winding, the maps it samples, ...) is the VALUES' form part (imm_state::FormData), never the shape's
struct ImmShape {
  gx::PipelineConfig key{}, canon{};
  gx::ShaderInfo info{};
  uint64_t word = 0;
  uint32_t no = 0, cover = 0;
  bool lines = false;
  struct Vk {  // (render1-vk110: one form for the draw and its twin: the same pipeline, kept handles)
    uint64_t target = 0;
    const void* vk = nullptr;
    int state = 0;
    void* kept = nullptr;
  };
  std::vector<Vk> vk;
};
std::unordered_map<uint64_t, std::vector<std::unique_ptr<ImmShape>>> g_immShapes;
uint32_t g_immShapeN = 0;
// the counts (a frame): rows, drawn, left out by why; SHAPE / VALUES / TEX records; blocks made; twins put; at the walk: twins drawn,
// left out (no twin on the target, its form being made), the draws' pipelines being made / none
enum ImmWhy : uint32_t { WBad, WCulled, WNoShape, WNoValues, WNoView, WIndexed, WLineForm, WPrim, WEmpty, WTooMany, WNoPattern, WNoTex,
                         WTexMissing, WTexFailed, WNoSampler, WNoRecord, WNoProgram, kImmWhys };
const char* const kImmWhy[kImmWhys] = {"broken", "culled", "no shape", "values not in force", "no view", "indexed attributes (their arrays are not the row's)",
                                       "a line primitive and its form disagree", "an unknown primitive", "empty", "more vertices than the patterns hold",
                                       "no index patterns yet", "no TEX record", "a sampled map the TEX record lacks", "a texture not bound (FAILED)",
                                       "no sampler page", "no camera record", "no PROGRAM record"};
struct ImmStats {
  uint64_t rows = 0, drawn = 0, why[kImmWhys] = {}, shapes = 0, values = 0, tex = 0, blocks = 0, twinsPut = 0, hud = 0, window = 0, progs = 0;
  uint64_t subs = 0, groups = 0, pairs = 0;  // (render1-vk105; pairs: rows whose twin and draw joined the ones before) the draws the rows made (sub-draws: an indirect draw each; a row joined to the one before makes none)
} g_im;
std::atomic<uint64_t> g_immWalk[5];  // (the walk's: twins drawn, twins off (no float target), being made, no pipeline, draws drawn)
// THE INDEX PATTERNS (made once by the stream thread, models::imm_patterns: the retained index region): a primitive's triangles over
// its first kPatCap vertices (tri::emit: the GX path's own order), as drawn and turned; a row of n vertices draws the first
// tri::emit_count(prim, n) of them from its own first vertex (its record's head): no index of its own. The line / point quad
constexpr uint32_t kPatCap = 4096, kImmHead = 56;
enum : uint32_t { kPatQuads, kPatTris, kPatStrip, kPatFan, kPats };
std::atomic<uint32_t> g_pat[kPats][2] = {}, g_patLine{0};
std::atomic<bool> g_patMade{false};
ImmShape* imm_shape(uint64_t canon, const uint32_t* w) noexcept {
  auto& v = g_immShapes[canon];
  if (!v.empty())
    return v.front().get();
  auto x = std::make_unique<ImmShape>();
  {
    static uint32_t bp[272], cp[256], xf[0x1100];
    static uint8_t seen[272];
    std::memset(bp, 0, sizeof bp), std::memset(cp, 0, sizeof cp), std::memset(xf, 0, sizeof xf), std::memset(seen, 1, sizeof seen);
    imm_state::sig_file(w, bp, cp, xf);
    rec::state_of(rec::Shadow{bp, cp, xf, seen}, w[0] & 0xFFu, x->key);
  }
  x->canon = form_key::canonical(x->key);
  x->info = gx::build_shader_info(x->canon.shaderConfig, true);
  x->word = xxh3_hash(x->canon);
  x->lines = x->key.shaderConfig.lineMode != 0;
  x->cover = imm_forms::twin_cover(x->key);
  x->no = ++g_immShapeN;
  v.push_back(std::move(x));
  return v.back().get();
}
// (render1-vk105, STAGE 2 rule 7) AN IMMEDIATE ROW's MOTION: the game thread's decision (gfx_fzr_geom.c imm_motion: the kind, its
// index, no blur, flat) as this marker's class: the worker adds the marker's bases alone, it classes nothing. (render1-vk141) `cls` is the
// class its mark gives (what THE MARK CHECK reads); `moves` the class its slot is moved by in a picture between: the same, but a FLAT row
// (not drawn through a camera's view: its motion's share 0) takes no view motion, so a flat row of a view class (the world's, a machine's,
// an object's, an icon's) is held still as the true picture has it; a flat slot's class (kind 4) is a flat row's own motion
void imm_motion_of(uint32_t code, const Marker& m, uint32_t& cls, uint32_t& flags, uint32_t& moves) noexcept {
  const uint32_t kind = code & 15u, i = code >> 4 & 0xFFu;
  flags = ((code >> 12 & 1u) != 0 ? kSlotStill : 0u) | ((code >> 13 & 1u) != 0 ? kSlotFlat : 0u);
  cls = motion::None;
  if (kind == 0)
    flags |= kSlotStill;
  else if (m.layer >= 2)
    cls = motion::None;
  else if (kind == 1)
    cls = m.worldClass;
  else if (kind == 2)
    cls = m.machineClass0 + i;
  else if (kind == 3)
    cls = m.layer == 0 ? motion::Object0 + i : m.worldClass;
  else if (kind == 4)
    cls = motion::Flat0 + i;
  else if (kind == 5)
    cls = motion::Host0 + i;
  else if (kind == 6)
    cls = m.layer == 0 ? icon_class(m, i) : motion::None;
  moves = cls;
  if ((code >> 13 & 1u) != 0 && kind != 4 && kind != 5)
    moves = motion::None, flags |= kSlotStill;
}
// (render1-vk105, rule 7) AN IMMEDIATE ROW's "BEFORE": its current matrix of the true frame before, by its number (the game thread's
// row_no over its mark, material, object and thing) and its count among this frame's rows of that number, as a model row's (before_of);
// the row's own where it is new
struct ImmNo {
  uint32_t mark = 0, mat = 0, obj = 0, thing = 0;
  bool known = false;
  uint64_t countFrame = 0;
  uint32_t count = 0;
  std::vector<Mv> mv;
};
std::vector<ImmNo> g_immNo(kNumbers);
const float* imm_before(uint32_t no, uint32_t mark, uint32_t mat, uint32_t obj, uint32_t thing, const float* now) noexcept {
  if (no == 0 || no >= kNumbers)
    return now;
  ImmNo& n = g_immNo[no];
  if (!n.known || n.mark != mark || n.mat != mat || n.obj != obj || n.thing != thing)
    n = ImmNo{}, n.mark = mark, n.mat = mat, n.obj = obj, n.thing = thing, n.known = true;
  uint32_t k = 0;
  if (n.countFrame == g_frame)
    k = n.count++;
  else
    n.countFrame = g_frame, n.count = 1;
  if (k >= n.mv.size())
    n.mv.resize(k + 1);  // (growth only)
  Mv& v = n.mv[k];
  const uint32_t h = static_cast<uint32_t>(g_frame & 1u);
  std::memcpy(v.m[h], now, 48), v.at[h] = g_frame;
  return v.at[h ^ 1u] == g_frame - 1 ? v.m[h ^ 1u] : now;
}
ImmShape::Vk& imm_vk(ImmShape& s, uint64_t target) noexcept {
  for (auto& x : s.vk)
    if (x.target == target)
      return x;
  s.vk.push_back({});
  s.vk.back().target = target;
  return s.vk.back();
}
constexpr uint64_t kStorageVertices = ~0ull;  // (Key::vertices of an immediate row: the frame's storage, its set resolved at the walk)
const float kIdentity[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
// AN IMMEDIATE DRAW: an IMM row's (its head `w`, its vertices in the frame's storage) or one draw of a LIST row's kit (render1-vk116:
// its vertices in the kit's place in the vertex buffer). `cmd` / `count` its primitive | format and vertex count, `vtxAt` its first
// vertex byte in the buffer `vertices` names (kStorageVertices: the frame's storage)
void imm_draw(const Marker& m, const uint32_t* w, uint32_t cmd, uint32_t count, uint32_t vtxAt, uint64_t vertices, LayerTab& tab,
              WorkerBase base, uint32_t runFirst, uint32_t& maxClass) noexcept {
  ++g_im.rows;
  const auto out = [](ImmWhy w) { ++g_im.why[w]; };
  const uint32_t mark = w[1], material = w[3], object = w[4], flags = w[6], number = w[12];
  const uint32_t valsVer = w[10] & 0xFFFFu, vv = w[10] >> 16, sid = w[11] & 0xFFFFu, tv = w[11] >> 16;
  if (count == 0)
    return out(WBad);
  const uint32_t kind = mark >> 8 & 0xFFu;
  const bool hud = kind == 8 || kind == 10 || kind == 13 || (kind == 3 && (mark >> 16 & 0xFFu) == 0), window = (flags & 1u) != 0;
  g_im.hud += hud, g_im.window += hud && window;
  if (kind < 32 && (m.culls >> kind & 1u) != 0)
    return out(WCulled);
  ImmShape* s = sid != 0 && sid <= tab.immShape.size() ? tab.immShape[sid - 1] : nullptr;
  if (s == nullptr)
    return out(WNoShape);
  if (valsVer == 0 || valsVer != tab.valsVer)
    return out(WNoValues);
  if (vv == 0 || vv > tab.views.size() || tab.views[vv - 1] == nullptr) {
    ++g_dropLayer[layer_group(m.layer)];  // (shopfix-1: THE HELD CHECK counts it)
    held_missing(false, true, true, m.layer, 0, vv, static_cast<uint32_t>(tab.states.size()), static_cast<uint32_t>(tab.views.size()), mark);
    return out(WNoView);
  }
  const imm_state::FormData& fd = tab.form;  // (render1-vk105: the form's data in force: what of the state is not the shape)
  if ((fd.flags & imm_state::kFormCulled) != 0)
    return out(WCulled);
  if ((fd.flags & imm_state::kFormIndexed) != 0)
    return out(WIndexed);
  const uint32_t maps = fd.maps;
  const bool reversed = (fd.flags & imm_state::kFormReversed) != 0;
  const uint32_t* prog = fd.prog != 0 && fd.prog <= tab.progs.size() ? tab.progs[fd.prog - 1] : nullptr;
  if (prog == nullptr)
    return out(WNoProgram);
  const uint8_t prim = static_cast<uint8_t>(cmd & 0xF8u);
  const bool linePrim = prim == GX_LINES || prim == GX_LINESTRIP || prim == GX_POINTS;
  if (linePrim != s->lines)
    return out(WLineForm);
  if (!g_patMade.load(std::memory_order_acquire))
    return out(WNoPattern);
  uint32_t cnt = 0, firstIndex = 0, slots = 1;
  if (linePrim) {
    slots = prim == GX_LINES ? count / 2u : prim == GX_LINESTRIP ? count - 1u : count;
    if (slots == 0)
      return out(WEmpty);
    cnt = 6, firstIndex = g_patLine.load(std::memory_order_relaxed);
  } else {
    const int p = prim == tri::kQuads ? kPatQuads : prim == tri::kTriangles ? kPatTris : prim == tri::kStrip ? kPatStrip : prim == tri::kFan ? kPatFan : -1;
    if (p < 0)
      return out(WPrim);
    if (count > kPatCap)
      return out(WTooMany);
    cnt = tri::emit_count(prim, count);
    if (cnt < 3)
      return out(WEmpty);
    firstIndex = g_pat[p][reversed ? 1 : 0].load(std::memory_order_relaxed);
  }
  // THE TEXTURES (rule 5): each map the form samples, its live texture from the TEX record (the stream thread's answer) as its slot in
  // the texture table; its size and bias into the values; the page's newest sampler set
  // (render1-vk105: read once for each (TEX version, maps) in the frame; the rows after it with the same take it)
  // (a map's words in the TEX record: 14 words (render1-vk133: the 14th its texels' given id), then the answers)
  constexpr uint32_t kTexAnsAt = 4 * 14, kTexMapBytes = 4 * (14 + 6);
  LayerTab::Tex& tc = tab.texc;
  if (tc.frame != g_frame || tc.tv != tv || tc.maps != maps) {
    tc = LayerTab::Tex{};
    tc.frame = g_frame, tc.tv = tv, tc.maps = maps;
    const uint8_t* tx = tv != 0 && tv <= tab.tex.size() ? tab.tex[tv - 1] : nullptr;
    const auto fail = [&tc](ImmWhy w) { tc.why = 1u + w; };
    if (tx == nullptr) {
      fail(WNoTex);
    } else {
      std::memcpy(tc.tw, tx, 16);
      for (uint32_t mm = 0, at = 16; mm < 8 && tc.why == 0; ++mm) {
        if ((tc.tw[1] >> mm & 1u) == 0) {
          if ((maps >> mm & 1u) != 0)
            fail(WTexMissing);
          continue;
        }
        if (at + kTexMapBytes > tab.texBytes[tv - 1]) {
          fail(WBad);
          break;
        }
        if ((maps >> mm & 1u) != 0) {
          uint64_t live;
          std::memcpy(&live, tx + at + kTexAnsAt, 8);
          if (live == 0) {
            fail(WTexFailed);
            break;
          }
          tc.words[mm] = table_slot(reinterpret_cast<const kit::Live*>(static_cast<uintptr_t>(live)));
          std::memcpy(tc.sizeBias[mm], tx + at + kTexAnsAt + 8, 16);
        }
        at += kTexMapBytes;
      }
      if (tc.why == 0 && (tc.samplers = material::vk_sampler_newest(tc.tw[3])) == 0)
        fail(WNoSampler);
    }
  }
  if (tc.why != 0)
    return out(static_cast<ImmWhy>(tc.why - 1u));
  const uint32_t* tw = tc.tw;
  const uint32_t* words = tc.words;
  const auto& sizeBias = tc.sizeBias;
  const uint64_t samplers = tc.samplers;
  const uint32_t view = view_slot(tab, vv, m, base);
  if (view == UINT32_MAX)
    return out(WNoRecord);
  const ViewSlot& vw = g_views[view];
  // THE BLOCK (rule 2's values, the form's own layout: gen::block): once while the same shape, values, textures, view and tag follow
  LayerTab::Blk& b = tab.blk;
  if (b.frame != g_frame || b.s != s || b.vals != valsVer || b.tex != tv || b.view != view || b.mark != mark || b.mat != material || b.obj != object) {
    gen::Values& v = tab.vals;
    v.renderW = vw.v.vp[2], v.renderH = vw.v.vp[3], v.renderLeft = vw.v.vp[0];
    std::memcpy(v.sizeBias, sizeBias, sizeof v.sizeBias);
    rec::ident_from(mark, material, object, s->word, v.ident);
    form_key::Data& kd = v.kd;
    std::memcpy(kd.tgMtx, fd.tgMtx, 8), std::memcpy(kd.tgPost, fd.tgPost, 8);
    kd.tgNorm = fd.tgNorm, kd.fogType = fd.fogType, kd.alphaRef[0] = fd.alphaRef[0], kd.alphaRef[1] = fd.alphaRef[1];
    kd.dstAlpha = fd.dstAlpha, kd.blend = fd.blend, kd.reversed = reversed, kd.z = fd.z, kd.prog = prog;
    alignas(16) static uint8_t buf[gx::MaxUniformSize + 64];
    const uint32_t nb = gen::block(s->info, s->canon.shaderConfig, v, buf);
    const uint32_t vec4s = (nb + 15u) / 16u;
    std::memset(buf + nb, 0, 16u * vec4s - nb);
    b.at = data_take(vec4s);
    std::memcpy(g_data.data() + size_t{b.at} * 4, buf, 16u * vec4s);
    b.frame = g_frame, b.s = s, b.vals = valsVer, b.tex = tv, b.view = view, b.mark = mark, b.mat = material, b.obj = object;
    ++g_im.blocks;
  }
  // THE SLOT (one a row; a line / point row one a line or point): its data the record's head; its motion the game thread's (rule 7),
  // its model-view the row's current matrix, its "before" the same row's of the true frame before
  uint32_t cls, slotFlags, moves;
  imm_motion_of(flags >> 8, m, cls, slotFlags, moves);
  if (m.layer == 0 && (flags & 2u) == 0)
    gx::redraw::mark_check_row(mark, cls, m.machineClass0, slotFlags << 1);  // (render1-vk118: THE MARK CHECK over the rows; the host's own drawing aside)
  maxClass = std::max(maxClass, moves);
  const float* now = tab.vals.currentPnMtx < 10 ? tab.vals.pn[tab.vals.currentPnMtx] : kIdentity;
  const float* before = imm_before(number, mark, material, object, w[2], now);
  Slot sl{};
  std::memcpy(sl.mv, now, sizeof kIdentity);
  sl.motion = moves, sl.flags = slotFlags, sl.user0 = base.data + b.at, sl.user1 = 0;
  const uint32_t head[12] = {vtxAt, tab.vals.currentPnMtx, tw[2], 0, words[0], words[1], words[2], words[3],
                             words[4], words[5], words[6], words[7]};
  std::memcpy(sl.data, head, sizeof head);
  const uint32_t firstSlot = static_cast<uint32_t>(g_slots.size());
  for (uint32_t k = 0; k < slots; ++k) {
    sl.user1 = k;
    g_slots.push_back(sl);
    g_before.insert(g_before.end(), before, before + 12);
  }
  BatchSub u;
  u.count = cnt, u.instances = slots, u.firstIndex = firstIndex, u.vertexOffset = 0, u.firstSlot = base.slot + firstSlot;
  Key k;
  k.z = fd.z, k.dstAlpha = fd.dstAlpha, k.view = view, k.samplers = samplers, k.vertices = vertices;
  if (anchor_row(mark, (flags & 2u) != 0))  // (render1-vk121: the scene load's anchor, kept for its late marker; vk135: by its mark)
    k.anchor = 1, g_parkedNow = true, ++g_lt.rows;
  const size_t subsBefore = g_subs.size(), groupsBefore = g_groups.size();
  // THE TWIN (10.L): a HUD row, no WINDOW, that blends with what is under it: its twin first (the same sub-draw; its depth never written)
  if (hud && !window && s->cover != 0) {
    if (!twin_record(view, s->cover, base))
      return out(WNoRecord);
    Key t = k;
    t.pipeline = 0x80000000u | s->no << 1 | 1u, t.z = (fd.z & 1u) != 0 ? fd.z & ~4u : fd.z;
    k.pipeline = 0x80000000u | s->no << 1;
    ++g_im.twinsPut, ++g_im.drawn;
    // (render1-vk105, rule 0 for the immediate rows: CONSECUTIVE ROWS OF ONE PIPELINE ARE ONE DRAW) a row following a row of the
    // same shape, key (state, textures, view, target) and pattern, its slots next: its twin and its draw join the twin's and the draw's
    // before it (the twins' run ahead of the draws' run: a twin only clamps the picture under it to SDR white, and the draws before it
    // leave no colour past white there)
    if (g_groups.size() >= size_t{runFirst} + 2) {
      Group& gt = g_groups[g_groups.size() - 2];
      Group& gd = g_groups.back();
      if (gt.twin && !gd.twin && gt.imm == s && gd.imm == s && gt.k == t && gd.k == k) {
        BatchSub& bt = g_subs[gt.lastSub];
        BatchSub& bd = g_subs[gd.lastSub];
        const auto joins = [&u](const BatchSub& b) {
          return b.count == u.count && b.firstIndex == u.firstIndex && b.vertexOffset == u.vertexOffset && b.firstSlot + b.instances == u.firstSlot;
        };
        if (joins(bt) && joins(bd)) {
          bt.instances += u.instances, bd.instances += u.instances;
          g_st.blended += 2, g_st.merged += 2, ++g_im.pairs;
          return;
        }
      }
    }
    put_sub(t, u, false, nullptr, s, true, runFirst);
    put_sub(k, u, false, nullptr, s, false, runFirst);
    g_im.subs += g_subs.size() - subsBefore, g_im.groups += g_groups.size() - groupsBefore;
    return;
  }
  k.pipeline = 0x80000000u | s->no << 1;
  put_sub(k, u, false, nullptr, s, false, runFirst);
  ++g_im.drawn;
  g_im.subs += g_subs.size() - subsBefore, g_im.groups += g_groups.size() - groupsBefore;
}
// AN IMMEDIATE ROW (gfx_fzr_geom.c R_IMM; `rp` the record, `n` its bytes, `storeAt` its place in the frame's storage)
void imm_row(const Marker& m, const uint8_t* rp, uint32_t n, LayerTab& tab, WorkerBase base, uint32_t runFirst, uint32_t& maxClass,
             uint32_t storeAt) noexcept {
  uint32_t w[13];
  std::memcpy(w, rp + 4, sizeof w);
  const uint32_t bytes = w[9];
  if (n < kImmHead || kImmHead + bytes > n) {
    ++g_im.rows, ++g_im.why[WBad];
    return;
  }
  imm_draw(m, w, w[8] & 0xFFu, w[8] >> 16, storeAt + kImmHead, kStorageVertices, tab, base, runFirst, maxClass);
}
// (render1-vk116) A LIST ROW (gfx_fzr_geom.c R_LIST: an IMM row's head, then the list's kit): each draw of the kit (kit.hpp ListKit,
// handed over in the events) as an immediate draw under the row's state, its vertices in the kit's place in the vertex buffer
std::unordered_map<uint32_t, std::shared_ptr<const kit::ListKit>> g_lists;
std::vector<uint32_t> g_listsFreed;
struct ListStats {
  uint64_t rows = 0, draws = 0, noKit = 0, bad = 0;
} g_ls;
void list_row(const Marker& m, const uint8_t* rp, uint32_t n, LayerTab& tab, WorkerBase base, uint32_t runFirst, uint32_t& maxClass) noexcept {
  ++g_ls.rows;
  if (n < kImmHead + 4) {
    ++g_ls.bad;
    return;
  }
  uint32_t w[13], id;
  std::memcpy(w, rp + 4, sizeof w), std::memcpy(&id, rp + kImmHead, 4);
  const auto it = g_lists.find(id);
  if (it == g_lists.end()) {
    ++g_ls.noKit, ++g_drop[3], ++g_dropLayer[layer_group(m.layer)];
    return;
  }
  const uint64_t vertices = vk::gxbuf::vertices_set();
  for (const kit::ListKit::Draw& d : it->second->draws)
    imm_draw(m, w, d.cmd, d.count, d.at, vertices, tab, base, runFirst, maxClass), ++g_ls.draws;
}
void row(const Marker& m, const uint8_t* p, LayerTab& tab, WorkerBase base, uint32_t runFirst, uint32_t& maxClass) noexcept {
  ++g_st.rows;
  Row r;
  row_of(p, r);
  const uint32_t kind = r.mark >> 8 & 0xFFu;
  if (kind < 32 && (m.culls >> kind & 1u) != 0) {
    ++g_st.culled;
    return;
  }
  if ((r.flags & 4u) != 0)  // (a mesh hook's mesh: its material is the hook's: gma.cpp ports kHookFlat; another is not made)
    ++g_st.hook;
  Number* n = number_of(r);
  if (n == nullptr) {
    ++g_st.noKit, ++g_drop[0], ++g_dropLayer[layer_group(m.layer)];
    return;
  }
  const uint32_t sv = r.versions & 0xFFFFu, vv = r.versions >> 16;
  const bool noS = sv == 0 || sv > tab.states.size() || tab.states[sv - 1] == nullptr;
  const bool noV = vv == 0 || vv > tab.views.size() || tab.views[vv - 1] == nullptr;
  if (noS || noV) {
    ++g_st.noState, ++g_drop[2], ++g_dropLayer[layer_group(m.layer)];
    held_missing(noS, noV, false, m.layer, sv, vv, static_cast<uint32_t>(tab.states.size()), static_cast<uint32_t>(tab.views.size()), r.mark);
    return;
  }
  const uint32_t* state = tab.states[sv - 1];
  const uint32_t ss = tab.shapes[sv - 1], vs = tab.viewShapes[vv - 1];
  const uint32_t view = view_slot(tab, vv, m, base);
  if (view == UINT32_MAX)
    return;
  const ViewSlot& vw = g_views[view];
  const Entry* e = nullptr;
  for (const Ref& f : n->refs)
    if (f.ss == ss && f.vs == vs) {
      e = f.e;
      break;
    }
  if (e == nullptr) {
    const char* why = nullptr;
    const double t0 = g_clock ? now_ms() : 0;
    e = entry_of(r, *n->geo, *n->matKit, ss, vs, state, vw.v, &why);
    if (g_clock)
      g_frameCk.find += now_ms() - t0;
    n->refs.push_back({ss, vs, e});  // (a number's first sight under these shapes: an entry none can be made for is kept as none)
  }
  if (e == nullptr) {
    ++g_st.noEntry, ++g_drop[1], ++g_dropLayer[layer_group(m.layer)];
    return;
  }
  // the prepared records of its lists (once a STATE record and view in the frame)
  for (uint32_t d = 0; d < e->lists; ++d) {
    const Entry::List& L = e->list[d];
    if (L.prepFrame != g_frame || L.prepState != state || L.prepView != view) {
      const double t0 = g_clock ? now_ms() : 0;
      L.prepAt = take(g_prep, g_prepN, L.recVec4);
      L.prepReady = prepare(*e, L, r, state, vw.v, g_prep.data() + size_t{L.prepAt} * 4);
      L.prepFrame = g_frame, L.prepState = state, L.prepView = view;
      if (g_clock)
        g_frameCk.prepare += now_ms() - t0;
    }
    if (!L.prepReady) {
      ++g_st.hookNotReady;
      return;
    }
  }
  ++g_st.drawn;
  lesser_note(*e, r);  // (shopfix-1)
  uint32_t cls, flags;
  motion_of(r.mark, m, cls, flags);
  if (m.layer == 0)
    gx::redraw::mark_check_row(r.mark, cls, m.machineClass0, 1u | flags << 1);  // (render1-vk118: THE MARK CHECK over the rows)
  const float* before = before_of(*n, r, place_of(vw.v));
  maxClass = std::max(maxClass, cls);
  const uint64_t samplers = e->page < 64 && material::vk_sampler_newest(e->page) != 0 ? material::vk_sampler_newest(e->page) : e->samplers;
  const uint32_t anchor = anchor_row(r.mark, false) ? 1u : 0u;  // (render1-vk121: the scene load's anchor, kept for its late marker)
  if (anchor != 0)
    g_parkedNow = true, ++g_lt.rows;
  uint32_t slot = 0;
  for (uint32_t d = 0; d < e->lists; ++d) {
    const Entry::List& L = e->list[d];
    if (L.constFrame != g_frame) {  // (the entry's constant block: once a frame where the rows read it)
      L.constAt = base.data + data_take(L.constVec4);
      std::memcpy(g_data.data() + size_t{L.constAt - base.data} * 4, L.cblock.data(), L.cblock.size() * 4);
      L.constFrame = g_frame;
    }
    if (d == 0 || !e->shared) {  // (one record a row when its lists read the same)
      slot = static_cast<uint32_t>(g_slots.size());
      const uint32_t eng = data_take(kEngineVec4 + L.recVec4);
      float* ed = g_data.data() + size_t{eng} * 4;
      const uint32_t words[3] = {vw.sceneAt, L.constAt, base.data + eng + kEngineVec4};
      const uint32_t fa = vw.prevAt + 4, zero = 0;
      std::memcpy(ed + 3, &zero, 4), std::memcpy(ed + 19 * 4 + 3, &fa, 4), std::memcpy(ed + 20 * 4 + 1, words, 12);
      const float* bones[10];
      const bool stitched = (r.flags & 1u) != 0 && tab.pal != nullptr;
      const double t0 = g_clock ? now_ms() : 0;
      if (stitched)
        bones_of(r, *n->geo, tab, L.l->which >= 2, L.l->slots, bones), ++g_st.stitched;
      const double t1 = g_clock ? now_ms() : 0;
      record_row(*e, L, r, state, g_prep.data() + size_t{L.prepAt} * 4, stitched ? bones : nullptr, ed + kEngineVec4 * 4);
      if (g_clock)
        g_frameCk.palette += t1 - t0, g_frameCk.record += now_ms() - t1;
      Slot s{};
      std::memcpy(s.mv, r.m0, 48);
      s.motion = cls, s.flags = flags, s.user0 = base.data + eng, s.user1 = 0;
      g_slots.push_back(s);
      g_before.insert(g_before.end(), before, before + 12);
    }
    draw_put(*e, L, view, samplers, base.slot + slot, runFirst, anchor);
  }
}
// ==== (world-s2) THE HELD COURSE's rows (world.hpp; gfx_fzr_world.c the game thread's half) ====
// A HELD view's answer (world::evaluate) becomes rows like the game thread's (row() above takes them as it takes the run's): each
// mesh of a drawn model a row with the placement's model-view matrix, its STATE the view's template for its route with the
// per-placement words set by the game's rules (the scroll matrices and switches fn_1_5616C / fn_800749B0, the scene colour
// fn_80074C74, the scene alpha fn_80077B04), its number from the worker's own range. A queued draw waits with its bucket and its
// place among the queued nodes, and is drawn at the HELD sort point the game's walk reaches it at (fn_1_547F8's order: the farther
// bucket first; in a bucket, the later queued first).
constexpr uint32_t kWorldNumbers = 1u << 14;  // (the held rows' numbers: after the game thread's, kNumbers ..)
constexpr uint32_t kWorldVer = 0xC000;        // (the held rows' STATE versions: the game thread's stay below)
struct WorldPend {
  uint32_t bucket, S, order;
  uint32_t piece, place, model, meshFirst, meshN, one, ver, vv, mark, flags;
  float m[12];
};
struct WorldLast {  // (world-s3: a piece's last held view in the layer's frame: the other views are taken from it)
  uint64_t frame = 0;
  world::HeldView v{};
  world::Tpl tpl[64]{};
};
struct WorldTab {  // (by layer: the patched STATEs of the frame's versions in force, their storage)
  uint32_t epoch = 0, next = 0, nextView = 0;
  std::vector<std::unique_ptr<uint32_t[]>> store;
  std::unordered_map<uint64_t, uint32_t> byKey;
  std::vector<WorldPend> pend;
  uint32_t pendAt = 0, order = 0;
  bool sorted = true;
  std::unordered_map<uint32_t, WorldLast> last;  // (world-s3: by piece)
};
std::unordered_map<uint32_t, WorldTab> g_worldTabs;
struct WorldNo {
  uint64_t key, mat;
  uint32_t thing;
  bool operator==(const WorldNo& o) const noexcept { return key == o.key && mat == o.mat && thing == o.thing; }
};
struct WorldNoHash {
  size_t operator()(const WorldNo& k) const noexcept { return size_t(k.key * 0x9E3779B97F4A7C15ull ^ k.mat * 0xC2B2AE3D27D4EB4Full ^ k.thing); }
};
std::unordered_map<WorldNo, uint32_t, WorldNoHash> g_worldNo;
std::vector<world::Draw> g_worldDraws;
std::vector<uint32_t> g_worldSlot;
struct WorldStats {
  std::atomic<uint64_t> views{0}, tested{0}, shown{0}, lod{0}, drawn{0}, later{0}, rows{0}, flushed{0}, noPiece{0}, noTpl{0}, noState{0},
      pieces{0}, drops{0}, frames{0}, maskViews{0}, maskSame{0}, maskCovers{0}, groupSame{0}, badRec{0};
  // (world-s3) the other views: drawn, their placements tested / drawn and rows; left out for no view of their piece in the frame
  std::atomic<uint64_t> more{0}, moreTested{0}, moreDrawn{0}, moreRows{0}, moreNoView{0}, moreNoRoom{0};
};
WorldStats g_ws;
// (world-s3) THE REGION MASK CHECK by course (AURORA_PART_STATS: the game's own word against the renderer's from the view's inputs):
// views, the same, covering it; the placements its mask passes, the game's, and every group's (what a view with no node, covering,
// costs). By the course number (0..63), since the start
struct RegionCheck {
  std::atomic<uint64_t> views{0}, same{0}, covers{0}, minePass{0}, gamePass{0}, allPass{0};
};
RegionCheck g_rc[64];
std::atomic<uint64_t> g_rcMiss{0};  // (views where the inputs' mask missed a group the game's had: said for the first few)
uint32_t world_number(uint64_t key, uint64_t mat, uint32_t thing) noexcept {
  const WorldNo k{key, mat, thing};
  if (const auto it = g_worldNo.find(k); it != g_worldNo.end())
    return it->second;
  if (g_worldNo.size() >= kWorldNumbers)
    g_worldNo.clear();  // (the numbers named again from the start: a number's thing checked at number_of, as the game thread's table)
  const uint32_t no = kNumbers + static_cast<uint32_t>(g_worldNo.size());
  g_worldNo.emplace(k, no);
  return no;
}
// the template's STATE with the placement's words, a version of the layer's table in this frame (one per distinct words)
uint32_t world_state(LayerTab& tab, WorldTab& wt, uint32_t tplVer, const world::PieceHead& h, const world::HeldView& v,
                     const world::Place& q, float alpha) noexcept {
  if (tplVer == 0 || tplVer > tab.states.size() || tab.states[tplVer - 1] == nullptr)
    return 0;
  const uint32_t* t = tab.states[tplVer - 1];
  const uint32_t n = kStateWords + 1 + t[kStateWords];
  const uint32_t colour = (q.flags & 0x1000000u) != 0 ? v.colour : h.colDefault;
  uint32_t ab;
  std::memcpy(&ab, &alpha, 4);
  const bool scroll = (q.smask & 0x10u) != 0;
  uint64_t key = uint64_t{tplVer} * 0x9E3779B97F4A7C15ull ^ (uint64_t{colour} << 32 | ab) * 0xC2B2AE3D27D4EB4Full;
  if (scroll) {
    key ^= q.smask * 0x165667B19E3779F9ull;
    for (int i = 0; i < 8; ++i) {
      uint32_t b;
      std::memcpy(&b, &q.scroll[i], 4);
      key = (key ^ b) * 0xFF51AFD7ED558CCDull;
    }
  }
  if (const auto it = wt.byKey.find(key); it != wt.byKey.end())
    return it->second;
  auto w = std::make_unique<uint32_t[]>(n);
  std::memcpy(w.get(), t, size_t{n} * 4);
  // the scroll (fn_1_5616C: identity with u t, v t; fn_800749B0: slot 0 TEXMTX2 and its switch +0x38, slots 1..3 and theirs); a
  // placement without one: slot 0's switch off (fn_1_56018(0) clears slot 0's only)
  if (scroll) {
    const float tt = h.scrollF * v.clock;
    for (uint32_t i = 0; i < 4; ++i) {
      if ((q.smask >> i & 1u) == 0)
        continue;
      float mm[12] = {1, 0, 0, q.scroll[2 * i] * tt, 0, 1, 0, q.scroll[2 * i + 1] * tt, 0, 0, 1, 0};
      std::memcpy(w.get() + (i == 0 ? 53 : 65 + 12 * (i - 1)), mm, 48);
      w[i == 0 ? 14 : 101 + (i - 1)] = 1;
    }
  } else
    w[14] = 0;
  // the scene colour (fn_80074C74: K3 and its switch) and alpha (fn_80077B04)
  w[15] = colour, w[17] = colour != 0 ? 1u : 0u, w[26] = ab;
  if (wt.next >= 0x10000u - kWorldVer)
    return ++g_ws.noState, 0u;
  const uint32_t ver = kWorldVer + wt.next++;
  if (tab.states.size() < ver)
    tab.states.resize(ver, nullptr), tab.shapes.resize(ver, 0);
  tab.states[ver - 1] = w.get(), tab.shapes[ver - 1] = state_shape(w.get());
  wt.store.push_back(std::move(w));
  wt.byKey.emplace(key, ver);
  return ver;
}
void world_rows(const Marker& m, LayerTab& tab, WorkerBase base, uint32_t runFirst, uint32_t& maxClass, const world::Piece& p,
                const WorldPend& d) noexcept {
  const world::Model& md = p.model[d.model];
  const world::Place& q = p.place[d.place];
  const world::Mesh& f0 = p.mesh[md.firstMesh];
  const uint64_t firstKey = uint64_t{f0.keyLo} | uint64_t{f0.keyHi} << 32;
  float nrm[9] = {d.m[0], d.m[1], d.m[2], d.m[4], d.m[5], d.m[6], d.m[8], d.m[9], d.m[10]};
  uint8_t r[kRowBytes];
  for (uint32_t i = 0; i < d.meshN && d.meshFirst + i < p.mesh.size(); ++i) {
    const world::Mesh& me = p.mesh[d.meshFirst + i];
    const uint64_t key = uint64_t{me.keyLo} | uint64_t{me.keyHi} << 32, mat = d.one != 0 ? firstKey : key;
    const uint32_t flags = d.flags | (d.one != 0 ? 2u : 0u) | ((md.attrs & 1u) != 0 ? 8u : 0u);
    const uint32_t w8[8] = {d.mark, q.rec, flags, 0u, md.w[0], md.w[1], md.w[2], (d.ver & 0xFFFFu) | d.vv << 16};
    const uint32_t no = world_number(key, mat, q.rec);
    std::memcpy(r, &key, 8), std::memcpy(r + 8, &mat, 8), std::memcpy(r + 16, w8, 32), std::memcpy(r + 48, me.hdr, 16);
    std::memcpy(r + 64, d.m, 48), std::memcpy(r + 112, nrm, 36), std::memcpy(r + 148, d.m, 48), std::memcpy(r + 196, &no, 4);
    row(m, r, tab, base, runFirst, maxClass);
    ++g_ws.rows;
  }
}
// the queued draws the walk has reached: those farther (a higher bucket), and in the bucket those queued after the node
void world_flush(const Marker& m, LayerTab& tab, WorldTab& wt, WorkerBase base, uint32_t runFirst, uint32_t& maxClass, bool all,
                 uint32_t bucket, uint32_t node) noexcept {
  if (wt.pendAt >= wt.pend.size())
    return;
  if (!wt.sorted) {
    std::sort(wt.pend.begin() + wt.pendAt, wt.pend.end(), [](const WorldPend& a, const WorldPend& b) {
      return a.bucket != b.bucket ? a.bucket > b.bucket : a.S != b.S ? a.S > b.S : a.order > b.order;
    });
    wt.sorted = true;
  }
  while (wt.pendAt < wt.pend.size()) {
    const WorldPend& d = wt.pend[wt.pendAt];
    if (!all && !(d.bucket > bucket || (d.bucket == bucket && d.S > node)))
      break;
    if (const world::Piece* p = world::piece(d.piece); p != nullptr && d.model < p->model.size() && d.place < p->place.size())
      world_rows(m, tab, base, runFirst, maxClass, *p, d), ++g_ws.flushed;
    ++wt.pendAt;
  }
}
// (world-s3) ANOTHER VIEW of the held course (world.hpp HeldMore): the piece's last view in this layer's frame with its camera times
// the view's move, its own region mask (from its inputs), its level of detail as for its picture's height; its own
// VIEW record (the last view's, the lights carried into its camera, the viewport and scissor its rectangle: so its rows' "before"
// are its own place's), drawn here whole: the opaque, then the queued meshes far to near (no game node among them)
constexpr uint32_t kWorldViewVer = 0xC000;  // (its VIEW versions: the game thread's stay below)
void mx_mul(const float a[12], const float b[12], float o[12]) noexcept {
  float t[12];
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 4; ++c)
      t[4 * r + c] = a[4 * r] * b[c] + a[4 * r + 1] * b[4 + c] + a[4 * r + 2] * b[8 + c] + (c == 3 ? a[4 * r + 3] : 0.f);
  std::memcpy(o, t, sizeof t);
}
void mx_inv_rigid(const float a[12], float o[12]) noexcept {  // (rotation and place: the rotation's transpose)
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c)
      o[4 * r + c] = a[4 * c + r];
  for (int r = 0; r < 3; ++r)
    o[4 * r + 3] = -(o[4 * r] * a[3] + o[4 * r + 1] * a[7] + o[4 * r + 2] * a[11]);
}
float fl_of(uint32_t w) noexcept {
  float f;
  std::memcpy(&f, &w, 4);
  return f;
}
uint32_t word_of(float f) noexcept {
  uint32_t w;
  std::memcpy(&w, &f, 4);
  return w;
}
// (world-s4) the VIEW record vv0 of the game's view as another view sees it: its lights carried into that view's camera, its viewport
// and scissor the view's rectangle (the held course's view and each machines' view: the machines' light set is its own VIEW)
uint32_t more_view(LayerTab& tab, WorldTab& wt, const WorldLast& l, const world::HeldMore& mo, uint32_t vv0) noexcept {
  if (vv0 == 0 || vv0 > tab.views.size() || tab.views[vv0 - 1] == nullptr || wt.nextView >= 0x10000u - kWorldViewVer)
    return 0;
  auto w = std::make_unique<uint32_t[]>(kViewWords);
  std::memcpy(w.get(), tab.views[vv0 - 1], kViewWords * 4);
  bool moved = false;
  for (int k = 0; k < 12; ++k)
    moved = moved || mo.move[k] != (k % 5 == 0 ? 1.f : 0.f);
  if (moved) {  // the lights (the XF memory in the last view's space) carried into the view's: K = B move B^-1
    float bi[12], k[12];
    mx_inv_rigid(l.v.mtxB, bi);
    mx_mul(l.v.mtxB, mo.move, k), mx_mul(k, bi, k);
    for (uint32_t i = 0; i < 8; ++i) {
      uint32_t* L = w.get() + 17 + 16 * i;
      const float p[3] = {fl_of(L[10]), fl_of(L[11]), fl_of(L[12])}, d[3] = {fl_of(L[13]), fl_of(L[14]), fl_of(L[15])};
      for (int r = 0; r < 3; ++r) {
        L[10 + r] = word_of(k[4 * r] * p[0] + k[4 * r + 1] * p[1] + k[4 * r + 2] * p[2] + k[4 * r + 3]);
        L[13 + r] = word_of(k[4 * r] * d[0] + k[4 * r + 1] * d[1] + k[4 * r + 2] * d[2]);
      }
    }
  }
  if ((mo.flags & world::kMoreRect) != 0) {  // its rectangle: the viewport (7..10) and the scissor (15, 16: the SU words, 342 in)
    const float x = std::round(mo.rect[0]), y = std::round(mo.rect[1]), rw = std::round(mo.rect[2]), rh = std::round(mo.rect[3]);
    w[7] = word_of(x), w[8] = word_of(y), w[9] = word_of(rw), w[10] = word_of(rh);
    const uint32_t keep = ~(0x7FFu << 12 | 0x7FFu);
    const auto su = [](float v) { return static_cast<uint32_t>(std::max(0.f, v) + 342.f) & 0x7FFu; };
    w[15] = (w[15] & keep) | su(x) << 12 | su(y), w[16] = (w[16] & keep) | su(x + rw - 1.f) << 12 | su(y + rh - 1.f);
  }
  const uint32_t ver = kWorldViewVer + wt.nextView++;
  if (tab.views.size() < ver)
    tab.views.resize(ver, nullptr), tab.viewShapes.resize(ver, 0);
  if (tab.viewAt.size() < ver)
    tab.viewAt.resize(ver);
  tab.views[ver - 1] = w.get(), tab.viewShapes[ver - 1] = view_shape(w.get()), tab.viewAt[ver - 1].frame = 0;
  wt.store.push_back(std::move(w));
  return ver;
}
// ==== (world-s4) THE MACHINES FOR ANY VIEW: a pose's rows kept (gfx_fzr_world.c "THE MACHINES FOR ANY VIEW") ====
// The rows between a POSE and its end are machine `seat`'s at a level of detail, in the game's view's space, as the game posed them; a
// pose the game's view draws too is drawn as it comes (the stream unchanged), one only another view needs is kept and not drawn. Kept
// for the worker's frame by (layer, seat, detail), with a stitched row's palette; another view that names the machine draws its rows
// through its own camera (K = B move B^-1 on the matrices, its own VIEW record: world_more).
struct PoseRows {
  uint64_t frame = 0;
  std::vector<uint8_t> rows;      // (kRowBytes each)
  std::vector<uint32_t> palAt;    // (by row: its palette's place in pal, UINT32_MAX none)
  std::vector<float> pal;         // (the palettes the stitched rows read, 12 floats a bone)
  std::vector<uint32_t> palCount;
};
struct PoseNow {
  bool on = false, main = true;
  uint32_t layer = 0;
  PoseRows* rows = nullptr;
  const float* palSeen = nullptr;  // (the palette last kept for this pose)
  uint32_t palKept = UINT32_MAX;
};
std::unordered_map<uint64_t, PoseRows> g_poses;
PoseNow g_poseNow;
struct MachineStats {
  std::atomic<uint64_t> poses{0}, kept{0}, keptOnly{0}, rows{0}, rowsOnly{0}, immOnly{0}, immIn{0}, drawnViews{0}, drawnRows{0}, noRows{0};
};
MachineStats g_mach;
inline uint64_t pose_key(uint32_t layer, uint32_t seat, uint32_t lod) noexcept { return uint64_t{layer} << 32 | uint64_t{seat} << 8 | lod; }
void pose_open(uint32_t layer, const world::HeldPose& e, bool open) noexcept {
  g_poseNow.on = false, g_poseNow.rows = nullptr;
  if (!open || e.seat > 255 || e.lod > 5)
    return;
  PoseRows& r = g_poses[pose_key(layer, e.seat, e.lod)];
  if (r.frame != g_frame)
    r.frame = g_frame, r.rows.clear(), r.palAt.clear(), r.pal.clear(), r.palCount.clear();
  g_poseNow.on = true, g_poseNow.main = (e.flags & world::kPoseMain) != 0, g_poseNow.layer = layer, g_poseNow.rows = &r;
  g_poseNow.palSeen = nullptr, g_poseNow.palKept = UINT32_MAX;
  ++g_mach.poses;
  g_poseNow.main ? ++g_mach.kept : ++g_mach.keptOnly;
}
// a row inside a pose: kept; false when it is not to be drawn in the game's view
bool pose_row(const Marker& m, const uint8_t* q, const LayerTab& tab) noexcept {
  if (!g_poseNow.on || g_poseNow.rows == nullptr || m.layer != g_poseNow.layer)
    return true;
  PoseRows& r = *g_poseNow.rows;
  r.rows.insert(r.rows.end(), q, q + kRowBytes);
  uint32_t flags;
  std::memcpy(&flags, q + 24, 4);
  uint32_t at = UINT32_MAX;
  if ((flags & 1u) != 0 && tab.pal != nullptr) {  // (a stitched row: the palette in force kept with it, once while it stands)
    if (g_poseNow.palSeen != tab.pal) {
      g_poseNow.palSeen = tab.pal, g_poseNow.palKept = static_cast<uint32_t>(r.palCount.size());
      r.palCount.push_back(static_cast<uint32_t>(r.pal.size())), r.palCount.push_back(tab.palCount);
      r.pal.insert(r.pal.end(), tab.pal, tab.pal + 12u * tab.palCount);
    }
    at = g_poseNow.palKept;
  }
  r.palAt.push_back(at);
  ++g_mach.rows;
  if (!g_poseNow.main)
    ++g_mach.rowsOnly;
  return g_poseNow.main;
}
void mx_mul3(const float a[12], const float n[9], float o[9]) noexcept {  // (a's rotation times a 3x3)
  float t[9];
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c)
      t[3 * r + c] = a[4 * r] * n[c] + a[4 * r + 1] * n[3 + c] + a[4 * r + 2] * n[6 + c];
  std::memcpy(o, t, sizeof t);
}
// the machines another view sees: each named pose's rows through the view's camera (K on matrix 0, its normal matrix, mtxA and the
// palette), its VIEW record the game's view's carried (more_view, once a source version), never the scene load's anchor kept aside
void more_machines(const Marker& m, LayerTab& tab, WorldTab& wt, WorkerBase base, uint32_t runFirst, uint32_t& maxClass, const WorldLast& l,
                   const world::HeldMore& mo, const uint32_t* mach) noexcept {
  if (mo.nMach == 0)
    return;
  float bi[12], K[12];
  mx_inv_rigid(l.v.mtxB, bi);
  mx_mul(l.v.mtxB, mo.move, K), mx_mul(K, bi, K);
  std::unordered_map<uint32_t, uint32_t> vvs;  // (a source VIEW version -> its version for this view)
  std::vector<float> pal;
  const float* palKeep = tab.pal;
  const uint32_t palCountKeep = tab.palCount;
  const bool parkKeep = g_layerRun;
  g_layerRun = false;
  for (uint32_t k = 0; k < mo.nMach; ++k) {
    const uint32_t seat = mach[k] & 0xFFu, lod = mach[k] >> 8 & 0xFFu;
    const auto it = g_poses.find(pose_key(m.layer, seat, lod));
    if (it == g_poses.end() || it->second.frame != g_frame || it->second.rows.empty()) {
      ++g_mach.noRows;
      continue;
    }
    const PoseRows& pr = it->second;
    ++g_mach.drawnViews;
    uint32_t palDone = UINT32_MAX;
    for (size_t i = 0; i * kRowBytes < pr.rows.size(); ++i) {
      uint8_t r[kRowBytes];
      std::memcpy(r, pr.rows.data() + i * kRowBytes, kRowBytes);
      uint32_t versions;
      std::memcpy(&versions, r + 44, 4);
      const uint32_t vv0 = versions >> 16;
      uint32_t vv;
      if (const auto f = vvs.find(vv0); f != vvs.end())
        vv = f->second;
      else
        vv = more_view(tab, wt, l, mo, vv0), vvs.emplace(vv0, vv);
      if (vv == 0)
        continue;
      versions = (versions & 0xFFFFu) | vv << 16;
      std::memcpy(r + 44, &versions, 4);
      float m0[12], nrm[9], ma[12];
      std::memcpy(m0, r + 64, 48), std::memcpy(nrm, r + 112, 36), std::memcpy(ma, r + 148, 48);
      mx_mul(K, m0, m0), mx_mul3(K, nrm, nrm), mx_mul(K, ma, ma);
      std::memcpy(r + 64, m0, 48), std::memcpy(r + 112, nrm, 36), std::memcpy(r + 148, ma, 48);
      const uint32_t at = pr.palAt[i];
      if (at != UINT32_MAX && at + 1 < pr.palCount.size()) {
        if (palDone != at) {
          const uint32_t from = pr.palCount[at], count = pr.palCount[at + 1];
          pal.assign(pr.pal.begin() + from, pr.pal.begin() + from + 12u * count);
          for (uint32_t b = 0; b < count; ++b)
            mx_mul(K, pal.data() + 12u * b, pal.data() + 12u * b);
          palDone = at;
        }
        tab.pal = pal.data(), tab.palCount = static_cast<uint32_t>(pal.size() / 12);
      }
      row(m, r, tab, base, runFirst, maxClass);
      ++g_mach.drawnRows;
    }
  }
  tab.pal = palKeep, tab.palCount = palCountKeep, g_layerRun = parkKeep;
}
void world_more(const Marker& m, LayerTab& tab, WorldTab& wt, WorkerBase base, uint32_t runFirst, uint32_t& maxClass,
                const world::HeldMore& mo, const uint32_t* mach) noexcept {
  const auto it = wt.last.find(mo.id);
  world::Piece* p = world::piece(mo.id);
  if (it == wt.last.end() || it->second.frame != g_frame || p == nullptr)
    return void(++g_ws.moreNoView);
  const WorldLast& l = it->second;
  world::HeldView v = l.v;
  mx_mul(l.v.mtxB, mo.move, v.mtxB);
  v.tan = l.v.tan * (mo.lod > 0.f ? mo.lod : 1.f);
  float eye[3];
  for (int c = 0; c < 3; ++c)
    eye[c] = -(v.mtxB[c] * v.mtxB[3] + v.mtxB[4 + c] * v.mtxB[7] + v.mtxB[8 + c] * v.mtxB[11]);
  v.mask = world::region_mask(*p, mo.region, eye, v.venue, v.course);
  const uint32_t vv = more_view(tab, wt, l, mo, l.v.viewVer);
  if (vv == 0)
    return void(++g_ws.moreNoRoom);
  world::Counts c;
  g_worldDraws.clear();
  world::evaluate(*p, world::ViewIn{&v, l.tpl, v.mask}, g_worldDraws, c);
  ++g_ws.more, g_ws.moreTested += c.tested, g_ws.moreDrawn += c.drawn;
  const uint64_t rows0 = g_ws.rows.load();
  std::vector<WorldPend>& later = wt.pend;  // (the frame's queue is spent: the sorted pass has ended before any other view)
  const size_t first = later.size();
  for (const world::Draw& d : g_worldDraws) {
    WorldPend e{};
    e.piece = mo.id, e.place = d.place, e.model = d.model, e.meshFirst = d.meshFirst, e.meshN = d.meshN, e.one = d.one;
    e.ver = world_state(tab, wt, l.tpl[d.tpl].ver, p->h, v, p->place[d.place], d.alpha);
    e.vv = vv, e.flags = v.rowFlags & 4u, e.mark = v.mark;
    std::memcpy(e.m, d.m, sizeof e.m);
    if (e.ver == 0)
      continue;
    if (d.later == 0)
      world_rows(m, tab, base, runFirst, maxClass, *p, e);
    else
      e.bucket = d.bucket, e.order = wt.order++, later.push_back(e);
  }
  more_machines(m, tab, wt, base, runFirst, maxClass, l, mo, mach);  // (world-s4: after the course's opaque, as CarDisp's before the walk)
  std::sort(later.begin() + first, later.end(), [](const WorldPend& a, const WorldPend& b) {
    return a.bucket != b.bucket ? a.bucket > b.bucket : a.order > b.order;
  });
  for (size_t k = first; k < later.size(); ++k)
    world_rows(m, tab, base, runFirst, maxClass, *p, later[k]);
  later.resize(first);
  g_ws.moreRows += g_ws.rows.load() - rows0;
}
void world_record(const Marker& m, uint8_t kind, const uint8_t* q, uint32_t body, LayerTab& tab, WorkerBase base, uint32_t runFirst,
                  uint32_t& maxClass) noexcept {
  WorldTab& wt = g_worldTabs[m.layer];
  if (kind == world::kPiece) {
    const bool ok = world::add(q, body);
    ok ? ++g_ws.pieces : ++g_ws.badRec;
    uint32_t id = 0;
    if (body >= 8)
      std::memcpy(&id, q + 4, 4);
    if (world::Piece* p = ok ? world::piece(id) : nullptr; p != nullptr && p->seen == 0)
      p->seen = g_frame;  // (a new piece: its age from now)
    static uint32_t s_saidId = 0;  // (each piece's first telling said: the layer it came in)
    if (id != s_saidId || !ok) {
      s_saidId = id;
      std::fprintf(stderr, "[fzr] (world-s2) piece %u told in layer %u at worker frame %llu: %s (%u bytes); pieces held %u\n", id, m.layer,
                   (unsigned long long)g_frame, ok ? "held" : "REFUSED", body, world::count());
    }
    return;
  }
  if (kind == world::kDrop) {
    uint32_t id;
    if (body >= 4)
      std::memcpy(&id, q, 4), world::drop(id), ++g_ws.drops;
    return;
  }
  if (kind == world::kFrame) {
    world::frame(q, body) ? ++g_ws.frames : ++g_ws.badRec;
    return;
  }
  uint32_t sub = 0;
  if (body >= 4)
    std::memcpy(&sub, q, 4);
  if (sub == world::kSort && body >= sizeof(world::HeldSort)) {
    world::HeldSort s;
    std::memcpy(&s, q, sizeof s);
    world_flush(m, tab, wt, base, runFirst, maxClass, false, s.bucket, s.node);
    return;
  }
  if (sub == world::kEnd) {
    world_flush(m, tab, wt, base, runFirst, maxClass, true, 0, 0);
    return;
  }
  if (sub == world::kMore && body >= sizeof(world::HeldMore)) {
    world::HeldMore mo;
    std::memcpy(&mo, q, sizeof mo);
    if (mo.nMach > 64 || body < sizeof mo + 4ull * mo.nMach)
      return void(++g_ws.badRec);
    world_more(m, tab, wt, base, runFirst, maxClass, mo, reinterpret_cast<const uint32_t*>(q + sizeof mo));
    return;
  }
  if ((sub == world::kPose || sub == world::kPoseEnd) && body >= sizeof(world::HeldPose)) {  // (world-s4) a machine's pose kept
    world::HeldPose e;
    std::memcpy(&e, q, sizeof e);
    pose_open(m.layer, e, sub == world::kPose);
    return;
  }
  if (sub != world::kView || body < sizeof(world::HeldView))
    return;
  world::HeldView v;
  std::memcpy(&v, q, sizeof v);
  const size_t need = sizeof v + size_t{v.nTpl} * sizeof(world::Tpl) + size_t{v.nSlot} * sizeof(world::Slot) + size_t{v.nS} * sizeof(world::SRun) +
                      size_t{v.nHook} * sizeof(world::HookKey);
  if (need > body || v.nTpl > 64)
    return void(++g_ws.badRec);
  world::Piece* p = world::piece(v.id);
  ++g_ws.views;
  if (p == nullptr) {
    static uint32_t s_saidNo = 0;  // (a view naming a piece not held: said once a piece)
    if (v.id != s_saidNo)
      s_saidNo = v.id, std::fprintf(stderr, "[fzr] (world-s2) a view in layer %u at worker frame %llu names piece %u, NOT HELD (pieces held %u)\n",
                                     m.layer, (unsigned long long)g_frame, v.id, world::count());
    return void(++g_ws.noPiece);
  }
  p->seen = g_frame;
  world::Tpl tpl[64];
  std::memcpy(tpl, q + sizeof v, v.nTpl * sizeof(world::Tpl));
  {
    WorldLast& l = wt.last[v.id];
    l.frame = g_frame, l.v = v;
    std::memcpy(l.tpl, tpl, v.nTpl * sizeof(world::Tpl));
  }
  const uint8_t* at = q + sizeof v + v.nTpl * sizeof(world::Tpl);
  g_worldSlot.assign(p->place.size(), 0u);
  for (uint32_t k = 0; k < v.nSlot; ++k, at += sizeof(world::Slot)) {
    world::Slot s;
    std::memcpy(&s, at, sizeof s);
    if (s.ix < g_worldSlot.size())
      g_worldSlot[s.ix] = s.slot;
  }
  const uint8_t* runs = at;
  if (g_clock) {  // (world-s3, AURORA_PART_STATS) the region mask worked out from the data on this view's inputs (the game's, as
     // fn_1_9C724 used them), against the game's word; and what every group (a view with no node: covering) passes against it
    float eye[3];
    for (int c = 0; c < 3; ++c)
      eye[c] = -(v.mtxB[c] * v.mtxB[3] + v.mtxB[4 + c] * v.mtxB[7] + v.mtxB[8 + c] * v.mtxB[11]);
    const uint32_t mine = world::region_mask(*p, v.region, eye, v.venue, v.course);
    RegionCheck& rc = g_rc[v.course & 63u];
    ++rc.views, ++g_ws.maskViews;
    if (mine == v.mask)
      ++rc.same, ++g_ws.maskSame;
    if ((mine & v.mask) == v.mask)
      ++rc.covers, ++g_ws.maskCovers;
    else if (g_rcMiss.fetch_add(1) < 8) {
      std::fprintf(stderr, "[fzr] (world-s3) THE REGION MASK missed: course %u, worker frame %llu: the game's %08x, the inputs' %08x (mode %u, "
                   "node %d, held %08x)\n", v.course, (unsigned long long)g_frame, v.mask, mine, v.region.mode, v.region.index, v.region.group);
    }
    uint64_t pp = 0, gp = 0, ap = 0;
    for (const world::Place& q : p->place)
      pp += (q.groups & mine) != 0, gp += (q.groups & v.mask) != 0, ap += (q.groups & 0x7FFFFFFFu) != 0;
    rc.minePass += pp, rc.gamePass += gp, rc.allPass += ap;
  }
  const world::ViewIn in{&v, tpl, v.mask};
  world::Counts c;
  g_worldDraws.clear();
  world::evaluate(*p, in, g_worldDraws, c);
  g_ws.tested += c.tested, g_ws.shown += c.shown, g_ws.lod += c.lod, g_ws.drawn += c.drawn, g_ws.later += c.later, g_ws.noTpl += c.noTpl;
  uint32_t runK = 0, S = 0;
  auto run_at = [&](uint32_t k) {  // (the draws come in the placements' order: the runs walked once)
    while (runK < v.nS) {
      world::SRun r;
      std::memcpy(&r, runs + size_t{runK} * sizeof r, sizeof r);
      if (r.ix > k)
        break;
      S = r.S, ++runK;
    }
    return S;
  };
  const uint64_t kit0 = g_st.noKit, state0 = g_st.noState, entry0 = g_st.noEntry, rows0 = g_ws.rows.load(), culled0 = g_st.culled;
  uint32_t noVer = 0;
  for (const world::Draw& d : g_worldDraws) {
    const world::Place& q = p->place[d.place];
    WorldPend e{};
    e.piece = v.id, e.place = d.place, e.model = d.model, e.meshFirst = d.meshFirst, e.meshN = d.meshN, e.one = d.one;
    e.ver = world_state(tab, wt, tpl[d.tpl].ver, p->h, v, q, d.alpha);
    e.vv = v.viewVer, e.flags = v.rowFlags & 4u;
    e.mark = g_worldSlot[d.place] != 0 ? (9u << 8 | g_worldSlot[d.place]) : v.mark;
    std::memcpy(e.m, d.m, sizeof e.m);
    if (e.ver == 0) {
      ++noVer;
      continue;
    }
    if (d.later == 0) {
      world_rows(m, tab, base, runFirst, maxClass, *p, e);
      continue;
    }
    e.bucket = d.bucket, e.S = run_at(d.place), e.order = wt.order++;
    wt.pend.push_back(e), wt.sorted = false;
  }
  if (++p->views <= 3)  // (a piece's first views: what a scene load's first pictures drew)
    std::fprintf(stderr, "[fzr] (world-s2) piece %u's view %u (worker frame %llu): placements %u tested, %u shown, %u with a model, %u draws "
                 "(%u queued); rows now %llu; left out: no template %u, no STATE %u; the rows' no kit %llu, no state %llu, no entry %llu, "
                 "culled %llu; templates %u, mask %08x\n", v.id, p->views, (unsigned long long)g_frame, c.tested, c.shown, c.lod, c.drawn,
                 c.later, (unsigned long long)(g_ws.rows.load() - rows0), c.noTpl, noVer, (unsigned long long)(g_st.noKit - kit0),
                 (unsigned long long)(g_st.noState - state0), (unsigned long long)(g_st.noEntry - entry0),
                 (unsigned long long)(g_st.culled - culled0), v.nTpl, v.mask);
}
void world_epoch(uint32_t layer) noexcept {  // (a game frame's first STATE: the layer's versions start again)
  WorldTab& wt = g_worldTabs[layer];
  wt.store.clear(), wt.byKey.clear(), wt.next = 0, wt.nextView = 0, ++wt.epoch;
}
void world_frame() noexcept {  // (the worker's frame: the queued draws no walk reached are left, as the game's queue is)
  for (auto& [layer, wt] : g_worldTabs)
    wt.pend.clear(), wt.pendAt = 0, wt.sorted = true;
  g_poseNow = PoseNow{};  // (world-s4: a pose never ends past its frame)
}
void run(const Marker& m, const uint8_t* p, uint32_t size, WorkerBase base, uint32_t& maxClass) noexcept {
  LayerTab& tab = g_tabs[m.layer];
  const uint32_t first = static_cast<uint32_t>(g_groups.size()), subFirst = static_cast<uint32_t>(g_subs.size());
  span_open(), g_runMoved = false;
  g_layerRun = g_late.on && m.layer == g_late.layer, g_parkRun = g_layerRun && g_passParks, g_parkedNow = false;  // (render1-vk121)
  const uint32_t* tail = nullptr;
  uint32_t tailN = 0;
  const uint32_t records = run_tail(p, size, tail, tailN);
  for (uint32_t at = 0; at + 4 <= records;) {
    uint16_t n16;
    std::memcpy(&n16, p + at + 2, 2);
    uint32_t n = n16;
    if (n == 0 && at + 8 <= records)  // (render1-vk102, STAGE 2: a large record, the immediate row IMM 5: its u32 size at +4)
      std::memcpy(&n, p + at + 4, 4);
    if (n < 4 || at + n > records) {
      ++g_st.bad;
      break;
    }
    const uint8_t kind = p[at];
    const uint8_t* q = p + at + 4;
    const uint32_t body = n - 4u;
    if ((kind == kState || kind == kView) && body >= 4) {
      uint32_t ver;
      std::memcpy(&ver, q, 4);
      // (a game frame's first STATE: the STATEs' versions start again; its first VIEW: the VIEWs'. shopfix-1: EACH TABLE AT ITS OWN
      // FIRST RECORD. Since render1-vk102 an immediate row writes the VIEW in force too, so a frame may open with a VIEW 1 (the 2D
      // the game draws first) and its first model's STATE 1 follow under the same view, its row naming that VIEW 1: the first STATE
      // cleared the VIEWs then, and every model row of such a frame was dropped ("no state": the Classic shop's machines, the
      // Garage's machine page) and every immediate row after it too ("no view"). The held course's own VIEWs (kWorldViewVer and
      // up) live in its store, which the first STATE lets go (world_epoch): they go with it)
      if (kind == kState && ver == 1) {
        tab.states.clear(), tab.shapes.clear(), tab.pal = nullptr, tab.palCount = 0, world_epoch(m.layer);
        if (tab.views.size() >= kWorldViewVer)
          tab.views.resize(kWorldViewVer - 1), tab.viewShapes.resize(kWorldViewVer - 1);
      }
      if (kind == kView && ver == 1)
        tab.views.clear(), tab.viewShapes.clear();
      if (ver != 0 && body >= 4 + 4 * (kind == kState ? kStateWords + 1 : kViewWords) &&
          (kind != kState || body >= 4 + 4 * (kStateWords + 1 + reinterpret_cast<const uint32_t*>(q + 4)[kStateWords]))) {
        const uint32_t* w = reinterpret_cast<const uint32_t*>(q + 4);
        if (kind == kState) {
          if (tab.states.size() < ver)
            tab.states.resize(ver, nullptr), tab.shapes.resize(ver, 0);
          tab.states[ver - 1] = w, tab.shapes[ver - 1] = state_shape(w);
        } else {
          if (tab.views.size() < ver)
            tab.views.resize(ver, nullptr), tab.viewShapes.resize(ver, 0), tab.viewAt.resize(std::max<size_t>(tab.viewAt.size(), ver));
          tab.views[ver - 1] = w, tab.viewShapes[ver - 1] = view_shape(w), tab.viewAt[ver - 1].frame = 0;
        }
      }
    } else if (kind == kPalette && body >= 4) {
      uint32_t count;
      std::memcpy(&count, q, 4);
      if (body >= 4 + 48ull * count)
        tab.pal = reinterpret_cast<const float*>(q + 4), tab.palCount = count;
    } else if (kind == kRow && body >= kRowBytes) {
      if (pose_row(m, q, tab))  // (world-s4: a row of a machine's pose kept; one only another view needs is not drawn here)
        row(m, q, tab, base, first, maxClass);
    } else if (kind >= world::kHeld && kind <= world::kFrame && n16 == 0 && body >= 4) {  // (world-s2: the held course's records, large)
      world_record(m, kind, q + 4, body - 4, tab, base, first, maxClass);
    } else if ((kind == kImm || kind == kList) && g_poseNow.on && m.layer == g_poseNow.layer && !g_poseNow.main) {
      ++g_mach.immOnly;  // (world-s4: an immediate draw inside a pose only another view needs: not drawn here, not kept: counted)
    } else if (kind == kImm) {
      if (g_poseNow.on && m.layer == g_poseNow.layer)
        ++g_mach.immIn;  // (world-s4: an immediate draw inside a pose: drawn in the game's view, not in another: counted)
      const double t0 = g_clock ? now_ms() : 0;
      imm_row(m, p + at, n, tab, base, first, maxClass, m.at + at);
      if (g_clock)
        g_frameCk.imm += now_ms() - t0;
    } else if (kind == kList) {
      if (g_poseNow.on && m.layer == g_poseNow.layer)
        ++g_mach.immIn;
      const double t0 = g_clock ? now_ms() : 0;
      list_row(m, p + at, n, tab, base, first, maxClass);
      if (g_clock)
        g_frameCk.imm += now_ms() - t0;
    } else if (kind == kShape && body >= 12 + 4 * imm_state::kSigWords) {
      uint32_t id;
      std::memcpy(&id, q, 4);
      if (id == 1)
        tab.immShape.clear();
      if (id != 0) {
        if (tab.immShape.size() < id)
          tab.immShape.resize(id, nullptr);
        uint64_t canon;
        std::memcpy(&canon, q + 4, 8);
        uint32_t sw[imm_state::kSigWords];
        std::memcpy(sw, q + 12, sizeof sw);
        const double t0 = g_clock ? now_ms() : 0;
        tab.immShape[id - 1] = imm_shape(canon, sw);
        if (g_clock)
          g_frameCk.imm += now_ms() - t0;
      }
      ++g_im.shapes;
    } else if (kind == kProgram && body >= 4 + 4 * imm_state::kProgWords) {
      uint32_t id;
      std::memcpy(&id, q, 4);
      if (id == 1)
        tab.progs.clear();
      if (id != 0) {
        if (tab.progs.size() < id)
          tab.progs.resize(id, nullptr);
        tab.progs[id - 1] = reinterpret_cast<const uint32_t*>(q + 4);
      }
      ++g_im.progs;
    } else if (kind == kValues && body >= 12) {
      uint32_t ver;
      std::memcpy(&ver, q, 4);
      const double t0 = g_clock ? now_ms() : 0;
      if (imm_state::values_apply(q, body, tab.vals, tab.form))
        tab.valsVer = ver;
      if (g_clock)
        g_frameCk.imm += now_ms() - t0;
      ++g_im.values;
    } else if (kind == kTex && body >= 16) {
      uint32_t ver;
      std::memcpy(&ver, q, 4);
      if (ver == 1)
        tab.tex.clear(), tab.texBytes.clear();
      if (ver != 0) {
        if (tab.tex.size() < ver)
          tab.tex.resize(ver, nullptr), tab.texBytes.resize(ver, 0);
        tab.tex[ver - 1] = q, tab.texBytes[ver - 1] = body;
      }
      ++g_im.tex;
    }
    at += n;
  }
  if (g_runMoved)
    gather(first, subFirst);
  if (g_parkedNow) {  // (render1-vk121) the anchor's draws out of the run, in their order, for the late marker (their sub-draws stay)
    uint32_t keep = first;
    for (uint32_t i = first; i < g_groups.size(); ++i)
      if (g_groups[i].k.anchor != 0)
        g_parked.push_back(g_groups[i]);
      else
        g_groups[keep++] = g_groups[i];
    g_groups.resize(keep);
  }
  g_layerRun = g_parkRun = g_parkedNow = false;
  g_markers.push_back({m.id, first, static_cast<uint32_t>(g_groups.size()) - first});
  g_st.draws += g_groups.size() - first;
}
void index_markers() noexcept {
  size_t cap = 64;
  while (cap < g_markers.size() * 2)
    cap *= 2;
  if (g_markerIndex.size() < cap)
    g_markerIndex.resize(cap);
  std::fill(g_markerIndex.begin(), g_markerIndex.end(), 0u);
  const size_t mask = g_markerIndex.size() - 1;
  for (uint32_t i = 0; i < g_markers.size(); ++i)
    for (size_t h = (g_markers[i].id * 0x9E3779B1u) & mask;; h = (h + 1) & mask)
      if (g_markerIndex[h] == 0) {
        g_markerIndex[h] = i + 1;
        break;
      }
}
const MarkerAt* marker_at(uint32_t id) noexcept {
  if (g_markerIndex.empty())
    return nullptr;
  const size_t mask = g_markerIndex.size() - 1;
  for (size_t h = (id * 0x9E3779B1u) & mask;; h = (h + 1) & mask) {
    const uint32_t i = g_markerIndex[h];
    if (i == 0)
      return nullptr;
    if (g_markers[i - 1].id == id)
      return &g_markers[i - 1];
  }
}
}  // namespace

// (render1-vk104; the stream thread, models.hpp) THE IMMEDIATE ROWS' INDEX PATTERNS into the retained index region, once
void imm_patterns() noexcept {
  if (g_patMade.load(std::memory_order_acquire))
    return;
  static std::vector<uint16_t> idx;
  static uint32_t at[kPats][2], line = 0;
  if (idx.empty()) {
    static const uint8_t prims[kPats] = {tri::kQuads, tri::kTriangles, tri::kStrip, tri::kFan};
    for (uint32_t p = 0; p < kPats; ++p)
      for (uint32_t t = 0; t < 2; ++t) {
        at[p][t] = static_cast<uint32_t>(idx.size());
        tri::emit(prims[p], 0, kPatCap, [](uint32_t i) { idx.push_back(static_cast<uint16_t>(i)); }, t != 0);
      }
    line = static_cast<uint32_t>(idx.size());
    for (const uint16_t i : {0, 1, 3, 3, 2, 0})
      idx.push_back(i);
    if ((idx.size() & 1u) != 0)
      idx.push_back(0);
  }
  static const uint32_t dummy[4] = {};
  Mesh mesh;
  if (!mesh_make(dummy, sizeof dummy, idx.data(), static_cast<uint32_t>(idx.size() * 2), mesh))
    return;  // (no room now: asked again at the next run)
  const uint32_t first = mesh.idxAt / 2u;
  for (uint32_t p = 0; p < kPats; ++p)
    for (uint32_t t = 0; t < 2; ++t)
      g_pat[p][t].store(first + at[p][t], std::memory_order_relaxed);
  g_patLine.store(first + line, std::memory_order_relaxed);
  g_patMade.store(true, std::memory_order_release);
}

void expand(const gfx::detail::FramePacket& frame, std::shared_ptr<kit::Events>&& events) noexcept {
  g_clock = partstats_on();
  const double t0 = g_clock ? now_ms() : 0;
  g_frameCk = Clock{};
  if (events) {
    hook_events(*events);
    std::unordered_set<const kit::MeshKit*> replaced;  // (a key another kit's mesh holds now: the numbers that named the old let go)
    for (auto& k : events->made) {
      g_files[k->file] = k;
      for (const kit::MeshKit& m : k->meshes)
        if (m.key != 0) {
          const kit::MeshKit*& at = g_byKey[m.key];
          if (at != nullptr && at != &m)
            replaced.insert(at);
          at = &m;
        }
    }
    for (auto& k : events->listsMade)  // (render1-vk116: the display lists' kits; let go after the frame's walk, done())
      g_lists[k->id] = k;
    g_listsFreed.insert(g_listsFreed.end(), events->listsFreed.begin(), events->listsFreed.end());
    for (auto& k : events->freed) {
      const auto it = g_files.find(k->file);
      if (it != g_files.end() && it->second == k)
        g_files.erase(it);
      for (const kit::MeshKit& m : k->meshes)
        if (const auto b = g_byKey.find(m.key); b != g_byKey.end() && b->second == &m)
          g_byKey.erase(b);
      g_freed.push_back(k);
    }
    if (!replaced.empty())
      for (Number& n : g_no)
        if (n.known && (replaced.count(n.geo) != 0 || replaced.count(n.matKit) != 0))
          forget_number(n);
    uint32_t meshes = 0;
    for (const auto& [f, k] : g_files)
      meshes += static_cast<uint32_t>(k->meshes.size());
    g_heldFiles = static_cast<uint32_t>(g_files.size()), g_heldMeshes = meshes;
  }
  const std::lock_guard lock{g_lock};
  another_thing_told(), places_told();
  ++g_frame, ++g_st.frames;
  world_frame();  // (world-s2)
  entries_frame(g_frame, g_clock);
  if (g_clock)
    g_frameCk.events = now_ms() - t0;
  const uint64_t made0 = entries_made();
  g_views.clear(), g_groups.clear(), g_subs.clear(), g_subNext.clear(), g_markers.clear(), g_slots.clear(), g_before.clear(), g_cams.clear();
  g_dataN = 0, g_prepN = 0;
  const uint64_t type = draw_type();
  if (type == 0)
    return index_markers();
  const WorkerBase base = worker_base();
  uint32_t maxClass = 0;
  // (render1-vk121) THE SCENE LOAD's ANCHOR: the frame's late marker found first (a frame's markers: tens), and its chain of passes, so
  // the anchor's rows before it are kept aside as they are put
  const auto& passes = frame.renderPasses;
  g_late = Late{}, g_parked.clear(), g_passParks = false;
  for (size_t pi = 0; pi < passes.size() && !g_late.on; ++pi)
    for (const auto& c : passes[pi].commands) {
      if (c.type != gfx::detail::CommandType::CustomDraw || c.data.customDraw.type != type)
        continue;
      Marker m;
      std::memcpy(&m, c.data.customDraw.payload.data(), sizeof m);
      if (m.late != 0) {
        g_late.anchor = m.late, g_late.layer = m.layer, g_late.pass = g_late.chainFirst = pi, g_late.on = true, ++g_lt.frames;
        while (g_late.chainFirst > 0 && !passes[g_late.chainFirst - 1].has_consumer() &&
               passes[g_late.chainFirst - 1].depthStencilView == passes[pi].depthStencilView)
          --g_late.chainFirst;
        break;
      }
    }
  // (amd-5) THE MARKERS READ IN THE STREAM's ORDER (their ids), not the passes': a target begun while the EFB pass has no reader
  // (gfx recording.cpp suspend_efb) puts the EFB pass AFTER the target's, so the records its markers carry (the frame's STATEs
  // and VIEWs so far) were read after the target's rows that name them: those rows dropped, "no state" (THE HELD CHECK FAILURE of
  // a slow PC: a frame left out to catch up never seals its EFB pass, so the Garage's still began with the frame so far unread).
  // The rows still draw in their own pass; only the reading follows the order the stream wrote them in
  g_order.clear();
  {
    uint32_t ref = 0;
    int32_t last = INT32_MIN;
    bool out = false;
    for (size_t pi = 0; pi < passes.size(); ++pi)
      for (const auto& c : passes[pi].commands) {
        if (c.type != gfx::detail::CommandType::CustomDraw || c.data.customDraw.type != type)
          continue;
        uint32_t id;
        std::memcpy(&id, c.data.customDraw.payload.data(), 4);  // (Marker::id, its first word)
        if (g_order.empty())
          ref = id;
        const int32_t key = static_cast<int32_t>(id - ref);  // (the ids' wrap: their distance from the first)
        out = out || key < last, last = key;
        g_order.push_back({key, static_cast<uint32_t>(pi), &c.data.customDraw});
      }
    if (out) {
      std::stable_sort(g_order.begin(), g_order.end(), [](const InOrder& a, const InOrder& b) { return a.key < b.key; });
      ++g_outOfOrder;
    }
  }
  for (const InOrder& o : g_order) {
    const size_t pi = o.pass;
    g_passParks = g_late.on && pi >= g_late.chainFirst && pi <= g_late.pass;
    Marker m;
    std::memcpy(&m, o.cd->payload.data(), sizeof m);
    ++g_st.markers;
    if (m.late != 0) {  // (render1-vk121) the late marker: the anchor's draws kept aside before it, drawn here (after the look)
      const uint32_t first = static_cast<uint32_t>(g_groups.size());
      g_groups.insert(g_groups.end(), g_parked.begin(), g_parked.end());
      g_markers.push_back({m.id, first, static_cast<uint32_t>(g_parked.size())});
      g_st.draws += g_parked.size(), g_lt.draws += g_parked.size();
      g_parked.clear(), g_late.on = false;
      continue;
    }
    if (uint64_t{m.at} + m.bytes <= frame.storage.size())
      run(m, frame.storage.data() + m.at, m.bytes, base, maxClass);
    else
      ++g_st.bad;
  }
  index_markers();
  g_st.subs += g_subs.size();
  worker_put(g_slots.data(), g_before.data(), static_cast<uint32_t>(g_slots.size()), g_data.data(), g_dataN, g_cams.data(),
             static_cast<uint32_t>(g_cams.size() / 64), maxClass);
  if (g_clock) {
    Clock& f = g_frameCk;
    f.all = now_ms() - t0, f.made = entries_made() - made0;
    g_ck.all += f.all, g_ck.events += f.events, g_ck.find += f.find, g_ck.prepare += f.prepare, g_ck.record += f.record, g_ck.palette += f.palette, g_ck.imm += f.imm;
    g_ck.made += f.made;
    if (f.all > g_worst.all)
      g_worst = f;
  }
}

bool view(uint64_t drawType, const void* payload, size_t size, const gfx::RenderTargetLayout& target, void (*fn)(void*, const Draw&),
          void* user) noexcept {
  if (drawType == 0 || drawType != draw_type() || size < sizeof(Marker))
    return false;
  const uint64_t targetKey = target.key;
  Marker m;
  std::memcpy(&m, payload, sizeof m);
  const MarkerAt* at = marker_at(m.id);
  if (at == nullptr)
    return true;
  entries_walk();  // (render1-vk114: a texture written first in this frame, before this marker's place: its view now)
  for (uint32_t i = at->first; i < at->first + at->count; ++i) {
    const Group& g = g_groups[i];
    if (g.imm != nullptr) {  // (render1-vk104) an immediate rows' group: its told form on this target (the twin only where it holds)
      if (g.twin && !imm_forms::twins_on(target)) {
        ++g_immWalk[1];
        continue;
      }
      ImmShape::Vk& x = imm_vk(*g.imm, targetKey);
      if (x.state == 0)
        x.state = imm_forms::find(g.imm->key, target, x.vk);
      if (x.state != 1) {
        ++g_immWalk[x.state == 0 ? 2 : 3];
        continue;
      }
      ++g_immWalk[g.twin ? 0 : 4];
      const BatchSub& u = g_subs[g.firstSub];
      Draw o{};
      BatchItemView& v = o.item;
      // (render1-vk110) a twin: the draw's form and pipeline, the twin's state (v.twin), its word in its camera record (twin_record)
      v.vkPipeline = x.vk, v.part = static_cast<uint8_t>(Part::Hud), v.kept = &x.kept, v.twin = g.twin;
      v.indexed = true, v.index32 = false;
      v.count = u.count, v.firstIndex = u.firstIndex, v.firstSlot = u.firstSlot, v.instances = u.instances;
      v.dstAlpha = g.k.dstAlpha, v.z = g.k.z, v.baseVertex = 0;
      v.subs = g_subs.data() + g.firstSub, v.nSubs = g.nSubs;
      v.sets[0] = 0, v.sets[1] = g.k.samplers, v.sets[2] = g.k.vertices == kStorageVertices ? vk::storage_set() : g.k.vertices;
      const ViewSlot& vs = g_views[g.k.view];
      std::memcpy(o.vp, vs.v.vp, sizeof o.vp), std::memcpy(o.sc, vs.v.sc, sizeof o.sc);
      o.record = g.twin ? vs.twinRecord[g.imm->cover] : vs.record;
      fn(user, o);
      continue;
    }
    const Entry::List& L = *g.l;
    Entry::List::Vk* k = nullptr;
    for (auto& x : L.vk)
      if (x.target == targetKey)
        k = &x;
    if (k == nullptr) {
      L.vk.push_back({targetKey, nullptr, 0, nullptr});
      k = &L.vk.back();
    }
    if (k->vk == nullptr)
      k->vk = pipeline_vk(L.pipeline, targetKey, &k->part);
    if (k->vk == nullptr)
      ++g_noPipeline;
    const BatchSub& u = g_subs[g.firstSub];
    Draw o{};
    BatchItemView& v = o.item;
    v.vkPipeline = k->vk, v.part = k->part, v.kept = &k->kept;
    v.indexed = true, v.index32 = false;
    v.count = u.count, v.firstIndex = u.firstIndex, v.firstSlot = u.firstSlot, v.instances = u.instances;
    v.dstAlpha = g.k.dstAlpha, v.z = g.k.z, v.baseVertex = u.vertexOffset;
    v.idxAt = 0, v.idxBytes = 0;
    // (render1-vk96: the index buffer at 0; the sub-draws name their places: their vertex offset is gl_VertexIndex's)
    v.subs = g_subs.data() + g.firstSub, v.nSubs = g.nSubs;
    v.sets[0] = 0, v.sets[1] = g.k.samplers, v.sets[2] = g.k.vertices;  // (set 1: the texture table, vk/table.hpp)
    const ViewSlot& vs = g_views[g.k.view];
    std::memcpy(o.vp, vs.v.vp, sizeof o.vp), std::memcpy(o.sc, vs.v.sc, sizeof o.sc);
    o.record = vs.record;
    fn(user, o);
  }
  return true;
}

void held_note(Held what) noexcept { g_held[static_cast<uint32_t>(what)].fetch_add(1, std::memory_order_relaxed); }
namespace {
// (render1-vk171) THE HELD CHECK's line (models.hpp), the render worker's, at each true frame's end: a second after each cut (main memory
// moved: gx::recomp::ram_moves), every second while anything was dropped or not held since the line before, and every 600 frames
void held_check() noexcept {
  static uint64_t frames = 0, said[16] = {}, cutsSeen = 0, cutDue = 0, cutNo = 0, saidOrder = 0;
  ++frames;
  const uint64_t cuts = gx::recomp::ram_moves();
  if (cuts != cutsSeen)
    cutsSeen = cuts, cutDue = frames + 60, cutNo = cuts;
  uint64_t now[16];
  for (uint32_t i = 0; i < 4; ++i)
    now[i] = g_held[i].load(std::memory_order_relaxed), now[4 + i] = g_drop[i];
  for (uint32_t i = 0; i < 3; ++i)
    now[8 + i] = g_dropLayer[i];
  now[11] = g_missS, now[12] = g_missV, now[13] = g_missImmV;  // (shopfix-1)
  now[14] = g_held[static_cast<uint32_t>(Held::StitchedNoBone)].load(std::memory_order_relaxed);  // (worm-1)
  now[15] = g_stitchedMiss.load(std::memory_order_relaxed);
  uint64_t d[16], told = 0, rows = 0;
  for (uint32_t i = 0; i < 16; ++i)
    d[i] = now[i] - said[i];
  told = d[0] + d[1] + d[2], rows = d[4] + d[5] + d[6] + d[7] + d[13];
  const bool atCut = cutDue != 0 && frames >= cutDue, bad = told + rows + d[3] + d[14] + d[15] != 0;
  if (!atCut && !(bad && frames % 60 == 0) && frames % 600 != 0)
    return;
  char at[64];
  if (atCut)
    std::snprintf(at, sizeof at, "a second after the cut %llu", static_cast<unsigned long long>(cutNo)), cutDue = 0;
  else
    std::snprintf(at, sizeof at, "frame %llu", static_cast<unsigned long long>(frames));
  // (shopfix-1) which record a "no state" row named and the layer's table lacked, and the first such row since the line before
  char miss[256] = "";
  if (d[6] + d[13] != 0 && g_miss1.any) {
    const Missing& f = g_miss1;
    std::snprintf(miss, sizeof miss,
                  " (the records missing: a model row's STATE %llu, its VIEW %llu, an immediate row's VIEW %llu; the first: %s row of layer %u "
                  "naming STATE %u VIEW %u, the layer's tables %u STATEs %u VIEWs, %s missing, mark %08x)",
                  (unsigned long long)d[11], (unsigned long long)d[12], (unsigned long long)d[13], f.imm ? "an immediate" : "a model", f.layer,
                  f.sv, f.vv, f.states, f.views, f.s && f.v ? "both" : f.s ? "the STATE" : "the VIEW", f.mark);
  }
  g_miss1 = Missing{};
  // (shopfix-1) the rows drawn by less than their records ask, since the line before (a fact, not a failure: the mesh's flag and the
  // game's simple switch are the game's own choices)
  char lesser[320] = "";
  {
    static uint64_t saidP[4] = {}, saidH = 0;
    const uint64_t p1 = g_plain[1] - saidP[1], p2 = g_plain[2] - saidP[2], p3 = g_plain[3] - saidP[3], h = g_hookNP - saidH;
    if (p1 + p2 + p3 + h != 0) {
      int k = std::snprintf(lesser, sizeof lesser, "; rows drawn with no texture stage: by the mesh's flag %llu, by the game's simple switch %llu, "
                            "every layer's texture object 0 %llu; with a material hook not ported %llu", (unsigned long long)p1,
                            (unsigned long long)p2, (unsigned long long)p3, (unsigned long long)h);
      if (g_lesser1.any && k > 0 && size_t(k) < sizeof lesser)
        std::snprintf(lesser + k, sizeof lesser - size_t(k), " (the first: mesh %llx, %u layers, flags %x, texture objects %08x %08x %08x, hook %08x)",
                      (unsigned long long)g_lesser1.key, g_lesser1.layers, g_lesser1.flags, g_lesser1.tex[0], g_lesser1.tex[1], g_lesser1.tex[2],
                      g_lesser1.hook);
    }
    std::memcpy(saidP, g_plain, sizeof saidP), saidH = g_hookNP, g_lesser1 = Lesser{};
  }
  std::fprintf(stderr,
               "[fzr] THE HELD CHECK (render1-vk171) %s: %s: since the line before, model files told and not held %llu (no copy %llu, not "
               "read %llu, meshes not baked %llu); rows dropped for a model not held %llu (no kit %llu, no entry %llu, no state %llu, a list row's "
               "no kit %llu, an immediate row's no view %llu%s; by the race: the shown %llu, the outgoing or coming %llu, a view's %llu); immediate rows' "
               "textures not bound %llu; since the start: told and not held %llu, rows dropped %llu, textures not bound %llu; the retained regions "
               "grown %u times; (worm-1) stitched lists loaded naming a slot with no bone of their model %llu, stitched rows drawn with a "
               "slot the palette does not hold %llu (since the start %llu, %llu)%s; (amd-5) frames whose markers the passes held out of "
               "the stream's order, read in the stream's %llu (since the start %llu)\n",
               at, bad ? "FAILURE" : "PASS", (unsigned long long)told, (unsigned long long)d[0], (unsigned long long)d[1],
               (unsigned long long)d[2], (unsigned long long)rows, (unsigned long long)d[4], (unsigned long long)d[5], (unsigned long long)d[6],
               (unsigned long long)d[7], (unsigned long long)d[13], miss, (unsigned long long)d[8], (unsigned long long)d[9], (unsigned long long)d[10],
               (unsigned long long)d[3], (unsigned long long)(now[0] + now[1] + now[2]), (unsigned long long)(now[4] + now[5] + now[6] + now[7] + now[13]),
               (unsigned long long)now[3], vk::gxbuf::grows(), (unsigned long long)d[14], (unsigned long long)d[15],
               (unsigned long long)now[14], (unsigned long long)now[15], lesser, (unsigned long long)(g_outOfOrder - saidOrder),
               (unsigned long long)g_outOfOrder);
  saidOrder = g_outOfOrder;
  std::memcpy(said, now, sizeof said);
}
}  // namespace

void done() noexcept {
  held_check();  // (render1-vk171)
  for (const uint32_t id : g_listsFreed)  // (render1-vk116)
    g_lists.erase(id);
  g_listsFreed.clear();
  if (!g_freed.empty()) {
    std::unordered_set<uint32_t> files;
    for (const auto& k : g_freed)
      files.insert(k->file);
    for (Number& n : g_no)
      if (n.known && (files.count(n.geo->file) != 0 || files.count(n.matKit->file) != 0))
        forget_number(n);
  }
  for (auto& k : g_freed) {
    entries_forget(*k);
    kit::give_back(std::move(k));
  }
  g_freed.clear();
}

void line(double frames) {
  const std::lock_guard lock{g_lock};
  const Stats s = g_st;
  const uint64_t n = s.frames;
  if (frames <= 0 || n == 0)
    return;
  std::fprintf(stderr,
               "[fzr] (render1-vk86) the worker's models: a frame %.1f markers, %.1f rows, %.1f drawn in %.1f draws (rows merged into "
               "instances %.1f); mesh-hook rows %llu; left out: culled %llu (stitched lists drawn %llu), no kit %llu, no state %llu, no entry %llu, no "
               "camera record %llu, no pipeline %llu, a hook's texture not ready %llu; kits held %u files %u meshes; bad runs %llu\n",
               double(s.markers) / n, double(s.rows) / n, double(s.drawn) / n, double(s.draws) / n, double(s.merged) / n,
               (unsigned long long)s.hook, (unsigned long long)s.culled, (unsigned long long)s.stitched, (unsigned long long)s.noKit,
               (unsigned long long)s.noState, (unsigned long long)s.noEntry, (unsigned long long)s.noRecord, (unsigned long long)g_noPipeline.exchange(0),
               (unsigned long long)s.hookNotReady, g_heldFiles.load(), g_heldMeshes.load(), (unsigned long long)s.bad);
  if (g_lt.frames != 0)
    std::fprintf(stderr, "[fzr] (render1-vk121) the scene load's anchor: %llu frames with its late marker; its rows drawn there, after the "
                 "look, %.1f a frame in %.1f draws; its rows before the marker outside the look's passes (left there) %llu\n",
                 (unsigned long long)g_lt.frames, double(g_lt.rows) / double(g_lt.frames), double(g_lt.draws) / double(g_lt.frames),
                 (unsigned long long)g_lt.outside);
  g_lt = LateStats{};
  std::fprintf(stderr,
               "[fzr] (render1-vk93) the worker's row path a frame: %.1f rows drawn in %.1f draws (since render1-vk96: each draw one indirect "
               "Vulkan draw call) holding %.1f sub-draws (its indirect commands; rows a draw %.2f); a number's first sight (the kits by key) %.2f, rows with no number %llu; (render1-vk98) spans %.1f, lists put into a "
               "group before the newest of their span %.1f, blended lists %.1f\n",
               double(s.drawn) / n, double(s.draws) / n, double(s.subs) / n, s.draws != 0 ? double(s.drawn) / double(s.draws) : 0.0,
               double(s.firstSights) / n, (unsigned long long)s.noNumber, double(s.spans) / n, double(s.back) / n, double(s.blended) / n);
  {  // (render1-vk104, STAGE 2) the immediate rows
    const ImmStats& q = g_im;
    std::string why;
    for (uint32_t i = 0; i < kImmWhys; ++i)
      if (q.why[i] != 0)
        why += (why.empty() ? "" : ", ") + std::string(kImmWhy[i]) + " " + std::to_string(double(q.why[i]) / n).substr(0, 8);
    std::fprintf(stderr,
                 "[fzr] (render1-vk104, stage 2) THE IMMEDIATE ROWS a frame: %.1f rows, %.1f put to draw (HUD %.1f, of them WINDOW %.1f); left out: %s; "
                 "records SHAPE %.1f, PROGRAM %.1f, VALUES %.1f, TEX %.1f; blocks made %.1f; shape entries %u; twins put %.1f; at the walk: drawn %.1f, twins "
                 "drawn %.1f, twins off (no float target) %.1f, pipeline being made %.1f, no pipeline %.1f\n",
                 double(q.rows) / n, double(q.drawn) / n, double(q.hud) / n, double(q.window) / n, why.empty() ? "none" : why.c_str(),
                 double(q.shapes) / n, double(q.progs) / n, double(q.values) / n, double(q.tex) / n, double(q.blocks) / n, g_immShapeN, double(q.twinsPut) / n,
                 double(g_immWalk[4].exchange(0)) / n, double(g_immWalk[0].exchange(0)) / n, double(g_immWalk[1].exchange(0)) / n,
                 double(g_immWalk[2].exchange(0)) / n, double(g_immWalk[3].exchange(0)) / n);
    // (render1-vk105, F: the account) the whole run's rows and frames beside the period's: the game thread's line ("THE IMMEDIATE
    // ROWS: opened") is the whole run's mean, this line's numbers the period's
    static uint64_t runRows = 0, runFrames = 0, runDrawn = 0;
    runRows += q.rows, runFrames += n, runDrawn += q.drawn;
    std::fprintf(stderr, "[fzr] (render1-vk105, rule 0 for the immediate rows) their draws a frame: %.1f rows put to draw (and %.1f twins) in %.1f draws "
                 "(render1-vk110: a twin and its draw one pipeline) holding %.1f indirect commands; rows whose twin and draw joined the ones before %.1f (without that join: %.1f "
                 "commands)\n", double(q.drawn) / n, double(q.twinsPut) / n, double(q.groups) / n, double(q.subs) / n, double(q.pairs) / n,
                 double(q.subs + 2 * q.pairs) / n);
    std::fprintf(stderr, "[fzr] (render1-vk105) THE IMMEDIATE ROWS over the run so far: %llu rows in %llu frames (%.1f a frame), put to draw %llu (%.1f a frame)\n",
                 (unsigned long long)runRows, (unsigned long long)runFrames, runFrames != 0 ? double(runRows) / double(runFrames) : 0.0,
                 (unsigned long long)runDrawn, runFrames != 0 ? double(runDrawn) / double(runFrames) : 0.0);
    g_im = ImmStats{};
  }
  std::fprintf(stderr, "[fzr] (render1-vk116) THE LIST ROWS over the run so far: %llu rows, %llu kit draws put as immediate draws; left out: no kit %llu, "
               "bad %llu\n", (unsigned long long)g_ls.rows, (unsigned long long)g_ls.draws, (unsigned long long)g_ls.noKit,
               (unsigned long long)g_ls.bad);
  if (g_clock)
    std::fprintf(stderr,
                 "[fzr] (render1-vk93) the expansion's clock (AURORA_PART_STATS), ms a frame: all %.3f: the events and the slots %.3f, entries "
                 "found by key / made %.3f, prepared records %.3f, rows' records %.3f (of them texture matrices %.3f), palettes %.3f; the "
                 "longest frame %.1f ms: events %.1f, found / made %.1f (%llu made), prepared %.1f, records %.1f; (render1-vk105) of all, the immediate rows "
                 "and their SHAPE / VALUES records %.3f\n",
                 g_ck.all / n, g_ck.events / n, g_ck.find / n, g_ck.prepare / n, g_ck.record / n, entries_texmtx_ms() / n, g_ck.palette / n,
                 g_worst.all, g_worst.events, g_worst.find, (unsigned long long)g_worst.made, g_worst.prepare, g_worst.record, g_ck.imm / n);
  g_ck = g_worst = Clock{};
  {  // (world-s2) THE HELD COURSE
    auto x = [](std::atomic<uint64_t>& a) { return static_cast<unsigned long long>(a.exchange(0)); };
    const double views = double(g_ws.views.load());
    const unsigned long long mv = x(g_ws.maskViews), ms = x(g_ws.maskSame), mc = x(g_ws.maskCovers);
    std::fprintf(stderr, "[fzr] (world-s2) THE HELD COURSE a frame: %.2f views; placements %.1f tested, %.1f shown (content tests), %.1f with a "
                 "model (level of detail), %.1f draws (%.1f queued); rows %.1f, of them queued and drawn at the walk %.1f; left out: no piece %llu, "
                 "no template %llu, no state room %llu, bad records %llu; pieces told %llu, dropped %llu, held %u; frames %llu; THE REGION "
                 "MASK from the data against the game's (its followed machine's place): %llu views, the same %llu (%.1f%%), covering it %llu (%.1f%%)\n",
                 views / n, double(x(g_ws.tested)) / n, double(x(g_ws.shown)) / n, double(x(g_ws.lod)) / n, double(x(g_ws.drawn)) / n,
                 double(x(g_ws.later)) / n, double(x(g_ws.rows)) / n, double(x(g_ws.flushed)) / n, x(g_ws.noPiece), x(g_ws.noTpl), x(g_ws.noState),
                 x(g_ws.badRec), x(g_ws.pieces), x(g_ws.drops), world::count(), x(g_ws.frames), mv, ms, mv ? 100.0 * double(ms) / double(mv) : 0.0, mc,
                 mv ? 100.0 * double(mc) / double(mv) : 0.0);
    g_ws.views = 0;
    const unsigned long long mo = x(g_ws.more);
    if (mo != 0 || g_ws.moreNoView.load() != 0)
      std::fprintf(stderr, "[fzr] (world-s3) THE OTHER VIEWS a frame: %.2f views; placements %.1f tested, %.1f draws; rows %.1f; left out: no view "
                   "of their piece %llu, no room %llu\n", double(mo) / n, double(x(g_ws.moreTested)) / n, double(x(g_ws.moreDrawn)) / n,
                   double(x(g_ws.moreRows)) / n, x(g_ws.moreNoView), x(g_ws.moreNoRoom));
    if (const uint64_t ps = g_mach.poses.load(); ps != 0)
      std::fprintf(stderr, "[fzr] (world-s4) THE MACHINES FOR OTHER VIEWS a frame: poses kept %.2f (drawn in the game's view too %.2f, only "
                   "for other views %.2f), their rows %.1f (only for other views %.1f); drawn in other views: %.2f machines, %.1f rows; named "
                   "with no rows kept %llu; immediate draws in a pose: drawn in the game's view only %llu, left out (only for other views) %llu\n",
                   double(ps) / n, double(x(g_mach.kept)) / n, double(x(g_mach.keptOnly)) / n, double(x(g_mach.rows)) / n,
                   double(x(g_mach.rowsOnly)) / n, double(x(g_mach.drawnViews)) / n, double(x(g_mach.drawnRows)) / n, x(g_mach.noRows),
                   x(g_mach.immIn), x(g_mach.immOnly));
    g_mach.poses = 0;
    for (uint32_t k = 0; k < 64; ++k) {  // (world-s3) THE REGION MASK CHECK by course, since the start
      RegionCheck& r = g_rc[k];
      const double v = double(r.views.load());
      if (v == 0)
        continue;
      std::fprintf(stderr, "[fzr] (world-s3) THE REGION MASK course %u: %.0f views; from the view's inputs the same %.2f%%, covering %.2f%%; "
                   "placements a view its mask passes %.1f, the game's %.1f, every group's (a view with no node) %.1f\n", k, v,
                   100.0 * double(r.same.load()) / v, 100.0 * double(r.covers.load()) / v, double(r.minePass.load()) / v,
                   double(r.gamePass.load()) / v, double(r.allPass.load()) / v);
    }
  }
  entries_line(double(n));
  g_st = Stats{};
}
}  // namespace aurora::fzr::models
