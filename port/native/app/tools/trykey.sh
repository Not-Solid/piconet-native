#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# trykey.sh RUNDIR: the try folder's counters from RUNDIR/log.txt (trycheck.sh's): the bar is 0 FAILURE after the cover, 0 not
# drawn, 0 items left out after the cover, no WAITED > 50 ms, a clean quit, GX reads 0, THE MARK CHECK PASS (with High refresh); and the cover's lift, the run's last
# pipeline make and its count, the long frames > 50 ms after the first shown frame (GONE: the cover's lift; the GX path: its veil);
# THE MARK CHECK's last line (nogxE2: PASS, or FAILURE with its counts)
D=$1; L=$D/log.txt
echo "== $(basename "$D"): $(grep -o 'load [0-9. ]*try' "$D/info.txt" | head -1 | sed 's/ try//') $(grep -o 'rc [0-9]* wall [0-9]* s' "$D/info.txt")"
grep -a "picture's settings" "$L" | head -1 | cut -c1-160
grep -a 'record fallbacks' "$L" | tail -1 | grep -o 'record fallbacks ([^)]*)[^;]*; AFTER THE COVER [A-Z]* [0-9]*'
grep -a 'FAILURE AFTER THE COVER at' "$L" | head -6 | cut -c1-220
echo "not drawn (the record reader, last): $(grep -a '\[fzr-stream\] the record' "$L" | tail -1 | grep -o 'not drawn [0-9]*' | tr '\n' ' ') GX draws in the stream: $(grep -a '\[fzr-stream\] the record' "$L" | tail -1 | grep -o 'GX draws in the stream [0-9]*' | grep -o '[0-9]*$')"
grep -ao 'THE COVER[^:]*: lifted[^\[]*' "$L" | tail -1 | cut -c1-520
grep -a '\[veil\] shown from true' "$L" | tail -1 | cut -c1-200
echo "left-outs told after the lift: $(grep -ac 'THE COVER: left out after it lifted' "$L")"
echo "WAITED > 50 ms: $(grep -ao '] pipeline [0-9]* WAITED FOR [0-9.]* ms' "$L" | awk '$5+0 > 50' | wc -l) (WAITED lines $(grep -ac 'WAITED FOR' "$L"))"
echo "gx-reads: $(grep -ac 'NO_GX.*PASS 0 GX reads' "$L") PASS / $(grep -ac '\[gx-reads\] NO_GX' "$L") lines"
grep -a '\[fzr-core\] pipelines: ' "$L" | tail -1 | cut -c1-220
# the GX path's makes (its own lines): how many compiled, and the last one's time after the process started
python3 -I - "$L" <<'PY'
import re, sys
t = open(sys.argv[1], encoding='utf-8', errors='replace').read().splitlines()
off = None; n = 0; last = None
for s in t:
    m = re.search(r'\[pipelines\] ahead: every known pipeline compiled, \d+ in all, at (\d+) ms \((\d+) ms after the process', s)
    if m: off = int(m.group(2)) - int(m.group(1))
for s in t:
    m = re.search(r'\[pipelines\] compiled (?:ahead|for a draw): [0-9.]+ ms, [0-9.]+ ms after it was queued, at (\d+) ms', s)
    if m: n += 1; last = int(m.group(1))
if n: print("the GX path: %d pipelines compiled, the last at %s ms after the process started" % (n, last + off if off is not None else "%d (its clock)" % last))
lift = None
for s in t:
    m = re.search(r'THE COVER[^:]*: lifted at (\d+) ms', s) or re.search(r'\[veil\] shown from true frame .*?, (\d+) ms after the process started', s)
    if m: lift = int(m.group(1))
long = more = 0; worst = 0
for s in t:
    m = re.search(r'app: a long frame: (\d+) ms .*? at (\d+) ms of the process', s)
    if m and lift is not None and int(m.group(2)) > lift and int(m.group(1)) > 50:
        long += 1; worst = max(worst, int(m.group(1)))
        k = re.search(r'\((\d+) more long frames since the last line\)', s)
        if k: more += int(k.group(1))
print("first shown at %s ms; long frames > 50 ms after it: %d lines (+%d more told in them, threshold theirs), worst %d ms" % (lift, long, more, worst))
PY
# (nogxE2) THE MARK CHECK (gx/redraw.cpp mark_check_line): the pictures between's classes against the game's marks; a gate:
# its last line must say PASS (no class against its mark, no note joined across machines' marks; its kinks are information); "none" = no picture between was drawn (High refresh off: settings with it on, e.g. owner240.json)
echo "mark check: $(grep -a '\[redraw\] THE MARK CHECK' "$L" | tail -1 | sed 's/^.*THE MARK CHECK/THE MARK CHECK/' | cut -c1-400)"
[ -z "$(grep -a '\[redraw\] THE MARK CHECK' "$L" | tail -1)" ] && echo "mark check: none (no picture between drawn)"
echo "quit: $(grep -a 'frames: the frame limit\|process ends now' "$L" | tail -1 | cut -c1-120)"
