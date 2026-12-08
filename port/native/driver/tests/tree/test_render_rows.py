# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Options' Resolution and Render scale (render1 step 8: the owner's two rows, "as other PC games"): Render scale set and saved;
Resolution locked to the screen in Borderless, one of the screen's modes in Windowed.
  port/native/driver/drive run port/native/driver/tests/tree/test_render_rows.py [--size 2560x1440] [--owner-data]"""
from piconet_driver import expect

# (the native renderer's start prepares every pipeline under the preparing screen first: on Vulkan 7,000-12,500 pipelines at
# ~100-220 a second on the RTX 4090, warm cache or not (render1 step 8, step8.md); the game answers no request meanwhile, past
# the 20 s watchdog. The house's 3 minutes stay the cap.)
START = {'watchdog_s': 165, 'cap_s': 175.0}


def test_render_scale_set_and_saved(game):
    """Render scale (render1 step 8): a bar of 50-100% on GRAPHICS; set with the pad, read back from the tree and settings.json"""
    game.wait(page='main')   # (the pad's owner the main page, past the start's preparing screen: driver.md "Wait")
    game.row('OPTIONS').press()
    game.wait(page='options')
    game.find(id='options/tabs/graphics').click()
    row = game.find(id='options/graphics/render_scale')
    expect(row).value('100%')
    row.set('75%')
    expect(row).value('75%')
    game.wait(still=30)
    assert game.settings().get('renderScale') == 75, game.settings().get('renderScale')
    assert 'auroraSize' not in game.settings()


def test_resolution_borderless_then_windowed(game):
    """Resolution (render1 step 8): in Borderless the screen's size, locked; in Windowed one of the screen's modes, set with
    the pad, the window's client area following it"""
    game.wait(page='main')   # (the pad's owner the main page, past the start's preparing screen: driver.md "Wait")
    game.row('OPTIONS').press()
    game.wait(page='options')
    game.find(id='options/tabs/display').click()
    game.wait(still=10)
    res = game.all(id='options/display/resolution').nodes()
    assert len(res) == 1 and 'disabled' in (res[0].get('is') or []), res
    screen = res[0].get('value')
    assert screen and ' x ' in screen, res
    game.find(id='options/display/display_mode').set('Windowed')
    row = game.find(id='options/display/resolution')
    row.set('1920 x 1080')   # (up from Windowed's first place, two thirds of the screen: set() steps right for a non-number)
    expect(row).value('1920 x 1080')
    game.wait(still=30)
    place = game.settings().get('windowPlace') or {}
    assert place.get('width', 0) >= 1920 and place.get('height', 0) >= 1080, place
