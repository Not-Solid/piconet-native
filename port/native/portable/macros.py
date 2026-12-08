# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Unit-local macros written out at their uses (class `macro`), before every other pass.

The memory rule rewrites each read and write of retail memory where it is written. A unit's own macro that reads
or writes memory through its arguments (`U(p, o)`, `RELOC(f)`, `LINE(lane, i)`) holds one text for uses of other
types and roles: an argument used once as a place to store and once as a value, or a cast in the body that converts
an integer in one use and a pointer in another. Written out at each use, every read and write has its own text, as
the preprocessor would have made it. The #define itself stays (nothing uses it then).

Written out: every function-like macro of the unit, and the object-like ones that view memory or rename a global.
Not written out: the layout checks (CHECK_SIZE, CHECK_OFFSET, LAYOUT_CHECK_*), the intrinsic spellings (fabs,
fabsf, abs: renamed by the text passes), object-like macros that paste tokens, a view of a global under its own name,
and object-like constants. A function-like macro that pastes (`K(n) K_##n`, `TRANSLATE_COL(p, c, sc)`'s `p##x`) is
written out with the paste made, as the preprocessor makes it: a store whose value is a pasted token has no place in
the unit's text clang can name (its spelling is in the preprocessor's scratch space), so the memory rule could not
rewrite it there (tables/memory-problems.tsv "store not located"; fn_1_26F34 left eleven stores in host order).
"""
from __future__ import annotations

import re
from typing import Dict, List, Optional, Tuple

import clex

KEEP = {"CHECK_SIZE", "CHECK_OFFSET", "LAYOUT_CHECK_JOIN", "LAYOUT_CHECK_JOIN2", "fabs", "fabsf", "abs", "labs"}
DEFINE_RE = re.compile(r"^[ \t]*#[ \t]*define[ \t]+(\w+)(?:\(([^)]*)\)|(?![\w(]))", re.M)
UNDEF_RE = re.compile(r"^[ \t]*#[ \t]*undef[ \t]+(\w+)", re.M)
# a body that reads or writes memory: a dereference, a member, an element, an address, an assignment, a cast
MEMORY_RE = re.compile(r"\*\s*\(|->|\[|&|(?<![=!<>])=(?!=)|\+\+|--|\.\s*[A-Za-z_]|\(\s*(?:const\s+|volatile\s+)*\w+\s*\*+\s*\)")


class Macro:
    def __init__(self, name: str, params: List[str], body: str, start: int, end: int):
        self.name, self.params, self.body, self.start, self.end = name, params, body, start, end


def definitions(text: str) -> List[Macro]:
    out = []
    for m in DEFINE_RE.finditer(text):
        e = m.end()
        while True:
            nl = text.find("\n", e)
            if nl < 0:
                nl = len(text)
                break
            if text[nl - 1] != "\\":
                break
            e = nl + 1
        body = re.sub(r"\\\n", " ", text[m.end():nl])
        body = re.sub(r"/\*.*?\*/", " ", body, flags=re.S)
        body = re.sub(r"//.*$", "", body).strip()
        # a parameter list may run over lines (mpvabdec.c's MPV_DIRECT2_CONT): the continuations are not names
        params = None if m.group(2) is None else \
            [p.strip() for p in re.sub(r"\\\n", " ", m.group(2)).split(",") if p.strip()]
        out.append(Macro(m.group(1), params, body, m.start(), nl))
    return out


def wanted(mac: Macro) -> bool:
    if mac.name in KEEP or ("##" in mac.body and mac.params is None) or (mac.params and "..." in mac.params) \
            or not mac.body:
        return False
    if re.search(r"\b%s\b" % re.escape(mac.name), mac.body):
        return False            # a view of a global under its own name: the memory pass rewrites it in place
    if mac.params is not None:
        return True             # every function-like macro of the unit: its arguments' texts are each use's own
    # object-like: a view of memory, or another name for a global (`#define HeapArray lbl_801A6744`)
    return bool(MEMORY_RE.search(mac.body)) or bool(re.fullmatch(r"[A-Za-z_]\w*", mac.body))


def substitute(mac: Macro, args: List[str]) -> str:
    if mac.params is None:
        return mac.body
    # `#param`: the argument's spelling as a string (the lexer would read `#x` as a directive)
    def stringize(m):
        if m.group(1) not in mac.params:
            return m.group(0)
        a = args[mac.params.index(m.group(1))]
        return '"' + " ".join(a.split()).replace("\\", "\\\\").replace('"', '\\"') + '"'
    body = "".join(part if part[:1] in "\"'" else re.sub(r"(?<!#)#(?!#)\s*([A-Za-z_]\w*)", stringize, part)
                   for part in re.split(r"(\"(?:\\.|[^\"\\])*\"|'(?:\\.|[^'\\])*')", mac.body))
    toks = clex.lex(body)
    out = []
    i = 0
    pos = 0
    while i < len(toks):
        t = toks[i]
        out.append(body[pos:t.start])
        if t.kind == "id" and t.text in mac.params:
            out.append(args[mac.params.index(t.text)].strip())
        else:
            out.append(t.text)
        pos = t.end
        i += 1
    out.append(body[pos:])
    # `a ## b`: the two tokens joined (the arguments next to it are not expanded first, as in C: they are text here)
    return re.sub(r"[ \t]*##[ \t]*", "", "".join(out))


def _args(text: str, toks, i: int) -> Optional[Tuple[List[str], int]]:
    """toks[i] is `(`: the arguments' texts and the offset after the closing `)`."""
    depth = 0
    args: List[str] = []
    start = toks[i].end
    for k in range(i, len(toks)):
        t = toks[k]
        if t.kind == "pp":
            return None
        if t.text in ("(", "[", "{"):
            depth += 1
        elif t.text in (")", "]", "}"):
            depth -= 1
            if depth == 0:
                args.append(text[start:t.start])
                return args, t.end
        elif t.text == "," and depth == 1:
            args.append(text[start:t.start])
            start = t.end
    return None


