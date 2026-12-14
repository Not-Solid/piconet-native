/* The native program's Quick Play link (M4's first step, no screens yet): the network thread (net_thread.h) to a
 * coordinator and the lobby session (lobby_session.h) on the frame thread, joined. app_lobby_start starts the thread;
 * app_lobby_frame, once a frame, takes what the thread has brought (never waiting), hands it to the session, sends
 * the session's frames and writes what changed in the lobby to the log (stderr, "lobby: ..."). C, for app_main.c.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef NET_LOBBY_H
#define NET_LOBBY_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* url: ws://HOST:PORT/ws or wss://HOST/ws; name: the racer's name (NULL: "NATIVE"). 0: the thread runs, else -1 (said
 * on stderr). It registers app_lobby_stop with atexit. */
int app_lobby_start(const char *url, const char *name);
/* the menus' link (menus != 0: the native program's Online pages): no queue at the welcome (the player picks ANY LOBBY or
 * a lobby), the players' list asked for, the server's status read while the pages show (menu_online.h) */
int app_lobby_start_with(const char *url, const char *name, int menus);
/* before app_lobby_start_with: the player's secret (Hello.Key: the server works the player's tag out from it, so it is
 * the same at every visit; NULL none: a random tag each visit), and the emblems' files (net/emblem_files.h): the disk
 * cache's folder and the hide list's file ("" or NULL: none; the program names them through app_paths.h) */
void app_lobby_set_key(const char *key);
/* Piconet TV (app/app_tv.h), before app_lobby_start_with: the link takes the server's broadcaster seat with `key` (the
 * hello's broadcast: never logged, never in the state file), watches every race of the seat's lobby (the server's
 * WatchStart, held for the game at its next title request) and writes the overlay's state file at `state_path` (none:
 * no file) once a second and at each change; `names` 0: the results' rows without the racers' names. NULL/"" key: off */
void app_lobby_set_tv(const char *key, const char *state_path, int names);
/* ... the program's answers for its state file (set by app_tv.c; NULL: yes): the TV's picture is ready (the start's
 * preparing done, the demo race shown), and a race of the lobby is shown past its catch-up (app_core_online_shown) */
extern int (*app_lobby_tv_ready)(void);
extern int (*app_lobby_tv_shown)(void);
/* ... and the TV's own music heard between races (app_music.h app_music_tv_track: its name, its kind in *kind; "" none):
 * the state file's `music`. SysV's convention written on the pointer and on the function given (app/README-windows.md
 * "Calls"; as sim_os.h SIM_PROGCALL): this C++ unit keeps Windows' convention, the program's functions take SysV's, and
 * an argument passed the other way lands in another register (the first try wrote through a stray pointer) */
#if defined(_WIN32)
#define APP_LOBBY_PROGCALL __attribute__((sysv_abi))
#else
#define APP_LOBBY_PROGCALL
#endif
extern const char *(APP_LOBBY_PROGCALL *app_lobby_tv_music)(const char **kind);
/* Piconet TV's restart point (app_tv.c): 1 when the program may end now to be started again (no race in the game, held
 * or due; no lobby, a lobby gathering with no countdown, or a course vote with 10 s or more left; `between` 1: any
 * moment between two races too; never a race or its results), what the point is in `why`; 0 not now (or not a TV) */
int app_lobby_tv_quiet(char *why, int n, int between);
/* Piconet TV: 1 when the race the game watched last ended in the game by its mode's rule (its results moment: the
 * race-end music plays on, app_music.c); 0 for a race left or lost, or not a TV */
