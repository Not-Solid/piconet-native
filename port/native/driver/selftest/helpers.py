# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""What the driver's own tests share: a folder of their own, a fake game, an expected failure, a PID's end."""
import itertools
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from piconet_driver import Game  # noqa: E402

DRIVER = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DRIVE = os.path.join(DRIVER, 'drive')
_n = itertools.count(1)


def tmp(name):
    """a new folder for one test under the selftest's run folder (DRIVE_TMP)"""
    base = os.environ.get('DRIVE_TMP') or os.path.join(os.path.expanduser('~/projects/mode-notes/driver-runs'),
                                                       'selftest-' + time.strftime('%m%d-%H%M%S'))
    p = os.path.join(base, 'tmp', f'{name}-{os.getpid()}-{next(_n)}')
    os.makedirs(p)
    return p


def fake(name, pictures='off', **opts):
    """a fake game; opts are fake_game.py's switches (misbehave=, on=, nth=, proto=, slow_ms=, free=)"""
    kw = {k: opts.pop(k) for k in ('watchdog_s', 'frames', 'start_bound_s', 'cap_s') if k in opts}
    return Game.start(fake=opts, trace=os.path.join(tmp(name), 'trace'), name=name, pictures=pictures, **kw)


def fails(kind, fn, *a, **k):
    """the exception FN raises, which must be a KIND"""
    try:
        fn(*a, **k)
    except kind as e:
        return e
    except Exception as e:
        raise AssertionError(f'expected {kind.__name__}, got {type(e).__name__}: {e}')
    raise AssertionError(f'expected {kind.__name__}, nothing was raised')


def has(text, *parts):
    """every part is in TEXT (the message is shown when one is not)"""
    for p in parts:
        assert p in text, f'{p!r} is not in the message:\n{text}'


def gone(pid, within_s=5.0):
    t0 = time.monotonic()
    while time.monotonic() - t0 < within_s:
        if not os.path.exists(f'/proc/{pid}'):
            return True
        try:
            with open(f'/proc/{pid}/stat') as f:
                if f.read().rsplit(')', 1)[1].split()[0] == 'Z':
                    return True      # (a zombie: ended, not yet reaped by its parent)
        except OSError:
            return True
        time.sleep(0.05)
    return False
