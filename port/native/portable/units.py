# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The C of one function, as the decomp compiles it.

The decomp keeps a recovered TU as one file of per-function blocks between tooling-owned markers,
`/* fzgx:begin NAME [flags] */ ... /* fzgx:end NAME */`, after a prologue (the text before the first
block). Each block is compiled as its own unit: `prologue + block`, or the block alone when flagged
`noprologue`. Functions outside a TU file (main.dol) are one file each. This module reproduces that
rule (the decomp's tools/fzgx/tufile.py `parse` and `gen_text`; tests/test_portable.py has the rule's
cases).
"""
from __future__ import annotations

import re
from dataclasses import dataclass, field
from typing import Dict, List, Optional

BEGIN_RE = re.compile(r"^/\* fzgx:begin (?P<name>[A-Za-z_]\w*)(?P<flags>(?: [a-z]+)*) \*/\s*$")
END_RE = re.compile(r"^/\* fzgx:end (?P<name>[A-Za-z_]\w*) \*/\s*$")


@dataclass
class Block:
    name: str
    body: str
    flags: List[str] = field(default_factory=list)


@dataclass
class TuFile:
    prologue: str
    blocks: Dict[str, Block]

    def unit_text(self, name: str) -> Optional[str]:
        b = self.blocks.get(name)
        if b is None:
            return None
        if "noprologue" in b.flags:
            return b.body
        return self.prologue + "\n" + b.body

    def units_text(self, names: List[str]) -> Optional[str]:
        """A unit of several consecutive blocks of one TU (the decomp's units.json "symbols", since its pin
        d81aab3f0: e.g. sel.c's fn_10_0 .. fn_10_CFDC are one unit that owns .data 0x0-0xCFC): the blocks compile as
        one object, the prologue first when any block takes it, the blocks as written (the decomp's
        tools/fzgx/tufile.py units_gen_text). One name: unit_text."""
        if len(names) == 1:
            return self.unit_text(names[0])
        blocks = [self.blocks.get(n) for n in names]
        if any(b is None for b in blocks):
            return None
        head = [self.prologue] if any("noprologue" not in b.flags for b in blocks) else []
        return "\n".join(head + [b.body for b in blocks])


def parse(text: str) -> TuFile:
    prologue: List[str] = []
    blocks: Dict[str, Block] = {}
    cur: Optional[Block] = None
    body: List[str] = []
    for ln in text.splitlines():
        m = BEGIN_RE.match(ln)
        if m and cur is None:
            cur = Block(m.group("name"), "", m.group("flags").split())
            body = []
            continue
        m = END_RE.match(ln)
        if m and cur is not None and m.group("name") == cur.name:
            cur.body = "\n".join(body).strip("\n") + "\n"
            blocks[cur.name] = cur
            cur = None
            continue
        if cur is not None:
            body.append(ln)
        elif not blocks:
            prologue.append(ln)
    if cur is not None:
        raise ValueError(f"unterminated block {cur.name}")
    return TuFile("\n".join(prologue).strip("\n") + "\n", blocks)
