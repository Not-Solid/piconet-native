#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Gate 2: what changed between the decomp's units and the generated tree, line by line, by class.

    diffcheck.py --decomp DIR TREE

This does not ask the generator what it did. It diffs each generated file against the decomp's text and
classifies every changed line by rules of its own; a line no rule explains is `UNEXPLAINED` and fails the
check. For a rewritten line the rule is strict: take away the helper names the pass may add and the
operators and brackets it may move, and the remaining words and numbers must be the same, in the same
number, on both sides. So an edit that dropped or invented an operand cannot pass as "mechanical".
Writes TREE/tables/diff.tsv (file, class, lines) and prints the class table.
"""
from __future__ import annotations

import argparse
import difflib
import json
import re
import sys
from collections import Counter
from pathlib import Path
from typing import Dict, List, Optional, Tuple

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import decomp as decomp_mod   # noqa: E402
import macros                 # noqa: E402
import names                  # noqa: E402
import simset                 # noqa: E402
import sites                  # noqa: E402
import units as units_mod     # noqa: E402

WORD = re.compile(r"[A-Za-z_]\w*|\d[\w.]*")
HELPERS = set(names.FMA.values()) | set(names.SHIFT.values()) | set(names.DIVIDE.values()) | {names.FCTIWZ, names.FP2UNSIGNED, "PORTABLE_ADDR32"}
RENAMES = dict(names.INTRINSICS)
PRAGMA = re.compile(r"^\s*#\s*pragma\b")
POOL_MARK = re.compile(r"\.fzgxpool|\bfzgx_pool_\w+")
INCLUDES = set(names.PPC_INCLUDES + [names.PORTABLE_INCLUDE])
# the memory rule's spellings (stage 2's sim_mem.h, names.PORTABLE_H): taken away before the words are compared
MEM_HELPERS = {"sim_ld8", "sim_ld16", "sim_ld32", "sim_ld64", "sim_ldf", "sim_ldd", "sim_st8", "sim_st16", "sim_st32",
               "sim_st64", "sim_stf", "sim_std", "SIM_LDP", "SIM_STP", "SIM_FN", "SIM_FA", "SIM_P", "SIM_A", "SIM_G",
               "SIM_REL", "SIM_RELM", "SIM_AT", "SIM_PA", "SIM_NZ", "SIM_NZW", "SIM_LDPA", "sim_ptr32", "sim_bf_get32", "sim_bf_gets32", "sim_bf_set32", "portable_bf_get8",
               "portable_bf_gets8", "portable_bf_get16", "portable_bf_gets16", "portable_bf_set8", "portable_bf_set16",
               "__auto_type", "__typeof__", "SIM_HOST_OBJ"}
MEM_HELPERS |= {"v" + h for h in MEM_HELPERS if h.startswith("sim_ld") or h.startswith("sim_st")}  # volatile ones
MEM_EXTRA = {"memcpy", "memset", "__builtin_memset", "sizeof", "0", "1"}   # an aggregate's copy or clearing, ++ and --
MEM_MARK = re.compile(r"\b(?:_bf_\w+|v?sim_(?:ld|st|bf_|ptr32)\w*|SIM_(?:LDP|STP|FN|FA|P|A|AT|PA|STR_AT)\b|portable_bf_\w+|memcpy|memset)")
MEM_TEMP = re.compile(r"_s[ao]\d+$")
# the type names of the tree (typedefs, tags) and C's: a cast or a declarator's type the rule adds or replaces
TYPES = {"void", "char", "short", "int", "long", "float", "double", "signed", "unsigned", "const", "volatile",
         "struct", "union", "enum", "register", "uint8_t", "uint16_t", "uint32_t", "uint64_t", "int8_t", "int16_t",
         "int32_t", "int64_t", "uintptr_t", "intptr_t", "size_t"}


def collect_types(texts) -> None:
    for t in texts:
        TYPES.update(re.findall(r"\b(?:struct|union|enum)\s+(\w+)", t))
        for m in re.finditer(r"\btypedef\b([^;{}]*(?:\{(?:[^{}]|\{(?:[^{}]|\{[^{}]*\})*\})*\})?[^;{}]*);", t):
            body = m.group(1)
            fp = re.search(r"\(\s*\*\s*(\w+)\s*\)", body)
            ids = re.findall(r"[A-Za-z_]\w*", re.sub(r"\{.*\}", " ", body, flags=re.S))
            if fp:
                TYPES.add(fp.group(1))
            elif ids:
                TYPES.add(ids[-1])


def signature(old: str, new: str) -> bool:
    """A declaration whose pointer/integer widths follow the function's definition (class mem-signature): the
    same words but types (`void *` for `u32`, `uint32_t` for a pointer)."""
    if not re.search(r"\buint32_t\b|\bvoid\s*\*", new) or "(" not in new or not new.rstrip().endswith((";", "{")):
        return False
    strip = lambda t: Counter(w for w in words(t, set()) if w not in TYPES)
    return strip(old) == strip(new)


def mem_class(old: str, new: str, mtx: set) -> Optional[str]:
    """A line the memory rule rewrote: every word of the decomp's line is still there (a type word may go: a
    pointer member's type becomes sim_ptr32, a cast becomes SIM_A); the words added are the rule's helpers, type
    words, its temporaries (_saN, _soN), `1` of a ++ or --, and words the line already had (a compound assignment's
    place read and written)."""
    # a function pointer member (`R (*f)(T a, ...)`) is a 4-byte code address: `sim_ptr32 f;`
    fp = re.match(r"^\s*sim_ptr32\s+(\w+)\s*;", new)
    if fp and re.search(r"\(\s*\*\s*%s\s*\)\s*[(\[]" % fp.group(1), old):
        return "mem-decl"
    if "sim_ptr32" in new:
        # `R (*f)(...)` / `T (*f)[n]` members written inline (`struct { f32 (*value)[4]; } m;`)
        o2 = re.sub(r"[\w\s\*]*?\(\s*\*\s*(\w+)\s*\)\s*(?:\([^()]*(?:\([^()]*\))*[^()]*\)|(?:\[[^\]]*\])+)",
                    lambda m: " sim_ptr32 " + m.group(1), old)
        if o2 != old and re.sub(r"\s+", "", o2) == re.sub(r"\s+", "", new):
            return "mem-decl"
    ov = re.match(r"^\s*#\s*define\s+(\w+)\s+(\(\*\(.*\*\)&)\1\)\s*$", old)
    if ov and re.match(r"^\s*#\s*define\s+%s\s+%sSIM_(?:REL|G)\(.*\)\)\s*$" % (ov.group(1), re.escape(ov.group(2))), new):
        return "mem-global"        # the decomp's own view of a global, over its place
    intcast = r"\(\s*(?:u32|s32|unsigned int|unsigned|int|uint32_t)\s*\)"
    callcast = re.search(intcast, old) and len(re.findall(intcast, new)) < len(re.findall(intcast, old))
    # `__typeof__(global)`: the global is a place now, the declaration keeps the decomp's type
    typeof = "__typeof__" in old and "__typeof__" not in new
    if typeof:
        old = re.sub(r"__typeof__\s*\(\s*\w+\s*\)", " ", old)
    if not MEM_MARK.search(new) and not (re.search(r"\bregister\b", old) and not re.search(r"\bregister\b", new)) \
            and not signature(old, new) and not typeof and not callcast:
        return None
    wo = Counter()
    for w, c in words(old, set()).items():
        w = RENAMES.get(w, names.MTX_PREFIX + _stage1(mtx, w) if w in mtx else w)
        if w not in HELPERS:
            wo[w] += c
    # a parameter whose address is taken is stored into its own place on entry: `{ sim_std(&(x), x); `
    # a string literal's retail copy (mem-string): `SIM_STR_AT(((const uint32_t[]){ranges, 0}), "..")` is the literal
    strings = "SIM_STR_AT(((const uint32_t[]){" in new
    new = re.sub(r"\bSIM_STR_AT\(\(\(const uint32_t\[\]\)\{[^{}]*\}\), ", "(", new)
    params = re.findall(r"\bsim_st\w+\(&\((\w+)\), \1\);", new)
    new = re.sub(r"\bsim_st\w+\(&\((\w+)\), \1\);", " ", new)
    # a type the rule spells (`__typeof__(f32[4])`): its words and numbers are the type's
    tnums = Counter(w for m in re.finditer(r"__typeof__\(([^()]*(?:\([^()]*\))*[^()]*)\)", new)
                    for w in WORD.findall(m.group(1)) if w[0].isdigit())
    new = re.sub(r"__typeof__\(([^()]*(?:\([^()]*\))*[^()]*)\)",
                 lambda m: "__typeof__(" + " ".join(w for w in WORD.findall(m.group(1))
                                                  if w in TYPES or w[0].isdigit()) + ")", new)
    # an initialiser list written as stores (`T a[2]; __builtin_memset(&(a), 0, sizeof(a)); sim_st32(&(a[0]), 4); ..`):
    # each element's index or member is the list's position
    init = "__builtin_memset(&(" in new
    if init:
        cut = new.index("; __builtin_memset(&(")
        head, rest = new[:cut], new[cut + 1:]
        new = head + ";" + re.sub(r"\[\d+\]|\.\s*[A-Za-z_]\w*", "", rest)
    wn = words(new, MEM_HELPERS | HELPERS)
    bitfield = bool(re.search(r"\b(?:portable|sim)_bf_\w+|\b_bf_\w+", new))
    bf_decl = bitfield and bool(re.search(r"\b\w+\s*:\s*\d+\s*[;,]", old))
    missing = +(wo - wn)
    extra = +(wn - wo)
    for w in list(missing):
        if w in TYPES:
            del missing[w]
    for w in list(extra):
        if w in TYPES or MEM_TEMP.match(w) or w in MEM_EXTRA or extra[w] <= wo[w] + tnums.get(w, 0):
            del extra[w]
    if init:
        m = re.findall(r"\b(\w+)\s*(?:\[[^\]]*\]\s*)*;", head + ";")
        if m:
            extra.pop(m[-1], None)             # the local, once per element stored
    if bitfield:
        # a bitfield's place is its storage unit (_bf_<first field>_<n>) and its bits (msb, width)
        missing = Counter({w: c for w, c in missing.items() if not re.match(r"[A-Za-z_]", w) and not bf_decl})
        extra = Counter({w: c for w, c in extra.items() if not (w.isdigit() or w.startswith("_bf_"))})
    if missing or extra:
        return None
    if params and not MEM_MARK.search(new):
        return "mem-param"
    if typeof and not MEM_MARK.search(new):
        return "mem-decl"
    if callcast and not MEM_MARK.search(new):
        return "mem-call"
    if not MEM_MARK.search(new) and signature(old, new):
        return "mem-signature"
    if init:
        return "mem-init"
    if strings and not re.search(r"\bsim_(?:ld|st)|\bSIM_(?:LDP|STP|FN|FA|P|A)\b", new):
        return "mem-string"
    for kind, pat in (("bitfield", r"\b(?:portable|sim)_bf_|\b_bf_"), ("rmw", r"\b_sa\d+\b"),
                      ("store", r"\bsim_st|\bSIM_STP\b"), ("load", r"\bsim_ld|\bSIM_LDP\b"),
                      ("fn", r"\bSIM_F[NA]\b"), ("cast", r"\bSIM_[PA]\b"), ("decl", r"\bsim_ptr32\b"),
                      ("copy", r"\bmem(?:cpy|set)\b")):
        if re.search(pat, new):
            return "mem-" + kind
    return "mem-register"


def words(line: str, drop: set) -> Counter:
    line = re.sub(r"/\*.*?\*/|//.*$", "", line)
    return Counter(w for w in WORD.findall(line) if w not in drop)


def _stage1(mtx: set, w: str) -> str:
    return mtx.stage1(w) if hasattr(mtx, "stage1") else w


def normal(line: str, mtx: set) -> str:
    """The decomp's line after the renames a pass may make, without blanks."""
    line = re.sub(r"__declspec\s*\([^()]*(?:\([^()]*\))?[^()]*\)\s*", "", line)
    line = re.sub(r"\blong\s+double\b", "double", line)
    line = re.sub(r"\blong\s+int\b|\bint\s+long\b", "int", line)
    line = re.sub(r"\blong\b(?!\s+long)(?<!long long)", "int", line)

    def ren(m):
        w = m.group()
        if w in RENAMES:
            return RENAMES[w]
        if w in mtx:
            return names.MTX_PREFIX + _stage1(mtx, w)
        return w
    line = WORD.sub(ren, line)
    return re.sub(r"\s+", "", line)


