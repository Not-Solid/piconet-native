# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The gate's record (tests/corpus.jsonl.xz): mode sources and what the C# compiler gave for each, so that the gate
holds the C++ to the C# without dotnet too. A line a source: {"kind", "name", "source", "library" (a library entry's
name, or absent), "csharp" (the oracle's block, its "==" line left out)}; a library is an entry of kind "library".

    python3 -I corpus.py record RECORD KIND LIST OUTPUT LIBRARY [KIND LIST OUTPUT LIBRARY ...]
        LIST: the sources' paths, one a line; OUTPUT: the oracle's blocks for them, in order; LIBRARY "-" or a path
    python3 -I corpus.py unpack RECORD DIR
        DIR/KIND/NAME.fzmode, DIR/KIND.list (paths), DIR/KIND.expected (blocks), DIR/KIND.library (its path, if any)
    python3 -I corpus.py compare EXPECTED ACTUAL WHAT
        the blocks one by one; prints "WHAT: N compared, N equal" and the first differences; exit 1 on any

Standard library only (json, lzma)."""
import hashlib
import json
import lzma
import os
import sys


def blocks(path):
    """[(header path, [lines])] of an oracle/fzmodec output."""
    out = []
    with open(path, encoding="utf-8") as f:
        for line in f.read().split("\n"):
            if line.startswith("== "):
                out.append((line[3:], []))
            elif out and line != "":
                out[-1][1].append(line)
    return out


def normal(lines):
    # an internal error is the same failure whatever the exception's name: C++ has no .NET namespaces
    return ["exception" if l.startswith("exception ") else l for l in lines]


def record(argv):
    target = argv[0]
    entries, libraries = [], {}
    rest = argv[1:]
    while rest:
        kind, listing, output, library = rest[0], rest[1], rest[2], rest[3]
        rest = rest[4:]
        lib_name = None
        if library and library != "-":
            with open(library, encoding="utf-8-sig") as f:
                text = f.read()
            lib_name = hashlib.sha256(text.encode()).hexdigest()[:16]
            libraries[lib_name] = text
        with open(listing, encoding="utf-8") as f:
            paths = [l for l in f.read().split("\n") if l]
        got = blocks(output)
        if len(got) != len(paths):
            sys.exit(f"corpus: {output} has {len(got)} blocks for {len(paths)} sources")
        for path, (_, lines) in zip(paths, got):
            with open(path, "rb") as f:
                raw = f.read()
            e = {"kind": kind, "name": os.path.splitext(os.path.basename(path))[0], "source": raw.decode("utf-8"),
                 "csharp": lines}
            if lib_name:
                e["library"] = lib_name
            entries.append(e)
    lines = [json.dumps({"kind": "library", "name": n, "source": t}, ensure_ascii=False) for n, t in sorted(libraries.items())]
    lines += [json.dumps(e, ensure_ascii=False) for e in entries]
    with lzma.open(target, "wb", preset=9) as f:
        f.write(("\n".join(lines) + "\n").encode("utf-8"))
    print(f"corpus: {target}: {len(entries)} sources, {len(libraries)} libraries")
    return 0


def unpack(argv):
    target, folder = argv[0], argv[1]
    with lzma.open(target, "rb") as f:
        entries = [json.loads(l) for l in f.read().decode("utf-8").split("\n") if l]
    kinds = {}
    for e in entries:
        d = os.path.join(folder, e["kind"])
        os.makedirs(d, exist_ok=True)
        path = os.path.join(d, e["name"] + ".fzmode")
        with open(path, "wb") as f:
            f.write(e["source"].encode("utf-8"))
        if e["kind"] != "library":
            k = kinds.setdefault(e["kind"], {"paths": [], "blocks": [], "library": None})
            k["paths"].append(path)
            k["blocks"].append("== " + path + "\n" + "".join(l + "\n" for l in e["csharp"]))
            if "library" in e:
                k["library"] = os.path.join(folder, "library", e["library"] + ".fzmode")
    for kind, k in kinds.items():
        with open(os.path.join(folder, kind + ".list"), "w", encoding="utf-8") as f:
            f.write("".join(p + "\n" for p in k["paths"]))
        with open(os.path.join(folder, kind + ".expected"), "w", encoding="utf-8") as f:
            f.write("".join(k["blocks"]))
        if k["library"]:
            with open(os.path.join(folder, kind + ".library"), "w", encoding="utf-8") as f:
                f.write(k["library"] + "\n")
    print(" ".join(sorted(kinds)))
    return 0


def compare(argv):
    expected, actual, what = blocks(argv[0]), blocks(argv[1]), argv[2]
    bad = []
    for i in range(max(len(expected), len(actual))):
        if i >= len(expected) or i >= len(actual):
            bad.append((i, "a block missing"))
            continue
        (pe, le), (pa, la) = expected[i], actual[i]
        if pe != pa:
            bad.append((i, f"block {i} is {pa}, expected {pe}"))
        elif normal(le) != normal(la):
            diff = next((f"C#  {a}\nC++ {b}" for a, b in zip(normal(le), normal(la)) if a != b), "lengths differ")
            bad.append((i, f"{pe}:\n{diff[:600]}"))
    ok = len(expected) - len(bad)
    print(f"{what}: {len(expected)} compared, {max(ok, 0)} equal" + ("" if not bad else f", {len(bad)} DIFFER"))
    for _, message in bad[:10]:
        print("  " + message.replace("\n", "\n    "))
    return 1 if bad else 0


if __name__ == "__main__":
    command = sys.argv[1]
    sys.exit({"record": record, "unpack": unpack, "compare": compare}[command](sys.argv[2:]))
