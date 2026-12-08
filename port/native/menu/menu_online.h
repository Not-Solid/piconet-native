/* menu_online.h: the online screens' data (README.md "Online: Join, the lobby and chat"), between the program's lobby
 * link (port/native/net, net_lobby.h: the lobby session on the frame thread, the server's status from GET /api/status)
 * and the menu's pages (menu_online.c: Online, Quick Play, the lobby, the chat sidebar). Plain C with fixed-width types
 * only: the link is C++ and, on Windows, of another calling convention and integer widths than the menu's units, so
 * nothing here is a long or a pointer the two sides would read differently. The program fills a view each frame and
 * passes the player's acts back (menu_online_get / menu_online_act, set by app_menu.c).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_ONLINE_H
#define MENU_ONLINE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define MO_LOBBIES 8          /* Quick Play lobbies listed (the server's status: its order) */
#define MO_PLAYERS 60         /* a lobby's members (Online.Protocol: 30 seats, members up to twice that) */
#define MO_TEXT 64

/* a picture beside a player or racer (net/README.md "The lobby screens' last facts", Avatars): its state. SHOWN: the
 * key (mo_player.avatar, mo_racer.avatar) draws as an emblem key does (mo_emblem_image, menu_social.h: the same 64 x 64
 * picture, the same images). Every other state's key is 0: NONE the player chose no avatar (or the server sends none),
 * WAITING the picture is on its way (the disk cache, then the server: asked once a name), HIDDEN the player hides that
 * player's emblems (Social's HIDE EMBLEMS, a REPORT: by their tag) or Options' "Show other players' emblems" is off */
enum { MO_AVATAR_NONE, MO_AVATAR_WAITING, MO_AVATAR_HIDDEN, MO_AVATAR_SHOWN };

/* a racer of a Quick Play lobby as the server's status lists it (LobbyView.players, a RacerView), for faces: its order */
#define MO_LOBBY_RACERS 30
typedef struct mo_racer {
    char name[48];
    char tag[8];                  /* "" none said */
    uint32_t avatar;              /* its avatar's key (MO_AVATAR_SHOWN only; else 0) */
    int32_t avatar_state;         /* MO_AVATAR_* */
    int32_t me;                   /* the player themself (their name and tag) */
    int32_t cpu_machine;          /* a CPU racer of the lobby's race (RaceView.cpuMachines): its machine, the page names
                                     it by its pilot (name ""); -1 a player */
} mo_racer;

/* a race's rules as one line a page draws (net/custom_rules.h Lines: the vote's card, the lobby's RULES, the Quick Play
 * hero alike): label and value, no sentence ("Stats" "GX Unleashed", "Mode" "Knockout", "Laps" "5", "Racers" "30",
 * "CPU racers" "Vote", then only what is not Quick Play's: "Mines respawn" "Off", "Boost from the start" "On") */
#define MO_RULE_LINES 12
typedef struct mo_rule_line {
    char label[32];
    char value[64];
    int32_t moved;                /* its value is not Quick Play's own (the server's `moved`) */
} mo_rule_line;

/* a lobby's stage, as the launcher's StatusText.Stage words it */
enum { MO_GATHERING, MO_STARTING, MO_CHOOSING, MO_RACING };

/* a Quick Play lobby as the server's status lists it (Online.Protocol LobbyView, with its race's RaceView) */
typedef struct mo_lobby {
    char id[48];
    int32_t players, capacity;    /* members (racers and joiners), its seats */
    int32_t racing;               /* racers of its race now (LobbyView.racing) */
    int32_t stage;                /* MO_* */
    int32_t course;               /* its race's course (the game's number; -1: none known) */
    int32_t lap, laps;            /* the leader's lap (1 first; 0: none reported) and the race's laps */
    int32_t joinable;             /* of this program's release line (a lobby of another line cannot be joined) */
    char course_name[MO_TEXT];    /* the race's course as the server names it ("Port Town: Aero Dive"; "" none) */
    char line[16];                /* its release line ("" the same as ours) */
    /* ---- the Quick Play page (menu_quick.c; native/lobby-qp): facts the client has or works out today ---- */
    int32_t number;               /* its number for its life: the server's, else this game's own (net/lobby_numbers.h) */
    char leader[48];              /* its race's leader by live places, a CPU "CPU" ("" no live data) */
    int32_t leader_machine;       /* ... a CPU leader's machine (RaceView.cpuMachines; -1 a player, or not said) */
    int32_t leader_ms;            /* ... the leader's race time (-1 none) */
    int32_t knocked;              /* racers knocked out of its race (-1 no live data) */
    char region[32];              /* its race's relay region in words, or the server's code ("" none: not racing) */
    /* ... and from the status's timing and mode facts (a server from before sends none: these stay blank) */
    int32_t when_ms;              /* YOU RACE IN: ms left now (-1 none: no source for a number) */
    int32_t when_kind;            /* MO_WHEN_AT_MOST (the server's clocks: an upper bound), MO_WHEN_ABOUT (live laps) */
    int32_t starts_at;            /* waiting on its start vote: "Starts at n racers" (0 none) */
    int32_t vote_ms;              /* its course vote's time left (-1 none known; -2 no vote now: none, or past it) */
    int32_t choose_ms;            /* its machine choice's time left (-1 none known, or none now) */
    char mode[32];                /* its race's mode ("Overdrive"; "" none) */
    char badge[24];               /* ... the mode's badge ("OVERDRIVE"; "" none) */
    char pack[40];                /* ... its stat pack's name ("" none) */
    /* ---- the lobby screens' last facts (net/README.md; native/lobby-facts): -1 / "" / 0 when the server sends none */
    int32_t ping_ms;              /* PING / the hero's RELAY line: this game's round trip to the relay its race or match
                                     is on (LobbyView.relay), whole ms (-1 none: no relay named yet, not measured yet,
                                     no answer). Measured only while an Online page shows and the player is in no lobby */
    int32_t race_ends_ms;         /* its race's end, the server's estimate aged to now (RaceView.endsInMs: 0 nobody
                                     still racing; -1 not said: not honestly known, or a server from before) */
    int32_t nracer;               /* its racers in the status, racer[0 .. nracer-1] (LobbyView.players, then its race's
                                     CPUs) */
    mo_racer racer[MO_LOBBY_RACERS];
    /* ---- its race's progress as its mode says it (RaceView.progress, the server's from the live report; quick-b3):
     * MO_PROGRESS_LAPS (the leader's lap of the laps, lap and laps above) when the server says none, a kind this game
     * does not know, or a server from before ---- */
    int32_t progress;             /* MO_PROGRESS_* */
    int32_t left_ms, length_ms;   /* TIME: the mode's clock's time left, aged to now, and its length */
    int32_t left, out;            /* PLAYERS: its racers still in, and out */
    char score_leader[48];        /* SCORE: the racer the mode places first ("" a CPU: score_machine) */
    int32_t score_machine;        /* ... a CPU's machine (-1 a player) */
    float score;                  /* ... their score */
    int32_t score_metres;         /* ... in metres (else points) */
    char score_label[24];         /* ... the points' label ("POINTS"; "" none said) */
} mo_lobby;
enum { MO_WHEN_AT_MOST = 1, MO_WHEN_ABOUT = 2 };
enum { MO_PROGRESS_LAPS, MO_PROGRESS_TIME, MO_PROGRESS_PLAYERS, MO_PROGRESS_SCORE };

