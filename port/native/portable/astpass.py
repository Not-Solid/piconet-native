# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The passes that need types: fused multiply-adds and float -> integer conversions.

clang parses each unit (`-ast-dump=json`) and this module reads the tree. clang is shown the unit with
the text passes' edits masked in at the original offsets (clex.Edits.masked), so every location in the
tree is an offset of the decomp's own text and the edits made here join the text passes' in one list.

Fused multiply-adds
    Retail fuses `a*b + c` only where MWCC contracted it, and the C does not say where. The rule below is
    MWCC's own, measured on GC/1.3.2 with probe functions (README, "How MWCC contracts"):
      - only inside one expression tree: the product must be a direct operand of the + or - (parentheses
        aside); a cast between them, even to the same type, stops it; so does a type change;
      - a product of two constants is folded and is no product;
      - `P + c`, `P - c` fuse the left product (fmadd, fmsub); else `c + P`, `c - P` the right one (fmadd,
        fnmsub); else `-(P) + c`, `c + -(P)` are fnmsub and `c - -(P)` fmadd; `x += P`, `x -= P` likewise;
      - a minus sign directly over a fused `P + c` or `P - c` joins it (fnmadd, fnmsub);
      - a product that occurs more than once in a function is computed once (common subexpression) and
        is then NOT fused anywhere.
    The last point depends on MWCC's dataflow, which no reading of the C settles. So the marking is held to
    the assembly: per function, the fused instructions the rule predicts are counted against the ones dtk's
    disassembly has, by kind. tables/fma.tsv records the outcome per unit; a unit whose counts disagree is
    marked by the rule all the same and listed.

Float -> integer
    MWCC compiles a cast to a signed integer of 32 bits or less, or to an unsigned one of 16 or less, as
    fctiwz; to unsigned 32 as a call of the runtime's __cvt_fp2unsigned. C's own conversion is undefined out
    of range and differs between x86 and ARM, so each becomes a call: ppc_fctiwz(x), ppc_cvt_fp2unsigned(x).
"""
from __future__ import annotations

import json
import multiprocessing
import os
import re
import subprocess
import tempfile
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import memrule
import signatures
import names

FMA_HEADER = ["unit", "functions", "verdict", "sites marked", "sites left (shared product)",
              "sites left (contraction off)", "fused, not marked (macro)", "marked in a #define",
              "predicted fused (s/d)", "asm fused (s/d)", "detail", "float->int marked", "asm fctiw(z)",
              "to unsigned 32", "asm __cvt_fp2unsigned", "float->int not marked (64-bit, macro)",
              "variable shifts marked", "asm slw/srw/sraw", "variable shifts not marked (macro)",
              "float <= >= (C)", "asm fcmp read through cror", "asm single multiplies by a double (25-bit)"]
FUSED = ["fmadds", "fmsubs", "fnmadds", "fnmsubs", "fmadd", "fmsub", "fnmadd", "fnmsub"]
PS_FUSED = {"ps_madd": "fmadds", "ps_madds0": "fmadds", "ps_madds1": "fmadds", "ps_msub": "fmsubs",
            "ps_nmadd": "fnmadds", "ps_nmsub": "fnmsubs"}
HELPER_KIND = {}
for _k in FUSED:
    HELPER_KIND["ppc_" + _k] = _k
    HELPER_KIND["__" + _k] = _k

# what clang must know to parse a masked unit: MWCC's intrinsics (the unit still spells them its own way)
PRELUDE = """\
double __fabs(double); float __fabsf(float); double __fnabs(double);
float __fmadds(float, float, float); float __fmsubs(float, float, float);
float __fnmadds(float, float, float); float __fnmsubs(float, float, float);
double __fmadd(double, double, double); double __fmsub(double, double, double);
double __fnmadd(double, double, double); double __fnmsub(double, double, double);
double __frsqrte(double); double __fres(double);
unsigned int __rlwinm(unsigned int, int, int, int); unsigned int __rlwnm(unsigned int, int, int, int);
unsigned int __rlwimi(unsigned int, unsigned int, int, int, int);
int __cntlzw(unsigned int); int __abs(int); int __labs(int);
unsigned int __lwbrx(void *, int); unsigned short __lhbrx(void *, int);
"""
# what the site overrides (site-overrides.tsv) and the dropped prototypes (class ppc-decl) leave the unit
# calling: stage 1's names, so that clang types every call as the compile against stage 1's headers will
PRELUDE += """\
typedef signed char int8_t; typedef unsigned char uint8_t; typedef short int16_t; typedef unsigned short uint16_t;
typedef int int32_t; typedef unsigned int uint32_t; typedef long long int64_t; typedef unsigned long long uint64_t;
extern uint8_t *ppc_mem_bias;
#define PPC_PTR(T, guest_addr) ((T *)(ppc_mem_bias + (uint32_t)(guest_addr)))
int ppc_nlt(double a, double b); int ppc_ngt(double a, double b);
uint32_t ppc_slw(uint32_t x, uint32_t n); uint32_t ppc_srw(uint32_t x, uint32_t n); int32_t ppc_sraw(int32_t x, uint32_t n);
float ppc_fmuls_d(double a, double c); float ppc_fmadds_d(double a, double c, double b);
float ppc_fmsubs_d(double a, double c, double b);
void *sim_host(uint32_t a); uint32_t sim_guest(const void *p);
#define SIM_P(T, a) ((T *)sim_host(a))
#define SIM_A(p) sim_guest(p)
""" + "".join(d + "\n" for ds in names.STAGE1_DECLS.values() for d in ds)
# warnings off but the two that say a non-void function can return without a value (calltypes.py: a caller that
# reads that result reads a register the callee never set), and the three that say a local can be read before it is
# set (uninit_reads: what the console reads there is whatever its register or stack slot last held, and clang is
# free to make anything of it, differently per target; portable/uninit-known.tsv); errors as before
CLANG_FLAGS = ["-std=gnu17", "-fsyntax-only", "-ffreestanding", "-nostdinc", "-Wno-everything", "-Wreturn-type",
               "-Wreturn-mismatch", "-Wno-error=return-mismatch", "-Wuninitialized", "-Wsometimes-uninitialized",
               "-Wconditional-uninitialized", "-fno-caret-diagnostics", "-ferror-limit=0",
               "-Wno-error=implicit-function-declaration", "-Wno-error=int-conversion",
               "-Wno-error=incompatible-pointer-types", "-Wno-error=implicit-int",
               "-Wno-error=incompatible-function-pointer-types", "-Wno-error=return-type",
               "--target=x86_64-unknown-linux-gnu", "-Xclang", "-ast-dump=json"]
FLOATS = {"float": True, "double": False}       # -> single?


def clang_version(clang: str) -> str:
    return subprocess.run([clang, "--version"], text=True, capture_output=True).stdout.splitlines()[0].strip()


# ---------------------------------------------------------------------------------------------------- the tree
def _ty(n: dict) -> str:
    t = n.get("type") or {}
    s = t.get("desugaredQualType") or t.get("qualType") or ""
    return re.sub(r"\b(const|volatile|register)\b", "", s).strip()


def _locate(node, state: dict) -> None:
    """Give every location its file: clang prints `file` only when it changes, in print order."""
    stack = [node]
    while stack:
        n = stack.pop()
        if isinstance(n, dict):
            if "offset" in n:
                if "file" in n:
                    state["file"] = n["file"]
                n["_f"] = state["file"]
            # children in reverse so they pop in order
            for v in reversed(list(n.values())):
                if isinstance(v, (dict, list)):
                    stack.append(v)
        elif isinstance(n, list):
            for v in reversed(n):
                if isinstance(v, (dict, list)):
                    stack.append(v)



def _fn_params(ft: str) -> List[str]:
    """The parameter types of a function type's spelling `R (A, B)`, [] for `(void)` or none."""
    m = re.search(r"\((.*)\)\s*$", ft)
    if not m or m.group(1).strip() in ("", "void"):
        return []
    out, depth, cur = [], 0, ""
    for c in m.group(1):
        if c == "," and depth == 0:
            out.append(cur.strip())
            cur = ""
            continue
        depth += c in "(["
        depth -= c in ")]"
        cur += c
    out.append(cur.strip())
    return out


def _register_type(t: str) -> Optional[str]:
    """The host type a forwarded Gekko register is passed in: a pointer, a float, a double, a 64-bit integer, else
    a 32-bit one; None for an aggregate or something unspelled (left as it is)."""
    t = re.sub(r"\b(const|volatile|restrict|__restrict)\b", "", t).strip()
    if "*" in t or "(" in t or "[" in t:
        return "void *"
    if t in ("float", "f32"):
        return "float"
    if t in ("double", "f64"):
        return "double"
    if t in ("long long", "unsigned long long", "s64", "u64", "int64_t", "uint64_t"):
        return "unsigned long long"
    if re.match(r"^(enum\s+\w+|(unsigned |signed )?(int|char|short|long)|unsigned|[us](8|16|32)|BOOL|_Bool|bool|"
                r"u?int(8|16|32)_t|size_t)$", t):
        return "unsigned int"
    return None     # an aggregate, or a typedef that may be a pointer or a struct: left as it is

