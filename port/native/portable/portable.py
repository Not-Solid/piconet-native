#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The portable pass (native runner, stage 0): the decomp's simulation functions as C that clang compiles.

    portable.py generate --decomp DIR [--split DIR] --out DIR [--clang PATH] [--stubs]
    portable.py set      --decomp DIR [--split DIR]            print the simulation set and stop

The decomp stays the source: nothing is written into DIR, and the output is never edited by hand. The
same inputs give the same bytes. README.md beside this file says what each pass does and why.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import sys
from pathlib import Path
from typing import Dict, List, Optional, Set, Tuple

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import asmgraph      # noqa: E402
import astpass       # noqa: E402
import clex          # noqa: E402
import decomp as decomp_mod   # noqa: E402
import kernels       # noqa: E402
import macros        # noqa: E402
import memrule       # noqa: E402
import names         # noqa: E402
import signatures    # noqa: E402
import simset        # noqa: E402
import sites         # noqa: E402
import textpass      # noqa: E402
import units as units_mod     # noqa: E402

GENERATOR_FILES = ["fma-overrides.tsv", "site-overrides.tsv", "sites.py", "asmgraph.py", "arity.py", "arity-known.tsv", "calltypes.py", "calls-known.tsv", "recovery-known.tsv", "unlocated-known.tsv", "astpass.py", "clex.py", "compat.py", "decomp.py",
                   "kernels.py", "macros.py", "memrule.py", "names.py", "portable.py", "signatures.py", "simset.py", "textpass.py",
                   "units.py"]