/* a member of the player's lobby (Online.Protocol PlayerInfo), with the race's live place when it races */
typedef struct mo_player {
    char id[48];
    char name[48];
    char tag[8];                  /* the player's #XXXX (shown only under the pointer) */
    char mark[24];                /* the row's generic tag slot (owner, 2026-11-15: "build the ability to show this ...
                                     and then not use it"): where a player is from, or another mark later; "" none */
    int32_t me;                   /* the player themself */
    int32_t next_race;            /* races the next race (NEXT RACE): joined since its match started, or not racing */
    int32_t racing;               /* races the race now */
    int32_t seat;                 /* its seat in the race (-1: none) */
    int32_t place;                /* its live place (1 first; 0: none reported) */
    int32_t out;                  /* knocked out of the race */
    int32_t ping;                 /* ms (-1: none) */
    uint32_t rgb;                 /* its paint, 0xRRGGBB00 */
    uint32_t emblem;              /* its emblem's key for menu_online_emblem (0: none known: the protocol carries the
                                     others' only in a match's seats, so a joiner shows none until it has raced) */
    int32_t doing;                /* what they are doing (MO_DOING_*; Social's line). The protocol says none of it yet:
                                     0 (MO_DOING_UNSAID) and the line is worded from racing / next_race / place */
    int32_t lap;                  /* their own lap in the race (1 first; 0: not said) */
    /* a custom lobby's (LobbyViewModel.ShowSeats, its SeatRow): 0 in a Quick Play lobby */
    int32_t host;                 /* the lobby's host (the HOST mark beside the name) */
    int32_t kickable;             /* the player is the host and this is another member: the host's Remove (MO_ACT_KICK) */
    int32_t team;                 /* its team for the next race, 0 first (-1: none; "No team") */
    int32_t team_changes;         /* the team is a button (MO_ACT_NEXT_TEAM): the lobby gathers and the player is the
                                     host or this member; else shown only (and only when menu_online_view.teams > 0) */
    char team_word[16];           /* "Team 1" (ModeTeams.Word), "No team" */
    int32_t emblems_hidden;       /* this player hides their emblems (Social's HIDE EMBLEMS, or a REPORT): `emblem` is 0
                                     and their machine wears none in this game (net/README.md "Emblems: hide, report") */
    uint32_t avatar;              /* their avatar's key (PlayerInfo.avatar; MO_AVATAR_SHOWN only, else 0) */
    int32_t avatar_state;         /* MO_AVATAR_* (the player's own: NONE or WAITING or SHOWN, never HIDDEN) */
    /* the machine choice's pips (REPORT N2; PlayerInfo.chosen, the server's lobby.Chosen): a member's own row only
     * (0 on a race's seat rows) */
    int32_t chosen;               /* sent their machine in the open choice (the server clears it when a choice begins,
                                     at the race's start and when the lobby forms again: 1 only while choosing) */
    int32_t in_match;             /* races the match being set up (the vote or the machine choice: the lobby starting or
                                     choosing, not racing a race still, not watching, not PlayerInfo.nextRace): one pip
                                     each; its chosen fills it */
} mo_player;

/* what a player is doing, for Social's line (README.md "Social"): the server would say it (none of it yet) */
enum { MO_DOING_UNSAID, MO_DOING_MENUS, MO_DOING_LOBBY, MO_DOING_RACING, MO_DOING_WATCHING, MO_DOING_GARAGE,
       MO_DOING_SOLO, MO_DOING_REPLAYS };

