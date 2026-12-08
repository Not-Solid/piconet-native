# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A lobby server of this PC's own for a test's game (never play.piconet.live, never a Fly stack): a piconet-service
build's Online.Server started here on PORT (control) and PORT+1 (relay), stopped by its own process handle, never by
name; and for a Windows game the relay's UDP bridged.

Why the bridge: a Windows game reaches a WSL server through WSL's localhost relay, which carries TCP only, and the
driver's start lets --lobby name only 127.0.0.1 (start.py local_only), so the game's UDP to 127.0.0.1:PORT+1 reaches
nobody (the server's "too slow to relay ... no answer"). UdpBridge listens on Windows' own 127.0.0.1:PORT+1 and
passes each datagram to WSL's own address on this PC and back (PowerShell's sockets, bounded in time, ended by the
PID this client started). Found by the driver-migrate worker (tests/migrated/test_lobby_race.py), moved here so that
every test reaches a local lobby the same way.

    with LocalServer(port=47970, laps=1, cpu_fill='always') as server:
        ...  # the game started with START = {'args': ['--lobby', server.address]}
"""
import base64
import os
import subprocess
import tempfile

# THE ONE PLACE the driver's lobby tests take their server from (the smoke test's online parts, tests/tree's lobby walks,
# tests/perf's): TREE_SERVICE, a piconet-service checkout with Online.Server (and Online.Bots) built (dotnet build:
# bin/Debug), its protocol's stat packs in its own external/protocol/protocol/packs (the packs the server ships with:
# deploy/fly/Dockerfile). Default: the server candidate the release ships with (handbook/driver.md "The smoke test").
SERVICE = os.path.expanduser(os.environ.get('TREE_SERVICE', '~/projects/rel-server-out/service'))
SERVER = os.path.join(SERVICE, 'net/src/Online.Server/bin/Debug/net10.0/Online.Server.dll')
BOTS = os.path.join(SERVICE, 'net/src/Online.Bots/bin/Debug/net10.0/Online.Bots.dll')
PACK = os.path.join(SERVICE, 'external/protocol/protocol/packs/gx-unleashed.fzstats')   # (Quick Play's default pack)


def server_words():
    """the server's program and its stat pack, checked (a missing one is said with TREE_SERVICE, never skipped)"""
    assert os.path.isfile(SERVER), f'no built Online.Server at {SERVER} (TREE_SERVICE: a built piconet-service checkout)'
    assert os.path.isfile(PACK), f'no stat pack at {PACK} (TREE_SERVICE\'s protocol packs)'
    return ['dotnet', SERVER], ['--stat-pack', PACK]


def address(port):
    return f'ws://127.0.0.1:{port}/ws'


# Piconet TV's test broadcaster key (the server's FZGX_BROADCAST_KEY for a test server alone; never a real key): a test's
# TV game reads it from a file it writes (tv_key_file)
TEST_BROADCAST_KEY = 'driver-tv-test-key-0001'


def tv_key_file(folder):
    """the test broadcaster key in a file of `folder` (made new), for a TV game's --tv-key-file"""
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, 'tv-test-key.txt')
    with open(path, 'w') as f:
        f.write(TEST_BROADCAST_KEY + '\n')
    return path


