#!/usr/bin/env python3
"""hostdata.py: the build's check of what a step's code keeps outside the arena (port/native/sim/sim_inst.h,
"What the code of a step may keep outside the arena").

    hostdata.py --readobj LLVM_READOBJ --allow step-host-data.tsv --objs OBJS.txt --out REPORT.tsv [--base DIR]
                [--functions TREE/tables/functions.tsv]

OBJS.txt names the step's objects, one a line: the generated tree's units, sim/ and ppc/ (the build's objs.txt). The
rollback worker runs their code on threads of its own, over arenas of its own, while the game's thread runs it too
(port/native/app/app_worker.cpp), so every byte of host data they can write is shared between threads unless it is
thread-local. Each symbol of a writable section in them must be one of:
  thread   in a thread-local section (SIM_THREAD, `__thread`): the running thread's own; nothing to list
  cache    in section pstr, named portable_s_: SIM_STR_AT's kept offset of a string literal, the same value whoever
           writes it (the generator's portable.h); nothing to list
  a row of step-host-data.tsv: object (a path pattern from the build folder, `*` any run of characters), symbol, kind,
  reason. The kinds:
    frozen   written at set-up only, before any step runs, and only read after
    race     a race's console-side state (SIM_INST, sim_inst.h): the game thread's, never reached by a step run again
             (app_audit.c holds a run to it). The row must be in the SIM_INST sections, and a SIM_INST symbol takes no
             other kind. A decomp global the tree keeps here because retail's place for it is not known says so in its
             reason ("no retail place yet"): race state outside the arena, to be given its place (global-places.tsv)
    host     the host's own, in a function no step reaches (the drawing's marks, the demo's music, the fault reporter)
    sink     written and never read
A symbol with no row fails the build with its name, and so does a row nothing matches (while its object is built):
the list is what the objects hold, no more. An object pattern that starts with `elf:` or `coff:` is a row of that
build's objects only (the C runtime's own statics differ). With --functions, a tree unit whose functions are of the
step's closures (step, uncertain) may have no row of any kind: the code every step runs keeps nothing outside the
arena but the two kinds above. REPORT.tsv lists every writable symbol with its kind.
Works on ELF and COFF objects (the Linux and the Windows build). Standard library only.
SPDX-License-Identifier: MPL-2.0
This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/."""
import argparse
import fnmatch
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

KINDS = ("frozen", "race", "host", "sink")
INST_SECTIONS = ("pinst", "pinstb", ".pinst$m", ".pinsb$m", ".pinst", ".pinsb")
CACHE_SECTIONS = ("pstr", ".pstr$m", ".pstr")
CACHE_NAME = re.compile(r"(^|\.)portable_s_(\.\d+)?$")
OPEN_LIST = re.compile(r"\[( \(0x[0-9A-Fa-f]+\))?$")   # `Flags [ (0x3)`, `Characteristics [ (0xC0300080)`, `Symbols [`


def blocks(text: str, head: str):
    """The `head { .. }` blocks of llvm-readobj's text, each as its lines (nested blocks and lists flattened)."""
    out, cur, depth = [], None, 0
    for line in text.splitlines():
        s = line.strip()
        if cur is None:
            if s == head + " {":
                cur, depth = [], 1
            continue
        if s.endswith("{") or OPEN_LIST.search(s):
            depth += 1
        elif s in ("}", "]"):
            depth -= 1
            if depth == 0:
                out.append(cur)
                cur = None
                continue
        cur.append(s)
    return out


def field(lines, key):
    for s in lines:
        if s.startswith(key + ":"):
            return s[len(key) + 1:].strip()
    return None


