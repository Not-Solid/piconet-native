// The advanced spectator controls: who a watcher
// follows, with which camera, and what the pad and the overlay's mouse may do, for three kinds of watcher: a pure
// spectator, a replay, and a racer who is out of a live race (knocked out). This is the decision alone, as plain
// numbers with no game in it, so that the pad's mapping, the leader and the closest battle, the next racer in race
// order and the knocked-out racer's restriction are tested without one (tests/test_spectator.cpp). The session that
// applies it to the game (spectator_frame.cpp) reads the racers and the pad once a displayed frame and asks it.
//
// Picture only by design: a choice here is a racer to follow, a camera kind, an overlay shown or not, and for those
// who may scrub a move of the replay scrubber's play position. Nothing simulated is ever touched.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace fzgx::spectator
{
using u16 = std::uint16_t;
using u32 = std::uint32_t;

constexpr u32 MOST = 30;           // racers in a race
constexpr u32 NOBODY = 0xFFFFFFFF;

// Who watches. Only a pure spectator and a replay may scrub: a knocked-out racer stays at live (no pause, no scrub;
// they close the window when done).
enum class Role
{
  Spectator,
  Replay,
  KnockedOut,
};
bool MayScrub(Role role);

// The pad as the game reads it (PADStatus, main.rel .bss 0x998), the player's own controls as the launcher maps
// them onto the GameCube's.
constexpr u16 PAD_LEFT = 0x0001, PAD_RIGHT = 0x0002, PAD_DOWN = 0x0004, PAD_UP = 0x0008;
constexpr u16 PAD_Z = 0x0010, PAD_R = 0x0020, PAD_L = 0x0040;
constexpr u16 PAD_A = 0x0100, PAD_B = 0x0200, PAD_X = 0x0400, PAD_Y = 0x0800, PAD_START = 0x1000;
struct Pad
{
  u16 buttons = 0;
  int cstick_y = 0;  // signed, up positive (PADStatus +5)
  int stick_x = 0;   // signed, right positive, as the game keeps it after PADClamp (PADStatus +2; practice.h's stick)
};
constexpr int CSTICK_PUSHED = 40;  // the C-stick counts as pushed from here (frame_speccontrols.py's STICK)

// The camera kinds, in the order D-pad down goes through them (up goes back). Chase: the game's chase camera behind
// the followed racer, its views 1 to 3. Course: the course's own TV cameras (its camera files). Auto: the game's
// automatic TV shots. Fixed: the game's four manual shot types, each with its variants (the C-stick picks one).
// FirstPerson: the chase camera's view 0, a chase kind like the others; the last in the order, so D-pad up from Chase1
// reaches it, as a racer's D-pad up from view 1 does (the kinds' numbers before it stay).
enum class Kind : u32
{
  Chase1,
  Chase2,
  Chase3,
  Course,
  Auto,
  Fixed1,
  Fixed2,
  Fixed3,
  Fixed4,
  FirstPerson,
};
constexpr u32 KINDS = 10;
constexpr std::array<u32, 4> FIXED_VARIANTS{6, 20, 9, 2};  // memmap.SPEC_HEIGHTS of the manual shots
bool IsChase(Kind kind);
bool IsFixed(Kind kind);
u32 ChaseView(Kind kind);          // 1 to 3, 0 for FirstPerson (the game's view 0); 0 for another kind
u32 ChaseHeight(Kind kind);        // the image's height for a chase kind (memmap.SPEC_HEIGHT): view 1, 2, 3, 0 as 0, 1, 2, 3
u32 FixedType(Kind kind);          // 0 to 3; 0 for another kind
const char* KindName(Kind kind);   // as the overlay's buttons say it

// What the watcher sees over the picture; Z (or the overlay's mode button) takes the next, round. Observer: the
// observer HUD (fzgx/observer.h: the timing tower, the camera buttons, the racer card, the course map), the game's
// own HUD hidden. Game: the game's own HUD of the racer followed, and the course map. Clean: the picture alone.
enum class View : u32
{
  Observer,
  Game,
  Clean,
};
constexpr u32 VIEWS = 3;
View NextView(View view);
const char* ViewName(View view);   // as the overlay's mode button says it

// What a course allows (the camera gate's verdicts: what the gate found changes the race on that course is blocked
// there). Course 41: scenery whose collision follows the machine the game's camera follows (a known trap:
// data+0x2A83C): following any racer but the recorder's own, or moving the camera off it, changes the race.
struct CourseRule
{
  bool follow_others = true;  // another racer may be followed
  u32 kinds = (1u << KINDS) - 1;  // the camera kinds allowed (bits by Kind)
};
CourseRule RuleFor(u32 course);
bool KindAllowed(const CourseRule& rule, Kind kind);

// The racer the results' cameras follow, as the image picked it at the results' start (follow.py, the results
// camera's site; memmap.RESULTS_CAMERA: the top bit, why << 8, racer), or moved them to during the results
// (follow.py results_watch: Gone). Its own body gone (a wreck that exploded, a
// fall below the course), a racer out watches the winner; otherwise its own seat, for one of the other reasons.
enum class ResultsWhy : u32
{
  Own = 1,     // its own machine: finished, racing, or under the Restore rule
  Wreck = 2,   // out, its wreck still drawn: watched where it lies
  Winner = 3,  // out, its body gone (car object +0x390 0x01000000): the winner
  Course = 4,  // course 41: its own seat, as the course's rule asks
  Keep = 5,    // a spectator's game: the seat it watches
  Alone = 6,   // out, its body gone, and no racer left to follow: its own seat
  Gone = 7,    // during the results: its wreck, watched until then, went (a computer machine hit it): the winner
};
struct ResultsPick
{
  bool said = false;  // the word holds a pick
  u32 racer = 0;
  u32 why = 0;        // a ResultsWhy, or another number the image wrote
};
ResultsPick ReadResultsPick(u32 word);
const char* ResultsWhyText(u32 why);  // for the log

// A racer as the snapshot of the race shows it, read only.
struct Racer
{
  bool present = false;   // a machine with a progress record
  bool out = false;       // out by the game's own verdict (out_test.h)
  bool drawn = false;     // its body is drawn: its car object's flags lack game::CAR_FLAG_HIDDEN, which the game sets
                          // when the machine explodes or falls (fn_1_25004) and car_disp then draws nothing; a wreck
                          // that broke down or retired stays drawn where it lies until a machine hits it
  bool finished = false;
  u32 rank = 0;           // 0 the leader (the progress record's place, +0x115)
  float distance = 0;     // along the course over all laps (progress +0xF8)
  // for the director (the controls read none of them)
  bool human = false;     // a player's seat with its player driving (not a computer's, not one the AI took over)
  bool away = false;      // a player's seat the AI drives now (its player left: the relay's "AI drives" record)
  float left = -1;        // the distance left to the finish (the race's laps by the lap's length, less `distance`);
                          // negative: the race has no finish (a free run)
};
using Racers = std::array<Racer, MOST>;

// Racers still in the race (present, not out, not finished).
bool Racing(const Racer& r);
// Racers a watcher may pick (the D-pad, a click, the leader): present, and not out unless the wreck is still drawn on
// the track. A finished racer may be picked.
bool Pickable(const Racer& r);
// The leader: the best-placed (lowest rank) racer not out, finished or racing (after the line, the winner), or the
// best-placed racer that may be picked when every one is out; NOBODY when none.
u32 Leader(const Racers& racers);
// The closest battle: of two racers still racing next to each other in race order, the pair with the least
// distance between them; the one behind (the chase camera behind it sees both). NOBODY when there is no pair.
u32 ClosestBattle(const Racers& racers);
// The racer `by` places on (positive: further back) from `from` in race order, round, passing over the racers that may
// not be picked (Pickable: a racer out whose body is gone). A wreck still drawn may be picked. `from` itself need not
// be pickable (the racer watched just exploded): the walk starts from its place. NOBODY when no other racer may be
// picked (and `from` may not either); a `from` not in the race: the first pickable in race order.
u32 ByRank(const Racers& racers, u32 from, int by);

// What a frame's pad asks for, before any role's restriction.
struct Asked
{
  int racer = 0;        // D-pad right: the next racer in race order (1), left the one before (-1)
  int kind = 0;         // D-pad down: the next camera kind (1), up the one before (-1)
  int variant = 0;      // C-stick up (1) or down (-1): a fixed shot's next or previous variant
  bool leader = false;  // X: follow the leader
  bool battle = false;  // Y: follow the closest battle
  bool overlay = false; // Z: the next view (View)
  int scrub = 0;        // L held: back (-1); R held: on (1)
  int stick = 0;        // the stick's x while it scrubs (Pad::stick_x; the speed is practice.h's ScrubSpeed)
  bool pause = false;   // A: pause or play
};
// The mapping: `held` the buttons down now, `before` those down the frame before; C-stick pushes count when they
// begin. L and R and the stick count while held. Start does nothing (the owner, 2026-11-17: kept free). The role's
// restriction is applied: a knocked-out racer gets no scrub or pause.
Asked Map(Role role, const Pad& now, const Pad& before);

// How the followed racer is chosen.
enum class Follow
{
  Chosen,  // a racer the watcher picked (the D-pad, a click)
  Leader,  // whoever leads, as it changes
  Battle,  // the closest battle, held at least BATTLE_HOLD frames
  Director,  // the camera director's choice (below): nobody at the controls
};
constexpr u32 BATTLE_HOLD = 180;  // frames a battle is watched before another may take its place
// frames the leader's mode stays on a racer before a new leader takes the view (render1-vk159: two racers side by side
// swapped the lead 4 times in 47 steps, run w7: a cut each time); at once when the racer followed is out
constexpr u32 LEADER_HOLD = 60;

// The camera director: who is followed when nobody is at the controls (Piconet TV's watching game; the launch file's
// `match.director`, `replay.director`). A fourth way of choosing the racer followed, beside Chosen, Leader and Battle:
// the cameras, the kinds and the observer HUD are the controls' own. It is given every step of the race in order,
// the racers as the step before left them, and keeps nothing else: no clock, no pad, no random number. So every
// game that watches the race from its go on cuts at the same steps to the same racers, and so does a replay of it.
// A game that joined the race late begins with the step it first watched (Why::Joined) and is not held to that.
enum class Direction : u32
{
  Off,
  Leader,  // whoever leads (humans first), with the shots' least length and the finish rules
  Auto,    // the leader, the fights for a place, the finishers
};
Direction DirectionOf(const char* word);  // "leader", "auto"; anything else: Off
const char* DirectionName(Direction direction);

// The director's numbers, in one table (steps: 60 a second; metres as the progress records count them). An
// engineering sketch, not the owner's decision yet: what the stream shows is theirs to judge.
struct DirectorNumbers
{
  // (the owner, 2026-12-03, over an Overdrive race on the test stream: "Make the time between switching to another
  // player longer": 6 s -> 12 s, and every shot is held to it, the one a racer going out forced too)
  u32 shot_least = 720;      // a shot lasts at least this long (12 s), whatever began it; only the racer followed
                             // going out, finishing or left by its player ends one sooner (and a shot a racer going
                             // out forced gives way to the leader's finish call: `finish_call`)
  u32 shot_most = 1500;      // ... and at most this long (25 s) while another racer is worth showing
  float battle_gap = 24.0f;  // two racers next to each other in race order fight for a place when the one behind is
                             // within this many steps of the one ahead at its own pace (0.4 s)
  u32 battle_steps = 180;    // ... once they have stayed within it this long (3 s)
  float battle_release = 2.0f;  // a fight shown is over when the gap is this many times `battle_gap`
  u32 battle_places = 6;     // only fights for one of the first places: the place fought for is this one or better
  u32 roam_steps = 720;      // a look at another racer when the leader's shot ran its most with no fight on (12 s;
                             // no longer than `shot_least`, so a look begun finish_call + shot_least out ends
                             // before the leader's finish call)
  u32 finish_guard = 300;    // no cut away from a racer this near its finish (5 s, at the pace of its last
                             // `pace_steps`)
  u32 finish_call = 720;     // the next finisher is cut to when it is this near the line (12 s), and no shot of
                             // another racer begins within this and `shot_least` of it. A racer going out may force
                             // a shot of another racer inside that time (the game's cameras' next): that shot gives
                             // way to the leader's finish call after `out_hold`
  u32 pace_steps = 30;       // a racer's pace: its distance over this many steps
  u32 skip_most = 60;        // steps the picture may skip and the shot goes on (more, or back: Why::Moved)
  u32 out_hold = 120;        // after the racer followed was left by its player: 2 s, then the cut (one that went out
                             // is cut from at once, to the game's cameras' next, held `shot_least`)
  u32 finish_hold = 120;     // a finisher stays in the picture this long after the line (2 s)
  bool humans_first = true;  // while a player still races, no computer's machine is chosen
};
inline constexpr DirectorNumbers DIRECTOR_NUMBERS{};

enum class Why : u32
{
  None,
  Start,     // the race's go: the front of the grid
  Joined,    // the first step a game that joined late watched
  Moved,     // the picture moved otherwise than on by a step (a replay's scrubber): chosen anew
  Leader,    // back to the leader, or the lead changed
  Battle,    // a fight for a place
  Roam,      // the leader's shot ran its most: a look at the closest pair, or the next racer
  Out,       // the racer followed is out: the racer the game's cameras moved to
  Away,      // its player left (the AI drives it)
  Finished,  // the racer followed has finished: the next still racing
  Finish,    // the next finisher is near the line
};
const char* WhyText(Why why);

struct Cut
{
  Why why = Why::None;  // None: no cut in this step
  u32 step = 0;
  u32 from = NOBODY, to = NOBODY;
  explicit operator bool() const { return why != Why::None; }
};

// The racer the game's own cameras move to in the step the one asked for goes out (the image's `ss_watched`,
// frame_specwatch.py): the next in race order after it, round, that is not out. NOBODY: none.
u32 CamerasNext(const Racers& racers, u32 asked);

class Director
{
public:
  explicit Director(Direction direction, const DirectorNumbers& numbers = DIRECTOR_NUMBERS);
  // A step of the race. `from_go`, at the first step given: it is the race's first (else the game joined late).
  // A step given again (a frame held) decides nothing; a few skipped: the shot goes on, the cuts no longer exact;
  // more, or a step back: Why::Moved.
  Cut Step(u32 step, const Racers& racers, bool from_go = true);
  Direction direction() const { return m_direction; }
  u32 follow() const { return m_follow; }
  // Every step from the race's go was given in order: the cuts are those of every such game.
  bool exact() const { return m_exact; }
  u32 cuts() const { return m_cuts; }
  // Steps until a racer finishes at its pace now; NEVER when it has no finish, stands, or its pace is not known yet.
  static constexpr u32 NEVER = 0x7FFFFFFF;
  u32 ToFinish(const Racers& racers, u32 racer) const;

private:
  enum class Shot { Lead, Battle, Roam, Hold };
  Cut CutTo(u32 step, u32 to, Why why, Shot shot, u32 least, u32 with = NOBODY);
  void Forget();
  void Read(u32 step, const Racers& racers);
  bool May(const Racers& racers, u32 racer) const;
  u32 Lead(const Racers& racers) const;
  u32 BestFight(u32 step, const Racers& racers, bool settled, u32* with) const;
  bool Fighting(const Racers& racers) const;
  Direction m_direction;
  DirectorNumbers m_n;
  bool m_begun = false, m_exact = true;
  u32 m_last = 0;            // the step given last
  u32 m_follow = NOBODY;
  Shot m_shot = Shot::Lead;
  u32 m_from = 0;            // the step the shot began
  u32 m_least = 0;           // ... and the steps it lasts at least
  u32 m_gone = NOBODY;       // the step the racer followed was first seen finished, or left by its player
  u32 m_with = NOBODY;       // a fight's shot: the other racer of the pair
  u32 m_cuts = 0;
  std::array<u32, MOST> m_close{};  // per racer: the step since which it has been within battle_gap of the racer
                                    // ahead of it in race order (NOBODY: it is not)
  std::array<u32, MOST> m_order{};  // the racers still racing, in race order
  u32 m_racing = 0;
  bool m_humans = false;            // a player still races (and humans go first)
  std::array<float, MOST> m_mark{};  // per racer: its distance at the last multiple of pace_steps
  std::array<float, MOST> m_pace{};  // ... and its distance a step since (0: not known yet)
  u32 m_marked = NOBODY;             // the step of the marks
};

// What a frame of the controls decided.
struct Frame
{
  u32 follow = NOBODY;       // the racer to follow
  Kind kind = Kind::Chase1;  // the camera kind
  bool kind_chosen = false;  // the watcher chose a kind: before, the game's own camera stands (a replay: the views
                             // its recording chose)
  u32 variant = 0;           // the fixed shot's variant
  bool follow_changed = false, kind_changed = false;
  View view = View::Observer;  // what is drawn over the picture
  bool overlay = true;       // ... not the clean picture: the course map shown
  int scrub = 0;             // L/R held: the play position moves back or on (scrubbing watchers only)
  int stick = 0;             // the stick's x: the play position moves at its speed (scrubbing watchers only)
  bool pause = false;
  Cut cut;                   // the director's cut in this frame's step, for the log
};

// The watcher's controls through a race. `first` is the racer followed at the start (the recorder in a replay, the
// leader for a knocked-out racer).
class Controls
{
public:
  Controls(Role role, u32 course, u32 first);
  // A displayed frame: the pad, and the race as it is now. `step`: the step the frame runs, for the director.
  Frame Next(const Pad& pad, const Racers& racers, u32 step = 0);
  // The director takes the choice of the racer followed from here on (not on a course that allows no other racer;
  // Direction::Off: nothing). Any choice of the watcher's (the D-pad, a click, X, Y) takes it back for good.
  // `from_go`: this is the race's first step (Director::Step).
  bool Direct(Direction direction, bool from_go, const DirectorNumbers& numbers = DIRECTOR_NUMBERS);
  const Director* director() const { return m_director ? &*m_director : nullptr; }
  // The overlay's mouse: follow this racer (a standings row, a timeline lane or circle); a camera kind's button.
  // Applied at the next frame. False: not allowed (the course's rule, or a racer out whose body is gone: Pickable,
  // by `racers`, the race as it is now).
  bool Click(u32 racer, const Racers& racers);
  bool ClickKind(Kind kind);
  void ClickOverlay();  // the next view, as Z
  void ClickLeader();   // follow the leader, as X
  void ClickBattle();   // follow the closest battle, as Y
  // The racer followed changed by other means (the game's own switch away from a racer who is out, the scrubber's
  // keys): the controls go on from it.
  void Seen(u32 racer);
  // A move of the play position asked by the overlay (an event's circle, the bar): only for those who may scrub.
  bool MayJump() const { return MayScrub(m_role); }

  Role role() const { return m_role; }
  u32 follow() const { return m_follow; }
  Follow how() const { return m_how; }
  Kind kind() const { return m_kind; }
  View view() const { return m_view; }
  void SetView(View view) { m_view = view; }
  const CourseRule& rule() const { return m_rule; }

private:
  void Choose(u32 racer, Follow how);
  bool SetKind(Kind kind);
  Role m_role;
  CourseRule m_rule;
  u32 m_first;
  u32 m_follow;
  Follow m_how = Follow::Chosen;
  Kind m_kind = Kind::Chase1;
  bool m_kind_chosen = false;
  u32 m_variant = 0;
  View m_view = View::Observer;
  u32 m_battle_frames = 0;  // frames the current battle has been watched
  u32 m_leader_frames = 0;  // ... and the current leader (Follow::Leader)
  std::optional<Director> m_director;
  bool m_from_go = true;
  Pad m_before;
  // the mouse's, taken at the next frame
  u32 m_clicked = NOBODY;
  int m_clicked_kind = -1;
  bool m_clicked_overlay = false, m_clicked_leader = false, m_clicked_battle = false;
  bool m_changed = false, m_kind_changed = false;
};
}  // namespace fzgx::spectator
