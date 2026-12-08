#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""seed_sets.py --base SEED.db --out OUT.db [--keep-sets] NAME=pipeline_cache.db ...

The pipeline seed with named sets: OUT.db holds every row of SEED.db (the seed so far) and of each run's pipeline_cache.db
(Aurora's cache: pipeline configs only, no textures, no geometry), and the table pipeline_set (name, type, hash): which GX
keys each named run drew. The native program asks for its course's set before the course loads
(aurora_present_pipelines_ahead "course N"); Aurora compiles every key of the seed ahead from its start in first_frame_used
order, so the keys of the runs are put first: 0 for the keys every run drew (the menu, the machines, the common parts),
1 for the rest of the runs' keys; the base's other rows after them, in their own order (+2). --keep-sets: the base's own
named sets are kept as they are (as if their runs were given again), so one set can be added (or remade) alone. --extend:
a run given for a set the base has adds to it instead of remaking it (NAME may be given more than once). Every key is put in
the order the native program first draws it: the EFB clears' pipelines (type 0, the game's boot clear at frame 2) and the
keys of every course set first, then the other set keys, then the base's other rows. "Every" is over the course sets
(named "course N") when there are any: the Garage's set, a few dozen keys, would otherwise leave nothing common (as from
2026-11-14 menufix to 2026-11-15, when the boot's own draws came after some 1500 others). Read only on the inputs."""
import argparse, sqlite3, sys

SCHEMA = """CREATE TABLE aurora_schema(value INTEGER);
INSERT INTO aurora_schema VALUES (1);
CREATE TABLE pipeline_cache (
  type INTEGER NOT NULL,
  hash INTEGER NOT NULL,
  config_version INTEGER NOT NULL,
  config_size INTEGER NOT NULL,
  config BLOB NOT NULL,
  first_frame_used INTEGER NOT NULL,
  PRIMARY KEY (type, hash)
);
CREATE INDEX pipeline_cache_load_order_idx ON pipeline_cache(type, config_version, first_frame_used);
CREATE TABLE pipeline_set (name TEXT NOT NULL, type INTEGER NOT NULL, hash INTEGER NOT NULL, PRIMARY KEY (name, type, hash));
"""


def rows(path):
    db = sqlite3.connect(f"file:{path}?mode=ro", uri=True)
    if db.execute("SELECT value FROM aurora_schema").fetchone() != (1,):
        sys.exit(f"{path}: not schema 1")
    return db.execute("SELECT type, hash, config_version, config_size, config, first_frame_used FROM pipeline_cache").fetchall()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--keep-sets", action="store_true")
    ap.add_argument("--extend", action="store_true")
    ap.add_argument("runs", nargs="+", metavar="NAME=DB")
    a = ap.parse_args()
    merged = {(r[0], r[1]): list(r) for r in rows(a.base)}
    base = len(merged)
    sets = {}
    if a.keep_sets or a.extend:
        given = {spec.partition("=")[0] for spec in a.runs}
        db = sqlite3.connect(f"file:{a.base}?mode=ro", uri=True)
        for name, t, h in db.execute("SELECT name, type, hash FROM pipeline_set"):
            if (a.keep_sets and name not in given) or (a.extend and name in given):
                sets.setdefault(name, set()).add((t, h))
    for spec in a.runs:
        name, _, path = spec.partition("=")
        rs = rows(path)
        sets.setdefault(name, set()).update((r[0], r[1]) for r in rs if r[0] == 1)
        for r in rs:
            merged.setdefault((r[0], r[1]), list(r))
    courses = [keys for name, keys in sets.items() if name.startswith("course ")]
    every = set.intersection(*(courses or sets.values()))
    anyrun = set.union(*sets.values())
    for key, r in merged.items():
        if key in every or key[0] == 0:
            r[5] = 0
        elif key in anyrun:
            r[5] = 1
        else:
            r[5] = r[5] + 2  # (the base's own keys after the runs', in their order)
    out = sqlite3.connect(a.out)
    out.executescript(SCHEMA)
    out.executemany("INSERT INTO pipeline_cache VALUES (?, ?, ?, ?, ?, ?)", sorted(merged.values(), key=lambda r: (r[0], r[1])))
    out.executemany("INSERT INTO pipeline_set VALUES (?, ?, ?)",
                    sorted((name, t, h) for name, keys in sets.items() for t, h in keys))
    out.commit()
    out.execute("VACUUM")
    out.close()
    print(f"{a.out}: {len(merged)} rows ({base} from the base, {len(merged) - base} new), {len(sets)} sets, "
          f"{len(anyrun)} GX keys in them ({len(every)} in every one)")
    for name in sorted(sets):
        print(f"  {name}: {len(sets[name])} keys")


if __name__ == "__main__":
    main()
