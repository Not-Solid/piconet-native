#!/bin/bash
# run.sh OUT TEST N [FILTER] [SEED]: one test in each of its builds (plain; guard, with the AArch64 guards compiled in
# and ppc_ops.h's tested forms; t_mtx also old, the matrix library's old code under the plain forms).
# The game's main.dol (for the library's tables) is DOL, default the kept module build's; main.rel's image REL.
set -euo pipefail
O=${1:?OUT}; T=${2:?TEST}; N=${3:?N}; F=${4:-all}; S=${5:-1}
export DOL=${DOL:-$HOME/linux-build/v061/gen/cg-v061al/generated/main.dol}
export REL=${REL:-$O/main_rel.bin} # main.rel relocated (build.sh makes it; game data, it stays in OUT)
for v in plain guard old; do
  [ -x "$O/$T-$v" ] || continue
  echo "== $T-$v $N $F seed $S"; "$O/$T-$v" "$N" "$F" "$S"
done
