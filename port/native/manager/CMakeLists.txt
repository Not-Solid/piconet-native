# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# port/native/manager: the team manager (README.md). A static library of the rules, the command line piconet-manager
# and the tests. It needs the mode compiler (../fzmode), the protocol's generated replay readers (external/protocol,
# the repository's submodule), picojson (port/core/third_party) and liblzma (a compact replay's header is xz).
# Nothing of the game: no disc, no window.
cmake_minimum_required(VERSION 3.20)
project(manager C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
set(PROTOCOL_GENERATED ${ROOT}/external/protocol/protocol/generated CACHE PATH "the protocol's generated readers")
if(NOT EXISTS ${PROTOCOL_GENERATED}/replay_file.g.h)
  message(FATAL_ERROR "the protocol is missing: git submodule update --init external/protocol")
endif()
find_package(LibLZMA REQUIRED)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../fzmode fzmode EXCLUDE_FROM_ALL)

# -DMANAGER_MODE_SIM=ON: tests/mode_sim.cpp too, which runs a race's mode file on the game's own mode interpreter
# (port/core/src/mode.cpp). It takes the core's sources whole, about four minutes the first time, so it is asked for.
option(MANAGER_MODE_SIM "build tests/mode_sim (compiles port/core)" OFF)
if(MANAGER_MODE_SIM)
  file(GLOB CORE_SOURCES CONFIGURE_DEPENDS ${ROOT}/port/core/src/*.cpp)
  add_library(manager_core STATIC EXCLUDE_FROM_ALL ${CORE_SOURCES})   # the core's units with flags of their own
  target_compile_options(manager_core PRIVATE -O1 -w)
  target_include_directories(manager_core PUBLIC ${ROOT}/port/core/include ${ROOT}/port/core/src
                             ${ROOT}/port/core/third_party/picojson ${PROTOCOL_GENERATED})
  target_link_libraries(manager_core PUBLIC LibLZMA::LibLZMA)
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  add_compile_options(-Wall -Wextra -Werror)   # this folder's own units (the mode compiler keeps its own flags)
endif()

file(GLOB MANAGER_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)
add_library(manager STATIC ${MANAGER_SOURCES})
target_include_directories(manager PUBLIC include PRIVATE src)
target_include_directories(manager SYSTEM PRIVATE ${ROOT}/port/core/third_party/picojson ${PROTOCOL_GENERATED})
target_link_libraries(manager PRIVATE LibLZMA::LibLZMA)

add_executable(piconet-manager tools/manager_cli.cpp)
target_link_libraries(piconet-manager PRIVATE manager fzmode)

add_executable(manager_tests tests/test_manager.cpp)
target_include_directories(manager_tests PRIVATE src)
target_include_directories(manager_tests SYSTEM PRIVATE ${PROTOCOL_GENERATED})
target_link_libraries(manager_tests PRIVATE manager fzmode LibLZMA::LibLZMA)

if(MANAGER_MODE_SIM)
  add_executable(manager_mode_sim EXCLUDE_FROM_ALL tests/mode_sim.cpp)
  target_link_libraries(manager_mode_sim PRIVATE manager fzmode manager_core)
endif()
