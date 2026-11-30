// The generator's shader info (fzr9-move1, CUTOUT PART 1's second table: "MOVES out of the decode units into the renderer"):
// build_shader_info and uniform_offsets, moved here unchanged from lib/gx/shader_info.cpp with the helpers only they use
// (declared where they were: shader_info.hpp). They read the ShaderConfig / ShaderInfo they are given, never the GX state.
#include "../gx/rt_parked.hpp"  // (ray tracing parked: was rt_capture.hpp)
#include <algorithm>
#include "../gx/shader_info.hpp"
#include "form_key.hpp"  // (the texgen axis: data_slots; the families)
#include "uber.hpp"      // (the families: the Program's size)
#include "../gx/rt_parked.hpp"  // (ray tracing parked: was soft_cards.hpp)
#include "../gx/gbuffer.hpp"
#include "../gx/mblur.hpp"
#include <cstring>
#include "../gfx/recording.hpp"

#include <cmath>
#include <bit>
#include <cstdio>
#include <cstdlib>


namespace aurora::gx {
namespace {
constexpr Module Log{"aurora::gx"};

bool is_alpha_bump_channel(GXChannelID id) { return id == GX_ALPHA_BUMP || id == GX_ALPHA_BUMPN; }

void color_arg_reg_info(GXTevColorArg arg, const TevStage& stage, ShaderInfo& info) {
  switch (arg) {
  case GX_CC_CPREV:
  case GX_CC_APREV:
    if (!info.writesTevReg.test(GX_TEVPREV)) {
      info.loadsTevReg.set(GX_TEVPREV);
    }
    break;
  case GX_CC_C0:
  case GX_CC_A0:
    if (!info.writesTevReg.test(GX_TEVREG0)) {
      info.loadsTevReg.set(GX_TEVREG0);
    }
    break;
  case GX_CC_C1:
  case GX_CC_A1:
    if (!info.writesTevReg.test(GX_TEVREG1)) {
      info.loadsTevReg.set(GX_TEVREG1);
    }
    break;
  case GX_CC_C2:
  case GX_CC_A2:
    if (!info.writesTevReg.test(GX_TEVREG2)) {
      info.loadsTevReg.set(GX_TEVREG2);
    }
    break;
  case GX_CC_TEXC:
  case GX_CC_TEXA:
    if (stage.texMapId != GX_TEXMAP_NULL) {
      CHECK(stage.texCoordId != GX_TEXCOORD_NULL, "tex coord not bound");
      info.sampledTexCoords.set(stage.texCoordId);
      info.sampledTextures.set(stage.texMapId);
    }
    break;
  case GX_CC_RASC:
  case GX_CC_RASA:
    if (stage.channelId != GX_COLOR_NULL && stage.channelId != GX_COLOR_ZERO &&
        !is_alpha_bump_channel(stage.channelId)) {
      info.sampledColorChannels.set(color_channel(stage.channelId));
    }
    break;
  case GX_CC_KONST:
    switch (stage.kcSel) {
    case GX_TEV_KCSEL_K0:
    case GX_TEV_KCSEL_K0_R:
    case GX_TEV_KCSEL_K0_G:
    case GX_TEV_KCSEL_K0_B:
    case GX_TEV_KCSEL_K0_A:
      info.sampledKColors.set(0);
      break;
    case GX_TEV_KCSEL_K1:
    case GX_TEV_KCSEL_K1_R:
    case GX_TEV_KCSEL_K1_G:
    case GX_TEV_KCSEL_K1_B:
    case GX_TEV_KCSEL_K1_A:
      info.sampledKColors.set(1);
      break;
    case GX_TEV_KCSEL_K2:
    case GX_TEV_KCSEL_K2_R:
    case GX_TEV_KCSEL_K2_G:
    case GX_TEV_KCSEL_K2_B:
    case GX_TEV_KCSEL_K2_A:
      info.sampledKColors.set(2);
      break;
    case GX_TEV_KCSEL_K3:
    case GX_TEV_KCSEL_K3_R:
    case GX_TEV_KCSEL_K3_G:
    case GX_TEV_KCSEL_K3_B:
    case GX_TEV_KCSEL_K3_A:
      info.sampledKColors.set(3);
      break;
    default:
      break;
    }
    break;
  default:
    break;
  }
}

void alpha_arg_reg_info(GXTevAlphaArg arg, const TevStage& stage, ShaderInfo& info) {
  switch (arg) {
  case GX_CA_APREV:
    if (!info.writesTevReg.test(GX_TEVPREV)) {
      info.loadsTevReg.set(GX_TEVPREV);
    }
    break;
  case GX_CA_A0:
    if (!info.writesTevReg.test(GX_TEVREG0)) {
      info.loadsTevReg.set(GX_TEVREG0);
    }
    break;
  case GX_CA_A1:
    if (!info.writesTevReg.test(GX_TEVREG1)) {
      info.loadsTevReg.set(GX_TEVREG1);
    }
    break;
  case GX_CA_A2:
    if (!info.writesTevReg.test(GX_TEVREG2)) {
      info.loadsTevReg.set(GX_TEVREG2);
    }
    break;
  case GX_CA_TEXA:
    if (stage.texMapId != GX_TEXMAP_NULL) {
      CHECK(stage.texCoordId != GX_TEXCOORD_NULL, "tex coord not bound");
      info.sampledTexCoords.set(stage.texCoordId);
      info.sampledTextures.set(stage.texMapId);
    }
    break;
  case GX_CA_RASA:
    if (stage.channelId != GX_COLOR_NULL && stage.channelId != GX_COLOR_ZERO &&
        !is_alpha_bump_channel(stage.channelId)) {
      info.sampledColorChannels.set(color_channel(stage.channelId));
    }
    break;
  case GX_CA_KONST:
    switch (stage.kaSel) {
    case GX_TEV_KASEL_K0_R:
    case GX_TEV_KASEL_K0_G:
    case GX_TEV_KASEL_K0_B:
    case GX_TEV_KASEL_K0_A:
      info.sampledKColors.set(0);
      break;
    case GX_TEV_KASEL_K1_R:
    case GX_TEV_KASEL_K1_G:
    case GX_TEV_KASEL_K1_B:
    case GX_TEV_KASEL_K1_A:
      info.sampledKColors.set(1);
      break;
    case GX_TEV_KASEL_K2_R:
    case GX_TEV_KASEL_K2_G:
    case GX_TEV_KASEL_K2_B:
    case GX_TEV_KASEL_K2_A:
      info.sampledKColors.set(2);
      break;
    case GX_TEV_KASEL_K3_R:
    case GX_TEV_KASEL_K3_G:
    case GX_TEV_KASEL_K3_B:
    case GX_TEV_KASEL_K3_A:
      info.sampledKColors.set(3);
      break;
    default:
      break;
    }
    break;
  default:
    break;
  }
}
} // namespace

ShaderInfo build_shader_info(const ShaderConfig& config, bool genForm, bool* tooLarge) noexcept {
  if (fzr::form_key::is_family(config)) {
    // THE FAMILY's BLOCK (fzr/form_key.hpp, render1 step 10): every member a draw of the family may read, in this function's
    // order below (gen.cpp block_pass, gen_source.cpp's members): all texgens, maps, konsts and registers, both channels'
    // registers (the ambient ones where lit), the lights where lit, every texgen slot's matrix and post-matrix as data, the
    // Data vec4 and the Program's words; the indirect matrices in an indirect family. The head always holds the arrays' starts
    const u32 fb = fzr::form_key::family_bits(config);
    ShaderInfo info{.uniformSize = 8 + 8 + 64};
    if (config.lineMode != 0) {
      info.uniformSize += 16;
      info.lineMode = config.lineMode;
    }
    for (int attr = 0; attr < config.attrs.size(); attr++)
      if ((attr == GX_VA_PNMTXIDX || (attr >= GX_VA_TEX0MTXIDX && attr <= GX_VA_TEX7MTXIDX)) && config.attrs[attr].attrType == GX_DIRECT)
        info.indexAttr.set(attr);
    info.indexAttr.set(GX_VA_POS);  // (the attributes' forms are data: any of them may be indexed)
    info.uniformSize += sizeof(Mat3x4<float>) * 30;
    info.sampledTexCoords.set(), info.sampledTextures.set(), info.sampledKColors.set(), info.sampledColorChannels.set();
    info.loadsTevReg.set(), info.writesTevReg.set();
    info.uniformSize += MaxTevRegs * sizeof(Vec4<float>);
    info.lightingEnabled = (fb & fzr::form_key::kLit) != 0;
    if (info.lightingEnabled)
      info.uniformSize += 16 + sizeof(Light) * GX::MaxLights;
    info.uniformSize += (info.lightingEnabled ? 8 : 4) * sizeof(Vec4<float>);
    info.kcolorAt = info.uniformSize;
    info.uniformSize += MaxKColors * sizeof(Vec4<float>);
    info.tgData = 0xFF, info.usesData = true, info.usesProg = true;
    info.uniformSize += sizeof(Mat3x4<float>) * 2 * MaxTexCoord + 16 + fzr::uber::ProgramVec4 * 16;
    if (config.fogType != GX_FOG_NONE) {
      info.usesFog = true;
      info.uniformSize += sizeof(Fog);
    }
    info.texScaleAt = info.uniformSize;
    info.uniformSize += MaxTexCoord * sizeof(Vec4<float>);
    if ((fb & fzr::form_key::kInd) != 0) {
      info.usedIndStages.set(), info.usedIndTexMtxs.set(), info.sampledIndTextures.set();
      info.uniformSize += MaxIndTexMtxs * sizeof(Mat2x4<float>);
    }
    info.texBiasAt = info.uniformSize;
    info.uniformSize += MaxTextures * sizeof(Vec4<float>);
    if (config.softCard != 0) {
      info.softCard = config.softCard;
      info.uniformSize += sizeof(Vec4<float>);
    }
    if (gbuffer::on()) {
      info.gbAt = info.uniformSize;
      info.uniformSize += gbuffer::BlockBytes;
    }
    info.uniformSize = gfx::align_uniform(info.uniformSize);
    if (tooLarge != nullptr)
      *tooLarge = info.uniformSize > MaxUniformSize;
    if (info.uniformSize > MaxUniformSize && tooLarge == nullptr)
      Log.fatal("Uniform size exceeds maximum: {} > {}", info.uniformSize, MaxUniformSize);
    return info;
  }

  ShaderInfo info{
      // render/logical viewport size, proj
      .uniformSize = 8 + 8 + 64,
  };

  if (config.lineMode != 0) {
    info.uniformSize += 4 + 4 + 4 + 4; // line_width, line_aspect_y, line_tex_offset, line_texcoord_mask
    info.lineMode = config.lineMode;
  }

  for (int attr = 0; attr < config.attrs.size(); attr++) {
    const auto attrType = config.attrs[attr].attrType;
    if ((attr == GX_VA_PNMTXIDX || (attr >= GX_VA_TEX0MTXIDX && attr <= GX_VA_TEX7MTXIDX)) && attrType == GX_DIRECT) {
      info.indexAttr.set(attr);
    } else if (attrType == GX_INDEX8 || attrType == GX_INDEX16) {
      info.indexAttr.set(attr);
    }
  }

  // 10 position matrices, 10 texture matrices, 10 normal matrices.
  info.uniformSize += sizeof(Mat3x4<float>) * 30;

  for (int i = 0; i < config.tevStageCount; ++i) {
    const auto& stage = config.tevStages[i];
    // Color pass
    color_arg_reg_info(stage.colorPass.a, stage, info);
    color_arg_reg_info(stage.colorPass.b, stage, info);
    color_arg_reg_info(stage.colorPass.c, stage, info);
    color_arg_reg_info(stage.colorPass.d, stage, info);
    info.writesTevReg.set(stage.colorOp.outReg);

    // Alpha pass
    alpha_arg_reg_info(stage.alphaPass.a, stage, info);
    alpha_arg_reg_info(stage.alphaPass.b, stage, info);
    alpha_arg_reg_info(stage.alphaPass.c, stage, info);
    alpha_arg_reg_info(stage.alphaPass.d, stage, info);
    if (!info.writesTevReg.test(stage.alphaOp.outReg)) {
      // If we're writing alpha to a register that's not been
      // written to in the shader, load from uniform buffer
      info.loadsTevReg.set(stage.alphaOp.outReg);
      info.writesTevReg.set(stage.alphaOp.outReg);
    }
  }
  for (int i = 0; i < config.tevStageCount; ++i) {
    const auto& stage = config.tevStages[i];
    // Skip if not enabled
    if (stage.indTexStage >= config.numIndStages) {
      continue;
    }
    const bool usesIndStage = stage.indTexMtxId != GX_ITM_OFF || is_alpha_bump_channel(stage.channelId);
    const bool usesTevTexCoord = stage.indTexMtxId != GX_ITM_OFF || stage.indTexWrapS != GX_ITW_OFF ||
                                 stage.indTexWrapT != GX_ITW_OFF || stage.indTexAddPrev;
    if (usesTevTexCoord && stage.texCoordId != GX_TEXCOORD_NULL) {
      info.sampledTexCoords.set(stage.texCoordId);
    }
    if (usesTevTexCoord && stage.texMapId != GX_TEXMAP_NULL &&
        (stage.indTexMtxId != GX_ITM_OFF || stage.indTexAddPrev)) {
      info.sampledTextures.set(stage.texMapId);
    }
    if (!usesIndStage) {
      continue;
    }
    info.usedIndStages.set(stage.indTexStage);
    const auto& indStage = config.indStages[stage.indTexStage];
    info.sampledTextures.set(indStage.texMapId);
    info.sampledTexCoords.set(indStage.texCoordId);
    info.sampledIndTextures.set(indStage.texMapId);
    // Track which indirect matrix is used
    if (stage.indTexMtxId >= GX_ITM_0 && stage.indTexMtxId <= GX_ITM_2) {
      info.usedIndTexMtxs.set(stage.indTexMtxId - GX_ITM_0);
    } else if (stage.indTexMtxId >= GX_ITM_S0 && stage.indTexMtxId <= GX_ITM_S2) {
      info.usedIndTexMtxs.set(stage.indTexMtxId - GX_ITM_S0);
    } else if (stage.indTexMtxId >= GX_ITM_T0 && stage.indTexMtxId <= GX_ITM_T2) {
      info.usedIndTexMtxs.set(stage.indTexMtxId - GX_ITM_T0);
    }
  }

  // Emboss bump needs its source texcoord generated and a light enabled
  for (int i = 0; i < info.sampledTexCoords.size(); ++i) {
    if (!info.sampledTexCoords.test(i)) {
      continue;
    }
    const auto& tcg = config.tcgs[i];
    if (tcg.type >= GX_TG_BUMP0 && tcg.type <= GX_TG_BUMP7) {
      info.sampledTexCoords.set(tcg.embossSrc);
      info.lightingEnabled = true;
    }
    if (genForm && (tcg.src == GX_TG_COLOR0 || tcg.src == GX_TG_COLOR1))
      info.sampledColorChannels.set(tcg.src == GX_TG_COLOR0 ? 0 : 1);  // (F1: the generated form only)
  }

  info.uniformSize += info.loadsTevReg.count() * sizeof(Vec4<float>);
  for (int i = 0; i < info.sampledColorChannels.size(); ++i) {
    if (info.sampledColorChannels.test(i)) {
      const auto& cc = config.colorChannels[i];
      const auto& cca = config.colorChannels[i + GX_ALPHA0];
      if (cc.lightingEnabled || cca.lightingEnabled) {
        info.lightingEnabled = true;
      }
    }
  }
  if (info.lightingEnabled) {
    // Lights + light state for all channels
    info.uniformSize += 16 + sizeof(Light) * GX::MaxLights;
  }
  for (int i = 0; i < info.sampledColorChannels.size(); ++i) {
    if (info.sampledColorChannels.test(i)) {
      const auto& cc = config.colorChannels[i];
      if (cc.lightingEnabled && cc.ambSrc == GX_SRC_REG) {
        info.uniformSize += sizeof(Vec4<float>);
      }
      if (cc.matSrc == GX_SRC_REG) {
        info.uniformSize += sizeof(Vec4<float>);
      }
      const auto& cca = config.colorChannels[i + GX_ALPHA0];
      if (cca.lightingEnabled && cca.ambSrc == GX_SRC_REG) {
        info.uniformSize += sizeof(Vec4<float>);
      }
      if (cca.matSrc == GX_SRC_REG) {
        info.uniformSize += sizeof(Vec4<float>);
      }
    }
  }
  info.kcolorAt = info.uniformSize;  // (uniform_offsets)
  info.uniformSize += info.sampledKColors.count() * sizeof(Vec4<float>);
  // THE KEY's DATA (fzr/form_key.hpp): the slots whose matrix, post and normalize are the record's; the data vec4 (normalize bits,
  // fog type, alpha references) wherever one of them is read
  info.tgData = static_cast<u8>(fzr::form_key::data_slots(config));
  info.usesData = info.tgData != 0 || config.fogType != GX_FOG_NONE || static_cast<bool>(config.alphaCompare);
  for (int i = 0; i < info.sampledTexCoords.size(); ++i) {
    if (!info.sampledTexCoords.test(i)) {
      continue;
    }
    const auto& tcg = config.tcgs[i];
    if ((info.tgData >> i & 1u) != 0)
      continue;  // (a data slot's post-matrix is its own member TgPost: no array)
    if (tcg.postMtx != GX_PTIDENTITY) {
      u32 postMtxIdx = (tcg.postMtx - GX_PTTEXMTX0) / 3;
      info.usesPTTexMtx.set(postMtxIdx);
    }
  }
  if (info.usesPTTexMtx.any()) {
    info.uniformSize += sizeof(Mat3x4<float>) * MaxPTTexMtx;
  }
  // (THE KEY's DATA: each data slot's TgMtx and TgPost, then the Data vec4: gen.cpp block_pass)
  info.uniformSize += sizeof(Mat3x4<float>) * 2 * std::popcount(static_cast<u32>(info.tgData)) + (info.usesData ? 16 : 0);
  if (config.fogType != GX_FOG_NONE) {
    info.usesFog = true;
    info.uniformSize += sizeof(Fog);
  }
  info.texScaleAt = info.uniformSize;
  info.uniformSize += MaxTexCoord * sizeof(Vec4<float>);
  if (info.usedIndTexMtxs.any()) {
    info.uniformSize += MaxIndTexMtxs * sizeof(Mat2x4<float>);
  }
  info.texBiasAt = info.uniformSize;
  info.uniformSize += info.sampledTextures.count() * sizeof(Vec4<float>);
  if (config.softCard != 0) {
    info.softCard = config.softCard;
    info.uniformSize += sizeof(Vec4<float>);  // soft_card: the depth range of the viewport (least, span), the fade's share
  }
  if (gbuffer::on()) {
    info.gbAt = info.uniformSize;
    info.uniformSize += gbuffer::BlockBytes;  // AURORA_GBUF: the picture before's projection and the draw's identity, last
  }
  info.uniformSize = gfx::align_uniform(info.uniformSize);
  if (tooLarge != nullptr)
    *tooLarge = info.uniformSize > MaxUniformSize;
  if (info.uniformSize > MaxUniformSize && tooLarge == nullptr) {
    Log.fatal("Uniform size exceeds maximum: {} > {}", info.uniformSize, MaxUniformSize);
  }
  return info;
}

UniformOffsets uniform_offsets(const ShaderInfo& info) noexcept {
  // (build_shader_info's sizes, taken in fill_uniform's order: each offset where its part of the block begins)
  const auto rank = [](const auto& bits, u32 i) { u32 n = 0; for (u32 j = 0; j < i; ++j) n += bits.test(j) ? 1u : 0u; return n; };
  UniformOffsets o;
  o.proj = info.lineMode != 0 ? 32u : 16u;
  o.pnPos0 = o.proj + 64u;
  o.texMtx0 = o.pnPos0 + 48u * MaxPnMtx;
  o.pnNrm0 = o.texMtx0 + 48u * MaxTexMtx;
  if (info.sampledKColors.test(0))
    o.kcolor0 = info.kcolorAt;
  if (info.sampledTextures.test(0))
    o.texBias0 = info.texBiasAt + 16u * rank(info.sampledTextures, 0);
  if (info.gbAt != 0)
    o.gbuffer = info.gbAt;
  o.texScale = info.texScaleAt;
  return o;
}
} // namespace aurora::gx

