#pragma once
// fzr::material: the ONE material module of fzr's model engine (native-render fzr2/PLAN.md "The engines" 1; owner: P2, the course
// part). A material is OUR OWN WGSL shader made from a GMA mesh's own records (the mesh header and its layer records, as the game's
// model renderer reads them: fn_80075908, fn_80076CD4 and the layer kinds), NOT an emulation of the TEV state the game's set-up
// writes. Every part that draws GMA models (the course, course objects, scenery, sky, machines, pilots, the Garage room, the menu
// backdrops, select screens) draws them with this module: "reuse, never a second version". Where it lacks something, ask P2
// (fzr2/REQUESTS.md, "-> course/material").
//
// What a material is:
// - its KEY (key()): a hash of Desc, the canonical description of everything that changes the shader or the pipeline: the layers'
//   kinds and ops, lit / unlit, vertex colours, fog, cull, blend factors, depth mode, destination alpha, the vertex layout. Two
//   meshes with equal keys draw with one pipeline; instancing runs are by (retained mesh, key).
// - its CLASS (Class): Opaque (blending reduces to a replace for every pixel it can write and it writes depth: its draws may be
//   reordered and instanced across the game's order), Blended (the game's order kept: GMA meshes always draw with GX_BM_BLEND, so
//   this is the default; only a proof makes a mesh Opaque). GMA materials have no alpha test (alpha compare ALWAYS, fn_8007001C).
// - its TEXTURES: one per layer, through Aurora's texture path (so texture packs and the content cache apply): the game loads
//   layer n's GXTexObj into map n (fn_80076CD4), so at a draw the GX path settled, fzr::texture_of(n) is that layer's texture.
//   Textures and samplers are two bind groups (samplers deduplicated: decomp-notes/from-drawbatch.md).
// - its per-draw PARAMETERS (Params): one slot a draw (an instance): matrices, colours, alpha, scroll matrices, the light and fog
//   indices. Values, never in recorded commands. Until P0's fzr::Slots exist, a part pushes its Params array per frame
//   (gfx::push_storage) and indexes it by instance.
// - its FRAME block (Frame): one a picture: the projection, the lights and fogs the frame's draws index.
//
// Threads: describe(), key(), get() on the stream thread (where the records are read); set_pipeline() and the bind group calls
// on the render worker, inside a part's draw callback (gfx::DrawCallback). Pipelines are made for each target layout met
// (MSAA, the motion attachment, HDR colour), on first use, and kept for the run.
//
// Status (2026-11-21): kinds Plain (colour ops 0-4, alpha ops 0-5), AlphaMask, Reflection (sphere map, add or multiply),
// world specular (fn_8007698C: two entries, Specular then SpecularTex, while the mesh's textures stay at most 3). A lit material
// on a batch lights at the pixel under the host's Per-pixel lighting (Desc::pad[1]), at the vertex otherwise. A stitched model
// (attr 4: a vertex picks one of ten bones) is a material on batches (section 6, "STITCHED meshes"). Bump (emboss), render
// flag 0x200 (indirect distortion) and skinned models (attr 8) are NOT materials yet: describe() returns false and the GX
// path keeps those meshes.
#include <array>
#include <cstdint>
#include <string>

