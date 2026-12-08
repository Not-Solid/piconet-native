# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The game under test: start it, find things, act as a player, wait in frames, check, and end it by its PID.

    game = Game.start()                      # (the runner does this for each test and always ends it)
    game.row("ONLINE").press()
    game.wait(page="online")
    assert game.slots().count == 30
"""
import inspect
import json
import os
import shutil
import sys
import time

from . import conn as connmod
from . import classic as classicmod, locate, start as st, trace as tracemod, wire
from .errors import (DriverError, GameEnded, GameHung, GameRefused, HandshakeError, LocatorError, ProtocolError,
                     StartError, WaitTimeout)
from .locate import View, view, words

PKG = os.path.dirname(os.path.abspath(__file__))
FAKE = os.path.join(PKG, 'fake_game.py')
DEFAULT_OUT = os.path.expanduser('~/projects/mode-notes/driver-runs')
PAD_BUTTONS = ('a', 'b', 'x', 'y', 'back', 'guide', 'start', 'ls', 'rs', 'lb', 'rb', 'dup', 'ddown', 'dleft', 'dright')


def _usage(g):
    """the program's usage text in its log, when it printed one (a word it does not know)"""
    try:
        with open(g.trace.log_path, 'rb') as f:
            text = f.read(262144)
    except OSError:
        return b'--driver'
    i = text.find(b'piconet-native [FILE..]')
    return text[i:i + 4096] if i >= 0 else b'--driver'


def caller():
    """file:line of the test's own call (the first frame outside this package)"""
    for fr in inspect.stack()[2:]:
        f = os.path.abspath(fr.filename)
        if not f.startswith(PKG + os.sep):
            rel = os.path.relpath(f)
            return f'{f if rel.startswith("..") else rel}:{fr.lineno}'
    return '?'


def step(fn):
    """a public call: one step of the trace (nested calls belong to the outer step); at its end the step's tree and,
    with pictures=step, a small picture"""
    def wrapped(self, *a, **k):
        g = self if isinstance(self, Game) else self.game
        if g._depth:
            return fn(self, *a, **k)
        args = ', '.join([repr(x) for x in a] + [f'{x}={v!r}' for x, v in k.items()])
        g.trace.begin_step(f'{self._name() if not isinstance(self, Game) else "game"}.{fn.__name__}({args})', caller())
        g._depth += 1
        g._step_tree = False
        try:
            out = fn(self, *a, **k)
        finally:
            g._depth -= 1
        if g.conn and g.conn.closed_why is None and fn.__name__ not in ('close',):
            g._end_of_step()
        return out
    wrapped.__name__ = fn.__name__
    wrapped.__doc__ = fn.__doc__
    return wrapped


