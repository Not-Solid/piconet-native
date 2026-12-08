# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""MWCC inline-assembly kernels -> C.

The decomp writes some helpers as `static inline` functions whose body is an `asm { ... }` block
(include/psvec.h, mathutil*.h and others): retail's own code there is paired-single or hand-ordered
assembly that MWCC's C cannot produce. A kernel is translated instruction by instruction into C that
computes the same values in the same order, with every fused multiply-add spelt as a ppc_ops helper.

Only a fixed vocabulary is translated: loads and stores of floats, single and paired-single arithmetic,
and `lis` of a constant base. A paired-single register is two floats. A `psq_l`/`psq_st` value passes
through a register for real (a denormal becomes a signed zero under NI, a signalling NaN quiet): it is
loaded and stored with stage 1's ppc_psq_l / ppc_psq_st; `lfs`/`stfs` are plain loads and stores. A scalar
single operation writes both lanes; `fmr` and `fneg` write the first lane only (Gekko, paired-single mode).

One kernel whose meaning is a stage-1 helper is recognised whole, by its exact instruction sequence:
fpscr.h's `fpscr_floor` (save the FPSCR, round toward minus infinity, fctiw, restore) is ppc_fctiw_floor, and
fpscr_trunc.h's `fpscr_trunc` (fctiwz into a stack word pair) is ppc_fctiwz.

A kernel that uses anything else (FPSCR, quantised loads and stores, cache or time-base instructions) is not
guessed at: its definition becomes a prototype of the same name and signature, and the function is listed
for hand-written C.
"""
from __future__ import annotations

import re
from dataclasses import dataclass
from typing import Dict, List, Optional, Tuple

import names
from clex import Edits, Tok, lex, top_level
from textpass import _is_function_def, _skip_parens


class Untranslatable(Exception):
    pass


@dataclass
class Kernel:
    name: str
    translated: bool
    reason: str = ""
    ins: Tuple[str, ...] = ()


FLOAT_TYPES = {"f32", "f64", "float", "double"}
MEM_RE = re.compile(r"^(-?(?:0[xX][0-9A-Fa-f]+|\d+))\((\w+)\)$")
FIELD_RE = re.compile(r"^(\w+)\s*->\s*(\w+(?:\s*\.\s*\w+)*)$")
INT_RE = re.compile(r"^-?(?:0[xX][0-9A-Fa-f]+|\d+)$")


def _split_ops(s: str) -> List[str]:
    out, depth, cur = [], 0, ""
    for c in s:
        if c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
        if c == "," and depth == 0:
            out.append(cur.strip())
            cur = ""
        else:
            cur += c
    if cur.strip():
        out.append(cur.strip())
    return out


class _Body:
    def __init__(self, float_regs: Dict[str, str], other_regs: Dict[str, str], params: List[str]):
        self.fr = float_regs           # name -> declared type
        self.other = other_regs
        self.params = set(params)
        self.volatile: set = set()     # pointer parameters that are volatile: a device (the GX write-gather pipe)
        self.lines: list = []
        self.pair: set = set()         # registers whose second lane is read (they need it kept)
        self.lane1_known: set = set()  # registers whose second lane this kernel has written
        self.n = 0

    def tmp(self) -> str:
        self.n += 1
        return f"k{self.n}"

    def f(self, r: str) -> None:
        if r not in self.fr:
            raise Untranslatable(f"{r} is not a float register variable")

    def lane1(self, r: str) -> str:
        self.f(r)
        if r not in self.lane1_known:
            raise Untranslatable(f"second lane of {r} read before the kernel writes it")
        self.pair.add(r)
        return f"{r}_ps1"

    def set_scalar(self, d: str, expr: str) -> None:
        """A scalar single result: the Gekko writes it to both lanes."""
        self.f(d)
        self.lines.append(("scalar", d, expr))
        self.lane1_known.add(d)

    def set_lane0(self, d: str, expr: str) -> None:
        """fmr, fneg: the first lane only; the second keeps what it held."""
        self.f(d)
        self.lines.append(("lane0", d, expr))

    def set_pair(self, d: str, e0: str, e1: str) -> None:
        self.f(d)
        self.lines.append(("pair", d, e0, e1))
        self.lane1_known.add(d)

    def render(self) -> List[str]:
        """C statements; a second lane nobody reads is not computed."""
        out: List[str] = []
        for ln in self.lines:
            if isinstance(ln, str):
                out.append(ln)
            elif ln[0] == "lane0":
                out.append(f"{ln[1]} = {ln[2]};")
            elif ln[0] == "scalar":
                out.append(f"{ln[1]} = {ln[2]};")
                if ln[1] in self.pair:
                    out.append(f"{ln[1]}_ps1 = {ln[1]};")
            elif ln[1] in self.pair:
                a, b = self.tmp(), self.tmp()
                out.append(f"{{ f32 {a} = {ln[2]}; f32 {b} = {ln[3]}; {ln[1]} = {a}; {ln[1]}_ps1 = {b}; }}")
            else:
                out.append(f"{ln[1]} = {ln[2]};")
        return out

    def vstore(self, op: str, lane: int, value: str) -> Optional[str]:
        """A float stored through a volatile pointer parameter (a device: the write-gather pipe, where every store
        lands at offset 0): `vsim_stf`, the memory rule's volatile store (portable.h), or None for plain memory."""
        m = MEM_RE.match(op)
        if not m or m.group(2) not in self.volatile:
            return None
        off = int(m.group(1), 0) + 4 * lane
        return f"vsim_stf((void *)((u8 *)({m.group(2)}) + {off}), {value});"

    def mem(self, op: str, lane: int = 0) -> str:
        m = MEM_RE.match(op)
        if m:
            off, base = int(m.group(1), 0) + 4 * lane, m.group(2)
            if base not in self.other and base not in self.params:
                raise Untranslatable(f"base {base} is not a pointer of the kernel")
            return f"(*(f32 *)((u8 *)({base}) + {off}))"
        m = FIELD_RE.match(op)
        if m and lane == 0:
            return f"{m.group(1)}->{m.group(2)}"
        raise Untranslatable(f"memory operand {op}")


