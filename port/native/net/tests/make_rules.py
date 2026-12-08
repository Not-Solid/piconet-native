# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# Writes port/native/net/tests/rules.cases: the cases the launcher's custom lobbies' rules code runs (record/, Record
# rules: Launcher.App's CustomRules, ModeParamRow, HostRuleRows, LobbyRulesEditor, CustomLobbiesViewModel over the
# release launcher's assemblies) and the C++ port must answer alike (test_rules, ../custom_rules.cpp). A case a line,
# its fields by tabs; JSON in a field is a LobbyRules, a LobbySummary, a LobbyMode or a list of them as the wire has
# them ("-": none). The lines:
#   summary RULES QP | all RULES QP | said NAME RULES QP | value NAME RULES QP | params MODE | courses LIST |
#   machines LIST | row SUMMARY QP | stage STAGE | refusal CODE | left REASON | default NAME | paramtext MODE INDEX VALUE |
#   paramrow MODE INDEX VALUE | editor START QP MODES NAME LOCKED EDITING STEPS [TEXT ...] | modefile TEXT
# STEPS: acts on the editor's rows, by ';': mode=N, param:I=V (a switch on unless 0, a choice's index, a number; laps 0
# Unlimited; a named number -1 its name), rule:NAME=V (a number, the course's choice), fixed=COURSE, name=TEXT,
# password=TEXT, locked=0|1, file=K (GameModeRule.Take of HostModeFile.Of the case's K-th TEXT, as From file… does);
# each act's result is what the editor holds after it. TEXT: a mode file's text, \\ \t \n \r escaped
# (modefile: HostModeFile.Of of it). The mode files are the protocol's (argument 1: its protocol/ folder; run.sh gives
# it) and a few made here.
import json, os, random, struct, sys

out = []
def L(*f): out.append("\t".join(str(x) for x in f))
def J(o): return "-" if o is None else json.dumps(o, separators=(",", ":"), ensure_ascii=False)
def bits(f): return struct.unpack("<i", struct.pack("<f", f))[0]

def param(name, label, kind, least, most, default, step=1, choices=(), or_=None, unit="", rule="", type_=0):
    p = {"name": name, "label": label, "kind": kind, "type": type_, "least": least, "most": most, "step": step,
         "default": default, "choices": list(choices), "unit": unit, "rule": rule}
    if or_ is not None:
        p["or"] = or_
    return p

NUMBER, DELAY, SWITCH, CHOICE = 0, 1, 2, 3
# Quick Play's normal mode as the server lists it (protocol/quickplay/competitive.fzmode's parameters)
COMPETITIVE_PARAMS = [
    param("lap_count", "Laps", NUMBER, 1, 100, 100, or_="By course", rule="laps"),
    param("cpu_skill", "CPU level", CHOICE, 0, 3, 3, choices=["Novice", "Standard", "Expert", "Master"], rule="cpu-level"),
    param("boost_first", "Boost from the start", SWITCH, 0, 1, 0, rule="boost-start"),
    param("mines_back", "Mines respawn", NUMBER, 50, 5050, 200, step=50, or_="Off", unit="ms", rule="mine-regen"),
    param("finish_in", "Finish limit", NUMBER, 0, 600, 90, step=5, unit="s", rule="finish-limit"),
    param("setting_low", "Machine setting from", NUMBER, 0, 100, 100, rule="machine-setting"),
    param("setting_high", "Machine setting to", NUMBER, 0, 100, 100, rule="machine-setting"),
    param("pack", "Stats", CHOICE, 0, 3, 0, choices=["GX Unleashed", "F-Zero GX+", "stock", "file"], rule="stat-pack"),
    param("cpu_racers", "CPU racers", CHOICE, 0, 2, 1, choices=["Off", "Vote", "Always"], rule="cpu-fill"),
    param("lives", "Lives", NUMBER, 1, 9, 3),
]
TERMS = {"laps": -1, "cpu-level": 3, "boost-start": 0, "finish-limit": 90, "mine-regen": 200, "machine-setting": 100,
         "machine-setting-high": 100, "cpu-fill": 0, "stat-pack": 0}
def mode(name, hash_, params=None, values=None, terms=None, **kw):
    m = {"hash": hash_ * 64 if len(hash_) == 1 else hash_, "shareCode": "FZM-" + name.upper()[:6], "name": name, "api": 2,
         "badge": kw.pop("badge", ""), "about": kw.pop("about", "")}
    if terms is not None:
        m["terms"] = terms
    if params is not None:
        m["params"] = params
        m["values"] = values if values is not None else [p["default"] for p in params]
    m.update(kw)
    return m
