# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""jtrows.py FN TU REL TABLE [TABLE..] (run in the decomp's src/, TU relative to it, REL the row's file): site-overrides rows that give FN's switches retail's case labels.

FN's unit text (TU, the decomp's translation unit, units.unit_text) is parsed; each named jump table is paired with
its switch the way jtcheck.py pairs them (the switch of that label range whose bodies, in source order, are
retail's places in address order once relabelled). Body k of the switch (the non-empty, non-default ones in source
order) takes the states retail sends to place k (the places in address order, the default's apart); a run of labels
with an empty body (break only) loses its labels (retail sends those states to the default or past the switch).
Each row's find is the label run with enough following lines to be unique in the text as the rows before left it,
so no row matches what an earlier row wrote. The rows are applied in order and the result checked again."""
import os, re, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "portable"))
import jtcheck as J
import units

C = "d81aab3f063650739782177d2049c3b64185da5a"
fn, tu, rel = sys.argv[1:4]
want_tables = sys.argv[4:]
_raw = Path(tu).read_text(errors="replace")
text0 = units.parse(_raw).unit_text(fn) or _raw

TOKP = J.TOK


def switches_pos(text):
    """switches with their label runs: [{"runs": [{"labels", "a", "b", "empty", "default"}]}] in source order"""
    toks = [(m.group(0), m.start(), m.end()) for m in TOKP.finditer(text) if not m.group(0).startswith(("/*", "//"))]
    sw, stack, depth, pending = [], [], 0, False
    i = 0
    while i < len(toks):
        k = toks[i][0]
        if k == "switch":
            j, d = i + 1, 0
            while j < len(toks):
                if toks[j][0] == "(":
                    d += 1
                elif toks[j][0] == ")":
                    d -= 1
                    if d == 0:
                        break
                j += 1
            sw.append({"runs": [], "open": None})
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
                if s["runs"] and "bend" not in s["runs"][-1]:
                    s["runs"][-1]["bend"] = i
                stack.pop()
            depth -= 1
        elif k in ("case", "default") and stack:
            s = sw[stack[-1][0]]
            j = i + 1
            if k == "default":
                lab = "default"
            else:
                e, q = [], 0
                while j < len(toks) and not (toks[j][0] == ":" and q == 0):
                    if toks[j][0] == "?":
                        q += 1
                    elif toks[j][0] == ":":
                        q -= 1
                    e.append(toks[j][0])
                    j += 1
                lab = J.cval(" ".join(e))
            if s["open"] is not None and s["open"] == i - 1:
                r = s["runs"][-1]
                r["labels"].append(lab)
                r["b"] = toks[j][2]
                r["bstart"] = j + 1
            else:
                if s["runs"] and "bend" not in s["runs"][-1]:
                    s["runs"][-1]["bend"] = i
                s["runs"].append({"labels": [lab], "a": toks[i][1], "b": toks[j][2], "bstart": j + 1,
                                  "char": False})
            if k == "case" and toks[i + 1][0].startswith("'"):
                s["runs"][-1]["char"] = True
            s["open"] = j
            i = j + 1
            continue
        elif pending and k == ";":
            pending = False
        i += 1
    for s in sw:
        for r in s["runs"]:
            body = [t[0] for t in toks[r["bstart"]:r.get("bend", r["bstart"])]]
            r["empty"] = all(x in ("break", ";", "{", "}") for x in body)
            r["default"] = "default" in r["labels"]
    return sw


def as_groups(s):
    return {"groups": [r["labels"] for r in s["runs"]], "empty": [r["empty"] for r in s["runs"]]}


def lab_text(v, char):
    if char and (0x30 <= v <= 0x39 or 0x41 <= v <= 0x5A or 0x61 <= v <= 0x7A):
        return "'%s'" % chr(v)
    return str(v)


esc = lambda t: t.replace("\\", "\\\\").replace("\n", "\\n").replace("\t", "\\t")

at = J.asm_tables(fn)
J.ENUM = dict(J.ENUM)
J._enums([text0], J.ENUM)
text = text0
rows = []
for name, bound, dflt, K in at:
    if name not in want_tables:
        continue
    n = bound + 1
    tg = J.tables[name][:n]
    by = {}
    for st, (_, off) in enumerate(tg):
        by.setdefault(off, []).append(st)
    rg = [by[o] for o in sorted(by) if o != dflt]
    sws = switches_pos(text)
    # the switch: label range of the table, as many non-empty non-default bodies as retail has places
    pick = None
    for si, s in enumerate(sws):
        labs = [l for r in s["runs"] for l in r["labels"] if l != "default"]
        if not labs or not all(isinstance(l, int) for l in labs):
            continue
        nb = [r for r in s["runs"] if not r["empty"] and not r["default"]]
        if max(labs) - K <= n - 1 and len(nb) == len(rg):
            if pick is None or abs(max(labs) - K - (n - 1)) < abs(max(l for r in sws[pick]["runs"] for l in r["labels"] if l != "default") - K - (n - 1)):
                pick = si
    assert pick is not None, (name, "no switch with %d bodies" % len(rg))
    s = sws[pick]
    nb = [r for r in s["runs"] if not r["empty"] and not r["default"]]
    plan = []
    for r, states in zip(nb, rg):
        plan.append((r, [x + K for x in states]))
    for r in s["runs"]:
        if r["empty"] and not r["default"]:
            plan.append((r, []))
    # rows, last place first in the text so earlier offsets stay; each find made unique in the current text
    for r, new in sorted(plan, key=lambda p: -p[0]["a"]):
        if sorted(r["labels"]) == sorted(new):
            continue
        ls = text.rfind("\n", 0, r["a"])
        indent = text[ls + 1:r["a"]]
        le = text.find("\n", r["b"])
        le = len(text) if le < 0 else le
        # grow the context until the find is unique
        end = le
        while True:
            find = text[ls:end]
            if text.count(find) == 1:
                break
            nx = text.find("\n", end + 1)
            end = len(text) if nx < 0 else nx
        if new:
            labs = ("\n" + indent).join("case %s:" % lab_text(v, r["char"]) for v in new)
            rep = text[ls:r["a"]] + labs + text[r["b"]:end]
        else:
            tail = text[r["b"]:end]
            first = tail.split("\n", 1)[0]
            assert text[ls + 1:r["a"]].strip() == "", "labels after code on one line"
            rep = ("\n" + indent + first.lstrip() if first.strip() else "") + tail[len(first):]
        lt = lambda v: lab_text(v, r["char"]) if isinstance(v, int) else str(v)
        why = ("the decomp's case labels are not retail's (the matching unit links retail's own jump table, so the C's "
               "labels were never checked): %s's %s sends %s to this body (the bodies in source order are retail's "
               "places in address order); the decomp labels it %s" % (
                   fn, name, ("state%s %s" % ("s" if len(new) > 1 else "", ", ".join(map(lt, new)))) if new
                   else "none of its states here (they go to the default)", ", ".join(map(lt, r["labels"]))))
        rows.append((C, rel, "0", esc(find), esc(rep), why))
        text = text[:ls] + rep + text[end:]
    # check
    sws2 = switches_pos(text)
    labs_all = []
    res = [J.compare(as_groups(x), tg, n, K, dflt, rg) for x in sws2]
    assert any(r[0] == "ok" for r in res), (name, res)
    print("%s %s: ok after %d rows" % (fn, name, len(rows)), file=sys.stderr)
# rows were made last-first; the table applies them in order, each on the text the earlier ones left
for r in rows:
    print("\t".join(r))
if os.environ.get("JTROWS_AFTER"):
    open(os.environ["JTROWS_AFTER"], "w").write(text)       # the unit as the rows leave it
