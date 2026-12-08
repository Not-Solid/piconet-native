# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""THE FLOW WALK's lobby server (render1-vk169; from render1-vk127's copy of piconet_driver/lobby.py, which this extends:
any server build (LOBBY_SERVER_DLL), its extra words (LOBBY_SERVER_EXTRA), no course word (course=None: the vote decides),
its run folders under FLOW_OUT, and the UDP bridge with a socket per game so a closed game's socket never ends it).
The stat pack only when LOBBY_PACK names one.
A lobby server of this PC's own for a test's game (never play.piconet.live, never a Fly stack): a piconet-service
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

SERVER = os.path.expanduser(os.environ.get('LOBBY_SERVER_DLL', '~/projects/owner-online-test/server-30s/Online.Server.dll'))   # (run, never written)
PACK = os.path.expanduser(os.environ.get('LOBBY_PACK', '/nonexistent'))   # (render1-vk127's copy: no pack by default, the server's own, as the owner's test server)


def address(port):
    return f'ws://127.0.0.1:{port}/ws'


class LocalServer:
    """the test server; options as Online.Server's words: laps, course, vote_seconds, choose_seconds, voting_minimum,
    cpu_fill ('always' fills the lobby with CPUs, so a lone player gets a race), straggler_wait_seconds; bridge: the
    relay's UDP bridged for a Windows game (None: when the game is Windows, said by WINDOWS=True)"""

    def __init__(self, port, name='driver-test', laps=1, course=1, vote_seconds=30, choose_seconds=30,
                 voting_minimum=None, cpu_fill=None, straggler_wait_seconds=None, bridge=True, bridge_seconds=200):
        self.port, self.name = port, name
        self.words = ['--laps', str(laps)] + (['--course', str(course)] if course is not None else []) + \
                     ['--vote-seconds', str(vote_seconds), '--choose-seconds', str(choose_seconds)]
        for word, v in (('--voting-minimum', voting_minimum), ('--cpu-fill', cpu_fill),
                        ('--straggler-wait-seconds', straggler_wait_seconds)):
            if v is not None:
                self.words += [word, str(v)]
        self.words += os.environ.get('LOBBY_SERVER_EXTRA', '').split()   # (render1-vk132: e.g. --start-countdown 25)
        self.bridge = UdpBridge(port + 1, bridge_seconds) if bridge else None
        self.address = address(port)

    def __enter__(self):
        assert os.path.isfile(SERVER), f'no built Online.Server at {SERVER}'
        runs = os.path.join(os.environ.get('FLOW_OUT', tempfile.gettempdir()), 'server-run')
        os.makedirs(runs, exist_ok=True)
        self.dir = tempfile.mkdtemp(prefix='s-', dir=runs)
        self.log = open(os.path.join(self.dir, 'server.log'), 'w')
        args = ['dotnet', SERVER, '--name', self.name, '--control-port', str(self.port), '--relay-port',
                str(self.port + 1), '--no-announce'] + self.words
        if os.path.isfile(PACK):
            args += ['--stat-pack', PACK]
        self.p = subprocess.Popen(args, cwd=self.dir, stdout=self.log, stderr=subprocess.STDOUT,
                                  stdin=subprocess.DEVNULL)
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
$lo.Client.IOControl(-1744830452, [byte[]](0,0,0,0), $null) | Out-Null   # (SIO_UDP_CONNRESET off: a game's socket closed must not end the bridge)
$to = [System.Net.IPEndPoint]::new([System.Net.IPAddress]::Parse('{wsl}'), {port})
$ups = @{{}}
$end = (Get-Date).AddSeconds({seconds})
Write-Output "bridge: up, Windows PID $PID (a socket up for each game, a closed game's socket survived: render1-vk132's two-game form)"
while ((Get-Date) -lt $end) {{
  $r = New-Object System.Collections.ArrayList
  [void]$r.Add($lo.Client)
  foreach ($u in $ups.Values) {{ [void]$r.Add($u[0].Client) }}
  [System.Net.Sockets.Socket]::Select($r, $null, $null, 200000)
  while ($lo.Available -gt 0) {{
    $ep = New-Object System.Net.IPEndPoint([System.Net.IPAddress]::Any, 0)
    try {{ $b = $lo.Receive([ref]$ep) }} catch {{ continue }}
    $k = $ep.ToString()
    if (-not $ups.ContainsKey($k)) {{ $ups[$k] = @((New-Object System.Net.Sockets.UdpClient(0)), $ep) }}
    [void]$ups[$k][0].Send($b, $b.Length, $to)
  }}
  foreach ($u in $ups.Values) {{
    while ($u[0].Available -gt 0) {{
      $ep = New-Object System.Net.IPEndPoint([System.Net.IPAddress]::Any, 0)
      try {{ $b = $u[0].Receive([ref]$ep); [void]$lo.Send($b, $b.Length, $u[1]) }} catch {{ break }}
    }}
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
