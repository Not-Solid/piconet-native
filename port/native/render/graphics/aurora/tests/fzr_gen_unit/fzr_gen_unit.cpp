// fzr_gen_unit SEED: the generator's unit pass with NO game and NO device (fzr batch 8; render1-vk25: over the immediate forms'
// seed, fzr_imm_seed.bin, the keys the game tells ahead, in place of Dawn's pipeline database).
// THE ONE RECORD: fzr::gen::member_check over the seed's ShaderConfigs, twice: without and with the motion target's block (the
// picture before's projection and the identity words: the last members of a record in a game with motion blur). No device is
// made: a form's shape and record come from its key alone. Two globals stand in for what a device would have set: the uniform
// alignment (256: the block's size is rounded up to it; D3D12's and Vulkan's value) and the motion block.
// Then the pass's SELF-TEST (two members' places exchanged in every form's table: it must count mismatches).
// Prints a line a pass and `fzr_gen_unit: PASS` (exit 0) when both passes count 0 mismatches and the self-test catches its fault.
#include "fzr/gen.hpp"
#include "fzr/imm_seed.hpp"
#include "gfx/resources.hpp"
#include "screen/screen.hpp"

#include <cstdio>
#include <string>
#include <vector>

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "fzr_gen_unit SEED (the immediate forms' seed, fzr_imm_seed.bin)\n");
    return 2;
  }
  std::vector<aurora::gx::PipelineConfig> seed;
  if (!aurora::fzr::imm_seed::read_file(argv[1], seed) || seed.empty()) {
    std::fprintf(stderr, "fzr_gen_unit: no seed read from %s\n", argv[1]);
    return 2;
  }
  aurora::gfx::detail::resources().limits.minUniformBufferOffsetAlignment = 256;
  int worst = 0;
  for (int motion = 0; motion < 2; ++motion) {
    aurora::screen::g_graphicsConfig.gbuffer = motion != 0;
    int bad = -1;
    const std::string line = aurora::fzr::gen::member_check(seed, &bad);
    std::printf("%s\n", line.c_str());
    worst = bad != 0 ? 1 : worst;
  }
  {
    int caught = -1;
    (void)aurora::fzr::gen::member_check(seed, &caught, true);
    std::printf("fzr_gen_unit: self-test (two places exchanged a form): %d mismatches counted (must be > 0)\n", caught);
    worst = caught > 0 ? worst : 1;
  }
  std::printf("fzr_gen_unit: %s\n", worst == 0 ? "PASS" : "FAIL");
  return worst;
}
