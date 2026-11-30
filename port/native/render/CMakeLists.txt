cmake_minimum_required(VERSION 3.16)
project(GXRuntime LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(GXRUNTIME_AURORA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/graphics/aurora"
    CACHE PATH "Path to the renderer's sources (graphics/aurora: where they came from, see THIRD_PARTY.md)")

# (render1-vk35: GXRuntime's emulated runtime (the static gxruntime: CPU, guest memory, the GX recomp parser, the platform-op
# table), its frontend and its tests were deleted: nothing in the renderer called them. render1-vk39: its backend glue too
# (aurora_backend.cpp, aurora_graphics.cpp and their headers): aurora_present.cpp calls Aurora directly, and gx::recomp holds
# the one view of the game's memory.)
if(NOT EXISTS "${GXRUNTIME_AURORA_DIR}/lib/core.cpp")
    message(FATAL_ERROR
        "Aurora not found at ${GXRUNTIME_AURORA_DIR}. Set "
        "-DGXRUNTIME_AURORA_DIR=<path>.")
endif()

enable_language(CXX)
add_subdirectory("${GXRUNTIME_AURORA_DIR}"
                 "${CMAKE_BINARY_DIR}/aurora" EXCLUDE_FROM_ALL)

# aurora-present: Aurora as a presenter inside an emulator that keeps the game's GPU (Piconet's runner
# loads it at run time: gxruntime/aurora_present.h)
add_library(gxruntime_aurora_present SHARED
    backends/aurora/aurora_present.cpp
    backends/aurora/aurora_overlay.cpp)
set_target_properties(gxruntime_aurora_present PROPERTIES
    OUTPUT_NAME aurora-present PREFIX "")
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
