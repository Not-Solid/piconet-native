#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# The read gate (gate.sh runs it): ModePackage.Read and ModeCode.Check in C++ (src/read.cpp, src/code.cpp) against the
# C#'s, on every package the record's sources compile to (the C#'s own packages, from the record) and READ_FUZZ
# packages made wrong from them (tests/read_fuzz.py, seed READ_SEED): the same packages taken, read back field for
# field and written again byte for byte, and the same refused with the same exception and message.
#   FZBUILD=DIR CORPUS=DIR [ORACLE=...] [ORACLE_READ=CMD] [RECORD=1] bash tests/gate_read.sh
# FZBUILD holds read_dump; CORPUS is gate.sh's unpacked record ({files,tests,tests-library,fuzz}.expected). With an
# oracle (ORACLE_READ: a command printing read_dump's blocks from the C#'s ModePackage.Read; when ORACLE is set, the
# tests/oracle/build.sh's oracle-read.sh is the default) everything is compared live; without one, against tests/read.expected.xz, the
# C#'s blocks as read_fuzz.py digest keeps them. RECORD=1 (with the oracle) writes that record again.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
: "${FZBUILD:?}" "${CORPUS:?}"
RECORD=${RECORD:-0}
SCRATCH=${FZMODE_ORACLE_OUT:-$(cd "$(dirname "$0")/../../../../.." && pwd)/fzmode-oracle}/oracle-read.sh
if [ -z "${ORACLE_READ:-}" ] && [ -n "${ORACLE:-}" ] && [ "${ORACLE:-}" != none ] && [ -x "$SCRATCH" ]; then ORACLE_READ=$SCRATCH; fi
ORACLE_READ=${ORACLE_READ:-}
R=$CORPUS/read
mkdir -p "$R"
seeds=()
for k in files tests tests-library fuzz; do seeds+=("../$k.expected"); done
(cd "$R" && python3 -I "$here/tests/read_fuzz.py" "${READ_SEED:-1}" "${READ_FUZZ:-4000}" . "${seeds[@]}" > read.list)
n=$(wc -l < "$R/read.list")
(cd "$R" && "$FZBUILD/read_dump" --stdin-list < read.list > read.cxx)
python3 -I "$here/tests/read_fuzz.py" digest "$R/read.cxx" "$R/read.cxx.digest"
fail=0
if [ -n "$ORACLE_READ" ]; then
  (cd "$R" && "$ORACLE_READ" --stdin-list < read.list > read.csharp)
  python3 -I "$here/tests/corpus.py" compare "$R/read.csharp" "$R/read.cxx" "read (live C#)" || fail=1
  python3 -I "$here/tests/read_fuzz.py" digest "$R/read.csharp" "$R/read.csharp.digest"
  if [ "$RECORD" = 1 ]; then
    python3 -I "$here/tests/read_fuzz.py" digest "$R/read.csharp" "$here/tests/read.expected.xz"
    echo "read: recorded $n packages in tests/read.expected.xz"
  elif ! { python3 -I "$here/tests/read_fuzz.py" unxz "$here/tests/read.expected.xz" "$R/read.expected.digest" &&
           cmp -s "$R/read.expected.digest" "$R/read.csharp.digest"; }; then
    echo "read: the C# no longer gives the record's answers (the protocol changed?): RECORD=1, then review"
    fail=1
  fi
else
  python3 -I "$here/tests/read_fuzz.py" unxz "$here/tests/read.expected.xz" "$R/read.expected.digest"
  python3 -I "$here/tests/corpus.py" compare "$R/read.expected.digest" "$R/read.cxx.digest" "read (recorded C#)" || fail=1
fi
accepted=$(grep -ac '^ok' "$R/read.cxx.digest" || true)
echo "read: $n packages, $accepted taken, $((n - accepted)) refused"
exit $fail
