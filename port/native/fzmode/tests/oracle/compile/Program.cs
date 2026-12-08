// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// The C# reference ("oracle") for the C++ port of the .fzmode compiler: one block per file, see README in report.
//   oracle [--list] FILE...          compile each FILE
//   oracle [--list] --stdin-list     compile each path read from stdin (one per line)
using System.Globalization;
using System.Text;
using Online.Protocol;

CultureInfo.DefaultThreadCurrentCulture = CultureInfo.InvariantCulture;
CultureInfo.DefaultThreadCurrentUICulture = CultureInfo.InvariantCulture;
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
CultureInfo.CurrentUICulture = CultureInfo.InvariantCulture;

var list = false;
var fromStdin = false;
var files = new List<string>();
var options = true;
string? library = null;
for (var ai = 0; ai < args.Length; ai++)
{
    var arg = args[ai];
    if (options && arg == "--library" && ai + 1 < args.Length) { library = File.ReadAllText(args[++ai]); continue; }
    if (options && arg == "--") { options = false; continue; }
    if (options && arg == "--list") { list = true; continue; }
    if (options && arg == "--stdin-list") { fromStdin = true; continue; }
    files.Add(arg);
}
if (files.Count == 0 && !fromStdin)
{
    Console.Error.WriteLine("usage: oracle [--list] FILE... | oracle [--list] --stdin-list < paths");
    return 2;
}

using var stdout = Console.OpenStandardOutput();
using var output = new StreamWriter(stdout, new UTF8Encoding(false), 1 << 16) { NewLine = "\n", AutoFlush = false };

void Line(string text)
{
    output.Write(text);
    output.Write('\n');
}

static string Escape(string text) =>
    text.Replace("\\", "\\\\", StringComparison.Ordinal)
        .Replace("\n", "\\n", StringComparison.Ordinal)
        .Replace("\r", "\\r", StringComparison.Ordinal);

void One(string file)
{
    Line("== " + file);
    string text;
    try
    {
        text = File.ReadAllText(file);
    }
    catch (Exception error)
    {
        Line($"unreadable {error.GetType().FullName}: {Escape(error.Message)}");
        return;
    }
    ModeCompilation result;
    try
    {
        result = library is null ? ModeCompiler.Compile(text) : ModeCompiler.Compile(text, library);
    }
    catch (Exception error)
    {
        Line($"exception {error.GetType().FullName}: {Escape(error.Message)}");
        return;
    }
    Line(string.Create(CultureInfo.InvariantCulture, $"errors {result.Errors.Count}"));
    foreach (var e in result.Errors)
    {
        Line("E " + Escape(e));
    }
    Line(string.Create(CultureInfo.InvariantCulture, $"warnings {result.Warnings.Count}"));
    foreach (var w in result.Warnings)
    {
        Line("W " + Escape(w));
    }
    Line(string.Create(CultureInfo.InvariantCulture, $"budget {result.Budget}"));
    Line("hash " + (result.Hash ?? "-"));
    Line("share " + (result.ShareCode ?? "-"));
    Line("package " + (result.Package is { } p ? Convert.ToHexStringLower(p) : "-"));
    if (list && result.Package is { } package)
    {
        Line("listing");
        try
        {
            var listing = ModeDisassembler.List(package);
            output.Write(listing);
            if (listing.Length > 0 && !listing.EndsWith('\n'))
            {
                output.Write('\n');
            }
        }
        catch (Exception error)
        {
            Line($"listing-exception {error.GetType().FullName}: {Escape(error.Message)}");
        }
        Line("end listing");
    }
}

foreach (var file in files)
{
    One(file);
}
if (fromStdin)
{
    string? path;
    while ((path = Console.In.ReadLine()) != null)
    {
        if (path.Length > 0)
        {
            One(path);
        }
    }
}
output.Flush();
return 0;
