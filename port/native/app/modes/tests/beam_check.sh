#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# A game mode's beams (party.fzmode's energy drain; app/app_tags.h) made by the program's own unit over a made-up race
# (beam_check.c): builds app/app_tags.c with the test and runs it. No game, no disc, no renderer; Linux or WSL with a C
# compiler and python3.
#
#   port/native/app/modes/tests/beam_check.sh
#
# BEAM_CHECK_BUILD: where the built parts go (default a temporary folder, removed at the end). CC: the compiler (cc).
set -euo pipefail
cd "$(dirname "$0")/../../.."
if [ -n "${BEAM_CHECK_BUILD:-}" ]; then build=$BEAM_CHECK_BUILD; mkdir -p "$build"; else build=$(mktemp -d); trap 'rm -rf "$build"' EXIT; fi
# the facts header the program's units read (the image's addresses): made from this repository alone
python3 -I sim/gen_facts.py "$build/sim_facts.h"
# (the program's float rules, as app/build.sh's COMMON: nothing contracted, nothing reordered)
${CC:-cc} -std=gnu17 -O1 -ffp-contract=off -fno-fast-math -fwrapv -fno-strict-aliasing -Wall -Wextra -Wno-unused-parameter \
  -I app -I sim -I ppc -I gfx -I menu -I "$build" app/modes/tests/beam_check.c app/app_tags.c -lm -o "$build/beam_check"
"$build/beam_check"
