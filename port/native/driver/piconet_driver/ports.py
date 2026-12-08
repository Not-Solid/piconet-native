# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The client's port (PROTOCOL.md "Connection"): the one function that picks the port a game dials, for the client
(conn.Listener) and for app/tools/driver-raw.py.

A Windows game started from WSL (NAT networking) dials Windows' 127.0.0.1, which reaches a WSL listener only through
WSL's localhost relay. The relay cannot take a port in a range Windows excludes (`netsh.exe int ipv4 show
excludedportrange protocol=tcp`: Hyper-V reserves blocks of 100; seen 2026-11-21: a dial to 55899 refused, error
10061, the game ended 78), and a port a Windows program already listens on is that program's (seen: a tablet driver
on 23130 took a game's dial). So a Windows game's port is drawn from 20000-40999, outside every excluded range and
every port `netstat.exe -ano -p TCP` shows LISTENING; both are read once per run (cached here). A Linux game's port is
any free loopback port the system gives."""
import secrets
import socket
import subprocess

from .errors import StartError

LOW, HIGH = 20000, 40999
NETSH = ['netsh.exe', 'int', 'ipv4', 'show', 'excludedportrange', 'protocol=tcp']
NETSTAT = ['netstat.exe', '-ano', '-p', 'TCP']

_inputs = None            # (excluded ranges, listening ports, where they came from): read once per run


def parse_excluded(text):
    """[(start, end)] of netsh's "Port Exclusion Ranges" table (a `*` after a row: administered; kept the same)"""
    out = []
    for line in text.replace('\r', '').splitlines():
        w = line.replace('*', ' ').split()
        if len(w) == 2 and w[0].isdigit() and w[1].isdigit():
            a, b = int(w[0]), int(w[1])
            if 0 < a <= b <= 65535:
                out.append((a, b))
    return out


def parse_listening(text):
    """{port} of netstat's TCP rows in the LISTENING state (IPv4 `0.0.0.0:N`, `127.0.0.1:N`, IPv6 `[::]:N`)"""
    out = set()
    for line in text.replace('\r', '').splitlines():
        w = line.split()
        if len(w) >= 4 and w[0].upper() == 'TCP' and w[3].upper() == 'LISTENING':
            tail = w[1].rsplit(':', 1)[-1]
            if tail.isdigit():
                out.add(int(tail))
    return out


def _run(cmd):
    try:
        out = subprocess.run(cmd, capture_output=True, timeout=60, cwd='/', stdin=subprocess.DEVNULL)
    except (OSError, subprocess.TimeoutExpired) as e:
        raise StartError(f'the port rule needs `{" ".join(cmd)}` and it could not run: {e}. No game was started.')
    text = out.stdout.decode('utf-8', 'replace')
    if out.returncode != 0:
        raise StartError(f'the port rule needs `{" ".join(cmd)}` and it failed (exit {out.returncode}): '
                         f'{(text + out.stderr.decode("utf-8", "replace")).strip()[:300]!r}. No game was started.')
    return text


def windows_inputs(netsh_text=None, netstat_text=None, fresh=False):
    """(excluded ranges, listening ports): read once per run from netsh.exe and netstat.exe, or parsed from the texts
    given (the selftest's made-up ones). A netsh text with no table at all is refused: the rule would be blind."""
    global _inputs
    if netsh_text is None and netstat_text is None and _inputs is not None and not fresh:
        return _inputs[0], _inputs[1]
    nt = _run(NETSH) if netsh_text is None else netsh_text
    st = _run(NETSTAT) if netstat_text is None else netstat_text
    if 'port exclusion ranges' not in nt.lower() and not parse_excluded(nt):
        raise StartError('the port rule cannot read `netsh.exe int ipv4 show excludedportrange protocol=tcp`: '
                         f'no "Port Exclusion Ranges" table in {nt.strip()[:300]!r}. No game was started.')
    if 'listening' not in st.lower():
        raise StartError('the port rule cannot read `netstat.exe -ano -p TCP`: no LISTENING row in '
                         f'{st.strip()[:300]!r} (Windows always has some). No game was started.')
    ex, busy = parse_excluded(nt), parse_listening(st)
    if netsh_text is None and netstat_text is None:
        _inputs = (ex, busy)
    return ex, busy


def allowed(port, excluded, listening):
    """a Windows game may dial PORT: in 20000-40999, in no excluded range, no Windows program listens on it"""
    return LOW <= port <= HIGH and port not in listening and not any(a <= port <= b for a, b in excluded)


def listen(for_windows, excluded=None, listening=None, tries=400, rand=None):
    """a socket bound to 127.0.0.1 and listening (one peer), on a port by the rule above. For a Windows game the
    inputs are read once per run unless given. Raises StartError when no port in the range is usable."""
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    try:
        if not for_windows:
            s.bind(('127.0.0.1', 0))
            s.listen(1)
            return s
        if excluded is None or listening is None:
            ex, busy = windows_inputs()
            excluded = ex if excluded is None else excluded
            listening = busy if listening is None else listening
        rand = rand or (lambda: LOW + secrets.randbelow(HIGH - LOW + 1))
        bound_fail = 0
        for _ in range(tries):
            p = rand()
            if not allowed(p, excluded, listening):
                continue
            try:
                s.bind(('127.0.0.1', p))
            except OSError:
                bound_fail += 1
                continue
            s.listen(1)
            return s
        free = sum(1 for p in range(LOW, HIGH + 1) if allowed(p, excluded, listening))
        raise StartError(f'no port for the game to dial: {tries} draws in {LOW}-{HIGH} found none outside Windows\' '
                         f'excluded ranges ({len(excluded)} ranges) and its {len(listening)} listening ports that '
                         f'this side could bind ({bound_fail} were taken here); {free} ports of the range are allowed. '
                         'No game was started.')
    except BaseException:
        s.close()
        raise
