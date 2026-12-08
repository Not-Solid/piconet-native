// One Quick Play visit to a coordinator, with no transport: Launcher.Core's QuickPlaySession (its Quick Play path)
// and CoordinatorClient's own answers (the server's ping at once; a relay measurement, holding what comes meanwhile
// until its answer is sent), ported from piconet-launcher 0.6.5 (net/src/Launcher.Core: QuickPlaySession.cs,
// .Received.cs, .Report.cs, .Watch.cs, .Rejoin.cs, .Custom.cs, Inbound/CoordinatorClient*.cs). The host hands it each
// text frame the coordinator sent (Received), the player's acts, the relays' round trips; it hands back what to do
// (Effects: a text frame to send, relays to measure, a race to start, words for the player) and keeps what the screens
// show.
// Custom lobbies (QuickPlaySession.Custom.cs, whole): the browser's list (Browse, LobbyList), a lobby made or joined
// with the racer (CreateLobby, JoinCustomLobby), the host's requests (SetLobbyRules, Kick, ChooseTeam, StartLobbyRace),
// LeaveLobby back to the browser, why the player is out (LeftReason) and the last refusal (LobbyRefusal).
// One link for all the Online pages, where the launcher makes a visit per page (a Quick Play visit for Play, a custom
// visit, QuickPlaySession.Custom, for Custom lobbies): the menus' link (SessionConfig.idle) welcomes as a custom visit
// does (no queue, the browser's list asked for when it shows) and takes Quick Play's acts too (EnterQueue, JoinLobby by
// id). What differs from a custom visit: the status in no lobby is SessionConfig.idleText (the native program's
// "Online"; a custom visit's is "Custom lobbies"), and Leave (out of a Quick Play lobby or the queue) keeps the link.
// Nothing is lost: a custom visit is this session with idleText "Custom lobbies" (the recorded custom scenarios run it
// so, tests/make_sessions.py), and a Quick Play visit is this session with EnterQueue at the welcome.
// The stat pack's check of its values (StatPack.FromWire) is the host's: SessionConfig.packJudge (the native program
// hands it the game core's own reader of a match start's pack, files_stats.cpp PackOfStatsText).
// Not here yet (M4/M5): renames, the chat's refusal labels, rejoining after a crash's restart, the host's own mode
// and stats files (HostPack is kept for when a file can be chosen).
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "lobby_checks.h"

namespace fzgx::net
{
// A machine's look in the player's garage (Launcher.Core MachineLook).
struct MachineLook
{
  int machine = 0;
  std::optional<int> stockColor = 0;
  std::optional<lobby::Rgb> color;
  int setting = 100;
};

// The player's racer (Launcher.Core RacerProfile): the machine they race, its looks, a garage-built machine.
struct Racer
{
  std::string name = "RACER";
  int machine = 5;   // none chosen: Wild Goose (app_core.cpp DEFAULT_MACHINE; the launcher's RacerProfile.Default has 0)
  lobby::Rgb color{232, 67, 46, 0, 0};
  int setting = 100;
  std::optional<int> stockColor = 0;
  std::vector<MachineLook> looks;
  std::optional<lobby::CustomMachine> custom;
  std::optional<lobby::BoostTrail> trail;
  std::optional<std::string> emblem;     // the player's emblem (Online.Protocol Emblems), sent with the machine
  // the machine's four emblems (Online.Protocol EmblemSlot: placements and the pictures' names), sent with the machine
  std::optional<std::vector<lobby::EmblemSlot>> emblems;

