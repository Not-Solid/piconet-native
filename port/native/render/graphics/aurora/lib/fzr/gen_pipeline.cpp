// The generator's pipelines (fzr9-move1, CUTOUT PART 1's second table: "MOVES out of the decode units into the renderer"):
// lib/gx/pipeline.cpp's body (gen_options, alpha_mark, the text seam tell_pipeline_text) and gx.cpp's build_pipeline (tell_pipeline) with the helpers only it uses, moved here unchanged
// (declared where they were: pipeline.hpp / gx.hpp). They build from the PipelineConfig and layout they are given.
#include "../gx/gx.hpp"
#include "../gx/rt_parked.hpp"  // (ray tracing parked: was soft_cards.hpp)
#include "../gx/gbuffer.hpp"
#include "../gx/mblur.hpp"
#include "../screen/screen.hpp"
#include <bit>
#include <cmath>
#include "../gx/pipeline.hpp"

#include "../gfx/resources.hpp"
#include "../gfx/pipeline_cache.hpp"

#include "../gx/gx_fmt.hpp"
#include "../gx/shader_info.hpp"
#include "form_key.hpp"  // (lane A item 3: the blend class and the families)
#include "../vk/vk.hpp"  // (render1-vk2: AURORA_BACKEND=vk)

#include <absl/container/flat_hash_set.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <array>
#include <atomic>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace aurora::gx {
// ALPHA TO COVERAGE (the only way; render1-vk76: AURORA_A2C, its off side and its line, is gone): with 4x MSAA the edge an alpha compare cuts (the game keeps or leaves out a whole pixel) is drawn by coverage: the
// compare at each of the pixel's four samples, written as the fragment's sample mask (shader.cpp, the alpha compare).
// Each sample then holds exactly what the game's draw gives it where the test passes (its colour, blended as the draw
// blends, its alpha, its depth) or what it held where the test fails: no value the game would not write, only the
// test's place moved from the pixel's centre to the sample, as MSAA does at a polygon's edge. So a blended draw and one
// that writes or reads the EFB's alpha take it too. Not a draw with a fixed destination alpha (its shader's other
// forms: none of the game's alpha compares has one, so that is left as it was, untried).
// F-Zero GX has 7 such keys of 5245 (the seed's): the machines' drop shadows (alpha above 79, blended by the
// destination's alpha) and an unblended draw of alpha above 0; its fences, panels and foliage are blended textures and
// polygons, with no alpha compare. With one sample a pixel nothing changes: the shaders are the ones as before.
// The decision is the key's and the layout's alone (the cache's keys stand).
static bool alpha_coverage(const PipelineConfig& config, const gfx::RenderTargetLayout& layout, const PipelineOptions& options) {
  if (!config.shaderConfig.alphaCompare) {
    return false;
  }
  return layout.sampleCount == 4 && options.dstAlphaMode == DstAlphaMode::None;
}

// AURORA_PIPE_STATS=1 (a test): one line a GX pipeline made, "[pipestat] ...": its shader new to this session or met
// before (the same ShaderConfig, dst-alpha mode and target layout: the same WGSL), the time in CreateShaderModule and in
// CreateRenderPipeline (Tint to HLSL, DXC, the driver's pipeline state), and its cull mode
namespace {
// (a draw that blends by its own alpha: with a fixed destination alpha it needs the blender twice)
bool needs_source_alpha(const PipelineConfig& config) noexcept {
  const auto usesSourceAlpha = [](GXBlendFactor factor) { return factor == GX_BL_SRCALPHA || factor == GX_BL_INVSRCALPHA; };
  return config.colorUpdate && config.blendMode == GX_BM_BLEND &&
         (usesSourceAlpha(config.blendFacSrc) || usesSourceAlpha(config.blendFacDst));
}
// (a layout whose draws may mark: the scene's with the stencil the alpha marks have beside its depth)
bool marks_layout(const gfx::RenderTargetLayout& layout) noexcept {
  return layout.depthStencilFormat == gpu::TextureFormat::Depth32FloatStencil8 && screen::alpha_marks();
}
} // namespace

