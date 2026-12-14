/* app_core.h: the recomp's core (port/core) in the native program: the launch file and the host words.
 *
 * The native program takes the runner's own `--config FILE` (protocol/launch.toml; port/core/src/files_launch.cpp
 * reads it, nothing here parses it) and calls the core where the recomp's image calls the host, with the arena as the
 * core's Host (app_core.cpp). So every setting reaches the game through the same code as in the recomp:
 *   app_core_config  fzgx::ReadLaunchFile, and Aurora's switches of the picture settings (fzgx::aurora::Switches) as the
 *                    environment Aurora reads when it starts (at GXInit); without a launch file app_core_defaults
 *   app_core_start   before the boot: fzgx::Init (boot::Prepare: the image, the mode word, the race block, the seats'
 *                    block, the names, the mode's HUD words; hud_move::Prepare) into the arena's data window
 *   app_core_tick    HOST_TICK, the mode machine's entry fn_1_ECC each frame of a race (fzgx::FrameTick: boot::OnFrame's
 *                    words, the machines' colours); a plain start: nothing
 *   app_core_field   every field (VIWaitForRetrace) of a plain start (fzgx::PlainField: the screen option, true
 *                    widescreen's TRUE_ASPECT, PLAIN_DRAW)
 *   the mode point   HOST_MODE (sim_host_mode): fzgx::ModeCall, the game mode's rules
 * The data window (0x81800000..0x81860000, layout::WINDOW..WINDOW_END) is the arena's bytes; the core's own copy (fzgx::ModData) is filled from the
 * arena before each call and written back after it, as tools/simmode.cpp does.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_CORE_H
#define APP_CORE_H
#include <stddef.h>
#include <stdint.h>
#include "app_paths.h"
#ifdef __cplusplus
extern "C" {
#endif

/* What the native program itself does with the launch file's settings (the rest the core writes into the game) */
typedef struct app_core_options {
    int widescreen;         /* "widescreen" (true when left out): the game's own 16:9 */
    int true_widescreen;    /* "trueWidescreen" (sites_view.py: the screen agent's) */
    int race;               /* a match or a replay: the race block is the core's */
    int show_frame_rate;    /* "showFrameRate" */
    int vertical_sync;      /* "verticalSync" */
    int full_screen_exclusive; /* "fullScreen": "exclusive" */
    int rumble;             /* "rumble" (true when left out) */
    uint32_t high_refresh;  /* "auroraHighRefresh": 0 off */
    int ray_tracing;        /* "auroraRayTracing" */
    uint32_t volume;        /* "volume": 0 to 100, 100 when left out (the stream's gain: app_sound.c) */
} app_core_options;

/* Ray tracing is switched off until it is reworked together with bloom from HDR highlights (owner 2026-11-18): the code
 * stays, nothing turns it on. 1 only with APP_RAYS=1 (developers, the RT work: everything as before), else 0: no launch
 * file, race text or setting brings the ray set, the Options row is hidden, the background preparation walks the plain
 * look only, AURORA_RT_SHOWN=0 is set and an AURORA_RT in the environment dropped before Aurora starts (so Aurora readies nothing of the rays:
 * no ray device or pipelines, no shared textures, no course files). The player's "rayTracing" stays in settings.json as
 * read. Decided once, at the first call (app_main.c: before any switch is set and before Aurora). */
int app_rays_available(void);
/* The launch file read (fzgx::ReadLaunchFile) and Aurora's switches set: 0, or -1 refused (the core's reason on stderr).
 * Before the window and Aurora. */
int app_core_config(const char *path);
/* --mode-file FILE: the .fzmode compiled (port/native/fzmode) and set as the launch file's match's setup.mode, its
 * parameters at their defaults (the start the launcher writes). 0, or -1 refused: the compiler's errors on stderr. After
 * app_core_config, before app_core_start. */
int app_core_mode_file(const char *path);
/* Without a launch file: the program's own flags as the core's settings (widescreen, trueWidescreen, auroraHighRefresh:
 * 0 off, else "Up to N"), and Aurora's switches from them as a launch file's (the high refresh set) */
void app_core_defaults(int widescreen, int true_widescreen, uint32_t high_refresh);
/* after app_core_defaults: "muteCityGroundFix" false (port/core/src/course_fix.h; --no-mute-city-ground-fix) */
void app_core_no_ground_fix(void);
/* The player's settings (M1, Options): the launcher's data folder's settings.json (Launcher.Core Settings.cs; the
 * inventory is app/OPTIONS.md), read at the start in place of a launch file and written back when Options change one;
 * every other member of the file is kept as it was (Options writes only the members below). Each member is read as
 * Settings.cs and SettingsCheck.cs keep it: a value of another kind, or off the list, is the default. The start's launch
 * text is the one the launcher writes from them (GameLaunchFile, AppState.Window.cs). */
/* Options' "Console sound" when settings.json does not say: the one place its default is set (sound-4, 12-06: the
 * console's character until the owner has listened) */
#define APP_CONSOLE_SOUND_DEFAULT 1
/* Options' "Spatial audio" when settings.json does not say: the one place its default is set (spatial-1, 12-08: the
 * owner's group SPATIAL AUDIO on the SOUND page). 0 Stereo: plain stereo everywhere, nothing placed (as
 * before); 1 Headphones: the sounds placed around, made binaural on a stereo output; 2 5.1 and 3 7.1: placed over those speakers (a device with fewer
 * channels plays the nearest it can: app_sound.c spatial_choice; audio/include/nax/render.h) */
enum { APP_SPATIAL_STEREO, APP_SPATIAL_HEADPHONES, APP_SPATIAL_51, APP_SPATIAL_71, APP_SPATIAL_VALUES };
#define APP_SPATIAL_AUDIO_DEFAULT APP_SPATIAL_STEREO
/* Options' "Acoustics" (under SPATIAL AUDIO) when settings.json does not say: the one place its default is set
 * (spatial-1, 12-08: Off until the owner decides; 1 On). The course's baked acoustics: app_sound_acou.h */
