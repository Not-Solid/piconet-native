# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# AuroraCopy.cmake (cmake -DFROM=BUILD -DDEPS=FETCHED -DTO=RUNNER_FOLDER -P): the aurora target's install step. aurora-present.dll
# and the libraries it loads at run time (SDL3.dll and whatever else of the build's DLLs it links), copied beside the runner,
# which loads it from there.
file(GLOB_RECURSE dlls "${FROM}/*.dll" "${DEPS}/*-build/*.dll" "${DEPS}/*_prebuilt-src/bin/*.dll")
list(FILTER dlls EXCLUDE REGEX "/CMakeFiles/")
set(seen "")
if(NOT EXISTS "${FROM}/aurora-present.dll")
  message(FATAL_ERROR "AuroraCopy: no aurora-present.dll in ${FROM}")
endif()
foreach(dll IN LISTS dlls)
  get_filename_component(name "${dll}" NAME)
  if(name IN_LIST seen)
    continue()
  endif()
  list(APPEND seen "${name}")
  message(STATUS "aurora: ${name} beside the runner")
  file(COPY_FILE "${dll}" "${TO}/${name}" ONLY_IF_DIFFERENT)
endforeach()
# Aurora's seed (the immediate forms', fzr_imm_seed.bin, put beside the library by its build): Aurora reads it from the runner's
# folder (its resources: the program's own folder). (render1-vk25: Dawn's initial_pipeline_cache.db is read by no one since
# Dawn's removal.)
if(EXISTS "${FROM}/fzr_imm_seed.bin")
  message(STATUS "aurora: fzr_imm_seed.bin beside the runner")
  file(COPY_FILE "${FROM}/fzr_imm_seed.bin" "${TO}/fzr_imm_seed.bin" ONLY_IF_DIFFERENT)
endif()
