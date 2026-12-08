#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The stage-0 build check: compile every unit of a generated tree for both targets and count.

    check.py TREE --sim DIR [--clang PATH] [--jobs 16] [--ppc DIR]

Each unit is compiled alone (`-c`, objects discarded) for x86-64-v3 and for AArch64 with the sim's float
rules: no contraction, no fast-math. `--ppc DIR` names the folder that holds ppc/ppc_ops.h and
ppc/ppc_mtx.h (stage 1's port/native); without it the tree's own throwaway stubs/ are used. `--sim DIR` is stage
2's port/native/sim: the tree follows its memory rule and includes its sim_mem.h (and the function table's
sim_fntab.h); PORTABLE_SIM in the environment gives the default.
Writes TREE/check/<target>.log and prints the counts; exit 1 when a unit fails.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import os
import re
import subprocess
import sys
from pathlib import Path

TARGETS = {
    "x86-64-v3": ["--target=x86_64-unknown-linux-gnu", "-march=x86-64-v3"],
    "aarch64": ["--target=aarch64-linux-gnu"],
}
# the sim's rules (native-runner-study 2.1), and a freestanding compile: the units bring their own types. The
# compiler's own freestanding headers stay visible (-nostdlibinc, not -nostdinc): stage 1's include <stdint.h>.
FLAGS = ["-std=gnu17", "-O2", "-ffp-contract=off", "-fno-fast-math", "-fwrapv", "-fno-strict-aliasing",
         "-fno-builtin", "-ffreestanding", "-nostdlibinc", "-fno-color-diagnostics", "-fno-caret-diagnostics",
         "-ferror-limit=0", "-c", "-o", "/dev/null"]
# MWCC accepts these and the decomp's matched C relies on them; counted, not hidden
DEMOTED = ["-Wno-error=implicit-function-declaration", "-Wno-error=int-conversion",
           "-Wno-error=incompatible-pointer-types", "-Wno-error=implicit-int",
           "-Wno-error=incompatible-function-pointer-types", "-Wno-error=return-type"]
DIAG_RE = re.compile(r"^(.*?):(\d+):(\d+): (warning|error|fatal error): (.*)$")


def compile_one(clang: str, tree: Path, ppc: Path, sim: Path, unit: str, tflags):
    cmd = [clang] + tflags + FLAGS + DEMOTED + ["-I", str(tree / "include"), "-I", str(ppc), "-I", str(sim), unit]
    cp = subprocess.run(cmd, cwd=tree, text=True, capture_output=True)
    return unit, cp.returncode, cp.stderr


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("tree")
    ap.add_argument("--clang", default=os.environ.get("PORTABLE_CLANG", "clang"))
    ap.add_argument("--jobs", type=int, default=16)
    ap.add_argument("--ppc")
    ap.add_argument("--sim", default=os.environ.get("PORTABLE_SIM"), help="stage 2's port/native/sim (sim_mem.h)")
    ap.add_argument("--only", help="one target")
    args = ap.parse_args()
    tree = Path(args.tree).resolve()
    ppc = Path(args.ppc).resolve() if args.ppc else tree / "stubs"
    if not args.sim or not (Path(args.sim) / "sim_mem.h").is_file():
        ap.error("--sim DIR (stage 2's port/native/sim, holding sim_mem.h) is needed: the tree follows its memory rule")
    sim = Path(args.sim).resolve()
    units = sorted(str(p.relative_to(tree)) for p in (tree / "src").rglob("*.c"))
    (tree / "check").mkdir(exist_ok=True)
    bad = 0
    for target, tflags in TARGETS.items():
        if args.only and args.only != target:
            continue
        with concurrent.futures.ThreadPoolExecutor(args.jobs) as ex:
            res = sorted(ex.map(lambda u: compile_one(args.clang, tree, ppc, sim, u, tflags), units))
        failed = [u for u, rc, _ in res if rc != 0]
        kinds = {}
        nwarn = nerr = 0
        with open(tree / "check" / f"{target}.log", "w") as log:
            for u, rc, err in res:
                seen = set()
                for ln in err.splitlines():
                    m = DIAG_RE.match(ln)
                    if not m:
                        continue
                    key = (m.group(1), m.group(2), m.group(3), m.group(5))
                    if key in seen:
                        continue
                    seen.add(key)
                    log.write(f"{u}\t{ln}\n")
                    flag = re.search(r"\[(-W[^\]]+)\]$", m.group(5))
                    if m.group(4) == "warning":
                        nwarn += 1
                        k = flag.group(1) if flag else "warning (no flag)"
                    else:
                        nerr += 1
                        k = "ERROR " + re.sub(r"'[^']*'", "'…'", m.group(5))[:90]
                    kinds[k] = kinds.get(k, 0) + 1
        print(f"{target}: {len(units)} units, {len(units) - len(failed)} compile, {len(failed)} fail, "
              f"{nerr} errors, {nwarn} warnings")
        for k, v in sorted(kinds.items(), key=lambda kv: (-kv[1], kv[0])):
            print(f"    {v:6d}  {k}")
        for u in failed[:40]:
            print("    FAIL", u)
        bad += len(failed)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