#define APP_ACOUSTICS_DEFAULT 0
typedef struct app_settings {
    int widescreen;          /* "widescreen": 0 "off", 1 "game" (the default), 2 "trueWide" (a file of before: true, false) */
    uint32_t high_refresh;   /* "auroraHighRefresh": 0 (Off), 120, 240 (a file of before 0.6.0: "refreshRate", the higher) */
    int edges;               /* "auroraEdges": 1 (Off), 4 (4x MSAA) */
    int textures;            /* "auroraTextures": 1 (Off), 4, 8, 16 */
    int colourblind;         /* "auroraColourblind": 0 "off", 1 "deuteranopia", 2 "protanopia", 3 "tritanopia" */
    int ray_tracing;         /* "rayTracing" */
    int hdr;                 /* "hdr" (native's own, off by default): Options' "HDR", the picture on an HDR screen (gfx.h
                              * gfx_aurora_hdr; Aurora's own setting, apart from Ray tracing) */
    int vrr;                 /* "vrr" (native's own, off by default): Options' "VRR (G-Sync / FreeSync)": presents the screen's
                              * variable refresh follows (gfx.h gfx_aurora_vrr; Aurora's own setting) */
    int crt;                 /* "crtSimulation" (native's own, off by default): Options' "CRT simulation (motion clarity)",
                              * the CRT beam simulator for the game's own 60 on a screen of 120 Hz or more (gfx.h
                              * gfx_aurora_crt; Aurora's own setting) */
    int per_pixel_lighting;  /* "perPixelLighting" (native's own, off by default): Options' "Per-pixel lighting", the game's
                              * lights worked out for each pixel (gfx.h gfx_set_per_pixel_lighting; Aurora's own setting) */
    int motion_blur;         /* "motionBlur" (native's own, on by default): Options' "Motion Blur", the game-wide switch
                              * (gfx.h gfx_set_motion_blur) */
    int custom_textures;     /* "loadCustomTextures" (native's own, on by default): Options' "Load custom textures", texture
                              * packs in Dolphin's format from the Textures folder (gfx.h gfx_texture_packs). On by default:
                              * it does nothing until a pack is put there (no pack, no texture is hashed), and a player who
                              * puts one there wants it seen */
    int motion_blur_shutter; /* "motionBlurShutter" (native's own): Options' "Motion Blur Shutter", the shutter time in ms,
                              * one of GFX_MOTION_BLUR_SHUTTERS, GFX_MOTION_BLUR_SHUTTER_DEFAULT by default (gfx_motion_blur.h) */
    int volume;              /* "gameVolume": 0 to 100 (the launch file's "volume"): Options' Master Volume */
    int music_volume;        /* "musicVolume" (native's own): Options' Music Volume, 0 to 100 in fives, 100 by default */
    int effects_volume;      /* "effectsVolume" (native's own): Options' Sound Effects Volume, the same */
    int music_on;            /* "musicOn" (native's own): Music On / Off, true by default (app_music.h app_music_set) */
    int console_sound;       /* "consoleSound" (native's own): Options' "Console sound": the voices in the console's
                              * character (on) or the clean conversion (off); APP_CONSOLE_SOUND_DEFAULT
                              * (app_sound_render.h set_character) */
    int spatial_audio;       /* "spatialAudio" (native's own): Options' "Spatial audio": APP_SPATIAL_* 0 "stereo", 1
                              * "headphones", 2 "5.1", 3 "7.1"; APP_SPATIAL_AUDIO_DEFAULT (app_sound.c
                              * app_sound_set_spatial_audio). A file's "surround" (0.7.50's unreleased builds) is not
                              * read, and is left out when the file is written */
    int acoustics;           /* "acoustics" (native's own): Options' "Acoustics" (On / Off): the course's baked acoustics;
                              * APP_ACOUSTICS_DEFAULT (app_sound_acou.c app_sound_set_acoustics) */
    int follow_progression;  /* "followProgression": Options' "Follow the game's progression" (off by default: everything
                              * unlocked; menu/menu_progress.h) */
    int race_chat;           /* "raceChat": Options' "Chat in races": 0 Off, 1 Lobby (the default), 2 All (menu_social.h) */
    int hide_swear_words;    /* "hideSwearWords": Options' "Hide swear words" (on by default, as the launcher's): the chat's
                              * swear words masked (net/chat_mask.h) */
    int show_other_emblems;  /* "showOtherEmblems": Options' "Show other players' emblems" (on by default; off, a race
                              * draws the player's own emblem only: menu/menu_emblem.h) */
    int vertical_sync;       /* "verticalSync" (the launch file's, written only when on) */
    int show_frame_rate;     /* "showFrameRate" */
    int render_scale;        /* "renderScale": Options' Render scale, 50 to 100 (percent, steps of 5; 100 by default) */
    int other_sounds;        /* "otherSounds": 0 "full", 1 "quieter" (the default), 2 "off" */
    int show_inputs;         /* "showInputs": the inputs shown (the launcher's: its Inputs window) */
    int inputs_in_picture;   /* "inputsInPicture" (native's): shown in the picture rather than in their window */
    int inputs_window[4];    /* "inputsWindow" {x, y, width, height} (the launcher's InputsPlace): the window's place, */
    int inputs_window_kept;  /* ... in the screen's pixels, when kept */
    int reduced_motion;      /* "reducedMotion" */
    int display;             /* "display" (native's own): Options' "Monitor": the screen the window opens on, as Windows
                              * numbers it (\\.\DISPLAYn); 0 the main screen. Read at the start (app_window.c); a
                              * Windowed window moved to another screen sets it (app_settings_put_window) */
    int window_mode;         /* "displayMode" (native's own): Options' "Display mode" and Alt+Enter: 0 "borderless" (the
                              * default: the window over the whole screen), 1 "windowed" (a normal window; app_window.c) */
    int window_place[4];     /* "windowPlace" {x, y, width, height}: Windowed's window, its frame in the screen's pixels, */
    int window_place_kept;   /* ... when kept (the first Windowed start: 2/3 of the screen, centred) */
    int window_maximized;    /* "windowPlace"."maximized": Windowed's window was maximised */
    int skip_title;          /* "skipTitle" (native's own, on by default): Options' "Skip title screen": the program opens
                              * on the main page, the title screen not shown (menu/README.md "The title screen"); read at
                              * the start */
    int skip_course_intro;   /* "skipCourseIntro" (native's own, on by default): Options' "Skip course intro": a race
                              * of the menu's starts at its countdown, the game's own skip of the course intro taken
                              * for the player (app_direct.c app_intro_skip); a race of the lobby always skips it */
    int mirror_mode;         /* "mirrorMode" (native's own, off by default): Options' GAME "Mirror mode": every course raced
                              * left and right swapped, picture and steering, the race itself untouched (app_mirror.h) */
    int touch_pad;           /* "touchPad" (native's own, on by default on Android, off elsewhere): Options' GAME "Touch
                              * pad": the on-screen pad, a virtual gamepad "Piconet Touch" (app_input_touch.h) */
    int tilt_steering;       /* "tiltSteering" (native's own, off by default): Options' GAME "Tilt steering": the
                              * device's tilt steers the touch pad's stick across (app_input_touch.h) */
    int tilt_range;          /* "tiltRange": degrees of tilt for full lock, 5..90 (default 30; no row) */
    int tilt_dead;           /* "tiltDeadZone": degrees of tilt that steer nothing, 0..range-1 (default 3; no row) */
    int storage_advanced;    /* "storageAdvanced" (native's own, off by default): Options' STORAGE "Advanced": every
                              * folder's row shown, not only Game disc, Your files and Replays (menu/menu_storage.h) */
    int record_replays;      /* "recordReplays" (on by default): online races recorded */
    int record_practice;     /* "recordPractice": races from the menu recorded too */
    char replay_folder[520]; /* "replayFolder" as the file has it, "" none (the data folder's replays) */
    int race_camera;         /* "raceCamera": the chase view last raced, 1 to 3, 4 first person; 0 none yet */
    char name[48];           /* "racer"."name" as the game shows it (PlayerNames.Shown), "RACER" when none */
    int demo_course;         /* "demoCourse" (native's own): the start menu's demo race on this course (the game's
                              * number), 0 Shuffle (the default); the menu checks it is one of the demo's list */
    char stat_pack[48];      /* "statPack" (native's own): the stat pack every offline race runs on, by its name (the main
                              * page's Stats; "GX Unleashed" by default, "Stock" the disc's own; left out of the file at
                              * its default) */
    char demo_music[40];     /* "demoMusic" (native's own): the demo's track by its file's name on the disc ("mutecity"),
                              * "" the course's own (the default) */
    int auto_update;         /* "autoUpdate" (on by default, the launcher's "Update automatically"): Options' row of the
                              * name (app_update.h: looks by itself, and the apply when the program ends) */
    int show_on_discord;     /* "showOnDiscord" (on by default, the launcher's): Options' "Discord status"
                              * (app_presence.h) */
    int sound_volume;        /* "soundVolume" (the launcher's Interface: Sounds, 0 to 100, 50 by default): the lobby's
                              * tones' loudness (app_sound.c app_sound_attention); Options' SOUND "Lobby sounds volume" */
    int sound_muted;         /* "soundMuted" (the launcher's Mute): no lobby tones; the same row shows it as 0, and any
                              * change of it unmutes */
    int notices_silent;      /* "noticesSilent" (the launcher's Notices: Silent): a server's notices neither flash the
                              * window nor sound; Options' ONLINE "Silent notices" */
    char server[520];        /* "server" (the launcher's Settings: Server), checked as SettingsCheck.Sound: a ws:// or
                              * wss:// address of 512 characters at most, trimmed; "" the official server (blank, or
                              * an address a launcher stored for it: Settings.cs FormerDefaultServers) */
    int no_server;           /* "noServer", or a "server" that is no address: no server at all, never the official one
                              * in its place (Settings.cs NoServer). Both: Options' ONLINE "Server" and "Server
                              * address", read at the start (app_main.c official_lobby) */
    char avatar[68];         /* "avatar" (native's own): Options' ONLINE "Avatar", the emblem shown beside the player's name:
                              * "" Machine emblem (the default, left out of the file: the raced build's first emblem),
                              * "none", or a picture's name (64 lowercase hex: the SHA-256 of its 8192 bytes, an emblem
                              * slot's online name); anything else reads as "" (menu/menu_emblem_store.h emblem_avatar) */
} app_settings;
/* --data DIR: DIR/settings.json read, the core configured from it as from a launch file (app_core_config); a member
 * the file lacks is the launcher's default; no file: the program's own start (true widescreen, High refresh Off: owner
 * 2026-11-22), and nothing is written until Options change one. 0, or -1 (the reason on stderr) */
