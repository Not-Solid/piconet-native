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
};

// The game's destination alpha (GXSetDstAlpha: a fixed alpha written in place of the blender's) on a draw that blends by its
// own alpha: what the draw needs of the blender twice, one draw with one colour target (dual-source blending). (gpu-1 piece 5: the
// scene has one colour target at every setting since piece 4, so the alpha marks, a stencil beside the depth that made it one draw
// with the motion target beside the colour, were unreached and are deleted)
// AURORA_DSTALPHA_CENSUS=1 (a test word, render1 step 6): the readers of destination alpha said once each (fzr/gen_pipeline.cpp)
bool dst_alpha_census_on() noexcept;
void dst_alpha_census_pipeline(const PipelineConfig& c, const char* label) noexcept;
void dst_alpha_census_draw(const PipelineConfig& c, uint32_t tag, uint32_t vtxCount, uint32_t prim) noexcept;

// For ANOTHER FORM of the same record (the uber form, lib/fzr/uber.*; REQUESTS "uber 01:26" 5): what of a generated-form
// pipeline the text depends on (the destination alpha's mode, the alpha compare by coverage; alphaFirst: the config needs an
// alpha pass first on this layout: no single pipeline), and the same pipeline from a READY module
// (= create_pipeline_text without the text: pipeline_options + build_pipeline for `config` and `layout`)
struct GenOptions {
  DstAlphaMode dstAlphaMode = DstAlphaMode::None;
  bool alphaCoverage = false;
  bool alphaFirst = false;
};
// (`ask`: the form's GenForm ask)
GenOptions gen_options(const PipelineConfig& config, const gfx::RenderTargetLayout& layout, uint32_t ask = 0) noexcept;
// THE BLEND AS DATA (DstAlphaMode::BlendData; gpu-1 piece 1): blend_data says whether a form gets the BlendData text on `layout`:
// every family form (every form: form_key canon) on a layout of one colour target, its equation the U state or its own (form_key.hpp
// (6) u_codes)
bool blend_data(const PipelineConfig& config, const gfx::RenderTargetLayout& layout, uint32_t ask) noexcept;
// THE TEXT BACK END'S ONE SEAM (render1 step 1, lib/fzr/text.hpp): T's text for `program` under `head` (the class's target bits,
// its destination alpha's mode, the alpha coverage and the attachments, taken from `layout` here) and its fixed state on `layout`
// (pipeline_options + tell_pipeline) told to the Vulkan backend by `vkId` (vk::tell_pipeline). False: no form (an alpha pass first
// on this layout, or no text). `source` (optional): the text made. Every T pipeline and the preparation walk come through here.
bool tell_pipeline_text(const fzr::uber::Program& program, fzr::text::Class cls, const fzr::text::Fixed& fixed,
                        const gfx::RenderTargetLayout& layout, std::string_view head, const char* label, std::string* source = nullptr,
                        const void* vkId = nullptr);

void queue_surface(const u8* dlStart, uint32_t dlSize, bool bigEndian) noexcept;
} // namespace aurora::gx
