// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
using System.Security.Cryptography;
using System.Text;

namespace Online.Protocol;

/// <summary>Harness only: writes every source text given to ModeCompiler's public Compile entry points to
/// $FZMODE_DUMP_DIR (std/ for Compile(source), library/ for Compile(source, library) with the library text in
/// libraries/), one file per unique content, named by the first 16 hex digits of the UTF-8 bytes' sha256.</summary>
internal static class ModeDumpHook
{
    private static readonly string? Folder = Environment.GetEnvironmentVariable("FZMODE_DUMP_DIR");
    private static readonly object Gate = new();
    private static readonly UTF8Encoding Strict = new(false, true);

    public static string Dump(string source, string? library)
    {
        if (Folder is null)
        {
            return source;
        }
        lock (Gate)
        {
            var sha = Save(Path.Combine(Folder, library is null ? "std" : "library"), source);
            File.AppendAllText(Path.Combine(Folder, "calls.tsv"), (library is null ? "std" : "library") + "\t" + sha + "\n");
            if (library is not null)
            {
                var lib = Save(Path.Combine(Folder, "libraries"), library);
                File.AppendAllText(Path.Combine(Folder, "library-calls.tsv"), sha + "\t" + lib + "\n");
            }
        }
        return source;
    }

    private static string Save(string folder, string text)
    {
        Directory.CreateDirectory(folder);
        byte[] bytes;
        string note = "";
        try
        {
            bytes = Strict.GetBytes(text);
        }
        catch (EncoderFallbackException)
        {
            bytes = Encoding.UTF8.GetBytes(text);
            note = "invalid-utf16";
        }
        if (text.StartsWith('﻿'))
        {
            note += (note.Length > 0 ? "," : "") + "leading-bom";
        }
        var sha = Convert.ToHexStringLower(SHA256.HashData(bytes))[..16];
        var path = Path.Combine(folder, sha + ".fzmode");
        if (!File.Exists(path))
        {
            File.WriteAllBytes(path, bytes);
            if (note.Length > 0)
            {
                // ReadAllText would not give the same string back (a BOM is stripped, a lone surrogate replaced)
                File.AppendAllText(Path.Combine(Folder!, "not-round-trip.tsv"), sha + "\t" + note + "\n");
            }
        }
        return sha;
    }
}
