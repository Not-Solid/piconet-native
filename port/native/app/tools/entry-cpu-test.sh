#!/usr/bin/env bash
# entry-cpu-test.sh: entry_cpu.c's processor check and build line on this host (L-ARM.4; handbook/app.md "The start").
# Builds entry_cpu.c with a main that prints app_build_line(), then runs it plainly (the line, rc 0) and with the
# host's test switch (APP_TEST_NO_AVX2 on x86-64, APP_TEST_NO_ARMV8 on arm64: the check's line, rc 75). CC: the compiler.
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
set -euo pipefail
app=$(cd "$(dirname "$0")/.." && pwd)
CC=${CC:-cc}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
printf '#include <stdio.h>\nconst char *app_build_line(void);\nint main(void) { puts(app_build_line()); return 0; }\n' \
  > "$out/main.c"
"$CC" -O2 -Wall -Wextra -Werror -I "$app" "$app/entry_cpu.c" "$out/main.c" -o "$out/entry"
case $(uname -m) in
  x86_64) want="Linux x86-64-v3)"; sw=APP_TEST_NO_AVX2 ;;
  aarch64|arm64) want="Linux arm64)"; sw=APP_TEST_NO_ARMV8 ;;
  *) echo "entry-cpu-test: no floor for $(uname -m)"; exit 1 ;;
esac
line=$("$out/entry")
echo "start line: $line"
[[ $line == *"$want" ]] || { echo "entry-cpu-test: FAIL: the line does not end in '$want'"; exit 1; }
set +e
said=$(env "$sw=1" RECOMP_NO_SHOW=1 "$out/entry" 2>&1); rc=$?
set -e
echo "$sw=1: rc $rc: $said"
[[ $rc == 75 && $said == *"made to fail by $sw=1"* ]] || { echo "entry-cpu-test: FAIL: $sw=1 did not fail the check"; exit 1; }
echo "entry-cpu-test: ok"