def mtx_cut(o: str) -> str:
    """A normalised line with each matrix call's arguments past the entry's parameters dropped."""
    import textpass
    out, i = "", 0
    for m in re.finditer(re.escape(names.MTX_PREFIX) + r"(\w+)\(", o):
        k = textpass.MTX_ARITY.get(m.group(1))
        if k is None or m.start() < i:
            continue
        depth, j, commas = 0, m.end() - 1, []
        while j < len(o):
            if o[j] in "([{":
                depth += 1
            elif o[j] in ")]}":
                depth -= 1
                if depth == 0:
                    break
            elif o[j] == "," and depth == 1:
                commas.append(j)
            j += 1
        if k and len(commas) >= k and j < len(o):
            out += o[i:commas[k - 1]]
            i = j
    return out + o[i:]


RECORD_COPY = re.compile(r"\(\{ __auto_type portable_v_ = \((.*?)\); __typeof__\(portable_v_\) \*portable_c_ = "
                         r"__builtin_alloca\(sizeof portable_v_\); \*portable_c_ = portable_v_; \(void \*\)portable_c_; \}\)")
VOID_DEF = re.compile(r"^(\s*(?:static\s+|inline\s+)*)void(\s+\**\s*\w+\s*\()")


def classify_pair(old: str, new: str, mtx: set, _outer: bool = True) -> Optional[str]:
    """Class of a rewritten line, or None."""
    if _outer:
        # the memory rule's own spellings around another class's line: a struct passed as the address of a copy
        # (mem-signature), a global whose macro is sim_g_<name> beside a member of that name (mem-global), a void
        # definition that returns what its last call leaves in r3 (voidret)
        un = RECORD_COPY.sub(lambda m: m.group(1), new)
        un = re.sub(r"\bsim_g_(\w+)", r"\1", un)
        so = re.sub(r"\bsizeof\s*\((?:[^()]|\([^()]*\))*\)", "sizeof()", old)
        if so != old and "sizeof(" in new:     # mem-sizeof: the operand's type for the operand
            sn = re.sub(r"\bsizeof\s*\((?:[^()]|\([^()]*\))*\)", "sizeof()", un)
            c = classify_pair(so, sn, mtx, False)
            if c:
                return c if so != sn else "mem-sizeof"
        if un != new:
            c = classify_pair(old, un, mtx, False)
            if c:
                return c if old != un else ("mem-signature" if "portable_v_" in new else "mem-global")
        # forward: a `void f(void) { g(); }` takes g's parameters in register widths and passes them
        RT = r"(?:void \*|unsigned int|float|double|unsigned long long)"
        fw = re.sub(r"\(%s portable_f0(?:, %s portable_f\d+)*\)" % (RT, RT), "(void)", new)
        fw = re.sub(r"\(portable_f0(?:, portable_f\d+)*\)", "()", fw)
        if fw == new and re.search(r"\b\w+\s*\(void\)\s*;", old):
            fw = re.sub(r"\(%s(?:, %s)*\)\s*;" % (RT, RT), "(void);", new)
        if fw != new:
            if fw == old or classify_pair(old, fw, mtx, True):
                return "forward"
        m = VOID_DEF.match(old)
        if m:
            n2 = re.sub(r"^(\s*(?:static\s+|inline\s+)*)[\w\s\*]+?(\s+\**\s*\w+\s*\()",
                        lambda k: k.group(1) + "void" + k.group(2), new, count=1)
            if n2 != new and (n2 == old or classify_pair(old, n2, mtx, False)):
                return "voidret"
        r = re.match(r"^(\s*)return\s+(.*)$", new)
        if r and not re.match(r"^\s*return\b", old):
            n2 = r.group(1) + r.group(2)
            w = re.match(r"^(\s*)SIM_A\((.*)\);\s*$", n2)     # a pointer result as the integer return type
            if w:
                n2 = w.group(1) + w.group(2) + ";"
            if n2 == old or classify_pair(old, n2, mtx, False):
                return "voidret"
    nocomment = lambda t: re.sub(r"/\*.*?\*/|//.*$", "", t)
    o, n = normal(nocomment(old), mtx), re.sub(r"\s+", "", nocomment(new))
    # several declarations on one line, the matrix library's prototypes among them, dropped
    stmts = [x for x in nocomment(old).split(";") if x.strip()]
    if len(stmts) > 1:
        kept = [x for x in stmts if not (re.match(r"^\s*(?:extern\s+)?[\w\s\*]+\b(\w+)\s*\([^{}]*\)\s*$", x)
                                         and re.match(r"^\s*(?:extern\s+)?[\w\s\*]+\b(\w+)\s*\(", x).group(1) in mtx)]
        if len(kept) < len(stmts) and normal(";".join(kept) + ";", mtx) == n:
            return "mtx"
    # a call through a matrix entry with more arguments than the entry reads (text pass mtx-arity)
    if names.MTX_PREFIX in n and o != n and mtx_cut(o) == n:
        return "mtx-arity"
    # a continuation line of an expression a helper call was wrapped around: only brackets differ
    if o != n and re.sub(r"[()]", "", o) == re.sub(r"[()]", "", n):
        return "bracket (helper call spanning lines)"
    if o == n:
        if "__declspec" in old:
            return "declspec"
        if any(w in old for w in RENAMES) and any(v in new for v in RENAMES.values()):
            return "intrinsic" if not any(names.MTX_PREFIX in new for _ in [0]) else "mtx"
        if names.MTX_PREFIX in new:
            return "mtx"
        if re.search(r"\blong\b", old):
            return "long"
        return "blank"
    # absolute address dropped: `extern T x : ADDR;`
    if re.sub(r":[^;]*;", ";", o) == n and re.search(r":\s*\w+\s*;", old):
        return "absolute"
    # helper calls added: the operands must be the same words
    added = [h for h in HELPERS if h in new]
    if added:
        wo = words(old, set())
        ren = Counter()
        for w, c in wo.items():
            ren[RENAMES.get(w, names.MTX_PREFIX + w if w in mtx else w)] += c
        wn = words(new, HELPERS)
        # a compound assignment written out repeats its left side: `x += a*b` -> `x = f(a, b, x)`
        extra = wn - ren
        missing = ren - wn
        # an (u32) cast the address macro replaced
        for cast in ("u32", "s32", "int", "unsigned"):
            if "PORTABLE_ADDR32" in new and missing.get(cast):
                missing[cast] = 0
        missing = +missing
        # a signed left shift keeps its type: `((int)ppc_slw(x, n))`
        extra["int"] = max(0, extra.get("int", 0) - new.count("(int)" + names.SHIFT[("<<", True)]))
        extra = +extra
        if not missing and all(extra[w] <= ren[w] for w in extra):
            if "PORTABLE_ADDR32" in new:
                return "addr32"
            if any(h in new for h in names.FMA.values()):
                return "fma"
            if any(h + "(" in new for h in names.SHIFT.values()):
                return "shift"
            if any(h + "(" in new for h in names.DIVIDE.values()):
                return "divide"
            return "fctiwz"
    # a global with its own struct definition: the struct stays as a typedef named for it (sim_t_<name>)
    if re.sub(r"^\s*(?:static|extern)\s+", "", old).strip() == re.sub(r"^\s*typedef\s+", "", new).strip() and \
            new.strip().startswith("typedef ") and not old.strip().startswith("typedef "):
        return "mem-global"
    mc = mem_class(old, new, mtx)
    if mc:
        return mc
    # an old-style definition with its parameter list in the prototype style (compat knr): the same words,
    # the names list `f(a, b)` and its declarations `T a; T b;` become `f(T a, T b)`
    knr = re.match(r"^\s*([^;]*\()\s*(\w+(?:\s*,\s*\w+)*)\s*\)\s*((?:[^;{}()=]+;\s*)+)$", old)
    if knr and re.match(r"^\s*" + re.escape(knr.group(1).strip()), new) and new.rstrip().endswith(")"):
        decls = [d.strip() for d in knr.group(3).split(";") if d.strip()]
        names_ = [x.strip() for x in knr.group(2).split(",")]
        if [WORD.findall(d)[-1] for d in decls] == names_ or sorted(WORD.findall(d)[-1] for d in decls) == sorted(names_):
            if words(new, set()) == words(knr.group(1) + " ".join(decls), set()):
                return "knr"
    # a prototype that says `static` as its definition does (compat static-redecl)
    if re.sub(r"^\s*static\s+", "", new) == re.sub(r"^\s*(?:extern\s+)?", "", old) and new.lstrip().startswith("static "):
        return "static-redecl"
    # a call through a cast to the inner declaration's type
    if re.search(r"\(\([^;]*\(\*\)\([^;]*\)\)\w+\)\(", new) and words(old, set())[WORD.findall(old)[0] if WORD.findall(old) else ""] >= 0:
        wo, wn = words(old, set()), words(new, set())
        if not (wo - wn):
            return "scoped-redecl"
    return None


