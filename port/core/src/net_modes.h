// What the relay session's files share for the session's kinds besides a live race (playback.cpp, rejoin.cpp,
// practice_session.cpp): split from net_internal.h, which includes it at its end.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "net_internal.h"

#include <array>
#include <string>

namespace fzgx::net
{
// playback.cpp
void SpectateReplay(Guest& g, Session& s, u32 step);
void VerifyReplay(Guest& g, Session& s);
// Playback: the race's results against the recorded ones, once, where a recording takes them (frame.cpp).
void CheckResults(Guest& g, Session& s);
void ReportResultsPictures(Guest& g, const char* when);
void ReportPresentation(Guest& g, Session& s);
void PlaybackSummary(Guest& g, Session& s);
bool StartPlayback(Guest& g, const std::string& path);

// spectator_frame.cpp: the advanced spectator controls in a replay played as the race (fzgx/spectator.h): a
// displayed frame's choices into the game's cameras, after SpectateReplay; their line at the end.
void SpectatorFrame(Guest& g, Session& s, u32 step, u32 module);
void SpectatorSummary(const Session& s);
// tv_show.cpp: Piconet TV's race told to its host (fzgx/host.h TvShow), once a displayed frame of a race the TV
// watches, after the spectator's controls; nothing for a host that is not the TV (Host::TvPicture).
void TvFrame(Guest& g, Session& s, u32 step, u32 module);
// observer_frame.cpp: the observer HUD's numbers added to what the overlay is told (a displayed frame's, at `step`);
// the game's own HUD hidden behind it in every view but the game's, put back for the game's (followed_races: the
// racer followed still races) and, with the overlay told to go (racing: the local racer races again, else the race
// is over: the mask the image keeps only); its line at the end.
void ObserverFill(Guest& g, Session& s, SpectatorShow& show, const spectator::Racers& racers, u32 machines, u32 count,
                  u32 step);
void ObserverGameHud(Guest& g, Session& s, u32 module, spectator::View view, bool followed_races);
void ObserverOff(Guest& g, Session& s, u32 module, bool racing);
void ObserverSummary(const Session& s);
// The results' cameras (follow.py, the results camera's site): a spectator's game keeps its seat; the image's pick
// logged once, with the local machine's body as the game left it. Every frame, playback or not.
void ResultsCamera(Guest& g, const Session& s, u32 module);
// timeline.cpp, timeline_hits.cpp: the racer timeline. A front step's state read for events (the step just run);
// the timeline to the host when it changed; its lines at the end; an event in step order; the step's rail hits and
// hits by the one-second rule (before: each racer's flags the step before; approached: +0x4C1).
void TimelineStep(Guest& g, Session& s, u32 step);
// The set-up's colours and names read now, on the game's thread, before the front edge's own thread starts: the set-up
// asks the host (a CPU's swatch, Host::MachineSwatch), and the front's thread never calls the host's game-thread side
// (scrub_front.cpp FrontStart; the hang of 2026-11-20, scrub_front.cpp "The hand-over")
void TimelineSetup(Session& s);
void TimelineSend(Session& s);
void TimelineSummary(Session& s);
void TimelineAdd(TimelineState& t, const TimelineEvent& e);
void SetupColours(Timeline& line);  // the seats' colours and names from the race's set-up (stand-ins where none)
void TimelineHits(Guest& g, TimelineState& t, u32 machines, u32 step, const std::array<u32, 30>& before,
                  const std::array<u8, 30>& approached);

// rejoin.cpp
std::array<u8, RECORD> PadFor(const Session& s, u32 t);
void AskForTheSeatAgain(Session& s);
void SayTheRaceIsOver(Guest& g, Session& s, u32 step);
void CatchingUpOrLive(Guest& g, Session& s, u32 step);
bool CatchingUp(const Session& s, u32 step);
std::string ReplayToWrite(Session& s, const std::string& path);
void GiveTheReplayItsPlace(Session& s);
void LeaveTheCrashedReplay(Session& s);
// The game stops by no stop of its own while the player's seat still races: the seat may come back (Rejoin).
bool LeftWhileRacing(const Session& s);
// session.cpp: the step every racer's results page opens is said (and its time kept); a racer's game leaves that page
// by itself RESULTS_LEAVE after it, as with the player's A.
void SayResultsLeavable(Guest& g, Session& s);
void LeaveTheResultsInTime(Guest& g, Session& s);
// session.cpp: a racer's game passes the race's own results page (the first) by itself RESULTS_FIRST_PAGE after it
// stood, with the same A, so that every racer's page and its RESULTS_LEAVE follow; a mode's two points pages alike.
void PassTheFirstResultsPageInTime(Guest& g, Session& s);
// session.cpp: the results' clock for the menu (app_core_results_clock). SeeTheResultsClock, at the hook after the two
// above: which of their timed pages stands now (none once the page is left). ResultsClockOf: 1 while a timed page of a
// race this game raced stood at the hook within the last half second (never a spectator, a playback or a practice,
// never after the results were left), with the ms left until the A pressed for the player (0 once it was pressed) and
// the page's whole time; 0 otherwise. ResultsClock: the same of the running session. The wall clock only: nothing the
// race reads.
void SeeTheResultsClock(Guest& g, Session& s);
bool ResultsClockOf(const Session& s, std::int32_t* left_ms, std::int32_t* total_ms);
bool ResultsClock(std::int32_t* left_ms, std::int32_t* total_ms);
// rumble.cpp: whether the player's controllers may rumble (fzgx::RumbleAllowed): `s` the session (none: a plain start,
// or a race before its session), `step` the step about to run.
bool RumbleWanted(const Options& o, const Session* s, u32 step);
// practice_session.cpp: a practice's session (no relay; the pad gives each step's row); its hook before every step
// (a displayed frame's first, or a step run again); its end (the kept run's last steps to the replay).
bool StartPractice(Guest& g);
void PracticeHook(Guest& g, Session& s, bool extra);
void PracticeEnd(Session& s);
// (its player left: the kept run's final steps so far to the replay, before the recording ends: session.cpp PlayerLeaves)
void PracticeLeaves(Session& s);
bool PracticePaused();  // a practice stands at a moment (Start: its bar is up)
// practice_session.cpp: the menu's demo driven, rewound (a practice of its own over the demo, which is no session of the
// core's). DriveStart at the step the player takes the seat; DriveHook before every step while it is on (a displayed
// frame's first, with the row the host would run live: the pad's record, or "the AI drives"; or a step run again, row
// NULL; `c_stick_x` and `c_stick_y` the pad's C-stick, which the game's pad then has centred); DriveGiveBack when the seat goes back (true: the picture stands at an earlier moment, so one more frame's hook
// runs the race on from it at once; false: stop now); DriveStop drops every entry and key; DriveView the bar (mode:
// practice::Mode), the countdown's figure and the save's place on the bar.
bool DriveOn();
void DriveStart(Guest& g);
void DriveHook(Guest& g, bool extra, const u8* row, int c_stick_x, int c_stick_y);
bool DriveGiveBack();
void DriveStop();
bool DriveView(u32* first, u32* front, u32* shown, int* mode, u32* figure, u32* save);
// session.cpp: the host hands the race back to its menu (its player left it, or the core's count left it): a race
// standing for its relay (frame.cpp, its official frames not here) stops standing and leaves at its next frame, as a
// failed session does, kept for a rejoin; its hand-back's frames run on. A race whose relay answers is not touched.
// Its player left it too (PlayerLeft).
void RaceHandedBack();
// session.cpp: the host says the race's player left it (its way back to the menu asked: QUIT, LEAVE RACE, the race over,
// START off a watch): the recording ends at the next hook (PlayerLeaves), and nothing else changes.
void PlayerLeft();
// This displayed frame's step stands (frame.cpp, session.cpp StandsForTheRelay): a frame that cannot be held (the
// countdown, the results, a watcher behind live, the frame that settles the race) whose official frame is not here
// and the relay brought no new frame for STALL_AFTER. The host's step then runs no simulation and counts no step (the
// native program's sim_frame_site, as a practice's stood row but with no row), and the frame is drawn. Asked after
// the hook, for its frame.
bool FrameStands();
// (render1-vk127) Before the hook of a race the host runs unseen behind its shown game (the lobby's race behind the
// menu's: the native program's app_races_behind_unseen): its own input for the frame's step sent now (as a run-ahead
// frame's tick sends it: SendInputBeforeRunAhead, the hook's send then keeps it), what the relay sent taken, and true
// when the official frame the frame's step needs is here (or no session, a playback, past the relay's end): the hook
// then does not wait for it. False: the host gives its thread back to the shown game and asks again, so the race's
// frame waits for the relay outside the core (never holding the core's lock), as it waited inside it before.
bool RelayFrameHere(Guest& g);

}  // namespace fzgx::net
