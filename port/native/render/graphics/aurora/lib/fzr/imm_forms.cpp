// fzr::imm_forms (imm_forms.hpp): THE IMMEDIATE FORMS' PIPELINES, moved whole from the immediate route (its file deleted by
// render1-vk31): the form table by state and target layout, its makes (forms::make on the core's makers), the sets told ahead and
// their pump, a layout ahead, and the forms' head text. No draw, no record. (render1-vk102, STAGE 2's cut: the per-draw half that
// the stream thread asked at each immediate draw, pipeline / twin_pipeline, is deleted with the immediate packets; rule 6's worker
// takes its entries from the forms made here; render1-vk110: the HDR HUD's twin is a value, no form of its own: imm_forms.hpp)
#include "imm_forms.hpp"
#include "fzr.hpp"
#include "gen.hpp"
#include "forms.hpp"  // (render1 step 10: the one maker of the forms, T)
#include "form_key.hpp"
#include "batch.hpp"  // (cover_left_out, pipeline_job*, prepare_told)
#include "table.hpp"  // (render1-vk104: the sampler page's size)
#include "imm_seed.hpp"  // (render1-vk105: a told form asked before the pump reached it)

#include "../internal.hpp"
#include "../gfx/hash.hpp"
#include "../gfx/recording.hpp"
#include "../gx/gx.hpp"
#include "../gx/pipeline.hpp"
#include "../gx/shader_info.hpp"
#include "../screen/screen.hpp"
#include "../vk/vk.hpp"