class Where:
    """Turns clang's locations into offsets of the main file's text.

    A token written in the file has one place. A token that came out of a macro has two: where it is spelt
    (the #define's line, or the macro argument at the use) and where the macro is used. Which one an edit
    needs depends on the expression: `x * k + MTXA[0][3]` is edited at the use, with the macro name taken
    whole; an expression written inside a #define is edited in the #define. `mode` picks: 0 = where the token
    is spelt, 1 = the whole macro use for tokens that are not macro arguments. A caller tries 0, then 1, and
    keeps the first whose ranges pass its own check of the text between them.
    """

    def __init__(self, main: str, text: str, funclike: set):
        self.main, self.text, self.funclike = main, text, funclike

    def point(self, loc: dict, end: bool, mode: int) -> Optional[int]:
        if "offset" in loc and "spellingLoc" not in loc:
            if loc.get("_f") != self.main:
                return None
            return loc["offset"] + (loc.get("tokLen", 0) if end else 0)
        sp, ex = loc.get("spellingLoc") or {}, loc.get("expansionLoc") or {}
        arg = bool(sp.get("isMacroArgExpansion") or ex.get("isMacroArgExpansion"))
        if mode == 0 or arg:
            if sp.get("_f") != self.main or "offset" not in sp:
                return None
            return sp["offset"] + (sp.get("tokLen", 0) if end else 0)
        if ex.get("_f") != self.main or "offset" not in ex:
            return None
        if not end:
            return ex["offset"]
        m = re.compile(r"[A-Za-z_]\w*").match(self.text, ex["offset"])
        if not m:
            return None
        e = m.end()
        if m.group() in self.funclike:
            j = e
            while j < len(self.text) and self.text[j] in " \t":
                j += 1
            if j < len(self.text) and self.text[j] == "(":
                depth = 0
                while j < len(self.text):
                    c = self.text[j]
                    if c == "(":
                        depth += 1
                    elif c == ")":
                        depth -= 1
                        if depth == 0:
                            return j + 1
                    j += 1
                return None
        return e

    def range(self, n: dict, mode: int) -> Optional[Tuple[int, int]]:
        r = n.get("range") or {}
        b = self.point(r.get("begin") or {}, False, mode)
        e = self.point(r.get("end") or {}, True, mode)
        if b is None or e is None or e < b:
            return None
        return b, e

    def between(self, a: int, b: int, allowed: str) -> bool:
        """Only blanks, comments, parentheses and exactly the operator `allowed` between two offsets."""
        if b < a:
            return False
        t = re.sub(r"/\*.*?\*/", "", self.text[a:b], flags=re.S)
        t = re.sub(r"\\\n", "", t)
        t = re.sub(r"[\s()]", "", t)
        return t == allowed

    # a struct or union defined in a type name inside an expression (`((struct { u8 pad[184]; f32 x; } *)p)->x`):
    # its braces and semicolons are the type's, not statements'
    _RECORD_BODY = re.compile(r"\b(?:struct|union)\s*(?:[A-Za-z_]\w*\s*)?\{[^{}]*\}")

    # a compound literal's initialiser list (`(Color){0xA0, 0x50, 0x50, 0x00}`): braces with no statement in them
    _INIT_LIST = re.compile(r"\{[^;{}]*\}")

    def enclosed(self, a: int, b: int, literals: bool = False) -> bool:
        """[a, b) is a balanced piece of one expression. A record type defined in a cast inside it counts as one
        token: before, such an expression was never located, so the memory rule left its access in host order
        (fn_1_438AC's `((struct { u8 pad[184]; f32 x, y, z; } *)arg1)->x *= scale.x`: every bone's x scale 0).
        With `literals`, a compound literal's initialiser list counts as one token too (a call's arguments:
        name_entry's fn_10_261E4 passes `(Color){...}` by value to fn_800081C8, which takes the copy's address)."""
        t = self.text[a:b]
        while True:
            u = self._RECORD_BODY.sub("struct _", t)
            if literals:
                u = self._INIT_LIST.sub("_", u)
            if u == t:
                break
            t = u
        depth = 0
        for c in t:
            if c in "([":
                depth += 1
            elif c in ")]":
                depth -= 1
                if depth < 0:
                    return False
            elif c in ";{}":
                return False
        return depth == 0 and "\n#" not in t

    def fma(self, whole: dict, a: dict, b: dict, c: dict, order: str, pre: str, mid: str):
        """Ranges (whole, a, b, c) of a fused site, or None. `order` is "PC" (the product is written first) or
        "CP"; `pre` is what stands before the first operand and `mid` between the product and the addend."""
        for mode in (0, 1):
            rw, ra, rb, rc = (self.range(x, mode) for x in (whole, a, b, c))
            if None in (rw, ra, rb, rc):
                continue
            if not (rw[0] <= min(ra[0], rc[0]) and max(rb[1], rc[1]) <= rw[1]):
                continue
            if not self.between(ra[1], rb[0], "*"):
                continue
            if order == "PC":
                ok = self.between(rw[0], ra[0], pre) and self.between(rb[1], rc[0], mid) \
                    and self.between(rc[1], rw[1], "")
            else:
                ok = self.between(rw[0], rc[0], pre) and self.between(rc[1], ra[0], mid) \
                    and self.between(rb[1], rw[1], "")
            if ok and all(self.enclosed(*r) for r in (ra, rb, rc)):
                return rw, ra, rb, rc
        return None

    def binary(self, whole: dict, a: dict, b: dict, op: str):
        """Ranges (whole, a, b) of `a op b` written as such in the file, or None."""
        for mode in (0, 1):
            rw, ra, rb = (self.range(x, mode) for x in (whole, a, b))
            if None in (rw, ra, rb):
                continue
            if rw[0] != ra[0] or rw[1] != rb[1] or not self.between(ra[1], rb[0], op):
                continue
            if self.enclosed(*ra) and self.enclosed(*rb):
                return rw, ra, rb
        return None

    def operand(self, whole: dict, op: dict) -> Optional[Tuple[int, int]]:
        for mode in (0, 1):
            rw, ro = self.range(whole, mode), self.range(op, mode)
            if rw is None or ro is None or not (rw[0] <= ro[0] and ro[1] <= rw[1]):
                continue
            if self.enclosed(*ro):
                return ro
        return None


def _strip(n: dict) -> dict:
    while n.get("kind") == "ParenExpr" and n.get("inner"):
        n = n["inner"][0]
    return n


def _is_const(n: dict) -> bool:
    n = _strip(n)
    k = n.get("kind")
    if k in ("FloatingLiteral", "IntegerLiteral", "CharacterLiteral"):
        return True
    if k in ("ImplicitCastExpr", "CStyleCastExpr", "ConstantExpr") and n.get("inner"):
        return _is_const(n["inner"][0])
    if k == "UnaryOperator" and n.get("opcode") in ("-", "+") and n.get("inner"):
        return _is_const(n["inner"][0])
    return False


LOCALS: set = set()      # ids of the parameters and automatic variables of the file being read


def _is_register(n: dict) -> bool:
    """A value MWCC can hold in a register: a parameter or automatic variable, or a member or element of
    one, read directly (nothing reached through a pointer)."""
    while True:
        n = _strip(n)
        k = n.get("kind")
        inner = n.get("inner") or []
        if k == "ImplicitCastExpr" and n.get("castKind") in ("LValueToRValue", "ArrayToPointerDecay", "NoOp") and inner:
            n = inner[0]
        elif k == "MemberExpr" and not n.get("isArrow") and inner:
            n = inner[0]
        elif k == "ArraySubscriptExpr" and len(inner) == 2 and _is_const(inner[1]):
            base = _strip(inner[0])
            if not (base.get("kind") == "ImplicitCastExpr" and base.get("castKind") == "ArrayToPointerDecay"):
                return False
            n = base
        else:
            break
    return k == "DeclRefExpr" and (n.get("referencedDecl") or {}).get("id") in LOCALS


def _product(n: dict, ty: str, compound: bool = False) -> Optional[dict]:
    """The multiplication MWCC can fuse into the + or - above it (or the += / -= when `compound`), or None."""
    n = _strip(n)
    if n.get("kind") == "BinaryOperator" and n.get("opcode") == "*" and _ty(n) == ty:
        a, b = n["inner"]
        if _is_const(a) and _is_const(b):
            return None                 # folded at compile time
        if not compound and not _is_register(a) and _key(a) == _key(b):
            # `M*M + c` with M read from memory: the load is shared and the product stays apart (measured;
            # `x += M*M` does fuse)
            return None
        return n
    return None


def _collect_locals(n) -> None:
    stack = [n]
    while stack:
        x = stack.pop()
        if isinstance(x, dict):
            k = x.get("kind")
            if k == "ParmVarDecl" or (k == "VarDecl" and x.get("storageClass") not in ("static", "extern")):
                LOCALS.add(x.get("id"))
            stack.extend(v for v in x.get("inner") or [] if isinstance(v, dict))


def _neg_product(n: dict, ty: str, compound: bool = False) -> Optional[dict]:
    n = _strip(n)
    if n.get("kind") == "UnaryOperator" and n.get("opcode") == "-" and _ty(n) == ty and n.get("inner"):
        return _product(n["inner"][0], ty, compound)
    return None


def _key(n: dict) -> str:
    """A structural spelling of an expression: equal keys = the same computation as far as the text says."""
    k = n.get("kind")
    inner = n.get("inner") or []
    if k in ("ParenExpr",) and inner:
        return _key(inner[0])
    if k == "ImplicitCastExpr" and inner:
        return _key(inner[0])
    if k == "DeclRefExpr":
        return "v:" + str((n.get("referencedDecl") or {}).get("id"))
    if k in ("FloatingLiteral", "IntegerLiteral", "CharacterLiteral"):
        return f"c:{n.get('value')}"
    if k == "MemberExpr":
        return f"m({_key(inner[0])}){'->' if n.get('isArrow') else '.'}{n.get('name')}"
    tag = n.get("opcode") or n.get("castKind") or ""
    return f"{k}{tag}[{_ty(n)}](" + ",".join(_key(c) for c in inner) + ")"


class Site:
    __slots__ = ("kind", "single", "whole", "parts", "pkey", "macro", "decided", "fn", "why", "use", "compound",
                 "in_body")

    def __init__(self, kind, single, whole, parts, pkey, macro, fn, use=None, compound=False):
        self.kind, self.single, self.whole, self.parts, self.pkey, self.macro, self.fn = \
            kind, single, whole, parts, pkey, macro, fn
        self.decided = True
        self.why = ""
        self.use = use              # an unlocated site: the (start, end) of the macro use it expands from
        self.compound = compound
        self.in_body = False        # located in a #define's text by locate_macro_sites


class FnInfo:
    def __init__(self, name: str, in_main: bool):
        self.name = name
        self.in_main = in_main
        self.pos: Optional[int] = None          # offset of the definition in the main file
        self.sites: List[Site] = []
        self.explicit: Dict[str, int] = {}      # fused helper calls written in the source (or by a kernel)
        self.calls: List[str] = []
        self.products: Dict[str, int] = {}      # product key -> occurrences
        self.casts: List[Tuple[str, Tuple[int, int], bool]] = []   # (target, operand range, compound?)
        self.cast_macro = 0
        self.compound_casts: List[Tuple[Tuple[int, int], list, str]] = []
        self.cast_other: Dict[str, int] = {}
        self.fp2u_explicit = 0
        self.shifts: List[Tuple[Tuple[int, int], list]] = []     # (whole range, parts)
        self.divides: List[Tuple[Tuple[int, int], list]] = []    # (whole range, parts): class divide
        self.divide_macro = 0
        self.shift_macro = 0
        self.cmp2 = 0                           # float compares <= and >= (C: false on a NaN)