def scan(readobj: str, obj: str):
    """(coff, [(section, symbol, size or None, thread-local)]) of obj's symbols in writable sections."""
    r = subprocess.run([readobj, "--sections", "--symbols", obj], capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError(f"{obj}: llvm-readobj: {r.stderr.strip()[:200]}")
    text = r.stdout
    if not text.strip() or "Sections [" not in text:
        return None, []    # (an empty object: a tree unit that did not compile, tree-failed.tsv)
    coff = "Format: COFF" in text
    writable, tls = {}, {}
    for b in blocks(text, "Section"):
        name = (field(b, "Name") or "").split(" (")[0]
        key = field(b, "Number") if coff else field(b, "Index")
        if coff:
            w = any(s.startswith("IMAGE_SCN_MEM_WRITE") for s in b)
            t = name.startswith(".tls")
        else:
            w = any(s.startswith("SHF_WRITE") for s in b)
            t = any(s.startswith("SHF_TLS") for s in b)
        writable[key] = (name, w)
        tls[key] = t
    out = []
    for b in blocks(text, "Symbol"):
        name = (field(b, "Name") or "")
        name = name if coff else re.sub(r" \(\d+\)$", "", name)
        sec = field(b, "Section") or ""
        m = re.match(r"(.*) \((0x[0-9A-Fa-f]+|\d+)\)$", sec)
        if not m:
            continue
        key = str(int(m.group(2), 0))
        if key not in writable or not writable[key][1]:
            continue
        secname = writable[key][0]
        if coff:
            # a section's own symbol (the name is the section's) and a label of no data are not data
            if name == secname or field(b, "StorageClass", ) not in ("Static (0x3)", "External (0x2)"):
                continue
            size = None
        else:
            if (field(b, "Type") or "").split(" ")[0] not in ("Object", "TLS", "None", "Common"):
                continue
            size = int(field(b, "Size") or "0")
            if (field(b, "Type") or "").startswith("None") and size == 0:
                continue
        if not name:
            continue
        out.append((secname, name, size, tls[key]))
    # ELF common symbols (a tentative definition with -fcommon): writable too
    if not coff:
        for b in blocks(text, "Symbol"):
            if (field(b, "Section") or "").startswith("Common"):
                out.append(("*COM*", re.sub(r" \(\d+\)$", "", field(b, "Name") or ""), int(field(b, "Size") or "0"), False))
    return coff, out


def read_allow(path: Path):
    rows = []
    for n, line in enumerate(path.read_text().splitlines(), 1):
        if not line.strip() or line.startswith("#"):
            continue
        c = line.split("\t")
        if len(c) != 4 or c[2] not in KINDS or not c[3].strip():
            sys.exit(f"hostdata: {path}:{n}: a row is object, symbol, kind ({', '.join(KINDS)}), reason")
        fmt = None
        for f in ("elf", "coff"):
            if c[0].startswith(f + ":"):
                fmt, c[0] = f, c[0][len(f) + 1:]
        rows.append(dict(obj=c[0], sym=c[1], kind=c[2], why=c[3], line=n, used=False, fmt=fmt))
    return rows


def step_units(path):
    """The tree's units (as objects: tree/<unit>.o) that hold a function of the step's closures."""
    out = set()
    lines = Path(path).read_text().splitlines()
    head = lines[0].split("\t")
    ci, ui = head.index("closure"), head.index("unit")
    for line in lines[1:]:
        c = line.split("\t")
        if len(c) > max(ci, ui) and c[ci] in ("step", "uncertain") and c[ui].endswith(".c"):
            out.add("tree/" + c[ui][:-2] + ".o")
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--readobj", required=True)
    ap.add_argument("--allow", required=True, action="append", help="a table of rows (more than one: each read)")
    ap.add_argument("--objs", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--base", default=None, help="the build folder (default: the folder of --objs)")
    ap.add_argument("--functions", default=None, help="the tree's tables/functions.tsv (the units' closures)")
    a = ap.parse_args()
    base = Path(a.base) if a.base else Path(a.objs).resolve().parent
    objs = [l.strip() for l in Path(a.objs).read_text().splitlines() if l.strip()]
    allow = [r for path in a.allow for r in read_allow(Path(path))]
    of_step = step_units(a.functions) if a.functions else set()
    with ThreadPoolExecutor(16) as ex:
        scans = list(ex.map(lambda o: scan(a.readobj, o), objs))

    def rel(o):
        try:
            return str(Path(o).resolve().relative_to(base.resolve()))
        except ValueError:
            return o

    report, bad = [], []
    rels = [rel(o) for o in objs]
    coff = any(c for c, _ in scans)
    allow = [r for r in allow if r["fmt"] in (None, "coff" if coff else "elf")]
    for o, (_, syms) in zip(rels, scans):
        for sec, name, size, is_tls in sorted(set(syms), key=lambda x: (x[0], x[1], x[2] or 0)):
            if is_tls:
                kind, why = "thread", ""
            elif sec in CACHE_SECTIONS:
                if CACHE_NAME.search(name):
                    kind, why = "cache", ""
                else:
                    kind, why = None, "in the string caches' section and not one of SIM_STR_AT's"
            else:
                row = next((r for r in allow if fnmatch.fnmatchcase(name, r["sym"]) and fnmatch.fnmatchcase(o, r["obj"])), None)
                if o in of_step:
                    kind, why = None, "a unit of the step's closures keeps host data (give the global its retail place)"
                elif row is None:
                    kind, why = None, "no row"
                else:
                    row["used"] = True
                    kind, why = row["kind"], row["why"]
                    inst = sec in INST_SECTIONS
                    if inst != (kind == "race"):
                        kind, why = None, (f"in the race's host state (SIM_INST) and listed as {row['kind']}" if inst else
                                           "listed as a race's (SIM_INST) and not in its sections")
            report.append((o, sec, name, "" if size is None else str(size), kind or "UNLISTED", why))
            if kind is None:
                bad.append(f"  {o}: {name} ({sec}): {why}")
    for r in allow:
        if not r["used"] and any(fnmatch.fnmatchcase(o, r["obj"]) for o in rels):
            bad.append(f"  {r['line']}: {r['obj']} {r['sym']}: nothing in the objects is that (take the row out)")
    Path(a.out).write_text("object\tsection\tsymbol\tsize\tkind\treason\n" + "".join("\t".join(r) + "\n" for r in report))
    counts = {}
    for r in report:
        counts[r[4]] = counts.get(r[4], 0) + 1
    print("hostdata: " + ", ".join(f"{v} {k}" for k, v in sorted(counts.items())) + f" in {len(objs)} objects")
    if bad:
        print("hostdata: host data in a step's objects that is none of the kinds a step may keep "
              "(port/native/sim/sim_inst.h; rows in " + ", ".join(a.allow) + "):", file=sys.stderr)
        print("\n".join(bad[:60]), file=sys.stderr)
        if len(bad) > 60:
            print(f"  ... and {len(bad) - 60} more ({a.out})", file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()
