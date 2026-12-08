# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The runner (`port/native/driver/drive`): run tests, read traces, print a tree, run the driver's own tests.

  drive run PATH... [-k WORD] [--exe X] [--linux] [--size WxH] [--owner-data] [--pictures off|fail|step] [--keep]
            [--out DIR] [--fake] [--cold] [--repeat N]
  drive smoke [--exe X] [--full] [--linux] [--size WxH] [--owner-data] [--repeat N] [--out DIR]
  drive trace DIR [--html] [--trees]
  drive tree [--exe X] [--linux] [--size WxH] [--owner-data] [--fake] [--page ID]
  drive selftest [-k WORD]
  drive doctor

Tests are plain functions test_*(game) in files test_*.py, run in their file's order. A module may say
START = {...} (Game.start's options: owner_data, size, fake, frames, env, args ...) and SHARE = True (its tests share
one game; by default each gets its own: tests must not depend on each other). A test function with no parameter gets
no game (the driver's own tests). Exit status 0 only when every test passed. One game at a time."""
import argparse
import atexit
import importlib.util
import inspect
import json
import os
import signal
import sys
import time
import traceback

from . import start as st, trace as tracemod
from .errors import DriverError, StartRefused
from .game import DEFAULT_OUT, Game


class Terminated(BaseException):
    """SIGTERM to the runner: unwinds like Ctrl+C, so every game is ended by its PID on the way out"""


def _on_term(signum, frame):
    raise Terminated(f'signal {signum}')


def collect(paths, k=None):
    """[(file, module, [functions])] of test_*.py files (a folder: its test_*.py files, then its sub-folders')"""
    files = []
    for p in paths:
        if os.path.isdir(p):
            top = os.path.abspath(p)
            for d, ds, fs in os.walk(p):
                # (a folder named real/ holds tests that need the real game: run only when named itself)
                ds[:] = sorted(x for x in ds if not x.startswith(('.', '__')) and x != 'real')
                files += [os.path.join(d, f) for f in sorted(fs) if f.startswith('test_') and f.endswith('.py')]
        elif os.path.isfile(p):
            files.append(p)
        else:
            raise SystemExit(f'drive: no test file or folder {p}')
    out = []
    for i, f in enumerate(files):
        name = f'drive_test_{i}_' + os.path.splitext(os.path.basename(f))[0]
        spec = importlib.util.spec_from_file_location(name, f)
        mod = importlib.util.module_from_spec(spec)
        sys.path.insert(0, os.path.dirname(os.path.abspath(f)))
        try:
            spec.loader.exec_module(mod)
        finally:
            sys.path.pop(0)
        fns = [v for n, v in vars(mod).items() if n.startswith('test_') and callable(v)
               and getattr(v, '__module__', None) == name]
        fns.sort(key=lambda fn: fn.__code__.co_firstlineno)
        if k:
            fns = [fn for fn in fns if k in f'{os.path.basename(f)}::{fn.__name__}']
        if fns:
            out.append((f, mod, fns))
    return out


def failure_words(e, fn):
    """an assertion's or an error's message, with the test's line"""
    if isinstance(e, DriverError):
        return e.message, type(e).__name__
    tb = traceback.extract_tb(e.__traceback__)
    mine = [fr for fr in tb if os.path.abspath(fr.filename) == os.path.abspath(inspect.getsourcefile(fn))]
    fr = mine[-1] if mine else (tb[-1] if tb else None)
    at = f'{os.path.relpath(fr.filename)}:{fr.lineno}: {fr.line}' if fr else ''
    if isinstance(e, AssertionError):
        return (f'assertion failed at {at}' + (f'\n  {e}' if str(e) else '')
                + '\n  (an assert reads the game once; expect(locator).value(...)/.count(...) waits before it '
                  'fails)'), 'AssertionError'
    return f'{type(e).__name__}: {e}\n  at {at}\n' + ''.join(traceback.format_exception(e)[-6:]), type(e).__name__


def run_tests(paths, k=None, opts=None, out=None, keep=False, quiet=False, hooks=None, release=True):
    """runs the tests; returns (results, exit status). HOOKS: {'begin': fn(game), 'end': fn(game)} around each test
    that has a game of its own (the smoke test's health: piconet_driver/health.py); 'end' runs only after a pass and
    may end the game itself"""
    opts = dict(opts or {})
    os.environ['DRIVE_START_OPTS'] = json.dumps({k: v for k, v in opts.items() if k != 'fake'})   # (tests that start
    run = time.strftime('%m%d-%H%M%S')                                                            # a runner of their own)
    out = out or os.path.join(DEFAULT_OUT, run)
    os.makedirs(out, exist_ok=True)
    groups = collect(paths, k)
    results = []
    n_tests = sum(len(fns) for _, _, fns in groups)
    if not quiet:
        print(f'drive: {n_tests} tests in {len(groups)} files -> {out}', flush=True)
    resf = open(os.path.join(out, 'results.txt'), 'a', encoding='utf-8')
    t_all = time.monotonic()
    try:
        for f, mod, fns in groups:
            mopts = dict(opts)
            mopts.update(getattr(mod, 'START', None) or {})
            share = bool(getattr(mod, 'SHARE', False))
            holder = {'game': None} if share else None
            try:
                for fn in fns:
                    r = run_one(f, fn, mopts, out, keep, holder, hooks)
                    results.append(r)
                    line = (f'{"PASS" if r["status"] == "passed" else "REFUSED" if r.get("refused") else "FAIL"}  '
                            f'{r["test"]}  {r.get("frames", 0)} frames  {r["seconds"]:.1f} s')
                    resf.write(line + (f'  trace {r["trace"]}' if r.get('trace') else '') + '\n')
                    resf.flush()
                    print(line, flush=True)
                    if r['status'] != 'passed':
                        print(tracemod.indent(r['message'], 4), flush=True)
                        if r.get('sandbox', '').startswith('kept'):
                            print(f'    sandbox {r["sandbox"]}', flush=True)
                    if r.get('refused'):        # (the owner plays, or 8 or more games run: no further game starts)
                        raise r['refused']
            finally:
                if holder and holder['game'] is not None:
                    holder['game'].close(passed=not keep)
    finally:
        for line in (st.release_programs(keep=keep) if release else []):
            if not quiet:
                print(f'drive: {line}', flush=True)
        npass = sum(1 for r in results if r['status'] == 'passed')
        summary = f'drive: {npass} of {n_tests} passed in {time.monotonic() - t_all:.1f} s'
        if len(results) < n_tests:
            summary += f' ({n_tests - len(results)} not run)'
        resf.write(summary + '\n')
        resf.close()
        print(summary, flush=True)
    return results, 0 if npass == n_tests and n_tests > 0 else 1


def stats(xs):
    """(min, median, max) of a list of numbers; (None, None, None) for none"""
    xs = sorted(x for x in xs if x is not None)
    if not xs:
        return None, None, None
    n = len(xs)
    med = xs[n // 2] if n % 2 else (xs[n // 2 - 1] + xs[n // 2]) / 2
    return xs[0], med, xs[-1]


def repeat_table(runs):
    """the repeat's table: one line a test, its passes of its runs and its seconds' and frames' min, median and max.
    RUNS: [results of one run, ...]"""
    order, by = [], {}
    for results in runs:
        for r in results:
            if r['test'] not in by:
                order.append(r['test'])
                by[r['test']] = []
            by[r['test']].append(r)
    w = max([len(t) for t in order] + [4])
    lines = [f'{"test":<{w}}  passed   seconds min / median / max     frames min / median / max',]
    for t in order:
        rs = by[t]
        npass = sum(1 for r in rs if r['status'] == 'passed')
        s0, s1, s2 = stats([r['seconds'] for r in rs])
        f0, f1, f2 = stats([r.get('frames') for r in rs])
        fr = f'{f0:>6} / {f1:>6} / {f2:>6}' if f0 is not None else '     - /      - /      -'
        lines.append(f'{t:<{w}}  {npass:>2} of {len(rs):<2}  {s0:>7.1f} / {s1:>7.1f} / {s2:>7.1f}   {fr}')
        for r in rs:
            if r['status'] != 'passed':
                lines.append(f'{"":<{w}}    failed: {r.get("trace", "")}: {(r.get("message") or "").splitlines()[0][:160]}')
    return lines


def run_repeated(paths, k=None, opts=None, out=None, keep=False, repeat=1):
    """the same tests REPEAT times, each time into OUT/rN (flakiness measured, not guessed): every run's lines as
    run_tests prints them, then the table (also OUT/repeat.txt). Exit status 0 only when every test passed every time."""
    if repeat <= 1:
        return run_tests(paths, k, opts, out, keep)
    out = out or os.path.join(DEFAULT_OUT, time.strftime('%m%d-%H%M%S'))
    os.makedirs(out, exist_ok=True)
    runs, rc = [], 0
    try:
        for i in range(1, repeat + 1):
            print(f'drive: --repeat: run {i} of {repeat}', flush=True)
            results, r = run_tests(paths, k, opts, os.path.join(out, f'r{i}'), keep)
            runs.append(results)
            rc = rc or r
    finally:
        lines = [f'drive: --repeat {repeat}: {len(runs)} runs -> {out}'] + repeat_table(runs)
        with open(os.path.join(out, 'repeat.txt'), 'w', encoding='utf-8') as f:
            f.write('\n'.join(lines) + '\n')
        print('\n'.join(lines), flush=True)
    if len(runs) < repeat:
        rc = 1
    return runs, rc


SMOKE = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'smoke')


def smoke_parts():
    """smoke/parts.py's PARTS (name, [files], -k or None, what) and its LAND set"""
    spec = importlib.util.spec_from_file_location('drive_smoke_parts', os.path.join(SMOKE, 'parts.py'))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def run_smoke(opts, full=False, out=None, keep=False, repeat=1, only=None):
    """drive smoke: the smoke test's parts (smoke/parts.py), each its own test files and games, the health hooks around
    every game (piconet_driver/health.py); one table: part, pass or fail, frames, seconds, the trace folders. Exit
    status 0 only when every part passed (every time, with --repeat)."""
    from . import health
    mod = smoke_parts()
    names = [p[0] for p in mod.PARTS]
    chosen = only or (names if full else list(mod.LAND))
    unknown = [n for n in chosen if n not in names]
    if unknown:
        print(f'drive smoke: no part {", ".join(unknown)}; the parts: {", ".join(names)}')
        return 2
    out = out or os.path.join(DEFAULT_OUT, 'smoke-' + time.strftime('%m%d-%H%M%S'))
    os.makedirs(out, exist_ok=True)
    driver = os.path.dirname(SMOKE)
    hooks = {'begin': health.begin, 'end': health.end}
    rows = {n: [] for n in chosen}          # part: [(passed, frames, seconds, traces, tests passed, tests)]
    t_all = time.monotonic()
    print(f'drive smoke: {"the full set" if full else "the land set"}: {", ".join(chosen)}'
          + (f', {repeat} times' if repeat > 1 else '') + f' -> {out}', flush=True)
    done = True
    try:
        for i in range(1, repeat + 1):
            for p in mod.PARTS:
                if p[0] not in chosen:
                    continue
                name, files, k = p[0], [os.path.join(driver, f) for f in p[1]], p[2]
                why = (getattr(mod, 'NOT_ON_LINUX', {}) if opts.get('linux') else {}).get(name)
                if why and not only:            # (asked by --part: run all the same)
                    if i == 1:
                        print(f'drive smoke: part {name}: not run on Linux: {why}', flush=True)
                    rows[name].append({'passed': True, 'skipped': why, 'frames': 0, 'seconds': 0.0, 'traces': [],
                                       'tests': '-'})
                    continue
                pout = os.path.join(out, f'r{i}' if repeat > 1 else '', name)
                print(f'drive smoke: part {name}' + (f' (run {i})' if repeat > 1 else '') + f': {p[3]}', flush=True)
                t0 = time.monotonic()
                results, rc = run_tests(files, k, opts, pout, keep, hooks=hooks, release=False)
                traces = [r['trace'] for r in results if r['status'] != 'passed' and r.get('trace')]
                rows[name].append({'passed': rc == 0, 'frames': sum(r.get('frames', 0) for r in results),
                                   'seconds': round(time.monotonic() - t0, 1), 'traces': traces or [pout],
                                   'tests': f'{sum(1 for r in results if r["status"] == "passed")}/{len(results)}'})
    except (KeyboardInterrupt, Terminated):
        done = False
        raise
    finally:
        for line in st.release_programs(keep=keep):
            print(f'drive: {line}', flush=True)
        lines = smoke_table(rows, repeat, time.monotonic() - t_all)
        with open(os.path.join(out, 'smoke.txt'), 'w', encoding='utf-8') as f:
            f.write('\n'.join(lines) + '\n')
        print('\n'.join(lines), flush=True)
    ok = done and all(r and all(x['passed'] for x in r) and len(r) == repeat for r in rows.values())
    return 0 if ok else 1


def warm_linux(exe, runs=1, out=None):
    """drive warm-linux: the Linux start's warm cache made (start.py linux_warm_cache gives it to every Linux game):
    the Linux program run with APP_PREPGFX_EXIT=1 (app_prepgfx.c: it ends once the graphics are prepared and the
    stamps written; the start check's way for a new runtime), each game at most the house's 3 minutes, its cache kept
    as the next run's start (PARTIAL), until the plain look's stamp is written: then it is the runtime's whole cache.
    One line a run: the preparation's last progress line. Exit 0 when the whole cache exists."""
    import re
    import shutil
    whole, partial = st.linux_warm_dir()
    if os.path.isfile(os.path.join(whole, 'pipelines-plain.stamp')):
        print(f'drive warm-linux: a whole cache for this runtime exists: {whole}')
        return 0
    out = out or os.path.join(DEFAULT_OUT, 'warm-linux-' + time.strftime('%m%d-%H%M%S'))
    st.warming[0] = True
    for i in range(1, runs + 1):
        g = Game.start(linux=True, exe=exe, name=f'warm-linux-{i}', pictures='off', trace=os.path.join(out, f'run{i}'),
                       env={'APP_PREPGFX_EXIT': '1'})
        aur = os.path.join(g.sandbox.path, 'local', 'cache', 'piconet', 'aur')
        ended = None
        try:
            while time.monotonic() < g.deadline - 15:
                try:
                    g.advance(600)                      # (the frames pass while the game prepares; it ends itself)
                except DriverError as e:
                    ended = e
                    break
        finally:
            end = g.close(passed=False)
        with open(g.trace.log_path, encoding='utf-8', errors='replace') as f:
            log = f.read()
        lines = re.findall(r'prepgfx: [^\n]*', log)
        print(f'drive warm-linux: run {i}: {lines[-1] if lines else "no prepgfx line"}'
              + (f' (the game ended: {type(ended).__name__})' if ended else ''), flush=True)
        if os.path.isdir(aur):
            if os.path.isdir(partial):
                shutil.rmtree(partial)
            os.makedirs(os.path.dirname(partial), exist_ok=True)
            shutil.copytree(aur, partial, symlinks=True)
        if g.sandbox and os.path.isdir(g.sandbox.path):
            g.sandbox.remove()
        if os.path.isfile(os.path.join(partial, 'pipelines-plain.stamp')):
            os.rename(partial, whole)
            print(f'drive warm-linux: the whole cache: {whole}')
            return 0
    print(f'drive warm-linux: not whole after {runs} runs; the partial cache kept for the next: {partial}')
    return 1


def smoke_table(rows, repeat, wall_s):
    """the smoke test's table: one line a part"""
    w = max([len(n) for n in rows] + [4])
    lines = []
    if repeat <= 1:
        lines.append(f'{"part":<{w}}  result  tests   frames   seconds  traces')
        for n, rs in rows.items():
            if not rs:
                lines.append(f'{n:<{w}}  -       not run')
                continue
            r = rs[0]
            if r.get('skipped'):
                lines.append(f'{n:<{w}}  -       not run here: {r["skipped"]}')
                continue
            lines.append(f'{n:<{w}}  {"pass" if r["passed"] else "FAIL":<6}  {r["tests"]:<5} {r["frames"]:>8}  '
                         f'{r["seconds"]:>8.1f}  {" ".join(r["traces"])}')
    else:
        lines.append(f'{"part":<{w}}  passed    seconds min / median / max      frames min / median / max')
        for n, rs in rows.items():
            s0, s1, s2 = stats([r['seconds'] for r in rs])
            f0, f1, f2 = stats([r['frames'] for r in rs])
            npass = sum(1 for r in rs if r['passed'])
            if s0 is None:
                lines.append(f'{n:<{w}}  -  not run')
                continue
            lines.append(f'{n:<{w}}  {npass:>2} of {len(rs):<2}  {s0:>7.1f} / {s1:>7.1f} / {s2:>7.1f}   '
                         f'{f0:>6} / {f1:>6} / {f2:>6}')
            for r in rs:
                if not r['passed']:
                    lines.append(f'{"":<{w}}    failed: {" ".join(r["traces"])}')
    passed = all(r and all(x['passed'] for x in r) for r in rows.values())
    lines.append(f'drive smoke: {"PASS" if passed else "FAIL"} in {wall_s:.1f} s')
    return lines


def run_one(f, fn, opts, out, keep, holder, hooks=None):
    """one test. HOLDER: {'game': ...} when the module's tests share one game (kept open while they pass); HOOKS as
    run_tests'"""
    name = f'{os.path.basename(f)}::{fn.__name__}'
    tdir = os.path.join(out, os.path.splitext(os.path.basename(f))[0],
                        'shared' if holder is not None else fn.__name__)
    takes_game = len(inspect.signature(fn).parameters) > 0
    t0 = time.monotonic()
    rec = {'test': name, 'status': 'failed', 'seconds': 0.0}
    game = holder['game'] if holder else None
    frames0 = 0
    try:
        if takes_game:
            if game is None:
                game = Game.start(trace=tdir if holder is None else f'{tdir}-{fn.__name__}', name=name, **opts)
                if holder is not None:
                    holder['game'] = game
            frames0 = game.frame
            rec['trace'] = game.trace.dir
            game.trace.begin_step(f'{fn.__name__}(game)', f'{os.path.relpath(f)}:{fn.__code__.co_firstlineno}')
            hooks_here = hooks if holder is None else None
            if hooks_here and hooks_here.get('begin'):
                game.trace.begin_step('the runner\'s begin hook', 'the runner')
                hooks_here['begin'](game)
                game.trace.begin_step(f'{fn.__name__}(game)', f'{os.path.relpath(f)}:{fn.__code__.co_firstlineno}')
            fn(game)
            if game.failed:
                raise DriverError('the game failed during the test (see the trace)')
            if hooks_here and hooks_here.get('end'):
                game.trace.begin_step('the runner\'s end hook', 'the runner')
                rec['health'] = hooks_here['end'](game)
        else:
            fn()
        rec['status'] = 'passed'
    except (KeyboardInterrupt, Terminated) as e:
        rec['message'] = f'interrupted ({type(e).__name__}: {e}): the game was ended by its PID'
        _finish(rec, game, t0, frames0, passed=False, keep=keep, kind='interrupted', holder=holder)
        raise
    except StartRefused as e:       # (before a game: the run stops here, run_tests raises it on)
        rec['message'], rec['kind'], rec['refused'] = e.message, 'StartRefused', e
    except BaseException as e:      # (an assert, a driver error, any exception: the test failed)
        if isinstance(e, SystemExit):
            e = RuntimeError(f'the test called exit ({e.code})')
        rec['message'], rec['kind'] = failure_words(e, fn)
        if game is not None and game.trace is not None and 'trace: ' not in rec['message']:
            rec['message'] += f'\n  trace: {game.trace.dir}  (drive trace {game.trace.dir})'
    _finish(rec, game, t0, frames0, passed=rec['status'] == 'passed', keep=keep, kind=rec.get('kind'),
            holder=holder)
    return rec


def _finish(rec, game, t0, frames0, passed, keep, kind=None, holder=None):
    if game is not None:
        rec['frames'] = game.frame - frames0
        rec['trace'] = game.trace.dir
        if not passed and kind != 'interrupted':
            game.failed = True
            try:
                game.failure_snapshot(rec.get('message', ''), kind or 'failed')
            except Exception as e:
                rec['message'] = rec.get('message', '') + f'\n  (the failure\'s snapshot failed: {e})'
        if holder is None or not passed:
            end = game.close(passed=passed and not keep, quit=kind != 'interrupted')
            if holder is not None:
                holder['game'] = None           # (a failed shared game is ended; the next test gets a new one)
            rec['end'] = game._end_words(end)
            rec['sandbox'] = end.get('sandbox', '')
            if end.get('program_changed'):
                rec['status'] = 'failed'
                rec['message'] = (rec.get('message', '') + '\n  the game wrote into the run\'s shared program folder '
                                  f'({game.program.dir}), which no game may change: {end["program_changed"]}')
            if not end.get('game_gone', True):
                rec['status'] = 'failed'
                rec['message'] = rec.get('message', '') + f'\n  THE GAME MAY STILL RUN: {rec["end"]}'
            if keep and game.sandbox and rec['sandbox'] == 'deleted':
                rec['sandbox'] = f'kept (--keep): {game.sandbox.path}'
    rec['seconds'] = round(time.monotonic() - t0, 2)
    if game is not None:
        res = dict(rec)
        res['start'] = dict(game.start_info or {})
        res['hello'] = {k: v for k, v in (game.hello or {}).items() if k != 'mac'}
        with open(os.path.join(game.trace.dir, 'result.json'), 'w', encoding='utf-8') as fh:
            json.dump(res, fh, indent=1, ensure_ascii=False)


def start_opts(a):
    o = {}
    if a.exe:
        o['exe'] = a.exe
    if a.linux:
        o['linux'] = True
    if a.size:
        if a.size != '2560x1440':
            print(f'drive: --size {a.size}: the owner\'s size is 2560x1440 (CHECK RULES); taken as given')
        o['size'] = a.size
    if a.owner_data:
        o['owner_data'] = True
    if getattr(a, 'fake', False):
        o['fake'] = {}
    if getattr(a, 'pictures', None):
        o['pictures'] = a.pictures
    if getattr(a, 'cold', False):
        o['cold'] = True
    return o


def main(argv=None):
    signal.signal(signal.SIGTERM, _on_term)
    atexit.register(st.end_all, 'the runner ended')
    ap = argparse.ArgumentParser(prog='drive', description=__doc__.split('\n\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)

    def game_args(p):
        p.add_argument('--exe', help='a build folder or piconet-native.exe (default: the newest landed build)')
        p.add_argument('--linux', action='store_true', help='the Linux build (--exe) in the Xvfb wrapper')
        p.add_argument('--size', help='2560x1440: the owner\'s size (CHECK RULES)')
        p.add_argument('--owner-data', action='store_true', help='a throwaway copy of the owner\'s data')
        p.add_argument('--fake', action='store_true', help='the fake game instead of the program')
        p.add_argument('--cold', action='store_true', help='an empty Aurora cache')
    r = sub.add_parser('run', help='run tests')
    r.add_argument('paths', nargs='+')
    r.add_argument('-k', help='only tests whose FILE::NAME has this word')
    game_args(r)
    r.add_argument('--pictures', choices=('off', 'fail', 'step'), default='step')
    r.add_argument('--keep', action='store_true', help='keep every sandbox, passed or not')
    r.add_argument('--out', help='the run\'s folder (default ~/projects/mode-notes/driver-runs/TIME)')
    r.add_argument('--repeat', type=int, default=1, metavar='N',
                   help='the same tests N times (OUT/r1 ...), then one table: passes, seconds and frames per test')
    sm = sub.add_parser('smoke', help='the smoke test (smoke/parts.py): one table, exit 0 when every part passed')
    game_args(sm)
    sm.add_argument('--full', action='store_true', help='every part (a release or a nightly run), not the land set')
    sm.add_argument('--part', action='append', help='only this part (again for more)')
    sm.add_argument('--pictures', choices=('off', 'fail', 'step'), default='fail')
    sm.add_argument('--keep', action='store_true')
    sm.add_argument('--out')
    sm.add_argument('--repeat', type=int, default=1, metavar='N')
    wl = sub.add_parser('warm-linux', help='make the Linux start\'s warm Aurora cache (APP_PREPGFX_EXIT runs)')
    wl.add_argument('--exe', required=True)
    wl.add_argument('--runs', type=int, default=1)
    wl.add_argument('--out')
    t = sub.add_parser('trace', help='read a trace')
    t.add_argument('dir')
    t.add_argument('--html', action='store_true', help='write DIR/trace.html (one self-contained page)')
    t.add_argument('--trees', action='store_true', help='every step\'s tree in the text')
    tr = sub.add_parser('tree', help='start a game, print its tree, end it')
    game_args(tr)
    tr.add_argument('--page', help='wait for this page first')
    sub.add_parser('doctor', help='check this PC for the driver (run it first): one line a check')
    s = sub.add_parser('selftest', help='the driver\'s own tests (no game)')
    s.add_argument('-k')
    s.add_argument('--out')
    a = ap.parse_args(argv)
    try:
        if a.cmd == 'run':
            if a.repeat < 1:
                print('drive: --repeat N takes 1 or more')
                return 2
            _, rc = run_repeated(a.paths, a.k, start_opts(a), a.out, a.keep, a.repeat)
            return rc
        if a.cmd == 'smoke':
            if a.repeat < 1:
                print('drive: --repeat N takes 1 or more')
                return 2
            return run_smoke(start_opts(a), a.full, a.out, a.keep, a.repeat, a.part)
        if a.cmd == 'warm-linux':
            return warm_linux(a.exe, a.runs, a.out)
        if a.cmd == 'trace':
            if not os.path.isfile(os.path.join(a.dir, 'steps.jsonl')):
                print(f'drive: {a.dir} has no steps.jsonl (a trace is one test\'s folder: RUN/FILE/TEST)')
                return 2
            print(tracemod.text(a.dir, all_trees=a.trees))
            if a.html:
                p = tracemod.write_html(a.dir)
                print(f'html: {p} ({os.path.getsize(p)} bytes)')
            return 0
        if a.cmd == 'tree':
            o = start_opts(a)
            o['pictures'] = 'off'
            with Game.start(name='tree', **o) as g:
                if a.page:
                    g.wait(page=a.page, frames=1800)
                else:
                    g.wait(still=30, frames=1800)
                print(g.tree().outline())
                print(f'trace: {g.trace.dir}')
            return 0
        if a.cmd == 'doctor':
            from . import doctor
            return doctor.run()
        if a.cmd == 'selftest':
            here = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'selftest')
            sb = None
            if a.out:
                out = a.out
                os.makedirs(out, exist_ok=True)
            else:       # (its own folder, deleted by the sandbox's guards when every test passed)
                tok = os.urandom(8).hex()
                sb = st.Sandbox(DEFAULT_OUT, f'selftest-{time.strftime("%m%d-%H%M%S")}-{tok[:6]}', tok)
                out = sb.path
            os.environ['DRIVE_TMP'] = out      # (the selftest's own folders and traces: selftest/helpers.py)
            _, rc = run_tests([here], a.k, {}, out, False)
            if sb is not None:
                ok, why = sb.remove() if rc == 0 else (False, 'a test failed')
                print(f'drive: the selftest\'s folder {"deleted (every test passed)" if ok else f"kept ({why}): {out}"}')
            return rc
    except (KeyboardInterrupt, Terminated) as e:
        st.end_all(f'interrupted: {e}')
        print(f'drive: interrupted ({type(e).__name__}); every game this runner started was ended by its PID')
        return 130
    except StartRefused as e:
        print(f'drive: stopped, exit {e.rc}: a start was refused before any game of it ran ({e.message.splitlines()[0]})')
        return e.rc
    except DriverError as e:
        print(f'drive: {e}')
        return 1
    finally:
        st.end_all('the runner ends')
    return 0
