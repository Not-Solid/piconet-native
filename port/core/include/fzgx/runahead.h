// High refresh by a step run ahead (the switch AURORA_RUNAHEAD=<rate>, the launcher's "Up to N", off by default; the rate
// drawn is the largest multiple of 60 at or under it and the rate of the screen the window is on: PicturesASecond): after the stock frame begin has
// copied step N's picture, the frame tick runs step N+1 ahead on the rollback machinery with the inputs it will have,
// notes the machines and the camera, undoes it, and draws the pictures between N and N+1 with the game's own draw code
// on blended state, each drawing undone. The real step N+1 then runs as if none of it had been: the undo log puts back
// what it covers and the data window is kept whole around each part.
// AURORA_RUNAHEAD_SKIP (on by default with run-ahead; 0 turns it off, for tests and comparison): the step ahead leaves out
// the task lists whose work is undone unseen (the effects, BackGroundCalc, the face board, ...: runahead.cpp, SKIP_LISTS);
// AURORA_TEST_SKIP_COMPARE runs each step ahead both ways and compares what is read from it.
// AURORA_RUNAHEAD_AFTER (on by default with AURORA_REDRAW, which it needs; 0: the step ahead, for tests and comparison): no step ahead at all. The machines and the camera are taken after the
// frame's own true step, at the image's store DRAW_ASK = 1 (the frame's drawing is about to begin), and the request leaves
// there with the command stream's position the tick saw. Nothing new runs in the game: no undo, no muted run, the mode's
// rules and the per-machine rollback untouched. AURORA_TEST_AFTER_COMPARE (today's step ahead on): the same Take at
// DRAW_ASK = 1, compared bit for bit with the step ahead's and with the next tick's, the positions and times beside.
//
// The core says what runs (Next); the adapter (run_ahead.cpp) runs it on the game's thread as guest calls that end in a
// host call. Nothing nests: between two calls the run loop goes on as ever, interrupts included.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <array>
#include <functional>
#include <string>

#include "fzgx/host.h"

