# vk_gpu_choice (hotfix-071c): the GPU choice (lib/vk/gpu_choice.hpp) over made-up lists of devices; NO game, NO device, no
# Vulkan. Built with the test programs, -DAURORA_VK_BENCH=ON; no gtest: a plain main ("vk_gpu_choice: PASS", exit 0).
# The file is alone (the header and the standard library), so it also builds by hand:
#   c++ -std=c++20 -I port/native/render/graphics/aurora/lib port/native/render/graphics/aurora/tests/vk_gpu_choice/vk_gpu_choice.cpp
if (NOT AURORA_VK_BENCH)
  return()
endif ()
add_executable(vk_gpu_choice vk_gpu_choice.cpp)
target_include_directories(vk_gpu_choice PRIVATE ../../lib)
