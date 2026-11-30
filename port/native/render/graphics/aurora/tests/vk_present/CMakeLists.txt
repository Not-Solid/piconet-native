# vk_present_test (render1-vk3, "drop Dawn; draw through Vulkan directly", owner 11-25): a TEST PROGRAM ONLY, never wired into
# the game. It opens a HIDDEN SDL window (never shown, never focused, no audio), makes the window's surface and swap chain through
# the renderer's own Vulkan present part (lib/vk/present.cpp, lib/vk/output.cpp, in aurora::gx), and presents a moving test pattern through the output pass (SDR, and HDR10's PQ encode
# where the surface offers it) for a few seconds in each present mode, timing every present, on render1-vk2's device
# (lib/vk/device.hpp). Built only with -DAURORA_VK_PRESENT_TEST=ON.
option(AURORA_VK_PRESENT_TEST "Build vk_present_test (render1-vk3)" OFF)
if (NOT AURORA_VK_PRESENT_TEST)
  return()
endif ()
# (the device, glslang, the Vulkan headers and lib/vk/present.cpp + output.cpp come with aurora::gx: cmake/aurora_gx.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/AuroraCopyRuntimeDLLs.cmake)
add_executable(vk_present_test vk_present_test.cpp)
target_include_directories(vk_present_test PRIVATE ../../include ../../lib ${AURORA_VK_HEADERS})
if (CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  target_compile_options(vk_present_test PRIVATE /Zc:__cplusplus)
endif ()
if (WIN32)
  target_link_options(vk_present_test PRIVATE /DEBUG)
else ()
  target_link_libraries(vk_present_test PRIVATE ${CMAKE_DL_LIBS})
endif ()
target_link_libraries(vk_present_test PRIVATE aurora::gx ${AURORA_SDL3_TARGET})
aurora_copy_runtime_dlls(vk_present_test)
