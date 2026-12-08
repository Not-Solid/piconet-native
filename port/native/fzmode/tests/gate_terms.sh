#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# The match start and terms sub-gate (gate.sh runs it): terms_dump (the C++ ModePackage Start/ToJson, ValuesRefusal,
# LapsFor, ModeTerms, ModeMachines.Of) against the C#'s, over every mode of the corpus that compiles and a spread of
# parameter and team vectors each (see tests/terms_dump.cpp).
#   FZBUILD=DIR CORPUS=DIR [ORACLE=...|none] [ORACLE_TERMS=CMD] [RECORD=1] bash tests/gate_terms.sh
# FZBUILD holds terms_dump; CORPUS is gate.sh's unpacked corpus (KIND.list). ORACLE_TERMS: the C# reference, a console
# program over Online.Protocol printing the same blocks (default tests/oracle/build.sh's oracle-terms.sh; ORACLE=none:
# none). With it everything is compared live, and RECORD=1 writes tests/terms.expected.xz again; without it the record's
# sources (files, tests, fuzz) are held to the C#'s recorded answers and the protocol's files are not compared.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
: "${FZBUILD:?}" "${CORPUS:?}"
DUMP=$FZBUILD/terms_dump
REC=$here/tests/terms.expected.xz
SCRATCH=${FZMODE_ORACLE_OUT:-$(cd "$(dirname "$0")/../../../../.." && pwd)/fzmode-oracle}/oracle-terms.sh
if [ "${ORACLE:-}" = none ]; then
  ORACLE_TERMS=
elif [ -z "${ORACLE_TERMS:-}" ] && [ -x "$SCRATCH" ]; then
  ORACLE_TERMS=$SCRATCH
fi
ORACLE_TERMS=${ORACLE_TERMS:-}
fail=0
pairs=()
for k in files tests fuzz protocol; do
  [ -f "$CORPUS/$k.list" ] || continue
  "$DUMP" --stdin-list < "$CORPUS/$k.list" > "$CORPUS/$k.terms.cxx"
  if [ -n "$ORACLE_TERMS" ]; then
    "$ORACLE_TERMS" --stdin-list < "$CORPUS/$k.list" > "$CORPUS/$k.terms.cs"
    python3 -I "$here/tests/terms_record.py" compare "$k (live C#)" "$CORPUS/$k.terms.cs" "$CORPUS/$k.terms.cxx" || fail=1
    [ "$k" = protocol ] || pairs+=("$k" "$CORPUS/$k.terms.cs")
  elif [ "$k" != protocol ]; then
    python3 -I "$here/tests/terms_record.py" check "$REC" "$k" "$CORPUS/$k.terms.cxx" || fail=1
  else
    echo "terms $k: not compared (no ORACLE_TERMS)"
  fi
done
if [ "${RECORD:-0}" = 1 ] && [ -n "$ORACLE_TERMS" ]; then
  python3 -I "$here/tests/terms_record.py" record "$REC" "${pairs[@]}"
fi
exit $fail
