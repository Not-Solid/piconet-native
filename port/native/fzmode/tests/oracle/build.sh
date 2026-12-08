#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# The fzmode gate's C# oracles, from the protocol's own sources (read only), into OUT (nothing is written here):
#   tests/oracle/build.sh [dump]
#   OUT/oracle.sh        compile/: ModeCompiler.Compile, the blocks fzmodec prints (--library FILE, --stdin-list, --list)
#   OUT/oracle-read.sh   read/: ModePackage.Read with ModeCode.Check, the blocks read_dump prints
#   OUT/oracle-terms.sh  terms/: Start, ToJson, ModeTerms, ModeMachines.Of, the blocks terms_dump prints
#   dump                 also dump/: the protocol's own test suite (net/tests/Protocol.Tests) run with a ModeCompiler
#                        that keeps every source it compiles, into OUT/test-sources/ (the record's "tests" kind)
# OUT is FZMODE_ORACLE_OUT, default the folder fzmode-oracle beside the worktree; PROTOCOL (FZMODE_PROTOCOL) default
# the runner's external/protocol. dotnet 10, NuGet packages from ~/.nuget/packages only (Tomlyn 2.10.1, xunit.v3
# 4.0.1 for dump): nothing is downloaded. Builds under the house locks.
set -euo pipefail
what=${1:-}
here=$(cd "$(dirname "$0")" && pwd)
runner=$(cd "$here/../../../../.." && pwd)
export FZMODE_PROTOCOL=$(cd "${FZMODE_PROTOCOL:-${PROTOCOL:-$runner/external/protocol}}" && pwd)
export FZMODE_ORACLE_OUT=${FZMODE_ORACLE_OUT:-$(dirname "$runner")/fzmode-oracle}
mkdir -p "$FZMODE_ORACLE_OUT"
O=$FZMODE_ORACLE_OUT
cat > "$O/nuget.config" <<XML
<?xml version="1.0" encoding="utf-8"?>
<configuration>
  <packageSources>
    <clear />
    <add key="localcache" value="$HOME/.nuget/packages" />
  </packageSources>
</configuration>
XML
LOCK=(flock -s "$HOME/projects/mode-notes/game240.lock" flock -s -o "$HOME/projects/mode-notes/heavy.lock")
build() {
  "${LOCK[@]}" dotnet build "$here/$1" -c Release --disable-build-servers -nodeReuse:false -v quiet -nologo \
    --configfile "$O/nuget.config"
}
build compile/Oracle.csproj
build read/OracleRead.csproj
build terms/TermsOracle.csproj
for w in "oracle Oracle oracle" "oracle-read OracleRead oracle-read" "oracle-terms TermsOracle termsoracle"; do
  set -- $w
  printf '#!/bin/sh\nexec dotnet "%s/bin/%s/Release/net10.0/%s.dll" "$@"\n' "$O" "$2" "$3" > "$O/$1.sh"
  chmod +x "$O/$1.sh"
done
echo "oracle: $O/oracle.sh, $O/oracle-read.sh, $O/oracle-terms.sh (protocol $(git -C "$FZMODE_PROTOCOL" rev-parse --short HEAD 2>/dev/null || echo '?'))"

if [ "$what" = dump ]; then
  # the dumping ModeCompiler: the protocol's own file with its two public Compile calls handing the source to the hook
  mkdir -p "$O/dump-src"
  sed -e 's/Compile(source, ModeLibrary.Macros, ModeLibrary.Subs);/Compile(ModeDumpHook.Dump(source, null), ModeLibrary.Macros, ModeLibrary.Subs);/' \
      -e 's/return Compile(source, macros, subs);/return Compile(ModeDumpHook.Dump(source, library), macros, subs);/' \
      "$FZMODE_PROTOCOL/net/src/Online.Protocol/Modes/ModeCompiler.cs" > "$O/dump-src/ModeCompiler.Dump.cs"
  [ "$(grep -c ModeDumpHook "$O/dump-src/ModeCompiler.Dump.cs")" = 2 ] || { echo "oracle: ModeCompiler.cs changed shape: fix the dump's sed"; exit 1; }
  FZMODE_DUMP_SRC=$O/dump-src build dump/Protocol.Tests.Dump.csproj
  # ModeBoardTests finds protocol/quickplay by climbing from the program's folder: run it from a copy whose parent
  # holds a link to the protocol's protocol/
  mkdir -p "$O/dump-run" "$O/test-sources"
  cp -r "$O/bin/Protocol.Tests.Dump/Release/net10.0/." "$O/dump-run/bin/"
  ln -sfn "$FZMODE_PROTOCOL/protocol" "$O/dump-run/protocol"
  mkdir -p "$O/tmp"
  (cd "$O/dump-run/bin" && FZMODE_DUMP_DIR=$O/test-sources TMPDIR=$O/tmp dotnet Protocol.Tests.dll) | tail -3
  echo "oracle: the test suite's sources in $O/test-sources (std/: $(ls "$O/test-sources/std" | wc -l), library/: $(ls "$O/test-sources/library" | wc -l))"
fi
