#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Proof of the fused multiply-add marking, with the compiler that made retail.

    verify_fma.py VARIANTS --decomp SRC --decomp-build BUILT [--jobs 16]

VARIANTS is the folder `portable.py generate --fma-variants` wrote: per unit, the decomp's text (raw/) and
the same text with every marked site spelt as an MWCC intrinsic (`__fmadds(a, b, c)`) and nothing else
changed (marked/). BUILT is a decomp checkout that has been built once: its build/tools/wibo,
build/compilers and build/binutils are used, and its objdiff.json for the module's compiler flags.

Each pair is compiled with MWCC, raw/ as the decomp builds it and marked/ with contraction switched OFF.
If the two objects hold the same instructions, then MWCC's own contraction fused exactly the marked sites
with exactly the marked operands, and no other: the decomp's unit matches retail, so the marking is
retail's. MWCC often picks other registers for the intrinsic's result; the comparison therefore also accepts
"same code but for register names": the same instructions in the same order reading the same values
(dataflow()). Weaker results are named for what they show and are NOT proof of the operands: "same
instructions in another order" (MWCC scheduled the intrinsic form differently) and "same float arithmetic,
other code differs" (equal counts of every float instruction). "differs" means the float instructions
themselves differ: a marking to look at by hand. Nothing is repaired here.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import json
import re
import shlex
import subprocess
import sys
import tempfile
from pathlib import Path

DEFAULT_MW = {"main": "GC/1.2.5n"}


def base_flags(built: Path) -> dict:
    """Per module, the flags of a unit that carries no extra ones (from the built checkout's objdiff.json)."""
    out = {}
    od = json.loads((built / "objdiff.json").read_text())
    for u in od["units"]:
        mod = u["name"].split("/")[0]
        f = (u.get("scratch") or {}).get("c_flags")
        if not f or mod in out:
            continue
        if " -sdata 8" in f or "use_lmw_stmw" in f or "-fp_contract off" in f:
            continue
        out[mod] = f
    return out


def compile_one(built: Path, mw: str, flags: str, incs, src: Path, obj: Path):
    cmd = [str(built / "build/tools/wibo"), str(built / "build/compilers" / mw / "mwcceppc.exe")] + shlex.split(flags)
    for i in incs:
        cmd += ["-i", str(i)]
    cmd += ["-c", str(src), "-o", str(obj)]
    cp = subprocess.run(cmd, text=True, capture_output=True, timeout=300)
    return cp.returncode, (cp.stdout + cp.stderr)[-300:]


def text_of(built: Path, obj: Path) -> str:
    cp = subprocess.run([str(built / "build/binutils/powerpc-eabi-objdump"), "-dr", "-M", "750cl", "-j", ".text", str(obj)],
                        text=True, capture_output=True)
    return "\n".join(ln for ln in cp.stdout.splitlines() if "file format" not in ln)


REG = re.compile(r"^(r\d+|f\d+|cr\d+)$")
STORES = ("st", "psq_st")
NO_DEF = ("cmp", "fcmp", "b", "mt", "tw", "dcb", "icb", "sync", "isync", "nop")
VOLATILE = ["r0"] + [f"r{i}" for i in range(3, 13)] + [f"f{i}" for i in range(0, 14)] + ["cr0", "cr1", "cr5", "cr6", "cr7"]


