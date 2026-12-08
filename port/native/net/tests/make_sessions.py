# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# Writes port/native/net/tests/sessions.script (the scripted sessions both sides run); kept beside the script as
# make_sessions.py, so the script can be made again and grown.
import json, sys

out = []
def L(*f): out.append("\t".join(str(x) for x in f))
def J(o): return json.dumps(o, separators=(",", ":"), ensure_ascii=False)
def recv(o): L("recv", J(o))
def act(verb, arg=None): L("act", verb) if arg is None else L("act", verb, arg)
def comment(t): out.append("# " + t)

KEY = "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8"   # a made-up secret: the bytes 0 to 31, in PlayerTags' spelling
BUILD = "aaaaaaaa11111111/bbbbbbbb22222222/cccccccc33333333"
T = "2026-11-14T12:00:00+00:00"

def rgb(r, g, b): return {"r": r, "g": g, "b": b}
def player(pid, name, machine, **kw):
    p = {"id": pid, "name": name, "machine": machine, "color": rgb(10, 20, 30)}
    p.update(kw)
    return p
def rules(allowed, low=0, high=100, laps=3):
    return {"laps": laps, "racers": 30, "cpuFill": "vote", "courseSelect": "vote", "fixedCourse": None,
            "allowedMachines": allowed, "machineSetting": {"low": low, "high": high},
            "race": {}, "latencyLimitMs": 250}
def welcome(**kw):
    w = {"type": "welcome", "playerId": "p1", "serverName": "Den", "version": 3}
    w.update(kw)
    return w
def lobby(players, stage="forming", lobby_id="l1", **kw):
    l = {"type": "lobby", "lobbyId": lobby_id, "players": players, "capacity": 30, "votingMinimum": 2,
         "votingOpen": True, "startVotes": 0, "cpuFillVotes": 0, "stage": stage}
    l.update(kw)
    return l
def seats(*ms):
    return [{"seat": i, "playerId": pid, "name": name, "machine": m} for i, (pid, name, m) in enumerate(ms)]
def setup(*ms):
    return {"course": 1, "laps": 3, "seats": seats(*ms), "shuffleSeed": 7, "cpuSeed": 9}
def relay(host="relay.test"): return {"id": "fra", "host": host, "port": 47811}
def match_start(mid, *ms, **kw):
    s = {"type": "matchStart", "matchId": mid, "relay": relay(), "token": "t-" + mid, "seat": 0, "setup": setup(*ms)}
    s.update(kw)
    return s
def race(mid, *ms, over=False):
    return {"matchId": mid, "course": 1, "laps": 3, "seats": seats(*ms), "started": T, "over": over}
def chat(channel, from_id, name, text, **kw):
    c = {"type": "chat", "channel": channel, "fromId": from_id, "fromName": name, "text": text, "time": T}
    c.update(kw)
    return c
SNAP = {"frame": 600, "localSeat": 0, "racers": [{"seat": 0, "rank": 1, "lap": 2, "lapMs": 10500, "totalMs": 70250,
        "bestLapMs": 60125, "speed": 1012.5, "energy": 87.25, "maxEnergy": 100, "kos": 1, "topSpeed": 1300.75,
        "state": "racing", "x": 1.5, "y": -2, "z": 300.125, "distance": 4000.5, "place": 1}]}
ANA, BEA = ("p1", "ANA", 6), ("p2", "BEA", 3)

comment("The scripted sessions: what the launcher's C# does with each (record/, Record sessions) is what the C++")
comment("port must do (test_session). Lines: scenario NAME | racer NAME MACHINE R,G,B SETTING STOCK|- |")
comment("look MACHINE STOCK|- R,G,B|- SETTING | custom BODY,COCKPIT,BOOSTER,PILOT COLORS(hex,...)|- | nocustom |")
comment("config BUILD|- DEBUG KEY|- | connect | recv JSON | measured MATCH ID:MS|ID:-,... | close REASON | act VERB [ARG]")
comment("Written by make_sessions.py.")

