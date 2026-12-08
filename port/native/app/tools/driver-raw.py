#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""driver-raw.py: the driver's wire protocol by hand (port/native/driver/PROTOCOL.md), for the game side's proofs.

    python3 -I driver-raw.py [options] [--req JSON]... -- PROGRAM [words...]

Listens on 127.0.0.1 (a free port), makes the one-time key, starts PROGRAM with `--driver PORT` and the key
(PICONET_DRIVER_KEY; a Windows .exe gets it through WSLENV), does the handshake, sends the requests (--req, then the
lines of --requests FILE, each line sent as it is: bytes, so a malformed line is a test too) and prints each line it
sends (`>>`) and gets (`<<`). It waits for one reply per line it sends (a reply or a `fatal`), each within the watchdog
(--watchdog S, default 60). Then, unless the requests quit the game, it closes the link (the game ends saying why).
It always ends its game: the game's own end within --end-wait S (default 30), else by the exact PID the game's hello
named, checked against the program it started (Windows: taskkill.exe /PID N /F after the process's path is read;
Linux: SIGKILL after /proc/PID/exe is read). The whole run is capped (--cap S, default 170).

Lines of a requests file, besides requests:
    #...                 a comment (not sent)
    @nowait LINE         send LINE and go on without waiting for its reply (the next line's reply wait counts both)
    @sleep S             wait S seconds (replies and events read meanwhile)
    @long N              send a line of N bytes (a JSON string of 'a's, then \\n)
    @hex HEX             send these bytes (HEX), then \\n
    @close               close the link now (the game's "the connection ended")
    @expect-end          from here no reply is waited for: the game is to end (after quit or a fatal)
    @click HIT           a click on the node of that hit region (`tree`, the middle of its rect): the pointer there,
                         a frame, the left button down, a frame, up (ids go on from the last request's)

Options:
    --env NAME=VALUE     one more variable for the game (repeatable)
    --cwd DIR            the game's working folder
    --log FILE           the game's output (default: the tool's stderr)
    --transcript FILE    every line both ways, whole (the printout cuts lines at 400 characters)
    --wrap CMD           start PROGRAM under CMD (a word list, split on spaces: e.g. an xwrap script)
    --key-mode MODE      good (default) | none (no key given) | bad (a malformed key) | wrong-auth (the auth's MAC
                         made with another key) | no-switch (the key given, no --driver word)
    --listener MODE      answer (default) | none (nobody listens on the port) | silent (accepts, never speaks)
    --proto N            the hello's proto (default 1)
Exit: the game's exit code; 120 the tool's own failure; 121 the watchdog ended the game; 122 the cap.
"""
import hashlib
import hmac
import json
import os
import secrets
import select
import shlex
import socket
import subprocess
import sys
import time

START = time.monotonic()


def say(msg):
    print(f"driver-raw: {msg}", flush=True)


def now():
    return time.monotonic() - START


class Run:
    def __init__(self, a):
        self.a = a
        self.proc = None
        self.sock = None
        self.buf = b""
        self.pid = None          # the game's PID (its hello)
        self.platform = None
        self.ended = False       # the link is closed
        self.tr = open(a["transcript"], "w", encoding="utf-8", errors="replace") if a["transcript"] else None
        self.deadline = START + a["cap"]
        self.last = None         # the last reply
        self.next_id = 1

    def log(self, way, line):
        t = line.decode("utf-8", errors="replace") if isinstance(line, bytes) else line
        if self.tr:
            self.tr.write(f"{way} {t}\n")
            self.tr.flush()
        print(f"{way} {t if len(t) <= 400 else t[:400] + f'... ({len(t)} characters)'}", flush=True)

    # ---- the link
    def send(self, b):
        try:
            o = json.loads(b)
            if isinstance(o, dict) and isinstance(o.get("id"), int):
                self.next_id = o["id"] + 1
        except ValueError:
            pass
        self.log(">>", b)
        self.sock.sendall(b + b"\n")

    def read_line(self, until):
        """the next line, or None at the link's end; raises TimeoutError at UNTIL (monotonic)"""
        while b"\n" not in self.buf:
            left = min(until, self.deadline) - time.monotonic()
            if left <= 0:
                raise TimeoutError
            r, _, _ = select.select([self.sock], [], [], min(left, 0.5))
            if not r:
                continue
            try:
                got = self.sock.recv(1 << 16)
            except OSError as e:
                say(f"the link failed: {e}")
                got = b""
            if not got:
                self.ended = True
                return None
            self.buf += got
        line, self.buf = self.buf.split(b"\n", 1)
        self.log("<<", line)
        return line

    def wait_replies(self, n):
        """read until N replies (a line with "ok", or a fatal) came; False when the link ended first"""
        until = time.monotonic() + self.a["watchdog"]
        while n > 0:
            try:
                line = self.read_line(until)
            except TimeoutError:
                if time.monotonic() >= self.deadline:
                    raise
                say(f"watchdog: no reply in {self.a['watchdog']} s")
                raise
            if line is None:
                say("the link ended")
                return False
            try:
                o = json.loads(line)
            except ValueError:
                say("a line from the game that is not JSON")
                continue
            if isinstance(o, dict) and ("ok" in o or "fatal" in o):
                n -= 1
                self.last = o
                until = time.monotonic() + self.a["watchdog"]
        return True

    def ask(self, cmd, **m):
        o = {"id": self.next_id, "cmd": cmd}
        o.update(m)
        self.send(json.dumps(o, separators=(",", ":")).encode())
        if not self.wait_replies(1):
            raise RuntimeError("the link ended")
        return self.last

    def click(self, hit):
        t = self.ask("tree")["tree"]
        ns = [n for n in t["nodes"] if n.get("hit") == hit]
        if len(ns) != 1:
            raise RuntimeError(f"@click {hit}: {len(ns)} nodes with that hit region")
        x0, y0, x1, y1 = ns[0]["rect"]
        say(f"click: hit {hit} at {(x0 + x1) / 2:.4f},{(y0 + y1) / 2:.4f}")
        self.ask("mouse", x=round((x0 + x1) / 2, 4), y=round((y0 + y1) / 2, 4))
        self.ask("advance", frames=1)
        self.ask("mouse", buttons=["left"])
        self.ask("advance", frames=1)
        self.ask("mouse", buttons=[])

    # ---- the handshake
    def handshake(self, key):
        nonce = secrets.token_hex(16)
        self.send(json.dumps({"driver": "piconet", "proto": self.a["proto"], "nonce": nonce},
                             separators=(",", ":")).encode())
        until = time.monotonic() + 20
        line = self.read_line(until)
        if line is None:
            say("the game closed the link in the handshake")
            return False
        o = json.loads(line)
        if "refused" in o:
            say(f"refused: {o['refused']}")
            return False
        h = o["hello"]
        self.pid, self.platform = h["pid"], h["platform"]
        msg = f"game\n{nonce}\n{h['nonce']}\n{h['pid']}\n{h['proto']}".encode()
        mac = hmac.new(key, msg, hashlib.sha1).hexdigest()
        if not hmac.compare_digest(mac, h["mac"]):
            say("the game's MAC is wrong: not our game")
            return False
        say(f"the game proved the key: pid {self.pid}, {self.platform}, build {h['build']}, commit {h['commit']}")
        k = key if self.a["key_mode"] != "wrong-auth" else bytes(b ^ 0xFF for b in key)
        amac = hmac.new(k, f"client\n{h['nonce']}\n{nonce}".encode(), hashlib.sha1).hexdigest()
        self.send(json.dumps({"auth": {"mac": amac}}, separators=(",", ":")).encode())
        line = self.read_line(until)
        if line is None:
            say("the game closed the link after the auth")
            return False
        o = json.loads(line)
        if "ready" not in o:
            say(f"not ready: {line[:300]!r}")
            return False
        return True

    # ---- the game's process
    def win_path(self, p):
        return subprocess.run(["wslpath", "-w", p], capture_output=True, text=True).stdout.strip()

    def end_by_pid(self, why):
        """the game by its exact PID, its program's path checked first"""
        if self.proc and self.proc.poll() is not None:
            return
        if self.pid is None:
            # no hello: the process we started (its own PID, which is the game on Linux unwrapped and WSL's
            # interop for a .exe: ending it ends the Windows process's wait only, so say so)
            say(f"{why}: the game never said its PID; ending the started process {self.proc.pid}")
            self.proc.kill()
            return
        prog = os.path.realpath(self.a["program"])
        if self.platform == "windows":
            q = (f"(Get-CimInstance Win32_Process -Filter \"ProcessId={int(self.pid)}\").ExecutablePath")
            path = subprocess.run(["powershell.exe", "-NoProfile", "-Command", q], capture_output=True, text=True,
                                  timeout=60, cwd="/tmp").stdout.strip()
            want = self.win_path(prog)
            if path.lower() != want.lower():
                say(f"{why}: PID {self.pid} is {path!r}, not {want!r}: not ending it")
                return
            say(f"{why}: ending PID {self.pid} ({path})")
            subprocess.run(["taskkill.exe", "/PID", str(int(self.pid)), "/F"], cwd="/tmp", timeout=60)
        else:
            try:
                exe = os.readlink(f"/proc/{int(self.pid)}/exe")
            except OSError as e:
                say(f"{why}: PID {self.pid} cannot be read ({e}): not ending it")
                return
            if os.path.realpath(exe) != prog:
                say(f"{why}: PID {self.pid} is {exe}, not {prog}: not ending it")
                return
            say(f"{why}: ending PID {self.pid} ({exe})")
            os.kill(int(self.pid), 9)

    def wait_end(self, secs):
        try:
            return self.proc.wait(timeout=max(0.1, min(secs, self.deadline - time.monotonic())))
        except subprocess.TimeoutExpired:
            return None


def parse(argv):
    a = {"env": [], "cwd": None, "log": None, "transcript": None, "wrap": [], "key_mode": "good",
         "listener": "answer", "proto": 1, "watchdog": 60.0, "end_wait": 30.0, "cap": 170.0, "reqs": [],
         "requests": None}
    i = 0
    while i < len(argv):
        w = argv[i]
        if w == "--":
            a["program"], a["words"] = argv[i + 1], argv[i + 2:]
            return a
        v = argv[i + 1] if i + 1 < len(argv) else None
        if v is None:
            raise SystemExit(f"driver-raw: {w} needs a value")
        if w == "--env":
            a["env"].append(v)
        elif w == "--req":
            a["reqs"].append(v.encode())
        elif w == "--requests":
            a["requests"] = v
        elif w == "--wrap":
            a["wrap"] = shlex.split(v)
        elif w in ("--watchdog", "--end-wait", "--cap"):
            a[w[2:].replace("-", "_")] = float(v)
        elif w == "--proto":
            a["proto"] = int(v)
        elif w in ("--cwd", "--log", "--transcript", "--key-mode", "--listener"):
            a[w[2:].replace("-", "_")] = v
        else:
            raise SystemExit(f"driver-raw: unknown option {w}")
        i += 2
    raise SystemExit("driver-raw: no program (-- PROGRAM [words])")


def lines_of(a):
    out = list(a["reqs"])
    if a["requests"]:
        with open(a["requests"], "rb") as f:
            for l in f.read().split(b"\n"):
                l = l.rstrip(b"\r")
                if l and not l.startswith(b"#"):
                    out.append(l)
    return out


# the port: the driver's one rule (port/native/driver/piconet_driver/ports.py, PROTOCOL.md "Connection")
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.realpath(__file__)))), "driver"))
from piconet_driver import ports  # noqa: E402
from piconet_driver.errors import StartError  # noqa: E402


