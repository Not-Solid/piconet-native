"""A game that crashes mid-test (APP_TEST_CRASH, app_crash.c): the failure names the crash's line and the dump."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from helpers import fails, has  # noqa: E402
from piconet_driver import GameEnded  # noqa: E402

START = {'env': {'APP_TEST_CRASH': '150'}, 'pictures': 'off'}


def test_crash_names_its_line_and_dump(game):
    e = fails(GameEnded, game.wait, still=36000, frames=36000)
    print('    the failure as it prints:\n' + '\n'.join('      ' + l for l in e.message.splitlines()[:6]))
    has(e.message, 'the game ended at frame', 'it crashed: ', 'Exit code')
    if game.hello['platform'] == 'windows':
        has(e.message, '.dmp)')                  # (the dump named in the crash's own words)
    game.failed = False                          # (the crash was this test's own doing)