namespace fzgx::runahead
{
struct Call
{
  u32 pc = 0, r3 = 0;
};

// AURORA_REDRAW=1 beside AURORA_RUNAHEAD (off by default): no pictures by the game's draw code. The step ahead gives where the machines and
// the camera will be; the host's renderer draws the true frame's own draws again with these corrections. Matrices: row-major, column
// vectors, last row 0 0 0 1. The game's thread, inside the tick (or, with AURORA_RUNAHEAD_AFTER, at DRAW_ASK = 1); nothing here is
// game state.
constexpr u32 PICTURES_MOST = 7;
using Matrix = std::array<float, 16>;
struct RedrawPicture
{
  float fraction = 0;  // of a field after the true picture
  Matrix camera{};
  std::array<Matrix, 30> machine{};
};
// Versus's split screen (decision 47): screen v's (1 to 3) own view, machines' places in it and corrections, as RedrawRequest's
// own fields are screen 0's; the renderer takes a draw's correction from the screen its viewport is (top to bottom, left to right)
struct RedrawView
{
  std::array<float, 12> view{};
  std::array<std::array<float, 3>, 30> at{};
  std::array<Matrix, PICTURES_MOST> camera{};
  std::array<std::array<Matrix, 30>, PICTURES_MOST> machine{};
};
struct RedrawRequest
{
  u64 position = 0;  // the command stream's written position at the frame tick (`written`): the true picture's copy is just before it
  u32 machines = 0;
  std::array<std::array<float, 3>, 30> at{};  // each machine's place in the true picture's view
  // that view (the game's 3x4, row-major): the renderer reads a draw's own place in the world with it, and what stands still there
  // stays the world's though a machine is near (the course is drawn from the world's origin, and Big Blue's start line lies on it)
  std::array<float, 12> view{};
  u32 pictures = 0;
  std::array<RedrawPicture, PICTURES_MOST> picture{};
  // held pictures (SetHostHeld): every correction above the identity, the race's true picture held; the host adds its own
  // drawing's corrections for each picture's fraction
  bool held = false;
  // (render1-vk164) the camera's pictures held at the true picture's pose by Judge's cut of the game's camera (decision 45):
  // a cut the game's camera declared (its kind, its follow, its shot), never the host's camera's (the host says its own)
  bool camera_held = false;
  // the screens (1 the one screen's: only the fields above); screens 1 to views - 1 in `more`
  u32 views = 1;
  std::array<RedrawView, 3> more{};
};

// A camera of the host's own, drawn in place of the game's (the native program's start menu over the demo race puts its
// camera into the chase camera's record for the drawing alone and back after it, so neither of the Takes sees it). Optional:
// none (the recomp's) is the game's camera, as before. Asked on the game's thread at a request (DRAW_ASK = 1): `t` 0 for the
// true picture's own view, then each picture's fraction; `poses` each seat's pose at t (the true picture's at t 0 and for a
// machine Judge kept where it was), the game's 3x4 (row-major, as the machine's block holds it at +0x14C). The answer:
//   NOT_MINE  the game's camera is drawn: its Take and Judge decide (asked at t 0 only);
//   NONE      the host's camera is drawn and has no view at t (a cut): no pictures between this pass;
//   VIEW      `view` is the 3x4 world-to-camera view that picture is drawn with (the camera record's +0xDC form).
// With VIEW, a cut of the camera is the host's to say (NONE); Judge's machines stand as ever; every picture keeps the true
// picture's field of view (the host's camera keeps its own).
using Pose = std::array<float, 12>;
enum class HostView : u8
{
  NOT_MINE,
  NONE,
  VIEW,
};
using HostCamera = std::function<HostView(double t, const std::array<Pose, 30>& poses, Pose* view)>;
void SetHostCamera(HostCamera camera);

// Held pictures: a frame whose pictures between the race cannot have (a cut: a step that is not the next one, as at a course
// switch behind the native program's menu; out of the race; a camera cut; the host's camera with no view) still gets them
// when the host has drawing of its own that moves (the native menu's pages and machines, on its own clock): the race's true
// picture held (every correction the identity) and the host's drawing moved by the host (RedrawRequest::held). Asked at
// each frame tick: whether the host has such drawing now. Optional: none (the recomp's) is no held pictures, as before.
using HostHeld = std::function<bool()>;
void SetHostHeld(HostHeld held);
// A cut the host made between two frames (a course switch's: the new race resumes inside a frame whose tick it had in the
// background, so no Begin of the shown race comes before its drawing): that drawing gets held pictures, as a step that is
// not the next one gets them at its tick.
void HoldNext();

// A race drawn beside the shown one (the native program's live course fade: the outgoing race runs a field a shown frame, its
// frame drawn into the shown race's as a layer, Aurora's GX_AURORA_LAYER) gets pictures between of its own, made as the shown
// race's are: its machines and camera taken at the end of each of its fields (TakeLayer, its memory the one read; `number` the
// layer frame that field drew, 1 on), and for a request the corrections at the request's fractions from the take of the layer
// frame its copy carries to the next one (LayerFor; false: no such pair, no pictures for the layer). Nothing is written.
struct LayerPicture
{
  Matrix camera{};
  std::array<Matrix, 30> machine{};
};
struct LayerRequest
{
  u32 machines = 0;
  std::array<std::array<float, 3>, 30> at{};  // each machine's place in the layer's true view
  std::array<float, 12> view{};               // that view
  u32 pictures = 0;
  std::array<LayerPicture, PICTURES_MOST> picture{};
};
void TakeLayer(u32 number);
bool LayerFor(u32 number, const RedrawRequest& q, LayerRequest* out);
void ForgetLayer();

// The screen the game's window is on: its refresh rate (0 when not known: no window yet, no system that tells it) and
// the system's name for it ("\\.\DISPLAY2", as the presenter's own pace log names it).
struct Screen
{
  double hz = 0;
  std::string name;
};
// The pictures a second drawn for the setting `asked` (the launcher's "Up to N": AURORA_RUNAHEAD) on a screen of
// `hz`: the largest multiple of 60 at or under both, so that every refresh shows a picture of its own and no picture
// is cut: 240 on 240 Hz is 240, on 200 Hz 180, on 165 or 144 Hz 120, on 100, 75 or 60 Hz 60 (the game's own, none
// between). A screen's rate within SCREEN_TOLERANCE under a multiple of 60 counts as that multiple (59.94 Hz is 60,
// 239.76 is 240, and the system's whole numbers 59, 119, 239 are theirs). `hz` 0: the setting alone, as before the
// screen was followed. Under 120: 60.
constexpr double SCREEN_TOLERANCE = 0.02;
u32 PicturesASecond(u32 asked, double hz);

// Reads the switch. `between`: told the fraction of the next XFB copy the game is about to make, a picture between.
// `ran`: told that step was run ahead (the per-machine rollback must not take it for the step's last run).
// `redraw`: told the pictures between, when AURORA_REDRAW is on. `written`: the command stream's written position now.
// `screen`: the screen the window is on now, asked at each pass's tick (the safe point: a pass's pictures are planned
// whole from its tick, and a change of the count between two passes is one request with fewer or more pictures,
// each at its even place in its field; nothing of a pass is changed under it). The rate follows the screen the window
// is on and the screen's rate as they change (PicturesASecond), each change logged once. None: the setting alone.
void Start(std::function<void(float fraction)> between, std::function<void(u32 step)> ran,
           std::function<void(const RedrawRequest&)> redraw, std::function<u64()> written,
           std::function<Screen()> screen = nullptr);
bool On();
// The setting changed while the program runs (the native program's Options, its "Up to N" or Off): `asked` 0 is Off, the screen's
// 60 path (the game's own pictures, nothing between: Begin's none_screen), else Up to N (120 to 480). Taken at the next pass's tick,
// as a change of screen is (FollowTheScreen), and logged there. Only once Start turned the run ahead on: Start's AURORA_RUNAHEAD
// is the most it was readied for; the renderer's redraw too.
void SetAsked(u32 asked);
// The "Up to N" the run ahead has now (Start's AURORA_RUNAHEAD, then SetAsked's; 60 for Off), for the host's VRR rule
// (PicturesASecond of it and the screen's rate is what the screen is given). 0 before Start.
u32 Asked();
// A plain start (offline play) may have pictures between: on, without a step ahead, with the renderer's redraw. The core
// then sets the image's PLAIN_DRAW (boot.cpp PlainField), and the frame tick and DRAW_ASK come as in a race.
bool PlainDraw();
// The frame tick, after the core's own: true when pictures between will be made this pass (Next gives the calls).
bool Begin();
// The next call; `returned` the last call's r3. False: this pass's work is done.
bool Next(u32 returned, Call* call);
// A step or a picture of this file is running: the host's per-step services leave it alone.
bool Inside();
// The image's store into DRAW_ASK: 1 the frame's drawing is about to begin (AURORA_RUNAHEAD_AFTER's request leaves here; the
// comparison's Take), 2 it has ended (what the real step and its drawing cost).
void TimeTheDrawing(u32 value);
// The test log AURORA_TEST_INPUT_LOG: when the frame's own step came to send its input, against the tick. `changed`: the
// pad record is not what was sent at the tick.
void NoteInputSent(u32 step, bool changed);
// The camera cuts judged so far (Judge's, and the host's camera with no view at a pass): the native program's motion blur
// gives the picture after a new one no motion. Any thread (a read of the counters).
u64 CameraCuts();
// The log's lines at the stop.
std::string Report();
void Stop();
}  // namespace fzgx::runahead
