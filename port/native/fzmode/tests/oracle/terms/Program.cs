// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// The C# reference for the C++ port's match start and terms (port/native/fzmode tests/terms_dump.cpp prints the same):
//   termsoracle FILE... | termsoracle --stdin-list < paths
// For each file that compiles: LapsFor, and over a spread of parameter and team vectors ValuesRefusal, Start().ToJson(),
// ModeTerms.Of() in full, LapsFor with the values, ModeMachines.Of over a spread. First a block "== machines-spread".
using System.Globalization;
using System.Text;
using Online.Protocol;

CultureInfo.DefaultThreadCurrentCulture = CultureInfo.InvariantCulture;
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;

var files = new List<string>();
var fromStdin = false;
foreach (var a in args)
{
    if (a == "--stdin-list") fromStdin = true; else files.Add(a);
}
using var stdout = Console.OpenStandardOutput();
using var o = new StreamWriter(stdout, new UTF8Encoding(false), 1 << 16) { NewLine = "\n" };

static string Esc(string s) => s.Replace("\\", "\\\\").Replace("\n", "\\n").Replace("\r", "\\r");
static string N(int? v) => v is { } x ? x.ToString(CultureInfo.InvariantCulture) : "null";
static string B(bool? v) => v is { } x ? (x ? "true" : "false") : "null";
static string L(IEnumerable<int>? v) => v is null ? "null" : "[" + string.Join(",", v.Select(x => x.ToString(CultureInfo.InvariantCulture))) + "]";
static string LN(IEnumerable<int?>? v) => v is null ? "null" : "[" + string.Join(",", v.Select(N)) + "]";
static string S(string? s) => s is null ? "null" : "\"" + Esc(s) + "\"";
static string Ex(Exception e) => "exception " + e.GetType().Name + ": " + Esc(e.Message);

