#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# The hosted CI's checks (.github/workflows/ci.yml, job "checks"), run on a local machine (Linux or WSL): what needs no
# game disc and no GPU. Every gate runs even when one before it fails; the summary lists each one's result and the
# exit code is the number of failed gates.
#
#   port/native/tools/ci-local.sh                 # all gates
#   port/native/tools/ci-local.sh switches fzmode # only these (switches race-sites float fzmode input)
#
# SDL_INC: SDL 3's include folder for the input vectors; without it, release-3.4.10 is cloned into the cache folder.
# CI_LOCAL_CACHE: where that clone is kept (default ~/.cache/piconet-ci-local).
set -u
cd "$(dirname "$0")/../../.."

if [ ! -e external/protocol/.git ]; then
    git submodule update --init external/protocol || { echo "ci-local: external/protocol is missing" >&2; exit 1; }
fi

all=(switches race-sites float fzmode input)
want=("$@"); [ ${#want[@]} -eq 0 ] && want=("${all[@]}")

gate_switches()  { python3 -I port/native/driver/switches.py --gate; }
gate_race_sites(){ python3 -I port/native/sim/check_race_sites.py; }
gate_float()     { port/native/ppc/vectors/check.sh; }
gate_fzmode() {
    command -v ninja >/dev/null || { echo "ci-local: fzmode needs ninja (sudo apt-get install ninja-build)"; return 1; }
    mkdir -p "$HOME/projects/mode-notes"   # the build locks' folder the gate takes
    ORACLE=none port/native/fzmode/tests/gate.sh
}
gate_input() {
    local inc=${SDL_INC:-}
    if [ -z "$inc" ]; then
        local cache=${CI_LOCAL_CACHE:-$HOME/.cache/piconet-ci-local}
        if [ ! -d "$cache/SDL/include" ]; then
            mkdir -p "$cache"
            git -c advice.detachedHead=false clone -q --depth 1 --branch release-3.4.10 https://github.com/libsdl-org/SDL.git "$cache/SDL" || return 1
        fi
        inc=$cache/SDL/include
    fi
    SDL_INC=$inc port/native/app/vectors/input/check.sh
}

declare -A result
failed=0
for g in "${want[@]}"; do
    fn=gate_${g//-/_}
    if ! declare -F "$fn" >/dev/null; then echo "ci-local: no gate '$g' (${all[*]})" >&2; exit 2; fi
    echo "=== $g"
    start=$SECONDS
    if "$fn"; then result[$g]="ok    $((SECONDS-start)) s"; else result[$g]="FAIL  $((SECONDS-start)) s"; failed=$((failed+1)); fi
done

echo
echo "=== summary"
for g in "${want[@]}"; do printf '%-10s %s\n' "$g" "${result[$g]}"; done
exit $failed
