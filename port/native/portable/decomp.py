# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""What the portable pass reads of a decomp checkout: symbols, the TU map, the unit list, the sources."""
from __future__ import annotations

import json
import re
import subprocess
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Tuple

VERSION = "GFZE01"
SYM_RE = re.compile(r"^(\S+) = (\.\w+):0x([0-9A-Fa-f]+); // (.*)$")


@dataclass
class Sym:
    name: str
    module: str
    section: str
    addr: int
    kind: str          # function / object / label
    size: int


class Decomp:
    def __init__(self, root: Path, split: Optional[Path] = None):
        self.root = Path(root)
        # the folder that holds dtk's split (`build/GFZE01`): the checkout's own, or one made by split.sh
        self.split = Path(split) if split else self.root
        self.cfg = self.root / "config" / VERSION

    def commit(self) -> str:
        cp = subprocess.run(["git", "-C", str(self.root), "rev-parse", "HEAD"], text=True, capture_output=True)
        if cp.returncode != 0:
            raise RuntimeError(f"{self.root} is not a git checkout: the pass pins the decomp's commit")
        return cp.stdout.strip()

    def dirty(self) -> bool:
        cp = subprocess.run(["git", "-C", str(self.root), "status", "--porcelain", "--untracked-files=no",
                             "--", "src", "include", "config"], text=True, capture_output=True)
        return bool(cp.stdout.strip())

    def split_commit(self) -> Optional[str]:
        p = self.split / "DECOMP_COMMIT"
        return p.read_text().strip() if p.exists() else None

    def symbols(self, module: str) -> Dict[str, Sym]:
        p = self.cfg / "symbols.txt" if module == "main" else self.cfg / module / "symbols.txt"
        out: Dict[str, Sym] = {}
        for ln in p.read_text().splitlines():
            m = SYM_RE.match(ln)
            if not m:
                continue
            attrs = m.group(4)
            k = re.search(r"type:(\w+)", attrs)
            s = re.search(r"size:0x([0-9A-Fa-f]+)", attrs)
            out[m.group(1)] = Sym(m.group(1), module, m.group(2), int(m.group(3), 16),
                                  k.group(1) if k else "", int(s.group(1), 16) if s else 0)
        return out

    def tus(self, module: str) -> dict:
        p = self.cfg / module / "tus.json"
        return json.loads(p.read_text()) if p.exists() else {}

    def units(self) -> List[dict]:
        return json.loads((self.cfg / "units.json").read_text())

    def src(self, rel: str) -> Path:
        return self.root / "src" / rel
