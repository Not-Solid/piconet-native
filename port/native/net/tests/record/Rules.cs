// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// Record rules CASES OUT: the launcher's custom lobbies' rules code (Launcher.App 0.6.5: CustomRules, ModeParamRow,
// HostRuleRows, LobbyRulesEditor, CustomLobbiesViewModel) over make_rules.py's cases (rules.cases): each case line, then
// '>' lines of what the C# answers, which test_rules holds ../../custom_rules.cpp to. A row is written as Describe says.
using System.Globalization;
using Launcher.App.ViewModels;
using Online.Protocol;

static class RulesRecord
{
    private static string B(bool b) => b ? "1" : "0";

    private static string E(string? s) => Sessions.Escaped(s);

    private static LobbyRules? Rules(string json) => json == "-" ? null
        : ((SetLobbyRules)ControlProtocol.DecodeClient("{\"type\":\"setLobbyRules\",\"rules\":" + json + "}")!).Rules;

    private static IReadOnlyList<LobbyMode> Modes(string json) =>
        ((LobbyList)ControlProtocol.DecodeServer("{\"type\":\"lobbyList\",\"lobbies\":[],\"modes\":" + json + "}")!).Modes!;

    private static LobbyMode Mode(string json) => Modes("[" + json + "]")[0];

    private static List<int>? Ints(string json) => json == "-" ? null
        : System.Text.Json.JsonSerializer.Deserialize<List<int>>(json);

    public static string Describe(RuleRow r) => r switch
    {
        ValueRule v => $"value|{v.Label}|{v.Value}|{B(v.Marked)}",
        TextRule t => $"text|{t.Label}|{t.Hint}|{N(t.Most)}|{B(t.Secret)}|{t.Text}",
        SwitchRule s => $"switch|{s.Label}|{B(s.On)}",
        ChoiceRule c => $"choice|{c.Label}|{string.Join(";", c.Options)}|{N(c.Selected)}",
        SegmentedRule g => $"segmented|{g.Label}|{string.Join(";", g.Options)}|{N(g.Selected)}",
        StepperRule s => $"stepper|{s.Label}|{N(s.Minimum)}|{N(s.Maximum)}|{N(s.Step)}|{s.Unit}|{N(s.Value)}",
        LapsRule l => $"laps|{l.Label}|{N(l.Maximum)}|{N(l.Value)}|{B(l.Unlimited)}",
        NamedNumberRule n => $"named|{n.Label}|{n.Named}|{B(n.IsNamed)}|{N(n.Minimum)}|{N(n.Maximum)}|{N(n.Step)}|{n.Unit}|{N(n.Value)}",
        RangeRule g => $"range|{g.Label}|{N(g.Minimum)}|{N(g.Maximum)}|{N(g.Low)}|{N(g.High)}",
        CourseRule c => $"course|{c.Label}|{N(c.Selected)}|{N(c.Course)}|{B(c.Picking)}|{N(c.Picker.Cards.Count)}",
        GameModeRule m => $"mode|{m.Label}|{string.Join(";", m.Options)}|{N(m.Selected)}|{string.Join(";", m.Choices.Select(c => c.About))}",
        PackRule p => $"pack|{p.Label}|{string.Join(";", p.Options)}|{N(p.Selected)}",
        _ => "?" + r.GetType().Name,
    } + (r.Note.Length > 0 ? "|note=" + r.Note : "");

    private static string N(int v) => v.ToString(CultureInfo.InvariantCulture);

    private static string Groups(IReadOnlyList<RuleGroup> groups) =>
        string.Join("\t", groups.Select(g => "[" + (g.Heading ?? "") + "/" + B(g.Later) + "]\t" + string.Join("\t", g.Rows.Select(Describe))));

    public static int Run(string casesPath, string output)
    {
        var lines = new List<string> { "# Launcher.App " + typeof(CustomRules).Assembly.GetName().Version + "'s custom lobbies' rules over " +
            Path.GetFileName(casesPath) + ": each case, then '>' lines of what the C# answers" };
        var cases = 0;
        foreach (var raw in File.ReadAllLines(casesPath))
        {
            if (raw.Length == 0 || raw[0] == '#')
            {
                continue;
            }
            lines.Add(raw);
            cases++;
            lines.AddRange(Case(raw.Split('\t')).Select(l => ">" + l));
        }
        // (a lone surrogate, as a compile error names one character of a pair, is written as U+FFFD, as fzmode writes it)
        File.WriteAllText(output, string.Join("\n", lines) + "\n", new System.Text.UTF8Encoding(false, false));
        Console.WriteLine($"rules (C#): {cases} cases");
        return 0;
    }

