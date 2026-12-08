// The advanced spectator controls (fzgx/spectator.h) applied to a replay played as the race, and to a live race
// watched: once a displayed frame, the pad and the overlay's clicks are turned into a racer to follow, a camera kind
// and, for those who may scrub, a move of the scrubber's play position (scrub_move.cpp takes it). For replays,
// and for a live race: a spectator's game once it watches behind
// live (spectate.cpp), and a racer who is out or has finished once the image's own spectating would begin (its out
// count at its cut): a relay race's, and a practice's too (practice_session.cpp calls this each frame of its race; the
// recomp's practice left its watcher to the image's own pad routine, frame_speccontrols.py, which the native program
// does not carry: one set of controls for a replay, a relay race and a practice).
// A live watcher never scrubs yet (a knocked-out racer never will: Role::KnockedOut), and live, every camera kind
// goes through the image's spectator cameras, the chase views too (its chase mode behind +252): the stand-in seat
// (the slot's +4) is the session's own seat there and is never written.
//
// Picture only. What is written, all of it the cameras' and the image's choices, never a machine, a progress record,
// an input row or a generator:
//   - the racer followed: the stand-in seat (SEAT_SLOT + 4), which the chase camera and the HUD follow, as the
//     scrubber's [ and ] do (playback.cpp SpectateReplay says what follows from a change);
//   - a chase view: the chase camera record's view ([.bss 0xF6C] + 0xA4, 1 to 3, and 0 for first person), which fn_1_ABAC otherwise takes
//     from the followed racer's own recorded presses;
//   - the TV kinds (the course's cameras, the automatic shots, the four manual shot types): the image's spectator
//     cameras, which run inside every step (frame_spectate.py `specstep`), turned on by the control block's out count
//     (+248, held at SPECTATE_CUT) and spectating word (+56), with the racer (+252) and the mode words
//     (memmap.SPEC_MODE, SPEC_HEIGHT, SPEC_ASKED, SPEC_PENDING) written here. The image's own pad reading
//     (`speccontrols`) is kept from acting: its "pressed before" word (+64) is set to every button, so nothing is
//     newly pressed for it;
//   - back from a TV kind to the chase camera: one frame of the image's chase mode (it sets the chase camera up anew
//     behind +252, fn_1_5370(0, N)), then the image's cameras off and the HUD's parts as they were (+60, which the
//     image keeps while it does not spectate).
// The scrubber moves the play position's memory, the cameras with it: every word is written again each frame, and a
// set-up is asked again (SPEC_PENDING) after any move of the picture that is not the next step.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "net_internal.h"
#include "files.h"
#include "out_test.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <utility>

