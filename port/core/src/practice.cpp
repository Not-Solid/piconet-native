// Practice with rewind: the decision of each displayed frame (fzgx/practice.h says what it is).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "fzgx/practice.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace fzgx::practice
{
double ScrubSpeed(int stick_x)
{
  const int tilt = std::abs(stick_x);
  if (tilt <= STICK_DEAD)
    return 0;
  // 0 just past the dead zone, 1 at full tilt
  const double u = std::min(1.0, static_cast<double>(tilt - STICK_DEAD) / (STICK_FULL - STICK_DEAD));
  // evenly from a quarter to the race's speed over the first half; then doubling three times over the second half
  const double speed = u <= 0.5 ? SLOWEST + (HALF_TILT - SLOWEST) * (u / 0.5)
                                : HALF_TILT * std::pow(FASTEST / HALF_TILT, (u - 0.5) / 0.5);
  return stick_x < 0 ? -speed : speed;
}

u32 Rewind::Position() const
{
  if (m_mode == Mode::Racing)
    return m_front;
  return static_cast<u32>(m_position);
}

Frame Rewind::Next(const Pad& pad, u32 at)
{
  if (m_words.stands)
    return NextStands(pad, at);
  m_before = m_buttons;
  m_buttons = pad.buttons;
  Frame frame;
  // D-pad right saves the moment on screen: the front while racing, the position while paused or counting down
  if (m_words.save && Pressed(BUTTON_RIGHT))
  {
    m_save = Position();
    ++m_counts.saves;
    frame.saved = true;
  }
  else if (m_words.save && Pressed(BUTTON_LEFT) && m_save)
  {
    Load();
    frame.loaded = true;
  }
  else if (m_words.pause && Pressed(BUTTON_START))
  {
    switch (m_mode)
    {
    case Mode::Racing:
      m_mode = Mode::Paused;
      m_position = m_front;
      ++m_counts.pauses;
      break;
    case Mode::Paused:
      m_mode = Mode::Countdown;
      m_countdown = m_words.countdown;
      break;
    case Mode::Countdown:  // Start in the countdown stands again where it was
      m_mode = Mode::Paused;
      m_countdown = 0;
      break;
    }
  }
  else if (m_mode == Mode::Paused)
    m_position = Scrubbed(ScrubSpeed(pad.stick_x), Oldest());
  if (m_mode == Mode::Countdown && !frame.loaded && (m_countdown == 0 || --m_countdown == 0))
  {
    const u32 at = Position();
    m_mode = Mode::Racing;
    if (at < m_front)
    {
      Branch(at);
      frame.branch = true;
    }
  }
  frame.run = m_mode == Mode::Racing;
  frame.step = Position();
  return frame;
}

// The pause as stood steps (Words::stands): the front runs on in every frame that stands there, a paused one or the
// countdown's, each a step whose row stands it; an earlier moment is shown; a resume from one branches there at once.
// A step runs only from the memory of the front (`at`): else the frame shows the moment it is to run from, and the
// next frame runs it.
Frame Rewind::NextStands(const Pad& pad, u32 at)
{
  m_before = m_buttons;
  m_buttons = pad.buttons;
  Frame frame;
  if (m_words.save && Pressed(BUTTON_RIGHT))
  {
    m_save = Position();
    ++m_counts.saves;
    frame.saved = true;
  }
  else if (m_words.save && Pressed(BUTTON_LEFT) && m_save)
  {
    Load();
    m_resume_due = true;
    frame.loaded = true;
  }
  else if (m_words.pause && Pressed(BUTTON_START))
  {
    switch (m_mode)
    {
    case Mode::Racing:
      m_mode = Mode::Paused;
      m_position = m_front;
      ++m_counts.pauses;
      break;
    case Mode::Paused:
      m_mode = Mode::Countdown;
      m_countdown = m_words.countdown;
      m_resume_due = true;
      break;
    case Mode::Countdown:  // Start in the countdown stands again, at the front it has reached
      m_mode = Mode::Paused;
      m_position = m_front;
      m_countdown = 0;
      m_resume_due = false;
      break;
    }
  }
  else if (m_mode == Mode::Paused)
    m_position = Scrubbed(ScrubSpeed(pad.stick_x), Earliest());
  const auto from_here = [&](u32 step) { return at == NOT_KNOWN || at == step; };
  if (m_mode == Mode::Countdown && m_resume_due)
  {
    const u32 from = Position();
    if (!from_here(from))  // (the memory is not at the moment yet: shown first)
    {
      frame.step = from;
      return frame;
    }
    m_resume_due = false;
    if (from < m_front)
    {
      Branch(from);
      frame.branch = true;
    }
    m_position = m_front;
  }
  if (m_mode == Mode::Countdown && m_countdown == 0)
    m_mode = Mode::Racing;
  const bool front = m_mode == Mode::Racing || m_mode == Mode::Countdown || m_position >= m_front;
  frame.step = front ? m_front : Position();
  if (!front || !from_here(m_front))
    return frame;  // an earlier moment shown, or the front's to be shown first
  frame.run = true;
  if (m_mode == Mode::Paused)
    frame.stand = true;
  else if (m_mode == Mode::Countdown)
  {
    frame.stand = true;
    frame.count = m_countdown--;
  }
  return frame;
}

void Rewind::Load()
{
  m_position = std::max(*m_save, Earliest());
  m_mode = Mode::Countdown;
  m_countdown = m_words.countdown;
  ++m_counts.loads;
}

void Rewind::Seek(u32 step)
{
  if (m_mode != Mode::Paused)
    return;
  m_position = std::clamp(StepAt(Timeline(std::clamp(step, Earliest(), m_front))), Earliest(), m_front);
}

void Rewind::StepBy(int by)
{
  if (m_mode != Mode::Paused)
    return;
  const u32 lowest = m_words.stands ? Earliest() : Oldest();
  const std::int64_t place = static_cast<std::int64_t>(Timeline(Position())) + by;
  const std::int64_t lo = Timeline(lowest), hi = Timeline(m_front);
  m_position = std::clamp(StepAt(static_cast<u32>(std::clamp(place, lo, hi))), lowest, m_front);
}

u32 Rewind::Timeline(u32 step) const
{
  u32 place = step - std::min(step, m_stood_gone);
  for (const Stood& run : m_stood)
  {
    if (run.begin >= step)
      break;
    place -= std::min(step, run.end) - run.begin;
  }
  return place;
}

u32 Rewind::StepAt(u32 place) const
{
  u32 step = place + m_stood_gone;
  for (const Stood& run : m_stood)
  {
    if (run.begin > step)
      break;
    step += run.end - run.begin;
  }
  return step;
}

double Rewind::Scrubbed(double speed, u32 lowest) const
{
  const double at = m_position, whole = std::floor(at);
  const double lo = Timeline(lowest), hi = Timeline(m_front);
  const double place = std::clamp(Timeline(static_cast<u32>(whole)) + (at - whole) + speed, lo, hi);
  const double step = StepAt(static_cast<u32>(place)) + (place - std::floor(place));
  return std::clamp(step, static_cast<double>(lowest), static_cast<double>(m_front));
}

void Rewind::Resume(bool now)
{
  if (m_mode == Mode::Countdown && now && !m_words.stands)
  {
    m_countdown = 0;
    return;
  }
  if (m_mode != Mode::Paused)
    return;
  m_mode = Mode::Countdown;
  m_countdown = now ? 0 : m_words.countdown;
  m_resume_due = true;
}

void Rewind::Ran(u32 step)
{
  if (step != m_front || (m_mode != Mode::Racing && !m_words.stands))
  {
    ++m_misses;
    return;
  }
  if (WantsKey(step) && (m_kept.empty() || m_kept.back() < step))
    m_kept.push_back(step);
  if (m_words.stands && m_mode != Mode::Racing)  // (a stood step: paused at the front, or the countdown's)
  {
    if (!m_stood.empty() && m_stood.back().end == step)
      m_stood.back().end = step + 1;
    else
      m_stood.push_back({step, step + 1});
  }
  m_front = step + 1;
  if (m_mode != Mode::Racing && m_position >= step)  // (stood at the front: the picture is the front's)
    m_position = m_front;
  Expire();
}

// What fell out of the buffer: the save, once the race has run the reach past it; the keys before the one the
// oldest moment is reached from.
void Rewind::Expire()
{
  const u32 oldest = Oldest();
  m_gone = oldest;
  if (m_save && *m_save < oldest)
  {
    m_save.reset();
    ++m_counts.saves_expired;
  }
  while (!m_stood.empty() && m_stood.front().end <= oldest)  // (out of the buffer: counted, places unchanged)
  {
    m_stood_gone += m_stood.front().end - m_stood.front().begin;
    m_stood.erase(m_stood.begin());
  }
  const u32 key = KeyFor(oldest);
  const auto keep = std::lower_bound(m_kept.begin(), m_kept.end(), key);
  m_dropped.insert(m_dropped.end(), m_kept.begin(), keep);
  m_kept.erase(m_kept.begin(), keep);
}

// The race runs on from the moment before `at`: what came after it is gone, a save in it too.
void Rewind::Branch(u32 at)
{
  m_front = at;
  while (!m_stood.empty() && m_stood.back().begin >= at)  // (the stood steps past it are gone with the rest)
    m_stood.pop_back();
  if (!m_stood.empty() && m_stood.back().end > at)
    m_stood.back().end = at;
  ++m_counts.branches;
  if (m_save && *m_save > at)
  {
    m_save.reset();
    ++m_counts.saves_dropped;
  }
  const auto after = std::upper_bound(m_kept.begin(), m_kept.end(), at);
  m_dropped.insert(m_dropped.end(), after, m_kept.end());
  m_kept.erase(after, m_kept.end());
}

Pad HoldToRewind::Merge(const Pad& pad, u16 buttons, int c_stick_x, int c_stick_y, Mode now, int* step)
{
  // each tilt with hysteresis: a clear push begins it, back near the centre ends it; none before a rest was seen. A
  // push begins along the axis it is most along, and only while the other axis's tilt is off: the one that began holds
  // until it ends
  const int across = std::abs(c_stick_x), upright = std::abs(c_stick_y);
  m_rested = m_rested || (across < C_STICK_RELEASE && upright < C_STICK_RELEASE);
  m_tilt = m_rested && (m_tilt ? across >= C_STICK_RELEASE
                               : m_upright == 0 && across >= C_STICK_START && across >= upright);
  if (m_upright == 0 || upright < C_STICK_RELEASE)
    m_upright = m_rested && !m_tilt && upright >= C_STICK_START && upright > across ? (c_stick_y > 0 ? 1 : -1) : 0;
  Pad out = Across(pad, buttons, c_stick_x, now, step);
  // up saves, down loads: Practice's D-pad right and left, held while the push is (a press to the Rewind once)
  if (m_upright != 0 && (out.buttons & BUTTON_START) == 0)
    out.buttons |= m_upright > 0 ? BUTTON_RIGHT : BUTTON_LEFT;
  return out;
}

Pad HoldToRewind::Across(const Pad& pad, u16 buttons, int c_stick_x, Mode now, int* step)
{
  const bool tilted = m_tilt, a = (buttons & PAD_A) != 0;
  const bool l = (buttons & PAD_L) != 0, r = (buttons & PAD_R) != 0;
  *step = 0;
  if (now == Mode::Racing && !tilted && !m_started)
    m_own = false;
  const bool a_pressed = a && !m_a_was, menu = (pad.buttons & BUTTON_START) != 0, menu_pressed = menu && !m_menu_was;
  m_a_was = a, m_menu_was = menu;
  // Start while the C-stick's picture stands: the pause is Start's from here, with its menu (that press, however long
  // it is held, no resume; the drive's pad has no Start: there it is the hand-back)
  if (m_own && now == Mode::Paused && menu_pressed && !m_started)
    m_own = false, m_lr = 0, m_menu_held = true;
  m_menu_held = m_menu_held && menu;
  if (m_menu_held)
  {
    Pad mine = pad;
    mine.buttons &= static_cast<u16>(~BUTTON_START);
    return mine;
  }
  if (!m_own && (now != Mode::Racing || !tilted))
  {
    m_lr = 0;
    return pad;
  }
  m_own = true;
  Pad out;
  bool start = false;
  m_lr = l != r ? m_lr + 1 : 0;
  if (now == Mode::Paused)
  {
    if (tilted)
      out.stick_x = std::clamp(c_stick_x * STICK_FULL / C_STICK_FULL, -STICK_FULL, STICK_FULL);
    else if (a_pressed)
      start = true;
    else if (m_lr == 1 || (m_lr > STEP_DELAY && (m_lr - STEP_DELAY) % STEP_EVERY == 0))
      *step = l ? -1 : 1;
  }
  else
    start = tilted;  // (racing: the tilt pauses; counting down: it stands again)
  // (a press the frame after another is no press: it waits a frame)
  if (start && !m_started)
    out.buttons = BUTTON_START;
  m_started = out.buttons != 0;
  return out;
}

bool Line::Ran(u32 step, std::vector<u8> row, u32 checksum)
{
  if (step < m_written || step > End())
    return false;
  if (step < End())
    m_steps.resize(step - m_first);  // a step run again: what followed it is another run's
  m_steps.push_back({std::move(row), checksum});
  return true;
}

void Line::Cut(u32 at)
{
  if (at < End())
    m_steps.resize(std::max(at, m_written) - m_first);
}

const Line::Step* Line::At(u32 step) const
{
  return step >= m_first && step < End() ? &m_steps[step - m_first] : nullptr;
}

std::vector<std::pair<u32, Line::Step>> Line::TakeFinal(u32 below)
{
  std::vector<std::pair<u32, Step>> out;
  for (; m_written < std::min(below, End()); ++m_written)
    out.emplace_back(m_written, m_steps[m_written - m_first]);
  return out;
}

std::vector<u32> Rewind::TakeDropped()
{
  std::vector<u32> out;
  out.swap(m_dropped);
  return out;
}
}  // namespace fzgx::practice
