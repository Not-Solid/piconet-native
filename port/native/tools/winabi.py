#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""winabi.py: the Windows build's calls behave as the Linux (SysV) build's calls do.

  winabi.py sig SYSV.ll OUT.sig          a unit's SysV signatures (its define and declare lines, and the functions
                                         whose addresses it passes to a call)
  winabi.py table OUT.tsv SIG...         every defined function's SysV signature and its convention (sysv or win)
  winabi.py patch TABLE UNIT.sig WIN.ll OUT.ll [-v]
                                         the Windows IR of the unit with its calls rewritten (below)
  winabi.py audit TABLE SIG...           how many calls of each kind the rewrite changes, and where

Why. The decomp's units declare the functions they call themselves, and a declaration often disagrees with the
definition: a narrower integer (`extern void fn_1_862D4(s16, void *)` against `void fn_1_862D4(int, Triple *)`), a
result read wider than it is returned, ints and floats in another order, fewer arguments, a call through a pointer
type that is not the function's. The Linux build behaves as SysV's registers make it behave, and that is the
behaviour the project compares (and mostly what retail does: PowerPC passes ints and floats in separate registers
too). Windows x64's convention differs in each of these: positional registers, the fifth argument on the stack,
nothing extended (README-windows.md, "Calls").

The rewrite, in two parts:
  - The convention. Every function of the program, every direct call to one and every call through a pointer take
    x86_64_sysvcc (apply_cc), so SysV's register assignment holds inside the program on Windows too. Windows'
    convention stays where the outside calls in or is called: main, variadic definitions (their va_list is
    Windows'), functions whose address is handed to a host function (atexit, the exception handlers), the C library
    names the code generator calls by itself (memcpy, ldexp...), the host's functions, and pointers marked
    SIM_HOSTCALL (sim_os.h: Aurora's and SDL's functions).
  - The widths, for every direct call to a function some unit defines (the table) and this unit does not:
      - an i1/i8/i16 argument where the definition reads a wider integer is extended as the unit's own SysV
        declaration extends it (zeroext/signext), to 32 bits, then to the definition's width;
      - an i32 argument in the fifth or sixth place where the definition reads 64 bits is zero-extended;
      - a result the caller reads wider than the definition returns (an i8/i16 the definition's SysV signature
        extends) is taken at the definition's width and extended as SysV's callee would (fn_1_ABAC reads
        `s32 fn_1_40BB4(void)`, a u8: the Linux build sees rax's stale upper bits there, this build does not);
      - a call to a Windows-convention (variadic) definition gets its arguments in SysV's register order.
    The call is made through the adjusted function type. A float passed where the definition reads a double is
    converted only with WINABI_FLOAT_FIX=1 (FLOAT_FIX below)."""
import functools
import hashlib
import os
import re
import sys

FN = re.compile(r"^(define|declare)\b(.*?)@([\w.$]+)\((.*)\)([^()]*)$")
SMALL = ("i1", "i8", "i16")
INTW = {"i1": 1, "i8": 8, "i16": 16, "i32": 32, "i64": 64}
EXT = ("zeroext", "signext")
ATTR = re.compile(r"^(noundef|zeroext|signext|nonnull|inreg|noalias|nocapture|readonly|writeonly|readnone|returned|"
                  r"immarg|noext|align \d+|dereferenceable(?:_or_null)?\(\d+\)|range\([^)]*\)|captures\([^)]*\)|"
                  r"nofpclass\([^)]*\)|byval\([^)]*\)|sret\([^)]*\)|elementtype\([^)]*\))\s+")


def split_top(text):
    out, depth, cur = [], 0, []
    for ch in text:
        if ch in "([{<":
            depth += 1
        elif ch in ")]}>":
            depth -= 1
        if ch == "," and depth == 0:
            out.append("".join(cur).strip())
            cur = []
        else:
            cur.append(ch)
    if "".join(cur).strip():
        out.append("".join(cur).strip())
    return out


def first_type(p):
    """the leading type of a parameter or argument: a word, or a bracketed aggregate"""
    p = p.strip()
    if p[:1] in "{<[":
        close = {"{": "}", "<": ">", "[": "]"}[p[0]]
        depth = 0
        for i, ch in enumerate(p):
            if ch == p[0]:
                depth += 1
            elif ch == close:
                depth -= 1
                if depth == 0:
                    return p[:i + 1]
    return p.split()[0] if p.split() else ""


def params(text):
    out = []
    for p in split_top(text):
        if p == "...":
            out.append(("...", None))
            break
        ext = next((e for e in EXT if re.search(r"\b" + e + r"\b", p)), None)
        out.append((first_type(p), ext))
    return out


def ret_of(head):
    """(type, ext) of a define/declare head: the text between the keyword and the name"""
    toks = head.split()
    t = toks[-1] if toks else "void"
    if t.endswith(("}", ">", "]")):
        t = "agg"
    ext = next((e for e in EXT if e in toks), None)
    return t, ext


REF = re.compile(r"@([\w.$]+)")


def cmd_sig(sysv, out):
    """the unit's define and declare lines, and a `ref CALLEE F...` line for each call that passes a function's address
    (the table finds the functions handed to code outside the program: they keep Windows' convention)"""
    with open(out, "w") as o:
        for line in open(sysv, errors="replace"):
            if line.startswith(("define ", "declare ")):
                o.write(line.rstrip("\n").rstrip("{").rstrip() + "\n")
            else:
                m = CALL.match(line)
                if m:
                    rp = matching_paren(line, m.end() - 1)
                    refs = REF.findall(line[m.end():rp]) if rp > 0 else []
                    if refs:
                        o.write(f"ref {m.group(5)} {' '.join(refs)}\n")


def read_refs(path):
    out = []
    for line in open(path, errors="replace"):
        if line.startswith("ref "):
            parts = line.split()
            out.append((parts[1], parts[2:]))
    return out


def read_sig(path):
    sig = {}
    for line in open(path, errors="replace"):
        m = FN.match(line.rstrip("\n"))
        if m:
            rt, rext = ret_of(m.group(2))
            sig[m.group(3)] = (m.group(1), rt, rext, params(m.group(4)))
    return sig


LOCAL = re.compile(r"\b(internal|private)\b")


def unit_locals(path):
    """the names a unit defines with internal linkage (C's statics): they are the unit's own and never meet another
    unit's function of the same name"""
    out = set()
    for line in open(path, errors="replace"):
        m = FN.match(line.rstrip("\n"))
        if m and m.group(1) == "define" and LOCAL.search(m.group(2)):
            out.add(m.group(3))
    return out


def handed_out(path, callee, defined, program, game):
    """a call that passes a function's address hands it to code outside the program (its convention: Windows') when
    the callee is no function of the program: not in the table, not this unit's own, not the stack switch; a game unit
    calls nothing of the host's but the C library's"""
    return callee not in program and callee not in defined and callee not in ASM_SYSV and \
        (not game or callee in host_libc())


def is_win(name, ps):
    return name in HOST_ENTRY or name in LIBCALL or "..." in [t for t, _ in ps]


def local_rows(path, program, game):
    """THE RULE (render1-vk146, 2026-11-29): a unit's statics are keyed by (unit, name), never by name alone. Their
    rows come from the unit's own signatures, here, and shadow the table's row of the same name inside this unit only
    (C: inside the unit the name is the static). Their convention by the table's own rule: Windows' when variadic or
    handed to code outside the program, else SysV's. (Keyed by name, the first unit's static took every other unit's
    static of that name: app_padowner.c's `static void said(void)` gave app_races.c's variadic `said(...)` SysV's
    convention, its va_list was read the wrong way and every race crashed in vsnprintf.)"""
    sig = read_sig(path)
    mine = unit_locals(path)
    defined = {n for n, v in sig.items() if v[0] == "define"}
    rows = {n: (sig[n][1], sig[n][2], sig[n][3], "win" if is_win(n, sig[n][3]) else "sysv") for n in mine}
    for callee, fns in read_refs(path):
        if handed_out(path, callee, defined, program, game):
            for f in fns:
                if f in rows:
                    rows[f] = rows[f][:3] + ("win",)
    return rows


# Functions of the program that are not C: the stack switch (sim_arena.c's asm, written for SysV's registers)
# (Windows: the raw switch; sim_call_on_stack is sim_os_win.c's C around it, the asm itself on Linux)
ASM_SYSV = {n: ("void", None, [("ptr", None), ("ptr", None), ("ptr", None)])
            for n in ("sim_call_on_stack_raw", "sim_call_on_stack")}
# the two races' context switch (sim_arena.c's asm, sim_inst.h): two pointers; its start takes nothing
ASM_SYSV["sim_ctx_switch_raw"] = ("void", None, [("ptr", None), ("ptr", None)])
ASM_SYSV["sim_ctx_start"] = ("void", None, [])
# Called by code outside the program by name (the C runtime)
HOST_ENTRY = {"main", "wmain", "WinMain", "DllMain"}
# Names the code generator calls by itself (an intrinsic lowered to a library call, with Windows' convention), which
# the tree defines (the decomp's C library): their definitions keep Windows' convention
LIBCALL = {"memcpy", "memmove", "memset", "fmod", "fmodf", "ldexp", "ldexpf", "frexp", "frexpf", "modf", "modff",
           "sin", "sinf", "cos", "cosf", "tan", "tanf", "pow", "powf", "exp", "expf", "exp2", "exp2f", "log", "logf",
           "log2", "log2f", "log10", "log10f", "sqrt", "sqrtf", "floor", "floorf", "ceil", "ceilf", "trunc", "truncf",
           "round", "roundf", "rint", "rintf", "nearbyint", "nearbyintf", "fabs", "fabsf", "fma", "fmaf", "copysign",
           "copysignf", "fmin", "fminf", "fmax", "fmaxf", "atan2", "atan2f", "atan", "atanf", "asin", "asinf", "acos",
           "acosf", "lround", "lroundf", "lrint", "lrintf", "sincos", "sincosf", "__stack_chk_fail"}


@functools.lru_cache(maxsize=None)
def host_libc():
    """the C library names the tree calls without defining them (sim/mklink.py's list): Windows' convention"""
    import importlib.util
    import pathlib
    spec = importlib.util.spec_from_file_location("mklink", pathlib.Path(__file__).resolve().parent.parent / "sim" / "mklink.py")
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return set(m.HOST_LIBC) | set(m.WIN_RUNTIME)


def game_sig(path):
    return "/sig/tree/" in path or "/sig/ppc/" in path


def cmd_table(out, sigs):
    """the table of the program's functions with EXTERNAL linkage, keyed by name (one function a name in the link;
    where several units define one, the first in the given order is the row: the stand-ins come last). A unit's
    statics are not in it: each unit's patch takes its own (local_rows). Two units' external definitions of one name
    are the link's choice (the first: the stand-ins last; their widths may differ, the row is the linked one's), but
    if one is variadic and the other is not, the table FAILS, naming both: one row's convention would be the wrong
    one for the other, silently."""
    table, refs, first, clash = {}, [], {}, []
    for p in sigs:
        mine = unit_locals(p)
        sig = read_sig(p)
        defined = {n for n, v in sig.items() if v[0] == "define"}
        for name, (kind, rt, rext, ps) in sig.items():
            if kind != "define" or name.startswith("llvm.") or name in mine:
                continue
            if name not in table:
                table[name] = (rt, rext, ps)
                first[name] = p
            elif is_win(name, ps) != is_win(name, table[name][2]):
                fmt = lambda r, q: f"{r} ({', '.join(t for t, _ in q)})"
                clash.append(f"{name}: {first[name]}: {fmt(table[name][0], table[name][2])}  AND  {p}: {fmt(rt, ps)}")
        refs += [(p, c, f, defined, mine) for c, f in read_refs(p)]
    if clash:
        sys.exit("winabi: one name, two external definitions, one variadic and one not (the table keys external "
                 "names by name, so one of them would take the other's convention; make one static, or rename it):\n  " + "\n  ".join(clash))
    # Windows' convention for: what the C runtime calls (main), variadic definitions (their va_list is Windows'),
    # and every function whose address is handed to a function outside the program (atexit, the exception handlers,
    # threads): the outside calls it with Windows' convention. Everything else takes SysV's (x86_64_sysvcc).
    win = {n for n in table if is_win(n, table[n][2])}
    for path, callee, fns, defined, mine in refs:
        if handed_out(path, callee, defined, table, game_sig(path)):
            win |= {f for f in fns if f in table and f not in mine}
    # a wrapped name (the link's -wrap: X's calls reach __wrap_X, __wrap_X's __real_X reaches X): one convention for
    # the three, Windows' when either function has it or X is the host's
    for n in list(table):
        if n.startswith("__wrap_"):
            x = n[len("__wrap_"):]
            if n in win or x in win or x not in table:
                # (X with no row of its own, as a game function the link wraps whose stand-in no unit defines,
                # fn_80082928 sscanf: X takes __wrap_X's row, so a game unit's call to X is made as the call to
                # __wrap_X it is, in Windows' convention; without the row the call took SysV's and the variadic
                # __wrap_X read its arguments from the wrong registers: the movie's subtitle scan, 2026-11-19)
                table.setdefault(x, table[n])
                win |= {n, x}
    # and the wrapped name's __real_X, which the link makes X itself: X's row and convention. Left out, a call to
    # __real_X took Windows' convention while X had SysV's: the arguments went in the wrong registers and the caller's
    # rsi and rdi (kept across the call under Windows' rule) came back clobbered (app_os.c deliver_held, once SIM_INST
    # was thread-local and its addresses were kept in them: a fault at frame 1)
    for n in list(table):
        if n.startswith("__wrap_") and n[len("__wrap_"):] in table:
            x = n[len("__wrap_"):]
            table.setdefault("__real_" + x, table[x])
            if x in win:
                win.add("__real_" + x)
    with open(out, "w") as o:
        for name in sorted(table):
            rt, rext, ps = table[name]
            o.write(f"{name}\t{rt}\t{rext or ''}\t{' '.join(t + (':' + e if e else '') for t, e in ps)}\t"
                    f"{'win' if name in win else 'sysv'}\n")


def read_table(path):
    table = {}
    for line in open(path):
        name, rt, rext, ps, cc = line.rstrip("\n").split("\t")
        table[name] = (rt, rext or None, [(x.split(":")[0], x.split(":")[1] if ":" in x else None) for x in ps.split()], cc)
    for name, (rt, rext, ps) in ASM_SYSV.items():
        table.setdefault(name, (rt, rext, ps, "sysv"))
    return table


CALL = re.compile(r"^(\s*)(%[\w.]+ = )?((?:tail |musttail |notail )?call )(.*?)@([\w.$]+)\(")


def matching_paren(line, start):
    depth = 0
    for i in range(start, len(line)):
        if line[i] == "(":
            depth += 1
        elif line[i] == ")":
            depth -= 1
            if depth == 0:
                return i
    return -1


def split_arg(a):
    """(type, attributes, value) of a call argument"""
    t = first_type(a)
    rest = a[len(t):].strip()
    attrs = []
    while True:
        m = ATTR.match(rest + " ")
        if not m:
            break
        attrs.append(m.group(1))
        rest = (rest + " ")[m.end():].strip()
    return t, attrs, rest


def ext_value(kind, ct, val, dt, emit):
    """the value val (type ct) extended (kind: zext/sext) to dt; a literal is folded"""
    if re.fullmatch(r"-?\d+|true|false", val):
        v = 1 if val == "true" else 0 if val == "false" else int(val)
        bits = INTW[ct]
        v &= (1 << bits) - 1
        if kind == "sext" and v >> (bits - 1):
            v -= 1 << bits
        if dt == "i64" and v < 0 and kind == "sext":
            v &= (1 << 32) - 1   # extended to 32 bits, the register's upper half clear (SysV)
        return str(v)
    if val in ("poison", "undef"):
        return val
    return emit(f"{kind} {ct} {val} to {dt}")


def arg_class(t):
    if t in INTW or t == "ptr":
        return "int"
    if t in ("float", "double"):
        return "sse"
    return None


def sysv_slots(types):
    """where SysV puts each argument: ('int', n) the n-th integer register, ('sse', n) the n-th vector register,
    ('stack', n) the n-th stack slot; None for a kind not followed (an aggregate)"""
    gi = si = st = 0
    out = []
    for t in types:
        c = arg_class(t)
        if c == "int" and gi < 6:
            out.append(("int", gi))
            gi += 1
        elif c == "sse" and si < 8:
            out.append(("sse", si))
            si += 1
        elif c:
            out.append(("stack", st))
            st += 1
        else:
            return None
    return out


def sysv_order(args, exts, d_ps):
    """The caller's arguments in the definition's order, as SysV's separate integer and vector registers hand them
    over (fn_80035680(f32, void *, f32, f32) called as (void *, f32, f32, f32) gets the pointer from rdi and the
    floats from xmm0..2 on Linux; Windows passes by position). A variadic definition takes its fixed parameters so,
    and the caller's other arguments follow in their order (va_arg on SysV reads the next integer or the next vector
    register, so their order within each kind is what counts). None when the kinds already agree by position, or
    when the mapping is not one SysV gives cleanly."""
    ctypes = [first_type(a) for a in args]
    dtypes = [t for t, _ in d_ps if t != "..."]
    variadic = len(dtypes) < len(d_ps)
    if [arg_class(t) for t in ctypes[:len(dtypes)]] == [arg_class(t) for t in dtypes[:len(ctypes)]]:
        return None
    cs, ds = sysv_slots(ctypes), sysv_slots(dtypes)
    if cs is None or ds is None or any(c[0] == "stack" for c in cs) or any(d[0] == "stack" for d in ds):
        return None
    where = {slot: i for i, slot in enumerate(cs)}
    new_args, new_exts, used = [], [], set()
    for j, slot in enumerate(ds):
        i = where.get(slot)
        if i is None:
            new_args.append(f"{dtypes[j]} undef")    # read but not passed: a stale register on Linux too
            new_exts.append(None)
            continue
        # a float where the definition reads a double (or the other way): converted by the argument loop below
        new_args.append(args[i])
        new_exts.append(exts[i])
        used.add(i)
    if variadic:
        for i, a in enumerate(args):
            if i not in used:
                new_args.append(a)
                new_exts.append(exts[i])
    return new_args, new_exts


# A float passed or returned where the definition has a double (10 declarations in the tree: cos, sin and log10's
# callers, `audit` counts them as "float"): converted when on. Off: the Linux build reads the register's stale upper
# half too, and this build's results are compared with Linux's; the fix belongs to the generator (both builds).
FLOAT_FIX = os.environ.get("WINABI_FLOAT_FIX") == "1"

LINKAGE = re.compile(r"^((?:define|declare) (?:(?:private|internal|available_externally|linkonce|weak|common|appending|"
                     r"extern_weak|linkonce_odr|weak_odr|external|dso_local|dso_preemptable|default|hidden|protected|"
                     r"dllimport|dllexport|unnamed_addr|local_unnamed_addr) )*)")
CALLHEAD = re.compile(r"^(\s*(?:%[\w.]+ = )?(?:tail |musttail |notail )?call (?:(?:fast|nnan|ninf|nsz|arcp|contract|afn|"
                      r"reassoc) )*)")
CC = re.compile(r"^(?:fastcc|coldcc|ccc|tailcc|swiftcc|swifttailcc|ghccc|anyregcc|win64cc|cxx_fast_tlscc|cc \d+|"
                r"x86_\w+cc|preserve_\w+cc)\b")
DIRECT = re.compile(r"@([\w.$]+)\(")
INDIRECT = re.compile(r"\s(%[\w.$]+)\(")


def apply_cc(lines, table, game, libc):
    """SysV's convention (x86_64_sysvcc) for the program's own functions: their definitions and declarations, the
    direct calls to them and every call through a pointer (a pointer marked SIM_HOSTCALL, __vectorcall in the IR,
    takes Windows' convention: win64cc). Windows' for the rest: the C runtime's and the system's functions, and the
    table's 'win' names. A game unit (the tree, stage 1) calls nothing of the host's but the C library's, so a name it
    calls that no unit defines is a loud stub (mkapp.py, compiled with SysV's convention) and takes SysV's too."""
    def sysv_name(n):
        if n.startswith("llvm."):
            return False
        if n in table:
            return table[n][3] == "sysv"
        return game and n not in libc and n not in LIBCALL
    n_def = n_call = n_ind = 0
    out = []
    for line in lines:
        if line.startswith(("define ", "declare ")):
            m = LINKAGE.match(line)
            rest = line[m.end():]
            d = DIRECT.search(rest)
            if d and not CC.match(rest) and sysv_name(d.group(1)):
                line = m.group(1) + "x86_64_sysvcc " + rest
                n_def += 1
        else:
            m = CALLHEAD.match(line)
            if m:
                rest = line[m.end():]
                c = CC.match(rest)
                if c:
                    if c.group(0) == "x86_vectorcallcc":
                        line = m.group(1) + "win64cc" + rest[c.end():]
                elif not re.match(r"^\S+ asm ", rest) and " asm sideeffect " not in rest[:80]:
                    d, i = DIRECT.search(rest), INDIRECT.search(" " + rest)
                    if d and (not i or d.start() < i.start() - 1):
                        if sysv_name(d.group(1)):
                            line = m.group(1) + "x86_64_sysvcc " + rest
                            n_call += 1
                    elif i:
                        head = rest[:i.start()]
                        if "..." not in head:
                            line = m.group(1) + "x86_64_sysvcc " + rest
                            n_ind += 1
        out.append(line)
    return out, (n_def, n_call, n_ind)


def escapes(lines, table):
    """The class the table cannot see: a function this unit defines only on Windows (no SysV signature of it: in no
    row of the table) keeps Windows' convention (apply_cc), but every call through a pointer of the program is made
    SysV. Such a function whose address is stored into a global of the program (a hook: `store ptr @f, ptr @hook`) or
    put in a global's initializer (a table of functions) is called the wrong way. Its definition and the pointer must
    say the convention themselves: SIM_PROGCALL (sim_os.h, sysv_abi) on both, or SIM_HOSTCALL on the pointer when the
    host calls it. A function handed to a host function (CreateThread, atexit, a window class's procedure in a local
    struct) is the host's to call and keeps Windows' convention. Returns the lines that break the rule."""
    plain = set()
    for line in lines:
        if line.startswith("define "):
            m = LINKAGE.match(line)
            rest = line[m.end():]
            d = DIRECT.search(rest)
            if d and not CC.match(rest) and d.group(1) not in table and d.group(1) not in HOST_ENTRY and \
                    "..." not in rest[d.end():rest.find(")", d.end()) + 1]:
                plain.add(d.group(1))
    bad = []
    for n, line in enumerate(lines, 1):
        if line.startswith(("define ", "declare ", "!", ";")) or "#dbg_" in line:
            continue
        for f in plain:
            at = "@" + f
            if at not in line or not re.search(re.escape(at) + r"(?![\w.$])", line):
                continue
            stored = re.match(r"^\s*store ptr " + re.escape(at) + r", ptr @", line)
            initial = re.match(r"^@[\w.$]+ = .*\bglobal\b", line)
            if stored or initial:
                bad.append(f"{n}: {f}: {line.strip()[:160]}")
    return bad


def cmd_patch(table_path, unit_sig, win, out, verbose):
    table = read_table(table_path)
    local = read_sig(unit_sig)
    # the unit's statics: its own rows, keyed by (unit, name) (local_rows), over the table's row of the same name
    table.update(local_rows(unit_sig, table, game_sig(unit_sig) or os.environ.get("WINABI_GAME") == "1"))
    lines = open(win, errors="replace").read().split("\n")
    bad = escapes(lines, table)
    if bad:
        sys.exit(f"winabi: {win}: a Windows-only function's address goes into the program's pointer, which the "
                 f"program calls with SysV's convention while the function keeps Windows' (mark both SIM_PROGCALL, "
                 f"sim_os.h; README-windows.md \"Calls\"):\n  " + "\n  ".join(bad))
    defined = {m.group(3) for m in (FN.match(l) for l in lines) if m and m.group(1) == "define"}
    counter = [0]
    stats = {"narrow": 0, "stack": 0, "result": 0, "order": 0, "float": 0}
    out_lines = []
    for line in lines:
        m = CALL.match(line)
        if not m or m.group(5) not in table or m.group(5) in defined or m.group(5).startswith("llvm."):
            out_lines.append(line)
            continue
        indent, assign, callkw, prefix, name = m.groups()
        lp = m.end() - 1
        rp = matching_paren(line, lp)
        if rp < 0:
            out_lines.append(line)
            continue
        args = split_top(line[lp + 1:rp])
        tail = line[rp + 1:]
        # the call's own function type, if written: RET (T, ...) before the name
        fnty_fixed = None
        pre = prefix.strip()
        mty = re.search(r"\(([^()]*)\)\s*$", pre)
        if mty:
            fnty_fixed = [t for t in split_top(mty.group(1)) if t != "..."]
            varargs = "..." in mty.group(1)
            pre_ret = pre[:mty.start()].strip()
        else:
            varargs = False
            pre_ret = pre
        rtoks = pre_ret.split()
        ret_t = rtoks[-1] if rtoks else "void"
        ret_attrs = rtoks[:-1]
        d_rt, d_rext, d_ps, _ = table[name]
        l_ps = local.get(name, (None, None, None, []))[3]
        new_pre_lines = []

        def emit(expr):
            counter[0] += 1
            v = f"%winabi.{counter[0]}"
            new_pre_lines.append(f"{indent}{v} = {expr}")
            return v

        changed = False
        new_args = []
        nfixed = len(fnty_fixed) if fnty_fixed is not None else len(args)
        exts = [l_ps[i][1] if i < len(l_ps) and l_ps[i][0] == first_type(a) else None for i, a in enumerate(args)]
        r = sysv_order(args, exts, d_ps)
        if r:
            # the call made through the definition's own type (its fixed parameters, and '...' if it has them)
            args, exts = r
            nfixed = len([t for t, _ in d_ps if t != "..."])
            varargs = "..." in [t for t, _ in d_ps]
            stats["order"] += 1
            changed = True
        slots = sysv_slots([first_type(a) for a in args[:nfixed]]) or []
        for i, a in enumerate(args):
            if i >= nfixed or i >= len(d_ps) or d_ps[i][0] == "...":
                new_args.append(a)
                continue
            ct, attrs, val = split_arg(a)
            dt = d_ps[i][0]
            lext = exts[i]
            if ct in SMALL and dt in ("i16", "i32", "i64") and INTW[dt] > INTW[ct] and lext:
                kind = "zext" if lext == "zeroext" else "sext"
                v = ext_value(kind, ct, val, "i32", emit)
                if dt == "i64":
                    v = ext_value("zext", "i32", v, "i64", emit)
                elif dt == "i16":
                    v = emit(f"trunc i32 {v} to i16") if v.startswith("%") else str(int(v) & 0xFFFF)
                new_args.append(f"{dt} noundef {v}" if "noundef" in attrs else f"{dt} {v}")
                stats["narrow"] += 1
                changed = True
            elif FLOAT_FIX and (ct, dt) in (("float", "double"), ("double", "float")):
                # PowerPC's float registers hold doubles: a single passed where the definition reads a double is
                # that double (fn_80088624's fn_80087E80(f32) against f64 fn_80087E80(f64): cos read the float's
                # register as a double, its upper half stale: the spot lights' coefficients were noise)
                v = emit(f"{'fpext' if ct == 'float' else 'fptrunc'} {ct} {val} to {dt}")
                new_args.append(f"{dt} noundef {v}" if "noundef" in attrs else f"{dt} {v}")
                stats["float"] += 1
                changed = True
            elif ct == "i32" and dt in ("i64", "ptr") and i >= 4 and i < len(slots) and slots[i][0] == "int":
                v = ext_value("zext", "i32", val, "i64", emit)
                if dt == "ptr":
                    v = emit(f"inttoptr i64 {v} to ptr")
                new_args.append(f"{dt} noundef {v}" if "noundef" in attrs else f"{dt} {v}")
                stats["stack"] += 1
                changed = True
            else:
                new_args.append(a)
        new_ret = ret_t
        post = None
        if assign and ret_t in ("i16", "i32", "i64") and d_rt in SMALL and d_rext and INTW[ret_t] > INTW[d_rt]:
            new_ret = d_rt
            stats["result"] += 1
            changed = True
            post = (assign[:-3], ret_t, "zext" if d_rext == "zeroext" else "sext")
        elif FLOAT_FIX and assign and (ret_t, d_rt) in (("float", "double"), ("double", "float")):
            new_ret = d_rt
            stats["float"] += 1
            changed = True
            post = (assign[:-3], ret_t, "fptrunc" if ret_t == "float" else "fpext")
        if not changed:
            out_lines.append(line)
            continue
        types = [first_type(a) for a in new_args[:nfixed]]
        fnty = f"{new_ret} ({', '.join(types + (['...'] if varargs else []))})"
        keep = ret_attrs if new_ret == ret_t else [t for t in ret_attrs if t not in EXT and not t.startswith("range(")]
        attrs_txt = " ".join(keep)
        call_assign = assign
        if post:
            counter[0] += 1
            tmp = f"%winabi.{counter[0]}"
            call_assign = f"{tmp} = "
        out_lines.extend(new_pre_lines)
        out_lines.append(f"{indent}{call_assign or ''}{callkw}{attrs_txt + ' ' if attrs_txt else ''}{fnty} @{name}("
                         f"{', '.join(new_args)}){tail}")
        if post:
            dest, rt, kind = post
            if kind in ("fptrunc", "fpext"):
                out_lines.append(f"{indent}{dest} = {kind} {d_rt} {tmp} to {rt}")
            elif rt == "i16":
                counter[0] += 1
                w = f"%winabi.{counter[0]}"
                out_lines.append(f"{indent}{w} = {kind} {d_rt} {tmp} to i32")
                out_lines.append(f"{indent}{dest} = trunc i32 {w} to i16")
            elif rt == "i64":
                counter[0] += 1
                w = f"%winabi.{counter[0]}"
                out_lines.append(f"{indent}{w} = {kind} {d_rt} {tmp} to i32")
                out_lines.append(f"{indent}{dest} = zext i32 {w} to i64")
            else:
                out_lines.append(f"{indent}{dest} = {kind} {d_rt} {tmp} to i32")
    out_lines, ccs = apply_cc(out_lines, table, os.environ.get("WINABI_GAME") == "1", host_libc())
    open(out, "w").write("\n".join(out_lines))
    if verbose:
        print(f"winabi: SysV's convention: {ccs[0]} definitions and declarations, {ccs[1]} direct calls, "
              f"{ccs[2]} calls through a pointer", file=sys.stderr)
        print(f"winabi: {stats['narrow']} narrow arguments, {stats['stack']} stack arguments, {stats['result']} results, "
              f"{stats['order']} calls in SysV's register order, {stats['float']} floats and doubles converted",
              file=sys.stderr)


def cmd_audit(table_path, sigs):
    table = read_table(table_path)
    counts, where = {}, {}
    for p in sigs:
        local = read_sig(p)
        for name, (kind, rt, rext, ps) in local.items():
            if kind != "declare" or name not in table:
                continue
            d_rt, d_rext, d_ps, _ = table[name]
            slots = sysv_slots([t for t, _ in ps if t != "..."]) or []
            for i, (ct, ext) in enumerate(ps):
                if ct == "..." or i >= len(d_ps) or d_ps[i][0] == "...":
                    break
                dt = d_ps[i][0]
                k = None
                if ct in SMALL and dt in ("i16", "i32", "i64") and INTW[dt] > INTW[ct]:
                    k = "narrow"
                elif (ct, dt) in (("float", "double"), ("double", "float")):
                    k = "float"
                elif ct == "i32" and dt in ("i64", "ptr") and i >= 4 and i < len(slots) and slots[i][0] == "int":
                    k = "stack"
                if k:
                    counts[k] = counts.get(k, 0) + 1
                    where.setdefault(name, set()).add(f"{i}:{k}")
            fixed = [(t, e) for t, e in ps if t != "..."]
            if sysv_order([t + " %x" for t, _ in fixed], [e for _, e in fixed], d_ps):
                counts["order"] = counts.get("order", 0) + 1
                where.setdefault(name, set()).add("order")
            if rt in ("i16", "i32", "i64") and d_rt in SMALL and d_rext and INTW[rt] > INTW[d_rt]:
                counts["result"] = counts.get("result", 0) + 1
                where.setdefault(name, set()).add("result")
    for name in sorted(where):
        print(f"{name}\t{','.join(sorted(where[name]))}")
    print(f"winabi audit: {counts} declarations, {len(where)} functions", file=sys.stderr)


def main():
    cmd = sys.argv[1]
    if cmd == "sig":
        cmd_sig(sys.argv[2], sys.argv[3])
    elif cmd == "table":
        cmd_table(sys.argv[2], sys.argv[3:])
    elif cmd == "patch":
        cmd_patch(sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5], "-v" in sys.argv[6:])
    elif cmd == "audit":
        cmd_audit(sys.argv[2], sys.argv[3:])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