  MachineLook LookOf(int m) const;
  Racer WithMachine(int m) const;
};

struct SessionConfig
{
  std::string server;                     // the coordinator as it is named ("wss://host/ws"), for the log's words
  std::string serverHost;                 // the coordinator's host: a relay that names none is on it
  Racer racer;
  std::optional<std::string> build;       // Hello.Build: the game's parts' hashes
  bool debug = false;                     // a test setting that reaches a race is on
  std::optional<std::string> key;         // the player's secret (PlayerTags.IsKey checked by the host)
  std::optional<std::string> line;        // the release line ("0.7")
  int modesApi = 0;                       // ModeWords.Api
  // The menus' link (the native program's Online pages): no queue at the welcome, as the launcher's visit to the
  // custom lobbies (QuickPlaySession.Custom) is none; the player then queues (EnterQueue: ANY LOBBY) or names a Quick
  // Play lobby (JoinLobby: QuickPlaySession.ToLobby's JoinLobbyAsync), and leaves it with the link kept.
  bool idle = false;
  // StatPack.FromWire's judgement of a pack the server sends (a match start's setup.stats, the served pack): why it is
  // not taken, as words for the player; nothing: taken. None set: every pack is taken (the game's own reader judges it
  // again when the race starts).
  std::function<std::optional<std::string>(const lobby::StatPackWire&)> packJudge;
  // the status's words in no lobby on the menus' link (QuickPlaySession.CustomLobbiesText for a custom visit)
  std::string idleText = "Online";
  // The hello asks for the players' list (Hello.Players: the PLAYERS tab). The launcher's 0.6.5 hello does not, and
  // its ServerMessages drops the list; this session checks it with CheckedPlayers (lobby_checks.h), its own rule.
  bool playersList = false;
  // The hello says the game takes a race of its player's back after its program ended during it (Hello.Rejoins, the
  // native program's: the launcher's 0.6.5 hello does not). A server that knows the player's key from a seat of a race
  // still running then sends that match start again marked rejoin, as an offer (RejoinOffered), and puts them back in
  // its lobby when they enter Quick Play, where the offer is the lobby's RACE LEFT / REJOIN (CanRejoin).
  bool rejoins = false;
  // The hello says the game races a mode's rolling start on the racing lines when a race's set-up says so
  // (Hello.RollingLines, RaceSetup.RollingLines): the server writes that word only when every racer's hello said this,
  // and gives a race with it to no spectator or rejoiner whose hello did not. The program's own (net_lobby.cpp).
  bool rollingLines = false;
  // The player's avatar (Hello.Avatar; net/README.md "The lobby screens' last facts"): a picture's name, 64 lowercase
  // hex (the host checks it); none: no avatar. Changed while connected: SetAvatar.
  std::optional<std::string> avatar;
  // Piconet TV (app/app_tv.h; the protocol's Hello.Broadcast): the server's broadcaster key. The link asks for a
  // broadcaster seat, not a player's place: no queue at the welcome, the server's BroadcastSeat names the Quick Play
  // lobby the seat is with (its lobby states, votes, draw, choice and live race follow), and each of that lobby's races
  // is a spectator's start (WatchStart) taken at once, watched by the game with the camera director. A secret: never
  // logged, never in a state the host writes out.
  std::optional<std::string> broadcast;
};

// A player of the server's list, as the PLAYERS tab keeps them (Online.Protocol ListedPlayer, checked).
struct Listed
{
  std::string name, tag, status, lobby;
};

// What the session asks of its host, in order.
struct Effect
{
  enum class Kind
  {
    Send,             // text: a JSON text frame for the coordinator
    Close,            // text: why (a message too long); the host closes the connection
    MeasureRelays,    // matchId, relays (hosts resolved), timeoutMs: ping each, answer with Measured
    StartRace,        // start (checked, its JSON in text), relayHost, spectate, rejoin (back into a race it left)
    SentHome,         // text: the server took the player out of Quick Play
    Dropped,          // text: the connection ended without the player's doing
    Desynced,         // text: the game went out of sync, stop it
    Requeued,         // text: the player is out of this match, in the lobby (RequeuedText of the server's reason); the
                      // native host's own (the C# says it only as the status, which the next lobby state replaced)
    MachineChosen,    // machine: keep it as the racer's machine
    Refused,          // text: a match start not acted on (for the log)
    NewerBuildHinted, // the server's answer may mean a newer program is out
    Notice,           // text, level, id: a server notice (a chat line too)
    NoticesReplayed,  // machine: how many of the last hour's notices came again (Notices())
    PackRefused,      // text: a match start's stat pack is not taken (the status's words: kStatPackNotTaken + why); no
                      // game is started and the server is told the race is over for this player
  };
  Kind kind;
  std::string text;
  std::string matchId;
  std::vector<lobby::RelayEndpoint> relays;
  int timeoutMs = 0;
  std::optional<lobby::MatchStart> start;
  std::string relayHost;
  bool spectate = false, rejoin = false;
  int machine = 0;
  std::string level, id;
};

struct CourseVoteState
{
  lobby::CourseVote vote;
  std::int64_t endsMs = 0;
  std::optional<int> mine;
  std::optional<lobby::CourseVotes> standing;
};

struct MachineChoiceState
{
  lobby::ChooseMachine choose;
  std::int64_t endsMs = 0;
  MachineLook start;
  std::optional<MachineLook> mine;
};

struct RacedMachine
{
  int machine = 0;
  std::optional<lobby::CustomMachine> custom;
};

struct Race
{
  lobby::MatchStart start;
  bool spectate = false, rejoin = false;
};

class LobbySession
{
public:
  explicit LobbySession(SessionConfig config);

