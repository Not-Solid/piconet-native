// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// What the launcher's C# does, recorded for the C++ port to be held to (port/native/net/README.md):
//   Record checks VECTORS MADE OUT
//                                ServerMessages.Checked over the server lines of the protocol's message vectors
//                                (protocol/tests/vectors/messages/messages.tsv, TYPE as there) and over MADE's lines
//                                (one JSON text a line, make_checks.py; TYPE "made"): TYPE, INPUT, and what it keeps
//                                of the message written again ("=": the input itself; "!": nothing kept; "~": kept but
//                                it cannot be written).
//   Record chattables OUT        the tables the C++ chat mask (../../chat_mask.cpp) reads, from this runtime and
//                                Online.Protocol itself: TextFold of every code point it changes, the regex classes
//                                \p{L} \p{N} \s of every UTF-16 unit, and the word lists' text (ChatWords)
//   Record chatmask TEXTS OUT    Launcher.Core's ChatMask.Of over each text (a line of TEXTS: its UTF-8 in hex), a
//                                line of OUT each: the text and what is shown, both UTF-8 in hex
//   Record rules CASES OUT       Launcher.App's custom lobbies' rules code over make_rules.py's cases (Rules.cs)
//   Record sessions SCRIPT OUT WORK
//                                Launcher.Core's QuickPlaySession through each scripted session over a stand-in link
//                                (Link, below): the script's lines, each followed by what the session did (">" lines:
//                                the messages sent, its events, its status and a line of its state). WORK: a scratch
//                                folder for the match files the session writes.
// The stand-in link keeps CoordinatorClient's own rules, as its source says them (Inbound/CoordinatorClient.Receive.cs):
// every text checked by ServerMessages first; a ping answered at once, whatever else is in hand; a relay measurement
// holding what comes meanwhile, in its order, until its answer is sent; a send on an ended link does nothing; the hello
// as ConnectAsync writes it.
using System.Globalization;
using System.Text;
using Launcher.Core;
using Online.Protocol;

return args switch
{
    ["checks", var vectors, var made, var output] => Checks(vectors, made, output),
    ["sessions", var script, var output, var work] => Sessions.Run(script, output, work),
    ["chattables", var output] => ChatTables(output),
    ["chatmask", var input, var output] => ChatMasks(input, output),
    ["rules", var cases, var output] => RulesRecord.Run(cases, output),
    _ => Usage(),
};

static int Usage()
{
    Console.Error.WriteLine("usage: Record checks VECTORS MADE OUT | Record sessions SCRIPT OUT WORK | Record chattables OUT | " +
        "Record chatmask TEXTS OUT | Record rules CASES OUT");
    return 2;
}

static int Checks(string vectors, string made, string output)
{
    var lines = new List<string> { "# ServerMessages.Checked (Launcher.Core " + typeof(ServerMessages).Assembly.GetName().Version +
        ") over the server lines of " + Path.GetFileName(vectors) + " and the lines of make_checks.py: TYPE, INPUT, what is " +
        "kept written again (= the input, ! nothing, ~ not writable)" };
    int kept = 0, dropped = 0;
    var inputs = File.ReadLines(vectors).Where(l => l.Length > 0 && l[0] != '#').Select(l => l.Split('\t'))
        .Where(f => f[0] == "server").Select(f => (f[1], f[2]))
        .Concat(File.ReadLines(made).Where(l => l.Length > 0).Select(l => ("made", l)));
    foreach (var (type, input) in inputs)
    {
        var m = ServerMessages.Checked(input);
        string got;
        if (m is null)
        {
            got = "!";
            dropped++;
        }
        else
        {
            try
            {
                got = ControlProtocol.Encode(m);
            }
            catch (ArgumentException)
            {
                got = "~";
            }
            kept++;
        }
        lines.Add(type + "\t" + input + "\t" + (got == input ? "=" : got));
    }
    File.WriteAllText(output, string.Join("\n", lines) + "\n");
    Console.WriteLine($"checks (C#): {kept + dropped} server lines, {kept} kept, {dropped} dropped");
    return 0;
}

