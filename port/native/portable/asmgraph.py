# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The call graph of the decomp's dtk assembly, and what each function's body holds.

Reads `build/<VERSION>/**/asm/**/*.s` (dtk's split output: one `.fn NAME ... .endfn NAME` per function,
`.sym NAME` entry labels inside hand-written regions, `.obj NAME` data objects). Nothing else of the
decomp's build is read. All orders are sorted, so the result does not depend on the directory walk.
"""
from __future__ import annotations

import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Tuple

FN_RE = re.compile(r"^\.fn\s+(\S+?),\s*(\w+)")
ENDFN_RE = re.compile(r"^\.endfn\s+(\S+)")
SYM_RE = re.compile(r"^\.sym\s+(\S+?),\s*(\w+)")
OBJ_RE = re.compile(r"^\.obj\s+(\S+?),\s*(\w+)")
ENDOBJ_RE = re.compile(r"^\.endobj\s+(\S+)")
INS_RE = re.compile(r"^/\*\s*([0-9A-Fa-f]+)\s+([0-9A-Fa-f]+)\s+((?:[0-9A-Fa-f]{2} ){4})\*/\s+(\S+)\s*(.*)$")
WORD_RE = re.compile(r"^\s*\.4byte\s+([A-Za-z_]\w*)")
# Every REL has its entry points by these names (the module's header names them, OSLink calls them). main.rel's keep
# theirs; another module's are its own, `<module><name>` (fze.option.rel's _prolog is option_prolog), in its graph and
# in its units (portable.py), so one graph and one program hold every module taken in.
REL_ENTRIES = ("_prolog", "_epilog", "_unresolved")
OWN_NAMES = ("main", "main_rel")
REL_ENTRY_RE = re.compile(r"\b(_prolog|_epilog|_unresolved)\b")


def entry_name(module: str, name: str) -> str:
    """A function's name in the graph: a module's own entry points prefixed by the module (REL_ENTRIES)."""
    return module + name if module not in OWN_NAMES and name in REL_ENTRIES else name


def entry_text(module: str, text: str) -> str:
    """A module's text (its assembly line, its unit's C) with its entry points named as in the graph."""
    return text if module in OWN_NAMES else REL_ENTRY_RE.sub(lambda m: module + m.group(1), text)


@dataclass
class Ins:
    addr: int
    mnem: str
    ops: str


@dataclass
class Fn:
    name: str
    module: str
    path: str                 # relative to the decomp root
    addr: Optional[int] = None
    ins: List[Ins] = field(default_factory=list)
    entries: List[Tuple[str, int]] = field(default_factory=list)   # `.sym` labels inside: (name, index of first ins)

    @property
    def size(self) -> int:
        return 4 * len(self.ins)

    def calls(self) -> List[str]:
        """Targets of `bl X` and of a tail `b X` (X a symbol, not a local label)."""
        out = []
        for i in self.ins:
            if i.mnem in ("bl", "b") or (i.mnem.startswith("b") and i.mnem[1:3] in ("eq", "ne", "lt", "gt", "le", "ge")):
                t = i.ops.split(",")[-1].strip()
                if t and not t.startswith(".L") and re.match(r"^[A-Za-z_]\w*$", t):
                    out.append(t)
        return out

    def has_indirect(self) -> int:
        return sum(1 for i in self.ins if i.mnem in ("bctrl", "bctr", "blrl"))


@dataclass
class Graph:
    fns: Dict[str, Fn]                       # every `.fn`
    entry_of: Dict[str, str]                 # `.sym` entry label -> the `.fn` that holds it
    tables: Dict[str, List[str]]             # data object -> the symbols its words name, in order

    def owner(self, name: str) -> Optional[Fn]:
        if name in self.fns:
            return self.fns[name]
        o = self.entry_of.get(name)
        return self.fns.get(o) if o else None


def active_asm(decomp: Path, version: str, modules: Optional[List[str]] = None) -> List[Tuple[str, Path]]:
    """(module, asm file) of every unit of dtk's active split (`build/<VERSION>/config.json`), sorted.

    The asm folders also keep files of earlier splits; only the units the config names are current.
    """
    import json
    base = decomp / "build" / version
    cfg = json.loads((base / "config.json").read_text())
    out: List[Tuple[str, Path]] = []
    for mod in [cfg] + list(cfg.get("modules", [])):
        name = mod["name"]
        if modules is not None and name not in modules:
            continue
        root = base / "asm" if mod is cfg else base / name / "asm"
        for u in mod["units"]:
            stem = re.sub(r"\.(c|s|cpp)$", "", u["name"])
            out.append((name, root / (stem + ".s")))
    return sorted(out, key=lambda t: (t[0], str(t[1])))


def load(decomp: Path, version: str, modules: Optional[List[str]] = None) -> Graph:
    files = active_asm(decomp, version, modules)
    missing = [str(p) for _, p in files if not p.exists()]
    if missing:
        raise FileNotFoundError(f"{len(missing)} asm files of the active split are missing (run the decomp's "
                                f"`ninja` split first), e.g. {missing[0]}")
    fns: Dict[str, Fn] = {}
    entry_of: Dict[str, str] = {}
    tables: Dict[str, List[str]] = {}
    for module, p in files:
        rel = p.relative_to(decomp)
        cur: Optional[Fn] = None
        obj: Optional[str] = None
        with p.open(encoding="utf-8", errors="replace") as f:
            for ln in f:
                ln = entry_text(module, ln)
                if ln.startswith("/*"):
                    if cur is not None:
                        m = INS_RE.match(ln)
                        if m:
                            a = int(m.group(1), 16)
                            if cur.addr is None:
                                cur.addr = a
                            cur.ins.append(Ins(a, m.group(4), m.group(5).strip()))
                    continue
                if ln.startswith("."):
                    m = FN_RE.match(ln)
                    if m:
                        if m.group(1) in fns:
                            raise ValueError(f"function {m.group(1)} is in two active asm files")
                        cur = Fn(m.group(1), module, str(rel))
                        fns[cur.name] = cur
                        continue
                    if ENDFN_RE.match(ln):
                        cur = None
                        continue
                    m = SYM_RE.match(ln)
                    if m and cur is not None:
                        cur.entries.append((m.group(1), len(cur.ins)))
                        entry_of[m.group(1)] = cur.name
                        continue
                    m = OBJ_RE.match(ln)
                    if m:
                        obj = m.group(1)
                        tables[obj] = []
                        continue
                    if ENDOBJ_RE.match(ln):
                        obj = None
                        continue
                elif obj is not None:
                    m = WORD_RE.match(ln)
                    if m:
                        tables[obj].append(m.group(1))
    return Graph(fns, entry_of, tables)
