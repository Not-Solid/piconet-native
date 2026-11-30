#pragma once
// fzr::imm_state (render1-vk104, STAGE 2 rules 2 and 3: what-made-it-run.md 10.N session 2; render1-vk105, session 3: THE SHAPE IS WHAT
// KEYS THE FORM): the immediate rows' state, decoded on the game thread by the export aurora_present_fzr_imm_state (imm_state.cpp: its
// records SHAPE 6, VALUES 7 and PROGRAM 9 are written into the run before the rows); the render worker's side of them here. CORE:
// GameCube-generic.
#include "shadow.hpp"

#include <cstdint>

namespace aurora::fzr::imm_state {
constexpr uint32_t kSigWords = 116;  // the structural words a SHAPE record carries (imm_state.cpp struct_sig)
constexpr uint32_t kProgWords = 104;  // a PROGRAM record's words (uber.hpp's Program: ProgramVec4 x 4)
// THE FORM's DATA (a VALUES record's part 0, FZR_REC_FORM): what of a row's state is NOT its form key but the draw reads (form_key.hpp
// Data, what canon() takes out of the key: the texgens' matrix / post indices, their normalize bits, the fog type, the alpha compare's
// references, the destination alpha's value, the blend word, the z word; and the row's own: the maps its stages sample, its
// triangles turned, its attributes indexed, every triangle culled; the PROGRAM it reads by its id in the frame)
struct FormData {
  uint8_t tgMtx[8], tgPost[8];
  uint8_t tgNorm, fogType, alphaRef[2];
  uint32_t dstAlpha, blend, z, maps, flags, prog;  // flags: 1 reversed, 2 indexed attributes, 4 culled whole
};
constexpr uint32_t kFormReversed = 1, kFormIndexed = 2, kFormCulled = 4;
// a VALUES record's body (`size` bytes: its version, its parts' mask (u64), the parts) laid over `v` and `form` (only the parts it
// carries); false: a broken record
bool values_apply(const uint8_t* body, uint32_t size, gen::Values& v, FormData& form) noexcept;
// the register file a SHAPE record's words stand for (struct_sig's inverse: each word where state_of reads it; every other 0):
// rec::state_of of it is the key of the state the words were taken from
void sig_file(const uint32_t* words, uint32_t* bp, uint32_t* cp, uint32_t* xf) noexcept;
}  // namespace aurora::fzr::imm_state
