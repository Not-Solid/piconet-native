# port/native/render: our renderer's library, aurora-present (lines carried over from Aurora inside our renderer live
# under graphics/aurora). The build scripts: build-win.sh (Windows, clang-cl) and app/tools/build-aurora-linux.sh.
# Opening written by clean-float-1 (2026-12-06) from CMake's documentation (cmake_minimum_required, project, set CACHE
# PATH, if(EXISTS), message(FATAL_ERROR), add_subdirectory with a binary folder and EXCLUDE_FROM_ALL).
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

# graphics/aurora's own CMakeLists.txt asks for 3.25; the same here
cmake_minimum_required(VERSION 3.25)
# C and C++: the target below is C++ (it names C++20 itself); the renderer's tree below also compiles C sources and
# sets its own C and C++ standards, so none is set here
project(piconet_render LANGUAGES C CXX)

# Where the renderer's sources are (the target below includes its lib/ folder by this name)
set(GXRUNTIME_AURORA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/graphics/aurora" CACHE PATH
    "The renderer's sources (the folder that holds lib/core.cpp); default graphics/aurora beside this file")
if(NOT EXISTS "${GXRUNTIME_AURORA_DIR}/lib/core.cpp")
    message(FATAL_ERROR "GXRUNTIME_AURORA_DIR is ${GXRUNTIME_AURORA_DIR}, and that folder holds no lib/core.cpp: "
                        "point it at the renderer's sources (graphics/aurora beside this file)")
endif()
# Its targets are built only where something here links them (aurora::core, aurora::gx, aurora::vi and abseil's
# flat_hash_map): nothing else of that tree is built by default. Its build files go into the build folder's aurora/.
add_subdirectory("${GXRUNTIME_AURORA_DIR}" aurora EXCLUDE_FROM_ALL)

# (render1-vk35: GXRuntime's emulated runtime (the static gxruntime: CPU, guest memory, the GX recomp parser, the platform-op
# table), its frontend and its tests were deleted: nothing in the renderer called them. render1-vk39: its backend glue too
# (aurora_backend.cpp, aurora_graphics.cpp and their headers): aurora_present.cpp calls Aurora directly, and gx::recomp holds
# the one view of the game's memory.)

# aurora-present: Aurora as a presenter inside an emulator that keeps the game's GPU (Piconet's runner
# loads it at run time: gxruntime/aurora_present.h)
add_library(gxruntime_aurora_present SHARED
    backends/aurora/aurora_present.cpp
    backends/aurora/aurora_overlay.cpp)
set_target_properties(gxruntime_aurora_present PROPERTIES
    OUTPUT_NAME aurora-present PREFIX "")
# (L-ANDROID.3) Android packs only lib*.so into an APK's native libraries: libaurora-present.so there
if(ANDROID)
    set_target_properties(gxruntime_aurora_present PROPERTIES PREFIX "lib")
    target_link_libraries(gxruntime_aurora_present PRIVATE android log)
