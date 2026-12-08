#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""THE HANDLERS' TABLE, DERIVED FROM THE CODE (render1 step 10 (3a)).

Every caller of the draw entry points (GXBegin fn_8003462C, the list call fn_80078344) is listed mechanically from the
generated tree (each function definition, several where a file holds more), and each one gets its RUN-TIME AXES: the draw states its own code, or the code up its
call paths (to the first function on each path that sets that state, at most DEPTH levels), sets from values (not constants) or from more than one constant. A caller with none is named
"no run-time axes". The table is written as a C++ include the renderer compiles in (lib/fzr/handlers_table.inc); a caller
met at run time that is not in it is told by the renderer's loud line with "(NOT IN TABLE)".

usage: handlers-census.py GEN_TREE_SRC OUT_INC      (GEN_TREE_SRC: a build's fb-win/gen/tree/src)
The axes (bit: name: the setters, the game's wrapper and the SDK's own; the argument read, None = every argument):
"""
import os
import re
import sys

ENTRIES = ("fn_8003462C", "fn_80078344")
LIST_CALL = ENTRIES[1]  # (render1-vk155) the list call: the baked models' lists (lib/fzr/disc_walk.cpp walks their files)
DEPTH = 8  # the call levels walked up for a state the caller does not set itself
AXES = [  # (name, {setter: argument indices, None = every argument})
    ("dst alpha", {"fn_80037D40": None}),                                   # GXSetDstAlpha (constants only: never expanded)
    ("z", {"fn_80074918": None, "fn_80037BC0": None}),                       # GXSetZMode (compare, func, write)
    ("cull", {"fn_80072864": (0,), "fn_80034890": (0,)}),                    # GXSetCullMode
    ("blend", {"fn_800728A8": None, "fn_80037B14": None}),                   # GXSetBlendMode (type, src, dst, op)
    ("colour write", {"fn_80072B28": (0,), "fn_80037B68": (0,)}),            # GXSetColorUpdate (the game's cache, the SDK's)
    ("alpha write", {"fn_80072B7C": (0,), "fn_80037B94": (0,)}),             # GXSetAlphaUpdate (kept apart from the colour's)
    ("texture-matrix slots", {"fn_800745A4": (0, 3), "GXSetTexCoordGen2": (0, 3)}),  # (the tcg SLOT with its matrix; GXLoadTexMtxImm
                                                                             # loads a matrix's values: no key changes)
    ("alpha compare", {"GXSetAlphaCompare": None}),                          # the program's refs: the scene's alpha cut
]
COURSE_LOOP = "fn_1_9BBE4"  # (the course loop: its placements draw with destination alpha 255 or 128, list_rule.hpp Place / k_twins)
MENU_GX = 0x7F000001  # (the host's menu drawer's constant caller id: gfx_fzr_imm.c gfx_fzr_imm_caller_once)


def name_of_text(n):
    return "menu_gx" if n == MENU_GX else f"fn_{n:08X}" if n >= 0x80000000 else f"fn_{n >> 24}_{n & 0xFFFFFF:X}"


def name_of(row):
    m, off = row
    return (m << 24 | off) if m else off


SETTERS = {s: (bit, arg) for bit, (_, ss) in enumerate(AXES) for s, arg in ss.items()}
DEF = re.compile(r"^(?:static\s+|inline\s+)*[A-Za-z_][\w \t\*]*?\b([A-Za-z_]\w*)\s*\([^;{}]*\)\s*\{", re.M)
KEYWORDS = {"if", "for", "while", "switch", "return", "sizeof", "do", "else"}
CALL = re.compile(r"\b([A-Za-z_]\w*)\(")
CONST = re.compile(r"^\(*\s*(?:\((?:u8|u16|u32|s8|s16|s32|int|unsigned)\)\s*)?-?(?:0x[0-9a-fA-F]+|\d+)[uUlL]*\s*\)*$|^[A-Z][A-Z0-9_]*$")


def body(src):
    """the text without extern lines and comments (a declaration is not a call)"""
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
    return "\n".join(l for l in src.split("\n") if not l.lstrip().startswith("extern "))


def args_at(text, i):
    """the top-level arguments of the call whose '(' is at text[i]"""
    depth, cur, out = 0, [], []
    for c in text[i:]:
        if c == "(":
            depth += 1
            if depth == 1:
                continue
        elif c == ")":
            depth -= 1
            if depth == 0:
                out.append("".join(cur).strip())
                return out
        elif c == "," and depth == 1:
            out.append("".join(cur).strip()), cur.clear()
            continue
        cur.append(c)
    return out


# (render1-vk155) THE HOST's SETTERS IN THE TREE: a site row's call that sets an axis to a constant on a condition of the host's (the
# axis's values: the constant, or None for "left as it was"): the hidden HUD's span (gfx/gfx_frame.c gfx_hud_layer_begin, the
# gfx-sites.tsv rows over the face board, the viewport banners, the message layer and the font queue) turns the colour and alpha
# writes off while the HUD is hidden, and leaves them otherwise: BOTH AT ONCE (combos_of takes the two axes of one host span as one
# pair: off / off, or as they were)
HOST_SETTERS = {"gfx_hud_layer_begin": {4: {("0",), (None,)}, 5: {("0",), (None,)}}}
HOST_FNS = set()  # (the functions whose text calls a HOST_SETTERS name: main's uses_of fills it)


def setter_uses(text):
    """{axis bit: set of argument tuples, None in place of a run-time value}"""
    uses = {}
    for m in CALL.finditer(text):
        for bit, ts in HOST_SETTERS.get(m.group(1), {}).items():
            uses.setdefault(bit, set()).update(ts)
        s = SETTERS.get(m.group(1))
        if s is None:
            continue
        bit, arg = s
        a = args_at(text, m.end() - 1)
        a = a if arg is None else [a[i] if i < len(a) else "" for i in arg]
        uses.setdefault(bit, set()).add(tuple(x if CONST.match(x) else None for x in a))
    return uses


CAST = re.compile(r"\((?:u8|u16|u32|s8|s16|s32|int|unsigned|GX\w+)\)")


def num(x):
    """an argument's constant value (casts, parentheses and suffixes taken off), None for a run-time value"""
    if x is None:
        return None
    t = CAST.sub("", x).replace("(", "").replace(")", "").strip().rstrip("uUlL")
    try:
        return int(t, 0)
    except ValueError:
        return None


def path_combos(c, callers_of, uses_of):
    """the state combos each call path up from c sets: per path, each axis's argument tuples at the first function on it that sets
    that axis (c itself first), walked up to every axis set or DEPTH levels; and whether the course loop is on any path"""
    out = set()
    seen, front, placed = {c}, set(callers_of.get(c, ())), False  # (the course loop among its callers, at most DEPTH levels up)
    for _ in range(DEPTH):
        placed = placed or COURSE_LOOP in front
        seen |= front
        front = {u for n in front for u in callers_of.get(n, ())} - seen

    def go(n, got, depth, seen):
        u = uses_of(n)
        got = dict(got)
        for b in range(len(AXES)):
            if b not in got and b in u:
                got[b] = (n, frozenset(tuple(num(v) for v in t) for t in u[b]))  # (render1-vk155: with the function that set it)
        ups = callers_of.get(n, set()) - seen - {"sim_fntab"}
        if len(got) == len(AXES) or depth >= DEPTH or not ups:
            out.add(tuple(sorted(got.items())))
            return
        for p in sorted(ups):
            go(p, got, depth + 1, seen | {p})
    go(c, {}, 0, {c})
    return out, placed


# THE COMBO ROW's FIELDS (lib/fzr/handlers.hpp Combo; -1: the key's own value): z compare, z func, z write, cull, blend type,
# src, dst, op, colour write, alpha write, the 8 tcg slots' matrices, alpha compare comp0, ref0, op, comp1, ref1
NF = 4 + 4 + 2 + 8 + 5


def combos_of(paths, mask):
    """each path's combos over the caller's run-time axes (mask): the product of its axes' tuples, each a row of NF fields"""
    rows = set()
    for p in paths:
        axes = []  # (per axis of the mask the path sets: the list of field assignments it may take)
        by = dict(p)
        # (render1-vk155) the colour and alpha writes set by one host span (HOST_FNS): one pair, both off or both as they were
        joint = 4 in by and 5 in by and by[4][0] == by[5][0] and by[4][0] in HOST_FNS and mask >> 4 & 1 and mask >> 5 & 1
        if joint:
            axes.append([((8, 0), (9, 0)), ()])
        for b, (_, ts) in p:
            if not mask >> b & 1 or b == 0 or (joint and b in (4, 5)):
                continue
            alts = []
            if b == 6:  # (texture-matrix slots: each slot its own axis, its matrices the alternatives)
                by = {}
                for slot, mtx in ts:
                    if slot is not None and 0 <= slot < 8 and mtx is not None:
                        by.setdefault(slot, set()).add(mtx)
                for slot, ms in sorted(by.items()):
                    axes.append([((10 + slot, m),) for m in sorted(ms)])
                continue
            at = {1: 0, 2: 3, 3: 4, 4: 8, 5: 9, 7: 18}[b]
            for t in ts:
                alts.append(tuple((at + i, v) for i, v in enumerate(t) if v is not None))
            axes.append(sorted(set(alts)))
        combo = [()]
        for alts in axes:
            combo = [c + a for c in combo for a in alts]
        for c in combo:
            r = [-1] * NF
            for i, v in c:
                r[i] = v
            rows.add(tuple(r))
    rows.discard(tuple([-1] * NF))
    return sorted(rows)


def varies(tuples):
    return len(tuples) > 1 or any(None in t for t in tuples)


def main():
    root, out = sys.argv[1], sys.argv[2]
    files = {}
    for d, _, fs in os.walk(root):
        for f in fs:
            if f.endswith(".c"):
                files.setdefault(f[:-2], os.path.join(d, f))
    text = {}  # (a file may hold more than one function: each definition's text up to the next one)
    def_file = {}  # (render1-s10l) each definition's file (a static helper is named by its file's table functions)
    for n, p in files.items():
        t = body(open(p, encoding="utf-8", errors="replace").read())
        defs = [m for m in DEF.finditer(t) if m.group(1) not in KEYWORDS]
        if not defs:
            text[n] = t
            def_file[n] = n
        for i, m in enumerate(defs):
            text[m.group(1)] = t[m.start():defs[i + 1].start() if i + 1 < len(defs) else len(t)]
            def_file[m.group(1)] = n
    calls = {n: set(CALL.findall(t)) - {n} for n, t in text.items()}
    callers_of = {}
    for n, cs in calls.items():
        for c in cs:
            callers_of.setdefault(c, set()).add(n)
    rows = {}  # the generated function table: name -> (module, offset)
    tab = text.get("sim_fntab", open(os.path.join(root, "portable", "sim_fntab.c")).read())
    for m, off, n in re.findall(r"\{(\d+), 0x([0-9A-Fa-f]+)u, \(sim_fn_any\)(\w+)\}", tab):
        rows[n] = (int(m), int(off, 16))
    cache = {}

    def uses_of(n):
        if n not in cache:
            cache[n] = setter_uses(text[n]) if n in text else {}
            if n in text and any(h + "(" in text[n] for h in HOST_SETTERS):
                HOST_FNS.add(n)
        return cache[n]

    found = sorted({c for e in ENTRIES for c in callers_of.get(e, ())} - {"sim_fntab"})
    merged, noAxes, noRow = {}, 0, []  # (table name -> [mask, from-above mask, labels, combos, placed])
    listCallers = set()  # (render1-vk155) the table names of the list call's callers: the baked models' draws (the walk's)

    def put(name, mask, up, label, combos=(), placed=False):
        r = merged.setdefault(name, [0, 0, [], set(), False])
        r[0] |= mask
        r[1] |= up
        r[2].append(label)
        r[3] |= set(combos)
        r[4] = r[4] or placed
    for c in found:
        own = setter_uses(text[c])
        mask, up = 0, 0
        for bit in range(len(AXES)):
            if bit in own:
                mask |= (1 << bit) if varies(own[bit]) else 0
                continue
            above = set()  # (the state this caller does not set itself comes from its callers: up each call path to the
            seen, front = {c}, set(callers_of.get(c, ()))  # first one that sets it, at most DEPTH levels)
            for _ in range(DEPTH):
                nxt = set()
                for u in front - seen:
                    seen.add(u)
                    got = uses_of(u).get(bit)
                    if got:
                        above |= got
                    else:
                        nxt |= callers_of.get(u, set())
                front = nxt
            if varies(above):
                mask |= 1 << bit
                up |= 1 << bit
        entry = [e for e in ENTRIES if e in calls[c]]
        paths, placed = path_combos(c, callers_of, uses_of)
        combos = combos_of(paths, mask)
        noAxes += mask == 0
        axes = ", ".join(AXES[b][0] + (" (from above)" if up >> b & 1 else "") for b in range(len(AXES)) if mask >> b & 1)
        if c in rows:
            put(name_of(rows[c]), mask, up, f"{c} ({'/'.join(entry)}): {axes or 'no run-time axes'}", combos, placed)
            if LIST_CALL in entry:
                listCallers.add(name_of(rows[c]))
            continue
        # (render1-s10l, main's ruling (c)) a static helper has no function-table row: at run time a return address inside it is
        # named by a table function of its own file (sim_fn_guest_at: the nearest one below it), so it gets a row under EVERY
        # table function of its enclosing file, named "X (static in F.c)"
        noRow.append(c)
        f = def_file.get(c)
        hosts = sorted(t for t in rows if def_file.get(t) == f)
        if not hosts:
            raise SystemExit(f"handlers-census: the static helper {c} has no table function in its file {f}.c")
        for t in hosts:
            put(name_of(rows[t]), mask, up, f"{c} (static in {f}.c) ({'/'.join(entry)}): {axes or 'no run-time axes'}", combos, placed)
            if LIST_CALL in entry:
                listCallers.add(name_of(rows[t]))
    # (render1-s10l, main's ruling (b)) the host's own drawer: menu/menu_gx.c tells this constant caller before its GXBegin
    # (gfx_fzr_imm_caller_once): a host address below the generated code names only the app stub it called through
    put(MENU_GX, 0, 0, "menu_gx (menu/menu_gx.c, the host's menu drawer): no run-time axes")
    names = sorted(merged)
    lines, combo_lines = [], []
    for n in names:
        m, u, ls, cs, placed = merged[n]
        lines.append(f"    {{0x{n:08x}u, 0x{m:02x}u, 0x{u:02x}u, {int(placed)}u, {len(combo_lines)}u, {len(cs)}u}},  // " + "; ".join(ls))
        combo_lines += [f"    {{{', '.join(str(v) for v in c)}}},  // {name_of_text(n)}" for c in sorted(cs)]
    with open(out, "w") as f:
        f.write("// GENERATED by port/native/app/tools/handlers-census.py from the generated tree: never edited by hand.\n")
        f.write(f"// callers found {len(found)} + the host's menu_gx / in table {len(found) + 1} / no run-time axes {noAxes + 1} (static helpers, "
                f"rows under their file's table functions: {len(noRow)}); table rows {len(lines)}; combo rows {len(combo_lines)}\n")
        f.write("// axes: " + "; ".join(f"bit {b} {a[0]}" for b, a in enumerate(AXES)) + "\n")
        f.write("// a row: name, axes, axes from above, placed by the course loop, first combo, combo count (handlers.hpp Row)\n")
        f.write(f"#define FZR_HANDLERS_FOUND {len(found) + 1}u\n#define FZR_HANDLERS_NO_AXES {noAxes + 1}u\n"
                f"#define FZR_HANDLERS_ROWS {len(lines)}u\n#define FZR_HANDLERS_MENU_GX 0x{MENU_GX:08x}u\n"
                f"#define FZR_HANDLERS_COMBOS {len(combo_lines)}u\n")
        f.write(f"// (render1-vk155) the list call {LIST_CALL}'s callers (the baked models' draws: the disc walk tells their run-time write axes)\n"
                f"#define FZR_HANDLERS_LIST_CALLERS {', '.join(f'0x{n:08x}u' for n in sorted(listCallers))}\n")
        f.write("\n".join(lines) + "\n")
    with open(out.replace("handlers_table.inc", "handlers_combos.inc"), "w") as f:
        f.write("// GENERATED by port/native/app/tools/handlers-census.py from the generated tree: never edited by hand.\n")
        f.write("// each caller's per-path state combos over its run-time axes (handlers.hpp Combo; -1 the key's own): z compare, func, write;\n"
                "// cull; blend type, src, dst, op; colour write; alpha write; tcg slots 0-7's matrices; alpha compare comp0, ref0, op, comp1, ref1\n")
        f.write("\n".join(combo_lines) + ("\n" if combo_lines else ""))
    print(f"handlers-census: callers found {len(found)} + menu_gx / table rows {len(lines)} / no run-time axes {noAxes + 1}; "
          f"static helpers {len(noRow)}: {' '.join(noRow[:8])}; combo rows {len(combo_lines)}")


if __name__ == "__main__":
    main()
