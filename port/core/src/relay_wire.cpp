// The relay's packets: the one place a datagram of the relay is received and its bytes are read (Drain, Handle),
// and what this game sends it (Send, SendInputs, Ping).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "net_internal.h"

#include "board_net.h"

#include "host_timers.h"
#include "helpers.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <format>
#include <string>
#include <utility>
#include <vector>

namespace fzgx::net
{
using namespace std::chrono_literals;

namespace
{
u64 Get64(const u8* p)
{
  u64 v = 0;
  for (int i = 0; i < 8; ++i)
    v = v << 8 | p[i];
  return v;
}

int s_exit_code = 0;  // what the process ends with (ExitCode): a game started again into a race that was over, or
                      // one closed while its seat raced (Shutdown, session.cpp)

// "joined" for a game started again into its race, from a relay that says the race is over (or the seat left it for
// good): nothing to rejoin. The game stops at once, under LOADING, and its exit code says why (the launcher takes the
// player back to the lobby). Left unanswered, such a Join would hold the game under LOADING until closed (run
// rj-p3c).
void TakeTheRaceOver(Session& s, const relay::Joined& j)
{
  if (s.exit_sent)
    return;
  s.exit_sent = true;
  s.phase = Phase::Failed;
  s_exit_code = EXIT_RACE_OVER;
  Notice("fzgx: the relay says the race is over (frame {}): nothing to rejoin; stopping", j.closed);
  PlayerLeaves(s, std::max(s.checked, s.work.step), "the relay says the race is over");
  TheHost().RequestStop();
}

// "joined" that says "over" to a game whose racer races, the answer to the Join it sent with no official frame for
// REJOIN_AFTER: the relay has ended the race (the operator's end from the dashboard, or the relay's time limit: every
// seat out at once, nothing more sent, the race dropped) or this seat's part in it. The frame count it gives is where
// the relay stopped, the same for every game of the race; no frame comes after it, so the race ends here where this
// game's official frames end, at that count or below it (a frame the relay closed as it ended and sent no game, or
// one lost on the way that cannot come now). Every game ends its race at that step (frame.cpp EndAtTheRelaysEnd).
// (Answered so, a racer waited 120 s for frames that never came and stood still until it was closed: m211,
// 2026-11-07, ended from the dashboard.)
void TakeTheRelaysEnd(Session& s, const relay::Joined& j)
{
  if (s.relay_end != NEVER || s.exit_sent || s.phase != Phase::Running || s.playback)
    return;
  s.relay_end = std::min(j.closed, Have(s));
  Notice("fzgx: the relay ended the race at its frame {} ({} official frames here, this game's newest step {}): the "
         "race ends at step {}",
         j.closed, Have(s), s.frontier, s.relay_end);
}

// "joined" while the race runs: the answer to a Join sent again (the network dropped, or the address changed). The
// cookie is the new address's; a seat the relay had handed to the AI meanwhile catches up from this game's own step,
// and is the player's again from the step a "seat back" names.
void TakeJoinedAgain(Session& s, const relay::Joined& j)
{
  s.cookie = j.cookie;
  s.target = std::max(s.target, j.closed);
  if (s.watcher && (j.flags & relay::JOINED_OVER) != 0 && !s.exit_sent)
  {
    // a spectator whose race the relay has dropped (every racer left it): nothing more will come; it stops, as a
    // player leaving the results does
    s.exit_sent = true;
    Notice("fzgx: the relay has dropped the race this spectator watched (frame {}); stopping", j.closed);
    PlayerLeaves(s, std::max(s.checked, s.work.step), "the relay dropped the race watched");
    TheHost().RequestStop();
  }
  if (s.watcher)
    return;  // (a spectator has no seat to come back to: the frames come again from its acknowledgement)
  if ((j.flags & relay::JOINED_OVER) != 0)
    return TakeTheRelaysEnd(s, j);
  if ((j.flags & relay::JOINED_RETURNING) != 0 && !s.returning)
  {
    s.returning = true;
    s.own_from = NEVER;
    s.hand_back = 0;
    Notice("fzgx: back in the race at the relay's frame {} (this game at {}); the AI drives this seat until it is "
           "given back", j.closed, s.official.size());
  }
  else if ((j.flags & relay::JOINED_RETURNING) == 0)
    Notice("fzgx: the relay answered again; this seat still races");
}

// The packets by their types (Body), each decoded by the generated header (relay_packets.g.h, which checks its
// length); the session's own checks are here.

// "joined": this game's seat, and the race's player seats.
void TakeJoined(Session& s, const relay::Joined& j)
{
  if (s.phase != Phase::Joining && s.my_seat == j.seat)
    return TakeJoinedAgain(s, j);
  if (s.phase == Phase::Joining && (j.flags & relay::JOINED_OVER) != 0)
    return TakeTheRaceOver(s, j);
  if (s.phase == Phase::Joining)
  {
    const u32 mask = j.player_seats;
    // Seats of a race only (30): each seat's inputs are written by its number, and the local seat's is where the
    // game looks for its own machine. A relay that says otherwise (a server can be anyone's) is not joined.
    //
    // And the seat is one of them: a seat outside the mask has no row of its own, and the game then waited for
    // frames it could never run (the relay fuzzer)
    if (j.seat >= 30 || mask == 0 || (mask >> 30) != 0 || (mask >> j.seat & 1) == 0)
    {
      if (!s.refused_logged)
        Error("fzgx: the relay names a seat no race has (seat {}, player seats {:08x}); not joined", j.seat, mask);
      s.refused_logged = true;
      return;
    }
    s.my_seat = j.seat;
    s.player_seats = mask;
    s.seats.clear();
    for (int i = 0; i < 32; ++i)
    {
      if (mask >> i & 1)
      {
        if (i == s.my_seat)
          s.my_index = static_cast<int>(s.seats.size());
        s.seats.push_back(i);
      }
    }
    s.phase = Phase::Joined;
    s.seat_have.assign(s.seats.size(), 0);
    GiveTheReplayItsPlace(s);
    s.cookie = j.cookie;
    s.target = j.closed;
    if ((j.flags & relay::JOINED_RETURNING) != 0)
    {
      // the race runs and this seat was away: from step 0, on the official frames, the AI driving it
      s.returning = true;
      s.own_from = NEVER;
    }
    if ((j.flags & relay::JOINED_SPECTATOR) != 0)
    {
      // a spectator (stage A2): no seat of its own, so no input is ever
      // sent (acknowledgements only: SendInputs); the seat named is the machine the game is set up behind, watched
      // first. It watches behind live, on official frames only (spectate.cpp)
      s.watcher = true;
      s.own_from = NEVER;
    }
    Notice("fzgx: joined the race as {} {} of {} player seats{}", s.watcher ? "a spectator, watching seat" : "seat",
           s.my_seat, s.seats.size(),
           s.returning ? std::format("; the race runs (frame {}): catching up", s.target) : std::string());
  }
}

// "pong": this game's own ping back, for the round trip; with the relay's race clock, for the time sync.
void TakePong(Session& s, const relay::Pong& p)
{
  const u64 sent = static_cast<u64>(p.client_ticks);
  const auto now = Clock::now();
  const auto now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count();
  const double rtt = (static_cast<double>(now_ns) - static_cast<double>(sent)) / 1e6;
  // The time is this game's own, sent back. One that is no round trip a race can have (from before the ping, or
  // a minute old) is no answer to a ping of this game: taken, it went into the race clock and, as a number no
  // counter holds, into the mod's round-trip word.
  if (!(rtt >= 0 && rtt <= 60000))
    return;
  s.rtt_samples.push_back(rtt);
  s.summary.Ping(rtt);
  if (s.rtt_samples.size() > 9)
    s.rtt_samples.pop_front();
  std::vector<double> sorted(s.rtt_samples.begin(), s.rtt_samples.end());
  std::sort(sorted.begin(), sorted.end());
  s.rtt_ms = sorted[sorted.size() / 2];
  if (p.relay_ms && s.go)
  {
    // the relay read its clock about half this round trip ago
    const double since_go = std::chrono::duration<double, std::milli>(now - s.go_local).count();
    s.relay_offsets.push_back(*p.relay_ms + rtt / 2 - since_go);
    if (s.relay_offsets.size() > 5)
      s.relay_offsets.pop_front();
    std::vector<double> offsets(s.relay_offsets.begin(), s.relay_offsets.end());
    std::sort(offsets.begin(), offsets.end());
    s.relay_offset_ms = offsets[offsets.size() / 2];
  }
}

// The seats' known records past the whole official frames (LATE INPUTS KEPT, Session::seat_rows): those below the
// whole frames dropped (their rows are official), and each seat index's run of known steps from there.
void SeatsAdvance(Session& s)
{
  const u32 have = static_cast<u32>(s.official.size());
  s.seat_rows.erase(s.seat_rows.begin(), s.seat_rows.lower_bound(have));
  for (std::size_t j = 0; j < s.seat_have.size(); ++j)
  {
    u32 t = std::max(s.seat_have[j], have);
    for (auto it = s.seat_rows.find(t); it != s.seat_rows.end() && it->first == t && (it->second.second >> j & 1) != 0; ++it)
      ++t;
    s.seat_have[j] = t;
  }
}

// "seat rows" (a relay from 0.7.5 on, in a race whose every game takes them): seats' official records that came
// before their whole frame did, and the relay's deadline frontier. Each is final: the same record comes again in its
// official frame. Kept only for steps from the whole frames on and not far past this game's step (as TakeOfficial).
void TakeSeatRows(Session& s, const relay::SeatRows& r)
{
  if (s.seats.empty() || s.watcher || r.player_seats != s.player_seats)
    return;
  const u32 have = static_cast<u32>(s.official.size());
  bool fresh = r.deadline > s.deadline && u64{r.deadline} < u64{s.frontier} + MAX_BEHIND;
  if (fresh)
    s.deadline = r.deadline;
  std::size_t at = 0;
  for (std::size_t j = 0; j < s.seats.size(); ++j)
  {
    const int seat = s.seats[j];
    const u32 length = static_cast<u32>((seat < 16 ? r.lengths0 >> (4 * seat) : r.lengths1 >> (4 * (seat - 16))) & 0xF);
    for (u32 k = 0; k < length; ++k, at += RECORD)
    {
      if (at + RECORD > r.records.size())
        return;  // (lengths that say more than the packet holds: no relay's)
      const u32 t = r.first_frame + k;
      if (t < have || u64{t} >= u64{s.frontier} + MAX_BEHIND)
        continue;
      auto [it, made] = s.seat_rows.try_emplace(t);
      if (made)
        it->second.first.assign(s.seats.size() * RECORD, 0);
      if ((it->second.second >> j & 1) == 0)
      {
        std::copy_n(r.records.begin() + static_cast<std::ptrdiff_t>(at), RECORD, it->second.first.begin() + j * RECORD);
        it->second.second |= 1u << j;
        fresh = true;
      }
    }
  }
  ++s.seat_rows_taken;
  if (fresh)
  {
    s.last_new_official = Clock::now();  // (the relay brings news: WaitFor waits on)
    SeatsAdvance(s);
  }
}

// "official": the frames the relay closed, kept until the ones before them are here. Their rows are of the seats
// joined: a packet that names other seats is not this race's (its length was checked against its own mask).
void TakeOfficial(Session& s, const relay::Official& o)
{
  if (s.seats.empty())
    return;
  if (o.player_seats != s.player_seats)
  {
    if (!s.refused_logged)
      Error("fzgx: the relay sent official frames of player seats {:08x}, this race's are {:08x}; not kept",
            o.player_seats, s.player_seats);
    s.refused_logged = true;
    return;
  }
  const u32 first = o.first_frame;
  const u32 count = o.count;
  const size_t row = s.seats.size() * RECORD;
  s.last_official = Clock::now();
  if (count > 0)
    s.target = std::max(s.target, first + count);
  for (u32 k = 0; k < count; ++k)
  {
    const u32 frame = first + k;
    if (frame < s.official.size())
      continue;
    if (u64{frame} >= u64{s.frontier} + MAX_BEHIND)
    {
      if (!s.refused_logged)
        Error("fzgx: the relay sent official frame {}, far past this game's step {}; not kept", frame, s.frontier);
      s.refused_logged = true;
      continue;
    }
    auto [at, fresh] = s.pending.try_emplace(frame);
    if (fresh)
    {
      at->second.assign(o.records.begin() + k * row, o.records.begin() + (k + 1) * row);
      s.last_new_official = s.last_official;
    }
  }
  for (auto it = s.pending.find(static_cast<u32>(s.official.size())); it != s.pending.end();
       it = s.pending.find(static_cast<u32>(s.official.size())))
  {
    s.official.push_back(std::move(it->second));
    s.pending.erase(it);
    NoteOfficialRow(s, static_cast<u32>(s.official.size()) - 1);
  }
  if (!s.seat_have.empty())
    SeatsAdvance(s);
}

// "desync": the relay found this game's state different from the majority's.
void TakeDesync(Session& s, const relay::Desync& d)
{
  ++s.desyncs;
  Warn("fzgx: this game's state differs from the majority at step {}", d.frame);
  Notice("fzgx: official rows that came together up to here: {}", s.summary.bursts.Words());
  board::Desync(d.frame);
  // The relay disconnected this game from the race (the AI drives its machine in the other games; a desynced game
  // is never repaired): stop, as leaving the results does, so it never races on alone even
  // without a launcher. Its recording ends here (PlayerLeaves).
  if (!s.exit_sent)
  {
    s.exit_sent = true;
    Notice("fzgx: the race desynced at step {} and the relay disconnected this game; stopping", d.frame);
    PlayerLeaves(s, std::max(s.checked, s.work.step), "the race desynced");
    TheHost().RequestStop();
  }
}

// "seat back": a seat that came back is its player's again from a step on.
void TakeSeatBack(Session& s, const relay::SeatBack& b)
{
  if (static_cast<int>(b.seat) == s.my_seat && s.hand_back != b.frame)
  {
    // this seat is the player's again from that step (every game's official rows switch there)
    s.hand_back = b.frame;
    s.own_from = s.hand_back;
    s.returning = false;
    Notice("fzgx: this seat is the player's again from step {}", s.hand_back);
  }
  else if (static_cast<int>(b.seat) != s.my_seat)
    Notice("fzgx: seat {} is back in the race from step {}", b.seat, b.frame);
}

// A packet of the relay's, by its body after the header (the key's included, checked by Handle). A body of a length
// its type does not have decodes to nothing and is dropped.
void Body(Session& s, relay::Type type, const u8* b, size_t len)
{
  switch (type)
  {
  case relay::Type::Joined:
    if (const auto j = relay::DecodeJoined(b, len))
      TakeJoined(s, *j);
    break;
  case relay::Type::Go:
    if (const auto go = relay::DecodeGo(b, len); go && !s.go)
    {
      s.go = true;
      s.start_barrier = go->start_barrier;
      s.go_local = Clock::now();
    }
    break;
  case relay::Type::Pong:
    if (const auto p = relay::DecodePong(b, len))
      TakePong(s, *p);
    break;
  case relay::Type::Official:
    if (const auto o = relay::DecodeOfficial(b, len))
      TakeOfficial(s, *o);
    break;
  case relay::Type::SeatRows:
    if (const auto r = relay::DecodeSeatRows(b, len))
      TakeSeatRows(s, *r);
    break;
  case relay::Type::Desync:
    if (const auto d = relay::DecodeDesync(b, len))
      TakeDesync(s, *d);
    break;
  case relay::Type::SeatLeft:
    if (const auto left = relay::DecodeSeatLeft(b, len))
      Notice("fzgx: seat {} left the race", left->seat);
    break;
  case relay::Type::SeatBack:
    if (const auto back = relay::DecodeSeatBack(b, len))
      TakeSeatBack(s, *back);
    break;
  default:
    break;
  }
}

void Handle(Session& s, const u8* p, size_t n)
{
  if (const auto version = relay::ForeignVersion(p, n))
  {
    if (!s.foreign_logged)
    {
      s.foreign_logged = true;
      Error("fzgx: the relay speaks protocol version {}, this game {}; its packets are ignored", *version,
            relay::VERSION);
    }
    return;
  }
  if (n < relay::HEADER_SIZE || p[0] != relay::MARK[0] || p[1] != relay::MARK[1])
    return;
  const u8* b = p + relay::HEADER_SIZE;
  const size_t len = n - relay::HEADER_SIZE;
  const auto type = static_cast<relay::Type>(p[3]);
  if (!relay::FromRelay(type))
    return;  // (no other packet comes from a relay)
  // Only a packet with this seat's key is the relay's: the address alone could be anyone's who can send from it,
  // on the path or forging it (protocol/relay.toml).
  if (len < relay::KEY_SIZE || Get64(b) != s.key)
  {
    if (!s.key_logged)
      Error("fzgx: a packet from the relay's address without this seat's key (type {}); such packets are ignored",
            static_cast<int>(p[3]));
    s.key_logged = true;
    return;
  }
  s.last_heard = Clock::now();  // (the relay answers: session.cpp WatchTheRelay)
  Body(s, type, b, len);
}
}  // namespace

u64 RelayKey(u64 token)
{
  constexpr char LABEL[] = "fzgx relay key";
  u8 input[sizeof(LABEL) - 1 + 8];
  std::copy_n(LABEL, sizeof(LABEL) - 1, input);
  for (int i = 0; i < 8; ++i)
    input[sizeof(LABEL) - 1 + i] = static_cast<u8>(token >> (8 * (7 - i)));
  const std::string hex = Sha1Hex(input, sizeof(input));
  u64 key = 0;
  for (int i = 0; i < 16; ++i)
    key = key << 4 | static_cast<u64>(hex[i] <= '9' ? hex[i] - '0' : hex[i] - 'a' + 10);
  return key;
}

void Send(Session& s, const std::vector<u8>& packet)
{
  if (s.playback || Blackout(s))
    return;
  const Clock::time_point held = TheOptions().debug.up_holds.empty() ? Clock::time_point{} : UpHeld(s);
  if (s.lag_ms == 0 && s.jitter_ms == 0 && held == Clock::time_point{})
    s.socket.Send(packet.data(), packet.size(), s.relay);
  else
    s.outgoing.emplace_back(std::max(Clock::now() + Held(s, s.lag_ms / 2), held), packet);
}

void Drain(Session& s)
{
  if (s.playback)
    return;
  FZGX_TIME(Drain);
  static std::vector<u8> buffer(65536);  // any UDP datagram (a 30-seat official packet once exceeded 2 KiB)
  std::size_t received = 0;
  Endpoint from;
  const auto now = Clock::now();
  const bool blackout = Blackout(s);
  while (s.socket.Receive(buffer.data(), buffer.size(), &received, &from))
  {
    if (from != s.relay || blackout)
      continue;
    if (s.lag_ms == 0 && s.jitter_ms == 0)
      Handle(s, buffer.data(), received);
    else
      s.lagged.emplace_back(now + Held(s, s.lag_ms - s.lag_ms / 2),
                            std::vector<u8>(buffer.begin(), buffer.begin() + received));
  }
  FlushOutgoing(s);
  Release(s.lagged, now, [&](const std::vector<u8>& packet) { Handle(s, packet.data(), packet.size()); });
}

// LATE INPUTS KEPT: in the race, whether this game runs ahead of the official frames now (its race's steps under
// rollback), said to the relay every 250 ms and when it changes (Takes Ahead): a relay from 0.7.5 on waits for this
// seat's late input up to its cap only while it does. In lockstep (the countdown, the results) each input is sent as its
// step runs, after the official frame before: a frame waiting for it would keep the next late. An older relay drops it.
void SayAhead(Session& s, bool ahead)
{
  if (s.playback || s.watcher || s.phase != Phase::Running)
    return;
  const auto now = Clock::now();
  if (ahead == s.said_ahead && now - s.last_takes < 250ms)
    return;
  s.said_ahead = ahead;
  s.last_takes = now;
  Send(s, relay::Encode(relay::Takes{.token = s.token,
                                     .flags = static_cast<u8>(relay::TAKES_SEAT_ROWS | (ahead ? relay::TAKES_AHEAD : 0))}));
}

void SendInputs(Session& s)
{
  // a seat the AI drives (away, or not yet given back): none of its records are sent, only how far this game has the
  // official frames (an Input of none), at most every 20 ms
  if (s.my_inputs.empty() || s.own_from == NEVER || s.my_inputs.rbegin()->first < s.own_from)
  {
    const auto now = Clock::now();
    if (s.phase == Phase::Running && now - s.last_ack > std::chrono::milliseconds(20))
    {
      s.last_ack = now;
      Send(s, relay::Encode(relay::Input{.token = s.token, .cookie = s.cookie, .first_frame = 0,
                                         .next_official = static_cast<u32>(s.official.size()), .count = 0,
                                         .records = {}}));
      s.last_input = now;
    }
    while (!s.my_inputs.empty() && s.my_inputs.begin()->first + MAX_FRAMES < s.official.size())
      s.my_inputs.erase(s.my_inputs.begin());
    return;
  }
  const u32 last = s.my_inputs.rbegin()->first;
  // From the first frame not yet official; but at least the newest input, late or not: in lockstep (the intro, the
  // countdown) the game runs behind the relay, so every local input is for a frame already closed, and none was sent:
  // the relay kept the seat at its neutral record through the countdown (no revving). Late, it becomes the seat's
  // latest input, used by the frames that close after it (RaceTimeline).
  const u32 first = std::max(s.own_from, std::min(last, std::max<u32>(static_cast<u32>(s.official.size()),
                                                 last + 1 > MAX_FRAMES ? last + 1 - MAX_FRAMES : 0)));
  relay::Input input{.token = s.token, .cookie = s.cookie, .first_frame = first,
                     .next_official = static_cast<u32>(s.official.size()), .count = 0, .records = {}};
  u32 count = 0;
  for (u32 f = first; f <= last; ++f)
  {
    const auto it = s.my_inputs.find(f);
    if (it == s.my_inputs.end())
      break;
    input.records.insert(input.records.end(), it->second.begin(), it->second.end());
    ++count;
  }
  input.count = static_cast<u8>(count);
  Send(s, relay::Encode(input));
  s.last_input = Clock::now();
  while (!s.my_inputs.empty() && s.my_inputs.begin()->first + MAX_FRAMES < s.official.size())
    s.my_inputs.erase(s.my_inputs.begin());
}

void Ping(Session& s)
{
  const auto now = Clock::now();
  if (now - s.last_ping < (s.go ? 100ms : 500ms))  // in the race often: the race clock follows the relay's
    return;
  s.last_ping = now;
  const u64 ns = static_cast<u64>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count());
  // (the token: the pong carries the seat's key)
  Send(s, relay::Encode(relay::Ping{.nonce = 0, .client_ticks = static_cast<std::int64_t>(ns), .token = s.token}));
}
int ExitCode()
{
  return s_exit_code;
}
void ClearExitCode()
{
  s_exit_code = 0;
}
void SetExitCode(int code)
{
  s_exit_code = code;
}
}  // namespace fzgx::net
