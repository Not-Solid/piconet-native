// fzgx/runahead.h: what runs at the frame tick, and in what order. Addresses from the game's frame (main.rel's _prolog
// loop and fn_1_37AA8's draw half: archive/research/plan-frame-interpolation.md 1). Fractions, poses and cameras read
// and written here; hfr_blend.h does the blending.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "fzgx/runahead.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <map>
#include <utility>
#include <memory>
#include <string>
#include <vector>

#include "fzgx/core.h"
#include "fzgx/spectator.h"
#include "hfr_blend.h"
#include "internal.h"
#include "net_internal.h"

namespace fzgx::runahead
{
namespace
{
using hfr::Mtx;
using net::Rollback;
using Tick = std::chrono::steady_clock;

constexpr u32 B = game::REL_BSS_AT;
constexpr u32 T = game::REL_TEXT_AT;
constexpr u32 CONTROL = layout::CONTROL;
constexpr u32 SEATS = 30, BLOCK = game::MACHINE_SIZE, POSE = 0x14C, RECORD = 0x1FC;
constexpr u32 MACHINES = game::MACHINES_AT, CAMERA_OBJECT = B + 0xF68, CAMERA_RECORDS = B + 0xF6C, TV_RECORD = B + 0xF70;
constexpr u8 TV_MODE = 9;  // the camera object's mode (+0x48): 9 the TV cameras (the title's, the spectators'), 10 too on screen 0
constexpr u32 SIM_MANAGER = B + 0x3C00 + 0x21F88, DRAW_MANAGER = B + 0x3C00 + 0x220A4;
constexpr u32 PAUSE_WORD = B + 0x26B50, HUD_OFF = B + 0x3C10;
constexpr u32 COUNTERS[] = {0x801A66A0, 0x801A66A4, 0x801A66A8, 0x801A66C0, 0x801A66C8};
constexpr u32 RUN_BEFORE_AT = CONTROL + 492, LAST_STEP = CONTROL + 460, MUTE = CONTROL + 488, RUNNING = CONTROL + 120;
// AURORA_RUNAHEAD_SKIP (on by default wherever run-ahead is): the step ahead leaves out the simulation manager's task
// lists whose work it undoes unseen. Bit n = list n of the manager's list mask (+0x10, read by fn_1_407C; the test switch +312 masks the
// same way). Everything the step ahead writes is undone but what Take reads (the machines' pose, flags, speed and the
// camera), so a list after the car task that neither the camera nor the machines' pose reads is work thrown away:
// 11 the effect update, 23 BackGroundCalc (its writes come after the car task and are undone); and the
// flag-0 lists a frame's last step runs: 5 the machine sound update (already returns at once in a muted step: mute.py),
// 12 Check and Face (the face board's memory is not undone: it advanced twice a frame), 22 the machines'
// shadows (fn_1_56D4C), 25 GameResultCtrl, 31 RumbleMain. Kept: 0 to 9 (the race; 8 PhysObjCalc pushes machines on courses
// 37, 38, 41), 10 (the burner: smooth.py's hook runs smooth_draw at the top of list 10, and fn_1_407C reaches a
// list's top only when it is not masked; masked, the rivals' drawn offsets were missing from every pose read: m283,
// all 3,326 passes), 13 (the Starter beside the HUD timers), 20 and 21 (the cameras, CameraExec, StageCalc; 20 also
// smooth.py's specwatch).
// Unset, empty or AURORA_RUNAHEAD_SKIP=1: that set; 0: none (every list runs, as before 2026-11-03: for tests and
// comparison); another number (0x...): that mask, for tests.
constexpr u32 SKIP_LISTS = 1u << 5 | 1u << 11 | 1u << 12 | 1u << 22 | 1u << 23 | 1u << 25 | 1u << 31;
constexpr u32 LIST_MASK = 0x10;  // the simulation manager's own: list n is left out with bit n
constexpr u32 SMOOTH_ENTRY = 48, SMOOTH_OFFSET = 12, SMOOTH_WRITTEN = 36;
constexpr u32 SHADOWS = B + 0x6D83C + 8, SHADOW_SIZE = 0x4C, SHADOW_PLACE = 0x18;
constexpr double MARGIN_MS = 1.5;  // room kept before the next field beside the step and its drawing
constexpr u32 HIGH_WINDOW = 120;  // frames a cost counts as recent: two seconds
double s_high_share = 0.5;  // AURORA_TEST_HIGH_SHARE: a test's choice
constexpr double LATE_NOTICED_MS = 1.0, GRID_LOST_MS = 40.0;
constexpr double STEP_MS_AT_FIRST = 3.0, PICTURE_MS_AT_FIRST = 3.0, REAL_MS_AT_FIRST = 7.0;
// The guards' numbers, as the older pictures between (hfr.cpp)
constexpr double JUMP_MARGIN = 5.0, SPEED_PER_STEP_DISTANCE = 216.0, CAMERA_STEP_SHARE = 3.0, CAMERA_MARGIN = 10.0,
                 MOST_CAMERA_TURN = 0.5236;
constexpr double FLIGHT_SHARE = 2.0, FLIGHT_MARGIN = 1.0;  // a camera that follows no machine: Judge
constexpr u32 JUMP_FLAGS = game::MACHINE_FLAG_RETIRED | game::MACHINE_FLAG_BROKEN_DOWN | 0x40000000u | 0x800u;

// One call of a picture's list. `then`: the host looks at the answer (below)
enum class After : u8
{
  NOTHING,
  SKIP_TWO_IF_ZERO,  // fn_1_8DB94: when it answers 0 the two calls after it are not made
};
struct Draw
{
  u32 at, r3;
  After after = After::NOTHING;
};
// The draw half of fn_1_37AA8 for the one viewport (from its T+37C18, less the REPLAY overlay, which no race has), then
// the main loop's tail, less the sound, the casino screens' hook, the debug read-back, the delayed-free pass and the
// depth read-back. The HUD (fn_1_C7224, with the name tags before it) is added where its flag lets it be.
constexpr u32 CALL_HUD = T + 0xC7224;
const std::array<Draw, 22> PICTURE = {{{T + 0x3CC4, 0},
                                       {T + 0x435C, 0},  // the draw manager (r3 filled in)
                                       {T + 0x8DB94, 0, After::SKIP_TWO_IF_ZERO},
                                       {T + 0x86254, 0},
                                       {T + 0x106EB0, 0},
                                       {T + 0x5948, 0},
                                       {T + 0x9A770, 0},
                                       {CALL_HUD, 0},
                                       {T + 0x407C, 0},
                                       {T + 0x627C, 0},
                                       {T + 0xC6F8C, 0},
                                       {T + 0x545B8, 0},
                                       {T + 0x76218, 0},
                                       {T + 0x728B0, 0},
                                       {T + 0x76218, 1},
                                       {T + 0x4DE44, 0},
                                       {T + 0x4DEC0, 0},
                                       {T + 0x4FD64, 0},
                                       {0x8006CD50, 0},
                                       {0x8006CDA8, 0},
                                       {T + 0x4FD64, 0},
                                       {0x80007C60, 0}}};
constexpr u32 FRAME_BEGIN = 0x8006FD1C, DRAW_DONE_WAIT = 0x8006FDEC;

struct Machine
{
  Mtx pose{};
  u32 flags = 0, since = 0, flags2 = 0;
  float speed = 0;
};
struct Camera
{
  u8 mode = 0;
  u16 follow = 0;  // the camera record's +2 is a half-word: the seat it follows
  u32 state = 0;
  float fov[2]{}, eye[3]{};
  Mtx a{}, b{};
};
// Versus's split screen (decision 47): each screen's own chase camera, its record [.bss 0xF6C] + v * RECORD (as hfr.cpp reads
// them); `camera` is screen 0's (the one screen's, unchanged), `more` screens 1 to views - 1
constexpr u32 VIEWS = 4;
struct State
{
  std::array<Machine, SEATS> machine;
  Camera camera;
  u32 count = 0;  // the race's machines (the seats after them hold no machine)
  u32 views = 1;
  std::array<Camera, VIEWS - 1> more{};
  const Camera& View(u32 v) const { return v == 0 ? camera : more[v - 1]; }
};

enum class Stage : u8
{
  OFF,
  AHEAD_MANAGER,  // the simulation manager is being chosen
  AHEAD_STEP,     // the step is being run
  PICTURE,        // a picture's list
  READ,           // the wait for the list before it, as the game's main loop waits before its frame begin
  BEGIN,          // its frame begin
  WAIT,           // the wait for it
};

// A mean of the last ones, an eighth of each new one.
struct Mean
{
  double ms = 0;
  bool any = false;
  void Add(double v)
  {
    ms = any ? ms + (v - ms) / 8 : v;
    any = true;
  }
};

// A high of the last HIGH_WINDOW frames: what a cost can be, which a mean is not. Not the highest: the three costs' highest
// never come together, and their sum leaves no pictures at all (measured). What gets past is met by the cover (Room). With
// nothing recent the cost is `first`, and pictures try again.
struct High
{
  struct Seen
  {
    u32 frame;
    float ms;
  };
  std::array<Seen, HIGH_WINDOW> seen{};
  u32 next = 0, count = 0;
  void Add(u32 frame, double ms)
  {
    seen[next] = {frame, static_cast<float>(ms)};
    next = (next + 1) % HIGH_WINDOW;
    count = std::min(count + 1, HIGH_WINDOW);
  }
  double Of(u32 frame, double first) const
  {
    std::array<float, HIGH_WINDOW> recent;
    u32 n = 0;
    for (u32 k = 0; k < count; ++k)
      if (frame - seen[k].frame < HIGH_WINDOW)
        recent[n++] = seen[k].ms;
    if (n == 0)
      return first;
    const u32 at = std::min(n - 1, static_cast<u32>(n * s_high_share));
    std::nth_element(recent.begin(), recent.begin() + at, recent.begin() + n);
    return recent[at];
  }
};

struct Stats
{
  u64 passes = 0, none_time = 0, none_state = 0, pictures = 0, kept = 0, ahead_inputs_same = 0;
  // (decision 45) the frames whose camera cut was held: the camera at the true picture's pose, the machines blended
  u64 camera_held = 0;
  std::array<u64, 16> phase_held{};
  u64 rng_moved = 0;
  u64 held = 0;  // held pictures' requests (SetHostHeld): the race's true picture held, the host's drawing moving
  u64 none_screen = 0, screen_changes = 0;  // passes with no pictures for the screen's rate (60 Hz: the game's own); rate changes
  // AURORA_TEST_SKIP_COMPARE: each step ahead run whole, then again with the lists left out; what Take read compared
  u64 compared = 0, compared_machines = 0, compared_camera = 0;
  double compared_whole_ms = 0, compared_part_ms = 0;  // the two runs' times, each from its first call to its end
  u64 ahead_checked = 0, ahead_wrong = 0;  // the step ahead against the true step that came after it
  double ahead_most = 0;
  double wait_sum = 0, step_sum = 0, undo_sum = 0, draw_sum = 0, restore_sum = 0, tick_real_sum = 0;
  u64 tick_real = 0;
  std::array<u32, 40> step_hist{}, draw_hist{};
  u64 input_changed = 0, input_sent_early = 0;
  u64 stopped_after_ahead = 0, ticks_late = 0, ticks_late_after_pictures = 0, redraws = 0, cover_cut = 0;
  double tick_late_most = 0, cover_most = 0;
  double bound_step = 0, bound_picture = 0, bound_real = 0, bound_cover = 0, bound_late = 0;
  // AURORA_RUNAHEAD_AFTER: the requests made at DRAW_ASK = 1, and the passes that made none there (no step since the tick:
  // a pause, a held frame; the race's guards no longer holding)
  u64 after_requests = 0, after_no_step = 0, after_off = 0, after_stood = 0, stood_differed = 0;
  u64 host_views = 0, host_none = 0;  // requests drawn with the host's own camera (SetHostCamera), passes it had no view for
  // the steps the frame ran between the tick and DRAW_ASK = 1 (0, 1, 2, 3, more)
  std::array<u64, 5> after_steps{};
  double after_ask_sum = 0;  // the tick to DRAW_ASK = 1
  u64 after_ask = 0;
  std::array<u32, 40> after_ask_hist{};
  // AURORA_TEST_AFTER_COMPARE: the step ahead's Take against DRAW_ASK = 1's (the same step), bit for bit
  u64 after_compared = 0, after_machines = 0, after_camera = 0;
  double after_most = 0;  // the largest move of a machine between the two
  // DRAW_ASK = 1's Take against the next tick's (the drawing must not move what is taken), bit for bit
  u64 next_compared = 0, next_machines = 0, next_camera = 0;
  // the command stream's position at the tick against at DRAW_ASK = 1
  u64 positions_same = 0, positions_moved = 0, positions_most = 0;
  // the tick to today's request (SendRedraw in the tick), for the time against DRAW_ASK = 1's
  double request_sum = 0;
  u64 request_count = 0;
  // the request's own send (SendRedraw: its fill and the host's hand-over), one screen's and split screen's apart
  double send_sum[2] = {}, send_most[2] = {};
  u64 send_count[2] = {};
  // The frame pass (Begin): a frame of the course outside the race's steps. Passes begun, ticks whose take was not what
  // the frame before drew, frames in which nothing taken moved (a picture that stands), frames gone by the drawing
  u64 frames_passes = 0, frames_differed = 0, frames_still = 0, frames_off = 0;
  // By the game's phase (PhaseSlot): frames ticked while the course is shown, and those given pictures between
  std::array<u64, 16> phase_frames{}, phase_requests{};
};

struct Run
{
  bool on = false;
  bool no_read_wait = false;  // AURORA_TEST_NO_READ_WAIT: a test's control, the fault back
  u32 rate = 120, most = 1;  // pictures a second drawn now, pictures between a step (PicturesASecond of `asked` and the screen)
  u32 asked = 0;             // AURORA_RUNAHEAD: the setting's "Up to N"
  std::function<Screen()> screen;  // the screen the window is on, asked at each pass's tick (none: the setting alone)
  Screen on_screen;          // its last answer, for the one log line a change gets
  bool screen_seen = false;
  std::function<void(float)> between;
  std::function<void(u32)> ran;
  std::function<void(const RedrawRequest&)> redraw;
  HostCamera host_camera;  // SetHostCamera: none, the game's camera
  HostHeld host_held;      // SetHostHeld: none, no held pictures
  bool hold = false;       // this frame gets held pictures when the race's own are not sent (Begin; AtTheDrawing)
  u64 hold_position = 0;   // the command stream's position at its tick
  bool host_view = false;  // this request's camera is the host's: its true picture's view below
  // (decision 45) Judge's cut of the game's camera: the pictures between hold every screen's camera at the true picture's pose
  // (its blend 0) while the machines blend to the step ahead; the cut itself is shown at the next true picture's time
  bool camera_held = false;
  Mtx host_true{};
  bool redrawing = false;  // AURORA_REDRAW: the host draws the pictures from the true frame's own draws
  RedrawRequest request;
  u32 manager = 0, name_tags = 0;
  bool tags_done = false;
  Stage stage = Stage::OFF;
  bool inside = false;
  u32 last_step = 0xFFFFFFFF;
  u32 step = 0, pictures = 0, picture = 0, index = 0;
  std::vector<u8> window;
  std::array<u32, 5> counters{};
  State now, ahead;
  std::array<bool, SEATS> moves{};
  Rollback own;  // (never with a race's log at once: Begin)
  Rollback* log = nullptr;
  Tick::time_point tick{}, began{};
  double blend = 0;  // this picture's share of the way, by when it can be shown
  double spent_ms = 0;  // this pass's, of the tick's time to the drawing's end
  Tick::time_point waiting{};
  Mean step_ms, picture_ms, real_ms;
  High step_high, picture_high, real_high, gap_high;
  // The last tick, and how late this one was; what the costs above did not cover.
  u32 frame = 0;
  Tick::time_point due{};
  double late_ms = 0, cover_ms = 0;
  bool pictures_last = false;
  // AURORA_RUNAHEAD_COVER_SPENT=1 (off by default): a late tick after a pass with pictures is kept in hand only up to what
  // that pass itself spent on this thread (its step ahead), not whole: most late ticks follow slow frames the pass did not make
  bool cover_spent = false;
  Stats stats;
  u32 rng_before = 0;
  u32 skip = 0;            // the lists the step ahead leaves out (AURORA_RUNAHEAD_SKIP; SKIP_LISTS unless it says 0), 0: none
  u32 mask_before = 0;     // the manager's list mask as the frame left it
  bool compare = false;    // AURORA_TEST_SKIP_COMPARE
  bool second = false;     // the comparison's second run is the one running
  bool part_first = false; // the comparison runs the step with the lists left out first this pass
  State whole;             // the comparison's first run
  Tick::time_point second_began{};  // the comparison's run in turn began
  bool ahead_good = false;
  u32 ahead_for = 0;
  std::FILE* path = nullptr;  // AURORA_RUNAHEAD_PATH: what each picture holds, for measuring
  // AURORA_RUNAHEAD_TIMES=<file> (a measuring tool): each pass's moments on the steady clock in us, and the bounds it was
  // judged by: P,step,tick,fit,step_high,real_high,cover,late | A,step,begin,end (the step ahead) | D,step,tick_end,drawn (the real step)
  std::FILE* times = nullptr;
  std::FILE* input_log = nullptr;  // AURORA_TEST_INPUT_LOG: each frame's tick and the moments its input was sent
  bool input_late = false;         // AURORA_TEST_INPUT_LATE: a test's control, the input left to the frame's own step
  Tick::time_point logged_tick{}, logged_early{};
  u32 logged_step = 0xFFFFFFFF;
  // AURORA_TEST_LEAK=<file>: every 16th pass, all of RAM and the locked cache before it against after its undo. What
  // differs is what a pass left behind, for the file: where and how many, per 256 bytes.
  std::FILE* leak_log = nullptr;
  bool force = false;  // AURORA_TEST_FORCE_PICTURES, or the comparison: pictures whatever they cost
  std::vector<u8> leak_ram, leak_scratch;
  bool leak_armed = false;
  u64 leak_passes = 0;
  std::map<u32, u32> leak_words;
  std::function<u64()> written;  // the command stream's written position now
  bool after = false;            // AURORA_RUNAHEAD_AFTER: no step ahead; the poses after the true step (with REDRAW only)
  bool after_compare = false;    // AURORA_TEST_AFTER_COMPARE: the step ahead on, and DRAW_ASK = 1's Take compared with it
  bool after_armed = false;      // a tick's pass waits for DRAW_ASK = 1
  u32 after_tick_step = 0;       // STEP at that tick
  u64 tick_position = 0;         // the command stream's written position at that tick
  Tick::time_point pass_at{};    // that tick, once its guards held
  Tick::time_point request_at{}; // this pass's request in the tick (today's), for the comparison
  u64 ahead_pass = 0;            // the pass whose step ahead s.ahead is
  State after_state;             // DRAW_ASK = 1's Take
  // A picture that stands (a pause, a moment shown): its frames run no step on, so the tick after one reads the step the
  // tick before it read. DRAW_ASK = 1's Take of such a frame, and the step it drew.
  bool stood_armed = false, stood_good = false;
  bool pass_stood = false;       // this pass follows one: exactly one step may have run by its drawing
  u32 stood_for = 0;
  State stood_state;
  bool after_good = false;
  u32 after_for = 0;             // the step the next tick's Take is to equal it at
  // The frame pass: a frame of the course that is not the race's next step (the course intro before the go, the
  // countdown of a plain game, the finish's tail and the results after the race's last step). Such frames run no step, so
  // the step cannot say that this frame follows the one drawn before it; the state says it: every drawing's Take is kept
  // (drawn_state, for frame drawn_frame), and the tick after it holds a frame pass when its own Take is that one bit for
  // bit. Its pictures go from there to the Take at this frame's drawing, as a race frame's do.
  bool frames = true;            // AURORA_RUNAHEAD_FRAMES=0: none (the way before, for comparisons)
  bool pass_frames = false;      // this pass is one
  bool drawn_good = false;
  u32 drawn_frame = 0;
  State drawn_state;
  u32 pass_phase = 0;            // the game's phase at this pass's tick
  // the eye's move Judge read last, in frame eye_frame, each screen's: for a flight's cut test in the frame after
  std::array<bool, VIEWS> eye_good{};
  std::array<double, VIEWS> eye_before{};
  std::array<u32, VIEWS> eye_frame{};
  std::FILE* frames_log = nullptr;  // AURORA_RUNAHEAD_FRAMES_LOG=<file>: each frame pass's camera numbers at its drawing
  u32 differences_said = 0, next_said = 0;
} s;

float F(const Guest& g, u32 a)
{
  const u32 v = g.Read32(a);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}

void WriteF(Guest& g, u32 a, float f)
{
  u32 v;
  std::memcpy(&v, &f, 4);
  g.Write32(a, v);
}

Mtx ReadMtx(const Guest& g, u32 a)
{
  Mtx r;
  for (int i = 0; i < 12; ++i)
    r.m[i] = F(g, a + 4 * i);
  return r;
}

void WriteMtx(Guest& g, u32 a, const Mtx& m)
{
  for (int i = 0; i < 12; ++i)
    WriteF(g, a + 4 * i, m.m[i]);
}

long long Us(Tick::time_point t)
{
  return static_cast<long long>(std::chrono::duration_cast<std::chrono::microseconds>(t.time_since_epoch()).count());
}

double Ms(Tick::duration d)
{
  return std::chrono::duration<double, std::milli>(d).count();
}

void Note(std::array<u32, 40>& hist, double ms)
{
  ++hist[static_cast<size_t>(std::clamp(ms * 2, 0.0, 39.0))];  // half a millisecond a bin
}

std::string Percentiles(const std::array<u32, 40>& hist)
{
  u64 n = 0;
  for (u32 v : hist)
    n += v;
  if (n == 0)
    return "none";
  std::string out;
  for (const double share : {0.5, 0.9, 0.99})
  {
    u64 seen = 0;
    size_t k = 0;
    for (; k < hist.size(); ++k)
    {
      seen += hist[k];
      if (static_cast<double>(seen) >= share * static_cast<double>(n))
        break;
    }
    out += std::format("{}p{:.0f} {:.1f}", out.empty() ? "" : ", ", share * 100, (k + 1) / 2.0);
  }
  return out + " ms";
}

void Take(const Guest& g, State& st)
{
  const u32 machines = g.Read32(MACHINES);
  st.count = std::min<u32>(g.Read8(game::MACHINE_COUNT_AT), SEATS);
  for (u32 i = 0; i < SEATS; ++i)
  {
    const u32 m = machines + i * BLOCK;
    Machine& a = st.machine[i];
    a = {ReadMtx(g, m + POSE), g.Read32(m + game::MACHINE_FLAGS), g.Read32(m + game::MACHINE_SINCE),
         g.Read32(m + game::MACHINE_FLAGS2), F(g, m + game::MACHINE_SPEED)};
  }
  const u32 object = g.Read32(CAMERA_OBJECT);
  Camera& c = st.camera;
  c.mode = g.Read8(object + 0x48);
  if (c.mode == TV_MODE || c.mode == TV_MODE + 1)
  {
    // the TV cameras: screen 0 draws from their own record (fn_1_5948: [.bss 0xF70], its field +0x58, aspect +0x60, eye
    // +0x1C); the racer it follows +8 (spectate.cpp WatchedPlaces), its shot kind +2 (fn_1_FCB0 changes it at a cut of its
    // own). Of its two views fn_1_5948 loads +0x12C where it loads the chase record's +0xDC (lbl_801A6D00 + 0x30), the
    // view the step's pictures are drawn with; +0xFC (lbl_801A66CC, as the chase's +0xAC) is the step before's. Measured
    // at DRAW_ASK = 1 on the title's attract camera: the course's draws carry +0x12C's translation, and +0xFC is
    // +0x12C of the step before; blending +0xFC put the pictures between a step behind the true ones (a back-and-forth
    // shake at high refresh, owner 2026-11-15). So the view blended is +0x12C's, as the chase's +0xDC
    const u32 r = g.Read32(TV_RECORD);
    c.follow = g.Read16(r + 8);
    c.state = g.Read16(r + 2);
    c.fov[0] = F(g, r + 0x58);
    c.fov[1] = F(g, r + 0x60);
    for (int k = 0; k < 3; ++k)
      c.eye[k] = F(g, r + 0x1C + 4 * k);
    c.a = ReadMtx(g, r + 0xFC);
    c.b = ReadMtx(g, r + 0x12C);
    st.views = 1;
    return;
  }
  // the screens: one in a mode 0xB camera and a camera object of its own (hfr.cpp's rule), else +0x49's count (Versus: 2 to 4)
  st.views = c.mode == 0xB || (g.Read32(object) >> 31) != 0 ? 1 : std::clamp<u32>(g.Read8(object + 0x49), 1, VIEWS);
  const u32 records = g.Read32(CAMERA_RECORDS);
  while (st.views > 1 && !g.Ram(records + (st.views - 1) * RECORD, 0x10C))
    --st.views;
  for (u32 v = 0; v < st.views; ++v)
  {
    Camera& e = v == 0 ? c : st.more[v - 1];
    const u32 r = records + v * RECORD;
    e.mode = c.mode;
    e.follow = g.Read16(r + 2);
    e.state = g.Read32(r + 0xA8);
    e.fov[0] = F(g, r + 8);
    e.fov[1] = F(g, r + 0xC);
    for (int k = 0; k < 3; ++k)
      e.eye[k] = F(g, r + 0x10 + 4 * k);
    e.a = ReadMtx(g, r + 0xAC);
    e.b = ReadMtx(g, r + 0xDC);
  }
}

double Move(const Mtx& a, const Mtx& b)
{
  double d2 = 0;
  for (int k = 3; k < 12; k += 4)
    d2 += (double(b.m[k]) - a.m[k]) * (double(b.m[k]) - a.m[k]);
  return std::sqrt(d2);
}

// A machine moves between two takes unless it jumped (a respawn, a fall, a retire): a jump stays where the true picture has it
bool MachineMoves(const Machine& a, const Machine& b)
{
  const double limit = 2.0 * std::fabs(double(b.speed)) / SPEED_PER_STEP_DISTANCE + JUMP_MARGIN;
  return b.since >= a.since && ((b.flags ^ a.flags) & JUMP_FLAGS) == 0 &&
         ((b.flags2 ^ a.flags2) & game::MACHINE_FLAGS2_FALLEN) == 0 && Move(a.pose, b.pose) <= limit;
}

// Which machines move and whether the camera may: a jump stays where the true picture has it, a cut holds the camera at the
// true picture's pose in the pictures between (decision 45: no pass is left without them).
bool JudgeCamera(const Camera& c, const Camera& d, u32 v);
bool CameraGoes();
void Judge()
{
  s.camera_held = false;
  for (u32 i = 0; i < SEATS; ++i)
  {
    s.moves[i] = MachineMoves(s.now.machine[i], s.ahead.machine[i]);
    s.stats.kept += i < s.now.count && !s.moves[i];  // the race's machines: the seats after them hold none
  }
  if (s.host_view)  // the host's camera is drawn: its cut is the host's to say (HostView::NONE). (The game camera's test does
    return;          // not fit it: the menu's flights move 1000 units a second; native/viewcut tried it, 63 START pictures held)
  // (decision 45, the owner's zero dropped frames) a cut of the game's camera no longer leaves the pass without pictures between:
  // the camera holds the true picture's pose in them (no blend across the cut), the machines move on, and the cut is shown at the
  // next true picture's own time
  s.camera_held = !CameraGoes();
}

// The game's camera between the two takes may be blended: no cut of any screen's camera (Judge's test)
bool CameraGoes()
{
  const Camera &c = s.now.camera, &d = s.ahead.camera;
  // the TV cameras (mode 9) as the chase camera: a cut of their own changes the shot kind (state), a jump of a trackside
  // camera fails the eye's or the turn's test below. Mode 10 (screen 0 drawn from the TV record) and 6 (screen 3's) none.
  // (The tick's take is the game's own camera even while a host's is shown in its record: app_core.cpp's tick)
  if (c.mode != d.mode || c.follow != d.follow || c.state != d.state || d.mode == TV_MODE + 1 || d.mode == 6)
    return false;
  // split screen: a cut of any screen's camera leaves the pass without pictures between (every screen's, as one screen's)
  if (s.now.views != s.ahead.views)
    return false;
  for (u32 v = 1; v < s.ahead.views; ++v)
    if (!JudgeCamera(s.now.View(v), s.ahead.View(v), v))
      return false;
  return JudgeCamera(c, d, 0);
}

// One screen's camera between the two takes: its eye's move and its view's turn (Judge's test for each screen)
bool JudgeCamera(const Camera& c, const Camera& d, u32 v)
{
  if (c.mode != d.mode || c.follow != d.follow || c.state != d.state)
    return false;
  double eye = 0;
  for (int k = 0; k < 3; ++k)
    eye += (double(d.eye[k]) - c.eye[k]) * (double(d.eye[k]) - c.eye[k]);
  eye = std::sqrt(eye);
  const double followed = c.follow < SEATS ? Move(s.now.machine[c.follow].pose, s.ahead.machine[c.follow].pose) : 0;
  bool near = eye <= CAMERA_STEP_SHARE * followed + CAMERA_MARGIN;
  // A camera that follows no machine (the course intro's flights: the TV camera's shot kind 5, follow 0xFFFF) moves at a
  // speed of its own, and no machine's move bounds it. Its cut from one shot to the next changes neither its kind nor its
  // state: it is a jump of the eye (814 to 2094 units between course 14's seven shots, whose flights move 0.1 to 9.3 a
  // frame). So for such a camera a move past the margin is still the flight's when it is in line with the frame
  // before's (at most twice it and a unit: the flights ease in and out), and a cut when it is not.
  const bool before = std::exchange(s.eye_good[v], false) && s.eye_frame[v] + 1 == s.frame;
  if (!near && c.follow >= SEATS && before)
    near = eye <= FLIGHT_SHARE * s.eye_before[v] + FLIGHT_MARGIN;
  s.eye_before[v] = eye;
  s.eye_frame[v] = s.frame;
  s.eye_good[v] = true;
  return near && hfr::Arc(c.b, d.b) <= MOST_CAMERA_TURN;
}

// How far between the two steps a picture is drawn: by its turn, or later when it cannot be shown before that (what it
// shows then is where the machine is by the time it is on screen). None past LATEST_BLEND: the true picture is too near.
// (SHOWN_AFTER_MS: from the picture's end here to its turn on Aurora's thread, measured: pictures came 2.9 ms past due)
constexpr double LATEST_BLEND = 0.9, SHOWN_AFTER_MS = 2.9;
bool ChooseBlend()
{
  const double turn = double(s.picture) / (s.pictures + 1);
  const double by = (Ms(Tick::now() - s.tick) + (s.picture_ms.any ? s.picture_ms.ms : PICTURE_MS_AT_FIRST) + SHOWN_AFTER_MS) / FIELD_MS;
  s.blend = std::max(turn, by);
  if (s.force)
    s.blend = std::min(s.blend, LATEST_BLEND);
  return s.blend <= LATEST_BLEND;
}

// A line for the measure of the on-screen path: the followed machine and the camera as a picture holds them.
void TracePath(const Guest& g, u32 step, double t)
{
  if (s.path == nullptr)
    return;
  const u32 r = g.Read32(CAMERA_RECORDS), follow = g.Read16(r + 2);
  if (follow >= SEATS)
    return;
  const Mtx pose = ReadMtx(g, g.Read32(MACHINES) + follow * BLOCK + POSE), a = ReadMtx(g, r + 0xAC), b = ReadMtx(g, r + 0xDC);
  std::fprintf(s.path, "%u,%.3f,%.4f,%.4f,%.4f,%u,%.3f,%.3f,%.3f", step, t, pose.m[3], pose.m[7], pose.m[11],
               s.now.machine[follow].flags, F(g, r + 0x10), F(g, r + 0x14), F(g, r + 0x18));
  for (const Mtx* m : {&a, &b})
    for (const float v : m->m)
      std::fprintf(s.path, ",%.6f", v);
  std::fprintf(s.path, "\n");
}

// The state of a picture t of the way from the true picture to the step ahead: machines' poses, what follows them,
// the camera. All of it undone with the rest.
void WriteBlend(Guest& g, double t)
{
  const u32 machines = g.Read32(MACHINES), shadows = g.Read32(SHADOWS);
  for (u32 i = 0; i < SEATS; ++i)
  {
    if (!s.moves[i])
      continue;
    const Mtx &a = s.now.machine[i].pose, &b = s.ahead.machine[i].pose;
    const Mtx blend = hfr::BlendPose(a, b, t);
    WriteMtx(g, machines + i * BLOCK + POSE, blend);
    // the machine's drawn transform (image: sites_drawn.py): its effects move with the body
    const u32 entry = layout::SMOOTH + i * SMOOTH_ENTRY;
    const bool had = g.Read8(entry + SMOOTH_WRITTEN) != 0;
    for (int k = 0; k < 3; ++k)
    {
      const float was = had ? F(g, entry + SMOOTH_OFFSET + 4 * k) : 0.0f;
      WriteF(g, entry + SMOOTH_OFFSET + 4 * k, was + blend.m[4 * k + 3] - a.m[4 * k + 3]);
    }
    g.Write8(entry + SMOOTH_WRITTEN, 1);
    // its shadow, placed in the step at the contact point (the record's matrix; image: sites_shadow.py)
    if (shadows != 0)
      for (int k = 0; k < 3; ++k)
      {
        const u32 at = shadows + i * SHADOW_SIZE + SHADOW_PLACE + 16 * k;
        WriteF(g, at, F(g, at) + blend.m[4 * k + 3] - a.m[4 * k + 3]);
      }
  }
  const Camera &c = s.now.camera, &d = s.ahead.camera;
  const u32 r = g.Read32(CAMERA_RECORDS);
  const float u = s.camera_held ? 0.0f : static_cast<float>(t);  // (decision 45: a held cut's camera stays the true picture's)
  t = s.camera_held ? 0.0 : t;
  WriteF(g, r + 8, c.fov[0] + (d.fov[0] - c.fov[0]) * u);
  WriteF(g, r + 0xC, c.fov[1] + (d.fov[1] - c.fov[1]) * u);
  for (int k = 0; k < 3; ++k)
    WriteF(g, r + 0x10 + 4 * k, c.eye[k] + (d.eye[k] - c.eye[k]) * u);
  WriteMtx(g, r + 0xAC, hfr::BlendView(c.a, d.a, t));
  WriteMtx(g, r + 0xDC, hfr::BlendView(c.b, d.b, t));
  for (u32 v = 1; v < std::min(s.now.views, s.ahead.views); ++v)  // (split screen: each screen's own record)
  {
    const Camera &e = s.now.View(v), &f = s.ahead.View(v);
    const u32 rv = r + v * RECORD;
    WriteF(g, rv + 8, e.fov[0] + (f.fov[0] - e.fov[0]) * u);
    WriteF(g, rv + 0xC, e.fov[1] + (f.fov[1] - e.fov[1]) * u);
    for (int k = 0; k < 3; ++k)
      WriteF(g, rv + 0x10 + 4 * k, e.eye[k] + (f.eye[k] - e.eye[k]) * u);
    WriteMtx(g, rv + 0xAC, hfr::BlendView(e.a, f.a, t));
    WriteMtx(g, rv + 0xDC, hfr::BlendView(e.b, f.b, t));
  }
  TracePath(g, s.step, t);
}

void KeepWindow(const Guest& g)
{
  s.window.resize(layout::WINDOW_END - layout::WINDOW);
  g.Data().CopyFrom(s.window.data(), layout::WINDOW, s.window.size());
  for (size_t k = 0; k < s.counters.size(); ++k)
    s.counters[k] = g.Read32(COUNTERS[k]);
}

void BackWindow(Guest& g)
{
  g.Data().CopyTo(layout::WINDOW, s.window.data(), s.window.size());
  for (size_t k = 0; k < s.counters.size(); ++k)
    g.Write32(COUNTERS[k], s.counters[k]);
}

// The manager wrapper of the frame routine (frame_replay.py) has no symbol of its own: its first words are unique.
u32 FindManager(const Guest& g)
{
  constexpr std::array<u32, 4> WORDS = {0x7C0802A6, 0x90010010, 0x39400000, 0x813F0078};
  for (u32 a = layout::IMAGE; a + 16 < layout::CONTROL; a += 4)
  {
    bool same = true;
    for (u32 k = 0; k < WORDS.size() && same; ++k)
      same = g.Read32(a + 4 * k) == WORDS[k];
    if (same)
      return a;
  }
  return 0;
}

// The image's hook before the HUD (sites.py `tags`): `stwu 1, -16(1)`, `stw 3, 8(1)`, `bl name_tags`, `lwz 3, 8(1)`.
u32 FindNameTags(const Guest& g)
{
  for (u32 a = layout::IMAGE; a + 16 < layout::CONTROL; a += 4)
    if (g.Read32(a) == 0x9421FFF0 && g.Read32(a + 4) == 0x90610008 && (g.Read32(a + 8) & 0xFC000003) == 0x48000001 &&
        g.Read32(a + 12) == 0x80610008)
    {
      const u32 word = g.Read32(a + 8) & 0x03FFFFFC;
      return a + 8 + (word >= 0x02000000 ? word - 0x04000000 : word);
    }
  return 0;
}

// The race frame the pictures between are for: running, in the race's phase, not over, not paused, not settled, drawn,
// and the cameras of the viewports (+0x49: the viewports, 2 to 4 in Versus's split screen, each screen's camera judged and
// corrected as its own, decision 47; before it one camera's corrections
// would move every screen; hfr.cpp reads it the same). The countdown (phase 0x28) too once that camera is the frame's, for
// the pictures without a step ahead only (they write nothing of the game's; a step ahead needs the race's undo log): the
// screen is at its full rate before GO instead of changing rate on the race's first step. Judge() decides as in the race.
// A replay's scrubber (ScrubOn) refuses the step ahead only: that step would run at the tick on the scrubber's play log
// (Session::rollback, whose entry for the frame is closed later, at ScrubFrame) and before the frame's exchange of the
// two moments. Without a step ahead (AURORA_RUNAHEAD_AFTER) nothing of the game's runs or is written, and both takes are
// of the play position's memory: the tick's before ScrubFrame, the drawing's after the moments are exchanged back. Which
// of the scrubber's frames get pictures, RaceAtTheDrawing says (a move of the play position gets none).
bool InTheRace(Guest& g, net::Session& ss)
{
  const u32 object = g.Read32(CAMERA_OBJECT);
  const u16 phase = g.Read16(game::PHASE_AT);
  return !(g.Read32(RUNNING) == 0 || (phase != 0x29 && !(phase == 0x28 && s.after)) || g.Read32(layout::END_OVER) != 0 ||
           g.Read32(layout::EXTRA_STEPS_AT) != 0 || (net::ScrubOn(ss) && !s.after) || ss.settled || g.Read32(PAUSE_WORD) != 0 ||
           g.Read32(layout::DRAW_SKIP) != 0 || !g.Ram(object, 0x50) || (g.Read32(object) >> 31) != 0 || g.Read8(object + 0x49) > VIEWS);
}

// A plain start (offline play: Grand Prix, Time Attack, Practice, Versus, the story's chapters): no race of ours, no
// session, and none of the image's race words. The same frame by the game's own words: MD_GAME in the race's phase, not
// paused, one to four screens (.bss 0xF75: Versus with two to four players has more; each screen's camera its own, decision 47),
// and the chase camera. The step is the game's race clock (one more after every step of the race, before the drawing).
constexpr u32 SCREENS = B + 0xF75;
bool InThePlainRace(Guest& g)
{
  const u32 object = g.Read32(CAMERA_OBJECT);
  return g.Read16(game::GAME_MODE_AT) == game::MODE_GAME && g.Read16(game::PHASE_AT) == 0x29 && g.Read8(SCREENS) >= 1 &&
         g.Read8(SCREENS) <= VIEWS && g.Read32(PAUSE_WORD) == 0 && g.Ram(object, 0x50) && (g.Read32(object) >> 31) == 0 &&
         g.Read8(object + 0x49) <= VIEWS;
}

// A frame of the course outside the race's steps (the frame pass, Run::pass_frames): the game's own mode of a race, from
// the course intro (0x27) through the countdown and the race to the results (0x2A), one screen, the game's own camera,
// drawn, not paused (a paused picture stands: nothing of it moves, and the host's own drawing over it has held pictures).
// Nothing here asks for a session, a running race or a step: what such a frame may show between two true pictures is
// decided by the two Takes alone (Begin, RaceAtTheDrawing).
constexpr u16 PHASE_INTRO = 0x27, PHASE_RESULTS = 0x2A;
bool CourseFrame(Guest& g)
{
  const u32 object = g.Read32(CAMERA_OBJECT);
  const u16 phase = g.Read16(game::PHASE_AT);
  return g.Read16(game::GAME_MODE_AT) == game::MODE_GAME && phase >= PHASE_INTRO && phase <= PHASE_RESULTS &&
         g.Read8(SCREENS) >= 1 && g.Read8(SCREENS) <= VIEWS && g.Read32(PAUSE_WORD) == 0 && g.Read32(layout::DRAW_SKIP) == 0 &&
         g.Ram(object, 0x50) && (g.Read32(object) >> 31) == 0 && g.Read8(object + 0x49) <= VIEWS &&
         g.Ram(g.Read32(CAMERA_RECORDS), 0x10C) &&
         g.Ram(g.Read32(MACHINES), 4);
}

// The game's phase as a slot of the end line's table (Report): MD_GAME's phases 0x20 to 0x2F by their last digit; slot 0
// also holds every frame of another mode or phase.
u32 PhaseSlot(const Guest& g)
{
  const u16 phase = g.Read16(game::PHASE_AT);
  return g.Read16(game::GAME_MODE_AT) == game::MODE_GAME && (phase >> 4) == 2 ? phase & 15u : 0u;
}

// A plain start's pictures between: only without a step ahead (AURORA_RUNAHEAD_AFTER, with the renderer's redraw), which
// runs nothing of the game's again and writes nothing of its memory. The step ahead needs a race's undo log and rows.
bool PlainOn()
{
  return s.on && s.after && s.redrawing && !boot::IsActive();
}

// The rows step t runs with, as NormalStep will write them: a live game's own record is its pad now, unless its input
// delay has it waiting already.
net::Row RowAhead(Guest& g, net::Session& ss, u32 t)
{
  net::Row row = net::RowFor(ss, t);
  if (!ss.playback && ss.my_index >= 0 && ss.my_inputs.find(t) == ss.my_inputs.end() && t >= net::Have(ss))
  {
    std::array<u8, net::RECORD> pad{};
    if (ss.autopilot)
    {
      pad[1] = 0x80;
      pad[5] = 1;
    }
    else
      g.CopyFrom(pad.data(), g.Read32(net::MODULE_POINTER) + net::PAD_RECORD, net::RECORD);
    std::copy(pad.begin(), pad.end(), row.begin() + ss.my_index * net::RECORD);
  }
  return row;
}

// The words the step ahead runs with, written after the frame's own step and before the step ahead's first call. All of
// them are put back: the row and the manager's mask by the undo log (RestoreTo) and Unmask, the window's by BackWindow.
void PrepareAhead(Guest& g, net::Session& ss, u32 step, u32 skip)
{
  net::WriteRow(g, ss, step, RowAhead(g, ss, step));
  g.Write32(RUN_BEFORE_AT, step + 1);  // the step counts as run before: its sounds and rumble are dropped
  g.Write32(LAST_STEP, 1);             // with the rivals' drawn offsets, as a frame's last step (smooth.py)
  for (const u32 a : COUNTERS)
    g.Write32(a, 0x100000 + step);
  const u32 manager = g.Read32(SIM_MANAGER);
  s.mask_before = g.Read32(manager + LIST_MASK);
  if (skip != 0)
    g.Write32(manager + LIST_MASK, s.mask_before | skip);
}

void Unmask(Guest& g)
{
  g.Write32(g.Read32(SIM_MANAGER) + LIST_MASK, s.mask_before);
}

bool SameBits(const void* a, const void* b, size_t n)
{
  return std::memcmp(a, b, n) == 0;
}

bool SameMachine(const Machine& a, const Machine& b)
{
  return SameBits(&a.pose, &b.pose, sizeof a.pose) && a.flags == b.flags && a.since == b.since && a.flags2 == b.flags2 &&
         SameBits(&a.speed, &b.speed, sizeof a.speed);
}

bool SameCamera(const Camera& c, const Camera& d)
{
  return c.mode == d.mode && c.follow == d.follow && c.state == d.state && SameBits(c.fov, d.fov, sizeof c.fov) &&
         SameBits(c.eye, d.eye, sizeof c.eye) && SameBits(&c.a, &d.a, sizeof c.a) && SameBits(&c.b, &d.b, sizeof c.b);
}

// Two Takes, every field bit for bit: whether the machines and whether the camera differ. Only the race's machines: the
// seats after them hold no machine, and their blocks' bytes change between the drawing and the next tick (m283, 7 racers:
// every difference the step ahead's check found there, 1382 of 3325, was in seats 7 to 29).
std::pair<bool, bool> Differ(const State& a, const State& b)
{
  bool machines = a.count != b.count;
  for (u32 i = 0; i < std::min(std::max(a.count, b.count), SEATS); ++i)
    machines |= !SameMachine(a.machine[i], b.machine[i]);
  bool camera = !SameCamera(a.camera, b.camera) || a.views != b.views;
  for (u32 v = 1; v < std::min(a.views, b.views); ++v)
    camera |= !SameCamera(a.View(v), b.View(v));
  return {machines, camera};
}

// What differs between two Takes, for the log: each machine that does and in what, the camera's fields.
std::string Differences(const State& a, const State& b, const net::Session* ss)
{
  std::string out;
  for (u32 i = 0; i < std::min(std::max(a.count, b.count), SEATS); ++i)
  {
    const Machine &x = a.machine[i], &y = b.machine[i];
    if (SameMachine(x, y))
      continue;
    bool rotation = false;
    for (int k = 0; k < 12; ++k)
      rotation |= k % 4 != 3 && !SameBits(&x.pose.m[k], &y.pose.m[k], 4);
    const bool player = ss != nullptr && std::find(ss->seats.begin(), ss->seats.end(), static_cast<int>(i)) != ss->seats.end();
    const u32 entry = layout::SMOOTH + i * SMOOTH_ENTRY;
    const Guest g(TheHost(), Data());
    out += std::format(" [seat {}{}: moved {:.4f}{}{}{}{}{}; drawn offset {} {:.3f} {:.3f} {:.3f}]", i, player ? " player" : "",
                       Move(x.pose, y.pose), rotation ? ", turned" : "",
                       x.flags != y.flags ? std::format(", flags {:08X}/{:08X}", x.flags, y.flags) : std::string(),
                       x.since != y.since ? std::format(", since {}/{}", x.since, y.since) : std::string(),
                       x.flags2 != y.flags2 ? std::format(", flags2 {:08X}/{:08X}", x.flags2, y.flags2) : std::string(),
                       !SameBits(&x.speed, &y.speed, 4) ? std::format(", speed {:.4f}/{:.4f}", x.speed, y.speed) : std::string(),
                       g.Read8(entry + SMOOTH_WRITTEN), F(g, entry + SMOOTH_OFFSET), F(g, entry + SMOOTH_OFFSET + 4),
                       F(g, entry + SMOOTH_OFFSET + 8));
  }
  if (!SameCamera(a.camera, b.camera))
  {
    const Camera &c = a.camera, &d = b.camera;
    double eye = 0;
    for (int k = 0; k < 3; ++k)
      eye += (double(d.eye[k]) - c.eye[k]) * (double(d.eye[k]) - c.eye[k]);
    out += std::format(" [camera: mode {}/{}, follow {}/{}, state {:08X}/{:08X}, eye moved {:.4f}, view turned {:.6f}]", c.mode, d.mode,
                       c.follow, d.follow, c.state, d.state, std::sqrt(eye), hfr::Arc(c.b, d.b));
  }
  return out;
}

// The comparison: what Take read from the whole step ahead against the one with the lists left out, bit for bit.
void Compare(const State& whole, const State& part, u32 step)
{
  ++s.stats.compared;
  const auto [machines, camera] = Differ(whole, part);
  s.stats.compared_machines += machines;
  s.stats.compared_camera += camera;
  if ((machines || camera) && s.stats.compared_machines + s.stats.compared_camera <= 20)
    Notice("fzgx: run ahead: step {} ahead with lists 0x{:08X} left out: {}{}differ from the whole step's", step, s.skip,
           machines ? "machines " : "", camera ? "camera " : "");
}

constexpr u32 RAM_START = 0x80000000, RAM_BYTES = 24 * 1024 * 1024, SCRATCH_START = 0xE0000000;

void LeakBefore(Guest& g)
{
  if (s.leak_log == nullptr || (s.stats.passes & 15) != 0)
    return;
  s.leak_ram.resize(RAM_BYTES);
  g.CopyFrom(s.leak_ram.data(), RAM_START, RAM_BYTES);
  const u32 size = g.GetHost().ScratchSize();
  s.leak_scratch.resize(size);
  if (const u8* scratch = g.GetHost().Scratch(); scratch != nullptr)
    std::memcpy(s.leak_scratch.data(), scratch, size);
  s.leak_armed = true;
}

void LeakAfter(Guest& g)
{
  if (!s.leak_armed)
    return;
  s.leak_armed = false;
  ++s.leak_passes;
  static std::vector<u8> now(RAM_BYTES);
  g.CopyFrom(now.data(), RAM_START, RAM_BYTES);
  if (s.leak_passes == 8)  // one pass word by word, past the display buffers: what its words are
    for (u32 k = 0; k + 4 <= RAM_BYTES && RAM_START + k < 0x81000000; k += 4)
      if (std::memcmp(&now[k], &s.leak_ram[k], 4) != 0)
      {
        u32 was, is;
        std::memcpy(&was, &s.leak_ram[k], 4);
        std::memcpy(&is, &now[k], 4);
        std::fprintf(s.leak_log, "W %08X %08X %08X\n", RAM_START + k, was, is);
      }
  if (s.leak_passes == 1)  // the undo log's untracked ranges, for telling those apart
    for (u32 r = 0, n = std::min<u32>(g.Read32(net::UNTRACKED), 4096); r < n; ++r)
      std::fprintf(s.leak_log, "U %08X %08X\n", g.Read32(net::UNTRACKED + 4 + 8 * r), g.Read32(net::UNTRACKED + 8 + 8 * r));
  for (u32 k = 0; k + 4 <= RAM_BYTES; k += 4)
    if (std::memcmp(&now[k], &s.leak_ram[k], 4) != 0)
      ++s.leak_words[(RAM_START + k) & ~0xFFu];
  if (const u8* scratch = g.GetHost().Scratch(); scratch != nullptr)
    for (u32 k = 0; k + 4 <= s.leak_scratch.size(); k += 4)
      if (std::memcmp(scratch + k, &s.leak_scratch[k], 4) != 0)
        ++s.leak_words[(SCRATCH_START + k) & ~0xFFu];
}

Matrix Four(const Mtx& m)
{
  return {m.m[0], m.m[1], m.m[2], m.m[3], m.m[4], m.m[5], m.m[6], m.m[7], m.m[8], m.m[9], m.m[10], m.m[11], 0, 0, 0, 1};
}

// How much narrower than the true picture's field of view (degrees up and down, then the picture's width over its height) a later one
// draws x and y: the two projections' ratio. 1 where either is none.
std::array<double, 2> Narrower(const float* from, const float* to)
{
  const auto half = [](float degrees) { return std::tan(double(degrees) * 3.14159265358979323846 / 360.0); };
  if (!(from[0] > 0 && from[0] < 180 && to[0] > 0 && to[0] < 180 && from[1] > 0 && to[1] > 0))
    return {1.0, 1.0};
  const double y = half(from[0]) / half(to[0]);
  return {y * from[1] / to[1], y};
}

// A correction at a picture's own field of view: it goes after the true picture's projection, which is centred, so the other field of
// view is a scale of the correction's x and y rows.
Matrix Scaled(Matrix m, const std::array<double, 2>& by)
{
  for (u32 r = 0; r < 2; ++r)
    for (u32 c = 0; c < 4; ++c)
      m[4 * r + c] = float(m[4 * r + c] * by[r]);
  return m;
}

// The pictures between the true picture and the step ahead, for the host: each machine's and the camera's correction at its fraction,
// at the field of view between the two steps' (as WriteBlend's): the true picture's alone jumped at each true picture where it changes.
// Only read from the two states kept; nothing of the game's is touched. `position`: the command stream's at the tick.
Mtx FromPose(const Pose& p)
{
  Mtx m;
  std::memcpy(m.m, p.data(), sizeof m.m);
  return m;
}

// Each seat's pose t of the way to the true step (where the true picture has it for a machine Judge kept), for the host's camera
void PosesAt(double t, std::array<Pose, SEATS>* out)
{
  for (u32 i = 0; i < SEATS; ++i)
  {
    const Mtx m = t > 0 && s.moves[i] ? hfr::BlendPose(s.now.machine[i].pose, s.ahead.machine[i].pose, t) : s.now.machine[i].pose;
    std::memcpy((*out)[i].data(), m.m, sizeof m.m);
  }
}

void SendRedraw(u64 position)
{
  const auto send_began = Tick::now();
  RedrawRequest& q = s.request;
  q.position = position;
  q.held = false;
  q.camera_held = s.camera_held && !s.host_view;
  const Mtx& view = s.host_view ? s.host_true : s.now.camera.b;
  std::memcpy(q.view.data(), view.m, sizeof view.m);
  q.machines = 0;
  for (u32 i = 0; i < SEATS; ++i)
  {
    const Mtx& m = s.now.machine[i].pose;
    if (i < s.now.count)
      q.machines |= 1u << i;
    for (int r = 0; r < 3; ++r)
      q.at[i][r] = float(double(view.m[4 * r]) * m.m[3] + double(view.m[4 * r + 1]) * m.m[7] + double(view.m[4 * r + 2]) * m.m[11] +
                         view.m[4 * r + 3]);
  }
  q.pictures = std::min(s.most, PICTURES_MOST);
  for (u32 k = 0; k < q.pictures; ++k)
  {
    RedrawPicture& p = q.picture[k];
    const double t = double(k + 1) / (q.pictures + 1);
    p.fraction = float(t);
    const double tc = s.camera_held ? 0.0 : t;  // (decision 45: a held cut's camera at the true picture's pose)
    Mtx picture_view = hfr::BlendView(s.now.camera.b, s.ahead.camera.b, tc);
    const Camera &c = s.now.camera, &d = s.ahead.camera;
    const float fov[2] = {float(c.fov[0] + (d.fov[0] - c.fov[0]) * tc), float(c.fov[1] + (d.fov[1] - c.fov[1]) * tc)};
    std::array<double, 2> by = Narrower(c.fov, fov);
    if (s.host_view)
    {
      // the host's camera at the picture's own moment, from the machines' poses there; its field of view stays the true picture's
      std::array<Pose, SEATS> poses;
      Pose v;
      PosesAt(t, &poses);
      if (s.host_camera(t, poses, &v) != HostView::VIEW)
      {
        ++s.stats.host_none;
        return;
      }
      picture_view = FromPose(v);
      by = {1.0, 1.0};
    }
    p.camera = Scaled(Four(hfr::CameraCorrection(view, picture_view)), by);
    for (u32 i = 0; i < SEATS; ++i)
      p.machine[i] = s.moves[i] ? Scaled(Four(hfr::BodyCorrection(view, picture_view, s.now.machine[i].pose,
                                                                  hfr::BlendPose(s.now.machine[i].pose, s.ahead.machine[i].pose, t))),
                                         by) :
                                  p.camera;
  }
  // split screen: each further screen's view, places and corrections from its own camera (the host's camera is screen 0's only)
  q.views = s.host_view ? 1 : std::min(s.now.views, s.ahead.views);
  for (u32 v = 1; v < q.views; ++v)
  {
    RedrawView& w = q.more[v - 1];
    const Camera &c = s.now.View(v), &d = s.ahead.View(v);
    std::memcpy(w.view.data(), c.b.m, sizeof c.b.m);
    for (u32 i = 0; i < SEATS; ++i)
    {
      const Mtx& m = s.now.machine[i].pose;
      for (int r = 0; r < 3; ++r)
        w.at[i][r] = float(double(c.b.m[4 * r]) * m.m[3] + double(c.b.m[4 * r + 1]) * m.m[7] + double(c.b.m[4 * r + 2]) * m.m[11] +
                           c.b.m[4 * r + 3]);
    }
    for (u32 k = 0; k < q.pictures; ++k)
    {
      const double t = double(k + 1) / (q.pictures + 1), tc = s.camera_held ? 0.0 : t;
      const Mtx picture_view = hfr::BlendView(c.b, d.b, tc);
      const float fov[2] = {float(c.fov[0] + (d.fov[0] - c.fov[0]) * tc), float(c.fov[1] + (d.fov[1] - c.fov[1]) * tc)};
      const std::array<double, 2> by = Narrower(c.fov, fov);
      w.camera[k] = Scaled(Four(hfr::CameraCorrection(c.b, picture_view)), by);
      for (u32 i = 0; i < SEATS; ++i)
        w.machine[k][i] = s.moves[i] ? Scaled(Four(hfr::BodyCorrection(c.b, picture_view, s.now.machine[i].pose,
                                                                       hfr::BlendPose(s.now.machine[i].pose, s.ahead.machine[i].pose, t))),
                                              by) :
                                       w.camera[k];
    }
  }
  s.redraw(q);
  ++s.stats.redraws;
  const double took = Ms(Tick::now() - send_began);
  const int split = q.views > 1 ? 1 : 0;
  s.stats.send_sum[split] += took, ++s.stats.send_count[split];
  s.stats.send_most[split] = std::max(s.stats.send_most[split], took);
}

// Held pictures (SetHostHeld): the frame's true picture held in every picture between (each correction the identity, the
// view the identity: nothing of the game's draws moves), the host's own drawing moved by its own corrections
// (RedrawRequest::held). For a frame the race's pictures cannot be made for, while the host has drawing that moves.
void SendHeld(u64 position)
{
  RedrawRequest& q = s.request;
  q.position = position;
  q.held = true;
  q.views = 1;  // (held: every screen's picture held alike)
  q.view = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
  q.machines = 0;
  q.at = {};
  const Matrix one = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  q.pictures = std::min(s.most, PICTURES_MOST);
  for (u32 k = 0; k < q.pictures; ++k)
  {
    RedrawPicture& p = q.picture[k];
    p.fraction = float(double(k + 1) / (q.pictures + 1));
    p.camera = one;
    p.machine.fill(one);
  }
  s.redraw(q);
  ++s.stats.held;
}

// The layer (runahead.h TakeLayer): the takes of the race drawn beside the shown one, by their number, the last few kept
constexpr u32 LAYER_TAKES = 8;
struct LayerTake
{
  u32 number = 0;  // 0: none
  State state;
};
std::array<LayerTake, LAYER_TAKES> s_layer{};
u32 s_layer_taken = 0;
const State* LayerTaken(u32 number)
{
  const LayerTake& t = s_layer[number % LAYER_TAKES];
  return number != 0 && t.number == number ? &t.state : nullptr;
}

// The room left in this field for what is run ahead, with the real step and all it needs after it still on time: from
// recent highs, not means, and from where this tick actually is on the wall clock.
double Room(double used_ms)
{
  return FIELD_MS - MARGIN_MS - s.cover_ms - s.late_ms - used_ms - s.real_high.Of(s.frame, REAL_MS_AT_FIRST);
}

// How many pictures fit before the next field beside the step and its drawing: none, or at least one.
u32 PicturesThatFit()
{
  if (s.force)  // (a test's, and the comparison takes the time: its passes are to have pictures in them)
    return s.most;
  const double room = Room(s.step_high.Of(s.frame, STEP_MS_AT_FIRST));
  const double one = s.picture_high.Of(s.frame, PICTURE_MS_AT_FIRST);
  s.stats.bound_step += s.step_high.Of(s.frame, STEP_MS_AT_FIRST);
  s.stats.bound_picture += one;
  s.stats.bound_real += s.real_high.Of(s.frame, REAL_MS_AT_FIRST);
  s.stats.bound_cover += s.cover_ms;
  s.stats.bound_late += s.late_ms;
  if (room < one)
    return 0;
  return std::min(s.most, static_cast<u32>(room / one));
}

// One more picture still leaves the real step on time, by what has been spent so far.
bool PictureStillFits()
{
  if (s.force)
    return true;
  return Room(Ms(Tick::now() - s.tick)) >= s.picture_high.Of(s.frame, PICTURE_MS_AT_FIRST);
}

// How late this tick is: its gap from the tick before against the usual gap (a race's frames follow the relay's clock, a
// field is not always FIELD_MS). A late one that came after pictures says by how much the costs did not cover the frame,
// which is kept in hand and falls slowly.
void PlaceTheTick(Tick::time_point now)
{
  ++s.frame;
  s.cover_ms *= 0.99;
  const double gap = s.due == Tick::time_point{} ? FIELD_MS : Ms(now - s.due);
  s.due = now;
  s.gap_high.Add(s.frame, gap);
  const double late = std::clamp(gap - s.gap_high.Of(s.frame, FIELD_MS), 0.0, GRID_LOST_MS);
  s.late_ms = late < LATE_NOTICED_MS ? 0.0 : late;
  if (s.late_ms > 0)
  {
    ++s.stats.ticks_late;
    s.stats.tick_late_most = std::max(s.stats.tick_late_most, late);
    if (s.pictures_last)
    {
      ++s.stats.ticks_late_after_pictures;
      const double kept = s.cover_spent ? std::min(late, s.spent_ms) : late;
      s.stats.cover_cut += kept < late ? 1 : 0;
      s.cover_ms = std::max(s.cover_ms, kept);
      s.stats.cover_most = std::max(s.stats.cover_most, kept);
    }
  }
  s.pictures_last = false;
}

// The pass's tick: the rate for the screen the window is on now (PicturesASecond). A change takes here, before the pass's
// pictures are planned: the pass before was made whole with its own count, this one whole with the new. Each change is
// logged once, with the screen's name and rate, so a run's log says what each screen was given.
void FollowTheScreen()
{
  if (!s.screen)
    return;
  const Screen now = s.screen();
  if (s.screen_seen && now.hz == s.on_screen.hz && now.name == s.on_screen.name)
    return;
  const u32 rate = PicturesASecond(s.asked, now.hz);
  // (a line for another screen of the same rate too, so the log names each screen the window was on; not for a rate
  // reading that wobbles within one multiple of 60: 239 and 240 are both 240)
  const bool changed = !s.screen_seen || rate != s.rate || now.name != s.on_screen.name;
  s.screen_seen = true;
  s.on_screen = now;
  if (!changed)
    return;
  s.rate = rate;
  s.most = rate / 60 - 1;
  ++s.stats.screen_changes;
  if (now.hz > 0)
    Notice("fzgx: high refresh: {} pictures/s on {} at {:g} Hz (up to {} asked)", rate, now.name.empty() ? "the screen" : now.name, now.hz,
           s.asked);
  else
    Notice("fzgx: high refresh: {} pictures/s; the screen's rate is not known (up to {} asked)", rate, s.asked);
}
}  // namespace

u32 Asked() { return s.asked; }

u32 PicturesASecond(u32 asked, double hz)
{
  const u32 setting = std::max<u32>(60, asked / 60 * 60);
  if (hz <= 0)
    return setting;
  // a rate a little under a multiple of 60 (59.94, 239.76; the system's whole 59, 239) is that multiple
  const u32 screen = static_cast<u32>(std::floor(hz * (1 + SCREEN_TOLERANCE) / 60)) * 60;
  return std::max<u32>(60, std::min(setting, screen));
}

void Start(std::function<void(float)> between, std::function<void(u32)> ran, std::function<void(const RedrawRequest&)> redraw,
           std::function<u64()> written, std::function<Screen()> screen)
{
  s.ran = std::move(ran);
  s.redraw = std::move(redraw);
  s.written = std::move(written);
  s.screen = std::move(screen);
  s.on_screen = {};
  s.screen_seen = false;
  const char* redrawing = std::getenv("AURORA_REDRAW");
  s.redrawing = redrawing != nullptr && redrawing[0] == '1' && s.redraw != nullptr;
  s.on = false;
  s.after = s.after_compare = s.after_armed = s.after_good = s.ahead_good = s.stood_armed = s.stood_good = false;
  s.stats = {};
  s.differences_said = s.next_said = 0;
  s.between = std::move(between);
  s.input_late = std::getenv("AURORA_TEST_INPUT_LATE") != nullptr;
  const char* cover_spent = std::getenv("AURORA_RUNAHEAD_COVER_SPENT");
  s.cover_spent = cover_spent != nullptr && cover_spent[0] == '1';
  if (const char* path = std::getenv("AURORA_TEST_LEAK"))
    s.leak_log = std::fopen(path, "w");
  s.force = s.leak_log != nullptr || std::getenv("AURORA_TEST_FORCE_PICTURES") != nullptr;
  if (const char* share = std::getenv("AURORA_TEST_HIGH_SHARE"))
    s_high_share = std::atof(share);
  if (const char* path = std::getenv("AURORA_TEST_INPUT_LOG"))
    s.input_log = std::fopen(path, "w");
  const char* asked = std::getenv("AURORA_RUNAHEAD");
  if (asked == nullptr || std::atoi(asked) < 120)
    return;
  s.asked = std::min<u32>(static_cast<u32>(std::atoi(asked)), 480);
  s.rate = PicturesASecond(s.asked, 0);  // (the screen's rate is asked at the first pass's tick: no window yet here)
  s.most = s.rate / 60 - 1;
  s.on = true;
  s.no_read_wait = std::getenv("AURORA_TEST_NO_READ_WAIT") != nullptr;
  s.skip = SKIP_LISTS;
  if (const char* skip = std::getenv("AURORA_RUNAHEAD_SKIP"); skip != nullptr && skip[0] != '\0')
  {
    const unsigned long v = std::strtoul(skip, nullptr, 0);
    s.skip = v == 1 ? SKIP_LISTS : static_cast<u32>(v);
  }
  s.compare = s.skip != 0 && std::getenv("AURORA_TEST_SKIP_COMPARE") != nullptr;
  const char* after = std::getenv("AURORA_RUNAHEAD_AFTER");
  s.after = s.redrawing && (after == nullptr || after[0] != '0');  // (on wherever the renderer redraws; 0: the step ahead, for tests)
  s.after_compare = !s.after && std::getenv("AURORA_TEST_AFTER_COMPARE") != nullptr;
  if (s.after)
    Notice("fzgx: run ahead: no step ahead; the machines and the camera after the true step, at its drawing (AURORA_RUNAHEAD_AFTER)");
  else if (s.after_compare)
    Notice("fzgx: run ahead: the step ahead compared with the true step's state at its drawing (AURORA_TEST_AFTER_COMPARE)");
  if (s.skip != 0)
    Notice("fzgx: run ahead: the step ahead leaves out the task lists 0x{:08X}{}", s.skip,
           s.compare ? "; each also run whole and compared (AURORA_TEST_SKIP_COMPARE)" : "");
  if (const char* path = std::getenv("AURORA_RUNAHEAD_PATH"))
    s.path = std::fopen(path, "w");
  const char* frames = std::getenv("AURORA_RUNAHEAD_FRAMES");
  s.frames = frames == nullptr || frames[0] != '0';
  s.drawn_good = s.pass_frames = false;
  s.eye_good = {};
  if (const char* path = std::getenv("AURORA_RUNAHEAD_FRAMES_LOG"))
    s.frames_log = std::fopen(path, "w");
  if (const char* path = std::getenv("AURORA_RUNAHEAD_TIMES"))
  {
    // "{t}" in the name: the steady clock in us, so that two games given one environment (a pair race) write two files
    std::string name = path;
    if (const auto at = name.find("{t}"); at != std::string::npos)
      name.replace(at, 3, std::to_string(Us(Tick::now())));
    s.times = std::fopen(name.c_str(), "w");
  }
  Notice("fzgx: run ahead: up to {} pictures a second asked for, {} between two steps at most{}", s.asked, s.most,
         s.screen ? "; the rate follows the screen the window is on" : "");
}

bool On()
{
  return s.on;
}

void SetAsked(u32 asked)
{
  if (!s.on)
    return;
  s.asked = asked == 0 ? 60 : std::min<u32>(std::max<u32>(asked, 120), 480);
  s.screen_seen = false;  // (the rate made again at the next pass's tick, with the screen's)
  if (!s.screen)
  {
    s.rate = PicturesASecond(s.asked, 0);
    s.most = s.rate / 60 - 1;
  }
  Notice("fzgx: high refresh: {} asked while running", asked == 0 ? std::string("off") : "up to " + std::to_string(s.asked));
}

void SetHostCamera(HostCamera camera)
{
  s.host_camera = std::move(camera);
}

void SetHostHeld(HostHeld held)
{
  s.host_held = std::move(held);
}

// Whether this frame's pictures between may be held ones (SetHostHeld), once the screen's rate is known for it
bool HoldWanted()
{
  return s.on && s.after && s.redrawing && s.most != 0 && s.host_held && s.host_held();
}

void HoldNext()
{
  s.hold = HoldWanted();
  s.hold_position = s.written ? s.written() : 0;
}

bool PlainDraw()
{
  return s.on && s.after && s.redrawing;
}

bool Inside()
{
  return s.inside;
}

bool Begin()
{
  if (s.input_log != nullptr)
  {
    s.logged_tick = Tick::now();
    s.logged_early = {};
  }
  s.hold = false;
  if (!s.on)
    return false;
  net::Session* ss = boot::IsBeside() ? nullptr : net::s_session.get();  // (core.h Beside: the shown plain game's)
  Guest g(TheHost(), Data());
  // (a plain start: the frame tick only when PLAIN_DRAW asked for it, boot.cpp PlainField)
  const bool plain = ss == nullptr && PlainOn();
  if ((ss == nullptr && !plain) || !g.Ram(net::MODULE_POINTER, 4) || g.Read32(net::MODULE_POINTER) != layout::MAIN_REL)
    return false;
  PlaceTheTick(Tick::now());
  const u32 step = g.Read32(plain ? game::RACE_CLOCK_AT : net::STEP);
  const bool consecutive = step == s.last_step + 1;
  const bool same_step = step == s.last_step;
  s.last_step = step;
  s.after_armed = false;
  const bool in_race = plain ? InThePlainRace(g) : InTheRace(g, *ss);
  // The frame before drew this step and ran none on (the picture stood: a pause, a moment shown again), and the game holds
  // now what that frame drew, bit for bit: the pictures between go from that true picture to this frame's step, as between
  // any two frames. Anything else that is not the next step (a jump of the step, a state that moved) has none.
  bool stood = false;
  if (s.after && !consecutive && same_step && in_race && s.stood_good && s.stood_for == step)
  {
    State now;
    Take(g, now);
    const auto [machines, camera] = Differ(s.stood_state, now);
    stood = !machines && !camera;
    s.stats.stood_differed += !stood;
  }
  s.stood_good = false;
  s.stood_armed = s.after && !consecutive;
  s.pass_stood = stood;
  s.hold_position = s.written ? s.written() : 0;
  // The frame pass: not a race frame by its step, but a frame of the course whose tick holds, bit for bit, what the frame
  // before drew (its drawing's Take, DrawnNow). The pictures between it and this frame's drawing are then as right as a
  // race frame's: the same two Takes, the same true picture held. Whether anything moved, the drawing says.
  s.pass_phase = PhaseSlot(g);
  ++s.stats.phase_frames[s.pass_phase];
  bool frames = false;
  if (s.after && s.frames && !in_race && std::exchange(s.drawn_good, false) && s.drawn_frame + 1 == s.frame && CourseFrame(g))
  {
    State now;
    Take(g, now);
    const auto [machines, camera] = Differ(s.drawn_state, now);
    frames = !machines && !camera;
    s.stats.frames_differed += !frames;
  }
  s.drawn_good = false;
  s.pass_frames = frames;
  if (!frames && (!(consecutive || stood) || !in_race))
  {
    ++s.stats.none_state;
    s.after_good = false;
    FollowTheScreen();
    s.hold = HoldWanted();  // (a cut, or out of the race: held pictures, when the host's own drawing moves)
    return false;
  }
  s.stats.frames_passes += frames;
  FollowTheScreen();
  s.hold = HoldWanted();  // (the race's request may still fail at the drawing: Judge, the host's camera)
  if (s.most == 0)  // the screen shows 60 a second: the game's own pictures, nothing between, no request
  {
    ++s.stats.none_screen;
    s.after_good = false;
    return false;
  }
  ++s.stats.passes;
  s.pass_at = Tick::now();
  s.request_at = {};
  if (s.after || s.after_compare)
  {
    // what DRAW_ASK = 1 took in the frame before against this tick's: the drawing and the main loop's tail between them
    State tick;
    Take(g, tick);
    if (s.after_good && s.after_for == step)
    {
      const auto [machines, camera] = Differ(s.after_state, tick);
      ++s.stats.next_compared;
      s.stats.next_machines += machines;
      s.stats.next_camera += camera;
      if ((machines || camera) && s.next_said++ < 10)
        Notice("fzgx: run ahead: step {} taken at its drawing differs from the next tick's:{}", step, Differences(s.after_state, tick, ss));
    }
    s.after_good = false;
    s.after_armed = true;
    s.after_tick_step = step;
    s.tick_position = s.written ? s.written() : 0;
  }
  if (s.after)
  {
    // No step ahead: picture N's machines and camera now, the true step's at its drawing (TimeTheDrawing). The input goes at the
    // frame's own step, as at 60 pictures a second; nothing of the game's is written or undone here.
    s.tick = Tick::now();
    s.spent_ms = 0;
    if (s.times != nullptr)
      std::fprintf(s.times, "P,%u,%lld,%u,%.2f,%.2f,%.2f,%.2f\n", step, Us(s.due), s.most, 0.0, s.real_high.Of(s.frame, REAL_MS_AT_FIRST),
                   s.cover_ms, s.late_ms);
    Take(g, s.now);
    TracePath(g, step, 0);
    s.ahead_good = false;
    return false;
  }
  // Everything below moves the frame's own step later in the field; the input does not wait for it.
  if (!s.input_late)
  {
    net::SendInputBeforeRunAhead(g, *ss, step);
    ++s.stats.input_sent_early;
    if (s.input_log != nullptr)
      s.logged_early = Tick::now();
  }
  // the real step and its drawing, as they cost lately: from the step after the tick before to the drawing's end
  u32 fit = PicturesThatFit();
  if (s.redrawing && !s.force)  // a picture costs this thread nothing: only the step ahead has to fit
    fit = Room(s.step_high.Of(s.frame, STEP_MS_AT_FIRST)) >= 0 ? s.most : 0;
  s.tick = Tick::now();
  if (s.times != nullptr)
    std::fprintf(s.times, "P,%u,%lld,%u,%.2f,%.2f,%.2f,%.2f\n", step, Us(s.due), fit, s.step_high.Of(s.frame, STEP_MS_AT_FIRST),
                 s.real_high.Of(s.frame, REAL_MS_AT_FIRST), s.cover_ms, s.late_ms);
  s.spent_ms = 0;
  if (fit == 0)
  {
    ++s.stats.none_time;
    return false;
  }
  if (s.manager == 0)
  {
    s.manager = FindManager(g);
    s.name_tags = FindNameTags(g);
    if (s.manager == 0)
    {
      Notice("fzgx: run ahead: the step wrapper is not in the image: off");
      s.on = false;
      return false;
    }
  }
  // A race's undo log when it has one; a playback that runs straight has this file's own.
  if (ss->rollback.Active())
  {
    if (s.own.Active())
      s.own.Stop();
    s.log = &ss->rollback;
  }
  else
  {
    if (!s.own.Active())
      s.own.Start(g);
    s.log = &s.own;
  }
  s.step = step;
  s.index = 0;
  s.pictures = fit;
  s.picture = 0;
  s.inside = true;
  s.pictures_last = true;
  s.began = Tick::now();
  s.rng_before = g.Read32(game::DOL_RNG);
  Take(g, s.now);
  TracePath(g, step, 0);
  if (s.ahead_good && s.ahead_for == step)
  {
    double most = 0;
    for (u32 i = 0; i < SEATS; ++i)
      most = std::max(most, Move(s.ahead.machine[i].pose, s.now.machine[i].pose));
    ++s.stats.ahead_checked;
    s.stats.ahead_wrong += most != 0;
    s.stats.ahead_most = std::max(s.stats.ahead_most, most);
  }
  s.ahead_good = false;
  LeakBefore(g);
  s.began = Tick::now();
  KeepWindow(g);
  s.log->SaveStep(g, step, true);
  if (s.log == &s.own)
    s.own.Final(step);
  s.second = false;
  // the comparison runs the whole step first in even passes, the one with the lists left out first in odd ones (the
  // second run of a pass finds the caches warm); the second run is the one kept
  s.part_first = s.compare && (s.stats.passes & 1) != 0;
  PrepareAhead(g, *ss, step, s.compare && !s.part_first ? 0 : s.skip);
  s.second_began = Tick::now();
  s.stage = Stage::AHEAD_MANAGER;
  return true;
}

bool Next(u32 returned, Call* call)
{
  Guest g(TheHost(), Data());
  switch (s.stage)
  {
  case Stage::OFF:
    return false;
  case Stage::AHEAD_MANAGER:
    s.stage = Stage::AHEAD_STEP;
    *call = {T + 0x435C, g.Read32(SIM_MANAGER)};
    return true;
  case Stage::AHEAD_STEP:
    if (s.index == 0)
    {
      s.index = 1;
      *call = {s.manager, 0};
      return true;
    }
    {
      s.index = 0;
      const auto ran = Tick::now();
      if (s.compare && !s.second)
      {
        // the first run taken and undone; the same step again the other way
        (s.part_first ? s.stats.compared_part_ms : s.stats.compared_whole_ms) += Ms(ran - s.second_began);
        Take(g, s.whole);
        s.log->SaveStep(g, s.step + 1, false);
        s.log->RestoreTo(g, s.step + 1, s.step);
        Unmask(g);
        BackWindow(g);
        s.second = true;
        PrepareAhead(g, *net::s_session, s.step, s.part_first ? 0 : s.skip);
        s.second_began = Tick::now();
        *call = {T + 0x435C, g.Read32(SIM_MANAGER)};
        return true;
      }
      s.ran(s.step);
      Take(g, s.ahead);
      s.ahead_pass = s.stats.passes;
      if (s.compare)
      {
        (s.part_first ? s.stats.compared_whole_ms : s.stats.compared_part_ms) += Ms(ran - s.second_began);
        Compare(s.whole, s.ahead, s.step);  // (which of the two is which does not matter to it)
      }
      s.ahead_good = true;
      s.ahead_for = s.step + 1;
      s.log->SaveStep(g, s.step + 1, false);
      s.log->RestoreTo(g, s.step + 1, s.step);
      Unmask(g);
      BackWindow(g);
      const auto undone = Tick::now();
      s.stats.step_sum += Ms(ran - s.began);
      if (s.times != nullptr)
        std::fprintf(s.times, "A,%u,%lld,%lld\n", s.step, Us(s.began), Us(undone));
      s.stats.undo_sum += Ms(undone - ran);
      s.step_ms.Add(Ms(undone - s.began));
      s.step_high.Add(s.frame, Ms(undone - s.began));
      s.spent_ms += Ms(undone - s.began);
      Note(s.stats.step_hist, Ms(undone - s.began));
      Judge();
      if (s.redrawing)
      {
        s.request_at = Tick::now();
        SendRedraw(s.written ? s.written() : 0);
        LeakAfter(g);
        s.log->SaveAgain(s.step);
        s.inside = false;
        s.stage = Stage::OFF;
        return false;
      }
      s.picture = 1;
      s.began = Tick::now();
      if (!PictureStillFits() || !ChooseBlend())
      {
        ++s.stats.none_time;
        ++s.stats.stopped_after_ahead;
        LeakAfter(g);
        s.log->SaveAgain(s.step);
        s.inside = false;
        s.stage = Stage::OFF;
        return false;
      }
      WriteBlend(g, s.blend);
      g.Write32(MUTE, 1);
      s.stage = Stage::PICTURE;
      s.index = 0;
      s.tags_done = false;
    }
    [[fallthrough]];
  case Stage::PICTURE:
    if (s.index < PICTURE.size() && PICTURE[s.index].after == After::NOTHING && s.index > 0 &&
        PICTURE[s.index - 1].after == After::SKIP_TWO_IF_ZERO && returned == 0)
      s.index += 2;
    if (s.index < PICTURE.size())
    {
      const Draw& d = PICTURE[s.index];
      if (d.at == CALL_HUD && !s.tags_done)
      {
        // the name tags, as the image's hook does before the HUD
        s.tags_done = true;
        if (s.name_tags != 0)
        {
          *call = {s.name_tags, 0};
          return true;
        }
      }
      if (d.at == CALL_HUD && g.Read8(HUD_OFF) != 0)
        ++s.index;
      const Draw& e = PICTURE[s.index];
      *call = {e.at, e.at == T + 0x435C ? g.Read32(DRAW_MANAGER) : e.r3};
      ++s.index;
      return true;
    }
    // The frame begin keeps the read pointer of the list being read for the next time it hands it over, so the GP must
    // be done with it: a pointer kept early has the GP read the end of an old list again as if it were new, and decode
    // garbage (Unknown Opcode, the draw-done lost, the game's watchdog reboots). The main loop's own wait comes before
    // its frame begin; here the true picture's list is still being read.
    if (!s.no_read_wait)
    {
      s.stage = Stage::READ;
      *call = {DRAW_DONE_WAIT, 0};
      return true;
    }
    [[fallthrough]];
  case Stage::READ:
    s.between(static_cast<float>(s.blend));
    s.stage = Stage::BEGIN;
    *call = {FRAME_BEGIN, 0};
    return true;
  case Stage::BEGIN:
    s.stage = Stage::WAIT;
    s.waiting = Tick::now();
    *call = {DRAW_DONE_WAIT, 0};
    return true;
  case Stage::WAIT:
  {
    const auto drawn = Tick::now();
    if (g.Read32(game::DOL_RNG) != s.rng_before)
      ++s.stats.rng_moved;
    s.log->SaveStep(g, s.step + 1, false);
    s.log->RestoreTo(g, s.step + 1, s.step);
    BackWindow(g);
    const auto undone = Tick::now();
    s.stats.draw_sum += Ms(drawn - s.began);
    s.stats.restore_sum += Ms(undone - drawn);
    s.picture_ms.Add(Ms(undone - s.began));
    s.picture_high.Add(s.frame, Ms(undone - s.began));
    s.spent_ms += Ms(undone - s.began);
    s.stats.wait_sum += Ms(drawn - s.waiting);
    Note(s.stats.draw_hist, Ms(undone - s.began));
    ++s.stats.pictures;
    ++s.picture;
    if (s.picture <= s.pictures && PictureStillFits() && ChooseBlend())
    {
      s.began = Tick::now();
      WriteBlend(g, s.blend);
      g.Write32(MUTE, 1);
      s.stage = Stage::PICTURE;
      s.index = 0;
      s.tags_done = false;
      return Next(0, call);
    }
    LeakAfter(g);
    s.log->SaveAgain(s.step);
    s.inside = false;
    s.stage = Stage::OFF;
    return false;
  }
  }
  return false;
}

void NoteInputSent(u32 step, bool changed)
{
  if (s.logged_early != Tick::time_point{} && s.input_log != nullptr)
    s.stats.input_changed += changed;
  if (s.input_log == nullptr || s.logged_step == step)
    return;
  s.logged_step = step;
  const auto us = [](Tick::time_point t) {
    return std::chrono::duration_cast<std::chrono::microseconds>(t.time_since_epoch()).count();
  };
  std::fprintf(s.input_log, "%u,%lld,%lld,%lld,%d\n", step, static_cast<long long>(us(s.logged_tick)),
               static_cast<long long>(s.logged_early == Tick::time_point{} ? 0 : us(s.logged_early)),
               static_cast<long long>(us(Tick::now())), changed ? 1 : 0);
}

namespace
{
// AURORA_RUNAHEAD_FRAMES_LOG=<file> (a measuring tool): each pass's camera at its drawing, as Judge read it:
// frame,phase,step,frame pass,mode,follow,state,eye's move,followed machine's move,view's turn,the host's view,judged (always 1: Judge holds every cut since decision 45),
// the field of view before/after,its second word
void FramesLog(const Guest& g, u32 step)
{
  if (s.frames_log == nullptr)
    return;
  const Camera &c = s.now.camera, &d = s.ahead.camera;
  double eye = 0;
  for (int k = 0; k < 3; ++k)
    eye += (double(d.eye[k]) - c.eye[k]) * (double(d.eye[k]) - c.eye[k]);
  const double followed = d.follow < SEATS ? Move(s.now.machine[d.follow].pose, s.ahead.machine[d.follow].pose) : -1;
  std::fprintf(s.frames_log, "%u,%X,%u,%d,%u/%u,%u/%u,%08X/%08X,%.4f,%.4f,%.6f,%d,%d,%.4f/%.4f,%.4f\n", s.frame, g.Read16(game::PHASE_AT), step,
               s.pass_frames ? 1 : 0, c.mode, d.mode, c.follow, d.follow, c.state, d.state, std::sqrt(eye), followed,
               hfr::Arc(c.b, d.b), s.host_view ? 1 : 0, 1, c.fov[0], d.fov[0], d.fov[1]);
}

// A frame that is not a pass's (or ran no step): the state it draws, when the race's chase camera is there to take. Whether
// it is a race frame is the next tick's to say (InTheRace there, and the same state bit for bit).
void TakeTheStanding(Guest& g, u32 step)
{
  const u32 object = g.Read32(CAMERA_OBJECT);
  s.stood_good = s.after && g.Ram(object, 0x50) && g.Ram(g.Read32(CAMERA_RECORDS), 0x10C) && g.Ram(g.Read32(MACHINES), 4);
  if (!s.stood_good)
    return;
  Take(g, s.stood_state);
  s.stood_for = step;
}

// DRAW_ASK = 1: every step of the frame has run (and the race clock, the `done` passes, the mode's HUD passes), none of the
// next picture's drawing yet. Whether the tick's pass is still for a race frame that moved on; the Take; the comparison.
void RaceAtTheDrawing();
void DrawnNow();
void AtTheDrawing()
{
  // the race's own pictures between, or held ones in their place (Begin: s.hold) when they were not sent
  const bool hold = std::exchange(s.hold, false);
  const u64 sent = s.stats.redraws;
  RaceAtTheDrawing();
  DrawnNow();
  if (hold && !s.inside && s.stats.redraws == sent)
    SendHeld(s.hold_position);
}

// What this frame draws, for the tick after it (Begin's frame pass): every frame of the course, whatever came of its own pass
void DrawnNow()
{
  s.drawn_good = false;
  if (!s.after || !s.frames || s.inside)
    return;
  Guest g(TheHost(), Data());
  if ((boot::IsBeside() || net::s_session == nullptr) && !PlainOn())
    return;
  if (!g.Ram(net::MODULE_POINTER, 4) || g.Read32(net::MODULE_POINTER) != layout::MAIN_REL || !CourseFrame(g))
    return;
  Take(g, s.drawn_state);
  s.drawn_frame = s.frame;
  s.drawn_good = true;
}

void RaceAtTheDrawing()
{
  if (s.inside)
    return;
  net::Session* ss = boot::IsBeside() ? nullptr : net::s_session.get();  // (core.h Beside: the shown plain game's)
  Guest g(TheHost(), Data());
  const bool plain = ss == nullptr && PlainOn();
  if (ss == nullptr && !plain)
    return;
  if (!s.after_armed)
  {
    // a frame without a pass: what it draws, for the tick after it (Begin: the picture stood)
    if (s.stood_armed)
      TakeTheStanding(g, g.Read32(plain ? game::RACE_CLOCK_AT : net::STEP));
    s.stood_armed = false;
    return;
  }
  s.after_armed = false;
  const auto now = Tick::now();
  const u32 step = g.Read32(plain ? game::RACE_CLOCK_AT : net::STEP);
  const u32 steps = step - s.after_tick_step;
  ++s.stats.after_steps[std::min<u32>(steps, 4)];
  const double ask_ms = Ms(now - s.pass_at);
  s.stats.after_ask_sum += ask_ms;
  ++s.stats.after_ask;
  Note(s.stats.after_ask_hist, ask_ms);
  if (s.after_compare)
  {
    const u64 position = s.written ? s.written() : 0;
    if (position == s.tick_position)
      ++s.stats.positions_same;
    else
    {
      ++s.stats.positions_moved;
      s.stats.positions_most = std::max<u64>(s.stats.positions_most, position - s.tick_position);
    }
    if (s.request_at != Tick::time_point{})
    {
      s.stats.request_sum += Ms(s.request_at - s.pass_at);
      ++s.stats.request_count;
    }
  }
  // A replay's scrubber: pictures between only when the play position ran the next step from the picture before. Any
  // other move (a jump, a scrub, R or L held, a step back) brings memory from a key or the front edge's log, in which no
  // presentation task has run (scrub_move.cpp): its picture is drawn as it is, with none between it and the one before.
  // (Paused, the play step is the one before again: no step since the tick, and the resume is a picture that stood.)
  const u32 most = s.pass_stood || (!plain && net::ScrubOn(*ss)) ? 1u : 30u;
  if (s.pass_frames)
  {
    // A frame pass: still a frame of the course in the tick's phase (a change of phase is a cut of the game's own), and
    // the step where a frame can have taken it (none, or as a race frame's: a scrubber's jump or a step back is neither).
    // No step is asked for: what moved since the tick is what the pictures between show, and a frame in which nothing
    // taken moved (a picture that stands) has none to show.
    if (steps > most || !CourseFrame(g) || PhaseSlot(g) != s.pass_phase)
    {
      ++s.stats.frames_off;
      return;
    }
    Take(g, s.after_state);
    const auto [machines, camera] = Differ(s.now, s.after_state);
    if (!machines && !camera)
    {
      ++s.stats.frames_still;
      return;
    }
  }
  else
  {
    if (steps == 0 || steps > most || !(plain ? InThePlainRace(g) : InTheRace(g, *ss)))
    {
      (steps == 0 ? s.stats.after_no_step : s.stats.after_off) += 1;
      if (steps == 0)  // the first frame of a standing picture
        TakeTheStanding(g, step);
      return;
    }
    Take(g, s.after_state);
    s.after_good = true;
    s.after_for = step;
  }
  if (s.times != nullptr)
    std::fprintf(s.times, "R,%u,%lld,%lld,%u\n", s.after_tick_step, Us(s.pass_at), Us(now), steps);
  if (s.after_compare)
  {
    // the step ahead of this pass ran the same step as the frame's own: its Take against this one
    if (s.ahead_good && s.ahead_pass == s.stats.passes && s.ahead_for == step)
    {
      const auto [machines, camera] = Differ(s.ahead, s.after_state);
      ++s.stats.after_compared;
      s.stats.after_machines += machines;
      s.stats.after_camera += camera;
      for (u32 i = 0; i < std::min(s.after_state.count, SEATS); ++i)
        s.stats.after_most = std::max(s.stats.after_most, Move(s.ahead.machine[i].pose, s.after_state.machine[i].pose));
      if ((machines || camera) && s.differences_said++ < 20)
        Notice("fzgx: run ahead: step {} ahead differs from the true step at its drawing:{}", s.after_tick_step,
               Differences(s.ahead, s.after_state, ss));
    }
    return;
  }
  s.ahead = s.after_state;
  s.host_view = false;
  if (s.host_camera)
  {
    std::array<Pose, SEATS> poses;
    Pose v;
    for (u32 i = 0; i < SEATS; ++i)
      std::memcpy(poses[i].data(), s.now.machine[i].pose.m, sizeof poses[i]);
    const HostView h = s.host_camera(0.0, poses, &v);
    if (h == HostView::NONE)
    {
      ++s.stats.host_none;
      return;
    }
    s.host_view = h == HostView::VIEW;
    if (s.host_view)
      s.host_true = FromPose(v);
  }
  Judge();
  FramesLog(g, step);
  if (s.camera_held)
  {
    ++s.stats.camera_held;
    ++s.stats.phase_held[s.pass_phase];
  }
  const u64 sent = s.stats.redraws;
  SendRedraw(s.tick_position);
  if (s.stats.redraws == sent)  // (the host's camera had no view for a picture)
    return;
  ++s.stats.after_requests;
  ++s.stats.phase_requests[s.pass_phase];
  s.stats.host_views += s.host_view;
  s.stats.after_stood += s.pass_stood;
}
}  // namespace

u64 CameraCuts() { return s.stats.host_none; }

void TimeTheDrawing(u32 value)
{
  if (value == 1 && s.on)
    AtTheDrawing();
  // the image's DRAW_ASK: 2 the drawing has ended. From the tick's end to here, the real step and its drawing.
  if (value == 2 && s.on && s.stage == Stage::OFF && s.tick != Tick::time_point{})
  {
    const double ms = Ms(Tick::now() - s.tick);
    if (s.times != nullptr)
      std::fprintf(s.times, "D,%u,%lld,%lld\n", s.last_step, Us(s.tick), Us(Tick::now()));
    s.real_ms.Add(std::max(0.0, ms - s.spent_ms));
    s.real_high.Add(s.frame, std::max(0.0, ms - s.spent_ms));
    s.stats.tick_real_sum += std::max(0.0, ms - s.spent_ms);
    ++s.stats.tick_real;
    s.tick = {};
  }
}

// The end line's table by the game's phase: frames ticked, those given pictures between, camera cuts
std::string Phases()
{
  const Stats& t = s.stats;
  std::string by;
  for (u32 k = 0; k < 16; ++k)
    if (t.phase_frames[k] != 0)
      by += std::format("{}{} {}/{} ({} held)", by.empty() ? "" : ", ", k == 0 ? std::string("other") : std::format("0x2{:X}", k),
                        t.phase_requests[k], t.phase_frames[k], t.phase_held[k]);
  return std::format("fzgx: run ahead: frames with pictures between of the frames ticked, by the game's phase: {}; frames of the course outside "
                     "the race's steps{}: {} passes, {} ticks not what the frame before drew, {} in which nothing moved, {} gone by the drawing\n",
                     by.empty() ? "none" : by, s.frames ? "" : " (off: AURORA_RUNAHEAD_FRAMES=0)", t.frames_passes, t.frames_differed,
                     t.frames_still, t.frames_off);
}

std::string Report()
{
  if (s.input_log != nullptr)
  {
    std::fclose(s.input_log);
    s.input_log = nullptr;
  }
  if (s.leak_log != nullptr)
  {
    std::fprintf(s.leak_log, "# passes compared %llu; address,words differed over them\n", static_cast<unsigned long long>(s.leak_passes));
    for (const auto& [at, words] : s.leak_words)
      std::fprintf(s.leak_log, "%08X,%u\n", at, words);
    std::fclose(s.leak_log);
    s.leak_log = nullptr;
  }
  if (!s.on)
    return {};
  const Stats& t = s.stats;
  const double steps = std::max<double>(1, static_cast<double>(t.passes - t.none_time));
  const double pics = std::max<double>(1, static_cast<double>(t.pictures));
  if (s.path != nullptr)
    std::fflush(s.path);
  const double asked = std::max<double>(1, static_cast<double>(t.passes));
  const auto share = [](u64 a, u64 n) { return n == 0 ? 0.0 : 100.0 * static_cast<double>(a) / static_cast<double>(n); };
  const std::string after =
      !s.after && !s.after_compare ? std::string() :
      std::format("fzgx: run ahead: {}: {} requests at the drawing, {} passes with no step since the tick, {} out of the race by then; "
                  "{} of the requests after a picture that stood ({} more had moved since it); steps "
                  "between the tick and the drawing 0/1/2/3/more {}/{}/{}/{}/{}; the tick to the drawing {:.2f} ms ({}){}\n",
                  s.after ? "after the true step (AURORA_RUNAHEAD_AFTER)" : "compared (AURORA_TEST_AFTER_COMPARE)", t.after_requests,
                  t.after_no_step, t.after_off, t.after_stood, t.stood_differed, t.after_steps[0], t.after_steps[1], t.after_steps[2], t.after_steps[3], t.after_steps[4],
                  t.after_ask_sum / std::max<double>(1, static_cast<double>(t.after_ask)), Percentiles(t.after_ask_hist),
                  t.request_count ? std::format(", to the request in the tick {:.2f} ms", t.request_sum / static_cast<double>(t.request_count))
                                  : std::string()) +
          std::format("fzgx: run ahead: taken at the drawing against the next tick: {} compared, machines differed {}, camera differed {}\n",
                      t.next_compared, t.next_machines, t.next_camera) +
          Phases() +
          (s.host_camera ? std::format("fzgx: run ahead: the host's own camera drawn in {} requests; {} passes with none of its views\n",
                                       t.host_views, t.host_none)
                         : std::string()) +
          (s.after_compare ? std::format("fzgx: run ahead: the step ahead against the true step at its drawing, bit for bit: {} compared, machines "
                                         "differed {} ({:.1f}%), camera differed {}, a machine by at most {:.4f}; the command stream's position "
                                         "at the tick and at the drawing: {} the same, {} moved (by at most {})\n",
                                         t.after_compared, t.after_machines, share(t.after_machines, t.after_compared), t.after_camera,
                                         t.after_most, t.positions_same, t.positions_moved, t.positions_most)
                           : std::string());
  return after + std::format("fzgx: run ahead: {} requests of pictures to the renderer (AURORA_REDRAW {})\n", t.redraws, s.redrawing ? "on" : "off") +
         std::format("fzgx: run ahead: the bounds on average: step {:.2f}, picture {:.2f}, real {:.2f}, kept in hand {:.2f}, tick late {:.2f} ms\n",
                     t.bound_step / asked, t.bound_picture / asked, t.bound_real / asked, t.bound_cover / asked, t.bound_late / asked) +
         std::format("fzgx: run ahead: ticks late on the wall clock {} ({} after pictures), by at most {:.2f} ms; most kept in hand {:.2f} ms; stopped after the step ahead {}\n",
                     t.ticks_late, t.ticks_late_after_pictures, t.tick_late_most, t.cover_most, t.stopped_after_ahead) +
         (s.cover_spent ? std::format("fzgx: run ahead: kept in hand up to the pass's own spent ms (AURORA_RUNAHEAD_COVER_SPENT): {} late ticks kept less than whole\n", t.cover_cut) : std::string()) +
         std::format("fzgx: run ahead: input sent at the tick {} times; the pad record differed later {} times\n", t.input_sent_early, t.input_changed) +
         std::format("fzgx: run ahead: step ahead against the true step: {} compared, {} differed, by at most {:.4f}\n", t.ahead_checked, t.ahead_wrong, t.ahead_most) +
         std::format("fzgx: run ahead: task lists left out of the step ahead 0x{:08X}\n", s.skip) +
         (s.compare ? std::format("fzgx: run ahead: the step ahead whole against with the lists left out: {} compared, machines differed {}, camera differed {}; "
                                  "a step ahead whole {:.3f} ms, with the lists left out {:.3f} ms (the same pass, one after the other, in turn first)\n",
                                  t.compared, t.compared_machines, t.compared_camera, t.compared_whole_ms / std::max<double>(1, t.compared),
                                  t.compared_part_ms / std::max<double>(1, t.compared))
                    : std::string()) +
         (s.screen ? std::format("fzgx: high refresh: the rate followed the screen: {} change{}, {} passes at 60 (the game's own pictures), last {} pictures/s on {} at {:g} Hz\n",
                                 t.screen_changes, t.screen_changes == 1 ? "" : "s", t.none_screen, s.rate,
                                 s.on_screen.name.empty() ? "the screen" : s.on_screen.name, s.on_screen.hz)
                   : std::string()) +
         std::format("fzgx: run ahead: up to {} pictures a second asked for, {} drawn: {} passes in the race, {} with no room in time, {} out of the race or not next, "
                     "{} camera cuts held (decision 45); {} pictures between; {} held requests (the race held, the host's drawing moving); a step ahead {:.2f} ms + its undo {:.2f} ms ({}); a picture {:.2f} ms, of it the draw-done wait {:.2f}, + its undo {:.2f} ms ({}); "
                     "the real step and its drawing {:.2f} ms; {} machines kept for a jump; pictures that moved the executable's generator (undone): {}",
                     s.asked, s.rate, t.passes, t.none_time, t.none_state, t.camera_held, t.pictures, t.held, t.step_sum / steps, t.undo_sum / steps,
                     Percentiles(t.step_hist), t.draw_sum / pics, t.wait_sum / pics, t.restore_sum / pics, Percentiles(t.draw_hist),
                     t.tick_real ? t.tick_real_sum / static_cast<double>(t.tick_real) : 0.0, t.kept, t.rng_moved) +
         std::format("\nfzgx: run ahead: the requests' sends (the game's thread): one screen {} at {:.3f} ms (most {:.3f}), split screen {} at "
                     "{:.3f} ms (most {:.3f})",
                     t.send_count[0], t.send_count[0] ? t.send_sum[0] / static_cast<double>(t.send_count[0]) : 0.0, t.send_most[0],
                     t.send_count[1], t.send_count[1] ? t.send_sum[1] / static_cast<double>(t.send_count[1]) : 0.0, t.send_most[1]);
}

void TakeLayer(u32 number)
{
  if (number == 0)
    return;
  const Guest g(TheHost(), Data());
  LayerTake& t = s_layer[number % LAYER_TAKES];
  Take(g, t.state);
  t.number = number;
  s_layer_taken = number;
}

void ForgetLayer()
{
  s_layer.fill({});
  s_layer_taken = 0;
}

// As SendRedraw's pictures, between the layer's two takes: its camera's view blended (BlendView), each machine's pose blended
// (BlendPose) unless it jumped (MachineMoves), each picture at its own field of view (Narrower)
bool LayerFor(u32 number, const RedrawRequest& q, LayerRequest* out)
{
  const State* now = LayerTaken(number);
  const State* ahead = LayerTaken(number + 1);
  if (now == nullptr || ahead == nullptr || q.held)
    return false;
  const Mtx& view = now->camera.b;
  out->view = {view.m[0], view.m[1], view.m[2], view.m[3], view.m[4], view.m[5],
               view.m[6], view.m[7], view.m[8], view.m[9], view.m[10], view.m[11]};
  out->machines = 0;
  std::array<bool, SEATS> moves{};
  for (u32 i = 0; i < SEATS; ++i)
  {
    const Mtx& m = now->machine[i].pose;
    if (i < now->count)
      out->machines |= 1u << i;
    moves[i] = MachineMoves(now->machine[i], ahead->machine[i]);
    for (int r = 0; r < 3; ++r)
      out->at[i][r] = float(double(view.m[4 * r]) * m.m[3] + double(view.m[4 * r + 1]) * m.m[7] +
                            double(view.m[4 * r + 2]) * m.m[11] + view.m[4 * r + 3]);
  }
  out->pictures = std::min(q.pictures, PICTURES_MOST);
  for (u32 k = 0; k < out->pictures; ++k)
  {
    LayerPicture& p = out->picture[k];
    const double t = q.picture[k].fraction;
    const Camera &c = now->camera, &d = ahead->camera;
    const Mtx picture_view = hfr::BlendView(c.b, d.b, t);
    const float fov[2] = {float(c.fov[0] + (d.fov[0] - c.fov[0]) * t), float(c.fov[1] + (d.fov[1] - c.fov[1]) * t)};
    const std::array<double, 2> by = Narrower(c.fov, fov);
    p.camera = Scaled(Four(hfr::CameraCorrection(view, picture_view)), by);
    for (u32 i = 0; i < SEATS; ++i)
      p.machine[i] = moves[i] ? Scaled(Four(hfr::BodyCorrection(view, picture_view, now->machine[i].pose,
                                                                hfr::BlendPose(now->machine[i].pose, ahead->machine[i].pose, t))),
                                       by) :
                                p.camera;
  }
  return true;
}

void Stop()
{
  if (s.own.Active())
    s.own.Stop();
  if (s.path != nullptr)
    std::fclose(s.path);
  s.path = nullptr;
  if (s.times != nullptr)
    std::fclose(s.times);
  s.times = nullptr;
  if (s.frames_log != nullptr)
    std::fclose(s.frames_log);
  s.frames_log = nullptr;
  s.drawn_good = s.pass_frames = false;
  s.eye_good = {};
  s.log = nullptr;
  s.stage = Stage::OFF;
  s.inside = false;
  s.last_step = 0xFFFFFFFF;
  s.after_armed = s.after_good = s.ahead_good = s.stood_armed = s.stood_good = false;
}
}  // namespace fzgx::runahead