/* one option of the course vote (Online.Protocol CourseVote's options, its VoteCard; the launcher's CourseOption) */
#define MO_OPTIONS 12            /* the vote's cards at most (Quick Play: eleven and Random; menu_vote.c's two rows of six) */
#define MO_MACHINES 48
typedef struct mo_option {
    int32_t course;               /* the game's number; -1 Random course (until the draw names the course it drew) */
    int32_t laps;                 /* the card's laps (0 unlimited); -1 none shown (no card, Random before the draw) */
    int32_t votes;                /* the votes as they stand (CourseVotes; the result's once drawn) */
    char venue[32];               /* "Lightning", "Story"; "" for Random */
    char track[48];               /* "Half Pipe"; "Any venue" for Random */
    char badge[24];               /* a spicy card's badge ("KNOCKOUT"); "" a normal card */
    char about[160];              /* a spicy card's line of what it changes; "" none */
    int32_t nrules;
    char rules[8][48];            /* the rules its mode's setup words change, a line each (VoteCard.rules, the
                                     protocol's ModeRuleLines: "Mines respawn Off", "CPU racers Always"): a card's back */
    /* ---- the lobby page C and the vote D2 (menu_lobby.c, menu_vote.c) */
    char mode[32];                /* the card's mode name as the server names it (VoteCard.mode; "" none sent) */
    /* ---- the lobby screens' last facts: the card's rules as lines (VoteCard.terms, pack, moved; mo_rule_line) */
    int32_t quick_play;           /* 1 the card races Quick Play's rules (nothing moved), 0 it does not, -1 not known (a
                                     server from before, or none to compare with) */
    int32_t nline;
    mo_rule_line line[MO_RULE_LINES];   /* the essentials always (those the card says), then what moved */
} mo_option;