def dataflow(listing: str) -> list:
    """The listing as (mnemonic, value numbers of what it reads, constants), register names taken out.

    Two listings that give the same sequence compute the same values from the same values in the same
    order, whatever registers hold them. Values are numbered along the listing; a call renumbers the
    volatile registers. (Read linearly: branches are not followed. It is used to compare two compilations
    of one function, which have the same shape.)"""
    vn = {}
    out = []
    n = 0

    def val(r):
        if r not in vn:
            vn[r] = "in:" + r
        return vn[r]

    for ln in listing.splitlines():
        parts = ln.split("\t")
        m = None
        # objdump: "  addr:\tbytes\tmnemonic operands"
        if len(parts) >= 3 and re.match(r"^\s*[0-9a-f]+:$", parts[0]):
            body = " ".join(parts[2:]).split(None, 1)
            m = body[0] if body else None
            ops = body[1] if len(body) > 1 else ""
        elif "R_PPC" in ln:
            out.append(("reloc", ln.split()[-2:], ()))
            continue
        if not m:
            continue
        ops = ops.split("<")[0].strip()
        fields = [o.strip() for o in ops.split(",") if o.strip()]
        uses, consts, regs = [], [], []
        for k, o in enumerate(fields):
            mm = re.match(r"^(-?\w+)\((r\d+)\)$", o)
            if mm:
                consts.append(mm.group(1))
                regs.append((k, mm.group(2), True))
            elif REG.match(o):
                regs.append((k, o, False))
            else:
                consts.append(o)
        is_store = m.startswith(STORES)
        no_def = is_store or m.startswith(NO_DEF) or m in ("blr", "bctr", "bctrl")
        d = None
        for k, r, mem in regs:
            if k == 0 and not mem and not no_def:
                d = r
            else:
                uses.append(val(r))
        if m in ("bl", "bctrl", "blrl"):
            # which registers a call reads is the callee's business: a stale temporary in an argument register
            # is no difference. What each register was computed FROM is compared where it is computed.
            uses = []
            n += 1
            for r in VOLATILE:
                vn[r] = f"call{n}:{r}"
        if m.rstrip(".") in ("mflr", "mfcr", "mfctr") and fields:
            d = fields[0]
        key = (m, tuple(uses), tuple(consts))
        if d is not None:
            n += 1
            vn[d] = f"v{n}"
        # an update form also rewrites its base register
        if m.endswith("u") or m.endswith("ux"):
            for k, r, mem in regs:
                if mem:
                    n += 1
                    vn[r] = f"v{n}"
        out.append(key)
    # value names are local counters: equal sequences get equal names
    return out