  // the transport is open: the hello goes
  void Connect();
  // one text frame from the coordinator; nowMs: the host's clock (countdowns, vote ends)
  void Received(std::string_view text, std::int64_t nowMs);
  // the answer to a MeasureRelays effect (every relay, null for one that did not answer)
  void Measured(const std::string& matchId, std::vector<lobby::RelayRtt> results, std::int64_t nowMs);
  // the connection ended (reason: the transport's words; kStopped: the host ended it)
  void Closed(std::string_view reason);
  static constexpr std::string_view kStopped = "stopped";

  // the player
  void VoteStart(bool yes);
  void VoteCpuFill(bool yes);
  void VoteCourse(int option);
  void ChooseMachine(int machine);
  void Chat(std::string_view text, bool lobby = true);
  void Watch(bool yes);
  // Watching one race only (QuickPlaySession.Rejoin.cs `_watchingOnlyMatch`): the player watches the lobby's race as any
  // watcher (the server's WatchStart) and races again from the lobby's next race (LeftRaceBehind: Watch(false) once the
  // lobby's race is another). WatchLeftRace: the race the player's game left for good (WatchLeftRaceAsync, a mode
  // without rejoin). WatchRunningRace: the race the lobby runs while the player is in it and not racing (joined during
  // it, or requeued out of it), the native program's own (the owner: joiners during a race watch, then race next).
  // False: nothing to watch (no spectators, no running race, the player races, or watches already).
  bool CanWatch() const { return spectators_ && lobby_.has_value(); }
  bool CanWatchLeftRace() const;
  bool WatchLeftRace();
  bool WatchRunningRace();
  // ONE condition for SPECTATE (render1-vk166, flow-map.md): the column's offer (net_lobby.cpp can_watch) and the ask
  // (WatchRunningRace) both read it, so a row offered always watches (the race the player's game ran before and let go
  // included: no "the race this game ran" guard beside it)
  bool CanWatchRunningRace() const;
  bool WatchThisRace();   // (SPECTATE over the lobby's picture: the seat the view has, the race watched alone)
  // the player stopped watching the lobby's running race (net_lobby.cpp MO_ACT_WATCH_RACE): the server told, so a later
  // ask watches again (WatchRunningRace refuses while watching_)
  void StopWatching();
  const std::optional<std::string>& WatchingOnly() const { return watchingOnly_; }
  // The Quick Play page's live card (the server's PreviewRace / PreviewStart, a welcome with `previews`): a player in no
  // lobby asks for a lobby's race (yes) or stops; the start the server sends is held per lobby (its text as a match
  // start's Encode, its relay host), never started by the session (the program's live lobby view plays it). A refusal
  // answering an ask (no_such_lobby, no_spectators, rate_limited, in_lobby, stat_pack_refused) is held, never shown.
  struct PreviewHeld
  {
    std::string lobbyId, matchId, text, relayHost;
    lobby::MatchStart start;   // (as it came: the lobby's picture takes it at a JOIN, its seats' emblems: render1-vk152)
  };
  bool Previews() const { return previews_ && connected_; }
  void Preview(const std::string& lobbyId, bool yes);
  const std::optional<PreviewHeld>& PreviewStartHeld() const { return preview_; }
  // (render1-vk169, flow-map.md finding 5: the reverse of JOIN's hand-over) the player left a lobby whose race the
  // program's view runs: that race's start is held here as a preview's (the card shows that race from outside, a JOIN
  // takes it again as the lobby's picture: one race, never asked of the server again while it runs). Nothing is sent
  void HoldPreview(PreviewHeld held) { preview_ = std::move(held); }
  const std::string& PreviewRefusal() const { return previewRefused_; }
  void Leave();
  // the menus' link (SessionConfig.idle): into Quick Play's queue (the welcome's EnterQuickPlay), or into the Quick
  // Play lobby of that id (JoinLobby with the racer as the queue's: RacerToSend); false before the welcome
  bool EnterQueue();
  bool JoinLobby(const std::string& lobbyId);
  // custom lobbies (QuickPlaySession.Custom.cs): the browser shows (the list and its changes come) or no longer does;
  // a lobby of the player's as its host (a password when not empty); a lobby of the list joined (its password for a
  // locked one); the host's change (name: none the same; password: none the same; clearPassword: none); the host
  // removes a member; a team (none: the race gives one) of the player or (the host's) another; the host's start; out
  // of the custom lobby, back to the browser (the link stays). false before the welcome.
  bool Browse(bool on);
  bool CreateLobby(const std::string& name, const lobby::LobbyRules& rules, const std::string& password);
  bool JoinCustomLobby(const std::string& lobbyId, const std::string& password);
  bool SetLobbyRules(const std::optional<std::string>& name, const lobby::LobbyRules& rules, const std::string& password,
                     bool clearPassword);
  bool Kick(const std::string& playerId);
  bool ChooseTeam(std::optional<int> team, const std::optional<std::string>& playerId = std::nullopt);
  bool StartLobbyRace();
  bool LeaveLobby();
  // the custom lobbies the server lists (while Browsing), its Quick Play rules whole (what a lobby's rules are compared
  // with; none until a list names them) and its official modes (in its order)
  const std::vector<lobby::LobbySummary>& Lobbies() const { return lobbies_; }
  // (render1-vk173) the lobbies the server has said are gone (a close told to its member, a join refused no_such_lobby):
  // gone from every list at once, until a fresh status no longer lists them (StatusListed, the status's lobby ids)
  bool Gone(const std::string& lobbyId) const;
  void StatusListed(const std::vector<std::string>& listed);
  const std::optional<lobby::LobbyRules>& QuickPlayRules() const { return quickPlayRules_; }
  const std::vector<lobby::LobbyMode>& OfficialModes() const { return officialModes_; }
  bool Browsing() const { return browsing_; }
  bool HasList() const { return listed_; }  // a lobby list came
  // why the player is out of the last custom lobby when it was not their doing ("kicked", "closed"); the last refusal
  // of a custom lobby's request (CustomLobbyRefusals' codes). Both cleared by a create or a join.
  const std::optional<std::string>& LeftReason() const { return leftReason_; }
  const std::optional<lobby::ErrorMessage>& LobbyRefusal() const { return lobbyRefusal_; }
  std::string CustomName() const { return lobby_ && lobby_->custom && lobby_->name ? *lobby_->name : ""; }
  bool CustomLocked() const { return lobby_ && lobby_->custom && lobby_->locked; }
  bool InCustomLobby() const { return lobby_ && lobby_->custom; }
  bool IsHost() const { return lobby_ && lobby_->custom && lobby_->hostId && playerId_ && *lobby_->hostId == *playerId_; }
  // the host's own stat pack file sent last with a lobby's rules (its pack's name, the file's text); none: none sent
  struct HostPackFile
  {
    std::string name, text;
  };
  const std::optional<HostPackFile>& HostPack() const { return hostPack_; }
  static bool IsLobbyRefusal(const std::string& code);   // QuickPlaySession.CustomLobbyRefusals
  // the machine-setting range the lobby races: a custom lobby's (its mode's, else its rules'), else the server's
  std::optional<lobby::SettingRange> MachineSetting() const;
  // asked for a lobby (EnterQueue or JoinLobby) and in none yet; the refusal of the lobby named (its code), if any
  bool Joining() const { return joining_; }
  const std::optional<std::string>& JoinRefused() const { return joinRefused_; }
  int JoinRefusals() const { return joinRefusals_; }   // (the refusals JoinRefused took on this link, counted)
  // the chat's last refusal by the server's filter (its ErrorMessage: ChatRefusal's codes, "bad_text", "muted"), and
  // how many came
  const std::optional<lobby::ErrorMessage>& ChatRefusal() const { return chatRefusal_; }
  int ChatRefusals() const { return chatRefusals_; }
  // the players' list (SessionConfig.playersList), by id; HasPlayersList once the server sent it
  const std::map<std::string, Listed>& Players() const { return players_; }
  bool HasPlayersList() const { return hasPlayers_; }
  void Report(const lobby::RaceSnapshot& snapshot);   // the game's race, a few times a second
  void RaceOver(bool rejoinable = false);              // the game is done with the race (rejoinable: it crashed)
  // QuickPlaySession.CanRejoin: the race the player's game left while it ran (RaceOver rejoinable) is the lobby's
  // running race still, not over, and no race of theirs runs: Rejoin starts the game on it again
  bool CanRejoin() const;
  bool Rejoin();
  // A race of the player's that this program did not race (its program before this one ended during it): the server's
  // match start marked rejoin (SessionConfig.rejoins), held as the race to rejoin, never started by itself. True while
  // it stands and no race of this program's runs: the player's way back is Quick Play (EnterQueue), which the server
  // answers with the race's lobby, where CanRejoin offers it.
  bool RejoinOffered() const { return offered_ && rejoinable_ && !race_; }
  // The offer is for the race this program watches (OnRejoinOffer): the watching game is to be stopped, so that the
  // player can take their seat back (CanRejoin once it is)
  bool RejoinWhileWatching() const
  {
    return offered_ && rejoinable_ && race_ && race_->spectate && race_->start.matchId == rejoinable_->start.matchId;
  }
  void Stop();                                         // the player leaves for good (no Dropped)
  void SetRacer(Racer racer) { racer_ = std::move(racer); }
  const Racer& RacerNow() const { return racer_; }   // the Garage changed the racer (a visit in the lobby)

