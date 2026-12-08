# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# hotbench (README.md here): a measuring tool, never part of the game. OFF by default; with -DPICONET_HOTBENCH=ON the
# target `hotbench` runs build.sh (Linux x86-64 only) over HOTBENCH_TREE into HOTBENCH_OUT.
cmake_minimum_required(VERSION 3.16)
project(hotbench NONE)
option(PICONET_HOTBENCH "build the hot-function bench (tools/hotbench): a measuring tool, not the game" OFF)
if(PICONET_HOTBENCH)
  set(HOTBENCH_TREE "" CACHE PATH "the generated tree the game was built from (build-fast.sh's FASTBUILD_OUT/gen/tree)")
  set(HOTBENCH_OUT "${CMAKE_BINARY_DIR}/hotbench" CACHE PATH "the bench's build folder")
  set(HOTBENCH_FORMS "a b" CACHE STRING "the forms to build: a b cov")
  separate_arguments(_forms UNIX_COMMAND "${HOTBENCH_FORMS}")
  add_custom_target(hotbench ALL
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/build.sh" "${HOTBENCH_TREE}" "${HOTBENCH_OUT}" ${_forms}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" USES_TERMINAL)
endif()
