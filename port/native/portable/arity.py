# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Calls that pass fewer arguments than the callee's definition takes (the decomp's prototype names fewer).

On the Gekko the callee reads the missing ones from r3..r10 as the caller's code left them. Natively a missing
argument is whatever the host register held, often the same value by luck (an argument the caller got and passes
on untouched) and sometimes not (fn_1_458A0's call of fn_80006D1C: cardata.lz read as zeros). For each such call
the caller's assembly says what retail passes: a backward search over the caller's control flow from its `bl`.

- `unused`: the definition never names the missing parameters (nothing to pass).
- `param`: on every path the register is the caller's own incoming argument, untouched (no write, no call before
  the `bl`), and the C parameter is never assigned: the call passes that parameter.
- `const`: on every path the register is set by one `li` of the same value: the call passes it.
- anything else is flagged: an earlier call's leftover (r4.. after a `bl` are what that callee left), a computed
  value, a stack address, paths that disagree, or a call the assembly does not show as one `bl` per C call.

A resolved call gets its missing arguments through a cast of the callee to the definition's parameter list (the
unit's own prototype stays). Every short call is listed in the tree's tables/arity.tsv; a flagged call that
portable/arity-known.tsv does not list stops the generator (a new one is looked at, not left to luck).
"""
from __future__ import annotations

import re
from typing import Dict, List, Optional, Set, Tuple

NOWRITE = ("st", "cmp", "b", "mt", "dcb", "icb", "tw", "sync", "isync", "eieio", "nop", "cr", "mcrf")
CALLS = ("bl", "bctrl", "blrl")
LABEL = re.compile(r"\.L_([0-9A-Fa-f]+)")
INT_TYPES = {"char", "signed char", "unsigned char", "short", "unsigned short", "int", "unsigned int", "long",
             "unsigned long", "_Bool"}


def _writes(ins, reg: str) -> bool:
    if ins.mnem in CALLS or ins.mnem.startswith(NOWRITE):
        return False
    ops = [o.strip() for o in ins.ops.split(",")]
    return bool(ops) and ops[0] == reg


def _preds(fn) -> Dict[int, List[int]]:
    at = {ins.addr: k for k, ins in enumerate(fn.ins)}
    p: Dict[int, List[int]] = {k: [] for k in range(len(fn.ins))}
    for k, ins in enumerate(fn.ins):
        if ins.mnem.startswith("b") and ins.mnem not in CALLS:
            m = LABEL.search(ins.ops)
            if m and int(m.group(1), 16) in at:
                p[at[int(m.group(1), 16)]].append(k)
        if ins.mnem not in ("b", "blr", "bctr") and k + 1 < len(fn.ins):
            p[k + 1].append(k)
    return p


def held(fn, preds, k: int, reg: str, depth: int = 0) -> Set[str]:
    """What `reg` holds just before instruction k, over every path: `entry`, `const:V`, `call:NAME`, `ins:..`."""
    out: Set[str] = set()
    seen: Set[int] = set()
    stack = [k]
    while stack:
        j = stack.pop()
        if j == 0:
            out.add("entry")
        for q in preds[j]:
            if q in seen:
                continue
            seen.add(q)
            ins = fn.ins[q]
            if ins.mnem in CALLS and re.match(r"_(save|rest)(gpr|fpr)_\d+$", ins.ops.strip()):
                stack.append(q)     # MWCC's register save and restore helpers touch r11/r12 and memory only
            elif ins.mnem in CALLS:
                out.add("call:" + ins.ops.strip())
            elif _writes(ins, reg):
                ops = [o.strip() for o in ins.ops.split(",")]
                if ins.mnem == "li" and len(ops) == 2:
                    out.add("const:" + ops[1])
                elif ins.mnem == "mr" and len(ops) == 2 and depth < 4 and re.fullmatch(r"r\d+", ops[1]):
                    out |= {"via:" + ops[1] + ":" + x for x in held(fn, preds, q, ops[1], depth + 1)}
                else:
                    out.add("ins:" + ins.mnem + " " + ins.ops.strip())
            else:
                stack.append(q)
    return out


def kind(t: str) -> Optional[str]:
    """'i' an integer, 'p' a pointer, 'f' a float, 'd' a double, None anything else (never passed by this rule)."""
    t = re.sub(r"\b(const|volatile|register)\b", "", t).strip()
    if t.endswith("*") or "(*)" in t:
        return "p"
    if t in INT_TYPES or t in ("unsigned long long", "long long"):
        return "i" if "long long" not in t else None
    if t == "float":
        return "f"
    if t == "double":
        return "d"
    return None


def cast_type(t: str) -> Optional[str]:
    k = kind(t)
    if k == "p":
        return "void *"
    if k == "i":
        return re.sub(r"\b(const|volatile|register)\b", "", t).strip()
    return {"f": "float", "d": "double"}.get(k or "")


def analyse(fn, callee: str, nsites: int, cn: int, dparams: List[str], unused: Set[int],
            caller_params: List[list]) -> Tuple[str, List[str], str]:
    """Resolution of one caller's short calls of `callee` (all of them alike, or flagged)."""
    missing = list(range(cn, len(dparams)))
    if all(i in unused for i in missing):
        return "unused", [], "the definition never reads parameter(s) %s" % ",".join(str(i + 1) for i in missing)
    if fn is None:
        return "flag", [], "the caller's assembly is not in the split"
    kinds = [kind(t) for t in dparams]
    if any(k is None for k in kinds):
        return "flag", [], "a parameter that is not an integer, a pointer, a float or a double"
    preds = _preds(fn)
    sites = [k for k, ins in enumerate(fn.ins) if ins.mnem == "bl" and ins.ops.strip() == callee]
    if len(sites) != nsites:
        return "flag", [], "%d C calls, %d `bl %s` in the assembly" % (nsites, len(sites), callee)
    # the registers: integers and pointers in r3.., floats and doubles in f1.., each bank by position
    def bank(k):
        return "f" if k in ("f", "d") else "r"

    def slot(ks, i):
        return sum(1 for k in ks[:i] if bank(k) == bank(ks[i]))
    vals: List[str] = []
    whys: List[str] = []
    ckinds = [p[1] for p in caller_params]
    for i in missing:
        j = slot(kinds, i)
        reg = ("r%d" % (3 + j)) if bank(kinds[i]) == "r" else ("f%d" % (1 + j))
        if j > 7:
            return "flag", [], "parameter %d is on the stack" % (i + 1)
        got = set()
        for k in sites:
            got |= held(fn, preds, k, reg)
        if got == {"entry"}:
            same = [n for n in range(len(ckinds)) if ckinds[n] is not None and bank(ckinds[n]) == bank(kinds[i])
                    and slot(ckinds, n) == j]
            if None in ckinds or not same:
                return "flag", [], "%s is the caller's own incoming %s, which its C does not name" % (reg, reg)
            name, pk, assigned = caller_params[same[0]]
            if bank(pk) == "f" and pk != kinds[i]:
                return "flag", [], "%s is the caller's %s, a %s where the callee reads a %s" % (reg, name, pk, kinds[i])
            if assigned:
                return "flag", [], "%s is the caller's parameter %s as it came in; its C assigns %s" % (reg, name, name)
            if pk == kinds[i]:
                vals.append(name)
            elif pk == "p":
                vals.append("SIM_A(%s)" % name)
            else:
                vals.append("SIM_P(void, %s)" % name)
            whys.append("%s: the caller's %s, untouched" % (reg, name))
        elif len(got) == 1 and next(iter(got)).startswith("const:") and bank(kinds[i]) == "r":
            v = next(iter(got))[len("const:"):]
            if kinds[i] == "p":
                if int(v, 0) != 0:
                    return "flag", [], "%s = %s passed as a pointer" % (reg, v)
                vals.append("SIM_P(void, 0)")
            else:
                vals.append("(%s)(%s)" % (cast_type(dparams[i]), v))
            whys.append("%s: li %s" % (reg, v))
        else:
            return "flag", [], "%s holds %s" % (reg, " or ".join(sorted(got)))
    return "param" if any("caller's" in w for w in whys) else "const", vals, "; ".join(whys)


