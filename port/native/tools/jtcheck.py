# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""jtcheck.py TREE [-v] [FN...]: every switch of the generated tree's functions against retail's jump tables (dtk asm).

For each function of TREE/src whose retail asm dispatches through a jump table (lis rX, jumptable_..@ha .. bctr),
the C switches are walked in source order (labels belong to the innermost open switch) and each table is matched to
the next switch whose label range is the table's size. Compared: the label groups (labels sharing one body) against
the table's targets (states sharing one address), the non-default ones, in source order against address order.
Says per table: ok, ORDER (the same groups in another order), LABELS (the groups differ) or NOMATCH (no switch
of that range: the decomp's labels are not retail's states).

Why: a matching unit links retail's own jump table (units.json "pool"), so the decomp's case labels are never checked
by matching; natively the C's labels are the dispatch. Fix a LABELS/ORDER/NOMATCH with tools/jtrows.py's rows.
Known harmless (2026-11-15): GXGetTexBufferSize, __GetImageTileCount, GXSetGPMetric (enum names this parser does
not resolve), GXSetTexCoordGen2 (its texcoord cases are no-op bodies retail merges)."""
import re, sys
from pathlib import Path

import os
SPLIT = Path(os.environ.get("SPLIT", os.path.expanduser("~/build/fzgx-native-split-d81aab3f0"))) / "build/GFZE01"
DECOMP = Path(os.environ.get("DECOMP", os.path.expanduser("~/build/fzgx-native-src-d81aab3f0")))
VERBOSE = "-v" in sys.argv
ONLY = set(a for a in sys.argv[2:] if a not in ("-v", "--gate"))

# retail: every jump table's targets, and every function's tables in address order
tables = {}
for f in list(SPLIT.glob("asm/**/*.s")) + list(SPLIT.glob("*/asm/**/*.s")):
    t = f.read_text(errors="replace")
    if ".obj jumptable" not in t:
        continue
    for m in re.finditer(r"\.obj (jumptable_\w+), \w+\n(.*?)\.endobj", t, re.S):
        tg = []
        for x in re.findall(r"\.4byte (\w+)(?:\+0x([0-9A-Fa-f]+))?", m.group(2)):
            tg.append((x[0], int(x[1] or "0", 16)))
        # the split of a unit of several functions writes `.rel FN, .L_ADDR` (ADDR in the section): made
        # relative to FN's start below, once the functions' assembly is read
        for x in re.findall(r"\.rel (\w+), \.L_([0-9A-Fa-f]+)", m.group(2)):
            tg.append((x[0], -int(x[1], 16) - 1))
        tables[m.group(1)] = tg

# every function's assembly, `.fn NAME` to `.endfn NAME` (a split file holds one decomp unit: since the decomp's
# pin d81aab3f0 a unit may hold many functions, e.g. sel.rel's fn_10_0.s holds fn_10_0 .. fn_10_CFDC)
asm_of = {}
for f in list(SPLIT.glob("asm/**/*.s")) + list(SPLIT.glob("*/asm/**/*.s")):
    t = f.read_text(errors="replace")
    if ".fn " not in t:
        continue
    for m in re.finditer(r"^\.fn (\w+), \w+\n(.*?)^\.endfn \1$", t, re.S | re.M):
        asm_of.setdefault(m.group(1), m.group(0))

def _start(fn):
    mm = re.search(r"^/\* ([0-9A-Fa-f]{8}) ", asm_of.get(fn, ""), re.M)
    return int(mm.group(1), 16) if mm else None

for _k, _tg in tables.items():
    if any(off < 0 for _, off in _tg):
        tables[_k] = [(s, (-off - 1) - (_start(s) or 0)) if off < 0 else (s, off) for s, off in _tg]

def asm_tables(fn):
    t = asm_of.get(fn)
    if not t:
        return None
    mm = re.search(r"^/\* ([0-9A-Fa-f]{8}) ", t, re.M)
    if not mm:
        return None
    base = int(mm.group(1), 16)
    out = []
    lines = t.split("\n")
    for i, l in enumerate(lines):
        if not re.search(r"\tbctr\s*$", l):
            continue
        m = None
        for j in range(i - 1, max(0, i - 40), -1):
            m = re.search(r"(jumptable_\w+)@l", lines[j])
            if m:
                break
        if not m:
            continue
        # the bound and default: the cmplwi/bgt just before
        bound = dflt = None
        K = 0
        for j in range(i - 1, max(0, i - 24), -1):
            mb = re.search(r"bgt \.L_([0-9A-Fa-f]+)", lines[j])
            if mb and dflt is None:
                dflt = int(mb.group(1), 16) - base
            mc = re.search(r"cmplwi (r\d+), (0x[0-9a-fA-F]+|\d+)", lines[j])
            if mc:
                bound = int(mc.group(2), 0)
                reg = mc.group(1)
                for q in range(j - 1, max(0, j - 6), -1):
                    ma = re.search(r"(?:addi|subi) " + reg + r", r\d+, (-?0x[0-9a-fA-F]+|-?\d+)\s*$", lines[q])
                    if ma:
                        v = int(ma.group(1), 0)
                        K = -v if "addi" in lines[q] else v
                        break
                    if re.search(r"\s" + reg + r",", lines[q]):
                        break
                break
        out.append((m.group(1), bound, dflt, K))
    return out

# C: the switches of a function's text, in source order, with their label groups
TOK = re.compile(r"/\*.*?\*/|//[^\n]*|'(?:\\.|[^'])'|\"(?:\\.|[^\"])*\"|\bswitch\b|\bcase\b|\bdefault\b|[{}();:?]|[^\s{}();:?]+", re.S)

ENUM = {}
def _enums(texts, ENUM):
    for raw in texts:
        src = re.sub(r"/\*.*?\*/|//[^\n]*", "", raw, flags=re.S)
        for m in re.finditer(r"\benum\b[^{;]*\{([^}]*)\}", src):
            v = -1
            for item in m.group(1).split(","):
                item = item.strip()
                if not item:
                    continue
                if "=" in item:
                    nm, ex = item.split("=", 1)
                    nm = nm.strip()
                    try:
                        v = int(eval(re.sub(r"\b([A-Za-z_]\w*)\b", lambda q: str(ENUM.get(q.group(1), q.group(1))), re.sub(r"(?<=[0-9A-Fa-f])[uUlL]+\b", "", ex)), {"__builtins__": {}}, {}))
                    except Exception:
                        v = None
                else:
                    nm = item
                    v = None if v is None else v + 1
                if v is not None and re.match(r"^[A-Za-z_]\w*$", nm):
                    ENUM.setdefault(nm, v)
_enums([h.read_text(errors='replace') for h in (DECOMP / 'include').rglob('*.h')], ENUM)

def cval(s):
    s = s.strip()
    s = re.sub(r"'(\\?.)'", lambda m: str(ord(m.group(1)[-1]) if len(m.group(1)) == 1 else {"n": 10, "0": 0, "t": 9, "'": 39, '"': 34, "\\": 92}.get(m.group(1)[1], -9999)), s)
    s = re.sub(r"\(\s*(?:u|s)(?:8|16|32)\s*\)|\(\s*(?:unsigned\s+)?int\s*\)", "", s)
    s = re.sub(r"(?<=[0-9A-Fa-f])[uUlL]+\b", "", s)
    s = re.sub(r"\b([A-Za-z_]\w*)\b", lambda q: str(ENUM.get(q.group(1), q.group(1))), s)
    try:
        return int(eval(s, {"__builtins__": {}}, {}))
    except Exception:
        return s

def switches(text):
    toks = [m.group(0) for m in TOK.finditer(text) if not m.group(0).startswith(("/*", "//"))]
    sw = []          # every switch: {"groups": [[labels]], "last": index of last token of a label}
    stack = []       # (switch index, brace depth of its body)
    depth = 0
    pending = False  # a switch's head seen, its body's { next
    paren = 0
    i = 0
    while i < len(toks):
        k = toks[i]
        if k == "switch":
            # skip the parenthesised head
            j = i + 1
            d = 0
            while j < len(toks):
                if toks[j] == "(":
                    d += 1
                elif toks[j] == ")":
                    d -= 1
                    if d == 0:
                        break
                j += 1
            sw.append({"groups": [], "open": None, "at": len(sw), "start": [], "end": []})
            pending = True
            i = j + 1
            continue
        if k == "{":
            depth += 1
            if pending:
                stack.append((len(sw) - 1, depth))
                pending = False
        elif k == "}":
            if stack and stack[-1][1] == depth:
                s = sw[stack[-1][0]]
                if s["start"] and len(s["end"]) < len(s["start"]):
                    s["end"].append(i)
                stack.pop()
            depth -= 1
        elif k in ("case", "default") and stack:
            s = sw[stack[-1][0]]
            if k == "default":
                lab = "default"
                j = i + 1
            else:
                j = i + 1
                e = []
                q = 0
                while j < len(toks) and not (toks[j] == ":" and q == 0):
                    if toks[j] == "?":
                        q += 1
                    elif toks[j] == ":":
                        q -= 1
                    e.append(toks[j])
                    j += 1
                lab = cval(" ".join(e))
            # labels in a row (nothing between them) share a body
            if s["open"] is not None and s["open"] == i - 1:
                s["groups"][-1].append(lab)
                s["start"][-1] = j + 1
            else:
                if s["start"] and len(s["end"]) < len(s["start"]):
                    s["end"].append(i)
                s["groups"].append([lab])
                s["start"].append(j + 1)
            s["open"] = j
            i = j + 1
            continue
        elif pending and k == ";":
            pending = False
        i += 1
    for s in sw:
        s["empty"] = [all(x in ("break", ";", "{", "}") for x in toks[a:b]) for a, b in zip(s["start"], s["end"])]
    return sw

def compare(sw, tg, n, K, dflt, rg):
    groups = sw["groups"]
    empty = sw["empty"]
    ident = {}
    for gi, g in enumerate(groups):
        e = empty[gi] if gi < len(empty) else False
        for l in g:
            if l != "default":
                ident[l - K] = "END" if e else gi
    dg = [gi for gi, g in enumerate(groups) if "default" in g]
    did = ("END" if (empty[dg[0]] if dg[0] < len(empty) else False) else "D") if dg else "END"
    for gi in dg:
        for l in groups[gi]:
            if l != "default":
                ident[l - K] = did
    addr = {st: off for st, (_, off) in enumerate(tg)}
    fwd, back = {}, {}
    for st in range(n):
        c = ident.get(st, did)
        fwd.setdefault(c, set()).add(addr[st])
        back.setdefault(addr[st], set()).add(c)
    split = [(c, sorted(st for st in range(n) if ident.get(st, did) == c)) for c, a in fwd.items() if len(a) > 1]
    merge = [sorted(st for st in range(n) if addr[st] == a) for a, cs in back.items() if len(cs) > 1]
    firsts = [min(fwd[gi]) for gi in range(len(groups)) if gi in fwd]
    order = firsts != sorted(firsts)
    cg = [(sorted(l - K for l in g), "e" if (empty[gi] if gi < len(empty) else 0) else "") for gi, g in enumerate(groups) if "default" not in g]
    detail = "(+%d) C %s\n    retail %s" % (K, cg, rg)
    if split or merge:
        return ("LABELS", detail + "\n    C bodies over several retail places: %s\n    retail places of several C bodies: %s" % (split, merge))
    elif order:
        return ("ORDER", detail)
    else:
        return ("ok", "")

def check(fn, text, body=None):
    at = asm_tables(fn)
    if not at:
        return []
    global ENUM
    keep = ENUM
    ENUM = dict(keep)
    _enums([text], ENUM)
    sws = switches(text if body is None else body)
    ENUM = keep
    res = []
    k = 0
    used = set()
    for name, bound, dflt, K in at:
        tg = tables.get(name)
        if tg is None or bound is None:
            res.append((fn, name, "UNREAD", ""))
            continue
        n = bound + 1
        tg = tg[:n]
        # retail groups: states by address, the default's apart
        by = {}
        for st, (_, off) in enumerate(tg):
            by.setdefault(off, []).append(st)
        rg = [by[o] for o in sorted(by) if o != dflt]
        cands = []
        for j in [x for x in range(k, len(sws)) if x not in used] + [x for x in range(k) if x not in used]:
            labs = [l for g in sws[j]["groups"] for l in g if l != "default"]
            if labs and all(isinstance(l, int) for l in labs) and max(labs) - K == n - 1 and min(labs) - K >= 0:
                cands.append(j)
        if not cands:
            again = [(j, compare(sws[j], tg, n, K, dflt, rg)) for j in sorted(used)]
            again = [x for x in again if x[1][0] == "ok"]
            if again:
                res.append((fn, name, "ok", "switch #%d again (inline)" % again[0][0]))
                continue
            res.append((fn, name, "NOMATCH", "retail %d states, groups %s; C switches %s" % (
                n, rg, [[g for g in s["groups"]] for s in sws[k:]][:6])))
            continue
        cands = [j for j in cands if all(isinstance(l, int) for g in sws[j]['groups'] for l in g if l != 'default')]
        tried = [(j, compare(sws[j], tg, n, K, dflt, rg)) for j in cands]
        good = [x for x in tried if x[1][0] == "ok"]
        if not good:
            again = [(j, compare(sws[j], tg, n, K, dflt, rg)) for j in sorted(used)
                     if sws[j]['groups'] and all(isinstance(l, int) for g in sws[j]['groups'] for l in g if l != 'default')]
            good = [x for x in again if x[1][0] == 'ok']
        match, (st, detail) = (good or tried)[0]
        used.add(match)
        k = match + 1
        res.append((fn, name, st, ("switch #%d " % match) + detail))
    return res

DEF = re.compile(r"^(?!(?:if|for|while|return|switch|else|do|case|typedef|extern|static\s+inline)\b)[A-Za-z_][\w \t\*]*?\b([A-Za-z_]\w*)\s*\(", re.M)

def bodies(text):
    """(function, its definition's text) for every function defined at the top level of text that has retail asm,
    the body found by its braces (comments and literals skipped)."""
    out = []
    for m in DEF.finditer(text):
        fn = m.group(1)
        if fn not in asm_of:
            continue
        depth = 0
        for t in TOK.finditer(text, m.end()):
            k = t.group(0)
            if k == ";" and depth == 0:
                break               # a prototype over several lines
            if k == "{":
                depth += 1
            elif k == "}":
                depth -= 1
                if depth == 0:
                    out.append((fn, text[m.start():t.end()]))
                    break
    return out

# --gate (build-fast.sh, after the generator): exit 1 on any table that is not ok, but these, each looked at:
KNOWN = {
    # the parser's, not the C's (2026-11-15): enum names it does not resolve, texcoord no-op bodies retail merges
    ("GXGetTexBufferSize", "jumptable_8012B140"), ("__GetImageTileCount", "jumptable_8012B234"),
    ("GXSetGPMetric", "jumptable_8012B400"), ("GXSetTexCoordGen2", "jumptable_8012AF60"),
    # (2026-11-22, pin d81aab3f0) the parser's too: getTiming's labels are VI_TVMODE_* (enum values made of other
    # enums, not evaluated here), in the order of retail's 14 places (NTSC 0/1, PAL 4/5, EURGB60 20/21, MPAL 8/9, ...);
    # fn_17_50F0 / fn_17_58E0 (interview.rel): the C's ten bodies are retail's ten states one to one (the bound's
    # offset is not read)
    ("getTiming", "jumptable_801243BC"), ("fn_17_50F0", "jumptable_17_data_6419C"),
    ("fn_17_58E0", "jumptable_17_data_64300"),
    # (2026-11-22) movie_module's outer `switch (state)`: the C's 7 labels are retail's 7 states; retail only merges
    # 0, 5 and 6 into the end because the C's case 5 / case 6 bodies, `state = handle->playback_state`, reload the
    # value `state` already holds. A merge of equal bodies, no state goes elsewhere. The decomp's text is the
    # matching one: `case 0: case 5: case 6: break;` (or 5/6 merged) makes mwcc 1.3.2 drop the jump table
    # (.text 608 -> 624 bytes, no .data). This parser pairs the table with another switch of the unit
    # (sfply_StatStby's), and jtrows.py with sfply_IsTermAll's, whose `case 0` it would make 4: no row
    ("fn_12_2C9C4", "jumptable_12_data_CF0"),
}
GATE = "--gate" in sys.argv

def main():
    TREE = Path(sys.argv[1])
    if GATE:
        # the split must be of the tree's decomp commit (a table's place is the commit's)
        import json
        pin = json.loads((TREE / "PIN.json").read_text()).get("decomp_commit", "") if (TREE / "PIN.json").exists() else ""
        sc = SPLIT.parent.parent / "DECOMP_COMMIT"
        have = sc.read_text().strip() if sc.exists() else ""
        if not pin or pin != have:
            print("jtcheck: FAIL: the tree is of decomp %s, the split (%s) of %s" % (pin[:8] or "?", SPLIT, have[:8] or "?"))
            sys.exit(1)
    allres = []
    for f in sorted(TREE.glob("src/**/*.c")):
        text = f.read_text(errors="replace")
        # a unit may hold several functions (the decomp's units of consecutive blocks, since its pin d81aab3f0):
        # each function defined here is checked on its own body
        bs = bodies(text)
        if len(bs) <= 1:
            bs = [(f.stem, None)]    # one function: the whole text (its static helpers MWCC inlines are switches too)
        else:
            # each function with the unit's head and what stands between the function before it and itself (the
            # static helpers MWCC inlines into it are written just before it)
            head = text[:text.find(bs[0][1])]
            out, prev = [], len(head)
            for fn, body in bs:
                at = text.find(body, prev)
                out.append((fn, head + text[prev:at + len(body)]))
                prev = at + len(body)
            bs = out
        for fn, body in bs:
            if ONLY and fn not in ONLY:
                continue
            res = check(fn, text, body)
            if body is not None and any(r[2] == "NOMATCH" for r in res):
                # a table of a function of the same unit MWCC inlined here (fn_1_A1364 holds fn_1_A116C's switch):
                # the whole unit's switches
                whole = check(fn, text, None)
                if all(r[2] == "ok" for r in whole):
                    res = [(f, n, s, "the unit's switches (inlined)") for f, n, s, _ in whole]
            allres += res
    from collections import Counter
    print(Counter(r[2] for r in allres))
    for r in allres:
        if r[2] != "ok" or VERBOSE:
            print("%s %s %s\n    %s" % r)
    if GATE:
        bad = [r for r in allres if r[2] != "ok" and (r[0], r[1]) not in KNOWN]
        if bad or not allres:
            print("jtcheck: FAIL: %d tables differ from retail's: %s (natively the C's case labels are the dispatch; "
                  "a newer decomp pin or a tools/jtrows.py row)" % (len(bad), ", ".join("%s %s" % r[:3:2] for r in bad)))
            sys.exit(1)
        print("jtcheck: PASS: %d tables, %d known (KNOWN)" % (len(allres), sum(1 for r in allres if r[2] != "ok")))


if __name__ == '__main__':
    main()