  std::vector<Effect> TakeEffects();

  // what is shown
  std::string Status() const { return lobby_ && !statusIsNews_ && statPackProblem_ ? *statPackProblem_ : status_; }
  const std::optional<std::string>& PlayerId() const { return playerId_; }
  bool EmblemReports() const { return emblemReports_; }   // the welcome said the server takes EmblemReport
  bool Avatars() const { return avatars_ && connected_; }   // the welcome said the server takes the `avatar` message
  // the player's avatar from now on (none: no avatar): the next hello's, and told to a welcomed server that takes it
  // (the `avatar` message: SetAvatar); the same again sends nothing. true when it was sent now
  bool SetAvatar(const std::optional<std::string>& avatar);
  // the relays connected to the coordinator, by id, with where a game measures them (LobbyList.Relays: the last list
  // that named them; checked as a match's MeasureRelays are), for the Quick Play page's per-lobby ping
  const std::vector<lobby::RelayEndpoint>& Relays() const { return relays_; }
  const std::optional<std::string>& Tag() const { return tag_; }
  const std::optional<std::string>& ServerName() const { return serverName_; }
  const std::optional<lobby::ServerRules>& Rules() const { return rules_; }
  const std::optional<lobby::LobbyState>& Lobby() const { return lobby_; }
  // the lobby states taken so far (each LobbyState counts): what the server's counts came after (net_lobby.cpp's READY
  // pips: a start vote sent before the next one is counted in it)
  std::uint64_t LobbyStates() const { return lobbyStates_; }
  const std::optional<lobby::LiveRace>& Live() const { return live_; }
  const std::optional<CourseVoteState>& CourseVote() const { return courseVote_; }
  const std::optional<lobby::CourseChosen>& CourseChosen() const { return courseChosen_; }
  const std::optional<MachineChoiceState>& Choice() const { return choice_; }
  const std::optional<Race>& CurrentRace() const { return race_; }
  const std::optional<Race>& RejoinableRace() const { return rejoinable_; }
  const std::optional<Race>& LeftForGood() const { return leftForGood_; }
  const std::optional<RacedMachine>& Sent() const { return sent_; }   // the machine the server was last told
  const std::optional<lobby::ErrorMessage>& LastError() const { return lastError_; }
  const std::vector<lobby::ChatMessage>& ChatLines() const { return chat_; }
  const std::vector<lobby::RecentNotice>& Notices() const { return replayed_; }
  const std::map<std::string, int>& Pings() const { return pings_; }
  std::optional<std::int64_t> StartsAtMs() const { return startsAtMs_; }
  std::optional<int> Machine() const { return machine_; }
  bool Watching() const { return watching_; }
  // Piconet TV (SessionConfig.broadcast): the seat's lobby as the server named it last (none: it waits), the players
  // online it said, whether the server gave the seat (a welcome taken), and where the broadcast is shown (the welcome's
  // channel, "twitch.tv/NAME"; none: the server names none)
  bool Broadcasting() const { return config_.broadcast.has_value(); }
  bool Seated() const { return seated_; }
  const std::optional<std::string>& SeatLobby() const { return seatLobby_; }
  int PlayersOnline() const { return playersOnline_; }
  const std::optional<std::string>& Channel() const { return channel_; }
  bool ChoiceOpen() const { return choice_ && !(lobby_ && lobby_->waiting); }
  int StartsRefused() const { return startsRefused_; }

