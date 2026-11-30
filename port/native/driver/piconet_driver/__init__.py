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
