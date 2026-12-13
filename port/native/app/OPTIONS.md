# Options: every launcher setting in the native program (native/options, 2026-11-15)

The native program reads the launcher's `settings.json` (`--data DIR`, Launcher.Core `Settings.cs`, release-065) at
the start in place of a launch file and writes it back when Options change a value (`app_core.cpp`, "the player's
settings"). The pages are `menu/menu_options.c` (flat, as the Garage's stations); their values are `app_menu.c`'s
(`option_look`, `option_step`) over `app_settings` and the input module's four ports (`app_input.h`, "Options'
CONTROLLER page").

**When a change applies.** *At once*: the value is used from the next frame, nothing waits for it and no picture is
lost (the picture's rows: "The picture's rows at once", below). *Next race*: the next race started (from the menu or
online) reads it. *Next start*: only what the start itself reads: Monitor, Skip title screen, Game disc, Graphics cache and
Server (the online link is made once, at the start). No picture row waits for the next start any more: Ray tracing, the
last one, applies while running too (below).

**Ray tracing is off for now** (owner 2026-11-18: bloom from HDR highlights needs the ray tracing reworked; until then it is switched off, its code kept): the row is hidden, no setting, launch key (`auroraRayTracing`) or race text brings the ray set, an `AURORA_RT` in the environment is dropped before Aurora starts, and the background preparation walks the plain look only (app_core.h `app_rays_available`). `rayTracing` stays in settings.json as the player left it and is never written. Developers: `APP_RAYS=1` makes everything below as it was.

## The picture's rows at once (native/live-picture, 2026-11-15)

Native is the whole program, so the picture's rows no longer wait for a start (owner: "Why do the graphics options
change at the next start?"). Options hands every change to `app_settings_picture` (app_core.cpp) and Aurora's
`aurora_present_settings` (recompcore aurora/live; gfx.h `gfx_aurora_settings`): Aurora's values come from the same
mapping as the start's environment switches (`aurora::Switches`, over the environment as it was before the start set any),
and Aurora's thread takes them between two frames. Nothing waits for them, and the game's steps never see them
(trace.csv byte-equal: Checks below).

| Row | How it applies | From |
|---|---|---|
| Aspect ratio | the core's `fzgx::SetPicture`: the game's screen option and true widescreen's word as PlainField writes them; the picture's shape (`aurora_present_picture_shape`), the menu's text edges (`menu_set_picture_width`) and the pointer follow | the next field |
| Display mode | `app_window.c` `app_window_set_mode`: the window's style and place (Windowed: `windowPlace`, else 2/3 of the screen centred); Aurora follows the client area (`follow_window`: swap chain and frame buffer made again, ~10 ms); Windowed asks Aurora for neither VRR nor CRT simulation (`app_settings_picture`). Alt+Enter flips it the same way (`app_display_mode_toggle`) | at once |
| Vertical sync | the surface configured again with the new present mode (Fifo while Vertical sync or High refresh is on), nothing else made again | the next frame |
| High refresh | the start readies the redraw for 240 whatever the setting (with a window: the HIGH_REFRESH_SET as for Up to 240, the run ahead started); the setting is then the run ahead's Up to N (`runahead::SetAsked`), Off its 60 path (a 60 Hz screen's: nothing between, the redraw's bundles not made: `AURORA_REDRAW_IDLE`) | the run ahead's next pass |
| Resolution | the render scale followed as a window resize is (`follow_window`): the frame buffer made again | the next frame |
| Anti-aliasing | made ahead: every pipeline drawn on the scene's target in the last 600 frames is compiled at the new sample count on the compile threads while the picture goes on at the old one; then the scene's targets are made again at a frame's start (20 s at most; a frame held for pictures between is let go: none until the next true frame) | once its pipelines are ready |
| Anisotropic filtering | the samplers' anisotropy (a sampler is looked up by its descriptor: a new one made once for each new form) | the next frame |
| Colourblind filter | one filter pass made at the first present, its matrix a uniform: a change writes 48 bytes | the next present |
| Per-pixel lighting | the program's own switch (`gfx_set_per_pixel_lighting`, gfx.h) told to Aurora (`aurora_present_per_pixel_lighting`): the lit pipelines drawn in the last 600 frames made ahead in the other form on the compile threads, then the draws' keys switched between two frames (20 s at most) | once its pipelines are ready |
| Load custom textures | the program's own (`gfx_texture_packs`, gfx.h) told to Aurora (`aurora_present_texture_packs`): on, Aurora's pack thread lists the pack folders and their replacements (no frame waits on it); a pack that fits a quarter of the GPU's memory (at most 3 GB) is then read whole into GPU memory in the background, at most 4 MB published a frame (the HD pack: ~2 s in the menu's first frames), so each texture is replaced from its first draw; a larger pack's replacements are read at their textures' first draws, the game's own drawn until each is in. Textures are named as Dolphin names them. Off: the replacements let go, the game's own textures from the next frames | the next frames (each replacement once it is read) |
| Motion blur | the program's own switch (`gfx_set_motion_blur`, gfx.h): the next picture's motion blur drawn or left out, and Aurora told (`gfx_aurora_motion_blur`) so that off its scene keeps no motion target (the targets made again about half a second later, as a change of Anti-aliasing) | the next picture |
| Motion blur shutter | the program's own (`gfx_set_motion_blur_shutter_ms`, gfx.h): the shutter time the next post carries (GX_AURORA_POST) | the next picture |
| HDR | Aurora's own HDR setting (recompcore `lib/webgpu/hdr.hpp`; `AURORA_HDR=0|1` at every start, then the settings' `hdr` word): on, the scene's pipelines drawn in the last 600 frames are made ahead for a float scene while the picture goes on, then at a frame's start the surface is configured again in scRGB (16-bit float), the scene's targets made float. Off: back to the 8-bit surface and scene the same way: today's picture. Aurora watches the window's screen (every 2 s): on a screen not in HDR mode the row is greyed and its line says why (`gfx_aurora_hdr`), the setting kept; HDR comes on by itself when the screen goes into HDR mode, and the paper white follows Windows's "SDR content brightness" | on: once its pipelines are ready (about half a second); off: the same |
| Ray tracing (off for now: above; with `APP_RAYS=1` as here) | with a window the start brings the ray set whatever the setting (`AURORA_RT_SHOWN=0` when off: Aurora's device takes the shared textures, the live pass compiles its shaders, and every switch of the set applies only while the rays are shown, recompcore `rt_rays.hpp`). On: the files the shown and the background race opened go to Aurora again from a thread (app_dvd.c `app_dvd_models_again`), the course's ray scene is made on Aurora's scene thread, the rays' look's pipelines (drawn in the last 600 frames, and each draw's while waiting, at both formats) are made ahead, then the live pass's targets and the course's GPU structures on a thread of their own, the picture going on plain meanwhile (the row says "Turning on."); then, at a frame's start, the rays, their look and their float targets (20 s at most). Off: at the next frame, the scene and the track's GPU structures let go. The game's drop shadow follows the rays in the picture (`fzgx::SetRays`) | on: once the scene and pipelines are ready; off: the next frame |

