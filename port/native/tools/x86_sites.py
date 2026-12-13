#!/usr/bin/env python3
"""x86_sites.py: every x86-only spot of the program's C and C++ sources (L-ARM.2; handbook/sim.md "x86-only spots").
    python3 -I port/native/tools/x86_sites.py           # list every spot: file:line, guarded or not, the token
    python3 -I port/native/tools/x86_sites.py --gate    # CI: exit 1 on an unguarded spot not in x86-sites-known.tsv
A spot is a use of an x86 intrinsic, intrinsic header, time stamp counter, CPUID, MXCSR or x86 register name. It is
guarded when it sits in a preprocessor branch taken only on x86 (#if defined(__x86_64__), _M_X64, __SSE*__, __AVX*__,
__FMA__, PPC_HOST_X86, MTX_FAST, or the #else of their negation): an ARM build never sees it. An unguarded spot
breaks the arm64 build; each one is a row of x86-sites-known.tsv with its portable twin until it is fixed, and a row
whose spot is gone fails the gate too (the table is kept true).
Third-party code (third_party/ folders, render/backends) keeps its own guards and is not read.
SPDX-License-Identifier: MPL-2.0
This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
NATIVE = os.path.dirname(HERE)
PORT = os.path.dirname(NATIVE)
ROOT = os.path.dirname(PORT)
KNOWN = os.path.join(HERE, "x86-sites-known.tsv")
TREES = [NATIVE, os.path.join(PORT, "core")]
SKIP_DIRS = {"third_party", "backends", ".git", "build", "out"}
EXTS = (".c", ".h", ".cpp", ".hpp", ".inc", ".cc")

SPOT = re.compile(
    r"\b(_mm256_\w+|_mm_\w+|__m128\w*|__m256\w*|__builtin_ia32_\w+|__rdtsc|__cpuid\w*|_xgetbv)\b"
    r"|#\s*include\s*<((?:imm|xmm|emm|pmm|tmm|smm|nmm|wmm|x86|ia32)intrin\.h|cpuid\.h)>"
    r"|\b(REG_RIP|REG_RSP|REG_RBP)\b"
    r"|(%%fs:|stmxcsr|ldmxcsr|\brdtsc\b|\bxgetbv\b)")
GUARD = re.compile(r"\b(__x86_64__|_M_X64|__i386__|_M_IX86|__SSE\w*__|__AVX\w*__|__FMA__|PPC_HOST_X86|MTX_FAST|AURORA_RING_SSE)\b")
DIRECTIVE = re.compile(r"^\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)$")


def positive(cond: str) -> bool:
    """the condition is true only on x86: it names an x86 macro and is not a negation as a whole"""
    c = cond.strip()
    return bool(GUARD.search(c)) and not c.startswith("!")


def negated(cond: str) -> bool:
    c = cond.strip()
    return bool(GUARD.search(c)) and c.startswith("!")


def strip_comment(line: str, in_block: bool) -> tuple[str, bool]:
    out, i = [], 0
    while i < len(line):
        if in_block:
            j = line.find("*/", i)
            if j < 0:
                return "".join(out), True
            i, in_block = j + 2, False
            continue
        if line.startswith("/*", i):
            in_block = True
            i += 2
            continue
        if line.startswith("//", i):
            break
        out.append(line[i])
        i += 1
    return "".join(out), in_block


def scan(path: str):
    """(line, guarded, token) for each spot of the file"""
    out = []
    stack = []  # per open #if: [this branch is x86-only, an earlier branch's condition was a negated x86 test]
    in_block = False
    with open(path, encoding="utf-8", errors="replace") as f:
        for n, raw in enumerate(f, 1):
            line, in_block = strip_comment(raw, in_block)
            d = DIRECTIVE.match(line)
            if d:
                kind, rest = d.group(1), d.group(2)
                if kind == "if":
                    stack.append([positive(rest), negated(rest)])
                elif kind == "ifdef":
                    stack.append([positive(rest), False])
                elif kind == "ifndef":
                    stack.append([False, bool(GUARD.search(rest))])
                elif kind == "elif" and stack:
                    stack[-1][0] = positive(rest)
                elif kind == "else" and stack:
                    stack[-1][0] = stack[-1][1]
                elif kind == "endif" and stack:
                    stack.pop()
                if kind in ("if", "ifdef", "ifndef", "elif"):
                    continue
            for m in SPOT.finditer(line):
                tok = next(g for g in m.groups() if g)
                out.append((n, any(b[0] for b in stack), tok))
    return out


def files():
    for tree in TREES:
        for d, dirs, names in os.walk(tree):
            dirs[:] = sorted(x for x in dirs if x not in SKIP_DIRS)
            for name in sorted(names):
                if name.endswith(EXTS):
                    yield os.path.join(d, name)


def known():
    rows = {}
    with open(KNOWN, encoding="utf-8") as f:
        for line in f:
            if not line.strip() or line.startswith("#"):
                continue
            cells = line.rstrip("\n").split("\t")
            rows[(cells[0], cells[1])] = cells[2] if len(cells) > 2 else ""
    return rows


def main() -> int:
    gate = "--gate" in sys.argv[1:]
    unguarded = {}
    total = guarded = 0
    for path in files():
        rel = os.path.relpath(path, ROOT).replace(os.sep, "/")
        for n, g, tok in scan(path):
            total += 1
            guarded += g
            if not gate:
                print(f"{rel}:{n}\t{'guarded' if g else 'UNGUARDED'}\t{tok}")
            if not g:
                unguarded.setdefault((rel, tok), []).append(n)
    if not gate:
        print(f"x86 spots: {total}, guarded {guarded}, unguarded {total - guarded}")
        return 0
    rows = known()
    new = sorted(k for k in unguarded if k not in rows)
    gone = sorted(k for k in rows if k not in unguarded)
    for rel, tok in new:
        lines = ",".join(map(str, unguarded[(rel, tok)]))
        print(f"x86-sites: NEW unguarded {tok} at {rel}:{lines}: guard it (#if defined(__x86_64__) ... #else the "
              f"portable twin) or use port/native/sim/host_cpu.h")
    for rel, tok in gone:
        print(f"x86-sites: {rel} {tok} is in x86-sites-known.tsv but no longer unguarded: delete its row")
    print(f"x86-sites: {total} spots, {guarded} guarded, {sum(map(len, unguarded.values()))} unguarded "
          f"({len(unguarded)} file/token pairs, {len(rows)} known); {'FAIL' if new or gone else 'ok'}")
    return 1 if new or gone else 0


if __name__ == "__main__":
    sys.exit(main())