class LocalServer:
    """the test server; options as Online.Server's words: laps, course, vote_seconds, choose_seconds, voting_minimum,
    cpu_fill ('always' fills the lobby with CPUs, so a lone player gets a race), straggler_wait_seconds; bridge: the
    relay's UDP bridged for a Windows game (None: when the game is Windows, said by WINDOWS=True); broadcast_channel:
    the server set up for Piconet TV (--broadcast-channel, the test key TEST_BROADCAST_KEY as its broadcaster key);
    extra: more of Online.Server's words as they are (e.g. ['--allow-ai-inputs'] for AI-driven bots, Bots below)"""

    def __init__(self, port, name='driver-test', laps=1, course=1, vote_seconds=30, choose_seconds=30,
                 voting_minimum=None, cpu_fill=None, straggler_wait_seconds=None, bridge=True, bridge_seconds=200,
                 broadcast_channel=None, extra=()):
        self.port, self.name = port, name
        # (laps or course None: the word left out: a Quick Play rotation's modes say them, --quick-play in extra)
        self.words = (['--laps', str(laps)] if laps is not None else []) + \
            (['--course', str(course)] if course is not None else []) + \
            ['--vote-seconds', str(vote_seconds), '--choose-seconds', str(choose_seconds)]
        self.env = None
        if broadcast_channel:
            self.words += ['--broadcast-channel', broadcast_channel]
            self.env = dict(os.environ, FZGX_BROADCAST_KEY=TEST_BROADCAST_KEY)
        for word, v in (('--voting-minimum', voting_minimum), ('--cpu-fill', cpu_fill),
                        ('--straggler-wait-seconds', straggler_wait_seconds)):
            if v is not None:
                self.words += [word, str(v)]
        self.words += list(extra)
        self.bridge = UdpBridge(port + 1, bridge_seconds) if bridge else None
        self.address = address(port)

    def __enter__(self):
        prog, pack = server_words()
        self.dir = tempfile.mkdtemp(prefix='driver-server-')
        self.log = open(os.path.join(self.dir, 'server.log'), 'w')
        args = prog + ['--name', self.name, '--control-port', str(self.port), '--relay-port',
                       str(self.port + 1), '--no-announce'] + self.words + pack
        print(f'lobby: the test server {SERVER} ({PACK}) on {self.port} / {self.port + 1}', flush=True)
        self.p = subprocess.Popen(args, cwd=self.dir, stdout=self.log, stderr=subprocess.STDOUT,
                                  stdin=subprocess.DEVNULL, env=self.env)
        if self.bridge:
            try:
                self.bridge.__enter__()
            except BaseException:
                self._stop()
                raise
        return self

    def _stop(self):
        self.p.terminate()
        try:
            self.p.wait(10)
        except subprocess.TimeoutExpired:
            self.p.kill()
            self.p.wait(5)
        self.log.close()

    def __exit__(self, *exc):
        try:
            if self.bridge:
                self.bridge.__exit__(*exc)
        finally:
            self._stop()
        return False

    def tail(self, n=30):
        with open(os.path.join(self.dir, 'server.log'), encoding='utf-8', errors='replace') as f:
            return ''.join(f.readlines()[-n:])



def build_of(exe):
    """the build a game names to the server (net_lobby.cpp: its program's SHA-1, three times): bots that name it share
    that game's lobbies"""
    import hashlib
    with open(exe, 'rb') as f:
        h = hashlib.sha1(f.read()).hexdigest()
    return f'{h}/{h}/{h}'


def server_status(port):
    """the test server's /api/status ({} when it does not answer)"""
    import json
    import urllib.request
    try:
        with urllib.request.urlopen(f'http://127.0.0.1:{port}/api/status', timeout=2) as r:
            return json.loads(r.read().decode())
    except Exception:  # noqa: BLE001
        return {}


def lobby_racing(port):
    """the server's first lobby whose stage is racing, or None"""
    for lo in server_status(port).get('lobbies', []) or []:
        if str(lo.get('stage', '')).lower() == 'racing':
            return lo
    return None