static string Hex(string text) => Convert.ToHexString(Encoding.UTF8.GetBytes(text)).ToLowerInvariant();

static int ChatMasks(string input, string output)
{
    var lines = new List<string> { "# ChatMask.Of (Launcher.Core " + typeof(ChatMask).Assembly.GetName().Version + "): a text, what is shown (UTF-8, hex)" };
    foreach (var line in File.ReadLines(input))
    {
        if (line.Length == 0 || line[0] == '#')
        {
            continue;
        }
        var text = Encoding.UTF8.GetString(Convert.FromHexString(line));
        lines.Add(Hex(text) + "\t" + Hex(ChatMask.Of(text)));
    }
    File.WriteAllText(output, string.Join("\n", lines) + "\n");
    Console.WriteLine($"chatmask: {lines.Count - 1} texts");
    return 0;
}

static int ChatTables(string output)
{
    var o = new StringBuilder();
    var version = typeof(Online.Protocol.Chat.TextFold).Assembly.GetName().Version;
    o.Append($"// chat_tables.inc: written by tests/record (Record chattables) from Online.Protocol {version} on .NET {Environment.Version}\n");
    o.Append("// with invariant globalization, as the launcher runs; not edited by hand (net/README.md \"Hide swear words\").\n");
    // the fold: every code point past ASCII that TextFold changes (the surrogates' range is the C++ side's own)
    var drops = new List<(int, int)>();
    var maps = new List<string>();
    for (var cp = 0x80; cp <= 0x10FFFF; cp++)
    {
        if (cp is >= 0xD800 and <= 0xDFFF)
        {
            continue;
        }
        var s = char.ConvertFromUtf32(cp);
        var f = Online.Protocol.Chat.TextFold.Of(s).Text;
        if (f == s)
        {
            continue;
        }
        if (f.Length == 0)
        {
            if (drops.Count > 0 && drops[^1].Item2 == cp - 1)
            {
                drops[^1] = (drops[^1].Item1, cp);
            }
            else
            {
                drops.Add((cp, cp));
            }
            continue;
        }
        if (f.Length > 2)
        {
            throw new InvalidOperationException($"U+{cp:X} folds to {f.Length} units");
        }
        maps.Add($"{{0x{cp:X}, {f.Length}, {{0x{(int)f[0]:X}, 0x{(f.Length > 1 ? f[1] : 0):X}}}}}");
    }
    o.Append($"static const ChatDrop kChatDrop[] = {{\n{string.Join(",\n", drops.Select(d => $"{{0x{d.Item1:X}, 0x{d.Item2:X}}}"))}}};\n");
    o.Append($"static const ChatFold kChatFold[] = {{\n{string.Join(",\n", maps)}}};\n");
    // the regex's classes of each UTF-16 unit: 1 \p{L}, 2 \p{N}, 4 \s (ranges of one class)
    var letter = new System.Text.RegularExpressions.Regex(@"^\p{L}$");
    var number = new System.Text.RegularExpressions.Regex(@"^\p{N}$");
    var space = new System.Text.RegularExpressions.Regex(@"^\s$");
    var ranges = new List<(int, int, int)>();
    for (var c = 0; c <= 0xFFFF; c++)
    {
        var s = ((char)c).ToString();
        var k = (letter.IsMatch(s) ? 1 : 0) | (number.IsMatch(s) ? 2 : 0) | (space.IsMatch(s) ? 4 : 0) |
                (char.IsWhiteSpace((char)c) ? 8 : 0);
        if (ranges.Count > 0 && ranges[^1].Item3 == k && ranges[^1].Item2 == c - 1)
        {
            ranges[^1] = (ranges[^1].Item1, c, k);
        }
        else
        {
            ranges.Add((c, c, k));
        }
    }
    o.Append($"static const ChatClass kChatClass[] = {{\n{string.Join(",\n", ranges.Where(r => r.Item3 != 0).Select(r => $"{{0x{r.Item1:X}, 0x{r.Item2:X}, {r.Item3}}}"))}}};\n");
    // the lists as shipped (ChatWords.Masked: the swear words, then the always-blocked words), and their licence
    o.Append("static const char kChatSwears[] = R\"CHATWORDS(" + Online.Protocol.Chat.ChatWords.SwearsText + ")CHATWORDS\";\n");
    o.Append("static const char kChatBlocked[] = R\"CHATWORDS(" + Online.Protocol.Chat.ChatWords.BlockedText + ")CHATWORDS\";\n");
    o.Append("/* the lists' licence (Online.Protocol LICENSE-profanity-list.txt):\n" + Online.Protocol.Chat.ChatWords.Licence.Replace("*/", "* /") + "\n*/\n");
    File.WriteAllText(output, o.ToString());
    Console.WriteLine($"chattables: {drops.Count} dropped ranges, {maps.Count} folds, {ranges.Count} class ranges");
    return 0;
}


