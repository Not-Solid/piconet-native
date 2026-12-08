#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""covered.py COV.json TREE [--base BASE.json] [--out DIR]: what a native run executed, for choosing races by coverage.

COV.json is `llvm-cov export -skip-expansions` of a coverage build's simrun (../sim/build.sh SIM_COVERAGE=1) with the
counts of one run, or of several merged (llvm-profdata merge). TREE is the generated tree the build compiled (its
tables/functions.tsv names each function's closure). Printed:

  hand C      port/native/sim and port/native/ppc: functions run / defined per file, and every function never run
  rule sites  each call of a sim_rule_* / sim_img_* function the rule rows put into the tree (rule-sites*.tsv): the
              unit, the line, the count of the call's place; the rows' functions in sim_rules*.c / sim_seat.c never run
  the tree    functions run per closure (step, frame, setup, ghost, uncertain), and branches taken both ways

With --base, only what COV reaches that BASE does not: the functions and the branch directions a candidate race adds
(the owner's rule: add a race only if it reaches code not yet compared). --out writes the lists as TSV files.
Run with python3 -I."""
import argparse
import collections
import json
import pathlib
import re
import sys

OURS = ("/port/native/sim/", "/port/native/ppc/")
RULE_FILES = re.compile(r"/port/native/sim/(sim_rules\w*|sim_seat)\.c$")
SITE_CALL = re.compile(r"\b(sim_rule_\w+|sim_img_\w+)\s*\(")


def load(path):
    d = json.loads(pathlib.Path(path).read_text())["data"][0]
    funcs = {}
    for f in d["functions"]:
        fname = f["filenames"][0]
        name = f["name"].split(":")[-1]
        key = (fname, name)
        # one function, several copies (a static helper in many units: each its own row): counts add
        prev = funcs.get(key)
        br = [(b[0], b[1], b[2], b[3]) for b in f["branches"]]
        if prev:
            prev["count"] += f["count"]
            prev["branches"] += br
        else:
            funcs[key] = {"count": f["count"], "branches": br, "line": f["regions"][0][0] if f["regions"] else 0}
    segs = {f["filename"]: f["segments"] for f in d["files"]}
    return funcs, segs


def branches(path):
    d = json.loads(pathlib.Path(path).read_text())["data"][0]
    taken, every = set(), set()
    for fl in d["files"]:
        for b in fl["branches"]:  # [line, col, end line, end col, true count, false count, file, expanded, kind]
            for k, cnt in (("T", b[4]), ("F", b[5])):
                key = (fl["filename"], b[0], b[1], k)
                every.add(key)
                if cnt:
                    taken.add(key)
    return taken, every


def count_at(segments, line, col):
    """the count of the region in force at (line, col): the last segment with a count at or before it"""
    c = None
    for s in segments:
        if (s[0], s[1]) > (line, col):
            break
        if s[3]:
            c = s[2]
    return c


def closures(tree):
    out = {}
    for line in (pathlib.Path(tree) / "tables" / "functions.tsv").read_text().splitlines()[1:]:
        f = line.split("\t")
        out[f[0]] = f[4]
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cov")
    ap.add_argument("tree")
    ap.add_argument("--base")
    ap.add_argument("--out")
    a = ap.parse_args()
    funcs, segs = load(a.cov)
    clos = closures(a.tree)
    out = pathlib.Path(a.out) if a.out else None
    if out:
        out.mkdir(parents=True, exist_ok=True)

    if a.base:
        bfuncs, _ = load(a.base)
        new = sorted(k for k, f in funcs.items() if f["count"] and not (bfuncs.get(k) or {}).get("count"))
        t1, _ = branches(a.cov)
        t0, _ = branches(a.base)
        nb = sorted(t1 - t0)
        print(f"covered: {len(new)} functions run that the base never ran; {len(nb)} branch directions new")
        per = collections.Counter(pathlib.Path(k[0]).name for k in nb)
        for k in new:
            print(f"  new function\t{k[1]}\t{clos.get(k[1], '-')}\t{k[0].split('/tree/src/')[-1].split('/port/native/')[-1]}")
        for f, n in per.most_common(40):
            print(f"  new branches\t{n}\t{f}")
        if out:
            (out / "new-functions.tsv").write_text("".join(f"{k[1]}\t{k[0]}\n" for k in new))
            (out / "new-branches.tsv").write_text("".join(f"{b[0]}\t{b[1]}:{b[2]}\t{b[3]}\n" for b in nb))
        return 0

    # ---- hand C ----
    print("hand C (port/native/sim, port/native/ppc): functions run / defined, then those never run")
    never = []
    per = collections.defaultdict(lambda: [0, 0])
    for (fname, name), f in sorted(funcs.items()):
        if not any(o in fname for o in OURS):
            continue
        short = fname.split("/port/native/")[-1]
        per[short][1] += 1
        if f["count"]:
            per[short][0] += 1
        else:
            never.append((short, name, f["line"]))
    for short, (r, n) in sorted(per.items()):
        print(f"  {short}\t{r}/{n}")
    for short, name, line in never:
        print(f"  never\t{short}:{line}\t{name}")

    # ---- the rule sites in the tree ----
    print("rule sites: calls of the rows' C in the tree (unit:line, count; 0 = the race never reached the site)")
    site_rows = []
    for fname, s in sorted(segs.items()):
        if "/tree/src/" not in fname:
            continue
        try:
            text = pathlib.Path(fname).read_text().splitlines()
        except OSError:
            continue
        for i, line in enumerate(text, 1):
            if line.lstrip().startswith("extern") or "sim_rule_" not in line and "sim_img_" not in line:
                continue
            for m in SITE_CALL.finditer(line):
                c = count_at(s, i, m.start() + 1)
                site_rows.append((fname.split("/tree/src/")[-1], i, m.group(1), c))
    reached = sum(1 for r in site_rows if r[3])
    print(f"  {reached} of {len(site_rows)} call places reached")
    for unit, line, fn, c in site_rows:
        print(f"  {'ran' if c else 'NEVER'}\t{c}\t{fn}\t{unit}:{line}")
    rules_never = [(k, f) for k, f in sorted(funcs.items()) if RULE_FILES.search(k[0]) and not f["count"]]
    print(f"  the rows' C never run ({len(rules_never)}): " + ", ".join(k[1] for k, _ in rules_never))

    # ---- the tree ----
    print("the tree: functions run per closure")
    cnt = collections.defaultdict(lambda: [0, 0])
    tree_never = []
    for (fname, name), f in funcs.items():
        if "/tree/src/" not in fname or name not in clos:
            continue
        c = clos[name]
        cnt[c][1] += 1
        if f["count"]:
            cnt[c][0] += 1
        else:
            tree_never.append((c, name))
    for c, (r, n) in sorted(cnt.items()):
        print(f"  {c}\t{r}/{n}")
    taken, every = branches(a.cov)
    tb = {b for b in every if "/tree/src/" in b[0]}
    print(f"  branch directions taken in the tree: {len(taken & tb)} of {len(tb)}")
    if out:
        (out / "hand-never.tsv").write_text("".join(f"{s}\t{l}\t{n}\n" for s, n, l in never))
        (out / "sites.tsv").write_text("".join(f"{u}\t{l}\t{fn}\t{c}\n" for u, l, fn, c in site_rows))
        (out / "tree-never.tsv").write_text("".join(f"{c}\t{n}\n" for c, n in sorted(tree_never)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