typedef struct menu_online_view {
    int32_t server;               /* 0 no server set, 1 connecting, 2 connected */
    char server_name[MO_TEXT];
    /* the server's status (GET /api/status, asked while menu_online_act(MO_ACT_WATCH, 1)) */
    int32_t status_ok;            /* an answer came (the lists below are it) */
    int32_t status_failed;        /* the last ask got no answer */
    int32_t nlobby;
    mo_lobby lobby[MO_LOBBIES];
    /* the player's own lobby */
    int32_t joining;              /* a join or the queue asked, no lobby yet */
    int32_t in_lobby;
    int32_t can_watch;            /* the lobby's race runs and the player is not in it: WATCH RACE is offered (MO_ACT_WATCH_RACE) */
    int32_t watch_race;           /* 0 the menu's race; 1 WATCH RACE asked (the watch on its way); 2 the lobby's race watched */
    int32_t can_rejoin;           /* the race the player's game left while they raced it still runs: REJOIN takes them
                                     back into it, their own seat (MO_ACT_REJOIN; the launcher's Rejoin button) */
    int32_t race_done;            /* (render1-vk169, flow-map.md finding 7) the lobby's running race is one this game ran and
                                     is done with (finished or out, its results left: no start held, none running): the
                                     server's row may still say racing until the race closes; the page is the player's */
    int32_t rejoin_offer;         /* in no lobby: a race of the player's that the program before this one raced when it
                                     ended still runs (the server's offer): QUICK PLAY goes to its lobby (MO_ACT_QUEUE:
                                     the server puts the player there), where can_rejoin offers it */
    char lobby_id[48];
    int32_t lobby_number;         /* its number (as mo_lobby.number), from the moment its id is known (0: none) */
    /* Piconet TV (the server's broadcast, net README "Piconet TV"): where the server's Quick Play races are shown (the
     * welcome's broadcast, "twitch.tv/NAME"; "": the server names none), and the stream watches the player's lobby now
     * (its state's broadcast; a Quick Play lobby only, never a custom one) */
    char broadcast_channel[48];
    int32_t broadcast_live;
    int32_t stage;                /* MO_* */
    int32_t course;               /* the race's course (-1: none) */
    int32_t laps, lap;            /* the race's laps and the leader's lap (0: none reported) */
    char course_name[MO_TEXT];    /* "Port Town: Aero Dive" ("" none known) */
    int32_t starts_in_ms;         /* the next race's start (-1: not known) */
    int32_t start_votes, voting_minimum, voting_open;   /* start_votes: the server's count with the player's own READY
                                                           as ticked now, counted once (net_lobby.cpp StartVotesShown) */
    int32_t my_vote;              /* the player's start vote: 1 yes, 0 none */
    int32_t capacity;
    int32_t nplayer;
    mo_player player[MO_PLAYERS];
    int32_t racing_count, kos;    /* RACING n, and n KO */
    /* the course vote (CourseVote, its counts CourseVotes, its result CourseChosen), kept from the vote to the race */
    int32_t vote;                 /* 1: this match's vote is known */
    char vote_match[24];
    int32_t nopt;
    mo_option opt[MO_OPTIONS];
    int32_t vote_ms;              /* ms left of the vote (0 over) */
    int32_t vote_mine;            /* the option the player voted (-1 none) */
    int32_t voted, voters;        /* who has voted (CourseVotes.voted), of the members who race */
    int32_t drawn;                /* the option drawn (CourseChosen.winner; -1 not yet): opt[] then holds the result's
                                     votes, and the drawn option the course and card it drew */
    /* the CPU vote (the lobby's cpu-fill is the vote: the launcher's "CPU racers" Yes / No and "n of m") */
    int32_t cpu_vote;             /* 1 while the lobby gathers and votes on CPUs */
    int32_t cpu_votes, cpu_needed;
    int32_t my_cpu;               /* the player's CPU vote: 1 yes */
    /* the machine choice (ChooseMachine): the machine raced, sent with MachineChoice as the launcher does */
    int32_t choice;               /* 1 while the player's choice is open */
    char choice_match[24];
    int32_t choice_ms;            /* ms left */
    int32_t choice_course;        /* the course drawn */
    int32_t nmachine;
    int32_t machine[MO_MACHINES]; /* the machines racers may take */
    int32_t choice_start;         /* the machine the choice starts on (the Garage's, where the server allows it) */
    int32_t choice_sent;          /* the machine sent (-1: none yet, the player is not ready) */
    int32_t choice_custom;        /* the Garage's machine is a custom build (raced only on its own machine) */
    int32_t mode_sets;            /* the race's mode sets the machine */
    char pack[64];                /* the lobby's stat pack as shown, with its version ("GX Unleashed v5"; "" the original
                                   * stats): a card's back */
    char refused[MO_TEXT];        /* why the lobby asked for did not take the player ("" none) */
    char status[96];              /* the session's status words (the log's) */
    /* chat: lines received so far on each channel (0 the lobby's, 1 global), for menu_online_chat */
    uint32_t chat_count[2];
    int32_t chat_refused;         /* bumped each time a line was refused by the server's filter */
    char chat_note[MO_TEXT];      /* why the last line was not sent ("" none) */

    /* ---- custom lobbies (README.md "Custom lobbies"; the launcher's Play > Custom lobbies, its browser, its create
     * face and a custom lobby's bar on the lobby page). Every text here is worded on the link's side, as the launcher
     * words it (custom_rules.h): the menu draws them and words nothing itself. */
    char custom_line[MO_TEXT];    /* the Online page's CUSTOM LOBBIES value: the last list's count ("3 lobbies",
                                     "1 lobby", "No lobbies"); "" before any list came on this link (the list is sent
                                     only while browsing: MO_ACT_BROWSE; the page then says "Find or make a lobby") */
    /* the browser (CustomLobbiesViewModel): its rows by menu_online_custom_lobby(0 .. ncustom-1) */
    int32_t browsing;             /* MO_ACT_BROWSE is on: the server sends the list and its changes */
    int32_t ncustom;              /* the lobbies listed (the server's order) */
    int32_t custom_empty;         /* the list came and is empty: the page says "No lobbies" */
    char custom_status[32];       /* "Connecting" (no welcome yet), "No server", "" */
    char custom_notice[MO_TEXT];  /* the one line: a refusal ("Wrong password", "Lobby full", "Lobby name not taken"
                                     ...) or why the player left the last lobby ("Removed from the lobby by the host",
                                     "Lobby closed"); "" none. Cleared by a create or a join */
    int32_t awaiting;             /* a create or a join is on its way (the lobby page once it is taken: in_lobby) */
    int32_t official_modes;       /* the server's official modes (0: it has none: a create offers no mode row) */
    /* the editor (LobbyRulesEditor): the create face (MO_ACT_EDITOR_NEW) or the host's Edit rules
     * (MO_ACT_EDITOR_EDIT); its rows by menu_online_rule(MO_RULES_EDITOR, 0 .. editor_rows-1) */
    int32_t editor;               /* MO_EDITOR_* (MO_EDITOR_NONE: closed) */
    int32_t editor_rows;
    int32_t editor_picking;       /* the fixed course's picker shows in the rules' place (the course row's courses[]) */
    int32_t editor_picking_row;   /* ... the course row's index */
    int32_t editor_name_valid;    /* the name is a lobby's name (1..32 characters once trimmed): CREATE / Save take it */
    char editor_summary[256];     /* what differs from Quick Play's, in one line ("" none), as a joiner will read it */
    char editor_mode[48];         /* the chosen mode's name ("" none) */
    char editor_about[160];       /* ... its about line */
    char editor_mode_file[104];   /* the host's own mode file is the choice (GameModeRule.FileChosen): the file's name
                                     as MO_ACT_RULE_MODE_FILE's path ended ("" an official mode, or the lobby's own as
                                     the server holds it) */
    int32_t editor_mode_served;   /* the lobby's own mode as the server holds it is the choice (GameModeRule.ServedChosen) */
    int32_t editor_mode_reading;  /* the host's own mode file sent (MO_ACT_RULE_MODE_FILE) is being read and compiled on the
                                     link's thread: the editor's mode as it was until it is taken (or refused: the note) */
    char editor_mode_note[160];   /* why the mode asked for is not the lobby's, in the link's words ("" none): the file
                                     refused before anything is sent (HostModeFile's: too big, cannot be read, "Not a
                                     mode: line 5: ..."), or the server's refusal of a create or a save when it is the
                                     mode's (its file, its api level, too many lobbies of host modes); shown on the
                                     mode's row, taken down by the next choice of a mode */
    /* in a custom lobby (in_lobby and custom): LobbyViewModel.Custom's bar */
    int32_t custom;               /* the player's lobby is a custom lobby */
    char custom_name[104];        /* its name (32 characters at most, UTF-8) */
    int32_t custom_locked;        /* it has a password: the lock beside its name */
    char host_name[48];           /* the host's name (beside the HOST mark) */
    int32_t is_host;              /* the player is its host */
    int32_t host_can_edit;        /* HostCanEdit: the host, the lobby gathering: Edit rules and START RACE */
    char rules_summary[256];      /* the rules that differ from Quick Play's in one line; "Quick Play rules" when none */
    int32_t rules_rows;           /* All rules: menu_online_rule(MO_RULES_LOBBY, 0 .. rules_rows-1), value rows */
    char lobby_notice[MO_TEXT];   /* the lobby's last refusal ("Only the host can do that", "Rules change only while
                                     the lobby waits", ...; "" none): the notice's place on the lobby page */
    int32_t teams;                /* the next race's teams (the mode's "teams"; 0 none: no team column) */
    int32_t cpu_fill;             /* how the empty seats fill (LobbyViewModel.CpuFill): MO_CPU_* (cpu_vote above is
                                     1 only for MO_CPU_VOTE); empty seats say "CPU" unless MO_CPU_NEVER */
    /* emblems: hide and report (net/README.md "Emblems: hide, report") */
    int32_t emblem_notes;         /* bumped at each new emblem_note */
    char emblem_note[MO_TEXT];    /* the last report's answer, one short line ("Reported", "Not sent: too many
                                     reports" ...); "" none */

    /* ---- what the player is told (README.md "Told"; menu_told.c draws it): why a race or a visit ended or changed
     * without the player's doing, in the launcher's words ("Desync detected", "Connection too slow for this race ·
     * watching", "Servers at capacity", "Lost the connection to the server", a retired server's own words). One line
     * at a time, kept until the player acts (the queue, a join, a create, a leave) or their next race starts: no later
     * lobby state takes it away (the launcher's requeue words were replaced by the next state before anyone saw them) */
    char told[640];               /* "" none */
    uint32_t told_id;             /* bumped by each new line (the same words while they stand: the same line) */
    int32_t told_ms;              /* how long ago it came */
    int32_t told_race;            /* it came during the online race that runs now: said over the race too */
    int32_t told_home;            /* it ended the player's lobby or queue (sent home, the link lost, a server's last
                                     word): the lobby's page goes back to Quick Play, where it stays said */

    /* ---- the server's notices (README.md "Notices"; the launcher's NoticesViewModel, menu_told.c draws them). Info:
     * a chat line only (chat_count, mo_chat_line.notice). Notice: also the banner for 10 s. Warning: the banner until
     * the player closes it (MO_ACT_NOTICE_DISMISS), and the window flashes. Urgent: also a tone. A notice of the last
     * hour sent again at a welcome (replayed): the newest warning or urgent one not closed is the banner, with no
     * flash and no tone */
    char banner[832];             /* the banner's text ("" none) */
    int32_t banner_tier;          /* MO_TIER_* */
    uint32_t banner_id;           /* bumped by each banner shown */
    int32_t banner_ms;            /* how long it has shown */
    int32_t banner_stays;         /* until closed (warning, urgent) */
    uint32_t notice_flash;        /* bumped by each notice that flashes the window (warning, urgent; not replayed) */
    uint32_t notice_tone;         /* bumped by each that sounds (urgent; not replayed) */
    /* the server's message of the day (GET /api/status's motd, while it stands): the Online page shows it */
    char motd[832];               /* "" none */
    int32_t motd_tier;
    /* ---- the Quick Play page (menu_quick.c; native/lobby-qp) ---- */
    int32_t nlobby_all;           /* Quick Play lobbies in the status, past the MO_LOBBIES listed */
    int32_t racing_all;           /* their racers racing now, summed (LobbyView.racing) */

    /* ---- the lobby page C and the vote D2 (menu_lobby.c, menu_vote.c): live data the page shows, "" / -1 when the
     * link has none (the page leaves the place blank) */
    char leader_name[48];         /* the race's leader's name (live place 1; "" none known) */
    int32_t leader_ms;            /* ... its race time so far (-1 none known) */
    int32_t cpu_any;              /* 1: cpu_votes / cpu_needed below hold the CPU vote in any stage (cpu_vote only while
                                     gathering) */
    int32_t cpu_votes_now, cpu_needed_now;

    /* ---- the lobby screens' last facts (net/README.md; native/lobby-facts) */
    /* Quick Play's rules (LobbyList.quickPlay, sent after the welcome and when they change): the Quick Play page's hero
     * RULES line and a Quick Play lobby's RULES row; nothing has moved by definition: the essentials only */
    int32_t qp_rules;             /* 1 known (else qp_nline is 0) */
    int32_t qp_nline;
    mo_rule_line qp_line[MO_RULE_LINES];
    /* the player's own Quick Play lobby as the status lists it: NEXT RACE's figure, as
     * mo_lobby.when_ms / when_kind are worked out; -1 / 0 none */
    int32_t next_ms, next_kind;
    int32_t race_ends_ms;         /* ... its race's end (mo_lobby.race_ends_ms) */
    int32_t avatars;              /* the server shows avatars (its welcome's `avatars`): menu_online_avatar_set reaches
                                     the others */
    int32_t choice_total_ms;      /* the machine choice's whole length (ChooseMachine.durationMs) while `choice` is 1,
                                     for a ring that drains with choice_ms; 0 none */
    /* a refused Quick Play join or queue (REPORT B9), as data beside `refused`'s words: the kind (MO_REFUSED_*) of the
     * standing refusal (none once a new join, the queue or a lobby comes: `refused` is cleared with it), and a count
     * bumped at each refusal (never lowered, across links too: a page waiting on its join sees it change) */
    int32_t refused_kind;
    int32_t refused_count;
} menu_online_view;
/* menu_online_view.refused_kind: the server's code (lobby_full; no_such_lobby: the lobby went, or is no lobby of this
 * game's line or build; any other: lobby_closed, machine_not_allowed, stat_pack_refused) */