#include "../gx/gx.hpp"
namespace aurora::gx {
// (nogx3b, STEP F: the GX path's state is gone) a texture's size bias with no read of the GX state: shader_info.cpp's
// texture_size_bias took the replaced texture's viewport scale as render viewport / logical viewport of the GX state now; that
// ratio is the host's mapping's own scale (map_logical_viewport is linear: render = logical x scale, the copy target's move
// does not touch the size), so it is taken from the mapping of the logical frame buffer, the same for every viewport
// (equal up to float rounding; only textures with arbitrary mips, the texture packs', have a viewport bias at all)
Vec4<float> size_bias_of(const gfx::TextureBind& tex) noexcept {
  const auto width = static_cast<float>(tex.texObj.width());
  const auto height = static_cast<float>(tex.texObj.height());
  float vpBias = 0.f;
  if (tex.ref && tex.ref->hasArbitraryMips) {
    const auto fb = logical_fb_size();
    const float lw = static_cast<float>(fb.x), lh = static_cast<float>(fb.y);
    const gfx::Viewport r = map_logical_viewport({.left = 0.f, .top = 0.f, .width = lw, .height = lh, .znear = 0.f, .zfar = 1.f});
    const float viewportScale = std::min(r.width / std::max(lw, 1.f), r.height / std::max(lh, 1.f));
    const float replacementScale = static_cast<float>(tex.ref->size.width) / std::max(width, 1.f);
    vpBias = std::log2(viewportScale / std::max(replacementScale, 0.001f));
  }
  return {width, height, tex.texObj.lod_bias() + vpBias, 0.0f};
}
}  // namespace aurora::gx