**Checked** (2026-11-15, native/live-picture with recompcore aurora/live; runs `lp-flip3` and `lp-base1`, hidden and muted,
paced in the hidden window at 59.94/s, 5800 frames, the menu script flipping every row in turn over a throwaway
settings.json): every row took (Aurora's log line per change); the shots before and after changed (4:3 1920x1440 and back,
2x 1593x896 and back, MSAA and 16x pictures whole); trace.csv byte-equal across three runs that flipped every row and one
that only opened Options (md5 c8649d3a). No stall of the window's thread over 50 ms after the boot (APP_WATCH_MS=50). The
picture: no frame over 30 ms apart from the two MSAA switches (42 and 37 ms, one frame each: the scene's targets made in
under 10 ms, the rest the GPU's first frame on them) and no catch-up. Before the fixes in the same branch: a new frame buffer
configured the surface again too (25-30 ms a change, now 5-11), and after MSAA's change its other ~5,000 known pipelines
compiled on all eight threads (late frames and 12 catch-ups; now two threads).

## The file

- **Read.** Each member as the launcher reads it: JSON Web names (camelCase), enums by their camelCase name (any case)
  or number, the launcher's ranges (SettingsCheck); a member missing or off its list is the launcher's default. The
  file at most 1 MiB. A missing file: the program's own start (true widescreen, High refresh Off: advanced features off by default, owner 2026-11-22) and nothing
  written until Options change a value. A broken file (not one JSON object): read as the defaults and **never written
  over** (a change says `settings.json not written`).
- **Written.** Every member Options sets in the launcher's encoding; every other member, known or unknown, kept as
  read (the members come out in name order: picojson's object is a map; the launcher reads them by name); written
  beside the file and moved over. `refreshRate` (before 0.6.0) is taken out when High
  refresh is written (the launcher writes none since 0.6.0); `recordPractice` is left out when off (the launcher's
  `WhenWritingDefault`); `racer.name` is set inside `racer`, other racer members kept.

## Inventory

54 members: the launcher's 46 (`Settings.cs` release-065) and `followProgression` (native's own); plus `skipTitle` (GAME)
and `storageAdvanced` (STORAGE) (native/optpolish's, 2026-11-16); plus the emblem
switch (`showOtherEmblems`, native/emblem's, on ONLINE), `hdr` (native/hdr's, on GRAPHICS), `motionBlur` (native/motionblur's, on GRAPHICS) and
`motionBlurShutter` (native/mblur's, on GRAPHICS; it replaced native/sliderhold's `motionBlurStrength`). Plus `vrr` (native/vrr's, on DISPLAY) and `crtSimulation` (native/crt's, on DISPLAY; it replaced native/vrr's `blackFrameInsertion`, removed 2026-11-17 and not written back). Before: native/dev 03560041 (Options had 11 rows). Recomp: what the launcher's
launch file (RecompLaunch.cs, GameLaunchFile.cs) does with it in 0.6.5.

### Shown and working (30 members on 50 rows, the 4 ports' files; `raceCamera` applied without a row)

| Page | Row (launcher label) | Key | What it does | The recomp | Native before | Native now | When |
|---|---|---|---|---|---|---|---|
| DISPLAY | Monitor: Main / Screen N (size, Hz) | `display` (native's own; absent: the main screen) | the screen the window opens on, by Windows' number (\\.\DISPLAYn); a screen no longer there: the main one. The list is read once a run (app_menu.c `display_at`); no row with one screen or on Linux | - | - | arrows | next start |
| DISPLAY | Display mode: Borderless / Windowed | `displayMode` (native's own: `"windowed"`, left out at Borderless); `windowPlace` {x, y, width, height, maximized}: Windowed's frame in the screen's pixels (Linux: the client area's), written at the end of a move or resize, a maximise, the switch and the close, and with it `display` (Monitor follows the window) | Borderless: the window over the whole screen; Windowed: a normal window, moved and resized. Alt+Enter switches (the row follows). VRR and CRT simulation only in Borderless (their rows greyed with "Only in Borderless display mode"); HDR and High refresh work in both | (`fullScreen` Borderless / Exclusive, not read) | - | switch (native/windowed, 2026-11-18) | at once |
| DISPLAY | Resolution: the screen's own modes (W x H) | none of its own: Windowed's size is `windowPlace`'s | the window's client size: in Windowed one of the screen's display modes that fits its work area (EnumDisplaySettings; Linux: SDL's list), set by app_window_set_client_size; in Borderless the screen's size, the row locked (greyed, its line says why); exclusive fullscreen is not built (render1 plan: report only); no window (hidden): no row | (none) | (none: GRAPHICS' Resolution was the render size, now Render scale) | row (render1 step 8) | at once (the window resized) |
| DISPLAY | Aspect ratio: 16:9 / 16:9 (whole picture) / 4:3 | `widescreen` (`"game"` / `"trueWide"` / `"off"`, unchanged) | the game's 16:9, true 16:9 (nothing of 4:3 cut), 4:3 | launch `widescreen`/`trueWidescreen` | row | row | at once (the next field) |
| DISPLAY | Vertical sync: Off / On | `verticalSync` | pictures wait for the screen | launch `verticalSync` reaches only Dolphin's video backend, Null under Aurora: **does nothing in 0.6.5** | read nowhere | row; the core's Aurora set brings `AURORA_PRESENT_FIFO=1` (`aurora_switches.cpp`, the recomp gets it too) | at once (the next frame) |
| DISPLAY | High refresh: Off / Up to 120 / Up to 240 | `auroraHighRefresh` (`refreshRate` before 0.6.0) | pictures between the game's steps | launch `auroraHighRefresh` | row | row | at once (the run ahead's next pass) |
| DISPLAY | VRR (G-Sync / FreeSync) | `vrr` (native's own, off by default) | presents the screen's variable refresh follows: even motion at the game's own rate with no tearing and no wait for the screen. Only where the screen reports a VRR range and Windows allows tearing presents; greyed with its reason elsewhere. Whether the driver's G-SYNC / FreeSync is on cannot be read from Windows: Aurora measures it and the row's line says "Active" or that the screen is not following (handbook/gfx.md "VRR"). Used only below the screen's full refresh: when High refresh fills it (240 on a 240 Hz screen) everything stays as with the row off (the rows say so). Below it (the game's 60, Up to 120 on 240 Hz, High refresh on a 200 Hz screen, which gives 180 under VRR's cap) the screen follows the presents and Vertical sync does nothing. Not in use while CRT simulation runs (its row says so) | (not in 0.6.5) | none | switch (native/vrr, 2026-11-17) | at once (the surface configured again) |
| DISPLAY | CRT simulation (motion clarity) | `crtSimulation` (native's own, off by default) | OFF SINCE 2026-11-24 (Vulkan only: the simulator's code is parked out of the build, its row greys; it and its notice return with CRT on Vulkan, render1 plan step C). The Blur Busters CRT beam simulator (MIT): each of the game's 60 pictures is drawn on the screen as a CRT's beam would, a rolling scan from the top with the phosphor's fade over the screen's refreshes (4.0 a picture at 240 Hz, 3.34 at 200 Hz): sharper motion, a dimmer picture. Every refresh is presented with VSync at the screen's fixed rate; VRR is set aside while it runs (its row says so). With HDR on it runs in HDR (since 2026-11-17's HDR pass): the scan in linear scRGB, each refresh up to the screen's peak, as bright as without it; in SDR the upstream's own sRGB math, dimmer (GAIN_VS_BLUR). Only on a screen of 120 Hz or more (greyed with the rate below that). It is for 60 fps play, so it and High refresh are one choice: turning it on sets High refresh Off, choosing Up to 120 or Up to 240 turns it Off (both saved, the rows say so); High refresh Off never turns it on by itself, and a settings.json with both on starts with High refresh (crtSimulation written false). With Windows's HDR on for the screen and the game's HDR off, the row says to turn HDR on (or Windows's off); in HDR it says a screen with local dimming may still react to the scan (handbook/gfx.md "CRT simulation") | (not in 0.6.5) | none | switch (native/crt, 2026-11-17) | at once (HDR's change first when it was on) |
| DISPLAY | Show frame rate | `showFrameRate` | pictures a second at the top right | the strip's "N FPS" | read nowhere | row; the counter (Aurora's frames drawn + pictures between, twice a second) over the menu and the race | at once |
| GRAPHICS | Render scale: 50-100% (a bar, steps of 5) | `renderScale` (native's own, 100 by default; it took the place of `auroraSize`, not read or written since 2026-11-24, no migration: 0.7 unreleased) | the share of the resolution the game draws, then scaled up to it in the present's own blit (no pass of its own): at 50% a 2560x1440 window is drawn at 1280x720 | (the recomp's Resolution 2x-4x was a render size over the game's frame buffer) | Resolution Auto / 2x / 3x / 4x (`auroraSize`) | row (slider; its line says the size drawn below 100%); `AURORA_TEST_RENDER_SCALE=N` sets it in a hidden run (render1 step 8) | at once (the next frame: the frame buffer remade at the new size) |
| GRAPHICS | Anti-aliasing: Off / 4x MSAA | `auroraEdges` | MSAA; with it the machines' shadows' edges too (the game's alpha compare made at each sample, handbook/gfx.md "Alpha compares by coverage") | launch `auroraEdges` | row | row | at once, when its pipelines are compiled (below) |
| GRAPHICS | Anisotropic filtering: Off / 4x / 8x / 16x | `auroraTextures` | texture filtering | launch `auroraTextures` | row | row | at once (the next frame) |
| GRAPHICS | Per-pixel lighting | `perPixelLighting` (native's own, off by default until the owner's look) | the game's lights (the colour channels' lighting: the same lights, attenuation, diffuse function, material and ambient colours) worked out at each pixel from the interpolated view-space position and normal, as Dolphin's "per-pixel lighting" enhancement, instead of at the vertices and interpolated: smoother highlights on low-poly machines and track. A deviation from the console's look (a switch); draws without lighting are as before, and off every pipeline key, shader and seed is as before it existed (Aurora's lib/gx/look_keys.hpp `per_pixel_applies`). The row shows only with an Aurora that has it (`AURORA_FEATURE_PPL`) | (not in 0.6.5) | (Dolphin's) | switch (native/ppl, 2026-11-18) | at once, when its pipelines are compiled (the lit pipelines drawn in the last 600 frames made ahead, as HDR's change; the preparation's stamps are per setting: pipelines-plain-ppl.stamp) |
| GRAPHICS | Load custom textures | `loadCustomTextures` (native's own, on by default: nothing is read or hashed until a pack is in the Textures folder, and a player who puts one there wants it seen) | texture packs made for Dolphin (its format: `tex1_WxH[_m]_<hash>[_<tlut>|_$]_<fmt>[_mipN][_arb]`, XXH64, PNG and DDS), from the Textures folder (Storage, Advanced: `APP_PATH_TEXTURES`) as Dolphin reads its Load/Textures: `Textures\GFZE01\...` (else `Textures\GFZ`), and the top folder under it of any `GFZE01.txt`, `GFZ.txt` or `all.txt`. Only textures the game reads from memory are replaced, never EFB copies or the program's own. The row's line says where packs go and how many replacements were found; it shows only with an Aurora that has them (`AURORA_FEATURE_TEXTURE_PACKS`). For pack makers, Dolphin's Dump Textures is a test switch: `PICONET_DUMP_TEXTURES=1` writes every texture drawn, by Dolphin's names, to `Textures\Dump\GFZE01` (`=FOLDER`: there), never read as a pack (handbook/gfx.md "Custom textures") | (not in 0.6.5; the recomp's Dolphin had them) | (Dolphin's Load Custom Textures) | switch (native/texpack, 2026-11-18) | at once (each replacement once it is read) |
| GRAPHICS | Motion blur | `motionBlur` (native's own; on by default, `GFX_MOTION_BLUR_DEFAULT` in gfx/gfx_motion_blur.h) | **the game-wide switch for motion blur**: off, nothing the program draws is motion blurred. The one motion blur (gfx/README.md "Motion blur": menus, Garage, races, every picture) asks it (`gfx_motion_blur()`, gfx.h); nothing adds its own | (not in 0.6.5) | always on in the flights | switch (native/motionblur, 2026-11-15) | at once (the next picture) |
| GRAPHICS | Motion blur shutter 1-33 ms (1, 2, 3, 4, 6, 8, 12, 16, 24, 33) | `motionBlurShutter` (native's own; the default is `GFX_MOTION_BLUR_SHUTTER_DEFAULT` in gfx/gfx_motion_blur.h, 4: the owner's choice of 2026-11-16) | how long each picture's shutter stays open: the blur is each point's motion over that time, the same at 60 and 240 pictures a second (4 ms: about one 240 Hz picture's move, a quarter of a 60 Hz one's: subtle). Motion blur Off stays off at any shutter | (not in 0.6.5) | fixed | slider (drag, arrows held) | at once (the next picture) |
| GRAPHICS | HDR: Off / On | `hdr` (native's own, off by default) | the picture on an HDR screen: boosts, engines, sparks, flares and sky above white (to the screen's peak), the HUD and menus at the screen's SDR white. Apart from Ray tracing (before, HDR came with the ray set at a start on an HDR screen, never without it). No brightness row: the paper white is Windows's own "SDR content brightness" for the screen. Greyed with its reason on a screen not in HDR mode | (the ray set's `AURORA_LOOK_HDR`, at the start only) | with Ray tracing on at the start only | switch (native/hdr, 2026-11-17) | at once (once its pipelines are ready) |
| GRAPHICS | Ray tracing (Experimental; hidden while ray tracing is off for now, `APP_RAYS=1` shows it) | `rayTracing` | the ray set | launch `auroraRayTracing` | row | row (switch) | at once (once readied) |
| GRAPHICS | Colourblind filter: Off / Deuteranopia / Protanopia / Tritanopia | `auroraColourblind` | Aurora's filter | launch `auroraColourblind` | row | row | at once (the next present) |
| SOUND | Master volume 0-100 (fives; "Volume" before native/music) | `gameVolume` | the game's loudness: the output stream's gain | launch `volume` | row | slider (drag, arrows) | at once |
| SOUND | Music: On / Off | `musicOn` (native's own, true by default) | every music silent, never the sound effects or the announcer: Music volume's two gains taken to 0 (app_sound.c `app_sound_set_music`; the game's ADX music voices, the host's decks, Feather, the preview), each player running on unheard, so On again is the track at its running place; Music volume kept. The same setting from the pause menu's MUSIC, the replay viewer's Music (START, its hint) and the M key anywhere (app_menu.c `app_music_set`; not while a field takes the keys, nor when a keyboard port has M as a control) | (not in 0.6.5) | (none) | switch (music-0731, 2026-12-01) | at once (50 ms ramp) |
| SOUND | Music volume 0-100 (fives) | `musicVolume` (native's own, 100 by default) | the music: the game's ADX music voices and the host's players (the Garage's Feather, the demo's track, playlists), linear as Master's (app_sound.c `app_sound_set_mix`) | (not in 0.6.5) | (none) | slider (native/music, 2026-11-15) | at once (50 ms ramp) |
| SOUND | Sound effects volume 0-100 (fives) | `effectsVolume` (native's own, 100 by default) | every other voice of the game: engines, hits, the announcer, the menus' sounds (the announcer is the Sega driver's, in the same packs as the race's effects: no Voice Volume, menu/README.md "The volume mix") | (not in 0.6.5) | (none) | slider (native/music, 2026-11-15) | at once (50 ms ramp) |
| SOUND | Lobby sounds volume 0-100 (fives; the launcher's Interface "Sounds" and "Mute") | `soundVolume` (50 by default), `soundMuted` | the lobby's tones (the course vote, the machine stage, an urgent notice: app_sound.c `app_sound_attention`, read at each one), at `soundVolume` | (the launcher's own sounds) | read, no row | slider (r070-options, 2026-11-20): one bar for both members; a muted file shows 0, and any change writes the new volume with `soundMuted` false; 0 is no tone | at once (the next tone) |
| SOUND | Other racers' sounds: Full / Quieter / Off | `otherSounds` | others' engines and hits online | launch `match.otherSounds` (online) | not read | row; online races' `otherSounds` | next race (online) |
| SOUND | Console sound: On / Off | `consoleSound` (native's own; default APP_CONSOLE_SOUND_DEFAULT in app/app_core.h, On until the owner has listened) | the voices' character: On, as the console's DSP made them (linear interpolation onto its 32 kHz timeline: softer highs, its fold-back); Off, the clean band-limited conversion; only what is heard (the delay, the race the same); the test word `--sound-character console\|clean` over it | (not in 0.6.5) | (none) | switch (sound-4, 2026-12-06) | at once (a 10 ms crossfade) |
| SOUND | Spatial audio: Stereo / Headphones / 5.1 / 7.1 (the first row under the heading SPATIAL AUDIO, the group the owner named on 2026-12-08: the rows of the placed sound go under it) | `spatialAudio` (native's own: "stereo", "headphones", "5.1", "7.1"; default APP_SPATIAL_AUDIO_DEFAULT in app/app_core.h, Stereo; a file's `surround` of 0.7.50's unreleased builds is not read and is left out when the file is written) | the placed sounds (engines, the game's placed one-shots) around the listener: Stereo, plain stereo, nothing placed, sample for sample as before; Headphones, every placed sound made binaural on 2 channels for its true direction (all the way round, with height) and distance: SADIE II's KU100 head-related filters per sound source (surround-2); 5.1 and 7.1, the stream opened with 6 or 8 channels and each placed sound panned by its true direction over those speakers (centre included); music, menus and placeless sounds stay on the front pair as before; split screen stays plain stereo. A speaker choice the open device cannot play (5.1 needs 6 channels, 7.1 needs 8) is shown greyed and cannot be chosen, the help line "Your sound device has N channels."; a saved choice the device no longer fits (unplugged) is kept and the nearest plays: 7.1 on 6 or 7 channels as 5.1, 5.1 or 7.1 on 4 or 5 channels on the four speakers (quad), on fewer plain stereo (the line says which). The test words `--sound-spatial-audio stereo\|headphones\|5.1\|7.1\|headphones-noair` over it and `--sound-device-channels N` | (not in 0.6.5) | (none) | choice (surround-1, 2026-12-06; surround-2, 2026-12-07; spatial-1, 2026-12-08: the name, the group, the values) | Stereo and Headphones at once (2 ms); a change of the stream's channels opens the device again (a short silence) |
| SOUND | Acoustics: On / Off (the second row under SPATIAL AUDIO) | `acoustics` (native's own, false by default: APP_ACOUSTICS_DEFAULT in app/app_core.h, the one line; the owner decides the default) | the course's baked acoustics on the placed sounds: six early reflections, a tail with the place's decay, a rival heard through the course duller and quieter; the times a quarter of the real ones (APP_SOUND_ACOUSTICS_SPEED_DEFAULT 4, the owner's choice by ear, 2026-12-08); with any Spatial audio value (Stereo: the reflections as left/right pans); off while the menu is up, on in a race and the menu's drive; the test words `--sound-acoustics on\|full\|off\|...` (over it for the run) and `--sound-acoustics-speed N` (handbook/app.md "Acoustics") | (not in 0.6.5) | (none) | switch (spatial-1, 2026-12-08; the acoustics bake-1) | live: on, the course heard is baked or read from the cache at the race's next list (plain until ready, then a 50 ms glide in); off, a 50 ms glide out, the tail ringing down |
| CONTROLLER | Rumble (each port's own since 2026-11-16: its Advanced page, the GameCube page) | a controller's `Rumble/Motor` (empty: off), the adapter's `Dolphin.ini AdapterRumbleN`; the one `rumble` switch of before swept (settings.json's member taken out at the next save) | the port's motors | launch `rumble` (RumbleAllowed) | row | switch per port (app/README.md "The Advanced page") | at once |
| CONTROLLER | Show inputs: Off / In the picture / Separate window | `showInputs`, native's `inputsInPicture`, `inputsWindow` | the inputs shown | a window of its own beside the game ("never in the game's picture") | not read | choice (owner 2026-11-15): m-overlay's skin at the race's bottom left, or the launcher's Inputs window (`app_inputs_window.c`, place kept in `inputsWindow`) | at once |
| CONTROLLER | Port: 1-4 | (the page's) | which port the rows below set | the Controller page's four columns | port 1 only | all four | - |
| CONTROLLER | Input: Off / Controller / GameCube adapter | `Dolphin.ini [Core] SIDeviceN` | the port's kind | the same files | not shown | row | at once |
| CONTROLLER | Device | `GCPadNew.ini [GCPadN] Device` | the pad or keyboard | the same | port 1's shown in BUTTONS | row (arrows through the offered devices; its layout in the line) | at once |
| CONTROLLER | Set up in the game | - | the game's own controller menu | the game's Options | - | row (not for an Off port): opens the game's Options controller menu over the demo (app_gameopts.c, README "The game's own controller options"); back here after it | at once |
| CONTROLLER | Test rumble | - | the motor 400 ms | the same | - | row (when CanRumble) | at once |
| CONTROLLER | Stick dead zone, C-Stick dead zone 0-50 (fives) | `Main Stick/Dead Zone`, `C-Stick/Dead Zone` | the sticks' dead zones | the same | - | sliders (Advanced: Inner dead zone, C-Stick dead zone) | at once |
| CONTROLLER | Outer dead zone 50-100, Response curve, Slide at 5-100, Accelerator curve, Rumble strength 10-100 (Advanced, 2026-11-16) | `Piconet/Stick Outer`, `Piconet/Stick Curve`, `Triggers/Threshold`, `Piconet/Accelerator Curve`, `Rumble/Motor/Range` | app/README.md "The Advanced page" | (Threshold and Range: Dolphin's keys) | - | sliders and choices | at once |
| CONTROLLER | A, B, X, Y, Z, Start, L, R, Stick up/down/left/right, C-Stick up/down/left/right, D-Pad up/down/left/right | `GCPadNew.ini` keys | each control by capture | the same | port 1, all in turn (BUTTONS) | one row each, A sets it (5 s, Esc keeps it) | at once |
| CONTROLLER | Reset | - | the device's standard layout | the same | - | row (value: Standard / Your own layout) | at once |
| ONLINE | Racer name | `racer.name` | the name others see | the lobby hello, the replay | "PLAYER" / `--lobby-name` | text row (keys type; pads: up/down a letter, left/right the place, X out); shown as PlayerNames.Shown | next race / next connection |
| ONLINE | Avatar | `avatar` (native's own; left out = Machine emblem) | the emblem shown beside the name: Machine emblem (the raced build's first emblem), None, or a picture by its 64-hex name | - | Machine emblem | row: its picture and name; A opens the emblem shelf (menu/README.md "Avatar"); also Z in the Garage's EMBLEM station | at once (told to the link) |
| ONLINE | Hide swear words | `hideSwearWords` (on by default) | the chat's swear words and the server's always-blocked words shown as **** | the same (Settings > Online) | - | switch (lobbyui 2026-11-15); every line the chat shows, the player's own too, as the launcher's ChatMask; switched, the kept lines are shown again the new way | at once |
| ONLINE | Show other players' emblems | `showOtherEmblems` (on by default) | the others' emblems drawn | (not in 0.6.5) | - | switch (native/emblem's row, moved here from GAME 2026-11-15); off: only the player's own emblem on the machines; one player's alone: Social's HIDE EMBLEMS (hidden-emblems.txt, not a setting) | next race |
| REPLAYS | Record races | `recordReplays` | online races recorded | launch `match.record` | not read (always) | switch; online races record to the replay folder only when on | next race |
| REPLAYS | Record practice | `recordPractice` | own races recorded | launch `match.record` for practice | not read | switch; races from the menu record to the replay folder | next race |
| REPLAYS | Folder | `replayFolder` | where replays go | DataFolders | not read (work/replays) | row: the path; A opens it in Explorer (made first) | next race |
| STORAGE | Game disc | `discPath` (the launcher's) | the ISO/GCM or folder the game is read from (checked first) | the image prepared from | - | path row (Browse: a file dialog) | next start |
| STORAGE | Layout | - | which layout runs (app_paths.h): Installed, Portable (a portable copy: everything in its own folder) or Data folder (--data); the line names the folder(s) | - | - | shown only (native/portable, 2026-11-20; About has the same row) | - |
| STORAGE | File types (a portable copy only; Windows) | - (HKCU\Software\Classes, as the hooks write) | whether .fzrp and .fzmode open in this copy: This copy, Another copy, None. A portable copy's hooks register none; A (Set) makes both this copy's, whoever had them (app_install_types_claim) | ReplayFileType (the launcher's portable copy took them when nobody had them) | - | action (native/portable, 2026-11-20) | at once |
| STORAGE | Your files ("Folder for all of them" before native/optpolish) | `userDataFolder` (native's) | your files' root (Documents\Piconet by default) | - | - | path row: A types, X Browse..., Y Default; the old folder's files moved on YES (copy, check, remove; links never followed). With Advanced off and another kind in a folder of its own, its line says "Some kinds are kept elsewhere: Advanced." | at once |
| STORAGE | Replays | `replayFolder` (the launcher's) | the replays' own folder | DataFolders (replays) | - | path row, the same | at once |
| STORAGE | Advanced | `storageAdvanced` (native's own, off by default) | the rows below shown (owner 2026-11-16: "Storage has too many options ... by default only be maybe 2 or 3"); off they are hidden, a folder already chosen for one still applies | - | - | switch | at once |
| STORAGE (Advanced) | Emblems, Machines, Modes, Mods, Screenshots, Balance, Textures (custom textures' packs), Import, Saves (no rows until their features exist, 2026-11-17: Ghosts, Courses; nothing reads or writes those folders yet. Screenshots: F12's pictures, app_window.c) | `folders`.`<kind>` (native's) | a kind's own folder | - | - | path rows, the same as Your files | at once |
| STORAGE (Advanced) | Graphics cache | `cacheFolder`, `cacheMoveFrom` (native's) | where the prepared graphics are kept | - | - | path row; moved at the next start; fixed when the start file names it | next start |
| STORAGE (Advanced) | Settings and logs | - | the program's own folder (settings.json, controllers, logs) | - | - | shown; A opens it | - |
| GAME | Follow the game's progression | `followProgression` | the Garage's locks and Shop | (native) | row | switch | at once |
| GAME | Import save (only with Follow the game's progression on) | - (the save file itself: `Saves/8P-GFZE-f_zero.dat.gci`) | a GameCube save of the game (.gci, the US game's) taken over as the player's progression: A opens the system's file dialog (app_dialog.cpp, a .gci filter), the file is checked as the game's own load checks it (`progress_import`) and its refusal said in the row's line; the row's value is the save's tickets | (the launcher's save import) | `--import-gci FILE` only | action row (native/menubuild, 2026-11-17); tests: `PROGRESS_TEST_BROWSE=FILE` answers in place of the dialog, a hidden run opens none | at once |
| GAME | Reduced motion | `reducedMotion` | the animations off | the launcher's own | not read | switch; the menu's page changes and plates jump, the Garage's panels, folds, shelves and room swing too, its turntable stands (the C-stick still turns the machine) | at once |
| GAME | Skip title screen | `skipTitle` (native's own, **on** by default; owner 2026-11-16) | on: the program opens on the main menu over the running demo race, no PRESS START, Back on the main page does nothing (as `--no-title` always did); off: the title screen first (menu/README.md "The title screen"). `--title` / `--no-title` override it for a start | - | title always (`--no-title` aside) | switch | next start |
| GAME | Simulation load | `sceneLoad` (native's own, **on** by default; the scene load, ~/projects/scene-load) | on: a race started from the menu builds in around the player's machine (the old world out, a void, the new world built from under the machine outward: app/app_sceneload.c, Aurora's pass); off: the cut, as before. Never in Classic, never with an Aurora without it, not with Skip course intro off | - | - | switch | at the next START |
| GAME | Mirror mode | `mirrorMode` (native's own, off by default) | every course left and right swapped as the player sees and steers it, the race itself the game's own (app/app_mirror.h): the world of the shown race's views drawn mirrored after the motion blur and before the HUD (Aurora's lib/gx/mirror_vk.hpp, carried by GX_AURORA_POST's flags), a driven race's stick across negated and L / R swapped as the pad is read (app_pad.c), the name tags (still hidden by walls), the course map, the menu's course cards and the placed sounds (split screen too) swapped with it; never on the TV screen. The race, its replays and online inputs carry the unmirrored steering: no protocol change, mirrored and unmirrored racers race together. The row shows only with an Aurora that has it (`AURORA_FEATURE_MIRROR`) | - | - | switch (mirror-1, 2026-12-13) | at once |
| GAME | Touch pad | `touchPad` (native's own, on by default on Android, off elsewhere) | buttons and a floating stick on the screen, a virtual gamepad "Piconet Touch" the ports map like any pad (app/app_input_touch.h, handbook/app.md "Touch and tilt"). Only the pad's bytes enter the race. The row shows only with a touch screen | - | - | switch (L-ANDROID.5, 2026-12-13) | at once |
| GAME | Tilt steering | `tiltSteering` (native's own, off by default; `tiltRange` 30, `tiltDeadZone` 3 degrees, no row) | the device's tilt steers the touch pad's stick across while no finger holds the on-screen stick; straight is the tilt when it turns on (app/app_input_touch.h, handbook/app.md "Touch and tilt"). Only the pad's bytes enter the race. The row shows only with an accelerometer | - | - | switch (L-ANDROID.6, 2026-12-13) | at once |
| ONLINE | Discord status | `showOnDiscord` (on by default) | what the player is doing, shown on their Discord profile (app_presence.c) | the same (Settings) | read at the start | switch; off clears the card at once, on shows it again | at once |
| ONLINE | Silent notices (the launcher's "Notices: Alert / Silent") | `noticesSilent` | a server's notices neither flash the window nor sound (app_sound.c `app_sound_attention`, read at each one); the lobby's own moments still do | the launcher's own | read, no row | switch (r070-options, 2026-11-20) | at once (the next notice) |
| ONLINE | Server: Official / Custom / None (the launcher's "Server" box and its "Use the official server" / "Use no server" buttons) | `server`, `noServer` | Online's server where the official server is in force (app_main.c `official_lobby`, net/README.md "The official server"): Official writes `"server": null` and no `noServer`; None `"noServer": true`; Custom the address. Custom with no address yet changes nothing in the file until one is typed (app_menu.c `s_server_custom`); the run's last address comes back with Custom. Both members written only when the row changed them (an address a launcher stored for the official server stays as the file has it) | the launcher's Quick Play server | read at the start, no row | choice (r070-options, 2026-11-20); `--lobby URL` on the start line always wins | **next start**: the link is made once, at the start; a running lobby or race is never dropped or reconnected |
| ONLINE | Server address (only with Custom) | `server` | the custom server's address: typed in the page's field (the keyboard, or A: the pads' on-screen keyboard, its field shown over it as STORAGE's paths), taken at Enter as ServerChoice.After(Commit): a ws:// or wss:// address with a host (`app_server_address`) is set; one a launcher stored for the official server sets Official; blank or no address keeps what is set, and the row's line says "Not a server address." | the same box | - | text row (its end cut with "..." when wider than the room) | next start |
| GAME | Update automatically | `autoUpdate` (on by default) | the program looks for a new version by itself and installs a downloaded one when the player closes it (app_update.c) | the same | read | switch; greyed with "This copy doesn't update itself." in a copy that is not installed | at once |
| GAME | Check for updates | - | a look at the feed now; the value says where the update stands (Checking, Up to date, Downloading V N%, V is ready, Couldn't check); the line under the page names the running version | the launcher's update line | - | A; greyed in a copy that is not installed | at once |
| GAME | Restart to update | - | the ready version installed now: the program closes, Velopack applies it and starts it again | the launcher's button | - | a row only while a version is ready; greyed "After the race." while a race, a replay or a lobby runs | at once |

`raceCamera` (the chase view last raced) is not a row in the launcher either: native now reads it into a race's
`match.camera` and writes it back after a race (`board::RaceView`), as the launcher keeps it.

`statPack` (native's own, no Options row: the main page's Stats, L R or a click there): the stat pack every offline
race runs on, by its name in `app_balance.h`'s list (GX Unleashed, F-Zero GX+, Stock, the player's own); GX Unleashed
by default and left out of the file then; a name the list no longer has reads as the default. At once: the demo race
takes it from the next step, races from the next start.

`demoCourse` and `demoMusic` (native's own, no row: the main page's demo picker, Y, menu/README.md "The demo picker"; the
playlists, favourites, Shuffle, Repeat and each course's music in `music`, menu/README.md "The music library" and "Course &
Music")
keep the course the menu's demo races (the game's course number; left out: Shuffle) and its track (the file's name on
the disc, "mutecity"; left out: the course's own). Written when the picker's choice changes (`app_settings_put_demo`).

### Kept, not shown (22 members): what each needs

| Key | Why no row | What it needs |
|---|---|---|
| `fullScreen` (Borderless / Exclusive) | native's own Display mode (`displayMode`: Borderless / Windowed) replaces it; Dawn has no exclusive mode (borderless flip has its latency on current Windows); the recomp's Exclusive reaches only Dolphin's Null backend under Aurora (does nothing in 0.6.5) | an exclusive swap chain in Aurora |
| `present` | the recomp's presentation choice (console pacing); native paces itself | a second pacing mode |
| `interfaceScale` | the launcher's own window; native's menu scales with the picture | a menu scale |
| `padNavigation` (Controller navigation) | the launcher's pad navigation; native's menu always takes the pads (its default off would lock pad players out) | **owner's word** |
| `playerKey` | no account in native's menu yet | the Online page |
| `chatPinned`, `chatOpen`, `chatWidth` | the launcher's chat sidebar's state; native's chat is one box in a fixed place on every page and in every race (menu/menu_social.c, the owner's 2026-12-03 design), with no pin, open state or width kept between starts; the three keys are read nowhere | nothing (the box has none of the three) |
| `garageSort`, `favouriteMachines`, `favouritesOnly`, `garageStats` | the launcher's garage list; native's Garage has its own | the Garage's sort and favourites |
| `userFolder`, `recomp` | the launcher's paths and the recomp's own settings | (the launcher's) |
| `practice`, `settingsTab`, `inputsWindow` | the launcher's last practice set-up, its page, the inputs window's place | (the launcher's) |
| `inputDelay` (Input delay 0 / 1 / 2) | **gone** (owner, 2026-11-15: "remove it and lock it to 0"): every native race has no added delay, rollback covers it (`app_core.cpp` `NO_ADDED_DELAY`: the race's `match.delay` 0, online and practice, the image slot's +44 0 outside a session, a launch file's `match.delay` not taken). Not read, never written: a value the launcher left stays as it was | nothing: not coming back |

Every one of these is kept as read when Options write the file (checked: the round trip below).

## GameCube controllers: the game's own settings (owner, 2026-11-15)

"Ours shouldn't interfere with a GameCube controller. GC controllers should just use the game's own." Per port, by
the device in it:

- A port set to **GameCube adapter** (`SIDeviceN = 12`, Dolphin's WiiU adapter device; a pad port is 6) reads the
  controller through the adapter 1:1: `app_input.c` `port_status` takes the adapter's payload status as it is (the
  origin on a new connection) and never passes it through `app_input_map_status` (the mapping, dead zones, stick
  scaling); only a 6 port does. GCPadNew.ini's `[GCPadN]` is not read for a 12 port (Dolphin reads it only for
  GCPad devices; the recomp's SI device for 12 is the adapter's, with no mapping either).
- So the CONTROLLER page shows, for an adapter port, only Input, Test rumble and Set up in the
  game: no Device, dead zones, controls or Reset. The Input row's line: the adapter's state in a player's words
  ("GameCube adapter not found.", "Adapter ready. Controller in port 2.", the driver or another program), then
  "GameCube controllers use the game's own controller settings."
- Other pads and the keyboard (a Controller port) keep our layer: device, layout, dead zones, capture.
- Proof: the code path above (no call of the mapping for a 12 port). A run with a real adapter is the owner's (agents'
  runs open no adapter: `SDL_JOYSTICK_HIDAPI_GAMECUBE=0`, "Adapter not opened").

**Rumble twice.** Each port's own Rumble (owner 2026-11-16: "Rumble should be able to be set by port"; a controller's
Rumble/Motor, the adapter's AdapterRumbleN) and the game's own rumble setting (its Options, in the save) overlap: with
either off there is no rumble. Both stay. The one global switch of before (`rumble`) is gone.

## The panel's width (owner 2026-11-15: "too wide ... cuts into the vehicle")

The panel ends at the smaller of its width (940 1080ths) and 0.55 of the picture's width (the menu camera's machine
starts at about 0.63 of it at any shape), never under 640 wide: 64..1004 at 16:9, clear of the machine. Tuned live
as `options.panel` (menu-tune.txt, F1: width, share, the labels' column 360). A value starts after a long label; a
choice whose segments do not fit shows one value between arrows.

## Over the race

- **Frame rate** (`menu_options.c` opt_hud_draw): "N FPS" at the top right on a Well plate, 30 px; pictures shown a
  second (Aurora's frames drawn + pictures between), measured twice a second (`app_menu.c` hud_frame); without
  Aurora the frames'. `APP_SHOW_FRAME_RATE=1` shows it without the setting (tests).
- **Inputs** (In the picture): port 1's pad (`app_input_pad`, what the game reads, through PADClamp's maths) as
  m-overlay's default skin (`menu/menu_inputs.c`, menu/README.md "Button glyphs and the input display") at the bottom
  left, 0.28 of the picture's height wide. Only while the menu is off (in a race, or driving the demo).
  `APP_SHOW_INPUTS=1` for tests. Separate window: the same skin in the Inputs window (`app_inputs_window.c`).

## Owner's word wanted

1. **Show inputs in the picture.** Answered 2026-11-15: both, the player's choice (Off / In the picture / Separate
   window), both in m-overlay's design.
2. **Controller navigation** (`padNavigation`): off by default in the launcher; applying it would lock pad players out
   of native's menu. Kept, not applied.
3. **Vertical sync and Exclusive in 0.6.5** do nothing for players today (Dolphin's backend is Null under Aurora).
   Vertical sync now works through the core's Aurora set, so the recomp gets it at its next build too.

## Checks (2026-11-15, build of native/options at 53f30ecf + the line wrap; runs in a folder of their own, deleted after: the data copies held a player key; logs and pictures in the agents' scratchpad `wincheck/opt-*`)

- **Round trip** (`opt-rt3`, wincheck PASS, hidden, muted, lockstep): a copy of a real 0.6.1 `settings.json` (45 members,
  among them `startCamera`, which release-065 does not know) plus an unknown `zzUnknown` object; a menu script
  (`rt-script.txt`) opens OPTIONS and changes 20 rows through every tab by the pad's buttons, the racer name typed with
  the pads' letters. The file after: all 46 members there, every member not changed equal (`zzUnknown`, `startCamera`,
  `practice`, `racer`'s other members, `playerKey`...), the 20 changed ones in the launcher's encoding
  (`"widescreen": "game"`, `"auroraSize": "2"`, `"auroraColourblind": "deuteranopia"`, `"otherSounds": "off"`,
  `racer.name` `DEEP40KB`, `recordPractice` written once on), `followProgression` added.
- **Next start** (`opt-start-rt1`): the same folder started again; Aurora's line: no `AURORA_MSAA`, `AURORA_ANISO=8`,
  `AURORA_COLOURBLIND=deuteranopia`, `AURORA_RUNAHEAD=120`, ray tracing on, `AURORA_PRESENT_FIFO=1`. With High
  refresh Off and Vertical sync on (`opt-start-rt2`): no run ahead and `AURORA_PRESENT_FIFO=1` (from Vertical sync
  alone). The core's test (`test_aurora_switches.cpp`: vsync alone, with HFR, the environment's 0 kept) passes.
- **Missing file** (`opt-start-missing`): "none yet: the program's own start", true widescreen, no switches; nothing
  written. **Broken file** (`opt-start-broken`): "not one JSON object ... the launcher's defaults, and the file is never
  written over"; the file byte-equal after the run.
- **Ports**: port 2 set to Controller (no gamepad free: kind only, Dolphin.ini and GCPadNew.ini written) then to the
  GameCube adapter (`SIDevice1 = 12`); the page then shows Input and Test rumble only (`opt-shots3`).
- **Pictures** (the renderer's own, headless at its 1408x896 picture; the page's sizes are in 1080ths of the
  picture's height, so a 1080-line screen shows them at the sizes written): `opt-shots2` DISPLAY, CONTROLLER scrolled
  to the controls; `opt-shots3` DISPLAY with the input display drawn over the menu (`MENU_INPUTS_OVER_MENU=1`, a
  shot's switch), CONTROLLER with port 2 on the adapter. Text: labels 34, values 30-32, the line 30, tabs 34 (display
  face), hints 28-30, the anchor 78; nothing under 28.
- Not run: a real GameCube adapter (the owner's), the replay folder's Explorer (it would take focus), a race's input
  display (a race from the menu needs `--bundle`; drawn over the menu instead).

- **The last three rows** (r070-options, 2026-11-20; wincheck runs `opt-a`, `opt-b`, hidden, muted, lockstep, on a
  throwaway copy of the owner's data, `--data`, PICONET_DOCUMENTS/LOCALAPPDATA throwaway): a menu script set Lobby sounds
  volume 50 -> 35, Silent notices On, Server Custom (no file change: "settings.json's server as it was"), the address
  `127.0.0.1` (refused: "no ws:// or wss:// address: kept as it was") then `ws://127.0.0.1:47999/ws`. The file after:
  `soundVolume` 35, `soundMuted` false, `noticesSilent` true, `server` the address, no `noServer`; every other member equal
  to the master's (playerKey too). `APP_ATTENTION_TEST` (app_menu.c): before, "the course vote: a tone at volume 50", "an
  urgent notice: a tone at volume 50"; after, "a tone at volume 35" and "an urgent notice: none (notices silent)". The second
  start (`"auroraSize": "3"`, `--lobby-official`): the same two attention lines from the start, "lobby: the player's server
  ws://127.0.0.1:47999/ws (--lobby-official: the settings' "server")" (nothing listened: connecting failed, retried; nothing
  else reached), the rows showing the kept values; Server stepped to None (`"noServer": true`), Custom (the address back)
  and Official (`"server": null`, no `noServer`). Pictures of SOUND and ONLINE at 1408x896 and 2112x1344: nothing clipped.

## Handover (native/options, 2026-11-15)

Done and published: the pages, every row above, the file's round trip, the four ports, typing, the frame rate and the
input display. Open, in order:
- gameopts (done, native/gameopts 2026-11-15): `app_options_game_controller` (app_menu.c) opens the game's controller
  menu (every port's, the game asks for the port); menu_show_controller brings Options back on that row after it.
- emblems (done, 2026-11-15): `MENU_OPT_SHOW_EMBLEMS` is a switch under ONLINE (menu_options.c `s_online`) over
  `showOtherEmblems` (on by default), off the GAME page.
- The owner's word on the three questions above (inputs in the picture, Controller navigation, the 0.6.5 finding).
- Linux (done, native/linuxwin 2026-11-17): the shown window's typed characters reach `menu_text_input` as Windows' do
  (app_window_sdl.c, SDL's text events; Ctrl+V through SDL's clipboard); README "The Linux window".
- The Garage honours Reduced motion since 2026-11-17 (menu_garage_ui.c, menu_mpick.c, menu_ppick.c: their eases are
  at once and the rows' stagger is none); the stand's turntable still turns, and a panel settles in its place over
  about 4 frames (the camera's follow).