// A coordinator link for a script: what the session sends is logged, what the script receives is handed over as
// CoordinatorClient hands it (see the head of this file).
sealed class Link(Uri server, Action<string> log) : ICoordinatorConnection
{
    private readonly Queue<ServerMessage?> _held = new();
    private string? _measuring;
    private bool _ended;

    public Uri Server => server;

    public event Action<ServerMessage>? Received;

    public event Action<string>? Closed;

    public Exception? Fault => null;

    public void Send(ClientMessage message)
    {
        if (!_ended)
        {
            log("send\t" + ControlProtocol.Encode(message));
        }
    }

    public void Text(string text)
    {
        if (_ended)
        {
            return;
        }
        if (Encoding.UTF8.GetByteCount(text) > ServerMessages.MaxBytes)
        {
            End("the server sent a message too long to be one");
            return;
        }
        var m = ServerMessages.Checked(text);
        if (m is LinkPing ping)
        {
            Send(new LinkPong(ping.Id));
            return;
        }
        if (_measuring is not null)
        {
            _held.Enqueue(m);
            return;
        }
        Take(m);
    }

    private void Take(ServerMessage? m)
    {
        if (m is MeasureRelays measure)
        {
            _measuring = measure.MatchId;
            log("measure\t" + measure.MatchId + "\t" + measure.TimeoutMs.ToString(CultureInfo.InvariantCulture) + "\t" +
                string.Join(",", measure.Relays.Select(r => r.Id + "@" + RelayHost(r) + ":" + r.Port.ToString(CultureInfo.InvariantCulture))));
        }
        else if (m is not null)
        {
            Received?.Invoke(m);
        }
    }

    public void Measured(string matchId, IReadOnlyList<RelayRtt> results)
    {
        if (_ended || _measuring != matchId)
        {
            return;
        }
        Send(new RelayLatency(matchId, results));
        _measuring = null;
        while (_measuring is null && _held.Count > 0)
        {
            Take(_held.Dequeue());
        }
    }

    public void End(string reason)
    {
        if (_ended)
        {
            return;
        }
        _ended = true;
        Closed?.Invoke(reason);
    }

    public ValueTask DisposeAsync()
    {
        End(ICoordinatorConnection.Stopped);
        return ValueTask.CompletedTask;
    }

    private Task Sent(ClientMessage message)
    {
        Send(message);
        return Task.CompletedTask;
    }

    public Task EnterQuickPlayAsync(int machine, Rgb color, int? setting = null, int? stockColor = null,
        CustomMachine? custom = null, BoostTrail? trail = null, CancellationToken cancel = default) =>
        Sent(new EnterQuickPlay(machine, color, setting, stockColor, CustomMachine.Checked(custom), trail));

    public Task RaceOverAsync(string matchId, RaceSnapshot? final = null, CancellationToken cancel = default) => Sent(new RaceOver(matchId, final));

    public Task ReportRaceAsync(string matchId, RaceSnapshot snapshot, CancellationToken cancel = default) => Sent(new RaceReport(matchId, snapshot));