int app_lobby_tv_ended(void);
/* the program ends to be started again: the state file's last write says `starting`, not `offline` */
void app_lobby_tv_restarting(void);
void app_lobby_set_emblem_files(const char *cache_dir, const char *hide_file);
/* the Online pages' view, chat lines and acts (menu_online.h: menu_online_view, mo_chat_line, MO_ACT_*) */
struct menu_online_view;
struct mo_chat_line;
void app_lobby_view(struct menu_online_view *out);
int app_lobby_chat_line(int channel, uint32_t index, struct mo_chat_line *out);
void app_lobby_act(int act, const char *arg);
int app_lobby_in_lobby(void);   /* 1 while the player is in a lobby */
/* custom lobbies' rows (menu_online.h menu_online_custom_lobby, menu_online_rule): 1, 0 none */
struct mo_custom_lobby;
struct mo_rule_row;
int app_lobby_custom_lobby(int i, struct mo_custom_lobby *out);
int app_lobby_rule(int list, int row, struct mo_rule_row *out);
/* the open editor as a lobby preset's body (menu_online.h menu_online_preset): the bytes written without the 0, 0 none */
int app_lobby_preset(char *out, int bytes);
/* a new lobby's editor on this server as such a body (menu_presets.h menu_online_preset_default): its first official
 * mode on its defaults, Quick Play's rules; the bytes written without the 0, 0 none (no lobby list from the server yet) */
int app_lobby_preset_default(char *out, int bytes);
/* the test hook (--lobby-script FILE, after app_lobby_start_with): the file's lines played one at a time through the
 * Online pages' acts (net/README.md "Custom lobbies"); 0, -1 the file cannot be read */
int app_lobby_script(const char *path);
/* an emblem key's text (menu_online.h mo_player.emblem; the single picture a game from before sent with its seat): its
 * base64 into out (n bytes, with the 0), its length; 0 none */
int app_lobby_emblem(uint32_t key, char *out, int n);
/* an emblem key's picture when the key is one of a machine's four emblems' (8192 bytes); 0: not such a key, or gone */
int app_lobby_emblem_pixels(uint32_t key, uint8_t *pic);
/* The racer's machine's emblems, as the lobby link carries them (menu_emblem.h emblem_slot; README.md "Emblems, four
 * slots"): n 0 to 4 used slots in their order, each its placement and its picture (the game's 8192 bytes, copied).
 * Before app_lobby_start or at any time: they go out with the racer's next telling (the queue, a lobby's create or
 * join, the machine choice). The pictures themselves go to the server only when it asks, once. */
typedef struct app_lobby_emblem_slot {
    int32_t part, tilt, turn, flip;
    float x, y, size;
    const uint8_t *pic;
} app_lobby_emblem_slot;
void app_lobby_set_emblems(const app_lobby_emblem_slot *slots, int n);
/* a picture by its name (a seat's EmblemSlot.picture: the SHA-256 of its bytes), the racer's own or one the server
 * sent: 1 and the 8192 bytes, 0 not here */
int app_lobby_emblem_picture(const char *name, uint8_t *pic);
/* the player hides this player's emblems (Social's HIDE EMBLEMS or REPORT; net/emblem_files.h, by their tag): 1, else 0.
 * By the lobby's member of that id (a match start's SeatSetup.playerId): the race's set-up gives their seat none */
int app_lobby_player_emblems_hidden(const char *player_id);
/* the same for a seat of the last match start, as it stands now (a hide during the race: its emblems not drawn from
 * then on; menu_emblem.c menu_emblems_task) */
int app_lobby_seat_emblems_hidden(int seat);
/* the machine the player races (settings.json "racer", app_settings_racer_get's), for the server: before the start the
 * hello's racer; in a lobby the session's (LobbySession::SetRacer: told at the next machine choice, as the launcher's
 * Garage visit in a lobby is) */
typedef struct app_lobby_machine {
    int32_t machine;          /* 0-40 (a custom: its pilot's) */
    int32_t stock_colour;     /* 0-3, -1 own paint (rgb) */
    uint32_t rgb;             /* RRGGBB00 */
    int32_t setting;          /* 0-100 */
    int32_t custom;           /* 1: part[], pilot, word[] (CustomMachine) */
    int32_t part[3], pilot;
    uint32_t word[3];
    uint32_t trail;           /* the racer's TRAIL, RRGGBB00 for the flame, boost and sparks (BoostTrail); 0 the game's */
} app_lobby_machine;
void app_lobby_set_racer(const app_lobby_machine *m);
/* the racer alone, no machine choice made with it: the Garage kept it anywhere in the menu (out of a lobby too: the
 * link's copy was the program's start's until a Garage visit from a lobby, so a look or TRAIL changed from the main
 * page raced online only after a restart) */
