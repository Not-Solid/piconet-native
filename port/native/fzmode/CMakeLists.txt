# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# port/native/fzmode: the .fzmode compiler (a C++17 port of the protocol's C#), standalone. A static library with a C
# entry point (include/fzmode.h), the command line fzmodec, and the gate's tools. No dependency past the C++ library.
# The tables are generated from the protocol (tools/gen_tables.py; the gate checks them).
cmake_minimum_required(VERSION 3.20)
project(fzmode C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  # the reals as the C# works them: binary32 step by step, nothing fused
  add_compile_options(-Wall -Wextra -ffp-contract=off -fno-fast-math)
endif()

file(GLOB FZMODE_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)
add_library(fzmode STATIC ${FZMODE_SOURCES})
target_include_directories(fzmode PUBLIC include PRIVATE src)

add_executable(fzmodec tools/fzmodec.c)
target_link_libraries(fzmodec PRIVATE fzmode)
set_target_properties(fzmodec PROPERTIES LINKER_LANGUAGE CXX)

# the gate's dump tools (tests/NAME_dump.cpp -> NAME_dump): the library's inner C++ API, printed as the C# oracle prints it
file(GLOB FZMODE_DUMPS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/*_dump.cpp)
foreach(dump ${FZMODE_DUMPS})
  get_filename_component(name ${dump} NAME_WE)
  add_executable(${name} ${dump})
  target_include_directories(${name} PRIVATE src)
  target_link_libraries(${name} PRIVATE fzmode)
endforeach()
