# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""`drive doctor`: what a new agent runs first. Each check is one line: `ok`, `note` (works, worth knowing) or `FIX`
(with what to do). Exit status 0 when nothing says FIX. Reads only; starts no game."""
import glob
import os
import shutil
import subprocess
import sys
import time

from . import ports, start as st
from .errors import StartError


def _line(kind, what, words):
    print(f'{kind:4} {what}: {words}', flush=True)
    return kind


def _knows_driver(exe):
    """the program has the driver's game side (its key's name is in it): a read of the file, no start"""
    try:
        with open(exe, 'rb') as f:
            return b'PICONET_DRIVER_KEY' in f.read()
    except OSError:
        return None


def newest_build():
    out = subprocess.run(['bash', '-c', f'. {st.TOOLS}/land-lib.sh && current_build /mnt/d/FZero/menu-dev'],
                         capture_output=True, text=True, timeout=60)
    return out.stdout.strip()


def run():
    said = []
    say = lambda *a: said.append(_line(*a))   # noqa: E731
    v = sys.version_info
    say('ok' if v >= (3, 8) else 'FIX', 'python', f'{sys.version.split()[0]} ({sys.executable})'
        + ('' if v >= (3, 8) else ': the driver needs 3.8 or newer'))
    for tool in ('tasklist.exe', 'powershell.exe', 'netsh.exe', 'netstat.exe', 'robocopy.exe', 'wslpath'):
        p = shutil.which(tool)
        say('ok' if p else 'FIX', tool, p or 'not on PATH: Windows games need it (WSL interop off? see /etc/wsl.conf)')
    b = newest_build()
    if not b:
        say('FIX', 'newest landed build', 'none in /mnt/d/FZero/menu-dev/builds: give --exe a build (a build-fast.sh '
            'OUT/win or a folder with piconet-native.exe)')
    else:
        k = _knows_driver(os.path.join(b, 'piconet-native.exe'))
        say('ok' if k else 'note', 'newest landed build', b + (': knows --driver' if k else
            ': does NOT know --driver yet (landed before the driver): give --exe a build of a branch with it, e.g. '
            'port/native/build-fast.sh win -> ~/projects/fastbuild-NAME/win'))
    for name, path in (('disc (Windows)', st.DISC_WIN.replace('D:/', '/mnt/d/')), ('disc (Linux)', st.DISC_LINUX)):
        say('ok' if os.path.exists(path) else 'FIX', name, path + ('' if os.path.exists(path) else
            ': missing: every test game reads the owner\'s ISO there (start.py DISC_*)'))
    try:
        free = os.statvfs('/mnt/d').f_bavail * os.statvfs('/mnt/d').f_frsize / 1e9
        say('ok' if free >= st.MIN_FREE_GB else 'FIX', 'free space on D:', f'{free:.0f} GB' + (
            '' if free >= st.MIN_FREE_GB else f': under {st.MIN_FREE_GB} GB the driver refuses to start; delete old run '
            'folders, one literal path each'))
    except OSError as e:
        say('FIX', 'free space on D:', f'/mnt/d cannot be read ({e})')
    try:
        cap = st.game_cap()
        n, games, _ = st.count_games()
        say('ok' if games < cap else 'note', 'game cap', f'{games} games run now ({n} piconet-native.exe processes); a '
            f'start needs fewer than DRIVE_GAME_CAP={cap} (default {st.GAME_CAP_DEFAULT}; the session\'s rule may set '
            'it)' + ('' if games < cap else ': a start would wait for a slot now'))
    except StartError as e:
        say('FIX', 'game cap', str(e))
    try:
        ex, busy = ports.windows_inputs(fresh=True)
        free = sum(1 for p in range(ports.LOW, ports.HIGH + 1) if ports.allowed(p, ex, busy))
        say('ok' if free > 1000 else 'FIX', 'port rule', f'{len(ex)} excluded ranges, {len(busy)} Windows listeners; '
            f'{free} ports of {ports.LOW}-{ports.HIGH} allowed' + ('' if free > 1000 else
            ': too few: Windows excludes most of the range (netsh int ipv4 show excludedportrange protocol=tcp)'))
    except StartError as e:
        say('FIX', 'port rule', str(e))
    for name, path, why in (('warm Aurora cache', None, ''), ('owner data (--owner-data)', st.OWNER_DATA, 'CHECK RULES'),
                            ('owner size runtime (--size)', st.SIZE_RT, 'CHECK RULES')):
        if path is None:
            caches = sorted(glob.glob('/mnt/d/FZero/menu-dev/aur-*'))
            say('ok' if caches else 'note', name, caches[-1] if caches else 'none: every game compiles its pipelines cold')
            continue
        say('ok' if os.path.isdir(path) else 'FIX', name, path + ('' if os.path.isdir(path) else f': missing ({why})'))
    ok_rt = all(os.path.exists(os.path.join(st.LINUX_RT, f)) for f in ('libaurora-present.so', 'fonts'))
    say('ok' if ok_rt else 'FIX', 'Linux runtime', st.LINUX_RT + ('' if ok_rt else ': no libaurora-present.so or fonts'))
    if os.access(st.XWRAP, os.X_OK):
        t0 = time.monotonic()
        r = subprocess.run([st.XWRAP, 'true'], capture_output=True, text=True, timeout=60, stdin=subprocess.DEVNULL,
                           env=dict(os.environ, XWRAP_DPY=str(st.free_display())))   # (a free display, as a game's)
        say('ok' if r.returncode == 0 else 'FIX', 'Linux wrapper', f'{st.XWRAP}: '
            + (f'its own Xvfb starts ({time.monotonic() - t0:.1f} s)' if r.returncode == 0 else
               f'exit {r.returncode}: {(r.stdout + r.stderr).strip()[:200]}'))
    else:
        say('FIX', 'Linux wrapper', f'{st.XWRAP} is missing: --linux cannot run')
    bad = said.count('FIX')
    print(f'drive doctor: {bad} to fix' + (' (each FIX line says what to do)' if bad else
          '; next: drive selftest, then drive run port/native/driver/tests/test_example.py --fake'))
    return 1 if bad else 0
