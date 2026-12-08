// Launcher.Core's QuickPlaySession and CoordinatorClient's answers, ported (lobby_session.h says what and from where).
// Each step names the C# it follows; the texts the player reads are the launcher's, word for word.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "lobby_session.h"

#include <algorithm>

#include "custom_rules.h"

namespace fzgx::net
{
using namespace lobby;

namespace
{
// Online.Protocol GameMachines.cs, Machines.Names: the stock machines by id
constexpr const char* kMachineNames[41] = {
    "Red Gazelle", "White Cat", "Golden Fox", "Iron Tiger", "Fire Stingray", "Wild Goose", "Blue Falcon", "Deep Claw",
    "Great Star", "Little Wyvern", "Mad Wolf", "Super Piranha", "Death Anchor", "Astro Robin", "Big Fang", "Sonic Phantom",
    "Green Panther", "Hyper Speeder", "Space Angler", "King Meteor", "Queen Meteor", "Twin Noritta", "Night Thunder",
    "Wild Boar", "Blood Hawk", "Wonder Wasp", "Mighty Typhoon", "Mighty Hurricane", "Crazy Bear", "Black Bull",
    "Dark Schneider", "Fat Shark", "Cosmic Dolphin", "Pink Spider", "Magic Seagull", "Silver Rat", "Spark Moon",
    "Bunny Flash", "Groovy Taxi", "Rolling Turtle", "Rainbow Phoenix"};

// an effect of a kind, with its text
Effect Fx(Effect::Kind kind, std::string text = {})
{
  Effect e;
  e.kind = kind;
  e.text = std::move(text);
  return e;
}

constexpr const char* kDot = " \xC2\xB7 ";   // " · "
// QuickPlayEnded's reason when the operator closes the player's lobby (the server's Coordinator.Admin.cs ClosedShort)
constexpr const char* kLobbyClosed = "lobby closed";

bool Contains(const std::vector<std::int32_t>& v, int x) { return std::find(v.begin(), v.end(), x) != v.end(); }

bool SameCustom(const std::optional<CustomMachine>& a, const std::optional<CustomMachine>& b)
{
  if (!a || !b)
    return !a && !b;
  const auto ca = a->colors.value_or(std::vector<std::uint32_t>{}), cb = b->colors.value_or(std::vector<std::uint32_t>{});
  return a->body == b->body && a->cockpit == b->cockpit && a->booster == b->booster && a->pilot == b->pilot && ca == cb;
}

// RacedMachine.Same: the same stock id and the same custom machine, colours included
bool Same(const RacedMachine& a, const std::optional<RacedMachine>& b)
{
  return b && a.machine == b->machine && SameCustom(a.custom, b->custom);
}

// QuickPlaySession.OtherBuildsText's hashes as shown: eight characters each, or as many more as it takes to differ
std::pair<std::string, std::string> ShownHashes(const std::string& mine, const std::string& theirs)
{
  std::size_t length = 8;
  while (length < std::max(mine.size(), theirs.size()) &&
         mine.substr(0, std::min(length, mine.size())) == theirs.substr(0, std::min(length, theirs.size())))
    ++length;
  return {mine.substr(0, std::min(length, mine.size())), theirs.substr(0, std::min(length, theirs.size()))};
}

std::vector<std::string> Parts(const std::string& build)
{
  std::vector<std::string> out;
  std::size_t at = 0;
  while (true)
  {
    const std::size_t slash = build.find('/', at);
    out.push_back(build.substr(at, slash == std::string::npos ? std::string::npos : slash - at));
    if (slash == std::string::npos)
      return out;
    at = slash + 1;
  }
}

// QuickPlaySession.OtherBuildsText
std::string OtherBuildsText(const std::optional<std::string>& mine, const std::vector<OtherBuild>& others)
{
  static const char* const kBuildParts[] = {"the game's online part", "the game's native build", "the game program"};
  std::vector<std::string> said;
  auto say = [&](std::string s) {
    if (std::find(said.begin(), said.end(), s) == said.end())
      said.push_back(std::move(s));
  };
  const auto ours = mine ? Parts(*mine) : std::vector<std::string>{};
  long long players = 0;
  for (const auto& o : others)
  {
    players += o.players;
    if (o.line)
      say("version " + *o.line);
    else if (!o.build)
      say("an older launcher that does not name its game");
    else if (!mine)
      say("a newer launcher than yours");
    else if (Parts(*o.build).size() != ours.size() || ours.size() > 3)
      say("a game named differently by its launcher");
    else
    {
      const auto theirs = Parts(*o.build);
      for (std::size_t i = 0; i < ours.size(); ++i)
        if (ours[i] != theirs[i])
        {
          const auto [a, b] = ShownHashes(ours[i], theirs[i]);
          say(std::string(kBuildParts[i]) + " differs (yours " + a + ", theirs " + b + ")");
        }
    }
  }
  std::string out = players == 1 ? "1 player online on another version" : std::to_string(players) + " players online on another version";
  out += ", not matched with you: ";
  for (std::size_t i = 0; i < said.size(); ++i)
    out += (i ? "; " : "") + said[i];
  return out;
}

// Notices.Unprefixed: the tier's word in capitals taken off a notice's text
std::string Unprefixed(const std::string& level, const std::string& text)
{
  if (level == "info" || !IsNoticeLevel(level))
    return text;
  std::string prefix;
  for (char c : level)
    prefix += static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
  prefix += ": ";
  return text.compare(0, prefix.size(), prefix) == 0 ? text.substr(prefix.size()) : text;
}
}  // namespace

// ------------------------------------------------------------------ the racer (RacerProfile)

MachineLook Racer::LookOf(int m) const
{
  for (auto it = looks.rbegin(); it != looks.rend(); ++it)
    if (it->machine == m)
      return *it;
  if (m == machine)
    return MachineLook{m, stockColor, stockColor ? std::nullopt : std::optional<Rgb>(color), setting};
  return MachineLook{m, 0, std::nullopt, setting};
}

Racer Racer::WithMachine(int m) const
{
  if (m == machine)
    return *this;
  auto with = [](Racer r, const MachineLook& look) {
    r.looks.erase(std::remove_if(r.looks.begin(), r.looks.end(), [&](const MachineLook& l) { return l.machine == look.machine; }),
                  r.looks.end());
    r.looks.push_back(look);
    return r;
  };
  auto has = [](const Racer& r, int id) { return std::any_of(r.looks.begin(), r.looks.end(), [&](const MachineLook& l) { return l.machine == id; }); };
  const MachineLook next = LookOf(m);
  Racer kept = has(*this, machine) ? *this : with(*this, LookOf(machine));
  Racer out = has(kept, m) ? kept : with(kept, next);
  out.machine = m;
  return out;
}

// ------------------------------------------------------------------ the texts

std::string LobbySession::LobbyText(const LobbyState& l, const std::optional<std::string>& playerId)
{
  if (l.waiting && *l.waiting == "relay")
    return "Starting race server\xE2\x80\xA6";
  if (l.stage == "racing")
  {
    for (const auto& p : l.players)
      if (playerId && p.id == *playerId)
        return p.racing ? "Racing" : "Spectating";
    return "Spectating";
  }
  if (l.stage == "starting")
    return "Starting";
  if (l.stage == "choosing")
    return "Machines";
  return "Lobby" + std::string(kDot) + std::to_string(l.players.size()) + " of " + std::to_string(l.capacity);
}

std::string LobbySession::RequeuedText(const std::string& reason)
{
  if (reason == "latency")
    return std::string("Connection too slow for this race") + kDot + "spectating";
  if (reason == "no_relay")
    return std::string("No race server") + kDot + "the lobby tries again";
  if (reason == "relay_failed")
    return std::string("Race server not started") + kDot + "back in the lobby";
  return "Not in this race (" + reason + ")";
}

std::string LobbySession::RemovedText(const std::string& reason, const std::optional<std::string>& message)
{
  if (message && !message->empty())
    return *message;
  return reason == "at_capacity" ? "Servers at capacity" : "Taken out of Quick Play (" + reason + ")";
}

std::string LobbySession::DroppedText(const std::optional<ErrorMessage>& lastWord)
{
  if (!lastWord)
    return "Lost the connection to the server";
  if (lastWord->code == "rate_limited")
    return std::string("Disconnected by the server") + kDot + "too many messages";
  if (!lastWord->message.empty())
    return std::string("Disconnected by the server") + kDot + lastWord->message;
  return "Disconnected by the server";
}

int LobbySession::QueueMachine(int machine, const std::optional<ServerRules>& rules)
{
  if (!rules || rules->allowedMachines.empty() || Contains(rules->allowedMachines, machine))
    return machine;
  int best = rules->allowedMachines[0];
  for (int m : rules->allowedMachines)
  {
    const long long d = std::llabs(static_cast<long long>(m) - machine), bd = std::llabs(static_cast<long long>(best) - machine);
    if (d < bd || (d == bd && m < best))
      best = m;
  }
  return best;
}

int LobbySession::DefaultChoice(int racerMachine, std::optional<int> sessionMachine, const std::vector<std::int32_t>& allowed)
{
  return Contains(allowed, racerMachine) ? racerMachine
         : sessionMachine && Contains(allowed, *sessionMachine) ? *sessionMachine
         : !allowed.empty() ? allowed[0] : racerMachine;
}

bool LobbySession::NewerBuildHint(const ServerMessage& m)
{
  if (auto* e = std::get_if<ErrorMessage>(&m))
    return e->code == "bad_version";
  if (auto* r = std::get_if<QuickPlayEnded>(&m))
    return r->message && !r->message->empty() && r->reason != "at_capacity" && r->reason != "too many joins";
  return false;
}

// ------------------------------------------------------------------ the connection

LobbySession::LobbySession(SessionConfig config) : config_(std::move(config)), racer_(config_.racer) {}

namespace
{
// Piconet TV: what a broadcaster seat may say (the server's Coordinator.Broadcast.cs BroadcasterSaid): its hello, the
// link's pong, the emblems it draws, and its watched race's end and report. Anything else a player's page would send
// (a vote, a machine at the buzzer, a chat line) is a player's act: never sent from the seat.
bool SeatMaySay(const std::string& text)
{
  static const char* const kSaid[] = {"hello", "linkPong", "askEmblems", "raceOver", "raceReport"};
  const std::size_t at = text.find("\"type\"");
  if (at == std::string::npos)
    return false;
  const std::size_t q = text.find('"', text.find(':', at) + 1);
  const std::size_t end = q == std::string::npos ? q : text.find('"', q + 1);
  if (end == std::string::npos)
    return false;
  const std::string type = text.substr(q + 1, end - q - 1);
  for (const char* k : kSaid)
    if (type == k)
      return true;
  return false;
}
}  // namespace

void LobbySession::Send(std::string text)
{
  if (config_.broadcast && !SeatMaySay(text))
    return;   // (Piconet TV: a player's act, never the seat's)
  if (!text.empty() && connected_)   // (a send on a link that has ended does nothing)
    effects_.push_back(Fx(Effect::Kind::Send, std::move(text)));
}

std::vector<Effect> LobbySession::TakeEffects()
{
  std::vector<Effect> out;
  out.swap(effects_);
  return out;
}

void LobbySession::Connect()
{
  // CoordinatorClient.ConnectAsync's hello
  Set("Connecting");
  connected_ = true;
  Hello h;
  h.name = config_.racer.name;
  h.version = kVersion;
  h.build = config_.build;
  h.voteCounts = true;
  h.debug = config_.debug;
  h.statPacks = h.pings = h.notices = true;
  h.key = config_.key;
  h.line = config_.line;
  h.modes = config_.modesApi;
  h.players = config_.playersList;
  h.rejoins = config_.rejoins;
  h.avatar = config_.avatar;
  h.broadcast = config_.broadcast;   // (Piconet TV's key: a broadcaster seat; never logged)
  h.rollingLines = config_.rollingLines;
  if (config_.broadcast)
    h.players = h.rejoins = false, h.avatar.reset(), h.key.reset();   // (a seat has no list, no race of its own, no face, no tag)
  Send(Encode(h));
}

bool LobbySession::SetAvatar(const std::optional<std::string>& avatar)
{
  if (avatar == config_.avatar)
    return false;
  config_.avatar = avatar;
  if (!playerId_ || !avatars_ || !connected_)
    return false;   // (the next hello says it; a server from before is never sent the message: bad_message)
  lobby::SetAvatar m;
  m.avatar = avatar;
  Send(Encode(m));
  return true;
}

void LobbySession::Received(std::string_view text, std::int64_t nowMs)
{
  if (text.size() > kMaxMessageBytes)
  {
    // CoordinatorClient.ReadAsync: no message is this long; the reading ends
    effects_.push_back(Fx(Effect::Kind::Close, "the server sent a message too long to be one"));
    return;
  }
  auto m = CheckedMessage(text);
  if (!m && config_.playersList && text.find("\"players") != std::string_view::npos)
  {
    // the players' list, which Launcher.Core's checks drop (its hello never asks for it): checked here by this
    // program's own rule (CheckedPlayers), outside the C#-held checks, and taken in its order with the rest
    if (auto raw = lobby::DecodeServer(text))
      m = CheckedPlayers(std::move(*raw));
  }
  if (m && std::holds_alternative<LinkPing>(*m))
  {
    // the server times this answer: at once, whatever else is in hand
    LinkPong pong;
    pong.id = std::get<LinkPing>(*m).id;
    Send(Encode(pong));
    return;
  }
  if (measuring_)
  {
    held_.emplace_back(text);   // what comes while a measurement runs waits for its answer, in its order
    return;
  }
  if (!m)
    return;
  if (auto* measure = std::get_if<MeasureRelays>(&*m))
  {
    measuring_ = measure->matchId;
    Effect e = Fx(Effect::Kind::MeasureRelays);
    e.matchId = measure->matchId;
    e.timeoutMs = measure->timeoutMs;
    for (auto r : measure->relays)
    {
      r.host = RelayHost(r);
      e.relays.push_back(std::move(r));
    }
    effects_.push_back(std::move(e));
    return;
  }
  Take(*m, nowMs);
}

void LobbySession::Measured(const std::string& matchId, std::vector<RelayRtt> results, std::int64_t nowMs)
{
  if (!measuring_ || *measuring_ != matchId)
    return;
  RelayLatency answer;
  answer.matchId = matchId;
  answer.results = std::move(results);
  Send(Encode(answer));
  measuring_.reset();
  std::vector<std::string> waiting;
  waiting.swap(held_);
  for (std::size_t i = 0; i < waiting.size(); ++i)
  {
    if (measuring_)
    {
      held_.insert(held_.end(), waiting.begin() + static_cast<std::ptrdiff_t>(i), waiting.end());
      return;
    }
    Received(waiting[i], nowMs);
  }
}

void LobbySession::Closed(std::string_view reason)
{
  // QuickPlaySession.JoinAsync's Closed handler
  connected_ = false;
  statPackProblem_.reset();
  served_.reset();
  measuring_.reset();
  held_.clear();
  Set(!race_ ? "Disconnected (" + std::string(reason) + ")" : status_);
  if (reason != kStopped && !leaving_)
    effects_.push_back(Fx(Effect::Kind::Dropped, DroppedText(lastWord_)));
}

void LobbySession::Stop() { leaving_ = true; }

// ------------------------------------------------------------------ what each message does (QuickPlaySession.Received)

void LobbySession::Take(const ServerMessage& message, std::int64_t nowMs)
{
  lastWord_ = std::holds_alternative<ErrorMessage>(message) ? std::optional<ErrorMessage>(std::get<ErrorMessage>(message)) : std::nullopt;
  if (NewerBuildHint(message))
    effects_.push_back(Fx(Effect::Kind::NewerBuildHinted));
  std::visit(
      [&](const auto& m) {
        using T = std::decay_t<decltype(m)>;
        if constexpr (std::is_same_v<T, Welcome>)
          OnWelcome(m);
        else if constexpr (std::is_same_v<T, BroadcastSeat>)
        {
          // Piconet TV: the lobby the seat is with from now on (none: it waits); another than before drops the old
          // lobby's vote and choice (its race, if one runs here, is the host's to stop: net_lobby.cpp TvFrame)
          if (!config_.broadcast)
            return;
          seated_ = true;
          playersOnline_ = m.playersOnline;
          if (m.lobbyId != seatLobby_)
          {
            seatLobby_ = m.lobbyId;
            if (lobby_ && (!m.lobbyId || lobby_->lobbyId != *m.lobbyId))
              lobby_.reset(), startsAtMs_.reset(), live_.reset(), pings_.clear(), ClearMatch();
          }
          Set(seatLobby_ ? "Piconet TV: with a lobby" : "Piconet TV: waiting for a race");
        }
        else if constexpr (std::is_same_v<T, LobbyState>)
        {
          if (config_.broadcast && !(seatLobby_ && *seatLobby_ == m.lobbyId))
            return;   // (a seat follows the lobby the server named: a state of another, sent before a move, is old)
          OnLobbyState(m, nowMs);
          // LeftRaceBehind
          if (leftForGood_ && !(lobby_->race && lobby_->race->matchId == leftForGood_->start.matchId))
            leftForGood_.reset();
          if (watchingOnly_ && !(lobby_->race && lobby_->race->matchId == *watchingOnly_))
          {
            watchingOnly_.reset();
            Watch(false);   // (a player who watched that race alone races again)
          }
        }
        else if constexpr (std::is_same_v<T, LiveRace>)
        {
          if (lobby_ && lobby_->race && lobby_->race->matchId == m.matchId)
            live_ = m;
        }
        else if constexpr (std::is_same_v<T, LeftLobby>)
        {
          // out of the lobby: back in the queue, or (the menus' link, as a custom visit) back to the browser, with why
          leftReason_ = config_.idle ? m.reason : std::nullopt;
          if (watchingOnly_)
            watchingOnly_.reset(), watching_ = false;   // (as Leave)
          lobby_.reset(), startsAtMs_.reset(), statPackProblem_.reset();
          pings_.clear();
          ClearMatch();
          Set(config_.idle ? config_.idleText : "Queueing");
        }
        else if constexpr (std::is_same_v<T, LobbyList>)
        {
          // QuickPlaySession.OnLobbyList: the list as sent; Quick Play's rules and the official modes as last named
          lobbies_ = m.lobbies;
          if (m.quickPlay)
            quickPlayRules_ = m.quickPlay;
          if (m.modes)
            officialModes_ = *m.modes;
          if (m.relays)
          {
            // (the per-lobby ping's relays: this program's own rule, as a match's MeasureRelays are checked)
            relays_.clear();
            for (const auto& r : *m.relays)
              if (!r.id.empty() && r.port > 0 && r.port < 65536 && relays_.size() < 64)
                relays_.push_back(r);
          }
          listed_ = true;
        }
        else if constexpr (std::is_same_v<T, PlayersList> || std::is_same_v<T, PlayersChanged>)
          TakePlayers(m);
        else if constexpr (std::is_same_v<T, TagChanged>)
        {
          if (IsTag(m.tag))
            tag_ = m.tag;
        }
        else if constexpr (std::is_same_v<T, RulesChanged>)
        {
          if (playerId_)
            rules_ = m.rules;
        }
        else if constexpr (std::is_same_v<T, StatPackValues>)
        {
          // the server's pack, for the Garage: kept only when it is a pack this program takes (the game's own
          // ranges); one it does not take shows the disc's stats, and its match start says why
          if (!config_.packJudge || !config_.packJudge(m.pack))
            served_ = m;
          else
            served_.reset();
        }
        else if constexpr (std::is_same_v<T, LobbyPings>)
        {
          if (lobby_ && lobby_->lobbyId == m.lobbyId)
          {
            pings_.clear();
            for (const auto& p : m.pings)
              pings_[p.id] = p.ms;
          }
        }
        else if constexpr (std::is_same_v<T, lobby::CourseVote>)
        {
          // the same vote again (the server's new end once every racer has voted: the owner's 2026-11-28 rule, the
          // vote over 5 s later): its clock follows, the player's own vote and the votes as they stand are kept
          if (courseVote_ && courseVote_->vote.matchId == m.matchId && courseVote_->vote.options.size() == m.options.size())
          {
            courseVote_->vote = m, courseVote_->endsMs = nowMs + m.durationMs;
            Set("Vote");
            return;
          }
          courseVote_ = CourseVoteState{m, nowMs + m.durationMs, std::nullopt, std::nullopt};
          courseChosen_.reset(), choice_.reset();
          Set("Vote");
        }
        else if constexpr (std::is_same_v<T, CourseVotes>)
        {
          if (courseVote_ && courseVote_->vote.matchId == m.matchId && m.votes.size() == courseVote_->vote.options.size())
            courseVote_->standing = m;
        }
        else if constexpr (std::is_same_v<T, lobby::CourseChosen>)
        {
          if (courseVote_ && courseVote_->vote.matchId == m.matchId)
          {
            courseChosen_ = m;
            Set("Vote");
          }
        }
        else if constexpr (std::is_same_v<T, lobby::ChooseMachine>)
          OnChooseMachine(m, nowMs);
        else if constexpr (std::is_same_v<T, ChatMessage>)
          OnChat(m);
        else if constexpr (std::is_same_v<T, RecentNotices>)
        {
          if (!m.notices.empty())
          {
            replayed_ = m.notices;   // never chat lines
            Effect e = Fx(Effect::Kind::NoticesReplayed);
            e.machine = static_cast<int>(m.notices.size());
            effects_.push_back(std::move(e));
          }
        }
        else if constexpr (std::is_same_v<T, ErrorMessage>)
        {
          if (previewAsked_ && !joining_ &&
              (m.code == "no_such_lobby" || m.code == "no_spectators" || m.code == "rate_limited" || m.code == "in_lobby" ||
               m.code == "stat_pack_refused"))
          {
            previewAsked_ = false;   // the preview's answer: held for the card, never said (it shows the course's still)
            previewRefused_ = m.code;
            return;
          }
          static const char* const kChatRefusals[] = {"chat_blocked", "chat_link", "chat_repeat", "chat_too_fast", "chat_muted"};
          const bool chat = std::any_of(std::begin(kChatRefusals), std::end(kChatRefusals), [&](const char* c) { return m.code == c; });
          if (chat || m.code == "bad_text")
            chatRefusal_ = m, ++chatRefusals_;   // (the launcher's note under the box: LobbyViewModel.Chat's)
          if (chat)
            return;
          if (m.code == "rename_too_soon" || (m.code == "bad_name" && playerId_))
            return;   // a rename's refusal: renames are not ported yet
          if (joining_ && !lobby_ && (m.code == "no_such_lobby" || m.code == "lobby_full" || m.code == "lobby_closed" ||
                                      m.code == "machine_not_allowed" || m.code == "stat_pack_refused"))
          {
            joining_ = false;   // the lobby named did not take the player (QuickPlaySession.LobbyRefusal)
            joinRefused_ = m.code;
            ++joinRefusals_;
            if (m.code == "no_such_lobby")
              LobbyGone(joinAsked_);
          }
          lastError_ = m;
          if (IsLobbyRefusal(m.code))
            lobbyRefusal_ = m;
          Set(m.message, true);
        }
        else if constexpr (std::is_same_v<T, Requeued>)
        {
          ClearMatch();
          Set(RequeuedText(m.reason), true);
          effects_.push_back(Fx(Effect::Kind::Requeued, Status()));
        }
        else if constexpr (std::is_same_v<T, QuickPlayEnded>)
        {
          if (lobby_ && m.reason == kLobbyClosed)
            LobbyGone(lobby_->lobbyId);   // (the operator's close: the server's ClosedShort, Coordinator.Admin.cs CloseLobby)
          lobby_.reset(), startsAtMs_.reset(), statPackProblem_.reset();
          ClearMatch();
          Set(RemovedText(m.reason, m.message));
          effects_.push_back(Fx(Effect::Kind::SentHome, Status()));
          // (render1-vk169, flow-map.md finding 8) the menus' link stays (as Leave's does): the player is out of the lobby,
          // told why (the effect's words), and the link is theirs for the next lobby
          if (config_.idle)
            joining_ = false, live_.reset(), pings_.clear(), Set(config_.idleText);
        }
        else if constexpr (std::is_same_v<T, RaceDesynced>)
        {
          if (race_ && race_->start.matchId == m.matchId)
            race_.reset();
          effects_.push_back(Fx(Effect::Kind::Desynced, "Desync detected"));
          Set("Desync detected", true);
        }
        else if constexpr (std::is_same_v<T, MatchStart>)
        {
          if (m.rejoin)
            OnRejoinOffer(m);   // (an offer, in a lobby or not: never a race started by itself)
          else if (!lobby_ || race_)
          {
            // a coordinator's word starts a race: one at a time, and only for a player in a lobby; said once
            if (startsRefused_++ == 0)
              effects_.push_back(Fx(Effect::Kind::Refused,
                                        !lobby_ ? std::string("a match start from ") + config_.server + " for a player in no lobby was refused (no game was started)"
                                                : "a match start from " + config_.server + " while this player's race " + race_->start.matchId +
                                                      " was still on was refused (no second game was started)"));
          }
          else
            OnMatchStart(m);
        }
        else if constexpr (std::is_same_v<T, PreviewStart>)
        {
          if (!lobby_ && !previewLobby_.empty() && m.lobbyId == previewLobby_)
          {
            MatchStart s;
            s.matchId = m.matchId, s.relay = m.relay, s.token = m.token, s.seat = m.seat, s.setup = m.setup;
            preview_ = PreviewHeld{m.lobbyId, m.matchId, Encode(s), RelayHost(m.relay), s};
            previewAsked_ = false;
            previewRefused_.clear();
          }
        }
        else if constexpr (std::is_same_v<T, WatchStart>)
        {
          if (config_.broadcast)
          {
            // Piconet TV: every race of the seat's lobby is watched, at once; a start of another race while one is
            // watched here replaces it (the host stops the old: net_lobby.cpp StartRace); the same race again (the
            // server's token given again) is the host's to pass over
            MatchStart s;
            s.matchId = m.matchId, s.relay = m.relay, s.token = m.token, s.seat = m.seat, s.setup = m.setup;
            StartRace(s, true);
            Set("Piconet TV: watching");
            return;
          }
          if (lobby_ && !race_ && watching_)
          {
            MatchStart s;
            s.matchId = m.matchId, s.relay = m.relay, s.token = m.token, s.seat = m.seat, s.setup = m.setup;
            StartRace(s, true);
            Set("Spectating");
          }
        }
      },
      message);
}

void LobbySession::OnWelcome(const Welcome& w)
{
  serverName_ = w.serverName;
  playerId_ = w.playerId;
  tag_ = w.tag && IsTag(*w.tag) ? w.tag : std::nullopt;
  renames_ = w.renames;
  spectators_ = w.spectators;
  emblemReports_ = w.emblemReports;
  previews_ = w.previews;
  avatars_ = w.avatars;
  previewAsked_ = false, previewLobby_.clear(), previewRefused_.clear(), preview_.reset();
  watching_ = false;
  rules_ = w.rules;
  channel_ = w.broadcast;
  if (config_.broadcast)
  {
    // Piconet TV: a broadcaster seat queues for nothing; BroadcastSeat names its lobby
    seated_ = false, seatLobby_.reset();
    Set("Piconet TV: seated");
    return;
  }
  if (config_.idle)
  {
    // the menus' link (QuickPlaySession.OnCustomWelcome): the racer's machine as the server allows it, no queue
    machine_ = QueueMachine(racer_.machine, w.rules);
    Set(config_.idleText);
    if (browsing_)
    {
      BrowseLobbies b;
      b.on = true;
      Send(Encode(b));
    }
    return;
  }
  Queue(&w);
}

void LobbySession::Queue(const Welcome* w)
{
  // into Quick Play with the racer as it is now: the machine the server allows nearest to theirs
  const Racer& profile = racer_;
  const std::optional<ServerRules>& rules = w ? w->rules : rules_;
  machine_ = QueueMachine(profile.machine, rules);
  Set(*machine_ == profile.machine ? std::string("Queueing")
                                   : std::string("Queueing") + kDot + (IsMachine(*machine_) ? kMachineNames[*machine_] : ""));
  const MachineLook look = profile.LookOf(*machine_);
  sent_ = RacedMachine{*machine_, CheckedCustom(profile.custom)};
  EnterQuickPlay q;
  q.machine = *machine_;
  q.color = look.color.value_or(profile.color);
  if (rules)
    q.setting = Clamp(rules->machineSetting, std::clamp(look.setting, 0, 100));
  q.stockColor = look.stockColor;
  q.custom = CheckedCustom(profile.custom);
  q.trail = profile.trail;
  q.emblem = profile.emblem;
  q.emblems = profile.emblems;
  Send(Encode(q));
}

void LobbySession::OnLobbyState(const LobbyState& l, std::int64_t nowMs)
{
  if (!lobby_ || lobby_->lobbyId != l.lobbyId)
    pings_.clear();
  if (lobby_ && (lobby_->lobbyId != l.lobbyId ||
                 (lobby_->statPack ? std::optional<std::string>(lobby_->statPack->fingerprint) : std::nullopt) !=
                     (l.statPack ? std::optional<std::string>(l.statPack->fingerprint) : std::nullopt)))
    statPackProblem_.reset();
  lobby_ = l;
  ++lobbyStates_;
  joining_ = false, joinRefused_.reset();
  // (render1-vk173, flow-map.md session 3, owner/16) A HELD START IS THE START OF THE LOBBY's RUNNING RACE. In a lobby the
  // server previews nothing (it ends a preview at its player's entry), so a held preview start lives on only as the
  // lobby's running race (JOIN's hand-over: net_lobby.cpp PictureFrame takes it; the leave's hand-back holds it again):
  // a start of a race over, or of another lobby, is dropped here. It was kept, and the card served it 70 s after its
  // race was over: a second launch of a race long ended
  previewLobby_.clear(), previewAsked_ = false, previewRefused_.clear();
  if (preview_ && !(preview_->lobbyId == l.lobbyId && l.race && !l.race->over && l.race->matchId == preview_->matchId))
    preview_.reset();
  startsAtMs_ = l.startsInMs ? std::optional<std::int64_t>(nowMs + *l.startsInMs) : std::nullopt;
  if (l.stage != "racing")
    live_.reset();
  if (l.stage == "forming")
    ClearMatch();   // the last match's vote and choice are over
  std::string text = LobbyText(l, playerId_);
  if (l.stage != "racing" && l.stage != "starting" && l.stage != "choosing" && !(l.waiting && *l.waiting == "relay") &&
      l.otherBuilds && !l.otherBuilds->empty())
    text += ". " + OtherBuildsText(config_.build, *l.otherBuilds);
  Set(text);
}

void LobbySession::OnChooseMachine(const lobby::ChooseMachine& c, std::int64_t nowMs)
{
  const Racer profile = racer_;
  const int start = DefaultChoice(profile.machine, machine_, c.machines);
  choice_ = MachineChoiceState{c, nowMs + c.durationMs, profile.LookOf(start), std::nullopt};
  Set("Machines");
  if (c.customsOff && sent_ && sent_->custom)
    sent_->custom.reset();   // (the service dropped it)
  // the raced machine changed since the server was told (a Garage visit in the lobby): told now, or the race would
  // start on the old one
  if (choice_ && !choice_->mine && choice_->choose.matchId == c.matchId &&
      !Same(RacedMachine{start, c.customsOff ? std::nullopt : CheckedCustom(profile.custom)}, sent_))
    ChooseMachine(start);
}

void LobbySession::OnChat(const ChatMessage& c)
{
  // ServerNotice.Of: a line from the server's id on the global channel is a notice
  const bool notice = c.fromId == "server" && c.channel == "global";
  if (notice && c.noticeId)
  {
    if (std::find(noticeIds_.begin(), noticeIds_.end(), *c.noticeId) != noticeIds_.end())
      return;   // one this session has had: neither shown twice nor told again
    noticeIds_.push_back(*c.noticeId);
  }
  chat_.push_back(c);
  if (std::count_if(chat_.begin(), chat_.end(), [&](const ChatMessage& m) { return m.channel == c.channel; }) > kChatKept)
    chat_.erase(std::find_if(chat_.begin(), chat_.end(), [&](const ChatMessage& m) { return m.channel == c.channel; }));
  if (notice)
  {
    const std::string level = c.level && IsNoticeLevel(*c.level) ? *c.level : "info";
    Effect e = Fx(Effect::Kind::Notice, Unprefixed(level, c.text));
    e.level = level;
    e.id = c.noticeId.value_or("");
    effects_.push_back(std::move(e));
  }
}

void LobbySession::OnMatchStart(const MatchStart& s)
{
  choice_.reset();
  // A stat pack the game would refuse is never handed to it (the protocol's handbook/stat-packs.md): one that is no
  // pack, or holds a value outside the game's own ranges, and nothing narrower. No game is started; the player is back
  // in the lobby and reads why, and the seat is the game's AI's, as for any game that does not come.
  if (config_.packJudge && s.setup.stats)
    if (const auto why = config_.packJudge(*s.setup.stats))
    {
      effects_.push_back(Fx(Effect::Kind::Refused, "the match start " + s.matchId + " from " + config_.server +
                                                       " carries a stat pack this program does not take (" + *why +
                                                       "): no game was started"));
      lobby::RaceOver over;
      over.matchId = s.matchId;
      Send(Encode(over));
      // (one word written: the status is this sentence from here on, until a race starts or the lobby is left)
      statPackProblem_ = kStatPackNotTaken + *why;
      Set(*statPackProblem_);
      effects_.push_back(Fx(Effect::Kind::PackRefused, *statPackProblem_));
      return;
    }
  statPackProblem_.reset();
  rejoinable_.reset(), offered_ = false;
  StartRace(s, false);
  Set("Racing");
}

// The server's match start marked rejoin (SessionConfig.rejoins): a race of this player's seat that their program before
// this one raced when it ended. Held as the race to rejoin (the in-run leave's RaceOver(rejoinable) keeps the same), and
// nothing started: in the race's lobby the player takes it with REJOIN (CanRejoin, Rejoin). Passed over while a race of
// this program's runs (one it races already, or another), for a mode without rejoin, and for a pack this program does
// not take (said once, as a refused start is; the seat stays the AI's). But for that same race watched: a player who
// entered Quick Play before the offer came is put in the race's lobby and watches its race (WatchRunningRace); the
// offer is held, the host stops the watching game (net_lobby.cpp WatchFrame: RejoinWhileWatching), and REJOIN offers it
// once the game is back (RaceOver).
void LobbySession::OnRejoinOffer(const MatchStart& s)
{
  const bool watched = race_ && race_->spectate && race_->start.matchId == s.matchId;
  if (!config_.rejoins || (race_ && !watched) || s.noRejoin)
    return;
  if (config_.packJudge && s.setup.stats)
    if (const auto why = config_.packJudge(*s.setup.stats))
    {
      if (startsRefused_++ == 0)
        effects_.push_back(Fx(Effect::Kind::Refused, "the race to rejoin " + s.matchId + " from " + config_.server +
                                                         " carries a stat pack this program does not take (" + *why + "): not offered"));
      return;
    }
  rejoinable_ = Race{s, false, true};
  offered_ = true;
  if (lobby_)
    Set("Race left");
}

void LobbySession::StartRace(const MatchStart& s, bool spectate)
{
  race_ = Race{s, spectate, false};
  Effect e = Fx(Effect::Kind::StartRace, Encode(s));
  e.start = s;
  e.matchId = s.matchId;
  e.relayHost = RelayHost(s.relay);
  e.spectate = spectate;
  effects_.push_back(std::move(e));
}

std::optional<std::string> LobbySession::SeatPack() const { return std::nullopt; }

// ------------------------------------------------------------------ the player

void LobbySession::VoteStart(bool yes)
{
  lobby::VoteStart v;
  v.yes = yes;
  Send(Encode(v));
}

void LobbySession::VoteCpuFill(bool yes)
{
  lobby::VoteCpuFill v;
  v.yes = yes;
  Send(Encode(v));
}

void LobbySession::VoteCourse(int option)
{
  if (!courseVote_ || option < 0 || static_cast<std::size_t>(option) >= courseVote_->vote.options.size())
    return;
  courseVote_->mine = option;
  lobby::VoteCourse v;
  v.matchId = courseVote_->vote.matchId;
  v.option = option;
  Send(Encode(v));
}

void LobbySession::ChooseMachine(int machine)
{
  if (!choice_ || !ChoiceOpen() || !Contains(choice_->choose.machines, machine))
    return;
  const Racer profile = racer_;
  const MachineLook look = profile.LookOf(machine);
  choice_->mine = look;
  const bool customsOff = choice_->choose.customsOff;
  const auto custom = customsOff ? std::nullopt : CheckedCustom(profile.custom);
  sent_ = RacedMachine{machine, custom};
  if (!choice_->choose.modeSets)
  {
    machine_ = machine;
    racer_ = profile.WithMachine(machine);
    Effect e = Fx(Effect::Kind::MachineChosen);
    e.machine = machine;
    effects_.push_back(std::move(e));
  }
  MachineChoice c;
  c.matchId = choice_->choose.matchId;
  c.machine = machine;
  c.color = look.color.value_or(profile.color);
  if (const auto range = MachineSetting())
    c.setting = fzgx::net::Clamp(*range, std::clamp(look.setting, 0, 100));
  c.stockColor = look.stockColor;
  c.custom = custom;
  c.pack = lobby_ && lobby_->seatPacks ? SeatPack() : std::nullopt;
  c.trail = profile.trail;
  c.emblem = profile.emblem;
  c.emblems = profile.emblems;
  Send(Encode(c));
}

void LobbySession::Chat(std::string_view text, bool inLobby)
{
  SendChat c;
  c.channel = std::string(inLobby ? kLobbyChannel : kGlobalChannel);
  c.text = std::string(text);
  Send(Encode(c));
}

void LobbySession::Preview(const std::string& lobbyId, bool yes)
{
  if (!Previews() || lobbyId.empty() || (yes && lobby_))
    return;
  if (!yes && previewLobby_ != lobbyId)
    return;   // (not the lobby previewed: nothing to stop)
  previewLobby_ = yes ? lobbyId : std::string();
  previewAsked_ = yes;
  previewRefused_.clear();
  if (preview_ && preview_->lobbyId != previewLobby_)
    preview_.reset();
  PreviewRace r;
  r.lobbyId = lobbyId;
  r.yes = yes;
  Send(Encode(r));
}

void LobbySession::Watch(bool yes)
{
  if (!spectators_ || !lobby_ || watching_ == yes)
    return;
  watching_ = yes;
  WatchRace w;
  w.yes = yes;
  Send(Encode(w));
}

// QuickPlaySession.Rejoin.cs CanWatchLeftRace / WatchLeftRaceAsync
bool LobbySession::CanWatchLeftRace() const
{
  return leftForGood_ && !race_ && CanWatch() && !watching_ && lobby_->stage == "racing" && lobby_->race &&
         !lobby_->race->over && lobby_->race->matchId == leftForGood_->start.matchId;
}

bool LobbySession::WatchLeftRace()
{
  if (!CanWatchLeftRace())
    return false;
  watchingOnly_ = leftForGood_->start.matchId;
  Watch(true);
  return true;
}

// The lobby's running race, for a player in the lobby who does not race it (no game of theirs runs it, their row says
// not racing) and has no race of it to rejoin or watch as left (those have their own ways): watched as the race left
// for good is (watchingOnly_), so the player races again from the lobby's next race.
bool LobbySession::CanWatchRunningRace() const
{
  if (!CanWatch() || watching_ || race_ || leftForGood_ || lobby_->stage != "racing" || !lobby_->race ||
      lobby_->race->over || (rejoinable_ && rejoinable_->start.matchId == lobby_->race->matchId))
    return false;
  for (const auto& p : lobby_->players)
    if (playerId_ && p.id == *playerId_ && p.racing)
      return false;
  return true;
}

bool LobbySession::WatchRunningRace()
{
  if (!CanWatchRunningRace())
    return false;
  watchingOnly_ = lobby_->race->matchId;
  Watch(true);
  return true;
}

// SPECTATE over the race the lobby's picture runs (net_lobby.cpp; render1-vk152): that race watched as a running race is
// (watchingOnly_: the player races again from the lobby's next race), the server told the player watches
bool LobbySession::WatchThisRace()
{
  if (!CanWatch() || !lobby_->race || lobby_->race->over)
    return false;
  watchingOnly_ = lobby_->race->matchId;
  Watch(true);
  return true;
}

void LobbySession::StopWatching()
{
  if (!watchingOnly_)
    return;
  watchingOnly_.reset();
  Watch(false);
}

void LobbySession::Leave()
{
  Send(Encode(LeaveQuickPlay{}));
  if (watchingOnly_)
    watchingOnly_.reset(), watching_ = false;   // (the server races every visit until told otherwise: Coordinator.Join)
  lobby_.reset(), startsAtMs_.reset(), statPackProblem_.reset();
  if (config_.idle)
  {
    // (the menus' link stays: the lobby's words go with the lobby)
    joining_ = false;
    live_.reset(), pings_.clear();
    ClearMatch();
    Set(config_.idleText);
    return;
  }
  Set("Left the queue");
}

// (render1-vk173, flow-map.md session 3, close/05) A LOBBY THE SERVER HAS SAID IS GONE IS GONE FROM EVERY LIST AT ONCE: its
// close told to its member (QuickPlayEnded "lobby closed") or a join of it refused (no_such_lobby). The pages' list is the
// polled status (every ~5 s), which still named it: the card offered a lobby closed a second ago and its A was refused.
// An id leaves this list once a fresh status no longer lists it (StatusListed)
void LobbySession::LobbyGone(const std::string& lobbyId)
{
  if (!lobbyId.empty() && !Gone(lobbyId))
    gone_.push_back(lobbyId);
}
bool LobbySession::Gone(const std::string& lobbyId) const
{
  return std::find(gone_.begin(), gone_.end(), lobbyId) != gone_.end();
}
void LobbySession::StatusListed(const std::vector<std::string>& listed)
{
  gone_.erase(std::remove_if(gone_.begin(), gone_.end(),
                             [&](const std::string& id) { return std::find(listed.begin(), listed.end(), id) == listed.end(); }),
              gone_.end());
}

bool LobbySession::EnterQueue()
{
  if (!playerId_ || !connected_)
    return false;
  joining_ = true, joinRefused_.reset(), joinAsked_.clear();
  Queue(nullptr);
  return true;
}

bool LobbySession::JoinLobby(const std::string& lobbyId)
{
  if (!playerId_ || !connected_)
    return false;
  // QuickPlaySession.RacerToSend: the machine the server allows, its look, the player's own setting (the server
  // brings it into the lobby's range)
  const Racer profile = racer_;
  machine_ = QueueMachine(profile.machine, rules_);
  const MachineLook look = profile.LookOf(*machine_);
  sent_ = RacedMachine{*machine_, CheckedCustom(profile.custom)};
  lobby::JoinLobby j;
  j.lobbyId = lobbyId;
  j.machine = *machine_;
  j.color = look.color.value_or(profile.color);
  j.setting = rules_ ? Clamp(rules_->machineSetting, std::clamp(look.setting, 0, 100)) : std::clamp(look.setting, 0, 100);
  j.stockColor = look.stockColor;
  j.custom = CheckedCustom(profile.custom);   // (as the queue's: the same racer whichever way the lobby is joined)
  j.trail = profile.trail;
  j.emblem = profile.emblem;
  j.emblems = profile.emblems;
  joining_ = true, joinRefused_.reset(), joinAsked_ = lobbyId;
  Requested();
  Set("Joining lobby");   // QuickPlaySession.JoiningLobbyText
  Send(Encode(j));
  return true;
}

// ------------------------------------------------------------------ custom lobbies (QuickPlaySession.Custom.cs)

bool LobbySession::IsLobbyRefusal(const std::string& code)
{
  static const char* const kRefusals[] = {"bad_lobby_password", "not_host", "no_such_lobby", "lobby_full", "lobby_closed",
                                          "bad_rules", "rules_locked", "bad_lobby_name", "bad_mode", "mode_refuses"};
  return std::any_of(std::begin(kRefusals), std::end(kRefusals), [&](const char* c) { return code == c; });
}

std::optional<SettingRange> LobbySession::MachineSetting() const
{
  if (lobby_ && lobby_->custom && lobby_->rules)
    if (auto range = rules::RacedSetting(*lobby_->rules))
      return range;
  return rules_ ? std::optional<SettingRange>(rules_->machineSetting) : std::nullopt;
}

LobbySession::ToSend LobbySession::RacerToSend()
{
  // the racer as a create or a join carries it, as the queue's would: the machine the server allows, its look, the
  // player's own setting (the server brings it into the lobby's range, which a create or a join from the browser does
  // not know yet); kept as what the server was told
  const Racer profile = racer_;
  machine_ = QueueMachine(profile.machine, rules_);
  const MachineLook look = profile.LookOf(*machine_);
  sent_ = RacedMachine{*machine_, CheckedCustom(profile.custom)};
  ToSend t;
  t.machine = *machine_;
  t.color = look.color.value_or(profile.color);
  t.setting = std::clamp(look.setting, 0, 100);
  t.stockColor = look.stockColor;
  t.custom = CheckedCustom(profile.custom);
  t.trail = profile.trail;
  t.emblem = profile.emblem;
  t.emblems = profile.emblems;
  return t;
}

void LobbySession::RulesSent(const LobbyRules& rules)
{
  if (rules.packFile && rules.statPack)
    hostPack_ = HostPackFile{*rules.statPack, *rules.packFile};
}

bool LobbySession::Browse(bool on)
{
  browsing_ = on;
  if (!connected_ || !playerId_)
    return false;
  BrowseLobbies b;
  b.on = on;
  Send(Encode(b));
  return true;
}

bool LobbySession::CreateLobby(const std::string& name, const LobbyRules& rules, const std::string& password)
{
  if (!connected_ || !playerId_)
    return false;
  RulesSent(rules);
  const ToSend t = RacerToSend();
  Requested();
  lobby::CreateLobby c;
  c.name = name;
  c.rules = rules;
  if (!password.empty())
    c.password = password;
  c.machine = t.machine, c.color = t.color, c.setting = t.setting, c.stockColor = t.stockColor, c.custom = t.custom;
  c.trail = t.trail, c.emblem = t.emblem, c.emblems = t.emblems;
  Send(Encode(c));
  return true;
}

bool LobbySession::JoinCustomLobby(const std::string& lobbyId, const std::string& password)
{
  if (!connected_ || !playerId_)
    return false;
  const ToSend t = RacerToSend();
  Requested();
  lobby::JoinLobby j;
  j.lobbyId = lobbyId;
  if (!password.empty())
    j.password = password;
  j.machine = t.machine, j.color = t.color, j.setting = t.setting, j.stockColor = t.stockColor, j.custom = t.custom;
  j.trail = t.trail, j.emblem = t.emblem, j.emblems = t.emblems;
  Send(Encode(j));
  return true;
}

bool LobbySession::SetLobbyRules(const std::optional<std::string>& name, const LobbyRules& rules, const std::string& password,
                                 bool clearPassword)
{
  if (!connected_ || !playerId_)
    return false;
  lobbyRefusal_.reset();
  RulesSent(rules);
  lobby::SetLobbyRules r;
  r.name = name;
  r.rules = rules;
  if (!password.empty())
    r.password = password;
  r.clearPassword = clearPassword;
  Send(Encode(r));
  return true;
}

bool LobbySession::Kick(const std::string& playerId)
{
  if (!connected_ || !playerId_)
    return false;
  KickPlayer k;
  k.playerId = playerId;
  Send(Encode(k));
  return true;
}

bool LobbySession::ChooseTeam(std::optional<int> team, const std::optional<std::string>& playerId)
{
  if (!connected_ || !playerId_)
    return false;
  lobby::ChooseTeam c;
  c.team = team;
  c.playerId = playerId;
  Send(Encode(c));
  return true;
}

bool LobbySession::StartLobbyRace()
{
  if (!connected_ || !playerId_)
    return false;
  Send(Encode(lobby::StartLobbyRace{}));
  return true;
}

bool LobbySession::LeaveLobby()
{
  if (!connected_ || !playerId_)
    return false;
  leftReason_.reset();
  Send(Encode(lobby::LeaveLobby{}));
  return true;
}

void LobbySession::TakePlayers(const ServerMessage& message)
{
  auto put = [&](const ListedPlayer& p) { players_[p.id] = Listed{p.name, p.tag, p.status, p.lobby.value_or("")}; };
  if (auto* l = std::get_if<PlayersList>(&message))
  {
    if (l->part == 0)
      players_.clear();
    for (const auto& p : l->players)
      put(p);
    hasPlayers_ = true;
  }
  else if (auto* c = std::get_if<PlayersChanged>(&message))
  {
    for (const auto& id : c->left)
      players_.erase(id);
    for (const auto& p : c->joined)
      put(p);
    for (const auto& p : c->changed)
      put(p);
  }
}

void LobbySession::Report(const RaceSnapshot& snapshot)
{
  if (race_ && !race_->spectate)
    lastSeen_ = std::make_pair(race_->start.matchId, snapshot);
  if (race_ && race_->start.reportLive)
  {
    RaceReport r;
    r.matchId = race_->start.matchId;
    r.snapshot = snapshot;
    Send(Encode(r));
  }
}

void LobbySession::RaceOver(bool rejoinable)
{
  if (race_ && race_->spectate)
  {
    race_.reset();   // a spectator's game closed: nothing to tell the server
    Set(RejoinOffered() ? "Race left" : watching_ ? "Spectating" : "In lobby");   // (an offer of the race watched: REJOIN)
    return;
  }
  if (race_)
  {
    const Race race = *race_;
    race_.reset();
    if (rejoinable && race.start.noRejoin)
      leftForGood_ = race;   // a mode without CPUs: the seat does not come back, and the server is told
    else if (rejoinable)
    {
      rejoinable_ = race;
      rejoinable_->rejoin = true;
      offered_ = false;   // (this program's own race: kept, not offered)
      Set("Race left");
      return;
    }
    lobby::RaceOver over;
    over.matchId = race.start.matchId;
    if (lastSeen_ && lastSeen_->first == race.start.matchId)
      over.final = lastSeen_->second;
    Send(Encode(over));
  }
}

bool LobbySession::CanRejoin() const
{
  return rejoinable_ && !rejoinable_->start.noRejoin && !race_ && lobby_ && lobby_->stage == "racing" && lobby_->race &&
         !lobby_->race->over && lobby_->race->matchId == rejoinable_->start.matchId;
}

bool LobbySession::Rejoin()
{
  if (leftForGood_)
    return false;
  if (!CanRejoin())
    return false;
  race_ = rejoinable_;
  rejoinable_.reset(), offered_ = false;
  if (watchingOnly_ && *watchingOnly_ == race_->start.matchId)
    watchingOnly_.reset(), Watch(false);   // (the race watched before its offer came is raced again)
  Set("Racing");
  Effect e = Fx(Effect::Kind::StartRace, Encode(race_->start));
  e.start = race_->start;
  e.matchId = race_->start.matchId;
  e.relayHost = RelayHost(race_->start.relay);
  e.rejoin = true;
  effects_.push_back(std::move(e));
  return true;
}
}  // namespace fzgx::net