enum { MO_REFUSED_NONE = 0, MO_REFUSED_FULL = 1, MO_REFUSED_GONE = 2, MO_REFUSED_OTHER = 3 };

/* a notice's tier (Online.Protocol Notices.Levels; Launcher.Core NoticeLevel) */
enum { MO_TIER_INFO, MO_TIER_NOTICE, MO_TIER_WARNING, MO_TIER_URGENT };

/* menu_online_view.editor */
enum { MO_EDITOR_NONE, MO_EDITOR_CREATE, MO_EDITOR_EDIT };
/* menu_online_view.cpu_fill (Online.Protocol CpuFillMode) */
enum { MO_CPU_VOTE, MO_CPU_ALWAYS, MO_CPU_NEVER };

/* a custom lobby as the browser lists it (CustomLobbiesViewModel.Row) */
typedef struct mo_custom_lobby {
    char id[48];
    char name[104];
    char host[48];                /* its host's name */
    char count[16];               /* "4/30": its members of its room */
    int32_t locked;               /* a password: asked before the join (MO_ACT_CUSTOM_JOIN with it) */
    char stage[16];               /* the launcher's words ("Waiting", "Starting", "Racing"): the log's only; a screen draws
                                     the record's (menu_lobby_words.h lw_custom, from `phase`) */
    int32_t phase;                /* its stage: MO_* */
    int32_t racing;
    char rules[256];              /* the rules that differ from Quick Play's in one line ("" none) */
} mo_custom_lobby;

