# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The smoke test's parts (`drive smoke`, handbook/driver.md "The smoke test"): each a name, its test files (relative
to port/native/driver; the tree's own walks listed as they are, never copied), a -k word or None, and what it proves.
Every test is its own game, with the health hooks around it (piconet_driver/health.py). LAND: the set land.sh's gate
"smoke" runs at every landing (app/tools/smoke-gate.sh); --full: every part, run before a release."""
PARTS = [
    ('boot', ['smoke/test_boot.py'], None,
     'a player\'s start: the start report\'s every unit, the main page, nothing unnamed'),
    ('pages', ['tests/tree/test_every_page.py'], None,
     'every page a player reaches (three games: title, Options, Course & Music; Practice, Online, Create, Replays; '
     'the Garage)'),
    ('pages-online', ['tests/tree/test_every_page_online.py'], None,
     'ONLINE, QUICK PLAY and CUSTOM LOBBIES on this PC\'s test server'),
    ('courses', ['smoke/test_courses.py'], None,
     'each course of Course & Music chosen as a player chooses it, the demo behind the menu racing there'),
    ('lap', ['smoke/test_lap.py'], None,
     'a practice lap driven through the pad, its recording played back in REPLAYS to the same lap'),
    ('online', ['smoke/test_online.py'], None,
     'a race of the lobby on this PC\'s test server: ready, the race, its place, its end, the lobby again'),
]
# (the session coordinator's decision, 2026-11-21: landings happen many times a day and the online part needs the
# piconet-service build, which is outside the repo: online, the pages and the courses run before a release, --full)
LAND = ['boot', 'lap']
# Parts a Linux run (lavapipe) cannot hold in a test game's 3 minutes (measured 2026-11-21): said and left out of
# `drive smoke --linux` unless named with --part.
NOT_ON_LINUX = {
    'lap': 'its lockstep frames take about 150 ms under lavapipe (998 frames in 147 s): the line, the lap and the '
           'replay (about 6400 frames) need about 16 minutes',
    'courses': '10 course switches a game (about 5100 frames): at the lap part\'s 150 ms a frame, about 13 minutes '
               '(not run on Linux)',
}
