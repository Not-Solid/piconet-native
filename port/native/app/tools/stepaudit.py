#!/usr/bin/env python3
"""stepaudit.py EXE AUDIT [--allow step-host-data.tsv] [--audit-allow step-audit.tsv] [-v]

Judges a run's audit of the rollback worker's steps (app_audit.c: APP_RERUN_AUDIT=AUDIT with APP_RERUN_AUDIT_WORKER=1
and APP_RERUN_AUDIT_EVERY=1, the worker in "compare" or "check" so that its jobs run on the game's thread): every
place of the program's own writable data a worker's step read or wrote, named (nm, addr2line), against the rule of
port/native/sim/sim_inst.h, "What the code of a step may keep outside the arena":
  - nothing of a race's console-side state (the SIM_INST sections) is touched, but a word step-audit.tsv lists as
    read only (a constant that sits there for want of a retail place);
  - nothing is written, but what step-audit.tsv lists with `w` and why;
  - what is read is a frozen table of step-host-data.tsv, one of SIM_STR_AT's caches (section pstr), or a row of
    step-audit.tsv (the program's own words on the worker's path: its slot, a test's switch).
Thread-local data is outside the audited segment: it never shows. Exit 1 with the places that break the rule; the
symbols reached and their counts on stdout (-v: every place with its function).
step-audit.tsv: symbol (a pattern, * any run of characters), access (r or w: w allows reads too), reason.
SPDX-License-Identifier: MPL-2.0
This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/."""
import argparse
import bisect
import fnmatch
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("exe")
    ap.add_argument("audit")
    ap.add_argument("--allow", default=str(HERE.parent.parent / "sim/step-host-data.tsv"))
    ap.add_argument("--audit-allow", default=str(HERE.parent / "step-audit.tsv"))
    ap.add_argument("-v", action="store_true")
    a = ap.parse_args()
    head = [l for l in open(a.audit) if l.startswith("#")]
    rows = [l.split() for l in open(a.audit) if l.strip() and not l.startswith("#")]
    syms, sections = [], {}
    for l in subprocess.run(["nm", "-S", "-C", "--defined-only", a.exe], capture_output=True, text=True).stdout.splitlines():
        p = l.split(None, 3)
        if len(p) == 4 and p[2] in "bBdDsSgGcC":
            syms.append((int(p[0], 16), int(p[1], 16), p[3]))
    # the sections by name (readelf -S -W: [Nr] Name Type Address Off Size ..)
    for l in subprocess.run(["readelf", "-S", "-W", a.exe], capture_output=True, text=True).stdout.splitlines():
        q = l.replace("[", " ").replace("]", " ").split()
        if len(q) > 5 and q[0].isdigit() and q[1] in ("pinst", "pinstb", "pstr"):
            sections[q[1]] = (int(q[3], 16), int(q[3], 16) + int(q[5], 16))
    syms.sort()
    addrs = [s[0] for s in syms]
    if "pinst" not in sections or "pstr" not in sections:
        sys.exit("stepaudit: the program has no pinst / pstr section (not a native Linux build?)")

    def within(x, name):
        return name in sections and sections[name][0] <= x < sections[name][1]

    def dsym(x):
        i = bisect.bisect_right(addrs, x) - 1
        if i >= 0 and x < syms[i][0] + max(syms[i][1], 1):
            return syms[i][2]
        return "?%x" % x

    frozen = []
    for l in open(a.allow):
        c = l.rstrip("\n").split("\t")
        if len(c) == 4 and not l.startswith("#") and c[2] == "frozen":
            frozen.append(c[1])
    own = []
    if Path(a.audit_allow).exists():
        for n, l in enumerate(open(a.audit_allow), 1):
            c = l.rstrip("\n").split("\t")
            if not l.strip() or l.startswith("#"):
                continue
            if len(c) != 3 or c[1] not in ("r", "w") or not c[2].strip():
                sys.exit(f"stepaudit: {a.audit_allow}:{n}: a row is symbol, access (r or w), reason")
            own.append((c[0], c[1]))
    pcs = sorted({r[1] for r in rows})
    out = subprocess.run(["addr2line", "-f", "-C", "-s", "-e", a.exe] + pcs, capture_output=True, text=True).stdout.splitlines() if pcs else []
    fn = {pcs[i]: out[2 * i] for i in range(len(pcs))}
    seen, bad = {}, {}
    for r in rows:
        count, pc, data, write = int(r[0]), r[1], int(r[2], 16), len(r) > 4 and r[4] == "1"
        name = dsym(data)
        inst = within(data, "pinst") or within(data, "pinstb")
        if inst and not write and any(fnmatch.fnmatchcase(name, s) and acc == "r" for s, acc in own):
            why = None      # (a word of SIM_INST's section that step-audit.tsv lists as read only, with why it never changes)
        elif inst:
            why = "a race's console-side state (SIM_INST)"
        elif within(data, "pstr"):
            why = None      # (SIM_STR_AT's cache: the same value whoever writes it)
        elif any(fnmatch.fnmatchcase(name, s) and (acc == "w" or not write) for s, acc in own):
            why = None
        elif not write and any(fnmatch.fnmatchcase(name, s) for s in frozen):
            why = None
        else:
            why = "written" if write else "read, and no frozen table or listed word"
        key = (name, "W" if write else "r")
        seen[key] = seen.get(key, 0) + count
        if why:
            bad.setdefault((name, "W" if write else "r", why), set()).add(fn.get(pc, "?"))
        if a.v:
            print(f"{count:>9} {'W' if write else 'r'} {name:44} <- {fn.get(pc, '?')}{'   ' + why.upper() if why else ''}")
    print("stepaudit: " + (head[0][2:].strip() if head else a.audit))
    for (name, acc), n in sorted(seen.items()):
        print(f"  {n:>9} {acc} {name}")
    if bad:
        print(f"stepaudit: FAIL: {len(bad)} places a worker's step may not touch (port/native/sim/sim_inst.h):", file=sys.stderr)
        for (name, acc, why), fns in sorted(bad.items()):
            print(f"  {acc} {name}: {why}; from {', '.join(sorted(fns)[:6])}", file=sys.stderr)
        sys.exit(1)
    if not rows:
        print("stepaudit: NOTHING AUDITED: no worker's step ran under the audit (the worker in \"compare\" with the rule "
              "\"always\"? APP_RERUN_AUDIT_SKIP past the run's end?)", file=sys.stderr)
        sys.exit(2)
    print(f"stepaudit: PASS: {len(seen)} symbols reached, none a worker's step may not touch")


if __name__ == "__main__":
    main()