void app_lobby_keep_racer(const app_lobby_machine *m);
/* the launcher's Hide swear words: `text` (UTF-8, `bytes` its room) with its swear words masked in place (chat_mask.h) */
void app_chat_mask(char *text, int bytes);
void app_lobby_frame(void);
/* a chat line for the lobby, sent once the player is in one (a test's word, and the chat box's later) */
void app_lobby_chat(const char *text);
/* the link closed and the thread joined (atexit; again is harmless) */
void app_lobby_stop(void);
/* 1 once app_lobby_start ran: the frames then go on the clock (app_main.c), as a player's do (a race over the relay
 * follows real time: port/core schedule.cpp) */
int app_lobby_on(void);

/* ---- the race (netrace: NETRACE.md): a match start held for the game, the race's reports, its end ----
 * The coordinator's matchStart, checked and encoded again as the launcher's ControlProtocol.Encode writes it, waits
 * here until the game takes it at its next title request (app_direct.c, M0's handover). NULL: none waiting. */
const char *app_lobby_race_match(void);
const char *app_lobby_race_relay_host(void);   /* QuickPlaySession's RelayHost(start.relay): the coordinator's host when empty */
const char *app_lobby_server_host(void);       /* the coordinator's host of the link now ("" none): a relay that names none */
const char *app_lobby_race_id(void);
/* The Quick Play page's live card (app_views.c, the live lobby view; the server's preview, lobby-preview-proposal.md):
 * app_lobby_preview asks for lobby_id's race (yes 1) or stops (0); 0 when the link takes no preview (no link, a server
 * without `previews`, the player in a lobby). app_lobby_preview_start: 1 with the start held for lobby_id (its match
 * text and relay host, as app_lobby_race_match's; valid until the next app_lobby_frame), 0 none yet, -1 refused (the
 * server's code in `why` when given: no_such_lobby, no_spectators, rate_limited, ...). Never said on any page. `match_id`
 * (when given): the race's match id ("a race this game runs is never asked for again": app_views.c keys its races by it) */
int app_lobby_preview(const char *lobby_id, int yes);
int app_lobby_preview_start(const char *lobby_id, const char **match, const char **relay_host, const char **why,
                            const char **match_id);
/* (render1-vk169, flow-map.md finding 5) THE REVERSE OF JOIN's HAND-OVER: the player left the lobby while the program's
 * view ran its race (the lobby's picture): that race's start is held by the session as a preview's from here, so
 * app_lobby_preview_start answers it for that lobby from outside (the card's view goes on with it, app_views.c) and a
 * JOIN takes it again as the lobby's picture (net_lobby.cpp PictureHandBack, PictureFrame) */
/* 1: the waiting start is a spectator's (WatchStart: the player watches the lobby's race; the launch text's "spectate") */
int app_lobby_race_spectate(void);
/* 1: the waiting start is a rejoin (LobbySession::Rejoin: the race this game left while its racer raced, the same
 * match start; the launch text's "rejoin": the core joins its seat again, catches up under LOADING, races on) */
int app_lobby_race_rejoin(void);
/* ONE JOIN OF A RACE THE PLAYER DOES NOT DRIVE (render1-vk150; agent_docs/render1/race-shown.md "Session 3"): the lobby's
 * picture (the member's spectator seat, its start held for the program's live lobby view) is held for the player's lobby
 * `lobby_id`'s running race: the view keeps that race running, unseen where nothing draws it, while it is held (1) */
int app_lobby_picture_held(const char *lobby_id);
/* SPECTATE asked while it is held (1): the program takes its view's race as it runs, then says app_lobby_picture_taken(1);
 * no view to take: app_lobby_picture_taken(0), and the held start goes to the game (its launch: app_lobby_race_match) */
int app_lobby_picture_spectate(void);
void app_lobby_picture_taken(int taken);
/* ... and back (render1-vk152; race-shown.md "Session 4"): START off that watch (1: the way back keeps the race as the
 * picture, app_direct.c aside_frame); not possible: _refused (the watch ends as before). At the way back's cut the race is
 * the lobby's picture again (app_lobby_picture_back: its start held for the live lobby view, the game no longer watching);
 * the lobby's id while a picture is held ("" none) */
