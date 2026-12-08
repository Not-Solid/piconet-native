# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Traces and the runner: a failing test's trace explains the failure alone (its step, tree, log and picture), the
HTML page is one self-contained file, and the runner's -k, START, SHARE, results file and exit status."""
import json
import os
import subprocess

from helpers import DRIVE, has, tmp
from piconet_driver import trace


def run(folder, body, *extra):
    p = os.path.join(folder, 'test_t.py')
    with open(p, 'w') as f:
        f.write(body)
    out = os.path.join(folder, 'out')
    r = subprocess.run([DRIVE, 'run', p, '--fake', '--out', out, *extra], capture_output=True, timeout=120)
    return r.returncode, r.stdout.decode() + r.stderr.decode(), out


def test_failing_trace_explains_itself():
    d = tmp('trace')
    rc, text, out = run(d, '''
def test_goes_to_the_lobby(game):
    game.row("ONLINE").press()
    game.wait(page="online")
    game.row("CUSTOM LOBBY").press(frames=30)     # (the row is "CUSTOM LOBBIES": the test is wrong on purpose)
''')
    assert rc == 1, text
    tdir = os.path.join(out, 'test_t', 'test_goes_to_the_lobby')
    has(text, 'FAIL  test_t.py::test_goes_to_the_lobby', f'trace: {tdir}')
    t = trace.text(tdir)
    has(t, 'result: FAILED', ">> step 5: find(role='row', label='CUSTOM LOBBY').press(frames=30)",
        "FAILED at ", 'test_t.py:5 in step 5', "matches no node on page 'online'",
        'nearest: row online/custom "CUSTOM LOBBIES"', 'the tree at the failure (tree-',
        'row online/quick "QUICK PLAY" [focused]', "the game's last log lines:", 'menu: page online (from main)',
        'picture: ', 'shot-', 'failure.png', 'sandbox: kept: ')
    res = json.load(open(os.path.join(tdir, 'result.json')))
    assert res['status'] == 'failed' and res['hello']['commit'] == 'fake00000000', res
    for f in ('steps.jsonl', 'game.log', 'report.json', 'result.json'):
        assert os.path.isfile(os.path.join(tdir, f)), f
    page = trace.write_html(tdir)
    html = open(page, encoding='utf-8').read()
    has(html, 'data:image/png;base64,', 'CUSTOM LOBBIES', 'class="bad"', '<details open>')
    assert '<script' not in html and 'http://' not in html and 'https://' not in html and '@import' not in html
    r = subprocess.run([DRIVE, 'trace', tdir, '--html'], capture_output=True, timeout=60)
    has(r.stdout.decode(), 'FAILED at', f'html: {page}')


def test_runner_k_start_share_and_results():
    d = tmp('runner')
    rc, text, out = run(d, '''
START = {"frames": 50}
SHARE = True

def test_a_one(game):
    game.row("OPTIONS").press()
    game.wait(page="options")

def test_a_two_shares_the_game(game):
    game.wait(page="options", frames=1)     # (the game of test_a_one, still on Options)

def test_b_left_out(game):
    raise AssertionError("not run: -k leaves it out")
''', '-k', 'test_t')
    assert rc == 1, text      # (test_b_left_out matches -k test_t too, and fails)
    rc, text, out = run(tmp('runner2'), open(os.path.join(d, 'test_t.py')).read(), '-k', 'test_a')
    has(text, 'drive: 2 tests in 1 files', 'PASS  test_t.py::test_a_one', 'PASS  test_t.py::test_a_two_shares_the_game',
        'drive: 2 of 2 passed')
    assert rc == 0, text
    res = open(os.path.join(out, 'results.txt')).read()
    has(res, 'PASS  test_t.py::test_a_one', 'drive: 2 of 2 passed')


def test_no_tests_is_not_a_pass():
    d = tmp('none')
    rc, text, out = run(d, 'def helper(game):\n    pass\n')
    assert rc == 1 and 'drive: 0 of 0 passed' in text, text