def render_without(v: Path, rel: str, skip: list) -> str:
    """marked/<rel> with one site put back as the decomp wrote it."""
    import clex
    raw = (v / "raw" / rel).read_text()
    sites = json.loads((v / "sites.json").read_text())["sites"][rel]
    parts_of = json.loads((v / "edits.json").read_text())[rel]
    ed = clex.Edits(raw)
    for s, e, parts, prio in parts_of:
        if s == skip[0] and e == skip[1]:
            continue
        ed.rearrange(s, e, [tuple(q) if isinstance(q, list) else q for q in parts], "fma", prio)
    for tk in clex.lex(raw):
        if tk.kind == "pp" and re.match(r"#\s*pragma\s+fp_contract\b", tk.text):
            ed.replace(tk.start, tk.end, "", "pragma")
    return ed.apply()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("variants")
    ap.add_argument("--decomp", required=True)
    ap.add_argument("--decomp-build", required=True)
    ap.add_argument("--jobs", type=int, default=16)
    ap.add_argument("--repair", action="store_true",
                    help="for a unit that differs: find the one marked site that, left unfused, gives the "
                         "compiler's float instructions; write VARIANTS/fma-overrides.tsv")
    args = ap.parse_args()
    v, src, built = Path(args.variants).resolve(), Path(args.decomp).resolve(), Path(args.decomp_build).resolve()
    meta = json.loads((v / "units.json").read_text())
    base = base_flags(built)
    rels = sorted(str(p.relative_to(v / "marked")) for p in (v / "marked").rglob("*.c"))
    with tempfile.TemporaryDirectory(prefix="verify-fma-") as tmp:
        t = Path(tmp)
        (t / "inc").mkdir()
        (t / "inc" / "sdk_addresses.h").write_text((v / "sdk_addresses.h").read_text())
        incs = [src / "include", t / "inc"]

        def job(rel: str):
            m = meta[rel]
            mod = "main" if m["module"] == "main" else m["module"]
            flags = base.get(mod) or base.get("main_rel")
            flags = re.sub(r"-i \S+|-lang=c\b", "", flags) + " -lang=c " + " ".join(m["extra_cflags"])
            mw = m["mw_version"] or DEFAULT_MW.get(mod, "GC/1.3.2")
            key = rel.replace("/", "__")
            ra, oa = compile_one(built, mw, flags, incs, v / "raw" / rel, t / (key + ".raw.o"))
            fb = flags.replace("-fp_contract on", "") + " -fp_contract off"
            rb, ob = compile_one(built, mw, fb, incs, v / "marked" / rel, t / (key + ".marked.o"))
            if ra or rb:
                if m.get("overridden"):
                    # a site override (site-overrides.tsv) corrected a call the unit's own prototypes describe
                    # otherwise; MWCC holds the text to them: the marking of this unit is held to the asm only
                    return rel, "not checkable (site overrides MWCC refuses)", ""
                return rel, "does not compile", (oa if ra else ob).replace("\n", " ")
            a, b = text_of(built, t / (key + ".raw.o")), text_of(built, t / (key + ".marked.o"))
            if a == b:
                return rel, "same code", ""
            da, db = dataflow(a), dataflow(b)
            if da == db:
                return rel, "same code but for register names", ""
            if sorted(x[0] for x in da) == sorted(x[0] for x in db):
                return rel, "same instructions in another order", ""
            fa = sorted(x[0] for x in da if re.match(r"^(f(n?m(add|sub)|mul|add|sub|div|neg)s?|ps_\w+)$", x[0]))
            fb = sorted(x[0] for x in db if re.match(r"^(f(n?m(add|sub)|mul|add|sub|div|neg)s?|ps_\w+)$", x[0]))
            if fa == fb:
                return rel, "same float arithmetic, other code differs", ""
            la, lb = a.splitlines(), b.splitlines()
            diff = sum(1 for x, y in zip(la, lb) if x != y) + abs(len(la) - len(lb))
            return rel, "differs", f"{diff} of {len(la)} lines"

        with concurrent.futures.ThreadPoolExecutor(args.jobs) as ex:
            res = sorted(ex.map(job, rels))
        if args.repair:
            sys.path.insert(0, str(Path(__file__).resolve().parent))
            import clex
            sites = json.loads((v / "sites.json").read_text())
            float_re = re.compile(r"^(f(n?m(add|sub)|mul|add|sub|div|neg)s?|ps_\w+)$")

            def floats(obj):
                return [x[0] for x in dataflow(text_of(built, obj)) if float_re.match(x[0])]

            rows = []
            for rel, verdict, _ in res:
                if verdict != "differs":
                    continue
                m = meta[rel]
                mod = m["module"]
                flags = base.get(mod) or base.get("main_rel")
                flags = re.sub(r"-i \S+|-lang=c\b", "", flags) + " -lang=c " + " ".join(m["extra_cflags"])
                mw = m["mw_version"] or DEFAULT_MW.get(mod, "GC/1.3.2")
                fb = flags.replace("-fp_contract on", "") + " -fp_contract off"
                key = rel.replace("/", "__")
                want = floats(t / (key + ".raw.o"))
                raw_text = (v / "raw" / rel).read_text()
                marked_text = (v / "marked" / rel).read_text()
                hits, exact = [], []
                for skip in sites["sites"][rel]:
                    # the marked text again, without this one site: find it by its rendered call and undo it
                    src_i = t / (key + ".try.c")
                    src_i.write_text(render_without(v, rel, skip))
                    rc, _ = compile_one(built, mw, fb, incs, src_i, t / (key + ".try.o"))
                    got = floats(t / (key + ".try.o")) if rc == 0 else None
                    if got is not None and sorted(got) == sorted(want):
                        hits.append(skip)
                        if got == want:
                            exact.append(skip)      # and in the compiler's order
                if len(exact) == 1:
                    hits = exact
                if len(hits) == 1:
                    h, k = hits[0][2].split("\t")
                    rows.append(f"{sites['commit']}\t{rel}\t{h}\t{k}\t{hits[0][3]}\t{hits[0][4]}\n")
                    print(f"    repair: {rel} line {hits[0][3]}: not fused: {hits[0][4][:90]}")
                else:
                    print(f"    repair: {rel}: {len(hits)} single sites explain the difference: left alone")
            (v / "fma-overrides.tsv").write_text(
                "decomp commit\tunit\tsite text sha1\toccurrence\tline\ttext\n" + "".join(rows))
    counts = {}
    for _, verdict, _ in res:
        counts[verdict] = counts.get(verdict, 0) + 1
    (v / "verify.tsv").write_text("unit\tverdict\tdetail\n" + "".join(f"{a}\t{b}\t{c}\n" for a, b, c in res))
    print(f"{len(res)} units: " + ", ".join(f"{k} {n}" for k, n in sorted(counts.items())))
    for rel, verdict, detail in res:
        if not verdict.startswith("same code"):
            print(f"    {verdict}: {rel} {detail}")
    return 0 if all(k.startswith("same code") for k in counts) else 1


if __name__ == "__main__":
    sys.exit(main())
