# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""A test that only waits (the parent tests in test_outside.py start a runner on it and stop that runner from outside).
Not named test_*.py: a folder's run never collects it."""


def test_waits(game):
    game.wait(still=36000, frames=36000)      # (until the runner is stopped; the game's 170 s cap at most)
