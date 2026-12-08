# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""THE FLOW WALK (render1-vk169; render1-b6's stage_direct.py, copied): the driver's program is the run folder itself (S10_DIR, no staging, no D: copy: main's 600 MB budget).
The game never writes into it (the driver's listing check stands); remove() keeps it."""
import os

import piconet_driver.start as st


def install(exe):
    def program_for(exe_=None, aurora=None):
        d = os.environ['S10_DIR']
        k = ('s10-direct', d)
        p = st._programs.get(k)
        if p is None:
            p = st.Program.__new__(st.Program)
            p.box = st.Sandbox.__new__(st.Sandbox)
            p.box.path = d
            p.dir = d
            p.stage_s = 0.0
            p.info = {'program': os.path.join(d, 'piconet-native.exe') + ' (render1-s10 run folder, not staged)',
                      'sha256': 'n/a', 'runtime': d, 'cache': 'none'}
            p.win_dir = st.winpath(p.dir)
            p.listing = st.listing(p.dir)
            p.games = 0
            p.unsure = None
            p.remove = lambda: (False, f'kept: {d} (render1-s10 run folder)')
            st._programs[k] = p
        return p

    st.program_for = program_for
