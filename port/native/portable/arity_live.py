#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""arity_live.py (TREE=generated tree src, SPLIT=dtk split): the proof behind arity-known.tsv's "harmless" rows.
For each listed call, for each flagged short call, whether retail's callee reads each missing argument register before
writing it on some path from its entry (asm liveness, calls followed). 'dead' = the value passed cannot matter."""
import os, re, sys, subprocess
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from pathlib import Path
import asmgraph
SPL = Path(os.environ.get("SPLIT", str(Path.home() / "build/fzgx-native-split-d81aab3f0")))
G = [asmgraph.load(SPL, "GFZE01", ["main"]), asmgraph.load(SPL, "GFZE01", ["main_rel"])]
TREE = Path(os.environ.get("TREE", str(Path.home() / "projects/native-exact3/fastbuild/gen/tree/src")))
def fn(n):
    for g in G:
        o = g.owner(n)
        if o: return o
REG = re.compile(r"\b([rf]\d+)\b")
LBL = re.compile(r"\.L_([0-9A-Fa-f]+)")
ARGS = {f"r{i}" for i in range(3, 11)} | {f"f{i}" for i in range(1, 9)}
RD_DEST = ("rlwimi", "inslwi", "insrwi", "ps_merge")
def rw(ins):
    m = ins.mnem.rstrip(".")
    ops = [o.strip() for o in ins.ops.split(",")] if ins.ops.strip() else []
    regs = [REG.findall(o) for o in ops]
    flat = [r for rs in regs for r in rs]
    if m.startswith(("st", "psq_st", "cmp", "fcmp", "tw", "mt", "dcb", "icb", "b")) or m in ("sync", "isync", "nop"):
        return set(flat), set()
    if not ops: return set(), set()
    dest = set(REG.findall(ops[0])) if REG.fullmatch(ops[0]) else set()
    reads = set(r for rs in regs[1:] for r in rs)
    if m.startswith(("lmw",)):
        d = int(ops[0][1:]); return reads, {f"r{i}" for i in range(d, 32)}
    if m.startswith(RD_DEST) or not dest: reads |= set(REG.findall(ops[0]))
    if m.startswith(("lwzu", "lhzu", "lbzu", "lfsu", "lfdu", "stwu")): pass
    return reads, dest
MEMO = {}
RT = {}
def rettype(name):
    """'v' void, 'f' float/double, 'r' integer/pointer, None unknown: from the generated definition"""
    if name in RT: return RT[name]
    out = subprocess.run(["grep", "-rhE", r"^[A-Za-z_][^;=()]*\b%s\(" % name, str(TREE), "--include=*.c"], capture_output=True, text=True).stdout.splitlines()
    r = None
    for l in out:
        if "{" in l:
            head = l[:l.index(name + "(")]
            head = head.replace("static", "").replace("inline", "").strip()
            r = "v" if head == "void" else "f" if head in ("f32", "f64", "float", "double") else "r"
            break
    RT[name] = r
    return r
def live_in(name, reg, depth=0):
    """True/False/None(unknown): does `name` read `reg` (its value at entry) on some path?"""
    key = (name, reg)
    if key in MEMO: return MEMO[key]
    MEMO[key] = False  # recursion: assume not (cycle)
    if name.startswith(("_savegpr", "_restgpr", "_savefpr", "_restfpr")):
        MEMO[key] = False; return False   # store/load r14..r31, f14..f31 only
    if name in ("memcpy", "memset", "strncpy", "strcpy", "memmove", "strcmp", "strlen", "strncmp"):
        MEMO[key] = reg in ("r3", "r4", "r5"); return MEMO[key]
    f = fn(name)
    if f is None or depth > 12:
        MEMO[key] = None; return None
    start = 0
    for (n, k) in f.entries:
        if n == name: start = k
    at = {i.addr: k for k, i in enumerate(f.ins)}
    res = False; seen = set(); stack = [start]
    while stack:
        k = stack.pop()
        if k in seen or k >= len(f.ins): continue
        seen.add(k); ins = f.ins[k]; m = ins.mnem
        if m in ("bl", "bctrl", "blrl") or (m == "b" and not LBL.search(ins.ops)):
            if m == "bl" or m == "b":
                t = ins.ops.strip()
                r = live_in(t, reg, depth + 1) if reg in ARGS else False
            else:
                r = reg in ARGS   # indirect: assume read
            if r is None: res = None if res is False else res
            elif r: res = True; break
            if m == "b": continue
            # after a call the arg/volatile registers are the callee's: r3..r12, f0..f13 dead-written
            if reg in ARGS or reg in ("r0", "r11", "r12"): continue
            stack.append(k + 1); continue
        rd, wr = rw(ins)
        if reg in rd and m not in ("blr",):
            res = True; break
        if m in ("blr",) or m.startswith("blr"):
            rt = rettype(name)
            if rt is None and reg in ("r3", "r4", "f1"): res = None if res is False else res
            elif rt == "f" and reg == "f1" or rt == "r" and reg == "r3": res = True; break
            if m == "blr": continue
        if m == "bctr":
            res = None if res is False else res; continue
        if reg in wr: continue
        if m.startswith("b") and m not in ("bl",):
            t = LBL.search(ins.ops)
            if t and int(t.group(1), 16) in at: stack.append(at[int(t.group(1), 16)])
            if m == "b": continue
        stack.append(k + 1)
    MEMO[key] = res
    return res
def _old_main():
    rows = [l.split("\t") for l in (Path(__file__).resolve().parent / "arity-known.tsv").read_text().splitlines()[1:]]
    for i, (callee, caller, why) in enumerate(r[:3] for r in rows):
        regs = re.findall(r"\b([rf]\d+) (?:holds|is)", why)
        m = re.search(r"\((\d+) of (\d+) arguments", why)
        out = []
        for reg in sorted(set(regs)):
            out.append(f"{reg}:{ {True:'READ',False:'dead',None:'?'}[live_in(callee, reg)] }")
        print(i, callee, caller, m.group(0) if m else "", " ".join(out) or "(no reg in why)")

def defparams(name):
    out = subprocess.run(["grep", "-rhE", r"^[A-Za-z_][^;=()]*\b%s\(" % name, str(TREE), "--include=*.c"],
                         capture_output=True, text=True).stdout.splitlines()
    for l in out:
        if "{" in l or l.rstrip().endswith(")"):
            ps = l[l.index(name + "(") + len(name) + 1:]
            depth = 1; s = ""
            for ch in ps:
                if ch == "(": depth += 1
                if ch == ")":
                    depth -= 1
                    if depth == 0: break
                s += ch
            return [p.strip() for p in s.split(",")] if s.strip() not in ("", "void") else []
    return None
def regs_of(params):
    r = f = 0; out = []
    for p in params:
        fl = re.match(r"^(const\s+)?(f32|f64|float|double)\b", p) and "*" not in p
        if fl: f += 1; out.append(f"f{f}")
        else: out.append(f"r{3 + r}"); r += 1
    return out
def full():
    rows = [l.split("\t") for l in (Path(__file__).resolve().parent / "arity-known.tsv").read_text().splitlines()[1:]]
    for i, (callee, caller, why) in enumerate(r[:3] for r in rows):
        m = re.search(r"\((\d+) of (\d+) arguments", why)
        ps = defparams(callee)
        if ps is None or not m: print(i, callee, caller, "no def"); continue
        cn = int(m.group(1)); regs = regs_of(ps)
        out = [f"{p.split()[-1].lstrip('*')}={reg}:{ {True:'READ',False:'dead',None:'?'}[live_in(callee, reg)] }" for p, reg in list(zip(ps, regs))[cn:]]
        print(i, callee, "<-", caller, f"{cn}/{len(ps)}", " ".join(out))


if __name__ == "__main__":
    full()