    public Task LeaveQuickPlayAsync(CancellationToken cancel = default) => Sent(new LeaveQuickPlay());

    public Task ChatAsync(string channel, string text, CancellationToken cancel = default) => Sent(new SendChat(channel, text));

    public Task SetNameAsync(string name, CancellationToken cancel = default) => Sent(new SetName(name));

    public Task VoteStartAsync(bool yes, CancellationToken cancel = default) => Sent(new VoteStart(yes));

    public Task WatchAsync(bool yes, CancellationToken cancel = default) => Sent(new WatchRace(yes));

    public Task VoteCpuFillAsync(bool yes, CancellationToken cancel = default) => Sent(new VoteCpuFill(yes));

    public Task VoteCourseAsync(string matchId, int choice, CancellationToken cancel = default) => Sent(new VoteCourse(matchId, choice));

    public Task ChooseMachineAsync(string matchId, int machine, Rgb color, int? setting = null, int? stockColor = null,
        CustomMachine? custom = null, string? pack = null, BoostTrail? trail = null, CancellationToken cancel = default) =>
        Sent(new MachineChoice(matchId, machine, color, setting, stockColor, CustomMachine.Checked(custom), pack, trail));

    public Task BrowseLobbiesAsync(bool browse, CancellationToken cancel = default) => Sent(new BrowseLobbies(browse));

    public Task CreateLobbyAsync(CreateLobby request, CancellationToken cancel = default) => Sent(request with { Custom = CustomMachine.Checked(request.Custom) });

    public Task JoinLobbyAsync(JoinLobby request, CancellationToken cancel = default) => Sent(request with { Custom = CustomMachine.Checked(request.Custom) });

    public Task SetLobbyRulesAsync(SetLobbyRules request, CancellationToken cancel = default) => Sent(request);

    public Task KickPlayerAsync(string playerId, CancellationToken cancel = default) => Sent(new KickPlayer(playerId));

    public Task ChooseTeamAsync(int? team, string? playerId, CancellationToken cancel = default) => Sent(new ChooseTeam(team, playerId));

    public Task StartLobbyRaceAsync(CancellationToken cancel = default) => Sent(new StartLobbyRace());

    public Task LeaveLobbyAsync(CancellationToken cancel = default) => Sent(new LeaveLobby());

    public string RelayHost(RelayEndpoint relay) => string.IsNullOrEmpty(relay.Host) ? Server.Host : relay.Host;
}

static class Sessions
{
    public static readonly Uri Server = new("ws://coordinator.test/ws");

    // a script's field: \t \n \r \\ as written
    public static string Unescaped(string s) => s.Replace("\\t", "\t").Replace("\\n", "\n").Replace("\\r", "\r").Replace("\\\\", "\\");

    public static string Escaped(string? s) => (s ?? "").Replace("\\", "\\\\").Replace("\t", "\\t").Replace("\n", "\\n").Replace("\r", "\\r");

    private static string? Opt(string s) => s == "-" ? null : s;

    private static int? OptInt(string s) => s == "-" ? null : int.Parse(s, CultureInfo.InvariantCulture);

    private static bool Bool(string s) => s == "1" || s == "true";

    private static Rgb Color(string s)
    {
        var p = s.Split(',').Select(x => byte.Parse(x, CultureInfo.InvariantCulture)).ToArray();
        return new Rgb(p[0], p[1], p[2]);
    }

