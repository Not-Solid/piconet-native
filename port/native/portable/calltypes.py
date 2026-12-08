# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Calls whose types disagree with their callee's definition where the PC and the Gekko read different values.

A unit declares the functions it calls itself, and the Gekko's calling convention hides most disagreements: a float
register holds a double, so a float sent through `extern void f();` (no prototype), through `...` or through a
declaration that says `double` arrives as the float it was; the callee extends a char or short result in r3. The PC
does not: a float promoted to a double is read by a `float` parameter as the double's low 32 bits (0 for every
integer value: fn_1_85F90 placed Story's machines at speed 0, research/unprototyped-calls.md), and clang's callee
leaves a char or short result's upper bits as they were (the Linux build reads them; winabi.py corrects Windows').

The rule (class `prototype`): a call to a function the tree defines that passes a float where the definition reads
a double, or the reverse, by register (integers and pointers r3.., floats f1.., as both native ABIs fill their two
banks), or reads a char or short result as a wider integer, is made through a cast of the callee to the definition's
types, `((void (*)(void *, float))fn_1_23500)(obj, a)`, the form arity.py uses. The cast keeps the call's own
argument order and its own integer and pointer types (the width rule's conversions and winabi.py's register order
stay what they were); only the floats and the small result take the definition's types. The unit's declaration
stays as the decomp wrote it. A float promoted to a double is exact, so the cast passes the very value the Gekko's
callee reads. A true double sent to a float parameter is not (the Gekko's single operations take the double as it
is, the cast rounds it first): such a call is flagged, never cast.