class Game:
    """one game, started by this client (Game.start) and ended by it (close), whatever happens in between"""

    def __init__(self):
        self.conn = None
        self.proc = None
        self.sandbox = None
        self.trace = None
        self.frame = 0
        self.hello = {}
        self.ready = {}
        self.events = []
        self._depth = 0
        self._step_tree = False
        self._pads = {}
        self.mouse = Mouse(self)
        self.frames_default = 600
        self.watchdog_s = 20.0
        self.per_frame_s = 0.05
        self.deadline = float('inf')
        self.perf_reset()
        self.closed = None
        self.slot_lock = None
        self.out_dir = None          # the game's PICONET_DRIVER_OUT, this side's path
        self.out_game = None         # the same folder as the game names it
        self.platform = None
        self.start_info = {}
        self.failed = False
        self.shots = 0
        self.program = None          # the run's staged Windows program (start.Program), shared by its games
        self.classic_log = None      # Classic (--original-game): the original game's mode from its log (classic.py)

    # --- start and end
    @classmethod
    def start(cls, exe=None, linux=False, size=None, owner_data=False, fake=None, pictures='step', trace=None,
              name='game', env=None, args=None, frames=600, cap_s=170.0, watchdog_s=None, cold=False,
              sandbox_root=None, start_bound_s=None, settings=None, user_files=None, doc_files=None,
              local_files=None):
        """a new game, connected and ready. exe: a build folder or program (default: menu-dev's newest landed build,
        read only); linux: the Linux build (exe needed) in the Xvfb wrapper; size "2560x1440": the owner's size
        (CHECK RULES runtime); owner_data: a throwaway copy of the owner's data; fake: options of the fake game (a dict)
        instead of the program; trace: the trace's folder; frames: the default frames a find or wait waits;
        cap_s: the wall-clock cap of the whole game (the house's 3 minutes); settings: settings.json members merged in
        before the start, as a player who had set them (never playerKey or discPath); user_files (Windows): {path under
        the user folder recomp-user, e.g. "Config/GCPadNew.ini": its text}, as a player who had set controllers up;
        doc_files (Windows): {path under the documents root, e.g. "Piconet/Saves/8P-GFZE-f_zero.dat.gci": its bytes},
        as a player whose files a game before this one wrote (a test makes them in a game of its own first);
        local_files (Windows): {path under the local data root, e.g. "Piconet/Cache/emblems/emblems.slots": its bytes}, as
        a player whose program kept them there (the lobby's emblem cache: a replay's seats' pictures)."""
        g = cls()
        # (Linux draws on lavapipe, on the CPU: a picture while pipelines compile took over 20 s on a busy PC; a real
        # hang is cut sooner by the game's own hang event either way)
        g.frames_default, g.watchdog_s = frames, watchdog_s or (60.0 if linux else 20.0)
        token = os.urandom(8).hex()
        safe = ''.join(c if c.isalnum() or c in '._-' else '-' for c in name)[:60]
        run = f'{time.strftime("%m%d-%H%M%S")}-{safe}-{token[:6]}'
        g.trace = tracemod.Trace(trace or os.path.join(DEFAULT_OUT, run), test=name, pictures=pictures)
        if '--original-game' in (args or []):
            g.classic_log = classicmod.ClassicLog(g.trace.log_path)
        g.trace.begin_step('Game.start(' + ', '.join(f'{k}={v!r}' for k, v in (
            ('exe', exe), ('linux', linux), ('size', size), ('owner_data', owner_data), ('fake', fake)) if v) + ')',
            caller())
        key = wire.new_key()
        listener = None
        try:
            st.local_only(args, env)
            settings = st.check_settings(settings)
            if fake is None:
                g.slot_lock = st.take_game_lock()       # (DRIVE_GAME_LOCK: a group's one slot, held for this game only)
                st.start_checks()                       # (the owner, then the cap: before EVERY game; refused at once)
            platform = 'fake' if fake is not None else 'linux' if linux else 'windows'
            g.platform = platform
            root = sandbox_root or (os.path.join(os.path.dirname(g.trace.dir), 'sandboxes') if fake is not None
                                    else st.LINUX_ROOT if linux else st.WIN_ROOT)
            if platform == 'windows':
                st.free_check('/mnt/d')
            g.sandbox = st.Sandbox(root, run, token)
            sb = g.sandbox
            listener = connmod.Listener(for_windows=platform == 'windows')
            penv = st.clean_env(os.environ)
            penv['PICONET_DRIVER_KEY'] = key
            if platform != 'fake':
                penv['TESTGAME_WAIT_MIN'] = penv.get('TESTGAME_WAIT_MIN', '10')   # (testgame.sh's slot wait)
            if platform == 'fake':
                g.out_dir = g.out_game = sb.sub('out')
                penv.update(PICONET_DRIVER_OUT=g.out_dir, PICONET_DOCUMENTS=sb.sub('docs'),
                            PICONET_LOCALAPPDATA=sb.sub('local'))
                argv = [sys.executable, '-I', FAKE, '--driver', str(listener.port)]
                for k, v in (fake or {}).items():
                    argv += [f'--{k.replace("_", "-")}'] + ([] if v is True else [str(v)])
                g.start_info = {'program': 'fake_game.py', 'options': fake or {}}
                if settings:      # (the fake reads none: written as for the program, so game.settings() reads them)
                    st.settings_disc(os.path.join(sb.sub('local', 'Piconet'), 'settings.json'), st.DISC_WIN, settings)
            elif platform == 'windows':
                argv, g.out_dir, g.out_game, g.start_info, g.program = st.windows_start(
                    sb, ['--driver', str(listener.port)], exe=exe, size=size, owner_data=owner_data, cold=cold,
                    env=env, args=args, secret=['PICONET_DRIVER_KEY'], settings=settings,
                    user_files=user_files, doc_files=doc_files, local_files=local_files)
            else:
                argv, g.out_dir, g.start_info = st.linux_start(sb, ['--driver', str(listener.port)], exe, size=size,
                                                              env=env, args=args, owner_data=owner_data,
                                                              settings=settings)
                g.out_game = g.out_dir
            t_proc = time.monotonic()
            g.proc = st.Process(argv, penv, g.trace.log_path)
            if platform == 'windows':
                g.proc.win_dir = g.program.win_dir
            elif platform == 'linux':
                g.proc.xdisplay = g.start_info.get('xdisplay')
            dial_s = start_bound_s or 90.0     # (from the program's start: the game dials before its first frame)
            slot_s = 60.0 * int(penv.get('TESTGAME_WAIT_MIN', '0')) + 60 if platform != 'fake' else 0
            gate_s = 900.0 if platform != 'fake' else 0    # (the run gate: a landing's start check holds it for minutes)
            t_run = [None if platform != 'fake' else time.monotonic()]
            t_gate = [None]

            def still_starting():
                rc = g.proc.exit_code()
                if rc is not None:
                    raise StartError(f'the game ended before it dialed the driver (exit {rc}'
                                     + (': the driver refused its start, PROTOCOL.md "Connection"' if rc == 78 else
                                        ': it does not know --driver, a build without the driver\'s game side; give '
                                        '--exe a build that has it' if rc == 2 and b'--driver' not in _usage(g) else '')
                                     + f'). Its last log lines:\n{g.log_tail(25)}')
                if t_run[0] is None:
                    # the dial's time runs from the program's exec: testgame.sh says its slot, then (maybe after a
                    # wait at the run gate, while a landing's start check runs) "the run gate and the house locks
                    # taken", and execs the program. A wait at the gate is no fault of the build: it has its own bound.
                    try:
                        with open(g.trace.log_path, 'rb') as f:
                            head = f.read(65536)
                    except OSError:
                        head = b''
                    if b'testgame: the run gate and the house locks taken' in head:
                        t_run[0] = time.monotonic()
                    elif b'testgame: game slot' in head:
                        t_gate[0] = t_gate[0] or time.monotonic()
                        if time.monotonic() - t_gate[0] > gate_s:
                            raise StartError(f'the game waited {gate_s:.0f} s at the run gate and was never started: a '
                                             'landing\'s start check holds the gate (testgame-lib.sh tg_hold_locks); '
                                             f'run again when the landing is done. Its last log lines:\n{g.log_tail(8)}')
                elif time.monotonic() - t_run[0] > dial_s:
                    raise StartError(f'the program ran {dial_s:.0f} s and never dialed the driver\'s port: a build '
                                     'without the driver\'s game side (PROTOCOL.md), or one that ignores --driver. '
                                     f'Its last log lines:\n{g.log_tail(15)}')
            peer, _ = listener.accept(dial_s + slot_s + gate_s, still_starting)

            def check_pid(pid, hello):
                if platform == 'windows':
                    g.proc.check_win_pid(pid)
                elif pid != g.proc.pid and pid not in st.descendants(g.proc.pid):
                    raise HandshakeError(f'the game\'s hello names PID {pid}, which is not the process this client '
                                         f'started ({g.proc.pid}) nor one of its children')
            t_dial = time.monotonic()
            g.hello, g.ready, rd = connmod.handshake(peer, key, check_pid=check_pid)
            times = g.start_info.setdefault('times', {})
            times['process_to_dial_s'] = round(t_dial - t_proc, 1)
            times['slot_gate_locks_to_dial_s'] = round(t_dial - t_run[0], 1) if t_run[0] else None
            times['handshake_s'] = round(time.monotonic() - t_dial, 1)
            g.frame = g.ready['frame']
            g.deadline = time.monotonic() + cap_s     # (the game's own 3 minutes: from its handshake)
            g.conn = connmod.Connection(peer, rd, on_event=g._event)
            g.trace.write({'start': g.start_info, 'hello': {k: v for k, v in g.hello.items() if k != 'mac'},
                           'ready': g.ready, 'pid': g.proc.pid})
            rep = g._req('report')
            with open(g.trace.path('report.json'), 'w', encoding='utf-8') as f:
                json.dump(rep.get('report'), f, indent=1, ensure_ascii=False)
            return g
        except BaseException as e:
            if listener:
                listener.close()
            why = f'{type(e).__name__}: {e}'
            if g.proc:
                g.proc.end(f'the start failed: {why}')
            st.give_game_lock(getattr(g, 'slot_lock', None))
            g.slot_lock = None
            g.failed = True
            if not isinstance(e, DriverError):
                raise
            if g.sandbox:
                e.message += f'\nsandbox kept: {g.sandbox.path}'
            e.message += f'\ntrace: {g.trace.dir}'
            e.args = (e.message,)
            raise

    def close(self, passed=None, quit_wait_s=10.0, quit=True):
        """quit, a bounded wait, then the end by exact PID, checked gone; the sandbox deleted only when the test passed
        and the game is gone. Returns what happened (also result.json's "end")."""
        if self.closed is not None:
            return self.closed
        passed = (not self.failed) if passed is None else passed
        rec = {}
        if quit and self.conn and self.conn.closed_why is None and self.proc and self.proc.exit_code() is None:
            try:
                self.trace.begin_step('game.close(): quit', 'the runner')
                self._depth += 1
                self._req('quit', bound_s=5.0)
                rec['quit'] = 'asked'
            except DriverError as e:
                rec['quit'] = f'not answered: {e.message.splitlines()[0]}'
            finally:
                self._depth -= 1
        if self.proc:
            rc = self.proc.wait_exit(quit_wait_s if rec.get('quit') == 'asked' else 0.1)
            rec['exit_after_quit'] = rc
            end = self.proc.end('the test ended' if passed else 'the test failed')
            rec.update(end)
        if self.conn:
            self.conn.close()
        gone = bool(rec.get('gone', True)) and (rec.get('win') or {}).get('gone', True)
        rec['game_gone'] = gone
        if self.program is not None:
            if not gone:
                self.program.unsure = f'a game of it was not checked gone ({self._end_words(rec)})'
            else:
                changed = self.program.check()
                if changed:
                    rec['program_changed'] = changed
                    passed = False
        if self.sandbox:
            if passed and gone:
                ok, why = self.sandbox.remove()
                rec['sandbox'] = 'deleted' if ok else f'kept: {why}'
            else:
                rec['sandbox'] = f'kept: {self.sandbox.path}' + ('' if gone else ' (the game may still run)')
        self.trace.close()
        st.give_game_lock(getattr(self, 'slot_lock', None))
        self.slot_lock = None
        self.closed = rec
        return rec

    def __enter__(self):
        return self

    def __exit__(self, et, ev, tb):
        self.close(passed=et is None and not self.failed)
        return False

    # --- requests
    def _event(self, ev):
        self.events.append(ev)
        try:
            self.trace.event(ev)
        except (OSError, ValueError):
            pass

    def _describe(self):
        return f'{self.trace.step_text} ({self.trace.step_at})'

    def _req(self, cmd, _nf=0, bound_s=None, **members):
        """one request: its reply, ok or not (ok:false comes back as the reply; the callers turn it into errors)"""
        if self.conn is None:
            raise GameEnded(f'there is no game connection for {cmd} during {self._describe()}')
        bound = bound_s or (self.watchdog_s + _nf * self.per_frame_s)
        left = self.deadline - time.monotonic()
        capped = bound >= left
        if left <= 0:
            self._ended_by_cap(cmd)
        bound = min(bound, left)
        fb, a = self.frame, self.trace.log_size()
        req = {'id': self.conn.next_id, 'cmd': cmd, **members}
        t_send = time.monotonic()
        try:
            req, rep, wall = self.conn.send(cmd, members, bound, self._describe, cap_s=left)
        except GameHung as e:
            self.trace.request(req, None, fb, bound, a, self.trace.log_size(), error=e.message)
            if capped or time.monotonic() >= self.deadline:
                self._ended_by_cap(cmd)
            self._hung(cmd, time.monotonic() - t_send)
        except (GameEnded, ProtocolError) as e:
            self.trace.request(req, None, fb, 0, a, self.trace.log_size(), error=e.message)
            self._ended(e)
        self.frame = rep['frame']
        if cmd == 'tree' or (cmd == 'wait' and not rep.get('ok')):
            self._step_tree = True
        self._last_n = self.trace.request(req, rep, fb, wall, a, self.trace.log_size())
        return rep

    def _ok(self, cmd, _nf=0, **members):
        """a request that must succeed"""
        rep = self._req(cmd, _nf, **members)
        if not rep['ok']:
            err = rep.get('error') or {}
            code = err.get('code')
            msg = (f'the game refused {cmd} ({code}): {err.get("message")}, during {self._describe()} '
                   f'at frame {rep["frame"]}.' + _hint(code))
            raise GameRefused(msg, code=code, reply=rep)
        return rep

    def log_tail(self, n=25):
        try:
            with open(self.trace.log_path, 'rb') as f:
                f.seek(max(0, os.path.getsize(self.trace.log_path) - 16384))
                text = f.read().decode('utf-8', 'replace').replace('\r', '')
        except OSError:
            return '  (no log)'
        ls = text.rstrip('\n').splitlines()[-n:]
        return '\n'.join('  ' + l for l in ls) or '  (the log is empty)'

    def _dump(self):
        for ev in reversed(self.events):
            if ev.get('dump'):
                return ev['dump']
        found = []
        if self.sandbox:
            for sub in ('local', 'docs', 'data'):
                top = os.path.join(self.sandbox.path, sub)
                for d, ds, fs in os.walk(top):
                    if d.count(os.sep) - top.count(os.sep) > 4:
                        ds[:] = []
                    found += [os.path.join(d, f) for f in fs if f.lower().endswith(('.dmp', '.core'))]
        return found[-1] if found else None

    def _end_words(self, end):
        w = f'this side\'s PID {end.get("pid")} ' + ('ended' if end.get('gone') else 'NOT ended')
        if end.get('exit') is not None:
            w += f' (exit {end["exit"]})'
        if end.get('win'):
            wi = end['win']
            w += f'; Windows PID {wi.get("pid")} ' + ('gone' if wi.get('gone') else 'STILL RUNS') + f' ({wi.get("how")})'
        return w

    def _hung(self, cmd, bound):
        dump = self._dump()
        end = self.proc.end('it stopped answering') if self.proc else {}
        self.failed = True
        hung = next((ev for ev in reversed(self.events) if ev.get('event') == 'hang'), None)
        said = (f' The game said it hung: {hung.get("why")} ({hung.get("ms")} ms without a frame), so the watchdog cut '
                'its wait.' if hung else '')
        alive = self.conn.hung_alive if self.conn is not None else None
        said += f' Its alive events: {alive}.' if alive else ''
        raise GameHung(f'the game stopped answering at frame {self.frame} while {self._describe()}: no reply to '
                       f'{cmd} within {bound:.0f} s of wall time.{said} It was ended by PID: {self._end_words(end)}. '
                       f'Dump: {dump or "none found"}. Its last log lines:\n{self.log_tail()}', end=end)

    def _ended_by_cap(self, cmd):
        end = self.proc.end('the cap') if self.proc else {}
        self.failed = True
        raise GameHung(f'the game ran past its wall-clock cap while {self._describe()} (at {cmd}, frame {self.frame}):'
                       f' a test game runs 3 minutes at most. It was ended by PID: {self._end_words(end)}. '
                       f'Its last log lines:\n{self.log_tail()}', end=end)

    def _ended(self, e):
        rc = self.proc.wait_exit(3.0) if self.proc else None
        end = self.proc.end('its connection ended') if self.proc else {}
        ending = next((ev for ev in reversed(self.events) if ev.get('event') == 'ending'), None)
        crash = next((ev for ev in reversed(self.events) if ev.get('event') == 'crash'), None)
        why = []
        dump = (crash or {}).get('dump') or self._dump()   # (PROTOCOL.md: a null dump is looked for in the sandbox)
        if crash:
            why.append(f'it crashed: {crash.get("line")} (dump {dump or "none found"})')
            dump = None                                    # (said once)
        if ending:
            why.append(f'it said it was ending: {ending.get("why")} (exit {ending.get("exit")})')
        self.failed = True
        kind = type(e)
        raise kind(f'the game ended at frame {self.frame} while {self._describe()}: {e.message}. '
                   + (' '.join(why) + ' ' if why else '')
                   + f'Exit code {end.get("exit", rc)}; {self._end_words(end)}.'
                   + (f' Dump: {dump}.' if dump else '')
                   + f' Its last log lines:\n{self.log_tail()}', end=end)

    def _end_of_step(self):
        """the step's tree (when no request of it brought one) and, with pictures=step, a small picture. A picture is
        the next shown frame (PROTOCOL.md `shot`: exactly one frame passes), so without one the client lets one frame
        pass all the same (`advance` 1): a test sees the same frames with --pictures step, fail and off."""
        try:
            self._depth += 1
            if not self._step_tree:
                self._req('tree')
            if self.trace.pictures == 'step':
                self._shot_req(width=480)
            else:
                self._req('advance', 1, frames=1)
        except DriverError:
            if self.failed:      # (the game hung or ended at the step's end: that is the test's failure, said so)
                raise
        finally:
            self._depth -= 1

    def _shot_req(self, width=None, name=None):
        self.shots += 1
        fname = f'shot-{self.trace.n + 1:04d}' + (f'-{name}' if name else '') + '.png'
        members = {'file': fname}      # (a plain name: the game writes it into PICONET_DRIVER_OUT)
        if width:
            members['width'] = width
        rep = self._req('shot', **members)
        if not rep['ok']:
            return None
        src = os.path.join(self.out_dir, fname)
        dst = self.trace.path(fname)
        try:
            shutil.copyfile(src, dst)
            os.remove(src)
        except OSError:
            return None
        # (the picture belongs to the request that made it: rewrite nothing, add a line that names it)
        self.trace.write({'shot_of': self._last_n, 'shot': fname, 'step': self.trace.step_no})
        return dst

    def failure_snapshot(self, message, kind):
        """the failing step's last tree and a full picture, into the trace (the runner calls it)"""
        tree_file = shot_file = None
        if self.conn and self.conn.closed_why is None and self.proc and self.proc.exit_code() is None:
            try:
                self._depth += 1
                rep = self._req('tree', bound_s=10.0)
                tree_file = f'tree-{self._last_n:04d}.json' if rep.get('ok') else None
                if self.trace.pictures != 'off':
                    p = self._shot_req(name='failure')
                    shot_file = os.path.basename(p) if p else None
            except DriverError:
                pass
            finally:
                self._depth -= 1
        self.trace.failure(message, kind, self.trace.step_at, tree_file, shot_file, self.log_tail(30))

    # --- the clock
    @step
    def advance(self, frames=1):
        """let FRAMES frames pass"""
        return self._ok('advance', frames, frames=frames)['frame']

    @step
    def clock(self, mode):
        return self._ok('clock', mode=mode).get('clock')

    # --- reading
    @step
    def tree(self, under=None):
        rep = self._ok('tree', **({'under': under} if under else {}))
        return Tree(rep['tree'])

    def _tree(self):
        return self._ok('tree')['tree']

    def _count(self, loc):
        if not self._depth:
            self.trace.begin_step(f'{loc._name()}.count', caller())
        self._step_tree = True
        return len(locate.matches(self._tree(), loc.q))

    @step
    def state(self):
        st = self._state()
        self._perf_add(st.get('perf'), st.get('frame'))
        return view(st)

    def _state(self):
        st = self._ok('state')['state']
        return classicmod.patch_state(st, self.classic_log.read()) if self.classic_log else st

    @step
    def classic(self):
        """Classic's facts (--original-game; classic.py): mode, sub, phase, intro, clock, at, race_on; {} elsewhere"""
        return view(classicmod.view(self.classic_log.read())) if self.classic_log else view({})

    def _perf_add(self, p, frame):
        """every `state` read's frame times summed (each read says them from frame `since`, the read before), so the
        whole game's are known whoever read them: self.perf_seen {frames, long_frames, frame_ms_max, frame_ms_mean}"""
        if not isinstance(p, dict) or not isinstance(frame, int) or not isinstance(p.get('since'), int):
            return
        k = frame - p['since']
        if k <= 0:
            return
        t = self.perf_seen
        n = t['frames'] + k
        t['frame_ms_mean'] = round((t['frame_ms_mean'] * t['frames'] + p.get('frame_ms_mean', 0) * k) / n, 2)
        t['frames'] = n
        t['long_frames'] += p.get('long_frames', 0)
        t['frame_ms_max'] = max(t['frame_ms_max'], p.get('frame_ms_max', 0))

    def perf_reset(self):
        self.perf_seen = {'frames': 0, 'frame_ms_mean': 0.0, 'frame_ms_max': 0, 'long_frames': 0}

    @step
    def report(self):
        return Report(self._ok('report')['report'])

    def settings(self):
        """the settings.json the game reads and writes, as a dict: the newest of the sandbox's (a new player's on
        Windows local\\Piconet, on Linux local/config/piconet; --owner-data's in data). The player's key is taken
        out: it must never reach a message, a trace or a report. No game request: it reads the file."""
        if not self.sandbox:
            raise DriverError('game.settings(): this game has no sandbox (the fake game keeps no settings.json)')
        root = self.sandbox.path
        tried = [os.path.join(root, *parts, 'settings.json') for parts in
                 (('data',), ('local', 'Piconet'), ('local', 'config', 'piconet'))]
        found = [q for q in tried if os.path.isfile(q)]
        if not found:
            raise DriverError('game.settings(): no settings.json in the sandbox yet (the game writes it at its first '
                              'change); looked at: ' + ', '.join(tried))
        with open(max(found, key=os.path.getmtime), encoding='utf-8') as f:
            d = json.load(f)
        d.pop('playerKey', None)
        return d

    @step
    def shot(self, name):
        """a full picture into the trace as shot-NNNN-NAME.png; returns its path"""
        p = self._shot_req(name=''.join(c if c.isascii() and (c.isalnum() or c in '-_') else '-' for c in name)[:80])
        if not p:
            raise DriverError(f'game.shot({name!r}) failed: the game wrote no picture (see the trace\'s last step)')
        return p

    # --- finding
    def find(self, id=None, role=None, label=None, label_has=None, under=None):
        return Locator(self, locate.query(id, role, label, label_has, under))

    def all(self, id=None, role=None, label=None, label_has=None, under=None):
        return Locators(self, locate.query(id, role, label, label_has, under))

    def row(self, label=None, **k): return self.find(role='row', label=label, **k)
    def button(self, label=None, **k): return self.find(role='button', label=label, **k)
    def slot(self, label=None, **k): return self.find(role='slot', label=label, **k)
    def field(self, label=None, **k): return self.find(role='field', label=label, **k)
    def dialog(self, label=None, **k): return self.find(role='dialog', label=label, **k)
    def page(self, id=None, **k): return self.find(role='page', id=id, **k)
    def rows(self, **k): return self.all(role='row', **k)
    def buttons(self, **k): return self.all(role='button', **k)
    def slots(self, **k): return self.all(role='slot', **k)
    def fields(self, **k): return self.all(role='field', **k)

    # --- waiting
    @step
    def wait(self, page=None, node=None, gone=None, state=None, still=None, frames=None, until=None):
        """wait in frames until every condition given holds: page=ID, node=LOCATOR (with is/not/value: a dict
        {"node": {...}, "is": [...]} as until=), gone=LOCATOR, state=("race.lap", ">=", 2) or a list of them,
        still=N, until=a raw PROTOCOL.md condition. Returns the frames waited."""
        conds = []
        if page is not None:
            conds.append({'page': page})
        for loc in ([node] if node is not None else []):
            conds.append({'node': _q(loc)})
        for loc in ([gone] if gone is not None else []):
            conds.append({'gone': _q(loc)})
        if state is not None:
            for path, op, v in ([state] if isinstance(state, tuple) else list(state)):
                conds.append({'state': path, 'op': op, 'value': v})
        if still is not None:
            conds.append({'still': still})
        if until is not None:
            conds.append(until)
        if not conds:
            raise ValueError('game.wait() needs a condition: page=, node=, gone=, state=, still= or until=')
        cond = conds[0] if len(conds) == 1 else {'all': conds}
        if self.classic_log and any(k == 'state' and (str(leaf['state']).startswith(('race.', 'classic.')))
                                    for leaf, _ in _leaves(cond) for k in leaf):
            return self._classic_wait(cond, frames or self.frames_default, self.trace.step_text)
        waited = self._wait(cond, frames or self.frames_default, self.trace.step_text) or 0
        if page is not None:      # (a page that shows is a page a press reaches: its owner holds the pad)
            waited = self._pad_owned(cond, frames or self.frames_default, waited, self.trace.step_text)
        return waited

    # the pad's owners under which a page shows but takes no press (app/app_padowner.c OWNERS: the start's preparing
    # screen holds the pad while the tree already says page 'main', about 1.4 s at a warm start)
    PAD_NOT_A_PAGE = ('the preparing screen',)

    def pad_owner(self):
        """who owns the pad now, as the game's flow line says it (state flow.where's "pad ..."): '' while the game has
        not said it yet (its first flow line comes at the end of the frame the menu first stands: frame 119 of a
        start), None from a build whose state has no flow member (it says no owner: nothing to wait for)"""
        flow = self._state().get('flow')
        if flow is None:
            return None
        w = flow.get('where') or ''
        return w.rsplit('| pad ', 1)[1] if '| pad ' in w else ''

    def _pad_owned(self, cond, frames, waited, asked, every=10):
        """a page wait holds once the pad's owner is said and is not one of PAD_NOT_A_PAGE (and the condition still
        holds then): the ONE place every page wait meets it, so no test presses into the preparing screen"""
        while True:
            owner = self.pad_owner()
            if owner is None or (owner and not owner.startswith(self.PAD_NOT_A_PAGE)):
                return waited
            if waited >= frames:
                raise WaitTimeout(f'{asked} ran out after {waited} frames: the page shows, but the pad\'s owner is still '
                                  f'"{owner or "not said yet"}" (no press reaches the page under it)', cond=cond)
            n = min(every, frames - waited)
            self._ok('advance', n, frames=n)
            waited += n
            waited += self._wait(cond, max(1, frames - waited), asked) or 0

    def _classic_wait(self, cond, frames, asked, every=30):
        """a wait in Classic on race.* or classic.*: the game's own wait cannot see Classic's race (classic.py), so the
        client judges each leaf against the patched state, EVERY frames apart (state leaves only; the mode lines
        come every 60 frames and at each change)"""
        waited = 0
        while True:
            state = self._state()
            if any('state' not in leaf for leaf, _ in _leaves(cond)):
                raise ValueError(f'{asked}: in Classic a wait on race.* or classic.* takes state conditions only')
            res = [(_judge(leaf, None, state), neg) for leaf, neg in _leaves(cond)]
            if _holds(cond, state):
                return waited
            if waited >= frames:
                lines = [f'{asked} ran out after {waited} frames (frame {state.get("frame")}, Classic: the original '
                         f'game\'s mode from its log, {state.get("classic")}). What was false, and what was there instead:']
                lines += [f'  - {("not " if neg else "") + _cond_words(leaf)}: {there}'
                          for (leaf, neg), ((ok, there), _) in zip(_leaves(cond), res) if ok == neg]
                raise WaitTimeout('\n'.join(lines), cond=cond)
            n = min(every, frames - waited)
            self._ok('advance', n, frames=n)
            waited += n

    def _wait(self, cond, frames, asked):
        rep = self._req('wait', frames, until=cond, frames=frames)
        if rep['ok']:
            return rep.get('waited')
        err = rep.get('error') or {}
        if err.get('code') == 'timeout':
            raise WaitTimeout(self._explain(asked, cond, err, frames, rep['frame']), cond=cond)
        if err.get('code') == 'ambiguous':
            raise LocatorError(f'{asked}: a locator in it matches several nodes where one is asked for: '
                               + _list_nodes(err.get('matches') or []) + f' (frame {rep["frame"]})')
        raise GameRefused(f'{asked}: the game refused the wait ({err.get("code")}): {err.get("message")}'
                          + _hint(err.get('code')), code=err.get('code'), reply=rep)

    def _explain(self, asked, cond, err, frames, frame):
        tree = err.get('tree')
        lines = [f'{asked} ran out after {err.get("waited", frames)} frames (frame {frame}, page '
                 f'{(tree or {}).get("page")!r}{", changing" if (tree or {}).get("changing") else ""}). '
                 'What was false, and what was there instead:']
        state = None
        for leaf, neg in _leaves(cond):
            k = next(iter(leaf))
            if k == 'state' and state is None:
                try:
                    self._depth += 1
                    state = self._ok('state')['state']
                except DriverError:
                    state = {}
                finally:
                    self._depth -= 1
            ok, there = _judge(leaf, tree, state)
            if ok == neg or ok is None:
                lines.append(f'  - {("not " if neg else "") + _cond_words(leaf)}: {there}')
        said = [x for x in (err.get('failed') or []) if isinstance(x, dict)]
        if said:
            lines.append('  the game said, for each false condition, what was there instead:')
            for x in said[:12]:
                c = x.get('cond')
                lines.append(f'    - {_cond_words(c) if isinstance(c, dict) else json.dumps(c)}: '
                             f'{_instead_words(x.get("instead", x.get("there")))}')
            if len(said) > 12:
                lines.append(f'    (and {len(said) - 12} more)')
        lines.append(f'  the tree at the timeout: {self._tree_file()} in the trace')
        return '\n'.join(lines)

    def _tree_file(self):
        return f'tree-{getattr(self, "_last_n", 0):04d}.json'

    # --- input
    def pad(self, n=1):
        if n not in self._pads:
            self._pads[n] = Pad(self, n)
        return self._pads[n]

    @step
    def key(self, name, down=None, frames=2):
        """a key press (down, FRAMES frames, up, FRAMES frames), or only down=True / down=False"""
        if down is not None:
            self._ok('key', key=name, down=down)
            return
        self._ok('key', key=name, down=True)
        self._ok('advance', frames, frames=frames)
        self._ok('key', key=name, down=False)
        self._ok('advance', frames, frames=frames)

    @step
    def text(self, s, frames=2):
        """what a keyboard would type, into the window's own queue"""
        self._ok('text', text=s)
        self._ok('advance', frames, frames=frames)