/* A row of a rules list (menu_online_rule): the editor's (RuleRows.cs, a setting row each: menu_setrow.h draws it)
 * or All rules' (value rows only). Rows come in groups, in order: a row whose `heading` is not "" starts a group.
 *   MO_ROW_VALUE    a rule in words: label, value, marked (it differs from Quick Play's: drawn marked), note (a mode's
 *                   about line under its row). Not changed (the create face's "Settings None" is one).
 *   MO_ROW_TEXT     a text field (the name, the password: secret, its value the dots): MO_ACT_RULE_TEXT sets it
 *                   whole; most its length (UTF-16 units), hint its empty words ("Lobby name", "None")
 *   MO_ROW_SWITCH   Off / On (msr MSR_SWITCH)
 *   MO_ROW_CHOICE   named values (names[0..count-1], chosen; msr MSR_CHOICE: segments when 2 to 6)
 *   MO_ROW_MODE     the mode among the server's official ones (a choice: names, chosen; note its about line):
 *                   another mode brings its own settings, so the rows after it change
 *   MO_ROW_STEPPER  a number minimum..maximum by step, unit after it (msr MSR_STEPPER). With a name (`named` not
 *                   ""): the number or that name ("Unlimited" laps, "Off", "By course"), is_named says which. The name
 *                   stands past an end: Laps' Unlimited below the least, a mode's optional value above the most (as
 *                   the mode keeps it: its value past the top). A step past that end goes to the name, back from it
 *                   to that end's number.
 *   MO_ROW_RANGE    low..high within minimum..maximum (msr MSR_RANGE: the machine setting's range)
 *   MO_ROW_COURSE   how the course is picked: Vote / Random / Fixed (names, chosen) and, Fixed, the course
 *                   (`course`, its name in value). Choosing Fixed opens the picker (menu_online_view.editor_picking):
 *                   the courses offered are courses[0..ncourse-1]; MO_ACT_RULE_COURSE picks one (and closes it);
 *                   MO_ACT_RULE_PICKER opens or closes it.
 * first / last: the value is at its range's first / last place (the arrow dimmed). */
#define MO_STEP_PREV (-2)   /* MO_ACT_RULE_STEP's STEP: the one before, round to the last (A's mirror) */
enum { MO_RULES_EDITOR, MO_RULES_LOBBY };
enum { MO_ROW_VALUE, MO_ROW_TEXT, MO_ROW_SWITCH, MO_ROW_CHOICE, MO_ROW_MODE, MO_ROW_STEPPER, MO_ROW_RANGE,
       MO_ROW_COURSE };
#define MO_ROW_NAMES 8
#define MO_ROW_COURSES 48
typedef struct mo_rule_row {
    int32_t kind;                 /* MO_ROW_* */
    char heading[48];             /* its group's heading when it starts a group ("" none, or not the first row) */
    int32_t group_start;          /* the row starts a group (a group may have no heading) */
    int32_t panel;                /* the editor's panel: 0 the mode (the create face's mode list), 1 the name and the
                                     mode's settings (CreateGroups / LobbyGroups), 2 the lobby's own settings beside
                                     them (RuleGroups); All rules': 0 the first group's panel, 1 the rest's */
    int32_t later;                /* the group follows another in its panel (RuleGroup.Later: a gap, not a new panel) */
    char label[48];
    char value[104];              /* the value in words, as the row shows it ("30 s", "On", "Vote", "80 - 100",
                                     "Mute City: Sonic Oval", a text's text or a secret's dots) */
    char note[160];               /* a line under it ("" none) */
    int32_t marked;               /* VALUE: differs from Quick Play's */
    char text[264];               /* TEXT: its text (a secret's too, to edit it) */
    char hint[32];
    int32_t most, secret;
    int32_t on;                   /* SWITCH */
    int32_t count, chosen;        /* CHOICE, MODE, COURSE: the names, the chosen one */
    char names[MO_ROW_NAMES][32];
    int32_t minimum, maximum, step, number;   /* STEPPER (number: the value), RANGE (minimum, maximum) */
    char unit[8];                 /* STEPPER: "s", "ms", "%" ("" none) */
    char named[24];               /* STEPPER: its name ("" none) */
    int32_t is_named;
    int32_t low, high;            /* RANGE */
    int32_t first, last;          /* at its first / last place */
    int32_t course;               /* COURSE: the fixed course (the game's number) */
    int32_t ncourse;
    int32_t courses[MO_ROW_COURSES];   /* COURSE: the courses the picker offers (the mode's, else every course) */
    char key[40];                 /* the editor's rows: the row's stable name (custom_rules.h RowId: "name", "password",
                                     "locked", "mode", "param3", "pack_file", "no_settings", a host rule's name), for the
                                     driver's tree; "" elsewhere */
} mo_rule_row;

