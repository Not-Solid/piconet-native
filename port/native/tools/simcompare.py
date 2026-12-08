#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""simcompare.py REF NATIVE [--fields CSV] [--most N]: the side-by-side comparison's verdict.

REF and NATIVE are traces in the core's form (debug.trace and debug.traceStates; simrun writes the same for the
native side): TRACE (a line a step: step, kind, checksum, race clock) and TRACE.states (per step, every machine's
block of 0x620 bytes and progress record of 0x1FC). Every step NATIVE has is compared with REF's: the checksum,
the race clock and the state, byte for byte. The first step that differs is reported with each differing 32-bit
word: the seat, the block or the progress record, the offset, both values and the field it is in (the facts
table's machine-state.csv), and whether the checksum covers it. Exit 0: no step differs; 1: one does; 2: the
traces do not cover each other. REF may hold a step more than once (a playback runs a step again after its
scrubber's restore): the first is used, and two that disagree are reported, since that is itself a fault.
Run with python3 -I."""
import argparse
import csv
import pathlib
import struct
import sys

BLOCK, PROGRESS = 0x620, 0x1FC
SEAT = BLOCK + PROGRESS
HERE = pathlib.Path(__file__).resolve().parent


def read_trace(path):
    lines = {}
    dupes = []
    for line in pathlib.Path(path).read_text().split():
        step, kind, value, clock = line.split(",")
        step, value, clock = int(step), int(value, 16), int(clock)
        if step in lines:
            if lines[step][1:] != (value, clock):
                dupes.append((step, lines[step], (kind, value, clock)))
            continue
        lines[step] = (kind, value, clock)
    return lines, dupes


def read_states(path):
    states, dupes = {}, []
    data = pathlib.Path(path).read_bytes()
    at = 0
    while at + 16 <= len(data):
        mark, step, kind, size = struct.unpack_from(">4sIII", data, at)
        if mark != b"FZST":
            sys.exit(f"simcompare: {path}: no record mark at byte {at}")
        body = data[at + 16:at + 16 + size]
        if step in states:
            if states[step] != body:
                dupes.append(step)
        else:
            states[step] = body
        at += 16 + size
    return states, dupes


def read_fields(path):
    fields = {"block": [], "progress": []}
    with open(path, newline="") as f:
        for row in csv.DictReader(f):
            region = {"block": "block", "+0x49C": "progress"}.get(row["region"])
            if region:
                fields[region].append((int(row["offset"], 16), row["type"], row["name"]))
    for v in fields.values():
        v.sort()
    return fields


def masks():
    """The checksum's skip masks, from the facts table (port/facts/generated/facts.py)."""
    import runpy
    f = runpy.run_path(str(HERE.parents[1] / "facts" / "generated" / "facts.py"))
    return f["BLOCK_SKIP"], f["PROGRESS_SKIP"]


def in_checksum(skip, off):
    k = off // 4
    return (skip[k >> 5] << (k & 31)) & 0x80000000 == 0


def field_at(fields, region, off):
    best = None
    for o, t, n in fields[region]:
        if o <= off:
            best = (o, t, n)
        else:
            break
    if best is None:
        return "?"
    o, t, n = best
    return f"{n} [{t} at +0x{o:03X}{'' if o == off else f', word +0x{off - o:X}'}]"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("ref")
    ap.add_argument("native")
    ap.add_argument("--fields", default=str(HERE.parents[1] / "facts" / "machine-state.csv"))
    ap.add_argument("--most", type=int, default=12, help="differing words listed (default 12)")
    ap.add_argument("--beyond-states", action="store_true", help="steps REF traced without their state (outside its "
                    "traceStates range) are compared by checksum and race clock only, and counted apart")
    a = ap.parse_args()
    ref_t, ref_dupes = read_trace(a.ref)
    nat_t, _ = read_trace(a.native)
    ref_s, ref_sd = read_states(a.ref + ".states")
    nat_s, _ = read_states(a.native + ".states")
    fields = read_fields(a.fields)
    bskip, pskip = masks()
    for step, first, again in ref_dupes:
        print(f"REF FAULT: step {step} traced twice with different values: {first} and {again}")
    for step in ref_sd:
        print(f"REF FAULT: step {step}'s state recorded twice, different")
    steps = sorted(nat_t)
    light = [s for s in steps if a.beyond_states and s in ref_t and s not in ref_s] if a.beyond_states else []
    missing = [s for s in steps if s not in light and (s not in ref_t or s not in ref_s or s not in nat_s)]
    if missing:
        print(f"simcompare: REF does not cover steps {missing[0]}..{missing[-1]} ({len(missing)} steps): "
              f"its traceStates range must hold every step NATIVE ran")
        return 2
    for step in steps:
        rk, rv, rc = ref_t[step]
        nk, nv, nc = nat_t[step]
        rs, ns = (ref_s[step], nat_s[step]) if step not in light else (b"", b"")
        if rv == nv and rc == nc and rs == ns:
            continue
        print(f"FIRST DIFFERENCE at step {step} (after {steps.index(step)} equal steps from {steps[0]}):")
        print(f"  checksum  recomp {rv:08x}  native {nv:08x}{'' if rv == nv else '  DIFFERS'}")
        print(f"  race clock recomp {rc}  native {nc}{'' if rc == nc else '  DIFFERS'}")
        if len(rs) != len(ns):
            print(f"  state size recomp {len(rs)}  native {len(ns)} (machines {len(rs) // SEAT} / {len(ns) // SEAT})")
        shown = 0
        total = 0
        for at in range(0, min(len(rs), len(ns)), 4):
            r, n = rs[at:at + 4], ns[at:at + 4]
            if r == n:
                continue
            total += 1
            if shown >= a.most:
                continue
            shown += 1
            seat, off = divmod(at, SEAT)
            region, roff = ("block", off) if off < BLOCK else ("progress", off - BLOCK)
            cs = in_checksum(bskip if region == "block" else pskip, roff)
            print(f"  seat {seat:2} {region:8} +0x{roff:03X}  recomp {r.hex()}  native {n.hex()}  "
                  f"{'in the checksum' if cs else 'not in the checksum'}  {field_at(fields, region, roff)}")
        print(f"  {total} differing words in the state")
        return 1
    full = [s for s in steps if s not in light]
    print(f"simcompare: 0 differing steps: {len(full)} steps compared ({full[0]}..{full[-1]}): checksum, race "
          f"clock and {len(nat_s[full[0]]) // SEAT} machines' state"
          + (f"; {len(light)} more ({light[0]}..{light[-1]}) by checksum and race clock only" if light else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