COMPETITIVE = mode("Competitive", "a", COMPETITIVE_PARAMS, terms=TERMS, packParam=7, about="Quick Play's race")
KNOCKOUT = mode("Knockout", "b", [
    param("cut_every", "Cut every", DELAY, 600, 3600, 1800, step=300, unit="s"),
    param("lap_count", "Laps", NUMBER, 0, 99, 0, rule="laps"),
    param("speed", "Speed", NUMBER, bits(0.5), bits(2.0), bits(1.0), step=0, type_=1),
    param("respawn", "Respawn", SWITCH, 0, 2, 2, or_="Mode's own"),
    param("teams", "Teams", NUMBER, 0, 6, 0, rule="teams"),
], terms={"racers": 20, "cpu-fill": 1, "laps": 0}, badge="KNOCKOUT", about="The last one each cut is out",
   courses=[1, 16, 26], machines=[6], customsOff=True)
GHOST = mode("Ghost race", "c", [], terms={"racers": 8}, courses=[24], machines=list(range(12)))
OVERDRIVE = mode("Overdrive", "d", [param("grip", "Grip", NUMBER, bits(0.25), bits(1.5), bits(0.75), step=bits(0.25), type_=1),
                                    param("boost", "Boost power", NUMBER, 10, 200, 100, step=10, unit="%")],
                 terms={"cpu-fill": 2})
NOPARAMS = mode("Plain", "e")
MODES = [COMPETITIVE, KNOCKOUT, GHOST, OVERDRIVE, NOPARAMS]

QP = {"values": {"course-select": 0, "racers": 30, "laps": 3, "cpu-level": 3, "cpu-fill": 0, "boost-start": 0,
                 "finish-limit": 90, "mine-regen": 200, "machine-setting": 100, "mixed-packs": 0, "vote-seconds": 15,
                 "choose-seconds": 30, "voting-minimum": 4, "latency-limit": 250, "machine-setting-high": 100},
      "statPack": "GX Unleashed"}
VALUE_KEYS = ["course-select", "racers", "laps", "cpu-level", "cpu-fill", "boost-start", "finish-limit", "mine-regen",
              "machine-setting", "machine-setting-high", "mixed-packs", "vote-seconds", "choose-seconds", "voting-minimum",
              "latency-limit", "course-select-course", "teams"]
SETTABLE = ["course-select", "racers", "laps", "cpu-level", "cpu-fill", "boost-start", "finish-limit", "mine-regen",
            "machine-setting", "stat-pack", "mixed-packs", "vote-seconds", "choose-seconds", "voting-minimum", "latency-limit"]
COURSES = [1, 16, 26, 8, 5, 14, 13, 11, 7, 3, 15, 10, 29, 9, 27, 24, 25, 17, 21, 28, 31, 32, 33, 34, 35, 36, 39, 43, 44, 45]

rng = random.Random(1117)
def some_value(key):
    return {"course-select": rng.choice([0, 1, 2, 2, 5]), "racers": rng.choice([1, 2, 8, 30]), "laps": rng.choice([0, 1, 3, 5, -1]),
            "cpu-level": rng.choice([0, 1, 2, 3, 7]), "cpu-fill": rng.choice([0, 1, 2, 9]), "boost-start": rng.choice([0, 1]),
            "finish-limit": rng.choice([0, 45, 90]), "mine-regen": rng.choice([0, 200, 500, 5000]),
            "machine-setting": rng.choice([0, 50, 100]), "machine-setting-high": rng.choice([50, 100]),
            "mixed-packs": rng.choice([0, 1]), "vote-seconds": rng.choice([5, 15, 60]), "choose-seconds": rng.choice([10, 30]),
            "voting-minimum": rng.choice([1, 4, 30]), "latency-limit": rng.choice([30, 150, 250]),
            "course-select-course": rng.choice(COURSES + [2, 40]), "teams": rng.choice([0, 2, 3])}[key]
