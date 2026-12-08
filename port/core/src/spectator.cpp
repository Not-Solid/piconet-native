// The advanced spectator controls' decisions (fzgx/spectator.h): plain numbers, no game.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "fzgx/spectator.h"

#include "game_facts.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>

namespace fzgx::spectator
{
bool MayScrub(Role role)
{
  return role != Role::KnockedOut;
}

bool IsChase(Kind kind)
{
  return kind == Kind::Chase1 || kind == Kind::Chase2 || kind == Kind::Chase3 || kind == Kind::FirstPerson;
}

bool IsFixed(Kind kind)
{
  return static_cast<u32>(kind) >= static_cast<u32>(Kind::Fixed1) && kind != Kind::FirstPerson;
}

u32 ChaseView(Kind kind)
{
  return IsChase(kind) && kind != Kind::FirstPerson ? static_cast<u32>(kind) - static_cast<u32>(Kind::Chase1) + 1 : 0;
}

u32 ChaseHeight(Kind kind)
{
  return (ChaseView(kind) + 3) % 4;
}

u32 FixedType(Kind kind)
{
  return IsFixed(kind) ? static_cast<u32>(kind) - static_cast<u32>(Kind::Fixed1) : 0;
}

const char* KindName(Kind kind)
{
  switch (kind)
  {
  case Kind::Chase1: return "Chase 1";
  case Kind::Chase2: return "Chase 2";
  case Kind::Chase3: return "Chase 3";
  case Kind::Course: return "TV";
  case Kind::Auto: return "Auto";
  case Kind::Fixed1: return "Fixed 1";
  case Kind::Fixed2: return "Fixed 2";
  case Kind::Fixed3: return "Fixed 3";
  case Kind::Fixed4: return "Fixed 4";
  case Kind::FirstPerson: return "First person";
  }
  return "";
}

View NextView(View view)
{
  return static_cast<View>((static_cast<u32>(view) + 1) % VIEWS);
}

const char* ViewName(View view)
{
  switch (view)
  {
  case View::Observer: return "Observer";
  case View::Game: return "Game HUD";
  case View::Clean: return "Clean";
  }
  return "";
}

// A course whose drawing feeds the step (DrawingFeedsStep, game_facts.h: course 41, whose 47 scenery instances with a
// collider are placed by the draw from the machine the game's camera follows, [data+0x2A83C], written by fn_1_9C724
// from the viewport's camera, and only for instances drawn, so the camera's place counts too). A replay there replays
// the race only as its recorder's game drew it: its own racer, the chase camera with the views the recording's inputs
// choose. So nothing is offered.
CourseRule RuleFor(u32 course)
{
  CourseRule rule;
  if (DrawingFeedsStep(course))
  {
    rule.follow_others = false;
    rule.kinds = 0;
  }
  return rule;
}

bool KindAllowed(const CourseRule& rule, Kind kind)
{
  return (rule.kinds >> static_cast<u32>(kind) & 1) != 0;
}

bool Racing(const Racer& r)
{
  return r.present && !r.out && !r.finished;
}

bool Pickable(const Racer& r)
{
  return r.present && (!r.out || r.drawn);
}

ResultsPick ReadResultsPick(u32 word)
{
  if ((word >> 31) == 0)  // (the top bit: a pick was written)
    return {};
  return {true, word & 0xFF, (word >> 8) & 0xFF};
}

const char* ResultsWhyText(u32 why)
{
  switch (static_cast<ResultsWhy>(why))
  {
    case ResultsWhy::Own: return "its own machine (finished, racing or put back)";
    case ResultsWhy::Wreck: return "its own wreck, still drawn where it lies";
    case ResultsWhy::Winner: return "the winner: its own machine is gone (exploded or fallen)";
    case ResultsWhy::Course: return "its own seat: the course's rule (its scenery follows the camera's machine)";
    case ResultsWhy::Keep: return "the seat a spectator watches";
    case ResultsWhy::Alone: return "its own seat: its machine is gone and no racer is left to follow";
    case ResultsWhy::Gone: return "the winner: its own wreck went during the results";
  }
  return "an unknown reason";
}

// (render1-vk159: a finished racer leads too: "the leader still racing" cut through every finisher in turn at a race's
// end, one cut every few steps, 25 cuts in 6 s on a 30-racer field: run w1. The race's leader after the line is its winner.)
u32 Leader(const Racers& racers)
{
  u32 best = NOBODY, best_racing = NOBODY;
  for (u32 i = 0; i < MOST; ++i)
  {
    const Racer& r = racers[i];
    if (!Pickable(r))
      continue;
    if (best == NOBODY || r.rank < racers[best].rank)
      best = i;
    if (!r.out && (best_racing == NOBODY || r.rank < racers[best_racing].rank))
      best_racing = i;
  }
  return best_racing != NOBODY ? best_racing : best;
}

u32 ClosestBattle(const Racers& racers)
{
  // the racers still racing in race order
  std::array<u32, MOST> order{};
  u32 n = 0;
  for (u32 i = 0; i < MOST; ++i)
  {
    if (!Racing(racers[i]))
      continue;
    u32 at = n++;
    for (; at > 0 && racers[order[at - 1]].rank > racers[i].rank; --at)
      order[at] = order[at - 1];
    order[at] = i;
  }
  u32 behind = NOBODY;
  float least = 0;
  for (u32 k = 1; k < n; ++k)
  {
    const float gap = std::fabs(racers[order[k - 1]].distance - racers[order[k]].distance);
    if (behind == NOBODY || gap < least)
    {
      behind = order[k];
      least = gap;
    }
  }
  return behind;
}

u32 ByRank(const Racers& racers, u32 from, int by)
{
  std::array<u32, MOST> order{};
  u32 n = 0, at_from = NOBODY;
  for (u32 i = 0; i < MOST; ++i)
  {
    if (!racers[i].present)
      continue;
    u32 at = n++;
    for (; at > 0 && racers[order[at - 1]].rank > racers[i].rank; --at)
      order[at] = order[at - 1];
    order[at] = i;
  }
  for (u32 k = 0; k < n; ++k)
    if (order[k] == from)
      at_from = k;
  if (at_from == NOBODY)
  {
    for (u32 k = 0; k < n; ++k)
      if (Pickable(racers[order[k]]))
        return order[k];
    return NOBODY;
  }
  // `by` pickable places on, round; the racers that may not be picked are passed over (they keep their places, so a
  // walk from a racer that just went still starts where it was)
  const int step = by < 0 ? -1 : 1;
  int left = by < 0 ? -by : by;
  int at = static_cast<int>(at_from);
  const int places = static_cast<int>(n);
  for (u32 tries = 0; left > 0 && tries < n; ++tries)
  {
    at = ((at + step) % places + places) % places;
    if (Pickable(racers[order[static_cast<u32>(at)]]))
      --left;
  }
  const u32 to = order[static_cast<u32>(at)];
  return Pickable(racers[to]) ? to : NOBODY;
}

Direction DirectionOf(const char* word)
{
  const std::string_view w = word ? word : "";
  return w == "leader" ? Direction::Leader : w == "auto" ? Direction::Auto : Direction::Off;
}

const char* DirectionName(Direction direction)
{
  switch (direction)
  {
  case Direction::Off: return "off";
  case Direction::Leader: return "leader";
  case Direction::Auto: return "auto";
  }
  return "";
}

const char* WhyText(Why why)
{
  switch (why)
  {
  case Why::None: return "none";
  case Why::Start: return "start";
  case Why::Joined: return "joined";
  case Why::Moved: return "moved";
  case Why::Leader: return "leader";
  case Why::Battle: return "battle";
  case Why::Roam: return "roam";
  case Why::Out: return "out";
  case Why::Away: return "away";
  case Why::Finished: return "finished";
  case Why::Finish: return "finish";
  }
  return "";
}

u32 CamerasNext(const Racers& racers, u32 asked)
{
  if (asked >= MOST)
    return NOBODY;
  u32 count = 0;
  for (const Racer& r : racers)
    count += r.present ? 1 : 0;
  u32 rank = racers[asked].rank;
  for (u32 tries = 0; tries < count; ++tries)
  {
    if (++rank >= count)
      rank = 0;
    for (u32 i = 0; i < MOST; ++i)
      if (racers[i].present && racers[i].rank == rank && !racers[i].out)
        return i;
  }
  return NOBODY;
}

Director::Director(Direction direction, const DirectorNumbers& numbers) : m_direction(direction), m_n(numbers)
{
  Forget();
}

void Director::Forget()
{
  m_close.fill(NOBODY);
  m_mark.fill(0);
  m_pace.fill(0);
  m_marked = NOBODY;
}

bool Director::May(const Racers& racers, u32 racer) const
{
  return racer < MOST && Racing(racers[racer]) && (!m_humans || racers[racer].human);
}

// What the step's choices are made from: the racers still racing in race order, how long each has been close
// to the one ahead, and each one's pace.
void Director::Read(u32 step, const Racers& racers)
{
  m_racing = 0;
  m_humans = false;
  for (u32 i = 0; i < MOST; ++i)
  {
    if (!Racing(racers[i]))
    {
      m_close[i] = NOBODY;
      continue;
    }
    m_humans = m_humans || (m_n.humans_first && racers[i].human);
    u32 at = m_racing++;
    for (; at > 0 && racers[m_order[at - 1]].rank > racers[i].rank; --at)
      m_order[at] = m_order[at - 1];
    m_order[at] = i;
  }
  for (u32 k = 0; k < m_racing; ++k)
  {
    const u32 i = m_order[k];
    const bool close = k > 0 && m_pace[i] > 0 &&
                       std::fabs(racers[m_order[k - 1]].distance - racers[i].distance) <= m_n.battle_gap * m_pace[i];
    if (!close)
      m_close[i] = NOBODY;
    else if (m_close[i] == NOBODY)
      m_close[i] = step;
  }
  if (m_n.pace_steps != 0 && step % m_n.pace_steps == 0)
  {
    for (u32 i = 0; i < MOST; ++i)
    {
      m_pace[i] = m_marked != NOBODY && step > m_marked && racers[i].present
                      ? (racers[i].distance - m_mark[i]) / static_cast<float>(step - m_marked)
                      : 0;
      m_mark[i] = racers[i].distance;
    }
    m_marked = step;
  }
}

u32 Director::ToFinish(const Racers& racers, u32 racer) const
{
  if (racer >= MOST || !Racing(racers[racer]) || racers[racer].left < 0 || !(m_pace[racer] > 0))
    return NEVER;
  const float steps = racers[racer].left / m_pace[racer];
  return steps >= static_cast<float>(NEVER) ? NEVER : steps <= 0 ? 0 : static_cast<u32>(steps);
}

// The best placed of the racers that may be shown (m_order is in race order).
u32 Director::Lead(const Racers& racers) const
{
  for (u32 k = 0; k < m_racing; ++k)
    if (May(racers, m_order[k]))
      return m_order[k];
  return NOBODY;
}

// The closest pair next to each other in race order, and of it the racer to show: the one behind (the picture
// then has the one ahead in it), or the one ahead when the one behind may not be shown. `settled`: only pairs
// that have stayed close battle_steps and fight for one of the first places; else any pair. Never the racer
// followed now. NOBODY: none.
u32 Director::BestFight(u32 step, const Racers& racers, bool settled, u32* with) const
{
  u32 best = NOBODY;
  float least = 0;
  for (u32 k = 1; k < m_racing; ++k)
  {
    const u32 ahead = m_order[k - 1], behind = m_order[k];
    if (settled && (racers[ahead].rank >= m_n.battle_places || m_close[behind] == NOBODY ||
                    step - m_close[behind] < m_n.battle_steps))
      continue;
    const u32 show = May(racers, behind) ? behind : May(racers, ahead) ? ahead : NOBODY;
    if (show == NOBODY || show == m_follow)
      continue;
    const float gap = std::fabs(racers[ahead].distance - racers[behind].distance);
    if (best != NOBODY && gap >= least)
      continue;
    best = show;
    least = gap;
    if (with)
      *with = show == behind ? ahead : behind;
  }
  return best;
}

// The fight shown is still on: both race, and they have not come apart.
bool Director::Fighting(const Racers& racers) const
{
  if (m_follow >= MOST || m_with >= MOST || !Racing(racers[m_follow]) || !Racing(racers[m_with]))
    return false;
  const float pace = std::max(m_pace[m_follow], m_pace[m_with]);
  return pace > 0 && std::fabs(racers[m_follow].distance - racers[m_with].distance) <= m_n.battle_gap * m_n.battle_release * pace;
}

Cut Director::CutTo(u32 step, u32 to, Why why, Shot shot, u32 least, u32 with)
{
  Cut cut;
  cut.why = why;
  cut.step = step;
  cut.from = m_follow;
  cut.to = to;
  m_follow = to;
  m_shot = shot;
  m_from = step;
  m_least = least;
  m_gone = NOBODY;
  m_with = with;
  ++m_cuts;
  return cut;
}

Cut Director::Step(u32 step, const Racers& racers, bool from_go)
{
  if (m_direction == Direction::Off || (m_begun && step == m_last))
    return {};
  Why anew = Why::None;
  if (!m_begun)
  {
    anew = from_go ? Why::Start : Why::Joined;
    m_exact = from_go;
  }
  else if (step != m_last + 1)
  {
    m_exact = false;
    if (step < m_last || step - m_last > m_n.skip_most)
    {
      anew = Why::Moved;
      Forget();
    }
  }
  m_begun = true;
  m_last = step;
  Read(step, racers);
  const u32 lead = Lead(racers);
  if (anew != Why::None || m_follow >= MOST || !racers[m_follow].present)
  {
    // nobody races (a replay moved past the finish): the picture stays where it is
    if (lead == NOBODY)
      return {};
    return CutTo(step, lead, anew != Why::None ? anew : Why::Leader, Shot::Lead, m_n.shot_least);
  }
  const Racer& now = racers[m_follow];
  const u32 age = step - m_from;
  // the racer followed is out: the game's cameras have moved already, to the next in race order. That one is held
  // a whole shot (the cut is this one, not two: another racer here would be a second cut a frame after the cameras'),
  // unless it has finished while others race. (Before 2026-12-03 it was held only out_hold, 2 s, and the leader's or a
  // fight's cut came at once after it: in Overdrive and Knockout, where racers go out all the time, the picture hopped)
  if (now.out)
  {
    u32 to = CamerasNext(racers, m_follow);
    if (to != NOBODY && !Racing(racers[to]) && lead != NOBODY)
      to = lead;
    if (to == NOBODY || to == m_follow)
      return {};
    return CutTo(step, to, Why::Out, Shot::Hold, m_n.shot_least);
  }
  // it has finished, or its player has left while another player races: a moment more, then the best placed still
  // racing (with no player racing a seat the AI drives is a computer's as any other)
  if (now.finished || (now.away && m_humans && lead != m_follow))
  {
    if (m_gone == NOBODY)
      m_gone = step;
    if (lead == NOBODY || step - m_gone < (now.finished ? m_n.finish_hold : m_n.out_hold))
      return {};
    return CutTo(step, lead, now.finished ? Why::Finished : Why::Away, Shot::Lead, m_n.shot_least);
  }
  m_gone = NOBODY;
  if (lead == NOBODY)
    return {};
  const u32 lead_in = ToFinish(racers, lead);
  // a shot a racer going out forced may begin within finish_call + shot_least of the leader's finish (no other shot of
  // another racer does): it gives way to the leader's finish call after out_hold, so the winner's line is in the picture
  const bool finish_first = m_shot == Shot::Hold && m_follow != lead && lead_in < m_n.finish_call && age >= m_n.out_hold;
  if (age < m_least && !finish_first)
    return {};
  // no cut away from a racer about to finish
  if (ToFinish(racers, m_follow) < m_n.finish_guard)
    return {};
  if (m_follow != lead)
  {
    if (lead_in < m_n.finish_call)
      return CutTo(step, lead, Why::Finish, Shot::Lead, m_n.shot_least);
    bool back = false;
    switch (m_shot)
    {
    case Shot::Lead: back = true; break;  // the lead changed
    case Shot::Hold: back = true; break;
    case Shot::Battle: back = !Fighting(racers) || age >= m_n.shot_most; break;
    case Shot::Roam: back = age >= m_n.roam_steps; break;
    }
    // (a computer's machine shown while a player races: the one the cameras moved to. Not past its moment)
    if (back || !May(racers, m_follow))
      return CutTo(step, lead, Why::Leader, Shot::Lead, m_n.shot_least);
    return {};
  }
  // the leader is followed (a fight's racer that took the lead is the leader's shot from here)
  m_shot = Shot::Lead;
  m_with = NOBODY;
  if (m_direction != Direction::Auto || lead_in < m_n.finish_call + m_n.shot_least)
    return {};
  u32 with = NOBODY;
  if (const u32 fight = BestFight(step, racers, true, &with); fight != NOBODY)
    return CutTo(step, fight, Why::Battle, Shot::Battle, m_n.shot_least, with);
  if (age < m_n.shot_most)
    return {};
  u32 roam = BestFight(step, racers, false, &with);
  for (u32 k = 0; roam == NOBODY && k < m_racing; ++k)
    if (m_order[k] != m_follow && May(racers, m_order[k]))
      roam = m_order[k];
  if (roam == NOBODY)
    return {};
  return CutTo(step, roam, Why::Roam, Shot::Roam, m_n.shot_least);
}

Asked Map(Role role, const Pad& now, const Pad& before)
{
  Asked a;
  const u16 pressed = static_cast<u16>(now.buttons & ~before.buttons);
  a.racer = (pressed & PAD_RIGHT) != 0 ? 1 : (pressed & PAD_LEFT) != 0 ? -1 : 0;
  a.kind = (pressed & PAD_DOWN) != 0 ? 1 : (pressed & PAD_UP) != 0 ? -1 : 0;
  const bool up = now.cstick_y >= CSTICK_PUSHED, up_before = before.cstick_y >= CSTICK_PUSHED;
  const bool down = now.cstick_y <= -CSTICK_PUSHED, down_before = before.cstick_y <= -CSTICK_PUSHED;
  a.variant = up && !up_before ? 1 : down && !down_before ? -1 : 0;
  a.leader = (pressed & PAD_X) != 0;
  a.battle = (pressed & PAD_Y) != 0;
  a.overlay = (pressed & PAD_Z) != 0;
  if (MayScrub(role))
  {
    const bool l = (now.buttons & PAD_L) != 0, r = (now.buttons & PAD_R) != 0;
    a.scrub = l == r ? 0 : l ? -1 : 1;
    a.stick = now.stick_x;
    a.pause = (pressed & PAD_A) != 0;
  }
  return a;
}

Controls::Controls(Role role, u32 course, u32 first)
    : m_role(role), m_rule(RuleFor(course)), m_first(first), m_follow(first)
{
}

bool Controls::Click(u32 racer, const Racers& racers)
{
  if (racer >= MOST || (!m_rule.follow_others && racer != m_first) || !Pickable(racers[racer]))
    return false;
  m_clicked = racer;
  return true;
}

bool Controls::ClickKind(Kind kind)
{
  if (!KindAllowed(m_rule, kind))
    return false;
  m_clicked_kind = static_cast<int>(kind);
  return true;
}

void Controls::ClickOverlay()
{
  m_clicked_overlay = true;
}

void Controls::ClickLeader()
{
  m_clicked_leader = true;
}

void Controls::ClickBattle()
{
  m_clicked_battle = true;
}

void Controls::Seen(u32 racer)
{
  if (racer < MOST)
    m_follow = racer;
}

void Controls::Choose(u32 racer, Follow how)
{
  m_how = how;
  if (racer == NOBODY || racer == m_follow)
    return;
  if (!m_rule.follow_others && racer != m_first)
    return;
  m_follow = racer;
  m_changed = true;
}

bool Controls::Direct(Direction direction, bool from_go, const DirectorNumbers& numbers)
{
  if (direction == Direction::Off || !m_rule.follow_others)
    return false;
  m_director.emplace(direction, numbers);
  m_from_go = from_go;
  m_how = Follow::Director;
  return true;
}

bool Controls::SetKind(Kind kind)
{
  if (!KindAllowed(m_rule, kind) || kind == m_kind)
    return false;
  m_kind = kind;
  m_kind_chosen = true;
  m_variant = 0;
  m_kind_changed = true;
  return true;
}

Frame Controls::Next(const Pad& pad, const Racers& racers, u32 step)
{
  Cut cut;
  const Asked a = Map(m_role, pad, m_before);
  m_before = pad;
  m_changed = m_kind_changed = false;
  if (a.overlay || std::exchange(m_clicked_overlay, false))
    m_view = NextView(m_view);
  const bool leader = a.leader || std::exchange(m_clicked_leader, false);
  const bool battle = a.battle || std::exchange(m_clicked_battle, false);
  // the racer: a click or a D-pad press picks one; X and Y follow the leader or the battle from then on
  if (const u32 clicked = std::exchange(m_clicked, NOBODY); clicked != NOBODY)
    Choose(clicked, Follow::Chosen);
  else if (a.racer != 0)
    Choose(ByRank(racers, m_follow, a.racer), Follow::Chosen);
  else if (leader)
  {
    m_leader_frames = 0;
    Choose(Leader(racers), Follow::Leader);
  }
  else if (battle)
  {
    m_battle_frames = 0;
    Choose(ClosestBattle(racers), Follow::Battle);
  }
  else if (m_how == Follow::Leader)
  {
    // a new leader after LEADER_HOLD frames on this one; at once when the one followed is out
    const bool there = m_follow < MOST && racers[m_follow].present && !racers[m_follow].out;
    if (++m_leader_frames >= LEADER_HOLD || !there)
    {
      const u32 next = Leader(racers);
      if (next != NOBODY && next != m_follow)
        m_leader_frames = 0;
      Choose(next, Follow::Leader);
    }
  }
  else if (m_how == Follow::Battle)
  {
    // held a while, then the closest battle again; at once when the one watched is no longer racing
    const bool racing = m_follow < MOST && Racing(racers[m_follow]);
    if (++m_battle_frames >= BATTLE_HOLD || !racing)
    {
      const u32 next = ClosestBattle(racers);
      if (next != NOBODY && next != m_follow)
        m_battle_frames = 0;
      Choose(next, Follow::Battle);
    }
  }
  else if (m_how == Follow::Director && m_director)
  {
    cut = m_director->Step(step, racers, m_from_go);
    if (cut)
      Choose(cut.to, Follow::Director);
  }
  // the camera kind: a button, or the D-pad through the kinds the course allows
  if (const int clicked = std::exchange(m_clicked_kind, -1); clicked >= 0)
    SetKind(static_cast<Kind>(clicked));
  else if (a.kind != 0 && m_rule.kinds != 0)
  {
    u32 k = static_cast<u32>(m_kind);
    for (u32 tries = 0; tries < KINDS; ++tries)
    {
      k = (k + KINDS + static_cast<u32>(a.kind)) % KINDS;
      if (KindAllowed(m_rule, static_cast<Kind>(k)))
        break;
    }
    SetKind(static_cast<Kind>(k));
  }
  if (a.variant != 0 && IsFixed(m_kind))
  {
    const u32 n = FIXED_VARIANTS[FixedType(m_kind)];
    m_variant = (m_variant + n + static_cast<u32>(a.variant)) % n;
    m_kind_changed = true;
  }
  Frame f;
  f.follow = m_follow;
  f.kind = m_kind;
  f.kind_chosen = m_kind_chosen;
  f.variant = m_variant;
  f.follow_changed = m_changed;
  f.kind_changed = m_kind_changed;
  f.view = m_view;
  f.overlay = m_view != View::Clean;
  f.scrub = a.scrub;
  f.stick = a.stick;
  f.pause = a.pause;
  f.cut = cut;
  return f;
}
}  // namespace fzgx::spectator