int app_settings_open(const char *dir, int window);
/* 1 once app_settings_open read them */
int app_settings_on(void);
/* The official server (the launcher's StackStamp.Current.Server for the public stack): Online's address in a package's
 * player start with no --lobby and no "server" of the player's (app_main.c official_lobby; README "The official server") */
#define APP_OFFICIAL_SERVER "wss://play.piconet.live/ws"
/* SettingsCheck.IsServer: a ws:// or wss:// address with a host, 512 characters at most, no control character; 1 or 0 */
int app_server_address(const char *text);
/* Settings.cs FormerDefaultServers: an address a launcher stored for the official server (it reads as the official
 * server, "" in app_settings.server); 1 or 0 */
int app_server_official(const char *text);
void app_settings_get(app_settings *out);
/* a change from Options: settings.json written (its other members as read; a file that did not read as one JSON object is
 * never written over), the next race's and the demo's options from them; 0, or -1 not written */
int app_settings_put(const app_settings *s);
/* The picture's settings while the program runs (Options: every picture row but Ray tracing applies at once, OPTIONS.md): the
 * core's part applied (the game's screen option and true widescreen's word from the next field: fzgx::SetPicture; high refresh's
 * Up to N or Off at the run ahead's next pass: runahead::SetAsked, when the start readied it: a window), and into `out` Aurora's
 * switches of them (gfx.h gfx_picture_settings' members, from the same mapping as the start's: aurora::Switches, with ray
 * tracing as the start had it) and the screen option for the picture's shape. */
typedef struct app_picture {
    uint32_t msaa, anisotropy, aniso_gx, aniso_all, colourblind, vsync, render_scale, pictures_between;
    int widescreen, true_widescreen;
    int rays;   /* 1 the rays on, 0 off, -1 as the start had them (no window: their set is the start's) */
    int hdr;    /* 1 HDR asked for (Options' HDR), 0 not */
    int vrr;    /* 1 VRR asked for (Options' VRR), 0 not */
    int crt;    /* 1 CRT simulation asked for (Options'), 0 not */
} app_picture;
void app_settings_picture(const app_settings *s, app_picture *out);
/* the Inputs window's place and size kept ("inputsWindow", as the launcher keeps its own), settings.json written; 0,
 * or -1 not written */
int app_settings_put_inputs_window(int x, int y, int width, int height);
/* Windowed's window place (app_window.c: at the end of a move or resize, a maximise, a switch to Borderless and the
 * close) and the screen it is on (Options' Monitor follows the window: "display"); 0, or -1 not written */
int app_settings_put_window(int x, int y, int width, int height, int maximized, int display);
/* the start menu's demo picker (menu/README.md "The demo picker"): its course and track kept ("demoCourse",
 * "demoMusic"; each left out of the file at its default), settings.json written; 0, or -1 not written */
int app_settings_put_demo(int course, const char *music);
/* the emblem editor's recent colours (menu/README.md "DRAW"): up to 8, newest first, RRGGBB00 ("emblemColours":
 * ["#RRGGBB", ...], left out when none). _get: how many (0 none or no settings); _put: settings.json written, 0 or -1 */
int app_settings_emblem_colours_get(uint32_t out[8]);
int app_settings_emblem_colours_put(const uint32_t in[8], int n);
/* the main page's Stats (the stat pack of every offline race, by its name) kept ("statPack"; left out of the file at
 * its default, "GX Unleashed"), settings.json written; 0, or -1 not written */
#define APP_STAT_PACK_DEFAULT "GX Unleashed"
int app_settings_put_stat_pack(const char *name);
/* the player's music (app_music.h: playlists, the courses' music, Shuffle, Repeat): settings.json's "music" member, the
 * demo's choice in "demoMusic". get: the store as read (empty when none); put: written (0, or -1 not written) */
struct app_music_store;
void app_settings_get_music(struct app_music_store *out);
int app_settings_put_music(const struct app_music_store *in);
/* The storage keys (app_paths.h; Options' STORAGE page): where the player's files are kept. "" the default each.
 * paths: "userDataFolder", "replayFolder" (Replays' own, the launcher's key), "folders": {"ghosts": PATH, ...} (the
 * other kinds' own, APP_PATH_KIND_KEYS), "cacheFolder"; cache_from "cacheMoveFrom" (a cache folder changed: the old one,
 * moved into the new at the next start); disc "discPath" (the game disc, the launcher's key). get: as read (all "" with
 * no settings); put: written (each "" left out of the file), 0 or -1 not written */
typedef struct app_storage {
    app_paths_chosen paths;
    char cache_from[520];
    char disc[520];
} app_storage;
void app_settings_get_storage(app_storage *out);
int app_settings_put_storage(const app_storage *in);
/* the replay folder a race is recorded into: "replayFolder", else DIR/replays (the launcher's DataFolders) */
const char *app_settings_replay_folder(void);
void app_settings_replay_folder_chosen(void);   /* (the start: taken again once the storage keys chose the folders) */
/* the data folder (--data), "" none */
const char *app_settings_folder(void);
/* PlayerNames.Shown: a name as the game shows it (A-Z 0-9 space . - &, upper case, spaces collapsed, 16 at most) */
void app_settings_name_shown(const char *name, char *out, size_t size);

/* The core started over the arena (fzgx::Init: boot::Prepare into the data window), after the arena is open and
 * before the boot */