#include "../gfx/texture.hpp"
#include "../gx/pipeline.hpp"
#include "aurora/gfx.hpp"
namespace aurora::fzr::material {

// ---- 1. The source: a GMA mesh's records, read from the game's memory (big-endian there; host order here) ----
// Where they are: the drawing library's mesh draw fn_800789D8(model, mesh, layers) gets all three addresses (a rule row there
// tells them: native gfx_fzr_course.c op MESH); `layers` is the model's layer records (model + 0x40).
struct Source {
  uint32_t model = 0;   // the GCMF model (guest address): +4 attributes (1 16-bit vertices, 4 stitched, 8 skinned)
  uint32_t mesh = 0;    // the mesh header (0x60 bytes)
  uint32_t layers = 0;  // the model's layer records (0x20 each)
};
struct LayerRecord {
  uint32_t flags = 0;    // +0x00 layer flags (kind bits 0x1 reflection, 0x2 bump, 0x2000 alpha mask, 0x8000 world specular, ...)
  uint16_t texture = 0;  // +0x04 the texture's index in the model's TPL
  int8_t lodBias = 0;    // +0x06
  uint8_t aniso = 0;     // +0x07
  uint32_t texObj = 0;   // +0x08 the GXTexObj at runtime (0: the game skips the layer)
  uint8_t reflK = 0;     // +0x0C reflection strength (flag 0x100000; else 0x80)
  uint32_t combine = 0;  // +0x10 bits 0-3 colour op, 4-7 alpha op, 8-9 scroll entry
};
struct Records {
  uint32_t modelAttrs = 0;   // model +0x04
  uint32_t renderFlags = 0;  // mesh +0x00 (0x1 unlit, 0x2 two-sided, 0x4 no fog, 0x8 mesh colours, 0x20/0x40 blend from +0x40,
                             //   0x80 simple (no textures), 0x100 vertex colours, 0x200 indirect distortion)
  uint32_t matColor = 0, ambColor = 0, specColor = 0;  // mesh +0x04, +0x08, +0x0C (RGBA8)
  uint8_t alpha = 255;       // mesh +0x11
  uint8_t layerCount = 0;    // mesh +0x12 (at most 3)
  uint8_t dlFlags = 0;       // mesh +0x13 (1/2 the two lists, 4/8 the stitched pair)
  uint32_t vtxAttrs = 0;     // mesh +0x1C (GX attribute bits: 0x800 colour, 0x2000.. UV 0-2, 0x02000000 NBT)
  uint32_t blend = 0;        // mesh +0x40 (bits 0-3 source factor, 4-7 destination: GXBlendFactor)
  float distortion = 0;      // mesh +0x3C
  std::array<LayerRecord, 3> layer{};
};
// The records of `src` read from the game's memory (recomp::resolve_guest_address, the stream thread, in the layer being decoded:
// the same memory the GX path's textures are read from). False: not resolvable (nothing usable).
bool read(const Source& src, Records& out) noexcept;

// ---- 2. The description (canonical; its hash is the key) ----
// A world specular layer of the records (flag 0x8000, fn_8007698C: two TEV stages, two textures) is TWO entries here, each with
// its own texture, sampler and coordinate: Specular (the highlight: the game's own ramp texture, looked up by the normal toward
// the light, times the highlight colour K1 = the mesh's specular colour x the scene's: a value, taken at each draw) and right
// after it SpecularTex (the layer's own texture, looked up by the normal: out = prev + texture x highlight). So a mesh with a
// specular layer and two more layers has FOUR entries (batch 4c: the bindings, the table and the record hold four textures a
// material); only two specular layers beside a third layer would need a fifth: describe() refuses that.
enum class Kind : uint8_t { Plain = 0, Reflection = 1, Specular = 2, AlphaMask = 3, Bump = 4, SpecularTex = 5 };
enum class Class : uint8_t { Opaque = 0, Blended = 1 };
struct LayerDesc {
  uint8_t kind = 0;         // Kind
  uint8_t colorOp = 0;      // Plain: 0 mul, 1 add, 2 sub, 3 keep, 4 decal by texture alpha
  uint8_t alphaOp = 3;      // Plain: 0 mul, 1 add, 2 sub, 3 keep, 4 texture, 5 one
  uint8_t scroll = 0;       // by the records (describe): 0 none, 1 + scroll entry (0-3: TEXMTX2, 7, 8, 9). The engine (models.cpp)
                            //   sets it to the first row of the layer's texgen matrices in Params::tex (0-7), with `tg`
  uint8_t maskChannel = 0;  // AlphaMask: 0 r, 1 g, 2 b, 3 a. Specular: the highlight colour's row in Params::tex (the engine's)
  uint8_t reflMul = 0;      // Reflection: 1 multiplies (flag 0x400000), 0 adds (k in Params::konst[konst_at(desc, entry)])
  uint8_t texCoord = 0;     // the UV set it reads (layer n reads set n by the records; the engine sets the game's texgen's)
  uint8_t tg = 0;           // the coordinate's texgen (set by the engine from the GX state at the draw): 0 the UV set as it is;
                            //   else bits 0-1 the source (0 the UV set, 1 the model-space normal, 2 the model-space position,
                            //   3 the lit normal: the normal times the draw's normal matrix, normalized: what a 3x4 first
                            //   matrix equal to the normal matrix, normalized, gives; it takes no rows, and the engine checks
                            //   the two matrices equal at each draw),
                            //   4 a first matrix (2 rows), 8 it is 3x4 (3 rows; divided by the third component at the pixel),
                            //   16 normalized, 32 a post matrix (3 rows), 64 nothing else (a normal or position as it is),
                            //   128 the post matrix takes 2 rows (its third is 0 0 0 1, checked by the engine at each draw)
};
// Where each vertex attribute sits in the GX vertex bytes the retained mesh holds (all DIRECT, big-endian), from the vertex
// descriptor and format the mesh's lists were converted under (gx VtxFmt / vtxDesc at the draw)
struct VertexLayout {
  uint8_t stride = 0;
  uint8_t pnmtxAt = 0xFF;              // u8 matrix index (stitched; 0xFF none)
  uint8_t posAt = 0, posType = 0, posFrac = 0;  // posType: GXCompType (GX_F32 4, GX_S16 3, ...); 3 components
  uint8_t nrmAt = 0xFF, nrmType = 0, nrmNbt = 0;  // 0xFF: none; nrmNbt 1: normal, binormal, tangent (bump)
  uint8_t clrAt = 0xFF, clrType = 0;   // GXCompType of colour 0 (GX_RGBA8 5, ...); 0xFF none
  std::array<uint8_t, 3> texAt{0xFF, 0xFF, 0xFF}, texType{}, texFrac{};
  uint8_t pad = 0;
};
// The draw site's part of the pipeline (read where the game sets it: the course loop's placement flags, fn_1_56000's z mode,
// fn_1_566EC's destination alpha, fn_80078D60's cull for each list)
struct Site {
  uint8_t cull = 0;        // GXCullMode of this list's call (fn_80078D60: DL0 front, DL1 back, none when two-sided)
  uint8_t zCompare = 1, zUpdate = 1;  // (placement 0x800: update off)
  uint8_t dstAlpha = 0;    // 1: the constant destination alpha is written (its value Params::dstAlpha: 255 or 128, the shadows' mask)
  uint8_t translucentList = 0;  // the mesh is in the model's translucent list
  uint8_t alphaOne = 0;    // the caller proved the draw's alpha 1 (mesh alpha x scene alpha x fade, textures' alpha): may be Opaque
  uint8_t alphaWrite = 1;  // the EFB's alpha is written (GX alpha update on and an EFB format with alpha): else left as it is
  // How the fixed destination alpha (dstAlpha) reaches the EFB, as the GX path's pipeline_options: 1 the draw writes it itself
  // (the shader's alpha 1 into the blend constant: DstAlphaMode::Replace, a draw whose colour does not blend by its own alpha);
  // 2 the alpha marks (gx pipeline.hpp alpha_mark: the colour draw marks the stencil, alpha write off; the recorder's fill
  // writes the alpha later; the part tells gfx::alpha_marks_gx_draw for it). 0: no fixed alpha (dstAlpha must be 0 then)
  uint8_t alphaMode = 0;
  // the GX channels at the draw take the colour from the vertex and the alpha from the alpha channel's material register
  // (GX_COLOR0 matSrc VTX, GX_ALPHA0 matSrc REG): a mesh with vertex colours then takes Params::matColor.a as its alpha
  uint8_t alphaReg = 0;
};
constexpr uint32_t kLayers = 4;  // textures a material (entries of Desc::layer; table::kMaps)
struct Desc {
  std::array<LayerDesc, kLayers> layer{};
  uint8_t layers = 0;
  uint8_t cls = 1;                      // Class
  uint8_t lit = 0, vtxColor = 0, matColor = 0, fog = 1;  // matColor: the mesh's colours (render flag 0x8 / 0x80)
  uint8_t cull = 0, blendSrc = 4, blendDst = 5;  // GXCullMode; GXBlendFactor (SRCALPHA, INVSRCALPHA by default)
  uint8_t zCompare = 1, zUpdate = 1, dstAlpha = 0;
  uint8_t alphaWrite = 1;               // Site::alphaWrite (the write mask's alpha)
  uint8_t alphaMode = 0;                // Site::alphaMode
  uint8_t alphaReg = 0;                 // Site::alphaReg, for a mesh with vertex colours
  // one more stage after the layers', set by the engine from the GX state at the draw (the game's add / multiply colour over
  // the finished material, fn_80077714 / fn_80077654: the machines' flash): bits 0-1: 1 out = prev + colour (rgb and the alpha
  // the stage adds, 0 when it passes the alpha on), 2 out = prev x colour (rgb and the alpha it multiplies in, 1 when passed on); bits 4-6: the colour's row in Params::tex (its
  // value is taken at each draw)
  uint8_t post = 0;
  // pad[0]: the engine's cull as data (1: the instance record's cull bits drop the faces in the pixel stage; models.cpp, the
  // pixel stage in material.cpp); pad[1]: 1: a lit material's lighting is computed for each pixel (the host's Per-pixel
  // lighting, gx::ppl_on(), as the GX path's shader.cpp: the view-space position and normal interpolated, the normal
  // normalized again, the same lights; set by the engine, batches only); pad[2-3] spare (Desc stays a whole number of words:
  // it is compared as bytes)
  uint8_t pad[4]{};
  VertexLayout vtx{};
};
static_assert(sizeof(Desc) % 4 == 0);
// Where entry `i`'s reflection strength sits in Params::konst: its own component for entries 0-2. konst.w holds bits (the
// samplers' places, the cull), so a FOURTH entry's strength sits in the component of the Specular (highlight) entry, which
// reads none and is always there when a material has four entries (the game's records hold three layers)
inline uint32_t konst_at(const Desc& d, uint32_t i) noexcept {
  if (i < 3)
    return i;
  for (uint32_t k = 0; k < 3; ++k)
    if (d.layer[k].kind == static_cast<uint8_t>(Kind::Specular))
      return k;
  return 0;
}
// The description of a mesh at a draw. False (why: a short reason, for the stats): not a material of ours (indirect
// distortion, stitched or skinned models, an unknown kind or op): the GX path keeps that mesh.
bool describe(const Records& rec, const Site& site, const VertexLayout& vtx, Desc& out, const char** why) noexcept;
// (stream thread) the vertex layout of GX vertex format `fmt` under the GX state's vertex descriptor now (every attribute DIRECT;
// false: an indexed attribute, or a type v1 does not read)
bool vertex_layout(uint8_t fmt, VertexLayout& out) noexcept;
// (engine9, CUTOUT M1) the same from a draw's own KEY (gx::PipelineConfig: its shader config's attributes), no GX state read
bool vertex_layout(const gx::PipelineConfig& key, VertexLayout& out) noexcept;
uint64_t key(const Desc& desc) noexcept;
// TEV stages the game's own set-up gives this description (fn_80075908's count, the scene's post stages not included): a part
// compares it with the GX state at the draw and leaves a draw with more stages (a fade's post stages) to the GX path
uint32_t gx_stages(const Desc& desc) noexcept;

// ---- 3. Per draw: a slot (std430, 16-byte aligned; an instance's) ----
struct alignas(16) Params {
  std::array<float, 12> pos{};      // position matrix, 3x4 rows: model to view (GX_PNMTX0 as the game loads it: mtxA)
  std::array<float, 12> nrm{};      // normal matrix, 3x4 rows (as GX: mtxA's 3x3, not inverse-transposed)
  std::array<float, 12> prevPos{};  // the object's own position matrix in the picture before (its own move); = pos: none
  std::array<std::array<float, 8>, 4> tex{};  // 8 rows (vec4): the layers' texgen matrices as the game loaded them, each layer's
                                              //   from row LayerDesc::scroll (first matrix 2 or 3 rows, then a post matrix's 3)
  std::array<float, 4> matColor{};  // the channel's material colour (0-1); .a: mesh alpha x scene alpha x fade (the raster alpha)
  std::array<float, 4> ambColor{};  // the channel's ambient
  std::array<float, 4> konst{};     // .xyz: the layers' reflection strengths k (0-1; konst_at); .w: bits (batches: layer i's
                                    //   sampler place at bit 4 i, 0-15; the cull at bits 16-17)
  std::array<float, 4> specColor{};
  uint32_t vtxAt = 0;     // the mesh's first vertex byte in the shared vertex buffer (vertex i at vtxAt + i * stride)
  uint32_t light = 0;     // into the Light array: bit i of lightMask -> lights[light + i]
  uint32_t lightMask = 0;
  uint32_t dstAlpha = 255;
  std::array<float, 4> lodBias{};   // each layer's LOD bias, as the GX path samples (shader_info texture_size_bias .z: the
                                    //   texture object's bias, plus a replacement's viewport bias)
  std::array<float, 8> refl{};      // 2x4 rows: the reflection layers' texgen matrix (GX: model-space normal, w 1, times the
                                    //   game's matrix: its TEXMTX / PNMTX as loaded); identity rows when none
  float alphaAmb = 1.f;     // the alpha channel's lighting (GX_ALPHA0, lit materials): its ambient alpha,
  uint32_t alphaLit = 0;    //   on (else the raster alpha is the material alpha alone),
  uint32_t alphaMask = 0;   //   its lights (bit i: lights[light + i], each adding its colour's alpha x diffuse x attenuation)
  uint32_t pad2 = 0;
};
static_assert(sizeof(Params) == 416);

// ---- 4. The frame block (a uniform; one a run of draws under one projection and fog) and the lights (a storage array) ----
struct alignas(16) Light {
  std::array<float, 4> pos{}, dir{}, color{}, cosAtt{}, distAtt{};  // GX's (view space, as loaded; color 0-1); pos.w: GXAttnFn
};
static_assert(sizeof(Light) == 80);
struct alignas(16) Frame {
  // matrices row-major, used as the GX path's shader uses its own (clip = proj x view-space position, column vectors).
  // Laid out as a GX record for the redraw (fzr::note_view_draw: the projection at +16, AURORA_GBUF's Block at +80), so the
  // pictures between and the motion blur patch proj and prevProj as they patch a GX draw's block (part_course.cpp notes each).
  std::array<float, 4> head{};      // (unused: the GX record's place before its projection)
  std::array<float, 16> proj{};     // +16: the projection as the GX path's uniform block holds it (Aurora's depth range, reversed Z)
  std::array<float, 16> prevProj{}; // +80: gbuffer::Block::prevProj, the picture before's (the redraw writes it; = proj: none)
  std::array<uint32_t, 4> blockId{};// +144: gbuffer::Block::id (.w bit 0: the host holds this draw still, no motion)
  std::array<float, 16> corr{};     // +160: identity (a correction of the view space; the redraw corrects proj itself)
  std::array<float, 4> fogColor{};  // GX fog colour
  std::array<float, 4> fog{};       // .x GXFogType (0 none), .y a, .z b, .w c (as the GX path's Fog uniform)
  std::array<float, 4> target{};    // .xy the render viewport's size in pixels (the motion attachment), .z 1: perspective
};
static_assert(sizeof(Frame) == 272);
constexpr uint32_t FrameProjAt = 16, FrameBlockAt = 80;

// ---- 5. Drawing (render worker, inside a part's draw callback) ----
// (render worker) group 1: the layers' textures (views only); group 2: their samplers, deduplicated by their descriptors. Kept
// across frames by the views' identity (a few hundred a course); a texture that went away makes a new group.
struct Textures {
  std::array<gfx::TextureHandle, kLayers> view{};
  std::array<gpu::SamplerDescriptor, kLayers> sampler{};
  uint32_t count = 0;
};
// a line of the module's counts (materials, pipelines, groups) for AURORA_PART_STATS
std::string stats_line();

// ---- 6. On the core's batches (batch.hpp; INTERFACE.md "material" v2) ----
// A batch instance's values: its slot (fzr::Slot: mv = Params::pos, the motion class, user0 = where its data starts) and
// BatchVec4 vec4 of data (fzr_data at user0), only what a batch draw reads of Params (the position is the slot's mv, the motion
// the core's): 0 nrm 3x4; 3 its matrix relative to the engine's anchor (an instance seen first: models.cpp, Slot::user1); 6 the
// layers' texgen matrices' rows (Params::tex, 8); 14 matColor; 15 ambColor; 16 konst; 17 vtxAt, light, lightMask, dstAlpha;
// 18 lodBias; 19 alphaAmb, alphaLit, alphaMask, the fog's place. Params::light: the first of its 8 lights in fzr_data (5 vec4
// each: Light as laid out above); the fog's place: its colour and its fog (Frame::fogColor, Frame::fog), 2 vec4, shared by the
// frame's instances of one fog. The camera, the viewport and the pictures between: the core's.
constexpr uint32_t BatchVec4 = 21;  // (20: the layers' texture words, section 7's table form)
constexpr uint32_t LightVec4 = 5;
// STITCHED meshes (pilots; batch 4c): a mesh whose vertices carry a matrix index (VertexLayout::pnmtxAt: GX_VA_PNMTXIDX, the
// game's GX_PNMTX0..9 as fn_80078C28 / fn_80078BC4 load them) picks one of Bones bones a vertex. An instance's bones are a
// set of Bones x BoneVec4 vec4 in fzr_data, in a range of the engine's own (models.cpp Engine::bones); its place is the bits of
// the w of the record's vec4 0 (the normal matrix's row 0: its w is read by nothing else). A bone: 0 its position matrix
// RELATIVE TO THE SLOT'S mv (mv^-1 x PNMTX k, 3 rows: the slot's matrix times it is the bone's, so the core's camera, class
// corrections and pictures between apply as to a rigid body), 3 the same of the TRUE FRAME BEFORE (times the slot's "before":
// where the bone was: the motion vector's place before), 6 its normal matrix (GX's, 3 rows, to view space). Batches only.
constexpr uint32_t Bones = 10, BoneVec4 = 9;

// ---- 7. State-less draws on the core's batches (batch 4a: one Draw a mesh that sets nothing) ----
// THE FIXED SAMPLER SET: every batch pipeline has ONE sampler group layout (kSamplerSet filtering samplers) and its items the
// same group, so the core records it once a bundle; a layer's sampler is picked in the shader by its place in the set, 4 bits a
// layer in the instance record (the bits of konst.w: layer i's place at bit 4 i). A course uses more than 16 samplers (Loop
// Cross: 9 wrap pairs x 2 anisotropies, even with the LOD clamps made one), so the set has PAGES: a page is a group of 16; a
// draw's samplers (at most 4) all sit in one page (a sampler may sit in several), the first page that holds them all or has
// room; the group changes only where a draw's page differs from the draw before's (page 0 holds the common ones).
// AURORA_FZR_MODELS_SAMPLERS=0: a sampler group a material's sampler set, as before (then batch_samplers).
constexpr uint32_t kSamplerSet = 16;
// (stream thread) the places of a draw's `count` samplers (at most 8; bits 4 i: the i-th's) and their page
uint32_t sampler_places(const gpu::SamplerDescriptor* d, uint32_t count, uint32_t& page) noexcept;
// (render1-vk7, AURORA_BACKEND=vk) the page as a Vulkan set's content (vk/sets.hpp: binding n the page's sampler n, our own
// VkSamplers; no Dawn object made): the item's vkSets entry where the Dawn path has batch_sampler_set's group
uint64_t vk_sampler_set(uint32_t page) noexcept;
// (render1-vk93, any thread) the page's NEWEST content (a page only grows: every place an older content gave is the same in it), so
// draws of every material of one page bind one set; 0: none yet
uint64_t vk_sampler_newest(uint32_t page) noexcept;
// THE TEXTURE TABLE (the core's lib/fzr/table.hpp, INTERFACE.md section 9; batch 4b): a second batch pipeline of the material
// whose layers sample the core's table (the pool's class arrays in ONE group the core binds once a bundle in its Array form,
// where the classes change in its Classes form) by a TEXTURE WORD a layer in the instance record (vec4 20: layer i's word
// in component i; table::word: the layer in its class's array, the class's index in the table). Its groups: 1 the table
// (BatchItem::table, tableGroup 1; groups[0] null), 2 the sampler page, 3 the vertices: table::layout(), the one sampler
// layout and the vertex layout are the same three objects for EVERY material, so every table pipeline has ONE pipeline
// layout. A draw whose textures are not all in the table (the pool refuses EFB copies, dynamic and replaced textures) keeps
// the form above with its own texture group, on the one texture layout of four (material.cpp g_texOne): a second pipeline
// layout, met only at those draws. On by default where the table has a form; AURORA_FZR_MODELS_TABLE=0: every draw its own
// texture group (then that one layout for all); AURORA_FZR_MODELS_ONELAYOUT=0: a texture layout a layer count, as before 4b.

// ---- 9. GENERATED materials' plumbing (batch 6: ONE seam, the generator's own: gx GenForm + lib/fzr/gen.*; the second ----
// version that stood here in batch 5, GenState / GenForm / gen_get / gen_prelude / gen_fetch, is deleted) ----
}  // namespace aurora::fzr::material
