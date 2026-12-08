#pragma once
// fzr::gma: F-ZERO GX'S MATERIAL SET-UP, PORTED (render1 step 1; design.md 3 and 4.2, plan section 3). THE GAME LAYER's
// material reader, in one place: program_from_gma is a line-by-line port of the DOL model renderer's material functions
// (decomp d81aab3f0, src/dol): fn_80075908 (the mesh's set-up), fn_80076CD4 (the layers loop), fn_80075D48 (a plain layer),
// fn_80076238 / fn_800764A0 (reflection; its raster-modulated variant behind lbl_801A6D44), fn_8007698C (world specular),
// the bump path (fn_80076CD4's flag 2 branch), fn_80074D88 (indirect, render flag 0x200), fn_80077384 / fn_80077488 (the
// channels, lit / unlit), fn_80075080 (the channel colours), fn_80077240 (the no-texture stage), fn_80075C78 (the blend),
// fn_80077654 / fn_80077714 (the K2 multiply and K3 add post stages), fn_800756B0's per-model part (K2 / K3, the blend).
// Every GX call the DOL's cached wrappers would make is a call of prog::Gx (program.hpp): NO TABLE OF KINDS; every
// combination of record bits the game's code handles is handled because the code is the game's.
//
// INPUT: the records (material::read, unchanged) + the mesh's layer indices + Values: what the game reads from its own globals at
// that mesh draw, and the two parts of the model's own state (lbl_801A3220) the set-up reads, which the model's walk gives at load.
// OUTPUT: prog::Out: (a) the Program, (b) the block's values, (c) the fixed state, (d) the texture words.
// THE POST STAGES are always in the Program (plan section 3): where the game adds no K2 multiply / K3 add, the stage is added
// with the neutral value (K2 = white, K3 = black), so a fade or a flash never changes the text. `gameStages`: the stages the
// game itself sets (the compare's first part); the neutral tail follows.
//
// WHAT IS NOT PORTED (a mesh that needs it is counted and named, never dropped): the material hooks lbl_801A6D40 (game code
// that may add stages after the layers: Out::hooked). (render1-vk82) The DOL's state caches' skipped writes (lbl_801A3220's
// blend words, the wrappers' lbl_801A6D38, the fog register's) are not modelled: every write is taken, as the game means it.
#include <array>
#include <cstdint>

#include "material.hpp"
#include "program.hpp"

namespace aurora::gx::texture {
struct Kept;
}