GLOBAL_DEF = re.compile(r"^\s*#\s*define\s+(\w+)\s+(?:SIM_(?:G|REL)\(|\(\*\(\s*sim_t_)")
GLOBAL_NAME = re.compile(r"^\s*(?:(?:static|extern|const|volatile)\s+)*(?:(?:struct|union|enum)\s+\w*\s*\{.*\}|"
                         r"[\w\s\*]+?)\s*(?:\(\s*\*\s*)?\b(\w+)\s*\)?\s*(?:\[[^\]]*\]\s*)*(?:=|;|:|__attribute__)",
                         re.S)


def classify_deleted(run: List[str], mtx: set, places: set = frozenset()) -> List[str]:
    """Class of each line of a deleted run."""
    out: List[Optional[str]] = [None] * len(run)
    text = "\n".join(run)
    for i, ln in enumerate(run):
        s = ln.strip()
        if not s:
            out[i] = "blank"
        elif PRAGMA.match(ln):
            out[i] = "pragma"
    # the harness: balanced blocks that carry the pool section or a pool object's name
    i = 0
    while i < len(run):
        if out[i] is not None:
            i += 1
            continue
        j = i
        depth = 0
        seen = False
        while j < len(run):
            if out[j] == "pragma":
                break
            code = re.sub(r"/\*.*?\*/|//.*$|\"(?:\\.|[^\"])*\"", "", run[j])
            depth += code.count("{") - code.count("}")
            seen = seen or bool(code.strip())
            if depth == 0 and (code.rstrip().endswith((";", "}")) or not code.strip()):
                break
            j += 1
        j = min(j, len(run) - 1)
        block = "\n".join(run[i:j + 1])
        stripped = block.strip()
        gm = GLOBAL_NAME.match(stripped)
        multi = re.match(r"^\s*(?:extern\s+)?(?:const\s+)?(?:struct\s+)?\w+\s+(\w+(?:\s*\[[^\]]*\])*(?:\s*,\s*\w+(?:\s*\[[^\]]*\])*)+)\s*;\s*$",
                         stripped)
        if multi and all(re.match(r"\w+", x.strip()).group() in places for x in multi.group(1).split(",")):
            cls = "mem-global"
        elif gm and gm.group(1) in places:
            cls = "mem-global"         # the global is a place in the image (#define X SIM_G/SIM_REL)
        elif re.match(r"^\s*#\s*define\s+(\w+)\s+\(\*\(", stripped) and \
                re.match(r"^\s*#\s*define\s+(\w+)", stripped).group(1) in places:
            cls = "mem-global"         # the decomp's own view of the global (memrule own_views)
        elif re.match(r"^\}\s*(\w+)\s*(?:=.*)?;", stripped, re.S) and \
                re.match(r"^\}\s*(\w+)", stripped).group(1) in places:
            cls = "mem-global"         # a global with its own struct definition: the struct is now sim_t_<name>
        elif re.match(r"^[\w\s]+\b\w+\s*:\s*\d+\s*;", stripped):
            cls = "mem-bitfield"       # a bitfield member, now a storage unit
        elif POOL_MARK.search(block) or re.match(r"(static\s+)?(inline\s+)?\w+\s+fzgx_\w+\s*\(", stripped):
            cls = "pool"
        elif re.match(r"^(?:extern\s+)?[\w\s\*]+\b(\w+)\s*\([^{}]*\)\s*;\s*(/\*.*\*/)?\s*(//.*)?$", stripped, re.S) and \
                re.match(r"^(?:extern\s+)?[\w\s\*]+\b(\w+)\s*\(", stripped).group(1) in mtx:
            cls = "mtx"
        elif re.match(r"^(?:extern\s+)?[\w\s\*]+\b(\w+)\s*\([^{}]*\)\s*;\s*(/\*.*\*/)?\s*(//.*)?$", stripped, re.S) and \
                re.match(r"^(?:extern\s+)?[\w\s\*]+\b(\w+)\s*\(", stripped).group(1) in \
                (names.STAGE1_FUNCTIONS | set(names.INTRINSICS)):
            cls = "ppc-decl"
        elif re.match(r"^extern\s+struct\s+\w+\s+\w+\s*\[\s*\]\s*;", stripped):
            cls = "incomplete-array"
        elif re.match(r"^(?:extern\s+)?[\w\s\*]+\b\w+\s*\([^{}]*\)\s*;", stripped, re.S):
            cls = "prototype"          # unprototyped / scoped-redecl: checked against the tree's counts
        else:
            cls = None
        for k in range(i, j + 1):
            if out[k] is None:
                out[k] = cls or "UNEXPLAINED"
        i = j + 1
    return [c or "UNEXPLAINED" for c in out]