def analyse(tree: dict, main: str, text: str, funclike: set) -> Dict[str, FnInfo]:
    _locate(tree, {"file": None})
    LOCALS.clear()
    fns: Dict[str, FnInfo] = {}
    w = Where(main, text, funclike)

    def visit(n: dict, fi: FnInfo, neg_parent: Optional[dict]) -> None:
        k = n.get("kind")
        inner = [c for c in (n.get("inner") or []) if isinstance(c, dict)]
        ty = _ty(n)
        if k == "BinaryOperator" and n.get("opcode") == "*" and ty in FLOATS:
            a, b = inner
            if not (_is_const(a) and _is_const(b)):
                key = _key(n)
                fi.products[key] = fi.products.get(key, 0) + 1
        site = None
        if k == "BinaryOperator" and n.get("opcode") in ("+", "-") and ty in FLOATS:
            L, R = inner
            plus = n["opcode"] == "+"
            p = _product(L, ty)
            if p is not None:
                site = ("madd" if plus else "msub", p, R)
            else:
                p = _product(R, ty)
                if p is not None:
                    site = ("madd" if plus else "nmsub", p, L)
                else:
                    p = _neg_product(L, ty) if plus else None
                    if p is not None:
                        site = ("nmsub", p, R)
                    else:
                        p = _neg_product(R, ty)
                        if p is not None:
                            site = ("nmsub" if plus else "madd", p, L)
            if site:
                kind, p, c = site
                whole_node = n
                # how the site is written: which comes first, and what stands around the operands
                l_is, r_is = _strip(L), _strip(R)
                if l_is is p:
                    order, pre, mid = "PC", "", n["opcode"]
                elif r_is is p:
                    order, pre, mid = "CP", "", n["opcode"]
                elif l_is.get("kind") == "UnaryOperator" and _strip(l_is["inner"][0]) is p:
                    order, pre, mid = "PC", "-", n["opcode"]
                else:
                    order, pre, mid = "CP", "", n["opcode"] + "-"
                # a minus directly over a fused P + c or P - c joins it
                if neg_parent is not None and _strip(neg_parent["inner"][0]) is n and kind in ("madd", "msub") \
                        and (l_is is p or (plus and r_is is p)):
                    kind = "n" + kind
                    whole_node = neg_parent
                    pre = "-"
                helper = names.FMA[(FLOATS[ty], kind)]
                r = w.fma(whole_node, p["inner"][0], p["inner"][1], c, order, pre, mid)
                parts = None if r is None else [helper + "(", r[1], ", ", r[2], ", ", r[3], ")"]
                fi.sites.append(Site(kind, FLOATS[ty], r[0] if r else None, parts, _key(p), r is None, fi.name,
                                     use=None if r else w.range(whole_node, 1)))
        elif k == "CompoundAssignOperator" and n.get("opcode") in ("+=", "-="):
            cty = re.sub(r"\b(const|volatile)\b", "", (n.get("computeResultType") or {}).get("desugaredQualType")
                         or (n.get("computeResultType") or {}).get("qualType") or "").strip()
            if cty in FLOATS:
                L, R = inner
                plus = n["opcode"] == "+="
                p = _product(R, cty, True)
                kind = None
                if p is not None:
                    kind = "madd" if plus else "nmsub"
                else:
                    p = _neg_product(R, cty, True)
                    if p is not None:
                        kind = "nmsub" if plus else "madd"
                if kind:
                    r = None
                    if _simple_lvalue(L):
                        # the text is `L op= a * b` (or `L op= -(a * b)`), with L as the addend
                        mid = n["opcode"] + ("" if _strip(R) is p else "-")
                        r = w.fma(n, p["inner"][0], p["inner"][1], L, "CP", "", mid)
                    helper = names.FMA[(FLOATS[cty], kind)]
                    parts = None if r is None else [r[3], " = " + helper + "(", r[1], ", ", r[2], ", ", r[3], ")"]
                    fi.sites.append(Site(kind, FLOATS[cty], r[0] if r else None, parts, _key(p), r is None, fi.name,
                                         use=None if r else w.range(n, 1), compound=True))
            pass
        if k == "CompoundAssignOperator":
            cty = re.sub(r"\b(const|volatile)\b", "", (n.get("computeResultType") or {}).get("desugaredQualType")
                         or (n.get("computeResultType") or {}).get("qualType") or "").strip()
            if cty in FLOATS and ty and ty not in FLOATS and not ty.endswith("*") and len(inner) == 2:
                # `i op= f`: the float result converts back to the integer inside the operator, with no cast
                # node; written out as `i = conv(i op (f))`
                L, R = inner
                done = False
                conv = {"fctiwz": names.FCTIWZ, "fp2u": names.FP2UNSIGNED}.get(_conv(ty))
                if conv and _simple_lvalue(L):
                    for mode in (0, 1):
                        rw, rl, rr = w.range(n, mode), w.range(L, mode), w.range(R, mode)
                        if None in (rw, rl, rr) or not (rw[0] == rl[0] and rr[1] == rw[1]):
                            continue
                        if w.between(rl[1], rr[0], n["opcode"]) and w.enclosed(*rl) and w.enclosed(*rr):
                            fi.compound_casts.append((rw, [rl, " = " + conv + "(", rl, " " + n["opcode"][:-1] + " (",
                                                           rr, "))"], _conv(ty)))
                            done = True
                            break
                if not done:
                    fi.cast_other["compound"] = fi.cast_other.get("compound", 0) + 1
        elif k == "CallExpr" and inner:
            callee = _strip(inner[0])
            while callee.get("kind") == "ImplicitCastExpr" and callee.get("inner"):
                callee = _strip(callee["inner"][0])
            if callee.get("kind") == "DeclRefExpr":
                nm = (callee.get("referencedDecl") or {}).get("name")
                if nm in HELPER_KIND:
                    fi.explicit[HELPER_KIND[nm]] = fi.explicit.get(HELPER_KIND[nm], 0) + 1
                elif nm == names.FP2UNSIGNED_RETAIL:
                    fi.fp2u_explicit += 1
                elif nm:
                    fi.calls.append(nm)
        if k in ("BinaryOperator", "CompoundAssignOperator") and n.get("opcode") in ("<<", ">>", "<<=", ">>=") \
                and len(inner) == 2 and not _is_const(inner[1]):
            op = n["opcode"][:2]
            if k == "BinaryOperator":
                sty = ty
            else:
                c = n.get("computeLHSType") or {}
                sty = re.sub(r"\b(const|volatile)\b", "", c.get("desugaredQualType") or c.get("qualType") or "").strip()
            if sty in ("int", "unsigned int"):
                signed = sty == "int"
                helper = names.SHIFT[(op, signed)]
                L, R = inner
                r = w.binary(n, L, R, n["opcode"])
                if r is None or (k == "CompoundAssignOperator" and not _simple_lvalue(L)):
                    fi.shift_macro += 1
                else:
                    rw, rl, rr = r
                    call = [helper + "(", rl, ", ", rr, ")"]
                    if op == "<<" and signed:
                        call = ["((int)"] + call + [")"]
                    fi.shifts.append((rw, [rl, " = "] + call if k == "CompoundAssignOperator" else call))
        if k in ("BinaryOperator", "CompoundAssignOperator") and n.get("opcode") in ("/", "%", "/=", "%=") \
                and len(inner) == 2 and not _is_const(inner[1]):
            op = n["opcode"][:1]
            if k == "BinaryOperator":
                sty = ty
            else:
                c = n.get("computeLHSType") or {}
                sty = re.sub(r"\b(const|volatile)\b", "", c.get("desugaredQualType") or c.get("qualType") or "").strip()
            if sty in ("int", "unsigned int"):
                helper = names.DIVIDE[(op, sty == "int")]
                L, R = inner
                r = w.binary(n, L, R, n["opcode"])
                if r is None or (k == "CompoundAssignOperator" and not _simple_lvalue(L)):
                    fi.divide_macro += 1
                else:
                    rw, rl, rr = r
                    call = [helper + "(", rl, ", ", rr, ")"]
                    fi.divides.append((rw, [rl, " = "] + call if k == "CompoundAssignOperator" else call))
        if k == "BinaryOperator" and n.get("opcode") in ("<=", ">=") and len(inner) == 2 \
                and (_ty(inner[0]) in FLOATS or _ty(inner[1]) in FLOATS):
            fi.cmp2 += 1
        if k in ("ImplicitCastExpr", "CStyleCastExpr") and n.get("castKind") == "FloatingToIntegral" and inner:
            op = inner[0]
            if not _is_const(op):
                rng = w.operand(n, op)
                if rng is None:
                    fi.cast_macro += 1
                else:
                    fi.casts.append((ty, rng, False))
        nxt_neg = n if (k == "UnaryOperator" and n.get("opcode") == "-") else None
        for c in inner:
            visit(c, fi, nxt_neg if nxt_neg is not None else (neg_parent if k == "ParenExpr" else None))

    for d in tree.get("inner", []):
        if d.get("kind") != "FunctionDecl":
            continue
        body = [c for c in (d.get("inner") or []) if isinstance(c, dict) and c.get("kind") == "CompoundStmt"]
        if not body:
            continue
        loc = d.get("loc") or {}
        f = loc.get("_f") or (loc.get("expansionLoc") or {}).get("_f")
        _collect_locals(d)
        fi = FnInfo(d["name"], f == main)
        if fi.in_main:
            r = w.range(d, 1)
            fi.pos = r[0] if r else loc.get("offset")
        fns[d["name"]] = fi
        visit(body[0], fi, None)
    return fns


def _simple_lvalue(n: dict) -> bool:
    """An lvalue that can be written twice: no call, no ++/--, no assignment inside."""
    k = n.get("kind")
    if k in ("CallExpr", "CompoundAssignOperator", "StmtExpr"):
        return False
    if k == "UnaryOperator" and n.get("opcode") in ("++", "--"):
        return False
    if k == "BinaryOperator" and n.get("opcode") in ("=", ","):
        return False
    return all(_simple_lvalue(c) for c in (n.get("inner") or []) if isinstance(c, dict))


# ---------------------------------------------------------------------------------------- one file's analysis
def _totals(fns: Dict[str, FnInfo], root: str, seen=None) -> Tuple[Dict[str, int], int, int]:
    """Fused instructions the source predicts for `root` with its inlined helpers: by kind; fctiwz; fp2unsigned."""
    seen = seen or set()
    out: Dict[str, int] = {}
    fi = fns.get(root)
    if fi is None or root in seen:
        return out, 0, 0
    seen = seen | {root}
    for s in fi.sites:
        if s.decided:
            k = "f" + s.kind + ("s" if s.single else "")
            out[k] = out.get(k, 0) + 1
    for k, v in fi.explicit.items():
        out[k] = out.get(k, 0) + v
    nz = sum(1 for t, _, _ in fi.casts if _conv(t) == "fctiwz") + sum(1 for c in fi.compound_casts if c[2] == "fctiwz")
    nu = sum(1 for t, _, _ in fi.casts if _conv(t) == "fp2u") + fi.fp2u_explicit \
        + sum(1 for c in fi.compound_casts if c[2] == "fp2u")
    for c in fi.calls:
        if c in fns and c != root:
            o, z, u = _totals(fns, c, seen)
            for k, v in o.items():
                out[k] = out.get(k, 0) + v
            nz += z
            nu += u
    return out, nz, nu