void app_core_start(void);
/* The program's own demo race (a --demo start with no --race-from: a player's start): the race block and the seats'
 * block written into the arena as the start file's race.win holds them, read by the core from a recorded race's header
 * (app_core.cpp kDemoRace). After app_core_start; 0, or -1 */
int app_core_demo_blocks(void);
/* The program's own image (fzgx Host::OwnImage: a race or a playback whose launch text names no bundle races with it):
 * its first SIZE bytes, 'FZMD' and the seat routines' slot 'FZSI' at +0x10 (app_direct.c image_slot reads the slot) */
void app_core_own_image(uint8_t *out, uint32_t size);
/* NULL until the settings are read (app_core_config or app_core_defaults) */
const app_core_options *app_core_options_get(void);
void app_core_tick(void);
/* the race's frame tick once more in the frame the core is entered for a race in this process (app_direct.c
 * next_race), before its set-up: what a fresh boot's frames laid before its title request (the stat pack, the seats'
 * rows) is in place when the racers are made */
void app_core_race_entered(void);
/* a course switch's cut (app_races_cut): the new race resumes inside its frame, its tick had in the background; its
 * drawing gets the run ahead's held pictures (runahead.h HoldNext: the race held, the menu's own drawing moving) */
void app_core_cut(void);
/* a live course fade's outgoing race (app_races.c), at the end of each of its fields with its memory current: its machines and
 * camera as it drew layer frame `number` (gfx_layer_frames), for its own pictures between (runahead.h TakeLayer, LayerFor);
 * _forget at the fade's end */
void app_core_layer_take(uint32_t number);
void app_core_layer_forget(void);
/* every field: the launcher's status board (fzgx::board::Field); a plain start's PlainField */
void app_core_field(void);
/* every field of an instance the host runs beside the shown one (app_races.c: the next race, the Garage's): the screen
 * option and true widescreen's word alone (fzgx::ScreenField), as the shown one gets them from app_core_field. The game
 * sets its cameras' aspect from the option as a race loads: without it a course switch's race kept a 4:3 view */
void app_core_screen_field(void);
/* A plain game's stat pack (the main page's Stats on the demo race: app_direct.c
 * app_demo_pack): `stats_json` as a match start carries one (app_balance.h's), NULL or "" the disc's; laid over the
 * running instance's car data (put back to the disc's first) and every seat's constants record. 0, or -1 not laid */
int app_core_plain_pack(const char *stats_json);
/* A stat pack the server sends, as a match start carries one (`stats_json`: name, fingerprint, values), judged by the
 * race's own reader (the launcher's StatPack.FromWire) before a game is asked to race it: 0 taken, 1 not (`why` the
 * reason, its first letter small, cut to `n`). Pure: any thread (net_lobby.cpp's session judge) */
int app_core_pack_refusal(const char *stats_json, char *why, size_t n);
/* The lobby's hello says this game races a mode's rolling start on the racing lines (Hello.RollingLines; the core's
 * boot::RollingLinesHere): 1, but 0 under the core's test switch FZGX_TEST_NO_ROLLING_LINES=1 (a game told it lacks the
 * start: the mixed race's test). Pure: any thread (net_lobby.cpp's session start) */
int app_core_rolling_lines(void);
/* High refresh, the core's run ahead (port/core/src/runahead.cpp, started by app_core_start; the recomp's adapter's
 * run_ahead.cpp): app_core_tick is also its frame tick. The image's sites as the program's rows (app-sites.tsv):
 *   app_core_hfr_site       sites_hfr.py's (fn_1_37AA8 before fn_1_3CC4): the plan, `none` not 0 when nothing may be
 *                           drawn between (paused, the camera's own update, the capture path), then the pass's end
 *   app_present_draw        sites_present.py present_draw (the draw half's start): DRAW_ASK = 1 (the core's draw-start
 *                           pass: the mode's HUD, hud_move, the mode's words, hud clean, the game's drop shadow, the
 *                           late-frame skip, the run ahead's take and request); 1: this frame draws nothing (DRAW_SKIP)
 *   app_present_skip        the main loop tail's drawing calls and the frame begin's copy: 1 when this frame draws nothing
 *   app_present_overlay_off present_overlay: 1 in a race or a replay (the game's course map is never drawn there)
 *   app_present_depth       present_depth: DRAW_ASK = 2 (the drawing's end) */
void app_core_hfr_site(uint32_t none);
/* frame_entry.py `extra_end`'s store of control +12 = 0 (the frame's further steps are done, a race-over cut's too), the
 * core's call the recomp's window store makes (core.cpp WindowWritten: the replay scrubber's StepsDone, which takes the
 * front edge's last step and gives the play position its memory back when the cut fell in a front step) */
void app_core_extra_end(void);
int app_present_draw(void);
int app_present_skip(void);
int app_present_overlay_off(void);
void app_present_depth(void);
/* The run ahead's lines (fzgx::runahead::Report) at the program's end */
void app_core_report(void);
/* The core's blends (port/core/src/hfr_blend.h), for the program's C: a game 3x4 (row-major, translation in the fourth
 * column) from a to b by t: a pose (rotation by the shortest arc, scale and place straight), a view (the eye's place and
 * the turn); the turn in radians between two */
void app_hfr_blend_pose(const float a[12], const float b[12], double t, float out[12]);
void app_hfr_blend_view(const float a[12], const float b[12], double t, float out[12]);
double app_hfr_arc(const float a[12], const float b[12]);
/* fzgx::RumbleAllowed: 1 while the player's controllers may rumble (app_input.c holds the motors still otherwise) */
int app_core_rumble_allowed(void);
/* A replay from the launch file: the core's session plays it (1). app_core_net is the frame routine's network hook
 * (netframe.py `netsync`, the recomp's HOST_NET: fzgx::NetSync); app_core_stop_asked says the core asked the program to
 * stop (Host::RequestStop: a playback's end). */
int app_core_playback(void);
/* The launch file asked for a race (a match or a replay) that the core refused (a mode error, a replay of another
 * game..: the reason is on stderr): the file's name, or NULL. The recomp's adapter then stops the start ("the race
 * could not be set up from .."); so does the native program (app_main.c), after app_core_start. */
const char *app_core_race_refused(void);
/* the core's session runs this start's race with no relay: a playback or a practice (1) */
int app_core_session(void);
void app_core_net(void);
/* The rivals' smoothing through rollbacks (fzgx/core.h SetRivalsLog, port/core/src/rivals.h): the program's
 * --rivals-log word (tests); the walk's place in a displayed frame's last step (app_step.c,
 * sim_step.h sim_rivals_draw) and the frame routine's entry (the race's own drawn places back). */
void app_core_rivals_set(const char *log);
void app_core_rivals_draw(void);
void app_core_rivals_restore(void);
int app_core_stop_asked(void);
/* fzgx::loglines::LogFileToWrite(asked, kept) into out: the file to write (the older ones moved aside); 0, or -1 */
int app_core_log_file(const char *asked, int kept, char *out, size_t size);
/* fzgx::ExitCode(): the core's exit code for the launcher (EXIT_RACE_OVER, EXIT_LEFT_RACING), 0 when none */
int app_core_exit_code(void);
/* fzgx::Shutdown(): the session closed (its last lines, a recording made compact, the tests' trace written out) */
void app_core_shutdown(void);
/* A custom machine's 32-byte entry (the race block's RACE_CUSTOM shape) at `entry`, a host pointer into guest memory:
 * fzgx::boot::CustomEntry, the match start's own writer (files_match.cpp); the caller tells gfx_mem_written */