/* a line of chat (menu_online_chat) */
typedef struct mo_chat_line {
    char name[48];
    char text[1024];
    int32_t own;                  /* the player's own line */
    int32_t notice;               /* the server's notice */
    char id[48];                  /* the sender's player id ("" not known): the chat box's mute is by id */
    uint32_t order;               /* its arrival among both channels' lines (0 not known): the chat box's one log */
} mo_chat_line;

/* the player's acts */
enum {
    MO_ACT_WATCH,                 /* arg "1"/"0": the Online pages show (the server's status is asked every 5 s) */
    MO_ACT_QUEUE,                 /* ANY LOBBY: Quick Play's queue picks the lobby (EnterQuickPlay) */
    MO_ACT_JOIN,                  /* arg: a Quick Play lobby's id (JoinLobby) */
    MO_ACT_LEAVE,                 /* out of the lobby (LeaveQuickPlay) */
    MO_ACT_CHAT_LOBBY,            /* arg: a line for the lobby */
    MO_ACT_CHAT_GLOBAL,           /* arg: a line for everyone */
    MO_ACT_READY,                 /* arg "1"/"0": the start vote (READY) */
    MO_ACT_RACER,                 /* the Garage was left back to the lobby: the racer kept (settings.json "racer") is the
                                     one the server is told of at the next machine choice (at once while it is open) */
    MO_ACT_VOTE,                  /* arg: the course vote's option ("0".."5": VoteCourse; it can change until the end) */
    MO_ACT_CPU,                   /* arg "1"/"0": the CPU vote (VoteCpuFill), sent while the lobby gathers */
    MO_ACT_MACHINE,               /* arg: the machine raced ("0".."40": MachineChoice, the launcher's Ready) */
    MO_ACT_RACER_KEPT,            /* the Garage kept the racer in the player's settings (anywhere in the menu): the link's
                                     copy of it follows; no machine choice is made with it (MO_ACT_RACER's does) */
    /* custom lobbies (MO_ACT_LEAVE in a custom lobby: out of it, back to the browser, the link kept: LeaveLobby) */
    MO_ACT_BROWSE,                /* arg "1"/"0": the browser shows (BrowseLobbies): on while a custom lobbies page shows */
    MO_ACT_CUSTOM_JOIN,           /* arg "ID" or "ID PASSWORD" (the rest after the first space): JoinLobby */
    MO_ACT_EDITOR_NEW,            /* the create face: a new lobby's editor on the server's first official mode, the
                                     name "ANA's lobby" */
    MO_ACT_EDITOR_EDIT,           /* the host's Edit rules: the editor on the lobby's rules (the host, gathering) */
    MO_ACT_EDITOR_CANCEL,         /* the editor closed, nothing sent (the create face's Back, Edit rules' Cancel) */
    MO_ACT_CREATE,                /* CREATE: the lobby made from the create face (a name not valid: the notice says so) */
    MO_ACT_SAVE,                  /* Save: the host's rules sent (LobbyViewModel.SaveRulesAsync: the name when changed
                                     and valid, a new password, the lock off clears it); the editor closes */
    MO_ACT_RULE_STEP,             /* arg "ROW END STEP": an editor row stepped as msr_source's step (STEP -1 / +1, 0 its
                                     A: a switch flips, a choice or stepper the next, round to the first; MO_STEP_PREV
                                     A's mirror, the one before, round to the last: a stepper's fresh Left at its first,
                                     menu_setrow.h MSR_DO_PREV); END a range's end (0 low, 1 high), else 0 */
    MO_ACT_RULE_SET,              /* arg "ROW END VALUE": an editor row set (a choice's index, a number, a switch 0/1, a
                                     range's end; a stepper's name: VALUE -1, Laps' Unlimited: 0) */
    MO_ACT_RULE_TEXT,             /* arg "ROW TEXT" (the rest after the first space): a text row's new words */
    MO_ACT_RULE_COURSE,           /* arg "ROW COURSE": the fixed course picked (one of the row's courses[]) */
    MO_ACT_RULE_PICKER,           /* arg "ROW 1"/"ROW 0": the fixed course's picker opened (the course's name pressed) or
                                     closed (Done: the course as it is) */
    MO_ACT_START_RACE,            /* START RACE (the host, gathering): StartLobbyRace */
    MO_ACT_KICK,                  /* arg: a member's id (the host's Remove): KickPlayer */
    MO_ACT_NEXT_TEAM,             /* arg: a member's id: its team the next, past the last none (LobbyViewModel.NextTeam) */
    MO_ACT_EMBLEMS_HIDE,          /* arg "ID 1"/"ID 0": that player's emblems hidden in this game, or shown again (kept
                                     by their tag in the hide list: net/emblem_files.h) */
    MO_ACT_EMBLEMS_REPORT,        /* arg: a player's id: their emblems reported to the server (EmblemReport) and hidden;
                                     the answer is the view's emblem_note */
    MO_ACT_NOTICE_DISMISS,        /* the banner closed by the player (NoticesViewModel.Dismiss: never that notice's again) */
    MO_ACT_REJOIN,                /* REJOIN (menu_online_view.can_rejoin): back into the race left (LobbySession::Rejoin) */
    MO_ACT_AVATAR,                /* arg: the player's avatar, "NAME" or "NAME PICTURE" (64 lowercase hex, the picture's
                                     base64) or "" none: sent by menu_online_avatar_set only (call that, not this) */
    MO_ACT_RULE_MODE_FILE,        /* arg: a .fzmode file's path (menu_mode_row.path: one of YOURS): the host's own mode,
                                     the launcher's From file... (HostModeFile.Read, GameModeRule.Take): read and
                                     compiled first, on a thread of the link's (editor_mode_reading while it is); the
                                     editor's mode when it compiles (its rows the file's parameters), else the choice
                                     stays and editor_mode_note says why */
    MO_ACT_PRESET_LOAD,           /* arg: a lobby preset's body (menu_online_preset's text): the editor's mode by its
                                     name, the mode's values by their parameters' names and the lobby's settings from
                                     it; the name and the password stay. A body that names a mode file: the page sends
                                     MO_ACT_RULE_MODE_FILE with the file's path first, then this */
    MO_ACT_WATCH_RACE,            /* arg "1"/"0": WATCH RACE, the column's switch (menu_online_view.can_watch): the lobby's
                                     running race watched, or the menu's race again (net_lobby.cpp watchWanted) */
};