    public static int Run(string scriptPath, string output, string work)
    {
        var lines = File.ReadAllLines(scriptPath);
        var outLines = new List<string>
        {
            "# Launcher.Core " + typeof(QuickPlaySession).Assembly.GetName().Version + "'s QuickPlaySession over " +
            Path.GetFileName(scriptPath) + ": each script line, then '>' lines of what the session did",
        };
        int scenarios = 0, steps = 0;
        Scenario? s = null;
        foreach (var raw in lines)
        {
            if (raw.Length == 0 || raw[0] == '#')
            {
                continue;
            }
            var f = raw.Split('\t');
            if (f[0] == "scenario")
            {
                s?.End();
                s = new Scenario(Path.Combine(work, f[1]));
                scenarios++;
                outLines.Add(raw);
                outLines.Add("link\t" + (LauncherLine.Own ?? "-") + "\t" + ModeWords.Api.ToString(CultureInfo.InvariantCulture) + "\t" + Server);
                continue;
            }
            outLines.Add(raw);
            if (s is null)
            {
                throw new InvalidDataException("a step before any scenario: " + raw);
            }
            s.Step(f);
            steps++;
            outLines.AddRange(s.TakeLog().Select(l => ">" + l));
        }
        s?.End();
        File.WriteAllText(output, string.Join("\n", outLines) + "\n");
        Console.WriteLine($"sessions (C#): {scenarios} scenarios, {steps} steps");
        return 0;
    }

    private sealed class Scenario(string work)
    {
        private readonly List<string> _log = [];
        private RacerProfile _racer = RacerProfile.Default;
        private string? _build;
        private bool _debug;
        private string? _key;
        private bool _custom;
        private QuickPlaySession? _session;
        private Link? _link;

        public IEnumerable<string> TakeLog()
        {
            var l = _log.ToList();
            _log.Clear();
            if (_session is { } q)
            {
                l.Add("status\t" + Escaped(q.Status));
                l.Add("state\t" + State(q) + (_custom ? " " + CustomState(q) : ""));
            }
            return l;
        }

        public void End()
        {
            if (_session is not null)
            {
                _session.DisposeAsync().AsTask().GetAwaiter().GetResult();
            }
        }

        private static string State(QuickPlaySession q)
        {
            static string O(object? v) => v switch
            {
                null => "-",
                bool b => b ? "1" : "0",
                IFormattable n => n.ToString(null, CultureInfo.InvariantCulture),
                _ => Escaped(v.ToString()),
            };
            var parts = new List<string>
            {
                "id=" + O(q.PlayerId),
                "tag=" + O(q.Tag),
                "server=" + O(q.ServerName),
                "rules=" + O(q.Rules is { } r ? r.Laps + "/" + string.Join(",", r.AllowedMachines) : null),
                "machine=" + O(q.Machine),
                "sent=" + O(q.Sent is { } sent ? sent.Machine + (sent.Custom is null ? "" : "c") : null),
                "lobby=" + O(q.Lobby is { } l ? l.LobbyId + "/" + l.Stage : null),
                "starts=" + O(q.StartsAt is not null),
                "live=" + O(q.Live?.MatchId),
                "vote=" + O(q.CourseVote is { } v ? v.Vote.MatchId + "/" + O(v.Mine) + "/" + (v.Standing is null ? "-" : string.Join(",", v.Standing.Votes)) : null),
                "chosen=" + O(q.CourseChosen?.Course),
                "choice=" + O(q.Choice is { } c ? c.Choose.MatchId + "/" + c.Default.Machine + "/" + O(c.Mine?.Machine) : null),
                "open=" + O(q.ChoiceOpen),
                "race=" + O(q.Race is { } race ? race.Start.MatchId + (race.Spectate ? "/watch" : "") + (race.Rejoin ? "/rejoin" : "") : null),
                "rejoinable=" + O(q.RejoinableRace?.Start.MatchId),
                "leftForGood=" + O(q.LeftForGood?.Start.MatchId),
                "chat=" + O(string.Join("|", q.Chat.Select(m => m.Channel + ":" + m.FromId + ":" + m.Text))),
                "pings=" + O(string.Join(",", q.Pings.OrderBy(p => p.Key, StringComparer.Ordinal).Select(p => p.Key + ":" + p.Value))),
                "watching=" + O(q.Watching),
                "refused=" + O(q.StartsRefused),
                "error=" + O(q.LastError?.Code),
            };
            return string.Join(" ", parts);
        }