int blend_class(const PipelineConfig& config) noexcept { return fzr::form_key::blend_class(config); }
bool blend_data(const PipelineConfig& config, const gfx::RenderTargetLayout& layout, uint32_t ask) noexcept {
  // (lane A item 3: a FAMILY form takes it on every dual-source layout, whatever its class: its blend word is the record's Data.y,
  // form_key.hpp (6); a class the one pipeline does not take keeps its own factors there, the text the same)
  const bool family = fzr::form_key::is_family(config.shaderConfig);
  if ((!family && (ask & GenForm::BlendData) == 0) || !screen::g_dualSourceBlendingSupported || layout.colorAttachmentCount != 1 ||
      (!family && blend_class(config) < 0))
    return false;
  // (an alpha compare by coverage, MSAA's: stays the class's own pipeline, whose text has the coverage output)
  const PipelineOptions none{.colorUpdate = config.colorUpdate, .alphaUpdate = config.alphaUpdate, .depthUpdate = config.depthUpdate};
  return !alpha_coverage(config, layout, none);
}
PipelineConfig blend_shared(const PipelineConfig& config) noexcept {
  PipelineConfig c = config;
  c.blendMode = GX_BM_BLEND, c.blendFacSrc = GX_BL_ONE, c.blendFacDst = GX_BL_ZERO, c.blendOp = GX_LO_CLEAR;
  c.dstAlpha = config.alphaUpdate && config.dstAlpha != UINT32_MAX ? 255u : UINT32_MAX;
  return c;
}

// The main pipeline's options for this config and layout, and whether it needs an alpha pass first (its options in `alpha`)
static bool pipeline_options(const PipelineConfig& config, const gfx::RenderTargetLayout& layout, PipelineOptions& options,
                             PipelineOptions& alpha, uint32_t ask = 0) noexcept {
  options = PipelineOptions{
      .colorUpdate = config.colorUpdate,
      .alphaUpdate = config.alphaUpdate,
      .depthUpdate = config.depthUpdate,
  };
  if (layout.colorAttachmentCount == 0) {
    // (render1 step 6, the real shadows' map: a depth-only target: no colour or alpha is written, so no alpha pass and no
    // destination-alpha mode; the form's own depth state and alpha discards stand)
    options.colorUpdate = false, options.alphaUpdate = false;
    return false;
  }
  if (blend_data(config, layout, ask)) {
    options.dstAlphaMode = DstAlphaMode::BlendData;
    return false;
  }
  if (config.alphaUpdate && config.dstAlpha != UINT32_MAX && config.dstAlpha != 0) {
    if (!needs_source_alpha(config)) {
      options.dstAlphaMode = DstAlphaMode::Replace;
    } else if (screen::g_dualSourceBlendingSupported && layout.colorAttachmentCount == 1) {
      options.dstAlphaMode = DstAlphaMode::DualSource;
    } else if (marks_layout(layout)) {
      // (the alpha marks, pipeline.hpp alpha_mark: the colour draw alone, marking; its alpha filled in later)
      options.alphaUpdate = false;
      options.alphaMark = true;
    } else {
      // Write alpha before RGB, no depth write
      alpha = options;
      alpha.dstAlphaMode = DstAlphaMode::Replace;
      alpha.colorUpdate = false;
      alpha.depthUpdate = false;
      options.alphaUpdate = false;
      return true;
    }
  }
  return false;
}