void app_core_custom_entry(uint8_t *entry, const uint32_t parts[3], uint32_t pilot, const uint32_t colours[3]);

/* ---- THE KIND OF A RACE (render1-vk142, one-way-inventory.md 1 and 3; agent_docs/render1/race-shown.md) ----
 * One value for "which kind of race is this", asked by name, never as a set of flags: the core's race has it from its one
 * launch (app_core_begin) to its end (app_core_kind); the race the menu asks behind its own race and then shows has it
 * from the ask to its end (app_direct.c). The menu's own race (the demo) is APP_KIND_NONE: no race of ours. Classic (the
 * main page's CLASSIC) is its own process (app_original_on), never a kind here. */
/* the player's name when none is set (Options' NAME empty or no settings): the one default (render1-vk142: a Practice seat
 * was "PLAYER" here while every other race said "RACER"; net/lobby_session.h Racer::name is the lobby's same word) */
#define APP_RACER_NAME_DEFAULT "RACER"
typedef enum app_race_kind {
    APP_KIND_NONE = 0,
    APP_KIND_PRACTICE,      /* Practice: a mode's race from the menu */
    APP_KIND_SOLO,          /* the RACE page's race (no mode) */
    APP_KIND_SOLO_MODE,     /* a Solo mode of the game's own (Grand Prix, Time Attack): a plain game, no core */
    APP_KIND_LOBBY,         /* a lobby's race, raced */
    APP_KIND_LOBBY_WATCH,   /* a lobby's race the player does not drive, watched: SPECTATE, the strip's picture, the Quick
                             * Play card's preview (render1-vk150: ONE kind; where it is drawn is a fact of the race,
                             * app_core_watch_drawn below, never a kind of its own) */
    APP_KIND_REPLAY,        /* a replay of the Replays page */
    APP_KIND_VIEW_REPLAY,   /* a view's replay */
} app_race_kind;
static inline int app_kind_raced(app_race_kind k)    /* the player races it (a seat of theirs, their pad, their sounds) */
{ return k == APP_KIND_PRACTICE || k == APP_KIND_SOLO || k == APP_KIND_SOLO_MODE || k == APP_KIND_LOBBY; }
static inline int app_kind_watched(app_race_kind k)  /* a live race the player watches */
{ return k == APP_KIND_LOBBY_WATCH; }
static inline int app_kind_lobby(app_race_kind k)    /* the lobby's own race (the lobby is told of it), raced or watched */
{ return k == APP_KIND_LOBBY || k == APP_KIND_LOBBY_WATCH; }
static inline int app_kind_online(app_race_kind k)   /* through a relay */
{ return app_kind_lobby(k); }
static inline int app_kind_replay(app_race_kind k) { return k == APP_KIND_REPLAY || k == APP_KIND_VIEW_REPLAY; }
const char *app_kind_name(app_race_kind k);   /* "Practice", "the lobby's race (watched)", ... (the log's) */
app_race_kind app_core_kind(void);            /* the core's race's kind; APP_KIND_NONE none (the start's own settings) */

/* A race from the menu in this process (M0.md): the core is entered again (fzgx::Shutdown, fzgx::Init) with the launch
 * file the launcher would write for a practice with CPU seats, built as text and read by the core's own reader
 * (fzgx::ParseLaunchFile): the start's own keys (its launch file, or the flags' settings) plus "bundle" and "match".
 * Called at the title request between two races (app_direct.c), the window then Init's. 0, or -1 (refused: the
 * reason on stderr, the core as it was). Tests: APP_RACE_LAUNCH_OUT=PREFIX writes the text as PREFIX-N.json,
 * APP_CORE_WINDOW_RACE=PREFIX the window after Init as PREFIX-N.win. */
typedef struct app_core_race {
    uint32_t course, laps;
    uint32_t cpu_level;          /* the CPUs' level (Online.Protocol RaceRules cpuLevel): 0 Novice .. 3 Master */
    const char *seat;            /* seat 0's members as a JSON object (the match file's: machine/stockColor/color/custom, setting) */
    const char *name;            /* the player's name in the race */
    uint32_t cpus;               /* CPU seats 1..cpus */
    uint32_t cpu_machine[29];
    uint32_t shuffle_seed, cpu_seed;
    const char *match_id;
    const char *bundle;          /* the mod bundle's folder (--bundle) */
    /* Practice's mode (app_modes.h app_modes_race; NULL or "" none: the race the RACE page starts, as it always was):
     * its match start as setup.mode, and the rules it states as setup.rules carries them */
    const char *mode_json;
    const char *stats_json;      /* the race's stat pack as setup.stats carries one (app_modes.h); NULL or "": the disc's stats */
    int boost_start;             /* rules.boostFromStart */
    uint32_t mine_regen_ms;      /* rules.mineRegenMs */
    uint32_t finish_limit_s;     /* rules.finishLimitSeconds */
    int setting_ranged;          /* 1: seat 0's machine setting kept inside setting_low..setting_high (the mode's) */
    int setting_low, setting_high;
} app_core_race;
/* THE ONE ENTRY (render1-vk142): the core entered for a race of ours of any kind, through its one launch (app_core.cpp
 * Launch: the start's own keys, the bundle, the kind's play object with what every race gets: the player's Other
 * sounds, the chase view, a test's autopilot, the spectator's state reset, the emblem table). Called at the title request
 * of the race's arena (app_direct.c enter, its one caller). 0, or -1 refused (the reason on stderr, the core as it was) */
typedef struct app_core_ask {
    app_race_kind kind;
    const app_core_race *race;   /* APP_KIND_PRACTICE, APP_KIND_SOLO: the race asked */
    const char *text;            /* the replays: the recording's path; APP_KIND_LOBBY_WATCH drawn as a view (the race asked
                                  * is a view's: app_views_watch): the spectator's match start (else the lobby's held one) */
    const char *relay_host;      /* ... its relay when the start names none */
    const char *bundle;          /* the mod bundle's folder (--bundle) */
} app_core_ask;
int app_core_begin(const app_core_ask *a);
/* A race of the lobby (netrace, NETRACE.md): the match start the lobby holds (net_lobby.h app_lobby_race_match) as
 * the launch file the launcher writes for it (Launcher.Core GameLaunchFile.Race over MatchFile.Build: the start's own
 * keys, "bundle", "board", "match" {match, relayHost, delay, overclock, otherSounds, record}), read by the core's own
 * reader, the core entered again as for a race from the menu; then the race runs through the core's relay session at
 * the frame routine's network hook, as the recomp's. Called at the title request (app_direct.c). 0, or -1 (refused:
 * the reason on stderr, the core as it was). Its end is app_core_race_end's: RaceOver to the lobby. */
/* A view's live lobby race (README-views.md "The live lobby view"; app_direct.c view_enter, the view's own call at its
 * title request): a spectator's match start of a lobby this program is not in (`match_text`, the coordinator's
 * MatchStart text; its relay at `relay_host` when it names none), watched as a lobby's watcher watches (the catch-up
 * under LOADING, then lockstep behind live), told nothing of the lobby, never recorded, never waiting for the relay
 * inside the core. 0, or -1 refused (stderr says why). app_core_view_watch_state: 0 none, 1 catching up (LOADING),
 * 2 live, 3 its core asked to stop (the race over, the relay gone) */
