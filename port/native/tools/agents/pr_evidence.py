#!/usr/bin/env python3
"""pr_evidence.py: a pull request's body has what AGENTS.md "Validation" asks for (CI's "evidence" check).

    python3 -I port/native/tools/agents/pr_evidence.py BODY-FILE

Passes when the body (template comments removed) names its issue (Closes/Fixes/Resolves #N) and its "## Evidence"
section holds a table with at least one row whose three cells are all filled in. Says what is missing; exit 1.
SPDX-License-Identifier: MPL-2.0
This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""
import re
import sys


def problems(body: str) -> list[str]:
    text = re.sub(r"<!--.*?-->", "", body, flags=re.S)
    out = []
    if not re.search(r"\b(close[sd]?|fix(e[sd])?|resolve[sd]?)\s+#\d+", text, re.I):
        out.append("no issue named: add 'Closes #N'")
    m = re.search(r"^##\s+Evidence\s*$(.*?)(?=^##\s|\Z)", text, re.M | re.S | re.I)
    if not m:
        out.append("no '## Evidence' section")
        return out
    rows = [line.strip() for line in m.group(1).splitlines() if line.strip().startswith("|")]
    filled = 0
    for line in rows[2:]:  # past the header and its |---| line
        cells = [c.strip() for c in line.strip("|").split("|")]
        if len(cells) >= 3 and all(cells[:3]):
            filled += 1
    if not filled:
        out.append("the evidence table has no filled-in row (check | where | result)")
    return out


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__.split("\n\n")[1].strip(), file=sys.stderr)
        return 2
    with open(sys.argv[1], encoding="utf-8") as f:
        found = problems(f.read())
    for p in found:
        print(f"evidence: {p}")
    if not found:
        print("evidence: ok")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