HINTS = {
    'no-state': 'A member of `state` the program cannot say now is left out, never a made-up 0 (PROTOCOL.md '
                '"State"): wait for the scene that has it first (e.g. state=("race.on", "==", True)).',
    'no-window': 'Keys, typing and the pointer go into the window\'s own queue, and this run has no window (yet): '
                 'wait for the first page, or use the pad.',
    'no-pad': 'Plug the pad first (game.pad(N).plug()); a plug the input module did not open within 120 frames is '
              'no-pad too.',
    'not-lockstep': 'The held clock needs a lockstep run (no pace, no sound device, no lobby): start with '
                    'env={"AURORA_TEST_LOCKSTEP": "1"}, or wait on state under the free clock.',
    'bad-path': 'A shot\'s file is a plain name ([A-Za-z0-9._-], ending .png) inside PICONET_DRIVER_OUT.',
    'ending': 'The game is ending (a quit or its window closed): no request runs after that.',
}


def _hint(code):
    h = HINTS.get(code)
    return f' {h}' if h else ''


def _q(loc):
    if isinstance(loc, (Locator, Locators)):
        return dict(loc.q)
    if isinstance(loc, dict):
        return locate.query(**loc)
    if isinstance(loc, str):
        return {'id': loc}
    raise ValueError(f'a locator, a dict of id/role/label/label_has/under, or an id: not {loc!r}')


