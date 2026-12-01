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
    the server set up for Piconet TV (--broadcast-channel, the test key TEST_BROADCAST_KEY as its broadcaster key)"""

    def __init__(self, port, name='driver-test', laps=1, course=1, vote_seconds=30, choose_seconds=30,
                 voting_minimum=None, cpu_fill=None, straggler_wait_seconds=None, bridge=True, bridge_seconds=200,
                 broadcast_channel=None):
        self.port, self.name = port, name
        self.words = ['--laps', str(laps), '--course', str(course), '--vote-seconds', str(vote_seconds),
                      '--choose-seconds', str(choose_seconds)]
        self.env = None
        if broadcast_channel:
            self.words += ['--broadcast-channel', broadcast_channel]
            self.env = dict(os.environ, FZGX_BROADCAST_KEY=TEST_BROADCAST_KEY)
        for word, v in (('--voting-minimum', voting_minimum), ('--cpu-fill', cpu_fill),
                        ('--straggler-wait-seconds', straggler_wait_seconds)):
            if v is not None:
                self.words += [word, str(v)]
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


BRIDGE = r"""
$ErrorActionPreference = 'Stop'
$lo = New-Object System.Net.Sockets.UdpClient([System.Net.IPEndPoint]::new([System.Net.IPAddress]::Loopback, {port}))
$up = New-Object System.Net.Sockets.UdpClient(0)
$to = [System.Net.IPEndPoint]::new([System.Net.IPAddress]::Parse('{wsl}'), {port})
$game = $null
$end = (Get-Date).AddSeconds({seconds})
Write-Output "bridge: up, Windows PID $PID"
while ((Get-Date) -lt $end) {{
  $r = New-Object System.Collections.ArrayList
  [void]$r.Add($lo.Client); [void]$r.Add($up.Client)
  [System.Net.Sockets.Socket]::Select($r, $null, $null, 200000)
  while ($lo.Available -gt 0) {{
    $ep = New-Object System.Net.IPEndPoint([System.Net.IPAddress]::Any, 0); $b = $lo.Receive([ref]$ep); $game = $ep
    [void]$up.Send($b, $b.Length, $to)
  }}
  while ($up.Available -gt 0) {{
    $ep = New-Object System.Net.IPEndPoint([System.Net.IPAddress]::Any, 0); $b = $up.Receive([ref]$ep)
    if ($game) {{ [void]$lo.Send($b, $b.Length, $game) }}
  }}
}}
Write-Output 'bridge: its time is up'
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