def classify_added(run: List[str]) -> List[str]:
    out = []
    for ln in run:
        s = ln.strip()
        if GLOBAL_DEF.match(s) or re.match(r"^#\s*undef\s+\w+$", s):
            out.append("mem-global")
        elif re.match(r"^(?:typedef\b.*|\}\s*)\bsim_t_\w+\s*;$", s):
            out.append("mem-global")
        elif re.match(r"^(?:(?:uint8_t|uint16_t|uint32_t)\s+_bf_\w+\s*;\s*)+$", s):
            out.append("mem-bitfield")
        elif re.fullmatch(r"/\*.*?\*/|//.*", s):
            out.append("comment")      # a comment kept from a line the rule rewrote or moved
        elif s in INCLUDES:
            out.append("include")
        elif s in ("#if PORTABLE_RETAIL_LAYOUT", "#endif"):
            out.append("layout-check")
        elif not s:
            out.append("blank")
        else:
            out.append("UNEXPLAINED")
    return out


def overridden(old: str, rel: str, rows, used, total: Counter, table: List[str]) -> str:
    """The decomp's text with the per-site overrides (site-overrides.tsv) applied: every line they change is
    class `site`, and the passes' changes are then classified against the overridden text."""
    new, n = sites.apply(old, rel, rows, used)
    if n:
        a, b = old.splitlines(), new.splitlines()
        k = 0
        for tag, i1, i2, j1, j2 in difflib.SequenceMatcher(None, a, b, autojunk=False).get_opcodes():
            if tag != "equal":
                k += max(i2 - i1, j2 - j1)
        total["site (override)"] += k
        table.append(f"{rel}\tsite (override)\t{k}\n")
    return new