def _holds(cond, state):
    """a condition of state leaves (with all / any / not) judged against STATE on this side (Classic's waits)"""
    if 'all' in cond:
        return all(_holds(c, state) for c in cond['all'])
    if 'any' in cond:
        return any(_holds(c, state) for c in cond['any'])
    if 'not' in cond and len(cond) == 1:
        return not _holds(cond['not'], state)
    return bool(_judge(cond, None, state)[0])


def _leaves(cond, neg=False):
    if not isinstance(cond, dict) or not cond:
        return
    if 'all' in cond or 'any' in cond:
        for c in cond.get('all') or cond.get('any') or []:
            yield from _leaves(c, neg)
    elif 'not' in cond and len(cond) == 1:     # (the combinator; a node condition's "not" lists states)
        yield from _leaves(cond['not'], not neg)
    else:
        yield cond, neg


def _instead_words(v):
    """the game's "instead" (PROTOCOL.md: any JSON value) as words: a string as it is, a node by its words"""
    if isinstance(v, str):
        return v
    if isinstance(v, dict) and 'id' in v and 'role' in v:
        return tracemod.node_words(v)
    return json.dumps(v, ensure_ascii=False)[:300]


def _cond_words(c):
    if 'page' in c:
        return f'page {c["page"]!r}'
    if 'node' in c:
        extra = ''.join(f', {k} {c[k]!r}' for k in ('is', 'not', 'value') if k in c)
        return f'node {words(c["node"])}{extra}'
    if 'gone' in c:
        return f'gone {words(c["gone"])}'
    if 'count' in c:
        return f'count of {words(c["count"])} {c.get("op")} {c.get("n")}'
    if 'state' in c:
        return f'state {c["state"]} {c.get("op")} {c.get("value")!r}'
    if 'still' in c:
        return f'still for {c["still"]} frames'
    return json.dumps(c)