/* set by the program (app_menu.c); NULL in a tool without a link: the Online pages show no server */
extern void (*menu_online_get)(menu_online_view *out);
extern int (*menu_online_chat)(int channel, uint32_t index, mo_chat_line *out);   /* 0: that line is gone (kept: the
                                                                                    last 200 a channel) */
extern void (*menu_online_act)(int act, const char *arg);
/* the browser's row i (0 .. menu_online_view.ncustom-1): 1, 0 none */
extern int (*menu_online_custom_lobby)(int i, mo_custom_lobby *out);
/* a rules list's row (MO_RULES_EDITOR: the editor's, 0 .. editor_rows-1; MO_RULES_LOBBY: All rules', 0 ..
 * rules_rows-1): 1, 0 none. Read again after each act: one change may change other rows (another mode chosen) */
extern int (*menu_online_rule)(int list, int row, mo_rule_row *out);
/* the open editor's mode, its values and the lobby's settings as a preset's body: one JSON object on one line, its
 * first members "mode" (the mode's name), "modeFile" (a host's own file's name; left out for an official mode) and
 * "modeHash" (the compiled mode's hash), then the link's own (the mode's values by parameter name, the rules that
 * differ from Quick Play's by rule name, the stat pack). Never the name, the password or the file's text. The bytes
 * written without the 0 (0: no editor, or no room: 8192 bytes always hold one). NULL: no link */
extern int (*menu_online_preset)(char *out, int bytes);
/* the picture of an emblem key (mo_player.emblem): 1 and the 64 x 64 RGB5A3 picture (8192 bytes), 0 gone */
extern int (*menu_online_emblem)(uint32_t key, uint8_t *pic);
/* Options' "Hide swear words" (the launcher's, on by default): 1 while it is on, and then `text` (UTF-8, `bytes` its
 * room; NULL: only asked) has its swear words masked in place (net/chat_mask.h); NULL: every line shown as sent */
extern int (*menu_online_mask)(char *text, int bytes);

/* The player's avatar (net/README.md "The lobby screens' last facts"): hex64 the picture's name (64 hex digits: the
 * SHA-256 of its 8192 bytes, as an emblem slot names one; upper case taken as lower) and pic those 8192 bytes (the
 * game's 64 x 64 RGB5A3 picture; copied, the caller's buffer is not kept). hex64 NULL or "" (pic then NULL): no
 * avatar. pic NULL with a name: the name declared, its picture answered only if the link has it otherwise (the
 * machine's emblems). Safe at any time, before or after the link is up (kept, and handed to the link as soon as the
 * program has set menu_online_act); the same name and bytes again do nothing. The link declares it at its hello
 * (Hello.avatar) and, while connected, tells the server of a change (the `avatar` message) only when the welcome said
 * `avatars`; the picture goes when the server asks for it (emblemsWanted -> emblemPicture), and only when its bytes
 * give its name */
void menu_online_avatar_set(const char *hex64, const uint8_t *pic);

/* the program: back from a race of the lobby, the menu on the lobby's page (as menu_show after a race from the menu) */
void menu_show_lobby(void);
/* 1 while the player is on the lobby's page (or arriving, leaving): the program keeps the demo on the lobby's course */
int menu_online_in_lobby(void);
/* the course the lobby's vote chose (CourseChosen), once the draw shown has landed on it: the program moves the demo
 * there (app_menu.c lobby_course); -1 none (no vote drawn, the draw still running, Random not yet named) */
int menu_online_drawn_course(void);
/* The one rule for the course under the lobby's menu race (render1-vk137; the owner, 2026-11-29: "Yes, once the course is
 * drawn, but before the course is drawn it could be anything"): the course the lobby holds it on, from the draw shown
 * landing (or the machine choice's course) through the player's own race; -1 at every other moment (gathering, the start
 * countdown, the vote before its draw lands, a race running without the player, back on the column after the player's
 * race): the course is the player's, the main menu's drive's D-pad and all (menu.c dc_drive_ok; app_menu.c lobby_course) */
int menu_online_lobby_course(void);
#ifdef __cplusplus
}
#endif
/* the machine choice's picker (L1), flat over the lobby (menu.c draw_online, after mo_draw_cards) */
void mo_draw_sheet(float appear, float aspect, uint32_t picture_width);

#endif
