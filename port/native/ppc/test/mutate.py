#!/usr/bin/env python3
"""mutate.py OUT [N] [NAME...]: the differential tests must catch a broken function. Each mutation of
test/mutations.tsv is applied to a copy of port/native/ppc (one edit, inside the named function), the test that
covers it is built from the copy (test/build.sh OUT TEST) and run on N cases (default 20000) of the function; a
mutation is caught when the run reports a difference. The copy and the builds go to OUT; the folder is untouched.

mutations.tsv: name, file, function (the edit is made between its definition and the next one), test, the test's
filter, expected (caught, or a reason it cannot be: the run then must not report it), old text, new text. Escapes
in the texts: \\t, \\n. Run under the house locks (it compiles):
  flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock python3 -I test/mutate.py OUT
"""
import re
import shutil
import subprocess
import sys
from pathlib import Path

here = Path(__file__).resolve().parent
src = here.parent


def region(text: str, fn: str):
    """the span of fn's definition: from its signature to the next top-level definition"""
    m = re.search(r"^[A-Za-z_][\w \*]*\b" + re.escape(fn) + r"\(", text, re.M)
    if not m:
        raise SystemExit(f"mutate: no definition of {fn}")
    nxt = re.search(r"^[A-Za-z_][\w \*]*\b\w+\([^;]*$", text[m.end():], re.M)
    return m.start(), m.end() + nxt.start() if nxt else len(text)


def main():
    out = Path(sys.argv[1]).resolve()
    n = sys.argv[2] if len(sys.argv) > 2 else "20000"
    only = set(sys.argv[3:])
    rows = []
    for line in (here / "mutations.tsv").read_text().splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        f = line.split("\t")
        if len(f) != 8:
            raise SystemExit(f"mutate: a row of {len(f)} fields: {line[:80]}")
        f = [x.replace("\\t", "\t").replace("\\n", "\n") for x in f]
        if not only or f[0] in only:
            rows.append(f)
    copy = out / "mutant" / "ppc"
    shutil.rmtree(copy.parent, ignore_errors=True)
    shutil.copytree(src, copy, ignore=shutil.ignore_patterns("__pycache__"))
    out.mkdir(parents=True, exist_ok=True)
    bad = 0
    for name, file, fn, test, flt, expected, old, new in rows:
        orig = (src / file).read_text()
        a, b = region(orig, fn)
        body = orig[a:b]
        if body.count(old) < 1:
            raise SystemExit(f"mutate: {name}: the text is not in {fn}")
        (copy / file).write_text(orig[:a] + body.replace(old, new, 1) + orig[b:])
        try:
            r = subprocess.run(["bash", str(copy / "test" / "build.sh"), str(out), test], capture_output=True, text=True)
            if r.returncode:
                print(f"{name:28} BUILD FAILED\n{r.stderr[-2000:]}")
                bad += 1
                continue
            env = {"DOL": str(Path.home() / "linux-build/v061/gen/cg-v061al/generated/main.dol"), "REL": str(out / "main_rel.bin")}
            r = subprocess.run([str(out / f"{test}-plain"), n, flt, "1"], capture_output=True, text=True, env=env, timeout=900)
            m = re.search(r"(\d+) cases, (\d+) differences", r.stdout.splitlines()[-1] if r.stdout else "")
            crashed = r.returncode not in (0, 1) or not m
            caught = crashed or int(m.group(2)) > 0
            how = "crashed" if crashed else f"{m.group(2)} differences in {m.group(1)} cases"
            ok = caught == (expected == "caught")
            bad += not ok
            print(f"{name:28} {'caught' if caught else 'NOT CAUGHT':10} ({how}){'' if ok else '  UNEXPECTED: ' + expected}")
        finally:
            (copy / file).write_text(orig)
    print(f"mutate: {len(rows)} mutations, {bad} not as expected")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