INCLUDE_RE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*([<"])([^">]+)[">]', re.M)
MODULES = [simset.DOL, simset.REL, simset.OPT, simset.WIN, simset.IV] + simset.ORIGINAL
# the race's closures (simset.ORDER without the program's own `app`): a read of a local before it is set there
# stops the generator unless portable/uninit-known.tsv judges it
UNINIT_RACE_CLOSURES = ("step", "frame", "setup", "ghost", "uncertain")


def generator_hash() -> str:
    h = hashlib.sha256()
    for f in GENERATOR_FILES:
        p = sites.TABLE if f == "site-overrides.tsv" else HERE / f
        if p.exists():
            h.update(f.encode() + b"\0" + p.read_bytes() + b"\0")
    return h.hexdigest()


class Tree:
    """What gets written: path -> text. Written at the end, sorted, so a failed run leaves the old tree."""

    def __init__(self) -> None:
        self.files: Dict[str, str] = {}

    def put(self, rel: str, text: str) -> None:
        if rel in self.files and self.files[rel] != text:
            raise ValueError(f"two different texts for {rel}")
        self.files[rel] = text

    def write(self, out: Path) -> int:
        """Into an empty folder or over an earlier tree: a file whose text is the same is left alone (its time too,
        so an incremental build compiles only what changed), others are written, and files of the earlier tree this
        one does not have are removed. Returns how many files were written or removed."""
        marker = out / "PIN.json"
        if out.exists() and any(out.iterdir()) and not marker.exists():
            raise SystemExit(f"{out} is not empty and is not a generated tree (no PIN.json): not touching it")
        old = {str(p.relative_to(out)) for sub in ("src", "include", "tables", "stubs") if (out / sub).exists()
               for p in (out / sub).rglob("*") if p.is_file() or p.is_symlink()}
        changed = 0
        for rel in sorted(old - set(self.files)):
            (out / rel).unlink()
            changed += 1
        for sub in ("src", "include", "tables", "stubs"):
            if (out / sub).exists():
                for d in sorted((p for p in (out / sub).rglob("*") if p.is_dir()), key=lambda p: -len(p.parts)):
                    if not any(d.iterdir()):
                        d.rmdir()
        for rel in sorted(self.files):
            p = out / rel
            data = self.files[rel].encode("utf-8")
            try:
                if p.is_file() and not p.is_symlink() and p.stat().st_size == len(data) and p.read_bytes() == data:
                    continue
            except OSError:
                pass
            p.parent.mkdir(parents=True, exist_ok=True)
            part = p.with_name(p.name + ".part")
            part.write_bytes(data)
            os.replace(part, p)
            changed += 1
        return changed


def tsv(header: List[str], rows: List[List[object]]) -> str:
    return "\t".join(header) + "\n" + "".join("\t".join(str(c) for c in r) + "\n" for r in rows)


class _Times:
    """PORTABLE_TIMES=1: each phase's wall time on stderr (where a generate run spends its time)."""

    def __init__(self) -> None:
        import time
        self.clock = time.monotonic
        self.on = os.environ.get("PORTABLE_TIMES") == "1"
        self.t0 = self.last = self.clock()

    def __call__(self, what: str) -> None:
        if self.on:
            now = self.clock()
            print(f"portable time: {what}: {now - self.last:.2f} s (total {now - self.t0:.2f} s)", file=sys.stderr)
            self.last = now


# The per-unit passes are functions of their unit's text (and of state every unit shares, set before the workers
# start): they run in forked workers that inherit that state, and the results come back in the units' order, so the
# output is the same bytes as one process's (--jobs 1 runs them in this process).
_SHARED: Dict[str, object] = {}


def pmap(fn, items: list, jobs: int) -> list:
    if jobs <= 1 or len(items) < 64:
        return [fn(x) for x in items]
    import multiprocessing
    with multiprocessing.get_context("fork").Pool(jobs) as pool:
        return pool.map(fn, items, chunksize=max(1, len(items) // (jobs * 8)))


def _w_macros(rel: str):
    return macros.expand(_SHARED["raw"][rel])


def _w_textpass(rel: str):
    return textpass.run(_SHARED["raw"][rel], _SHARED["mtx"])


def _w_finish(rel: str):
    r = _SHARED["results"]["src/" + rel]
    text = textpass.finish(r)
    lost = set(_SHARED["unit_fns"][rel]) - textpass.defined_functions(text)
    return text, lost


def _w_names(rel: str):
    """The names one file of the tree needs from ppc/ (generate's table names.tsv), and its matrix calls' argument
    counts."""
    used: Dict[str, int] = {}
    argc: Dict[str, Dict[int, int]] = {}
    toks = clex.lex(_SHARED["out_text"][rel])
    for i, t in enumerate(toks):
        if t.kind == "pp":
            for w in re.findall(r"\bppc_\w+", t.text):
                if not w.endswith("_h") and "ppc_ops" not in w and "ppc_mtx" != w:
                    used[w] = used.get(w, 0) + 1
            continue
        if t.kind != "id" or not t.text.startswith("ppc_"):
            continue
        used[t.text] = used.get(t.text, 0) + 1
        if t.text.startswith(names.MTX_PREFIX) and i + 1 < len(toks) and toks[i + 1].text == "(":
            close = textpass._skip_parens(toks, i + 1)
            n_args = 0 if close == i + 2 else 1 + sum(
                1 for k in range(i + 2, close) if toks[k].text == "," and toks[k].paren == toks[i + 1].paren + 1
                and toks[k].depth == toks[i + 1].depth)
            argc.setdefault(t.text, {})[n_args] = argc.setdefault(t.text, {}).get(n_args, 0) + 1
    return used, argc


def bind_mtx(mtx: simset.LibraryNames) -> None:
    """The matrix library's names bound to stage 1's entries by address (simset.LibraryNames.bind): a call of a
    symbol the decomp named anew is written with the name ppc_mtx.h declares at that address."""
    mtx.bind(set(textpass.MTX_ARITY))
    if mtx.alias:
        print("portable: matrix library: %d decomp names written as stage 1's entry at the same address: %s"
              % (len(mtx.alias), ", ".join(f"{a} -> {b}" for a, b in sorted(mtx.alias.items()))))


def load_set_cached(d: decomp_mod.Decomp, order: List[str], cache: Optional[str]):
    """load_set through the cache folder: the asm graph and the set are a function of the decomp's commit (generate
    refuses a dirty checkout or a split of another commit), the split's commit and the code that reads them."""
    if not cache:
        return load_set(d, order)
    import pickle
    h = hashlib.sha256()
    for f in ("asmgraph.py", "simset.py", "decomp.py", "portable.py", "names.py"):
        h.update((HERE / f).read_bytes())
    h.update(json.dumps([str(d.root), str(d.split), d.commit(), d.split_commit(), order]).encode())
    p = Path(cache) / "set" / (h.hexdigest() + ".pickle")
    try:
        return pickle.loads(p.read_bytes())
    except (OSError, EOFError, pickle.UnpicklingError, AttributeError, ImportError):
        pass
    out = load_set(d, order)
    p.parent.mkdir(parents=True, exist_ok=True)
    part = p.with_name(p.name + ".%d.part" % os.getpid())
    part.write_bytes(pickle.dumps(out, protocol=pickle.HIGHEST_PROTOCOL))
    os.replace(part, p)
    return out


def load_set(d: decomp_mod.Decomp, order: Optional[List[str]] = None):
    g = asmgraph.load(d.split, decomp_mod.VERSION, MODULES)
    by_addr = {(f.module, f.addr): n for n, f in g.fns.items()}
    rel_syms = d.symbols(simset.REL)
    table_names = {(simset.REL, s.section, s.addr): n for n, s in rel_syms.items() if s.kind == "object"}
    s = simset.walk(g, d.tus(simset.REL), by_addr, table_names, order)
    dol_syms = d.symbols(simset.DOL)
    mtx = simset.library_names(dol_syms)
    return g, s, mtx


ABSOLUTE_ANY_RE = re.compile(r"\b(\w+)\s*(?:\[[^\]\n]*\]\s*)*:\s*(?:0x[0-9A-Fa-f]+|FZGX_ADDR_\w+)\s*;")
ABSOLUTE_RE = re.compile(r"\b(\w+)\s*:\s*(0x[0-9A-Fa-f]+|FZGX_ADDR_\w+)\s*;")


def globals_map(d: decomp_mod.Decomp, texts: List[str], sdk: str, seen: Optional[dict] = None) -> memrule.Globals:
    """Where the decomp's globals are (the memory rule, item 6): main.dol's by address (symbols.txt, and MWCC's
    absolute declarations `T x : ADDR;`), main.rel's by section and offset. A REL section's number is its index
    in the module's section table: dtk's splits.txt lists them in order after the null section 0."""
    sdk_addr = {m.group(1): int(m.group(2), 16) for m in re.finditer(r"#define FZGX_ADDR_(\w+) (0x[0-9A-Fa-f]+)", sdk)}
    absolute: Dict[str, int] = {}
    absolute_any: Set[str] = set()     # every `T x : ADDR;`, its address known or not: never in a unit's .bss
    for text in texts:
        # `seen` (generate --memo): (the run before's, this run's) declarations of each text by the text's hash
        k = hashlib.sha1(text.encode()).hexdigest() if seen is not None else None
        found = seen[0].get(k) if seen is not None else None
        if found is None:
            found = [(m.group(1), m.group(2)) for m in ABSOLUTE_RE.finditer(text)]
        if seen is not None:
            seen[1][k] = found
        for name, v in found:
            a = int(v, 16) if v.startswith("0x") else sdk_addr.get(v[len("FZGX_ADDR_"):])
            if a is not None and a >= 0x80000000:
                absolute[name] = a
    splits = (d.cfg / simset.REL / "splits.txt").read_text()
    head = splits.split("\n\n", 1)[0]
    secs = re.findall(r"^\s+(\.\w+)\s+type:", head, re.M)
    rel_sections = {name: i + 1 for i, name in enumerate(secs)}
    rel = {n: (rel_sections[sy.section], sy.addr) for n, sy in d.symbols(simset.REL).items() if sy.section in rel_sections}
    dol = {n: sy.addr for n, sy in d.symbols(simset.DOL).items()}
    # the harness's names that carry no label (global-places.tsv: each read off the assembly)
    # the other modules taken in (simset.MODULE_NUMBER: fze.option.rel): their sections and symbols the same way,
    # placed where the game's loader put the module (SIM_RELM)
    mods: Dict[int, Tuple[Dict[str, int], Dict[str, Tuple[int, int]]]] = {}
    for mod, number in simset.MODULE_NUMBER.items():
        if mod in (simset.DOL, simset.REL) or not (d.cfg / mod / "splits.txt").exists():
            continue
        mhead = (d.cfg / mod / "splits.txt").read_text().split("\n\n", 1)[0]
        msecs = {name: i + 1 for i, name in enumerate(re.findall(r"^\s+(\.\w+)\s+type:", mhead, re.M))}
        mods[number] = (msecs, {asmgraph.entry_name(mod, n): (msecs[sy.section], sy.addr)
                                for n, sy in d.symbols(mod).items() if sy.section in msecs})
    for line in (Path(__file__).resolve().parent / "global-places.tsv").read_text().splitlines():
        if not line.strip() or line.startswith("#") or line.startswith("global\t"):
            continue
        name, section, off = line.split("\t")[:3]
        if section == "main.dol":
            dol[name] = int(off, 16)
        elif ":" in section:   # "option:.bss": a section of another module
            mod, sec = section.split(":", 1)
            if mod not in simset.MODULE_NUMBER or simset.MODULE_NUMBER[mod] not in mods:
                continue   # (a module not taken in: --modules)
            number = simset.MODULE_NUMBER[mod]
            mods[number][1][name] = (mods[number][0][sec], int(off, 16))
        else:
            rel[name] = (rel_sections[section], int(off, 16))
    g = memrule.Globals(dol, rel, absolute, rel_sections, mods)
    g.bss_units = bss_units(d)
    for text in texts:   # arrays too (`vu16 __VIRegs[59] : FZGX_ADDR___VIRegs;`), an address known or not
        absolute_any.update(m.group(1) for m in ABSOLUTE_ANY_RE.finditer(text))
    g.absolute_any = absolute_any
    return g


def bss_units(d: decomp_mod.Decomp) -> Dict[str, tuple]:
    """Each split unit's .bss / .sbss ranges (its module's splits.txt) and the split's labels in them: the memory
    rule places a unit's zero-initialised definitions there in the order the unit defines them (memrule.MemPass
    bss_chain), labelled or not. unit path (as src/ holds it: rel/movie/movie.c) -> (module number, {section: (section number, start, end)},
    {section: [label offsets from the section's start]})."""
    import bisect
    out: Dict[str, tuple] = {}
    for mod, number in simset.MODULE_NUMBER.items():
        p = d.cfg / "splits.txt" if mod == simset.DOL else d.cfg / mod / "splits.txt"
        if not p.exists():
            continue
        head, _, body = p.read_text().partition("\n\n")
        secnum = {name: i + 1 for i, name in enumerate(re.findall(r"^\s+(\.\w+)\s+type:", head, re.M))}
        by_sec: Optional[Dict[str, List[int]]] = None
        for block in body.split("\n\n"):
            lines = block.strip().splitlines()
            if not lines or not lines[0].endswith(":"):
                continue
            secs = {}
            for ln in lines[1:]:
                m = re.match(r"\s*(\.s?bss)\s+start:0x([0-9A-Fa-f]+)\s+end:0x([0-9A-Fa-f]+)", ln)
                if m:
                    secs[m.group(1)] = (int(m.group(2), 16), int(m.group(3), 16))
            if not secs:
                continue
            if by_sec is None:
                by_sec = {}
                for sy in d.symbols(mod).values():
                    by_sec.setdefault(sy.section, []).append(sy.addr)
                for v in by_sec.values():
                    v.sort()
            labels = {}
            for s, (a, b) in secs.items():
                v = by_sec.get(s, [])
                labels[s] = sorted({x - a for x in v[bisect.bisect_left(v, a):bisect.bisect_left(v, b)]})
            out[lines[0][:-1]] = (number, {s: (secnum.get(s), a, b) for s, (a, b) in secs.items()}, labels)
    return out


def fntab(fn_rows: List[List[object]], s) -> str:
    """src/portable/sim_fntab.c: retail code address -> native function (stage 2's sim_fntab.h), for every function
    the tree defines in C. A function the set takes the address of but does not define (tables/address-taken.tsv)
    has no row: a call through its address stops the sim with the address (sim_fn_host)."""
    rows = [(simset.MODULE_NUMBER[m], int(a, 16), n) for n, m, a, _, _, _, _, st, _ in fn_rows
            if st in ("c", "portable")]
    rows.sort()
    out = ["/* Generated by the portable pass (port/native/portable) from tables/functions.tsv. Never edited by hand.",
           " * The function table of the memory rule (port/native/sim/README.md, item 9): module 0 is main.dol (offset",
           " * = address), 1 main.rel, 4 fze.option.rel, 8 fze.title.rel (offset from the module's .text). */", '#include "sim_fntab.h"', ""]
    out += ["extern void %s(void);" % n for _, _, n in rows]
    out += ["", "const sim_fn_row sim_fn_rows[] = {"]
    out += ["    {%d, 0x%08Xu, (sim_fn_any)%s}," % (m, a, n) for m, a, n in rows]
    out += ["};", "const unsigned sim_fn_row_count = %du;" % len(rows), ""]
    not_c = sorted(n for n in s.taken if n not in {r[2] for r in rows})
    out += ["/* Taken by the set's functions, not defined by the tree (no row): " + ", ".join(not_c) + " */", ""]
    return "\n".join(out)


def sdk_addresses(d: decomp_mod.Decomp) -> str:
    """include/sdk_addresses.h as the decomp's configure.py writes it into its build folder (from ldscript.tpl)."""
    tpl = d.cfg / "ldscript.tpl"
    addrs = re.findall(r"^\s*(\w+)\s*=\s*(0x[0-9A-Fa-f]+)\s*;", tpl.read_text(), re.M) if tpl.exists() else []
    return "/* Generated from ldscript.tpl by configure.py. */\n" + "".join(
        f"#define FZGX_ADDR_{n} {a}\n" for n, a in addrs)


def _section_ends(syms) -> Dict[str, Tuple[int, int]]:
    out: Dict[str, Tuple[int, int]] = {}
    for sym in syms.values():
        lo, hi = out.get(sym.section, (sym.addr, sym.addr))
        out[sym.section] = (min(lo, sym.addr), max(hi, sym.addr + sym.size))
    return out


def string_ranges(d: decomp_mod.Decomp, s, unit_fns: Dict[str, List[str]]) -> Dict[str, str]:
    """Where each unit's string literals are in retail (the memory rule's class mem-string): the guest ranges a
    literal's bytes are looked for in, first one first, as the C of portable.h's SIM_STR_AT. MWCC writes a TU's
    literals into its own module's data: main.rel's into the TU's part of .data (tus.json; a function outside every
    TU there takes the gap its text is in), then the whole .data; main.dol's into .rodata/.data or .sdata/.sdata2
    (a DOL unit is one function, its TU unknown). A module the decomp has no tus.json for (profile.rel) keeps its
    literals in its own .data all the same: its units look in the whole of it (2026-11-19: profile.rel's "DrawOrdSys"
    was looked for in main.dol's ranges, not found, and the host literal stored: Pilot Profiles stopped at its start)."""
    dol = _section_ends(d.symbols(simset.DOL))
    dol_ranges = []
    for a, b in ((".rodata", ".data"), (".sdata", ".sdata"), (".sdata2", ".sdata2")):
        if a in dol and b in dol:
            dol_ranges += [f"0x{dol[a][0]:08X}u", f"0x{dol[b][1]:08X}u"]

    mod_tus, mod_data = {}, {}
    for mod in simset.MODULE_NUMBER:
        if mod != simset.DOL and (d.cfg / mod / "symbols.txt").exists():   # (d.tus: {} with no tus.json)
            mod_tus[mod] = sorted(d.tus(mod).get("tus", []), key=lambda t: t["text"][0])
            mod_data[mod] = _section_ends(d.symbols(mod)).get(".data", (0, 0))

    def rel_range(addr: int, mod: str = simset.REL) -> Tuple[int, int]:
        rel_tus, rel_data = mod_tus[mod], mod_data[mod]
        prev_text, prev_data = 0, 0
        for t in rel_tus:
            if t.get("data_sec") != 5 or not t.get("data"):
                continue
            if t["text"][0] <= addr < t["text"][1]:
                return t["data"][0], t["data"][1]
            if addr < t["text"][0]:
                return prev_data, t["data"][0]
            prev_text, prev_data = t["text"][1], t["data"][1]
        return prev_data, rel_data[1]

    out: Dict[str, str] = {}
    for rel, fns in unit_fns.items():
        m = s.members.get(fns[0]) if fns else None
        if m is None:
            continue
        if m.module in mod_tus:
            # (main.rel's through sim_rel_section; another module's through its own row of sim_module_section)
            lo, hi = rel_range(m.addr, m.module)
            data = mod_data[m.module]
            sec = "sim_rel_section[5]" if m.module == simset.REL else \
                f"sim_module_section[{simset.MODULE_NUMBER[m.module]}][5]"
            out[rel] = (f"{sec} + 0x{lo:X}u, {sec} + 0x{hi:X}u, "
                        f"{sec} + 0x{data[0]:X}u, {sec} + 0x{data[1]:X}u")
        elif dol_ranges:
            out[rel] = ", ".join(dol_ranges)
    return out


def closures(args) -> List[str]:
    """The closures to walk: the sim set, and with --presentation the drawing's (stage 3b, port/native/gfx)."""
    return simset.ORDER + ([simset.PRES] + simset.MODULE_CLOSURES if getattr(args, "presentation", False) else [])


def enable_modules(args) -> None:
    """--modules a,b: more of the game's modules taken in as fze.option.rel is (simset.enable_modules; the Grand
    Prix spike's winning and interview). Their units join MODULES."""
    names = [m for m in (getattr(args, "modules", None) or "").split(",") if m]
    simset.enable_modules(names)
    for m in names:
        if m not in MODULES:
            MODULES.append(m)


class _Carried:
    """A unit carried over from the run before (generate --memo): what the tables read of its textpass.Result."""

    def __init__(self, u: dict) -> None:
        self.counts, self.mtx_protos, self.mtx_sites, self.notes = u["counts"], u["mtx_protos"], u["mtx_sites"], u["notes"]


def _memo_load(path: Optional[str]) -> Optional[dict]:
    if not path:
        return None
    import pickle
    try:
        return pickle.loads(Path(path).read_bytes())
    except (OSError, EOFError, pickle.UnpicklingError, AttributeError, ImportError, ValueError):
        return None


def _shared_get(path: Path):
    """One file of the shared memo (PORTABLE_MEMO_SHARED, below): None when it is not there or not whole."""
    import pickle
    try:
        return pickle.loads(path.read_bytes())
    except (OSError, EOFError, pickle.UnpicklingError, AttributeError, ImportError, ValueError):
        return None


def _shared_put(path: Path, obj, always: bool = False) -> None:
    """Into the shared memo: written to a temporary name and renamed (a reader sees a whole file or none); a unit's
    file is never rewritten (its name is the hash of everything it was made from), only touched (the cache's
    eviction is oldest first). A failure to write is no failure of the run."""
    import pickle
    try:
        if path.exists() and not always:
            os.utime(path)
            return
        path.parent.mkdir(parents=True, exist_ok=True)
        part = path.with_name(path.name + ".%d.part" % os.getpid())
        part.write_bytes(pickle.dumps(obj, protocol=pickle.HIGHEST_PROTOCOL))
        os.replace(part, path)
    except OSError as e:
        print(f"portable: shared memo not written ({e})")


def _memo_save(path: str, memo: dict) -> None:
    import pickle
    p = Path(path)
    p.parent.mkdir(parents=True, exist_ok=True)
    part = p.with_name(p.name + ".%d.part" % os.getpid())
    part.write_bytes(pickle.dumps(memo, protocol=pickle.HIGHEST_PROTOCOL))
    os.replace(part, p)


def _stop(msg: str) -> None:
    """A check that stops the generator. PORTABLE_MEASURE=1 (a spike's measurement only, never a build to run:
    native/gp-spike) prints it and goes on, so every check's findings of a new module are counted in one run."""
    if os.environ.get("PORTABLE_MEASURE") == "1":
        print("portable: MEASURE, not stopping: " + msg)
        return
    raise SystemExit(msg)


def generate(args, carry: bool = True, redo: Optional[Set[str]] = None) -> int:
    """With --memo: `redo` names units not to carry over (they read definitions that changed); carry=False runs
    every unit through every pass."""
    if not textpass.MTX_ARITY:
        raise SystemExit("stage 1's ppc/ppc_mtx.h not found (a copy of the generator: set PORTABLE_PPC_MTX)")
    d = decomp_mod.Decomp(Path(args.decomp), Path(args.split) if args.split else None)
    commit = d.commit()
    if d.dirty():
        raise SystemExit(f"{d.root} has uncommitted changes under src/, include/ or config/: the pin would lie")
    sc = d.split_commit()
    if sc is not None and sc != commit:
        raise SystemExit(f"the split in {d.split} was made from {sc[:8]}, the decomp is at {commit[:8]}")
    T = _Times()
    order = closures(args)
    cache_dir = None if args.no_cache else (args.cache or os.environ.get("PORTABLE_CACHE"))
    g, s, mtx = load_set_cached(d, order, cache_dir)
    bind_mtx(mtx)
    T("the set (asm graph, walk)")
    # --memo FILE (below): the run before's results, and per text (by its hash and this pass's code) its macros,
    # its absolute declarations and the names it needs from ppc/
    memo_path = getattr(args, "memo", None) if not (args.no_ast or args.fma_variants or args.stubs) else None
    memo = _memo_load(memo_path) if memo_path and carry else None
    ch = hashlib.sha256()
    for f in GENERATOR_FILES:
        if f != "site-overrides.tsv" and (HERE / f).exists():
            ch.update(f.encode() + b"\0" + (HERE / f).read_bytes() + b"\0")
    code = ch.hexdigest()
    if memo is not None and memo.get("code") != code:
        memo = None
    seen = {k: memo.get(k, {}) if memo else {} for k in ("macros", "absolute", "names")} if memo_path else None
    # PORTABLE_MEMO_SHARED DIR (build-fast.sh: the shared build cache's gen/memo): the memo of every worktree's runs.
    # DIR/units/KEY: a unit's results by its key (below: the hash of all of its own inputs and of the inputs every
    # unit shares, this pass's code among them), so any run whose unit has that key carries it over, whichever branch
    # made it; DIR/seen/CODE: the last run's texts by hash (macros, absolute declarations, names) for this code
    shared = Path(os.environ["PORTABLE_MEMO_SHARED"]) if memo_path and os.environ.get("PORTABLE_MEMO_SHARED") else None
    if shared is not None and carry:
        sseen = _shared_get(shared / "seen" / code) or {}
        for k in seen:
            seen[k] = dict(sseen.get(k, {}), **seen[k])
    used_seen = {k: {} for k in ("macros", "absolute", "names")}

    def tkey(text: str) -> str:
        return hashlib.sha1(text.encode()).hexdigest()
    tree = Tree()
    # The units of the modules the set is walked in. Every REL has its own `_prolog` and `_epilog` (the names are
    # the REL entry points), so a unit is looked up in the generated modules only: taking every module's units by
    # name alone gave main.rel's `_prolog` the last module's (fze.winning.rel's).
    unit_of: Dict[str, dict] = {}
    for u in d.units():
        if u.get("data") or u.get("module") not in MODULES:
            continue
        for n in u["symbols"]:
            n = asmgraph.entry_name(u["module"], n)
            if n in unit_of:
                raise SystemExit(f"{n} is in two units of the generated modules: {unit_of[n]['source']}, {u['source']}")
            unit_of[n] = u

    # ---- 1. the units ---------------------------------------------------------------------------------
    tu_cache: Dict[str, units_mod.TuFile] = {}
    raw: Dict[str, str] = {}             # unit source path -> the decomp's text
    fn_rows: List[List[object]] = []
    unit_fns: Dict[str, List[str]] = {}
    for n in sorted(s.members, key=lambda n: (s.members[n].module, s.members[n].addr)):
        m = s.members[n]
        u = unit_of.get(n)
        status, src_rel = "c", ""
        if n in names.ASM_NATIVE:
            status, src_rel = "portable", "portable/asm_native.c"
        elif u is None:
            status = "no-unit"
        elif u.get("asm"):
            status, src_rel = "asm-only", u["source"]
        else:
            src_rel = u["source"]
            if src_rel not in raw:
                if u.get("tu"):
                    tf = tu_cache.get(u["tu"])
                    if tf is None:
                        tf = tu_cache[u["tu"]] = units_mod.parse(asmgraph.entry_text(u["module"],
                                                                                     d.src(u["tu"]).read_text()))
                    text = tf.units_text([asmgraph.entry_name(u["module"], b) for b in u["symbols"]]) \
                        if len(u["symbols"]) > 1 else tf.unit_text(n)
                else:
                    p = d.src(src_rel)
                    text = asmgraph.entry_text(u["module"], p.read_text()) if p.exists() else None
                if text is None:
                    status = "no-source"
                else:
                    raw[src_rel] = text
            if status == "c":
                unit_fns.setdefault(src_rel, []).append(n)
        fn_rows.append([n, m.module, f"0x{m.addr:X}", m.size, m.closure, m.tu or "", "seed" if m.seed else "",
                        status, src_rel if status in ("c", "portable") else ""])
    native = [n for n in sorted(names.ASM_NATIVE) if n in s.members]
    if native:
        tree.put("src/portable/asm_native.c", "/* Generated by the portable pass from names.ASM_NATIVE: functions the "
                 "decomp has only as\n * assembly, whose native meaning is mechanical. Never edited by hand. */\n\n"
                 + "\n".join(names.ASM_NATIVE[n] for n in native))
    tree.put("tables/functions.tsv", tsv(["function", "module", "address", "size", "closure", "tu", "seed",
                                           "status", "unit"], fn_rows))
    tree.put("src/portable/sim_fntab.c", fntab(fn_rows, s))
    tree.put("src/portable/memory_rule.c", names.MEMORY_RULE_C)
    T("the units' texts")

    # ---- 1b. the per-site overrides (sites.py): decisions the C does not carry, checked against the asm ----
    site_rows = sites.for_commit(sites.load(), commit)
    site_used: Dict[int, int] = {}
    site_count: Dict[str, int] = {}
    # For verify_fma.py (--fma-variants): MWCC compiles a unit's text with the overrides that are C it knows
    # (declarations, argument lists) and without the rows that spell fused sites ("fused:"), which are then the
    # marking under test. A unit with an override in stage 1's or 2's vocabulary (ppc_*, PPC_*, SIM_*) cannot be compiled so.
    mw_raw: Dict[str, Optional[str]] = {}
    plain_rows = [r for r in site_rows if not r.why.startswith("fused:")]
    unsited = dict(raw)   # each unit's text before the rows, for sites_unlocated
    for rel in sorted(raw):
        before = dict(site_used)
        text = raw[rel]
        raw[rel], n = sites.apply(text, "src/" + rel, site_rows, site_used)
        if n:
            site_count["src/" + rel] = n
            hit = [r for r in site_rows if site_used.get(r.line, 0) != before.get(r.line, 0)]
            mw_raw[rel] = None if any(re.search(r"\b(ppc|PPC|SIM)_", r.replace) for r in hit) \
                else sites.apply(text, "src/" + rel, plain_rows, {})[0]
        else:
            mw_raw[rel] = text
    T("site rows")
    # the unit's own macros that read or write memory, written out at their uses (macros.py; class `macro`)
    macro_count: Dict[str, int] = {}
    _SHARED["raw"] = raw
    rels = sorted(raw)
    mk = {rel: tkey(raw[rel]) for rel in rels} if seen is not None else {}
    mtodo = [rel for rel in rels if seen is None or mk[rel] not in seen["macros"]]
    done = dict(zip(mtodo, pmap(_w_macros, mtodo, args.jobs)))
    for rel in rels:
        text, n = done[rel] if rel in done else seen["macros"][mk[rel]]
        if seen is not None:
            used_seen["macros"][mk[rel]] = (text, n)
        raw[rel] = text
        if n:
            macro_count["src/" + rel] = n
    T("macros")

    # ---- 2. text passes over units and the headers they reach --------------------------------------------
    inc_root = d.root / "include"
    virtual = {"sdk_addresses.h": sdk_addresses(d)}
    headers: Dict[str, str] = {}
    missing_inc: Dict[str, int] = {}

    def reach(text: str) -> None:
        for m in INCLUDE_RE.finditer(text):
            rel = m.group(2)
            if rel in headers:
                continue
            if rel in virtual:
                headers[rel] = virtual[rel]
            elif (inc_root / rel).is_file():
                headers[rel], n = sites.apply((inc_root / rel).read_text(), "include/" + rel, site_rows, site_used)
                if n:
                    site_count["include/" + rel] = n
            else:
                missing_inc[rel] = missing_inc.get(rel, 0) + 1
                continue
            reach(headers[rel])

    for rel in sorted(raw):
        reach(raw[rel])
    stale = sites.unused(site_rows, site_used)
    if not getattr(args, "presentation", False):
        # the sim set alone (stage 2's comparison tree): a row of a decomp unit outside its closure (the drawing's, the
        # native program's) is the presentation tree's to apply, which checks it; only a row naming no unit is stale
        known = {"src/" + u["source"] for u in unit_of.values() if u.get("source")}
        other = [r for r in stale if not any(ch in r.file for ch in "*?[") and r.file in known]
        if other:
            print(f"site-overrides.tsv: {len(other)} rows of units outside the sim set (the presentation tree's)")
        stale = [r for r in stale if r not in other]
    if stale:
        raise SystemExit("site-overrides.tsv: rows that matched no file of the tree: "
                         + ", ".join(f"line {r.line} ({r.file})" for r in stale))

    results: Dict[str, textpass.Result] = {}
    kernel_rows: List[List[object]] = []
    out_text: Dict[str, str] = {}
    header_text: Dict[str, str] = {}
    for rel in sorted(headers):
        src = headers[rel]
        ed = clex.Edits(src)
        ks = kernels.rewrite(src, ed, clex.lex(src))
        src2 = ed.apply()
        r = textpass.run(src2, mtx, is_header=True)
        text = textpass.finish(r)
        for k, v in ed.counts.items():
            r.counts[k] = r.counts.get(k, 0) + v
        if any(k.translated for k in ks) and '"ppc/ppc_ops.h"' not in text:
            # a translated kernel calls the fused helpers: the header says so itself
            text = _after_guard(text, '#include "ppc/ppc_ops.h"')
            r.counts["include"] = r.counts.get("include", 0) + 1
        for k in ks:
            kernel_rows.append([k.name, rel, "c" if k.translated else "left", k.reason, " ".join(k.ins)])
        results["include/" + rel] = r
        header_text[rel] = text
    header_text["portable/portable.h"] = names.PORTABLE_H
    T("headers' text passes")
    # --memo FILE: an incremental run. A unit whose own inputs (its text after the site rows and macros, its rows'
    # counts, its functions, fused-site overrides and string ranges) and the inputs every unit shares (the code of
    # this pass, the headers, the memory rule's globals, stage 1's matrix header, the decomp and split commits, the
    # clang) are those of the run before is carried over: its final text and its rows of the tables are the memo's.
    # The definitions the AST pass reads across units are checked (astpass.MemoMiss: then every unit runs).
    overrides: Dict[str, list] = {}
    ov = Path(args.fma_overrides) if args.fma_overrides else HERE / "fma-overrides.tsv"
    if ov.exists():
        for ln in ov.read_text().splitlines():
            f = ln.split("\t")
            if ln.startswith("#") or len(f) < 4 or f[0] == "decomp commit":
                continue
            if f[0] == commit:      # a site is named by its text; the list is for the commit it was made on
                overrides.setdefault(f[1], []).append((f[2], int(f[3])))
    if not args.no_ast:
        memrule.GLOBALS = globals_map(d, list(raw.values()) + [(inc_root / h).read_text() for h in headers
                                                               if (inc_root / h).is_file()], virtual["sdk_addresses.h"],
                                      (seen["absolute"], used_seen["absolute"]) if seen is not None else None)
    str_ranges = string_ranges(d, s, unit_fns)
    keys: Dict[str, str] = {}
    if memo_path:
        import pickle
        sh = hashlib.sha256(code.encode())
        sh.update(ov.read_bytes() if ov.exists() else b"")
        sh.update(json.dumps(sorted(textpass.MTX_ARITY.items()), default=str).encode())
        sh.update(json.dumps([commit, sc, order, args.clang, astpass.clang_version(args.clang), sorted(mtx),
                              sorted(mtx.alias.items()), sorted(header_text.items())]).encode())
        sh.update(pickle.dumps(sorted(memrule.GLOBALS.__dict__.items())))
        salt = sh.hexdigest()
        for rel in rels:
            u = unit_of[unit_fns[rel][0]]
            keys[rel] = hashlib.sha256(json.dumps([salt, rel, raw[rel], unit_fns[rel], overrides.get(rel, []),
                                                   str_ranges.get(rel), u.get("extra_cflags") or [],
                                                   site_count.get("src/" + rel, 0), macro_count.get("src/" + rel, 0)]
                                                  ).encode()).hexdigest()
    carried: Dict[str, dict] = {}
    if memo is not None and memo.get("salt") == salt:
        carried = {rel: memo["units"][rel] for rel in rels
                   if memo["units"].get(rel, {}).get("key") == keys[rel] and rel not in (redo or ())}
    from_shared = 0
    if shared is not None and carry:
        for rel in rels:
            if rel in carried or rel in (redo or ()):
                continue
            u = _shared_get(shared / "units" / keys[rel][:2] / keys[rel])
            if u is not None and u.get("key") == keys[rel]:
                carried[rel] = u
                from_shared += 1
    todo = [rel for rel in rels if rel not in carried]
    if shared is not None:
        print(f"portable: {from_shared} of them from the shared memo ({shared})")
    if memo_path:
        print(f"portable: {len(carried)} units carried over, {len(todo)} through the passes ({memo_path})")
    unit_off: Dict[str, list] = {}
    _SHARED["mtx"] = mtx
    unit_res = dict(zip(todo, pmap(_w_textpass, todo, args.jobs)))
    for rel in todo:
        r = unit_res[rel]
        results["src/" + rel] = r
        unit_off[rel] = list(r.contract_off)
        u = unit_of[unit_fns[rel][0]]
        if "-fp_contract off" in " ".join(u.get("extra_cflags") or []):
            unit_off[rel] = [(0, len(raw[rel]) + 1)]
    for k, n in site_count.items():
        if k in results:
            results[k].counts["site"] = results[k].counts.get("site", 0) + n
    for k, n in macro_count.items():
        if k in results:
            results[k].counts["macro"] = results[k].counts.get("macro", 0) + n
    tree.put("tables/sites.tsv", tsv(["row", "file", "occurrence", "replacements", "why"],
                                     [[r.line, r.file, r.occurrence, site_used.get(r.line, 0), r.why] for r in site_rows]))
    tree.put("tables/kernels.tsv", tsv(["kernel", "header", "result", "why", "instructions"], kernel_rows))
    T("units' text passes")

    # ---- 3. the passes that need types (clang's syntax tree): fused multiply-adds, float -> int ----------
    ast_rows: List[List[object]] = []
    if not args.no_ast:
        ast = astpass.Runner(args.clang, header_text, {rel: results["src/" + rel] for rel in todo}, g, unit_fns,
                             unit_off, jobs=args.jobs, overrides=overrides, str_ranges=str_ranges, cache=cache_dir,
                             others=carried)
        T("globals")
        try:
            header_text, ast_rows, hcounts = ast.run()
        except astpass.MemoMiss as e:
            if redo is None:
                print(f"portable: {e}: again with them through the passes")
                return generate(args, redo=e.stale)
            print(f"portable: {e} again: every unit through the passes")
            return generate(args, carry=False)
        T("AST pass")
        # calls passing fewer arguments than the definition (arity.py): every one listed; a flagged one that
        # arity-known.tsv does not list stops the generator
        known = set()
        for ln in (HERE / "arity-known.tsv").read_text().splitlines()[1:]:
            f = ln.split("\t")
            if len(f) >= 2 and f[0]:
                known.add((f[0], f[1]))
        tree.put("tables/arity.tsv", tsv(["callee", "caller", "unit", "parameters", "arguments", "calls", "result",
                                          "passed", "why"], ast.arity_rows))
        new = [r for r in ast.arity_rows if r[6] == "flag" and (r[0], r[1]) not in known]
        res = {}
        for r in ast.arity_rows:
            res[r[6]] = res.get(r[6], 0) + 1
        print("portable: arity: %s (tables/arity.tsv)" % ", ".join("%d %s" % (v, k) for k, v in sorted(res.items())))
        if new:
            _stop("arity: calls pass fewer arguments than their callee takes and the assembly does not say "
                             "what retail passes (arity.py); look at each, then list it in portable/arity-known.tsv "
                             "with why:\n  " + "\n  ".join("\t".join(map(str, r)) for r in new))
        # calls whose float or result types disagree with the definition (calltypes.py): the cast where the rule
        # spells it; a call it cannot settle, and a read of a result the callee never sets, that
        # portable/calls-known.tsv does not give a verdict stop the generator (before 2026-12-05 nothing stopped them:
        # fn_1_85F90 sent Story's start speeds through `f()` and fn_1_23500 read 0, research/unprototyped-calls.md)
        ckn = set()
        for ln in (HERE / "calls-known.tsv").read_text().splitlines()[1:]:
            f = ln.split("\t")
            if len(f) >= 3 and f[0] == "call":
                ckn.add((f[1], f[2]))
        tree.put("tables/calltypes.tsv", tsv(["callee", "caller", "unit", "kinds", "verdict", "cast", "why"],
                                             ast.calltype_rows))
        tree.put("tables/results.tsv", tsv(["callee", "caller", "unit", "the callee", "verdict"], ast.result_rows))
        res = {}
        for r in ast.calltype_rows:
            res[r[4]] = res.get(r[4], 0) + 1
        rres = {}
        for r in ast.result_rows:
            rres[r[4]] = rres.get(r[4], 0) + 1
        print("portable: call types: %s (tables/calltypes.tsv); unset results read: %s (tables/results.tsv)"
              % (", ".join("%d %s" % (v, k) for k, v in sorted(res.items())) or "none",
                 ", ".join("%d %s" % (v, k) for k, v in sorted(rres.items())) or "none"))
        cnew = [r for r in ast.calltype_rows if r[4] in ("flag", "missing") and (r[0], r[1]) not in ckn]
        rnew = [r for r in ast.result_rows if r[4] == "flag"]
        if cnew or rnew:
            _stop("call types: calls whose types disagree with their callee's definition where the PC reads another "
                  "value than the Gekko, and no verdict (calltypes.py): read the asm of each, then repair it (a row "
                  "of site-overrides.tsv) or list it in portable/calls-known.tsv with why:\n  "
                  + "\n  ".join("call\t" + "\t".join(map(str, r)) for r in cnew)
                  + ("\n  " if cnew and rnew else "")
                  + "\n  ".join("result\t" + "\t".join(map(str, r)) for r in rnew))
        mem_rows, glob_rows, prob_rows = [], {}, []
        mclasses = sorted({c for m in ast.mem.values() for c in m["counts"]})
        pclasses = sorted({c for m in ast.mem.values() for c in m["problems"]})
        for rel in sorted(ast.mem):
            m = ast.mem[rel]
            mem_rows.append([rel] + [m["counts"].get(c, 0) for c in mclasses] + [m["problems"].get(c, 0) for c in pclasses])
            for name, place, _ in m["globals"]:
                glob_rows.setdefault(name, [place, 0, rel])[1] += 1
            prob_rows += [[rel] + x.split("\t") for x in m["sites"]]
        tree.put("tables/memory.tsv", tsv(["file"] + mclasses + ["problem: " + c for c in pclasses], mem_rows))
        tree.put("tables/memory-problems.tsv", tsv(["file", "problem", "line", "text"], prob_rows))
        site_unlocated = sites_unlocated(site_rows, site_used, prob_rows, unsited)
        if site_unlocated:
            _stop("memory pass: site rows made code it cannot locate (a load, store or cast left in host "
                             "order; write the site as a plain call, e.g. outside a statement expression):\n  "
                             + "\n  ".join("\t".join(map(str, r)) for r in site_unlocated))
        # a global with no place in the arena whose initialiser holds addresses is left extern, so it links to a
        # data stub: never a value of the game's. Classic's ATTACH EMBLEM read customize.rel's file-name table
        # through one (fn_3_11FF0's tbl1): on Windows the stubs' low addresses are not ours to keep unmapped, the
        # read took the process's own memory as the name and the memory rule stopped the program (0.7.53, fix-2).
        # Every one is placed in global-places.tsv (its retail place, read off the asm); a new one stops the generator
        stubbed = [p for p in prob_rows if len(p) >= 2 and "initialised with addresses: left undefined" in p[1]]
        if stubbed:
            _stop("memory pass: a global with no place in the arena is initialised with addresses (left extern, it "
                  "would link to a data stub, which is no value of the game's): place it in global-places.tsv (its "
                  "retail place, read off the asm):\n  " + "\n  ".join("\t".join(map(str, r[:3])) for r in stubbed))
        # expressions clang could not type (RecoveryExpr: mostly a call whose argument count a site row changed
        # while the unit's prototype kept the decomp's): memrule reads their operands as a call's arguments. Each
        # one is listed in recovery-known.tsv with why that is right; a new one stops the generator, since before
        # 2026-11-14 their operands were left in host order (fn_8006EFB4's angle read byte-swapped)
        rknown = set()
        for ln in (HERE / "recovery-known.tsv").read_text().splitlines()[1:]:
            f = ln.split("\t")
            if len(f) >= 2 and f[0]:
                rknown.add((f[0], f[1]))
        rec = [p for p in prob_rows if len(p) >= 4 and "RecoveryExpr" in p[1]]
        print("portable: %d expressions clang could not type (RecoveryExpr), operands read as a call's; "
              "tables/memory-problems.tsv" % len(rec))
        rnew = [p for p in rec if (p[0], p[3]) not in rknown]
        if rnew:
            _stop("memory pass: expressions clang could not type (RecoveryExpr), not in "
                             "portable/recovery-known.tsv: fix the prototype or the row, or check the generated "
                             "text of each (every load and store rewritten) and list it with why:\n  "
                             + "\n  ".join("\t".join(map(str, r)) for r in rnew))
        # accesses the memory rule could not locate (a load, store, compound assignment, cast or record copy left as
        # the decomp wrote it, so in host order): each one is listed in unlocated-known.tsv with why that is right; a
        # new one stops the generator. Before 2026-11-18 they were only counted here, and fn_1_438AC's
        # `((struct {...} *)p)->x *= scale.x` (astpass enclosed() did not see a record defined in a cast) left every
        # character bone's x scale 0 (the Grand Prix interview's crushed pilots)
        uknown = set()
        for ln in (HERE / "unlocated-known.tsv").read_text().splitlines()[1:]:
            f = ln.split("\t")
            if len(f) >= 3 and f[0]:
                uknown.add((f[0], f[1], f[2]))

        def loud(kind: str) -> bool:
            return kind.endswith("not located") or kind.startswith("bitfield")
        unloc = [p for p in prob_rows if len(p) >= 4 and loud(p[1])]
        unew = [p for p in unloc if (p[0], p[1], p[3]) not in uknown]
        for rel in sorted(ast.mem):                       # a file's sites are listed up to 40: more than that is new
            for c, v in ast.mem[rel]["problems"].items():
                if loud(c) and v > sum(1 for p in unloc if p[0] == rel and p[1] == c):
                    unew.append([rel, c, "", "%d sites, more than memory-problems.tsv lists" % v])
        print("portable: %d accesses the memory rule could not locate, %d not in portable/unlocated-known.tsv"
              % (len(unloc), len(unew)))
        if unew:
            _stop("memory pass: accesses it could not locate, so left in host order (tables/memory-problems.tsv), "
                  "not in portable/unlocated-known.tsv: fix the pass (astpass enclosed(), memrule ranges()) or the "
                  "decomp's text, or check the generated text of each and list it with why:\n  "
                  + "\n  ".join("\t".join(map(str, r)) for r in unew))
        # THE CHECK LINE (pin2): every .bss / .sbss definition of a unit (zero-initialised, not const, not absolute;
        # memrule bss_report): in the arena or not, and whether its unit's split entry has a .bss range (the layout
        # bss_chain_setup places it by). A host object in a unit WITH a range is what the rule exists to end.
        bss_rows = [[rel] + r for rel in sorted(ast.mem) for r in ast.mem[rel].get("bss", [])]
        bss_host = [r for r in bss_rows if not r[3]]
        bss_host_ranged = [r for r in bss_host if r[4]]
        print("portable: .bss/.sbss definitions of the units: %d, %d in the arena, %d host objects not in the arena "
              "(%d in units whose split entry has a .bss range) (tables/bss.tsv)"
              % (len(bss_rows), len(bss_rows) - len(bss_host), len(bss_host), len(bss_host_ranged)))
        tree.put("tables/bss.tsv", tsv(["unit", "definition", "scope", "in the arena", "the unit has a split .bss range"],
                                       bss_rows))
        # A unit's file-scope definition left a host object is state the game's other units cannot see: fn_1_ED540's
        # ghost words (ghostActive, ghostObj, ...) read 0 and the racing ghosts were never drawn (ghost-1, 2026-12-09).
        # Every one is placed (a label, the split's .bss range, global-places.tsv) or listed in host-objects-known.tsv
        # with why no code needs it in the arena; a new one stops the generator.
        hknown = set()
        for ln in (HERE / "host-objects-known.tsv").read_text().splitlines()[1:]:
            f = ln.split("\t")
            if len(f) >= 3 and f[0]:
                hknown.add((f[0], f[1]))
        hnew = [r for r in bss_host if r[2] == "file" and (r[0], r[1]) not in hknown]
        if hnew:
            _stop("a unit's file-scope .bss definition is a host object (no label, no split .bss range, no row): "
                  "place it in global-places.tsv (its retail place, read off the asm) or list it in "
                  "portable/host-objects-known.tsv with why nothing needs it in the arena:\n  "
                  + "\n  ".join("\t".join(map(str, r[:2])) for r in hnew))
        # reads of a local before it is set (astpass.uninit_reads: clang's three uninitialized warnings, which the
        # tree's compile turns off with -w). The console reads whatever the register or stack slot last held; clang
        # may fold the read to a constant or read a leftover, and the targets may differ: a desync, or a value other
        # than the console's. fn_1_24A4C's `contact` (the restore's +90 test) was one, held only by clang folding
        # it to 1 on both targets (wreck-2, 2026-12-09). Every hit in the race's closures is judged against the asm
        # and listed in portable/uninit-known.tsv (cannot happen / explicit by a site row / open); a new one stops
        # the generator. Every hit, race or not, is in tables/uninit.tsv.
        fn_closure = {r[0]: r[4] for r in fn_rows}
        unit_closures: Dict[str, Set[str]] = {}
        for r in fn_rows:
            if r[8]:
                unit_closures.setdefault(r[8], set()).add(r[4])
        uk = set()
        for ln in (HERE / "uninit-known.tsv").read_text().splitlines()[1:]:
            f = ln.split("\t")
            if len(f) >= 3 and f[0] and not f[0].startswith("#"):
                uk.add((f[0], f[1]))
        un_rows = []
        for key in sorted(ast.mem):
            if not key.startswith("src/"):
                continue
            rel = key[4:]
            for fn_, var, line, kind in ast.mem[key].get("uninit") or []:
                clo = fn_closure.get(fn_) or ",".join(sorted(unit_closures.get(rel, ()))) or "?"
                un_rows.append([fn_, var, rel, line, kind, clo, "listed" if (fn_, var) in uk else ""])
        tree.put("tables/uninit.tsv", tsv(["function", "variable", "unit", "line", "warning", "closure",
                                            "uninit-known.tsv"], un_rows))
        race_un = [r for r in un_rows if set(r[5].split(",")) & set(UNINIT_RACE_CLOSURES)]
        unew = [r for r in race_un if not r[6]]
        print("portable: %d reads of a local before it is set (tables/uninit.tsv), %d in the race's closures, %d of "
              "them not in portable/uninit-known.tsv" % (len(un_rows), len(race_un), len(unew)))
        if unew:
            _stop("reads of a local before it is set, in the race's closures, not in portable/uninit-known.tsv: read "
                  "each against the asm (which register or stack slot it is, what last wrote it on that path) and "
                  "make it explicit with a site row, or list it with why it cannot happen:\n  "
                  + "\n  ".join("\t".join(map(str, r[:6])) for r in unew))
        tree.put("tables/globals.tsv", tsv(["global", "place in the arena", "declarations", "first"],
                                           [[n] + v for n, v in sorted(glob_rows.items())]))
        for rel, c in hcounts.items():
            for k, v in c.items():
                results[rel].counts[k] = results[rel].counts.get(k, 0) + v
    if args.fma_variants and not args.no_ast:
        # for verify_fma.py: the decomp's own text with only the fused sites spelt out, as MWCC intrinsics
        vdir = Path(args.fma_variants)
        if vdir.exists():
            shutil.rmtree(vdir)
        all_edits = {}
        vunits = [rel for rel in sorted(raw) if mw_raw[rel] is not None]
        for rel in vunits:
            # every unit, marked or not: a unit with no marked site must compile the same with contraction off
            items = ast.fma_plain.get(rel, [])
            ed = clex.Edits(raw[rel])
            all_edits[rel] = []
            for s_, e_, parts, prio in items:
                mw_parts = [q.replace("ppc_f", "__f") if isinstance(q, str) else q for q in parts]
                ed.rearrange(s_, e_, mw_parts, "fma", prio)
                all_edits[rel].append([s_, e_, mw_parts, prio])
            for t in clex.lex(raw[rel]):
                if t.kind == "pp" and textpass.FP_CONTRACT_RE.match(t.text):
                    ed.replace(t.start, t.end, "", "pragma")
            for sub, text in (("raw", mw_raw[rel]), ("marked", ed.apply())):
                q = vdir / sub / rel
                q.parent.mkdir(parents=True, exist_ok=True)
                q.write_text(text)
        (vdir / "units.json").write_text(json.dumps(
            {rel: {"symbols": unit_fns[rel], "mw_version": unit_of[unit_fns[rel][0]].get("mw_version"),
                   "extra_cflags": unit_of[unit_fns[rel][0]].get("extra_cflags") or [],
                   "module": unit_of[unit_fns[rel][0]]["module"],
                   "overridden": "src/" + rel in site_count} for rel in vunits}, indent=1, sort_keys=True))
        (vdir / "sdk_addresses.h").write_text(virtual["sdk_addresses.h"])
        (vdir / "edits.json").write_text(json.dumps(all_edits, sort_keys=True))
        (vdir / "sites.json").write_text(json.dumps({"commit": commit, "sites": ast.sites}, indent=1, sort_keys=True))
    for rel, text in header_text.items():
        tree.put("include/" + rel, text)
        out_text["include/" + rel] = text
    _SHARED["results"], _SHARED["unit_fns"] = results, unit_fns
    for rel, (text, lost) in zip(todo, pmap(_w_finish, todo, args.jobs)):
        results["src/" + rel].text = out_text["src/" + rel] = text
        if lost:
            raise SystemExit(f"portable: {rel} no longer defines {sorted(lost)}: a pass removed real code")
    for rel in carried:
        results["src/" + rel] = _Carried(carried[rel])
        out_text["src/" + rel] = carried[rel]["text"]
    for rel in rels:
        tree.put("src/" + rel, out_text["src/" + rel])
    T("the units' final texts")

    # ---- 4. tables ---------------------------------------------------------------------------------------
    classes = sorted({c for r in results.values() for c in r.counts})
    rows = [[rel] + [results[rel].counts.get(c, 0) for c in classes] for rel in sorted(results)]
    tree.put("tables/changes.tsv", tsv(["file"] + classes, rows))
    if ast_rows:
        tree.put("tables/fma.tsv", tsv(astpass.FMA_HEADER, ast_rows))
    protos: Dict[str, Dict[str, int]] = {}
    mtx_uses: Dict[str, int] = {}
    for rel, r in results.items():
        for n, ps in r.mtx_protos.items():
            for p in ps:
                protos.setdefault(n, {})[p] = protos.setdefault(n, {}).get(p, 0) + 1
        for n, c in r.mtx_sites.items():
            mtx_uses[n] = mtx_uses.get(n, 0) + c
    mtx_rows = []
    for n in sorted(set(mtx_uses) | set(protos)):
        var = sorted(protos.get(n, {}).items(), key=lambda kv: (-kv[1], kv[0]))
        mtx_rows.append([names.MTX_PREFIX + n, mtx_uses.get(n, 0), s.mtx_calls.get(n, 0), len(var),
                         " | ".join(f"{c}x {p}" for p, c in var)])
    tree.put("tables/mtx.tsv", tsv(["name", "uses in the tree", "call sites in the asm", "prototype variants",
                                     "prototypes the decomp's units declare"], mtx_rows))
    cross_rows = []
    tus_rel = simset.tu_of(d.tus(simset.REL))
    for clo in order:
        for n, c in sorted(s.crossings.get(clo, {}).items()):
            f = g.fns.get(n)
            cross_rows.append([clo, n, c, f.module if f else "", tus_rel.get(n, "")])
    taken_rows = []
    for n in sorted(s.taken, key=lambda n: (g.fns[n].module, g.fns[n].addr or 0)):
        f = g.fns[n]
        for how, by in sorted(s.taken[n].items()):
            taken_rows.append([n, f.module, f"0x{(f.addr or 0):X}", f.size, tus_rel.get(n, ""),
                               "stop TU" if tus_rel.get(n) in simset.STOP_TUS else "", how, len(by), " ".join(by[:6])])
    tree.put("tables/address-taken.tsv", tsv(["function", "module", "address", "size", "tu", "stop", "taken by",
                                               "members", "members (first 6)"], taken_rows))
    tree.put("tables/crossings.tsv", tsv(["closure", "callee outside the set", "call sites", "module", "tu"], cross_rows))
    new = {}
    for r in results.values():
        for n in r.notes:
            new[n] = new.get(n, 0) + 1
    tree.put("tables/missing-includes.tsv", tsv(["include", "files"], [[k, v] for k, v in sorted(missing_inc.items())]))

    # every name the tree needs from ppc/, and how the matrix entries are called
    used: Dict[str, int] = {}
    argc: Dict[str, Dict[int, int]] = {}
    _SHARED["out_text"] = out_text
    orels = [rel for rel in sorted(out_text) if rel[len("src/"):] not in carried or not rel.startswith("src/")]
    nk = {rel: tkey(out_text[rel]) for rel in orels} if seen is not None else {}
    ntodo = [rel for rel in orels if seen is None or nk[rel] not in seen["names"]]
    name_of = dict(zip(ntodo, pmap(_w_names, ntodo, args.jobs)))
    for rel in orels:
        if rel not in name_of:
            name_of[rel] = seen["names"][nk[rel]]
        if seen is not None:
            used_seen["names"][nk[rel]] = name_of[rel]
    for rel in carried:
        name_of["src/" + rel] = (carried[rel]["used"], carried[rel]["argc"])
    for rel in sorted(out_text):
        u, a = name_of[rel]
        for n, c in u.items():
            used[n] = used.get(n, 0) + c
        for n, h in a.items():
            for k, c in h.items():
                argc.setdefault(n, {})[k] = argc.setdefault(n, {}).get(k, 0) + c
    T("names")
    name_rows = []
    for n in sorted(used):
        kind = "matrix library" if n.startswith(names.MTX_PREFIX) else "ppc_ops"
        agreed = "yes" if (n in names.AGREED or n.startswith(names.MTX_PREFIX)) else "NEW"
        hist = " ".join(f"{k}:{v}" for k, v in sorted(argc.get(n, {}).items()))
        name_rows.append([n, kind, agreed, used[n], hist])
    tree.put("tables/names.tsv", tsv(["name", "from", "agreed with stage 1", "uses", "calls by argument count"],
                                     name_rows))

    if not args.no_ast:
        sig_rows, sig_counts = signatures.audit(ast.decls, mtx)
        T("signatures")
        tree.put("tables/signatures.tsv", tsv(["function", "defined in", "type", "disagreements", "other types [units: first]"],
                                               sig_rows))
    if args.stubs:
        for rel, text in stubs(protos, mtx_uses, out_text).items():
            tree.put("stubs/" + rel, text)

    pin = {
        "decomp_commit": commit,
        "decomp_version": decomp_mod.VERSION,
        "generator_sha256": generator_hash(),
        "clang": astpass.clang_version(args.clang) if not args.no_ast else None,
        "functions": len(s.members),
        "units": len(raw),
        "headers": len(headers),
        "closures": {c: sum(1 for m in s.members.values() if m.closure == c) for c in order},
    }
    tree.put("PIN.json", json.dumps(pin, indent=2, sort_keys=True) + "\n")
    T("tables")
    changed = tree.write(Path(args.out))
    T("write")
    if memo_path:
        units = {}
        for rel in rels:
            if rel in carried:
                units[rel] = carried[rel]
                continue
            r = results["src/" + rel]
            units[rel] = dict(ast.summary[rel], key=keys[rel], counts=r.counts, mtx_protos=r.mtx_protos,
                              mtx_sites=r.mtx_sites, notes=r.notes, text=out_text["src/" + rel],
                              used=name_of["src/" + rel][0], argc=name_of["src/" + rel][1])
        _memo_save(memo_path, {"code": code, "salt": salt, "units": units, "macros": used_seen["macros"],
                               "absolute": used_seen["absolute"], "names": used_seen["names"]})
        if shared is not None:
            for rel, u in units.items():
                _shared_put(shared / "units" / u["key"][:2] / u["key"], u)
            _shared_put(shared / "seen" / code, used_seen, always=True)
        T("memo")
    print(f"portable: decomp {commit[:8]}: {len(s.members)} functions, {len(raw)} units, {len(headers)} headers -> {args.out}"
          f" ({changed} files written or removed)")
    return 0


def _after_guard(text: str, line: str) -> str:
    """Insert `line` after the header's include guard (#ifndef/#define pair), or at the top."""
    m = re.search(r"^[ \t]*#[ \t]*define[ \t]+\w+[ \t]*\n", text, re.M)
    if m and re.search(r"#[ \t]*ifndef", text[:m.start()]):
        return text[:m.end()] + line + "\n" + text[m.end():]
    return line + "\n" + text


def stubs(protos: Dict[str, Dict[str, int]], sites: Dict[str, int], out_text: Dict[str, str]) -> Dict[str, str]:
    """Throwaway declarations of what stage 1 delivers, enough to compile the tree. Never committed."""
    ops = [
        "/* THROWAWAY STUB written by portable.py --stubs: declarations only, for the stage-0 build check.",
        " * The real header is port/native/ppc/ppc_ops.h (stage 1). */",
        "#ifndef PPC_OPS_H_STUB", "#define PPC_OPS_H_STUB",
        "float ppc_fmadds(float a, float b, float c);", "float ppc_fmsubs(float a, float b, float c);",
        "float ppc_fnmadds(float a, float b, float c);", "float ppc_fnmsubs(float a, float b, float c);",
        "double ppc_fmadd(double a, double b, double c);", "double ppc_fmsub(double a, double b, double c);",
        "double ppc_fnmadd(double a, double b, double c);", "double ppc_fnmsub(double a, double b, double c);",
        "double ppc_fabs(double f);", "double ppc_fnabs(double f);", "int ppc_fctiwz(double f);",
        "double ppc_frsqrte(double f);", "double ppc_fres(double f);",
        "unsigned int ppc_rlwinm(unsigned int x, int sh, int mb, int me);",
        "unsigned int ppc_rlwnm(unsigned int x, int sh, int mb, int me);",
        "unsigned int ppc_rlwimi(unsigned int a, unsigned int x, int sh, int mb, int me);",
        "int ppc_cntlzw(unsigned int x);", "int ppc_abs(int x);",
        "unsigned int ppc_lwbrx(void *base, int offset);", "unsigned int ppc_cvt_fp2unsigned(double f);",
        "int ppc_fctiw_floor(double f);", "float ppc_psq_l(const float *p);", "void ppc_psq_st(float *p, float f);",
        "unsigned int ppc_slw(unsigned int x, unsigned int n);", "unsigned int ppc_srw(unsigned int x, unsigned int n);",
        "int ppc_sraw(int x, unsigned int n);",
        "#endif", ""]
    lines = [
        "/* THROWAWAY STUB written by portable.py --stubs: declarations only, for the stage-0 build check.",
        " * The real header is port/native/ppc/ppc_mtx.h (stage 1).",
        " * Unprototyped on purpose: see portable.py stub_proto. */",
        "#ifndef PPC_MTX_H_STUB", "#define PPC_MTX_H_STUB", '#include "ppc_mem.h"']
    for n in sorted(set(protos) | set(sites)):
        var = sorted(protos.get(n, {}).items(), key=lambda kv: (-kv[1], kv[0]))
        lines.append(stub_proto(n, [p for p, _ in var]))
    lines += ["#endif", ""]
    out = {"ppc/ppc_ops.h": "\n".join(ops), "ppc/ppc_mtx.h": "\n".join(lines)}
    out["ppc/ppc_mem.h"] = ("/* THROWAWAY STUB (portable.py --stubs). The real header is ppc/ppc_mem.h (stage 1). */\n"
                            "#ifndef PPC_MEM_H_STUB\n#define PPC_MEM_H_STUB\n#include <stdint.h>\n"
                            "extern uint8_t *ppc_mem_bias;\n"
                            "#define PPC_PTR(T, guest_addr) ((T *)(ppc_mem_bias + (uint32_t)(guest_addr)))\n"
                            "#define PPC_ADDR(host_ptr) ((uint32_t)((uint8_t *)(host_ptr) - ppc_mem_bias))\n#endif\n")
    for h, decls in names.STAGE1_DECLS.items():
        g = re.sub(r"\W", "_", h).upper() + "_STUB"
        out[h] = (f"/* THROWAWAY STUB (portable.py --stubs): names.STAGE1_DECLS. The real header is {h} (stage 1). */\n"
                  f"#ifndef {g}\n#define {g}\n#include <stdint.h>\n" + "\n".join(decls) + "\n#endif\n")
    return out


def stub_proto(name: str, variants: List[str]) -> str:
    """An unprototyped declaration: the units disagree on these entries' parameters (tables/mtx.tsv), and the
    real signature is stage 1's to fix. The return type is the widest any unit declares."""
    new = names.MTX_PREFIX + name
    ret = "void"
    for proto in variants:
        m = re.match(r"^(?:extern\s+)?(.*?)\b" + re.escape(name) + r"\s*\(", proto)
        r = m.group(1).strip() if m else "void"
        if "*" in r:
            ret = "void *"
            break
        if re.match(r"^(f32|float|f64|double)\b", r):
            ret = "float"
        elif r != "void" and ret == "void":
            ret = "int"
    return f"{ret} {new}();"


def show_set(args) -> int:
    d = decomp_mod.Decomp(Path(args.decomp), Path(args.split) if args.split else None)
    order = closures(args)
    g, s, mtx = load_set(d, order)
    for clo in order:
        ms = [m for m in s.members.values() if m.closure == clo]
        print(f"{clo}: {len(ms)} functions, {sum(m.size for m in ms)} bytes")
    print(f"matrix library entries called: {len(s.mtx_calls)} ({sum(s.mtx_calls.values())} sites)")
    for u in s.unresolved:
        print("unresolved seed:", u)
    return 0


_C_WORDS = {"extern", "void", "int", "unsigned", "signed", "char", "short", "long", "const", "volatile", "static",
            "struct", "return", "if", "else", "u8", "s8", "u16", "s16", "u32", "s32", "f32", "f64", "uint8_t",
            "uint16_t", "uint32_t", "int32_t", "float", "double", "sizeof"}


def sites_unlocated(site_rows, site_used, prob_rows, unsited):
    """The memory pass's "not located" problems whose text holds a name a used site row brought in (a name of its
    replace text that is not in its find text) and that the unit's own text (before the rows) does not have: code of
    ours the pass could not rewrite, so it stays a host-order access. The decomp's own (OS_TIMER_CLOCK, a cast spelled
    over lines) name no such name."""
    names = set()
    for r in site_rows:
        if site_used.get(r.line, 0):
            names |= set(re.findall(r"\b[A-Za-z_]\w*\b", r.replace)) - set(re.findall(r"\b[A-Za-z_]\w*\b", r.find))
    names -= _C_WORDS
    out = []
    for p in prob_rows:
        if len(p) < 4 or "not located" not in p[1]:
            continue
        own = set(re.findall(r"\b[A-Za-z_]\w*\b", unsited.get(p[0][4:] if p[0].startswith("src/") else p[0], "")))
        if (names - own) & set(re.findall(r"\b[A-Za-z_]\w*\b", p[3])):
            out.append(p)
    return out


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("generate", "set"):
        p = sub.add_parser(name)
        p.add_argument("--decomp", required=True, help="a checkout of the decomp at the commit to generate from")
        p.add_argument("--split", help="folder holding build/GFZE01 from dtk's split of that commit (split.sh); "
                                       "default: the checkout itself")
        p.add_argument("--presentation", action="store_true",
                       help="also the presentation closure (the race's drawing: simset.PRES_SEEDS, port/native/gfx)")
        p.add_argument("--modules", default="",
                       help="more of the game's modules, as fze.option.rel (simset.MODULE_IDS: winning, interview, "
                            "sel); with --presentation. Off by default (work in progress, native/gp-spike)")
        if name == "generate":
            p.add_argument("--out", required=True)
            p.add_argument("--clang", default=os.environ.get("PORTABLE_CLANG", "clang"))
            p.add_argument("--jobs", type=int, default=16)
            p.add_argument("--stubs", action="store_true", help="also write throwaway ppc/ declarations (stubs/)")
            p.add_argument("--no-ast", action="store_true", help="text passes only (no clang needed)")
            p.add_argument("--cache", help="a folder for the clang passes' results by input ($PORTABLE_CACHE): a "
                           "unit whose text, headers, flags and pass code are unchanged is not parsed again")
            p.add_argument("--no-cache", action="store_true", help="parse every file (the gate runs this way)")
            p.add_argument("--memo", help="a file of the run before's per-unit results: an incremental run carries over "
                           "every unit whose inputs are unchanged (the same tree as a full run; build-fast.sh uses it)")
            p.add_argument("--fma-overrides", help="sites the original compiler does not fuse (verify_fma.py "
                                                   "--repair writes it); default: fma-overrides.tsv beside this file")
            p.add_argument("--fma-variants", help="also write, for verify_fma.py, each unit's decomp text with "
                                                  "only its fused sites spelt out (a folder outside --out)")
    args = ap.parse_args(argv)
    enable_modules(args)
    return generate(args) if args.cmd == "generate" else show_set(args)


if __name__ == "__main__":
    sys.exit(main())