def some_mode():
    m = json.loads(json.dumps(rng.choice(MODES)))
    if m.get("params"):
        vals = []
        for p in m["params"]:
            if rng.random() < 0.5:
                vals.append(p["default"])
            elif p["kind"] in (SWITCH, CHOICE):
                vals.append(rng.randint(p["least"], p["most"]))
            elif p["type"] == 1:
                vals.append(rng.choice([p["least"], p["most"], p["default"], bits(1.25)]))
            else:
                step = max(1, p["step"])
                vals.append(p["least"] + step * rng.randint(0, (p["most"] - p["least"]) // step))
        m["values"] = vals
    if rng.random() < 0.3 and m.get("terms") is not None:
        m["terms"] = dict(m["terms"], **{"machine-setting": 40, "machine-setting-high": rng.choice([80, 30])})
    if rng.random() < 0.2:
        m["pack"] = rng.choice(["", "F-Zero GX+"])
    return m
def some_rules():
    r = {"values": {k: some_value(k) for k in VALUE_KEYS if rng.random() < 0.35}}
    if rng.random() < 0.3:
        r["statPack"] = rng.choice(["GX Unleashed", "F-Zero GX+"])
    if rng.random() < 0.6:
        r["mode"] = some_mode()
    return r

# the words alone
for c in ["bad_lobby_password", "not_host", "no_such_lobby", "lobby_full", "lobby_closed", "bad_rules", "rules_locked",
          "bad_lobby_name", "bad_mode", "mode_refuses", "voting_closed", "x"]:
    L("refusal", c)
for r in ["kicked", "closed", "left", ""]:
    L("left", r)
for s in ["forming", "starting", "choosing", "racing", "x"]:
    L("stage", s)
for n in ["ANA", "  BEA  ", "", "   ", "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123", "ÀÉÎÕÜ ÀÉÎÕÜ ÀÉÎÕÜ ÀÉÎÕÜ ÀÉÎÕÜ", "😀" * 13, "　NAME "]:
    L("default", n)
for c in [None, [], [1], [44], [1, 16], [2], list(range(40))]:
    L("courses", J(c))
for m in [None, [], [6], [40], [41], [1, 2, 3], list(range(41))]:
    L("machines", J(m))
# a mode's parameters: every value of every kind in words, and as a row
for m in MODES:
    for i, p in enumerate(m.get("params") or []):
        values = sorted({p["least"], p["most"], p["default"], (p["least"] + p["most"]) // 2, -1, 0})
        if p["type"] == 1:
            values += [bits(1.25), bits(0.3333333), bits(1.0005), bits(-0.5)]
        for v in values:
            L("paramtext", J(m), i, v)
            L("paramrow", J(m), i, v)
# the line of a mode's moved settings
for k in range(40):
    L("params", J(some_mode()))
# the lobby's rules in a line, whole, and each rule's words
for qp in (QP, None):
    for k in range(60):
        r = some_rules()
        L("summary", J(r), J(qp))
        L("all", J(r), J(qp))
        name = rng.choice(SETTABLE)
        L("said", name, J(r), J(qp))
        L("value", rng.choice(SETTABLE), J(r), J(qp))
for name in SETTABLE:
    L("said", name, J({"values": {}}), J(QP))
    L("value", name, J({"values": {}}), J(None))
L("summary", J({"values": {}}), J(QP))
L("summary", J({"values": {"teams": 3}, "mode": KNOCKOUT}), J(QP))
L("all", J({"values": {"teams": 3}, "mode": KNOCKOUT}), J(QP))
L("all", J({"values": {"racers": 8}, "mode": mode("NoTerms", "f", COMPETITIVE_PARAMS[:3], values=[5, 1, 1])}), J(QP))
# a browser's rows
for k in range(20):
    s = {"id": "c%d" % k, "name": "Lobby %d" % k, "hostName": "HOST", "players": rng.randint(1, 30), "capacity": 30,
         "locked": rng.random() < 0.5, "rules": some_rules(), "stage": rng.choice(["forming", "starting", "choosing", "racing"])}
    L("row", J(s), J(rng.choice([QP, None])))

# the host's editor: a new lobby and the host's own, on each mode, with acts on its rows
def editor(start, qp, modes, name, locked, editing, steps):
    L("editor", J(start), J(qp), J(modes), name, int(locked), int(editing), ";".join(steps))
editor(None, QP, MODES, "ANA's lobby", False, False, [])
editor(None, None, [], "My lobby", False, False, ["rule:racers=12", "rule:course-select=1", "name=  Fast  "])
editor(None, QP, MODES, "ANA's lobby", False, False,
       ["mode=1", "param:0=2400", "param:1=0", "param:1=5", "param:2=-1", "param:3=1", "rule:racers=25", "rule:racers=99",
        "rule:course-select=2", "fixed=16", "fixed=5", "mode=0", "param:0=-1", "param:0=7", "param:3=-1", "param:3=1000",
        "param:3=275", "param:7=3", "param:7=1", "param:8=2", "rule:vote-seconds=1", "rule:latency-limit=120", "password=pw"])
editor(None, QP, MODES, "x" * 40, False, False, ["mode=2", "rule:course-select=2", "fixed=1", "mode=3", "param:0=3",
                                                  "param:1=105", "mode=4", "name=", "name=   "])
lobby_rules = {"values": {"racers": 8, "course-select": 2, "course-select-course": 26, "vote-seconds": 20},
               "mode": dict(COMPETITIVE, values=[5, 2, 1, 5050, 45, 0, 100, 1, 2, 3])}
editor(lobby_rules, QP, MODES, "Den", True, True, [])
editor(lobby_rules, QP, MODES, "Den", True, True, ["locked=0", "password=new", "rule:course-select=0", "param:5=50",
                                                    "mode=1", "mode=0"])
served = {"values": {"racers": 6}, "mode": mode("Host's own", "9", [param("x", "X", NUMBER, 1, 5, 2)], values=[4],
                                                 terms={"racers": 6})}
editor(served, QP, MODES, "Mine", False, True, ["param:0=5", "mode=5", "mode=1", "mode=5"])
editor(served, QP, [], "Mine", False, True, ["mode=0"])
for k in range(30):
    start = some_rules() if rng.random() < 0.5 else None
    steps = []
    for j in range(rng.randint(1, 8)):
        kind = rng.choice(["mode", "param", "rule", "fixed"])
        if kind == "mode":
            steps.append("mode=%d" % rng.randint(0, 6))
        elif kind == "param":
            steps.append("param:%d=%d" % (rng.randint(0, 9), rng.choice([-1, 0, 1, 2, 3, 50, 250, 5050])))
        elif kind == "rule":
            steps.append("rule:%s=%d" % (rng.choice(["racers", "vote-seconds", "choose-seconds", "voting-minimum",
                                                     "latency-limit", "course-select"]), rng.choice([0, 1, 2, 7, 45, 500])))
        else:
            steps.append("fixed=%d" % rng.choice(COURSES + [2]))
    editor(start, rng.choice([QP, None]), MODES, "Lobby %d" % k, rng.random() < 0.5, start is not None, steps)

# a host's own mode file (HostModeFile.Of): the protocol's mode files, a few made here, refusals of each kind
def X(t): return t.replace("\\", "\\\\").replace("\t", "\\t").replace("\n", "\\n").replace("\r", "\\r")
PROTO = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../../external/protocol/protocol")
def texts(folder):
    d = os.path.join(PROTO, folder)
    return [open(os.path.join(d, n), encoding="utf-8").read() for n in sorted(os.listdir(d)) if n.endswith(".fzmode")]
QUICKPLAY_FILES = texts("quickplay")
VECTOR_FILES = texts("tests/vectors/modes")
SMALL_FIELD = 'mode "Small field" { api 1; about "Four to eight."; }\nracers 4..8;\nlaps 2;\n'
THREE_TRACKS = ('mode "Three tracks" { api 1; badge "TRIO"; about "Three courses, two machines."; }\n'
                'param lap_count "Laps" number 1..9 default 3;\nlaps lap_count;\n'
                'courses ["Mute City: Twist Road", "Big Blue: Drift Highway", "Sand Ocean: Surface Slide"];\n'
                'machines ["Blue Falcon", "Golden Fox"];\ncustoms off;\n')
OWN_STATS = ('mode "Own stats" { api 1; }\nparam pack "Stats" choice ["GX Unleashed", "stock", "file"] default "file";\n'
             'param lives "Lives" number 1..9 default 3;\nstats pack;\nlives lives;\n')
PRESET = ('mode "Presets" { api 1; }\nparam lap_count "Laps" number 1..9 default 3;\n'
          'preset "Sprint" { lap_count = 1; }\nlaps lap_count;')
BROKEN = 'mode "Broken" {\n  api 1;\n}\n\nlaps 100;\n'
FUTURE = 'mode "Later" { api 99; }\nlaps 3;\n'
TICK = ('// a small mode of a host\'s own: laps and lives as its settings\n'
        'mode "Tick Tally" { api 0.6.5; badge "TALLY"; about "Lives and laps, set by the host."; }\n'
        'param lap_count "Laps" number 1..9 default 2;\nparam lives "Lives" number 1..9 default 3;\n'
        'param cpu_racers "CPU racers" choice ["Off", "Vote", "Always"] default "Always";\n'
        'laps lap_count;\nlives lives;\ncpus cpu_racers;\n')
def padded(t, units):   # t then a comment to `units` UTF-16 units in all
    return t + "//" + "a" * (units - len(t) - 3) + "\n"
MADE = [SMALL_FIELD, THREE_TRACKS, OWN_STATS, PRESET, BROKEN, FUTURE, TICK, "", "mode", "mode \"Ünïcödé 😀\" { api 1; }\nlaps 2;\n",
        padded(TICK, 65536), padded(TICK, 65537), padded(TICK, 30000), "a" * 65535 + "😀", "a" * 65534 + "😀",
        "mode \"x\" { api 1; }\r\nlaps 2;\r\n"]
for t in QUICKPLAY_FILES + VECTOR_FILES + MADE:
    L("modefile", X(t))
# the editor with the host's own file (GameModeRule.File, Take, FileChosen; the editor's FileChosen branches)
def editor_files(start, qp, modes, name, locked, editing, steps, files):
    L("editor", J(start), J(qp), J(modes), name, int(locked), int(editing), ";".join(steps), *[X(t) for t in files])
OVERDRIVE_FILE = next(t for t in QUICKPLAY_FILES if '"Overdrive"' in t)
KNOCKOUT_FILE = next(t for t in QUICKPLAY_FILES if '"Knockout"' in t)
editor_files(None, QP, MODES, "ANA's lobby", False, False,
             ["file=0", "file=1", "param:0=4", "rule:racers=12", "file=2", "mode=0", "mode=5", "mode=6", "file=3", "file=4",
              "param:0=7", "rule:course-select=2", "fixed=16", "fixed=8", "mode=1", "file=4"],
             [BROKEN, OVERDRIVE_FILE, TICK, PRESET, THREE_TRACKS])
editor_files(None, None, [], "My lobby", False, False,
             ["file=0", "param:0=9", "param:1=0", "file=1", "rule:racers=2", "rule:racers=12", "mode=0", "mode=1", "file=2",
              "param:0=1", "file=3"],
             [TICK, SMALL_FIELD, OWN_STATS, KNOCKOUT_FILE])
editor_files(served, QP, MODES, "Mine", False, True,
             ["file=0", "mode=5", "mode=6", "file=1", "mode=5", "file=2", "mode=6"], [TICK, BROKEN, THREE_TRACKS])
editor_files(served, QP, [], "Mine", True, True, ["file=0", "mode=0", "mode=1", "locked=0"], [OWN_STATS])
editor_files(lobby_rules, QP, MODES, "Den", True, True, ["rule:course-select=2", "fixed=11", "file=0", "file=1", "mode=0"],
             [THREE_TRACKS, padded(TICK, 65537)])
ALL_FILES = [t for t in QUICKPLAY_FILES + VECTOR_FILES + [SMALL_FIELD, THREE_TRACKS, OWN_STATS, TICK, BROKEN, PRESET]
             if len(t) < 4000]
for k in range(30):
    start = rng.choice([None, None, some_rules(), served])
    files = rng.sample(ALL_FILES, 3)
    steps = []
    for j in range(rng.randint(2, 10)):
        kind = rng.choice(["file", "file", "mode", "param", "rule", "fixed"])
        if kind == "file":
            steps.append("file=%d" % rng.randint(0, 2))
        elif kind == "mode":
            steps.append("mode=%d" % rng.randint(0, 7))
        elif kind == "param":
            steps.append("param:%d=%d" % (rng.randint(0, 9), rng.choice([-1, 0, 1, 2, 3, 9, 50, 250, 5050])))
        elif kind == "rule":
            steps.append("rule:%s=%d" % (rng.choice(["racers", "vote-seconds", "latency-limit", "course-select"]),
                                         rng.choice([0, 1, 2, 4, 9, 45])))
        else:
            steps.append("fixed=%d" % rng.choice(COURSES))
    editor_files(start, rng.choice([QP, None]), rng.choice([MODES, MODES, []]), "Lobby f%d" % k, rng.random() < 0.5,
                 start is not None, steps, files)

sys.stdout.write("# Written by make_rules.py: the custom lobbies' rules cases (record/ Record rules, test_rules)\n")
sys.stdout.write("\n".join(out) + "\n")
