#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""mklink.py: the generated parts of the sim library's link, from the compiled objects of one target.

  mklink.py --objs LIST --tree TREE --nm NM --objdump OBJDUMP --out DIR

LIST names every object of the library (generated tree, port/native/ppc, port/native/sim). Writes into DIR:

  fntab-no-row.tsv  functions of the tree's functions.tsv that some object defines and the generator's function
                  table (TREE/src/portable/sim_fntab.c, the one definition of sim_fn_rows) has no row for
  sim_stubs.c     a LOUD stub for every function the objects call and nothing defines: it stops the sim with the
                  function's name and why it is missing (sim_missing). Never a silent one
  sim_stubs.ld    every data symbol the objects read and nothing defines, at an address no process maps
                  (0x10000 + 0x100 a symbol): a read stops the sim with the symbol's name (sim_os_fault_reporter)
                  It also holds sim_fn_stub_rows: a function-table row for every stub named by its retail address
                  (fn_1_<off>, fn_8<addr>), function or data stub, so that game code storing such a function's address
                  (a presentation task registered on a task list, a callback) stores the retail address, as on the
                  console. A call through it reaches the stub and stops with the name (a data stub's address faults)
  link.tsv        each stub: symbol, kind, why
  dupes.tsv       symbols defined by more than one object (the link fails on them: stage 0 or 1 must settle each)

Host C library functions (stage 0's HOST_LIBC) are left to the C library. Run with python3 -I."""
import argparse
import collections
import pathlib
import re
import subprocess
import sys

HOST_LIBC = {
    "sprintf", "vsprintf", "snprintf", "vsnprintf", "printf", "vprintf", "fprintf", "vfprintf", "puts", "fputs",
    "fopen", "fclose", "fwrite", "fread", "fflush", "fseek", "ftell", "setvbuf", "fgets", "fputc", "putc",
    "memcpy", "memset", "memmove", "memcmp", "memchr", "strlen", "strcpy", "strncpy", "strcat", "strncat",
    "strcmp", "strncmp", "strchr", "strrchr", "strstr", "atoi", "strtol", "strtoul", "wcstombs", "mbstowcs",
    "abort", "exit",
    "atof",   # (MSL's fn_80083E84: portable/simset.py HOST_LIBC)
}
# the Windows target's (COFF): names the C runtime and the linker give, and constants the compiler emits as
# COMDATs that every object may define (MSVC-mangled string literals, float and vector constants)
WIN_RUNTIME = {"__chkstk", "_fltused", "_tls_index", "__security_cookie", "__security_check_cookie", "__GSHandlerCheck"}
COMDAT_PREFIXES = ("??_C@", "__real@", "__xmm@", "__ymm@", "__zmm@")
STUB_BASE = 0x10000
# the framework's own entry points that the tree is expected to provide one day, with weak references: not stubs
WEAK_OK = {"portable_memory_rule"}


def nm_all(tool, objs, jobs=16):
    """llvm-nm's listing of each object, in the objects' order: many objects to one llvm-nm (its `\nOBJ:` headers
    split the listing), the batches side by side (one process per object took most of a build's link step)."""
    import concurrent.futures
    batches = [objs[i:i + 200] for i in range(0, len(objs), 200)]

    def run(batch):
        if len(batch) == 1:
            return {batch[0]: subprocess.run([tool, "--no-sort", batch[0]], capture_output=True, text=True,
                                             check=True).stdout}
        out = subprocess.run([tool, "--no-sort"] + batch, capture_output=True, text=True, check=True).stdout
        part, cur, want = {}, None, set(batch)
        for line in out.splitlines(keepends=True):
            if line.endswith(":\n") and line[:-2] in want and line[:-2] not in part:
                cur = line[:-2]
                part[cur] = ""
            elif cur is not None:
                part[cur] += line
        missing = want - set(part)
        if missing:
            raise SystemExit(f"mklink: llvm-nm's listing has no part for {sorted(missing)[:3]}")
        return part

    with concurrent.futures.ThreadPoolExecutor(jobs) as ex:
        parts = {}
        for p in ex.map(run, batches):
            parts.update(p)
    return [parts[o] for o in objs]


def nm(tool, obj, kinds, weak, listing=None):
    out = listing if listing is not None else \
        subprocess.run([tool, "--no-sort", obj], capture_output=True, text=True, check=True).stdout
    defined, undefined = set(), set()
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 2 and parts[0] in ("U", "w", "v"):
            (undefined if parts[0] == "U" else set()).add(parts[1])
        elif len(parts) == 3 and parts[1] not in ("U", "w", "v"):
            if parts[1].isupper():  # global definitions only
                defined.add(parts[2])
                if parts[1] in ("W", "V"):  # weak: a stand-in any strong definition replaces (sim_sdk.c's)
                    weak.add(parts[2])
                kinds.setdefault(parts[2], "function" if parts[1] in ("T", "W") else "data")
                if parts[1] == "T":
                    kinds[parts[2]] = "function"
    return defined, undefined


def called(tool, obj):
    """Symbols an object reaches by a call relocation (x86-64 PLT32/PC32 from a call, AArch64 CALL26/JUMP26). A COFF
    object (the Windows target) has one relocation kind for calls and data (IMAGE_REL_AMD64_REL32): there the
    instruction the relocation sits in says it (a call, or a jump: a tail call)."""
    out = subprocess.run([tool, "-r", obj], capture_output=True, text=True, check=True).stdout
    calls = set()
    if "IMAGE_REL_AMD64" in out:
        out = subprocess.run([tool, "-dr", obj], capture_output=True, text=True, check=True).stdout
        last = ""
        for line in out.splitlines():
            m = re.search(r"IMAGE_REL_AMD64_REL32\s+(\S+?)(?:[-+]0x[0-9a-f]+)?$", line)
            if m:
                if re.search(r"\t(callq?|jmpq?|j[a-z]{1,3})\t", last):
                    calls.add(m.group(1))
            elif line.strip():
                last = line
        return calls
    for line in out.splitlines():
        m = re.search(r"R_(X86_64_PLT32|AARCH64_CALL26|AARCH64_JUMP26)\s+(\S+?)(?:[-+]0x[0-9a-f]+)?$", line)
        if m:
            calls.add(m.group(2))
    return calls


GAME_FN = re.compile(r"^fn_(?:[0-9]+_)?[0-9A-F]+$")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--objs", required=True)
    ap.add_argument("--tree", required=True)
    ap.add_argument("--nm", required=True)
    ap.add_argument("--objdump", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--own", default="", help="a list of this folder's own objects: what they need of the C "
                    "library is the C library's (the OS layer), so their undefined symbols are never stubbed")
    a = ap.parse_args()
    tree, out = pathlib.Path(a.tree), pathlib.Path(a.out)
    objs = [l for l in pathlib.Path(a.objs).read_text().split() if l]
    own = set(pathlib.Path(a.own).read_text().split()) if a.own else set()

    where, weak_where = collections.defaultdict(list), collections.defaultdict(list)
    undefined, calls, kinds, needs = set(), set(), {}, {}
    for o, listing in zip(objs, nm_all(a.nm, objs)):
        w = set()
        d, u = nm(a.nm, o, kinds, w, listing)
        for s in d:
            (weak_where if s in w else where)[s].append(o)
        if o not in own:
            undefined |= u
            needs[o] = u
        else:
            # a game function this folder's C calls (sim_rules_hud.c's HUD drawers) is the game's, stubbed as the tree's
            # are when the tree does not define it (the sim set's tree leaves the drawing's units out)
            g = {x for x in u if GAME_FN.match(x)}
            if g:
                undefined |= g
                needs[o] = g
    defined = set(where) | set(weak_where)
    # how each missing name is reached (a call or a data read): only the objects that name one are read for it
    unmet = undefined - defined
    import concurrent.futures
    with concurrent.futures.ThreadPoolExecutor(16) as ex:
        for c in ex.map(lambda o: called(a.objdump, o), [o for o, u in needs.items() if u & unmet]):
            calls |= c
    # a weak definition beside a strong one is not defined twice: the strong one stands (the link's rule)
    dupes = {s: os_ for s, os_ in where.items() if len(os_) > 1 and not s.startswith(COMDAT_PREFIXES)}

    funcs = {}
    for line in (tree / "tables" / "functions.tsv").read_text().splitlines()[1:]:
        f = line.split("\t")
        funcs[f[0]] = f  # function module address size closure tu seed status unit
    crossings = {}
    cpath = tree / "tables" / "crossings.tsv"
    for line in cpath.read_text().splitlines()[1:]:
        f = line.split("\t")
        crossings.setdefault(f[1], f[0])

    # a coverage build (build.sh SIM_COVERAGE=1): the instrumentation's counters and sections are the profile
    # runtime's (clang's libclang_rt.profile), linked by the driver, never stubs
    # ... and a sanitizer build's (tools/fastbuild.py FASTBUILD_SANITIZE): its runtime's, never stubs
    prof = {s for s in undefined if s.startswith(("__llvm_profile_", "__llvm_prf_", "__asan_", "__tsan_", "__ubsan_",
                                                    "__sanitizer_"))}
    missing = sorted(undefined - defined - HOST_LIBC - WEAK_OK - WIN_RUNTIME - prof)
    fn_stubs, data_stubs, rows = [], [], []
    for s in missing:
        # never called: a data stub (a read faults with the name; so does a call through its address)
        is_data = s not in calls
        if s in funcs:
            why = f"in the sim set ({funcs[s][4]}), status {funcs[s][7]}, no object defines it (its unit did not compile, or stage 1 has not written it)"
        elif s in crossings:
            why = f"outside the sim set: called from the {crossings[s]} closure (tables/crossings.tsv: sound, drawing, SDK)"
        elif is_data:
            why = "a global the tree reads as a host symbol: the memory rule places it in the arena (README, item 6)"
        else:
            why = "outside the sim set and not a listed crossing"
        (data_stubs if is_data else fn_stubs).append(s)
        rows.append((s, "data" if is_data else "function", why))

    c = ["/* Generated by port/native/sim/mklink.py. LOUD stubs: each stops the sim with its name. Never edited. */",
         '#include "sim_arena.h"', ""]
    for s, kind, why in rows:
        if kind == "function":
            msg = (s + ": " + why).replace("\\", "\\\\").replace('"', '\\"')
            c.append(f'void {s}(void) {{ sim_missing("{msg}"); }}')
    c += ["", "const char *const sim_data_stub_names[] = {"]
    c += [f'    "{s}",' for s in data_stubs] + ["    0};", f"const unsigned sim_data_stub_count = {len(data_stubs)}u;",
                                                 f"const unsigned long sim_data_stub_base = 0x{STUB_BASE:X}ul;", ""]
    # the stubs' function-table rows (sim_step.c merges them with the generator's sim_fn_rows)
    srows = []
    for s, kind, why in rows:
        m1, m0 = re.fullmatch(r"fn_1_([0-9A-F]+)", s), re.fullmatch(r"fn_(8[0-9A-F]{7})", s)
        if m1 or m0:
            srows.append((s, kind, 1 if m1 else 0, int((m1 or m0).group(1), 16)))
    c += ["", '#include "sim_fntab.h"']
    c += [f"extern void {s}(void);" for s, kind, _, _ in srows if kind == "data"]
    c += ["const sim_fn_row sim_fn_stub_rows[] = {"]
    c += [f"    {{{mod}, 0x{off:08X}u, (sim_fn_any){s}}}," for s, _, mod, off in srows] + ["    {0, 0, 0}};"]
    c += [f"const unsigned sim_fn_stub_row_count = {len(srows)}u;", ""]
    (out / "sim_stubs.c").write_text("\n".join(c))
    ld = ["/* Generated by port/native/sim/mklink.py: data the tree reads that nothing defines, unmapped. */"]
    ld += [f"{s} = 0x{STUB_BASE + 0x100 * i:X};" for i, s in enumerate(data_stubs)]
    (out / "sim_stubs.ld").write_text("\n".join(ld) + "\n")
    (out / "link.tsv").write_text("symbol\tkind\twhy\n" + "".join(f"{s}\t{k}\t{w}\n" for s, k, w in rows))
    (out / "dupes.tsv").write_text("symbol\tkind\tobjects\n" + "".join(
        f"{s}\t{kinds[s]}\t{' '.join(o)}\n" for s, o in sorted(dupes.items())))

    # the function table is the generator's (TREE/src/portable/sim_fntab.c, compiled with the tree): one definition
    # of sim_fn_rows. Listed here: functions of functions.tsv that some object defines and the table has no row for
    # (a call through their retail address would stop the sim with the address)
    fntab = tree / "src" / "portable" / "sim_fntab.c"
    if not fntab.exists():
        print(f"mklink: {fntab} is missing: the generator writes the function table (stage 0)", file=sys.stderr)
        return 1
    in_table = set(re.findall(r"\(sim_fn_any\)(\w+)\}", fntab.read_text()))
    no_row = sorted(n for n in funcs if n in defined and n not in in_table)
    (out / "fntab-no-row.tsv").write_text("function\tmodule\taddress\tstatus\n" + "".join(
        f"{n}\t{funcs[n][1]}\t{funcs[n][2]}\t{funcs[n][7]}\n" for n in no_row))
    rows_t = in_table
    print(f"mklink: {len(objs)} objects, {len(defined)} defined, {len(fn_stubs)} function stubs, "
          f"{len(data_stubs)} data stubs ({len(srows)} stubs with a function-table row), {len(dupes)} defined twice, {len(rows_t)} rows in the generator's function table, {len(no_row)} defined functions with no row")
    return 0


if __name__ == "__main__":
    sys.exit(main())