namespace fzgx::net
{
namespace
{
namespace sp = spectator;
bool s_picture = false;  // a watched live race drawn as a picture (fzgx::WatchAsPicture)
constexpr u32 PAD_STATUS = BSS + 0x998;  // PADStatus of port 0: buttons (u16), stick (+2 x), C-stick (+4 x, +5 y)
constexpr u32 SPECTATING = CONTROL + 56, RACER = CONTROL + 252, PAD_BEFORE = CONTROL + 64, HUD_KEPT = CONTROL + 60;
constexpr u32 HUD_OFF = CONTROL + 68;
constexpr u32 SPEC_MODE = CONTROL + 0x3A0, SPEC_HEIGHT = CONTROL + 0x3A4, SPEC_PENDING = CONTROL + 0x3AC;
constexpr u32 SPEC_ASKED = CONTROL + 0x3C0;
constexpr u32 SPEC_CHASE = 6;            // memmap.SPEC_CHASE
constexpr u32 SPECTATE_CUT_FRAMES = 180;  // frame_spectate.py: the image's cameras act from this out count on
constexpr u32 HUD_MASK = BSS - 0x10000 + 0xB04;  // the HUD parts' mask (frame_spectate.py `spechud`)
constexpr u32 CAMERA_MODE = BSS + 0xF68, CHASE_RECORD = BSS + 0xF6C, TV_RECORD = BSS + 0xF70;
constexpr u32 CHASE_RACER = 2, TV_RACER = 8;  // the chase record's racer, the TV cameras' racer wanted (halfwords)
// The chase camera record's state (+0xA8: 2 once its racer has finished) and, in that state, its shot timer (+0x78,
// a halfword): it counts down a step at a time and, at 0, moves the view (+0xA4) on and starts again from 46, so a
// finished racer's own camera changes view every 47 steps (runs a2o1-1, sflk1-3: dumps before and after step 3800).
constexpr u32 CHASE_STATE = 0xA8, CHASE_TIMER = 0x78, CHASE_FINISHED = 2, CHASE_TIMER_HOLD = 46;
constexpr u32 CARS = BSS + 0x6D83C;      // the car objects (0x440 each, by a machine's +5; fn_1_868C0)
constexpr u32 TV_MODE = 9;               // [CAMERA_MODE] + 0x48: the TV cameras
constexpr u32 RACE_LAPS = 16;            // in the race block: the race's laps (observer_frame.cpp)

// The image's mode for a TV kind (frame_spectate.py: 0 automatic, 1 the course's cameras, 2 to 5 a manual shot).
u32 ImageMode(sp::Kind kind)
{
  if (kind == sp::Kind::Auto)
    return 0;
  if (kind == sp::Kind::Course)
    return 1;
  return 2 + sp::FixedType(kind);
}

// The racers as the game holds them now. Drawn: the game's own test of car_disp (fn_1_84860), its car object's flags
// (the car object of the machine's index, its +5, as fn_1_868C0 picks it) without CAR_FLAG_HIDDEN.
sp::Racers ReadRacers(Guest& g, u32 module, u32 machines, u32 count)
{
  sp::Racers racers{};
  const u32 cars = g.Read32(module + CARS);
  for (u32 i = 0; i < count; ++i)
  {
    const u32 base = machines + i * game::MACHINE_SIZE;
    const u32 progress = g.Read32(base + game::MACHINE_PROGRESS);
    if (progress == 0)
      continue;
    sp::Racer& r = racers[i];
    r.present = true;
    r.out = out_test::Out(g, module, base);
    r.drawn = cars != 0 &&
              (g.Read32(cars + g.Read8(base + 5) * game::CAR_SIZE + game::CAR_FLAGS) & game::CAR_FLAG_HIDDEN) == 0;
    r.finished = (g.Read32(base) & game::MACHINE_FLAG_FINISHED) != 0;
    r.rank = g.Read8(progress + game::PROGRESS_RANK);
    r.distance = std::bit_cast<float>(g.Read32(progress + game::PROGRESS_DISTANCE));
  }
  return racers;
}

// What the camera director chooses by, beside the controls' own: the distance left to the finish, and which of the
// players' seats its player drives. A seat is away from the relay's "AI drives" record on, until a record of a pad's
// (all zeros, the rows before a seat's first input and a pad left alone, says neither: the game mode's own rule,
// mode.cpp's GonePlayers). Read from every row up to the step shown, so a frame that skipped steps reads the same.
void ReadForTheDirector(Guest& g, const Session& s, SpectatorState& st, sp::Racers& racers, u32 machines, u32 count, u32 step)
{
  const float laps = static_cast<float>(g.Read32(boot::RACE + RACE_LAPS));
  for (u32 i = 0; i < count; ++i)
  {
    sp::Racer& r = racers[i];
    if (!r.present)
      continue;
    const u32 progress = g.Read32(machines + i * game::MACHINE_SIZE + game::MACHINE_PROGRESS);
    const float lap = std::bit_cast<float>(g.Read32(progress + game::PROGRESS_LAP_LENGTH));
    r.left = laps > 0 && lap > 0 ? std::max(laps * lap - r.distance, 0.0f) : -1.0f;
  }
  static constexpr std::array<u8, RECORD> AI_DRIVES = {0, 0x80, 0, 0, 0, 0};
  if (step + 1 < st.rows_read)  // the picture moved back
    st.rows_read = st.away = 0;
  for (; st.rows_read <= step && st.rows_read < s.official.size(); ++st.rows_read)
  {
    const Row& row = s.official[st.rows_read];
    for (std::size_t j = 0; j < s.seats.size() && j < 32 && (j + 1) * RECORD <= row.size(); ++j)
    {
      const auto record = row.begin() + static_cast<std::ptrdiff_t>(j * RECORD);
      if (std::equal(AI_DRIVES.begin(), AI_DRIVES.end(), record))
        st.away |= 1u << j;
      else if (std::any_of(record, record + RECORD, [](u8 byte) { return byte != 0; }))
        st.away &= ~(1u << j);
    }
  }
  for (std::size_t j = 0; j < s.seats.size() && j < 32; ++j)
  {
    const int seat = s.seats[j];
    if (seat < 0 || seat >= static_cast<int>(count) || !racers[seat].present)
      continue;
    racers[seat].away = (st.away >> j & 1) != 0;
    racers[seat].human = !racers[seat].away;
  }
}

void Show(Guest& g, Session& s, const sp::Frame& f, const sp::Racers& racers, u32 machines, u32 count, u32 shown)
{
  const sp::Controls& c = *s.spectator.controls;
  SpectatorShow show;
  show.on = true;
  show.overlay = f.overlay;
  show.may_scrub = sp::MayScrub(c.role()) && ScrubOn(s);  // (a live watcher has no bar yet)
  show.follow = f.follow;
  show.how = static_cast<u32>(c.how());
  show.kind = static_cast<u32>(f.kind);
  show.kind_chosen = f.kind_chosen;
  show.kinds = c.rule().kinds;
  show.follow_others = c.rule().follow_others;
  for (u32 i = 0; i < count; ++i)
  {
    const sp::Racer& r = racers[i];
    if (!r.present)
      continue;
    const u32 base = machines + i * game::MACHINE_SIZE;
    const u32 progress = g.Read32(base + game::MACHINE_PROGRESS);
    SpectatorRow row;
    row.seat = static_cast<u8>(i);
    row.rank = static_cast<u8>(r.rank);
    row.laps = static_cast<u8>(std::min<u32>(g.Read32(progress + game::PROGRESS_LAPS), 255));
    row.out = r.out;
    row.pickable = sp::Pickable(r);
    row.finished = r.finished;
    const float most = static_cast<float>(g.Read16(base + game::MACHINE_MAX_ENERGY));
    const float energy = std::bit_cast<float>(g.Read32(base + game::MACHINE_ENERGY));
    row.energy = most > 0 ? std::clamp(energy / most, 0.0f, 1.0f) : 0.0f;
    // in race order
    u32 at = show.count++;
    for (; at > 0 && show.rows[at - 1].rank > row.rank; --at)
      show.rows[at] = show.rows[at - 1];
    show.rows[at] = row;
  }
  ObserverFill(g, s, show, racers, machines, count, shown);
  TheHost().ShowSpectator(show);
}

// The image's cameras on, for a TV kind or for the one frame that hands them back to the chase camera.
void ImageCameras(Guest& g, const sp::Frame& f, u32 mode, u32 height, bool again)
{
  g.Write32(OUT_FRAMES, SPECTATE_CUT_FRAMES);
  g.Write32(SPECTATING, 1);
  g.Write32(RACER, f.follow);
  g.Write32(SPEC_MODE, mode);
  g.Write32(SPEC_ASKED, mode);
  g.Write32(SPEC_HEIGHT, height);
  g.Write32(HUD_OFF, 0);
  if (again)
    g.Write32(SPEC_PENDING, 1);
}
// Who watches a live race: a spectator's game once it watches behind live; a racer who is out once the image's own
// count of its frames out reached the cut, where the image begins to spectate (frame_spectate.py). None: nobody.
std::optional<sp::Role> LiveRole(Guest& g, const Session& s)
{
  if (s.playback)
    return std::nullopt;
  if (s.watcher)
    return s.watch == Watch::Behind ? std::optional(sp::Role::Spectator) : std::nullopt;
  // a practice (one seat, no relay: no watching behind live to wait for): from the image's cut on, as a racer out
  if (s.practice)
    return g.Read32(OUT_FRAMES) >= SPECTATE_CUT_FRAMES ? std::optional(sp::Role::KnockedOut) : std::nullopt;
  if (s.watch != Watch::Racing && g.Read32(OUT_FRAMES) >= SPECTATE_CUT_FRAMES)
    return sp::Role::KnockedOut;
  return std::nullopt;
}

// Live, every kind through the image's spectator cameras, written each frame (their words are the control block's,
// which no rollback puts back; the cameras take them inside every step): the chase kinds as its chase mode with the
// view as the height, the others as A1 has them. A course that allows nothing keeps the image's own camera.
void LiveCameras(Guest& g, SpectatorState& st, const sp::Controls& c, const sp::Frame& f)
{
  if (c.rule().kinds == 0 || f.follow >= sp::MOST)
    return;
  // Behind the chase camera the game's HUD is the local seat's and the image keeps it off (`spechud`), so the game's HUD
  // view, the watched racer's HUD, would show nothing: that view takes the automatic shots, which the HUD follows.
  const bool wants_hud = f.view == sp::View::Game;
  const bool chase = sp::IsChase(f.kind) && !wants_hud;
  const u32 mode = chase ? SPEC_CHASE : sp::IsChase(f.kind) ? ImageMode(sp::Kind::Auto) : ImageMode(f.kind);
  ImageCameras(g, f, mode, chase ? sp::ChaseHeight(f.kind) : f.variant,
               f.kind_changed || f.follow_changed || !st.tv || std::exchange(st.camera_mode, mode) != mode);
  st.tv = true;
}
// THE RACER THE VIEW FOLLOWS IS ALWAYS THERE (render1-vk154; agent_docs/render1/race-shown.md session 5). Live, while
// the image's cameras have the view (+248 at the cut, +56), the game's own spectate leaves a racer that went out for the
// next in race order that still races, in the step it went (sim_rules_spectate.c `watched`, frame_spectate.py: the chase
// record's racer +2, the TV cameras' racer wanted +8); the controls kept the racer that went, so the racer asked for
// (+252: native sim_seat_view, the one answer), the card, the HUD's seat and the scene load's anchor stayed on a machine
// that was no longer there while the camera showed another. The one rule for "which racer next": the game's own pick,
// read from its camera record, so the two can never differ; taken here, the one writer of the follow, at once (the
// frame after the step that moved the camera). The racer the game moved to, or NOBODY: the follow races (or is a wreck
// the game still follows), nobody is left racing (the game keeps the one asked for), or the image's cameras are off.
u32 MovedOn(Guest& g, u32 module, const sp::Controls& c, const sp::Racers& racers, u32 count)
{
  const u32 follow = c.follow();
  if (follow >= count || !racers[follow].out || g.Read32(SPECTATING) == 0 || g.Read32(OUT_FRAMES) < SPECTATE_CUT_FRAMES)
    return sp::NOBODY;
  const u32 block = g.Read32(module + CAMERA_MODE);
  if (block == 0)
    return sp::NOBODY;
  const bool tv = g.Read8(block + 0x48) == TV_MODE;
  const u32 record = tv ? g.Read32(module + TV_RECORD) : g.Read32(SPEC_MODE) == SPEC_CHASE ? g.Read32(module + CHASE_RECORD) : 0;
  if (record == 0)
    return sp::NOBODY;
  const u32 on = static_cast<u32>(static_cast<std::int32_t>(static_cast<std::int16_t>(g.Read16(record + (tv ? TV_RACER : CHASE_RACER)))));
  return on < count && on != follow && racers[on].present && !racers[on].out ? on : sp::NOBODY;
}

// The controls, at a watched race's first frame, from the racer the view is on (ViewedRacer, the one answer's twin:
// render1-vk142, native sim_image.h sim_seat_view): a knocked-out racer's is the racer the image took at its cut (the
// leader then: its cameras spectate, +56, on +252), a replay's its recorder, a spectator's its first seat (the stand-in).
std::unique_ptr<sp::Controls> MakeControls(Guest& g, sp::Role role, u32 seat, u32 count)
{
  const u32 course = g.Read32(boot::RACE + 4);
  const u32 view = ViewedRacer(g);
  const u32 first = view < count ? view : seat;
  auto controls = std::make_unique<sp::Controls>(role, course, first);
  Notice("fzgx: spectator: {} on course {}, followed from racer {}; {}",
         role == sp::Role::Replay ? "a replay" : role == sp::Role::Spectator ? "a spectator, live" : "a racer out, live",
         course, first,
         controls->rule().kinds == 0 ? "the course allows no other racer or camera (its scenery follows the camera's "
                                       "machine)" : "every racer and camera kind");
  return controls;
}

// The chase view is the spectator's (live, or a replay's chosen chase kind), written every step (frame_spectate.py
// `specstep`) or every frame (below). A finished racer's chase camera moves its view on by itself every 47 steps
// (CHASE_TIMER): the step drew the next view and the write after it put the chosen one back, one frame of another
// view every 0.78 s while the racer watched had finished (a one-frame flicker when spectating; run sflk1-3). Its
// timer is held here once a displayed frame, so the view stays the one chosen; a
// frame runs far fewer than 46 steps. Picture only: the camera record, which no step of the race reads.
void HoldTheFinishedView(Guest& g, u32 module, const sp::Controls& c, const sp::Frame& f, bool live)
{
  if (c.rule().kinds == 0 || !sp::IsChase(f.kind) || !(live || f.kind_chosen))
    return;
  const u32 chase = g.Read32(module + CHASE_RECORD);
  if (chase != 0 && g.Read16(chase + CHASE_STATE) == CHASE_FINISHED)
    g.Write16(chase + CHASE_TIMER, CHASE_TIMER_HOLD);
}

// The overlay's clicks and a test script's entries, to the controls (a live watcher's jumps are not taken: no bar).
void TakeClicks(SpectatorState& st, sp::Controls& c, ScrubState& a, bool live, const sp::Racers& racers)
{
  const SpectatorClick click = TheHost().SpectatorClicks();
  const u32 follow_clicked = click.follow != NONE_STEP ? click.follow : std::exchange(a.script_follow, NONE_STEP);
  const int kind_clicked = click.kind >= 0 ? click.kind : std::exchange(a.script_kind, -1);
  if (follow_clicked != NONE_STEP)
    st.refused += c.Click(follow_clicked, racers) ? (++st.clicks, 0) : 1;
  if (kind_clicked >= 0 && kind_clicked < static_cast<int>(sp::KINDS))
    st.refused += c.ClickKind(static_cast<sp::Kind>(kind_clicked)) ? (++st.clicks, 0) : 1;
  if (click.overlay)
    c.ClickOverlay();
  if (click.leader)
    c.ClickLeader();
  if (click.battle)
    c.ClickBattle();
  st.jump = click.jump != NONE_STEP && c.MayJump() && !live ? click.jump : NONE_STEP;
}
}  // namespace

void SpectatorFrame(Guest& g, Session& s, u32 step, u32 module)
{
  const std::optional<sp::Role> live = LiveRole(g, s);
  // (for the camera director: a spectator's game or a replay showed the countdown, and not as a catch-up's frame)
  if ((s.watcher || s.as_race) && !s.held && !s.returning && g.Read16(module + PHASE) != 0x29)
    s.spectator.before_go = true;
  if (!s.as_race && !live)
  {
    if (s.spectator.controls && std::exchange(s.spectator.shown, false))
    {
      ObserverOff(g, s, module, true);  // (a live race's: the racer races again, a rollback took the knock-out back)
      s.spectator.tv = false;           // (watching again later sets the camera up anew: LiveCameras)
    }
    return;
  }
  if (g.Read16(module + PHASE) != 0x29)
  {
    if (s.spectator.controls && std::exchange(s.spectator.shown, false))
      ObserverOff(g, s, module, false);  // the race is over: the overlay goes
    return;
  }
  const u32 machines = g.Read32(module + MACHINES);
  const u32 count = std::min<u32>(g.Read8(module + MACHINE_COUNT), 30);
  if (machines == 0 || count == 0)
    return;
  SpectatorState& st = s.spectator;
  const u32 seat = g.Read32(SEAT_SLOT + 4);
  if (!st.controls)
  {
    st.controls = MakeControls(g, live.value_or(sp::Role::Replay), seat, count);
    // Piconet TV (Host::TvPicture): the clean picture from the first frame, its race told to the stream's overlay
    // (tv_show.cpp): neither the game's HUD nor the observer's parts (the order, the racer's card, the camera's name),
    // and our course map only where the TV asks for it (minimap_frame.cpp)
    if (live == sp::Role::Spectator && (TheHost().TvPicture() & Host::TV_PICTURE) != 0)
    {
      st.controls->SetView(sp::View::Clean);
      Notice("fzgx: spectator: Piconet TV: the clean picture (no HUD of the game's, no observer's parts)");
    }
    // the camera director, for a game nobody sits at (a racer who is out keeps its own controls)
    const sp::Direction direction = sp::DirectionOf(TheOptions().director.c_str());
    if (direction != sp::Direction::Off && st.controls->role() != sp::Role::KnockedOut)
    {
      const bool on = st.controls->Direct(direction, st.before_go);
      Notice("fzgx: director: {}{}", sp::DirectionName(direction),
             !on ? ": off, the course allows no other racer" :
             st.before_go ? ", from the race's go" : ", from a race already running (its cuts are this game's own)");
    }
  }
  sp::Controls& c = *st.controls;
  if (!live)
    c.Seen(seat);
  sp::Racers racers = ReadRacers(g, module, machines, count);
  if (const u32 went = c.follow(), next = live ? MovedOn(g, module, c, racers, count) : sp::NOBODY; next != sp::NOBODY)
  {
    // (the camera is on it already: no set-up anew; the racer asked for written at once, every course's rule alike)
    c.Seen(next);
    g.Write32(RACER, next);
    ++st.follows;
    ++st.moved_on;
    Notice("fzgx: spectator: racer {} out at step {}: the view follows racer {} from here (the game's own camera's next "
           "in race order that races; the card, the HUD and the scene load's anchor with it)", went, step, next);
  }
  // THE PICTURE FOLLOWS THE LEADER (render1-vk159; race-shown.md session 6): a watched race drawn as a picture (the
  // strip's, the card's preview: WatchAsPicture) is on the leader, re-picked every step, by the controls' own X mode
  // (Leader(), Follow::Leader); no pad reaches it then. SPECTATE hands the mode on as it is: the player's first pick
  // changes it. START back to the picture: the leader's again.
  if (s_picture && live == sp::Role::Spectator && c.how() != sp::Follow::Leader)
  {
    c.ClickLeader();
    Notice("fzgx: spectator: drawn as a picture at step {}: the view follows the leader (racer {} now)", step,
           sp::Leader(racers));
  }
  TakeClicks(st, c, s.scrub, live.has_value(), racers);
  ScrubState& a = s.scrub;
  sp::Pad pad;
  // (the game's pad holds the spectator's share only: the program's PADRead writes no control another owner has, the
  // spectate column's rows and keys among them: app_padowner.c, render1-vk139)
  pad.buttons = static_cast<u16>(g.Read16(module + PAD_STATUS) | std::exchange(a.script_pad, 0));
  pad.cstick_y = static_cast<std::int8_t>(g.Read8(module + PAD_STATUS + 5));
  pad.stick_x = static_cast<std::int8_t>(g.Read8(module + PAD_STATUS + 2));
  // the step the picture shows (with the scrubber: the play position's)
  const u32 shown = ScrubOn(s) ? s.scrub.play_step : step;
  if (c.how() == sp::Follow::Director)
    ReadForTheDirector(g, s, st, racers, machines, count, shown);
  const sp::Frame f = c.Next(pad, racers, shown);
  // (for the director's log: each racer's end, by which its cuts can be checked)
  for (u32 i = 0; c.how() == sp::Follow::Director && i < count; ++i)
    if (racers[i].present && (racers[i].finished || racers[i].out) && !(std::exchange(st.said_done, st.said_done | 1u << i) & 1u << i))
      Notice("fzgx: director: step {}: racer {} {}, place {}{}", shown, i, racers[i].finished ? "finished" : "out",
             racers[i].rank + 1, racers[i].human ? ", a player" : racers[i].away ? ", a player away" : "");
  if (f.cut)
  {
    const auto name = [](u32 racer) { return racer < sp::MOST ? std::format("racer {}", racer) : std::string("nobody"); };
    Notice("fzgx: director: step {}: {} -> {}, {}", f.cut.step, name(f.cut.from), name(f.cut.to), sp::WhyText(f.cut.why));
  }
  // (a racer who is out: L, R and A do nothing, the controls' restriction; counted for the log, a press each)
  constexpr u16 SCRUB_KEYS = sp::PAD_L | sp::PAD_R | sp::PAD_A;
  if (c.role() == sp::Role::KnockedOut)
    st.held_back += std::popcount(static_cast<u32>(pad.buttons & SCRUB_KEYS & ~st.pad_before));
  st.pad_before = pad.buttons;
  st.scrub = f.scrub;
  st.stick = f.stick;
  st.pause = f.pause;

  // for the log: a racer out whose body went (or came back: a seek back, the Restore rule), once a change
  u32 gone = 0;
  for (u32 i = 0; i < count; ++i)
    gone |= racers[i].present && !sp::Pickable(racers[i]) ? 1u << i : 0u;
  for (u32 changed = gone ^ std::exchange(st.gone, gone); changed != 0; changed &= changed - 1)
  {
    const u32 i = static_cast<u32>(std::countr_zero(changed));
    Notice("fzgx: spectator: racer {} at step {}: {}", i, shown,
           (gone >> i & 1) != 0 ? "out, its body gone: no longer picked" : "may be picked again");
  }
  if (f.follow_changed && f.follow < count)
  {
    if (!live)
      g.Write32(SEAT_SLOT + 4, f.follow);  // (live: the image's cameras' racer, LiveCameras)
    ++st.follows;
    const sp::Racer& r = racers[f.follow];
    // (the leader followed: the race's order at that step, its first racers by rank, for the log)
    std::string order;
    if (c.how() == sp::Follow::Leader)
      for (u32 rank = 0, said = 0; rank <= 30 && said < 6; ++rank)
        for (u32 i = 0; i < count; ++i)
          if (racers[i].present && racers[i].rank == rank)
            order += std::format("{}{}{}", said++ == 0 ? "; the leader's mode, the order: " : " ", i,
                                 racers[i].out ? "(out)" : racers[i].finished ? "(in)" : "");
    Notice("fzgx: spectator: follows racer {} at step {} ({}){}", f.follow, shown,
           !r.out ? (r.finished ? "finished" : "racing") : r.drawn ? "out, its wreck still drawn" : "out, its body gone",
           order);
  }
  if (f.kind_changed)
  {
    ++st.kind_changes;
    st.kinds_used |= 1u << static_cast<u32>(f.kind);
  }
  const bool moved = shown != st.last_step + 1 && shown != st.last_step;
  st.last_step = shown;
  if (live)
    LiveCameras(g, st, c, f);
  else if (f.kind_chosen && c.rule().kinds != 0)
  {
    const u32 mode_record = g.Read32(module + CAMERA_MODE);
    const bool tv_now = mode_record != 0 && g.Read8(mode_record + 0x48) == TV_MODE;
    if (!sp::IsChase(f.kind))
    {
      ImageCameras(g, f, ImageMode(f.kind), f.variant, f.kind_changed || f.follow_changed || moved || !st.tv);
      st.tv = true;
      st.leaving = false;
    }
    else if (tv_now && !st.leaving)
    {
      // back to the chase camera: one frame of the image's chase mode sets it up behind the racer
      ImageCameras(g, f, SPEC_CHASE, sp::ChaseHeight(f.kind), true);
      st.tv = st.leaving = true;
    }
    else
    {
      if (st.tv)
      {
        g.Write32(OUT_FRAMES, 0);
        g.Write32(SPECTATING, 0);
        if (const u32 kept = g.Read32(HUD_KEPT); kept != 0)
          g.Write32(module + HUD_MASK, kept);
        st.tv = st.leaving = false;
      }
      const u32 chase = g.Read32(module + CHASE_RECORD);
      if (chase != 0 && !tv_now)
        g.Write16(chase + 0xA4, static_cast<u16>(sp::ChaseView(f.kind)));
    }
  }
  HoldTheFinishedView(g, module, c, f, live.has_value());
  // the image's own spectator buttons never act on this pad (its "pressed before": every button)
  g.Write32(PAD_BEFORE, 0xFFFFFFFF);
  Show(g, s, f, racers, machines, count, shown);
  // the game's own HUD behind the observer HUD and the clean picture (observer_frame.cpp)
  ObserverGameHud(g, s, module, f.view, f.follow < count && sp::Racing(racers[f.follow]));
  st.shown = true;
  st.overlay = f.overlay;
  st.followed = f.follow;
}

void ResultsCamera(Guest& g, const Session& s, u32 module)
{
  g.Write32(RESULTS_KEEP, s.watcher ? 1 : 0);
  const sp::ResultsPick pick = sp::ReadResultsPick(g.Read32(RESULTS_CAMERA));
  if (!pick.said)
    return;
  g.Write32(RESULTS_CAMERA, 0);
  // what the game left of the local machine: its flags, +0x58C (0x10 out of contact) and its car object's +0x390
  // (0x01000000: not drawn, fn_1_25004)
  const u32 seat = g.Read32(SEAT_SLOT + 4);
  const u32 machines = g.Read32(module + MACHINES);
  const u32 cars = g.Read32(module + CARS);
  const u32 count = g.Read8(module + MACHINE_COUNT);
  u32 flags = 0, flags2 = 0, drawn = 0;
  if (machines != 0 && seat < count)
  {
    const u32 base = machines + seat * game::MACHINE_SIZE;
    flags = g.Read32(base);
    flags2 = g.Read32(base + game::MACHINE_FLAGS2);
    if (cars != 0)
      drawn = g.Read32(cars + g.Read8(base + 5) * game::CAR_SIZE + game::CAR_FLAGS);
  }
  Notice("fzgx: results camera: racer {}, {} (the local seat {}: flags {:08x}, +0x58C {:x}, car +0x390 {:08x})",
         pick.racer, sp::ResultsWhyText(pick.why), seat, flags, flags2, drawn);
}

void SpectatorSummary(const Session& s)
{
  const SpectatorState& st = s.spectator;
  if (!st.controls)
    return;
  Notice("fzgx: spectator: {} changes of the racer followed ({} of them off a racer out: the game's own next), {} of the "
         "camera kind (kinds used: {:#x}), {} clicks, {} refused (the course's rule, or a racer out whose body is gone); followed at the end: racer {}; {} presses of scrub or pause refused (a "
         "racer out)", st.follows, st.moved_on, st.kind_changes, st.kinds_used, st.clicks, st.refused, st.controls->follow(),
         st.held_back);
  if (const sp::Director* d = st.controls->director())
    Notice("fzgx: director: {}, {} cuts, {}; {}", sp::DirectionName(d->direction()), d->cuts(),
           d->exact() ? "every step from the race's go in order (the cuts of every such game)" :
                        "not every step from the race's go in order (the cuts are this game's own)",
           st.controls->how() == sp::Follow::Director ? "to the end" : "until the watcher chose a racer");
  ObserverSummary(s);
}
}  // namespace fzgx::net

namespace fzgx
{
void WatchAsPicture(bool on)
{
  net::s_picture = on;
}
}  // namespace fzgx