# 1 -------------------------------------------------------------------------------------------------------------
L("scenario", "quickplay-whole")
comment("connect, hello, welcome, the lobby, the votes, the course, the machine, the relays, the race, its end, chat")
L("racer", "ANA", 6, "232,67,46", 100, 0)
L("config", BUILD, 0, KEY)
L("connect")
recv(welcome(rules=rules([0, 3, 6, 9, 12]), tag="AB23", spectators=True))
recv(lobby([player("p1", "ANA", 6), player("p2", "BEA", 3)], startsInMs=5000))
recv({"type": "pings", "lobbyId": "l1", "pings": [{"id": "p2", "ms": 40}, {"id": "p1", "ms": 20}, {"id": "p2", "ms": 45}]})
recv({"type": "pings", "lobbyId": "other", "pings": [{"id": "p9", "ms": 1}]})
act("voteStart", 1)
act("voteCpuFill", 0)
recv({"type": "courseVote", "matchId": "m1", "options": [1, 2, 3], "durationMs": 15000})
act("voteCourse", 1)
act("voteCourse", 7)
recv({"type": "courseVotes", "matchId": "m1", "votes": [0, 2, 0], "voted": ["p1", "p2"]})
recv({"type": "courseVotes", "matchId": "m1", "votes": [1, 1], "voted": ["p1"]})
recv({"type": "courseChosen", "matchId": "m1", "options": [1, 2, 3], "votes": [0, 2, 0], "winner": 1, "course": 2})
recv({"type": "chooseMachine", "matchId": "m1", "course": 2, "machines": [6, 9, 12], "durationMs": 10000})
act("choose", 12)
act("choose", 40)
recv(lobby([player("p1", "ANA", 12, chosen=True), player("p2", "BEA", 3)], stage="choosing"))
recv({"type": "ping", "id": 77})
recv({"type": "measureRelays", "matchId": "m1", "relays": [relay("relay.test"), {"id": "iad", "host": "", "port": 47812}], "timeoutMs": 1500})
recv(lobby([player("p1", "ANA", 12, chosen=True), player("p2", "BEA", 3, chosen=True)], stage="choosing", waiting="relay"))
recv({"type": "ping", "id": 78})
L("measured", "other", "fra:1")
L("measured", "m1", "fra:12.5,iad:-")
recv(lobby([player("p1", "ANA", 12, chosen=True), player("p2", "BEA", 3, chosen=True)], stage="starting"))
recv(match_start("m1", ("p1", "ANA", 12), BEA, reportLive=True))
act("report", J(SNAP))
recv(lobby([player("p1", "ANA", 12, racing=True), player("p2", "BEA", 3, racing=True)], stage="racing", race=race("m1", ("p1", "ANA", 12), BEA)))
recv({"type": "liveRace", "matchId": "m1", "snapshot": SNAP})
act("raceOver", 0)
recv(lobby([player("p1", "ANA", 12), player("p2", "BEA", 3)]))
act("chat", "gg")
act("chatGlobal", "hello all")
recv(chat("lobby", "p1", "ANA", "gg"))
recv(chat("lobby", "p2", "BEA", "‮gg\u0007 wp"))
recv(chat("global", "server", "SERVER", "WARNING: restart in 5 minutes", level="warning", noticeId="n1"))
recv(chat("global", "server", "SERVER", "WARNING: restart in 5 minutes", level="warning", noticeId="n1"))
recv(chat("global", "server", "SERVER", "plain words", level="doom"))
recv({"type": "recentNotices", "notices": [{"id": "r1", "level": "urgent", "text": "earlier", "time": T}]})
recv({"type": "recentNotices", "notices": []})
recv({"type": "tag", "tag": "ZZ99"})
recv({"type": "tag", "tag": "bad!"})
recv({"type": "rules", "rules": rules([1, 2], laps=5)})
recv({"type": "statPack", "pack": {"name": "p", "fingerprint": "x"}})
act("leave")
recv({"type": "leftLobby", "lobbyId": "l1"})
act("stop")

