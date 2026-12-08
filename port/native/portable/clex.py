# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A small C lexer and an edit list: enough to rewrite source text without touching comments or strings.

Tokens keep their offsets, so a pass names the text it replaces and everything else is copied through
byte for byte. No pass builds a syntax tree here; the passes that need types read clang's (astpass.py).
"""
from __future__ import annotations

import re
from dataclasses import dataclass
from typing import Dict, Iterable, List, Optional, Tuple

TOKEN_RE = re.compile(
    r"""
    (?P<ws>[ \t\r\f\v]+)
  | (?P<nl>\n)
  | (?P<comment>/\*.*?\*/|//[^\n]*)
  | (?P<str>L?"(?:\\.|[^"\\\n])*")
  | (?P<chr>L?'(?:\\.|[^'\\\n])*')
  | (?P<num>(?:0[xX][0-9a-fA-F]+|\d+\.?\d*(?:[eE][+-]?\d+)?|\.\d+(?:[eE][+-]?\d+)?)[uUlLfF]*)
  | (?P<id>[A-Za-z_]\w*)
  | (?P<punct>\.\.\.|<<=|>>=|->|\+\+|--|<<|>>|<=|>=|==|!=|&&|\|\||[-+*/%&|^]=|\#\#|[-+*/%&|^~!=<>?:;,.(){}\[\]\#\\@$`])
    """,
    re.X | re.S,
)


@dataclass
class Tok:
    kind: str      # id num str chr punct pp (a whole preprocessor line) — whitespace and comments are not kept
    text: str
    start: int
    end: int
    depth: int = 0     # brace depth before the token
    paren: int = 0     # parenthesis depth before the token


def lex(src: str) -> List[Tok]:
    """Code tokens of `src` with brace and parenthesis depths; a preprocessor directive is one `pp` token."""
    out: List[Tok] = []
    pos, n = 0, len(src)
    depth = paren = 0
    line_start = True
    while pos < n:
        m = TOKEN_RE.match(src, pos)
        if not m:
            raise ValueError(f"cannot lex at offset {pos}: {src[pos:pos + 40]!r}")
        kind = m.lastgroup
        text = m.group()
        if kind == "nl":
            line_start = True
        elif kind in ("ws", "comment"):
            pass
        elif kind == "punct" and text == "#" and line_start:
            # the directive runs to the end of the line, through continuations and comments
            end = m.end()
            while end < n:
                c = src[end]
                if c == "\\" and end + 1 < n and src[end + 1] == "\n":
                    end += 2
                elif src.startswith("/*", end):
                    j = src.find("*/", end + 2)
                    end = n if j < 0 else j + 2
                elif c == "\n":
                    break
                else:
                    end += 1
            out.append(Tok("pp", src[pos:end], pos, end, depth, paren))
            pos = end
            continue
        else:
            t = Tok(kind, text, pos, m.end(), depth, paren)
            if kind == "punct":
                if text == "{":
                    depth += 1
                elif text == "}":
                    depth -= 1
                    t.depth = depth
                elif text == "(":
                    paren += 1
                elif text == ")":
                    paren -= 1
                    t.paren = paren
            out.append(t)
            line_start = False
        pos = m.end()
    return out


class Edits:
    """Replacements over one text, each tagged with the change class it belongs to.

    A replacement is a list of parts: literal strings and (start, end) sub-ranges of the original, which are
    rendered with the edits that fall inside them. So an edit can wrap or reorder an expression whose inside
    other edits rewrite (a fused multiply-add around a renamed call).
    `mask` says what the text looks like to the analysis that reads clang's tree at the ORIGINAL offsets
    (masked()): "blank" = the replacement padded to the original length, "keep" = the original text.
    """

    def __init__(self, src: str):
        self.src = src
        self.items: List[Tuple[int, int, list, str, str, int]] = []
        self.counts: Dict[str, int] = {}
        self.masks: List[Tuple[int, int, str]] = []

    def mask_only(self, start: int, end: int, text: str = "") -> None:
        """Show clang `text` (padded) for [start, end) without changing the output."""
        self.masks.append((start, end, text))

    def replace(self, start: int, end: int, text: str, cls: str, count: int = 1, mask: str = "blank") -> None:
        self.items.append((start, end, [text], cls, mask, 0))
        if count:
            self.counts[cls] = self.counts.get(cls, 0) + count

    def rearrange(self, start: int, end: int, parts: list, cls: str, prio: int = 0, count: int = 1) -> None:
        """Replace [start, end) by `parts` (strings and sub-ranges). Among edits of one range, the higher
        `prio` is the outer one."""
        self.items.append((start, end, parts, cls, "keep", prio))
        if count:
            self.counts[cls] = self.counts.get(cls, 0) + count

    def delete_lines(self, start: int, end: int, cls: str, count: int = 1, mask: str = "blank") -> None:
        """Delete [start, end) widened to whole lines when only blanks surround it on its lines."""
        s, e = start, end
        ls = self.src.rfind("\n", 0, s) + 1
        le = self.src.find("\n", e)
        le = len(self.src) if le < 0 else le
        if not self.src[ls:s].strip() and not _code(self.src[e:le]):
            s, e = ls, min(le + 1, len(self.src))
        self.replace(s, e, "", cls, count, mask)

    def _sorted(self):
        # outer before inner: by start, then longer first, then higher priority first
        return sorted(self.items, key=lambda t: (t[0], -(t[1]), -t[5]))

    def apply(self) -> str:
        items = self._sorted()

        def render(lo: int, hi: int, idx: List[int], skip: int) -> str:
            """Text of [lo, hi) with the edits `idx` (indices into items, all inside the range)."""
            out: List[str] = []
            pos = lo
            k = 0
            while k < len(idx):
                i = idx[k]
                s, e, parts, _, _, _ = items[i]
                if s < pos:
                    if e <= pos:
                        k += 1
                        continue      # inside a region an earlier edit already replaced
                    raise ValueError(f"overlapping edits at {s}: {self.src[s:e]!r}")
                # the edits nested in this one
                j = k + 1
                inner: List[int] = []
                while j < len(idx) and items[idx[j]][0] < e or (j < len(idx) and items[idx[j]][0] == s == e
                                                                  and items[idx[j]][1] == e):
                    if items[idx[j]][1] > e:
                        raise ValueError(f"overlapping edits at {items[idx[j]][0]}: {self.src[s:e]!r}")
                    inner.append(idx[j])
                    j += 1
                out.append(self.src[pos:s])
                for p in parts:
                    if isinstance(p, str):
                        out.append(p)
                    else:
                        ps, pe = p
                        out.append(render(ps, pe, [x for x in inner if ps <= items[x][0] and items[x][1] <= pe
                                                   and not (items[x][0] == ps == pe)], i))
                pos = e
                k = j
            out.append(self.src[pos:hi])
            return "".join(out)

        return render(0, len(self.src), list(range(len(items))), -1)

    def masked(self) -> str:
        """The original with every "blank" edit applied in place, length unchanged: what clang is shown."""
        buf = list(self.src)
        todo = [(s, e, "".join(p for p in parts if isinstance(p, str))) for s, e, parts, _, mask, _ in self.items
                if mask == "blank" and s != e] + self.masks
        for s, e, new in todo:
            new = new[:e - s]
            old = self.src[s:e]
            fill = [("\n" if c == "\n" else " ") for c in old]
            for k, c in enumerate(new):
                if fill[k] != "\n" and c != "\n":
                    fill[k] = c
            buf[s:e] = fill
        return "".join(buf)


def _code(rest: str) -> bool:
    """Whether the rest of a line holds anything but blanks and comments."""
    rest = re.sub(r"/\*.*?\*/", "", rest)
    rest = re.sub(r"//.*$", "", rest)
    rest = re.sub(r"/\*.*$", "", rest)
    return bool(rest.strip())


def kr_head(toks: List[Tok], a: int, b: int) -> bool:
    """Tokens a..b-1 begin an old-style (K&R) function definition: `T name(x, y)` with an identifier list, then
    the parameters' declarations (`T *x;`). MWCC matching code uses it (the decomp's effect.c and font.c)."""
    d = toks[a].depth
    i = a
    while i < b and not (toks[i].text == "(" and toks[i].depth == d and toks[i].paren == 0):
        if toks[i].kind == "punct" and toks[i].text in (";", "=", "{", "["):
            return False
        i += 1
    if i >= b or i == a or toks[i - 1].kind != "id":
        return False
    j = i + 1
    names = 0
    while j < b and toks[j].text != ")":
        if not (toks[j].kind == "id" or toks[j].text == ","):
            return False
        names += toks[j].kind == "id"
        j += 1
    if j >= b or names == 0 or j + 1 >= b or toks[j + 1].text in (";", ",", "="):
        return False
    return toks[j + 1].kind == "id"


def top_level(toks: List[Tok]) -> List[Tuple[int, int]]:
    """(first, last) token index of every declaration or definition at brace depth 0 (`pp` tokens stand alone)."""
    out: List[Tuple[int, int]] = []
    i, n = 0, len(toks)
    while i < n:
        if toks[i].kind == "pp":
            out.append((i, i))
            i += 1
            continue
        j = i
        opened_after = None      # the token before the first `{` at depth 0
        while j < n:
            t = toks[j]
            if t.kind == "pp" and t.depth == 0 and t.paren == 0 and j > i:
                # a directive between declarations ends nothing; inside one, it is part of it
                if all(x.kind == "pp" for x in toks[i:j]):
                    break
            if t.kind == "punct":
                if t.text == "{" and t.depth == 0 and opened_after is None:
                    opened_after = toks[j - 1].text if j > i else ""
                    if opened_after == ";" and kr_head(toks, i, j):
                        opened_after = ")"     # an old-style definition: its parameters' declarations, then the body
                if t.text == "}" and t.depth == 0:
                    if opened_after in (")", "]"):
                        break      # a function body (`]`: a function returning a pointer to an array)
                    nxt = toks[j + 1] if j + 1 < n else None
                    if nxt is None:
                        break
                if t.text == ";" and t.depth == 0 and t.paren == 0 and not (opened_after is None and kr_head(toks, i, j)):
                    break
            j += 1
        j = min(j, n - 1)
        out.append((i, j))
        i = j + 1
    return out