        // what a custom visit adds to the state line (QuickPlaySession.Custom.cs)
        private static string CustomState(QuickPlaySession q)
        {
            static string O(object? v) => v switch
            {
                null => "-",
                bool b => b ? "1" : "0",
                IFormattable n => n.ToString(null, CultureInfo.InvariantCulture),
                _ => Escaped(v.ToString()),
            };
            var parts = new List<string>
            {
                "browsing=" + O(q.Browsing),
                "lobbies=" + O(string.Join(",", q.Lobbies.Select(l => l.Id + "/" + l.Name + "/" + l.Players.ToString(CultureInfo.InvariantCulture) +
                    "/" + (l.Locked ? "1" : "0") + "/" + l.Stage))),
                "qp=" + O(q.QuickPlayRules?.StatPack),
                "modes=" + O(string.Join(",", q.OfficialModes.Select(m => m.Name))),
                "left=" + O(q.LeftReason),
                "refusal=" + O(q.LobbyRefusal?.Code),
                "cname=" + O(q.CustomName),
                "locked=" + O(q.CustomLocked),
                "incustom=" + O(q.InCustomLobby),
                "host=" + O(q.IsHost),
                "hostpack=" + O(q.HostPack?.Name),
                "range=" + O(q.MachineSetting is { } r ? r.Low.ToString(CultureInfo.InvariantCulture) + "-" + r.High.ToString(CultureInfo.InvariantCulture) : null),
            };
            return string.Join(" ", parts);
        }

        private static LobbyRules RulesOf(string json) =>
            ((SetLobbyRules)ControlProtocol.DecodeClient("{\"type\":\"setLobbyRules\",\"rules\":" + json + "}")!).Rules;

        private void Log(string line) => _log.Add(line);

        private QuickPlaySession Q => _session ?? throw new InvalidDataException("not connected");

        public void Step(string[] f)
        {
            switch (f[0])
            {
                case "racer":
                    _racer = new RacerProfile(Unescaped(f[1]), int.Parse(f[2], CultureInfo.InvariantCulture), Color(f[3]),
                        int.Parse(f[4], CultureInfo.InvariantCulture), OptInt(f[5]));
                    break;
                case "look":
                    _racer = _racer.WithLook(new MachineLook(int.Parse(f[1], CultureInfo.InvariantCulture), OptInt(f[2]),
                        f[3] == "-" ? null : Color(f[3]), int.Parse(f[4], CultureInfo.InvariantCulture)));
                    break;
                case "custom":
                    var p = f[1].Split(',').Select(x => int.Parse(x, CultureInfo.InvariantCulture)).ToArray();
                    _racer = _racer with
                    {
                        Custom = new CustomMachine(p[0], p[1], p[2], p[3],
                            f[2] == "-" ? null : f[2].Split(',').Select(x => uint.Parse(x, NumberStyles.HexNumber, CultureInfo.InvariantCulture)).ToList()),
                    };
                    break;
                case "nocustom":
                    _racer = _racer with { Custom = null };
                    break;
                case "visit":
                    _custom = f[1] == "custom";
                    break;
                case "config":
                    (_build, _debug, _key) = (Opt(f[1]), Bool(f[2]), Opt(f[3]));
                    break;
                case "connect":
                    Connect();
                    break;
                case "recv":
                    _link!.Text(Unescaped(f[1]));
                    break;
                case "measured":
                    _link!.Measured(f[1], f.Length < 3 || f[2].Length == 0 ? [] : f[2].Split(',').Select(x =>
                    {
                        var kv = x.Split(':');
                        return new RelayRtt(kv[0], kv[1] == "-" ? null : double.Parse(kv[1], CultureInfo.InvariantCulture));
                    }).ToList());
                    break;
                case "close":
                    _link!.End(Unescaped(f[1]));
                    break;
                case "act":
                    Act(f);
                    break;
                default:
                    throw new InvalidDataException("not a step: " + string.Join("\t", f));
            }
        }