class Bots:
    """test players (TREE_SERVICE's Online.Bots) on the test server at PORT, naming BUILD (build_of: the game's own, so
    they share its lobbies), the game's AI driving them (the server needs --allow-ai-inputs: LocalServer's extra); ended
    by their own process handle (timeout's), never by name

        with LocalServer(47950, cpu_fill='always', extra=['--allow-ai-inputs']), Bots(47950, build_of(exe)):
            ...
    """

    def __init__(self, port, build, count=1, seconds=170, voters=1, line='0.7', ai=True):
        # (ai False: the bots send a player's records, the accelerator held and the stick swaying (Online.Bots InputFor),
        # never the "AI drives" record: a seat a player drives, as the name tags' rule wants one)
        assert os.path.isfile(BOTS), f'no built Online.Bots at {BOTS} (TREE_SERVICE: a built piconet-service checkout)'
        self.port = port
        self.args = ['timeout', '-k', '5', str(seconds), 'dotnet', BOTS, '--server', address(port), '--no-checksums',
                     '--name-prefix', 'BOT', '--count', str(count), '--build', build, '--line', line,
                     '--timeout', str(seconds), *(['--ai-steady'] if ai else []), '--frames', str(seconds * 60),
                     '--start-voters', str(voters)]

    def __enter__(self):
        import time
        for _ in range(150):   # (the server answering first: a bot does not try again; 30 s at most)
            if server_status(self.port):
                break
            time.sleep(0.2)
        self.log = tempfile.NamedTemporaryFile('w+', prefix='driver-bots-', suffix='.log', delete=False)
        self.p = subprocess.Popen(self.args, stdout=self.log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
        print(f'lobby: bots, their process {self.p.pid} (log {self.log.name})', flush=True)
        return self

    def __exit__(self, *exc):
        if self.p.poll() is None:
            self.p.terminate()
            try:
                self.p.wait(10)
            except subprocess.TimeoutExpired:
                self.p.kill()
                self.p.wait(5)
        self.log.close()
        if exc[0] is None:
            os.unlink(self.log.name)   # (kept after a failure, for its lines)
        return False

    def tail(self, n=30):
        with open(self.log.name, encoding='utf-8', errors='replace') as f:
            return ''.join(f.readlines()[-n:])

# (one socket towards the server for each of the game's sockets: a game's next race opens a new relay socket, and the
# server keys a relay's seat by its address, so a single shared socket made the next race's link look like the last
# race's silent one, never joined: test_tv_race.py's next race)
BRIDGE = r"""
$ErrorActionPreference = 'Stop'
$lo = New-Object System.Net.Sockets.UdpClient([System.Net.IPEndPoint]::new([System.Net.IPAddress]::Loopback, {port}))
# (SIO_UDP_CONNRESET off: a datagram to a game's socket closed since (its last race's) makes Windows fail the next
# receive with a reset; the bridge goes on)
$off = [byte[]](0, 0, 0, 0)
[void]$lo.Client.IOControl(-1744830452, $off, $null)
$to = [System.Net.IPEndPoint]::new([System.Net.IPAddress]::Parse('{wsl}'), {port})
$ups = @{{}}
$end = (Get-Date).AddSeconds({seconds})
Write-Output "bridge: up, Windows PID $PID"
while ((Get-Date) -lt $end) {{
  $r = New-Object System.Collections.ArrayList
  [void]$r.Add($lo.Client)
  foreach ($u in $ups.Values) {{ [void]$r.Add($u.up.Client) }}
  [System.Net.Sockets.Socket]::Select($r, $null, $null, 200000)
  while ($lo.Available -gt 0) {{
    $ep = New-Object System.Net.IPEndPoint([System.Net.IPAddress]::Any, 0)
    try {{ $b = $lo.Receive([ref]$ep) }} catch {{ continue }}
    $k = $ep.ToString()
    if (-not $ups.ContainsKey($k)) {{
      $u = New-Object System.Net.Sockets.UdpClient(0)
      [void]$u.Client.IOControl(-1744830452, $off, $null)
      $ups[$k] = @{{ up = $u; game = $ep }}
    }}
    [void]$ups[$k].up.Send($b, $b.Length, $to)
  }}
  foreach ($u in $ups.Values) {{
    while ($u.up.Available -gt 0) {{
      $ep = New-Object System.Net.IPEndPoint([System.Net.IPAddress]::Any, 0)
      try {{ $b = $u.up.Receive([ref]$ep) }} catch {{ break }}
      try {{ [void]$lo.Send($b, $b.Length, $u.game) }} catch {{ }}
    }}
  }}
}}
Write-Output "bridge: its time is up ($($ups.Count) game sockets bridged)"
"""


def wsl_address():
    out = subprocess.run(['ip', '-4', 'addr', 'show', 'eth0'], capture_output=True, text=True).stdout
    for line in out.splitlines():
        w = line.split()
        if len(w) >= 2 and w[0] == 'inet':
            return w[1].split('/')[0]
    raise AssertionError(f'no address of WSL\'s own (eth0): {out!r}')


class UdpBridge:
    """Windows' 127.0.0.1:PORT (UDP) to WSL's own address's PORT and back, for SECONDS at most"""

    def __init__(self, port, seconds=200):
        self.port, self.seconds, self.said = port, seconds, ''

    def __enter__(self):
        script = BRIDGE.format(port=self.port, wsl=wsl_address(), seconds=self.seconds)
        enc = base64.b64encode(script.encode('utf-16-le')).decode()
        self.log = tempfile.NamedTemporaryFile('w+', prefix='driver-bridge-', suffix='.log', delete=False)
        self.p = subprocess.Popen(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                                   '-EncodedCommand', enc], stdout=self.log, stderr=subprocess.STDOUT,
                                  stdin=subprocess.DEVNULL)
        return self

    def __exit__(self, *exc):
        self.p.terminate()
        try:
            self.p.wait(10)
        except subprocess.TimeoutExpired:
            self.p.kill()
            self.p.wait(5)
        self.log.seek(0)
        self.said = self.log.read().strip()
        said = [line for line in self.said.splitlines() if line.startswith('bridge:')]
        print(f'{said[0] if said else "bridge: said nothing"} (its WSL process {self.p.pid}, exit {self.p.returncode})')
        self.log.close()
        os.unlink(self.log.name)
        return False