int app_core_view_watch_state(void);
/* WHERE A WATCHED RACE IS DRAWN (render1-vk150, race-shown.md "Session 3"): the one LOBBY_WATCH race of a lobby race is
 * drawn as a view (a rectangle: the Quick Play card, the strip; its start the server's preview or the member's spectator
 * seat, the lobby told nothing of it: no link words, no board) until SPECTATE takes it (app_races_view_take): from then
 * it is the lobby's race watched, told as any LOBBY_WATCH. 1 drawn as a view now; 0 the lobby's (or no watched race) */
int app_core_watch_drawn(void);
void app_core_watch_take(void);   /* SPECTATE: the view's watched race is the lobby's from here (the game's thread) */
void app_core_watch_aside(void);  /* START off it (render1-vk152): a view's again, at the way back's cut (the race running) */
uint32_t app_core_view_watch_have(void);    /* its relay's frames received so far (0 none): heard while it grows */
uint32_t app_core_view_watch_ahead(void);   /* its relay's frames in hand past its steps (its catch-up's pace) */
/* ... a spectator's start (a race watched: "spectate") or a rejoin into a race that runs: the core holds its board at
 * LOADING until the game has caught up with the relay's frames (port/core rejoin.cpp CatchingUpOrLive, panel.h
 * until_live); 1 while it does. The race catches up behind the demo meanwhile (app_races.c, s_gate 3) */
int app_core_catching_up(void);
/* 1 once the core asked to stop a race of the lobby (Host::RequestStop: a rejoin into a race the relay says is over,
 * EXIT_RACE_OVER; a watched race the relay dropped; a refused stat pack). Still behind the demo, such a race is let go
 * as the lobby lets one go (app_direct.c race_behind_frame); once shown it hands back (app_core_menu_race_done) */
int app_core_online_stopped(void);
int app_core_mode_say(char *buf, int cap);   /* a game mode's `say` line now (1), or none (0): menu.h menu_mode_say */
/* A distance mode's board (menu.h menu_mode_board): the shown race's racers whose metres the mode gives
 * (`show_distance`: the display page's story record of each seat), the most metres first; `name` the racer's machine
 * (the players' names are the image's, app_menu.c). None while the racer the picture follows has no DISTANCE part
 * shown (the mode hid its HUD). Read only, as app_core_race_facts_of. The rows written. */
typedef struct app_core_board_row {
    uint8_t seat, out, own;   /* own: the racer the picture follows */
    float metres;
    char name[24];
} app_core_board_row;
int app_core_mode_board(app_core_board_row *rows, int cap);
/* the guest address of the shown race's mode block's `boost s off` word (a bit a seat; mode.h BOOST_OFF_SEATS), 0 with
 * no block: app_step.c holds the boost off through it while a mode's label says so (app_mirror.h app_mirror_mode_boost) */
uint32_t app_core_mode_boost_word(void);
/* The game's rule "boosting on the first lap" (the rule word's bit 0x10: the boost's refusal, the HUD's boost bar and
 * YOU GOT BOOST POWER follow it) set (1) or cleared (0) in the shown race's memory; returns the rule word as it was.
 * A race of ours has the bit from its start whatever the mode says (seen 2026-12-13: Party without `boost_start`
 * still showed the banner at GO), so a mode whose boost the program gives late has it cleared every step until
 * then. */
uint32_t app_core_boost_from_start(int on);
/* The race from the menu hands back (app_step.c: its player is done, LEAVE RACE, a desync): a race of the lobby standing
 * for its relay (its official frames not here: the core holds its frames) leaves at its next frame rather than stand,
 * so its fade and title request run (port/core session.cpp RaceHandedBack). Nothing for a race whose relay answers.
 * Its player left it too (app_core_race_left). */
void app_core_race_handed_back(void);
/* The player left the race from the menu (app_direct.c app_direct_way_back_ask: QUIT, LEAVE RACE, the race over, B in a
 * replay, START off a watch): its recording ends at the core's next hook (port/core session.cpp PlayerLeaves, the one
 * place every way out reaches); nothing else of the race changes */
void app_core_race_left(void);
/* 1 while a race of the lobby is shown and raced or watched here, past its catch-up: our pause menu offers LEAVE RACE
 * over it (app_pause.c; the race goes on, nothing of it stands) */
int app_core_online_shown(void);
/* A replay from the menu's Replays page (menu/README.md "Replays"): the launch file the launcher writes for a playback
 * (Launcher.Core GameLaunchFile: the start's own keys, "bundle", "replay" {file, otherSounds}; the scrubber on), read by
 * the core's own reader, the core entered again as for a race from the menu; the core's session plays it at the frame
 * routine's network hook as a launch file's playback does. Called at the title request (app_direct.c). 0, or -1
 * (refused: the reason on stderr, the core as it was). Tests: APP_REPLAY_END_QUITS=1, the playback's end stops the core
 * (its debug.replayEndQuits), so the replay hands back by itself at its end. */
/* 1 while a replay from the menu plays */
int app_core_menu_replay(void);
/* 1 while that replay is held to its race (the core's LOADING, from its entry to the race's first step): its set-up,
 * intro and countdown run unseen, unpaced and unheard, and the menu covers them */
int app_core_replay_held(void);
/* What the scrubber and the spectator controls tell of the playback (Host::ReplayBar, Host::ShowSpectator,
 * Host::ReplayTimeline), for the bar and the observer's parts drawn over it (menu/menu_replaybar.h). 1 while a playback's
 * bar was told this displayed frame or the one before, else 0. */
typedef struct app_core_replay_racer {
    uint8_t seat, rank, laps, out, finished, pickable;
    float energy;
    uint32_t colour;               /* 0xRRGGBB */
    char name[16];
    uint8_t gap_kind;
    uint32_t gap_ms, gap_laps;
} app_core_replay_racer;
typedef struct app_core_replay_view {
    uint32_t first, last, played, buffered;   /* the bar (fzgx/host.h ScrubBar) */
    int standing, end_known, heard;
    uint32_t laps, lap_at[16];
    uint32_t go;                   /* the step the race clock started at (the timeline's; 0xFFFFFFFF none yet) */
    int spec_on;                   /* the spectator controls' show (SpectatorShow): */
    uint32_t view, follow, how, kind, kinds;
    int kind_chosen;
    uint32_t lap, race_laps, racing;
    char machine[24];              /* the racer followed: its machine, speed (km/h), lap, lap time (ms) */
    float speed;
    uint32_t card_lap, card_lap_ms;
    uint32_t count;                /* rows, in race order */
    app_core_replay_racer rows[30];
} app_core_replay_view;
int app_core_replay(app_core_replay_view *v);
/* A live race the local racer watches (finished or out, the race still on): the spectator controls' show alone (spec_on
 * and what follows it; no bar). 1 while it was told this displayed frame or the one before. */
int app_core_watch(app_core_replay_view *v);
/* the scrubber's keys (fzgx/host.h ReplayKey bits) pressed now, handed to the core once (Host::ReplayKeys) */
void app_core_replay_keys(uint32_t keys);
/* the scrubber's key (a ReplayKey bit, 0 none) for a key of the window's going down, by Windows' virtual-key code and
 * whether the message repeats a key held (the core's table, fzgx/replay_keys.h: the recomp's window's keys) */
