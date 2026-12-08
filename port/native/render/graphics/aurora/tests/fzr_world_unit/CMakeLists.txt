# fzr_world_unit (world-s2): the held course's store and per-view port (lib/fzr/world.cpp) on a made-up piece; no game, no device.
# Built with the test programs (-DAURORA_VK_BENCH=ON); a plain main, exit 0 when every check holds. Also builds alone:
#   g++ -std=c++17 -I lib lib/fzr/world.cpp tests/fzr_world_unit/fzr_world_unit.cpp
if (NOT AURORA_VK_BENCH)
  return()
endif ()
add_executable(fzr_world_unit fzr_world_unit.cpp ../../lib/fzr/world.cpp)
target_include_directories(fzr_world_unit PRIVATE ../../lib)
