/* app_driver_keys.h: the keys a driver may press (port/native/driver/PROTOCOL.md `key`), one row each:
 *   K(NAME, VK, SCAN, EXT, SDLK, SDLSCAN)
 * NAME the protocol's word; VK Windows' virtual key; SCAN its set-1 scan code and EXT 1 for an extended key (the
 * WM_KEYDOWN lParam a real keyboard gives, so the input module's DirectInput codes read it: app_window.c dik_key);
 * SDLK and SDLSCAN SDL's key code and scan code (app_window_sdl.c key_event). Each user defines K to take what it needs
 * (app_driver_proto.c the names, app_window.c the Windows columns, app_window_sdl.c SDL's); the tokens it leaves out are
 * never expanded. A key here is the key alone: it never types (that is `text`).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#define APP_DRIVER_KEYS \
    K("Enter", 0x0D, 0x1C, 0, SDLK_RETURN, SDL_SCANCODE_RETURN) \
    K("Escape", 0x1B, 0x01, 0, SDLK_ESCAPE, SDL_SCANCODE_ESCAPE) \
    K("Space", 0x20, 0x39, 0, SDLK_SPACE, SDL_SCANCODE_SPACE) \
    K("Tab", 0x09, 0x0F, 0, SDLK_TAB, SDL_SCANCODE_TAB) \
    K("Backspace", 0x08, 0x0E, 0, SDLK_BACKSPACE, SDL_SCANCODE_BACKSPACE) \
    K("Delete", 0x2E, 0x53, 1, SDLK_DELETE, SDL_SCANCODE_DELETE) \
    K("Insert", 0x2D, 0x52, 1, SDLK_INSERT, SDL_SCANCODE_INSERT) \
    K("Home", 0x24, 0x47, 1, SDLK_HOME, SDL_SCANCODE_HOME) \
    K("End", 0x23, 0x4F, 1, SDLK_END, SDL_SCANCODE_END) \
    K("PageUp", 0x21, 0x49, 1, SDLK_PAGEUP, SDL_SCANCODE_PAGEUP) \
    K("PageDown", 0x22, 0x51, 1, SDLK_PAGEDOWN, SDL_SCANCODE_PAGEDOWN) \
    K("Up", 0x26, 0x48, 1, SDLK_UP, SDL_SCANCODE_UP) \
    K("Down", 0x28, 0x50, 1, SDLK_DOWN, SDL_SCANCODE_DOWN) \
    K("Left", 0x25, 0x4B, 1, SDLK_LEFT, SDL_SCANCODE_LEFT) \
    K("Right", 0x27, 0x4D, 1, SDLK_RIGHT, SDL_SCANCODE_RIGHT) \
    K("Shift", 0x10, 0x2A, 0, SDLK_LSHIFT, SDL_SCANCODE_LSHIFT) \
    K("Ctrl", 0x11, 0x1D, 0, SDLK_LCTRL, SDL_SCANCODE_LCTRL) \
    K("Alt", 0x12, 0x38, 0, SDLK_LALT, SDL_SCANCODE_LALT) \
    K("F1", 0x70, 0x3B, 0, SDLK_F1, SDL_SCANCODE_F1) \
    K("F2", 0x71, 0x3C, 0, SDLK_F2, SDL_SCANCODE_F2) \
    K("F3", 0x72, 0x3D, 0, SDLK_F3, SDL_SCANCODE_F3) \
    K("F4", 0x73, 0x3E, 0, SDLK_F4, SDL_SCANCODE_F4) \
    K("F5", 0x74, 0x3F, 0, SDLK_F5, SDL_SCANCODE_F5) \
    K("F6", 0x75, 0x40, 0, SDLK_F6, SDL_SCANCODE_F6) \
    K("F7", 0x76, 0x41, 0, SDLK_F7, SDL_SCANCODE_F7) \
    K("F8", 0x77, 0x42, 0, SDLK_F8, SDL_SCANCODE_F8) \
    K("F9", 0x78, 0x43, 0, SDLK_F9, SDL_SCANCODE_F9) \
    K("F10", 0x79, 0x44, 0, SDLK_F10, SDL_SCANCODE_F10) \
    K("F11", 0x7A, 0x57, 0, SDLK_F11, SDL_SCANCODE_F11) \
    K("F12", 0x7B, 0x58, 0, SDLK_F12, SDL_SCANCODE_F12) \
    K("A", 'A', 0x1E, 0, SDLK_A, SDL_SCANCODE_A) \
    K("B", 'B', 0x30, 0, SDLK_B, SDL_SCANCODE_B) \
    K("C", 'C', 0x2E, 0, SDLK_C, SDL_SCANCODE_C) \
    K("D", 'D', 0x20, 0, SDLK_D, SDL_SCANCODE_D) \
    K("E", 'E', 0x12, 0, SDLK_E, SDL_SCANCODE_E) \
    K("F", 'F', 0x21, 0, SDLK_F, SDL_SCANCODE_F) \
    K("G", 'G', 0x22, 0, SDLK_G, SDL_SCANCODE_G) \
    K("H", 'H', 0x23, 0, SDLK_H, SDL_SCANCODE_H) \
    K("I", 'I', 0x17, 0, SDLK_I, SDL_SCANCODE_I) \
    K("J", 'J', 0x24, 0, SDLK_J, SDL_SCANCODE_J) \
    K("K", 'K', 0x25, 0, SDLK_K, SDL_SCANCODE_K) \
    K("L", 'L', 0x26, 0, SDLK_L, SDL_SCANCODE_L) \
    K("M", 'M', 0x32, 0, SDLK_M, SDL_SCANCODE_M) \
    K("N", 'N', 0x31, 0, SDLK_N, SDL_SCANCODE_N) \
    K("O", 'O', 0x18, 0, SDLK_O, SDL_SCANCODE_O) \
    K("P", 'P', 0x19, 0, SDLK_P, SDL_SCANCODE_P) \
    K("Q", 'Q', 0x10, 0, SDLK_Q, SDL_SCANCODE_Q) \
    K("R", 'R', 0x13, 0, SDLK_R, SDL_SCANCODE_R) \
    K("S", 'S', 0x1F, 0, SDLK_S, SDL_SCANCODE_S) \
    K("T", 'T', 0x14, 0, SDLK_T, SDL_SCANCODE_T) \
    K("U", 'U', 0x16, 0, SDLK_U, SDL_SCANCODE_U) \
    K("V", 'V', 0x2F, 0, SDLK_V, SDL_SCANCODE_V) \
    K("W", 'W', 0x11, 0, SDLK_W, SDL_SCANCODE_W) \
    K("X", 'X', 0x2D, 0, SDLK_X, SDL_SCANCODE_X) \
    K("Y", 'Y', 0x15, 0, SDLK_Y, SDL_SCANCODE_Y) \
    K("Z", 'Z', 0x2C, 0, SDLK_Z, SDL_SCANCODE_Z) \
    K("0", '0', 0x0B, 0, SDLK_0, SDL_SCANCODE_0) \
    K("1", '1', 0x02, 0, SDLK_1, SDL_SCANCODE_1) \
    K("2", '2', 0x03, 0, SDLK_2, SDL_SCANCODE_2) \
    K("3", '3', 0x04, 0, SDLK_3, SDL_SCANCODE_3) \
    K("4", '4', 0x05, 0, SDLK_4, SDL_SCANCODE_4) \
    K("5", '5', 0x06, 0, SDLK_5, SDL_SCANCODE_5) \
    K("6", '6', 0x07, 0, SDLK_6, SDL_SCANCODE_6) \
    K("7", '7', 0x08, 0, SDLK_7, SDL_SCANCODE_7) \
    K("8", '8', 0x09, 0, SDLK_8, SDL_SCANCODE_8) \
    K("9", '9', 0x0A, 0, SDLK_9, SDL_SCANCODE_9) \
    K("Minus", 0xBD, 0x0C, 0, SDLK_MINUS, SDL_SCANCODE_MINUS) \
    K("Equals", 0xBB, 0x0D, 0, SDLK_EQUALS, SDL_SCANCODE_EQUALS) \
    K("LeftBracket", 0xDB, 0x1A, 0, SDLK_LEFTBRACKET, SDL_SCANCODE_LEFTBRACKET) \
    K("RightBracket", 0xDD, 0x1B, 0, SDLK_RIGHTBRACKET, SDL_SCANCODE_RIGHTBRACKET) \
    K("Semicolon", 0xBA, 0x27, 0, SDLK_SEMICOLON, SDL_SCANCODE_SEMICOLON) \
    K("Apostrophe", 0xDE, 0x28, 0, SDLK_APOSTROPHE, SDL_SCANCODE_APOSTROPHE) \
    K("Grave", 0xC0, 0x29, 0, SDLK_GRAVE, SDL_SCANCODE_GRAVE) \
    K("Backslash", 0xDC, 0x2B, 0, SDLK_BACKSLASH, SDL_SCANCODE_BACKSLASH) \
    K("Comma", 0xBC, 0x33, 0, SDLK_COMMA, SDL_SCANCODE_COMMA) \
    K("Period", 0xBE, 0x34, 0, SDLK_PERIOD, SDL_SCANCODE_PERIOD) \
    K("Slash", 0xBF, 0x35, 0, SDLK_SLASH, SDL_SCANCODE_SLASH)

/* the rows' order is the key's number (app_driver_proto.h adp_req.key); these three are the modifiers */
enum { APP_DRIVER_KEY_SHIFT = 15, APP_DRIVER_KEY_CTRL = 16, APP_DRIVER_KEY_ALT = 17 };