def _cmp_total(fns: Dict[str, FnInfo], root: str, seen=frozenset()) -> int:
    """Float <= and >= compares of `root` with its inlined helpers."""
    fi = fns.get(root)
    if fi is None or root in seen:
        return 0
    return fi.cmp2 + sum(_cmp_total(fns, c, seen | {root}) for c in fi.calls if c in fns and c != root)


def _conv(target: str) -> str:
    t = target.replace("signed ", "").strip() if target.startswith("signed ") else target
    if target in ("unsigned int", "unsigned"):
        return "fp2u"
    if "long long" in target:
        return "ll"
    if target in ("_Bool",):
        return "bool"
    return "fctiwz"


def decide(fns: Dict[str, FnInfo], roots: List[str], asm: Dict[str, int]) -> Tuple[str, str]:
    """Settle which candidate sites are fused, against the assembly's counts for the unit's functions."""
    def predicted() -> Dict[str, int]:
        tot: Dict[str, int] = {}
        for r in roots:
            o, _, _ = _totals(fns, r)
            for k, v in o.items():
                tot[k] = tot.get(k, 0) + v
        return tot

    def same(p: Dict[str, int]) -> bool:
        return all(p.get(k, 0) == asm.get(k, 0) for k in FUSED)

    p = predicted()
    if same(p):
        return "counts agree", ""
    # products that occur more than once in their function are shared, not fused
    shared = [s for fi in fns.values() for s in fi.sites if s.decided and fi.products.get(s.pkey, 0) > 1
              and s.why != "compiler"]
    if shared:
        was = [(s, s.decided, s.why) for s in shared]
        for s in shared:
            s.decided, s.why = False, s.why or "shared product"
        p2 = predicted()
        if same(p2):
            return "counts agree (shared products not fused)", ""
        d1 = sum(abs(p.get(k, 0) - asm.get(k, 0)) for k in FUSED)
        d2 = sum(abs(p2.get(k, 0) - asm.get(k, 0)) for k in FUSED)
        if d2 >= d1:
            for s, dec, why in was:
                s.decided, s.why = dec, why
        else:
            p = p2
    detail = " ".join(f"{k}:{p.get(k, 0)}/{asm.get(k, 0)}" for k in FUSED if p.get(k, 0) != asm.get(k, 0))
    more = all(p.get(k, 0) <= asm.get(k, 0) for k in FUSED)
    return ("asm has more" if more else "counts differ"), detail


# ------------------------------------------------------------------------------ sites spelt in a macro's body
# A site whose operands are pasted tokens (`p##z * p##s + p##wz`) has no place in the file in clang's tree: its
# tokens are spelt in clang's scratch space. Such sites are found again in the #define's own text and matched
# to the tree by count and kind, use by use; only an exact match is marked (else the site stays unmarked and
# the gate says so).
_BOUND_BEFORE = {"=", "(", ",", ";", "{", "}", "return", "?", ":"}
_BOUND_AFTER = {";", ")", ",", "}", ":"}


def _chain_end(toks, i: int) -> int:
    """Index after the operand chain that starts at toks[i] (identifiers, numbers, ##, . and ->, and
    bracketed groups), or i when none starts there."""
    j, n = i, len(toks)
    want_atom = True
    while j < n:
        t = toks[j]
        if want_atom:
            if t.kind in ("id", "num"):
                j += 1
                want_atom = False
                continue
            if t.text == "(":
                k = _match(toks, j)
                if k is None:
                    break
                j = k + 1
                want_atom = False
                continue
            break
        if t.text in ("##", ".", "->"):
            j += 1
            want_atom = True
            continue
        if t.text in ("[", "("):
            k = _match(toks, j)
            if k is None:
                break
            j = k + 1
            continue
        break
    return j if not want_atom or j == i else i


def _match(toks, i: int) -> Optional[int]:
    close = {"(": ")", "[": "]"}[toks[i].text]
    depth = 0
    for k in range(i, len(toks)):
        if toks[k].text == toks[i].text:
            depth += 1
        elif toks[k].text == close:
            depth -= 1
            if depth == 0:
                return k
    return None


def _chains(toks) -> Dict[int, int]:
    """start index -> end index of every operand chain."""
    out = {}
    for i in range(len(toks)):
        e = _chain_end(toks, i)
        if e > i:
            out[i] = e
    return out


def define_sites(body: str, base: int) -> List[Tuple[str, bool, Tuple[int, int], list]]:
    """The candidate fused sites of a macro body: (kind, compound?, whole range, ranges of a, b, c) with
    offsets in the file (`base` = the body's offset). Only `x * y + z`, `z + x * y`, `x * y - z`, `z - x * y`
    and `l += x * y`, `l -= x * y` between expression boundaries, every operand a plain chain."""
    import clex
    toks = [t for t in clex.lex(body) if t.text != "\\"]
    ch = _chains(toks)
    n = len(toks)
    out = []

    def before_ok(i):
        return i == 0 or toks[i - 1].text in _BOUND_BEFORE

    def after_ok(j):
        return j >= n or toks[j].text in _BOUND_AFTER

    def rng(i, j):
        return (base + toks[i].start, base + toks[j - 1].end)

    for i in range(n):
        if i not in ch:
            continue
        x_end = ch[i]
        # x * y (+|-) z
        if x_end < n and toks[x_end].text == "*" and x_end + 1 in ch and before_ok(i):
            y_end = ch[x_end + 1]
            if y_end < n and toks[y_end].text in ("+", "-") and y_end + 1 in ch and after_ok(ch[y_end + 1]):
                z_end = ch[y_end + 1]
                out.append(("madd" if toks[y_end].text == "+" else "msub", False, rng(i, z_end),
                            [rng(i, x_end), rng(x_end + 1, y_end), rng(y_end + 1, z_end)]))
        # z (+|-) x * y, and l (+=|-=) x * y
        if x_end < n and toks[x_end].text in ("+", "-", "+=", "-=") and x_end + 1 in ch and before_ok(i):
            a0 = x_end + 1
            a_end = ch[a0]
            if a_end < n and toks[a_end].text == "*" and a_end + 1 in ch and after_ok(ch[a_end + 1]):
                b_end = ch[a_end + 1]
                op = toks[x_end].text
                compound = op.endswith("=")
                if compound and any(t.text == "(" for t in toks[i:x_end]):
                    continue                  # the left side is written twice: it must have no call
                out.append(("madd" if op[0] == "+" else "nmsub", compound, rng(i, b_end),
                            [rng(a0, a_end), rng(a_end + 1, b_end), rng(i, x_end)]))
    return out


def locate_macro_sites(fns: Dict[str, "FnInfo"], text: str) -> Tuple[int, int]:
    """Give unlocated sites their place in the #define they expand from. Returns (sites located, uses whose
    sites did not match the body)."""
    by_use: Dict[Tuple[int, int], List[Site]] = {}
    located: set = set()
    for fi in fns.values():
        if not fi.in_main:
            continue
        for s in fi.sites:
            if s.whole is None and s.use is not None:
                by_use.setdefault(s.use, []).append(s)
            elif s.whole is not None:
                located.add(s.whole)
    body_cache: Dict[str, Optional[list]] = {}
    found = bad = 0
    for use, sites in sorted(by_use.items()):
        m = re.match(r"[A-Za-z_]\w*", text[use[0]:])
        name = m.group() if m else ""
        if name not in body_cache:
            d = re.search(r"^[ \t]*#[ \t]*define[ \t]+" + re.escape(name) + r"\(([^)]*)\)", text, re.M) if name else None
            body_cache[name] = None
            if d:
                end = d.end()
                while True:
                    nl = text.find("\n", end)
                    if nl < 0 or text[nl - 1] != "\\":
                        break
                    end = nl + 1
                stop = len(text) if nl < 0 else nl
                body_cache[name] = [c for c in define_sites(text[d.end():stop], d.end()) if c[2] not in located]
        cands = body_cache[name]
        kinds = sorted((s.kind, s.compound) for s in sites)
        if not cands or sorted((c[0], c[1]) for c in cands) != kinds or len({s.single for s in sites}) != 1:
            bad += 1
            continue
        # one use: the tree's sites and the body's in the order they are written (the tree visits a
        # statement's sites in source order; the body is scanned in order)
        sites_sorted = sorted(sites, key=lambda s: (s.kind, s.compound))
        cands_sorted = sorted(cands, key=lambda c: (c[0], c[1]))
        for s, (kind, compound, whole, (ra, rb, rc)) in zip(sites_sorted, cands_sorted):
            helper = names.FMA[(s.single, kind)]
            s.whole = whole
            s.macro = False
            s.in_body = True
            s.parts = [rc, " = " + helper + "(", ra, ", ", rb, ", ", rc, ")"] if compound else \
                [helper + "(", ra, ", ", rb, ", ", rc, ")"]
            found += 1
    return found, bad


def function_decls(tree: dict, main: str) -> List[list]:
    """[name, type, "def"/"decl", where] for each function the file declares or defines at file scope (the
    unit's own lines, and the headers' as `h:<path>`). Read before analyse() gives locations their files."""
    _locate(tree, {"file": None})
    typedefs: Dict[str, str] = {}
    for d in tree.get("inner", []):
        if d.get("kind") == "TypedefDecl" and d.get("name"):
            t = d.get("type") or {}
            typedefs[d["name"]] = t.get("desugaredQualType") or t.get("qualType") or ""

    def spelt(name: str) -> str:
        t = typedefs[name]
        if "(" not in t:
            return t
        # a function pointer's typedef: spelt out too (a parameter `CvFsInterfaceFactory` is a function pointer, not
        # an integer), when it is one (`R (*)(..)`); any other typedef with parentheses stays its name
        return t if re.match(r"^[^()]*\(\*\)\(.*\)$", t) else name
    def plain(ty: str) -> str:
        # the parameters' typedefs spelt out (clang desugars only the outer type), so `f32` and `float` agree
        for _ in range(6):
            new = re.sub(r"(?<!struct )(?<!union )(?<!enum )\b[A-Za-z_]\w*\b", lambda m: spelt(m.group())
                         if m.group() in typedefs else m.group(), ty)
            if new == ty:
                break
            ty = new
        return ty
    out = []
    for d in tree.get("inner", []):
        if d.get("kind") != "FunctionDecl" or d.get("isImplicit"):
            continue
        loc = d.get("loc") or {}
        f = loc.get("_f") or (loc.get("expansionLoc") or {}).get("_f") or (loc.get("spellingLoc") or {}).get("_f")
        t = d.get("type") or {}
        ty = t.get("desugaredQualType") or t.get("qualType") or ""
        has_body = any(isinstance(c, dict) and c.get("kind") == "CompoundStmt" for c in d.get("inner") or [])
        where = "unit" if f == main else "h:" + str(f or "")
        # a static definition (fn_80022EA4's inlined copy of fn_80022E68) is the unit's own, not the function's
        kind = ("static-def" if d.get("storageClass") == "static" else "def") if has_body else "decl"
        out.append([d.get("name", ""), plain(ty), kind, where])
    return out