  static constexpr int kChatKept = 200;
  static constexpr const char* kStatPackNotTaken = "Stat pack not taken \xC2\xB7 ";   // QuickPlaySession.StatPackNotTaken
  // the texts the player reads (QuickPlaySession's)
  static std::string LobbyText(const lobby::LobbyState& l, const std::optional<std::string>& playerId);
  static std::string RequeuedText(const std::string& reason);
  static std::string RemovedText(const std::string& reason, const std::optional<std::string>& message);
  static std::string DroppedText(const std::optional<lobby::ErrorMessage>& lastWord);
  static int QueueMachine(int machine, const std::optional<lobby::ServerRules>& rules);
  static int DefaultChoice(int racerMachine, std::optional<int> sessionMachine, const std::vector<std::int32_t>& allowed);
  static bool NewerBuildHint(const lobby::ServerMessage& m);

private:
  void Send(std::string text);
  void Set(std::string status, bool news = false) { status_ = std::move(status), statusIsNews_ = news; }
  void Take(const lobby::ServerMessage& m, std::int64_t nowMs);   // the session's step for one checked message
  void OnWelcome(const lobby::Welcome& w);
  void OnLobbyState(const lobby::LobbyState& l, std::int64_t nowMs);
  void OnChooseMachine(const lobby::ChooseMachine& c, std::int64_t nowMs);
  void OnChat(const lobby::ChatMessage& c);
  void OnMatchStart(const lobby::MatchStart& s);
  void OnRejoinOffer(const lobby::MatchStart& s);
  void StartRace(const lobby::MatchStart& s, bool spectate);
  void ClearMatch() { courseVote_.reset(), courseChosen_.reset(), choice_.reset(); }
  std::optional<std::string> SeatPack() const;
  std::string RelayHost(const lobby::RelayEndpoint& r) const { return r.host.empty() ? config_.serverHost : r.host; }