def expanded(old: str, rel: str, total: Counter, table: List[str]) -> str:
    """The unit's own memory macros written out at their uses (macros.py): every line that changes is class
    `macro`, and the passes' changes are then classified against the written-out text."""
    new, n = macros.expand(old)
    if n:
        a, b = old.splitlines(), new.splitlines()
        k = sum(1 for x, y in zip(a, b) if x != y) + abs(len(a) - len(b))
        total["macro (written out)"] += k
        table.append(f"{rel}\tmacro (written out)\t{k}\n")
    return new


def join_pairs(dels: List[str], adds: List[str], mtx: set, out: List[Tuple[str, int]], most: int = 40):
    """Consecutive deleted lines against one added line, and one deleted line against consecutive added lines."""
    def ids(line: str) -> set:
        return {w for w in words(line, MEM_HELPERS | HELPERS) if w not in TYPES and not w[0].isdigit()
                and not MEM_TEMP.match(w)}
    for many, one in ((dels, adds), (adds, dels)):
        k = 0
        many_ids = [ids(x) for x in many]
        while k < len(one):
            hit = None
            own = ids(one[k])
            for i in range(len(many)):
                # every name of the window's lines is a name of the one line (a cheap test before the rule)
                n_ok = 0
                while i + n_ok < len(many) and n_ok < most and many_ids[i + n_ok] <= own:
                    n_ok += 1
                for n in range(n_ok, 1, -1):
                    text = " ".join(x.strip() for x in many[i:i + n])
                    c = classify_pair(text, one[k], mtx) if many is dels else classify_pair(one[k], text, mtx)
                    if c:
                        hit = (i, n, c)
                        break
                if hit:
                    break
            if hit:
                i, n, c = hit
                out.append((c, n + 1))
                del many[i:i + n]
                del many_ids[i:i + n]
                del one[k]
            else:
                k += 1
    return dels, adds