    private static IEnumerable<string> Case(string[] f)
    {
        switch (f[0])
        {
            case "summary":
                return [E(CustomRules.Summary(Rules(f[1]), Rules(f[2])))];
            case "all":
                return CustomRules.AllRules(Rules(f[1]), Rules(f[2])).Select(g => E(Groups([g])));
            case "said":
                return [E(CustomRules.Said(f[1], Rules(f[2])!, Rules(f[3])))];
            case "value":
                return [E(CustomRules.ValueText(HostRules.Named(f[1])!, Rules(f[2]), Rules(f[3])))];
            case "params":
            {
                var m = Mode(f[1]);
                return [E(CustomRules.ParamsLine(m.Params, m.Values, m.PackParam))];
            }
            case "courses":
                return [E(CustomRules.CoursesLine(Ints(f[1])))];
            case "machines":
                return [E(CustomRules.MachinesLine(Ints(f[1])))];
            case "row":
            {
                var s = ((LobbyList)ControlProtocol.DecodeServer("{\"type\":\"lobbyList\",\"lobbies\":[" + f[1] + "]}")!).Lobbies[0];
                var r = CustomLobbiesViewModel.Row(s, Rules(f[2]));
                return [E(string.Join("|", r.Id, r.Name, r.Host, r.Count, B(r.Locked), r.Stage, B(r.Racing), r.Rules))];
            }
            case "stage":
                return [CustomLobbiesViewModel.StageText(f[1])];
            case "refusal":
                return [CustomLobbiesViewModel.RefusalText(f[1])];
            case "left":
                return [CustomLobbiesViewModel.LeftText(f.Length > 1 ? f[1] : "")];
            case "default":
                return [E(CustomLobbiesViewModel.DefaultName(f.Length > 1 ? f[1] : ""))];
            case "paramtext":
            {
                var m = Mode(f[1]);
                var i = int.Parse(f[2], CultureInfo.InvariantCulture);
                return [E(ModeParamRow.Text(m.Params![i], int.Parse(f[3], CultureInfo.InvariantCulture), i == m.PackParam))];
            }
            case "paramrow":
            {
                var m = Mode(f[1]);
                var i = int.Parse(f[2], CultureInfo.InvariantCulture);
                var row = new ModeParamRow(m.Params![i], int.Parse(f[3], CultureInfo.InvariantCulture), i == m.PackParam);
                return [E(Describe(row.Row) + "\t" + N(row.Value) + "\t" + B(row.FileChosen))];
            }
            case "editor":
                return Editor(f);
            case "modefile":
                return ModeFile(Launcher.Core.HostModeFile.Of(U(f[1])));
            default:
                throw new InvalidDataException("not a case: " + f[0]);
        }
    }

    // a TEXT field back (make_rules.py X: \\ \t \n \r)
    private static string U(string s)
    {
        var b = new System.Text.StringBuilder();
        for (var i = 0; i < s.Length; i++)
        {
            if (s[i] == '\\' && i + 1 < s.Length)
            {
                var c = s[++i];
                b.Append(c switch { 't' => '\t', 'n' => '\n', 'r' => '\r', _ => c });
            }
            else
            {
                b.Append(s[i]);
            }
        }
        return b.ToString();
    }

    private static string L(IEnumerable<int>? list) => list is null ? "-" : string.Join(";", list.Select(N));