# 2 -------------------------------------------------------------------------------------------------------------
L("scenario", "queue-nearest-machine")
comment("the racer's machine is not allowed: the nearest allowed one (the lower of two as near), its look, the range")
L("racer", "BO", 6, "1,2,3", 100, "-")
L("look", 3, "-", "200,100,50", 90)
L("config", "-", 1, "-")
L("connect")
recv(welcome(rules=rules([9, 3, 30], low=40, high=60)))
recv(lobby([player("p1", "BO", 3)]))
recv({"type": "chooseMachine", "matchId": "m2", "course": 4, "machines": [3, 9], "durationMs": 10000})
act("choose", 9)
recv({"type": "chooseMachine", "matchId": "m3", "course": 4, "machines": [30], "durationMs": 10000})
act("choose", 30)
L("close", "closed")
act("chat", "after the end")

# 3 -------------------------------------------------------------------------------------------------------------
L("scenario", "garage-visit")
comment("a custom machine, changed in the Garage while in the lobby: the machine choice tells the server unasked")
L("racer", "CY", 6, "5,5,5", 100, 0)
L("custom", "3,30,60,40", "FF000001,00FF0001")
L("config", BUILD, 0, KEY)
L("connect")
recv(welcome(rules=rules([])))
recv(lobby([player("p1", "CY", 6)]))
recv({"type": "chooseMachine", "matchId": "m1", "course": 1, "machines": [6, 9], "durationMs": 10000})
L("racer", "CY", 9, "5,5,5", 80, 2)
L("custom", "3,30,60,40", "FF000001,00FF0001")
recv(lobby([player("p1", "CY", 6)]))
recv({"type": "chooseMachine", "matchId": "m2", "course": 1, "machines": [6, 9], "durationMs": 10000})
recv({"type": "chooseMachine", "matchId": "m3", "course": 1, "machines": [6, 9], "durationMs": 10000, "customsOff": True})
recv({"type": "chooseMachine", "matchId": "m4", "course": 1, "machines": [1, 2], "durationMs": 10000, "modeSets": True})
act("choose", 2)
L("nocustom")
recv({"type": "chooseMachine", "matchId": "m5", "course": 1, "machines": [9], "durationMs": 10000})

# 4 -------------------------------------------------------------------------------------------------------------
L("scenario", "refusals")
comment("match starts not acted on, errors, a requeue, and Quick Play ended")
L("racer", "DA", 0, "9,9,9", 100, 0)
L("config", BUILD, 0, KEY)
L("connect")
recv({"type": "error", "code": "bad_name", "message": "names are letters and digits"})
recv(welcome())
recv(match_start("m1", ("p1", "DA", 0)))
recv(match_start("m2", ("p1", "DA", 0)))
recv(lobby([player("p1", "DA", 0)]))
recv({"type": "error", "code": "chat_too_fast", "message": "slow down", "seconds": 3})
recv({"type": "error", "code": "rename_too_soon", "message": "later"})
recv({"type": "error", "code": "bad_name", "message": "not that name"})
recv({"type": "error", "code": "machine_not_allowed", "message": "That machine is not allowed here"})
recv(lobby([player("p1", "DA", 0)], startsInMs=3000))
recv({"type": "courseVote", "matchId": "m3", "options": [1, 2], "durationMs": 8000})
recv({"type": "requeued", "matchId": "m3", "reason": "latency"})
recv({"type": "requeued", "matchId": "m3", "reason": "no_relay"})
recv({"type": "requeued", "matchId": "m3", "reason": "something_new"})
recv(match_start("m4", ("p1", "DA", 0)))
recv(match_start("m5", ("p1", "DA", 0)))
recv({"type": "error", "code": "bad_version", "message": "update the launcher"})
recv({"type": "quickPlayEnded", "matchId": "", "reason": "retired", "message": "A new build is out: piconet.live"})
recv({"type": "quickPlayEnded", "matchId": "", "reason": "at_capacity"})
recv({"type": "quickPlayEnded", "matchId": "", "reason": "kicked"})