uint32_t app_core_replay_key(unsigned vk, int repeat);
/* the replay bar's pointer: a racer's seat to follow (0xFFFFFFFF none) and a camera kind to take (-1 none), handed to
 * the spectator controls once (Host::SpectatorClicks); the step under the pointer while the bar is held, each frame
 * (Host::ReplayScrub) */
void app_core_replay_click(uint32_t follow, int kind);
void app_core_replay_scrub(uint32_t step);
/* The race from the menu is over (its hand-back): the core entered again with the start's own settings */
void app_core_race_end(void);
/* 1 while a race from the menu runs */
int app_core_menu_race(void);
/* the stat pack of the race the core runs, by its name ("Stock": the disc's own stats; "" no race), as its match start
 * carries it: a race of the lobby's is the lobby's (the pause menu's STATS) */
const char *app_core_race_pack(void);
/* the stock colour (1-3) the race the core runs gives seat SEAT (its match's "stockColor"), 0 the machine's own colour
 * (stock 0, an own paint, a custom machine, no such seat, no race): the game's own colour bit (app_direct.c
 * app_seats_list), so the game loads the colour's machine, pilot and face files itself, as on the console */
int app_core_seat_stock(int seat);
/* 1 once the core asked to stop in it (Host::RequestStop: the results left, where the recomp's process ends): the
 * program hands the race back to the title then (app_step.c) */
int app_core_menu_race_done(void);
/* 1 while the core's race stands: a practice (Solo's race) paused, scrubbed or counting down to its resume, a
 * playback's scrubber paused (the bar's `heard` false: Host::ReplayBar, the recomp's sound gate) */
int app_core_race_stands(void);
/* A practice's moments for the pause menu (app_pause.c): the rewind's reach [first, front), the moment shown, paused (Start's
 * pause: the menu's time; not the resume's countdown), heard (the race runs), the countdown's figure (3, 2, 1; 0 none), the
 * saves made and the last one's place along the bar (thousandths), whether it saves at all (its words) and its one save
 * now, a place on the bar as `shown` (0xFFFFFFFF none: never made, out of the reach, or past a branch). 1 while a practice tells its bar (Solo's race and a
 * practice launch file; never online, the demo or a playback without it), else 0. */
/* The menu's demo driven, rewound as a practice (fzgx/core.h DriveRewind*; menu/README.md "Rewinding the drive"):
 * on; begun at the step the player takes the seat; the hook before every step while on (where the core's network hook
 * would be: `row` the 6-byte row the step would run live at a displayed frame's first step, NULL for a step run again; c_stick_x
 * and c_stick_y the pad's C-stick, app_pad_drive_c_stick and _y: across the rewind, up the save, down the load);
 * the seat going back (1: the picture stands at an earlier moment, one more frame's hook runs the race on from it at
 * once, then stop; 0: stop now); dropped; its bar (mode 0 racing, 1 paused, 2 counting down), figure (3, 2, 1) and save (a
 * place on the bar; 0xFFFFFFFF none) */
int app_core_drive_on(void);
void app_core_drive_start(void);
void app_core_drive_hook(int extra, const uint8_t *row, int c_stick_x, int c_stick_y);
int app_core_drive_give_back(void);
void app_core_drive_stop(void);
int app_core_drive_view(uint32_t *first, uint32_t *front, uint32_t *shown, int *mode, uint32_t *figure, uint32_t *save);
/* The drive's controller options (fzgx/core.h DriveControllerOptions): the player's own of the game (button settings,
 * stick calibration, dead zones, from the saved game) into the shown demo race, as a race of the core's has them;
 * `read` 1 at the drive's start (the save read again), then every frame while it drives (app_step.c) */
void app_core_drive_controls(int read);
/* port 0's controller options as the running race's game holds them: button settings (0x54 bytes), stick calibration
 * (16), dead zones (2), in that order; 0 while main.rel is not linked (app_core.cpp) */
#define APP_CORE_PAD_OPTIONS (0x54 + 16 + 2)
int app_core_pad_options(uint8_t out[APP_CORE_PAD_OPTIONS]);

typedef struct app_core_practice_view {
    uint32_t first, front, shown;
    int paused, heard;
    uint32_t figure, saves, saved_along;
    int held;   /* the picture stands or counts down for the C-stick's rewind (practice::HoldToRewind): no pause menu */
    int can_save;    /* its save and load are on (practice::Words::save) */
    uint32_t save;   /* its one save now, a place on the bar (0xFFFFFFFF: none) */
} app_core_practice_view;
int app_core_practice(app_core_practice_view *v);
/* the moment to show while paused (the core takes it at the next frame's hook: Host::ReplayScrub) */
void app_core_practice_seek(uint32_t step);
/* resume while paused: after the core's countdown (0), or at once (1) (Host::PracticeAsk) */
void app_core_practice_resume(int now);
/* The results' clock (the menu's, menu.c: declared weak there): 1 while a results page of an online race this game
 * raced stands on the core's timer right now (the race's own page or a points page: 15 s, then an A every 3 s; every
 * racer's page: 30 s; never a spectator, a playback or a practice, never once the page is left; "now": the race's hook
 * saw it within the last half second), with the ms left until the A pressed for the player (0 once it was pressed:
 * the 3 s repeats) and that page's whole time; 0 otherwise. Wall clock only (core net::ResultsClock). */
int app_core_results_clock(int32_t *left_ms, int32_t *total_ms);

/* One saved Garage build of garage-builds.json (the menu's Garage writes them: the match file's members, "custom"
 * {body, cockpit, booster, pilot, colors} or "machine" with "stockColor" or "color" {r, g, b}, and "setting", "name"),
 * read by core's JSON reader (picojson) for the menu's Garage: app_core_garage_builds. */
typedef struct app_core_build {
    char name[64];
    int custom;
    int machine;            /* stock: its id ("machine") */
    int stock_colour;       /* stock: 0-3 ("stockColor"), -1 own paint ("color"), -2 neither */
    uint32_t stock_rgb;     /* stock: the paint, RRGGBB00 */
    int part[3], pilot;     /* custom: the part ids and the pilot as written (the caller checks them by kind) */
    uint32_t word[3];       /* custom: the parts' colour words */
    int setting;            /* -1: left out */
    uint32_t trail;         /* the racer's TRAIL (settings.json racer "trail", the protocol's BoostTrail): one colour,
                               RRGGBB00, for the flame, the boost and the sparks; 0 the game's own. Not a build's */
} app_core_build;
/* the builds in the file at `path` into out[0..max), in the file's order: how many there are (more than max: only
 * max written), -1 when the file cannot be read or is not a JSON array */
int app_core_garage_builds(const char *path, app_core_build *out, int max);
/* The machine the player races, kept in settings.json's "racer" as the launcher keeps it (Settings.cs RacerProfile):
 * "machine" the stock machine (0-40), "custom" a built machine raced in its place ({body, cockpit, booster, pilot,
 * colors}; none: the stock machine), and the look of "machine" (LookOf: its entry in "looks", else the profile's own
 * "stockColor", "color" and "setting"), whose setting a custom races with too.
 *   app_settings_racer_get: *out (setting 0-100, never -1): 0 the settings' racer (one with a machine 0-40); 1 none
 *                           chosen (no settings, no racer): the default machine, Wild Goose at setting 100, stock colour 0
 *   app_settings_racer_put: the racer's machine set (RacerProfile.WithMachine and WithLook: every other machine's look
 *                           kept, the profile's other members kept), settings.json written; 0, or -1 not written */
