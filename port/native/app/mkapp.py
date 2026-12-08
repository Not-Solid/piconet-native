#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""mkapp.py: the native program's link (port/native/app/build.sh), from stage 2's library build (sim/build.sh).

The library's link lists (link.tsv: every function and datum the tree names that nothing defines) are settled here
for the whole program instead of for the comparison tool:

- a function the native program's SDK layer defines (app_*.o) is that;
- a function of a drawing TU (simset.APP_STOP_TUS) or of GX is the null renderer's: it returns 0, and says so the
  first time with APP_LOG=1 (stage 3b's Aurora replaces these);
- anything else stays a LOUD stub that stops the program with its name, as mklink.py's do;
- a function whose address the tree takes but does not define (a task or callback the game registers: the tree's
  sim_fntab.c lists them) gets a native body by the same rule and a row in the function table, so the game can store
  its retail address and the task manager can call it;
- data nothing defines stays an unmapped address whose fault names it (mklink.py's form).

Writes OUT/app_stubs.c, OUT/app_fntab.c, OUT/app_data.ld, OUT/objs.txt (the library's objects without sim_sdk.o's
sound stubs' duplicates and the tree's own function table, which app_fntab.c replaces) and OUT/link-app.tsv.
"""
import argparse
import json
import pathlib
import re
import subprocess
import sys

DRAW_PREFIXES = ("GX", "__GX")


def symbols(path):
    """symbols.txt: name -> (section, address, kind)"""
    out = {}
    for line in pathlib.Path(path).read_text().splitlines():
        m = re.match(r"(\S+) = (\.\w+):0x([0-9A-Fa-f]+); // type:(\w+)", line)
        if m:
            out[m.group(1)] = (m.group(2), int(m.group(3), 16), m.group(4))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build", required=True, help="stage 2's build folder for x86-64-v3 (sim/build.sh OUT/x86-64-v3)")
    ap.add_argument("--tree", required=True)
    ap.add_argument("--decomp", required=True)
    ap.add_argument("--portable", required=True, help="the generator's folder (simset.py: APP_STOP_TUS)")
    ap.add_argument("--app-objs", required=True, help="file listing the native program's own objects")
    ap.add_argument("--nm", required=True)
    ap.add_argument("--split", required=True, help="dtk's split (asm per function): simset.writes_gx_pipe's rule")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    B, T, O = pathlib.Path(a.build), pathlib.Path(a.tree), pathlib.Path(a.out)
    sys.path.insert(0, a.portable)
    import simset  # noqa: E402

    dol = symbols(pathlib.Path(a.decomp) / "config/GFZE01/symbols.txt")
    rel = symbols(pathlib.Path(a.decomp) / "config/GFZE01/main_rel/symbols.txt")
    tus = {}
    for t in json.loads((pathlib.Path(a.decomp) / "config/GFZE01/main_rel/tus.json").read_text())["tus"]:
        for f in t["functions"]:
            tus[f] = t["file"]

    app_objs = pathlib.Path(a.app_objs).read_text().split()
    defined = set()
    for o in app_objs:
        for line in subprocess.run([a.nm, "--defined-only", o], capture_output=True, text=True, check=True).stdout.splitlines():
            p = line.split()
            if len(p) == 3 and p[1] in "TtDdBbRrWV":
                defined.add(p[2])

    link = [l.split("\t") for l in (B / "link.tsv").read_text().splitlines()[1:] if l]
    fntab = (T / "src/portable/sim_fntab.c").read_text()
    m = re.search(r"not defined by the tree \(no row\): ([^*]*)\*/", fntab)
    taken = [n.strip() for n in m.group(1).split(",")] if m else []

    def place(name):
        if name in rel and rel[name][0] == ".text":
            return 1, rel[name][1]
        if name in dol and dol[name][0] in (".text", ".init"):
            return 0, dol[name][1]
        return None

    pipe_re = re.compile(r"^\s*(?:/\*[^*]*\*/\s*)?lis r\d+, 0xcc01\s*$", re.M)
    asm_dirs = [pathlib.Path(a.split) / "build/GFZE01/asm/dol", pathlib.Path(a.split) / "build/GFZE01/main_rel/asm"]

    def writes_pipe(name):
        """simset.writes_gx_pipe over the function's own assembly file (DOL: asm/dol/<name>.s)"""
        for d in asm_dirs:
            f = d / (name + ".s")
            if f.exists():
                return bool(pipe_re.search(f.read_text()))
        return False

    def in_sdk_range(name):
        return name in dol and any(lo <= dol[name][1] < hi for lo, hi, _ in simset.APP_SDK_RANGES)

    def is_draw(name):
        """null: drawing (stage 3b's), or an unnamed function of an SDK library the SDK layer stands in for"""
        return name.startswith(DRAW_PREFIXES) or tus.get(name) in simset.APP_STOP_TUS or writes_pipe(name) or \
            in_sdk_range(name)

    stubs, rows, data, report = {}, [], [], []
    for name, kind, why in link:
        if name in defined:
            report.append((name, kind, "the native program's SDK layer (port/native/app)"))
            continue
        if kind == "function" or (kind == "data" and place(name)):
            stubs[name] = "null" if is_draw(name) else "loud"
            report.append((name, kind, f"{stubs[name]} stub: {why}"))
        else:
            data.append(name)
            report.append((name, kind, "unmapped data: " + why))
    for name in taken:
        if name in defined or not place(name):
            continue
        stubs.setdefault(name, "null" if is_draw(name) else "loud")
    rows = [n for n in sorted(stubs) if place(n)]

    c = ["/* Generated by port/native/app/mkapp.py. Never edited. NULL: the null renderer's (returns 0). LOUD: stops. */",
         '#include <stdint.h>', '#include "sim_arena.h"', "void app_once(const char *what);", ""]
    for name in sorted(stubs):
        if stubs[name] == "null":
            c.append(f'uint64_t {name}(void) {{ app_once("{name} (null renderer)"); return 0; }}')
        else:
            c.append(f'void {name}(void) {{ sim_missing("{name}: not in the native program yet (port/native/app/mkapp.py)"); }}')
    c += ["", "/* data nothing defines: unmapped addresses (app_data.ld), named for the fault reporter */",
          "const char *const sim_data_stub_names[] = {"] + [f'    "{n}",' for n in data] + [
          "    0,", "};", f"const unsigned sim_data_stub_count = {len(data)}u;", "const unsigned long sim_data_stub_base = 0x10000ul;", ""]
    (O / "app_stubs.c").write_text("\n".join(c))
    (O / "app_data.ld").write_text("".join(f"{n} = 0x{0x10000 + 0x100 * i:X};\n" for i, n in enumerate(data)))
    # the same as absolute symbols in an object (the Windows link, build-win.sh: lld-link takes no linker script)
    (O / "app_data.s").write_text("".join(f".globl {n}\n{n} = 0x{0x10000 + 0x100 * i:X}\n" for i, n in enumerate(data)))

    # the function table: the tree's rows, then a row for each body above that has a retail address
    head, sep, tail = fntab.partition("const sim_fn_row sim_fn_rows[] = {")
    body, _, _ = tail.partition("};")
    n_tree = int(re.search(r"sim_fn_row_count = (\d+)u", fntab).group(1))
    extra = []
    for name in rows:
        mod, off = place(name)
        extra.append(f"    {{{mod}, 0x{off:08X}u, (sim_fn_any){name}}},")
    decls = [f"extern void {n}(void);" for n in rows]
    out = head + "\n".join(decls) + "\n" + sep + body + "\n".join(extra) + "\n};\n" + \
        f"const unsigned sim_fn_row_count = {n_tree + len(extra)}u;\n"
    (O / "app_fntab.c").write_text(out)

    objs = [l for l in (B / "objs.txt").read_text().split() if not l.endswith("/tree/portable/sim_fntab.o")]
    (O / "objs.txt").write_text("\n".join(objs) + "\n")
    (O / "link-app.tsv").write_text("symbol\tkind\twhat\n" + "".join(f"{n}\t{k}\t{w}\n" for n, k, w in report))
    n_null = sum(1 for v in stubs.values() if v == "null")
    print(f"mkapp: {len(stubs)} stubs ({n_null} null renderer, {len(stubs) - n_null} loud), {len(rows)} new function "
          f"table rows, {len(data)} unmapped data, {len(defined)} symbols from the SDK layer")


if __name__ == "__main__":
    main()