# 5 -------------------------------------------------------------------------------------------------------------
L("scenario", "rejoin")
comment("a game that crashed: back into its race; a mode with no rejoining: the seat is gone, the server is told")
L("racer", "EL", 6, "9,9,9", 100, 0)
L("config", BUILD, 0, KEY)
L("connect")
recv(welcome(spectators=True))
recv(lobby([player("p1", "EL", 6)]))
recv(match_start("m1", ("p1", "EL", 6)))
recv(lobby([player("p1", "EL", 6, racing=True)], stage="racing", race=race("m1", ("p1", "EL", 6))))
act("raceOver", 1)
act("raceOver", 0)
act("rejoin")
act("report", J(SNAP))
act("raceOver", 1)
recv(lobby([player("p1", "EL", 6, racing=True)], stage="racing", race=race("m1", ("p1", "EL", 6), over=True)))
act("rejoin")
recv(lobby([player("p1", "EL", 6)]))
recv(match_start("m2", ("p1", "EL", 6), noRejoin=True))
recv(lobby([player("p1", "EL", 6, racing=True)], stage="racing", race=race("m2", ("p1", "EL", 6))))
act("raceOver", 1)
act("rejoin")
recv(lobby([player("p1", "EL", 6)], stage="racing", race=race("m3", ("p1", "EL", 6))))
act("rejoin")

# 6 -------------------------------------------------------------------------------------------------------------
L("scenario", "watching")
comment("a spectator seat: watch, the race the server starts for it, the live race, the game closed, race again")
L("racer", "FI", 6, "9,9,9", 100, 0)
L("config", BUILD, 0, KEY)
L("connect")
act("watch", 1)
recv(welcome(spectators=True))
act("watch", 1)
recv(lobby([player("p1", "FI", 6), player("p2", "BEA", 3)]))
act("watch", 1)
act("watch", 1)
recv({"type": "watchStart", "matchId": "m1", "relay": {"id": "fra", "host": "", "port": 47811}, "token": "w", "seat": 1,
      "setup": setup(BEA, ("p1", "FI", 6))})
recv(lobby([player("p1", "FI", 6, watching=True), player("p2", "BEA", 3, racing=True)], stage="racing", race=race("m1", BEA)))
recv({"type": "liveRace", "matchId": "m1", "snapshot": SNAP})
recv({"type": "liveRace", "matchId": "m9", "snapshot": SNAP})
act("report", J(SNAP))
act("raceOver", 0)
act("watch", 0)
recv(lobby([player("p1", "FI", 6), player("p2", "BEA", 3)]))

# 7 -------------------------------------------------------------------------------------------------------------
L("scenario", "desync-and-dropped")
comment("the race desynced; the server's last word; the connection ends")
L("racer", "GU", 6, "9,9,9", 100, 0)
L("config", BUILD, 0, KEY)
L("connect")
recv(welcome())
recv(lobby([player("p1", "GU", 6)]))
recv(match_start("m1", ("p1", "GU", 6)))
recv({"type": "raceDesynced", "matchId": "m1"})
act("raceOver", 0)
recv({"type": "error", "code": "rate_limited", "message": "too many messages; the connection is closed"})
L("close", "closed")
act("voteStart", 1)

# 8 -------------------------------------------------------------------------------------------------------------
L("scenario", "dropped-in-a-race")
comment("the connection lost while racing: the status stays, the drop is said")
L("racer", "HA", 6, "9,9,9", 100, 0)
L("config", BUILD, 0, KEY)
L("connect")
recv(welcome())
recv(lobby([player("p1", "HA", 6)]))
recv(match_start("m1", ("p1", "HA", 6)))
recv({"type": "error", "code": "", "message": ""})
L("close", "The remote party closed the WebSocket connection without completing the close handshake.")
act("raceOver", 0)

# 9 -------------------------------------------------------------------------------------------------------------
L("scenario", "other-builds")
comment("players on other builds, as the lobby says it")
L("racer", "IV", 6, "9,9,9", 100, 0)
L("config", BUILD, 0, KEY)
L("connect")
recv(welcome())
recv(lobby([player("p1", "IV", 6)], otherBuilds=[
    {"build": "aaaaaaaa11111111/bbbbbbbb2222XXXX/cccccccc33333333", "players": 2},
    {"build": "aaaaaaaa11111111/bbbbbbbb2222XXXX/cccccccc33333333", "players": 1},
    {"build": None, "players": 1},
    {"build": "a/b", "players": 3},
    {"build": "x", "players": 1, "line": "0.7"}]))