int app_settings_racer_get(app_core_build *out);
/* The 0.6.x launcher's saved custom machines, still in settings.json "racer" "customs" after the take-over (the
 * launcher's CustomBuild.cs, RacerProfile.Customs; 0.7 keeps its own in garage-builds.json and never writes this list:
 * menu_garage.c "The 0.6.x launcher's custom machines", brought in once). Each as the launcher wrote it: {"body",
 * "cockpit", "booster", "pilot", "colours": null | [three {"stock": 0-3 | null, "paint": {"r", "g", "b"} | null}],
 * "favourite", "sound"} ("sound" is written, never read: worked out again here). */
typedef struct app_core_launcher_custom {
    int part[3], pilot;          /* as written (-1: no whole number) */
    int stock[3];                /* each part's colour: 0-3 one of its stock colours (0 its own), -1 the paint below */
    uint32_t paint[3];           /* RRGGBB00 */
    int favourite;               /* the launcher's heart: no part of the machine (CustomBuild.Equals) */
    const char *refused;         /* NULL: the launcher kept it (SettingsCheck.Customs: CustomBuild.Sound, then the first
                                  * MostCustoms = 12 of those); else why it did not, a short phrase */
} app_core_launcher_custom;
/* racer.customs into out[0..max), in the file's order: how many there are (more than max: only max written); -1 when
 * the settings have no "customs" list (a player who never had the launcher's, or settings of 0.7's own) */
int app_settings_launcher_customs(app_core_launcher_custom *out, int max);
/* the player's secret for the lobby link (settings.json "playerKey", Launcher.Core's PlayerKey): made once and kept;
 * the server's tag for the player comes from it (the same at every visit to one server) */
const char *app_settings_player_key(void);
int app_settings_racer_put(const app_core_build *b);
/* A stock machine's look, any of the 41 (the machine choice's X and Y step a machine's colours where it is chosen; the
 * owner, 2026-11-17: "like selecting a color/skin in Smash"): its entry in the racer's "looks", as the racer's own
 * machine's is kept.
 *   app_settings_look_get: *stock_colour 0-3, or -1 its own paint; *paint the machine's own paint (RRGGBB00, 0 none),
 *                          kept beside a stock colour too (the entry's "color"); 0, or 1 no settings (stock colour 0)
 *   app_settings_look_put: that machine's look set (its setting, the racer's machine and every other look kept),
 *                          settings.json written; 0, or -1 not written */
int app_settings_look_get(int machine, int *stock_colour, uint32_t *paint);
int app_settings_look_put(int machine, int stock_colour, uint32_t paint);

/* The pointer at (x, y) (any one frame of reference) at now_ms (a clock that may wrap), over the picture or not, a
 * button pressed since the last call or not: 1 when it is to be hidden now (fzgx::strip::Pointer: it has rested over
 * the picture for POINTER_REST_MS, 2 s; back at its next move, at a press, or off the picture), as the recomp's window */
int app_core_pointer_rest(int x, int y, int over_picture, uint32_t now_ms, int pressed);

/* Per-machine rollback (app_partial.cpp, the recomp adapter's lanes_partial*.cpp as the native host's): the worker's
 * adoption forgetting a step's kept run, and the run's line at the core's end (its task, app_partial_task, is the
 * program's pointer sim_machines_task: SysV on Windows, declared in app_step.c) */
void app_partial_forget(uint32_t step);
void app_partial_stop(void);
/* Our course map over a race (app_minimap.inc; the core's Host::MinimapCourseLoaded and ShowMinimap): `draw` 0 asks
 * whether it draws this frame, 1 draws it inside the menu's race overlay (menu.h menu_race_overlay); 1 when it draws */
int app_core_minimap(int draw);
/* Where a plate of the program's over a race sits clear of the game's race HUD (the core's HudClearTop): the top, in
 * 480ths of the screen's height, of a band centred across the screen, half_width 640ths each side of the middle and
 * height 480ths high, at `from` or below (app_menu.c, for menu.h menu_hud_clear). The game's thread. */
float app_core_hud_clear(float half_width, float height, float from);
/* 1: the race's frame stands for its relay (the core's net::FrameStands, asked after the frame's hook): its step runs no
 * simulation and counts no step (app_step.c, sim_frame.c sim_frame_stands); it is drawn */
int app_core_frame_stands(void);
/* (render1-vk127) a race of the lobby behind the demo, unseen, before its frame's hook: 1 when the relay's official frame
 * for its step is here (the hook will not wait), 0 not yet (the core's fzgx::RelayFrameHere: its input sent, the relay's
 * frames taken) */
int app_core_relay_frame_here(void);
/* A stock machine's four colours as swatches (the core's paint::StockSwatches, the launcher's), RRGGBB00 each into out[4];
 * 0 done, -1 none. All 41 are made at the program's start on a thread of their own (app_core_swatches_begin: main(), once
 * the disc is open) and kept: the game's thread copies four words, no lock (the Garage's paint, the course map's CPUs) */
int app_core_machine_swatches(int machine, uint32_t out[4]);
void app_core_swatches_begin(void);

/* A race prepared beside the shown game (app_races.h: a race of the menu's set up and loaded in a background race while
 * the demo is still the one shown; app_core.cpp "A race prepared beside the shown game"). app_core_race_begin,
 * _online_begin and _replay_begin called in a background race enter the core for it there. app_core_inst_runs: every
 * switch of the running instance (app_races.c run()). app_core_race_mine: 1 when the core's race is the running
 * instance's. app_core_race_shown: its cut. app_core_race_drop: thrown away before it was shown (its own call, in its arena). */
void app_core_inst_runs(uint16_t id);
int app_core_race_mine(void);
void app_core_race_shown(void);
void app_core_race_drop(void);

/* The shown race's racers as the game holds them, read only (the driver's `state`, app_driver.c; PROTOCOL.md "State"):
 * the race's machines and the one racer `seat` (-1: the player's own seat, the seat routines' stand-in seat, whether it
 * still races or not; -2: the racer the picture follows, the core's own rule, net::ViewedRacer: the spectator controls'
 * racer, the image's own spectating, else the player's seat). Through the core's readers of the
 * facts table only (net::ReadRacer: what a replay's results and the status board read; out_test: the game's own "out"),
 * on the shown race's memory and window (any race shown: the demo, a race of the menu's, a replay, a race of the lobby);
 * nothing is written, nothing the step reads changes. 1 when the race has machines and that racer a progress record. */
typedef struct app_core_race_facts {
    uint32_t machines;          /* machines in the race (MACHINE_COUNT) */
    uint32_t racers;            /* of them with a progress record */
    int32_t seat;               /* the racer said below */
    uint32_t place;             /* 1 the leader: the progress record's rank + 1 (PROGRESS_RANK) */
    int32_t laps_done;          /* laps completed (PROGRESS_LAPS) */
    int finished, out;          /* MACHINE_FLAG_FINISHED; out by the game's own verdict */
    float speed;                /* km/h (MACHINE_SPEED) */
    float x, y, z;              /* its place in the course (MACHINE_POSITION_X..Z) */
    float distance;             /* covered over all laps (PROGRESS_DISTANCE) */
} app_core_race_facts;
int app_core_race_facts_of(int seat, app_core_race_facts *out);

#ifdef __cplusplus
}
#endif
#endif
