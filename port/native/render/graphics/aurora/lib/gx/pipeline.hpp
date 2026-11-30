#pragma once

#include "../gfx/pipeline_cache.hpp"
#include "gx.hpp"
#include "../fzr/text.hpp"  // (render1 step 1: the text back end's seam, create_pipeline_text)

namespace aurora::gx {
struct DrawData {
  gfx::PipelineRef pipeline;
  GXBindGroups bindGroups;
  gfx::Range vertRange;
  gfx::Range idxRange;
  gfx::Range uniformRange;
  DrawImmediateData immediateData;
  uint32_t vtxCount;
  uint32_t indexCount;
  uint32_t instanceCount;
  uint32_t dstAlpha;
};

// 15: unread swap table entries out of the key (look_keys.hpp unread_swaps_out); rows of 14 are brought to 15 when the cache opens
constexpr uint32_t GXPipelineConfigVersion = 15;
struct PipelineConfig {
  uint32_t version = GXPipelineConfigVersion;
  uint32_t msaaSamples = 1; // deprecated
  ShaderConfig shaderConfig;
  GXCompare depthFunc;
  GXCullMode cullMode;
  GXBlendMode blendMode;
  GXBlendFactor blendFacSrc, blendFacDst;
  GXLogicOp blendOp;
  uint32_t dstAlpha;
  uint32_t polygonOffsetBits;
  uint32_t polygonOffsetScaleBits;
  uint32_t polygonOffsetClampBits;
  bool depthCompare, depthUpdate, alphaUpdate, colorUpdate;
};
static_assert(std::has_unique_object_representations_v<PipelineConfig>);

struct PipelineOptions {
  DstAlphaMode dstAlphaMode = DstAlphaMode::None;
  bool colorUpdate = false;
  bool alphaUpdate = false;
  bool depthUpdate = false;
  bool alphaMark = false;  // (alpha_mark below: the draw marks the stencil where it lands, in place of writing its alpha)
};

// The game's destination alpha (GXSetDstAlpha: a fixed alpha written in place of the blender's) on a draw that blends by its
// own alpha: what the draw needs of the blender twice. With one colour target it is one draw (dual-source blending). With
// more (the motion blur's motion target: WebGPU allows dual-source with one target only) it was two, an alpha draw before
// each colour draw, which doubled nearly every scene draw of this game. The alpha marks (webgpu alpha_marks, a stencil
// beside the scene's depth) make it one again: the colour draw, exactly as it was, adds one to the stencil where it lands
// (the same samples the alpha draw wrote: the same depth and alpha tests against the same depth), and a fill
// (gfx/recording.cpp alpha_marks_fill: the clear draw's pipeline with `marked`, the blender off) writes the fixed alpha into
// the marked samples and clears the marks before anything can tell: before a draw that reads the destination's alpha or
// writes alpha any other way, before a draw with another fixed alpha, and at the pass's end (so no copy or later pass
// meets a mark).
// What it changes (measured 2026-11-17, a race, D3D12, an RTX 4090, pictures of 1408 x 896, the blur's own pass left out;
// AURORA_MBLUR_MARKS=0 is the alpha draws, for a comparison): every sample's alpha is the alpha draws' (read sample by
// sample at the first draw that blends by the destination's alpha: equal in all four), and with one sample a pixel the
// pictures are byte-equal (the float scene of HDR too). With 4x MSAA the colour differs from the alpha draws' on about
// 1,850 pixels a picture (two identical runs: 50): 800 by 1, 340 by 2 to 7, 710 by 8 or more (55 at most), the large ones
// on edges under something bright and see-through (a hologram sign, a canopy's glass); in the first picture of a race,
// still dark, 800 by 1 or 2. The marks are not what differs (with the alpha draws drawn too, the picture is the alpha
// draws'): the alpha draws are. A blended draw that writes alpha alone made the GPU store one colour (the average) for
// all the samples of each pixel it covered whole (gfx/clear.cpp create_pipeline: found of a blended fill, sample by
// sample), and each alpha draw is such a draw; with the blender off for those of alpha 255, 156 to 894 pixels of their
// picture moved. So the likely rest (not traced draw by draw): what was drawn next over an edge blended with the average
// there, not sample by sample. Against the picture with one target (dual-source, Motion Blur off) the marks differ on
// 775 pixels (29 by 8 or more), the alpha draws on 2,330 (730).
// What a draw is to the marks, from its pipeline's configuration on the layout it is drawn on (0: it neither reads nor
// writes the destination's alpha, the marks stay as they are):
// AURORA_DSTALPHA_CENSUS=1 (a test word, render1 step 6): the readers of destination alpha said once each (fzr/gen_pipeline.cpp)
bool dst_alpha_census_on() noexcept;
void dst_alpha_census_pipeline(const PipelineConfig& c, const char* label) noexcept;
void dst_alpha_census_draw(const PipelineConfig& c, uint32_t tag, uint32_t vtxCount, uint32_t prim) noexcept;
namespace alpha_mark_bits {
inline constexpr uint8_t Marks = 1;  // the draw above: its colour draw marks; its fixed alpha (config.dstAlpha) is filled in later
inline constexpr uint8_t Fixed = 2;  // writes its fixed alpha itself (the blend constant): the marks stay only if theirs is the same
inline constexpr uint8_t Fills = 4;  // reads the destination's alpha, or writes alpha any other way: the marks are filled before it
} // namespace alpha_mark_bits
uint8_t alpha_mark(const PipelineConfig& config, const gfx::RenderTargetLayout& layout) noexcept;

// For ANOTHER FORM of the same record (the uber form, lib/fzr/uber.*; REQUESTS "uber 01:26" 5): what of a generated-form
// pipeline the text depends on (the destination alpha's mode, the alpha compare by coverage; alphaFirst: the config needs an
// alpha pass first on this layout: no single pipeline), and the same pipeline from a READY module
// (= create_pipeline_text without the text: pipeline_options + build_pipeline for `config` and `layout`)
struct GenOptions {
  DstAlphaMode dstAlphaMode = DstAlphaMode::None;
  bool alphaCoverage = false;
  bool alphaFirst = false;
};
// (`ask`: the form's GenForm ask; with GenForm::BlendData the BlendData mode where blend_data says so)
GenOptions gen_options(const PipelineConfig& config, const gfx::RenderTargetLayout& layout, uint32_t ask = 0) noexcept;
// THE BLEND MODE AS DATA (DstAlphaMode::BlendData): the config's colour blend class (0 opaque: NONE or BLEND ONE/ZERO, 1 SA/ISA,
// 2 ONE/ONE, 3 SA/ONE) or -1 (every other blend stays a pipeline of its own: ZERO/INVSRCCLR, SRCCLR as a source = DSTCLR, ...);
// blend_data: whether a form of `ask` gets the BlendData pipeline on `layout` (dual source on the device, one colour target, not
// an alpha compare by coverage); blend_shared: the config as every class's shared pipeline has it (the blend left out)
int blend_class(const PipelineConfig& config) noexcept;
bool blend_data(const PipelineConfig& config, const gfx::RenderTargetLayout& layout, uint32_t ask) noexcept;
PipelineConfig blend_shared(const PipelineConfig& config) noexcept;
// THE TEXT BACK END'S ONE SEAM (render1 step 1, lib/fzr/text.hpp): T's text for `program` under `head` (the class's target bits,
// its destination alpha's mode, the alpha coverage and the attachments, taken from `layout` here) and its fixed state on `layout`
// (pipeline_options + tell_pipeline) told to the Vulkan backend by `vkId` (vk::tell_pipeline). False: no form (an alpha pass first
// on this layout, or no text). `source` (optional): the text made. Every T pipeline and the preparation walk come through here.
bool tell_pipeline_text(const fzr::uber::Program& program, fzr::text::Class cls, const fzr::text::Fixed& fixed,
                        const gfx::RenderTargetLayout& layout, std::string_view head, const char* label, std::string* source = nullptr,
                        const void* vkId = nullptr);

void queue_surface(const u8* dlStart, uint32_t dlSize, bool bigEndian) noexcept;
} // namespace aurora::gx
