// Launcher.Core's ServerMessages.Checked, ported (lobby_checks.h says what it is for). Each step names the C# it
// stands for; a C# member that is null is one with its bit in wire_absent (or, for a list's item, one wire_holes
// says was dropped), and a member the C# makes whole ("?? \"\"", Text(...)) has its bit cleared, as C# then holds it.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "lobby_checks.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace fzgx::net
{
namespace
{
constexpr std::string_view kTagAlphabet = "23456789ABCDEFGHJKMNPQRSTUVWXYZ";
constexpr int kMaxAboutLength = 200, kMostModeParams = 64, kMostModeChoices = 64, kMostModeTerms = 64;
constexpr int kMostSeatPacks = 4;                        // RaceSetup.MostSeatPacks
constexpr int kModeTeams = 30;                           // ModeWords.Teams
constexpr std::size_t kModePackageText = (65536 + 2) / 3 * 4;   // ModeWords.PackageBytes as base64
constexpr std::size_t kMaxStatPackText = ((116 * 44 * 6) + 2) / 3 * 4;   // StatPackRules.MostEntries' words, 6 bytes each
constexpr int kLapsMost = 99;                            // HostRules.Laps.Most (GameFacts.Limits.LapsMax)
constexpr int kLatencyLeast = 30, kLatencyMost = 300;    // HostRules.LatencyLimit
const lobby::Rgb kNoColor{140, 150, 170, 0, 0};

int Clamp(long long v, long long lo, long long hi) { return static_cast<int>(v < lo ? lo : v > hi ? hi : v); }

// a UTF-8 text's length in UTF-16 units, as C# counts a string
std::size_t Utf16Length(std::string_view s)
{
  std::size_t n = 0;
  for (std::size_t i = 0; i < s.size(); ++i)
  {
    const auto b = static_cast<unsigned char>(s[i]);
    if ((b & 0xC0) != 0x80)
      n += b >= 0xF0 ? 2 : 1;
  }
  return n;
}

bool LowerHex(std::string_view s)
{
  return std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

// StatPack.IsName: 1 to 40 characters of printable ASCII, no space at either end
bool IsPackName(const std::optional<std::string>& name)
{
  if (!name || name->empty() || name->size() > 40 || name->front() == ' ' || name->back() == ' ')
    return false;
  return std::all_of(name->begin(), name->end(), [](char c) { return c >= ' ' && c <= '~'; });
}
bool IsPackName(const std::string& name, bool absent) { return !absent && IsPackName(std::optional<std::string>(name)); }

// StatPack.IsVersion: 1 to 4 whole numbers from 0 to 9999 with a dot between, each without a leading 0 ("5", "5.0.4")
bool IsPackVersion(const std::optional<std::string>& version)
{
  if (!version)
    return false;
  std::size_t parts = 0;
  for (std::size_t from = 0; from <= version->size(); ++parts)
  {
    const std::size_t end = std::min(version->find('.', from), version->size());
    const std::string_view part = std::string_view(*version).substr(from, end - from);
    if (part.empty() || part.size() > 4 || (part.size() > 1 && part[0] == '0') ||
        !std::all_of(part.begin(), part.end(), [](char c) { return c >= '0' && c <= '9'; }))
      return false;
    from = end + 1;
  }
  return parts <= 4;
}

// VersionLine.IsLine: "major.minor", each 1 to 4 digits with no leading 0, not "0.0", at most 9 characters
bool IsLine(const std::optional<std::string>& text)
{
  if (!text || text->size() < 3 || text->size() > 9 || *text == "0.0")
    return false;
  const std::size_t dot = text->find('.');
  if (dot == std::string::npos || text->find('.', dot + 1) != std::string::npos)
    return false;
  auto number = [](std::string_view p) {
    return p.size() >= 1 && p.size() <= 4 && std::all_of(p.begin(), p.end(), [](char c) { return c >= '0' && c <= '9'; }) &&
           (p == "0" || p[0] != '0');
  };
  return number(std::string_view(*text).substr(0, dot)) && number(std::string_view(*text).substr(dot + 1));
}

// Text(x, n) of a member C# may hold null: "" for null, and the member is then held
void Text(std::string& s, std::uint32_t& absent, std::uint32_t bit, int length)
{
  s = (absent & bit) ? std::string() : Shown(s, length);
  absent &= ~bit;
}
std::optional<std::string> TextOrNull(const std::optional<std::string>& s, int length)
{
  return s ? std::optional<std::string>(Shown(*s, length)) : std::nullopt;
}
void OrEmpty(std::string& s, std::uint32_t& absent, std::uint32_t bit)
{
  if (absent & bit)
    s.clear();
  absent &= ~bit;
}

template <typename T>
void Take(std::vector<T>& v, std::size_t n)
{
  if (v.size() > n)
    v.resize(n);
}

std::vector<std::int32_t> Machines(const std::vector<std::int32_t>& in)
{
  std::vector<std::int32_t> out;
  for (auto m : in)
    if (IsMachine(m) && std::find(out.begin(), out.end(), m) == out.end())
      out.push_back(m);
  return out;
}

std::vector<std::int32_t> Counts(const std::vector<std::int32_t>& votes)
{
  std::vector<std::int32_t> out;
  for (auto n : votes)
    out.push_back(Clamp(n, 0, kMaxPlayers));
  return out;
}

bool Sound(const lobby::RelayEndpoint& r)
{
  return !(r.wire_absent & lobby::RelayEndpoint::Bit::host) && Utf16Length(r.host) <= 255 && r.port >= 1 && r.port <= 65535;
}

std::optional<lobby::ServerRules> Rules(std::optional<lobby::ServerRules> rules)
{
  if (!rules)
    return std::nullopt;
  using B = lobby::ServerRules::Bit;
  rules->allowedMachines = (rules->wire_absent & B::allowedMachines) ? std::vector<std::int32_t>{} : Machines(rules->allowedMachines);
  if ((rules->wire_absent & B::machineSetting) || !IsSound(rules->machineSetting))
    rules->machineSetting = lobby::SettingRange{0, 100, 0, 0};
  if (rules->wire_absent & B::race)
    rules->race = lobby::RaceRules{};
  rules->wire_absent &= ~(B::allowedMachines | B::machineSetting | B::race);
  rules->latencyLimitMs = Clamp(rules->latencyLimitMs, kLatencyLeast, kLatencyMost);
  return rules;
}

std::optional<lobby::VoteCard> Card(std::optional<lobby::VoteCard> c)
{
  if (!c)
    return std::nullopt;
  Text(c->mode, c->wire_absent, lobby::VoteCard::Bit::mode, kMaxNameLength);
  if (c->laps)
    c->laps = Clamp(*c->laps, 0, kLapsMost);
  c->badge = TextOrNull(c->badge, kMaxNameLength);
  c->about = TextOrNull(c->about, kMaxAboutLength);
  // the lobby screens' last facts (this program's own, beside the C#-held checks: 0.6.5's launcher knows none): the
  // pack a name, the terms and the moved keys a short list each (custom_rules.h Lines words only the keys it knows)
  c->pack = TextOrNull(c->pack, 40);   // StatPack.MostName
  if (c->terms && c->terms->size() > 32)
    c->terms->resize(32);
  if (c->moved)
  {
    std::vector<std::string> kept;
    for (auto& k : *c->moved)
      if (!k.empty() && k.size() <= 40 && kept.size() < 32)
        kept.push_back(std::move(k));
    *c->moved = std::move(kept);
  }
  return c;
}

// ModeParam.Fits: within the range (a real's as a real) and, for whole numbers, on a step from the least
bool Fits(const lobby::ModeParam& p, std::int32_t value)
{
  if (p.type == lobby::ModeType::Real)
  {
    float v, lo, hi;
    std::memcpy(&v, &value, 4);
    std::memcpy(&lo, &p.least, 4);
    std::memcpy(&hi, &p.most, 4);
    return v >= lo && v <= hi;
  }
  return value >= p.least && value <= p.most && (p.step <= 1 || (std::int64_t{value} - p.least) % p.step == 0);
}

bool SoundParams(const lobby::LobbyMode& m)
{
  using B = lobby::LobbyMode::Bit;
  if (!m.params || m.params->empty() || m.params->size() > static_cast<std::size_t>(kMostModeParams) || (m.wire_holes & B::params) ||
      !m.values || m.values->size() != m.params->size())
    return false;
  for (std::size_t i = 0; i < m.params->size(); ++i)
  {
    const auto& p = (*m.params)[i];
    using P = lobby::ModeParam::Bit;
    if ((p.wire_absent & (P::label | P::name | P::choices)) || (p.wire_holes & P::choices) ||
        p.choices.size() > static_cast<std::size_t>(kMostModeChoices) ||
        (p.kind == lobby::ModeParamKind::Choice && std::int64_t{p.most} != static_cast<std::int64_t>(p.choices.size()) - 1) ||
        !Fits(p, (*m.values)[i]))
      return false;
  }
  return true;
}

std::optional<lobby::LobbyMode> Mode(lobby::LobbyMode m)
{
  using B = lobby::LobbyMode::Bit;
  if ((m.wire_absent & B::hash) || Utf16Length(m.hash) != 64)
    return std::nullopt;
  Text(m.shareCode, m.wire_absent, B::shareCode, kMaxNameLength);
  Text(m.name, m.wire_absent, B::name, kMaxNameLength);
  Text(m.badge, m.wire_absent, B::badge, kMaxNameLength);
  Text(m.about, m.wire_absent, B::about, kMaxAboutLength);
  if (m.terms && m.terms->size() > static_cast<std::size_t>(kMostModeTerms))
    m.terms.reset();
  m.pack = TextOrNull(m.pack, kMaxNameLength);
  if (SoundParams(m))
  {
    for (auto& p : *m.params)
    {
      Text(p.label, p.wire_absent, lobby::ModeParam::Bit::label, kMaxNameLength);
      Text(p.name, p.wire_absent, lobby::ModeParam::Bit::name, kMaxNameLength);
      for (auto& c : p.choices)
        c = Shown(c, kMaxNameLength);
    }
  }
  else
  {
    m.params.reset();
    m.values.reset();
  }
  return m;
}

std::optional<std::vector<std::int32_t>> TeamsOfSeats(const std::optional<std::vector<std::int32_t>>& teams)
{
  if (!teams || teams->size() > static_cast<std::size_t>(kMaxSeats) ||
      !std::all_of(teams->begin(), teams->end(), [](int t) { return t >= 0 && t < kModeTeams; }))
    return std::nullopt;
  return teams;
}

// A seat's emblem (Online.Protocol Emblems): the base64 of exactly one 64 x 64 RGB5A3 picture (8192 bytes: 10924
// characters, one '=' of padding, the last group's unused bits 0), from another player: anything else is no emblem
bool EmblemText(const std::string& t)
{
  static constexpr std::string_view kB64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  if (t.size() != 10924 || t.back() != '=')
    return false;
  for (std::size_t i = 0; i + 1 < t.size(); ++i)
    if (kB64.find(t[i]) == std::string_view::npos)
      return false;
  return (kB64.find(t[t.size() - 2]) & 3) == 0;
}

// A picture's name (Online.Protocol Emblems.ValidHash): the SHA-256 of its bytes, 64 lowercase hex digits
bool EmblemHash(const std::string& h)
{
  return h.size() == 64 && h.find_first_not_of("0123456789abcdef") == std::string::npos;
}

// One of a machine's four emblems as another player placed it (Online.Protocol Emblems.Valid: the paste editor's
// limits; the game checks the part and the target against the seat's machine, menu_emblem.h emblem_slot_check)
bool EmblemSlotOk(const lobby::EmblemSlot& s)
{
  return !s.wire_absent && EmblemHash(s.picture) && s.part >= 0 && s.part <= 2 && s.tilt >= 0x0800 && s.tilt <= 0x3FFF &&
         s.turn >= -32768 && s.turn <= 32767 && std::isfinite(s.x) && std::isfinite(s.y) && std::fabs(s.x) <= 64.0f &&
         std::fabs(s.y) <= 64.0f && s.size >= 0.05f && s.size <= 0.35f;
}

// Emblems.Checked: the valid ones of the first four, in their order; none left: no emblems
void EmblemSlots(std::optional<std::vector<lobby::EmblemSlot>>& slots)
{
  if (!slots)
    return;
  std::vector<lobby::EmblemSlot> kept;
  for (std::size_t i = 0; i < slots->size() && i < 4; ++i)
    if (EmblemSlotOk((*slots)[i]))
      kept.push_back(std::move((*slots)[i]));
  if (kept.empty())
    slots.reset();
  else
    slots = std::move(kept);
}

std::vector<lobby::SeatSetup> Seats(std::vector<lobby::SeatSetup> seats)
{
  Take(seats, kMaxSeats);
  for (auto& s : seats)
  {
    Text(s.name, s.wire_absent, lobby::SeatSetup::Bit::name, kMaxNameLength);
    if (s.emblem && !EmblemText(*s.emblem))
      s.emblem.reset();
    EmblemSlots(s.emblems);
  }
  return seats;
}

bool PackName(const lobby::StatPackName& p)
{
  using B = lobby::StatPackName::Bit;
  return IsPackName(p.name, p.wire_absent & B::name) && !(p.wire_absent & B::fingerprint) && p.fingerprint.size() == 40 &&
         LowerHex(p.fingerprint);
}

lobby::LobbyState Lobby(lobby::LobbyState l)
{
  using B = lobby::LobbyState::Bit;
  OrEmpty(l.lobbyId, l.wire_absent, B::lobbyId);
  if (l.wire_absent & B::stage)
    l.stage = "forming";
  l.capacity = Clamp(l.capacity, 0, kMaxMembers);
  if (l.wire_absent & B::players)
    l.players.clear();
  Take(l.players, kMaxMembers);
  for (auto& p : l.players)
  {
    using P = lobby::PlayerInfo::Bit;
    OrEmpty(p.id, p.wire_absent, P::id);
    Text(p.name, p.wire_absent, P::name, kMaxNameLength);
    if (p.wire_absent & P::color)
      p.color = kNoColor;
    p.tag = Tag(p.tag);
    EmblemSlots(p.emblems);
    if (p.avatar && !IsEmblemName(*p.avatar))
      p.avatar.reset();   // (an avatar: a picture's name, as an emblem slot's; this program's own check)
    p.pack = TextOrNull(p.pack, 40);   // StatPack.MostName
    p.custom = CheckedCustom(p.custom);
    p.wire_absent &= ~(P::color);
  }
  l.wire_absent &= ~(B::stage | B::players);
  l.wire_holes &= ~B::players;
  if (l.race && !(l.race->wire_absent & (lobby::LobbyRace::Bit::matchId | lobby::LobbyRace::Bit::seats)))
  {
    l.race->seats = Seats(std::move(l.race->seats));
    l.race->teams = TeamsOfSeats(l.race->teams);
  }
  else
    l.race.reset();
  if (l.otherBuilds)
  {
    std::vector<lobby::OtherBuild> kept;
    for (auto& o : *l.otherBuilds)
      if (o.players >= 1 && o.players <= kMaxPlayers && kept.size() < static_cast<std::size_t>(kMaxSeats))
      {
        if (!IsLine(o.line))
          o.line.reset();
        kept.push_back(o);
      }
    l.otherBuilds = std::move(kept);
  }
  if (l.statPack)
  {
    if (PackName(*l.statPack))
    {
      if (!IsPackName(l.statPack->author))
        l.statPack->author.reset();
      if (!IsPackVersion(l.statPack->version))
        l.statPack->version.reset();
    }
    else
      l.statPack.reset();
  }
  if (l.seatPacks)
  {
    std::vector<lobby::StatPackName> kept;
    for (auto& p : *l.seatPacks)
      if (PackName(p) && kept.size() < static_cast<std::size_t>(kMostSeatPacks))
      {
        p.author.reset(), p.version.reset();
        kept.push_back(p);
      }
    l.seatPacks = std::move(kept);
  }
  if (l.cannotRace)
    Take(*l.cannotRace, kMaxMembers);
  if (l.rules && l.rules->mode)
  {
    l.rules->mode = Mode(*l.rules->mode);
    l.rules->modeFile.reset();
  }
  return l;
}

std::optional<lobby::CourseVote> Vote(lobby::CourseVote v)
{
  using B = lobby::CourseVote::Bit;
  if ((v.wire_absent & (B::matchId | B::options)) || v.options.empty() || v.options.size() > static_cast<std::size_t>(kMaxVoteOptions))
    return std::nullopt;
  if (v.cards && v.cards->size() == v.options.size() && !(v.wire_holes & B::cards))
  {
    for (auto& c : *v.cards)
      c = *Card(c);
  }
  else
    v.cards.reset();
  return v;
}

std::optional<lobby::CourseChosen> Chosen(lobby::CourseChosen c)
{
  using B = lobby::CourseChosen::Bit;
  if ((c.wire_absent & (B::matchId | B::options | B::votes)) || c.votes.size() > static_cast<std::size_t>(kMaxVoteOptions) ||
      c.winner < 0 || static_cast<std::size_t>(c.winner) >= c.votes.size())
    return std::nullopt;
  c.votes = Counts(c.votes);
  c.card = Card(c.card);
  return c;
}

bool Sound(const std::optional<lobby::ModeStart>& mode)
{
  if (!mode)
    return true;
  using B = lobby::ModeStart::Bit;
  return !(mode->wire_absent & (B::package | B::hash | B::params)) && !mode->package.empty() &&
         mode->package.size() <= kModePackageText && mode->hash.size() == 64 && LowerHex(mode->hash) &&
         mode->params.size() <= 256 &&
         (!mode->teams || (mode->teams->size() <= static_cast<std::size_t>(kMaxSeats) &&
                           std::all_of(mode->teams->begin(), mode->teams->end(), [](int t) { return t >= 0 && t < kModeTeams; })));
}

void Whole(lobby::StatPackWire& p)
{
  using B = lobby::StatPackWire::Bit;
  OrEmpty(p.name, p.wire_absent, B::name);
  OrEmpty(p.fingerprint, p.wire_absent, B::fingerprint);
  OrEmpty(p.values, p.wire_absent, B::values);
}

std::optional<lobby::MatchStart> Start(lobby::MatchStart s)
{
  using B = lobby::MatchStart::Bit;
  using S = lobby::RaceSetup::Bit;
  if ((s.wire_absent & B::matchId) || s.matchId.empty() || Utf16Length(s.matchId) > 64 || (s.wire_absent & B::relay) ||
      !Sound(s.relay) || (s.wire_absent & B::token) || s.seat < 0 || s.seat >= kMaxSeats || (s.wire_absent & B::setup) ||
      (s.setup.wire_absent & S::seats) || (s.setup.wire_holes & S::seats) || s.setup.seats.empty() ||
      s.setup.seats.size() > static_cast<std::size_t>(kMaxSeats) ||
      std::any_of(s.setup.seats.begin(), s.setup.seats.end(), [](const lobby::SeatSetup& x) { return x.seat < 0 || x.seat >= kMaxSeats; }) ||
      (s.setup.packs && (s.setup.packs->size() > static_cast<std::size_t>(kMostSeatPacks) || (s.setup.wire_holes & S::packs))) ||
      !Sound(s.setup.mode))
    return std::nullopt;
  OrEmpty(s.relay.id, s.relay.wire_absent, lobby::RelayEndpoint::Bit::id);
  s.setup.seats = Seats(std::move(s.setup.seats));
  if (s.setup.stats)
    Whole(*s.setup.stats);
  if (s.setup.packs)
    for (auto& p : *s.setup.packs)
      Whole(p);
  return s;
}

bool Sound(const lobby::RaceSnapshot& snapshot)
{
  using B = lobby::RaceSnapshot::Bit;
  if ((snapshot.wire_absent & B::racers) || (snapshot.wire_holes & B::racers) || snapshot.racers.size() > static_cast<std::size_t>(kMaxSeats))
    return false;
  std::uint32_t taken = 0;
  for (const auto& r : snapshot.racers)
  {
    auto finite = [](float f) { return std::isfinite(f); };
    if (r.seat < 0 || r.seat >= kMaxSeats || (r.wire_absent & lobby::RacerLive::Bit::state) || (taken & (1u << r.seat)) ||
        !(finite(r.x) && finite(r.y) && finite(r.z) && finite(r.speed) && finite(r.topSpeed) && finite(r.energy) &&
          finite(r.maxEnergy) && finite(r.distance) && (!r.score || finite(*r.score))))
      return false;
    taken |= 1u << r.seat;
  }
  return true;
}
}  // namespace

std::string Shown(std::string_view text, int length)
{
  std::string out;
  std::size_t units = 0;
  bool dropped = false;
  for (std::size_t i = 0; i < text.size();)
  {
    const auto b = static_cast<unsigned char>(text[i]);
    const std::size_t n = b < 0x80 ? 1 : b < 0xE0 ? 2 : b < 0xF0 ? 3 : 4;
    std::uint32_t c = n == 1 ? b : n == 2 ? (b & 0x1Fu) : n == 3 ? (b & 0x0Fu) : (b & 0x07u);
    for (std::size_t k = 1; k < n && i + k < text.size(); ++k)
      c = (c << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3Fu);
    const bool hidden = c < 0x20 || (c >= 0x7F && c <= 0x9F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069) ||
                        c == 0x200E || c == 0x200F;
    const std::size_t width = c >= 0x10000 ? 2 : 1;
    if (hidden || units + width > static_cast<std::size_t>(length))
      dropped = true;
    if (!hidden && units + width <= static_cast<std::size_t>(length))
    {
      out.append(text.substr(i, n));
      units += width;
    }
    i += n;
  }
  return dropped ? out : std::string(text);
}

bool IsTag(std::string_view tag)
{
  return tag.size() == 4 && std::all_of(tag.begin(), tag.end(), [](char c) { return kTagAlphabet.find(c) != std::string_view::npos; });
}

std::optional<std::string> Tag(const std::optional<std::string>& tag)
{
  return tag && IsTag(*tag) ? tag : std::nullopt;
}

bool IsNoticeLevel(std::string_view level)
{
  return level == "info" || level == "notice" || level == "warning" || level == "urgent";
}

std::optional<lobby::CustomMachine> CheckedCustom(const std::optional<lobby::CustomMachine>& m)
{
  if (!m)
    return std::nullopt;
  const bool parts = m->body >= 0 && m->body < 25 && m->cockpit >= 25 && m->cockpit < 50 && m->booster >= 50 && m->booster < 75 &&
                     m->pilot >= 0 && m->pilot <= 40;
  const bool colors = !m->colors || (m->colors->size() == 3 &&
                                     std::all_of(m->colors->begin(), m->colors->end(), [](std::uint32_t c) { return c == 0 || (c & 0xFF) == 1; }));
  return parts && colors ? m : std::nullopt;
}

std::optional<lobby::ServerMessage> Checked(lobby::ServerMessage message)
{
  using namespace lobby;
  return std::visit(
      [](auto&& m) -> std::optional<ServerMessage> {
        using T = std::decay_t<decltype(m)>;
        if constexpr (std::is_same_v<T, Welcome>)
        {
          if (m.wire_absent & Welcome::Bit::playerId)
            return std::nullopt;
          Text(m.serverName, m.wire_absent, Welcome::Bit::serverName, kMaxNameLength);
          m.rules = Rules(m.rules);
          m.tag = Tag(m.tag);
          return m;
        }
        else if constexpr (std::is_same_v<T, RulesChanged>)
        {
          if (m.wire_absent & RulesChanged::Bit::rules)
            return std::nullopt;
          m.rules = *Rules(m.rules);
          return m;
        }
        else if constexpr (std::is_same_v<T, ErrorMessage>)
        {
          OrEmpty(m.code, m.wire_absent, ErrorMessage::Bit::code);
          Text(m.message, m.wire_absent, ErrorMessage::Bit::message, kMaxChatLength);
          if (m.seconds)
            m.seconds = Clamp(*m.seconds, 0, kMostMuteSeconds);
          return m;
        }
        else if constexpr (std::is_same_v<T, LobbyState>)
          return Lobby(std::move(m));
        else if constexpr (std::is_same_v<T, LeftLobby>)
        {
          OrEmpty(m.lobbyId, m.wire_absent, LeftLobby::Bit::lobbyId);
          return m;
        }
        else if constexpr (std::is_same_v<T, ChatMessage>)
        {
          using B = ChatMessage::Bit;
          OrEmpty(m.channel, m.wire_absent, B::channel);
          OrEmpty(m.fromId, m.wire_absent, B::fromId);
          Text(m.fromName, m.wire_absent, B::fromName, kMaxNameLength);
          Text(m.text, m.wire_absent, B::text, kMaxChatLength);
          m.fromTag = Tag(m.fromTag);
          if (m.level && !IsNoticeLevel(*m.level))
            m.level = "info";
          if (m.noticeId && (m.noticeId->empty() || Utf16Length(*m.noticeId) > static_cast<std::size_t>(kMaxNameLength)))
            m.noticeId.reset();
          return m;
        }
        else if constexpr (std::is_same_v<T, RecentNotices>)
        {
          if (m.wire_absent & RecentNotices::Bit::notices)
            return std::nullopt;
          std::vector<RecentNotice> kept;
          for (auto& n : m.notices)
          {
            using N = RecentNotice::Bit;
            if ((n.wire_absent & (N::id | N::text)) || n.id.empty() || Utf16Length(n.id) > static_cast<std::size_t>(kMaxNameLength))
              continue;
            if ((n.wire_absent & N::level) || !IsNoticeLevel(n.level))
              n.level = "info";
            n.wire_absent &= ~N::level;
            n.text = Shown(n.text, kMaxChatLength);
            kept.push_back(std::move(n));
          }
          if (kept.size() > static_cast<std::size_t>(kMostKeptNotices))
            kept.erase(kept.begin(), kept.end() - kMostKeptNotices);
          m.notices = std::move(kept);
          m.wire_holes = 0;
          return m;
        }
        else if constexpr (std::is_same_v<T, MeasureRelays>)
        {
          if (m.wire_absent & (MeasureRelays::Bit::matchId | MeasureRelays::Bit::relays))
            return std::nullopt;
          std::vector<RelayEndpoint> kept;
          for (auto& r : m.relays)
            if (Sound(r) && kept.size() < static_cast<std::size_t>(kMaxRelays))
            {
              OrEmpty(r.id, r.wire_absent, RelayEndpoint::Bit::id);
              kept.push_back(std::move(r));
            }
          m.relays = std::move(kept);
          m.wire_holes = 0;
          return m;
        }
        else if constexpr (std::is_same_v<T, MatchStart>)
        {
          auto s = Start(std::move(m));
          return s ? std::optional<ServerMessage>(std::move(*s)) : std::nullopt;
        }
        else if constexpr (std::is_same_v<T, WatchStart>)
        {
          MatchStart as;
          as.matchId = m.matchId, as.relay = m.relay, as.token = m.token, as.seat = m.seat, as.setup = m.setup;
          as.wire_absent = (m.wire_absent & WatchStart::Bit::matchId ? MatchStart::Bit::matchId : 0) |
                           (m.wire_absent & WatchStart::Bit::relay ? MatchStart::Bit::relay : 0) |
                           (m.wire_absent & WatchStart::Bit::token ? MatchStart::Bit::token : 0) |
                           (m.wire_absent & WatchStart::Bit::setup ? MatchStart::Bit::setup : 0);
          auto s = Start(std::move(as));
          if (!s)
            return std::nullopt;
          WatchStart w;
          w.matchId = s->matchId, w.relay = s->relay, w.token = s->token, w.seat = s->seat, w.setup = s->setup;
          return w;
        }
        else if constexpr (std::is_same_v<T, PreviewStart>)
        {
          // a preview's start (the Quick Play page's live card) is checked as a match start, its lobby a name
          if ((m.wire_absent & PreviewStart::Bit::lobbyId) || m.lobbyId.empty() || m.lobbyId.size() > kMaxNameLength)
            return std::nullopt;
          MatchStart as;
          as.matchId = m.matchId, as.relay = m.relay, as.token = m.token, as.seat = m.seat, as.setup = m.setup;
          as.wire_absent = (m.wire_absent & PreviewStart::Bit::matchId ? MatchStart::Bit::matchId : 0) |
                           (m.wire_absent & PreviewStart::Bit::relay ? MatchStart::Bit::relay : 0) |
                           (m.wire_absent & PreviewStart::Bit::token ? MatchStart::Bit::token : 0) |
                           (m.wire_absent & PreviewStart::Bit::setup ? MatchStart::Bit::setup : 0);
          auto s = Start(std::move(as));
          if (!s)
            return std::nullopt;
          PreviewStart p;
          p.lobbyId = m.lobbyId;
          p.matchId = s->matchId, p.relay = s->relay, p.token = s->token, p.seat = s->seat, p.setup = s->setup;
          return p;
        }
        else if constexpr (std::is_same_v<T, StatPackValues>)
        {
          using P = StatPackWire::Bit;
          if ((m.wire_absent & StatPackValues::Bit::pack) || (m.pack.wire_absent & (P::name | P::fingerprint | P::values)) ||
              Utf16Length(m.pack.values) > kMaxStatPackText)
            return std::nullopt;
          return m;
        }
        else if constexpr (std::is_same_v<T, Requeued>)
        {
          OrEmpty(m.matchId, m.wire_absent, Requeued::Bit::matchId);
          Text(m.reason, m.wire_absent, Requeued::Bit::reason, kMaxNameLength);
          return m;
        }
        else if constexpr (std::is_same_v<T, QuickPlayEnded>)
        {
          OrEmpty(m.matchId, m.wire_absent, QuickPlayEnded::Bit::matchId);
          Text(m.reason, m.wire_absent, QuickPlayEnded::Bit::reason, kMaxNameLength);
          m.message = TextOrNull(m.message, kMaxChatLength);
          return m;
        }
        else if constexpr (std::is_same_v<T, CourseVote>)
        {
          auto v = Vote(std::move(m));
          return v ? std::optional<ServerMessage>(std::move(*v)) : std::nullopt;
        }
        else if constexpr (std::is_same_v<T, CourseVotes>)
        {
          using B = CourseVotes::Bit;
          if ((m.wire_absent & (B::matchId | B::votes | B::voted)) || m.votes.size() > static_cast<std::size_t>(kMaxVoteOptions))
            return std::nullopt;
          m.votes = Counts(m.votes);
          Take(m.voted, kMaxMembers);
          m.wire_holes = 0;
          return m;
        }
        else if constexpr (std::is_same_v<T, CourseChosen>)
        {
          auto c = Chosen(std::move(m));
          return c ? std::optional<ServerMessage>(std::move(*c)) : std::nullopt;
        }
        else if constexpr (std::is_same_v<T, ChooseMachine>)
        {
          if (m.wire_absent & (ChooseMachine::Bit::matchId | ChooseMachine::Bit::machines))
            return std::nullopt;
          m.machines = Machines(m.machines);
          return m;
        }
        else if constexpr (std::is_same_v<T, LiveRace>)
        {
          if ((m.wire_absent & (LiveRace::Bit::matchId | LiveRace::Bit::snapshot)) || !Sound(m.snapshot))
            return std::nullopt;
          return m;
        }
        else if constexpr (std::is_same_v<T, RaceDesynced>)
        {
          OrEmpty(m.matchId, m.wire_absent, RaceDesynced::Bit::matchId);
          return m;
        }
        else if constexpr (std::is_same_v<T, LobbyPings>)
        {
          if (m.wire_absent & (LobbyPings::Bit::lobbyId | LobbyPings::Bit::pings))
            return std::nullopt;
          std::vector<PlayerPing> kept;
          for (auto& x : m.pings)
            if (!(x.wire_absent & PlayerPing::Bit::id) && kept.size() < static_cast<std::size_t>(kMaxMembers))
            {
              x.ms = Clamp(x.ms, 0, 999);   // PlayerPing.MostMs
              kept.push_back(std::move(x));
            }
          m.pings = std::move(kept);
          m.wire_holes = 0;
          return m;
        }
        else if constexpr (std::is_same_v<T, TagChanged>)
        {
          if ((m.wire_absent & TagChanged::Bit::tag) || !IsTag(m.tag))
            return std::nullopt;
          return m;
        }
        else if constexpr (std::is_same_v<T, PlayersList> || std::is_same_v<T, PlayersChanged>)
          return std::nullopt;   // this program keeps no players' list (its hello does not ask for it)
        else if constexpr (std::is_same_v<T, BroadcastSeat>)
        {
          // (Piconet TV's: this program's own rule, after the launcher's 0.6.5 checks, which know no such message)
          if ((m.wire_absent & BroadcastSeat::Bit::playersOnline) ||
              (m.lobbyId && (m.lobbyId->empty() || m.lobbyId->size() > static_cast<std::size_t>(kMaxNameLength))))
            return std::nullopt;
          m.playersOnline = std::max(0, m.playersOnline);
          return m;
        }
        else
          return m;
      },
      std::move(message));
}

bool IsEmblemName(const std::string& name) { return EmblemHash(name); }
bool IsEmblemPicture(const std::string& base64) { return EmblemText(base64); }

std::optional<lobby::ServerMessage> CheckedPlayers(lobby::ServerMessage message)
{
  using namespace lobby;
  auto one = [](ListedPlayer& p) {
    if (p.wire_absent & ListedPlayer::Bit::id)
      return false;
    Text(p.name, p.wire_absent, ListedPlayer::Bit::name, kMaxNameLength);
    if ((p.wire_absent & ListedPlayer::Bit::tag) || !IsTag(p.tag))
      p.tag.clear();
    p.wire_absent &= ~ListedPlayer::Bit::tag;
    if ((p.wire_absent & ListedPlayer::Bit::status) ||
        !(p.status == "online" || p.status == "lobby" || p.status == "racing" || p.status == "watching"))
      p.status = "online";
    p.wire_absent &= ~ListedPlayer::Bit::status;
    p.lobby = TextOrNull(p.lobby, kMaxNameLength);
    return true;
  };
  auto list = [&](std::vector<ListedPlayer>& v) {
    std::vector<ListedPlayer> kept;
    for (auto& p : v)
      if (kept.size() < static_cast<std::size_t>(kMostListed) && one(p))
        kept.push_back(std::move(p));
    v = std::move(kept);
  };
  if (auto* l = std::get_if<PlayersList>(&message))
  {
    if (l->wire_absent & PlayersList::Bit::players)
      return std::nullopt;
    list(l->players);
    l->wire_holes = 0;
    return message;
  }
  if (auto* c = std::get_if<PlayersChanged>(&message))
  {
    if (c->wire_absent & (PlayersChanged::Bit::joined | PlayersChanged::Bit::changed | PlayersChanged::Bit::left))
      return std::nullopt;
    list(c->joined);
    list(c->changed);
    Take(c->left, static_cast<std::size_t>(kMostListed));
    c->wire_holes = 0;
    return message;
  }
  return std::nullopt;
}

std::optional<lobby::ServiceStatus> CheckedStatus(std::string_view json)
{
  using namespace lobby;
  if (json.size() > kMaxMessageBytes)
    return std::nullopt;
  auto read = DecodeServiceStatus(json);
  if (!read)
    return std::nullopt;
  ServiceStatus s = std::move(*read);
  constexpr std::size_t kMaxListed = 100;   // ServerMessages.MaxListed
  auto racers = [](std::vector<RacerView>& v) {
    Take(v, static_cast<std::size_t>(kMaxMembers));
    for (auto& r : v)
    {
      Text(r.name, r.wire_absent, RacerView::Bit::name, kMaxNameLength);
      if (r.color && r.color->size() > 9)
        r.color.reset();
      r.tag = Tag(r.tag);
      r.custom = CheckedCustom(r.custom);
      if (r.avatar && !IsEmblemName(*r.avatar))
        r.avatar.reset();
    }
  };
  Text(s.name, s.wire_absent, ServiceStatus::Bit::name, kMaxNameLength);
  s.playersOnline = Clamp(s.playersOnline, 0, kMaxPlayers);
  std::vector<LobbyView> lobbies;
  for (auto& l : s.lobbies)
    if (!(l.wire_absent & LobbyView::Bit::id) && lobbies.size() < kMaxListed)
    {
      racers(l.players);
      l.capacity = Clamp(l.capacity, 0, kMaxMembers);
      l.startVotes = Clamp(l.startVotes, 0, kMaxMembers);
      lobbies.push_back(std::move(l));
    }
  s.lobbies = std::move(lobbies);
  Take(s.starting, kMaxListed);
  std::vector<RaceView> races;
  for (auto& r : s.races)
    if (!(r.wire_absent & RaceView::Bit::id) && races.size() < kMaxListed)
    {
      OrEmpty(r.relay, r.wire_absent, RaceView::Bit::relay);
      OrEmpty(r.region, r.wire_absent, RaceView::Bit::region);
      Text(r.courseName, r.wire_absent, RaceView::Bit::courseName, 80);   // ServerMessages.MaxCourseNameLength
      racers(r.players);
      if (r.live && !Sound(*r.live))
        r.live.reset();
      races.push_back(std::move(r));
    }
  s.races = std::move(races);
  Take(s.relays, kMaxListed);
  // the message of the day (ServerMessages.Motd): an id, a text that shows, a tier of the four (else info)
  if (s.motd)
  {
    using N = RecentNotice::Bit;
    auto& m = *s.motd;
    if ((m.wire_absent & (N::id | N::text)) || m.id.empty() || Utf16Length(m.id) > static_cast<std::size_t>(kMaxNameLength))
      s.motd.reset();
    else
    {
      if ((m.wire_absent & N::level) || !IsNoticeLevel(m.level))
        m.level = "info";
      m.wire_absent &= ~N::level;
      m.text = Shown(m.text, kMaxChatLength);
      if (m.text.empty())
        s.motd.reset();
    }
  }
  return s;
}

std::optional<lobby::ServerMessage> CheckedMessage(std::string_view text)
{
  if (text.size() > kMaxMessageBytes)
    return std::nullopt;
  auto m = lobby::DecodeServer(text);
  if (!m)
    return std::nullopt;
  return Checked(std::move(*m));
}
}  // namespace fzgx::net
