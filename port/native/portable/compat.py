# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Rewrites for what MWCC accepts and clang refuses, where the meaning is unambiguous.

    layout-check     the decomp's CHECK_SIZE/CHECK_OFFSET lines (a typedef of a negative-size array when a
                     struct is not retail's size) go under `#if PORTABLE_RETAIL_LAYOUT`: on a 64-bit host
                     a struct with a pointer member is not retail's size until pointers are arena offsets
    addr32           `(u32)symbol` in a static initialiser (retail data that holds addresses): shown to clang as
                     0; not an edit (the memory rule: a global has no definition in the tree, the arena holds its data)
    incomplete-array `extern struct T x[];` where the unit never defines struct T and never names x: dropped
    unprototyped     a function declared both `f()` and with a prototype: the prototypes are dropped, as
                     MWCC calls it the way `f()` allows (more arguments than the prototype names). Not when
                     a parameter is a float: a call through `f()` would pass it as a double natively
    scoped-redecl    a block-scope function declaration that differs from the unit's earlier one: MWCC uses
                     the inner type inside the block; the calls there go through a cast to that type
    knr              a definition in the old style (`u32 f(a, b) void *a; u32 b; {`, font.c's fn_1_5448C): its
                     parameter list in the prototype style (no float parameter: the promotions are the same)
    static-redecl    a file-scope prototype without `static` and a later `static` definition of the same name
                     (ADXB_Create's `void ADXB_Destroy(..);` then `static inline void ADXB_Destroy(..) {..}`): MWCC
                     gives the name the definition's internal linkage; the prototype says `static` too
    param-tag        a struct tag named first inside a file-scope prototype's parameters (bg_san.c's prologue
                     declares `fn_80077B14(struct Sig_..._Arg0 *)` before a block defines the struct): in C that
                     tag's scope is the prototype alone, so clang's later declarations conflict; MWCC takes the
                     file's tag. `struct T;` goes before the first such prototype, which gives it file scope
"""
from __future__ import annotations

import re
from typing import Dict, List, Optional, Set, Tuple

from clex import Edits, Tok, top_level
from textpass import _decl_name, _is_function_def, _skip_parens, is_prototype

INT32_CASTS = {"u32", "s32", "unsigned int", "int", "unsigned long", "long", "unsigned", "uintptr_t"}


def layout_checks(ed: Edits, toks: List[Tok]) -> None:
    macros = set()
    for t in toks:
        if t.kind == "pp":
            m = re.match(r"#\s*define\s+(\w+)\s*\(", t.text)
            if m and re.search(r"\?\s*1\s*:\s*-\s*1\s*\]", t.text):
                macros.add(m.group(1))
    if not macros:
        return
    for a, b in top_level(toks):
        if toks[a].kind == "id" and toks[a].text in macros and toks[b].text == ";":
            s = ed.src.rfind("\n", 0, toks[a].start) + 1
            e = ed.src.find("\n", toks[b].end)
            e = len(ed.src) if e < 0 else e
            ed.replace(s, s, "#if PORTABLE_RETAIL_LAYOUT\n", "layout-check", mask="keep")
            ed.replace(e, e, "\n#endif", "layout-check", count=0, mask="keep")
            ed.mask_only(toks[a].start, toks[b].end)


def addr32(ed: Edits, toks: List[Tok], sites: List[Tuple[str, str]], removed: Set[int]) -> None:
    for a, b in top_level(toks):
        if a in removed or toks[a].kind == "pp" or _is_function_def(toks, a, b) or toks[a].text == "typedef":
            continue
        eq = next((i for i in range(a, b) if toks[i].text == "=" and toks[i].depth == toks[a].depth
                   and toks[i].paren == toks[a].paren), None)
        if eq is None:
            continue
        obj = _decl_name(toks, a, b) or "?"
        i = eq + 1
        while i < b:
            t = toks[i]
            if t.text == "(":
                c = _skip_parens(toks, i)
                cast = " ".join(x.text for x in toks[i + 1:c])
                if cast in INT32_CASTS and c + 1 < b:
                    j = c + 1
                    amp = toks[j].text == "&"
                    if amp:
                        j += 1
                    nxt = toks[j + 1].text if j + 1 <= b else ""
                    if toks[j].kind == "id" and nxt in (",", "}", ";") and not toks[j].text.isupper():
                        sym = toks[j].text
                        ed.mask_only(t.start, toks[j].end, "0")
                        sites.append((obj, sym))
                        i = j + 1
                        continue
            i += 1


def incomplete_arrays(ed: Edits, toks: List[Tok]) -> None:
    defined = set()
    for i, t in enumerate(toks[:-2]):
        if t.kind == "id" and t.text in ("struct", "union") and toks[i + 1].kind == "id" and toks[i + 2].text == "{":
            defined.add(toks[i + 1].text)
    uses: Dict[str, int] = {}
    for t in toks:
        if t.kind == "id":
            uses[t.text] = uses.get(t.text, 0) + 1
        elif t.kind == "pp":
            for w in re.findall(r"[A-Za-z_]\w*", t.text):
                uses[w] = uses.get(w, 0) + 1
    for a, b in top_level(toks):
        ts = toks[a:b + 1]
        # extern struct TAG name [ ] ;
        if len(ts) == 7 and [x.text for x in ts[:2]] == ["extern", "struct"] and ts[4].text == "[" \
                and ts[5].text == "]" and ts[6].text == ";" and ts[2].text not in defined and uses.get(ts[3].text) == 1:
            ed.delete_lines(ts[0].start, ts[-1].end, "incomplete-array")


def _norm(toks: List[Tok], a: int, b: int) -> str:
    return " ".join(t.text for t in toks[a:b + 1] if t.text != "extern")


def prototypes(toks: List[Tok]) -> Dict[str, List[Tuple[int, int, int]]]:
    """function name -> [(index of the name, first, last token)] for every prototype statement."""
    out: Dict[str, List[Tuple[int, int, int]]] = {}
    i = 0
    while i < len(toks):
        t = toks[i]
        if t.kind == "id" and i + 1 < len(toks) and toks[i + 1].text == "(":
            p = is_prototype(toks, i)
            if p:
                out.setdefault(t.text, []).append((i, p[0], p[1]))
                i = p[1] + 1
                continue
        i += 1
    return out


def _float_param(toks: List[Tok], i: int) -> bool:
    """Whether the prototype whose name is toks[i] has a parameter of type float (not a pointer to one)."""
    close = _skip_parens(toks, i + 1)
    depth = toks[i + 1].paren + 1
    param: List[str] = []
    for t in toks[i + 2:close + 1]:
        if (t.text == "," and t.paren == depth) or t is toks[close]:
            if any(w in ("float", "f32") for w in param) and "*" not in param:
                return True
            param = []
        else:
            param.append(t.text)
    return False


def unprototyped(ed: Edits, toks: List[Tok], gone: Set[int]) -> None:
    for name, ps in prototypes(toks).items():
        if len(ps) < 2:
            continue
        empty = [p for p in ps if toks[p[0] + 2].text == ")"]
        full = [p for p in ps if toks[p[0] + 2].text != ")" and toks[p[0] + 2].text != "void"]
        if not empty or not full:
            continue
        if any(_float_param(toks, i) for i, _, _ in full):
            continue          # an unprototyped call would pass that float as a double: left for clang to refuse
        for i, a, b in full:
            ed.delete_lines(toks[a].start, toks[b].end, "unprototyped")
            gone.update(range(a, b + 1))


def scoped_redecl(ed: Edits, toks: List[Tok], gone: Set[int]) -> None:
    for name, ps in prototypes(toks).items():
        ps = [p for p in ps if p[1] not in gone]
        if len(ps) < 2:
            continue
        outer = [p for p in ps if toks[p[0]].depth == 0]
        if not outer:
            continue
        outer_text = {_norm(toks, a, b) for _, a, b in outer}
        for i, a, b in ps:
            if toks[i].depth == 0 or _norm(toks, a, b) in outer_text:
                continue
            if outer[0][1] > a:
                continue          # the file-scope declaration comes later: nothing to disagree with yet
            close = _skip_parens(toks, i + 1)
            ret = ed.src[toks[a].start:toks[i].start]
            ret = re.sub(r"\bextern\b", "", ret).strip()
            params = ed.src[toks[i + 1].start:toks[close].end]
            cast = f"(({ret} (*){params}){name})"
            # the declaration's scope: to the brace that closes its block
            d = toks[i].depth
            j = b + 1
            ed.delete_lines(toks[a].start, toks[b].end, "scoped-redecl", mask="keep")
            for _, oa, ob in outer:
                ed.mask_only(toks[oa].start, toks[ob].end)
            while j < len(toks) and not (toks[j].text == "}" and toks[j].depth == d - 1):
                if toks[j].kind == "id" and toks[j].text == name and toks[j + 1].text == "(":
                    ed.replace(toks[j].start, toks[j].end, cast, "scoped-redecl", mask="keep")
                j += 1


KNR_RE = re.compile(r"(\b[A-Za-z_]\w*\s*\()\s*([A-Za-z_]\w*(?:\s*,\s*[A-Za-z_]\w*)*)\s*\)\s*\n"
                    r"((?:[ \t]*[A-Za-z_][^;{}()=]*;[ \t]*\n)+)\{")


def knr(ed: Edits) -> None:
    for m in KNR_RE.finditer(ed.src):
        names = [x.strip() for x in m.group(2).split(",")]
        decls = {}
        for d in m.group(3).split(";"):
            d = d.strip()
            if not d:
                continue
            w = re.findall(r"[A-Za-z_]\w*", d)
            if not w or w[-1] not in names or re.search(r"\b(float|f32|double|f64)\b", d) and "*" not in d:
                decls = None    # a parameter the rewrite cannot say the same way: left for clang to refuse
                break
            decls[w[-1]] = d
        if decls is None or set(decls) != set(names) or any(n in ("void", "int", "u32") for n in names):
            continue
        ed.replace(m.start(2), m.end(3), ", ".join(decls[n] for n in names) + ")\n", "knr", mask="keep")


def static_redecl(ed: Edits, toks: List[Tok], gone: Set[int]) -> None:
    statics: Set[str] = set()
    for a, b in top_level(toks):
        if _is_function_def(toks, a, b) and any(t.text == "static" for t in toks[a:b + 1] if t.depth == toks[a].depth
                                                and t.paren == toks[a].paren):
            name = _decl_name(toks, a, b)
            if name:
                statics.add(name)
    if not statics:
        return
    for name, ps in prototypes(toks).items():
        if name not in statics:
            continue
        for i, a, b in ps:
            if a in gone or toks[i].depth != 0 or any(t.text == "static" for t in toks[a:i]):
                continue
            first = toks[a]
            if first.text == "extern":
                ed.replace(first.start, first.end, "static", "static-redecl", mask="keep")
            else:
                ed.replace(first.start, first.start, "static ", "static-redecl", mask="keep")
def param_tags(ed: Edits, toks: List[Tok]) -> None:
    seen: Set[str] = set()
    for a, b in top_level(toks):
        if toks[a].kind == "pp":
            continue
        base = toks[a].paren
        late: List[str] = []
        for i in range(a, b):
            t = toks[i]
            if t.kind != "id" or t.text not in ("struct", "union") or toks[i + 1].kind != "id":
                continue
            tag = toks[i + 1].text
            if tag in seen:
                continue
            # inside the parentheses of a file-scope declaration that is not a function definition's body
            if t.paren > base and t.depth == toks[a].depth and not _is_function_def(toks, a, b):
                late.append(f"{t.text} {tag}")
            seen.add(tag)
        if late:
            line = ed.src.rfind("\n", 0, toks[a].start) + 1
            ed.replace(line, line, "".join(f"{x};\n" for x in dict.fromkeys(late)), "param-tag", count=len(late),
                       mask="keep")


def run(ed: Edits, toks: List[Tok], addr_sites: List[Tuple[str, str]], removed: Set[int]) -> None:
    layout_checks(ed, toks)
    addr32(ed, toks, addr_sites, removed)
    incomplete_arrays(ed, toks)
    param_tags(ed, toks)
    gone: Set[int] = set()
    unprototyped(ed, toks, gone)
    scoped_redecl(ed, toks, gone)
    static_redecl(ed, toks, gone)
    knr(ed)