OPS = {'==': lambda a, b: a == b, '!=': lambda a, b: a != b, '<': lambda a, b: a < b, '<=': lambda a, b: a <= b,
       '>': lambda a, b: a > b, '>=': lambda a, b: a >= b}


def _judge(c, tree, state):
    """(holds, what was there) of one leaf against the reply's tree and the state (None: cannot tell here)"""
    tree = tree or {}
    if 'page' in c:
        ok = tree.get('page') == c['page'] and not tree.get('changing')
        return ok, f'the page shown was {tree.get("page")!r}' + (' (a change was under way)' if tree.get('changing') else '')
    if 'node' in c:
        m = locate.matches(tree, c['node'])
        if not m:
            near = locate.nearest(tree, c['node'], 3)
            return False, 'no node matched; nearest: ' + (_list_nodes(near) or 'none')
        if len(m) > 1:
            return False, f'{len(m)} nodes matched where one is asked for: ' + _list_nodes(m)
        nd = m[0]
        ok = all(s in (nd.get('is') or []) for s in c.get('is', [])) and \
            not any(s in (nd.get('is') or []) for s in c.get('not', [])) and \
            ('value' not in c or str(nd.get('value')) == str(c['value']))
        foc = locate.deepest_focused(tree)
        extra = f'; the focus was on {tracemod.node_words(foc)}' \
            if foc is not None and 'focused' in c.get('is', []) and foc is not nd else ''
        return ok, f'the node was there: {tracemod.node_words(nd)}{extra}'
    if 'gone' in c:
        m = locate.matches(tree, c['gone'])
        return not m, 'still there: ' + _list_nodes(m) if m else 'gone'
    if 'count' in c:
        n = len(locate.matches(tree, c['count']))
        f = OPS.get(c.get('op'))
        return (f(n, c.get('n')) if f else None), f'{n} matched'
    if 'state' in c:
        v = state
        for part in str(c['state']).split('.'):
            v = v.get(part) if isinstance(v, dict) else None
        f = OPS.get(c.get('op'))
        try:
            ok = f(v, c.get('value')) if f and v is not None else False
        except TypeError:
            ok = False
        return ok, f'{c["state"]} was {v!r}'
    if 'still' in c:
        return None, 'the tree kept changing (the game says how long it was still)'
    return None, 'not a condition the client knows'