    // HostModeFile.Of's answer: why none, or the mode as the host's panel reads it
    private static IEnumerable<string> ModeFile((Launcher.Core.HostModeFile? File, string? Problem) read)
    {
        if (read.File is not { } f)
        {
            return ["problem\t" + E(read.Problem)];
        }
        var t = f.Terms;
        var text = f.Text.Length <= 400 ? f.Text : f.Text[..200] + "..." + f.Text[^200..];
        return [
            "file\t" + E(f.Name) + "|" + E(f.Badge) + "|" + E(f.About),
            "text\t" + N(f.Text.Length) + "\t" + E(text),
            .. f.Params.Select(p => "param\t" + string.Join("|", p.Name, p.Label, N((int)p.Kind), N((int)p.Type), N(p.Least), N(p.Most),
                N(p.Step), N(p.Default), string.Join(";", p.Choices), p.Or ?? "-", p.Unit, p.Rule)),
            "terms\t" + (t.PackParam is { } pp ? N(pp) : "-") + "|" + string.Join(";", t.Rules().Select(r => r.Key + "=" + N(r.Value))) + "|" +
                (t.Racers is { } r ? N(r.Least) + "-" + N(r.Most) : "-") + "|" + L(t.Courses) + "|" + L(t.Machines) + "|" + B(t.CustomsOff),
        ];
    }

    private static IEnumerable<string> Editor(string[] f)
    {
        var editor = new LobbyRulesEditor(Rules(f[1]), Rules(f[2]), Modes(f[3]), f[4], f[5] == "1", f[6] == "1");
        var qp = Rules(f[2]);
        var said = new List<string>();
        void State(string step)
        {
            said.Add("step\t" + E(step));
            said.Add("create\t" + E(Groups(editor.CreateGroups)));
            said.Add("lobby\t" + E(Groups(editor.LobbyGroups)));
            said.Add("rules\t" + E(Groups(editor.RuleGroups)));
            said.Add("sent\t" + ControlProtocol.Encode(new SetLobbyRules(null, editor.Rules)));
            said.Add("summary\t" + E(editor.Summary));
            said.Add("mode\t" + E(Describe(editor.ModeRow)) + "\t" + B(editor.ModeRow.FileChosen) + "\t" + B(editor.ModeRow.ServedChosen) +
                "\t" + E(editor.ModeRow.Chosen?.Name));
            said.Add("name\t" + E(editor.Name) + "\t" + B(editor.NameValid) + "\t" + B(editor.Picking) + "\t" + B(editor.PackFileShown));
        }
        State("");
        var steps = f.Length > 7 && f[7].Length > 0 ? f[7].Split(';') : [];
        foreach (var step in steps)
        {
            var (what, value) = (step[..step.IndexOf('=', StringComparison.Ordinal)], step[(step.IndexOf('=', StringComparison.Ordinal) + 1)..]);
            int V() => int.Parse(value, CultureInfo.InvariantCulture);
            if (what == "mode")
            {
                editor.ModeRow.Selected = V();
            }
            else if (what == "file")
            {
                var (file, problem) = Launcher.Core.HostModeFile.Of(U(f[8 + V()]));
                editor.ModeRow.Take(file, problem);
            }
            else if (what.StartsWith("param:", StringComparison.Ordinal))
            {
                var i = int.Parse(what[6..], CultureInfo.InvariantCulture);
                if (i < editor.ParamRows.Count)
                {
                    Set(editor.ParamRows[i].Row, V());
                }
            }
            else if (what.StartsWith("rule:", StringComparison.Ordinal))
            {
                Set(editor.Rule(what[5..]), V());
            }
            else if (what == "fixed")
            {
                if (editor.CourseRow.Picker.Cards.FirstOrDefault(c => c.Course == V()) is { } card)
                {
                    editor.CourseRow.Picker.Pick(card);
                }
            }
            else if (what == "name")
            {
                editor.NameRow.Text = value;
            }
            else if (what == "password")
            {
                editor.PasswordRow.Text = value;
            }
            else if (what == "locked")
            {
                editor.LockedRow.On = V() != 0;
            }
            State(step);
        }
        _ = qp;
        return said;
    }

    private static void Set(RuleRow row, int v)
    {
        switch (row)
        {
            case SwitchRule s:
                s.On = v != 0;
                break;
            case ChoiceRule c:
                c.Selected = v;
                break;
            case SegmentedRule g:
                g.Selected = v;
                break;
            case CourseRule c:
                c.Selected = v;
                break;
            case StepperRule s:
                s.Value = v;
                break;
            case LapsRule l when v == 0:
                l.Unlimited = true;
                break;
            case LapsRule l:
                l.Unlimited = false;
                l.Value = v;
                break;
            case NamedNumberRule n when v < 0:
                n.IsNamed = true;
                break;
            case NamedNumberRule n:
                n.IsNamed = false;
                n.Value = v;
                break;
        }
    }
}