namespace aurora::fzr::gma {
// The game's globals at a mesh draw (host order; floats as their bits). Guest addresses beside each (decomp d81aab3f0).
struct Values {
  uint32_t version = 1;
  float scene[4] = {1.f, 1.f, 1.f, 1.f};  // lbl_8019F130 +0..+0xC: the scene's colour scale and alpha (dark zones scale it)
  float specScale[3] = {1.f, 1.f, 1.f};   // lbl_801A6D70, lbl_801A6D6C, lbl_801A6D68: the highlight's r, g, b scale
  uint32_t lightMask = 1;                 // lbl_801A6D74: the lit channel's light mask
  uint32_t attnFn = GX_AF_NONE;           // lbl_801A6D64: the lit channel's attenuation function
  uint32_t forceSimple = 0;               // lbl_801A6D58: every mesh the no-texture stage
  uint32_t reflRaster = 0;                // lbl_801A6D44: reflections by fn_800764A0 (raster-modulated)
  uint32_t matHook = 0;                   // lbl_801A6D40: the material hook (a function's guest address; 0 none)
  uint32_t k2On = 0, k3On = 0;            // lbl_801A6D88, lbl_801A6D84: the K2 multiply / K3 add post stages
  uint32_t k2 = 0xFFFFFFFFu, k3 = 0;      // lbl_801A6D80, lbl_801A6D7C: their colours (RGBA8)
  int32_t blendSrcOv = -1, blendDstOv = -1;  // lbl_801A6D60, lbl_801A6D5C: the blend factors' override (-1: the mesh's)
  uint32_t indOn = 0, indK = 0;           // lbl_801A6D54 (the indirect stage's switch), lbl_801A6D50 (its K1)
  float indScale = 0.f;                   // lbl_801A6D4C
  uint32_t batch = 0, meshHook = 0;       // lbl_801A6D94 (a batched run: no set-up), lbl_801A6D90 (the mesh hook: shadows)
  uint32_t cullBase = 0;                  // lbl_801A6D98
  uint32_t fogUnit = 1, fogType = 0;      // lbl_8019E250 +0x2C bit 0 (the fog unit's switch), +0xC (the fog's type when on)
  // (render1-vk82) THE MODEL's STATE the set-up reads (lbl_801A3220, set per model by fn_800756B0): +0x10 the model's first mesh's
  // specular colour (bytes r, g, b, a: the world specular's K1), +0x34 .. +0x38 the layers' texture indices loaded so far in the model's
  // walk (0xFFFF none: fn_800756B0's reset)
  uint8_t modelSpec[4] = {};
  uint16_t layerLoaded[3] = {0xFFFF, 0xFFFF, 0xFFFF};
  // (render1-a1b) the venue hook fn_1_D523C's memory (main.rel mdlload: the material hook 0x8028F978)
  uint8_t meshCode = 0;                   // the mesh header's +0x15 (the hook's mode: 2 never, 1 always, else when its words moved)
  int32_t hookSel = -1;                   // its block's sel[fn_1_5910's port] (-1: no stage)
  uint32_t hookTex = 0, hookFrame = 0;    // its texture objects: the block (lbl_1_data_2A7E0.unk_3C + 0xC140), the animated frame
  // (render1-a3c) Big Blue's hook fn_1_FBFE4's state (the capture's cas block: 5 entries of 48 bytes, the palette table at +240)
  uint8_t cas[0x128] = {};
};
static_assert(sizeof(Values) % 4 == 0);
// Guest addresses of the game's fixed texture objects the set-up loads (texture words of maps it fills itself)
inline constexpr uint32_t kRampTexObj = 0x8019F200;      // fn_8007698C: the world specular's ramp (map 0)
inline constexpr uint32_t kIndTexObj = 0x8019F158;       // fn_80074D88: the distortion map
inline constexpr uint32_t kIndColourTexObj = 0x8019F040; // fn_80074D88: the distorted picture
// (render1-vk87) THE COLOURS THAT MOVE: a colour register the set-up loads from a value that moves without changing the program (the
// scene colour and alpha, the mesh header's colours, K1 / K2 / K3, the highlight's scale), named by its rule (Fixed: loaded from what
// the program is made of). live_colour() is that rule; program_from_gma loads each such register through it, so a client that keeps
// the program makes the register again from the values of the draw it draws
enum class Src : uint8_t { Fixed, LitAmb, LitMat, UnlitReg, SpecK1, IndK1, K2, K3 };
struct Live {
  std::array<Src, 4> konst{}, tevReg{};
  std::array<Src, 2> chanAmb{}, chanMat{};
};
uint32_t live_colour(Src s, const material::Records& rec, const Values& v) noexcept;
struct Out : prog::Out {
  Live live;                   // (render1-vk87) the block's registers that move, by their rule
  uint32_t gameStages = 0;    // the stages the game's own code sets (the post stages it adds included)
  uint32_t layerStages = 0;    // the stages before the post stages (the game's K2 / K3 stages follow in that order; ours: K2 at
                               //   layerStages, K3 at layerStages + 1, always)
  uint32_t layersSet = 0;      // layers the loop set up (fn_80076CD4's return)
  bool hooked = false;         // a material hook NOT PORTED would run after the layers (lbl_801A6D40): its stages are not here
  uint32_t hook = 0;           // the material hook's address (ported or not)
  uint32_t hookStages = 0;     // the stages a ported hook added
  bool notInterpreted = false; // the game does no set-up for this mesh (batched run, a mesh hook not ported): the state is the run's
  uint8_t neutralTail = 0;     // bit 0: a neutral K2 stage added, bit 1: a neutral K3 stage added
  uint8_t cullList[2] = {};    // fn_80078D60's value for list 0 / 1 (the raw cull register value)
  // (render1-vk90) THE HOOKS' SLOTS: a ported hook's matrices and textures are values of the STATE's hooks' block (gfx_fzr_geom.c
  // hook_block); the program names where each lands: by TEXMTX / PTTEXMTX index and indirect matrix, the block's matrix slot + 1
  // (0: not the hook's); a texture as kHookTex0 + its slot in texObj
  uint8_t hookTexMtx[10] = {}, hookPost[20] = {}, hookInd[3] = {};
};
// false (why): the records cannot be set up (a layer count past 3)
bool program_from_gma(const material::Records& rec, const std::array<uint16_t, 3>& layerIndex, const Values& v, Out& out,
                      const char** why = nullptr, gx::ShaderConfig* cfg = nullptr) noexcept;
}  // namespace aurora::fzr::gma

namespace aurora::fzr::gma {
// the venue's material hooks the port knows (guest addresses: main.rel's .text at 0x801BA73C, the fixed load of sim_image.h)
inline constexpr uint32_t kHookColour = 0x80248AE0;   // fn_1_8E3A4 (car.c): a machine's colour change (writes the mesh header)
inline constexpr uint32_t kHookPaint = 0x8030C3D8;    // fn_1_151C9C (bg_aur.c): the same for the select screens, Customize, the
                                                     //   interview (the game runs both: sim_rules_geom.c HOOK_COLOUR / HOOK_PAINT)
inline constexpr uint32_t kHookHaze = 0x8028F978;     // fn_1_D523C (mdlload.c): one indirect DECAL stage of an animated map
inline constexpr uint32_t kHookFlat = 0x80210E60;     // fn_1_56724 (objput.c, "return 1"): the silhouettes' MESH hook (lbl_801A6D90)
inline constexpr uint32_t kHookCas = 0x802B6720;      // fn_1_FBFE4 (bg_cas.c, Big Blue): its layers' palette stages (indirect)
inline constexpr uint32_t kHookSand = 0x802A2F38;     // fn_1_E87FC (phys.c, Sand Ocean): one DECAL stage of a light map from the position
inline constexpr uint32_t kHookWarp = 0x802BE23C;     // fn_1_103B00 (bg_common.c): an indirect warp of stage 0 (at rest: its matrix 0)
inline constexpr uint32_t kHookEmblem = 0x802B768C;   // fn_1_FCF50 (bg_cas.c): the emblems' MESH hook, fn_1_FCA10's 4-stage material
inline constexpr uint32_t kHookTex0 = 0xFFFFFF00;     // a hook's texture slot k: the object kHookTex0 + k (the block's, by row)
inline uint32_t b32_of(const uint8_t* p) noexcept { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
}  // namespace aurora::fzr::gma

namespace aurora::fzr {
struct Hooks;
namespace imm {
struct Record;
struct Span;
}  // namespace imm
}  // namespace aurora::fzr
namespace aurora::fzr::gen {
struct Values;
}
namespace aurora::fzr::form_key {
struct Data;
}

namespace aurora::gx {
struct PipelineConfig;
}
namespace aurora::gfx {
struct TextureBind;
}