def expand(text: str, rounds: int = 4) -> Tuple[str, int]:
    """The text with every use of a wanted unit-local macro written out; the number of uses written out."""
    total = 0
    for _ in range(rounds):
        macs = [m for m in definitions(text) if wanted(m)]
        if not macs:
            break
        by_name: Dict[str, List[Macro]] = {}
        for m in macs:
            by_name.setdefault(m.name, []).append(m)
        undefs = [(m.group(1), m.start()) for m in UNDEF_RE.finditer(text)]
        toks = clex.lex(text)
        edits: List[Tuple[int, int, str]] = []
        n = 0
        k = 0
        while k < len(toks):
            t = toks[k]
            if t.kind != "id" or t.text not in by_name:
                k += 1
                continue
            function_like = by_name[t.text][0].params is not None
            if function_like and (k + 1 >= len(toks) or toks[k + 1].text != "("):
                k += 1
                continue
            # the definition in force here: the last one before this use, not #undef'd since
            mac = None
            for m in by_name[t.text]:
                if m.end <= t.start and not any(nm == t.text and m.end <= u < t.start for nm, u in undefs):
                    mac = m
            if mac is None:
                k += 1
                continue
            if mac.params is None:
                args, end = [], t.end
            else:
                got = _args(text, toks, k + 1)
                if got is None:
                    k += 1
                    continue
                args, end = got
                if len(args) == 1 and not args[0].strip() and not mac.params:
                    args = []
                if len(args) != len(mac.params):
                    k += 1
                    continue
            body = substitute(mac, args)
            before = text[t.start - 1] if t.start else " "
            after = text[end] if end < len(text) else " "
            edits.append((t.start, end, (" " if not before.isspace() else "") + body
                          + (" " if not after.isspace() else "")))
            n += 1
            while k < len(toks) and toks[k].start < end:
                k += 1
        if not edits:
            break
        out = []
        pos = 0
        for s, e, r in edits:
            out.append(text[pos:s])
            out.append(r)
            pos = e
        out.append(text[pos:])
        text = "".join(out)
        total += n
    return text, total
