// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// The C# reference for the C++ port's ModePackage.Read (port/native/fzmode/src/read.cpp): one block a package file.
//   oracle-read FILE... | oracle-read --stdin-list < paths
using System.Globalization;
using System.Text;
using Online.Protocol;

CultureInfo.DefaultThreadCurrentCulture = CultureInfo.InvariantCulture;
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var files = new List<string>();
var fromStdin = false;
foreach (var a in args) { if (a == "--stdin-list") fromStdin = true; else files.Add(a); }
using var stdout = Console.OpenStandardOutput();
using var output = new StreamWriter(stdout, new UTF8Encoding(false), 1 << 16) { NewLine = "\n" };
void Line(string t) { output.Write(t); output.Write('\n'); }
static string E(string t) => t.Replace("\\", "\\\\").Replace("\n", "\\n").Replace("\r", "\\r").Replace("|", "\\|");
static string Hex(byte[] b) => Convert.ToHexStringLower(b);
void One(string file)
{
    Line("== " + file);
    var bytes = File.ReadAllBytes(file);
    ModePackage p;
    try { p = ModePackage.Read(bytes); }
    catch (Exception e) { Line($"refused {e.GetType().FullName}: {E(e.Message)}"); return; }
    Line("ok");
    Line($"api {p.Api}");
    Line("name " + E(p.Name));
    Line("badge " + E(p.Badge));
    Line("about " + E(p.About));
    Line($"params {p.Params.Count}");
    foreach (var q in p.Params)
        Line($"P {E(q.Name)}|{E(q.Label)}|{(int)q.Kind}|{q.Type}|{q.Least}|{q.Most}|{q.Step}|{q.Default}|{q.Choices.Count}|{string.Join("|", q.Choices.Select(E))}|{(q.Or is null ? "-null-" : E(q.Or))}|{E(q.Unit)}|{E(q.Rule)}");
    Line($"setups {p.Setups.Count}");
    foreach (var s in p.Setups)
        Line($"S {s.Id} {s.Arguments.Count} {string.Join(" ", s.Arguments.Select(a => (a.FromParam ? "p" : "v") + a.Value))}");
    Line($"lobby {p.LobbyWords.Count}");
    Line("globals " + string.Join(" ", p.Globals));
    Line("seatwords " + string.Join(" ", p.SeatWords));
    Line("teamwords " + string.Join(" ", p.TeamWords));
    Line($"rules {p.Rules.Count}");
    foreach (var r in p.Rules)
        Line($"R {E(r.Label)}|{r.Event}|{r.Locals}|{r.When}|{r.While}|{r.Body}");
    Line($"board {p.Board.Count}");
    foreach (var b in p.Board)
        Line($"B {b.Scope}|{b.Type}|{b.Word}|{E(b.Label)}|{b.Words.Count}|{string.Join("|", b.Words.Select(E))}");
    Line("code " + Hex(p.Code));
    Line("source " + E(p.Source));
    try { Line("write " + Hex(p.Write())); } catch (Exception e) { Line($"write-exception {e.GetType().FullName}: {E(e.Message)}"); }
}
foreach (var f in files) One(f);
if (fromStdin) { string? l; while ((l = Console.In.ReadLine()) != null) if (l.Length > 0) One(l); }
output.Flush();
return 0;
