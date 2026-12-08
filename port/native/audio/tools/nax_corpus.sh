#!/bin/sh
# nax_corpus.sh BENCH FOLDER [MORE BENCH ARGUMENTS]: every --ax-record file in FOLDER (*.axr, and *.axr.zst through
# zstd) through the mixer, one nax_bench report each, then a total. The recordings are the program's mixer before
# this one (disc-derived: they stay outside the repository; fzgx-docs agent_docs/licence-clean/ax/CORPUS.md).
# Exit 0 when every list of every file is exact.
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
set -u
bench=${1:?nax_corpus.sh BENCH FOLDER [ARGS]}
dir=${2:?nax_corpus.sh BENCH FOLDER [ARGS]}
shift 2
status=0
files=0
for f in "$dir"/*.axr "$dir"/*.axr.zst; do
  [ -f "$f" ] || continue
  files=$((files + 1))
  echo "== $f"
  case "$f" in
  *.zst) zstd -dc "$f" | "$bench" - "$@" || status=1 ;;
  *) "$bench" "$f" "$@" || status=1 ;;
  esac
done
[ "$files" -gt 0 ] || { echo "no .axr or .axr.zst files in $dir"; exit 2; }
if [ "$status" -eq 0 ]; then echo "corpus: all $files files exact"; else echo "corpus: some lists differ (above)"; fi
exit "$status"
