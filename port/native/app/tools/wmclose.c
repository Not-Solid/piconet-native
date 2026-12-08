/* wmclose.c: wmclose.exe PID posts WM_CLOSE to process PID's program window (class PiconetNative), found by that exact
 * PID, as Alt+F4 or the title bar's X sends it; a test's close of its own hidden window (README "A hang: its dump, and
 * the close that always closes"). It prints the window, the time it posted and whether the post went.
 * Build (WSL): . port/native/tools/win-toolchain.sh; B=$HOME/linux-build/tools/LLVM-20.1.8-Linux-X64/bin
 *   $B/clang $WIN_T $WIN_INC -O1 -c wmclose.c -o wmclose.obj
 *   $B/lld-link /nologo /out:wmclose.exe wmclose.obj $WIN_LIBPATH user32.lib kernel32.lib ucrt.lib vcruntime.lib msvcrt.lib /subsystem:console
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: wmclose PID\n");
        return 2;
    }
    const DWORD pid = (DWORD)strtoul(argv[1], NULL, 10);
    HWND h = NULL;
    int n = 0;
    while ((h = FindWindowExW(NULL, h, L"PiconetNative", NULL)) != NULL) {
        DWORD p = 0;
        GetWindowThreadProcessId(h, &p);
        if (p != pid)
            continue;
        SYSTEMTIME t;
        GetLocalTime(&t);
        const BOOL ok = PostMessageW(h, WM_CLOSE, 0, 0);
        printf("wmclose: WM_CLOSE posted to window %p of PID %lu at %02d:%02d:%02d.%03d: %s\n", (void *)h, (unsigned long)pid,
               t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, ok ? "ok" : "failed");
        n++;
    }
    if (!n) {
        printf("wmclose: no PiconetNative window of PID %lu\n", (unsigned long)pid);
        return 1;
    }
    return 0;
}