def listener(for_windows):
    """the listening socket on 127.0.0.1, its port by the driver's port rule (ports.listen)"""
    try:
        return ports.listen(for_windows)
    except StartError as e:
        raise SystemExit(f"driver-raw: {e}")


def main():
    a = parse(sys.argv[1:])
    key = secrets.token_bytes(32)
    ls = listener(a["program"].endswith(".exe"))
    port = ls.getsockname()[1]
    if a["listener"] == "none":
        ls.close()   # (the port was free a moment ago and nobody listens on it now)
    env = dict(os.environ)
    names = []
    for e in a["env"]:
        n, _, v = e.partition("=")
        env[n] = v
        names.append(n)
    km = a["key_mode"]
    if km in ("good", "wrong-auth", "no-switch"):
        env["PICONET_DRIVER_KEY"] = key.hex()
    elif km == "bad":
        env["PICONET_DRIVER_KEY"] = key.hex()[:63] + "g"
    if "PICONET_DRIVER_KEY" in env:
        names.append("PICONET_DRIVER_KEY")
    if a["program"].endswith(".exe") and names:
        env["WSLENV"] = ":".join([x for x in (env.get("WSLENV", "").split(":")) if x] + names)
    words = list(a["words"]) if km == "no-switch" else ["--driver", str(port)] + list(a["words"])
    cmd = a["wrap"] + [a["program"]] + words
    say(f"port {port}; key mode {km}; listener {a['listener']}; starting: {' '.join(shlex.quote(c) for c in cmd)}")
    logf = open(a["log"], "ab") if a["log"] else None
    r = Run(a)
    r.proc = subprocess.Popen(cmd, env=env, cwd=a["cwd"], stdin=subprocess.DEVNULL,
                              stdout=logf or sys.stderr, stderr=subprocess.STDOUT)
    rc = 120
    try:
        if a["listener"] == "none" or km in ("none", "bad", "no-switch"):
            got = r.wait_end(min(a["cap"], 60))
            say(f"the game ended by itself: exit {got} after {now():.1f} s" if got is not None
                else "the game did not end by itself in 60 s")
            if got is None:
                r.end_by_pid("not ended")
            return got if got is not None else 120
        ls.settimeout(30)
        try:
            r.sock, _ = ls.accept()
        except socket.timeout:
            say("the game did not dial in 30 s")
            r.proc.kill()
            return 120
        ls.close()
        say(f"the game dialled in after {now():.1f} s")
        if a["listener"] == "silent":
            got = r.wait_end(min(a["cap"], 60))
            say(f"the game ended by itself: exit {got} after {now():.1f} s" if got is not None
                else "the game did not end by itself in 60 s")
            if got is None:
                r.end_by_pid("not ended")
            return got if got is not None else 120
        if not r.handshake(key):
            got = r.wait_end(30)
            say(f"the game's exit: {got} after {now():.1f} s")
            if got is None:
                r.end_by_pid("not ended after the handshake failed")
            return got if got is not None else 120
        say("ready")
        pending, ending = 0, False
        for l in lines_of(a):
            if l.startswith(b"@"):
                verb, _, rest = l.partition(b" ")
                if verb == b"@nowait":
                    r.send(rest)
                    pending += 1
                elif verb == b"@sleep":
                    t = time.monotonic() + float(rest)
                    try:
                        while r.read_line(t) is not None:
                            pass
                    except TimeoutError:
                        pass
                elif verb == b"@long":
                    n = int(rest)
                    r.send(b'"' + b"a" * (n - 2) + b'"')
                    pending += 1
                elif verb == b"@hex":
                    r.send(bytes.fromhex(rest.decode()))
                    pending += 1
                elif verb == b"@close":
                    say("closing the link")
                    r.sock.close()
                    r.ended = True
                    break
                elif verb == b"@click":
                    r.click(int(rest))
                elif verb == b"@expect-end":
                    ending = True
                else:
                    say(f"unknown line {l[:60]!r}")
                    return 120
                if verb in (b"@long", b"@hex") and not ending:
                    if not r.wait_replies(pending):
                        break
                    pending = 0
                continue
            r.send(l)
            pending += 1
            if ending:
                continue
            if not r.wait_replies(pending):
                break
            pending = 0
        if not r.ended and ending:   # (the game is to end: its lines until it closes)
            try:
                while r.read_line(time.monotonic() + a["end_wait"]) is not None:
                    pass
            except TimeoutError:
                say(f"the link stayed open {a['end_wait']} s after the end was asked for")
        elif not r.ended:
            say("the requests are done: closing the link")
            r.sock.close()
            r.ended = True
        got = r.wait_end(a["end_wait"])
        if got is None:
            r.end_by_pid(f"the game did not end in {a['end_wait']} s")
            r.wait_end(15)
            return 121
        say(f"the game's exit: {got} after {now():.1f} s")
        rc = got
    except TimeoutError:
        if time.monotonic() >= r.deadline:
            r.end_by_pid(f"the cap ({a['cap']} s)")
            rc = 122
        else:
            r.end_by_pid("watchdog")
            rc = 121
        r.wait_end(15)
    except Exception as e:   # (the tool's own fault: the game still ends)
        say(f"failed: {e!r}")
        r.end_by_pid("the tool failed")
        r.wait_end(15)
        rc = 120
    finally:
        if r.proc.poll() is None:
            r.end_by_pid("the tool ends")
            r.wait_end(15)
    return rc


if __name__ == "__main__":
    sys.exit(main())
