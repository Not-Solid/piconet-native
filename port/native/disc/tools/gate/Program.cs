// DiscGate: the 0.6.5 launcher's disc checks from the command line, in the key=value lines of tools/disccheck.c.
//   refusal FILE                     DiscPrep.Refusal (DiscCheck's first look)
//   prepare FILE DATA [BUNDLE]       DiscPrep.Prepare into DATA (a new scratch folder; removed after unless --keep),
//                                    the result and the record it wrote
//   canonical FILE                   DiscImage.Open, Table, CanonicalTable
//   kind FILE                        DiscImage.Kind
//   hashfolder GAMEDIR               DiscPrep.HashFolder (every file read)
//   status DATA [BUNDLE]             DiscPrep.Status of a data folder (the prepared game's cheap check)
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
using System.Security.Cryptography;
using System.Text.Json;
using Launcher.Core;

static void Verdict(DiscPrepResult r) =>
    Console.Write($"outcome={r.Outcome}\nmessage={r.Message}\nfile={r.File ?? ""}\n");

var what = args.Length > 1 ? args[0] : "";
var path = args.Length > 1 ? args[1] : "";
switch (what)
{
    case "kind":
        Console.WriteLine($"kind={DiscImage.Kind(path)}");
        return 0;
    case "refusal":
        if (DiscPrep.Refusal(path) is { } refused)
        {
            Console.WriteLine("refusal=yes");
            Verdict(refused);
            Console.WriteLine($"status={DiscCheck.Check(path)}");
            return 1;
        }
        Console.WriteLine("refusal=none");
        Console.WriteLine($"status={DiscCheck.Check(path)}");
        return 0;
    case "canonical":
    {
        using var image = DiscImage.Open(path);
        var (files, folders) = image.Table();
        var table = DiscImage.CanonicalTable(files.Select(f => (f.Path, f.Length)), folders, DiscPins.Game.FilesAt);
        Console.Write($"files={files.Count}\nfolders={folders.Count}\ncanonical_size={table.Length}\ncanonical_sha256={Convert.ToHexStringLower(SHA256.HashData(table))}\n");
        return 0;
    }
    case "hashfolder":
    {
        var (folder, filesSha, bytes) = DiscPrep.HashFolder(path);
        Console.Write($"files_sha256={filesSha}\nfolder_sha256={folder}\nfiles_bytes={bytes}\n");
        return 0;
    }
    case "status":
    {
        var st = DiscPrep.Status(path, args.Length > 2 ? args[2] : null);
        Console.Write($"state={st.State}\nstatus={st.Message}\nstatus_file={st.File ?? ""}\n");
        return st.State == PreparedState.Ready ? 0 : 1;
    }
    case "prepare":
    {
        var data = args[2];
        var bundle = args.Length > 3 && args[3] != "--keep" ? args[3] : null;
        var keep = args.Contains("--keep");
        if (Directory.Exists(data))
        {
            Console.Error.WriteLine($"gate: {data} exists (a new folder each run)");
            return 2;
        }
        var clock = System.Diagnostics.Stopwatch.StartNew();
        var r = DiscPrep.Prepare(path, data, bundle);
        Verdict(r);
        var record = DiscPrep.RecordFile(data);
        if (r.Ready && File.Exists(record))
        {
            using var doc = JsonDocument.Parse(File.ReadAllBytes(record));
            var root = doc.RootElement;
            Console.Write($"content_sha256={root.GetProperty("content_sha256").GetString()}\nfiles_sha256={root.GetProperty("files_sha256").GetString()}\n" +
                $"folder_sha256={r.FolderSha256}\nfiles_bytes={root.GetProperty("files_bytes").GetInt64()}\ntotal_bytes={root.GetProperty("bytes").GetInt64()}\n" +
                $"files={root.GetProperty("files").GetInt32()}\n");
        }
        Console.Error.WriteLine($"gate: {clock.Elapsed.TotalSeconds:0.0} s");
        if (!keep && Directory.Exists(data))
        {
            Directory.Delete(data, recursive: true);
        }
        return r.Ready ? 0 : 1;
    }
}
Console.Error.WriteLine("DiscGate refusal|prepare|canonical|kind|hashfolder PATH ...");
return 2;