recv(lobby([player("p1", "IV", 6)], otherBuilds=[{"build": "a/b/c", "players": 1}]))
recv(lobby([player("p1", "IV", 6)], stage="choosing", otherBuilds=[{"build": "a/b/c", "players": 1}]))
recv(lobby([player("p1", "IV", 6)], lobby_id="l2", stage="starting"))

L("scenario", "other-builds-no-build")
L("racer", "JO", 6, "9,9,9", 100, 0)
L("config", "-", 0, "-")
L("connect")
recv(welcome())
recv(lobby([player("p1", "JO", 6)], otherBuilds=[{"build": "a/b/c", "players": 1}, {"build": None, "players": 2147483647}]))

# 10 ------------------------------------------------------------------------------------------------------------
L("scenario", "measurements-in-a-row")
comment("a second measurement held behind the first, and what came after both")
L("racer", "KI", 6, "9,9,9", 100, 0)
L("config", BUILD, 0, KEY)
L("connect")
recv(welcome())
recv({"type": "measureRelays", "matchId": "m1", "relays": [relay()], "timeoutMs": 1000})
recv({"type": "measureRelays", "matchId": "m2", "relays": [relay(""), relay("second.test")], "timeoutMs": 2000})
recv({"type": "nothing we know"})
recv(lobby([player("p1", "KI", 6)]))
recv({"type": "ping", "id": 4000000000})
L("measured", "m1", "fra:30")
recv(lobby([player("p1", "KI", 6), player("p2", "BEA", 3)]))
L("measured", "m2", "fra:31,fra:-")
L("measured", "m2", "fra:1")
L("recv", "{not json")
recv({"type": "measureRelays", "matchId": "m3", "relays": [], "timeoutMs": 1000})
L("measured", "m3", "")

# 11 ------------------------------------------------------------------------------------------------------------
# custom lobbies (QuickPlaySession.Custom.cs): a custom visit; the native's idle link with idleText "Custom lobbies"
QP_RULES = {"values": {"course-select": 0, "racers": 30, "laps": 3, "cpu-fill": 0, "vote-seconds": 15,
                       "choose-seconds": 30, "voting-minimum": 4, "latency-limit": 250}, "statPack": "GX Unleashed"}
COMP = {"hash": "a" * 64, "shareCode": "FZM-COMPET", "name": "Competitive", "api": 2, "badge": "", "about": "Quick Play's race",
        "params": [{"name": "cpu_racers", "label": "CPU racers", "kind": 3, "type": 0, "least": 0, "most": 2, "step": 1,
                    "default": 1, "choices": ["Off", "Vote", "Always"], "unit": "", "rule": "cpu-fill"}], "values": [1]}
KO = {"hash": "b" * 64, "shareCode": "FZM-KNOCKO", "name": "Knockout", "api": 2, "badge": "KNOCKOUT", "about": "cuts"}
def summary(lid, name, host, players, locked=False, stage="forming", rules_=None):
    return {"id": lid, "name": name, "hostName": host, "players": players, "capacity": 30, "locked": locked,
            "rules": rules_ or {"values": {}}, "stage": stage}
def custom_lobby(players, host, name, rules_, lobby_id="c1", **kw):
    return lobby(players, lobby_id=lobby_id, custom=True, hostId=host, name=name, rules=rules_, **kw)
MINE = {"values": {"racers": 8, "machine-setting": 40, "machine-setting-high": 60}, "mode": dict(COMP, values=[2])}
PACKED = {"values": {"racers": 8}, "statPack": "My pack", "packFile": "pack text", "mode": COMP}

L("scenario", "custom-host")
comment("a custom visit as a host: the browser, a refused create, the lobby made, its rules changed, a kick, teams,")
comment("the race started and raced, out of the lobby")
L("visit", "custom")
L("racer", "ANA", 6, "232,67,46", 100, 0)
L("config", BUILD, 0, KEY)
L("connect")
act("browse", 1)
recv(welcome(rules=rules([0, 3, 6, 9, 12], low=10, high=90), tag="AB23"))
recv({"type": "lobbyList", "lobbies": [summary("c7", "Open", "BEA", 2), summary("c8", "Shut", "CY", 5, locked=True, stage="racing")],
      "quickPlay": QP_RULES, "modes": [COMP, KO]})
