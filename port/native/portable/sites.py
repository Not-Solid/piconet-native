# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Per-site overrides: the decisions the decomp's C does not carry, settled against the assembly one call at a time.

The decomp's C is written to make MWCC produce retail's bytes. At a few places that C is right for the Gekko and
wrong anywhere else: an argument that rides in a register from earlier code, a result read from f1 that the C
never names, a getter declared `void`, a call with its arguments in another order than the callee's registers.
Each is a decision about one site, checked against the function's assembly, and is written down in
`site-overrides.tsv` (beside this file), never as an edit of the decomp or of the output:

    decomp commit   the commit the row was checked on (the table is for that commit; see check_commit)
    file            the generated file it applies to, `src/<unit>` or `include/<header>`; `*` matches within one
                    folder level (fnmatch, `/` not special: keep globs narrow)
    occurrence      which match of `find` in the file: 0, 1, ... or `*` for every one (at least one)
    find            the decomp's text, exact
    replace         what stands there instead, in the decomp's own vocabulary: the text passes run over it
                    afterwards (a matrix entry is written `lbl_8006D5F0` and becomes ppc_mtx_lbl_8006D5F0)
    why             the asm evidence, short; the long form is in the commit that added the row

`find` and `replace` take \\n, \\t and \\\\ escapes. A row whose `find` is not in its file fails the run: the
table is stale. The rows are applied before every other pass, to the unit's text as the decomp writes it, and
diffcheck.py applies the same rows to the decomp's text before it classifies what the passes changed (class
`site`), so every line an override touches is counted, and only those.
"""
from __future__ import annotations

import fnmatch
import os
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Tuple

HERE = Path(__file__).resolve().parent
# PORTABLE_SITES: the table to read instead (a build's combined table: this one with the program's own rows after
# it, as port/native/app/gen_tree.sh appends them to a copy of this folder)
TABLE = Path(os.environ["PORTABLE_SITES"]) if os.environ.get("PORTABLE_SITES") else HERE / "site-overrides.tsv"
HEADER = ["decomp commit", "file", "occurrence", "find", "replace", "why"]


@dataclass
class Row:
    line: int
    commit: str
    file: str
    occurrence: str
    find: str
    replace: str
    why: str


def _unescape(s: str) -> str:
    out, i = [], 0
    while i < len(s):
        c = s[i]
        if c == "\\" and i + 1 < len(s):
            n = s[i + 1]
            out.append({"n": "\n", "t": "\t", "\\": "\\"}.get(n, "\\" + n))
            i += 2
            continue
        out.append(c)
        i += 1
    return "".join(out)


def load(path: Path = TABLE) -> List[Row]:
    rows: List[Row] = []
    if not path.exists():
        return rows
    for k, ln in enumerate(path.read_text().splitlines(), 1):
        if not ln.strip() or ln.startswith("#"):
            continue
        f = ln.split("\t")
        if f[:len(HEADER)] == HEADER:
            continue
        if len(f) != len(HEADER):
            raise SystemExit(f"{path.name}:{k}: {len(f)} columns, want {len(HEADER)}")
        rows.append(Row(k, f[0], f[1], f[2], _unescape(f[3]), _unescape(f[4]), f[5]))
    return rows


def for_commit(rows: List[Row], commit: str) -> List[Row]:
    """The rows of `commit`. A table made on another commit is stale as a whole: the sites must be checked again
    against that commit's assembly, so the run stops instead of generating without them."""
    mine = [r for r in rows if r.commit == commit]
    if rows and not mine:
        others = sorted({r.commit[:8] for r in rows})
        raise SystemExit(f"site-overrides.tsv holds rows for {', '.join(others)} and none for {commit[:8]}: "
                         "check each site against this commit's assembly and add its rows")
    return mine


_INDEX: Dict[int, tuple] = {}


def _rows_for(rows: List[Row], rel: str) -> List[Row]:
    """The rows whose file matches `rel`, in table order (a row naming one file is looked up, a glob matched)."""
    ix = _INDEX.get(id(rows))
    if ix is None or ix[0] is not rows:
        exact: Dict[str, List[Row]] = {}
        globs = []
        for k, r in enumerate(rows):
            if any(ch in r.file for ch in "*?["):
                globs.append((k, r))
            else:
                exact.setdefault(r.file, []).append((k, r))
        ix = _INDEX[id(rows)] = (rows, exact, globs)
    _, exact, globs = ix
    hit = exact.get(rel, []) + [(k, r) for k, r in globs if fnmatch.fnmatchcase(rel, r.file)]
    return [r for _, r in sorted(hit, key=lambda kr: kr[0])]


def apply(text: str, rel: str, rows: List[Row], used: Dict[int, int]) -> Tuple[str, int]:
    """`text` (the file `rel`, e.g. src/dol/x.c) with the rows that match it applied in table order. Counts the
    replacements per row in `used`; returns the text and the number of replacements."""
    n = 0
    for r in _rows_for(rows, rel):
        spots = []
        i = text.find(r.find)
        while i >= 0:
            spots.append(i)
            i = text.find(r.find, i + max(1, len(r.find)))
        if not spots:
            if any(ch in r.file for ch in "*?["):
                continue            # a glob names the files that may hold it; each must then hold it once at least
            raise SystemExit(f"site-overrides.tsv:{r.line}: {rel} does not contain {r.find[:80]!r}: stale row")
        if r.occurrence == "*":
            pick = spots
        else:
            k = int(r.occurrence)
            if k >= len(spots):
                raise SystemExit(f"site-overrides.tsv:{r.line}: {rel} has {len(spots)} matches, row wants #{k}")
            pick = [spots[k]]
        for s in reversed(pick):
            text = text[:s] + r.replace + text[s + len(r.find):]
        used[r.line] = used.get(r.line, 0) + len(pick)
        n += len(pick)
    return text, n


def unused(rows: List[Row], used: Dict[int, int]) -> List[Row]:
    return [r for r in rows if not used.get(r.line)]
