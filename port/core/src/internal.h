// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <array>
#include <optional>
#include <string>

#include "fzgx/core.h"
#include "helpers.h"

namespace fzgx
{
Host& TheHost();
// The host from any thread, the rollback worker's included (its memory's Log and PageHash, the two host calls W's
// allowlist has: study section 17). TheHost() on W's thread is off limits (rollback_worker::OffLimits).
Host& TheHostAnyThread();
const Options& TheOptions();

// boot.cpp, apart from IsNative, Patches and ApplyPatches (files_bundle.cpp) and StartReplay (replay.cpp). What the file readers give each other and boot.cpp is in files.h.
namespace boot
{
struct Relay
{
  std::string host;
  u16 port = 0;
  u64 token = 0;
};

// Reads the match or replay file again (Init).
void Reset();
bool IsActive();
// (core.h Beside: the host's calls are the shown plain game's while a race is prepared beside it)
void Beside(bool on);
bool IsBeside();
std::vector<Code> Codes();
// The native form: the bundle is that kind; its patch list; before boot, the image, the mode word and (for a race or
// a replay) the race's values into the data window; the list's words into the game's code.
bool IsNative();
const std::vector<Patch>& Patches();
void Prepare(ModData& data);
PatchReport ApplyPatches(Guest& g);
void OnFrame(Guest& g);
// A plain start's own words, every field: the game's screen option and true widescreen's word from the launch file, and
// PLAIN_DRAW (high refresh's frame tick and drawing asks). The picture only.
void PlainField(Guest& g);
// PlainField's screen part alone: the game's screen option and true widescreen's word. Also every field of a race the
// host runs beside the shown one (core.cpp ScreenField): the game sets its cameras' aspect up from the option once,
// as a race loads, so a race loaded without it kept Normal's 4:3 view after it was shown.
void ScreenWords(Guest& g);
// main.rel's header as the game holds it now: the head of the system's module list when that is main.rel (by its
// module number) with its data in main memory after it; 0 while none is linked, or another module is at the head.
u32 MainRel(const Guest& g);
// core.h DriveControllerOptions: the player's saved controller options into the menu's race driven (`read`: from the
// folder of saves again, at the drive's start), as WriteControllerOptions puts them into a race of the core's.
void DriveControllerOptions(Guest& g, bool read);
std::optional<bool> Widescreen(const Guest& g);
// The word of true widescreen (layout::TRUE_ASPECT) for these options: 0, or the aspect's float bits.
u32 TrueAspectWord(const Options& o);
// options_screen.cpp: a start that opens the game's own controller options (Options::controller_setup). Every
// picture of such a start: asks the game for its Options once the title stands after its memory card sequence,
// then for the controller menu, and stops the game when the player leaves that menu.
void OptionsScreenTick(Guest& g);
void ResetOptionsScreen();
// stat_pack.cpp: the race's stat pack, if it has one. Every frame: its values over the game's car data, until the
// race runs. When the race is let go: why it may not start (the table does not hold the pack); nothing: it may, and
// so may a race without a pack. What the racers hold of the pack then is a line of the log, never a refusal.
struct StatPack;
struct Match;
void LayStats(Guest& g, const StatPack& pack);
// A plain game's stat pack (core.h LayPlainPack), nullptr none: over car data that stands as the disc has it
bool LayPlainPack(Guest& g, const StatPack* pack, std::string* why);
// ... from a pack as a match start carries one (setup.stats's value as text, read by the race's own reader), "" none
bool LayPlainPackText(Guest& g, std::string_view stats, std::string* why);
std::optional<std::string> StatsRefusal(const Guest& g);
void ResetStats();
// The loaded car data stands where the game keeps it, as its loader leaves it (stat_pack.cpp).
bool TableStands(const Guest& g);
// const_pack.cpp: a stat pack a seat. Every frame until made: the rows of the seats whose stock machine races a pack
// of its own, from the loaded car data before the race's pack is laid over it. At the go: why the race may not start
// (a row not on, the seats' constants not the match's); nothing: it may.
void LaySeatRows(Guest& g, const Match& m);
std::optional<std::string> SeatsRefusal(const Guest& g, const Match& m);
void ResetSeats();
// Once the machines are loaded: repaints every seat with a colour in the match, at the first step every such seat's
// copy is found loaded (asked once a step from the go), or at step 6 with what is found then.
void PaintMachines(Guest& g, u32 step);
std::optional<Relay> GetRelay();
// Starts a replay file at path: the header and the frame preamble.
bool StartReplay(const std::string& path);
}  // namespace boot

namespace net
{
void Run(Guest& g);
bool RelayFrameHere(Guest& g);  // (render1-vk127: net_modes.h says it)
void Shutdown();
// practice_session.cpp: the menu's demo driven, rewound (net_modes.h says them)
bool DriveOn();
void DriveStart(Guest& g);
void DriveHook(Guest& g, bool extra, const u8* row, int c_stick_x, int c_stick_y);
bool DriveGiveBack();
void DriveStop();
bool DriveView(u32* first, u32* front, u32* shown, int* mode, u32* figure, u32* save);
// The exit code the process ends with (fzgx::ExitCode): EXIT_RACE_OVER once a relay said the race a game was started
// again into is over (relay_wire.cpp); EXIT_LEFT_RACING for a game that stops while its seat races (Shutdown); else 0.
int ExitCode();
void ClearExitCode();
void SetExitCode(int code);
// scrub.cpp (the replay scrubber): the frame routine's extra steps are done (WindowWritten).
void StepsDone(Guest& g);
// scrub_front.cpp: the replay's front edge's own memory as a host that does nothing (nullptr: none), for TheHost on
// its thread.
Host* FrontOwnHost();
// hfr.cpp: the pass's steps are done (the image's host call right after fn_1_37AA8's simulation-manager call at
// main.rel 0x37C14, sites_hfr.py's plan): the rollback log's last_us, the game's code of the frame's last step.
void PassStepsDone();
// Our course map (minimap_frame.cpp), at every game frame of a race or replay start.
void MinimapFrame(Guest& g);
// "Show inputs" (minimap_frame.cpp), once a game frame: the local pad onto the status board (the launcher's Inputs
// window); nothing without a board. Reads only: nothing a step uses. `plain`: a plain start's (offline play), from
// every field (core.cpp PlainField): port 1's pad as the game reads it, in every mode, the menus too.
void InputsFrame(Guest& g, bool plain = false);
// The racer this game's picture follows (the spectator controls', the image's own spectating, else the stand-in
// seat), and the seat whose driver this game's player is: none (-1) for a spectator, a watcher, a replay, or a racer
// the image spectates for (minimap_frame.cpp; the game mode's displays, mode_hud.cpp).
u32 ViewedRacer(Guest& g);
u32 OwnSeat(Guest& g);
void MinimapSummary();  // its line in the log, at the end; the map's state cleared for the next race
// A late frame's drawing skipped (present.cpp): the frame tick; NormalStep's word that the frame is a race frame
// that may skip; the image's store into DRAW_ASK (WindowWritten); the session's end (its line in the log).
void PresentTick(Guest& g);
void PresentRaceFrame();
void PresentAsked(Guest& g, u32 value);
// The race frames the late-frame skip found would be late, so far; the last drawn race frame's time from its tick to
// its drawing's end (-1: none since the last ask). For the deep-rollback worker's rule and its frame counts.
u32 PresentLateFrames();
double PresentLastBusyMs();
void PresentEnd();
}  // namespace net

namespace paint
{
struct Rgb
{
  u8 r = 0, g = 0, b = 0;
};

// whole: only when every wanted racer's own copy is found (nothing written, false, when one is not)
bool PaintMachines(Guest& g, const std::array<std::optional<Rgb>, 30>& colors, const std::array<int, 30>& stock,
                   int main_racer, bool whole = false);

// One car object's texture copy (the native Garage: its stand and the live swap), beside the race's PaintMachines and
// by the same rule. FindCarCopy: the first whole copy of one of the machine's stock files (main: <name>.tpl, _cv1-3;
// opponent: _sv0-3) in mem[0, size), 32-byte aligned as loaded. PaintCarCopy: that copy written again, its own stock
// file recoloured with rgb (Recolor), or the set's stock file `stock` (0-3) in its place; false when it cannot.
// ReadMachineSets: a machine's two sets from the disc (the host's game files).
struct CarCopy
{
  u32 at = 0;
  bool main = false;
  int variant = -1;
};
std::optional<CarCopy> FindCarCopy(const u8* mem, size_t size, const std::array<std::vector<u8>, 4>& main,
                                   const std::array<std::vector<u8>, 4>& opponent);
bool PaintCarCopy(u8* at, const std::array<std::vector<u8>, 4>& set, int variant, const std::optional<Rgb>& rgb,
                  int stock);
bool ReadMachineSets(int machine, std::array<std::vector<u8>, 4>* main, std::array<std::vector<u8>, 4>* opponent);
// A set's four stock colours as swatches (0 first), as the launcher shows them (Launcher.Core MachinePaint.Swatches):
// the paint is the texels of mip level 0 that differ between the four files (seen-through ones left out), and each
// file's swatch is the colour most of its paint has, lit as the paint shows in light. Empty without paint.
std::optional<std::array<Rgb, 4>> StockSwatches(const std::array<std::vector<u8>, 4>& set);
}  // namespace paint
}  // namespace fzgx
