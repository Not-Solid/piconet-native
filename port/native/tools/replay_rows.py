#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""replay_rows.py REPLAY OUT: a replay's inputs as the rows file simrun reads.

The replay is read by the protocol's own generated reader (external/protocol/protocol/generated/replay_file.py,
or PROTOCOL=<that folder>): every version the game plays, the compact one too. Out: "FZRW", the first step (0: a
replay's steps count from the relay's go, as the core's step word does), the number of steps, the player seats'
mask (big-endian words), then for each step the 6-byte control records of the mask's seats in seat order, as the
core writes them into the input ring (Rollback::UseInputs). Run with python3 -I."""
import importlib.util
import os
import pathlib
import struct
import sys

HERE = pathlib.Path(__file__).resolve().parent


def reader():
    cands = [os.environ.get("PROTOCOL", ""),
             str(HERE.parents[2] / "external" / "protocol" / "protocol" / "generated"),
             str(pathlib.Path.home() / "projects/release-065/piconet-runner/external/protocol/protocol/generated")]
    for c in cands:
        p = pathlib.Path(c) / "replay_file.py"
        if c and p.is_file():
            spec = importlib.util.spec_from_file_location("replay_file", p)
            m = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(m)
            return m
    sys.exit("replay_rows: the protocol's replay_file.py was not found (PROTOCOL=<protocol/generated>)")


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    rf = reader()
    r = rf.read(sys.argv[1])
    if not r.marked or r.error or not r.steps:
        sys.exit(f"replay_rows: {sys.argv[1]} does not read ({r.error or 'no steps'})")
    width = len(r.seats) * rf.RECORD_SIZE
    with open(sys.argv[2], "wb") as out:
        out.write(b"FZRW" + struct.pack(">III", 0, len(r.steps), r.mask))
        for row, _ in r.steps:
            assert len(row) == width
            out.write(row)
    print(f"replay_rows: {len(r.steps)} steps, seats {r.seats} (mask 0x{r.mask:08X}), version {r.version}")


if __name__ == "__main__":
    main()
