#!/usr/bin/env python3
"""check_race_sites.py: every race rule of the image is a site row of the tree (a landing gate, land-gates.txt).

image-sites.tsv lists the image's sites; a row of class `race` changes the race. Its native place must be a row of a
rule-sites table on the same function of the game: C at the same place of the game's code runs whenever that code
runs, whoever calls it. A stand-in called by hand from the step (sim_frame.c) does not: the effects' clear `eo_clear`
was one, called only where the effects task was NOT run, so the program, which runs the task, never reached it and
two games of one online race split (2026-11-17, sim_rules_mines.c). Exit 1 names each row that is not so.

A function that shares its decompilation unit's file with others (fn_1_68284 is in fn_1_680F8.c) is found through
race-site-units.tsv, a table in this folder, so the gate runs with no decompilation checkout (a hosted runner). Where
the decompilation is present (DECOMP, or the project machine's pinned checkout) the table is held against its
units.json: a wrong or missing row fails the gate.
Run with python3 -I."""
import csv
import json
import os
import pathlib
import sys

HERE = pathlib.Path(__file__).resolve().parent


UNITS_TABLE = "race-site-units.tsv"


def table_units():
    """function -> the file of the decompilation unit that holds it, from race-site-units.tsv (function, file)"""
    out = {}
    for line in (HERE / UNITS_TABLE).read_text().splitlines():
        cells = line.split("\t")
        if line and not line.startswith("#") and len(cells) >= 2:
            out[cells[0]] = cells[1]
    return out


def decomp_units():
    """the same from the decompilation's units.json ("symbols": since the d81aab3f0 pin a unit can hold several
    functions of one TU), or None where no decompilation is here"""
    d = pathlib.Path(os.environ.get("DECOMP", os.path.expanduser("~/build/fzgx-native-src-d81aab3f0"))) / "config/GFZE01/units.json"
    if not d.is_file():
        return None
    out = {}
    for u in json.loads(d.read_text()):
        for s in u.get("symbols") or []:
            out.setdefault(s, u["source"].rsplit("/", 1)[-1])
    return out


def main():
    bad, n = [], 0
    unit_of = table_units()
    decomp = decomp_units()
    tables = {}
    with open(HERE / "image-sites.tsv", newline="") as f:
        for row in csv.DictReader((l for l in f if not l.startswith("#")), delimiter="\t"):
            if row["class"] != "race":
                continue
            n += 1
            what, fn, native = row["what"], row["function"].split()[0], row["native"]
            if decomp is not None:
                # the table's row for this function is the decompilation's: none where the function has its own file
                real = decomp.get(fn) if decomp.get(fn) != fn + ".c" else None
                if unit_of.get(fn) != real:
                    bad.append(f"{what} ({fn}): {UNITS_TABLE} says {unit_of.get(fn) or 'no row'}, the decompilation's units.json says {real or 'its own file'}")
            table = native.split()[0] if native.split() else ""
            if not (table.startswith("rule-sites") and table.endswith(".tsv") and (HERE / table).is_file()):
                bad.append(f"{what} ({fn}): its native place \"{native[:60]}\" names no rule-sites table")
                continue
            if table not in tables:
                files = set()
                for line in (HERE / table).read_text().splitlines():
                    cells = line.split("\t")
                    if not line.startswith("#") and len(cells) >= 6 and cells[1].startswith("src/"):
                        files.add(cells[1].rsplit("/", 1)[-1])
                tables[table] = files
            if fn + ".c" not in tables[table] and unit_of.get(fn) not in tables[table]:
                bad.append(f"{what} ({fn}): {table} has no row on {fn}.c")
    for b in bad:
        print("check_race_sites:", b)
    if bad or n == 0:
        sys.exit(f"check_race_sites: FAIL: {len(bad)} of {n} race rows of image-sites.tsv are not site rows of the tree")
    print(f"check_race_sites: PASS: {n} race rows of image-sites.tsv, each a site row on its function")


if __name__ == "__main__":
    main()
