"""A test that only waits (the parent tests in test_outside.py start a runner on it and stop that runner from outside).
Not named test_*.py: a folder's run never collects it."""


def test_waits(game):
    game.wait(still=36000, frames=36000)      # (until the runner is stopped; the game's 170 s cap at most)
