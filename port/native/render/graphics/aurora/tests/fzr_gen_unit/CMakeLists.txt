# fzr_gen_unit: the generator's unit pass (fzr batch 8, worker gen4): a program with NO game and NO device. ONE pass: THE ONE
# RECORD (lib/fzr/gen.hpp member_at): over the immediate forms' seed's ShaderConfigs (fzr_imm_seed.bin, its path the argument),
# every member block() writes is found by member_at at the place the record holds it. Built with the test programs,
# -DAURORA_VK_BENCH=ON (render1-vk25: the sweep's option went with tests/fzr_sweep); no gtest: a plain main.
if (NOT AURORA_VK_BENCH)
  return()
endif ()
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/AuroraCopyRuntimeDLLs.cmake)
add_executable(fzr_gen_unit fzr_gen_unit.cpp)
target_include_directories(fzr_gen_unit PRIVATE ../../include ../../lib)
target_compile_definitions(fzr_gen_unit PRIVATE AURORA TARGET_PC=1)
if (CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  target_compile_options(fzr_gen_unit PRIVATE /Zc:__cplusplus)
endif ()
target_link_libraries(fzr_gen_unit PRIVATE aurora::gx aurora::vi absl::flat_hash_map)
aurora_copy_runtime_dlls(fzr_gen_unit)