The gate: every call this module cannot settle stops the generator unless portable/calls-known.tsv gives its verdict:
  - float     a float/double disagreement the cast cannot spell (a true double, a struct by value, an unspellable
              result type)
  - missing   the definition reads more float registers than the call fills, and arity.py (fewer arguments than
              the definition) does not take the call
  - result    the caller reads the result of a definition that returns none (void, a `return;`, or a fall off its
              end: clang's -Wreturn-type), directly or through callers that return it as it is (`return f();`)
A float the call passes and the definition has no register for (`extra`) is read by neither machine: listed only.
Every call the module looks at is a row of the tree's tables/calltypes.tsv.
"""
from __future__ import annotations

import re
from typing import Dict, List, Optional, Set, Tuple

import signatures

SMALL = {"char": "char", "signed char": "signed char", "unsigned char": "unsigned char", "short": "short",
         "unsigned short": "unsigned short", "_Bool": "_Bool"}
WIDE = {"int", "unsigned int", "long", "unsigned long"}


def plain(t: str) -> str:
    return re.sub(r"\s+", " ", re.sub(r"\b(const|volatile|restrict|__restrict|register)\b", "", t)).strip()


def by_register(view: List[str], dparams: List[str]) -> List[Optional[int]]:
    """For each argument (classes `view`, signatures.cls), the definition's parameter that reads its register: the
    integer bank and the float bank are filled independently, as SysV, the Gekko and winabi.py's sysv_order fill
    them. Positional where a long long or a struct by value is involved. An argument no parameter reads: None."""
    if any(c in ("L", "S") for c in view + dparams):
        return [i if i < len(dparams) else None for i in range(len(view))]

    def bank(c):
        return "f" if c in ("F", "D") else "g"
    where: Dict[Tuple[str, int], int] = {}
    seen: Dict[str, int] = {}
    for i, c in enumerate(dparams):
        b = bank(c)
        where[(b, seen.get(b, 0))] = i
        seen[b] = seen.get(b, 0) + 1
    out: List[Optional[int]] = []
    seen = {}
    for c in view:
        b = bank(c)
        out.append(where.get((b, seen.get(b, 0))))
        seen[b] = seen.get(b, 0) + 1
    return out


def spell(t: str, k: str) -> Optional[str]:
    """A type for the cast's parameter list or result, as the call itself has it (clang's desugared spelling)."""
    t = plain(t)
    if k == "P":
        return "void *"
    if k in ("F", "D", "V"):
        return {"F": "float", "D": "double", "V": "void"}[k]
    if k == "I":
        if t.startswith("enum "):
            return "int"
        return t if re.fullmatch(r"[a-z_ ]+", t) else None
    if k == "L":
        return t if t in ("long long", "unsigned long long") else None
    return None


def analyse(c: list, dty: str) -> Optional[dict]:
    """One call record (memrule.MemPass.calls) against its callee's definition type `dty`: None when nothing
    disagrees, else {kinds, verdict (cast, flag, extra), cast (the callee's cast prefix), why}."""
    name, whole, args, arg_types, ret_type = c[0], c[1], c[2], c[3], c[4]
    info = c[9] if len(c) > 9 else {"use": "used", "promo": [False] * len(args), "decl": {}}
    decl = info.get("decl") or {}
    # the signature rule (memrule.width_edits) rewrites a prototype the unit or a header writes out: its float
    # parameters and a narrow result take the definition's types there, and the call follows its declaration
    rewritten = decl.get("where") in ("main", "header")
    nfixed = decl.get("nfixed", -1)
    sp = signatures.split_params(dty)
    if sp is None or not sp[2]:
        return None
    dret, dps, _ = sp
    variadic = "..." in dps
    dfixed = [p for p in dps if p != "..."]
    dcls = [signatures.cls(p) for p in dfixed]
    acls = [signatures.cls(t) for t in arg_types]
    slot = by_register(acls, dcls)
    kinds: List[str] = []
    why: List[str] = []
    flag = False
    fix = False
    types: List[Optional[str]] = []
    matched_f = 0
    for i, (t, a) in enumerate(zip(arg_types, acls)):
        j = slot[i]
        d = dcls[j] if j is not None and j < len(dcls) else None
        if a in ("F", "D") and d in ("F", "D"):
            matched_f += 1
        if a in ("F", "D") and d in ("F", "D") and a != d and rewritten and 0 <= i < nfixed:
            types.append({"F": "float", "D": "double"}[d])     # the declaration's parameter is the definition's now
            continue
        if a in ("F", "D") and d in ("F", "D") and a != d:
            kinds.append("%s%d:%s->%s" % ("fp", i + 1, plain(t), plain(dfixed[j])))
            if a == "D" and d == "F" and not info["promo"][i]:
                flag = True
                why.append("argument %d is a double value, not a float promoted: the cast would round it" % (i + 1))
            fix = True
            types.append({"F": "float", "D": "double"}[d])
            continue
        if a in ("F", "D") and d is None and not variadic:
            kinds.append("extra%d:%s" % (i + 1, plain(t)))
        types.append(spell(t, a))
    nf = sum(1 for d in dcls if d in ("F", "D"))
    if matched_f < nf:
        kinds.append("missing:%d<%d floats" % (matched_f, nf))
    # the result: a char or short the definition returns, read as a wider integer
    rk, dk = plain(ret_type), plain(dret)
    rspell = spell(ret_type, signatures.cls(ret_type))
    if rewritten and decl.get("ret"):
        rk = effective_result(ret_type, dret)
        rspell = spell(rk, signatures.cls(rk))
    if dk in SMALL and rk in WIDE and info["use"] != "unused":
        kinds.append("result:%s->%s" % (dk, rk))
        rspell = SMALL[dk]
        fix = True
    if not kinds:
        return None
    if not fix:
        missing = any(k.startswith("missing") for k in kinds)
        return {"kinds": kinds, "verdict": "missing" if missing else "extra", "cast": None,
                "why": "the definition reads a float register the call does not fill" if missing else
                "a float the definition has no register for: read by neither machine"}
    if any(k.startswith("missing") for k in kinds):
        flag = True
        why.append("the definition reads a float register the call does not fill")
    if rspell is None or "unnamed" in ret_type or "anonymous" in ret_type:
        flag = True
        why.append("the call's result type cannot be spelt (%s)" % ret_type)
    if any(t is None for t in types):
        flag = True
        why.append("an argument type the cast cannot spell (%s)" % ", ".join(
            plain(t) for t, s in zip(arg_types, types) if s is None))
    if flag:
        return {"kinds": kinds, "verdict": "flag", "cast": None, "why": "; ".join(why)}
    params = ", ".join(types + (["..."] if variadic and types else []))
    if not types:
        params = "..." if variadic else "void"
    return {"kinds": kinds, "verdict": "cast", "cast": "((%s (*)(%s))" % (rspell, params),
            "why": "the callee cast to the definition's float and result types"}


def effective_result(ret: str, dret: str) -> str:
    """The result type a call reads once memrule.width_edits has rewritten its declaration (the same cases, in its
    order): a pointer where the definition returns an integer reads `uint32_t`, a narrow integer read wider or a
    float read as another type reads the definition's, anything else stays."""
    import memrule
    v, d = signatures.cls(ret), signatures.cls(dret)
    if v == "P" and d == "I":
        return "unsigned int"
    if v == "I" and d == "P":
        return "void *"
    vr, dr = memrule.scalar(memrule.parse_type(ret)), memrule.scalar(memrule.parse_type(dret))
    if dr in ("f", "d") and vr in ("f", "d", "i1", "i2", "i4") and vr != dr:
        return plain(dret)
    if (vr, dr) in (("i4", "i1"), ("i4", "i2"), ("i2", "i1")):
        return plain(dret)
    return plain(ret)


def call_edits(text: str, name: str, whole: Tuple[int, int], cast: str, implicit: bool = False
               ) -> Optional[List[tuple]]:
    """The edit: the callee's name at the call wrapped in the cast (`((T (*)(..))f)(args)`). A callee the unit never
    declares (an implicit declaration, `int f()`, exists only at a call) is declared so in a statement expression
    around its name: `(({ extern int f(); f; }))`."""
    s, e = whole
    if text[s:s + len(name)] != name or not re.match(r"\s*\(", text[s + len(name):]) or text[e - 1] != ")":
        return None
    if implicit:
        return [(s, s + len(name), [cast + "({ extern int %s(); %s; }))" % (name, name)], "prototype", 6)]
    return [(s, s + len(name), [cast, (s, s + len(name)), ")"], "prototype", 6)]


def results(uses: List[list], defs: Dict[str, str], noret: Dict[str, str], known: Set[Tuple[str, str]]
            ) -> List[list]:
    """The calls that read a result the callee never sets: rows [callee, caller, unit, how, verdict]. `uses`:
    [callee, caller, unit, use] for each call whose type returns a value and whose result is not discarded. A
    call returned as it is (`return f();`) makes its caller's result unset too, and that caller's own readers are
    followed in turn."""
    unset: Dict[str, str] = {}
    for n, how in noret.items():
        unset[n] = how
    for n, t in defs.items():
        if t.startswith("void ("):
            unset.setdefault(n, "returns void")
    rows: List[list] = []
    done: Set[Tuple[str, str, str]] = set()
    grew = True
    while grew:
        grew = False
        for callee, caller, unit, use in uses:
            if callee not in unset or (callee, caller, use) in done:
                continue
            done.add((callee, caller, use))
            how = unset[callee]
            if use == "return":
                if caller not in unset:
                    unset[caller] = "returns %s's unset result" % callee
                    grew = True
                rows.append([callee, caller, unit, how, "returned"])
            else:
                rows.append([callee, caller, unit, how, "known" if (callee, caller) in known else "flag"])
    return sorted(rows, key=lambda r: (r[2], r[1], r[0]))
