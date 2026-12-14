/* shell/main.c: the stand-in program of the Android shell (L-ANDROID.1). The APK's libmain.so is the program itself
 * (build-fast.sh android-arm64, built where the decomp is); this stand-in takes its place where the game cannot be built
 * (CI, a machine without the disc), so the shell, SDL3's activity, the library's start and the frame loop are proven
 * on their own. It links the program's entry unit (port/native/app/entry_cpu.c: the latch, the processor check, the
 * build line), says the start's lines as the program does (start: UNIT: DECIDED: WHY), and runs a frame loop: a
 * clear colour a frame, the app's lifecycle events logged, a line every 120 frames.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <dlfcn.h>

const char *app_build_line(void); /* entry_cpu.c */

static void say(const char *line) { SDL_Log("%s", line); }

/* the app's lifecycle as it happens: SDL3 gives these events to a watch at once (the queue may see them late, after
 * the activity's pause blocked the loop: the first emulator run never saw them there) */
static bool SDLCALL lifecycle(void *user, SDL_Event *e)
{
    (void)user;
    if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND)
        say("shell: lifecycle: background");
    else if (e->type == SDL_EVENT_DID_ENTER_FOREGROUND)
        say("shell: lifecycle: foreground");
    return true;
}

/* the renderer beside the shell (L-ANDROID.3: build-renderer.sh's libaurora-present.so, when the APK packs it): loaded
 * as the program loads it (its own libSDL3.so the APK's), and its start's entry found. Not started: the stand-in has no
 * game for it to draw. */
static void renderer_probe(void)
{
    void *lib = dlopen("libaurora-present.so", RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
        SDL_Log("start: renderer: none loaded (%s)", dlerror());
        return;
    }
    SDL_Log("start: renderer: libaurora-present.so loaded, aurora_present_start %s, aurora_present_render_size %s",
            dlsym(lib, "aurora_present_start") ? "found" : "MISSING",
            dlsym(lib, "aurora_present_render_size") ? "found" : "MISSING");
}

int main(int argc, char **argv)
{
    (void)argc, (void)argv;
    say(app_build_line());
    say("start: shell: stand-in: the Android shell without the game (port/android/shell); the APK with the program "
        "packs build-fast.sh android-arm64's libmain.so instead");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        SDL_Log("start: video: failed: %s", SDL_GetError());
        return 1;
    }
    SDL_Log("start: video: %s: SDL %d.%d.%d", SDL_GetCurrentVideoDriver(), SDL_MAJOR_VERSION, SDL_MINOR_VERSION,
            SDL_MICRO_VERSION);
    SDL_Window *w = NULL;
    SDL_Renderer *r = NULL;
    if (!SDL_CreateWindowAndRenderer("Piconet", 0, 0, SDL_WINDOW_FULLSCREEN, &w, &r)) {
        SDL_Log("start: window: failed: %s", SDL_GetError());
        return 1;
    }
    SDL_Log("start: window: renderer %s", SDL_GetRendererName(r));
    SDL_AddEventWatch(lifecycle, NULL);
    renderer_probe();
    int running = 1, background = 0;
    Uint64 frames = 0;
    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_TERMINATING:
                running = 0;
                break;
            case SDL_EVENT_WILL_ENTER_BACKGROUND:
                background = 1;
                break;
            case SDL_EVENT_DID_ENTER_FOREGROUND:
                background = 0;
                break;
            case SDL_EVENT_FINGER_DOWN:
                SDL_Log("shell: finger down %.3f %.3f", e.tfinger.x, e.tfinger.y);
                break;
            default:
                break;
            }
        }
        if (background) {
            SDL_Delay(50);
            continue;
        }
        const Uint8 k = (Uint8)(frames & 0xFF);
        SDL_SetRenderDrawColor(r, 16, (Uint8)(k / 2), (Uint8)(64 + k / 4), 255);
        SDL_RenderClear(r);
        SDL_RenderPresent(r);
        if (++frames % 120 == 0)
            SDL_Log("shell: frame loop: %llu frames", (unsigned long long)frames);
    }
    SDL_DestroyRenderer(r);
    SDL_DestroyWindow(w);
    SDL_Quit();
    return 0;
}