GenOptions gen_options(const PipelineConfig& config, const gfx::RenderTargetLayout& layout, uint32_t ask) noexcept {
  PipelineOptions options, alpha;
  const bool first = pipeline_options(config, layout, options, alpha, ask);
  return {.dstAlphaMode = options.dstAlphaMode, .alphaCoverage = !first && alpha_coverage(config, layout, options), .alphaFirst = first};
}
} // namespace aurora::gx
namespace aurora::fzr::text {
void seam_state(const uber::Program& p, const Class& k, gx::ShaderConfig& c) noexcept;  // (text.cpp: the Program decoded)
}
namespace aurora::gx {
// THE TEXT BACK END'S ONE SEAM (pipeline.hpp): T's text and its fixed state told to the Vulkan backend (pipeline_options +
// tell_pipeline), with the target's bits of the class from `layout` exactly as build_shader_source's layout form takes them
bool tell_pipeline_text(const fzr::uber::Program& program, fzr::text::Class cls, const fzr::text::Fixed& fixed,
                        const gfx::RenderTargetLayout& layout, std::string_view head, const char* label, std::string* sourceOut,
                        const void* vkId) {
  PipelineConfig config{};
  fzr::text::seam_state(program, cls, config.shaderConfig);
  config.depthFunc = static_cast<GXCompare>(fixed.depthFunc);
  config.cullMode = static_cast<GXCullMode>(fixed.cull);
  config.blendMode = static_cast<GXBlendMode>(fixed.blendMode);
  config.blendFacSrc = static_cast<GXBlendFactor>(fixed.blendSrc);
  config.blendFacDst = static_cast<GXBlendFactor>(fixed.blendDst);
  config.blendOp = static_cast<GXLogicOp>(fixed.logicOp);
  config.dstAlpha = fixed.dstAlpha;
  config.depthCompare = fixed.depthCompare, config.depthUpdate = fixed.depthUpdate;
  config.alphaUpdate = fixed.alphaUpdate, config.colorUpdate = fixed.colorUpdate;
  config.polygonOffsetBits = fixed.polygonOffsetBits, config.polygonOffsetScaleBits = fixed.polygonOffsetScaleBits;
  config.polygonOffsetClampBits = fixed.polygonOffsetClampBits;
  PipelineOptions options, alpha;
  if (pipeline_options(config, layout, options, alpha, cls.ask))
    return false;  // (an alpha pass first: not for one pipeline)
  const bool coverage = alpha_coverage(config, layout, options);
  cls.dstAlpha = options.dstAlphaMode == DstAlphaMode::Replace      ? 1
                 : options.dstAlphaMode == DstAlphaMode::DualSource ? 2
                 : options.dstAlphaMode == DstAlphaMode::BlendData  ? 3
                                                                    : 0;
  cls.alphaCoverage = coverage;
  uint32_t normalAttachment = UINT32_MAX, gbufferAttachment = UINT32_MAX, motionAttachment = UINT32_MAX;
  for (uint32_t i = 0; i < layout.colorAttachmentCount; ++i) {
    if (layout.colorAttachments[i].semantic == gfx::ColorAttachmentSemantic::Normal)
      normalAttachment = i;
    if (layout.colorAttachments[i].semantic == gfx::ColorAttachmentSemantic::ObjectId && i + 1 < layout.colorAttachmentCount &&
        layout.colorAttachments[i + 1].semantic == gfx::ColorAttachmentSemantic::Motion)
      gbufferAttachment = i;
  }
  if (screen::motion_shaders() && gbufferAttachment == UINT32_MAX && options.dstAlphaMode != DstAlphaMode::DualSource &&
      options.dstAlphaMode != DstAlphaMode::BlendData && layout.colorAttachmentCount != 0) {  // (as build_shader_source's)
    motionAttachment = layout.colorAttachmentCount;
    for (uint32_t i = 0; i < layout.colorAttachmentCount; ++i)
      if (layout.colorAttachments[i].semantic == gfx::ColorAttachmentSemantic::Motion)
        motionAttachment = i;
    if (motionAttachment >= gfx::MaxColorAttachments)
      motionAttachment = UINT32_MAX;
  }
  const auto a8 = [](uint32_t a) { return static_cast<uint8_t>(a == UINT32_MAX ? 0xFFu : a); };
  cls.normalAttachment = a8(normalAttachment), cls.gbufferAttachment = a8(gbufferAttachment), cls.motionAttachment = a8(motionAttachment);
  const std::string source = fzr::text::text_from_program(program, cls, head);
  if (sourceOut != nullptr)
    *sourceOut = source;
  if (source.empty())
    return false;
  if (vkId != nullptr)
    tell_pipeline(config, layout, options, label, source, vkId);
  return true;
}

uint8_t alpha_mark(const PipelineConfig& config, const gfx::RenderTargetLayout& layout) noexcept {
  using namespace alpha_mark_bits;
  if (!marks_layout(layout))
    return 0;  // (no draw marks on this layout: nothing is ever pending)
  const auto readsDestAlpha = [](GXBlendFactor factor) { return factor == GX_BL_DSTALPHA || factor == GX_BL_INVDSTALPHA; };
  // (the colour reading the destination's alpha: asked of the factors whatever the blend mode, a fill too many costs a draw)
  const uint8_t reads = readsDestAlpha(config.blendFacSrc) || readsDestAlpha(config.blendFacDst) ? Fills : 0;
  if (config.alphaUpdate && config.dstAlpha != UINT32_MAX && config.dstAlpha != 0) {
    // (the same branches as create_pipeline's)
    if (!needs_source_alpha(config))
      return Fixed | reads;
    if (screen::g_dualSourceBlendingSupported && layout.colorAttachmentCount == 1)
      return Fixed | reads;  // (dual-source: the fixed alpha written by the draw itself too)
    return Marks | reads;
  }
  // alpha written any other way (the blender's own, which reads the destination's; a fixed alpha of 0), or read by the colour
  return config.alphaUpdate ? Fills : reads;
}

// ---- tell_pipeline (build_pipeline, moved from lib/gx/gx.cpp with its helpers; fzr9-move1) ----
} // namespace aurora::gx
static aurora::Module Log("aurora::gx");  // (gx.cpp's own, which its helpers log by)
namespace aurora::gx {
namespace {
template <typename T>
T round_away_from_zero(float value) noexcept {
  return static_cast<T>(value < 0.0f ? std::floor(value) : std::ceil(value));
}

gpu::BlendFactor to_blend_factor(GXBlendFactor fac, bool isDst) {
  switch (fac) {
    DEFAULT_INVALID_GX("blend factor", underlying(fac), "ZERO");
  case GX_BL_ZERO:
    return gpu::BlendFactor::Zero;
  case GX_BL_ONE:
    return gpu::BlendFactor::One;
  case GX_BL_SRCCLR: // + GX_BL_DSTCLR
    if (isDst) {
      return gpu::BlendFactor::Src;
    } else {
      return gpu::BlendFactor::Dst;
    }
  case GX_BL_INVSRCCLR: // + GX_BL_INVDSTCLR
    if (isDst) {
      return gpu::BlendFactor::OneMinusSrc;
    } else {
      return gpu::BlendFactor::OneMinusDst;
    }
  case GX_BL_SRCALPHA:
    return gpu::BlendFactor::SrcAlpha;
  case GX_BL_INVSRCALPHA:
    return gpu::BlendFactor::OneMinusSrcAlpha;
  case GX_BL_DSTALPHA:
    return gpu::BlendFactor::DstAlpha;
  case GX_BL_INVDSTALPHA:
    return gpu::BlendFactor::OneMinusDstAlpha;
  }
}

gpu::CompareFunction to_compare_function(GXCompare func) {
  switch (func) {
  case GX_NEVER:
    return gpu::CompareFunction::Never;
  case GX_LESS:
    return UseReversedZ ? gpu::CompareFunction::Greater : gpu::CompareFunction::Less;
  case GX_EQUAL:
    return gpu::CompareFunction::Equal;
  case GX_LEQUAL:
    return UseReversedZ ? gpu::CompareFunction::GreaterEqual : gpu::CompareFunction::LessEqual;
  case GX_GREATER:
    return UseReversedZ ? gpu::CompareFunction::Less : gpu::CompareFunction::Greater;
  case GX_NEQUAL:
    return gpu::CompareFunction::NotEqual;
  case GX_GEQUAL:
    return UseReversedZ ? gpu::CompareFunction::LessEqual : gpu::CompareFunction::GreaterEqual;
    DEFAULT_INVALID_GX("depth function", underlying(func), "ALWAYS");
  case GX_ALWAYS:
    return gpu::CompareFunction::Always;
  }
}

gpu::BlendState to_blend_state(GXBlendMode mode, GXBlendFactor srcFac, GXBlendFactor dstFac, GXLogicOp op,
                                u32 dstAlpha, bool dualSource) {
  gpu::BlendComponent colorBlendComponent;
  switch (mode) {
    DEFAULT_INVALID_GX("blend mode", underlying(mode), "NONE");
  case GX_BM_NONE:
    colorBlendComponent = {
        .operation = gpu::BlendOperation::Add,
        .srcFactor = gpu::BlendFactor::One,
        .dstFactor = gpu::BlendFactor::Zero,
    };
    break;
  case GX_BM_BLEND:
    colorBlendComponent = {
        .operation = gpu::BlendOperation::Add,
        .srcFactor = to_blend_factor(srcFac, false),
        .dstFactor = to_blend_factor(dstFac, true),
    };
    break;
  case GX_BM_SUBTRACT:
    colorBlendComponent = {
        .operation = gpu::BlendOperation::ReverseSubtract,
        .srcFactor = gpu::BlendFactor::One,
        .dstFactor = gpu::BlendFactor::One,
    };
    break;
  case GX_BM_LOGIC:
    switch (op) {
    // The rest as Dolphin's BlendingState::ApproximateLogicOpWithBlending has them (WebGPU has no logic ops); INV, SET
    // and INVCOPY are exact, with what the shader outputs for them (logicOutput), the others approximate
    case GX_LO_AND:
      colorBlendComponent = {
          .operation = gpu::BlendOperation::Add,
          .srcFactor = gpu::BlendFactor::Dst,
          .dstFactor = gpu::BlendFactor::Zero,
      };
      break;
    case GX_LO_REVAND:
      colorBlendComponent = {
          .operation = gpu::BlendOperation::ReverseSubtract,
          .srcFactor = gpu::BlendFactor::One,
          .dstFactor = gpu::BlendFactor::OneMinusSrc,
      };
      break;
    case GX_LO_INVAND:
      colorBlendComponent = {
          .operation = gpu::BlendOperation::ReverseSubtract,
          .srcFactor = gpu::BlendFactor::Dst,
          .dstFactor = gpu::BlendFactor::One,
      };
      break;
    case GX_LO_XOR:
      colorBlendComponent = {
          .operation = gpu::BlendOperation::Add,
          .srcFactor = gpu::BlendFactor::OneMinusDst,
          .dstFactor = gpu::BlendFactor::OneMinusSrc,
      };
      break;
    case GX_LO_OR:
      colorBlendComponent = {
          .operation = gpu::BlendOperation::Add,
          .srcFactor = gpu::BlendFactor::OneMinusDst,
          .dstFactor = gpu::BlendFactor::One,
      };
      break;
    case GX_LO_NOR:
      colorBlendComponent = {
          .operation = gpu::BlendOperation::Add,
          .srcFactor = gpu::BlendFactor::OneMinusDst,
          .dstFactor = gpu::BlendFactor::OneMinusSrc,
      };
      break;
    case GX_LO_EQUIV:
      colorBlendComponent = {
          .operation = gpu::BlendOperation::Add,
          .srcFactor = gpu::BlendFactor::OneMinusDst,
          .dstFactor = gpu::BlendFactor::Zero,
      };
      break;
    case GX_LO_INV:
      colorBlendComponent = {
          .operation = gpu::BlendOperation::Add,
          .srcFactor = gpu::BlendFactor::OneMinusDst,
          .dstFactor = gpu::BlendFactor::Zero,
      };
      break;
    case GX_LO_REVOR:
      colorBlendComponent = {
          .operation = gpu::BlendOperation::Add,
          .srcFactor = gpu::BlendFactor::One,
          .dstFactor = gpu::BlendFactor::OneMinusDstAlpha,
      };
      break;
    case GX_LO_INVCOPY:
      colorBlendComponent = {
          .operation = gpu::BlendOperation::Add,
          .srcFactor = gpu::BlendFactor::One,
          .dstFactor = gpu::BlendFactor::Zero,
      };
      break;
    case GX_LO_INVOR:
      colorBlendComponent = {
          .operation = gpu::BlendOperation::Add,
          .srcFactor = gpu::BlendFactor::OneMinusDst,
          .dstFactor = gpu::BlendFactor::One,
      };
      break;
    case GX_LO_NAND:
      colorBlendComponent = {
          .operation = gpu::BlendOperation::Add,
          .srcFactor = gpu::BlendFactor::OneMinusDst,
          .dstFactor = gpu::BlendFactor::OneMinusSrc,
      };
      break;
    case GX_LO_SET:
      colorBlendComponent = {
          .operation = gpu::BlendOperation::Add,
          .srcFactor = gpu::BlendFactor::One,
          .dstFactor = gpu::BlendFactor::Zero,
      };
      break;
    case GX_LO_CLEAR:
      colorBlendComponent = {
          .operation = gpu::BlendOperation::Add,
          .srcFactor = gpu::BlendFactor::Zero,
          .dstFactor = gpu::BlendFactor::Zero,
      };
      break;
      DEFAULT_INVALID_GX("logic op", underlying(op), "COPY");
    case GX_LO_COPY:
      colorBlendComponent = {
          .operation = gpu::BlendOperation::Add,
          .srcFactor = gpu::BlendFactor::One,
          .dstFactor = gpu::BlendFactor::Zero,
      };
      break;
    case GX_LO_NOOP:
      colorBlendComponent = {
          .operation = gpu::BlendOperation::Add,
          .srcFactor = gpu::BlendFactor::Zero,
          .dstFactor = gpu::BlendFactor::One,
      };
      break;
    }
    break;
  }
  if (dualSource) {
    const auto remap = [](gpu::BlendFactor factor) {
      if (factor == gpu::BlendFactor::SrcAlpha) {
        return gpu::BlendFactor::Src1Alpha;
      }
      if (factor == gpu::BlendFactor::OneMinusSrcAlpha) {
        return gpu::BlendFactor::OneMinusSrc1Alpha;
      }
      return factor;
    };
    colorBlendComponent.srcFactor = remap(colorBlendComponent.srcFactor);
    colorBlendComponent.dstFactor = remap(colorBlendComponent.dstFactor);
  }
  gpu::BlendComponent alphaBlendComponent;
  if (dstAlpha != UINT32_MAX) {
    alphaBlendComponent = gpu::BlendComponent{
        .operation = gpu::BlendOperation::Add,
        .srcFactor = gpu::BlendFactor::Constant,
        .dstFactor = gpu::BlendFactor::Zero,
    };
  } else {
    alphaBlendComponent = colorBlendComponent;
  }
  return {
      .color = colorBlendComponent,
      .alpha = alphaBlendComponent,
  };
}

gpu::ColorWriteMask to_write_mask(bool colorUpdate, bool alphaUpdate) {
  gpu::ColorWriteMask writeMask = gpu::ColorWriteMask::None;
  if (colorUpdate) {
    writeMask |= gpu::ColorWriteMask::Red | gpu::ColorWriteMask::Green | gpu::ColorWriteMask::Blue;
  }
  if (alphaUpdate) {
    writeMask |= gpu::ColorWriteMask::Alpha;
  }
  return writeMask;
}

gpu::PrimitiveState to_primitive_state(GXCullMode gx_cullMode) {
  auto cullMode = gpu::CullMode::None;
  switch (gx_cullMode) {
  case GX_CULL_FRONT:
    cullMode = gpu::CullMode::Front;
    break;
  case GX_CULL_BACK:
    cullMode = gpu::CullMode::Back;
    break;
    DEFAULT_INVALID_GX("cull mode", underlying(gx_cullMode), "NONE");
  case GX_CULL_NONE:
    break;
  }
  return {
      .topology = gpu::PrimitiveTopology::TriangleList,
      .stripIndexFormat = gpu::IndexFormat::Undefined,
      .frontFace = gpu::FrontFace::CW,
      .cullMode = cullMode,
  };
}
} // namespace

// AURORA_MBLUR: a draw's motion over what is under it by the shader's share (its output's alpha)
static constexpr gpu::BlendState kMotionBlend{
    .color = {.operation = gpu::BlendOperation::Add, .srcFactor = gpu::BlendFactor::SrcAlpha, .dstFactor = gpu::BlendFactor::OneMinusSrcAlpha},
    .alpha = {.operation = gpu::BlendOperation::Add, .srcFactor = gpu::BlendFactor::Zero, .dstFactor = gpu::BlendFactor::One},
};
// AURORA_DSTALPHA_CENSUS=1 (render1 step 6, a test word: the readers of destination alpha): each pipeline built whose blend
// reads the destination's alpha (a factor DSTALPHA / INVDSTALPHA), said once as it is built, with its label; fzr.cpp's
// gx_draw says each GX draw mark that draws with one (dst_alpha_census_draw)
bool dst_alpha_census_on() noexcept {
  static const bool on = [] {
    const char* v = std::getenv("AURORA_DSTALPHA_CENSUS");
    return v != nullptr && v[0] == '1';
  }();
  return on;
}
static bool reads_dst_alpha(const PipelineConfig& c) noexcept {
  const auto r = [](GXBlendFactor f) { return f == GX_BL_DSTALPHA || f == GX_BL_INVDSTALPHA; };
  return c.blendMode == GX_BM_BLEND && (r(c.blendFacSrc) || r(c.blendFacDst));
}
void dst_alpha_census_pipeline(const PipelineConfig& c, const char* label) noexcept {
  if (!dst_alpha_census_on() || !reads_dst_alpha(c)) [[likely]]
    return;
  static std::atomic<uint32_t> n{0};
  const uint32_t k = n.fetch_add(1) + 1;
  if (k <= 64)
    std::fprintf(stderr, "[dstalpha] pipeline %u: blend mode %u src %u dst %u op %u; alpha update %u, dst alpha %u (%s); stages %u, "
                 "alpha compare %u %u op %u %u %u; \"%s\"\n", k, c.blendMode, c.blendFacSrc, c.blendFacDst, c.blendOp, c.alphaUpdate,
                 c.dstAlpha, c.dstAlpha == UINT32_MAX ? "off" : "fixed", c.shaderConfig.tevStageCount,
                 c.shaderConfig.alphaCompare.comp0, c.shaderConfig.alphaCompare.ref0, c.shaderConfig.alphaCompare.op,
                 c.shaderConfig.alphaCompare.comp1, c.shaderConfig.alphaCompare.ref1, label != nullptr ? label : "");
}
void dst_alpha_census_draw(const PipelineConfig& c, uint32_t tag, uint32_t vtxCount, uint32_t prim) noexcept {
  if (!dst_alpha_census_on() || !reads_dst_alpha(c)) [[likely]]
    return;
  static std::mutex m;
  static std::array<uint64_t, 64> seen{};
  static uint32_t used = 0;
  const uint64_t key = (uint64_t)tag << 32 | (uint32_t)c.blendFacSrc << 24 | (uint32_t)c.blendFacDst << 16 | prim << 8 |
                       (c.alphaUpdate ? 1u : 0u);
  std::lock_guard lock(m);
  for (uint32_t i = 0; i < used; ++i)
    if (seen[i] == key)
      return;
  if (used == seen.size())
    return;
  seen[used++] = key;
  std::fprintf(stderr, "[dstalpha] GX draw mark %08x: src %u dst %u, prim %02x, %u vertices; alpha update %u, dst alpha %u; "
               "stages %u, alpha compare %u %u op %u %u %u (reader %u)\n", tag, c.blendFacSrc, c.blendFacDst, prim, vtxCount,
               c.alphaUpdate, c.dstAlpha, c.shaderConfig.tevStageCount, c.shaderConfig.alphaCompare.comp0,
               c.shaderConfig.alphaCompare.ref0, c.shaderConfig.alphaCompare.op, c.shaderConfig.alphaCompare.comp1,
               c.shaderConfig.alphaCompare.ref1, used);
}

void tell_pipeline(const PipelineConfig& config, const gfx::RenderTargetLayout& layout, const PipelineOptions& options,
                   const char* label, const std::string& text, const void* vkId) noexcept {
  dst_alpha_census_pipeline(config, label);
  const float depthBias = (UseReversedZ ? -1.0f : 1.0f) * std::bit_cast<float>(config.polygonOffsetBits);
  const float depthBiasSlopeScale = (UseReversedZ ? -1.0f : 1.0f) * std::bit_cast<float>(config.polygonOffsetScaleBits);
  const float depthBiasClamp = screen::g_hasCoreFeatures ? std::bit_cast<float>(config.polygonOffsetClampBits) : 0.0f;
  const bool writesDepth = config.depthCompare && options.depthUpdate;
  gpu::DepthStencilState depthStencil{
      .format = layout.depthStencilFormat,
      .depthWriteEnabled = writesDepth ? gpu::OptionalBool::True : gpu::OptionalBool::False,
      .depthCompare = config.depthCompare ? to_compare_function(config.depthFunc) : gpu::CompareFunction::Always,
      .depthBias = round_away_from_zero<int32_t>(depthBias),
      .depthBiasSlopeScale = depthBiasSlopeScale,
      .depthBiasClamp = depthBiasClamp,
  };
  if (options.alphaMark) {
    // the alpha marks (pipeline.hpp alpha_mark): one more where the draw lands (255 at most: a mark is any value but 0)
    depthStencil.stencilFront = {.compare = gpu::CompareFunction::Always, .passOp = gpu::StencilOperation::IncrementClamp};
    depthStencil.stencilBack = depthStencil.stencilFront;
    depthStencil.stencilWriteMask = 0xFF;
  }  // (the warp's stencil pins: deleted at STEP F, nogx3b)
  auto blendState = to_blend_state(config.blendMode, config.blendFacSrc, config.blendFacDst, config.blendOp,
                                   config.dstAlpha, options.dstAlphaMode == DstAlphaMode::DualSource);
  const bool familyData = options.dstAlphaMode == DstAlphaMode::BlendData && fzr::form_key::is_family(config.shaderConfig);
  if (familyData && blend_class(config) < 0) {
    // (lane A item 3) a family form of another class: its own factors, its source alpha the second output's (as DualSource)
    blendState = to_blend_state(config.blendMode, config.blendFacSrc, config.blendFacDst, config.blendOp, config.dstAlpha, true);
  } else if (familyData) {
    // (lane A item 3) the one pipeline of every class, the fixed alpha too: colour = src0 + dst x (1 - src1); alpha = src0.a + dA x
    // (1 - src1.a), where the fixed alpha written is src0.a = its value with src1.a = 1 (the record's Data.y, gen_source.cpp)
    blendState.color = {.operation = gpu::BlendOperation::Add, .srcFactor = gpu::BlendFactor::One,
                        .dstFactor = gpu::BlendFactor::OneMinusSrc1};
    blendState.alpha = {.operation = gpu::BlendOperation::Add, .srcFactor = gpu::BlendFactor::One,
                        .dstFactor = gpu::BlendFactor::OneMinusSrc1Alpha};
  } else if (options.dstAlphaMode == DstAlphaMode::BlendData) {
    // THE BLEND MODE AS DATA (gx.hpp DstAlphaMode::BlendData; the shader's two outputs by the record's class, gen_source.cpp):
    // colour = src0 + dst x (1 - src1); alpha = the fixed alpha (src0.a = 1 x the blend constant) or src0.a + dA x (1 - src1.a)
    blendState.color = {.operation = gpu::BlendOperation::Add, .srcFactor = gpu::BlendFactor::One,
                        .dstFactor = gpu::BlendFactor::OneMinusSrc1};
    blendState.alpha = config.alphaUpdate && config.dstAlpha != UINT32_MAX
                           ? gpu::BlendComponent{.operation = gpu::BlendOperation::Add, .srcFactor = gpu::BlendFactor::Constant,
                                                  .dstFactor = gpu::BlendFactor::Zero}
                           : gpu::BlendComponent{.operation = gpu::BlendOperation::Add, .srcFactor = gpu::BlendFactor::One,
                                                  .dstFactor = gpu::BlendFactor::OneMinusSrc1Alpha};
  }
  // (render1-vk52, form_key.hpp (7)) THE TARGETS BOTH WAYS: the depth write is the draw's (its z word), and the normal, object id and
  // motion targets' masks (and the motion-only target's blend) follow it: `noZ` is the targets of a draw that writes no depth, told
  // beside the pipeline's own (the key's neutral z writes depth); the Vulkan walk takes them at such a draw (pipelines.cpp set_draw_z)
  const auto targets_of = [&](bool writesDepth, std::array<gpu::ColorTargetState, gfx::MaxColorAttachments>& colorTargets) {
    for (uint32_t i = 0; i < layout.colorAttachmentCount; ++i) {
      colorTargets[i] = {
          .format = layout.colorAttachments[i].format,
          .writeMask = layout.colorAttachments[i].semantic == gfx::ColorAttachmentSemantic::Normal && writesDepth
                           ? gpu::ColorWriteMask::All
                           : gpu::ColorWriteMask::None,
      };
    }
    // AURORA_GBUF=1 (gbuffer.hpp): the surface's channels from the draws that write depth (the normal buffer's rule), the top
    // draw's from every draw that writes colour; never blended
    for (uint32_t i = 0; i < layout.colorAttachmentCount; ++i) {
      const auto semantic = layout.colorAttachments[i].semantic;
      const bool top = options.colorUpdate;
      if (semantic == gfx::ColorAttachmentSemantic::ObjectId) {
        // (.b, .a: the surface's material and object words, GX_AURORA_SET_DRAW_IDENT, with its .r)
        colorTargets[i].writeMask = (writesDepth ? gpu::ColorWriteMask::Red | gpu::ColorWriteMask::Blue | gpu::ColorWriteMask::Alpha
                                                 : gpu::ColorWriteMask::None) |
                                    (top ? gpu::ColorWriteMask::Green : gpu::ColorWriteMask::None);
      } else if (semantic == gfx::ColorAttachmentSemantic::Motion && layout.colorAttachments[i].format == screen::MotionOnlyFormat) {
        // AURORA_MBLUR (mblur.hpp): the surface's motion alone, from a draw that writes colour and either depth or, unblended, its
        // whole colour (a sky drawn without depth); blended in by the shader's share (0 for a flat draw: what is under it keeps its own)
        const bool surface = top && (writesDepth || config.blendMode == GX_BM_NONE);
        colorTargets[i].writeMask = surface ? gpu::ColorWriteMask::Red | gpu::ColorWriteMask::Green : gpu::ColorWriteMask::None;
        if (surface) {
          colorTargets[i].blend = &kMotionBlend;
        }
      } else if (semantic == gfx::ColorAttachmentSemantic::Motion) {
        colorTargets[i].writeMask = (writesDepth ? gpu::ColorWriteMask::Red | gpu::ColorWriteMask::Green : gpu::ColorWriteMask::None) |
                                    (top ? gpu::ColorWriteMask::Blue | gpu::ColorWriteMask::Alpha : gpu::ColorWriteMask::None);
      }
    }
    colorTargets[gfx::SceneColorAttachmentIndex].blend = &blendState;
    colorTargets[gfx::SceneColorAttachmentIndex].writeMask = to_write_mask(options.colorUpdate, options.alphaUpdate);
  };
  std::array<gpu::ColorTargetState, gfx::MaxColorAttachments> colorTargets{}, noZTargets{};
  targets_of(writesDepth, colorTargets);
  targets_of(false, noZTargets);
  const gpu::FragmentState fragmentState{
      .targetCount = layout.colorAttachmentCount,
      .targets = colorTargets.data(),
  };
  const gpu::RenderPipelineDescriptor descriptor{
      .label = label,
      .vertex = {},  // (the vertices are pulled from storage: no vertex buffers)
      .primitive = to_primitive_state(config.cullMode),
      .depthStencil = layout.depthStencilFormat != gpu::TextureFormat::Undefined ? &depthStencil : nullptr,
      .multisample = gpu::MultisampleState{.count = layout.sampleCount},
      // (render1-b6i, the real shadows' map: a depth-only target with no alpha compare needs no fragment stage at all: the
      // depth is the rasterizer's; a form that discards by its alpha keeps its fragment stage for the discard)
      .fragment = layout.colorAttachmentCount == 0 && !config.shaderConfig.alphaCompare ? nullptr : &fragmentState,
  };
  const gpu::FragmentState noZ{
      .targetCount = layout.colorAttachmentCount,
      .targets = noZTargets.data(),
  };
  vk::tell_pipeline(vkId, text, descriptor, descriptor.fragment != nullptr ? &noZ : nullptr);
}
} // namespace aurora::gx