def translate_body(asm: str, float_regs: Dict[str, str], other_regs: Dict[str, str], params: List[str],
                   volatile: Optional[set] = None) -> Tuple[List[str], set, Tuple[str, ...]]:
    b = _Body(float_regs, other_regs, params)
    b.volatile = volatile or set()
    seen: List[str] = []
    text = re.sub(r"/\*.*?\*/", "", asm, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    for raw in text.splitlines():
        ln = raw.strip().rstrip(";")
        if not ln:
            continue
        m = re.match(r"^(\w+)\s*(.*)$", ln)
        if not m or ln.endswith(":"):
            raise Untranslatable(f"line {ln!r}")
        op, ops = m.group(1), _split_ops(m.group(2))
        seen.append(op)
        if op == "lfs" and len(ops) == 2:
            b.set_scalar(ops[0], b.mem(ops[1]))
        elif op == "stfs" and len(ops) == 2:
            b.f(ops[0])
            b.lines.append(b.vstore(ops[1], 0, ops[0]) or f"{b.mem(ops[1])} = {ops[0]};")
        elif op == "psq_l" and len(ops) == 4:
            if ops[3] not in ("0", "qr0"):
                raise Untranslatable("quantised load")
            ld = names.PSQ_LOAD
            if ops[2] == "0":
                b.set_pair(ops[0], f"{ld}(&{b.mem(ops[1], 0)})", f"{ld}(&{b.mem(ops[1], 1)})")
            elif ops[2] == "1":
                b.set_pair(ops[0], f"{ld}(&{b.mem(ops[1], 0)})", "1.0f")
            else:
                raise Untranslatable("psq_l W")
        elif op == "psq_st" and len(ops) == 4:
            if ops[3] not in ("0", "qr0"):
                raise Untranslatable("quantised store")
            b.f(ops[0])
            st = names.PSQ_STORE
            b.lines.append(b.vstore(ops[1], 0, ops[0]) or f"{st}(&{b.mem(ops[1], 0)}, {ops[0]});")
            if ops[2] == "0":
                b.lines.append(b.vstore(ops[1], 1, b.lane1(ops[0])) or f"{st}(&{b.mem(ops[1], 1)}, {b.lane1(ops[0])});")
            elif ops[2] != "1":
                raise Untranslatable("psq_st W")
        elif op in ("fadds", "fsubs", "fmuls", "fdivs") and len(ops) == 3:
            b.f(ops[1]); b.f(ops[2])
            c = {"fadds": "+", "fsubs": "-", "fmuls": "*", "fdivs": "/"}[op]
            b.set_scalar(ops[0], f"{ops[1]} {c} {ops[2]}")
        elif op in ("fmadds", "fmsubs", "fnmadds", "fnmsubs") and len(ops) == 4:
            # fD, fA, fC, fB: fA*fC (+/-) fB
            for r in ops[1:]:
                b.f(r)
            b.set_scalar(ops[0], f"ppc_{op}({ops[1]}, {ops[2]}, {ops[3]})")
        elif op in ("fmr", "fneg") and len(ops) == 2:
            b.f(ops[1])
            b.set_lane0(ops[0], ops[1] if op == "fmr" else f"-{ops[1]}")
        elif op in ("ps_add", "ps_sub", "ps_mul", "ps_div") and len(ops) == 3:
            c = {"ps_add": "+", "ps_sub": "-", "ps_mul": "*", "ps_div": "/"}[op]
            b.f(ops[1]); b.f(ops[2])
            b.set_pair(ops[0], f"{ops[1]} {c} {ops[2]}", f"{b.lane1(ops[1])} {c} {b.lane1(ops[2])}")
        elif op in ("ps_muls0", "ps_muls1") and len(ops) == 3:
            b.f(ops[1]); b.f(ops[2])
            s = ops[2] if op == "ps_muls0" else b.lane1(ops[2])
            b.set_pair(ops[0], f"{ops[1]} * {s}", f"{b.lane1(ops[1])} * {s}")
        elif op in ("ps_madd", "ps_msub", "ps_nmadd", "ps_nmsub") and len(ops) == 4:
            h = "ppc_f" + op[3:] + "s"
            for r in ops[1:]:
                b.f(r)
            b.set_pair(ops[0], f"{h}({ops[1]}, {ops[2]}, {ops[3]})",
                       f"{h}({b.lane1(ops[1])}, {b.lane1(ops[2])}, {b.lane1(ops[3])})")
        elif op in ("ps_madds0", "ps_madds1") and len(ops) == 4:
            for r in ops[1:]:
                b.f(r)
            s = ops[2] if op == "ps_madds0" else b.lane1(ops[2])
            b.set_pair(ops[0], f"ppc_fmadds({ops[1]}, {s}, {ops[3]})",
                       f"ppc_fmadds({b.lane1(ops[1])}, {s}, {b.lane1(ops[3])})")
        elif op in ("ps_merge00", "ps_merge01", "ps_merge10", "ps_merge11") and len(ops) == 3:
            b.f(ops[1]); b.f(ops[2])
            e0 = ops[1] if op[8] == "0" else b.lane1(ops[1])
            e1 = ops[2] if op[9] == "0" else b.lane1(ops[2])
            b.set_pair(ops[0], e0, e1)
        elif op == "lis" and len(ops) == 2 and INT_RE.match(ops[1]):
            if ops[0] not in b.other:
                raise Untranslatable(f"lis into {ops[0]}")
            v = (int(ops[1], 0) & 0xFFFF) << 16
            b.lines.append(f"{ops[0]} = ({b.other[ops[0]]})0x{v:08X}u;")
        else:
            raise Untranslatable(f"instruction {op}")
    return b.render(), b.pair, tuple(seen)


# fpscr.h's floor: the FPSCR saved, RN set to toward minus infinity (FPSCR bits 30 and 31), fctiw, the word
# stored, the FPSCR restored; the low word is returned. (mnemonic, operand pattern) per line.
FLOOR_SEQ = [("mffs", r"(\w+)"), ("mtfsb1", r"30"), ("mtfsb1", r"31"), ("fctiw", r"(\w+),(\w+)"),
             ("stfd", r"(\w+),(\w+)"), ("mtfsf", r"255,(\w+)")]


# fpscr_trunc.h's truncation: fctiwz, the word pair stored, the low word returned (the stage-1 helper ppc_fctiwz,
# as a plain (s32) cast is; the kernel exists only for where retail homes the pair, which is no value)
TRUNC_SEQ = [("fctiwz", r"(\w+),(\w+)"), ("stfd", r"(\w+),(\w+)")]


def trunc_kernel(asm: str, post: str, float_params: List[str]) -> Optional[str]:
    """The C of fpscr_trunc (`return ppc_fctiwz(x);`) when the block is exactly that sequence."""
    text = re.sub(r"/\*.*?\*/", "", asm, flags=re.S)
    lines = [ln.strip().rstrip(";") for ln in text.splitlines() if ln.strip()]
    if len(lines) != len(TRUNC_SEQ):
        return None
    got = []
    for ln, (op, pat) in zip(lines, TRUNC_SEQ):
        m = re.match(r"^(\w+)\s*(.*)$", ln)
        if not m or m.group(1) != op:
            return None
        o = re.fullmatch(pat, re.sub(r"\s+", "", m.group(2)))
        if not o:
            return None
        got.append(o.groups())
    (t, x), (t2, w) = got
    if t != t2 or x not in float_params or re.sub(r"\s+", "", post) != f"return{w}[1];":
        return None
    return f"return {names.FCTIWZ}({x});"


def floor_kernel(asm: str, post: str, float_params: List[str]) -> Optional[str]:
    """The C of fpscr_floor (`return ppc_fctiw_floor(x);`) when the block is exactly that sequence."""
    text = re.sub(r"/\*.*?\*/", "", asm, flags=re.S)
    lines = [ln.strip().rstrip(";") for ln in text.splitlines() if ln.strip()]
    if len(lines) != len(FLOOR_SEQ):
        return None
    got = []
    for ln, (op, pat) in zip(lines, FLOOR_SEQ):
        m = re.match(r"^(\w+)\s*(.*)$", ln)
        if not m or m.group(1) != op:
            return None
        o = re.fullmatch(pat, re.sub(r"\s+", "", m.group(2)))
        if not o:
            return None
        got.append(o.groups())
    fpscr, (t, x), (t2, w), fpscr2 = got[0][0], got[3], got[4], got[5][0]
    if fpscr != fpscr2 or t != t2 or x not in float_params:
        return None
    if re.sub(r"\s+", "", post) != f"return{w}[1];":
        return None
    return f"return {names.FCTIW_FLOOR}({x});"


DECL_RE = re.compile(r"^\s*(?:const\s+)?(?:register\s+)?(?:const\s+)?([A-Za-z_]\w*(?:\s*\*+)?)\s*(.*?)\s*;\s*$", re.S)


def _params(text: str) -> List[Tuple[str, str]]:
    """(type, name) of each parameter of a parameter list's text."""
    out = []
    for p in _split_ops(text):
        p = re.sub(r"\bregister\b", "", p).strip()
        if p in ("void", ""):
            continue
        m = re.match(r"^(.*?)(\w+)$", p, re.S)
        if not m:
            raise Untranslatable(f"parameter {p!r}")
        out.append((m.group(1).strip(), m.group(2)))
    return out


def rewrite(src: str, ed: Edits, toks: List[Tok]) -> List[Kernel]:
    """Replace every function of `src` whose body holds an asm block. Returns what was done with each."""
    done: List[Kernel] = []
    for a, b in top_level(toks):
        if toks[a].kind == "pp" or not _is_function_def(toks, a, b):
            continue
        open_i = next(i for i in range(a, b + 1) if toks[i].text == "{" and toks[i].depth == toks[a].depth)
        asm_i = [i for i in range(open_i, b) if toks[i].kind == "id" and toks[i].text == "asm" and toks[i + 1].text == "{"]
        if not asm_i:
            continue
        close_p = open_i - 1
        open_p = close_p
        while not (toks[open_p].text == "(" and toks[open_p].paren == toks[close_p].paren):
            open_p -= 1
        name = toks[open_p - 1].text
        head = src[toks[a].start:toks[close_p].end]
        try:
            if len(asm_i) != 1:
                raise Untranslatable("more than one asm block")
            ai = asm_i[0]
            ae = next(i for i in range(ai + 2, b + 1) if toks[i].text == "}" and toks[i].depth == toks[ai + 1].depth)
            params = _params(src[toks[open_p].end:toks[close_p].start])
            float_regs: Dict[str, str] = {}
            other: Dict[str, str] = {}
            for ty, nm in params:
                if ty.replace("const", "").strip() in FLOAT_TYPES:
                    float_regs[nm] = ty
            # the locals declared before the asm block
            pre = src[toks[open_i].end:toks[ai].start]
            post = src[toks[ae].end:toks[b].start]
            sig = re.sub(r"\bregister\s+", "", head)
            fl = floor_kernel(src[toks[ai + 1].end:toks[ae].start], post, list(float_regs))
            if fl is not None:
                ed.replace(toks[a].start, toks[b].end, sig + " {\n    " + fl + "\n}", "kernel")
                done.append(Kernel(name, True, "fpscr floor", ins=tuple(op for op, _ in FLOOR_SEQ)))
                continue
            tr = trunc_kernel(src[toks[ai + 1].end:toks[ae].start], post, list(float_regs))
            if tr is not None:
                ed.replace(toks[a].start, toks[b].end, sig + " {\n    " + tr + "\n}", "kernel")
                done.append(Kernel(name, True, "fctiwz truncation", ins=tuple(op for op, _ in TRUNC_SEQ)))
                continue
            decl_lines: List[str] = []
            for stmt in [s for s in re.sub(r"/\*.*?\*/", "", pre, flags=re.S).split(";") if s.strip()]:
                m = re.match(r"^\s*(?:register\s+)?([A-Za-z_]\w*)\s*(\**)\s*(.*)$", stmt.strip(), re.S)
                if not m or "=" in stmt and m.group(1) in FLOAT_TYPES:
                    raise Untranslatable(f"local declaration {stmt.strip()!r}")
                ty, stars, rest = m.group(1), m.group(2), m.group(3)
                if "=" in rest or "[" in rest:
                    raise Untranslatable(f"local declaration {stmt.strip()!r}")
                for nm in [x.strip() for x in rest.split(",")]:
                    st = stars
                    while nm.startswith("*"):
                        st += "*"
                        nm = nm[1:].strip()
                    if ty in FLOAT_TYPES and not st:
                        float_regs[nm] = ty
                        decl_lines.append(f"{ty} {nm};")
                    else:
                        other[nm] = f"{ty} {st}".strip()
                        decl_lines.append(f"{ty} {st}{nm};")
            for nm in float_regs:
                if float_regs[nm] not in ("f32", "float"):
                    raise Untranslatable(f"{nm} is a double register")
            lines, pair, ins = translate_body(src[toks[ai + 1].end:toks[ae].start], float_regs, other,
                                              [n for _, n in params],
                                              {n for t, n in params if re.search(r"\bvolatile\b", t)})
            body = ["{"]
            body += ["    " + d for d in decl_lines]
            if pair:
                body.append("    f32 " + ", ".join(f"{r}_ps1" for r in sorted(pair)) + ";")
            body += ["    " + ln for ln in lines]
            tail = post.strip()
            if tail:
                body += ["    " + ln.strip() for ln in tail.splitlines() if ln.strip()]
            body.append("}")
            sig = re.sub(r"\bregister\s+", "", head)
            ed.replace(toks[a].start, toks[b].end, sig + " " + "\n".join(body), "kernel")
            done.append(Kernel(name, True, ins=ins))
        except Untranslatable as e:
            sig = re.sub(r"\bregister\s+", "", head)
            sig = re.sub(r"^\s*static\s+inline\s+", "", sig)
            ed.replace(toks[a].start, toks[b].end,
                       f"/* kernel left for hand-written C ({e}) */\n{sig};", "kernel")
            done.append(Kernel(name, False, str(e)))
    return done
