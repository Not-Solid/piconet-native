# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The driver's failures. Every message is written for an agent that has only that message and the trace: what was
asked, what was there instead, and where the trace is (the runner adds the trace's folder to every failure)."""


class DriverError(Exception):
    """Any failure of the driver or of the game under it."""

    def __init__(self, message, **facts):
        super().__init__(message)
        self.message = message
        self.facts = facts          # machine-readable extras (the trace keeps them)

    def __str__(self):
        return self.message


class StartError(DriverError):
    """The game could not be started (the cap, the disk, the staging, the program ended before the handshake)."""


class StartRefused(StartError):
    """The start was refused before anything was staged, at once, never after a wait or a retry (start.start_checks,
    before every game): the owner plays (RC 3) or 8 or more games run on the PC (RC 4). The runner starts no further
    game: its run stops there and `drive` exits with RC."""

    def __init__(self, message, rc=3, **facts):
        super().__init__(message, **facts)
        self.rc = rc


class HandshakeError(DriverError):
    """The game's handshake was wrong: its key proof, its protocol version, or what it sent."""


class GameEnded(DriverError):
    """The game ended, crashed or closed the connection while the test still needed it."""


class GameHung(DriverError):
    """The game stopped answering: no reply within the wall-clock watchdog."""


class GameRefused(DriverError):
    """The game answered a request with ok:false (a code other than the ones below)."""

    def __init__(self, message, code=None, reply=None, **facts):
        super().__init__(message, **facts)
        self.code = code
        self.reply = reply


class LocatorError(DriverError):
    """A locator matched nothing, or several where one was asked for, or only disabled nodes."""


class WaitTimeout(DriverError):
    """A wait or an expect ran out of frames."""


class ProtocolError(DriverError):
    """The game sent something the protocol does not allow (a malformed line, a wrong id)."""
