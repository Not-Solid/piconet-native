#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# publish-dev.sh: retired 2026-11-16 (native/landpipe). Landing on native/dev and publishing to D:\FZero\menu-dev are
# one step now, under one lock, with the gates: tools/land.sh (its header has the whole rule).
#   land.sh BRANCH "what changed"     (was: publish-dev.sh --build WORKTREE "what changed", then a hand fast-forward)
#   publish-dev.sh [--runtime RTDIR] --check DIR   still works: the start check alone (land.sh --check DIR)
# The DIR COMMIT "text" form is gone: nothing reaches menu-dev that is not native/dev.
# (menu-dev's layout since 2026-11-17: a folder for each build in builds\, land-lib.sh's header; --check stages DIR
# the same way.)
here=$(cd "$(dirname "$0")" && pwd)
rt=(); if [ "${1:-}" = --runtime ]; then rt=(--runtime "${2:?--runtime RTDIR}"); shift 2; fi
[ "${1:-}" = --check ] && exec "$here/land.sh" "${rt[@]}" --check "${2:?--check DIR}"
echo "publish-dev.sh: retired: land with  $HOME/projects/native-dev/runner/port/native/app/tools/land.sh BRANCH \"what changed\""
echo "publish-dev.sh: (it merges with native/dev, builds, runs the start check and the exactness gate, then moves native/dev and menu-dev together)"
exit 1
