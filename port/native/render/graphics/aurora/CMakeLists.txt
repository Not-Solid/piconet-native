cmake_minimum_required(VERSION 3.25)
project(aurora LANGUAGES C CXX)
if (APPLE)
    enable_language(OBJC OBJCXX)
endif()
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Dependency versions
include(cmake/AuroraDependencyVersions.cmake)

# Platform-specific defaults
set(_default_provider "auto")
if (WIN32)
  set(_default_linkage "shared")
else ()
  set(_default_linkage "static")
endif ()

# SDL3
set(AURORA_SDL3_PROVIDER "${_default_provider}" CACHE STRING
  "How to provide SDL3: auto, vendor (build from source), system (find_package/imported), or package (download prebuilt)")
set_property(CACHE AURORA_SDL3_PROVIDER PROPERTY STRINGS auto vendor system package)
set(AURORA_SDL3_LINKAGE "${_default_linkage}" CACHE STRING "SDL3 linkage type preference")
set_property(CACHE AURORA_SDL3_LINKAGE PROPERTY STRINGS shared static)

add_subdirectory(extern)

include(cmake/aurora_core.cmake)
include(cmake/aurora_gx.cmake)
include(cmake/aurora_vi.cmake)

add_subdirectory(tests/fzr_gen_unit) # the generator's unit pass (fzr_gen_unit; with -DAURORA_VK_BENCH=ON, no game, no device)
add_subdirectory(tests/fzr_world_unit) # world-s2: the held course's store and per-view port (fzr_world_unit; -DAURORA_VK_BENCH=ON, no game, no device)
add_subdirectory(tests/vk_gpu_choice) # hotfix-071c: the GPU choice over made-up device lists (vk_gpu_choice; -DAURORA_VK_BENCH=ON, no device)
add_subdirectory(tests/vk_bench) # render1-vk1: the direct-Vulkan start bench (vk_bench; -DAURORA_VK_BENCH=ON, no game, no window)
add_subdirectory(tests/vk_present) # render1-vk3: the Vulkan window + present test (vk_present_test; -DAURORA_VK_PRESENT_TEST=ON, a hidden window)
add_subdirectory(tests/vk_post) # render1-vk4: the post / scene passes on Vulkan, headless on a test picture (-DAURORA_VK_POST=ON)