def diff_file(old: str, new: str, mtx: set) -> Tuple[Counter, List[str]]:
    a, b = old.splitlines(), new.splitlines()
    counts: Counter = Counter()
    bad: List[str] = []
    places = {re.sub(r"^sim_g_", "", m.group(1)) for m in map(GLOBAL_DEF.match, b) if m}
    left_d: List[str] = []
    left_a: List[str] = []
    proto_d: List[str] = []
    sm = difflib.SequenceMatcher(None, a, b, autojunk=False)
    for tag, i1, i2, j1, j2 in sm.get_opcodes():
        if tag == "equal":
            continue
        dels, adds = a[i1:i2], b[j1:j2]
        # an assignment the decomp wrote over two lines (`x =` / `value;`) is one statement
        k = 0
        while k + 1 < len(dels):
            if re.search(r"(?<![=!<>])=\s*$", dels[k]) and dels[k + 1].strip():
                dels[k:k + 2] = [dels[k].rstrip() + " " + dels[k + 1].strip()]
            else:
                k += 1
        # pair up rewritten lines inside a replaced run, in order
        pairs: List[Tuple[str, str]] = []
        if tag == "replace":
            used = set()
            rest_d = []
            # an added line another rule explains (a place's #define, a blank, an include) is no rewritten line
            cand = [k for k, x in enumerate(adds) if classify_added([x])[0] == "UNEXPLAINED"]
            for d in dels:
                hit = None
                if not d.strip():
                    rest_d.append(d)
                    continue
                for k in cand:
                    x = adds[k]
                    if k in used:
                        continue
                    if classify_pair(d, x, mtx):
                        hit = k
                        break
                if hit is None:
                    rest_d.append(d)
                else:
                    used.add(hit)
                    pairs.append((d, adds[hit]))
            adds = [x for k, x in enumerate(adds) if k not in used]
            dels = rest_d
        for d, x in pairs:
            counts[classify_pair(d, x, mtx) + " (rewritten)"] += 1
        dcls = classify_deleted(dels, mtx, places)
        acls = classify_added(adds)
        # a statement over several lines the rule wrote on one (or the other way), among the lines no rule
        # explains alone: joined, the same rule
        ud = [ln for c, ln in zip(dcls, dels) if c == "UNEXPLAINED"]
        ua = [ln for c, ln in zip(acls, adds) if c == "UNEXPLAINED"]
        left_d += ud
        left_a += ua
        for c, ln in zip(dcls, dels):
            if c != "UNEXPLAINED":
                counts[c + " (removed)"] += 1
            if c == "prototype":
                proto_d.append(ln)
        for c in acls:
            if c != "UNEXPLAINED":
                counts[c + " (added)"] += 1
    # what no rule explains where it stands: a rewritten line the diff put in another block (it aligned the
    # file's other lines first), then statements over several lines; paired across the whole file
    if left_d and left_a:
        rest = []
        for d in left_d:
            hit = next((k for k, x in enumerate(left_a) if classify_pair(d, x, mtx)), None)
            if hit is None:
                rest.append(d)
            else:
                counts[classify_pair(d, left_a[hit], mtx) + " (rewritten, moved)"] += 1
                del left_a[hit]
        left_d = rest
    # a prototype the text passes rewrote (an intrinsic's name, a width) that the diff took as removed and added
    for d in proto_d:
        hit = next((k for k, x in enumerate(left_a) if classify_pair(d, x, mtx)), None)
        if hit is not None:
            counts["prototype (removed)"] -= 1
            counts[classify_pair(d, left_a[hit], mtx) + " (rewritten, moved)"] += 1
            del left_a[hit]
    if left_d and left_a:
        joined: List[Tuple[str, int]] = []
        left_d, left_a = join_pairs(left_d, left_a, mtx, joined)
        for c, k in joined:
            counts[c + " (rewritten, lines joined)"] += k
    # a host global whose initialiser holds addresses: left with no initialiser (memory-problems.tsv)
    keep = []
    for x in left_a:
        m = re.match(r"^\s*(?:(?:struct|union)\s*\w*\s*\{.*\}|[\w\s\*]+?)\s*\b(\w+)\s*(?:\[[^\]]*\])*\s*;", x)
        if m and re.search(r"\b%s\b[^=;]*=[^;]*\(u32\)" % m.group(1), "\n".join(a)):
            counts["mem-global (initialiser of addresses dropped) (added)"] += 1
        else:
            keep.append(x)
    left_a = keep
    if left_d:
        counts["UNEXPLAINED (removed)"] += len(left_d)
    if left_a:
        counts["UNEXPLAINED (added)"] += len(left_a)
    bad += ["- " + ln for ln in left_d] + ["+ " + ln for ln in left_a]
    return counts, bad