L("act", "create", "ANA's lobby", J({"values": {"racers": 99}}), "-")
recv({"type": "error", "code": "bad_rules", "message": "Racers must be 1 to 30"})
L("act", "create", "ANA's lobby", J(PACKED), "pw")
recv({"type": "error", "code": "chat_too_fast", "message": "slow down", "seconds": 3})
recv(custom_lobby([player("p1", "ANA", 6)], "p1", "ANA's lobby", MINE, locked=True))
L("act", "setRules", "-", J(dict(MINE, values={"racers": 12, "machine-setting": 40, "machine-setting-high": 60})), "-", 1)
recv({"type": "error", "code": "not_host", "message": "only the host"})
L("act", "setRules", "Renamed", J(MINE), "new", 0)
recv(custom_lobby([player("p1", "ANA", 6), player("p2", "BEA", 3)], "p1", "Renamed", MINE, locked=True))
L("act", "team", 2, "-")
L("act", "team", "-", "p2")
act("kick", "p2")
recv(custom_lobby([player("p1", "ANA", 6)], "p1", "Renamed", MINE, locked=True, noCpuVote=True))
recv({"type": "lobbyList", "lobbies": [summary("c1", "Renamed", "ANA", 1, locked=True)]})
act("startRace")
recv(custom_lobby([player("p1", "ANA", 6)], "p1", "Renamed", MINE, stage="choosing"))
recv({"type": "chooseMachine", "matchId": "m1", "course": 2, "machines": [6, 9], "durationMs": 10000})
act("choose", 9)
recv(match_start("m1", ("p1", "ANA", 9)))
recv(custom_lobby([player("p1", "ANA", 9, racing=True)], "p1", "Renamed", MINE, stage="racing", race=race("m1", ("p1", "ANA", 9))))
act("raceOver", 0)
recv(custom_lobby([player("p1", "ANA", 9)], "p1", "Renamed", MINE))
act("leaveLobby")
recv({"type": "leftLobby", "lobbyId": "c1"})
act("browse", 0)
act("stop")

L("scenario", "custom-joiner")
comment("a custom visit as a joiner: a locked lobby, the wrong password then the right one, the host handed over,")
comment("the lobby closed, joined again and kicked; a list without the server's rules keeps the last")
L("visit", "custom")
L("racer", "BEA", 3, "1,2,3", 80, "-")
L("config", BUILD, 0, KEY)
L("connect")
recv(welcome(rules=rules([3, 6]), playerId="p2"))
L("act", "join", "c1", "-")
act("browse", 1)
recv({"type": "lobbyList", "lobbies": [summary("c1", "Renamed", "ANA", 1, locked=True, rules_=MINE)], "quickPlay": QP_RULES,
      "modes": [COMP]})
L("act", "join", "c1", "wrong")
recv({"type": "error", "code": "bad_lobby_password", "message": "Wrong password"})
L("act", "join", "c1", "new")
recv(custom_lobby([player("p1", "ANA", 6), player("p2", "BEA", 3)], "p1", "Renamed", MINE, locked=True))
recv({"type": "error", "code": "lobby_full", "message": "full"})
recv(custom_lobby([player("p2", "BEA", 3)], "p2", "Renamed", MINE, locked=True))
recv({"type": "leftLobby", "lobbyId": "c1", "reason": "closed"})
recv({"type": "lobbyList", "lobbies": []})
L("act", "join", "c9", "-")
recv(custom_lobby([player("p3", "CY", 1), player("p2", "BEA", 3)], "p3", "Third", {"values": {}}))
recv({"type": "leftLobby", "lobbyId": "c9", "reason": "kicked"})
recv({"type": "error", "code": "no_such_lobby", "message": "gone"})
L("act", "join", "c9", "-")

sys.stdout.write("\n".join(out) + "\n")