def call_edits(text: str, name: str, whole: Tuple[int, int], arg_types: List[str], ret: str, dret: str,
               dparams: List[str], vals: List[str]) -> Optional[List[tuple]]:
    """The edits passing `vals` after a call's own arguments: the callee cast to the definition's parameters
    (`((RET (*)(T, ..))f)(a, .., v)`), so the unit's prototype stays as it is. RET is the definition's (the width
    rule converts a result the unit reads as the other kind), the call's own type where both are pointers."""
    s, e = whole
    nargs = len(arg_types)
    if text[s:s + len(name)] != name or text[e - 1] != ")":
        return None
    # the call's own arguments must be the definition's first ones, kind for kind: where they differ the width
    # rule matches them by register and converts them (SIM_A, SIM_P), which a positional cast would undo
    if any(kind(a) is None or kind(a) != kind(t) for a, t in zip(arg_types, dparams)):
        return None
    r = re.sub(r"\b(const|volatile)\b", "", ret).strip()
    d = re.sub(r"\b(const|volatile)\b", "", dret).strip()
    if "unnamed" in r or "anonymous" in r or (d != "void" and kind(d) is None):
        return None
    rt = "void" if d == "void" else (r if kind(d) == "p" and kind(r) == "p" else cast_type(d))
    ts = [cast_type(t) for t in dparams]
    if any(t is None for t in ts):
        return None
    head = "((%s (*)(%s))" % (rt, ", ".join(ts))
    tail = (", " if nargs else "") + ", ".join(vals)
    return [(s, s + len(name), [head, (s, s + len(name)), ")"], "arity", 6),
            (e - 1, e - 1, [tail], "arity", 6)]