def _kernels(text: str, want_asm: bool) -> Dict[str, Tuple[int, int, str]]:
    """name -> (start, end, signature) of the file-scope functions (with an asm block when `want_asm`) and, in
    the generated text, of the prototypes a left kernel became."""
    import clex
    import textpass
    toks = clex.lex(text)
    out: Dict[str, Tuple[int, int, str]] = {}
    for a, b in clex.top_level(toks):
        if toks[a].kind == "pp":
            continue
        is_def = textpass._is_function_def(toks, a, b)
        if is_def:
            open_i = next(i for i in range(a, b + 1) if toks[i].text == "{" and toks[i].depth == toks[a].depth)
            if want_asm and not any(toks[i].text == "asm" and toks[i + 1].text == "{" for i in range(open_i, b)):
                continue
            head = text[toks[a].start:toks[open_i].start]
        elif not want_asm and toks[b].text == ";" and any(t.text == "(" for t in toks[a:b]):
            head = text[toks[a].start:toks[b].start]
        else:
            continue
        name = textpass._decl_name(toks, a, b)
        sig = re.sub(r"\b(static|inline|register)\b|\s+", "", head)
        # a comment line just above (the reason a kernel was left) goes with it
        start = toks[a].start
        ls = text.rfind("\n", 0, start) + 1
        prev = text.rfind("\n", 0, max(ls - 1, 0)) + 1
        if not want_asm and text[prev:ls].strip().startswith("/* kernel left"):
            start = prev
        out[name] = (start, toks[b].end, sig)
    return out


def diff_header(old: str, new: str, mtx: set) -> Tuple[Counter, List[str]]:
    """A header: its inline-asm kernels, replaced whole by C or by a prototype of the same signature, are
    class `kernel`; every other line is held to the units' rules."""
    ko, kn = _kernels(old, True), _kernels(new, False)
    counts: Counter = Counter()
    bad: List[str] = []
    cut_o, cut_n = [], []
    for name, (s0, e0, sig) in ko.items():
        hit = kn.get(name)
        if hit is None or hit[2] != sig:
            bad.append(f"- kernel {name}: no definition or prototype of the same signature in the output")
            continue
        cut_o.append((s0, e0, name))
        cut_n.append((hit[0], hit[1], name))
        counts["kernel (rewritten)"] += 1

    def cut(text, spans):
        for s0, e0, name in sorted(spans, reverse=True):
            text = text[:s0] + f"/* kernel {name} */" + text[e0:]
        return text
    c, b = diff_file(cut(old, cut_o), cut(new, cut_n), mtx)
    counts.update(c)
    return counts, bad + b


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--decomp", required=True)
    ap.add_argument("tree")
    ap.add_argument("--show", type=int, default=15, help="unexplained lines to print")
    args = ap.parse_args()
    tree = Path(args.tree)
    d = decomp_mod.Decomp(Path(args.decomp))
    pin = json.loads((tree / "PIN.json").read_text())
    if pin["decomp_commit"] != d.commit():
        raise SystemExit(f"the tree was generated from {pin['decomp_commit'][:8]}, the decomp is at {d.commit()[:8]}")
    dol = d.symbols("main")
    lib = simset.library_names(dol)
    mtx = simset.LibraryNames(
        {ln.split("\t")[0][len(names.MTX_PREFIX):] for ln in (tree / "tables/mtx.tsv").read_text().splitlines()[1:]}
        | set(lib), lib.addr)
    import textpass
    mtx.bind(set(textpass.MTX_ARITY))    # the generator's names by address (portable.py bind_mtx)
    unit_tu = {u["source"]: u for u in d.units() if not u.get("data")}
    collect_types([p.read_text() for p in sorted((tree / "include").rglob("*.h"))]
                  + [p.read_text() for p in sorted((tree / "src").rglob("*.c"))])
    site_rows = sites.for_commit(sites.load(), pin["decomp_commit"])
    site_used: Dict[int, int] = {}
    cache: Dict[str, units_mod.TuFile] = {}
    total: Counter = Counter()
    rows = []
    all_bad: List[str] = []
    lines_old = lines_new = files = 0
    for p in sorted((tree / "src").rglob("*.c")):
        rel = str(p.relative_to(tree / "src"))
        if rel.startswith("portable/"):
            continue          # ours (names.ASM_NATIVE), not the decomp's
        u = unit_tu[rel]
        if u.get("tu"):
            tf = cache.get(u["tu"]) or cache.setdefault(u["tu"], units_mod.parse(d.src(u["tu"]).read_text()))
            old = tf.unit_text(u["symbols"][0])
        else:
            old = d.src(rel).read_text()
        new = p.read_text()
        old = overridden(old, "src/" + rel, site_rows, site_used, total, rows)
        old = expanded(old, "src/" + rel, total, rows)
        counts, bad = diff_file(old, new, mtx)
        files += 1
        lines_old += old.count("\n")
        lines_new += new.count("\n")
        total.update(counts)
        for c, v in sorted(counts.items()):
            rows.append(f"src/{rel}\t{c}\t{v}\n")
        all_bad += [f"src/{rel}: {b}" for b in bad]
    for p in sorted((tree / "include").rglob("*.h")):
        rel = str(p.relative_to(tree / "include"))
        if rel.startswith("portable/") or rel == "sdk_addresses.h":
            continue          # ours, and configure.py's (not in the decomp's include/)
        old = (d.root / "include" / rel).read_text()
        new = p.read_text()
        old = overridden(old, "include/" + rel, site_rows, site_used, total, rows)
        counts, bad = diff_header(old, new, mtx)
        files += 1
        lines_old += old.count("\n")
        lines_new += new.count("\n")
        total.update(counts)
        for c, v in sorted(counts.items()):
            rows.append(f"include/{rel}\t{c}\t{v}\n")
        all_bad += [f"include/{rel}: {b}" for b in bad]
    (tree / "tables" / "diff.tsv").write_text("file\tclass\tlines\n" + "".join(rows))
    print(f"{files} files (units and headers): {lines_old} lines in the decomp, {lines_new} generated")
    for c, v in sorted(total.items(), key=lambda kv: (-kv[1], kv[0])):
        print(f"  {v:7d}  {c}")
    n = sum(v for c, v in total.items() if c.startswith("UNEXPLAINED"))
    print(f"unexplained lines: {n}")
    for b in all_bad[:args.show]:
        print("   ", b[:200])
    return 1 if (n or fused_audit(tree)) else 0