#include <fmt/format.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace aurora::fzr::imm_forms {
namespace {
// why a form has no pipeline (imm_forms.hpp pipeline's < 0)
enum Why : uint32_t { Off, Unsettled, Lines, NoForm, Indexed, AlphaPass, Refused, Shape, Lost, Making, kWhy };
const char* const kWhyName[kWhy] = {"off", "not settled", "lines / points", "no generated form (soft card, layout)",
                                    "indexed arrays", "an alpha pass first", "refused by the device", "shape", "lost (pass, room)",
                                    "its pipeline being made (left out of the frame)"};

// a form's pipeline: the Vulkan backend's id (forms::make's)
struct FormPipe {
  const void* vk = nullptr;
  const void* id() const noexcept { return vk; }
};
struct Form {
  std::atomic<int> state{0};  // 1 made, < 0 none: -(Why); 0 being made on the core's makers (nogx6p)
  uint32_t shape = 0;  // (FormMaker: bit 0 the record's array starts are read, bit 1 a line / point form)
  FormPipe pipeline;
  void* aheadJob = nullptr;  // (nogx6y: made as told ahead (pipeline_job_ahead): its job, moved in front at its first draw)
};
std::unordered_map<uint64_t, std::unique_ptr<Form>> g_forms;  // by the GX pipeline's id and the target layout (render1-vk104: under g_formsLock:
                                                              // the stream thread's pump puts, the render worker's find reads and puts)
std::mutex g_formsLock;
uint32_t g_dumped = 0;
std::atomic<uint32_t> g_madeOff{0}, g_noneOff{0};  // (nogx6p: made on the core's makers, off the stream thread)

}  // namespace
// (render1-vk104, STAGE 2 rule 6: what-made-it-run.md 10.N session 2) THE HEAD ON THE CORE's LAYOUT, the baked models' (gen.cpp head_of
// Head::Own): set 0 the core's group (the camera, the corrections, the slots, the slots before, the data), set 1 the texture table
// (the record's map word: the texture's slot), set 2 the fixed sampler page (the record's places), set 3 the vertex bytes (the frame's
// storage, where the run's rows carry them). FZI_AT is no place in a buffer: an instance is one row (a line / point form: one line or
// point of it, LineHead), its slot's data vec4s ARE the record's head (vec4 0: the first vertex byte, the current matrix, the places;
// vec4 1-2: the maps' words), its slot's user0 the block's place in the data (the GX block, ask Whole: shared by the rows of one block),
// its user1 the line's number; the head's array starts (vec4 3-5 of the family's head) read 0. The clip position, the place before and the motion are the GX path's own lines (OwnClip) over the
// record's own members, (render1-vk105, STAGE 2 rule 7) through the slot's motion class: gen_own_clip (the class's correction: identity
// in a true frame, the picture's in one between), gen_own_prev (the place before: the class's correction before in a picture between,
// the slot's matrix of the true frame before in a true one), gen_motion (the core's, by the slot's flags). Indexed attributes have no
// form here (their arrays are not the row's)
std::string head_text(uint32_t headVec4) {
  std::string s = fzr::glsl_prelude();
  s += "layout(set = 3, binding = 0, std430) readonly buffer B_vbuf {\n  uint vbuf[];\n};\n";
  s += fmt::format("layout(set = 2, binding = 0) uniform sampler fsamp[{}];\n", table::kSamplers);
  s += gen::head_maps_own(1);
  s += fmt::format(R"(const uint FZI_AT = 0x20000000u;
const uint FZI_BLOCK = FZI_AT + {}u;
uint fzi_i = 0u;
uint gen_base(uint inst) {{
  fzi_i = inst;
  return FZI_AT;
}}
vec4 gen_rd(uint i) {{
  if (i >= FZI_BLOCK) {{
    return fzr_data[fzr_di(fzr_slots[fzr_si(fzi_i)].user0 + (i - FZI_BLOCK))];
  }}
  if (i < FZI_AT + 3u) {{
    return fzr_slots[fzr_si(fzi_i)].data[i - FZI_AT];
  }}
  return vec4(0.0);
}}
uint gen_line(uint inst) {{ return fzr_slots[fzr_si(inst)].user1; }}
vec4 gen_own_clip(uint inst, vec3 mv, mat4 proj) {{
  return vec4(mv, 1.0) * fzr_corr[fzr_class_row(fzr_slots[fzr_si(inst)].motion)] * proj;
}}
vec4 gen_own_prev(uint inst, vec3 pos, bool own, vec3 mv, mat4 proj, mat4 prevProj) {{
  if (fzr_picture().x != 0.0) {{
    return vec4(mv, 1.0) * fzr_corr[fzr_class_row(fzr_slots[fzr_si(inst)].motion) + FZR_CLASSES] * proj;
  }}
  return own ? fzr_mv_apply(fzr_prev[fzr_pi(inst)], vec4(pos, 1.0)) * prevProj : vec4(mv, 1.0) * prevProj;
}}
vec4 gen_motion(vec4 cur, vec4 prev, uint inst) {{ return fzr_motion_px(cur, prev, inst); }}
uint gen_twin() {{ return uint(fzr_camera._pad[0].x); }}
)",
                   headVec4);
  return s;
}
bool twins_on(const gfx::RenderTargetLayout& t) noexcept {
  return t.colorAttachmentCount != 0 && t.colorAttachments[gfx::SceneColorAttachmentIndex].format == gpu::TextureFormat::RGBA16Float;
}
uint32_t twin_cover(const gx::PipelineConfig& c) noexcept {
  if (!c.colorUpdate)
    return 0;  // (no colour written: it covers nothing)
  switch (c.blendMode) {
  case GX_BM_NONE:
    return 0;  // (a replace: it overwrites what is under it)
  case GX_BM_BLEND: {
    const auto s = c.blendFacSrc, d = c.blendFacDst;
    // (a source factor that reads the destination: SRCCLR / INVSRCCLR as a source are the destination's colour, and its alpha)
    const bool reads = s == GX_BL_SRCCLR || s == GX_BL_INVSRCCLR || s == GX_BL_DSTALPHA || s == GX_BL_INVDSTALPHA;
    switch (d) {
    case GX_BL_ZERO: return reads ? TwinWhole : 0u;
    case GX_BL_INVSRCALPHA: return TwinAlpha;
    case GX_BL_SRCALPHA: return TwinInvAlpha;
    case GX_BL_ONE:
      return s == GX_BL_ZERO ? 0u : s == GX_BL_ONE ? TwinLight : s == GX_BL_SRCALPHA ? TwinLightAlpha : TwinWhole;
    default: return TwinWhole;  // (the colour factors, the destination's alpha)
    }
  }
  case GX_BM_LOGIC: {
    const auto o = c.blendOp;
    return o == GX_LO_COPY || o == GX_LO_INVCOPY || o == GX_LO_SET || o == GX_LO_CLEAR || o == GX_LO_NOOP ? 0u : TwinWhole;
  }
  default:
    return TwinWhole;  // (a subtract)
  }
}
namespace {

const int g_dump = [] {
  const char* v = std::getenv("AURORA_FZR_IMM_DUMP");
  return v != nullptr ? std::atoi(v) : 0;
}();

// (THE GX ADAPTER's maker) a form's pipeline from the draw's PipelineConfig, built now (the stream thread waits: main's
// decision 2 for a form first met at run time). 1 made; else 0 - the reason (imm_forms.hpp pipeline).
struct GxMake {
  const gx::PipelineConfig* config;
  gfx::RenderTargetLayout target;
};
// (lane A item 4) THE ROUTE's SLOT BY THE FOLDED STATE: on a layout where a family form's blend is data (gx::blend_data holds for
// every family form there, forms.cpp make folds the same way), the forms of every equation U takes, any fixed alpha and any write
// mask are ONE pipeline, so one slot (form_key::fold_blend); elsewhere the form's own
// (gpu-1 piece 1: one colour target, every sample count: form_key.hpp (6))
bool foldable(const gfx::RenderTargetLayout& t) noexcept {
  return t.colorAttachmentCount == 1;
}
uint64_t slot_form(const gx::PipelineConfig& key, const gfx::RenderTargetLayout& target) noexcept {
  gx::PipelineConfig c = form_key::canonical(key);
  if (foldable(target))
    form_key::fold_blend(c);
  return xxh3_hash(c);
}
}  // namespace
// (gpu-1 piece 5) ONE FORM TOLD, NOT MADE (imm_forms.hpp tell_form): make_gx's whole path but the making
int tell_form(const gx::PipelineConfig& told, const gfx::RenderTargetLayout& target, uint64_t key, const void*& vkOut,
              uint32_t* shapeOut) noexcept {
  vkOut = nullptr;
  // (lane A item 2, THE FAMILY: the head's maps and block place are the family's, as the record's are: packet_draw.cpp row_of; a caller
  // may hand the draw's own key)
  const gx::PipelineConfig config = form_key::canonical(told);
  // (LineHead: a line / point config gets a form. render1-vk104: no OwnArrays: an indexed attribute's array is not the row's)
  // (render1-vk110: TwinWord, every immediate form's: the HDR HUD's twin is the draw's word, gx.hpp GenForm::TwinWord)
  const uint32_t ask = gx::GenForm::OwnClip | gx::GenForm::Whole | gx::GenForm::LineHead | gx::GenForm::TwinWord;
  gx::GenForm shape{.ask = ask};
  (void)gx::build_shader_source(config.shaderConfig, gx::DstAlphaMode::None, UINT32_MAX, UINT32_MAX, UINT32_MAX, false, &shape);
  const bool lines = (shape.flags & gx::GenForm::Lines) != 0, arrays = (shape.flags & gx::GenForm::IndexedAttrs) != 0;
  static std::atomic<uint32_t> s_said{0};
  const auto refused = [&](Why w) {
    if (s_said.fetch_add(1) < 8)  // (render1-vk104: the first refusals said, with the form's flags)
      std::fprintf(stderr, "[fzr-imm] form %016llx: no form (%s; flags 0x%x, head %u vec4, maps 0x%x)\n", (unsigned long long)key,
                   kWhyName[w], shape.flags, shape.headVec4, shape.maps);
    return -static_cast<int>(w);
  };
  if (shape.flags & (gx::GenForm::SoftCard | gx::GenForm::Layout))
    return refused(NoForm);
  if (shape.headVec4 > 6)
    return refused(Indexed);
  (void)arrays;  // (the canonical form is the family's: its head holds the array starts (6 vec4) whatever the draw's; an immediate row
                 // with an indexed attribute is left out by the worker, so those starts are never read: 0)
  if (shapeOut != nullptr)
    *shapeOut = lines ? 2u : 0u;
  const std::string head = head_text(shape.headVec4);
  std::string source;
  // (render1 step 10 (b) row 1: the one maker, T; its text is G's for the same state. render1-vk104: drawn with the core's layout,
  // the engine's own bindings: layout kind 1)
  const void* vkId = forms::make(config, target, head, ask, 1u, "fzr imm", key, &source);
  if (g_dump != 0 && (vkId == nullptr || g_dumped++ < static_cast<uint32_t>(g_dump)) && !source.empty())
    std::fprintf(stderr, "[fzr-imm] form %016llx text (%s):\n%s\n[fzr-imm] end of %016llx\n", (unsigned long long)key,
                 vkId != nullptr ? "told" : "none", source.c_str(), (unsigned long long)key);
  if (vkId == nullptr) {
    const int state = -static_cast<int>(AlphaPass);
    std::fprintf(stderr, "[fzr-imm] form %016llx: no pipeline (%s; flags 0x%x, maps 0x%x)\n", (unsigned long long)key,
                 kWhyName[-state], shape.flags, shape.maps);
    return state;
  }
  vkOut = vkId;
  return 1;
}
namespace {
int make_gx(const void* user, uint64_t key, void* out, uint32_t* shapeOut) {
  const auto& m = *static_cast<const GxMake*>(user);
  const void* vkId = nullptr;
  const int state = tell_form(*m.config, m.target, key, vkId, shapeOut);
  if (state != 1)
    return state;
  vk::make_ahead(vkId, true);  // (render1-vk13: made on the backend's makers now, under the cover; render1-vk104: its own bindings)
  static_cast<FormPipe*>(out)->vk = vkId;
  return 1;
}

// (render1-b5g, main: ONE mechanism, the shipped seed) the route's own kept list (`<cachePath>/fzr_kept_imm.bin`) and its stock list
// beside the program (`fzr_seed_imm.bin`) are DELETED: nothing learns immediate forms on the player's PC; the seed (imm_seed.hpp,
// told ahead) is the one list, and a form missing from it is the count line's miss. What stays of the list's first-target step is
// THE HAND-OVER: with no sets told ahead, the first draw of a target layout in play tells the cover that no told route forms come.
}  // namespace
namespace {
void start_make(const gx::PipelineConfig& config, const gfx::RenderTargetLayout& target, uint64_t key, Form* form, bool front, bool ahead) {
  struct Job {
    gx::PipelineConfig config;
    gfx::RenderTargetLayout target;
    uint64_t key;
    Form* form;
  };
  auto* job = new Job{config, target, key, form};
  void (*const run)(void*) = +[](void* user) {
    std::unique_ptr<Job> j{static_cast<Job*>(user)};
    const GxMake gm{&j->config, j->target};
    uint32_t shape = 0;
    FormPipe pipeline;
    const int state = make_gx(&gm, j->key, &pipeline, &shape);
    j->form->pipeline = std::move(pipeline), j->form->shape = shape;
    ++(state == 1 ? g_madeOff : g_noneOff);
    j->form->state.store(state == 0 ? -static_cast<int>(Refused) : state, std::memory_order_release);
  };
  if (ahead) {
    form->aheadJob = job;
    fzr::pipeline_job_ahead(run, job);
  } else
    fzr::pipeline_job(run, job, front);
}
}  // namespace