        private void Act(string[] f)
        {
            var arg = f.Length > 2 ? f[2] : "";
            var done = f[1] switch
            {
                "voteStart" => Q.VoteStartAsync(Bool(arg)),
                "voteCpuFill" => Q.VoteCpuFillAsync(Bool(arg)),
                "voteCourse" => Q.VoteCourseAsync(int.Parse(arg, CultureInfo.InvariantCulture)),
                "choose" => Q.ChooseMachineAsync(int.Parse(arg, CultureInfo.InvariantCulture)),
                "chat" => Q.ChatAsync(Unescaped(arg)),
                "chatGlobal" => Q.ChatAsync(Unescaped(arg), lobby: false),
                "watch" => Q.WatchAsync(Bool(arg)),
                "leave" => Q.LeaveAsync(),
                "report" => Q.ReportAsync(((RaceReport)ControlProtocol.DecodeClient(
                    "{\"type\":\"raceReport\",\"matchId\":\"\",\"snapshot\":" + arg + "}")!).Snapshot),
                "raceOver" => Q.RaceOverAsync(Bool(arg)),
                "rejoin" => Rejoined(),
                "stop" => Q.DisposeAsync().AsTask(),
                "browse" => Q.BrowseAsync(Bool(arg)),
                "create" => Q.CreateLobbyAsync(Unescaped(arg), RulesOf(f[3]), Opt(f[4])),
                "join" => Q.JoinLobbyAsync(arg, Opt(f[3])),
                "setRules" => Q.SetLobbyRulesAsync(Opt(arg), RulesOf(f[3]), Opt(f[4]), Bool(f[5])),
                "kick" => Q.KickAsync(arg),
                "team" => Q.ChooseTeamAsync(OptInt(arg), Opt(f[3])),
                "startRace" => Q.StartLobbyRaceAsync(),
                "leaveLobby" => Q.LeaveLobbyAsync(),
                _ => throw new InvalidDataException("not an act: " + f[1]),
            };
            done.GetAwaiter().GetResult();
        }

        private Task Rejoined()
        {
            Log("rejoined\t" + (Q.Rejoin() ? "1" : "0"));
            return Task.CompletedTask;
        }

        private void Connect()
        {
            Directory.CreateDirectory(work);
            var settings = new LauncherSettings { Racer = _racer, PlayerKey = _key, RecordReplays = false };
            _session = new QuickPlaySession(settings, work, race =>
                Log("start\t" + race.Start.MatchId + "\t" + _link!.RelayHost(race.Start.Relay) + "\t" + (race.Spectate ? "1" : "0") + "\t" +
                    (race.Rejoin ? "1" : "0") + "\t" + ControlProtocol.Encode(race.Start)),
                racer: () => _racer, build: _build, debug: _debug,
                connect: (server, name, build, debug, key, _) =>
                {
                    _link = new Link(server, Log);
                    _link.Send(new Hello(name, ControlProtocol.Version, build, VoteCounts: true, Debug: debug, StatPacks: true,
                        Pings: true, Notices: true, Key: key, Line: LauncherLine.Own, Modes: ModeWords.Api));
                    return Task.FromResult<ICoordinatorConnection>(_link);
                }) { Custom = _custom };
            var q = _session;
            q.SentHome += t => Log("home\t" + Escaped(t));
            q.Dropped += t => Log("dropped\t" + Escaped(t));
            q.Desynced += t => Log("desynced\t" + Escaped(t));
            q.MachineChosen += m =>
            {
                // the launcher keeps it as the racer's machine (MainViewModel's handler)
                Log("chosen\t" + m.ToString(CultureInfo.InvariantCulture));
                _racer = _racer.WithMachine(m);
            };
            q.Refused += t => Log("refused\t" + Escaped(t));
            q.NewerBuildHinted += () => Log("newer");
            q.NoticeReceived += n => Log("notice\t" + ServerNotice.WordOf(n.Level) + "\t" + Escaped(n.Id) + "\t" + Escaped(n.Text));
            q.NoticesReplayed += list => Log("replayed\t" + list.Count.ToString(CultureInfo.InvariantCulture));
            q.JoinAsync(Server).GetAwaiter().GetResult();
        }
    }
}