def fused_audit(tree: Path) -> int:
    """The fused sites against the assembly (tables/fma.tsv). A site the rule fuses that no edit marks (in a
    macro the pass could not place) fails; a unit whose assembly has other fused counts is listed."""
    p = tree / "tables" / "fma.tsv"
    if not p.exists():
        print("fused sites: no tables/fma.tsv (generated with --no-ast)")
        return 1
    rows = [ln.split("\t") for ln in p.read_text().splitlines()]
    head, rows = rows[0], rows[1:]
    col = {h: i for i, h in enumerate(head)}
    unmarked = [(r[0], int(r[col["fused, not marked (macro)"]] or 0)) for r in rows
                if (r[col["fused, not marked (macro)"]] or "0") != "0"]
    differ = [r for r in rows if not r[col["verdict"]].startswith("counts agree")]
    settled = {}
    st = HERE / "fma-settled.tsv"
    pin = json.loads((tree / "PIN.json").read_text())["decomp_commit"]
    if st.exists():
        for ln in st.read_text().splitlines():
            f = ln.split("\t")
            if ln.startswith("#") or len(f) < 3 or f[0] != pin:
                continue
            settled[f[1]] = f[2]
    marked = sum(int(r[col["sites marked"]] or 0) for r in rows)
    print(f"fused sites: {marked} marked in {len(rows)} units; {sum(v for _, v in unmarked)} fused by the rule "
          f"but not marked; {len(differ)} units where the assembly's fused count differs from the rule's")
    for u, v in unmarked:
        print(f"    NOT MARKED {v}  {u}")
    for r in differ:
        if r[0] in settled:
            print(f"    settled  {r[0]}: {r[col['verdict']]} {r[col['detail']]}: {settled[r[0]]}")
        else:
            print(f"    differs  {r[0]}: {r[col['verdict']]} {r[col['detail']]}")
    sm = col.get("variable shifts marked")
    if sm is not None:
        su = col["variable shifts not marked (macro)"]
        left = [(r[0], r[su]) for r in rows if (r[su] or "0") != "0"]
        print(f"variable shifts: {sum(int(r[sm] or 0) for r in rows)} marked, "
              f"{sum(int(v) for _, v in left)} not marked (written through nested macros; not gating)")
        for u, v in left:
            print(f"    not marked {v}  {u}")
    c2 = col.get("float <= >= (C)")
    if c2 is not None:
        a2 = col["asm fcmp read through cror"]
        num = lambda v: int(v or 0)
        more = [r for r in rows if num(r[c2]) > num(r[a2])]
        print(f"NaN sense: {sum(num(r[c2]) for r in rows)} float <= / >= in the C, {sum(num(r[a2]) for r in rows)} "
              f"two-bit (cror) compares in the asm; {len(more)} units with more in the C (a <= or >= MWCC "
              "compiled as one bit is true on a NaN: such a site needs ppc_ngt / ppc_nlt; not gating, settled per unit)")
        for r in more:
            print(f"    C has more  {r[0]}: {r[c2]} in the C, {r[a2]} in the asm")
    m25 = col.get("asm single multiplies by a double (25-bit)")
    if m25 is not None:
        hit = [r for r in rows if int(r[m25] or 0)]
        print(f"25-bit multiplier: {sum(int(r[m25] or 0) for r in hit)} single multiplies whose frC holds a double "
              f"(after fres, frsqrte, lfd or a double operation), in {len(hit)} units (each needs ppc_fmuls_d / "
              "ppc_fmadds_d / ppc_fmsubs_d; not gating, settled per unit)")
        for r in hit:
            print(f"    25-bit  {r[0]}: {r[m25]}")
    return 1 if unmarked else 0


if __name__ == "__main__":
    sys.exit(main())