def _list_nodes(nodes, n=8):
    out = [tracemod.node_words(nd) for nd in nodes[:n]]
    return '; '.join(out) + (f'; and {len(nodes) - n} more' if len(nodes) > n else '')


class Tree(View):
    """a tree reply: .page, .nodes, .find(...) matched here, .outline()"""

    def find(self, **q):
        return [view(n) for n in locate.matches(self, locate.query(**q))]

    def outline(self, limit=400):
        return tracemod.outline(self, limit=limit)


class Report(list):
    """the start report's rows; report["updates"] is the row of that unit"""

    def __init__(self, rows):
        super().__init__(view(r) for r in (rows or []))

    def __getitem__(self, k):
        if isinstance(k, str):
            for r in reversed(self):          # (a unit that decided again: its last row)
                if r.get('unit') == k:
                    return r
            raise KeyError(f'the start report has no row for {k!r}; its units: '
                           + ', '.join(str(r.get('unit')) for r in self))
        return list.__getitem__(self, k)


class Locator:
    """a node found by what it is: lazy, resolved when used; each action waits for exactly one match that is not
    disabled (frames=, default the game's 600)"""

    def __init__(self, game, q):
        self.game, self.q = game, q

    def _name(self):
        return words(self.q)

    def __repr__(self):
        return f'<{words(self.q)}>'

    def resolve(self, frames=None, enabled=True):
        """the one node it means, waited for; LocatorError (with the nearest ids and labels, the page and the tree)
        when there is none, several, or only disabled ones"""
        g = self.game
        frames = frames or g.frames_default
        cond = {'node': self.q}
        if enabled:
            cond['not'] = ['disabled']
        rep = g._req('wait', frames, until=cond, frames=frames)
        err = rep.get('error') or {}
        if rep['ok']:
            tree = g._tree()
            m = locate.matches(tree, self.q)
            if len(m) == 1:
                return view(m[0]), tree
            err = {'code': 'timeout', 'tree': tree}      # (changed under a free clock: explained as a miss)
        if err.get('code') not in ('timeout', 'ambiguous'):
            raise GameRefused(f'{words(self.q)}: the game refused the wait ({err.get("code")}): {err.get("message")}',
                              code=err.get('code'), reply=rep)
        tree = err.get('tree')
        if tree is None:
            tree = g._tree()
        raise LocatorError(self._miss(tree, frames, rep['frame'], err))

    def _miss(self, tree, frames, frame, err):
        g = self.game
        m = locate.matches(tree, self.q)
        page = tree.get('page')
        where_ = f'on page {page!r} (frame {frame}, waited {frames} frames)'
        if err.get('code') == 'ambiguous' or len(m) > 1:
            ms = err.get('matches') or m
            head = (f'{words(self.q)} matches {len(ms)} nodes where one is asked for, {where_}: {_list_nodes(ms)}. '
                    'Add id=, under= or label= to say which one.')
        elif m and 'disabled' in (m[0].get('is') or []):
            head = f'{words(self.q)} matches only a disabled node {where_}: {tracemod.node_words(m[0])}.'
        else:
            near = locate.nearest(tree, self.q, 5)
            head = (f'{words(self.q)} matches no node {where_}.\n  nearest: ' + (_list_nodes(near, 5) or 'none')
                    + self._case_hint(tree))
        return (head + f'\n  the page\'s tree ({g._tree_file()} in the trace):\n'
                + tracemod.indent(tracemod.outline(tree, limit=40), 4))

    def _case_hint(self, tree):
        for k in ('label',):
            if k in self.q:
                same = [n for n in tree.get('nodes') or [] if (n.get('label') or '').lower() == self.q[k].lower()]
                if same:
                    return (f'\n  (labels match with their case kept: {same[0].get("label")!r} is drawn, '
                            f'{self.q[k]!r} was asked)')
        return ''

    def node(self, frames=None):
        """the node now (waited for as an action waits): .id .role .label .value .rect .is"""
        return self.resolve(frames, enabled=False)[0]

    @property
    def count(self):
        """how many nodes match now (no wait: expect(...).count(n) waits)"""
        return self.game._count(self)

    def exists(self):
        return self.count > 0

    # actions
    @step
    def press(self, frames=None):
        """the pad's path: the focus moved to the node with the D-pad (the tree's focus and rects, bounded), then A"""
        nd = self._focus(frames)
        p = self.game.pad(1)
        p._tap(['a'])
        return nd

    def _focus(self, frames=None, max_moves=64, move_frames=30):
        g = self.game
        p = g.pad(1)
        p._ensure()
        nd, tree = self.resolve(frames)
        tid = nd['id']
        visits, tried, moves = {}, set(), []
        while True:
            m = [x for x in tree.get('nodes') or [] if x.get('id') == tid]
            if not m:
                nd, tree = self.resolve(frames)
                tid = nd['id']
                continue
            t = m[0]
            if 'focused' in (t.get('is') or []):
                return view(t)
            foc = locate.deepest_focused(tree)
            if foc is None:
                raise LocatorError(f'{words(self.q)}.press(): nothing is focused on page {tree.get("page")!r} '
                                   f'(frame {g.frame}), so the pad cannot move toward {tracemod.node_words(t)}. '
                                   f'Use .click() for the pointer.\n' + tracemod.indent(tracemod.outline(tree, 40), 4))
            by_id = {x.get('id'): x for x in tree.get('nodes') or []}
            if tid in locate.ancestors(by_id, foc):
                return view(t)
            if len(moves) >= max_moves:
                raise LocatorError(f'{words(self.q)}.press(): {max_moves} D-pad moves did not reach '
                                   f'{tracemod.node_words(t)}; the focus is on {tracemod.node_words(foc)}. Moves: '
                                   + ' '.join(moves))
            visits[foc['id']] = visits.get(foc['id'], 0) + 1
            (fx, fy), (tx, ty) = locate.centre(foc), locate.centre(t)
            dx, dy = tx - fx, ty - fy
            v = 'ddown' if dy > 0 else 'dup'
            h = 'dright' if dx > 0 else 'dleft'
            order = [v, h] if abs(dy) >= abs(dx) else [h, v]
            if abs(dx) < 1e-6:
                order = [v]
            if abs(dy) < 1e-6:
                order = [h]
            if visits[foc['id']] > 3:
                order = []          # (round in a circle: the same focus a fourth time)
            d = next((x for x in order if (foc['id'], x) not in tried), None)
            if d is None:
                raise LocatorError(
                    f'{words(self.q)}.press(): the focus does not reach the node on page {tree.get("page")!r} '
                    f'(frame {g.frame}). The focus is on {tracemod.node_words(foc)}; the target '
                    f'{tracemod.node_words(t)} is {locate.where(foc, t)}. '
                    + ('Pressing ' + ' and '.join(x for x in order) + f' left the focus where it was (each waited '
                       f'{move_frames} frames). ' if order else f'The focus came back to {foc["id"]} {visits[foc["id"]]}'
                       ' times. ')
                    + f'Moves made: {" ".join(moves) or "none"}.\n'
                    + tracemod.indent(tracemod.outline(tree, 40, mark=(foc['id'], 'focus')), 4))
            p._tap([d], after=1)   # (one frame released at least: the next press is an edge)
            left = {'not': {'node': {'id': foc['id']}, 'is': ['focused']}}
            rep = g._req('wait', move_frames, until=left, frames=move_frames)
            if not rep['ok']:
                tried.add((foc['id'], d))
                tree = (rep.get('error') or {}).get('tree') or g._tree()
                continue
            moves.append(d)
            tree = g._tree()

    @step
    def click(self, frames=None, button='left', hold=0):
        """the pointer's path: on the middle of the node's rect, pressed, released (hold=N: held down N frames first)"""
        nd, _ = self.resolve(frames)
        x, y = locate.centre(nd)
        self.game.mouse._click(x, y, button, hold)
        return nd

    @step
    def type(self, text, frames=None):
        """into a field: pressed until it edits, then the text as a keyboard types it"""
        g = self.game
        nd, _ = self.resolve(frames)
        if 'editing' not in (nd.get('is') or []):
            self.press(frames)
            rep = g._req('wait', 60, until={'node': self.q, 'is': ['editing']}, frames=60)
            if not rep['ok']:
                raise WaitTimeout(g._explain(f'{words(self.q)}.type({text!r}): the field did not start editing '
                                             'after A', {'node': self.q, 'is': ['editing']},
                                             rep.get('error') or {}, 60, rep['frame']))
        g._ok('text', text=text)
        g._ok('advance', 2, frames=2)

    @step
    def set(self, value, frames=None, max_steps=40, step_frames=30):
        """a setting stepped with the D-pad until its drawn value is VALUE: right, or left when both values are numbers
        (or percentages) and VALUE is the smaller (a stepper's Laps 3 to 1, Render scale's 100% to 75%)"""
        g = self.game
        want = str(value)
        nd = self._focus(frames)
        seen = [str(nd.get('value'))]
        p = g.pad(1)

        def num(v):   # (a number, or a percentage: Render scale's "75%")
            try:
                return float(v[:-1] if isinstance(v, str) and v.endswith('%') else v)
            except (TypeError, ValueError):
                return None
        left = num(want) is not None and num(seen[0]) is not None and num(want) < num(seen[0])
        while seen[-1] != want:
            if len(seen) > max_steps or seen.count(seen[-1]) > 1:
                raise LocatorError(f'{words(self.q)}.set({value!r}): the value never showed {want!r}; stepping '
                                   f'{"left" if left else "right"} gave {" -> ".join(repr(s) for s in seen)} (frame {g.frame})')
            cur = seen[-1]
            changed = False
            tried = ('dleft',) if left else ('dright', 'a')
            for b in tried:
                p._tap([b], after=1)
                rep = g._req('wait', step_frames, until={'not': {'node': self.q, 'value': cur}}, frames=step_frames)
                if rep['ok']:
                    changed = True
                    break
            if not changed:
                raise LocatorError(f'{words(self.q)}.set({value!r}): the value stays {cur!r}: '
                                   f'{" nor ".join(tried)} does not change it within {step_frames} frames (its end, or '
                                   f'not a row it steps; frame {g.frame})')
            n = locate.matches(g._tree(), self.q)
            seen.append(str(n[0].get('value')) if n else '(gone)')