_NORET = re.compile(r"^(.*?):(\d+):(\d+): warning: non-void function (?:'\w+' should return a value|does not return "
                    r"a value(?: in all control paths)?) \[-Wreturn-(type|mismatch)\]")


def no_return_value(tree: dict, main: str, text: str, stderr: str) -> List[list]:
    """[function, how] for each of the unit's definitions that can return without a value (clang's -Wreturn-type:
    it falls off its end; -Wreturn-mismatch: a `return;`). Read after function_decls (locations have files)."""
    starts = [0]
    for ln in text.split("\n"):
        starts.append(starts[-1] + len(ln) + 1)
    w = Where(main, text, set())
    bodies = []
    for d in tree.get("inner", []):
        if d.get("kind") == "FunctionDecl" and any(isinstance(c, dict) and c.get("kind") == "CompoundStmt"
                                                   for c in d.get("inner") or []):
            r = w.range(d, 0)
            if r:
                bodies.append((r[0], r[1], d.get("name", "")))
    out = []
    for ln in stderr.splitlines():
        m = _NORET.match(ln)
        if not m or m.group(1) != main:
            continue
        line, col = int(m.group(2)), int(m.group(3))
        if line >= len(starts):
            continue
        at = starts[line - 1] + col - 1
        name = next((n for b, e, n in bodies if b <= at < e), None)
        if name:
            how = "falls off its end" if m.group(4) == "type" else "`return;`"
            if [name, how] not in out:
                out.append([name, how])
    return out


_UNINIT = re.compile(r"^(.*?):(\d+):(\d+): warning: (?:variable|field|reference) '([^']+)' (.*?) "
                     r"\[-W((?:sometimes-|conditional-)?uninitialized)\]")


def uninit_reads(tree: dict, main: str, text: str, stderr: str) -> List[list]:
    """[function, variable, line, kind] for each read of a local that clang says can come before the local is set
    (-Wuninitialized: always; -Wsometimes-uninitialized: on a path it names; -Wconditional-uninitialized: it cannot
    rule a path out). On the console such a read takes whatever the register or stack slot last held, which the
    decomp's C does not say; natively clang may fold it to any constant or read any leftover, per target. Line: of
    the unit as the decomp writes it (site rows applied). Read after function_decls (locations have files)."""
    starts = [0]
    for ln in text.split("\n"):
        starts.append(starts[-1] + len(ln) + 1)
    w = Where(main, text, set())
    bodies = []
    for d in tree.get("inner", []):
        if d.get("kind") == "FunctionDecl" and any(isinstance(c, dict) and c.get("kind") == "CompoundStmt"
                                                   for c in d.get("inner") or []):
            r = w.range(d, 0)
            if r:
                bodies.append((r[0], r[1], d.get("name", "")))
    out = []
    for ln in stderr.splitlines():
        m = _UNINIT.match(ln)
        if not m or m.group(1) != main:
            continue
        line, col = int(m.group(2)), int(m.group(3))
        if line >= len(starts):
            continue
        at = starts[line - 1] + col - 1
        name = next((n for b, e, n in bodies if b <= at < e), "")
        row = [name, m.group(4), line, m.group(6)]
        if row not in out:
            out.append(row)
    return out


def _cache_key(job: dict, tmp: str, extra: str) -> str:
    """The AST pass's result for one file depends on: the file's text, the headers and prelude it is parsed
    against (`extra`, hashed once), the clang and its flags, the job's own settings, the memory rule's globals and
    the code of this pass (astpass, memrule, names). The temporary folder's name is not part of it."""
    import hashlib
    h = hashlib.sha256()
    j = {k: v for k, v in job.items() if k not in ("cache",)}
    h.update(json.dumps(j, sort_keys=True, default=str).replace(tmp, "@T@").encode())
    with open(job["path"], "rb") as f:
        h.update(f.read())
    h.update(extra.encode())
    return h.hexdigest()


def _code_hash() -> str:
    import hashlib
    import pickle
    h = hashlib.sha256()
    here = Path(__file__).resolve().parent
    for m in ("astpass.py", "memrule.py", "names.py"):
        h.update((here / m).read_bytes())
    h.update(json.dumps(CLANG_FLAGS).encode())
    h.update(pickle.dumps(memrule.GLOBALS.__dict__))
    return h.hexdigest()


def _tree_hash(*dirs: Path) -> str:
    import hashlib
    h = hashlib.sha256()
    for d in dirs:
        for p in sorted(d.rglob("*")):
            if p.is_file():
                h.update(str(p.relative_to(d)).encode() + b"\0" + p.read_bytes() + b"\0")
    return h.hexdigest()


def run_file_cached(job: dict) -> dict:
    """run_file through the cache folder job["cache"] = (folder, key, tmp): a hit is the stored result with the
    temporary folder's name put back. The result says which ("_cache": "hit"/"miss")."""
    c = job.get("cache")
    if not c:
        return run_file(job)
    import pickle
    folder, key, tmp = c
    p = Path(folder) / key[:2] / (key + ".pickle")
    try:
        r = _swap(pickle.loads(p.read_bytes()), "@T@", tmp)
        r["_cache"] = "hit"
        return r
    except (OSError, ValueError, EOFError, pickle.UnpicklingError):
        pass
    r = run_file(job)
    if "error" not in r:
        p.parent.mkdir(parents=True, exist_ok=True)
        part = p.with_suffix(".%d.part" % os.getpid())
        part.write_bytes(pickle.dumps(_swap(r, tmp, "@T@")))
        os.replace(part, p)
    r["_cache"] = "miss"
    return r


def _swap(x, a: str, b: str):
    """x with every string's `a` replaced by `b` (the temporary folder's name in a cached result)."""
    if isinstance(x, str):
        return x.replace(a, b) if a in x else x
    if isinstance(x, dict):
        return {_swap(k, a, b): _swap(v, a, b) for k, v in x.items()}
    if isinstance(x, (list, tuple, set, frozenset)):
        return type(x)(_swap(v, a, b) for v in x)
    return x


def run_file(job: dict) -> dict:
    """Worker: parse one file with clang and return its edits and counts (plain data)."""
    cmd = [job["clang"]] + CLANG_FLAGS + ["-include", job["prelude"]] + sum((["-I", i] for i in job["includes"]), []) \
        + ["-x", "c", job["path"]]
    cp = subprocess.run(cmd, text=True, capture_output=True)
    try:
        tree = json.loads(cp.stdout)
    except ValueError:
        return {"rel": job["rel"], "error": (cp.stderr or "no tree")[-400:]}
    errors = [ln for ln in cp.stderr.splitlines() if " error: " in ln]
    with open(job["path"]) as f:
        text = f.read()
    funclike = set(job["funclike"]) | set(re.findall(r"^[ \t]*#[ \t]*define[ \t]+(\w+)\(", text, re.M))
    decls = function_decls(tree, job["path"])
    noret = no_return_value(tree, job["path"], text, cp.stderr)
    uninit = uninit_reads(tree, job["path"], text, cp.stderr)
    fns = analyse(tree, job["path"], text, funclike)
    in_body, body_bad = locate_macro_sites(fns, text)
    mp = memrule.MemPass(tree, job["path"], text, Where(job["path"], text, funclike),
                         memrule.GLOBALS.for_path(job.get("rel", "")))
    mp.addr32 = set(job.get("addr32") or [])
    mp.rel = job.get("rel", "")
    mp.str_range = job.get("str_range")
    mp.run()
    roots = [r for r in job["roots"] if r in fns] if job["roots"] else [n for n, f in fns.items() if f.in_main]
    # MWCC's fp_contract setting is taken where a function is emitted: a helper inlined into the unit's
    # function contracts as that function does, wherever the helper's own text stands
    off = job["off"]

    def is_off(name: str) -> bool:
        p = fns[name].pos
        return p is not None and any(a <= p < b for a, b in off)

    off_roots = [r for r in roots if is_off(r)]
    mixed = bool(off_roots) and len(off_roots) != len(roots)
    if off_roots:
        reach, todo = set(), list(off_roots)
        while todo:
            n = todo.pop()
            if n in reach or n not in fns:
                continue
            reach.add(n)
            todo.extend(fns[n].calls)
        for n in reach:
            if fns[n].in_main:
                for s in fns[n].sites:
                    s.decided, s.why = False, "contraction off"
    # sites the original compiler was seen not to fuse (verify_fma.py --repair), by the text of the site
    import hashlib
    occ: Dict[str, int] = {}
    over = set(tuple(x) for x in job.get("overrides") or [])
    overridden = 0
    for s in sorted((s for fi in fns.values() if fi.in_main for s in fi.sites if s.whole), key=lambda s: s.whole):
        h = hashlib.sha1(text[s.whole[0]:s.whole[1]].encode()).hexdigest()[:12]
        k = occ.get(h, 0)
        occ[h] = k + 1
        s.fn = f"{h}\t{k}"
        if (h, k) in over and s.decided:
            s.decided, s.why = False, "compiler"
            overridden += 1
    verdict, detail = ("", "")
    asm = job.get("asm")
    if asm is not None:
        verdict, detail = decide(fns, roots, asm)
    edits = []
    marked = left = macro = offn = 0
    fused_at: Dict[Tuple[int, int], Site] = {}
    plain_at = set()
    for fi in fns.values():
        if fi.in_main:
            plain_at.update((s.whole[0], s.whole[1]) for s in fi.sites if not s.decided and s.whole)
    # a macro use whose body sites were matched by kind: all fused or none, or none is marked
    uses: Dict[tuple, List[Site]] = {}
    for fi in fns.values():
        for s in fi.sites:
            if fi.in_main and s.in_body:
                uses.setdefault(s.use, []).append(s)
    for us in uses.values():
        if len({s.decided for s in us}) > 1:
            plain_at.update((s.whole[0], s.whole[1]) for s in us)
    for fi in fns.values():
        if not fi.in_main:
            continue
        for s in fi.sites:
            if not s.decided:
                if s.why == "contraction off":
                    offn += 1
                else:
                    left += 1
            elif s.macro:
                macro += 1
            else:
                fused_at.setdefault((s.whole[0], s.whole[1]), s)
    conflict = 0
    site_ids: List[list] = []
    for key, s in sorted(fused_at.items()):
        if key in plain_at:
            conflict += 1      # one text, fused in one use of its macro and not in another: left alone
            continue
        edits.append((key[0], key[1], s.parts, "fma", 1))
        site_ids.append([key[0], key[1], s.fn, text.count("\n", 0, key[0]) + 1,
                         " ".join(text[key[0]:key[1]].split())[:160]])
        marked += 1
    nz = nu = nother = cmacro = 0
    cast_at = set()
    for fi in fns.values():
        if not fi.in_main:
            continue
        cmacro += fi.cast_macro
        nother += sum(fi.cast_other.values())
        for rng, parts, kind in fi.compound_casts:
            if rng in cast_at:
                continue
            cast_at.add(rng)
            edits.append((rng[0], rng[1], parts, "fctiwz" if kind == "fctiwz" else "fp2unsigned", 2))
            if kind == "fctiwz":
                nz += 1
            else:
                nu += 1
        for target, rng, _ in fi.casts:
            c = _conv(target)
            if rng in cast_at:
                continue
            cast_at.add(rng)
            if c == "fctiwz":
                edits.append((rng[0], rng[1], [names.FCTIWZ + "(", rng, ")"], "fctiwz", 2))
                nz += 1
            elif c == "fp2u":
                edits.append((rng[0], rng[1], [names.FP2UNSIGNED + "(", rng, ")"], "fp2unsigned", 2))
                nu += 1
            else:
                nother += 1
    nshift = shift_macro = 0
    shift_at = set()
    for fi in fns.values():
        if not fi.in_main:
            continue
        shift_macro += fi.shift_macro
        for rng, parts in fi.shifts:
            if rng in shift_at:
                continue
            shift_at.add(rng)
            edits.append((rng[0], rng[1], parts, "shift", 2))
            nshift += 1
        for rng, parts in fi.divides:
            if rng in shift_at:
                continue
            shift_at.add(rng)
            edits.append((rng[0], rng[1], parts, "divide", 2))
    pred: Dict[str, int] = {}
    pz = pu = 0
    for r in roots:
        o, z, u = _totals(fns, r)
        pz += z
        pu += u
        for k, v in o.items():
            pred[k] = pred.get(k, 0) + v
    cmp2 = sum(_cmp_total(fns, r) for r in roots)
    if mixed:
        verdict += " (functions with contraction on and off share helpers)"
    plain = list(edits)
    edits = memrule.merge(mp, edits) + mp.edits
    mem = {"counts": mp.counts, "problems": mp.problems, "sites": mp.problem_sites, "globals": mp.globals,
           "calls": mp.calls, "protos": mp.protos, "tails": mp.tails, "unused": mp.unused_params,
           "forwards": mp.forwards, "bss": mp.bss_report(), "noret": noret, "uninit": uninit}
    return {"rel": job["rel"], "decls": decls, "edits": edits, "plain": plain, "mem": mem, "verdict": verdict, "detail": detail, "marked": marked, "left": left,
            "off": offn, "conflict": conflict, "sites": site_ids, "overridden": overridden,
            "macro": macro, "body": in_body, "pred": pred, "fctiwz": nz, "fp2u": nu, "cast_other": nother, "cast_macro": cmacro,
            "pred_fctiwz": pz, "pred_fp2u": pu, "errors": errors[:3], "roots": roots,
            "shift": nshift, "shift_macro": shift_macro, "cmp2": cmp2}


