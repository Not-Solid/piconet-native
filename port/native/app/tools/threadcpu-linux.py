#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""threadcpu-linux.py PID SECONDS [TICK_MS]: threadcpu.exe's table for a Linux process (handbook/app.md "How a thread
waits"): every thread's name (comm), its CPU over the stretch (schedstat: nanoseconds on a CPU), its wakes (voluntary
and involuntary context switches), and its state and kernel wait channel read every TICK_MS (25), counted: a thread
that sleeps when it has no work shows S with a wait channel (futex_wait_queue: a condition variable or a lock;
do_sys_poll / ep_poll: a poll on sockets or an eventfd; hrtimer_nanosleep: a sleep, a poll loop with a sleep at the
wake rate) nearly every tick; a spin shows R and CPU. Reads /proc only."""
import os
import sys
import time


def tasks(pid):
    try:
        return [int(t) for t in os.listdir(f'/proc/{pid}/task')]
    except OSError:
        return []


def read(path):
    try:
        with open(path) as f:
            return f.read()
    except OSError:
        return None


def snap(pid, tid):
    base = f'/proc/{pid}/task/{tid}'
    ss = read(base + '/schedstat')
    st = read(base + '/status')
    if ss is None or st is None:
        return None
    cs = {}
    for line in st.splitlines():
        if line.startswith(('voluntary_ctxt_switches', 'nonvoluntary_ctxt_switches', 'State')):
            k, v = line.split(':', 1)
            cs[k] = v.strip()
    return {'cpu_ns': int(ss.split()[0]), 'vol': int(cs.get('voluntary_ctxt_switches', 0)),
            'invol': int(cs.get('nonvoluntary_ctxt_switches', 0)), 'state': cs.get('State', '?')[:1],
            'wchan': (read(base + '/wchan') or '-').strip() or '-', 'name': (read(base + '/comm') or '-').strip()}


def main():
    pid, secs = int(sys.argv[1]), float(sys.argv[2])
    tick = (int(sys.argv[3]) if len(sys.argv) > 3 else 25) / 1000.0
    first = {t: snap(pid, t) for t in tasks(pid)}
    t0 = time.monotonic()
    seen = {}
    last = {}
    ticks = 0
    while time.monotonic() - t0 < secs:
        time.sleep(tick)
        ticks += 1
        for t in tasks(pid):
            s = snap(pid, t)
            if not s:
                continue
            last[t] = s
            c = seen.setdefault(t, {})
            key = 'R' if s['state'] == 'R' else f"{s['state']} {s['wchan']}"
            c[key] = c.get(key, 0) + 1
    el = time.monotonic() - t0
    rows = []
    for t, s in last.items():
        f = first.get(t) or {'cpu_ns': 0, 'vol': 0, 'invol': 0}
        n = sum(seen[t].values())
        waits = ', '.join(f'{k} {100.0 * v / n:.0f}%' for k, v in sorted(seen[t].items(), key=lambda kv: -kv[1]))
        rows.append(((s['cpu_ns'] - f['cpu_ns']) / 1e6 / el, t, s['name'], (s['vol'] - f['vol']) / el,
                     (s['invol'] - f['invol']) / el, waits, '' if t in first else ' (born in the stretch)'))
    rows.sort(reverse=True)
    print(f'# threadcpu-linux pid {pid}: {el:.2f} s, {ticks} ticks of {tick * 1000:.0f} ms')
    print('tid\tname\tcpu_ms_per_s\twakes_per_s\tpreempted_per_s\twaits')
    for ms, t, name, vol, invol, waits, born in rows:
        print(f'{t}\t{name}\t{ms:.2f}\t{vol:.0f}\t{invol:.0f}\t{waits}{born}')
    print(f'# process: {sum(r[0] for r in rows):.2f} ms CPU a second; {len(rows)} threads')


if __name__ == '__main__':
    main()
