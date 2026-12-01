/* Piconet TV: the program as the stream's unattended watcher (handbook/app.md "Piconet TV"; the server's broadcaster
 * seat, piconet-service Coordinator.Broadcast.cs). A player's start (a shown window, its sound, the menu's parts) with
 * the menu's pages never shown: the demo race between races, every Quick Play race of the seat's lobby watched as a
 * spectator (the camera director choosing the racer followed, the observer's parts over it), and the overlay's state
 * file written in every phase (net/tv_state.h). Started by `--tv URL`:
 *   --tv URL            the server (ws:// or wss://); the TV's one word
 *   --tv-key-file PATH  the broadcast key's file (its first line); else PICONET_TV_KEY (latched at the process's start
 *                       and taken out of its environment: entry_cpu.h). Never logged, never in the state file
 *   --tv-state PATH     the overlay's state.json (default: tv-state.json beside settings.json, app_paths.h)
 *   --tv-names off      no racer's name on the stream (on by default): the state file's results without them, and the
 *                       picture's standings, racer card and result cards with the machine (or pilot) instead
 *   --tv-director D     auto (default), leader or off: who the camera follows (the launch file's match.director; off:
 *                       the game's own spectator, as a player watching who touches nothing)
 *   --tv-restart-mib N  end at a quiet point once the process holds N MiB or more (default 3072; 0 off), and
 *   --tv-restart-hours H  ... once it has run H hours (default 12; 0 off): exit code APP_TV_RESTART_EXIT (below)
 * Nothing waits on a person: no title, no dialog the TV opens, no update (app_update.c), no Discord status
 * (app_presence.c); the link reconnects by itself (lobby_session.cpp), and a focus loss changes nothing. */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* 1 for a TV's start (app_tv_words saw --tv) */
int app_tv_on(void);
/* the start's words (app_main.c's loop): 1 when argv[*i] is one of the TV's (taken, *i moved past its value); -1 a TV
 * word without its value or with a wrong one (said); 0 not the TV's */
int app_tv_words(int argc, char **argv, int *i);
/* the server --tv names (NULL: not a TV) */
const char *app_tv_url(void);
/* the director the TV's watched races take ("auto", "leader", "off"; NULL: not a TV) */
const char *app_tv_director(void);
/* 0 for a TV started with --tv-names off: its watched races' players' names are taken out of their match starts before
 * the core reads them (app_core.cpp OnlineBegin), so the picture never draws one: the standings and the followed racer's
 * card say the machine (observer_frame.cpp: a seat with no name), the game's own result cards the pilot, and no name tag
 * stands over a machine (the names are the data window's, which no step reads: clean_picture.h). 1 otherwise */
int app_tv_names(void);
/* before the lobby's link starts (app_main.c): the key read (the file, else the latched variable) and handed to the
 * link with the state file's path and the names switch (net_lobby.h app_lobby_set_tv). 0, or -1 with why said (no key) */
int app_tv_begin(void);
/* THE RESTART POINT (a long run's memory, until the game's per-race growth is fixed): once a frame from the program's
 * loop (app_main.c). 1 when the program should end now to be started again: the process holds --tv-restart-mib MiB or
 * more (default 3072; Windows its private commit, Linux its resident set) or has run --tv-restart-hours or more (default
 * 12), AND the link is at a quiet point (net_lobby.h app_lobby_tv_quiet: no race running or about to start; never a
 * race or its results). Back-to-back races with quick votes leave no such point: once a whole race has been watched
 * since the restart came due, any moment between two races is taken (the TV then joins the next race running). Said in the log with both reasons; the state file's last write then says `starting`. The
 * program ends with APP_TV_RESTART_EXIT, which the start script (tv-start.sh) takes as "start again now, no pause".
 * 0 otherwise (and always for a start that is not the TV's) */
#define APP_TV_RESTART_EXIT 75
int app_tv_restart_now(void);

#ifdef __cplusplus
}
#endif