# -------------------------------------------------------------------------------------------------- the driver
class Runner:
    def __init__(self, clang: str, headers: Dict[str, str], units: Dict[str, "object"], graph, unit_fns, unit_off,
                 jobs: int = 16, overrides: Optional[Dict[str, list]] = None,
                 str_ranges: Optional[Dict[str, str]] = None, cache: Optional[str] = None,
                 others: Optional[Dict[str, dict]] = None):
        self.others = others or {}             # units carried over from the run before (generate --memo): rel -> summary
        self.cache = cache                     # folder of the AST pass's results by input (run_file_cached), or None
        self.overrides = overrides or {}
        self.str_ranges = str_ranges or {}     # unit -> where its string literals are in retail (mem-string)
        self.sites: Dict[str, list] = {}
        self.clang, self.headers, self.units, self.g = clang, headers, units, graph
        self.unit_fns, self.unit_off, self.jobs = unit_fns, unit_off, jobs

    def _with_cache(self, jobs: List[dict], tmp: str, extra: str) -> None:
        if self.cache:
            for j in jobs:
                j["cache"] = (self.cache, _cache_key(j, tmp, extra), tmp)

    def _say_cache(self, what: str, res: List[dict]) -> None:
        if self.cache:
            hits = sum(1 for r in res if r.pop("_cache", "") == "hit")
            print(f"astpass cache ({what}): {hits} hits, {len(res) - hits} misses ({self.cache})")
        else:
            for r in res:
                r.pop("_cache", None)

    def asm_shifts(self, fns: List[str]) -> int:
        return sum(1 for n in fns if n in self.g.fns for i in self.g.fns[n].ins
                   if i.mnem.rstrip(".") in ("slw", "srw", "sraw"))

    def asm_cror(self, fns: List[str]) -> int:
        """Float compares whose condition field is read through cror: a two-bit test (<= or >=, false on a NaN).
        A C <= or >= that MWCC compiled as one bit (`fcmpo; bgt skip`) is true on a NaN: such a unit has more
        C compares than these, and its sites must say ppc_ngt / ppc_nlt (site-overrides.tsv)."""
        n = 0
        for name in fns:
            f = self.g.fns.get(name)
            if f is None:
                continue
            ins = f.ins
            for k, i in enumerate(ins):
                if i.mnem not in ("fcmpo", "fcmpu"):
                    continue
                cr = i.ops.split(",")[0].strip()
                for j in ins[k + 1:k + 16]:
                    if j.mnem.startswith("cr") and re.search(r"\b" + cr[2:] + r"\b|\b(lt|gt|eq|un)\b", j.ops) \
                            and (cr == "cr0" or cr in j.ops or f"4*{cr}" in j.ops):
                        n += 1
                        break
                    if j.mnem.startswith("b") or j.mnem == "mfcr" or j.mnem in ("fcmpo", "fcmpu"):
                        break
        return n

    M25_SINGLE = {"fmuls": 2, "fmadds": 2, "fmsubs": 2, "fnmadds": 2, "fnmsubs": 2}     # operand index of frC
    M25_DOUBLE = {"fmul", "fadd", "fsub", "fdiv", "fmadd", "fmsub", "fnmadd", "fnmsub", "fres", "frsqrte", "fsel",
                  "lfd", "lfdx", "lfdu", "lfdux"}

    def asm_m25(self, fns: List[str]) -> int:
        """Single multiplies (fmuls, fmadds, ...) whose multiplier frC was last written by an instruction that leaves
        a double (fres, frsqrte, a double load or a double operation; traced back through fmr/fneg/fabs, on the
        fall-through path, up to a call). The chip rounds such a frC to 25 bits first: the site must be
        ppc_fmuls_d / ppc_fmadds_d / ppc_fmsubs_d, not a C float multiply."""
        n = 0
        for name in fns:
            f = self.g.fns.get(name)
            if f is None:
                continue
            ins = f.ins
            for k, i in enumerate(ins):
                m = i.mnem.rstrip(".")
                if m not in self.M25_SINGLE:
                    continue
                reg = [o.strip() for o in i.ops.split(",")][self.M25_SINGLE[m]]
                for p in reversed(ins[:k]):
                    pm = p.mnem.rstrip(".")
                    if pm == "bl":
                        break
                    ops = [o.strip() for o in p.ops.split(",")]
                    if not ops or ops[0] != reg or pm.startswith(("st", "psq_st", "fcmp")) or not pm.startswith(("f", "l", "ps")):
                        continue
                    if pm in ("fmr", "fneg", "fabs", "fnabs"):
                        reg = ops[1]
                        continue
                    n += pm in self.M25_DOUBLE
                    break
        return n

    def asm_counts(self, fns: List[str]) -> Tuple[Dict[str, int], int, int]:
        out: Dict[str, int] = {}
        fct = fp2u = 0
        for n in fns:
            f = self.g.fns.get(n)
            if f is None:
                continue
            for i in f.ins:
                m = i.mnem.rstrip(".")
                if m in FUSED:
                    out[m] = out.get(m, 0) + 1
                elif m in PS_FUSED:
                    out[PS_FUSED[m]] = out.get(PS_FUSED[m], 0) + 2
                elif m in ("fctiwz", "fctiw"):
                    fct += 1
                elif m == "bl" and i.ops.strip() == names.FP2UNSIGNED_RETAIL:
                    fp2u += 1
        return out, fct, fp2u

    def run(self) -> Tuple[Dict[str, str], List[List[object]], Dict[str, Dict[str, int]]]:
        """Returns the headers' final texts, the fma table's rows, and per-file counts of the new classes.
        The units' edits are added to their pending edit lists."""
        from clex import Edits
        counts: Dict[str, Dict[str, int]] = {}
        rows: List[List[object]] = []
        with tempfile.TemporaryDirectory(prefix="portable-ast-") as tmp:
            t = Path(tmp)
            (t / "prelude.h").write_text(PRELUDE)
            stub = t / "stub" / "ppc"
            stub.mkdir(parents=True)
            (stub / "ppc_ops.h").write_text(
                "float ppc_fmadds(float,float,float); float ppc_fmsubs(float,float,float);\n"
                "float ppc_fnmadds(float,float,float); float ppc_fnmsubs(float,float,float);\n"
                "double ppc_fmadd(double,double,double); double ppc_fmsub(double,double,double);\n"
                "double ppc_fnmadd(double,double,double); double ppc_fnmsub(double,double,double);\n"
                "int ppc_fctiw_floor(double); float ppc_psq_l(const float *); void ppc_psq_st(float *, float);\n"
                "unsigned int ppc_slw(unsigned int, unsigned int); unsigned int ppc_srw(unsigned int, unsigned int);\n"
                "int ppc_sraw(int, unsigned int);\n")
            (stub / "ppc_mtx.h").write_text("")
            inc = t / "include"
            for rel, text in self.headers.items():
                p = inc / rel
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_text(text)
            funclike = sorted({m for text in self.headers.values()
                               for m in re.findall(r"^[ \t]*#[ \t]*define[ \t]+(\w+)\(", text, re.M)})
            base = {"clang": self.clang, "prelude": str(t / "prelude.h"), "includes": [str(inc), str(t / "stub")],
                    "funclike": funclike}
            # 1. the headers, each as its own file: C that every includer inlines
            jobs = [dict(base, rel=rel, path=str(inc / rel), off=[], roots=[], asm=None) for rel in sorted(self.headers)
                    if not rel.startswith("portable/")]
            code = _code_hash() if self.cache else ""
            self._with_cache(jobs, tmp, code + _tree_hash(inc, t / "stub") + PRELUDE if self.cache else "")
            with multiprocessing.Pool(self.jobs) as pool:
                res = pool.map(run_file_cached, jobs, chunksize=4)
            self._say_cache("headers", res)
            final_headers = dict(self.headers)
            self.mem: Dict[str, dict] = {}
            self.header_edits: Dict[str, "Edits"] = {}
            for r in res:
                rel = r["rel"]
                if "error" in r:
                    self.mem["include/" + rel] = {"counts": {}, "problems": {"no tree": 1}, "sites": [], "globals": []}
                    continue
                self.mem["include/" + rel] = r["mem"]
                if not r["edits"]:
                    continue
                ed = Edits(self.headers[rel])
                for s, e, parts, cls, prio in r["edits"]:
                    ed.rearrange(s, e, [tuple(p) if isinstance(p, list) else p for p in parts], cls, prio)
                self.header_edits[rel] = ed
                # the units are parsed against the headers with the decomp's types: no memory edit there
                ed = Edits(self.headers[rel])
                for s, e, parts, cls, prio in r["plain"]:
                    ed.rearrange(s, e, [tuple(p) if isinstance(p, list) else p for p in parts], cls, prio)
                (inc / rel).write_text(ed.apply())
            # 2. the units, masked at the decomp's offsets
            src = t / "src"
            jobs = []
            for rel in sorted(self.units):
                p = src / rel
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_text(self.units[rel].edits.masked())
                fns = self.unit_fns.get(rel, [])
                asm, _, _ = self.asm_counts(fns)
                jobs.append(dict(base, rel=rel, path=str(p), off=self.unit_off.get(rel, []), roots=fns, asm=asm,
                                 overrides=self.overrides.get(rel, []), str_range=self.str_ranges.get(rel),
                                 addr32=[o for o, _ in getattr(self.units[rel], "addr32", [])]))
            self._with_cache(jobs, tmp, code + _tree_hash(inc, t / "stub") + PRELUDE if self.cache else "")
            with multiprocessing.Pool(self.jobs) as pool:
                res = pool.map(run_file_cached, jobs, chunksize=4)
            self._say_cache("units", res)
        inc_prefix = str(inc) + "/"
        self.decls: Dict[str, List[list]] = {}
        self.fma_plain: Dict[str, List[tuple]] = {}
        # every unit in name order: this run's results, and (an incremental run, generate --memo) the units carried
        # over from the run before, whose summary stands for their result (self.summary says what it holds)
        fresh = {r["rel"]: r for r in res}
        others = self.others
        self.summary: Dict[str, dict] = {}
        for rel in sorted(set(fresh) | set(others)):
            if rel not in fresh:
                o = others[rel]
                self.decls[rel] = o["decls"]
                rows.append(o["row"])
                if o["mem"] is not None:
                    self.mem["src/" + rel] = o["mem"]
                continue
            r = fresh[rel]
            # header declarations by their path under include/ (the temporary folder's name never shows)
            self.decls[rel] = [[n, ty, k, "unit" if w == "unit" else "h:" + w[2:].replace(inc_prefix, "", 1)]
                               for n, ty, k, w in r.get("decls") or []
                               if w == "unit" or w[2:].startswith(inc_prefix)]
            fns = self.unit_fns.get(rel, [])
            asm, fct, fp2u = self.asm_counts(fns)
            sm = self.summary[rel] = {
                "decls": self.decls[rel], "mem": None,
                "defdecls": [[n, ty] for n, ty, k, w in r.get("decls") or [] if k == "def" and w == "unit"],
                "statics": [n for n, ty, k, w in r.get("decls") or [] if k == "static-def"]}
            if "error" in r:
                rows.append([rel, " ".join(fns), "NO TREE: " + r["error"].replace("\n", " ")[:120]] + [""] * 19)
                sm["row"] = rows[-1]
                continue
            ed = self.units[rel].edits
            self.sites[rel] = r["sites"]
            self.mem["src/" + rel] = r["mem"]
            sm["mem"] = {k: v for k, v in r["mem"].items() if k not in ("calls", "protos")}
            sm["wnames"] = sorted({c[0] for c in r["mem"].get("calls") or []} | {q[0] for q in r["mem"].get("protos") or []})
            # the fused sites as the fused pass marked them, before the memory rule merged some into its stores
            # (verify_fma.py compiles the decomp's text with these sites only)
            self.fma_plain[rel] = [(s, e, [tuple(p) if isinstance(p, list) else p for p in parts], prio)
                                   for s, e, parts, cls, prio in r["plain"] if cls == "fma"]
            if r["overridden"]:
                r["verdict"] += f" ({r['overridden']} sites the compiler does not fuse)"
            for s, e, parts, cls, prio in r["edits"]:
                ed.rearrange(s, e, [tuple(p) if isinstance(p, list) else p for p in parts], cls, prio)
            ps = sum(v for k, v in r["pred"].items() if k.endswith("s"))
            pd = sum(v for k, v in r["pred"].items() if not k.endswith("s"))
            as_ = sum(v for k, v in asm.items() if k.endswith("s"))
            ad = sum(v for k, v in asm.items() if not k.endswith("s"))
            verdict = r["verdict"] + (" (clang errors)" if r["errors"] else "") \
                + (f" ({r['conflict']} macro sites fused in one use and not in another)" if r["conflict"] else "")
            rows.append([rel, " ".join(fns), verdict, r["marked"], r["left"], r["off"], r["macro"] + r["conflict"],
                         r["body"], f"{ps}/{pd}", f"{as_}/{ad}",
                         r["detail"], r["fctiwz"], fct, r["fp2u"], fp2u, r["cast_other"] + r["cast_macro"],
                         r["shift"], self.asm_shifts(fns), r["shift_macro"], r["cmp2"], self.asm_cror(fns),
                         self.asm_m25(fns)])
            sm["row"] = rows[-1]
        order = sorted(set(fresh) | set(others))

        def summ(rel):
            return self.summary[rel] if rel in self.summary else others[rel]
        # the signatures' widths (memrule.width_edits): the definition's prototype wins, every other declaration
        # and every call is converted; the definitions are the units' own
        ndef: Dict[str, int] = {}
        defs: Dict[str, str] = {}
        for rel in order:
            for n, ty in summ(rel)["defdecls"]:
                ndef[n] = ndef.get(n, 0) + 1
                defs[n] = ty
        defs = {n: t for n, t in defs.items() if ndef[n] == 1}
        tree_defined = set(defs)
        for n, t in names.HOST_LIBC_TYPES.items():
            defs.setdefault(n, t)

        # A unit carried over keeps its edits only if what the steps below read of the definitions where they reach
        # its sites is what they read the run before (its "reads", its "wdigest"); the others go through the passes
        # again (MemoMiss names them)
        stale = set()

        def read(rel, what):
            if rel in self.summary:
                self.summary[rel].setdefault("reads", []).append(what)
            else:
                k = len(self._reads.setdefault(rel, []))
                self._reads[rel].append(what)
                if k >= len(others[rel].get("reads", [])) or others[rel]["reads"][k] != what:
                    stale.add(rel)
        self._reads: Dict[str, list] = {}
        # class forward: `void f(void) { g(); }` passes its registers on to g (memrule.MemPass.forwarder): f takes
        # g's parameters, in the widths the registers have, and passes them
        self.forward: Dict[str, str] = {}
        # to a fixed point: a forward of a forward (fn_8004EF48 -> fn_8005BE48 -> fn_8005A614, the ADX error callback)
        # takes its callee's parameters only once that callee has taken its own
        grew = True
        while grew:
            grew = False
            for key, m in self.mem.items():
                if not key.startswith("src/"):
                    continue
                rel = key.split("/", 1)[1]
                for name, dp, cp, callee, protos in m.get("forwards") or []:
                    if name in self.forward:
                        continue
                    read(rel, ["forward", name, defs.get(callee, ""), defs.get(name)])
                    ps = _fn_params(defs.get(callee, ""))
                    if not ps or name not in defs or not re.search(r"\(void\)$", defs[name]):
                        continue
                    gen = [_register_type(t) for t in ps]
                    if None in gen:
                        continue
                    grew = True
                    if rel in self.units:
                        ed = self.units[rel].edits
                        ed.rearrange(dp[0], dp[1], ["(" + ", ".join("%s portable_f%d" % (t, i) for i, t in enumerate(gen))
                                                    + ")"], "forward", 5)
                        ed.rearrange(cp[0], cp[1], ["(" + ", ".join("portable_f%d" % i for i in range(len(gen))) + ")"],
                                     "forward", 5)
                        for pp in protos:
                            ed.rearrange(pp[0], pp[1], ["(" + ", ".join(gen) + ")"], "forward", 5)
                    defs[name] = defs[name][:-len("(void)")] + "(" + ", ".join(gen) + ")"
                    self.forward[name] = defs[name]
        # class voidret: a void definition whose last statement is a call returns that call's value where a caller
        # reads a result (memrule.MemPass.tail_call)
        reads = {c[0] for m in self.mem.values() for c in (m.get("calls") or []) if c[4] not in ("", "void")}
        self.voidret: Dict[str, str] = {}
        for key, m in self.mem.items():
            if not key.startswith("src/"):
                continue
            rel = key.split("/", 1)[1]
            for name, rr, at, rt, *callee in m.get("tails") or []:
                read(rel, ["voidret", name, defs.get(name), defs.get(callee[0]) if callee and callee[0] else None])
                # every such definition, read or not: a caller through a pointer (the 3D library's allocator hook,
                # fn_1_56664) reads the result as one that names the function does
                if name not in defs or not defs[name].startswith("void ("):
                    continue
                # a float result is the callee's own (fn_80088578 tail-calls __ieee754_log10, declared there `u32
                # (void)`, defined double: the definition's double, as memrule.width_edits gives that declaration)
                cty = defs.get(callee[0]) if callee and callee[0] else None
                csp = memrule.signatures_split(cty) if cty else None
                if csp and memrule.scalar(memrule.parse_type(csp[0])) in ("f", "d") \
                        and memrule.scalar(memrule.parse_type(rt)) != memrule.scalar(memrule.parse_type(csp[0])):
                    rt = csp[0]
                # a declarator type (a function pointer, `void (*)(u32)`; an array) cannot stand before the name as
                # clang prints it: written as __typeof__(TYPE) there (d81aab3f's fn_1_A8D84 tail-calls fn_8001A7D0,
                # which returns a VIRetraceCallback: `void (*)(u32) fn_1_A8D84(void)` did not compile). defs keeps
                # `TYPE (params)`, which signatures.split_params splits at the last parameter list as before
                decl = "(" in rt or "[" in rt
                if rel in self.units:
                    ed = self.units[rel].edits
                    ed.rearrange(rr[0], rr[1], ["__typeof__(" + rt + ") " if decl else rt + (" " if not rt.endswith("*") else "")],
                                 "voidret", 5)
                    ed.rearrange(at[0], at[1], ["return ", tuple(at)], "voidret", 9)
                defs[name] = rt + " " + defs[name][len("void "):]
                self.voidret[name] = rt
        for rel in others:
            if len(self._reads.get(rel, [])) != len(others[rel].get("reads", [])):
                stale.add(rel)
        self.width_count: Dict[str, int] = {}
        statics: Dict[str, set] = {}      # a unit's own static helpers: its calls of them keep the unit's type
        for rel in order:
            for n in summ(rel)["statics"]:
                statics.setdefault(rel, set()).add(n)
        # a unit's width edits read the definitions of the names it calls and declares (memrule.width_edits)
        import hashlib

        def wdigest(rel, wnames):
            own = statics.get("src/" + rel, set()) | statics.get(rel, set())
            return hashlib.sha256(json.dumps([[n, None if n in own else defs.get(n)] for n in wnames]).encode()).hexdigest()
        for rel in self.summary:
            if "wnames" in self.summary[rel]:
                self.summary[rel]["wdigest"] = wdigest(rel, self.summary[rel]["wnames"])
        for rel in others:
            if "wnames" in others[rel] and others[rel]["wdigest"] != wdigest(rel, others[rel]["wnames"]):
                stale.add(rel)
        if stale:
            raise MemoMiss(stale)
        # each file's width edits are a function of the definitions and the file's own calls and declarations: they
        # are worked out in forked workers (_w_width) and added here in the files' order
        _WIDTH.update(defs=defs, statics=statics, mem=self.mem)
        keys = [k for k in self.mem if k.startswith("include/") or k.split("/", 1)[1] in self.units]
        if self.jobs > 1:
            with multiprocessing.get_context("fork").Pool(self.jobs) as pool:
                widths = pool.map(_w_width, keys, chunksize=max(1, len(keys) // (self.jobs * 8)))
        else:
            widths = [_w_width(k) for k in keys]
        _WIDTH.clear()
        for key, (edits, cnt) in zip(keys, widths):
            rel = key.split("/", 1)[1]
            if key.startswith("include/"):
                ed = self.header_edits.get(rel)
                if ed is None:
                    ed = self.header_edits[rel] = Edits(self.headers[rel])
            else:
                ed = self.units[rel].edits
            for s, e, parts, cls, prio in edits:
                ed.rearrange(s, e, parts, cls, prio)
            for n, c in cnt.items():
                self.width_count[n] = self.width_count.get(n, 0) + c
        self.arity_rows = self.arity(keys, defs, statics, order, summ)
        self.calltype_rows, self.result_rows = self.calltypes(keys, {n: t for n, t in defs.items() if n in tree_defined},
                                                              statics, order, summ)
        for rel, ed in self.header_edits.items():
            final_headers[rel] = ed.apply()
            counts["include/" + rel] = dict(ed.counts)
        return final_headers, rows, counts


    def arity(self, keys, defs, statics, order, summ) -> List[list]:
        """Calls passing fewer arguments than the definition takes (arity.py): the missing ones retail passes,
        where its assembly says what they are; one row a caller and callee, for tables/arity.tsv."""
        import arity
        unused: Dict[str, List[int]] = {}
        for rel in order:
            m = summ(rel).get("mem") or {}
            for n, u in (m.get("unused") or {}).items():
                unused[n] = u
        rows: List[list] = []
        for key in keys:
            if key.startswith("include/"):
                continue
            rel = key.split("/", 1)[1]
            own = statics.get(key, set()) | statics.get(rel, set())
            groups: Dict[Tuple[str, str], list] = {}
            for c in self.mem[key].get("calls") or []:
                name, whole, args = c[0], c[1], c[2]
                ctx = c[8] if len(c) > 8 else None
                if name in own or name not in defs or ctx is None or ctx["caller"] in self.forward:
                    continue
                sp = signatures.split_params(defs[name])
                if sp is None or not sp[2] or any(t == "..." for t in sp[1]) or len(args) >= len(sp[1]):
                    continue
                groups.setdefault((ctx["caller"], name), []).append(c)
            for (caller, name), cs in sorted(groups.items()):
                ret0, dparams, _ = signatures.split_params(defs[name])
                cn = {len(c[2]) for c in cs}
                fn = self.g.owner(caller)
                if len(cn) != 1:
                    res, vals, why = "flag", [], "calls with different argument counts"
                else:
                    res, vals, why = arity.analyse(fn, name, len(cs), cn.pop(), dparams, set(unused.get(name, [])),
                                                   cs[0][8]["params"])
                if vals:
                    ed = self.units[rel].edits
                    for c in cs:
                        e = arity.call_edits(ed.src, name, tuple(c[1]), c[3], c[4], ret0, dparams, vals)
                        if e is None:
                            res, why = "flag", "the call's text or types are not ones the cast can spell: " + why
                            break
                    else:
                        for c in cs:
                            for s_, e_, parts, cls, prio in arity.call_edits(ed.src, name, tuple(c[1]), c[3],
                                                                              c[4], ret0, dparams, vals):
                                ed.rearrange(s_, e_, parts, cls, prio)
                rows.append([name, caller, rel, len(dparams), len(cs[0][2]), len(cs), res, ", ".join(vals), why])
                if rel in self.summary:
                    self.summary[rel].setdefault("arity", []).append(rows[-1])
        # a unit carried over (generate --memo) keeps its rows from the run that made it
        for rel in order:
            if rel not in self.summary:
                rows += (summ(rel).get("arity") or [])
        return sorted(rows, key=lambda r: (r[2], r[1], r[0]))


    def calltypes(self, keys, defs, statics, order, summ) -> Tuple[List[list], List[list]]:
        """Calls whose float or result types disagree with the definition (calltypes.py): the cast where the rule
        spells it, one row a call for tables/calltypes.tsv; and the reads of results the callee never sets, one row
        a caller and callee for tables/results.tsv."""
        import calltypes
        rows: List[list] = []
        known_res = set()
        kp = Path(__file__).resolve().parent / "calls-known.tsv"
        for ln in kp.read_text().splitlines()[1:]:
            f = ln.split("\t")
            if len(f) >= 3 and f[0] == "result":
                known_res.add((f[1], f[2]))
        for key in keys:
            if key.startswith("include/"):
                continue
            rel = key.split("/", 1)[1]
            own = statics.get(key, set()) | statics.get(rel, set())
            uses = []
            for c in self.mem[key].get("calls") or []:
                name = c[0]
                ctx = c[8] if len(c) > 8 else None
                info = c[9] if len(c) > 9 else None
                if name in own or name not in defs or ctx is None or ctx["caller"] in self.forward:
                    continue
                if info and info["use"] != "unused" and signatures.cls(c[4]) != "V":
                    uses.append([name, ctx["caller"], rel, info["use"]])
                r = calltypes.analyse(c, defs[name])
                if r is None:
                    continue
                sp = signatures.split_params(defs[name])
                verdict = r["verdict"]
                if verdict == "missing" and "..." not in sp[1] and len(c[2]) < len(sp[1]):
                    verdict = "arity"       # fewer arguments than the definition: arity.py's call (tables/arity.tsv)
                if verdict == "cast":
                    ed = self.units[rel].edits
                    e = calltypes.call_edits(ed.src, name, tuple(c[1]), r["cast"],
                                             implicit=((info or {}).get("decl") or {}).get("where") == "implicit")
                    if e is None:
                        verdict, r["why"] = "flag", "the call's text is not `name(...)`, which the cast needs"
                    else:
                        for s_, e_, parts, cls, prio in e:
                            ed.rearrange(s_, e_, parts, cls, prio)
                rows.append([name, ctx["caller"], rel, " ".join(r["kinds"]), verdict, r["cast"] or "", r["why"]])
                self.summary.get(rel, {}).setdefault("calltypes", []).append(rows[-1])
            if rel in self.summary:
                self.summary[rel]["uses"] = uses
        uses_all: List[list] = []
        noret: Dict[str, str] = {}
        for rel in order:
            sm = summ(rel)
            if rel not in self.summary:
                rows += (sm.get("calltypes") or [])
            uses_all += sm.get("uses") or []
            for n, how in (sm.get("mem") or {}).get("noret") or []:
                noret[n] = how
        res = calltypes.results(uses_all, defs, noret, known_res)
        return sorted(rows, key=lambda r: (r[2], r[1], r[0])), res


_WIDTH: Dict[str, object] = {}


class MemoMiss(Exception):
    """An incremental run (generate --memo) cannot carry these units over (the definitions they read changed): the
    run starts again with them through the passes."""

    def __init__(self, stale):
        super().__init__(f"{len(stale)} units read definitions that changed")
        self.stale = set(stale)


def _w_width(key: str):
    """memrule.width_edits for one file of Runner.run (the state in _WIDTH, inherited by the forked worker)."""
    rel = key.split("/", 1)[1]
    statics, defs, m = _WIDTH["statics"], _WIDTH["defs"], _WIDTH["mem"][key]
    own = statics.get(key, set()) | statics.get(rel, set())
    return memrule.width_edits({n: t for n, t in defs.items() if n not in own} if own else defs,
                               m.get("calls") or [], m.get("protos") or [])


def mark_source(clang: str, src: str, off: Optional[List[Tuple[int, int]]] = None, memory: bool = False,
                defs: Optional[Dict[str, str]] = None) -> str:
    """The type passes over one self-contained piece of C (no decomp needed): for tests and for trying a rule.
    With memory, the memory rule's edits too (memrule.py), merged with the others as in a unit. `defs`: the
    definitions' types of functions defined elsewhere (name -> clang's type), for the signature pass's calls."""
    from clex import Edits
    with tempfile.TemporaryDirectory(prefix="portable-mark-") as tmp:
        t = Path(tmp)
        (t / "prelude.h").write_text(PRELUDE)
        (t / "u.c").write_text(src)
        r = run_file({"clang": clang, "prelude": str(t / "prelude.h"), "includes": [], "funclike": [], "rel": "u.c",
                      "path": str(t / "u.c"), "off": off or [], "roots": [], "asm": None})
    if "error" in r:
        raise RuntimeError(r["error"])
    ed = Edits(src)
    # with memory, the signature pass too, as for a unit whose callees are defined elsewhere (no definitions)
    mem = r.get("mem") or {}
    width = memrule.width_edits(defs or {}, mem.get("calls") or [] if defs else [], mem.get("protos") or [])[0] \
        if memory else []
    for s, e, parts, cls, prio in (r["edits"] if memory else r["plain"]) + list(width):
        ed.rearrange(s, e, [tuple(p) if isinstance(p, list) else p for p in parts], cls, prio)
    return ed.apply()