static uint Next(ref uint s)
{
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

void Machines(string head, ModeMachineRule rule)
{
    var teamsList = new List<int>();
    var placesList = new List<int?>();
    for (var i = 0; i < 30; i++)
    {
        teamsList.Add(i % 3);
        placesList.Add(i % 4 == 3 ? null : (i * 5) % 7);
    }
    var allowedAll = Enumerable.Range(0, 41).ToList();
    foreach (var seats in new[] { 0, 3, 30 })
    foreach (var teams in new List<int>?[] { null, teamsList, [1] })
    foreach (var places in new List<int?>?[] { null, placesList })
    foreach (var allowed in new List<int>[] { allowedAll, [7], [] })
    {
        var k = 0;
        Func<int, int> draw = n => (k++ * 7 + 3) % n;
        string line;
        try
        {
            line = LN(ModeMachines.Of(rule, seats, teams, places, allowed, draw));
        }
        catch (Exception e)
        {
            line = Ex(e);
        }
        o.WriteLine($"{head} seats {seats} teams {L(teams)} places {LN(places)} allowed {allowed.Count}: {line}");
    }
}

o.WriteLine("== machines-spread");
foreach (var way in Enum.GetValues<ModeMachineWay>())
{
    foreach (var entries in new List<int>[] { [5], [ModeMachines.Own, ModeMachines.Random, 5, 40, 12], [ModeMachines.Random], [3, ModeMachines.Own] })
    {
        Machines($"machines {way} {L(entries)}", new ModeMachineRule(way, entries));
    }
}

void Terms(string head, ModePackage mode, List<int>? values)
{
    ModeTerms t;
    try
    {
        t = ModeTerms.Of(mode, values);
    }
    catch (Exception e)
    {
        o.WriteLine($"{head} terms {Ex(e)}");
        return;
    }
    o.WriteLine($"{head} terms solo {B(t.Solo)} cpusAllowed {B(t.CpusAllowed)} cpusAlways {B(t.CpusAlways)} cpuFill {t.CpuFill} cpuLevel {N(t.CpuLevel)} boostStart {B(t.BoostStart)} finishLimit {N(t.FinishLimit)} minesRespawn {N(t.MinesRespawn)}");
    o.WriteLine($"{head} terms course {N(t.Course)} courses {L(t.Courses)} racers {(t.Racers is { } r ? N(r.Least) + "-" + N(r.Most) : "null")} machines {L(t.Machines)} customsOff {B(t.CustomsOff)} machineRule {(t.MachineRule is { } m ? m.Way + " " + L(m.Entries) : "null")} setting {(t.Setting is { } st ? N(st.Low) + "-" + N(st.High) : "null")}");
    o.WriteLine($"{head} terms pack {S(t.Pack)} mixedPacks {B(t.MixedPacks)} teams {(t.Teams is { } tm ? N(tm.Least) + "-" + N(tm.Most) : "null")} packFromFile {B(t.PackFromFile)} packParam {N(t.PackParam)}");
    o.WriteLine($"{head} terms laps {string.Join(",", Enumerable.Range(0, 51).Select(c => N(t.Laps(c))))}");
    try
    {
        o.WriteLine($"{head} terms rules {string.Join(" ", t.Rules().Select(kv => kv.Key + "=" + N(kv.Value)))}");
    }
    catch (Exception e)
    {
        o.WriteLine($"{head} terms rules {Ex(e)}");
    }
    var counts = new List<string>();
    foreach (var lobby in new[] { 0, 1, 2, 3, 4, 5, 6, 30, 31 })
    {
        try
        {
            counts.Add(N(t.TeamCount(lobby)));
        }
        catch (Exception e)
        {
            counts.Add(Ex(e));
        }
    }
    o.WriteLine($"{head} terms teamcount {string.Join(",", counts)}");
    foreach (var racers in new[] { 0, 1, 2, 3, 8, 30 })
    foreach (var held in new[] { 0, 1, 2, 3, 30 })
    {
        if (t.Refusal(racers, held) is { } why)
        {
            o.WriteLine($"{head} terms refusal {racers} {held} {Esc(why)}");
        }
    }
    if (t.MachineRule is { } rule)
    {
        Machines($"{head} terms machinesOf", rule);
    }
}

void One(string file)
{
    o.WriteLine("== " + file);
    ModeCompilation c;
    try
    {
        c = ModeCompiler.Compile(File.ReadAllText(file));
    }
    catch (Exception e)
    {
        o.WriteLine(Ex(e));
        return;
    }
    if (c.Mode is not { } mode)
    {
        o.WriteLine("no package");
        return;
    }
    var p = mode.Params;
    o.WriteLine($"params {p.Count}");
    var vectors = new List<(string Name, List<int>? Values)> { ("null", null), ("defaults", [.. p.Select(x => x.Default)]) };
    if (p.Count > 0)
    {
        vectors.Add(("least", [.. p.Select(x => x.Least)]));
        vectors.Add(("top", [.. p.Select(x => x.Top)]));
        vectors.Add(("most", [.. p.Select(x => x.Most)]));
        for (var i = 0; i < p.Count; i++)
        {
            if (p[i].Unset is { } unset)
            {
                var v = p.Select(x => x.Default).ToList();
                v[i] = unset;
                vectors.Add(($"unset{i}", v));
            }
        }
        for (var k = 0; k < 3; k++)
        {
            var s = 0x9E3779B9u ^ (uint)(k + 1) * 2654435761u;
            var v = new List<int>();
            foreach (var x in p)
            {
                var r = Next(ref s);
                if (x.Type == ModeType.Real)
                {
                    v.Add((r % 4) switch { 0 => x.Least, 1 => x.Default, 2 => x.Top, _ => x.Most });
                }
                else
                {
                    long step = Math.Max(x.Step, 1);
                    var count = ((long)x.Top - x.Least) / step;
                    v.Add(count < 0 ? x.Least : (int)(x.Least + step * (long)(r % (ulong)(count + 1))));
                }
            }
            vectors.Add(($"random{k}", v));
        }
        var outside = p.Select(x => x.Default).ToList();
        outside[0] = unchecked(p[0].Most + 1);
        vectors.Add(("outside", outside));
        vectors.Add(("short", [.. p.Select(x => x.Default).Take(p.Count - 1)]));
    }
    vectors.Add(("long", [.. p.Select(x => x.Default), 0]));
    o.WriteLine("lapsfor " + string.Join(",", Enumerable.Range(0, 51).Select(course => N(mode.LapsFor(course)))));
    var teamVectors = new List<(string, List<int>?)>
    {
        ("none", null), ("pairs", [0, 1, 0, 1]), ("empty", []), ("thirty", [.. Enumerable.Range(0, 30).Select(i => i % 29)]),
        ("bad", [30]), ("over", [.. Enumerable.Range(0, 31).Select(_ => 0)]), ("negative", [-1]),
    };
    foreach (var (name, values) in vectors)
    {
        var head = "v " + name + " " + L(values);
        o.WriteLine($"{head} refusal {(values is null ? "-" : S(mode.ValuesRefusal(values)))}");
        foreach (var (tname, teams) in name == "defaults" ? teamVectors : teamVectors.Take(1))
        {
            string start;
            try
            {
                start = mode.Start(values, teams).ToJson();
            }
            catch (Exception e)
            {
                start = Ex(e);
            }
            o.WriteLine($"{head} start {tname} {start}");
        }
        var laps = new List<string>();
        for (var course = 0; course <= 50; course++)
        {
            try
            {
                laps.Add(N(mode.LapsFor(course, values)));
            }
            catch (Exception e)
            {
                laps.Add(Ex(e));
                break;
            }
        }
        o.WriteLine($"{head} lapsfor {string.Join(",", laps)}");
        Terms(head, mode, values);
    }
}

foreach (var f in files) One(f);
if (fromStdin)
{
    string? line;
    while ((line = Console.ReadLine()) is not null)
    {
        if (line.Length > 0) One(line);
    }
}
o.Flush();
return 0;
