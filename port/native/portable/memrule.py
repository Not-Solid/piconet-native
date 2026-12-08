# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The memory rule: stage 2's port/native/sim/README.md, "What the generator emits" (decided 2026-11-13).

Retail memory holds the console's bytes (big-endian words, 4-byte guest addresses, retail code addresses); C values
are host values. This pass reads clang's tree of a unit (or a header) with the decomp's own types and writes the
edits that make the code follow the rule. Its vocabulary is stage 2's `sim_mem.h`.

    mem-decl     a pointer member, an array of pointers, or a pointer to a pointer: the pointers that sit in memory
                 are `sim_ptr32` (4 bytes), so every struct keeps retail's layout (PORTABLE_RETAIL_LAYOUT = 1)
    mem-global   a global has no definition: `#define name SIM_REL(T, k, off)` / `SIM_G(T, addr)`, its place in
                 the arena (tables/globals.tsv)
    mem-load     a scalar read of retail memory: sim_ld8/16/32/64, sim_ldf/sim_ldd, SIM_LDP, SIM_FN
    mem-store    a scalar write: sim_st*, SIM_STP, sim_st32(.., SIM_FA(fn))
    mem-rmw      compound assignment, ++ and --: one address, computed once (a statement expression)
    mem-cast     a cast between a pointer and an integer: SIM_P (guest address -> host pointer), SIM_A (back);
                 SIM_FN / SIM_FA for code addresses
    mem-init     a local aggregate's initialiser list, or an initialised local whose address is taken: stores
                 (a function's static with an initialiser: each scalar constant in the arena's byte order)
    mem-param    a parameter whose address is taken: stored into its own slot in memory's byte order on entry
    mem-bitfield a bitfield: its unit is an integer member, its uses sim_bf_get32 / sim_bf_set32 (MWCC's order)
    mem-sizeof   `sizeof(p->member)` reading through a pointer: the operand's type (the operand may name a place)
    mem-null     a read or write through a pointer value (a scalar, a bitfield's unit, a struct copied whole, a
                 compound assignment's place): a read's value is SIM_NZ(p) (a parameter: once, at the entry), SIM_LDPA
                 or SIM_PA, so guest 0 plus k reads guest address k (zeros) as on the console; a write's SIM_NZW(p)
                 (Dolphin drops a write there: a sink)
    mem-index    `p[i]`, `p + i`, `p - i` with an unsigned int index: SIM_AT(p, i), the address modulo 2^32 as MWCC
                 computes it (index32)
    mem-string   a string literal used as a pointer: retail's own copy in the module's data, SIM_STR_AT(ranges, "..")
                 (the game stores such pointers and writes into its literals: main.rel's fn_1_814 writes the
                 language into "ja.gmo"); a header's literal and one the file's text does not hold stay the host's

What is retail memory (the README's item 2): everything an lvalue names except a scalar local or parameter whose
address is never taken. A local aggregate is memory: the step runs on the sim's stack inside the arena's window.
"""
from __future__ import annotations

import re
from pathlib import Path
from typing import Dict, List, Optional, Set, Tuple

# ------------------------------------------------------------------------------------------------- types
_TOK = re.compile(r"\((?:unnamed|anonymous)[^()]*\)|[A-Za-z_]\w*(?:::\((?:unnamed|anonymous)[^()]*\))?|\.\.\.|\d+"
                  r"|[*()\[\],]|\S")
QUALS = {"const", "volatile", "restrict", "__restrict"}


class Ty:
    """A C type as clang spells it: base (text), ptr (inner, quals), arr (inner, dim), fn (inner, params)."""
    __slots__ = ("kind", "inner", "text")

    def __init__(self, kind: str, inner: Optional["Ty"] = None, text: str = ""):
        self.kind, self.inner, self.text = kind, inner, text

    def __eq__(self, o):
        return isinstance(o, Ty) and (self.kind, self.inner, self.text) == (o.kind, o.inner, o.text)

    def __hash__(self):
        return hash((self.kind, self.inner, self.text))


def parse_type(s: str) -> Optional[Ty]:
    if not s or "__attribute__" in s or "__vector" in s:
        return None
    toks = [(m.group(), m.start(), m.end()) for m in _TOK.finditer(s)]
    i = 0
    base = []
    while i < len(toks) and toks[i][0] not in ("*", "(", "[", ")", ","):
        base.append(toks[i][0])
        i += 1
    if not base:
        return None

    def matching(i):
        depth = 0
        for k in range(i, len(toks)):
            if toks[k][0] in "([":
                depth += 1
            elif toks[k][0] in ")]":
                depth -= 1
                if depth == 0:
                    return k
        return None

    def declarator(i):
        """Returns (wrap: Ty -> Ty, next index)."""
        ptrs = []
        while i < len(toks) and toks[i][0] == "*":
            i += 1
            q = []
            while i < len(toks) and toks[i][0] in QUALS:
                q.append(toks[i][0])
                i += 1
            ptrs.append(" ".join(q))
        inner = None
        if i < len(toks) and toks[i][0] == "(" and i + 1 < len(toks) and toks[i + 1][0] in ("*", "(", "["):
            inner, i = declarator(i + 1)
            if i >= len(toks) or toks[i][0] != ")":
                raise ValueError(s)
            i += 1
        suffixes = []
        while i < len(toks) and toks[i][0] in ("[", "("):
            k = matching(i)
            if k is None:
                raise ValueError(s)
            body = s[toks[i][2]:toks[k][1]]
            suffixes.append(("arr" if toks[i][0] == "[" else "fn", body))
            i = k + 1

        def wrap(t: Ty) -> Ty:
            for q in ptrs:
                t = Ty("ptr", t, q)
            for kind, body in reversed(suffixes):
                t = Ty(kind, t, body)
            return inner(t) if inner else t
        return wrap, i

    try:
        wrap, i = declarator(i)
    except ValueError:
        return None
    if i != len(toks):
        return None
    return wrap(Ty("base", None, " ".join(base)))


def spell(t: Ty, d: str = "") -> str:
    if t.kind == "base":
        return (t.text + " " + d).strip() if d and not d.startswith(("[", "(")) else t.text + d
    if t.kind == "ptr":
        s = "*" + (t.text + " " if t.text else "") + d
        if t.inner.kind in ("arr", "fn"):
            s = "(" + s + ")"
        return spell(t.inner, s)
    if t.kind == "arr":
        return spell(t.inner, d + "[" + t.text + "]")
    return spell(t.inner, d + "(" + t.text + ")")


SIM_PTR = Ty("base", None, "sim_ptr32")


def r_mem(t: Ty) -> Ty:
    """The type of an object in retail memory: every pointer in it is 4 bytes."""
    if t.kind == "ptr":
        return SIM_PTR
    if t.kind == "arr":
        return Ty("arr", r_mem(t.inner), t.text)
    return t


def r_host(t: Ty) -> Ty:
    """The type of a host value: a pointer whose pointee is in memory."""
    if t.kind == "ptr" and t.inner.kind != "fn":
        return Ty("ptr", r_mem(t.inner), t.text)
    return t


def base_text(t: Ty) -> str:
    return " ".join(w for w in t.text.split() if w not in QUALS)


INT_SIZE = {"char": 1, "signed char": 1, "unsigned char": 1, "_Bool": 1, "short": 2, "unsigned short": 2,
            "int": 4, "unsigned int": 4, "long long": 8, "unsigned long long": 8, "long": 4, "unsigned long": 4}
EXACT = {"unsigned char", "unsigned short", "unsigned int", "unsigned long long"}


def scalar(t: Optional[Ty]) -> Optional[str]:
    """'i1'.. 'i8', 'f', 'd', 'p' (data pointer), 'fp' (function pointer), or None (aggregate, void, unknown)."""
    if t is None:
        return None
    if t.kind == "ptr":
        return "fp" if t.inner.kind == "fn" else "p"
    if t.kind != "base":
        return None
    b = base_text(t)
    if b in INT_SIZE:
        return "i%d" % INT_SIZE[b]
    if b == "float":
        return "f"
    if b == "double":
        return "d"
    if b.startswith("enum "):
        return "i4"
    return None


def _wrap_type(s: str) -> str:
    return "__typeof__(" + s + ")" if re.search(r"[\[\](]", s) else s


# ------------------------------------------------------------------------------------------------ the pass
LOADS = {1: "sim_ld8", 2: "sim_ld16", 4: "sim_ld32", 8: "sim_ld64"}
STORES = {1: "sim_st8", 2: "sim_st16", 4: "sim_st32", 8: "sim_st64"}
UNEVALUATED = ("UnaryExprOrTypeTraitExpr",)


def _ty(n: dict, sugared: bool = False) -> str:
    t = n.get("type") or {}
    return (t.get("qualType") if sugared else (t.get("desugaredQualType") or t.get("qualType"))) or ""


def _split_params(text: str) -> List[str]:
    out, depth, cur = [], 0, ""
    for ch in text:
        if ch in "([":
            depth += 1
        elif ch in ")]":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur.strip())
            cur = ""
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out


def _strip(n: dict) -> dict:
    while n.get("kind") == "ParenExpr" and n.get("inner"):
        n = n["inner"][0]
    return n


def _kids(n: dict) -> List[dict]:
    return [c for c in (n.get("inner") or []) if isinstance(c, dict) and c]


def _null_constant(n: dict) -> bool:
    """`NULL`, `(void *)0`: a null pointer constant (clang's NullToPointer cast, parens and casts looked through),
    whose guest word and host pointer are both 0"""
    while True:
        n = _strip(n)
        if n.get("castKind") == "NullToPointer":
            return True
        if n.get("kind") in ("ImplicitCastExpr", "CStyleCastExpr") and _kids(n):
            n = _kids(n)[0]
            continue
        return False


def _offsetof(n: dict) -> bool:
    """`&((T *)0)->m` (the hand-written offsetof, GXSetTevOp's tables): a member's address off a null pointer, an
    offset and not an address"""
    n = _strip(n)
    if n.get("kind") != "UnaryOperator" or n.get("opcode") != "&" or not _kids(n):
        return False
    n = _strip(_kids(n)[0])
    while n.get("kind") in ("MemberExpr", "ArraySubscriptExpr", "ImplicitCastExpr") and _kids(n):
        n = _strip(_kids(n)[0])
    while n.get("kind") in ("CStyleCastExpr", "ImplicitCastExpr") and _kids(n):
        n = _strip(_kids(n)[0])
    return n.get("kind") == "IntegerLiteral" and str(n.get("value")) == "0"


class Globals:
    """Where each global of the decomp is in the arena: a main.dol address, or main.rel's section and offset."""

    def __init__(self, dol: Dict[str, int], rel: Dict[str, Tuple[int, int]], absolute: Dict[str, int],
                 rel_sections: Dict[str, int], mods: Optional[Dict[int, tuple]] = None):
        self.dol, self.rel, self.absolute, self.rel_sections = dol, rel, absolute, rel_sections
        # the other modules (portable.py globals_map): number -> (section numbers, name -> (section, offset)); their
        # globals are `SIM_RELM(T, number, k, off)`, the module's sections where the game's loader put them
        self.mods = mods or {}
        # each split unit's .bss / .sbss ranges and labels (portable.py bss_units): the unit's zero-initialised
        # definitions are placed there in its definition order (MemPass.bss_chain_setup)
        self.bss_units: Dict[str, tuple] = {}
        self.absolute_any: Set[str] = set()

    # a unit's module by its path (the tree's src/rel/<module>/...): the harness's section names without a label
    # (fzgx_pool_bss_119, fzgx_pool_gap_data_..) are its module's sections
    # (read at each call: simset.enable_modules adds modules after this file is imported)
    @property
    def MODULE_PATHS(self) -> Dict[str, int]:
        return {f"/rel/{m}/": n for m, n in __import__("simset").MODULE_NUMBER.items() if n >= 2}

    def for_path(self, path: str) -> "Globals":
        """The globals as one unit sees them: a unit of another module (MODULE_PATHS) reads its own sections' names."""
        for part, number in self.MODULE_PATHS.items():
            if part in "/" + path and number in self.mods:
                return _ModuleGlobals(self, number)
        return self

    def place(self, name: str, module: int = 1) -> Optional[str]:
        """`SIM_G(T, 0x...)` / `SIM_REL(T, k, 0x...)` with T left as {T}, or None. `module`: the unit's (for_path)."""
        # a module's own symbol first: dtk names some of a module's objects with another module's number
        # (fze.interview.rel's lbl_4_data_628E8 .. lbl_4_data_63150 are its own .data, not fze.option.rel's)
        own = self.mods.get(module, (None, {}))[1].get(name) if module not in (0, 1) else None
        if own is not None:
            return "SIM_RELM({T}, %d, %d, 0x%X)" % (module, own[0], own[1])
        # the harness's copy of a module's own section from an offset (fze.winning.rel's fzgx_pool_data_0x1C2C, "ALL
        # CUP", the word table its lbl_15_data_1C2C starts): the module's bytes at that offset, where its loader put them
        m = re.match(r"^fzgx_pool_(rodata|data|bss)_0x([0-9A-F]+)$", name) if module not in (0, 1) else None
        if m and module in self.mods and "." + m.group(1) in self.mods[module][0]:
            return "SIM_RELM({T}, %d, %d, 0x%X)" % (module, self.mods[module][0]["." + m.group(1)], int(m.group(2), 16))
        p = self._place(name)
        if p is not None:
            return p
        # the decomp's matching harness names retail data by its label: fzgx_obj_<label>, fzgx_pool_[kind_]<label>
        # and fzgx_pool_[kind_]<label>_[unk_|str_]<offset in hex>
        m = re.match(r"^fzgx_(?:pool|obj)_(?:(?:rodata|data|init|native|str|bss|fzgx_obj|fzgx_pool)_)*(lbl_\w+)$", name)
        if m:
            rest = m.group(1)
            p = self._place(rest)
            if p is not None:
                return p
            m = re.match(r"^(lbl_\d+_[a-z0-9]+_[0-9A-F]+|lbl_8[0-9A-F]{7})_(?:unk_|str_)?([0-9A-F]+)$", rest)
            if m:
                return self._place(m.group(1), int(m.group(2), 16))
        # the harness's copy of a REL TU's section from a retail offset (font.c's character tables
        # fzgx_pool_rodata_2118..: "font.c's .rodata from its start, in retail bytes"; only main.rel's units name
        # them so): the retail bytes at that offset, the string pointers relocated as the decomp's copy cannot
        m = re.match(r"^fzgx_pool_(rodata|data|bss)_([0-9A-F]+)$", name)
        if m:
            return self._place("lbl_%d_%s_%s" % (module, m.group(1), m.group(2)))
        # the harness's names for the parts of a labelled main.rel object, with or without its prefix:
        #   <label>_gap_<offset>, <label>_fill_<offset> (chained too): the section offset itself
        #     (fzgx_pool_lbl_1_bss_716C0_gap_718B2 is .bss 0x718B2: fn_1_AA6D8 stb 0x1f2 off lbl_1_bss_716C0)
        #   <label>__<offset>, <label>_<offset>: the offset within the object, as a unit's own
        #     lbl_..__fzgx_offset_<offset> (fn_1_36330's fzgx_pool_lbl_1_bss_25CA4__28, the heap fn_1_30054 reads
        #     as lbl_1_bss_25CA4__fzgx_offset_28)
        #   fzgx_pool_gap_<section>_<offset>: the section offset
        # As host objects they split the game's state: MD_GAME's start kept heap 5's index on the host and the
        # effects' loads ran in heap 0.
        m = re.match(r"^(?:fzgx_(?:pool|obj)_)?lbl_(\d+)_(rodata|data|bss)_[0-9A-F]+(?:_(?:gap|fill)_[0-9A-F]+)*"
                     r"_(?:gap|fill)_([0-9A-F]+)$", name)
        if m:
            return self._place("lbl_%s_%s_%s" % (m.group(1), m.group(2), m.group(3)))
        m = re.match(r"^(?:fzgx_(?:pool|obj)_)?(lbl_\d+_(?:rodata|data|bss)_[0-9A-F]+)__?([0-9A-F]+)$", name)
        if m:
            return self._place(m.group(1), int(m.group(2), 16))
        m = re.match(r"^fzgx_pool_gap_(rodata|data|bss)_([0-9A-F]+)$", name)
        if m:
            return self._place("lbl_%d_%s_%s" % (module, m.group(1), m.group(2)))
        # a part of a main.dol object the decomp names by the label and its offset in hex, as its own global
        # (fn_80075240's `u8 lbl_8019F200_20[0x4000]`, the texture after the GXTexObj lbl_8019F200)
        m = re.match(r"^(lbl_8[0-9A-F]{7})_([0-9A-F]+)$", name)
        if m:
            return self._place(m.group(1), int(m.group(2), 16))
        # a main.dol object the decomp names by its symbol and its address (GXInit.c's `gxData_80177BA0`, the
        # symbol gxData at 0x80177BA0; `GXResetFuncInfo_8012AD30`): the symbol's place, when the address is its own
        m = re.match(r"^(\w+?)_(8[0-9A-F]{7})$", name)
        if m and self.dol.get(m.group(1)) == int(m.group(2), 16):
            return self._place(m.group(1))
        return None

    def _place(self, name: str, extra: int = 0) -> Optional[str]:
        m = re.match(r"^(\w+?)__fzgx_offset_([0-9A-Fa-f]+)$", name)
        if m:
            name, extra = m.group(1), extra + int(m.group(2), 16)
        if name in self.absolute:
            return "SIM_G({T}, 0x%08X)" % (self.absolute[name] + extra)
        m = re.match(r"^lbl_1_([a-z0-9]+)_([0-9A-Fa-f]+)$", name)
        if m and "." + m.group(1) in self.rel_sections:
            return "SIM_REL({T}, %d, 0x%X)" % (self.rel_sections["." + m.group(1)], int(m.group(2), 16) + extra)
        m = re.match(r"^lbl_(\d+)_([a-z0-9]+)_([0-9A-Fa-f]+)$", name)
        if m and int(m.group(1)) in self.mods and "." + m.group(2) in self.mods[int(m.group(1))][0]:
            number = int(m.group(1))
            return "SIM_RELM({T}, %d, %d, 0x%X)" % (number, self.mods[number][0]["." + m.group(2)],
                                                     int(m.group(3), 16) + extra)
        for number, (_, named) in sorted(self.mods.items()):
            if name in named:
                k, off = named[name]
                return "SIM_RELM({T}, %d, %d, 0x%X)" % (number, k, off + extra)
        m = re.match(r"^lbl_(8[0-9A-Fa-f]{7})$", name)
        if m:
            return "SIM_G({T}, 0x%08X)" % (int(m.group(1), 16) + extra)
        if name in self.rel:
            k, off = self.rel[name]
            return "SIM_REL({T}, %d, 0x%X)" % (k, off + extra)
        if name in self.dol:
            return "SIM_G({T}, 0x%08X)" % (self.dol[name] + extra)
        return None

    def to_json(self):
        return {"dol": self.dol, "rel": self.rel, "absolute": self.absolute, "rel_sections": self.rel_sections,
                "mods": {str(k): [v[0], v[1]] for k, v in self.mods.items()}}

    @staticmethod
    def from_json(j):
        return Globals(j["dol"], {k: tuple(v) for k, v in j["rel"].items()}, j["absolute"], j["rel_sections"],
                       {int(k): (v[0], {n: tuple(p) for n, p in v[1].items()}) for k, v in j.get("mods", {}).items()})


def _stage1_pointers() -> Dict[str, List[int]]:
    out: Dict[str, List[int]] = {}
    p = Path(__file__).resolve().parent / "stage1-pointers.tsv"
    for ln in p.read_text().splitlines():
        if ln.startswith("#") or "\t" not in ln:
            continue
        name, idx = ln.split("\t")[:2]
        out[name] = [int(i) for i in idx.split(",") if i]
    return out


STAGE1_POINTERS = _stage1_pointers()


def _stage1_functions() -> Set[str]:
    """The functions stage 1 writes in C (names.STAGE1_DECLS; the matrix library is ppc_mtx_*): host code that
    reads its pointer arguments with no check of its own (mem-null)."""
    import names
    return {m.group(1) for ds in names.STAGE1_DECLS.values() for d in ds
            for m in [re.search(r"(\w+)\s*\(", d)] if m and not d.startswith("typedef")}


STAGE1_FUNCTIONS = _stage1_functions()
class _ModuleGlobals:
    """Globals.for_path's view for a unit of another module: place() with that module's number."""

    def __init__(self, g: Globals, number: int):
        self._g, self._number = g, number

    def place(self, name: str, module: Optional[int] = None) -> Optional[str]:
        return self._g.place(name, self._number if module is None else module)

    def __getattr__(self, k):
        return getattr(self._g, k)


class _ChainGlobals:
    """A unit's view of the globals with its unlabelled .bss / .sbss definitions placed by the chain."""

    def __init__(self, g, chain: Dict[str, str]):
        self._g, self._chain = g, chain

    def place(self, name: str, module: Optional[int] = None) -> Optional[str]:
        p = self._chain.get(name)
        if p is not None:
            return p
        return self._g.place(name) if module is None else self._g.place(name, module)

    def __getattr__(self, k):
        return getattr(self._g, k)


GLOBALS = Globals({}, {}, {}, {})     # set by the driver before its workers start (they inherit it)


class MemPass:
    def __init__(self, tree: dict, main: str, text: str, where, glob: Globals):
        self.tree, self.main, self.text, self.w, self.g = tree, main, text, where, glob
        self.edits: List[tuple] = []          # (s, e, parts, cls, prio)
        self.rmw: List[dict] = []             # compound assignments etc. of memory, merged with the other passes
        self.problems: Dict[str, int] = {}
        self.problem_sites: List[str] = []
        self.counts: Dict[str, int] = {}
        self.globals: List[list] = []         # [name, place or "", where]
        self.records: Dict[str, List[dict]] = {}      # record key -> its FieldDecls (for initialiser lists)
        self.typedefs: Dict[str, Ty] = {}     # typedef name -> its type, when not a plain base type
        self.pass_pointer: set = set()        # `(u32)p` arguments of indirect calls passed as the pointer
        self.addr_casts: set = set()          # `(T *)x` with a literal offset added: SIM_PA (mem-addr)
        self.pa_loads: set = set()            # a pointer read from memory only to be read through: SIM_LDPA (mem-null)
        self.nz_params: Dict[str, str] = {}   # the function's pointer parameters checked once at entry (mem-null)
        self.nz_used: set = set()
        self.nn_locals: set = set()           # the function's locals that are never guest 0 (mem-null)
        self.bitfields: Dict[str, dict] = {}  # FieldDecl id -> {unit member, msb, width, signed}
        self._renamed: Set[str] = set()       # globals whose macro is sim_g_<name> (macro_name)
        self.bitruns: Dict[str, list] = {}    # RecordDecl id -> [(fields of a run, unit names)]
        self._globals_pending: List[tuple] = []
        self.rel = ""                         # the unit's path under src/ (rel/movie/movie.c): its split unit
        self.bss_chain: Dict[str, str] = {}    # a definition of the unit's .bss / .sbss -> its chain's enum text
        self.bss_place: Dict[str, str] = {}    # an unlabelled one -> its place from the chain
        self.bss_types: Dict[str, str] = {}    # -> its type as the chain's sizeof spells it
        self.bss_emitted: Set[str] = set()
        self.bss_tail = ""                     # the chain's end checks, at the file's end
        self.bss_local: List[str] = []         # the unit's zero-initialised function statics (host objects)
        # the unit's zero-initialised function statics chained after its file objects (bss_local_candidates):
        # [(the function, the VarDecl, its DeclStmt, the unit-unique macro)], and their VarDecl ids
        self.bss_locals: List[tuple] = []
        self.bss_local_ids: Set[str] = set()
        self.seen: Dict[tuple, str] = {}
        self.calls: List[list] = []   # [name, whole, [arg ranges], [arg types], return type, return pointee,
        #                               function arguments, records by value, the caller (call_ctx), call_use()]
        self.returned: Set[int] = set()   # ids of the calls a `return` statement returns as they are (call_use)
        self.call_ctx: Optional[dict] = None   # the function being walked, for arity.py: its name and parameters
        self.unused_params: Dict[str, List[int]] = {}   # a definition's parameters its body never names (arity)
        self.protos: List[list] = []  # [name, return range or None, [(param range, name, type, a record by value?)]]
        self.addr32: set = set()      # objects whose initialiser holds `(u32)symbol` (compat.addr32 shows clang 0)
        # globals with no place in the arena that this file initialises: host objects in host order (fdlibm's
        # constants, tables the decomp names but symbols.txt does not); an lvalue rooted at one is a host value
        self.host_globals: set = set()
        self.host_global_decls: Dict[str, dict] = {}   # name -> its VarDecl (host_escape's byte-order verdict)
        self.arena_host: set = set()   # initialised const host globals whose bytes reach memory: arena order (pin5)
        self.str_range: Optional[str] = None      # the unit's literals' retail ranges (mem-string); None: leave them
        self.tails: List[list] = []   # [name, return type range, the last call's start, its type] (tail_call)
        self.forwards: List[list] = []  # [name, its "(void)" range, the call's "()" range, callee, callee protos' ranges]
        self.placed: Dict[str, str] = {}          # global -> its place (declared in this file)
        self.header_places: Dict[str, str] = {}   # global declared by an included header -> its place
        self.define_spans = [(m.start(), self._define_end(m.start()))
                             for m in re.finditer(r"^[ \t]*#[ \t]*define\b", text, re.M)]

    # ---- bookkeeping
    def problem(self, what: str, n: Optional[dict] = None) -> None:
        self.problems[what] = self.problems.get(what, 0) + 1
        if n is not None and len(self.problem_sites) < 40:
            r = self.w.range(n, 1) or self.w.range(n, 0)
            line = self.text.count("\n", 0, r[0]) + 1 if r else 0
            self.problem_sites.append(f"{what}\tline {line}\t" + (" ".join(self.text[r[0]:r[1]].split())[:100] if r else ""))

    def edit(self, s, e, parts, cls, prio=0):
        flat = []
        for p in parts:
            flat.extend(p if isinstance(p, list) else [p])
        parts = flat
        key = (s, e, cls, prio)
        if key in self.seen:
            if self.seen[key] != repr(parts):
                self.problem("two different edits of one text (a macro's text used two ways)")
            return
        self.seen[key] = repr(parts)
        self.edits.append((s, e, parts, cls, prio))
        self.counts[cls] = self.counts.get(cls, 0) + 1

    def _define_end(self, s: int) -> int:
        e = s
        while True:
            nl = self.text.find("\n", e)
            if nl < 0:
                return len(self.text)
            if self.text[nl - 1] != "\\":
                return nl
            e = nl + 1

    def in_define(self, a: int, b: int) -> Optional[Tuple[int, int]]:
        for s, e in self.define_spans:
            if s <= a and b <= e:
                return s, e
        return None

    def body_of(self, span) -> Tuple[int, int]:
        """The replacement list of a #define: after `#define NAME` or `#define NAME(args)`."""
        s, e = span
        m = re.compile(r"[ \t]*#[ \t]*define[ \t]+\w+(\([^)]*\))?").match(self.text, s)
        b = m.end()
        while b < e and self.text[b] in " \t\\\n":
            b += 1
        while e > b and self.text[e - 1] in " \t\\\n":
            e -= 1
        return b, e

    _files: Dict[str, str] = {}

    def _file(self, path: str) -> Optional[str]:
        if path == self.main:
            return self.text
        if path not in MemPass._files:
            try:
                MemPass._files[path] = open(path).read()
            except OSError:
                MemPass._files[path] = None
        return MemPass._files[path]

    def _define_body_at(self, path: str, off: int) -> Optional[Tuple[int, int]]:
        text = self._file(path)
        if text is None:
            return None
        ls = text.rfind("\n", 0, off) + 1
        while True:
            m = re.compile(r"[ \t]*#[ \t]*define[ \t]+\w+(\([^)]*\))?").match(text, ls)
            if m:
                break
            if ls < 2 or text[ls - 2] != "\\":
                return None
            ls = text.rfind("\n", 0, ls - 1) + 1
        b = m.end()
        e = b
        while True:
            nl = text.find("\n", e)
            if nl < 0:
                nl = len(text)
                break
            if text[nl - 1] != "\\":
                break
            e = nl + 1
        e = nl
        while b < e and text[b] in " \t\\\n":
            b += 1
        while e > b and text[e - 1] in " \t\\\n":
            e -= 1
        return b, e

    def whole_expansion(self, n: dict) -> bool:
        """The node is a macro use's whole replacement list (or not from a macro body at all): editing it at the
        use is exact. A node that is a proper part of a body is not."""
        r = n.get("range") or {}
        for loc, end in ((r.get("begin") or {}, False), (r.get("end") or {}, True)):
            sp = loc.get("spellingLoc")
            if not sp:
                continue
            if sp.get("isMacroArgExpansion") or (loc.get("expansionLoc") or {}).get("isMacroArgExpansion"):
                continue
            path, off = sp.get("_f"), sp.get("offset")
            if path is None or off is None:
                return False
            body = self._define_body_at(path, off)
            if body is None:
                return False
            # and the macro used here is the one whose body this is (not a macro nested in another's body)
            ex = loc.get("expansionLoc") or {}
            if ex.get("_f") != self.main or "offset" not in ex:
                return False
            used = re.match(r"\w+", self.text[ex["offset"]:])
            src = self._file(path)
            dm = re.search(r"#[ \t]*define[ \t]+(\w+)", src[src.rfind("#", 0, body[0]):body[0]]) if src else None
            if not used or not dm or used.group() != dm.group(1):
                return False
            if (off + sp.get("tokLen", 0) if end else off) != (body[1] if end else body[0]):
                return False
        return True

    def ranges(self, whole: dict, parts: List[dict], literals: bool = True):
        """Ranges of `whole` and its `parts` in one mode (where each token is spelt, or the macro use), each a
        balanced piece of one expression. A node that is a macro's whole replacement list is edited at the use;
        a node inside a macro's body only in the body (a #define of this file). `literals`: a compound literal's
        braces are part of an expression (astpass enclosed), wherever the rule locates an access: an expression
        with a compound literal in it is placed as one of a named object (d81aab3f's title fn_8_BE4,
        `*(u32 *)&blend = fn_800081C8((TitleColor){...}, ...)`: before, that store was never located, so it was
        left in host order). Text without braces is located as before."""
        order = (0, 1)
        r0 = self.w.range(whole, 0)
        if r0 is not None:
            span = self.in_define(*r0)
            if span is not None and self.body_of(span) == r0:
                order = (1,)        # a macro's whole body: at each use, never in the #define
        for mode in order:
            rw = self.w.range(whole, mode)
            if rw is None or not self.w.enclosed(*rw, literals=literals):
                continue
            if mode == 1 and rw != r0 and not self.whole_expansion(whole):
                continue
            if order == (1,) and self.in_define(*rw):
                continue            # the body of a macro used inside another macro's argument: not editable here
            rs = []
            for p in parts:
                r = self.w.range(p, mode)
                if r is not None and mode == 1 and r != self.w.range(p, 0) and not self.whole_expansion(p):
                    r = None
                rs.append(r)
            if any(r is None or not (rw[0] <= r[0] and r[1] <= rw[1]) or not self.w.enclosed(*r, literals=literals)
                   for r in rs):
                continue
            return rw, rs
        return None

    # ---- types of nodes
    def tyof(self, n: dict) -> Optional[Ty]:
        t = parse_type(_ty(n))
        return self.untypedef(t) if t is not None and t.kind in ("ptr", "arr") else t

    def untypedef(self, t: Ty) -> Ty:
        """clang does not desugar a pointer to a typedef (`D *` where D is a function pointer): the typedef's own
        type there, so a table of pointers is seen as one (4 bytes each in memory)."""
        if t.kind == "base":
            name = base_text(t)
            target = self.typedefs.get(name)
            if target is not None and target.kind != "base":
                return target
            return t
        if t.kind in ("ptr", "arr") and t.inner is not None:
            inner = self.untypedef(t.inner)
            return t if inner is t.inner else Ty(t.kind, inner, t.text)
        return t

    def pointee_spelling(self, n: dict) -> Optional[str]:
        """T in SIM_LDP(T, ..) / SIM_P(T, ..) for an expression of pointer type: its pointee as retail memory holds
        it, spelt with the decomp's names where they can be spelt."""
        d = self.tyof(n)
        if d is None or d.kind != "ptr":
            return None
        rm = r_mem(d.inner)
        if rm != d.inner:
            s = spell(rm)
        else:
            sg = parse_type(_ty(n, True))
            s = spell(sg.inner) if sg is not None and sg.kind == "ptr" else None
            if s is None or "unnamed" in s or "anonymous" in s or "::" in s:
                s = spell(d.inner)
            if "unnamed" in s or "anonymous" in s or "::" in s:
                return self.anon_tag(s)
        return _wrap_type(s)

    def anon_tag(self, s: str) -> Optional[str]:
        """An unnamed struct defined in a member's own declaration in this file gets a tag (record())."""
        m = re.fullmatch(r"(struct|union) \((?:unnamed|anonymous) (?:struct |union )?at (.*):(\d+):(\d+)\)", s.strip())
        if m and m.group(2) == self.main:
            return "%s sim_anon_%s_%s" % (m.group(1), m.group(3), m.group(4))
        return None

    def fn_spelling(self, n: dict) -> Optional[str]:
        s = _ty(n, True)
        if "unnamed" in s or "anonymous" in s:
            s = _ty(n)
        if not s or "unnamed" in s or "anonymous" in s:
            return None
        return _wrap_type(s)

    # ---- loads and stores of an lvalue's text (a range, or a string)
    def _addr(self, n: dict, store: bool) -> str:
        """`&(` and, for a const or volatile object, the cast that drops the qualifier (sim_mem.h takes plain
        pointers: a load or store of the arena is one access whatever the C object's qualifiers)."""
        q = re.search(r"\b(const|volatile)\b", _ty(n) + " " + _ty(n, True))
        return ("(void *)&(" if store else "(const void *)&(") if q else "&("

    def load_parts(self, n: dict, lv) -> Optional[list]:
        t = self.tyof(n)
        k = scalar(t)
        if k is None:
            return None
        if k == "p":
            T = self.pointee_spelling(n)
            if T is None:
                self.problem("pointee type with no name", n)
                T = "void"
            return ["SIM_LDPA(" if n.get("id") in self.pa_loads else "SIM_LDP(", T + ", ", lv, ")"]
        if k == "fp":
            F = self.fn_spelling(n)
            if F is None:
                self.problem("function pointer type with no name", n)
                return None
            return ["SIM_FN(" + F + ", sim_ld32(" + self._addr(n, False), lv, ")))"]
        a = self._addr(n, False)
        v = self._volatile(n)
        if k == "f":
            return [v + "sim_ldf(" + a, lv, "))"]
        if k == "d":
            return [v + "sim_ldd(" + a, lv, "))"]
        size = int(k[1:])
        b = base_text(t)
        if b in EXACT:
            return [v + LOADS[size] + "(" + a, lv, "))"]
        return ["((" + b + ")" + v + LOADS[size] + "(" + a, lv, ")))"]

    def store_parts(self, n: dict, lv, value: list, fn: bool = False) -> Optional[list]:
        k = scalar(self.tyof(n))
        if k is None:
            return None
        if k == "p" and fn:
            # a function's address into a data pointer's place (`void *slot = fn_x`, sel's module handlers at
            # lbl_1_bss_7167C declared void *): the guest word is the function's retail address, as for "fp"
            return ["sim_st32(" + self._addr(n, True), lv, "), SIM_FA("] + value + ["))"]
        if k == "p":
            return ["SIM_STP(", lv, ", "] + value + [")"]
        a = self._addr(n, True)
        if k == "fp":
            return ["sim_st32(" + a, lv, "), SIM_FA("] + value + ["))"]
        v = self._volatile(n)
        if k == "f":
            return [v + "sim_stf(" + a, lv, "), "] + value + [")"]
        if k == "d":
            return [v + "sim_std(" + a, lv, "), "] + value + [")"]
        return [v + STORES[int(k[1:])] + "(" + a, lv, "), "] + value + [")"]

    @staticmethod
    def _volatile(n: dict) -> str:
        """A volatile scalar is a device's register or port (the GX write-gather pipe, the CP, PE, PI and VI
        registers), or memory the decomp marks so MWCC keeps the accesses' order: its loads and stores are spelt
        `vsim_*` (portable.h), plain memory accesses unless a build gives the devices (port/native/gfx:
        PORTABLE_DEVICES, which decides by address)."""
        return "v" if re.search(r"\bvolatile\b", _ty(n) + " " + _ty(n, True)) else ""

    # ---- the walk
    def run(self) -> None:
        self.collect_records(self.tree)
        self.bss_chain_setup()
        if self.bss_place:
            self.g = _ChainGlobals(self.g, self.bss_place)
        for d in self.tree.get("inner", []):
            if d.get("kind") == "TypedefDecl" and d.get("name"):
                tt = parse_type(_ty(d))
                if tt is not None and tt.kind != "base":
                    self.typedefs[d["name"]] = tt
        self.bss_locals_emit()
        stack = [self.tree]
        while stack:
            x = stack.pop()
            if x.get("kind") == "VarDecl" and x.get("init") and (x.get("storageClass") in ("static", "extern", None)) \
                    and self.g.place(x.get("name", "")) is None and x.get("_global", True):
                self.host_globals.add(x.get("name"))
                self.host_global_decls[x.get("name")] = x
            if x.get("kind") != "FunctionDecl":
                stack.extend(_kids(x))
        self.arena_host_scan()
        for d in self.tree.get("inner", []):
            if d.get("kind") == "VarDecl" and not self.in_main(d) and d.get("name"):
                pl = self.g.place(d["name"])
                dt = self.tyof(d)
                if pl is not None and dt is not None:
                    t = parse_type(_ty(d, True))
                    sp = spell(r_mem(dt)) if r_mem(dt) != dt or t is None else spell(t)
                    if "unnamed" not in sp and "::" not in sp:
                        self.header_places[d["name"]] = pl.format(T=_wrap_type(sp))
        for d in self.tree.get("inner", []):
            self.top(d)
        self.flush_globals()

    def collect_records(self, n) -> None:
        stack = [n]
        by_id: Dict[str, List[dict]] = {}
        typedefs: List[dict] = []
        while stack:
            x = stack.pop()
            if not isinstance(x, dict):
                continue
            if x.get("kind") == "TypedefDecl":
                typedefs.append(x)
            if x.get("kind") == "RecordDecl" and x.get("completeDefinition"):
                by_id[x.get("id")] = [c for c in _kids(x) if c.get("kind") == "FieldDecl"]
                fields = [c for c in _kids(x) if c.get("kind") == "FieldDecl"]
                loc = x.get("loc") or {}
                f = loc.get("_f") or (loc.get("spellingLoc") or {}).get("_f")
                off = loc.get("offset", (loc.get("spellingLoc") or {}).get("offset"))
                if x.get("name"):
                    self.records[x.get("tagUsed", "struct") + " " + x["name"]] = fields
                self.records["@%s:%s" % (f, off)] = fields
                self.plan_bitfields(x, fields)
            stack.extend(_kids(x))
        # `typedef struct { ... } V;`: clang names the unnamed record by the typedef for linkage (its type is
        # `struct V`, the RecordDecl has no name), so a use's type `V` reaches the record only through the typedef's
        # owned tag (fn_1_D4FFC's `Vec3_D4FFC ref = {0.0f, 1.0f, 0.0f}` was left in host order: read back as zeros)
        for x in typedefs:
            for c in _kids(x):
                own = (c.get("ownedTagDecl") or {}).get("id") if isinstance(c, dict) else None
                if own in by_id and x.get("name"):
                    self.records.setdefault(x["name"], by_id[own])
                    qt = (x.get("type") or {}).get("qualType") or ""
                    if re.fullmatch(r"(struct|union) \w+", qt):
                        self.records.setdefault(qt, by_id[own])

    def by_value_record(self, ty: str) -> bool:
        """A struct or union by value: is_record's spelling and a record this unit defines (a typedef of an unnamed
        enum keeps its name too, `GXTexFmt`, and is an integer)."""
        return is_record(ty) and self.record_fields(ty) is not None

    def record_fields(self, ty: str) -> Optional[List[dict]]:
        t = parse_type(ty)
        if t is None or t.kind != "base":
            return None
        b = base_text(t)
        if b in self.records:
            return self.records[b]
        m = re.search(r"\((?:unnamed|anonymous) (?:struct |union )?at (.*):(\d+):(\d+)\)", b)
        if m:
            path, line, col = m.group(1), int(m.group(2)), int(m.group(3))
            try:
                src = self.text if path == self.main else open(path).read()
            except OSError:
                return None
            lines = src.split("\n")
            off = sum(len(x) + 1 for x in lines[:line - 1]) + col - 1
            for key in ("@%s:%s" % (path, off),):
                if key in self.records:
                    return self.records[key]
        return None

    def in_main(self, n: dict) -> bool:
        loc = n.get("loc") or {}
        f = loc.get("_f") or (loc.get("expansionLoc") or {}).get("_f") or (loc.get("spellingLoc") or {}).get("_f")
        return f == self.main

    def top(self, d: dict) -> None:
        k = d.get("kind")
        if k == "VarDecl":
            if self.in_main(d):
                self.global_decl([d])
        elif k == "RecordDecl":
            if self.in_main(d) or self._any_main(d):
                self.record(d)
        elif k == "TypedefDecl":
            for c in _kids(d):
                pass
            t = parse_type(_ty(d))
            if t is not None and self.in_main(d) and r_host(t) != t and t.kind == "ptr":
                self.problem("typedef of a pointer to a pointer", d)
        elif k == "FunctionDecl":
            body = [c for c in _kids(d) if c.get("kind") == "CompoundStmt"]
            if not body and self.in_main(d):
                self.proto(d)
            if not body or not self.in_main(d):
                return
            self.function(d, body[0])

    def return_host(self, d: dict, write: bool = True) -> Optional[str]:
        """A function returning a pointer to a pointer (`AvlineHandler *f(..)`, `T **f(..)`) returns the host
        pointer to a table in memory, whose entries are 4-byte guest addresses: its return type is written
        `sim_ptr32 *` as its parameters' are (r_host). Kept as the decomp's, the caller's `f(..)[k]` stepped 8 bytes
        a row through a table of 4 (fn_1_58994_array_read: the effects manager called kind 37's handler from row
        74, a memory fault after the race in a 30-racer practice). A definition's is written here; a prototype's
        spelling is returned for width_edits, where the definition's own return type decides (fn_1_4630, declared
        `void **` in burner.c, is defined `u32`: the width rule's `uint32_t` stays)."""
        r = self.w.range(d, 0)
        loc = d.get("loc") or {}
        if r is None or loc.get("_f") != self.main or "offset" not in loc or not self.in_main(d):
            return None
        head = self.text[r[0]:loc["offset"]]
        if "(" in head or "typeof" in head or "[" in head:
            return None
        sp = signatures_split(_ty(d))
        t = parse_type(sp[0]) if sp else None
        if t is None or t.kind != "ptr":
            return None
        t = self.untypedef(t)
        if r_host(t) == t:
            return None
        m = re.match(r"((?:extern|static|inline|__inline)\s+)*", head)
        s = spell(r_host(t))
        s = s if s.endswith("*") else s + " "
        if write:
            self.edit(r[0] + m.end(), loc["offset"], [s], "mem-decl", 5)
        return s

    def proto(self, d: dict) -> None:
        """A declaration of a function: where its return type and its parameters are written (signatures)."""
        host_ret = self.return_host(d, write=False)
        r = self.w.range(d, 0)
        loc = d.get("loc") or {}
        if r is None or loc.get("_f") != self.main or "offset" not in loc:
            return
        head = self.text[r[0]:loc["offset"]]
        m = re.match(r"((?:extern|static|inline|__inline)\s+)*", head)
        ret = (r[0] + m.end(), loc["offset"]) if "(" not in head else None
        if "typeof" in head and "(" in head and "unnamed" not in _ty(d):
            # `__typeof__(global) f(void)`: the global is a place now; the function keeps the decomp's type
            ft = parse_type(_ty(d))
            g = re.match(r"(?:__)?typeof(?:__)?\s*\((\w+)\)", _ty(d))
            if g:       # clang leaves `typeof (g) (void)` sugared: the global's own declared type
                vt = next((_ty(v) for v in _kids(self.tree) if v.get("kind") == "VarDecl"
                           and v.get("name") == g.group(1)), None)
                ft = Ty("fn", parse_type(vt), "") if vt else None
            q = re.search(r"__typeof__\s*\(", head)
            if ft is not None and ft.kind == "fn" and ft.inner is not None and q and head.rstrip().endswith(")") \
                    and "*" not in head[q.end():]:
                self.edit(r[0] + q.start(), r[0] + len(head.rstrip()), [spell(r_host(ft.inner))], "mem-decl", 5)
        params = []
        for c in _kids(d):
            if c.get("kind") == "ParmVarDecl":
                pr = self.w.range(c, 0)
                params.append([pr, c.get("name", ""), _ty(c), self.by_value_record(_ty(c))])
                # a pointer to a pointer is the definition's `sim_ptr32 *` (function()): the prototype says the same
                # (fn_80042228's own prototype above its definition conflicted)
                t = self.tyof(c)
                if t is not None and self.in_main(c) and c.get("name") and r_host(t) != t and "typeof" not in _ty(c, True):
                    self.respell([c], [r_host(t)], "mem-decl")
        # the return type with its typedefs spelt out (clang desugars a function's type only at its top: `s32 (void)`)
        if not hasattr(self, "base_typedefs"):
            self.base_typedefs = {x["name"]: _ty(x) for x in self.tree.get("inner", [])
                                  if x.get("kind") == "TypedefDecl" and x.get("name")}
        sp = signatures_split(_ty(d))
        rt = sp[0] if sp else ""
        for _ in range(6):
            q = parse_type(rt)
            if q is None or q.kind != "base" or base_text(q) not in self.base_typedefs:
                break
            rt = self.base_typedefs[base_text(q)]
        self.protos.append([d.get("name", ""), ret, params, _ty(d), rt, host_ret])

    def arena_host_scan(self) -> None:
        """THE COUSIN (pin5), fixed as pin4 fixed the function statics: an initialised CONST host global (no place in
        the arena, defined here) whose bytes reach memory (copied whole into a record, its address passed, stored or
        used to initialise a pointer: the rule reads memory through such a pointer and a record copy is a byte copy)
        and whose constants read differently in the two byte orders leaves host order: its initialiser is written
        as the arena-order constants (static_init: bswap16/32/64, floats by bit cast; still const, still .rodata)
        and every read of it in the unit is a memory read (it leaves self.host_globals). Found: effect_car's
        `fzgx_pool_dir_init` / `ofs_init` / `offset_init` {0, 0.1f, 1.5f} copied whole into a local the effect
        reads with sim_ldf (0.1f read as 0xCDCCCC3D). A pointer, a bitfield or a writable object stays host (a row)."""
        if not self.host_globals:
            return
        found: set = set()
        stack = [d for d in self.tree.get("inner", []) if d.get("kind") == "FunctionDecl" and self.in_main(d)]
        while stack:
            x = stack.pop()
            if not isinstance(x, dict):
                continue
            k = x.get("kind")
            kids = _kids(x)
            cand = []
            if k == "BinaryOperator" and x.get("opcode") == "=" and len(kids) == 2:
                tl = self.tyof(kids[0])
                if (tl is not None and scalar(tl) is None and is_record(_ty(kids[0]))) or scalar(tl) == "p":
                    cand.append(kids[1])
            elif k == "VarDecl" and x.get("init") and kids and x.get("storageClass") != "static":
                tl = self.tyof(x)
                if _strip(kids[-1]).get("kind") != "InitListExpr" and \
                        ((tl is not None and scalar(tl) is None) or scalar(tl) == "p"):
                    cand.append(kids[-1])
            elif k == "CallExpr" and kids:
                cand.extend(kids[1:])
            for c in cand:
                n = self.host_root(c)
                if n is not None:
                    found.add(n)
            stack.extend(kids)
        for n in sorted(found):
            d = self.host_global_decls.get(n)
            if d is None or not _kids(d):
                continue
            t = _ty(d, True).strip()
            if not (t.endswith("const") or (t.startswith("const ") and "*" not in t)):
                continue
            if self.host_bytes_verdict(n) != "bytes differ by order":
                continue
            ini = _kids(d)[-1]
            edits: List[tuple] = []
            ok = self.static_list(_strip(ini), edits) if _strip(ini).get("kind") == "InitListExpr" \
                else self.static_elem(ini, edits)
            if not ok:
                continue
            self.arena_host.add(n)
            self.host_globals.discard(n)

    def host_root(self, x: dict) -> Optional[str]:
        """The initialised host global (self.host_globals: a file-scope object with no place in the arena, defined
        here with an initialiser, so in HOST byte order) an expression's value is made from, through casts, `&`,
        `*`, `.member`, `[i]` and pointer arithmetic: its name, or None."""
        while x:
            x = _strip(x)
            k = x.get("kind")
            kids = _kids(x)
            if k in ("ImplicitCastExpr", "CStyleCastExpr") and kids:
                x = kids[0]
            elif k == "UnaryOperator" and x.get("opcode") in ("&", "*") and kids:
                x = kids[0]
            elif k == "MemberExpr" and not x.get("isArrow") and kids:
                x = kids[0]
            elif k == "ArraySubscriptExpr" and kids:
                x = kids[0]
            elif k == "BinaryOperator" and x.get("opcode") in ("+", "-") and len(kids) == 2 and self._is_pointer(kids[0]):
                x = kids[0]
            else:
                break
        if x and x.get("kind") == "DeclRefExpr" and (x.get("referencedDecl") or {}).get("name") in self.host_globals:
            return x["referencedDecl"]["name"]
        return None

    def host_escape(self, how: str, x: dict, at: dict) -> None:
        """THE COUSIN (pin5): an initialised host object (host order) whose bytes reach memory, or whose address
        becomes a pointer value the rule may read as memory: one row each in tables/memory-problems.tsv, by how it
        leaves (a whole-record copy into memory; its address as an argument, a store or an initialiser). A report
        only: no edit."""
        name = self.host_root(x)
        if name is None:
            return
        t = self.tyof(x)
        v = self.host_bytes_verdict(name)
        if how.startswith("copy") or (t is not None and scalar(t) is None and is_record(_ty(x))):
            self.problem("an initialised host object copied whole into memory (" + how + "; " + v + ")", at)
        elif t is not None and scalar(t) == "p":
            self.problem("an initialised host object's address as a pointer value (" + how + "; " + v + ")", at)

    def host_bytes_verdict(self, name: str) -> str:
        """Whether an initialised host object's bytes differ between host and arena order, from its initialiser's
        own constants and their types' widths: "bytes differ by order" (some scalar is not the same read either
        way), "same bytes either order" (zeros, all-ones, chars, strings), or "initialiser not evaluated"."""
        d = self.host_global_decls.get(name)
        if d is None or not _kids(d):
            return "initialiser not evaluated"
        import struct as _st
        differ = False
        stack = [(_kids(d)[-1], "")]
        while stack:
            n, ctx = stack.pop()
            n = _strip(n)
            k = n.get("kind")
            if k in ("InitListExpr", "ImplicitCastExpr", "CStyleCastExpr", "ParenExpr", "ImplicitValueInitExpr",
                     "ConstantExpr"):
                if k == "ImplicitValueInitExpr":
                    continue
                if k in ("ImplicitCastExpr", "CStyleCastExpr"):
                    # the element's own type (a u8 table of int literals is one byte an element)
                    ctx = ((n.get("type") or {}).get("desugaredQualType") or (n.get("type") or {}).get("qualType") or "")
                stack.extend((c, ctx if k != "InitListExpr" else "") for c in _kids(n))
                continue
            if k == "StringLiteral":
                continue
            if k == "UnaryOperator" and n.get("opcode") in ("-", "+", "~") and _kids(n):
                c = _strip(_kids(n)[0])
                if c.get("kind") not in ("IntegerLiteral", "FloatingLiteral"):
                    return "initialiser not evaluated"
                neg = n.get("opcode") == "-"; inv = n.get("opcode") == "~"
                n = dict(c); n["_neg"] = neg; n["_inv"] = inv
                k = c.get("kind")
            qt = ctx or ((n.get("type") or {}).get("desugaredQualType") or (n.get("type") or {}).get("qualType") or "")
            if "*" in qt:
                return "initialiser not evaluated"
            if k == "IntegerLiteral":
                try:
                    val = int(n.get("value", "0"))
                except ValueError:
                    return "initialiser not evaluated"
                if n.get("_neg"): val = -val
                if n.get("_inv"): val = ~val
                w = 8 if "long long" in qt else 1 if "char" in qt else 2 if "short" in qt else 4
                b = (val & ((1 << (8 * w)) - 1)).to_bytes(w, "big")
            elif k == "FloatingLiteral":
                try:
                    val = float(n.get("value", "0"))
                except ValueError:
                    return "initialiser not evaluated"
                if n.get("_neg"): val = -val
                b = _st.pack(">d" if "double" in qt else ">f", val) if ("float" in qt or "double" in qt) else \
                    (int(val) & 0xFFFFFFFF).to_bytes(1 if "char" in qt else 2 if "short" in qt else 4, "big")
            else:
                return "initialiser not evaluated"
            # the literal's own width: a cast to a narrower element (u8 table of int literals) is safe either way
            if b != b[::-1]:
                differ = True
        return "bytes differ by order" if differ else "same bytes either order"

    def call_use(self, n: dict, args: List[dict], unused: bool) -> dict:
        """What the caller does with a call's result (`use`: unused, return: returned as it is, used: read), and
        which arguments are a float promoted to double (`promo`: through `f()` or `...`, clang's FloatingCast of a
        float), for calltypes.py"""
        promo = []
        for a in args:
            x = a
            while x.get("kind") == "ParenExpr" and _kids(x):
                x = _kids(x)[0]
            k = _kids(x)
            promo.append(x.get("kind") == "ImplicitCastExpr" and x.get("castKind") == "FloatingCast" and bool(k)
                         and _ty(x) == "double" and _ty(k[0]) == "float")
        use = "unused" if unused else "return" if id(n) in self.returned else "used"
        return {"use": use, "promo": promo, "decl": self.decl_view(n)}

    def decl_view(self, n: dict) -> dict:
        """The declaration a call sees (calltypes.py: what the signature rule makes of it): `where` main (the unit's
        own text, where proto() records it and width_edits rewrites it), header, implicit or none; `ret`: its
        result type is where proto() locates it; `nfixed`: its prototyped parameters (-1: no prototype)."""
        c = _kids(n)[0] if _kids(n) else {}
        while c.get("kind") in ("ImplicitCastExpr", "ParenExpr") and _kids(c):
            c = _kids(c)[0]
        ref = c.get("referencedDecl") or {}
        if not hasattr(self, "_fdecls"):
            self._fdecls = {}
            stack = [self.tree]
            while stack:
                x = stack.pop()
                if x.get("kind") == "FunctionDecl" and x.get("id"):
                    self._fdecls[x["id"]] = x
                stack.extend(_kids(x))
        d = self._fdecls.get(ref.get("id"))
        sp = signatures_split(_ty(c)) if c else None
        out = {"where": "none", "ret": False, "nfixed": -1}
        if sp is not None:
            ps = [p for p in sp[1] if p != "..."]
            out["nfixed"] = len(ps) if (sp[1] or re.search(r"\(void\)$", _ty(c))) else -1
        if d is None:
            # clang's JSON leaves out the declaration a call to an undeclared function makes (`int f()`, C89's
            # implicit declaration): the reference names it, the tree has no such node
            if _ty(c) == "int ()":
                out["where"] = "implicit"
            return out
        if d.get("isImplicit"):
            out["where"] = "implicit"
            return out
        loc = d.get("loc") or {}
        if loc.get("_f") != self.main or "offset" not in loc:
            out["where"] = "header"
            out["ret"] = True
            return out
        out["where"] = "main"
        r = self.w.range(d, 0)
        out["ret"] = r is not None and "(" not in self.text[r[0]:loc["offset"]]
        return out

    def call(self, n: dict, kids: List[dict], unused: bool = False) -> None:
        for a in kids[1:]:
            self.host_escape("a call's argument", a, n)
        c = kids[0]
        while c.get("kind") in ("ImplicitCastExpr", "ParenExpr") and _kids(c):
            c = _kids(c)[0]
        ref = c.get("referencedDecl") or {}
        if c.get("kind") != "DeclRefExpr" or ref.get("kind") != "FunctionDecl":
            self.indirect_call(n, kids)
            return
        args = kids[1:]
        # (the type passes read the decomp's names: the matrix library's are renamed ppc_mtx_* by the text pass)
        s1 = next((k for k in (ref.get("name", ""), "ppc_mtx_" + ref.get("name", "")) if k in STAGE1_POINTERS), None)
        if s1:
            self.stage1_call(n, s1, args)
        # a compound literal passed by value is an argument as any other (fn_10_261E4's `(Color){...}`: before, a
        # call with one was never recorded, so the signature pass left it as written)
        rr = self.ranges(n, args, literals=True)
        if rr is None:
            return
        self.calls.append([ref.get("name", ""), rr[0], rr[1], [_ty(a) for a in args], _ty(n),
                           self.pointee_spelling(n) if scalar(self.tyof(n)) == "p" else None,
                           [self.is_function(a) for a in args], [self.by_value_record(_ty(a)) for a in args],
                           self.call_ctx, self.call_use(n, args, unused)])

    def is_function(self, x: dict) -> bool:
        """`x` is a function under its casts: `fn`, `(void *)fn`, `(u32)fn` (class 2 of the native program: a code
        address is the function's retail address, SIM_FA, whatever type the decomp's C gives it on the way)."""
        while x:
            if x.get("kind") == "DeclRefExpr" and (x.get("referencedDecl") or {}).get("kind") == "FunctionDecl":
                return True
            t = self.tyof(x)
            if t is not None and (t.kind == "fn" or scalar(t) == "fp"):
                return True
            if x.get("kind") not in ("ImplicitCastExpr", "CStyleCastExpr", "ParenExpr") or not _kids(x):
                return False
            x = _kids(x)[0]
        return False

    def stage1_call(self, n: dict, name: str, args: List[dict]) -> None:
        """A call of a function stage 1 writes (stage1-pointers.tsv): where its parameter is a pointer and the
        decomp passes an address held in an integer, `(u32)p` passes p and an integer x passes SIM_P(void, x)."""
        for i in STAGE1_POINTERS[name]:
            if i >= len(args):
                continue
            if self._is_pointer(args[i]) and (name.startswith("ppc_mtx_") or name in STAGE1_FUNCTIONS):
                # stage 1 reads its pointers itself (host C, no check of its own): the argument's value through
                # mem-null, as a read here would be (fn_1_5448C's `ppc_mtx_lbl_8006E1B0(arg, ..)` with arg NULL + 8)
                self.wrap_root(self._ptr_root(args[i]))
            x = _strip(args[i])
            while x.get("kind") == "ImplicitCastExpr" and x.get("castKind") in ("IntegralCast", "NoOp") and _kids(x):
                x = _strip(_kids(x)[0])
            t = self.tyof(x)
            if x.get("kind") in ("CStyleCastExpr", "ImplicitCastExpr") and x.get("castKind") == "PointerToIntegral":
                self.pass_pointer.add(x.get("id"))
                if (name.startswith("ppc_mtx_") or name in STAGE1_FUNCTIONS) and _kids(x):
                    self.wrap_root(self._ptr_root(_kids(x)[0]))
            elif t is not None and t.kind == "base" and scalar(t) in ("i4", "i2", "i1"):
                rr = self.ranges(n, [args[i]])
                if rr is None:
                    self.problem("stage 1 call with an address argument not located", n)
                    continue
                _, (ra,) = rr
                self.edit(ra[0], ra[1], ["SIM_P(void, ", ra, ")"], "mem-call", 4)

    def indirect_call(self, n: dict, kids: List[dict]) -> None:
        """A call through a function pointer whose type takes a 32-bit integer where the call passes `(u32)p`: the
        functions such a pointer reaches (tasks, callbacks, hooks) take the pointer, and C values are host pointers.
        The pointer is passed as it is, through the same type with `void *` in that place (class mem-call)."""
        ct = self.tyof(kids[0])
        if ct is None or ct.kind != "ptr" or ct.inner is None or ct.inner.kind != "fn":
            return
        params = _split_params(ct.inner.text)
        hits = []
        for i, a in enumerate(kids[1:]):
            x = _strip(a)
            if x.get("kind") != "CStyleCastExpr" or x.get("castKind") != "PointerToIntegral" or i >= len(params):
                continue
            t = self.tyof(x)
            if t is None or t.kind != "base" or base_text(t) not in ("unsigned int", "int"):
                continue
            hits.append((i, x))
        if not hits:
            return
        rr = self.ranges(n, [kids[0]])
        if rr is None:
            self.problem("indirect call with an address argument not located", n)
            return
        for i, x in hits:
            params[i] = "void *"
            self.pass_pointer.add(x.get("id"))
        F = spell(Ty("ptr", Ty("fn", ct.inner.inner, ", ".join(params))))
        _, (rc,) = rr
        self.edit(rc[0], rc[1], ["((" + F + ")(", rc, "))"], "mem-call", 7)

    def _any_main(self, d: dict) -> bool:
        return any(self.in_main(c) for c in _kids(d) if c.get("kind") == "FieldDecl")

    # ---- declarations
    def declarator_end(self, d: dict) -> Optional[int]:
        """Offset after a declaration's declarator (before ` = init` or the bitfield's `: width`)."""
        r = self.w.range(d, 0)
        loc = d.get("loc") or {}
        if r is None or loc.get("_f") != self.main or "offset" not in loc:
            return None
        if d.get("init") or d.get("isBitfield"):
            i = loc["offset"] + len(d.get("name", ""))
            depth = 0
            while i < r[1]:
                c = self.text[i]
                if c in "([":
                    depth += 1
                elif c in ")]":
                    depth -= 1
                elif depth == 0 and c in "=:":
                    j = i
                    while j > 0 and self.text[j - 1] in " \t":
                        j -= 1
                    return j
                i += 1
            return None
        return r[1]

    def respell(self, decls: List[dict], new_types: List[Optional[Ty]], cls: str) -> bool:
        """Rewrite the declarators of one declaration (several declarators share their type's text) with new
        types: each declaration becomes `T name` again, joined by `; ` when they no longer share a type."""
        r0 = self.w.range(decls[0], 0)
        if r0 is None:
            self.problem("declaration not in the file's text", decls[0])
            return False
        start = r0[0]
        ends = [self.declarator_end(d) for d in decls]
        if None in ends:
            self.problem("declarator not found", decls[0])
            return False
        if len(decls) == 1:
            t = new_types[0]
            self.edit(start, ends[0], [spell(t, decls[0]["name"])], cls, 5)
            return True
        # several declarators: each written out as its own declaration; the text between a declarator and the
        # comma after it (an initialiser) is kept
        out: list = []
        for i, (d, t, e) in enumerate(zip(decls, new_types, ends)):
            if t is None:
                t = parse_type(_ty(d, True))
                if t is None or "unnamed" in _ty(d, True) or "anonymous" in _ty(d, True):
                    self.problem("declarator list with an unnamed type", d)
                    return False
            out.append(spell(t, d["name"]))
            if i + 1 < len(decls):
                j = self._comma_after(e)
                if j is None:
                    self.problem("declarator list", d)
                    return False
                out += [(e, j), "; "]
        self.edit(start, ends[-1], out, cls, 5)
        return True

    def _comma_after(self, i: int) -> Optional[int]:
        depth = 0
        while i < len(self.text):
            c = self.text[i]
            if c in "([{":
                depth += 1
            elif c in ")]}":
                depth -= 1
            elif c == "," and depth == 0:
                return i
            elif c == ";" and depth == 0:
                return None
            i += 1
        return None

    def record(self, d: dict) -> None:
        fields = [c for c in _kids(d) if c.get("kind") == "FieldDecl" and self.in_main(c)]
        for c in _kids(d):
            if c.get("kind") == "RecordDecl":
                self.record(c)
        groups: Dict[int, List[dict]] = {}
        for f in fields:
            r = self.w.range(f, 0)
            if r is None:
                self.problem("member not in the file's text", f)
                continue
            groups.setdefault(r[0], []).append(f)
        nested = {}
        for c in _kids(d):
            if c.get("kind") == "RecordDecl":
                r = self.w.range(c, 0)
                if r is not None:
                    nested[r[0]] = (c, r)
        for start, fs in sorted(groups.items()):
            if any(f.get("isBitfield") for f in fs):
                continue
            t = self.tyof(fs[0])
            if len(fs) == 1 and t is not None and t.kind == "ptr" and start in nested and t.inner.kind == "base" \
                    and self.anon_tag(t.inner.text):
                # `struct { ... } *p;`: the struct is named so its uses can name it, the member is 4 bytes
                c, r = nested[start]
                tag = self.anon_tag(t.inner.text).split()[1]
                kw = re.match(r"(struct|union)\b", self.text[r[0]:])
                de = self.declarator_end(fs[0])
                if kw and de is not None:
                    self.edit(r[0] + kw.end(), r[0] + kw.end(), [" " + tag], "mem-decl", 5)
                    self.edit(r[1], de, ["; sim_ptr32 " + fs[0]["name"]], "mem-decl", 5)
                    continue
            news = []
            change = False
            for f in fs:
                t = self.tyof(f)
                nt = r_mem(t) if t is not None else None
                if t is not None and nt != t:
                    news.append(nt)
                    change = True
                else:
                    news.append(None)
                    if t is None and re.search(r"\*", _ty(f)):
                        self.problem("member type not parsed", f)
            if change:
                self.respell(fs, news, "mem-decl")
        if d.get("id") in self.bitruns:
            self.rewrite_bitfields(d)

    # ---- bitfields: MWCC allocates from the most significant bit of a unit of the declared type
    def plan_bitfields(self, rec: dict, fields: List[dict]) -> None:
        runs: List[List[dict]] = []
        cur: List[dict] = []
        for f in fields:
            if f.get("isBitfield"):
                cur.append(f)
            elif cur:
                runs.append(cur)
                cur = []
        if cur:
            runs.append(cur)
        plans = []
        for run in runs:
            # units of 32 bits (the decomp's bitfields are of 32-bit types); a field that does not fit opens a unit
            pos = unit = 0
            members = []
            ok = True
            size = None
            for f in run:
                width = self._bit_width(f)
                t = self.tyof(f)
                b = base_text(t) if t is not None and t.kind == "base" else "?"
                sz = 4 if b.startswith("enum ") else INT_SIZE.get(b)
                if width is None or sz not in (1, 2, 4) or (size is not None and sz != size):
                    ok = False      # a run of one declared size only (MWCC's units of mixed sizes are not modelled)
                    break
                size = sz
                if width == 0 or pos + width > 8 * size:
                    unit, pos = (unit + 1, 0) if pos else (unit, pos)
                if width == 0:
                    continue
                members.append((f, unit, pos, width, not b.startswith("unsigned") and b != "_Bool", size))
                pos += width
            if not ok or not members:
                plans.append((run, None))
                continue
            base = "_bf_" + (next((f["name"] for f in run if f.get("name")), "x"))
            names_ = ["%s_%d" % (base, u) for u in range(members[-1][1] + 1)]
            for f, u, msb, width, signed, size in members:
                self.bitfields[f["id"]] = {"unit": names_[u], "msb": msb, "width": width, "signed": signed,
                                           "bytes": size}
            plans.append((run, [("uint%d_t " % (8 * size)) + n for n in names_]))
        if plans:
            self.bitruns[rec["id"]] = plans

    def rewrite_bitfields(self, rec: dict) -> None:
        for run, names_ in self.bitruns.get(rec["id"], []):
            if names_ is None:
                self.problem("bitfield not of a 32-bit type", run[0])
                continue
            first = self.w.range(run[0], 0)
            last = self.w.range(run[-1], 0)
            if first is None or last is None:
                self.problem("bitfield not in the file's text", run[0])
                continue
            end = self.text.find(";", last[1])
            self.edit(first[0], end, ["; ".join(names_)], "mem-bitfield", 5)

    def _bit_width(self, f: dict) -> Optional[int]:
        for c in _kids(f):
            v = c
            while v.get("kind") in ("ConstantExpr", "ImplicitCastExpr", "ParenExpr") and _kids(v):
                if v.get("kind") == "ConstantExpr" and "value" in v:
                    return int(v["value"])
                v = _kids(v)[0]
            if v.get("kind") == "IntegerLiteral":
                return int(v["value"])
        return None

    # ---- globals
    def host_object_mark(self, d: dict) -> None:
        """a host object (a global with no place in the arena, or a function's static) is the running instance's:
        SIM_HOST_OBJ (sim_inst.h) makes it thread-local in the race's host state, at every declaration of it, so an
        instance can run on a thread of its own (~/projects/inst-threads/DESIGN.md, piece A2). A const one is not
        written: left as it is."""
        t = _ty(d, True).strip()
        if t.endswith("const") or (t.startswith("const ") and "*" not in t):
            return
        r = self.decl_range(d)
        if r is None:
            return
        self.edit(r[0], r[0], ["SIM_HOST_OBJ "], "host-object", 5)

    # ---- a unit's .bss / .sbss definitions, placed by the split's own section layout
    _PLACE_RE = re.compile(r"^SIM_(?:G\(\{T\}, 0x([0-9A-Fa-f]+)\)|REL\(\{T\}, (\d+), 0x([0-9A-Fa-f]+)\)"
                           r"|RELM\(\{T\}, (\d+), (\d+), 0x([0-9A-Fa-f]+)\))$")

    @staticmethod
    def _zero_init(d: dict) -> bool:
        """No initialiser, or one that is 0 / 0.0 / NULL: MWCC puts the object in .bss (.sbss), not .data."""
        if not d.get("init"):
            return True
        ks = [k for k in _kids(d) if not k.get("kind", "").endswith("Attr")]
        if not ks:
            return False
        n = ks[-1]
        while n.get("kind") in ("ParenExpr", "ImplicitCastExpr", "CStyleCastExpr", "ConstantExpr") and _kids(n):
            n = _kids(n)[0]
        if n.get("kind") == "IntegerLiteral":
            return str(n.get("value")) == "0"
        if n.get("kind") == "FloatingLiteral":
            try:
                return float(n.get("value")) == 0.0
            except (TypeError, ValueError):
                return False
        return False

    def bss_candidates(self):
        """The unit's own file-scope definitions that MWCC puts in .bss / .sbss (zero-initialised, not const, not an
        absolute `T x : ADDR;`), in the order the unit defines them; each (decl, its place or None)."""
        out, seen = [], set()
        for d in self.tree.get("inner", []):
            name = d.get("name")
            if d.get("kind") != "VarDecl" or not name or not self.in_main(d) or name in seen:
                continue
            if d.get("storageClass") == "extern" or not self._zero_init(d):
                continue
            t = _ty(d, True).strip()
            if t.endswith("const") or (t.startswith("const ") and "*" not in t):
                continue
            if name in self.g.absolute or name in self.g.absolute_any:
                continue
            r = self.decl_range(d)
            if r is not None:
                semi = self.text.find(";", r[0])
                if semi >= 0 and re.search(r"\]?\s*:\s*(0x[0-9A-Fa-f]+|FZGX_ADDR_\w+)\s*$", self.text[r[0]:semi]):
                    continue      # MWCC's absolute `T x[N] : ADDR;` (a device's registers): never in .bss
            seen.add(name)
            out.append((d, self.g.place(name)))
        return out

    def bss_chain_setup(self) -> None:
        """THE RULE (2026-11-22, pin2; main: "Game state lives in the arena"): every zero-initialised definition of a
        unit whose split entry has a .bss / .sbss range is in the arena, labelled or not: MWCC lays a unit's .bss
        (and, in main.dol, its .sbss: objects of at most 8 bytes, -sdata 8) out in the order the unit defines its
        objects, each at its type's alignment (4 at least for an object of 4 bytes or more), from the range's start. The offsets are the C compiler's own
        (sizeof / _Alignof of the retail memory type, enum constants chained definition by definition), never a
        table; the layout proves itself at compile time (_Static_assert): a labelled definition lands on its
        label, every referenced one on one of the split's labels in its section, and the chain ends inside the
        range. A unit without an unlabelled definition is left as it was."""
        unit = self.g.bss_units.get(self.rel) if self.rel else None
        if unit is None:
            return
        number, secs, labels = unit
        cands = self.bss_candidates()
        locs = self.bss_local_candidates()
        if locs:
            # a function's statics follow the file's objects (retail: GXInit.c's four at its .sbss 0, 8, 0x10, 0x14):
            # their chain is written before the function, so every file object must be declared before it
            starts = [(self.decl_range(d) or (1 << 60,))[0] for d, _ in cands]
            first = (self.w.range(locs[0][0], 0) or (-1,))[0]
            if first < 0 or any(x >= first for x in starts):
                self.problem("a function's static before the unit's last .bss object: its statics stay host objects")
                locs = []
        if not any(pl is None for _, pl in cands) and not locs:
            return
        dual = number == 0 and ".sbss" in secs and ".bss" in secs
        prev = None
        members = []
        for d, pl in cands:
            name = d["name"]
            anchor = None
            if pl is not None:
                m = self._PLACE_RE.match(pl)
                if m is None:
                    continue
                if m.group(1) is not None:
                    k, off = None, int(m.group(1), 16)
                    hit = [(sec, off - lo) for sec, (_, lo, hi) in secs.items() if number == 0 and lo <= off < hi]
                else:
                    k = int(m.group(2) or m.group(5))
                    off = int(m.group(3) or m.group(6), 16)
                    mod = 1 if m.group(2) is not None else int(m.group(4))
                    hit = [(sec, off - lo) for sec, (kk, lo, hi) in secs.items() if mod == number and kk == k and lo <= off < hi]
                if not hit:
                    continue          # labelled, and not in this unit's ranges: not part of its layout
                anchor = hit[0]
            attrs = [k for k in _kids(d) if k.get("kind", "").endswith("Attr")]
            if attrs:
                self.problem("a .bss definition with an attribute: the unit's layout is not chained", d)
                self.bss_chain.clear()
                self.bss_place.clear()
                return
            members.append((name, anchor))
        local_of = {}
        for fd, d, st, uname in locs:
            members.append((uname, None))
            local_of[uname] = d["name"]
        if not any(a is None for _, a in members):
            return
        self.bss_locals = locs
        self.bss_local_ids = {d["id"] for _, d, _, _ in locs}
        for i, (name, anchor) in enumerate(members):
            T = "@T@"
            # MWCC aligns an object of 4 bytes or more to 4 at least (VI.c: u16 regs[59] at .bss 0x0, shdwRegs at 0x78)
            A = "(int)(sizeof(%s) >= 4 && _Alignof(%s) < 4 ? 4 : _Alignof(%s))" % (T, T, T)
            Z = "(int)sizeof(%s)" % T
            up = lambda e: "((%s + %s - 1) / %s * %s)" % (e, A, A, A)
            pe = ("portable_be_" + prev) if prev else "0"
            ps = ("portable_se_" + prev) if prev else "0"
            parts = []
            if dual:
                parts.append("enum { portable_bs_%s = %s <= 8, portable_bo_%s = portable_bs_%s ? %s : %s, "
                             "portable_se_%s = portable_bs_%s ? portable_bo_%s + %s : %s, "
                             "portable_be_%s = portable_bs_%s ? %s : portable_bo_%s + %s };"
                             % (name, Z, name, name, up(ps), up(pe), name, name, name, Z, ps, name, name, pe, name, Z))
            else:
                parts.append("enum { portable_bo_%s = %s, portable_be_%s = portable_bo_%s + %s };"
                             % (name, up(pe), name, name, Z))
                if number == 0:   # main.dol, one of the two ranges only: every object is of its kind
                    only = next(iter(secs))
                    parts.append('_Static_assert((%s <= 8) == %d, "pin2 bss chain: %s in %s");' % (Z, only == ".sbss", name, only))
            if anchor is not None:
                sec, off = anchor
                if dual:
                    parts.append('_Static_assert(portable_bs_%s == %d && portable_bo_%s == 0x%X, '
                                 '"pin2 bss chain: %s is not at its label");' % (name, sec == ".sbss", name, off, name))
                else:
                    parts.append('_Static_assert(portable_bo_%s == 0x%X, "pin2 bss chain: %s is not at its label");'
                                 % (name, off, name))
            else:
                def one_of(sec):
                    ls = labels.get(sec) or [-1]
                    return "(" + " || ".join("portable_bo_%s == 0x%X" % (name, x) for x in ls) + ")"
                if name in local_of or len(re.findall(r"\b%s\b" % re.escape(name), self.text)) > 1:
                    cond = ("(portable_bs_%s ? %s : %s)" % (name, one_of(".sbss"), one_of(".bss")) if dual
                            else one_of(next(iter(secs))))
                    parts.append('_Static_assert(%s, "pin2 bss chain: %s is on none of the split\'s labels");' % (cond, name))
                if dual:
                    base = "(portable_bs_%s ? 0x%Xu : 0x%Xu)" % (name, secs[".sbss"][1], secs[".bss"][1])
                else:
                    base = "0x%Xu" % next(iter(secs.values()))[1]
                if number == 0:
                    self.bss_place[name] = "SIM_G({T}, %s + portable_bo_%s)" % (base, name)
                elif number == 1:
                    self.bss_place[name] = "SIM_REL({T}, %d, %s + portable_bo_%s)" % (next(iter(secs.values()))[0], base, name)
                else:
                    self.bss_place[name] = "SIM_RELM({T}, %d, %d, %s + portable_bo_%s)" % (
                        number, next(iter(secs.values()))[0], base, name)
            self.bss_chain[name] = "\n" + "\n".join(parts)
            prev = name
        ends = []
        if dual:
            for sec, e in ((".sbss", "se"), (".bss", "be")):
                size = secs[sec][2] - secs[sec][1]
                ends.append('_Static_assert(portable_%s_%s <= 0x%X && 0x%X - portable_%s_%s < 32, '
                            '"pin2 bss chain: the unit\'s %s does not end in its range");' % (e, prev, size, size, e, prev, sec))
        else:
            sec = next(iter(secs))
            size = secs[sec][2] - secs[sec][1]
            ends.append('_Static_assert(portable_be_%s <= 0x%X && 0x%X - portable_be_%s < 32, '
                        '"pin2 bss chain: the unit\'s %s does not end in its range");' % (prev, size, size, prev, sec))
        self.bss_tail = "\n/* the unit's .bss layout (memrule bss_chain_setup) */\n" + "\n".join(ends) + "\n"
        self.counts["bss-chain"] = self.counts.get("bss-chain", 0) + len(self.bss_place)

    def bss_local_candidates(self) -> List[tuple]:
        """The unit's zero-initialised function statics (not const, no place of their own name, each the only
        declaration of its statement), in the order the unit defines them: MWCC lays them out after the unit's
        file objects in its .bss / .sbss. Each (the function, the VarDecl, its DeclStmt, a unit-unique macro
        `portable_ls_<function>_<name>` that its references are renamed to)."""
        out, used = [], set()
        for fd in self.tree.get("inner", []):
            if fd.get("kind") != "FunctionDecl" or not self.in_main(fd):
                continue
            body = [c for c in _kids(fd) if c.get("kind") == "CompoundStmt"]
            if not body:
                continue
            stack = [(body[0], None)]
            found = []
            while stack:
                x, parent = stack.pop()
                if x.get("kind") == "VarDecl" and x.get("storageClass") == "static" and self.in_main(x) \
                        and self.g.place(x.get("name", "")) is None:
                    t = _ty(x, True).strip()
                    if self._zero_init(x) and not (t.endswith("const") or (t.startswith("const ") and "*" not in t)):
                        found.append((x, parent))
                stack.extend((c, x) for c in reversed(_kids(x)))
            for d, st in found:
                if st is None or st.get("kind") != "DeclStmt" or len(_kids(st)) != 1:
                    self.problem("a function's static in a declarator list: a host object", d)
                    continue
                u = "portable_ls_%s_%s" % (fd.get("name", ""), d["name"])
                while u in used:
                    u += "_"
                used.add(u)
                out.append((fd, d, st, u))
        return out

    def bss_locals_emit(self) -> None:
        """The chained function statics (bss_chain_setup): each one's chain and its place's macro before its
        function (file scope), every reference renamed to that macro, the static's declaration removed."""
        by_fn: Dict[str, List[tuple]] = {}
        order = []
        for fd, d, st, u in self.bss_locals:
            if fd["id"] not in by_fn:
                by_fn[fd["id"]] = []
                order.append(fd)
            by_fn[fd["id"]].append((d, st, u))
        for fd in order:
            fr = self.w.range(fd, 0)
            if fr is None:
                self.problem("a function with chained statics not in the file's text", fd)
                continue
            lines = ["\n/* %s's statics, in the unit's .bss layout (memrule bss_chain_setup) */" % fd.get("name", "")]
            ids = {}
            for d, st, u in by_fn[fd["id"]]:
                t = parse_type(_ty(d, True))
                dt = self.tyof(d)
                if t is None or dt is None:
                    self.problem("a function's static of a type not parsed", d)
                    continue
                mt = r_mem(dt)
                sp = spell(mt) if mt != dt or "unnamed" in spell(t) or "::" in spell(t) else spell(t)
                if "unnamed" in sp or "anonymous" in sp:
                    self.problem("a function's static of an unnamed type", d)
                    continue
                T = _wrap_type(sp)
                lines.append(self.bss_text(u, T) + "\n#define %s %s" % (u, self.bss_place[u].format(T=T)))
                ids[d["id"]] = (u, d["name"])
                sr, vr = self.w.range(st, 0), self.w.range(d, 0)
                semi = self._semi_after(vr[1]) if sr and vr else None
                if semi is None:
                    self.problem("a function's static: its declaration's end not found", d)
                    continue
                self.edit(sr[0], semi + 1, ["/* static %s: %s */" % (d["name"], u)], "mem-global", 5)
            self.edit(fr[0], fr[0], ["\n".join(lines) + "\n\n"], "mem-global", 5)
            stack = [fd]
            while stack:
                x = stack.pop()
                if x.get("kind") == "DeclRefExpr" and (x.get("referencedDecl") or {}).get("id") in ids:
                    u, name = ids[x["referencedDecl"]["id"]]
                    rr = self.w.range(x, 0)
                    if rr is None or self.text[rr[0]:rr[1]] != name:
                        self.problem("a reference to a chained function static not in the file's text", x)
                    else:
                        self.edit(rr[0], rr[1], [u], "mem-global", -1)   # innermost: a load wraps it
                stack.extend(_kids(x))

    def decl_range(self, d: dict) -> Optional[Tuple[int, int]]:
        """A global's declaration in this file's text; one that ends in a macro (`T *lbl_9_bss_4 = NULL;`, NULL
        spelt in a header) where the macro is used. d81aab3f's TUs define such globals in their prologue
        (car_colchg, name_entry, story_mode, movie): unlocated, each stayed a host object beside its arena place,
        or a host object outside the race's thread-local state (SIM_HOST_OBJ missing)."""
        r = self.w.range(d, 0)
        if r is not None:
            return r
        r1 = self.w.range(d, 1)
        b0 = self.w.point((d.get("range") or {}).get("begin") or {}, False, 0)
        return r1 if r1 is not None and b0 is not None and r1[0] == b0 else None

    def global_decl(self, decls: List[dict]) -> None:
        for d in decls:
            name = d.get("name", "")
            place = self.g.place(name)
            self.globals.append([name, place or "", "unit"])
            if place is None and d.get("init") and (self._has_address(d) or name in self.addr32):
                de = self.declarator_end(d)
                r = self.w.range(d, 0)
                semi = self._semi_after(r[1]) if r else None
                if de is not None and semi is not None:
                    # one edit at the declaration's start, `static ` -> `extern `: as a removal and an insertion at
                    # one place only the removal was kept, and the object was defined on the host, zero
                    m = re.match(r"static\s+", self.text[r[0]:])
                    self.edit(r[0], r[0] + (m.end() if m else 0), ["extern "], "mem-global", 5)
                    self.edit(de, semi, [""], "mem-global", 5)
                    self.problem("a global with no place in the arena, initialised with addresses: left undefined "
                                 "(the link's data stub stops the sim on use)", d)
                    continue
            if place is None and name in self.arena_host:
                self.problem("global with no place in the arena: a host object, initialised, its bytes reach memory: "
                             "the arena's byte order (constants, read as memory)", d)
                ini = _kids(d)[-1]
                self.static_init(d, ini, _strip(ini).get("kind") == "InitListExpr")
                continue
            if place is None:
                self.problem("global with no place in the arena: a host object, " + (
                    "initialised (host order, read as a host value)" if name in self.host_globals
                    else "zero-initialised (read through sim_mem.h)"), d)
                self.host_object_mark(d)
                continue
            r = self.decl_range(d)
            if r is None:
                self.problem("global declaration not in the file's text", d)
                continue
            t = parse_type(_ty(d, True))
            dt = self.tyof(d)
            if t is None or dt is None:
                self.problem("global of a type not parsed", d)
                continue
            mt = r_mem(dt)
            s = spell(mt) if mt != dt or "unnamed" in spell(t) or "::" in spell(t) else spell(t)
            if "unnamed" in s or "anonymous" in s:
                s = None        # only a global that defines its own struct can be placed (flush_globals)
            if s and name in self.bss_chain:
                self.bss_types.setdefault(name, _wrap_type(s))
            self._globals_pending.append((d, r, place.format(T=_wrap_type(s)) if s else None, place))

    def _has_address(self, d: dict) -> bool:
        stack = list(_kids(d))
        while stack:
            x = stack.pop()
            if x.get("kind") in ("CStyleCastExpr", "ImplicitCastExpr") and x.get("castKind") == "PointerToIntegral":
                return True
            stack.extend(_kids(x))
        return False

    def flush_globals(self) -> None:
        """One edit per declaration: `extern T a, b;` -> the macros; the declaration's text goes."""
        by_start: Dict[int, List[tuple]] = {}
        for d, r, place, raw in self._globals_pending:
            by_start.setdefault(r[0], []).append((d, r, place, raw))
        for start, group in sorted(by_start.items()):
            end = max(r[1] for _, r, _, _ in group)
            semi = self._semi_after(end)
            if semi is None:
                self.problem("global declaration's end not found", group[0][0])
                continue
            d0 = group[0][0]
            nloc = (d0.get("loc") or {}).get("offset", end)
            if "{" in self.text[start:nloc]:
                # `static struct { ... } x = {...};`: the type is defined here. It stays, as a typedef named for
                # the global, and the global is its place: `typedef struct { ... } sim_t_x; #define x SIM_REL(..)`
                de = self.declarator_end(d0)
                if len(group) > 1 or de is None or not self.text.startswith(d0["name"], nloc):
                    self.problem("global declared with its own struct definition, in a declarator list", d0)
                    continue
                m = re.match(r"(static|extern)\s+", self.text[start:nloc])
                if m:
                    self.edit(start, start + m.end(), ["typedef "], "mem-global", 5)
                else:
                    self.edit(start, start, ["typedef "], "mem-global", 5)
                tname = "sim_t_" + d0["name"]
                self.edit(nloc, nloc + len(d0["name"]), [tname], "mem-global", 5)
                place = group[0][3].format(T=tname)
                self.edit(de, semi + 1, [";" + self.bss_text(d0["name"], tname)
                                          + "\n#undef %s\n#define %s %s\n" % (d0["name"], d0["name"], place)],
                          "mem-global", 5)
                self.placed[d0["name"]] = place
                continue
            if any(place is None for _, _, place, _ in group):
                self.problem("global of an unnamed type", d0)
                continue
            lines = "".join(self.bss_text(d["name"], self.bss_types.get(d["name"]))
                            + "\n#undef %s\n#define %s %s" % (self.macro_name(d), self.macro_name(d), place)
                            for d, _, place, _ in group)
            for d, _, place, _ in group:
                self.placed[d["name"]] = place
            self.edit(start, semi + 1, [lines + "\n"], "mem-global", 5)
        self._globals_pending = []
        self.own_views()
        missing = [n for n in self.bss_chain if n not in self.bss_emitted]
        if missing:
            self.problem("the unit's .bss chain is broken: not emitted " + ", ".join(missing))
        elif self.bss_tail:
            self.edit(len(self.text), len(self.text), [self.bss_tail], "mem-global", 5)
            self.bss_tail = ""

    def bss_report(self) -> List[list]:
        """[name, where (file / function), in the arena (1/0), the unit has a split .bss range (1/0)] for every
        .bss / .sbss definition of the unit (portable.py: tables/bss.tsv and the check line)."""
        ranged = 1 if (self.rel and self.rel in self.g.bss_units) else 0
        out = [[d["name"], "file", 1 if (self.g.place(d["name"]) is not None) else 0, ranged] for d, _ in self.bss_candidates()]
        return out + [[d["name"], "function", 1, ranged] for _, d, _, _ in self.bss_locals] \
            + [[n, "function", 0, ranged] for n in self.bss_local]

    def bss_text(self, name: str, T: Optional[str]) -> str:
        """The chain's enum and checks for one definition (bss_chain_setup), once, before its place's macro."""
        text = self.bss_chain.get(name)
        if text is None or name in self.bss_emitted or T is None:
            return ""
        self.bss_emitted.add(name)
        return text.replace("@T@", T)

    def macro_name(self, d: dict) -> str:
        """The place's macro is the global's name, unless the unit also names a member so (gx.c's global `gx`
        beside FifoBackup's member `.gx`): then the macro is sim_g_<name> and each reference to the global says it
        (mem-global), so the member keeps its name."""
        name = d["name"]
        if not re.search(r"(?:\.|->)\s*%s\b" % re.escape(name), self.text):
            return name
        if name not in self._renamed:
            self._renamed.add(name)
            ids = {x.get("id") for x in self.tree.get("inner", []) if x.get("kind") == "VarDecl" and x.get("name") == name}
            stack = [self.tree]
            while stack:
                x = stack.pop()
                if x.get("kind") == "DeclRefExpr" and (x.get("referencedDecl") or {}).get("id") in ids:
                    rr = self.w.range(x, 0)
                    if rr is None or self.text[rr[0]:rr[1]] != name:
                        self.problem("reference to a global whose name is also a member's, not in the file's text", x)
                    else:
                        self.edit(rr[0], rr[1], ["sim_g_" + name], "mem-global", -1)   # innermost: a load wraps it
                stack.extend(_kids(x))
        return "sim_g_" + name

    def own_views(self) -> None:
        """The decomp's own `#define g (*(struct X *)&g)` (a typed view of a global under its own name): the name
        inside is the global's place now, and the view replaces the place's macro (#undef first)."""
        for m in re.finditer(r"^[ \t]*#[ \t]*define[ \t]+(\w+)(?![\w(])", self.text, re.M):
            name = m.group(1)
            place = self.placed.get(name) or self.header_places.get(name)
            if place is None:
                continue
            body_end = self._define_end(m.start())
            uses = [u for u in re.finditer(r"\b%s\b" % re.escape(name), self.text[m.end():body_end])]
            if not uses:
                continue
            ls = self.text.rfind("\n", 0, m.start()) + 1
            self.edit(ls, ls, ["#undef %s\n" % name], "mem-global", 5)
            for u in uses:
                self.edit(m.end() + u.start(), m.end() + u.end(), [place], "mem-global", 5)
        # the decomp's own `#undef g` (a view's end): from there on `g` is the global again, so its place again.
        # d81aab3f's bg_cas TU: fn_1_FFE7C's block views lbl_801A6D00 and #undefs it; the next blocks of the one unit
        # then named a macro that no longer was (use of an undeclared identifier: the unit did not compile)
        for m in re.finditer(r"^[ \t]*#[ \t]*undef[ \t]+(\w+)[^\n]*", self.text, re.M):
            name = m.group(1)
            place = self.placed.get(name) or self.header_places.get(name)
            if place is not None and name not in self._renamed:
                self.edit(m.end(), m.end(), ["\n#define %s %s" % (name, place)], "mem-global", 5)

    def _semi_after(self, i: int) -> Optional[int]:
        depth = 0
        while i < len(self.text):
            c = self.text[i]
            if c in "([{":
                depth += 1
            elif c in ")]}":
                depth -= 1
            elif c == ";" and depth <= 0:
                return i
            i += 1
        return None

    # ---- functions
    def function(self, fd: dict, body: dict) -> None:
        self.return_host(fd)
        self.host: set = set()
        taken: set = set()
        locals_: Dict[str, dict] = {}
        params = [c for c in _kids(fd) if c.get("kind") == "ParmVarDecl"]

        def scan(n):
            stack = [n]
            while stack:
                x = stack.pop()
                k = x.get("kind")
                if k == "VarDecl" and x.get("storageClass") not in ("static", "extern"):
                    locals_[x["id"]] = x
                if k == "UnaryOperator" and x.get("opcode") == "&" and _kids(x):
                    o = _strip(_kids(x)[0])
                    if o.get("kind") == "DeclRefExpr":
                        taken.add((o.get("referencedDecl") or {}).get("id"))
                stack.extend(_kids(x))
        scan(body)
        for p in params:
            locals_[p["id"]] = p
        for i, v in locals_.items():
            if scalar(self.tyof(v)) is not None and i not in taken:
                self.host.add(i)
        self.taken = taken
        # parameters whose address is taken live in memory's byte order from the function's first statement
        stores = []
        for p in params:
            if p["id"] in taken and scalar(self.tyof(p)) is not None and p.get("name"):
                sp = self.store_parts(p, p["name"], [p["name"]])
                if sp:
                    stores.append("".join(x for x in sp) + "; ")
        if stores:
            r = self.w.range(body, 0)
            if r is None or self.text[r[0]] != "{":
                self.problem("parameter whose address is taken, body not found", fd)
                stores = []
        for p in params:
            t = self.tyof(p)
            if t is not None and self.in_main(p) and p.get("name"):
                if "typeof" in _ty(p, True):
                    self.respell([p], [r_host(t)], "mem-decl")
                elif r_host(t) != t:
                    self.respell([p], [r_host(t)], "mem-decl")
        # mem-null: a pointer parameter read through and never assigned is checked once, at the function's entry
        # (portable_nz_NAME = SIM_NZ(NAME)); its reads go through that
        assigned: set = set()
        stack = [body]
        while stack:
            x = stack.pop()
            k = x.get("kind")
            kids = _kids(x)
            if (k == "BinaryOperator" and x.get("opcode") == "=" or k == "CompoundAssignOperator"
                    or k == "UnaryOperator" and x.get("opcode") in ("++", "--")) and kids:
                o = _strip(kids[0])
                if o.get("kind") == "DeclRefExpr":
                    assigned.add((o.get("referencedDecl") or {}).get("id"))
            stack.extend(kids)
        # arity.py: the caller's parameters at each of its calls (name, kind, assigned in its C), and the
        # parameters this definition never names
        import arity
        self.call_ctx = {"caller": fd.get("name", ""),
                         "params": [[p.get("name", ""), arity.kind(_ty(p)), p["id"] in assigned or p["id"] in taken]
                                    for p in params]}
        named: set = set()
        stack = [body]
        while stack:
            x = stack.pop()
            if x.get("kind") == "DeclRefExpr":
                named.add((x.get("referencedDecl") or {}).get("id"))
            stack.extend(_kids(x))
        self.unused_params[fd.get("name", "")] = [i for i, p in enumerate(params) if p["id"] not in named]
        self.nz_params = {p["id"]: p["name"] for p in params if p.get("name") and p["id"] in self.host
                          and p["id"] not in assigned and scalar(self.tyof(p)) == "p"}
        self.nz_used: set = set()
        # mem-null: a local pointer every assignment of which is a named object's address (`state = &lbl_..`,
        # `p = (u8 *)&g + k`), or another such local, or itself moved (`p += 4`), is never guest 0: no check
        rhs: Dict[str, list] = {}
        stack = [body]
        while stack:
            x = stack.pop()
            k = x.get("kind")
            kids = _kids(x)
            if k == "VarDecl" and x.get("id") in locals_ and x.get("init") and kids:
                rhs.setdefault(x["id"], []).append(kids[-1])
            elif k == "BinaryOperator" and x.get("opcode") == "=" and len(kids) == 2:
                o = _strip(kids[0])
                if o.get("kind") == "DeclRefExpr":
                    rhs.setdefault((o.get("referencedDecl") or {}).get("id"), []).append(kids[1])
            stack.extend(kids)
        pids = {p["id"] for p in params}
        nn = {i for i, v in locals_.items() if i not in pids and i in self.host and scalar(self.tyof(v)) == "p"}
        changed = True
        while changed:
            changed = False
            for i in sorted(nn):
                for e in rhs.get(i, []):
                    r = self._ptr_root(e)
                    if r is None:
                        continue
                    d = _strip(_kids(r)[0]) if r.get("kind") == "ImplicitCastExpr" and r.get("castKind") == \
                        "LValueToRValue" and _kids(r) else {}
                    if d.get("kind") == "DeclRefExpr" and (d.get("referencedDecl") or {}).get("id") in nn:
                        continue
                    nn.discard(i)
                    changed = True
                    break
        self.nn_locals = nn
        self.tail_call(fd, body)
        self.forwarder(fd, body)
        self.stmt(body, 0)
        # one insertion at the body's start (two edits of one empty range would be one): the stores, then the checks
        nz = ["__typeof__(%s) portable_nz%s_%s = SIM_NZ%s(%s); " % (n, w, n, w.upper(), n) for n, w in sorted(self.nz_used)]
        if nz:
            r = self.w.range(body, 0)
            if r is None or self.text[r[0]] != "{":
                self.problem("pointer parameter read through, body not found", fd)
                nz = []
        if stores or nz:
            r = self.w.range(body, 0)
            self.edit(r[0] + 1, r[0] + 1, [(" " + "".join(stores) + "".join(nz)).rstrip()], "mem-param" if stores else "mem-null",
                      0)
            if stores and nz:
                self.counts["mem-null"] = self.counts.get("mem-null", 0) + 1

    def _parens(self, i: int) -> Optional[Tuple[int, int]]:
        """[the `(`, after the `)`) of the parameter list that starts after offset i (a declarator's name)."""
        j = self.text.find("(", i)
        if j < 0 or self.text[i:j].strip() not in ("",) and not re.match(r"^\w+\s*$", self.text[i:j]):
            return None
        depth = 0
        for k in range(j, len(self.text)):
            if self.text[k] == "(":
                depth += 1
            elif self.text[k] == ")":
                depth -= 1
                if depth == 0:
                    return j, k + 1
        return None

    def forwarder(self, fd: dict, body: dict) -> None:
        """`void f(void) { g(); }` where g takes arguments: on the Gekko f is `b g`, the registers f was given go on
        to g (the ADX/AXRNA wrappers fn_8004EEA4.., DVDClose's fn_80071D0C). Recorded; the driver gives f g's
        parameters and passes them where g's definition takes some (class forward, tables/signatures.tsv)."""
        stmts = _kids(body)
        if not fd.get("name") or len(stmts) != 1 or stmts[0].get("kind") != "CallExpr":
            return
        if any(c.get("kind") == "ParmVarDecl" for c in _kids(fd)) or not re.search(r"\(void\)$", _ty(fd)):
            return
        call = stmts[0]
        ck = _kids(call)
        if len(ck) != 1:
            return          # arguments given: not a plain forward
        callee = _strip(ck[0])
        while callee.get("kind") == "ImplicitCastExpr" and _kids(callee):
            callee = _strip(_kids(callee)[0])
        ref = callee.get("referencedDecl") or {}
        if callee.get("kind") != "DeclRefExpr" or ref.get("kind") != "FunctionDecl":
            return
        loc = fd.get("loc") or {}
        cr = self.w.range(call, 0)
        if loc.get("_f") != self.main or "offset" not in loc or cr is None:
            return
        dp = self._parens(loc["offset"] + len(fd["name"]))
        cp = self._parens(cr[0] + len(ref.get("name", "")))
        if dp is None or cp is None or cp[1] != cr[1] or self.text[cp[0]:cp[1]].replace(" ", "") != "()":
            return
        protos = []
        for d in self.tree.get("inner", []):
            if d.get("kind") == "FunctionDecl" and d.get("name") == ref.get("name") and not any(
                    c.get("kind") == "CompoundStmt" for c in _kids(d)):
                dl = d.get("loc") or {}
                if dl.get("_f") == self.main and "offset" in dl:
                    pp = self._parens(dl["offset"] + len(d["name"]))
                    if pp:
                        protos.append(list(pp))
        self.forwards.append([fd["name"], list(dp), list(cp), ref.get("name"), protos])

    def tail_call(self, fd: dict, body: dict) -> None:
        """A function defined void whose last statement is a call that returns a value: on the Gekko r3 still holds
        that value at the blr (MWCC's epilogue restores only r1, the saved registers and lr), and a caller that
        declares the function with a result reads it (fn_80008E34, the allocator's wrapper). Recorded here; the
        driver gives the definition the call's result where some caller reads one (class voidret, tables/
        signatures.tsv)."""
        ft = _ty(fd)
        stmts = _kids(body)
        if not ft.startswith("void (") or not stmts or not fd.get("name"):
            return
        last = stmts[-1]
        if last.get("kind") != "CallExpr":
            return
        rt = _ty(last)
        r = self.w.range(fd, 0)
        loc = fd.get("loc") or {}
        cr = self.w.range(last, 0)
        if rt in ("", "void") or r is None or cr is None or loc.get("_f") != self.main or "offset" not in loc:
            return
        head = self.text[r[0]:loc["offset"]]
        m = re.match(r"((?:static|inline|__inline)\s+)*", head)
        if "(" in head or not head[m.end():].strip() == "void":
            return
        if any(p[0] == fd["name"] for p in self.protos):
            return      # the unit declares it void above the definition: left (the two would conflict)
        callee = _kids(last)[0] if _kids(last) else {}
        while callee.get("kind") in ("ImplicitCastExpr", "ParenExpr") and _kids(callee):
            callee = _kids(callee)[0]
        self.tails.append([fd["name"], [r[0] + m.end(), loc["offset"]], list(cr), rt,
                           (callee.get("referencedDecl") or {}).get("name", "")])

    def is_memory(self, lv: dict) -> bool:
        s = _strip(lv)
        if s.get("kind") == "DeclRefExpr":
            return (s.get("referencedDecl") or {}).get("id") not in self.host \
                and (s.get("referencedDecl") or {}).get("name") not in self.host_globals
        if self.host_globals:
            # an element or member of an initialised host global
            x = s
            while True:
                x = _strip(x)
                k = x.get("kind")
                if k == "MemberExpr" and not x.get("isArrow") and _kids(x):
                    x = _kids(x)[0]
                elif k == "ArraySubscriptExpr" and _kids(x):
                    b = _strip(_kids(x)[0])
                    if b.get("kind") == "ImplicitCastExpr" and b.get("castKind") == "ArrayToPointerDecay" and _kids(b):
                        x = _kids(b)[0]
                    else:
                        x = b       # `((T *)g)[i]`: through the pointer's root below
                        break
                elif k == "UnaryOperator" and x.get("opcode") == "*" and _kids(x):
                    x = _kids(x)[0]  # `*(T *)g`, `*((T *)g + k)`: through the pointer's root below
                    break
                else:
                    break
            # a pointer made from the host global's own address (fn_1_8D08's `*(volatile const u32 *)
            # fzgx_pool_fzgx_camera_fwd_z`, the bits of -1.0f): its bytes are the host's
            while True:
                x = _strip(x)
                k = x.get("kind")
                kids = _kids(x)
                if k in ("ImplicitCastExpr", "CStyleCastExpr") and x.get("castKind") in (
                        "BitCast", "NoOp", "ArrayToPointerDecay") and kids:
                    x = kids[0]
                elif k == "UnaryOperator" and x.get("opcode") == "&" and kids:
                    x = kids[0]
                elif k == "BinaryOperator" and x.get("opcode") in ("+", "-") and len(kids) == 2 \
                        and self._is_pointer(kids[0]):
                    x = kids[0]
                elif k == "MemberExpr" and not x.get("isArrow") and kids:
                    x = kids[0]
                else:
                    break
            if x.get("kind") == "DeclRefExpr" and (x.get("referencedDecl") or {}).get("name") in self.host_globals:
                if scalar(self.tyof(s)) in ("p", "fp"):
                    self.problem("pointer inside an initialised host global", s)
                return False
        return True

    def stmt(self, n: dict, depth: int) -> None:
        """A statement: an expression here has its value discarded."""
        k = n.get("kind")
        if k == "DeclStmt":
            self.decl_stmt(n, depth)
            return
        if k in ("CompoundStmt",):
            for c in _kids(n):
                self.stmt(c, depth)
            return
        if k == "ForStmt":
            slots = n.get("inner") or []
            for i, c in enumerate(slots):
                if not c:
                    continue
                if i in (0, 3, 4):
                    self.stmt(c, depth)
                else:
                    self.expr(c, depth, False)
            return
        if k in ("IfStmt", "WhileStmt", "DoStmt", "SwitchStmt"):
            kids = n.get("inner") or []
            cond_i = {"IfStmt": 0, "WhileStmt": 0, "SwitchStmt": 0, "DoStmt": 1}[k]
            for i, c in enumerate(kids):
                if not c:
                    continue
                if i == cond_i:
                    self.expr(c, depth, False)
                else:
                    self.stmt(c, depth)
            return
        if k in ("CaseStmt",):
            kids = _kids(n)
            for c in kids[:-1]:
                self.expr(c, depth, False)
            if kids:
                self.stmt(kids[-1], depth)
            return
        if k in ("DefaultStmt", "LabelStmt", "AttributedStmt"):
            for c in _kids(n):
                self.stmt(c, depth)
            return
        if k == "ReturnStmt":
            for c in _kids(n):
                # a call returned as it is: its value is the caller's result (calltypes.py follows it there)
                x = c
                while x.get("kind") in ("ParenExpr", "ImplicitCastExpr", "CStyleCastExpr") and _kids(x) \
                        and x.get("castKind") not in ("ToVoid",):
                    x = _kids(x)[0]
                if x.get("kind") == "CallExpr":
                    self.returned.add(id(x))
                self.expr(c, depth, False)
            return
        if k in ("NullStmt", "BreakStmt", "ContinueStmt", "GotoStmt", "GCCAsmStmt", "MSAsmStmt"):
            return
        self.expr(n, depth, True)

    def decl_stmt(self, n: dict, depth: int) -> None:
        for c in _kids(n):
            if c.get("kind") == "FunctionDecl" and self.in_main(c):
                self.proto(c)
        decls = [c for c in _kids(n) if c.get("kind") == "VarDecl"]
        if decls and all(d.get("id") in self.bss_local_ids for d in decls):
            return      # a chained function static: its place's macro (bss_locals_emit)
        if decls and all(d.get("storageClass") == "extern" for d in decls):
            self.global_decl(decls)
            return
        for d in decls:
            if d.get("storageClass") == "static" and self.in_main(d) and self.g.place(d.get("name", "")) is None:
                t = _ty(d, True).strip()
                if self._zero_init(d) and not (t.endswith("const") or (t.startswith("const ") and "*" not in t)):
                    self.bss_local.append(d.get("name", ""))
                self.host_object_mark(d)
        for c in _kids(n):
            if c.get("kind") == "RecordDecl":
                self.record(c)
        # types: arrays of pointers and pointers to pointers
        news = []
        change = False
        for d in decls:
            t = self.tyof(d)
            nt = None
            if t is not None:
                if t.kind == "arr":
                    nt = r_mem(t)
                elif t.kind == "ptr":
                    nt = r_host(t)
            if nt is not None and nt != t:
                news.append(nt)
                change = True
            else:
                news.append(None)
        for i, d in enumerate(decls):
            r = self.w.range(d, 0)
            if r is None:
                continue
            head = self.text[r[0]:(d.get("loc") or {}).get("offset", r[0])]
            if ("typeof" in head or "typeof" in _ty(d, True)) and news[i] is None:
                # `__typeof__(global) x`: the global is a place in the arena now; the local keeps the decomp's type
                sg = _ty(d, True)
                t = parse_type(_ty(d) if "typeof" in sg else sg)
                if t is None or "unnamed" in _ty(d):
                    self.problem("local declared by __typeof__ of an unnamed type", d)
                else:
                    news[i] = r_host(t)
                    change = True
        if change:
            self.respell(decls, news, "mem-decl")
        for d, nt in zip(decls, news):
            r = self.w.range(d, 0)
            if r is not None and d["id"] not in self.host and nt is None and len(decls) == 1:
                m = re.match(r"register\s+", self.text[r[0]:r[1]])
                if m:
                    # a local that is memory has an address: not a register
                    self.edit(r[0], r[0] + m.end(), [""], "mem-decl", 6)
        # initialisers
        stmt_r = self.w.range(n, 0)
        for d in decls:
            init = [c for c in _kids(d)]
            if not d.get("init") or not init:
                continue
            init = init[-1]
            mem_obj = d["id"] not in self.host
            is_list = _strip(init).get("kind") == "InitListExpr"
            if self.host_globals and not is_list:
                if mem_obj and scalar(self.tyof(d)) is None:
                    self.host_escape("copy: a memory local's initialiser", init, d)
                elif scalar(self.tyof(d)) == "p":
                    self.host_escape("an initialiser", init, d)
            if not mem_obj:
                self.expr(init, depth, False)
                continue
            if d.get("storageClass") == "static":
                self.static_init(d, init, is_list)
                continue
            if not is_list and scalar(self.tyof(d)) is None:
                # an aggregate initialised from an expression (a struct copy) or a string: bytes
                self.expr(init, depth, False)
                continue
            # `T x = init;` -> `T x; <stores>`: the initialiser's text goes into the stores
            de = self.declarator_end(d)
            if de is None or stmt_r is None or len(decls) != 1:
                self.problem("initialised memory local in a declarator list", d)
                self.expr(init, depth, False)
                continue
            semi = self._semi_after(self.w.range(d, 0)[1])
            if semi is None:
                self.problem("initialised memory local: end not found", d)
                continue
            parts = ["; "]
            if is_list:
                parts += ["__builtin_memset(&(" + d["name"] + "), 0, sizeof(" + d["name"] + ")); "]
                ok = self.init_list(_strip(init), d["name"], parts, depth)
                if not ok:
                    continue
            else:
                rr = self.w.range(init, 0)
                if rr is None:
                    self.problem("initialiser not in the file's text", d)
                    continue
                self.expr(init, depth, False)
                parts += self.store_parts(d, d["name"], [rr]) + ["; "]
            parts[-1] = parts[-1].rstrip("; ")
            parts.append(";")
            self.edit(de, semi + 1, parts, "mem-init", 4)

    # a scalar constant in the arena's byte order, as a constant expression (clang folds the builtins in an
    # initialiser; __builtin_bit_cast keeps every bit, a NaN's too)
    _BE = {"i2": "((unsigned short)__builtin_bswap16((unsigned short)(", "i4": "((unsigned int)__builtin_bswap32((unsigned int)(",
           "i8": "((unsigned long long)__builtin_bswap64((unsigned long long)(",
           "f": "__builtin_bit_cast(float, __builtin_bswap32(__builtin_bit_cast(unsigned int, (float)(",
           "d": "__builtin_bit_cast(double, __builtin_bswap64(__builtin_bit_cast(unsigned long long, (double)("}

    def static_init(self, d: dict, init: dict, is_list: bool) -> None:
        """mem-init for a function's static with an initialiser: its bytes are the arena's byte order, as every
        object the rule reads (a static is never a host scalar: sim_ld / SIM_LCR read it), so each scalar of its
        initialiser is written as the constant whose host bytes are the console's (`4` -> bswap16(4): 00 04 in
        memory); the static keeps its storage, its const and its place in .rodata (nothing is written at run time).
        Found by d81aab3f's sel fn_10_9788, whose navigation table (retail's .rodata, lbl_10_rodata_94 at the old
        pin: an arena place) became `static const struct NavigationTable nav = {...}`, copied whole into a local
        and read with sim_ld16: 4 read as 0x0400, the SELECT MODE cursor left every item and Story was never
        chosen. Before 2026-11-22 each such static was a row "static local with an initialiser" and read
        byte-swapped (43 at d81aab3f: game's `half`, mdlload's `forward`, effect_car's `v`, the title's up vector
        0x3f800000 too). Left as written, a row as before: a pointer or a function's address in it (a host address
        has no constant guest word), a bitfield, an element the file's text does not hold."""
        edits: List[tuple] = []
        if is_list:
            ok = self.static_list(_strip(init), edits)
        else:
            ok = self.static_elem(init, edits)
        if not ok:
            self.problem("static local with an initialiser of a pointer or a bitfield: left as written (host order)", d)
            return
        for r, k in edits:
            self.edit(r[0], r[1], [self._BE[k], r, ")))" if k in ("i2", "i4", "i8") else "))))"], "mem-init", 4)

    def static_list(self, il: dict, edits: List[tuple]) -> bool:
        t = self.tyof(il)
        kids = il.get("inner") or []
        if t is not None and t.kind == "arr":
            return all(self.static_elem(c, edits) for c in kids)
        fields = self.record_fields(_ty(il)) or self.record_fields(_ty(il, True))
        if fields is None or any(f.get("isBitfield") for f in fields):
            return False
        return all(self.static_elem(c, edits) for c in kids)

    def static_elem(self, c: dict, edits: List[tuple]) -> bool:
        if not c or c.get("kind") in ("ImplicitValueInitExpr",):
            return True
        s = _strip(c)
        if s.get("kind") == "InitListExpr":
            return self.static_list(s, edits)
        v = s
        while v.get("kind") in ("ImplicitCastExpr", "ParenExpr") and _kids(v):
            v = _kids(v)[0]
        if v.get("kind") == "StringLiteral":
            return scalar(self.tyof(c)) is None      # a char array's bytes: no byte order
        k = scalar(self.tyof(c))
        if k in ("p", "fp") or k is None:
            return False
        if k == "i1":
            return True
        r = self.w.range(c, 0)
        if r is None or not self.w.enclosed(*r):
            return False
        edits.append((r, k))
        return True

    def init_list(self, il: dict, path: str, parts: list, depth: int) -> bool:
        t = self.tyof(il)
        kids = il.get("inner") or []
        if t is not None and t.kind == "arr":
            for i, c in enumerate(kids):
                if not self.init_elem(c, "%s[%d]" % (path, i), parts, depth):
                    return False
            return True
        fields = self.record_fields(_ty(il)) or self.record_fields(_ty(il, True))
        if fields is None:
            self.problem("initialiser list of a type whose members are not known", il)
            return False
        if "field" in il:
            fname = (il.get("field") or {}).get("name")
            return all(self.init_elem(c, "%s.%s" % (path, fname), parts, depth) for c in kids)
        fields = [f for f in fields if f.get("name")]
        for f, c in zip(fields, kids):
            if not self.init_elem(c, "%s.%s" % (path, f["name"]), parts, depth):
                return False
        return True

    def compound_literal(self, n: dict, kids: list, depth: int) -> bool:
        """`(T){a, b, c}` as a value (fn_1_E3C38's `up = (E3C38Vec){0.0f, 1.0f, 0.0f}`): an object of the arena's
        byte order, built as a local's initialiser is and then yielded, `({ T _clN; memset; stores; _clN; })`; the
        aggregate copy that takes it stays a byte copy. Where its address is taken, an lvalue on the sim's stack.""" 
        il = next((_strip(c) for c in kids if _strip(c).get("kind") == "InitListExpr"), None)
        r = self.w.range(n, 0)
        if il is None or r is None:
            return False
        text = self.text[r[0]:r[1]]
        m = re.match(r"\(\s*([^(){};]+?)\s*\)\s*\{", text)
        if not m:
            return False
        self._cl = getattr(self, "_cl", 0) + 1
        name = "_cl%d" % self._cl
        if re.search(r"&[\s(]*$", self.text[max(0, r[0] - 16):r[0]]):
            # its address taken (d81aab3f's winning TU: `fn_1_49514(&(GXColor){0x00, 0xFF, 0xFF, 0xFF})`): the
            # object is on the sim's stack (alloca, as a by-value copy's), the expression an lvalue, `*({ ..; p; })`
            parts = ["(*({ " + m.group(1) + " *" + name + " = __builtin_alloca(sizeof(" + m.group(1) + ")); "
                     "__builtin_memset(" + name + ", 0, sizeof(*" + name + ")); "]
            if not self.init_list(il, "(*" + name + ")", parts, depth):
                return True
            parts.append(name + "; }))")
            self.edit(r[0], r[1], parts, "mem-init", 4)
            return True
        parts = ["({ " + m.group(1) + " " + name + "; __builtin_memset(&(" + name + "), 0, sizeof(" + name + ")); "]
        if not self.init_list(il, name, parts, depth):
            return True             # init_list said why (a problem row)
        parts.append(name + "; })")
        self.edit(r[0], r[1], parts, "mem-init", 4)
        return True

    def init_elem(self, c: dict, path: str, parts: list, depth: int) -> bool:
        if not c or c.get("kind") in ("ImplicitValueInitExpr",):
            return True
        s = _strip(c)
        if s.get("kind") == "InitListExpr":
            return self.init_list(s, path, parts, depth)
        v = s
        while v.get("kind") in ("ImplicitCastExpr", "ParenExpr") and _kids(v):
            v = _kids(v)[0]
        if v.get("kind") == "StringLiteral":
            self.problem("string in an initialiser list (a host address cannot be stored)", c)
            return False
        rr = self.w.range(c, 0)
        if rr is None:
            self.problem("initialiser element not in the file's text", c)
            return False
        self.expr(c, depth, False)
        sp = self.store_parts(c, path, [rr])
        if sp is None:
            self.problem("initialiser element of an aggregate type", c)
            return False
        parts.extend(sp + ["; "])
        return True

    # ---- expressions
    @staticmethod
    def _derefs(n: dict) -> bool:
        """The expression reads through a pointer (`->`, `*p`, `p[i]` of a pointer)."""
        stack = [n]
        while stack:
            x = stack.pop()
            k = x.get("kind")
            if k == "MemberExpr" and x.get("isArrow") or k == "UnaryOperator" and x.get("opcode") == "*":
                return True
            stack.extend(_kids(x))
        return False

    def expr(self, n: dict, depth: int, unused: bool) -> None:
        if not n:
            return
        k = n.get("kind")
        kids = _kids(n)
        if k == "RecoveryExpr":
            # clang could not type this expression: mostly a call whose argument count a site row changed to the
            # asm's while the unit's prototype still has the decomp's (fn_8006EFB4's lbl_8006D8D8(arg0->unk_2),
            # D5F0's order). Its operands are visited as a call's arguments: clang leaves out the LValueToRValue
            # cast here, so an lvalue operand is a read. Before, they were not visited at all and stayed in host
            # order (the angle read byte-swapped: m102's camera at step 1231).
            self.problem("expression clang could not type (RecoveryExpr): operands read as a call's", n)
            # a struct passed by value there is passed as in any call (width_edits: a copy's address where the
            # definition takes a pointer or a u32). d81aab3f's driver debug-draw unit calls fn_1_A9A28, defined
            # above it with the colour-by-reference row's `u32 fzgx_color`, with a GXColor: clang cannot type the
            # call, and the colour went in as it was (no copy, no address)
            if kids and (_strip(kids[0]).get("referencedDecl") or {}).get("kind") == "FunctionDecl" \
                    and any(self.by_value_record(_ty(c)) for c in kids[1:]):
                self.call(n, kids)
            for c in kids:
                s = _strip(c)
                if s.get("kind") == "DeclRefExpr" and (s.get("referencedDecl") or {}).get("kind") == "FunctionDecl":
                    continue
                if c.get("valueCategory") == "lvalue":
                    self.load(c, c, depth)
                else:
                    self.expr(c, depth, False)
            return
        if k in UNEVALUATED:
            at = (n.get("argType") or {})
            if n.get("name") == "sizeof":
                t = parse_type(at.get("desugaredQualType") or at.get("qualType") or "") if at else None
                if t is not None and r_mem(t) != t:
                    self.problem("sizeof of a type with pointers", n)
                elif not at and kids and r_mem(self.tyof(kids[0]) or Ty("base")) != (self.tyof(kids[0]) or Ty("base")):
                    if (self.tyof(kids[0]) or Ty("base")).kind == "ptr" and self.is_memory(kids[0]):
                        self.problem("sizeof of a pointer object", n)
                elif not at and kids and self._derefs(kids[0]):
                    # `sizeof(g->member)` through a pointer in memory (sound.c's fzgx_obj_lbl_1_bss_6EAD0, a
                    # sim_ptr32 place): the operand is not evaluated, its type says the size (mem-sizeof)
                    qt = ((kids[0].get("type") or {}).get("qualType") or "")
                    rr = self.w.range(n, 0)
                    if rr is None or not self.text.startswith("sizeof", rr[0]):
                        pass        # in a macro's text: left as written
                    elif re.match(r"^[\w\s\*]+(?:\[\d+\])*$", qt):
                        self.edit(rr[0], rr[1], ["sizeof(" + qt + ")"], "mem-sizeof", 6)
                    else:
                        self.problem("sizeof of a member through a pointer, type not spelled", n)
            return
        if k == "ParenExpr":
            for c in kids:
                self.expr(c, depth, unused)
            return
        if k == "ImplicitCastExpr" and n.get("castKind") == "LValueToRValue" and kids:
            self.load(n, kids[0], depth)
            return
        if k == "ImplicitCastExpr" and n.get("castKind") == "ArrayToPointerDecay" and kids:
            lit = kids[0]
            while lit.get("kind") == "ParenExpr" and _kids(lit):
                lit = _kids(lit)[0]
            if lit.get("kind") == "StringLiteral":
                self.string(lit)
                return
        if k == "UnaryOperator" and n.get("opcode") == "&" and kids:
            # `&"vehicle_parts/"` (sel_static_disp.c fn_1_14DC68): the same retail copy as the literal's decay, typed
            # as the expression is (an array's address); left alone it was the host's literal, stored to retail memory
            lit = kids[0]
            while lit.get("kind") == "ParenExpr" and _kids(lit):
                lit = _kids(lit)[0]
            if lit.get("kind") == "StringLiteral":
                self.string_addr(n, lit)
                return
        if k in ("ImplicitCastExpr", "CStyleCastExpr") and n.get("castKind") in ("IntegralToPointer",
                                                                                   "PointerToIntegral") and kids:
            self.convert(n, kids[0], depth)
            return
        if k == "CStyleCastExpr" and kids:
            self.cast_type(n, kids[0])
            if n.get("castKind") == "ToVoid":
                self.expr(kids[0], depth, True)
                return
        if k == "BinaryOperator" and n.get("opcode") == "=" and len(kids) == 2:
            L, R = kids
            if self.host_globals:
                if self.is_memory(L) and is_record(_ty(L)) and scalar(self.tyof(L)) is None:
                    self.host_escape("copy: an assignment", R, n)
                elif scalar(self.tyof(L)) == "p":
                    self.host_escape("a store", R, n)
            if self.is_memory(L) and scalar(self.tyof(L)) is not None:
                self.store(n, L, R, depth, unused)
                return
            if self.is_memory(L) and is_record(_ty(L)) and "<" not in _ty(L):
                self.null_root(L, True)     # a struct assignment's place: a store
                self.record_place(L, True)
        if k == "BinaryOperator" and n.get("opcode") == "," and len(kids) == 2:
            self.expr(kids[0], depth, True)
            self.expr(kids[1], depth, unused)
            return
        if k == "CompoundAssignOperator" and len(kids) == 2:
            L, R = kids
            if self.is_memory(L) and scalar(self.tyof(L)) is not None:
                self.rmw_node(n, L, R, depth, unused)
                return
        if k == "UnaryOperator" and n.get("opcode") in ("++", "--") and kids:
            L = kids[0]
            if self.is_memory(L) and scalar(self.tyof(L)) is not None:
                self.rmw_node(n, L, None, depth, unused)
                return
        if k == "MemberExpr":
            mid = (n.get("referencedMemberDecl"))
            if mid in self.bitfields:
                self.problem("bitfield used as an lvalue", n)
        if k == "StmtExpr":
            for c in kids:
                self.stmt(c, depth)
            return
        if k == "CompoundLiteralExpr":
            if self.compound_literal(n, kids, depth):
                return
            self.problem("compound literal (initialised in host order)", n)
        if k == "CallExpr" and kids:
            self.call(n, kids, unused)
        if k == "DeclRefExpr" and (n.get("referencedDecl") or {}).get("kind") == "FunctionDecl":
            pass
        if k == "ArraySubscriptExpr" and len(kids) == 2:
            self.index32(n, kids[0], kids[1], "[]")
        if k == "BinaryOperator" and n.get("opcode") in ("+", "-") and len(kids) == 2:
            self.addr_cast(kids)
            if self._is_pointer(kids[0]):
                self.index32(n, kids[0], kids[1], n.get("opcode"))
            elif n.get("opcode") == "+" and self._is_pointer(kids[1]):
                self.index32(n, kids[1], kids[0], "+")
        for c in kids:
            self.expr(c, depth, False)

    # ---- mem-addr: an address computed from an integer
    def addr_cast(self, kids: list) -> None:
        """`(T *)x + k` and `k + (T *)x` with a literal k: the decomp's way of writing the field at k of the
        address x. On the console x = 0 reads guest address k (Dolphin answers 0; fn_1_5B30C divides by the
        word at 0x14 of an effect with no data); natively SIM_P(T, 0) is NULL and NULL + k is outside the arena.
        Such a cast becomes SIM_PA(T, x), guest 0 at the arena's base, whose low 64 KiB read as zeros. It is
        never null-tested: the sum is an address, the cast alone is not kept."""
        for p, o in ((kids[0], kids[1]), (kids[1], kids[0])):
            c = _strip(p)
            while c.get("kind") == "ParenExpr" and _kids(c):
                c = _strip(_kids(c)[0])
            lit = _strip(o)
            while lit.get("kind") in ("ImplicitCastExpr", "ParenExpr") and _kids(lit):
                lit = _strip(_kids(lit)[0])
            if (c.get("kind") == "CStyleCastExpr" and c.get("castKind") == "IntegralToPointer"
                    and lit.get("kind") == "IntegerLiteral"):
                self.addr_casts.add(c.get("id"))

    # ---- mem-index: an address computed in 32 bits
    def _is_pointer(self, n: dict) -> bool:
        t = _ty(n).strip()
        return t.endswith("*") or "(*)" in t

    def index32(self, n: dict, base: dict, idx: dict, op: str) -> None:
        """MWCC computes `p[i]` and `p + i` in 32 bits: with an unsigned int index the address wraps modulo 2^32
        (`keys[count - 1]` with a count of 0 is the word before the keys, fn_1_7AA50 on a course without fog keys;
        a small pointer plus a guest address is that address, fn_800657F4). A host pointer does not wrap: base +
        0xFFFFFFFF elements is outside the arena's window. So such an expression becomes sim_mem.h's SIM_AT(p, i),
        the address modulo 2^32 inside the window (class mem-index): `(*SIM_AT(p, i))`, `SIM_AT(p, i)`,
        `SIM_AT(p, -(i))`. A literal index, a signed or a narrower one is left: C already gives MWCC's address."""
        if not self._is_pointer(base):
            return
        if _ty(idx).strip() not in ("unsigned int", "const unsigned int", "volatile unsigned int"):
            return
        lit = _strip(idx)
        while lit.get("kind") in ("ImplicitCastExpr", "CStyleCastExpr", "ParenExpr") and _kids(lit):
            lit = _strip(_kids(lit)[0])
        if lit.get("kind") in ("IntegerLiteral", "UnaryExprOrTypeTraitExpr"):
            return
        # a base that is an integer cast, `((u8 *)x)[i]` (fn_8003B8A8's Huffman lookup, x = 0 for the first code of a
        # length): the address is x + i in 32 bits, so x = 0 is guest 0 (SIM_PA, class mem-addr), never NULL + i
        c = _strip(base)
        while c.get("kind") in ("ParenExpr", "ImplicitCastExpr") and _kids(c):
            c = _strip(_kids(c)[0])
        if c.get("kind") == "CStyleCastExpr" and c.get("castKind") == "IntegralToPointer":
            self.addr_casts.add(c.get("id"))
        rw, rb, ri = self.w.range(n, 0), self.w.range(base, 0), self.w.range(idx, 0)
        if (rw is None or rb is None or ri is None or self.in_define(rw[0], rw[1]) or not self.w.enclosed(*rw)
                or not (rw[0] <= rb[0] and rb[1] <= rw[1] and rw[0] <= ri[0] and ri[1] <= rw[1])):
            self.problem("an unsigned int index in a macro's text (left as written)", idx)
            return
        if op == "[]":
            parts = ["(*SIM_AT(", rb, ", ", ri, "))"]
        elif op == "+":
            parts = ["SIM_AT(", rb, ", ", ri, ")"]
        else:
            parts = ["SIM_AT(", rb, ", -(", ri, "))"]
        self.edit(rw[0], rw[1], parts, "mem-index", -1)   # innermost: a load or a cast of the element wraps it

    def string(self, lit: dict) -> None:
        if self.str_range is None:
            return
        rr = self.w.range(lit, 0)
        if rr is None or not self.text[rr[0]:rr[1]].startswith('"'):
            self.problem("string literal not in the file's text (left the host's)", lit)
            return
        self.edit(rr[0], rr[1], ["SIM_STR_AT(((const uint32_t[]){" + self.str_range + ", 0}), ", rr, ")"],
                  "mem-string", 0)

    def string_addr(self, n: dict, lit: dict) -> None:
        """`&"..."`: `((__typeof__(&"..."))SIM_STR_AT(ranges, "..."))`, the retail copy's address (mem-string)."""
        if self.str_range is None:
            return
        rn, rr = self.w.range(n, 0), self.w.range(lit, 0)
        if rn is None or rr is None or not self.text[rr[0]:rr[1]].startswith('"') or not self.w.enclosed(*rn):
            self.problem("a string literal's address not in the file's text (left the host's)", n)
            return
        self.edit(rn[0], rn[1], ["((__typeof__(&", rr, "))SIM_STR_AT(((const uint32_t[]){" + self.str_range + ", 0}), ",
                                 rr, "))"], "mem-string", 0)

    def lvalue(self, L: dict, depth: int) -> None:
        """The parts of an lvalue that are evaluated: bases, indices (their own loads), never the lvalue itself."""
        s = _strip(L)
        k = s.get("kind")
        if k == "DeclRefExpr":
            return
        if k == "MemberExpr" and s.get("referencedMemberDecl") in self.bitfields:
            self.problem("bitfield used as an lvalue", s)
        self.expr(s, depth, False)

    # ---- mem-null: a read through a pointer that may be guest 0
    def _ptr_root(self, e: dict) -> Optional[dict]:
        """The pointer value an address is computed from (`p` in `(u8 *)p + 8`, `&p->m`, `p[i]`), or None when the
        address is a named object's (`&global`, a local array): only a value can be guest 0."""
        x = _strip(e)
        while True:
            k = x.get("kind")
            kids = _kids(x)
            if k == "ParenExpr" and kids:
                x = _strip(kids[0])
            elif k in ("ImplicitCastExpr", "CStyleCastExpr") and x.get("castKind") in ("BitCast", "NoOp") and kids:
                x = kids[0]
            elif k == "ImplicitCastExpr" and x.get("castKind") == "ArrayToPointerDecay" and kids:
                return self._place_root(kids[0])
            elif k == "UnaryOperator" and x.get("opcode") == "&" and kids:
                return self._place_root(kids[0])
            elif k == "BinaryOperator" and x.get("opcode") in ("+", "-") and len(kids) == 2:
                if self._is_pointer(kids[0]):
                    x = kids[0]
                elif self._is_pointer(kids[1]):
                    x = kids[1]
                else:
                    return None
            else:
                break
        if k in ("StringLiteral", "RecoveryExpr") or "<" in _ty(x):
            return None
        if k == "ImplicitCastExpr" and x.get("castKind") == "FunctionToPointerDecay":
            return None
        return x

    def _place_root(self, L: dict) -> Optional[dict]:
        """The pointer value a place is reached through (`p` in `p->a.b[2]`, `*p`, `p[i]`), or None for a named
        object (a local, a parameter, a global) and its members and elements."""
        x = _strip(L)
        while True:
            k = x.get("kind")
            kids = _kids(x)
            if k == "MemberExpr" and kids:
                if x.get("isArrow"):
                    return self._ptr_root(kids[0])
                x = _strip(kids[0])
            elif k == "ArraySubscriptExpr" and len(kids) == 2:
                for c in kids:
                    b = _strip(c)
                    if b.get("kind") == "ImplicitCastExpr" and b.get("castKind") == "ArrayToPointerDecay" and _kids(b):
                        x = _strip(_kids(b)[0])
                        break
                else:
                    base = kids[0] if self._is_pointer(kids[0]) else kids[1]
                    return self._ptr_root(base)
            elif k == "UnaryOperator" and x.get("opcode") == "*" and kids:
                return self._ptr_root(kids[0])
            elif k == "ImplicitCastExpr" and x.get("castKind") in ("NoOp", "LValueBitCast") and kids:
                x = _strip(kids[0])
            else:
                return None

    def null_root(self, L: dict, store: bool = False) -> None:
        """mem-null: a read of memory through a pointer value reads through SIM_NZ(value). Guest 0 is NULL here (so
        C's null tests stay the game's), and the console reads a NULL object's field at guest address k (Dolphin
        answers 0; the arena's low 64 KiB are read-only zeros): fn_1_557C4(NULL), whose callee reads `value + 8`;
        fn_800756B0's copy from `&arg1->unk_C` with arg1 NULL. Whether a value is NULL is known only at run time,
        so the check is on the value, not on every load: a parameter never assigned is checked once at the
        function's entry (portable_nz_NAME), a pointer read from memory only to be read through is SIM_LDPA and a
        cast integer SIM_PA (no check: guest 0 is the arena's base). A store (and a compound assignment) goes
        through SIM_NZW(value) (portable_nzw_NAME): Dolphin drops a write there, so NULL plus k writes a sink, never
        the arena (fn_80077F8C's `arg0->flags` with a NULL model at the results)."""
        self.wrap_root(self._place_root(L), store)

    def wrap_root(self, r: Optional[dict], store: bool = False) -> None:
        """mem-null at the pointer value r (null_root): SIM_PA, SIM_LDPA, portable_nz[w]_NAME or SIM_NZ[W](r)."""
        if r is None:
            return
        k, kids = r.get("kind"), _kids(r)
        if k in ("ImplicitCastExpr", "CStyleCastExpr") and r.get("castKind") == "IntegralToPointer" and kids:
            lit = _strip(kids[0])
            while lit.get("kind") in ("ImplicitCastExpr", "ParenExpr") and _kids(lit):
                lit = _strip(_kids(lit)[0])
            if lit.get("kind") == "IntegerLiteral":
                return      # a constant address (`*(volatile u32 *)0xCC008000`): never guest 0
        if not store and k in ("ImplicitCastExpr", "CStyleCastExpr") and r.get("castKind") == "IntegralToPointer":
            # a guest address made a pointer to be read through: SIM_PA, guest 0 at the arena's base (mem-addr)
            self.addr_casts.add(r.get("id"))
            return
        if (not store and k == "ImplicitCastExpr" and r.get("castKind") == "LValueToRValue" and kids
                and self.is_memory(kids[0]) and scalar(self.tyof(r)) == "p"):
            # a pointer read from memory to be read through (`a->b->c`): the guest address itself, SIM_LDPA, never
            # NULL (no test reads it: the value is not kept)
            self.pa_loads.update((r.get("id"), kids[0].get("id")))
            return
        rr = self.ranges(r, [])
        if rr is None:
            self.problem("a pointer read through in a macro's text (no guest-0 check)", r)
            return
        d = _strip(kids[0]) if k == "ImplicitCastExpr" and r.get("castKind") == "LValueToRValue" and kids else {}
        if d.get("kind") == "DeclRefExpr" and (d.get("referencedDecl") or {}).get("id") in self.nn_locals:
            return
        w = "w" if store else ""
        name = self.nz_params.get((d.get("referencedDecl") or {}).get("id")) if d.get("kind") == "DeclRefExpr" else None
        if name and self.text[rr[0][0]:rr[0][1]] == name and not self.in_define(*rr[0]):
            self.nz_used.add((name, w))
            self.edit(rr[0][0], rr[0][1], ["portable_nz%s_%s" % (w, name)], "mem-null", 6)
            return
        self.edit(rr[0][0], rr[0][1], ["SIM_NZ%s(" % w.upper(), rr[0], ")"], "mem-null", 6)

    def load(self, cast: dict, L: dict, depth: int) -> None:
        if _strip(L).get("kind") == "RecoveryExpr":
            self.expr(_strip(L), depth, False)
            return
        if (self.is_memory(L) and scalar(self.tyof(cast)) is None and is_record(_ty(cast)) and "<" not in _ty(cast)
                and _strip(L).get("kind") != "RecoveryExpr"):
            # a struct or union read whole (a copy's source, an argument or result by value): a byte copy from
            # its place, through SIM_NZ as any read (class mem-null)
            self.null_root(L)
            self.record_place(L, False)
            self.lvalue(L, depth)
            return
        if not self.is_memory(L) or scalar(self.tyof(cast)) is None:
            self.lvalue(L, depth)
            return
        self.null_root(L)
        s = _strip(L)
        if s.get("kind") == "MemberExpr" and s.get("referencedMemberDecl") in self.bitfields:
            self.bitfield_load(cast, s, depth)
            return
        rr = self.ranges(s, [])
        if rr is None:
            self.problem("load not located", L)
            self.lvalue(L, depth)
            return
        parts = self.load_parts(cast if scalar(self.tyof(L)) is None else L, rr[0])
        if parts is None:
            self.lvalue(L, depth)
            return
        self.edit(rr[0][0], rr[0][1], parts, "mem-load", 0)
        self.lvalue(L, depth)

    def record_place(self, L: dict, write: bool) -> None:
        """mem-record: a struct or union copied whole from or into memory is a byte copy that no sim_ld/sim_st
        spells, so its place is spelt SIM_LCR(place) (read) or SIM_LCW(place) (written): the place itself, in
        parentheses, in every unit; in a unit compiled with SIM_LC_TRACKED (sim_mem.h, sim/lc-tracked.tsv: the units
        the per-machine rollback records the locked cache in) the place through SIM_LC as any access.
        A compound literal copied whole needs no place: it is a fresh temporary that compound_literal() already
        builds in the arena's byte order (mem-init, each element stored as a named object's would be), it is
        never in the locked cache, and a statement expression has no address for SIM_LC to take. Before
        2026-11-22 each such copy was a row of unlocated-known.tsv (47 more at the d81aab3f pin)."""
        if _strip(L).get("kind") == "CompoundLiteralExpr":
            return
        rr = self.ranges(_strip(L), [])
        if rr is None:
            self.problem("record copy not located", L)
            return
        self.edit(rr[0][0], rr[0][1], ["SIM_LCW(" if write else "SIM_LCR(", rr[0], ")"], "mem-record", 1)

    def bitfield_load(self, cast: dict, m: dict, depth: int) -> None:
        bf = self.bitfields[m["referencedMemberDecl"]]
        base = _kids(m)[0]
        rr = self.ranges(m, [base])
        if rr is None:
            self.problem("bitfield load not located", m)
            return
        rw, (rb,) = rr
        arrow = "->" if m.get("isArrow") else "."
        self.edit(rw[0], rw[1], [bf_get(bf, ["&(", rb, ")" + arrow + bf["unit"]])], "mem-bitfield", 0)
        self.expr(base, depth, False)

    @staticmethod
    def _function_value(R: dict) -> bool:
        """R is a function's address however the C spells it: `fn`, `&fn`, `(void *)fn`, `(u32)fn` (parens and casts
        looked through)"""
        n = R
        while True:
            n = _strip(n)
            k = n.get("kind")
            if k in ("ImplicitCastExpr", "CStyleCastExpr") and _kids(n):
                n = _kids(n)[0]
                continue
            if k == "UnaryOperator" and n.get("opcode") == "&" and _kids(n):
                n = _kids(n)[0]
                continue
            break
        return n.get("kind") == "DeclRefExpr" and (n.get("referencedDecl") or {}).get("kind") == "FunctionDecl"

    def store(self, n: dict, L: dict, R: dict, depth: int, unused: bool) -> None:
        s = _strip(L)
        self.null_root(L, True)
        rr = self.ranges(n, [L, R])
        if rr is None:
            self.problem("store not located", n)
            self.lvalue(L, depth)
            self.expr(R, depth, False)
            return
        rw, (rl, rv) = rr
        if not self.w.between(rl[1], rv[0], "="):
            self.problem("store not located", n)
            self.lvalue(L, depth)
            self.expr(R, depth, False)
            return
        if s.get("kind") == "MemberExpr" and s.get("referencedMemberDecl") in self.bitfields:
            bf = self.bitfields[s["referencedMemberDecl"]]
            base = _kids(s)[0]
            rb = self.ranges(s, [base])
            if rb is None:
                self.problem("bitfield store not located", n)
                return
            arrow = "->" if s.get("isArrow") else "."
            a = "_sa%d" % depth
            parts = ["({ __auto_type " + a + " = &(", rb[1][0], ")" + arrow + bf["unit"] + "; ",
                     bf_set(bf, a, [rv]), "; "] + ([] if unused else [bf_get(bf, [a]), "; "]) + ["})"]
            self.edit(rw[0], rw[1], parts, "mem-bitfield", 0)
            self.expr(base, depth + 1, False)
            self.expr(R, depth + 1, False)
            return
        # (also a value typed as a function pointer, `void *slot = cb`: in the native program it is a host function,
        # whose guest word is its retail address; SIM_A of it could only fault. toolkit.c fn_3_28378's callback)
        fn = self._function_value(R) or self.is_function(R)
        if unused:
            parts = self.store_parts(L, rl, [rv], fn)
        else:
            a = "_sa%d" % depth
            lv = "(*" + a + ")"
            parts = ["({ __auto_type " + a + " = &(", rl, "); "] + self.store_parts(L, lv, [rv], fn) + ["; "] \
                + self.load_parts(L, lv) + ["; })"]
        self.edit(rw[0], rw[1], parts, "mem-store", 0)
        self.lvalue(L, depth + 1)
        self.expr(R, depth + 1, False)

    def rmw_node(self, n: dict, L: dict, R: Optional[dict], depth: int, unused: bool) -> None:
        s = _strip(L)
        if s.get("kind") == "MemberExpr" and s.get("referencedMemberDecl") in self.bitfields:
            self.problem("bitfield compound assignment", n)
            return
        rr = self.ranges(n, [L] + ([R] if R else []))
        if rr is None:
            self.problem("compound assignment not located", n)
            self.lvalue(L, depth)
            if R:
                self.expr(R, depth, False)
            return
        rw, rs = rr
        op = n.get("opcode")
        self.null_root(L, True)
        self.rmw.append({"whole": rw, "L": rs[0], "R": rs[1] if R else None, "op": op,
                         "post": bool(n.get("isPostfix")), "unused": unused, "depth": depth, "node": L})
        self.lvalue(L, depth + 1)
        if R:
            self.expr(R, depth + 1, False)

    def convert(self, n: dict, op: dict, depth: int) -> None:
        kind = n.get("castKind")
        t = self.tyof(n)
        if n.get("kind") == "CStyleCastExpr":
            rr = self.ranges(n, [_strip(op)])
        else:
            rr = self.ranges(_strip(op), [_strip(op)])
        if rr is None and kind == "PointerToIntegral" and _null_constant(op):
            # a null pointer constant made an integer (d81aab3f's bg_aur `fn_80074A7C(NULL)`, NULL a header's macro,
            # so not editable here): 0 as it is, no SIM_A needed
            self.expr(op, depth, False)
            return
        if rr is None:
            self.problem("pointer/integer cast not located", n)
            self.expr(op, depth, False)
            return
        rw, (ro,) = rr
        inner = _strip(op)
        if kind == "PointerToIntegral" and _offsetof(op):
            return                                        # an offset: the C's own value is right natively
        if kind == "PointerToIntegral" and inner.get("kind") == "CStyleCastExpr" and \
                inner.get("castKind") == "IntegralToPointer" and _kids(inner):
            # `(u32)(void *)x` (or a pointer cast passed where an integer is taken): no address changes hands
            r2 = self.ranges(n, [_kids(inner)[0]])
            if r2 is not None:
                self.edit(rw[0], rw[1], ["("] + ([] if n.get("kind") != "CStyleCastExpr" else
                                                 ["(" + spell(parse_type(_ty(n, True)) or Ty("base", None, "unsigned int")) + ")"])
                          + [r2[1][0], ")"], "mem-cast", 3)
                self.expr(_kids(inner)[0], depth, False)
                return
        if n.get("id") in self.pass_pointer:
            self.edit(rw[0], rw[1], [ro], "mem-call", 3)       # an indirect call's pointer argument (indirect_call)
            self.expr(op, depth, False)
            return
        if kind == "IntegralToPointer":
            if t is not None and t.kind == "ptr" and t.inner.kind == "fn":
                F = self.fn_spelling(n)
                if F is None:
                    self.problem("function pointer type with no name", n)
                    self.expr(op, depth, False)
                    return
                parts = ["SIM_FN(" + F + ", ", ro, ")"]
            else:
                T = self.pointee_spelling(n)
                if T is None:
                    self.problem("pointee type with no name", n)
                    T = "void"
                parts = ["SIM_PA(" if n.get("id") in self.addr_casts else "SIM_P(", T + ", ", ro, ")"]
        else:
            ot = self.tyof(op)
            fn = ot is not None and ot.kind == "ptr" and ot.inner.kind == "fn" or self.is_function(op)
            parts = ["SIM_FA(" if fn else "SIM_A(", ro, ")"]
            if n.get("kind") == "CStyleCastExpr":
                b = base_text(t) if t is not None and t.kind == "base" else ""
                if b not in ("unsigned int", "int"):
                    parts = ["((" + (spell(parse_type(_ty(n, True)) or t)) + ")"] + parts + [")"]
        self.edit(rw[0], rw[1], parts, "mem-cast", 3)
        self.expr(op, depth, False)

    def cast_type(self, n: dict, op: dict) -> None:
        """`(T **)x`: the pointers the pointee holds are 4 bytes."""
        t = self.tyof(n)
        if t is None or n.get("castKind") in ("IntegralToPointer",):
            return
        nt = r_host(t)
        if nt == t:
            return
        rw = self.w.range(n, 0)
        ro = self.w.range(op, 0)
        if rw is None or ro is None:
            self.problem("cast to a pointer to a pointer not located", n)
            return
        head = self.text[rw[0]:ro[0]].rstrip()
        if not (head.startswith("(") and head.endswith(")")):
            self.problem("cast to a pointer to a pointer not located", n)
            return
        self.edit(rw[0] + 1, rw[0] + len(head) - 1, [spell(nt)], "mem-decl", 5)


def is_record(t: str) -> bool:
    """A struct or union by value (clang's desugared spelling; a typedef of an unnamed struct keeps its name, so any
    plain type that is not a scalar or void is one)."""
    pt = parse_type(re.sub(r"\b(const|volatile)\b", "", t).strip())
    return pt is not None and pt.kind == "base" and scalar(pt) is None and base_text(pt) not in ("void", "...", "")


def bf_get(bf: dict, unit: list) -> list:
    """A bitfield's value: stage 2's sim_bf_get32 for a 32-bit unit, portable.h's for 8 and 16 bits."""
    if bf["bytes"] == 4:
        return ["sim_bf_gets32(" if bf["signed"] else "sim_bf_get32("] + unit + [", %d, %d)" % (bf["msb"], bf["width"])]
    return ["portable_bf_get%s%d(" % ("s" if bf["signed"] else "", 8 * bf["bytes"])] + unit \
        + [", %d, %d)" % (bf["msb"], bf["width"])]


def bf_set(bf: dict, unit: str, value: list) -> list:
    fn = "sim_bf_set32(" if bf["bytes"] == 4 else "portable_bf_set%d(" % (8 * bf["bytes"])
    return [fn + unit + ", %d, %d, " % (bf["msb"], bf["width"])] + value + [")"]


def merge(mp: MemPass, edits: List[tuple]) -> List[tuple]:
    """The other passes' edits with the compound assignments of memory written through one address: an fma,
    fctiwz or shift edit of `L op= R` (parts [L, " = f(", ..., L, ...]) becomes the value stored."""
    by_range: Dict[Tuple[int, int], int] = {}
    for i, e in enumerate(edits):
        by_range.setdefault((e[0], e[1]), i)
    drop = set()
    out = []
    for r in mp.rmw:
        rw, rl, rv = tuple(r["whole"]), tuple(r["L"]), r["R"]
        a = "_sa%d" % r["depth"]
        lv = "(*" + a + ")"
        L = r["node"]
        load = mp.load_parts(L, lv)
        if load is None:
            mp.problem("compound assignment of a type with no load", L)
            continue
        value = None
        i = by_range.get(rw)
        if i is not None:
            parts = edits[i][2]
            if parts and tuple(parts[0]) == rl and isinstance(parts[1], str) and parts[1].startswith(" = "):
                value = [parts[1][3:]] + [load if (not isinstance(p, str) and tuple(p) == rl) else [p]
                                          for p in parts[2:]]
                value = [x for v in value for x in (v if isinstance(v, list) else [v])]
                drop.add(i)
        k = scalar(mp.tyof(L))
        if value is None:
            if r["op"] in ("++", "--"):
                value = load + [" " + r["op"][0] + " 1"]
            else:
                value = load + [" " + r["op"][:-1] + " (", tuple(rv), ")"]
        if r["op"] in ("++", "--") and r["post"] and not r["unused"]:
            o = "_so%d" % r["depth"]
            parts = ["({ __auto_type " + a + " = &(", rl, "); __auto_type " + o + " = "] + load + ["; "] \
                + mp.store_parts(L, lv, [o + " " + r["op"][0] + " 1"]) + ["; " + o + "; })"]
        else:
            parts = ["({ __auto_type " + a + " = &(", rl, "); "] + mp.store_parts(L, lv, value) + ["; "]
            if not r["unused"]:
                parts += load + ["; "]
            parts += ["})"]
        out.append((rw[0], rw[1], parts, "mem-rmw", 1))
        mp.counts["mem-rmw"] = mp.counts.get("mem-rmw", 0) + 1
    return [e for i, e in enumerate(edits) if i not in drop] + out


def signatures_split(ty: str):
    import signatures
    return signatures.split_params(ty)


# ------------------------------------------------------------------------------------- signatures (item 6)
def width_edits(defs: Dict[str, str], calls: List[list], protos: List[list]) -> Tuple[List[tuple], Dict[str, int]]:
    """A function whose declarations disagree on a pointer and a 32-bit integer (tables/signatures.tsv, `width`):
    the definition wins. Each other declaration takes the definition's widths (`uint32_t` / `void *`) and each call
    converts what it passes and gets: a guest address both ways (SIM_A / SIM_P)."""
    import signatures
    edits: List[tuple] = []
    count: Dict[str, int] = {}

    def kind(t: str) -> str:
        """P a data pointer, F a function pointer, I a 32-bit integer, N a narrower integer (char, short: converted
        only where the definition takes a data pointer), else - (never converted)."""
        k = scalar(parse_type(t))
        return "P" if k == "p" else "F" if k == "fp" else "I" if k == "i4" else "N" if k in ("i1", "i2") else "-"

    def def_kinds(ty: str) -> List[str]:
        sp = signatures.split_params(ty)
        return [kind(t) for t in sp[1]] if sp else []

    def by_register(view: List[str], dparams: List[str]) -> List[Optional[int]]:
        """For each parameter of a declaration (classes `view`), the definition's parameter in the same register:
        integers and pointers fill r3.. and floats f1.. independently (as the native ABIs fill their two banks),
        so `(float, int)` and `(int, float)` agree. Positional when a long long or a struct by value is involved."""
        if any(c in ("L", "S", "...") for c in view + dparams):
            return [i if i < len(dparams) else None for i in range(len(view))]
        bank = lambda c: "f" if c in ("F", "D") else "g"
        where: Dict[Tuple[str, int], int] = {}
        seen: Dict[str, int] = {}
        for i, c in enumerate(dparams):
            b = bank(c)
            where[(b, seen.get(b, 0))] = i
            seen[b] = seen.get(b, 0) + 1
        out: List[Optional[int]] = []
        seen = {}
        for c in view:
            b = bank(c)
            out.append(where.get((b, seen.get(b, 0))))
            seen[b] = seen.get(b, 0) + 1
        return out
    for name, whole, args, arg_types, ret_type, pointee, *rest in calls:
        d = signatures.shape(defs.get(name, "")) if name in defs else None
        if d is None:
            continue
        dret, dparams, _ = d
        dk = def_kinds(defs[name])
        fnargs = rest[0] if rest else [False] * len(args)
        records = rest[1] if len(rest) > 1 else [False] * len(args)
        hit = False
        slot = by_register([signatures.cls(t) for t in arg_types], dparams)
        for i, (rg, t) in enumerate(zip(args, arg_types)):
            j = slot[i]
            if j is None or rg is None or j >= len(dk):
                continue
            v, dj, fa = kind(t), dk[j], fnargs[i]
            if records[i] and dj in ("P", "I"):
                # a struct by value where the definition takes a pointer: MWCC passes an aggregate as a pointer to a
                # copy (class 1 of the native program), so the call passes a copy's address on the sim's stack. Where
                # the definition takes a 32-bit integer (the colour-by-reference rows of site-overrides.tsv:
                # GXSetTevColor's `u32 fzgx_color`), that integer is the same copy's guest address (customize.rel's
                # fn_3_BF1C passed its colour's bytes, read as the address 0xA0000000: the emblem editor's fault)
                copy = ["({ __auto_type portable_v_ = (", tuple(rg), "); __typeof__(portable_v_) "
                        "*portable_c_ = __builtin_alloca(sizeof portable_v_); *portable_c_ = portable_v_; "
                        "(void *)portable_c_; })"]
                # the copy is the outermost edit of its range (priority 8): it takes the argument's value whatever
                # else rewrote it, a compound literal's statement expression too (name_entry's fn_10_261E4 passes
                # `(Color){...}` to fn_800081C8: at 4 the literal's edit was the outer one and the copy was dropped)
                edits.append((rg[0], rg[1], copy if dj == "P" else ["SIM_A("] + copy + [")"], "mem-signature", 8))
                hit = True
                continue
            # a function passed as a data pointer or an integer is code: its retail address where the definition
            # takes an integer, the arena's bytes there where it takes a data pointer, itself where it takes a
            # function pointer (the native function: the callee calls it or stores it with SIM_FA)
            if v == "F" and dj == "I" or v == "P" and fa and dj == "I":
                part = ["SIM_FA(", tuple(rg), ")"]
            elif v == "F" and dj == "P":
                part = ["SIM_P(void, SIM_FA(", tuple(rg), "))"]
            elif v == "P" and dj == "I":
                part = ["SIM_A(", tuple(rg), ")"]
            elif v in ("I", "N") and dj == "P":
                # a char or short where the definition takes a pointer too (native/classic-ta-crash: custom_memcard's
                # fn_1_132774 declares fn_1_13750C(s32, s32, s16, s16), defined with four void *: the s16 went in
                # edx's low 16 bits over the register's stale ones, and the callee's SIM_A stopped the program on
                # 0x80630006). The Gekko's register holds the value converted to the declared type and extended as
                # it says (extsh / lha / lbz): the range is the argument under the call's implicit conversion (fn_1_132774
                # passes a u32 read to an s16), so the narrow type is spelt, then SIM_P's u32 extends it the same way
                part = ["SIM_P(void, ", tuple(rg), ")"] if v == "I" else ["SIM_P(void, (" + t + ")(", tuple(rg), "))"]
            elif v == "I" and dj == "F":
                part = ["(void *)SIM_FN(sim_fn_any, ", tuple(rg), ")"]
            elif v == "P" and dj == "F" and not fa:
                part = ["(void *)SIM_FN(sim_fn_any, SIM_A(", tuple(rg), "))"]
            else:
                continue
            edits.append((rg[0], rg[1], part, "mem-signature", 4))
            hit = True
        v = kind(ret_type)
        if v == "P" and dret == "I":
            edits.append((whole[0], whole[1], ["SIM_P(" + (pointee or "void") + ", ", tuple(whole), ")"],
                          "mem-signature", 2))
            hit = True
        elif v == "I" and dret == "P":
            edits.append((whole[0], whole[1], ["SIM_A(", tuple(whole), ")"], "mem-signature", 2))
            hit = True
        if hit:
            count[name] = count.get(name, 0) + 1
    seen = set()
    for name, ret, params, fty, *more in protos:
        host_ret = more[1] if len(more) > 1 else None   # MemFile.return_host: a pointer to pointers returned
        d = signatures.shape(defs.get(name, "")) if name in defs else None
        if d is None:
            if host_ret and ret is not None:
                edits.append((ret[0], ret[1], [host_ret], "mem-decl", 5))
            continue
        dret, dparams, _ = d
        dk = def_kinds(defs[name])
        dsp = signatures.split_params(defs[name])
        dsc = [scalar(parse_type(t)) for t in dsp[1]]
        slot = by_register([signatures.cls(p[2]) for p in params], dparams)
        for i, (pr, pname, t, *rec) in enumerate(params):
            j = slot[i]
            if j is None or pr is None or j >= len(dk):
                continue
            v = kind(t)
            record = rec[0] if rec else is_record(t)
            if record and dk[j] == "P":
                edits.append((pr[0], pr[1], ["void *" + pname], "mem-signature", 5))
            elif record and dk[j] == "I":
                edits.append((pr[0], pr[1], [("uint32_t " + pname).strip()], "mem-signature", 5))
            elif v in ("P", "F") and dk[j] == "I":
                edits.append((pr[0], pr[1], [("uint32_t " + pname).strip()], "mem-signature", 5))
            elif v == "I" and dk[j] in ("P", "F") or v == "N" and dk[j] == "P":
                edits.append((pr[0], pr[1], ["void *" + pname], "mem-signature", 5))
            elif v == "F" and dk[j] == "P":
                edits.append((pr[0], pr[1], ["void *" + pname], "mem-signature", 5))
            elif j < len(dsc) and {scalar(parse_type(t)), dsc[j]} == {"f", "d"}:
                # a float where the definition reads a double, or the reverse (signatures.py `float`): the Gekko's
                # float registers hold doubles, so the callee reads the value whichever the caller declared; natively
                # a float's 32 bits are not a double's (fn_80088624's fn_80087E80(f32), defined f64: the callee read
                # stale register bits). The definition's type: the call converts what it passes
                edits.append((pr[0], pr[1], [(dsp[1][j] + " " + pname).strip()], "mem-signature", 5))
                count[name] = count.get(name, 0) + 1
        n_ret = len(edits)
        view = signatures.shape(fty)
        if ret is not None and view is not None:
            # the return type as written before the name (a pointer's `*` included)
            if view[0] == "P" and dret == "I":
                edits.append((ret[0], ret[1], ["uint32_t "], "mem-signature", 5))
            elif view[0] == "I" and dret == "P":
                edits.append((ret[0], ret[1], ["void *"], "mem-signature", 5))
            else:
                vty, dty = parse_type(more[0] if more else signatures.split_params(fty)[0]), parse_type(dsp[0])
                vr, dr = scalar(vty), scalar(dty)
                if dr in ("f", "d") and vr in ("f", "d", "i1", "i2", "i4") and vr != dr:
                    # a float or double result read as the other, or as an integer (fn_80088578, log10, declared
                    # `unsigned int`): natively the callee leaves it in xmm0 and an integer caller reads rax
                    edits.append((ret[0], ret[1], [dsp[0] + " "], "mem-signature", 5))
                    count[name] = count.get(name, 0) + 1
                elif (vr, dr) in (("i4", "i1"), ("i4", "i2"), ("i2", "i1")):
                    # a narrow integer result read wider: the Gekko's callee leaves r3
                    # extended (lbz, clrlwi, extsb), the host's leaves the register's upper bits as they were
                    # (fn_1_ABAC's `s32 fn_1_40BB4(void)`, defined u8: the camera's view word 221 on Linux). The
                    # definition's type: the caller extends the result itself
                    edits.append((ret[0], ret[1], [dsp[0] + " "], "mem-signature", 5))
                    count[name] = count.get(name, 0) + 1
        if host_ret and ret is not None and len(edits) == n_ret and dret == "P":
            edits.append((ret[0], ret[1], [host_ret], "mem-decl", 5))
    out = []
    for e in edits:
        if (e[0], e[1], e[4]) not in seen:
            seen.add((e[0], e[1], e[4]))
            out.append(e)
    return out, count