class Locators:
    """several nodes: .count (now), .nodes(), and expect(...).count(n) waits"""

    def __init__(self, game, q):
        self.game, self.q = game, q

    def _name(self):
        return 'all' + words(self.q)[4:]

    def __repr__(self):
        return f'<{self._name()}>'

    @property
    def count(self):
        """how many nodes match now (no wait: expect(...).count(n) waits)"""
        return self.game._count(self)

    def nodes(self):
        return [view(n) for n in locate.matches(self.game._tree(), self.q)]

    def __len__(self):
        return self.count


class Pad:
    """an SDL virtual gamepad the game attaches (PROTOCOL.md "pad.plug"): its held buttons and axes are kept here,
    since each `pad` request says all of them"""

    def __init__(self, game, n):
        self.game, self.n = game, n
        self.plugged = False
        self.plug_frames = None
        self.name = None
        self.type = 'xbox'
        self.held = set()
        self.axes = {}

    def _name(self):
        return f'pad({self.n})'

    def _ensure(self):
        if not self.plugged:
            self.type = 'xbox'
            self._plugged(self.game._ok('pad.plug', pad=self.n, type='xbox'))

    def _plugged(self, rep):
        """pad.plug's reply comes once the input module has opened the pad (PROTOCOL.md): `frames` is how many
        frames that took (an older game says `attached` instead)"""
        self.plugged = True
        self.plug_frames = rep.get('frames')
        self.name = rep.get('name')
        n = 0
        while 'frames' not in rep and rep.get('attached') is False:
            # (a game from before PROTOCOL.md's pad.plug wait answers at once with "attached": false: the same wait,
            # made here: a frame, then the plug asked again, which changes nothing on a pad already asked for)
            if n >= 120:
                raise GameRefused(f'pad {self.n} was plugged and the input module had not opened it after 120 frames '
                                  f'(frame {self.game.frame}).' + _hint('no-pad'), code='no-pad', reply=rep)
            self.game._ok('advance', 1, frames=1)
            rep = self.game._ok('pad.plug', pad=self.n, type=self.type)
            n += 1
            self.plug_frames = n

    def _send(self):
        self.game._ok('pad', pad=self.n, buttons=sorted(self.held), **self.axes)

    def _tap(self, buttons, hold=2, after=2):
        for b in buttons:
            if b not in PAD_BUTTONS:
                raise ValueError(f'pad button {b!r}: one of {" ".join(PAD_BUTTONS)}')
        self._ensure()
        self.held |= set(buttons)
        self._send()
        self.game._ok('advance', hold, frames=hold)
        self.held -= set(buttons)
        self._send()
        self.game._ok('advance', max(1, after), frames=max(1, after))   # (released for a frame at least)

    @step
    def plug(self, type='xbox'):
        """attach the pad (an SDL virtual gamepad of TYPE: xbox playstation switch gamecube steam); returns its name.
        The reply waits until the input module has opened it (.plug_frames: how many frames that took)"""
        self.type = type
        self._plugged(self.game._ok('pad.plug', pad=self.n, type=type))
        return self.name

    @step
    def unplug(self):
        self.game._ok('pad.unplug', pad=self.n)
        self.plugged = False
        self.held.clear()
        self.axes.clear()

    @step
    def press(self, *buttons, frames=2):
        """held FRAMES frames, released, FRAMES frames more"""
        self._tap(list(buttons), hold=frames, after=frames)

    @step
    def hold(self, *buttons):
        for b in buttons:
            if b not in PAD_BUTTONS:
                raise ValueError(f'pad button {b!r}: one of {" ".join(PAD_BUTTONS)}')
        self._ensure()
        self.held |= set(buttons)
        self._send()

    @step
    def release(self, *buttons):
        """the buttons named, or all of them and the sticks and triggers"""
        self._ensure()
        if buttons:
            self.held -= set(buttons)
        else:
            self.held.clear()
            self.axes = {k: 0 for k in self.axes}
        self._send()

    @step
    def stick(self, x, y, side='left'):
        """a stick at x, y in -1..1, SDL's signs: x right is +1, y DOWN is +1 (PROTOCOL.md). A test that means a
        direction says it by name instead: stick_up/down/left/right, stick_centre"""
        if side not in ('left', 'right'):
            raise ValueError(f'stick side {side!r}: "left" or "right"')
        for v in (x, y):
            if not -1.0 <= float(v) <= 1.0:
                raise ValueError(f'stick x and y are -1..1, not {v!r}')
        self._ensure()
        k = 'l' if side == 'left' else 'r'
        self.axes[f'{k}x'], self.axes[f'{k}y'] = float(x), float(y)
        self._send()

    def _tilt(self, dx, dy, amount, side):
        a = float(amount)
        if not 0.0 <= a <= 1.0:
            raise ValueError(f'a tilt is 0..1 of the way, not {amount!r}')
        self.stick(dx * a, dy * a, side=side)

    def stick_up(self, amount=1.0, side='left'):
        """the stick pushed up (SDL's y = -AMOUNT)"""
        self._tilt(0, -1, amount, side)

    def stick_down(self, amount=1.0, side='left'):
        """the stick pulled down (SDL's y = +AMOUNT)"""
        self._tilt(0, 1, amount, side)

    def stick_left(self, amount=1.0, side='left'):
        """the stick pushed left (SDL's x = -AMOUNT)"""
        self._tilt(-1, 0, amount, side)

    def stick_right(self, amount=1.0, side='left'):
        """the stick pushed right (SDL's x = +AMOUNT)"""
        self._tilt(1, 0, amount, side)

    def stick_centre(self, side='left'):
        """the stick let go"""
        self.stick(0.0, 0.0, side=side)

    @step
    def trigger(self, left=None, right=None):
        self._ensure()
        if left is not None:
            self.axes['lt'] = float(left)
        if right is not None:
            self.axes['rt'] = float(right)
        self._send()


