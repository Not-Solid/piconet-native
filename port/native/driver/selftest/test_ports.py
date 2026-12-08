# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The port rule (PROTOCOL.md "Connection", piconet_driver/ports.py) on made-up netsh and netstat texts."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from helpers import fails, has  # noqa: E402
from piconet_driver import StartError, ports  # noqa: E402

NETSH = '''
Protocol tcp Port Exclusion Ranges

Start Port    End Port
----------    --------
      5357        5357
     20000       20099
     20100       20199     *
     55813       55912

* - Administered port exclusions.
'''

NETSTAT = '''
Active Connections

  Proto  Local Address          Foreign Address        State           PID
  TCP    0.0.0.0:135            0.0.0.0:0              LISTENING       1572
  TCP    0.0.0.0:23130          0.0.0.0:0              LISTENING       9001
  TCP    127.0.0.1:20200        0.0.0.0:0              LISTENING       9002
  TCP    127.0.0.1:20201        127.0.0.1:50001        ESTABLISHED     9003
  TCP    [::]:20202             [::]:0                 LISTENING       9004
'''


def test_parses_netsh_and_netstat():
    assert ports.parse_excluded(NETSH) == [(5357, 5357), (20000, 20099), (20100, 20199), (55813, 55912)]
    assert ports.parse_listening(NETSTAT.replace('\n', '\r\n')) == {135, 23130, 20200, 20202}   # (CRLF as Windows')


def test_allowed_ports():
    ex, busy = ports.windows_inputs(NETSH, NETSTAT)
    assert not ports.allowed(19999, ex, busy)                     # below the range
    assert not ports.allowed(41000, ex, busy)                     # above it
    assert not ports.allowed(20050, ex, busy)                     # excluded (Hyper-V's block)
    assert not ports.allowed(20150, ex, busy)                     # excluded (administered)
    assert not ports.allowed(23130, ex, busy)                     # a Windows program listens (the tablet driver)
    assert not ports.allowed(20202, ex, busy)                     # an IPv6 listener
    assert ports.allowed(20201, ex, busy)                         # only ESTABLISHED: free to take
    assert ports.allowed(30000, ex, busy)


def test_listen_takes_an_allowed_port():
    ex, busy = ports.windows_inputs(NETSH, NETSTAT)
    draws = iter([20050, 23130, 50000, 20202, 31234])
    s = ports.listen(True, ex, busy, rand=lambda: next(draws))
    try:
        assert s.getsockname() == ('127.0.0.1', 31234)
    finally:
        s.close()
    s = ports.listen(True, ex, busy)                               # random draws: always inside the rule
    try:
        p = s.getsockname()[1]
        assert ports.allowed(p, ex, busy), p
    finally:
        s.close()
    s = ports.listen(False)                                        # a Linux game: any free loopback port
    try:
        assert s.getsockname()[0] == '127.0.0.1'
    finally:
        s.close()


def test_no_port_left_is_said():
    e = fails(StartError, ports.listen, True, [(ports.LOW, ports.HIGH)], set(), tries=50)
    has(e.message, 'no port for the game to dial', '20000-40999', '0 ports of the range are allowed',
        'No game was started')


def test_unreadable_inputs_are_refused():
    e = fails(StartError, ports.windows_inputs, 'The requested operation requires elevation.', NETSTAT)
    has(e.message, 'cannot read `netsh.exe int ipv4 show excludedportrange protocol=tcp`', 'No game was started')
    e = fails(StartError, ports.windows_inputs, NETSH, 'nothing here')
    has(e.message, 'cannot read `netstat.exe -ano -p TCP`')