endif()
target_include_directories(gxruntime_aurora_present
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include" "${GXRUNTIME_AURORA_DIR}/lib" "${CMAKE_CURRENT_SOURCE_DIR}/backends/aurora")
target_compile_features(gxruntime_aurora_present PRIVATE cxx_std_20)
target_link_libraries(gxruntime_aurora_present
    PRIVATE aurora::core aurora::gx aurora::vi absl::flat_hash_map)
# Linux: the host's window is an X window; its size is asked with Xlib (aurora_present.cpp host_window_size)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(X11)
    if(X11_FOUND)
        target_compile_definitions(gxruntime_aurora_present PRIVATE AURORA_PRESENT_X11=1)
        target_include_directories(gxruntime_aurora_present PRIVATE ${X11_INCLUDE_DIR})
        target_link_libraries(gxruntime_aurora_present PRIVATE ${X11_X11_LIB})
    endif()
endif()
# THE SEED beside the library (nogxA2, main 2026-11-23: whenever it changes, not only when the library links again; render1-vk25:
# the one file the renderer reads beside the program now, so every build folder holds what a landing or a package ships):
#   fzr_imm_seed.bin: the immediate forms' seed (lib/fzr/imm_seed.cpp, SDL_GetBasePath): the start tells every key ahead.
set(_aurora_seed "${CMAKE_CURRENT_SOURCE_DIR}/backends/aurora/seed/fzr_imm_seed.bin")
set(_aurora_seed_stamp "${CMAKE_CURRENT_BINARY_DIR}/seed-fzr_imm_seed.stamp")
add_custom_command(OUTPUT "${_aurora_seed_stamp}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_aurora_seed}" "$<TARGET_FILE_DIR:gxruntime_aurora_present>/fzr_imm_seed.bin"
    COMMAND ${CMAKE_COMMAND} -E touch "${_aurora_seed_stamp}"
    DEPENDS "${_aurora_seed}"
    COMMENT "Copying fzr_imm_seed.bin beside aurora-present"
    VERBATIM)
add_custom_target(gxruntime_aurora_present_seeds ALL DEPENDS "${_aurora_seed_stamp}")
add_dependencies(gxruntime_aurora_present_seeds gxruntime_aurora_present)
# THE SHIPPED SPIR-V beside the library (gpu-1 piece 5, graphics/aurora/lib/vk/spirv_pack.hpp): fzr_spirv_pack (tools/fzr_spirv_pack,
# no game, no disc, no device) tells the immediate seed beside it through the start's own path on every scene layout a player can
# choose and writes the stages' SPIR-V into fzr_spirv.bin beside itself, the library's folder: made again whenever the library
# or the seed changes, so the pack is always the library's own (release-stage.sh: never older than it). A Windows build made from WSL runs the .exe through WSL's
# interop. A start without the file compiles every stage (the pack only saves the first start's compiling). (gpu-2) The same step
# writes fzr_imm_told.bin beside it: the seed's told keys (the rule over fzr_imm_seed.bin's records, lib/fzr/imm_seed.hpp), which the
# start reads as they are (no expansion in the start).
# (L-ANDROID.3) Android: the pack's tool is a program of the target, which the build machine cannot run; the APK ships no pack
# (the first start compiles its stages, as a start without the file does everywhere)
if(NOT ANDROID)
include("${GXRUNTIME_AURORA_DIR}/cmake/AuroraCopyRuntimeDLLs.cmake")
add_executable(fzr_spirv_pack tools/fzr_spirv_pack/fzr_spirv_pack.cpp)
target_include_directories(fzr_spirv_pack PRIVATE "${GXRUNTIME_AURORA_DIR}/include" "${GXRUNTIME_AURORA_DIR}/lib")
target_compile_definitions(fzr_spirv_pack PRIVATE AURORA TARGET_PC=1)
target_compile_features(fzr_spirv_pack PRIVATE cxx_std_20)
if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_compile_options(fzr_spirv_pack PRIVATE /Zc:__cplusplus)
endif()
target_link_libraries(fzr_spirv_pack PRIVATE aurora::core aurora::gx aurora::vi absl::flat_hash_map)
set_target_properties(fzr_spirv_pack PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:gxruntime_aurora_present>")
aurora_copy_runtime_dlls(fzr_spirv_pack)
set(_aurora_spirv "$<TARGET_FILE_DIR:gxruntime_aurora_present>/fzr_spirv.bin")
set(_aurora_spirv_stamp "${CMAKE_CURRENT_BINARY_DIR}/spirv-fzr_spirv.stamp")
add_custom_command(OUTPUT "${_aurora_spirv_stamp}"
    COMMAND "$<TARGET_FILE:fzr_spirv_pack>" -j 4
    COMMAND ${CMAKE_COMMAND} -E touch "${_aurora_spirv_stamp}"
    DEPENDS fzr_spirv_pack gxruntime_aurora_present "${_aurora_seed_stamp}"
    COMMENT "Making fzr_imm_told.bin and fzr_spirv.bin beside aurora-present (the seed's told keys, their stages compiled)"
    VERBATIM)
add_custom_target(gxruntime_aurora_present_spirv ALL DEPENDS "${_aurora_spirv_stamp}")
add_dependencies(gxruntime_aurora_present_spirv gxruntime_aurora_present_seeds)
endif()