class Mouse:
    """the pointer in the window's own queue (never the real mouse): x, y in 0..1 of the picture"""

    def __init__(self, game):
        self.game = game

    def _name(self):
        return 'mouse'

    def _click(self, x, y, button='left', hold=0):
        g = self.game
        g._ok('mouse', x=x, y=y, buttons=[])
        g._ok('advance', 1, frames=1)
        g._ok('mouse', x=x, y=y, buttons=[button])
        g._ok('advance', max(2, hold), frames=max(2, hold))
        g._ok('mouse', x=x, y=y, buttons=[])
        g._ok('advance', 2, frames=2)

    @step
    def hold(self, x, y, frames, button='left'):
        """pressed at x, y, held down FRAMES frames, released there (a hold-to-confirm's press)"""
        self._click(x, y, button, frames)

    @step
    def down(self, x, y, button='left'):
        """pressed at x, y and left down (until up(): moves meanwhile drag it)"""
        self.game._ok('mouse', x=x, y=y, buttons=[button])
        self.game._ok('advance', 1, frames=1)

    @step
    def up(self):
        """every button let go where the pointer is"""
        self.game._ok('mouse', buttons=[])
        self.game._ok('advance', 2, frames=2)

    @step
    def move(self, x, y):
        self.game._ok('mouse', x=x, y=y)

    @step
    def click(self, x, y, button='left'):
        self._click(x, y, button)

    @step
    def wheel(self, notches):
        self.game._ok('mouse', wheel=notches)

    @step
    def leave(self):
        self.game._ok('mouse', leave=True)


class Expect:
    """expect(locator).focused() and friends: each waits (frames=, default the game's) before it fails"""

    def __init__(self, loc):
        if not isinstance(loc, (Locator, Locators)):
            raise ValueError(f'expect() takes a locator (game.find(...), game.all(...)), not {loc!r}')
        self.loc, self.game = loc, loc.game

    def _name(self):
        return f'expect({self.loc._name()})'

    def _check(self, cond, what, frames):
        g = self.game
        frames = frames or g.frames_default
        rep = g._req('wait', frames, until=cond, frames=frames)
        if rep['ok']:
            return rep.get('waited')
        err = rep.get('error') or {}
        if err.get('code') != 'timeout':
            raise GameRefused(f'{what}: the game refused the wait ({err.get("code")}): {err.get("message")}',
                              code=err.get('code'), reply=rep)
        raise WaitTimeout(g._explain(what, cond, err, frames, rep['frame']), cond=cond)

    @step
    def focused(self, frames=None):
        return self._check({'node': self.loc.q, 'is': ['focused']}, self.game.trace.step_text, frames)

    @step
    def visible(self, frames=None):
        return self._check({'node': self.loc.q}, self.game.trace.step_text, frames)

    @step
    def gone(self, frames=None):
        return self._check({'gone': self.loc.q}, self.game.trace.step_text, frames)

    @step
    def value(self, value, frames=None):
        return self._check({'node': self.loc.q, 'value': str(value)}, self.game.trace.step_text, frames)

    @step
    def state(self, *states, frames=None):
        """expect(loc).state("checked") / ("disabled")"""
        return self._check({'node': self.loc.q, 'is': list(states)}, self.game.trace.step_text, frames)

    @step
    def count(self, n, op='==', frames=None):
        return self._check({'count': self.loc.q, 'op': op, 'n': n}, self.game.trace.step_text, frames)


def expect(loc):
    return Expect(loc)
