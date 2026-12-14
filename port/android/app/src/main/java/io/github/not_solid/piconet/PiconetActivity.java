// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
package io.github.not_solid.piconet;

import org.libsdl.app.SDLActivity;

/**
 * The app's one activity: SDL3's, loading libSDL3.so and the program (libmain.so), whose main runs as SDL_main on
 * SDL's thread: the same main as on PC (handbook/app.md "Android", L-ANDROID.1).
 */
public class PiconetActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "main"};
    }
}