int app_lobby_watch_aside(void);
void app_lobby_watch_aside_refused(void);
void app_lobby_picture_back(void);
const char *app_lobby_picture_lobby(void);
/* the game took the waiting race (1: it runs; its reports go from here on) or could not (0: the server is told the
 * race is over for this player, as the launcher does when no game runs it) */
void app_lobby_race_taken(int running);
/* the game is done with the race (its hand-back; rejoinable: it left while its racer raced, exit code 4): RaceOver
 * with the last snapshot reported */
void app_lobby_race_over(int rejoinable);
/* 1 once the coordinator said the race desynced (raceDesynced): the game is stopped, as the launcher stops it; 2 the
 * race the game watches is over in the lobby (its racers are back: the lobby forms again): the game is stopped too */
int app_lobby_race_stop(void);
/* The relay of the lobby's race heard nothing from (the core's WatchTheRelay, through app_core.cpp's Host): lost 1
 * with the whole seconds left until the race is left, left 1 once it is; lost 0 when it is heard again. The told line
 * over the race says it (README.md "Told"): "Lost the connection to the race · trying to get back · N" (the server's
 * words, "Lost the connection to the server", when the lobby's link dropped too), its reason standing once the race is
 * left, taken down when the relay is heard again. Nothing outside the lobby's race. */
void app_lobby_race_link(int lost, int seconds_left, int left);
/* The race as its status board holds it (protocol board.toml Snapshot), copied out field by field: the lobby's C++ is
 * C++17 and the board's generated header C++20, so app_core.cpp reads the board (as the launcher's GameBoard.cs) and
 * hands this over. The racers as board.toml's Racer. */
typedef struct app_lobby_racer {
    uint8_t seat, state, rank, flags;   /* state 0 racing, 1 finished, 2 out; flags 1 best lap, 2 score */
    uint16_t lap, kos, max_energy;
    uint8_t place;
    uint32_t lap_ms, total_ms, best_lap_ms;
    float speed, energy, top_speed, x, y, z, distance, score;
} app_lobby_racer;
typedef struct app_lobby_snapshot {
    uint32_t serial, frame, local_seat, count, score_kind, score_label_length;   /* score_kind 0 none, 1 points, 2 metres */
    uint8_t score_label[16];
    app_lobby_racer racers[30];
    uint32_t laps;   /* the race's laps now (board::RaceLaps: race.laps may change them); 0 none or unlimited */
} app_lobby_snapshot;
/* set by app_core.cpp while a race runs (NULL: no board): the board's snapshot into out, 0 when none was written */
extern int (*app_lobby_board_reader)(app_lobby_snapshot *out);
/* set by the program before the link starts (app_main.c: app_core_pack_refusal; NULL: every pack taken): a stat pack the
 * server sends, as a match start carries one (JSON: name, fingerprint, values), judged as the launcher's
 * StatPack.FromWire: 0 taken, 1 not (`why` the reason, cut to `n`) */
extern int (*app_lobby_pack_judge)(const char *stats_json, char *why, size_t n);
/* set by the program before the link starts (app_main.c: app_core_rolling_lines; NULL: no): not 0 when this game races
 * a mode's rolling start on the racing lines, which its hello then says (Hello.RollingLines: the server puts the start
 * into a race's set-up only when every racer's game said it) */
extern int (*app_lobby_rolling_lines)(void);
/* The lobby's moments to be noticed by (the launcher's Attention: Launcher.App MainWindow OnMoment and OnNotice), handed
 * to the program's hook as they happen (set by app_main.c: app_sound_attention; NULL: none): the course vote opens and
 * the machine stage opens (a tone and the window's flash), a server's warning notice (the flash) and urgent notice (the
 * flash and its own tone). A notice replayed at a welcome is none. */
enum { APP_LOBBY_MOMENT_VOTE, APP_LOBBY_MOMENT_MACHINES, APP_LOBBY_NOTICE_WARNING, APP_LOBBY_NOTICE_URGENT };
extern void (*app_lobby_attention)(int moment);
#ifdef __cplusplus
}
#endif
#endif
