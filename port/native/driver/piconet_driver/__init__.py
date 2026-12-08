# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The game driver's client ("Playwright for Piconet"): handbook/driver.md. Python 3, standard library only.

    from piconet_driver import Game, expect
    with Game.start() as game:                 # or a test function test_x(game) run by `drive run`
        game.row("ONLINE").press()
        game.wait(page="online")
"""
from .errors import (DriverError, GameEnded, GameHung, GameRefused, HandshakeError, LocatorError,  # noqa: F401
                     ProtocolError, StartError, StartRefused, WaitTimeout)
from .game import Game, Locator, Locators, Pad, expect  # noqa: F401
from .wire import PROTO  # noqa: F401
