# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The text passes: mechanical rewrites that need no types.

Every edit carries a change class; the classes are the rows of the gate's table (diffcheck.py checks
the result against them independently of this file).

    pool        the matching harness: functions placed in the `.fzgxpool` code section (pool primers,
                layout primers) and the `fzgx_pool_*` objects only they name
    pragma      `#pragma` lines (MWCC's optimiser and section controls); `#pragma pack` stays (layout)
    declspec    `__declspec(...)`
    absolute    MWCC's absolute-address declarations, `extern T x : 0xADDR;`
    intrinsic   MWCC intrinsics -> ppc/ppc_ops.h helpers
    mtx         calls into the DOL's matrix library -> ppc_mtx_<name>; the unit's own prototypes of them go
    mtx-arity   a call through an unprototyped matrix entry with more arguments than the entry reads (font.c's
                `lbl_8006E1B0(arg0, &vector, arg1)`: the kernel reads r3 and r4): the extra arguments go
    long        `long` is 32 bits in retail: `long` -> `int`, `long double` -> `double`
    ppc-decl    a unit's own prototype of a function stage 1 writes in C (names.STAGE1_FUNCTIONS)
    include     the generated unit's own include lines
"""
from __future__ import annotations

import re
from pathlib import Path
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Set, Tuple

import names
from clex import Edits, Tok, kr_head, lex, top_level

POOL_SECTION = ".fzgxpool"
SECTION_PRAGMA_RE = re.compile(r'#\s*pragma\s+section\s+code_type(?:\s+"([^"]*)")?\s*$')
PRAGMA_RE = re.compile(r"#\s*pragma\b")
FP_CONTRACT_RE = re.compile(r"#\s*pragma\s+fp_contract\s+(\w+)")
OPT_LEVEL_RE = re.compile(r"#\s*pragma\s+optimization_level\s+(\w+)")
PUSH_POP_RE = re.compile(r"#\s*pragma\s+(push|pop)\b")
# kept: `#pragma pack` sets struct layout, and clang reads MWCC's spellings of it (pack(1), pack(), push/pop)
KEEP_PRAGMA_RE = re.compile(r"#\s*pragma\s+pack\b")
NOT_DECL_START = {"return", "else", "do", "goto", "case", "sizeof", "if", "while", "for", "switch", "default"}


@dataclass
class Result:
    text: str
    counts: Dict[str, int]
    mtx_protos: Dict[str, List[str]] = field(default_factory=dict)    # entry -> prototypes the unit declared
    mtx_sites: Dict[str, int] = field(default_factory=dict)           # entry -> uses left in the unit
    contract_off: List[Tuple[int, int]] = field(default_factory=list)  # source ranges MWCC did not contract in
    edits: Optional[Edits] = None                                      # not applied yet: the type passes add theirs
    head: str = ""                                                     # include lines the unit gets first
    notes: List[str] = field(default_factory=list)
    addr32: List[Tuple[str, str]] = field(default_factory=list)       # (object, symbol whose address it holds)


def _decl_name(toks: List[Tok], a: int, b: int) -> Optional[str]:
    """The declared name of a top-level declaration: the identifier before the first `(`, `[`, `=`, `;` or `:`
    at depth 0 that is not inside `__declspec(...)`/`__attribute__(...)`/`__typeof__(...)` (a return type the
    portable voidret class spells so: astpass)."""
    i = a
    last = None
    while i <= b:
        t = toks[i]
        if t.kind == "id" and t.text in ("__declspec", "__attribute__", "__typeof__"):
            i = _skip_parens(toks, i + 1) + 1
            continue
        if t.kind == "punct" and t.depth == toks[a].depth:
            if t.text == "(":
                # `(*name)(...)`: a pointer declarator
                if i + 2 <= b and toks[i + 1].text == "*" and toks[i + 2].kind == "id" and last is not None:
                    return toks[i + 2].text
                return last
            if t.text in ("[", "=", ";", ":", ","):
                return last
            if t.text == "{":
                # struct/union/enum body: the declared name comes after it
                j = i
                while j <= b and not (toks[j].text == "}" and toks[j].depth == toks[a].depth):
                    j += 1
                i = j + 1
                last = None
                continue
        if t.kind == "id":
            last = t.text
        i += 1
    return last


def _skip_parens(toks: List[Tok], i: int) -> int:
    """Index of the `)` matching the `(` at toks[i]."""
    if i >= len(toks) or toks[i].text != "(":
        return i - 1
    p = toks[i].paren
    j = i + 1
    while j < len(toks) and not (toks[j].text == ")" and toks[j].paren == p):
        j += 1
    return j


def _is_function_def(toks: List[Tok], a: int, b: int) -> bool:
    if toks[b].text != "}":
        return False
    for i in range(a, b + 1):
        if toks[i].text == "{" and toks[i].depth == toks[a].depth:
            if i > a and toks[i - 1].text == ";":
                return kr_head(toks, a, i)       # an old-style definition (clex.kr_head)
            return i > a and toks[i - 1].text in (")", "]")
    return False


def strip_harness(src: str, ed: Edits, toks: List[Tok]) -> Set[int]:
    """Remove the functions of the `.fzgxpool` section and then the `fzgx_pool_*` objects nothing else names.
    Returns the indices of removed tokens."""
    tl = top_level(toks)
    section = ".text"
    saved: List[str] = []
    removed: Set[int] = set()
    harness: List[Tuple[int, int]] = []
    for a, b in tl:
        t = toks[a]
        if t.kind == "pp":
            m = SECTION_PRAGMA_RE.match(t.text)
            if m:
                section = m.group(1) or ".text"      # `#pragma section code_type` alone: back to the default
            m = PUSH_POP_RE.match(t.text)
            if m:
                if m.group(1) == "push":
                    saved.append(section)
                elif saved:
                    section = saved.pop()
            continue
        if not _is_function_def(toks, a, b):
            continue
        spec = None
        for i in range(a, b):
            if toks[i].text == "__declspec" and toks[i + 1].text == "(" and toks[i + 2].text == "section":
                spec = toks[i + 3].text.strip('"')
            if toks[i].text == "{":
                break
        if (spec or section) == POOL_SECTION:
            harness.append((a, b))
    # a function in the section that code outside it names is not the harness's: a static inline helper the block
    # defines between its primers (bg_lig.c fn_1_D6C10's D6C10InitialVelocity), which MWCC inlines into .text
    while True:
        inside = set()
        for a, b in harness:
            inside.update(range(a, b + 1))
        named = {t.text for i, t in enumerate(toks) if t.kind == "id" and i not in inside}
        keep = [(a, b) for a, b in harness if _decl_name(toks, a, b) in named]
        if not keep:
            break
        harness = [h for h in harness if h not in keep]
    for a, b in harness:
        removed.update(range(a, b + 1))
        ed.delete_lines(toks[a].start, toks[b].end, "pool")
    # objects of the harness: defined at top level, named fzgx_pool_*, named nowhere in what remains
    # a macro that pastes a name (font.c's `#define CHAR_TABLE(addr) ((..)fzgx_pool_rodata_##addr)`) names every
    # object of that prefix
    pasted = [m.group(1) for t in toks if t.kind == "pp" for m in re.finditer(r"\b(fzgx_pool_\w*)\s*##", t.text)]
    changed = True
    while changed:
        changed = False
        used: Dict[str, int] = {}
        for i, t in enumerate(toks):
            if i in removed:
                continue
            if t.kind == "id":
                used[t.text] = used.get(t.text, 0) + 1
            elif t.kind == "pp" and "fzgx_pool_" in t.text:
                for w in re.findall(r"[A-Za-z_]\w*", t.text):     # a macro that names the object is a use
                    used[w] = used.get(w, 0) + 1
        for a, b in tl:
            if a in removed or toks[a].kind == "pp" or _is_function_def(toks, a, b):
                continue
            if toks[a].text in ("typedef",):
                continue
            name = _decl_name(toks, a, b)
            if not name or not name.startswith("fzgx_pool_") or any(name.startswith(p) for p in pasted):
                continue
            inside = sum(1 for i in range(a, b + 1) if toks[i].kind == "id" and toks[i].text == name)
            if used.get(name, 0) == inside:
                removed.update(range(a, b + 1))
                ed.delete_lines(toks[a].start, toks[b].end, "pool")
                changed = True
    return removed


def strip_pragmas(ed: Edits, toks: List[Tok], removed: Set[int]) -> List[Tuple[int, int]]:
    """Delete every #pragma. Returns the source ranges in which MWCC's contraction was off
    (`fp_contract off`, `optimization_level 0`), for the fused multiply-add pass."""
    off_ranges: List[Tuple[int, int]] = []
    contract = True
    level0 = False
    stack: List[Tuple[bool, bool]] = []
    start: Optional[int] = None
    end_of_text = toks[-1].end if toks else 0

    def state_change(pos: int) -> None:
        nonlocal start
        is_off = (not contract) or level0
        if is_off and start is None:
            start = pos
        elif not is_off and start is not None:
            off_ranges.append((start, pos))
            start = None

    for i, t in enumerate(toks):
        if t.kind != "pp" or not PRAGMA_RE.match(t.text):
            continue
        m = FP_CONTRACT_RE.match(t.text)
        if m:
            contract = m.group(1) != "off"       # `on` and `reset` (the build's default is on)
        m = OPT_LEVEL_RE.match(t.text)
        if m:
            level0 = m.group(1) == "0"
        m = PUSH_POP_RE.match(t.text)
        if m:
            if m.group(1) == "push":
                stack.append((contract, level0))
            elif stack:
                contract, level0 = stack.pop()
        state_change(t.start)
        if i not in removed and not KEEP_PRAGMA_RE.match(t.text):
            ed.delete_lines(t.start, t.end, "pragma")
    if start is not None:
        off_ranges.append((start, end_of_text))
    return off_ranges


def strip_declspec(ed: Edits, toks: List[Tok], removed: Set[int]) -> None:
    for i, t in enumerate(toks):
        if i in removed or t.kind != "id" or t.text != "__declspec":
            continue
        j = _skip_parens(toks, i + 1)
        end = toks[j].end
        # one following blank goes with it
        if ed.src[end:end + 1] == " ":
            end += 1
        ed.replace(t.start, end, "", "declspec")


def strip_absolute(ed: Edits, toks: List[Tok], removed: Set[int]) -> None:
    """`extern T name : ADDRESS;` at top level -> `extern T name;`"""
    for a, b in top_level(toks):
        if a in removed or toks[a].kind == "pp" or toks[b].text != ";":
            continue
        if any(toks[i].text in ("{", "?") for i in range(a, b)):
            continue
        for i in range(a, b):
            if toks[i].text == ":" and toks[i].paren == toks[a].paren:
                s = toks[i].start
                while s > 0 and ed.src[s - 1] == " ":
                    s -= 1
                ed.replace(s, toks[b].start, "", "absolute")
                break


def rename_intrinsics(ed: Edits, toks: List[Tok], removed: Set[int], counts_new: Dict[str, int]) -> None:
    for i, t in enumerate(toks):
        if i in removed or t.kind != "id":
            continue
        new = names.INTRINSICS.get(t.text)
        if new is None:
            continue
        ed.replace(t.start, t.end, new, "intrinsic", mask="keep")
        counts_new[new] = counts_new.get(new, 0) + 1


def _statement_bounds(toks: List[Tok], i: int) -> Tuple[int, int]:
    """(first, last) token of the statement or declaration holding toks[i] (bounded by `;`, `{`, `}`)."""
    a = i
    while a > 0:
        p = toks[a - 1]
        if p.kind == "pp" or (p.kind == "punct" and p.text in (";", "{", "}") and p.paren <= toks[i].paren
                              and (p.text != ";" or p.paren == 0 or p.paren < toks[i].paren)):
            break
        a -= 1
    b = i
    while b < len(toks) - 1:
        t = toks[b]
        if t.kind == "punct" and t.text == ";" and t.paren == toks[a].paren:
            break
        if toks[b + 1].kind == "pp":
            break
        b += 1
    return a, b


def is_prototype(toks: List[Tok], i: int) -> Optional[Tuple[int, int]]:
    """If the identifier toks[i] is being declared as a function (a prototype statement), its (first, last)
    token; None when it is a use."""
    if i + 1 >= len(toks) or toks[i + 1].text != "(":
        return None
    a, b = _statement_bounds(toks, i)
    if toks[b].text != ";" or a == i:
        return None
    if toks[i].paren != toks[a].paren:
        return None
    for k in range(a, i):
        t = toks[k]
        if t.kind == "id":
            if t.text in NOT_DECL_START:
                return None
        elif not (t.kind == "punct" and t.text == "*"):
            return None
    close = _skip_parens(toks, i + 1)
    # after the parameter list only `;` (or attributes) may follow
    if any(toks[k].text in ("=", "{") for k in range(close, b + 1)):
        return None
    if close + 1 != b:
        return None
    return a, b


def prototype_list(toks: List[Tok], i: int) -> Optional[Tuple[int, int, List[int]]]:
    """If the identifier toks[i] is one of the functions a prototype statement with several declarators declares
    (`extern u32 A(u32),B(u32);`), the statement's (first, last) token and the index of every declared name; None
    otherwise (a use, a one-declarator prototype: is_prototype, or a list holding anything but functions)."""
    if i + 1 >= len(toks) or toks[i + 1].text != "(":
        return None
    a, b = _statement_bounds(toks, i)
    if toks[b].text != ";" or toks[a].paren != toks[i].paren:
        return None
    k = a
    while k < b and (toks[k].kind == "id" or toks[k].text == "*") and toks[k + 1].text != "(":
        if toks[k].kind == "id" and toks[k].text in NOT_DECL_START:
            return None
        k += 1
    if k == a or toks[k].kind != "id":
        return None
    names_at: List[int] = []
    while True:
        if toks[k].kind != "id" or toks[k + 1].text != "(":
            return None
        names_at.append(k)
        close = _skip_parens(toks, k + 1)
        if close + 1 == b:
            break
        if close + 1 > b or toks[close + 1].text != ",":
            return None
        k = close + 2
        while k < b and toks[k].text == "*":
            k += 1
    if len(names_at) < 2 or i not in names_at:
        return None
    return a, b, names_at


def rename_mtx(ed: Edits, toks: List[Tok], removed: Set[int], mtx: Set[str], res: Result) -> None:
    done: Set[int] = set()
    for i, t in enumerate(toks):
        if i in removed or i in done or t.kind != "id" or t.text not in mtx:
            continue
        # a statement declaring several functions, all of them mtx entries, goes like a one-name prototype (the
        # ppc_mtx.h prototypes hold; sel_static_disp's fn_1_14267C declared rotate_z and rotate_x in one); a list with
        # other names in it keeps its renames below and clang judges it
        many = prototype_list(toks, i)
        if many and all(toks[n].text in mtx for n in many[2]):
            a, b, _ = many
            text = " ".join(x.text for x in toks[a:b + 1])
            for n in many[2]:
                res.mtx_protos.setdefault(toks[n].text, []).append(text)
            ed.delete_lines(toks[a].start, toks[b].end, "mtx", mask="keep")
            done.update(range(a, b + 1))
            continue
        proto = is_prototype(toks, i)
        if proto:
            a, b = proto
            text = " ".join(x.text for x in toks[a:b + 1])
            res.mtx_protos.setdefault(t.text, []).append(text)
            ed.delete_lines(toks[a].start, toks[b].end, "mtx", mask="keep")
            done.update(range(a, b + 1))
            continue
        ed.replace(t.start, t.end, names.MTX_PREFIX + stage1_name(mtx, t.text), "mtx", mask="keep")
        res.mtx_sites[t.text] = res.mtx_sites.get(t.text, 0) + 1
        mtx_arity(ed, toks, i, stage1_name(mtx, t.text))


def stage1_name(mtx: Set[str], name: str) -> str:
    """The entry's name in stage 1's ppc_mtx.h: the decomp's, or the declared entry at its address
    (simset.LibraryNames.bind: a decomp pin that names an entry anew)."""
    return mtx.stage1(name) if hasattr(mtx, "stage1") else name


def _mtx_arities() -> Dict[str, int]:
    """Each matrix entry's parameter count, from stage 1's ppc_mtx.h: beside this folder in the repository, or
    $PORTABLE_PPC_MTX for a copy of the generator (sim/gen_tree.sh's)."""
    import os
    out: Dict[str, int] = {}
    h = Path(os.environ.get("PORTABLE_PPC_MTX") or Path(__file__).resolve().parent.parent / "ppc" / "ppc_mtx.h")
    if h.exists():
        for m in re.finditer(r"\b%s(\w+)\s*\(([^)]*)\)\s*;" % names.MTX_PREFIX, h.read_text()):
            ps = m.group(2).strip()
            out[m.group(1)] = 0 if ps in ("", "void") else ps.count(",") + 1
    return out


MTX_ARITY = _mtx_arities()


def mtx_arity(ed: Edits, toks: List[Tok], i: int, entry: Optional[str] = None) -> None:
    n = MTX_ARITY.get(entry or toks[i].text)
    if n is None or i + 1 >= len(toks) or toks[i + 1].text != "(":
        return
    depth, commas, j = 0, [], i + 1
    while j < len(toks):
        x = toks[j].text
        if x in "([{":
            depth += 1
        elif x in ")]}":
            depth -= 1
            if depth == 0:
                break
        elif x == "," and depth == 1:
            commas.append(j)
        j += 1
    if j >= len(toks) or len(commas) < n or n == 0:
        return
    cut = commas[n - 1]
    if any(toks[k].text in ("(", "=", "++", "--", "+=", "-=") for k in range(cut + 1, j)):
        return      # an extra argument with an effect: left for clang to refuse
    ed.replace(toks[cut].start, toks[j].start, "", "mtx-arity", mask="keep")


def drop_stage1_protos(ed: Edits, toks: List[Tok], removed: Set[int], which=None) -> None:
    """A unit's own prototype of a function stage 1 writes (names.STAGE1_FUNCTIONS) goes: stage 1's header
    declares it, so every call is held to that one prototype. So does a unit's own prototype of an intrinsic
    (`extern int __cntlzw(unsigned int);`, names.INTRINSICS): renamed, it would declare stage 1's ppc_* again with
    the decomp's types (main.dol's fn_80005660 did not compile)."""
    which = names.STAGE1_FUNCTIONS if which is None else which
    for i, t in enumerate(toks):
        if i in removed or t.kind != "id" or t.text not in which:
            continue
        proto = is_prototype(toks, i)
        if proto:
            a, b = proto
            ed.delete_lines(toks[a].start, toks[b].end, "ppc-decl")
            removed.update(range(a, b + 1))


DEFINE_RE = re.compile(r"#\s*define\b")
WORD_RE = re.compile(r"[A-Za-z_]\w*")


def rename_in_defines(ed: Edits, toks: List[Tok], removed: Set[int], mtx: Set[str], res: "Result",
                      counts_new: Dict[str, int]) -> None:
    """A macro's body is not lexed with the code; the same renames apply to the words in it."""
    for i, t in enumerate(toks):
        if i in removed or t.kind != "pp" or not DEFINE_RE.match(t.text):
            continue
        body = re.sub(r"/\*.*?\*/", lambda m: " " * len(m.group()), t.text, flags=re.S)
        ws = list(WORD_RE.finditer(body))
        for k, m in enumerate(ws):
            w = m.group()
            s, e = t.start + m.start(), t.start + m.end()
            if w in names.INTRINSICS:
                ed.replace(s, e, names.INTRINSICS[w], "intrinsic", mask="keep")
                counts_new[names.INTRINSICS[w]] = counts_new.get(names.INTRINSICS[w], 0) + 1
            elif w in mtx:
                ed.replace(s, e, names.MTX_PREFIX + stage1_name(mtx, w), "mtx", mask="keep")
                res.mtx_sites[w] = res.mtx_sites.get(w, 0) + 1
            elif w == "long":
                nxt = ws[k + 1].group() if k + 1 < len(ws) else ""
                prev = ws[k - 1].group() if k else ""
                if nxt == "long" or prev == "long":
                    continue
                if nxt == "double":
                    ed.replace(s, t.start + ws[k + 1].start(), "", "long")
                else:
                    ed.replace(s, e, "int", "long")


def narrow_long(ed: Edits, toks: List[Tok], removed: Set[int]) -> None:
    i, n = 0, len(toks)
    while i < n:
        t = toks[i]
        if i in removed or t.kind != "id" or t.text != "long":
            i += 1
            continue
        nxt = toks[i + 1] if i + 1 < n else None
        if nxt is not None and nxt.kind == "id" and nxt.text == "long":
            i += 2                                  # long long stays
            continue
        if nxt is not None and nxt.kind == "id" and nxt.text == "double":
            ed.replace(t.start, nxt.start, "", "long")      # long double is the 64-bit double in retail
            i += 2
            continue
        prev = toks[i - 1] if i > 0 else None
        if nxt is not None and nxt.kind == "id" and nxt.text == "int":
            ed.replace(t.start, nxt.start, "", "long")      # `long int` -> `int`
            i += 2
            continue
        if prev is not None and prev.kind == "id" and prev.text == "int":
            ed.replace(t.start, t.end, "", "long")
        else:
            ed.replace(t.start, t.end, "int", "long")
        i += 1


def run(src: str, mtx: Set[str], is_header: bool = False, add_includes: bool = True) -> Result:
    toks = lex(src)
    ed = Edits(src)
    res = Result("", ed.counts)
    removed = strip_harness(src, ed, toks)
    off = strip_pragmas(ed, toks, removed)
    strip_declspec(ed, toks, removed)
    strip_absolute(ed, toks, removed)
    new_names: Dict[str, int] = {}
    drop_stage1_protos(ed, toks, removed, names.INTRINSICS)
    rename_intrinsics(ed, toks, removed, new_names)
    rename_mtx(ed, toks, removed, mtx, res)
    drop_stage1_protos(ed, toks, removed)
    narrow_long(ed, toks, removed)
    rename_in_defines(ed, toks, removed, mtx, res, new_names)
    if not is_header:
        import compat
        compat.run(ed, toks, res.addr32, removed)
    res.contract_off = off
    res.edits = ed
    if add_includes and not is_header:
        inc = names.PPC_INCLUDES + [names.PORTABLE_INCLUDE]
        res.head = "\n".join(inc) + "\n"
        ed.counts["include"] = ed.counts.get("include", 0) + len(inc)
    res.notes = sorted(new_names)
    return res


def defined_functions(text: str) -> Set[str]:
    """Names of the functions `text` defines at top level."""
    toks = lex(text)
    out: Set[str] = set()
    for a, b in top_level(toks):
        if toks[a].kind != "pp" and _is_function_def(toks, a, b):
            n = _decl_name(toks, a, b)
            if n:
                out.add(n)
    return out


def finish(res: Result) -> str:
    """Apply the unit's edits (after any pass added its own)."""
    res.text = res.head + res.edits.apply()
    return res.text
