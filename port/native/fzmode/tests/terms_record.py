# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The match start and terms sub-gate's comparisons (tests/gate_terms.sh): terms_dump's blocks against the C#
reference's, live or against the record tests/terms.expected.xz (a line a block: "KIND/NAME<TAB>sha256 of its text",
the C#'s, for the main record's sources; the machine spread as "spread/machines-spread").

    python3 -I terms_record.py compare KIND CSHARP CXX           live: block by block
    python3 -I terms_record.py check RECORD KIND CXX             against the record (KIND's entries)
    python3 -I terms_record.py record RECORD KIND CSHARP [KIND CSHARP ...]
Prints "terms KIND: N compared, N equal (V vectors)" and the first differences; exit 1 on any. Standard library only."""
import hashlib
import lzma
import os
import sys


def blocks(path):
    out = []
    with open(path, encoding="utf-8") as f:
        for line in f.read().split("\n"):
            if line.startswith("== "):
                out.append([line[3:], []])
            elif out and line:
                out[-1][1].append(line)
    return out


def key(kind, header):
    if header == "machines-spread":
        return "spread/machines-spread"
    return kind + "/" + os.path.splitext(os.path.basename(header))[0]


def digest(lines):
    return hashlib.sha256("\n".join(lines).encode("utf-8")).hexdigest()


def vectors(bs):
    return sum(1 for _, lines in bs for l in lines if l.startswith("v ") and " lapsfor " in l)


def report(kind, total, bad, nvec):
    print(f"terms {kind}: {total} compared, {total - len(bad)} equal ({nvec} vectors)" + (f", {len(bad)} DIFFER" if bad else ""))
    for message in bad[:10]:
        print("  " + message.replace("\n", "\n    "))
    return 1 if bad else 0


def compare(kind, cs, cxx):
    a, b = blocks(cs), blocks(cxx)
    bad = []
    for i in range(max(len(a), len(b))):
        if i >= len(a) or i >= len(b):
            bad.append("a block missing")
            continue
        if a[i][0] != b[i][0]:
            bad.append(f"block {i} is {b[i][0]}, expected {a[i][0]}")
        elif a[i][1] != b[i][1]:
            d = next((f"C#  {x}\nC++ {y}" for x, y in zip(a[i][1], b[i][1]) if x != y), "lengths differ")
            bad.append(f"{a[i][0]}:\n{d[:700]}")
    return report(kind, len(a), bad, vectors(a))


def load(record):
    with lzma.open(record, "rb") as f:
        return dict(l.split("\t") for l in f.read().decode("utf-8").split("\n") if l)


def check(record, kind, cxx):
    want = load(record)
    got = blocks(cxx)
    bad = []
    for header, lines in got:
        k = key(kind, header)
        if k not in want:
            bad.append(f"{k}: not in the record")
        elif want[k] != digest(lines):
            bad.append(f"{k}: differs from the C#'s recorded answer (run with the oracle to see how)")
    return report(kind + " (recorded C#)", len(got), bad, vectors(got))


def record(target, pairs):
    entries = {}
    for kind, cs in pairs:
        for header, lines in blocks(cs):
            entries[key(kind, header)] = digest(lines)
    with lzma.open(target, "wb", preset=9) as f:
        f.write("".join(f"{k}\t{v}\n" for k, v in sorted(entries.items())).encode("utf-8"))
    print(f"terms: {target}: {len(entries)} blocks recorded")
    return 0


if __name__ == "__main__":
    a = sys.argv[1:]
    if a[0] == "compare":
        sys.exit(compare(a[1], a[2], a[3]))
    if a[0] == "check":
        sys.exit(check(a[1], a[2], a[3]))
    if a[0] == "record":
        sys.exit(record(a[1], list(zip(a[2::2], a[3::2]))))
    sys.exit("terms_record: compare, check or record")
