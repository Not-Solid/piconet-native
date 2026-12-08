# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# port/native/audio: the native AX mixer (nax), standalone. A static library, the replay tool, the tests, and with
# NAX_SDL the SDL3 output. Builds for x86-64-v3 and AArch64 (a toolchain file or CMAKE_C_FLAGS --target=...).
cmake_minimum_required(VERSION 3.20)
project(nax C)

option(NAX_SDL "the SDL3 output (needs SDL3)" OFF)
option(NAX_TOOLS "the replay tool and the tests" ON)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
  # no contraction: ADX's coefficients are computed in single precision step by step, as the game computes them
  add_compile_options(-Wall -Wextra -ffp-contract=off -fno-fast-math)
endif()

add_library(nax STATIC src/ax_list.c src/ax_voice.c src/ax_accel.c src/ax_src.c src/ax_mix.c src/adx.c src/fx.c src/render.c src/render_fx.c src/render_acou.c
  src/queue.c src/resample.c)
target_include_directories(nax PUBLIC include)
find_library(NAX_LIBM m)
if(NAX_LIBM)
  target_link_libraries(nax PUBLIC ${NAX_LIBM})
endif()

if(NAX_SDL)
  add_library(nax_sdl STATIC src/out_sdl.c)
  # SDL3's CMake package, or its headers and library given (NAX_SDL_INCLUDE, NAX_SDL_LIBRARY: Aurora's SDL3)
  if(NAX_SDL_INCLUDE AND NAX_SDL_LIBRARY)
    target_include_directories(nax_sdl PUBLIC ${NAX_SDL_INCLUDE})
    target_link_libraries(nax_sdl PUBLIC nax ${NAX_SDL_LIBRARY} ${CMAKE_DL_LIBS})
    find_package(Threads REQUIRED)
    target_link_libraries(nax_sdl PUBLIC Threads::Threads)
  else()
    find_package(SDL3 REQUIRED CONFIG)
    target_link_libraries(nax_sdl PUBLIC nax SDL3::SDL3)
  endif()
endif()

if(NAX_TOOLS)
  add_executable(nax_replay tools/nax_replay.c tools/axlog.c tools/stream.c tools/fx.c tools/wav.c)
  target_include_directories(nax_replay PRIVATE tools)
  target_link_libraries(nax_replay PRIVATE nax)
  if(NAX_SDL)
    target_link_libraries(nax_replay PRIVATE nax_sdl)
    target_compile_definitions(nax_replay PRIVATE NAX_HAVE_SDL=1)
  endif()

  add_executable(nax_wavcmp tools/nax_wavcmp.c)
  target_link_libraries(nax_wavcmp PRIVATE ${NAX_LIBM})

  # nax_bench: an --ax-record file through this mixer, compared list by list (tools/nax_bench.c)
  add_executable(nax_bench tools/nax_bench.c)
  target_link_libraries(nax_bench PRIVATE nax)
  add_executable(nax_synth tools/nax_synth.c)
  # nax_render_bench: the renderer offline (sound-4): a recording's lists rendered and compared by level, synthetic
  # clicks and the pitch conversion's purity, the device's timeline (tools/nax_render_bench.c)
  add_executable(nax_render_bench tools/nax_render_bench.c)
  target_link_libraries(nax_render_bench PRIVATE nax)
  add_test(NAME nax_render_synth COMMAND nax_render_bench synth)

  enable_testing()
  # the mixer on a synthetic recording (made-up samples): what it makes must hash as it did when the whole recorded
  # corpus was exact (192,271 lists); a change of behaviour changes the hash: run the corpus (tools/nax_corpus.sh)
  add_test(NAME nax_synth_make COMMAND nax_synth ${CMAKE_CURRENT_BINARY_DIR}/synth.axr)
  set_tests_properties(nax_synth_make PROPERTIES FIXTURES_SETUP nax_synth)
  add_test(NAME nax_synth_mix COMMAND nax_bench ${CMAKE_CURRENT_BINARY_DIR}/synth.axr --expect 80490A73B82A6A6A)
  set_tests_properties(nax_synth_mix PROPERTIES FIXTURES_REQUIRED nax_synth)
  # the host's music players' converter (resample.c): tones and a sweep, the passband and the aliases
  add_executable(nax_test_resample tests/test_resample.c)
  target_link_libraries(nax_test_resample PRIVATE nax)
  add_test(NAME nax_resample COMMAND nax_test_resample)
  # the sound's queue to the speakers (queue.c) offline: two clocks apart for minutes, a stall and its recovery, a
  # long run, a start and a stop, an empty start, a slow game, a stopped device, 48 kHz in and out (numbers printed)
  add_executable(nax_test_queue tests/test_queue.c)
  target_link_libraries(nax_test_queue PRIVATE nax)
  add_test(NAME nax_queue COMMAND nax_test_queue)
endif()