// THE ROUTE'S FORMS TOLD AHEAD (nogx6y, main's (3): the cold start's items left out after the cover were the route's forms of
// the next screen, first met there): the sets the host tells ahead (the pipeline cache's named sets, the same GX states the
// engine learns its forms from: material.cpp's sink) are the route's forms too, keyed as the record reader keys them (the
// config's hash, packet_draw FormRow::word, with the target layout's). At the first in-play draw for the scene's target layout
// (and at each draw after, for sets told later) each one not met yet gets its slot and is made on the core's makers AFTER
// everything else (pipeline_job_ahead: it holds no cover); a draw that meets one not made yet moves it in front. Nothing per
// game, screen or form: whatever the host's sets hold. AURORA_FZR_IMM_AHEAD=0: off
namespace {
std::mutex g_aheadLock;
// (render1-a3s4) every told state keys by its config's PLAIN hash: draw()'s key is rec.form ^ the layout's, and every route draw's
// rec.form is that hash (packet_draw row_of: row.word = xxh3 of the row's key, for the packet route's draws and the list spans alike;
// the packet route's IMMPACK1 id is its row's lookup id, never a pipeline's key: a3s3's slots under it were never met)
// (render1-a3r9, item 2b) A TOLD SET: the configs by pointer (the shipped seed stays put for the run: never copied) or, for a set
// the host tells from its own short-lived array, one owned copy. Before, the seed's 20,995 configs (2,772 bytes each, 58 MB) were
// copied three times on the stream thread in the boot's hand-over frame (seed -> told -> kept), and every make was queued in it
struct ToldSet {
  const gx::PipelineConfig* p = nullptr;
  size_t n = 0;
  std::shared_ptr<const std::vector<gx::PipelineConfig>> own;
};
std::vector<ToldSet> g_aheadTold;  // (any thread: the sink's and the walk's seed; taken on the stream thread)
std::vector<ToldSet> g_aheadAll;   // (stream thread; nogxF: every state taken, for a layout asked ahead)
uint64_t told_key(const gx::PipelineConfig& c, const gfx::RenderTargetLayout& target) noexcept {  // (draw()'s key)
  return slot_form(c, target) ^ (target.key * 0x9E3779B97F4A7C15ull);
}
std::atomic<bool> g_aheadAny{false};
uint64_t g_aheadStarted = 0;
// (render1-a3r9, item 2b) THE PUMP: a layout's told makes queued at most kPumpMs of the stream thread a frame (ahead_pump_frame_end)
constexpr double kPumpMs = 1.0;
struct PumpJob {
  gfx::RenderTargetLayout target;
  std::vector<ToldSet> sets;
  size_t set = 0, at = 0;
  bool hand = false;  // (the scene layout's take: the route's hand-over, prepare_told(2), once all are queued)
  uint64_t states = 0, started = 0, frames = 0;
  double ms = 0, from = 0;
};
std::deque<PumpJob> g_pump;  // (stream thread)
std::atomic<size_t> g_layoutPumping{0};  // (layouts whose told makes the pump still queues: layout_ahead_pending)
size_t told_count(const std::vector<ToldSet>& sets) noexcept {
  size_t n = 0;
  for (const auto& t : sets)
    n += t.n;
  return n;
}
void pump(double budgetMs) {
  const auto t0 = std::chrono::steady_clock::now();
  const auto spent = [&t0] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); };
  while (!g_pump.empty()) {
    PumpJob& j = g_pump.front();
    ++j.frames;
    bool out = false;
    for (uint32_t k = 0; j.set < j.sets.size(); ++k) {
      const ToldSet& ts = j.sets[j.set];
      if (j.at >= ts.n) {
        ++j.set, j.at = 0;
        continue;
      }
      if ((k & 31u) == 31u && spent() >= budgetMs) {
        out = true;
        break;
      }
      const gx::PipelineConfig& t = ts.p[j.at++];
      ++j.states;
      const uint64_t key = told_key(t, j.target);
      Form* made = nullptr;
      {
        const std::lock_guard lock{g_formsLock};
        if (auto& slot = g_forms[key]; !slot)
          slot = std::make_unique<Form>(), made = slot.get();
      }
      if (made != nullptr)
        start_make(t, j.target, key, made, false, true), ++j.started;
    }
    j.ms += spent();
    if (out)
      return;
    g_aheadStarted += j.started;
    if (j.hand)
      std::fprintf(stderr, "[fzr-imm] the route's forms told ahead: %llu GX states, %llu started (after everything else); queued over %llu "
                   "stream frames, %.1f ms in all (at most %.1f ms a frame), %.0f ms after the take\n", (unsigned long long)j.states,
                   (unsigned long long)j.started, (unsigned long long)j.frames, j.ms, kPumpMs, gfx::ms_since_process_start() - j.from);
    else
      std::fprintf(stderr, "[fzr-imm] A LAYOUT AHEAD: target %016llx: %llu of the %llu states told ahead started too, queued over %llu "
                   "stream frames, %.1f ms in all\n", static_cast<unsigned long long>(j.target.key), (unsigned long long)j.started,
                   (unsigned long long)j.states, (unsigned long long)j.frames, j.ms);
    const bool hand = j.hand;
    g_pump.pop_front();
    if (!hand)
      g_layoutPumping.fetch_sub(1, std::memory_order_acq_rel);
    if (hand)
      fzr::prepare_told(2);  // (nogx11: the route's told forms all queued: the preparation's hand-over)
    if (spent() >= budgetMs)
      return;
  }
}
void ahead_take(const gfx::RenderTargetLayout& target) {
  if (!g_aheadAny.load(std::memory_order_acquire) || target.key != gfx::scene_render_target_layout().key)
    return;
  std::vector<ToldSet> sets;
  {
    std::lock_guard lock{g_aheadLock};
    sets.swap(g_aheadTold);
    g_aheadAny.store(false, std::memory_order_release);
  }
  g_aheadAll.insert(g_aheadAll.end(), sets.begin(), sets.end());  // (pointers, not the configs)
  // (render1-vk74) the copies' layout beside the scene's (batch.hpp copies_layout) asked the same sets, queued before the hand-over
  if (const gfx::RenderTargetLayout beside = fzr::copies_layout(target); beside.key != target.key) {
    g_layoutPumping.fetch_add(1, std::memory_order_acq_rel);
    g_pump.push_back(PumpJob{.target = beside, .sets = sets, .from = gfx::ms_since_process_start()});
  }
  g_pump.push_back(PumpJob{.target = target, .sets = std::move(sets), .hand = true, .from = gfx::ms_since_process_start()});
  pump(kPumpMs);  // (this frame's share now; the rest at the next frames' ends)
}
void told_set(ToldSet&& t) noexcept {
  if (t.n == 0)
    return;
  std::lock_guard lock{g_aheadLock};
  g_aheadTold.push_back(std::move(t));
  g_aheadAny.store(true, std::memory_order_release);
}
}  // namespace
void told_ahead(const gx::PipelineConfig* configs, size_t count) noexcept {
  if (count == 0)
    return;
  auto own = std::make_shared<const std::vector<gx::PipelineConfig>>(configs, configs + count);
  told_set(ToldSet{.p = own->data(), .n = own->size(), .own = own});
}
void told_ahead_kept(const gx::PipelineConfig* configs, size_t count) noexcept { told_set(ToldSet{.p = configs, .n = count}); }
void told_take_now() noexcept { ahead_take(gfx::scene_render_target_layout()); }
namespace {
std::atomic<bool> g_layoutAsk{false};  // (nogxF, A LAYOUT AHEAD: an ask waits for the stream thread)
void layout_take();
}  // namespace
void ahead_pump_frame_end() noexcept {
  if (g_aheadAny.load(std::memory_order_acquire)) UNLIKELY  // (render1-vk102: sets told since, taken here: no draw takes them now)
    ahead_take(gfx::scene_render_target_layout());
  if (g_layoutAsk.load(std::memory_order_acquire)) UNLIKELY
    layout_take();
  if (!g_pump.empty()) UNLIKELY
    pump(kPumpMs);
}
// A LAYOUT AHEAD (nogxF; imm_forms.hpp)
namespace {
std::mutex g_layoutLock;
std::vector<gfx::RenderTargetLayout> g_layoutAsks;
void layout_take() {  // (stream thread)
  std::vector<gfx::RenderTargetLayout> asks;
  {
    std::lock_guard lock{g_layoutLock};
    asks.swap(g_layoutAsks);
    g_layoutAsk.store(false, std::memory_order_release);
  }
  for (const auto& next : asks) {
    std::fprintf(stderr, "[fzr-imm] A LAYOUT AHEAD: target %016llx: %zu states told ahead to the pump\n",
                 static_cast<unsigned long long>(next.key), told_count(g_aheadAll));
    if (!g_aheadAll.empty()) {
      g_layoutPumping.fetch_add(1, std::memory_order_acq_rel);
      g_pump.push_back(PumpJob{.target = next, .sets = g_aheadAll, .from = gfx::ms_since_process_start()});
    }
  }
}
}  // namespace
void layout_ahead(const gfx::RenderTargetLayout& next) noexcept {
  std::lock_guard lock{g_layoutLock};
  for (const auto& a : g_layoutAsks)
    if (a.key == next.key)
      return;
  g_layoutAsks.push_back(next);
  g_layoutAsk.store(true, std::memory_order_release);
}
bool told_waiting() noexcept { return g_aheadAny.load(std::memory_order_acquire) || !g_pump.empty(); }
bool layout_ahead_pending() noexcept {
  return g_layoutAsk.load(std::memory_order_acquire) || g_layoutPumping.load(std::memory_order_acquire) != 0;
}
// (render1-vk104, STAGE 2 rule 6) THE WORKER's ASK (imm_forms.hpp find)
namespace {
std::atomic<uint64_t> g_found{0}, g_inPlay{0}, g_afterLift{0}, g_early{0}, g_beforeComplete{0};
// (gpu-2) THE FORMS ASKED BEFORE THE SEED WAS COMPLETE (imm_seed.hpp: the walk's part told when the walk is ready): made in front at
// once, judged at seed_complete (a form the complete seed lacks is NOT IN THE SEED then, as if counted at its ask)
struct Pending {
  gx::PipelineConfig key;
  uint64_t slot;
};
std::mutex g_pendingLock;
std::vector<Pending> g_pending;
void not_in_seed(uint64_t slot, uint64_t target, bool after) noexcept {
  ++g_inPlay;
  static std::atomic<uint32_t> s_told{0};
  if (s_told.fetch_add(1) < 16)
    std::fprintf(stderr, "[fzr-imm] (render1-vk104) a form NOT IN THE SEED, made in play: key %016llx, target %016llx%s\n",
                 static_cast<unsigned long long>(slot), static_cast<unsigned long long>(target), after ? ", after the lift" : "");
}
}  // namespace
uint64_t not_in_seed() noexcept { return g_inPlay.load(std::memory_order_relaxed); }
void seed_complete() noexcept {
  std::vector<Pending> p;
  {
    const std::lock_guard lock{g_pendingLock};
    p.swap(g_pending);
  }
  size_t missed = 0;
  for (const Pending& x : p)
    if (!imm_seed::has(x.key))
      not_in_seed(x.slot, 0, false), ++missed;
  static std::atomic<bool> s_said{false};
  if (!s_said.exchange(true) || !p.empty())
    std::fprintf(stderr, "[fzr-imm] (gpu-2) the seed complete: %zu forms were asked before it (made in front), %zu of them not in it\n",
                 p.size(), missed);
}
int find(const gx::PipelineConfig& key, const gfx::RenderTargetLayout& target, const void*& vk) noexcept {
  vk = nullptr;
  const uint64_t k = told_key(key, target);
  Form* f = nullptr;
  bool fresh = false;
  {
    const std::lock_guard lock{g_formsLock};
    auto& slot = g_forms[k];
    if (!slot)
      slot = std::make_unique<Form>(), fresh = true;
    f = slot.get();
  }
  if (fresh && imm_seed::has(key)) {  // (render1-vk105: a TOLD form the pump has not queued yet: made now, in front, as a told one
                                       // asked before its turn is; not "in play")
    ++g_early;
    if (fzr::lifted())
      ++g_afterLift;
    start_make(key, target, k, f, true, false);
    return 0;
  }
  if (fresh && !imm_seed::complete()) {  // (gpu-2: the walk's part not told yet: made in front now, judged when the seed completes)
    ++g_beforeComplete;
    if (fzr::lifted())
      ++g_afterLift;
    {
      const std::lock_guard lock{g_pendingLock};
      g_pending.push_back({key, k});
    }
    if (imm_seed::complete())  // (it completed meanwhile: judged at once)
      seed_complete();
    start_make(key, target, k, f, true, false);
    return 0;
  }
  if (fresh) {  // (NOT IN THE SEED: made now, in play, in front of the makers' queue; counted, said once in the log)
    if (fzr::lifted())
      ++g_afterLift;
    not_in_seed(k, target.key, fzr::lifted());
    start_make(key, target, k, f, true, false);
    return 0;
  }
  if (f->aheadJob != nullptr && f->state.load(std::memory_order_acquire) == 0) {
    fzr::pipeline_job_front(f->aheadJob);  // (told ahead, not made yet: in front now)
    f->aheadJob = nullptr;
  }
  const int st = f->state.load(std::memory_order_acquire);
  if (st == 1)
    vk = f->pipeline.id(), ++g_found;
  return st;
}
void line(double frames) {
  if (frames <= 0)
    return;
  std::fprintf(stderr, "[fzr] imm forms: told ahead %llu started; made on the core's makers %u, with none %u; (render1-vk104) the "
               "worker's asks found made %llu; NOT IN THE SEED (made in play) %llu; (render1-vk105) told, asked before the pump queued them "
               "(made in front) %llu; (gpu-2) asked before the seed was complete %llu; of them all after the lift %llu\n",
               (unsigned long long)g_aheadStarted, g_madeOff.load(std::memory_order_relaxed), g_noneOff.load(std::memory_order_relaxed),
               (unsigned long long)g_found.exchange(0), (unsigned long long)g_inPlay.load(), (unsigned long long)g_early.load(),
               (unsigned long long)g_beforeComplete.load(), (unsigned long long)g_afterLift.load());
}
}  // namespace aurora::fzr::imm_forms
