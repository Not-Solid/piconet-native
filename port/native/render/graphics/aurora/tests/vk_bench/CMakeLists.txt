# vk_bench (render1-vk1, step 1 of "drop Dawn; draw through Vulkan directly", owner 11-25): a TEST PROGRAM ONLY, no game and no
# window, never wired into the game. It reads the shipped immediate seed's records beside it (fzr_imm_seed.bin, told by the rule
# as the build's pack tells them: imm_seed::told_of), writes every key's F1io text through the generator (GLSL, lib/fzr/gen_source.cpp) and its two stages
# (fzr::text::stages), compiles GLSL to SPIR-V with glslang, and on a headless Vulkan device builds the graphics pipeline
# libraries (vertex input / pre-raster / fragment shader / fragment output) once per distinct part and fast-links every
# combination, timing each phase cold and warm. Built only with -DAURORA_VK_BENCH=ON; glslang from its on-disk source
# (VK_BENCH_GLSLANG_DIR) and the Vulkan headers (VK_BENCH_VULKAN_HEADERS); the loader is opened at run time (no import library).
option(AURORA_VK_BENCH "Build vk_bench (render1-vk1)" OFF)
if (NOT AURORA_VK_BENCH)
  return()
endif ()
# (render1-vk2: glslang and the Vulkan headers come with aurora::gx: cmake/aurora_gx.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/AuroraCopyRuntimeDLLs.cmake)
add_executable(vk_bench vk_bench.cpp)
target_include_directories(vk_bench PRIVATE ../../include ../../lib ${AURORA_VK_HEADERS})
target_compile_definitions(vk_bench PRIVATE AURORA TARGET_PC=1)
if (CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  target_compile_options(vk_bench PRIVATE /Zc:__cplusplus)
endif ()
if (WIN32)
  target_link_options(vk_bench PRIVATE /DEBUG)
else ()
  target_link_libraries(vk_bench PRIVATE ${CMAKE_DL_LIBS})
endif ()
target_link_libraries(vk_bench PRIVATE aurora::gx aurora::vi absl::flat_hash_map glslang glslang-default-resource-limits SPIRV)
aurora_copy_runtime_dlls(vk_bench)
