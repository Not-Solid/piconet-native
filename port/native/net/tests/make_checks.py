# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Inputs for the checks' vectors beyond the protocol's own (run.sh record): a whole message of each kind the
coordinator sends, every member filled, then that message with each of its parts changed to what a coordinator should
not send (null, left out, out of range, too long, control characters and the marks that turn the reading direction,
too many items), one part at a time and a few at once. What Launcher.Core's ServerMessages.Checked keeps of each is
recorded (record/: Record checks) and the C++ checks are held to it (test_checks). Seeded: the same lines every run.
    python3 make_checks.py > FILE      (one JSON text a line)"""
import copy
import json
import random
import sys

T = "2026-11-14T12:00:00+00:00"
rgb = lambda r, g, b: {"r": r, "g": g, "b": b}
CUSTOM = {"body": 3, "cockpit": 30, "booster": 60, "pilot": 40, "colors": [4278190081, 0, 16711681]}
TRAIL = {"normal": rgb(1, 2, 3), "boost": rgb(4, 5, 6), "sparks": rgb(7, 8, 9)}
RANGE = {"low": 40, "high": 90}
RACE_RULES = {"cpuLevel": 3, "boostFromStart": True, "restore": True, "finishLimitSeconds": 30, "mineRegenMs": 2000}
SERVER_RULES = {"laps": 3, "racers": 30, "cpuFill": "Vote", "courseSelect": "fixed", "fixedCourse": 4,
                "allowedMachines": [0, 3, 6, 40], "machineSetting": RANGE, "race": RACE_RULES, "latencyLimitMs": 250}
PARAM = {"name": "laps", "label": "Laps", "kind": 3, "type": 0, "least": 1, "most": 3, "step": 1, "default": 2,
         "choices": ["one", "two", "three"], "or": "off", "unit": "s", "rule": "laps"}
MODE = {"hash": "h1", "shareCode": "ABCD-EFGH", "name": "Knockout", "api": 2, "badge": "KO", "about": "Last one out",
        "terms": {"machineSetting": 50, "settingHigh": 80}, "pack": "fp", "params": [PARAM], "values": [2],
        "machines": [1, 2], "customsOff": True, "courses": [1, 5], "packParam": 0}
LOBBY_RULES = {"values": {"laps": 3, "cpuFill": 1, "machineSetting": 40}, "statPack": "fp", "packFile": "p.pack",
               "mode": MODE, "modeFile": "ko.mode", "modeValues": [1, 2]}
PACK_NAME = {"name": "Balance", "fingerprint": "fp", "author": "someone"}
PACK = {"name": "Balance", "fingerprint": "fp", "values": "AAAAAAAAAAAA"}
SEAT = {"seat": 0, "playerId": "p1", "name": "ANA", "machine": 6, "color": rgb(1, 2, 3), "setting": 70,
        "stockColor": 2, "custom": CUSTOM, "pack": 0, "trail": TRAIL}
SEAT2 = {"seat": 1, "playerId": None, "name": "CPU", "machine": 9, "color": None, "setting": 50}
SETUP = {"course": 4, "laps": 3, "seats": [SEAT, SEAT2], "shuffleSeed": 7, "cpuSeed": 4000000000, "rules": RACE_RULES,
         "stats": PACK, "packs": [PACK], "grid": [1, 0], "mode": {"package": "AAAA", "hash": "h1", "api": 2,
         "params": [2], "teams": [0, 1]}}
RELAY = {"id": "fra", "host": "relay.test", "port": 47811}
RACER = {"seat": 0, "rank": 1, "lap": 2, "lapMs": 10500, "totalMs": 70250, "bestLapMs": 60125, "speed": 1012.5,
         "energy": 87.25, "maxEnergy": 100, "kos": 1, "topSpeed": 1300.75, "state": "racing", "x": 1.5, "y": -2,
         "z": 300.125, "distance": 4000.5, "place": 1, "score": 3}
SNAP = {"frame": 600, "localSeat": 0, "racers": [RACER, dict(RACER, seat=1, rank=2, state="out", bestLapMs=None)],
        "scoreKind": "points", "scoreLabel": "PTS"}
PLAYER = {"id": "p1", "name": "ANA", "machine": 6, "color": rgb(1, 2, 3), "stockColor": 1, "racing": True,
          "chosen": True, "tag": "AB23", "watching": False, "pack": "fp", "custom": CUSTOM, "team": 1, "nextRace": False}
LISTED = {"id": "p1", "name": "ANA", "tag": "AB23", "color": rgb(1, 2, 3), "status": "lobby", "lobby": "l1"}
CARD = {"mode": "ko", "laps": 3, "badge": "KO", "about": "Last one out", "rules": ["no CPUs", "3 laps"]}

BASES = [
    {"type": "welcome", "playerId": "p1", "serverName": "Den", "version": 3, "rules": SERVER_RULES, "renames": True,
     "tag": "AB23", "spectators": True},
    {"type": "lobby", "lobbyId": "l1", "players": [PLAYER, dict(PLAYER, id="p2", name="BEA", tag="CD45", custom=None)],
     "capacity": 30, "votingMinimum": 2, "votingOpen": True, "startVotes": 1, "cpuFillVotes": 0, "stage": "racing",
     "race": {"matchId": "m1", "course": 4, "laps": 3, "seats": [SEAT, SEAT2], "started": T, "over": False, "teams": [0, 1]},
     "waiting": "relay", "otherBuilds": [{"build": "a/b/c", "players": 2, "line": "0.7"}], "statPack": PACK_NAME,
     "seatPacks": [PACK_NAME], "custom": True, "hostId": "p1", "rules": LOBBY_RULES, "name": "Fun", "locked": True,
     "startsInMs": 5000, "noCpuVote": True, "cannotRace": ["p2"]},
    {"type": "leftLobby", "lobbyId": "l1", "reason": "kicked"},
    {"type": "lobbyList", "lobbies": [{"id": "l1", "name": "Fun", "hostName": "ANA", "players": 2, "capacity": 30,
     "locked": False, "rules": LOBBY_RULES, "stage": "forming"}], "quickPlay": LOBBY_RULES, "modes": [MODE]},
    {"type": "chat", "channel": "lobby", "fromId": "p2", "fromName": "BEA", "text": "gg wp", "time": T,
     "level": None, "noticeId": None, "fromTag": "CD45"},
    {"type": "chat", "channel": "global", "fromId": "server", "fromName": "SERVER", "text": "URGENT: restart",
     "time": T, "level": "urgent", "noticeId": "n1"},
    {"type": "recentNotices", "notices": [{"id": "n1", "level": "warning", "text": "earlier", "time": T}]},
    {"type": "measureRelays", "matchId": "m1", "relays": [RELAY, {"id": "iad", "host": "", "port": 47812}], "timeoutMs": 1500},
    {"type": "matchStart", "matchId": "m1", "relay": RELAY, "token": "tok", "seat": 0, "setup": SETUP,
     "reportLive": True, "noRejoin": True},
    {"type": "watchStart", "matchId": "m1", "relay": RELAY, "token": "tok", "seat": 1, "setup": SETUP},
    {"type": "requeued", "matchId": "m1", "reason": "latency"},
    {"type": "quickPlayEnded", "matchId": "m1", "reason": "retired", "message": "A new build is out"},
    {"type": "courseVote", "matchId": "m1", "options": [1, 2, 3], "durationMs": 15000, "cards": [CARD, CARD, CARD]},
    {"type": "courseVotes", "matchId": "m1", "votes": [0, 2, 1], "voted": ["p1", "p2"]},
    {"type": "courseChosen", "matchId": "m1", "options": [1, 2, 3], "votes": [0, 2, 1], "winner": 1, "course": 2, "card": CARD},
    {"type": "chooseMachine", "matchId": "m1", "course": 2, "machines": [6, 9, 12], "durationMs": 10000,
     "customsOff": True, "modeSets": True},
    {"type": "liveRace", "matchId": "m1", "snapshot": SNAP},
    {"type": "raceDesynced", "matchId": "m1"},
    {"type": "pings", "lobbyId": "l1", "pings": [{"id": "p1", "ms": 20}, {"id": "p2", "ms": 45}]},
    {"type": "statPack", "pack": PACK},
    {"type": "tag", "tag": "ZZ99"},
    {"type": "rules", "rules": SERVER_RULES},
    {"type": "error", "code": "chat_muted", "message": "muted", "seconds": 60},
    {"type": "ping", "id": 7},
    {"type": "players", "players": [LISTED], "part": 0, "parts": 1},
    {"type": "playersChanged", "joined": [LISTED], "changed": [], "left": ["p3"]},
]

INTS = [-1, 0, 1, 2, 3, 15, 16, 17, 29, 30, 31, 40, 41, 59, 60, 61, 99, 100, 101, 255, 256, 300, 500, 501,
        65535, 1000000, 1000001, 604800, 604801, 2147483647, -2147483648]
TEXTS = ["", " ", "x" * 41, "y" * 501, "a\u0007b", "‮gnp", "a‏b⁦c", "AB23", "abcd", "AB2",
         "IO01", "\U0001F600" * 30, "é" * 40, "relay", "forming", "racing", "choosing", "starting", "info",
         "notice", "warning", "urgent", "server", "global", "lobby", "퟿", "line\nbreak"]


def nodes(v, path=()):
    yield path, v
    if isinstance(v, dict):
        for k in list(v):
            if k != "type" or path:
                yield from nodes(v[k], path + (k,))
    elif isinstance(v, list):
        for i, x in enumerate(v):
            yield from nodes(x, path + (i,))


def at(doc, path):
    for p in path[:-1]:
        doc = doc[p]
    return doc


def changes(rng, v):
    out = [None]
    if isinstance(v, bool):
        out.append(not v)
    elif isinstance(v, (int, float)):
        out += rng.sample(INTS, 5) + [1.5, -0.0]
    elif isinstance(v, str):
        out += rng.sample(TEXTS, 5) + [7]
    elif isinstance(v, list):
        out += [[], v * 9 if v else [None], v + v, [None] + v, list(reversed(v)), {}]
    elif isinstance(v, dict):
        out += [{}, [], "x"]
    return out


def main():
    rng = random.Random(20261114)
    lines = []
    for base in BASES:
        lines.append(base)
        for path, v in list(nodes(base)):
            if not path:
                continue
            for c in changes(rng, v):
                doc = copy.deepcopy(base)
                at(doc, path)[path[-1]] = c
                lines.append(doc)
            if isinstance(path[-1], str):
                doc = copy.deepcopy(base)
                del at(doc, path)[path[-1]]
                lines.append(doc)
        # a few parts at once
        paths = [p for p, _ in nodes(base) if p]
        for _ in range(25):
            doc = copy.deepcopy(base)
            for path in rng.sample(paths, min(3, len(paths))):
                try:
                    parent = at(doc, path)
                    parent[path[-1]] = rng.choice(changes(rng, parent[path[-1]]))
                except (KeyError, IndexError, TypeError):
                    pass
            lines.append(doc)
    # the two long texts, at their limits (ServerMessages: a stat pack's values, a mode's package)
    for key, most in (("stats", ((116 * 44 * 6) + 2) // 3 * 4), ("mode", (65536 + 2) // 3 * 4)):
        for n in (most, most + 1):
            doc = copy.deepcopy(BASES[8])
            if key == "stats":
                doc["setup"]["stats"]["values"] = "A" * n
            else:
                doc["setup"]["mode"]["package"] = "A" * n
            lines.append(doc)
    seen = set()
    for doc in lines:
        text = json.dumps(doc, separators=(",", ":"), ensure_ascii=False)
        if text not in seen:
            seen.add(text)
            sys.stdout.write(text + "\n")


main()
