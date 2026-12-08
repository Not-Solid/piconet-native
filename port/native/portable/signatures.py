# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Do the units agree on each function's type? The decomp's units declare a function each their own way, and
on the Gekko that rarely matters: integer and float arguments ride in separate register files and a float
register holds a double. Natively three disagreements change values:

    float     a parameter or the result is a float in one declaration and a double, an integer or absent in
              another (x86-64 and AArch64 pass a float's 32 bits, not a double; a missing float argument is
              whatever the register holds)
    noproto   a call through `f()` while the definition takes a float (the call passes a double)
    width     an integer parameter that is a pointer in one declaration and a 32-bit integer in another (64-bit
              pointers natively; settled by the sim arena's 32-bit offsets, stage 2)
    byvalue   a struct or union by value in one declaration where the definition takes a pointer or an integer
              (MWCC passes an aggregate argument as a pointer to a copy; natively the bytes go in registers)
    voidret   the definition returns nothing and a declaration returns a value (the Gekko's caller reads what r3
              holds at the callee's blr, the asm's to say; natively whatever the host's register holds)
    arity     a prototyped declaration with fewer integer arguments than the definition (on the Gekko the
              missing ones are the registers as the caller left them; natively whatever the host's hold)

Every function the tree defines or declares is compared against its definition when the tree has one, else
across its declarations. tables/signatures.tsv lists every function that has a disagreement.
"""
from __future__ import annotations

import re
from typing import Dict, List, Optional, Tuple


def split_params(ty: str) -> Optional[Tuple[str, List[str], bool]]:
    """(return type, parameter types, prototyped?) of a C function type as clang prints it."""
    ty = ty.strip()
    if not ty.endswith(")"):
        return None
    depth, i = 0, len(ty) - 1
    while i >= 0:
        if ty[i] == ")":
            depth += 1
        elif ty[i] == "(":
            depth -= 1
            if depth == 0:
                break
        i -= 1
    ret, inner = ty[:i].strip(), ty[i + 1:-1].strip()
    if inner == "":
        return ret, [], False
    if inner == "void":
        return ret, [], True
    out, depth, cur = [], 0, ""
    for c in inner:
        if c in "([":
            depth += 1
        elif c in ")]":
            depth -= 1
        if c == "," and depth == 0:
            out.append(cur.strip())
            cur = ""
        else:
            cur += c
    out.append(cur.strip())
    return ret, out, True


def cls(t: str) -> str:
    """Register class: F float, D double, P pointer, I integer (32 bits or less), L long long, S struct or
    union by value, V void, ... variadic."""
    t = re.sub(r"\b(const|volatile|restrict|__restrict|register|static|extern|inline)\b", "", t).strip()
    if t == "...":
        return "..."
    if "*" in t or "(" in t or "[" in t:
        return "P"
    if t == "float":
        return "F"
    if t in ("double", "long double"):
        return "D"
    if t == "void":
        return "V"
    if "long long" in t:
        return "L"
    if t.startswith(("struct ", "union ")):
        return "S"
    return "I"


def shape(ty: str) -> Optional[Tuple[str, List[str], bool]]:
    s = split_params(ty)
    if s is None:
        return None
    ret, params, proto = s
    return cls(ret), [cls(p) for p in params], proto


def compare(ref: Tuple[str, List[str], bool], other: Tuple[str, List[str], bool]) -> List[str]:
    """Kinds of disagreement of `other` against `ref` (see the module's text)."""
    kinds = set()
    r_ret, r_ps, r_proto = ref
    o_ret, o_ps, o_proto = other
    if r_ret == "V" and o_ret in "IPL":
        kinds.add("voidret")
    if not o_proto:
        if "F" in r_ps:
            kinds.add("noproto")
        if (r_ret == "F") != (o_ret == "F") and o_ret != "V":
            kinds.add("float")
        return sorted(kinds)
    if not r_proto:
        return []
    if (r_ret in "FD" or o_ret in "FD") and r_ret != o_ret and "V" not in (r_ret, o_ret):
        kinds.add("float")
    if r_ret == "F" and o_ret == "V" or o_ret == "F" and r_ret == "V":
        kinds.add("float")
    rf = [c for c in r_ps if c in "FD"]
    of = [c for c in o_ps if c in "FD"]
    if rf != of[:len(rf)] and of != rf[:len(of)]:
        kinds.add("float")
    elif len(rf) != len(of):
        kinds.add("float")
    ri = [c for c in r_ps if c in "PILS"]
    oi = [c for c in o_ps if c in "PILS"]
    for a, b in zip(ri, oi):
        if (a == "S") != (b == "S"):
            kinds.add("byvalue")
        elif a != b and "L" not in (a, b):
            kinds.add("width")
    if "..." not in o_ps and "..." not in r_ps and len(oi) < len(ri):
        kinds.add("arity")
    return sorted(kinds)


def audit(decls: Dict[str, List[list]], library=frozenset()) -> Tuple[List[list], Dict[str, int]]:
    """Rows for tables/signatures.tsv and the count of functions per kind. The math library's entries
    (`library`) are left out: their prototypes are stage 1's header, which check.py --ppc holds the calls to."""
    by_fn: Dict[str, Dict[str, set]] = {}
    defs: Dict[str, Tuple[str, str]] = {}
    ndefs: Dict[str, int] = {}
    for rel in sorted(decls):
        for name, ty, kind, where in decls[rel]:
            if not name or name.startswith("ppc_") or name in library:
                continue          # stage 1's names: held to its header by check.py --ppc
            if kind == "static-def":
                continue          # a unit's own static helper of the same name (fn_80022EA4's fn_80022E68)
            place = rel if where == "unit" else where
            by_fn.setdefault(name, {}).setdefault(ty, set()).add(place)
            if kind == "def" and where == "unit":
                defs.setdefault(name, (ty, rel))
                ndefs[name] = ndefs.get(name, 0) + 1
    # a name defined in two units is two static functions (each unit's own helper), not one function
    for name in [n for n, c in ndefs.items() if c > 1]:
        del by_fn[name]
    rows: List[list] = []
    counts: Dict[str, int] = {}
    for name in sorted(by_fn):
        variants = by_fn[name]
        if name in defs:
            ref_ty, ref_at = defs[name]
        else:
            # no definition in the tree: the most common declaration is the reference
            ref_ty = sorted(variants, key=lambda t: (-len(variants[t]), t))[0]
            ref_at = "(declared)"
        ref = shape(ref_ty)
        if ref is None:
            continue
        kinds: Dict[str, List[str]] = {}
        for ty, places in sorted(variants.items()):
            if ty == ref_ty:
                continue
            o = shape(ty)
            if o is None:
                continue
            for k in compare(ref, o):
                kinds.setdefault(k, []).append(f"{ty} [{len(places)}: {sorted(places)[0]}]")
        if not kinds:
            continue
        for k in kinds:
            counts[k] = counts.get(k, 0) + 1
        rows.append([name, ref_at, ref_ty, " ".join(sorted(kinds)),
                     " | ".join(v for k in sorted(kinds) for v in kinds[k])])
    return rows, counts