  SessionConfig config_;
  Racer racer_;
  std::vector<Effect> effects_;
  std::string status_ = "Not connected";
  bool statusIsNews_ = false, leaving_ = false, renames_ = false, spectators_ = false, watching_ = false, connected_ = false;
  bool emblemReports_ = false, previews_ = false, previewAsked_ = false, avatars_ = false;
  std::vector<lobby::RelayEndpoint> relays_;
  std::string previewLobby_, previewRefused_;
  std::optional<PreviewHeld> preview_;
  std::optional<std::string> statPackProblem_, playerId_, tag_, serverName_;
  std::optional<lobby::ServerRules> rules_;
  std::optional<lobby::LobbyState> lobby_;
  std::uint64_t lobbyStates_ = 0;
  std::optional<lobby::LiveRace> live_;
  std::optional<CourseVoteState> courseVote_;
  std::optional<lobby::CourseChosen> courseChosen_;
  std::optional<MachineChoiceState> choice_;
  std::optional<Race> race_, rejoinable_, leftForGood_;
  std::optional<std::string> watchingOnly_;
  bool seated_ = false;                       // (Piconet TV: the seat given, BroadcastSeat came)
  std::optional<std::string> seatLobby_;      // (... the lobby it is with)
  std::optional<std::string> channel_;        // (the welcome's broadcast)
  int playersOnline_ = 0;
  std::optional<lobby::ErrorMessage> lastError_, lastWord_;
  std::optional<lobby::StatPackValues> served_;
  std::optional<RacedMachine> sent_;
  std::optional<int> machine_;
  std::optional<std::int64_t> startsAtMs_;
  std::optional<std::pair<std::string, lobby::RaceSnapshot>> lastSeen_;
  std::vector<lobby::ChatMessage> chat_;
  std::vector<std::string> noticeIds_;
  std::vector<lobby::RecentNotice> replayed_;
  std::map<std::string, int> pings_;
  int startsRefused_ = 0;
  bool joining_ = false, hasPlayers_ = false, offered_ = false;
  std::optional<std::string> joinRefused_;
  int joinRefusals_ = 0;
  std::string joinAsked_;            // (the lobby JoinLobby named: "" the queue)
  std::vector<std::string> gone_;    // (Gone)
  void LobbyGone(const std::string& lobbyId);
  std::optional<lobby::ErrorMessage> chatRefusal_;
  int chatRefusals_ = 0;
  std::map<std::string, Listed> players_;
  void Queue(const lobby::Welcome* w);   // the welcome's EnterQuickPlay
  struct ToSend
  {
    int machine = 0;
    lobby::Rgb color;
    std::optional<int> setting, stockColor;
    std::optional<lobby::CustomMachine> custom;
    std::optional<lobby::BoostTrail> trail;
    std::optional<std::string> emblem;
    std::optional<std::vector<lobby::EmblemSlot>> emblems;
  };
  ToSend RacerToSend();   // QuickPlaySession.RacerToSend
  void Requested() { leftReason_.reset(), lobbyRefusal_.reset(); }
  void RulesSent(const lobby::LobbyRules& rules);
  bool browsing_ = false, listed_ = false;
  std::vector<lobby::LobbySummary> lobbies_;
  std::optional<lobby::LobbyRules> quickPlayRules_;
  std::vector<lobby::LobbyMode> officialModes_;
  std::optional<std::string> leftReason_;
  std::optional<lobby::ErrorMessage> lobbyRefusal_;
  std::optional<HostPackFile> hostPack_;
  void TakePlayers(const lobby::ServerMessage& m);
  // CoordinatorClient's measurement: the match measured, and what came meanwhile (in its order)
  std::optional<std::string> measuring_;
  std::vector<std::string> held_;
};
}  // namespace fzgx::net
