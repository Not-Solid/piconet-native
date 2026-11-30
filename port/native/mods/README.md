# port/native/mods: the mod library in C++

The Mods page's library for the native program, which has no .NET: a C++20 port of the 0.6.5 launcher's
(`~/projects/release-065/piconet-launcher/net/src/Launcher.Core`, ModOverlay.cs and Files/ModArchive.cs, ModGuard.cs,
ModImport.cs, ModLibrary.cs, ModTree.cs, with what they use). The same Mods folder, read and written both ways:
`Mods/ID/manifest.json` (form 1 and 2), `Mods/ID/store/<sha256>`, `Mods/ID/files/<disc path>` (form 1),
`Mods/ID/picture.png`, `Mods/mods.json`; the same ids, names, defaults, picture choice, left-out kinds, refusal words
and verdict words (ModGuard's are shown to players on hover). A static library (`libmods.a`, Windows `mods.lib`) of
host units: Windows' convention, no program function called. The caller is a C++ host unit (app_mods.cpp).

## What is ported

| C# | C++ (include/mods/, src/) |
|---|---|
| ModEntry, ModArchive (List, Each, Safe, the limits) | archive.h, archive.cpp (the folder reader; zip and 7z through src/archive_raw.h: archive_zip.cpp, archive_7z.cpp, another helper's) |
| ModFileClass, ModVerdict, ModGuard; StatPackImport.CarDataOf | guard.h, guard.cpp |
| StatPackImport (Differences, FileNameOf, the text as StatPackText.Write; as AppState.StatPackOfModAsync runs it: a mod's car data against the disc's, "version 1" added; the core's rows for StatPack.Of's checks) | statpack.h, statpack.cpp |
| Fzgx.Coli ColiSceneReader, ColiTrackReader (what WhatDiffers compares) | src/coli.h, coli.cpp |
| ModFile, ModText, ModPart, ModManifest, InstalledMod, ModLibrary | library.h, library.cpp |
| ExplorerOrder, ModTick, ModTreeNode, ModTree | tree.h, tree.cpp |
| ModRoot, ModSurvey, ModProgress, ModImport (DiscFiles: a Disc the caller fills) | import.h, import.cpp |
| OverlayFile (fzgx::OverlayFile, mod_files.h's), OverlayUse, ModOverlay | overlay.h, overlay.cpp |
| .NET's strings (UTF-16 units, invariant case, char classes), System.Text.Json's reads and writes | src/text.h, text.cpp, json.h |

Reused, not written again: picojson (port/core/third_party), SHA-256 and the pinned files (port/native/disc:
disc_sha256.h, disc_pins_game), the .lz unpacker (port/core fzgx/art.h: `UnpackWhole`, the launcher's AvLz held
exactly: every packed byte decoded and exactly the said size; `Unpack` stops at the size), the car data's blocks
(port/core stat_ranges.h). The runner's own choice among the overlay files stays port/core mod_files.cpp: ModOverlay::Of
gives the lists its Choose takes.

How it is written: a C# record is a struct of the same fields (`ModFile::kind` for Class, `is_new` for New), a static
class a struct of static functions, the names the same. Host paths (folders, the archive) are std::string in the
system's narrow encoding (app_paths.h) opened through std::filesystem; paths in a mod and disc paths are UTF-8 with '/'.
Where the C# compares, sorts, cases or counts UTF-16 units (ExplorerOrder, OrdinalIgnoreCase, NameOf's 60), the C++
does too. What the C# threw past its catch is a return here: `ModImport::Imported{mod, refusal, cancelled}`.

## Use

```cpp
mods::ModLibrary lib(app_mods_folder);                      // app_path(APP_PATH_MODS)
std::vector<mods::InstalledMod> list = lib.Read();          // top first; a mod no list names last, off
auto s = mods::ModImport::Survey(path, mods::DiscFiles(disc));   // s.survey->Tree(), ->OnByDefault(), ->texts
auto r = mods::ModImport::Import(*s.survey, ticks, disc, lib.Folder(), progress, cancelled);  // a worker's thread
list.push_back({*r.mod, lib.Folder() + "/" + r.mod->id, true}); lib.Save(list);  // order, switches, ticks
m.manifest = m.manifest.WithOn(mods::ModTree::Press(row, m.manifest.PartsOn())); lib.Save(list);
lib.Remove(m);
mods::ModOverlay o = mods::ModOverlay::Of(lib.Read());      // o.offline / o.guarded for fzgx::mod_files::Choose
```

The disc is `mods::Disc` (Paths() under files/, Read(path)): the program reads the ISO in place. Import asks
`cancelled` before each file and reports `progress` after each file of a part; a cancelled or failed import removes its
`ID.part` folder and leaves nothing. Not thread-safe on one Mods folder: one import or save at a time.

## Tests

`tests/run.sh [OUT] [name]` (under the house locks) builds and runs them on Linux: the launcher's ModGuardTests,
ModPartsTests, ModTreeTests (on tests/ModListings, the real mods' listings, fac890c), RealModsTests (with MODS_DOWNLOADS,
MODS_DISC, MODS_OUT; needs the zip and 7z readers), the Core half of App/ModsPageTests (test_library.cpp), the mod part
of SecurityImportTests and fuzzing of course files, manifests, lists and paths (test_security.cpp; MODS_FUZZ_SECONDS,
MODS_SANITIZE=1 for ASan and UBSan). Until src/archive_zip.cpp and archive_7z.cpp are in, tests/archive_stub.cpp
stands in ("not readable"); never in src/.

Not ported: ModGuardTests' launch-file halves (GameLaunchFile is the launcher's; the native program hands the overlay to
mod_files directly), ModsPageTests' page and pictures (UI), TheRealModsAsTheirCardsShowThem (UI).

## Not exactly the launcher's (each only for a file no real mod has)

- The case mapping and character classes (text.cpp) cover Latin, Greek, Cyrillic, CJK, kana, Hangul and full-width
  forms; .NET's ICU covers every script. `\d` is ASCII digits. Mod ids lower-case the archive's name with it.
- A manifest's numbers: picojson keeps doubles, so `2.0` reads as 2 where JsonElement.GetInt32 refuses it; a number
  past a double's range makes the file unreadable (this tree's picojson aborts on one, so it is refused first);
  DateTimeOffset.Parse's other forms than the launcher's own "o" are refused. Enum.TryParse's undefined numbers
  ("7") make the manifest unreadable.
- WhatDiffers (only the reason's middle words; Online is OnlyFogDiffers, exact): a placed object's world matrix is
  compared by what makes it (the stored matrix, or position, angles and scale) rather than the matrix .NET composes
  with the platform's sinf. A segment tree deeper than 512 is "not readable" (the C# would overflow its stack).
- Kept from the C#, though odd: a changed course file whose readers run past its end fails the whole import
  ("Not imported: Reading 4 bytes at offset 0x... passes the end (0x...)."), as the launcher's EndOfStreamException did.
- List of an archive: only zip and 7z are opened (by their first bytes); SharpCompress took rar and tar too
  (IsArchive never offered them). Errors inside an import say "Not imported: " and the C++'s words, not .NET's.
- A tree's rows sort stably (List.Sort is not, for 16 rows or more with equal names).

## Build

app/build.sh (MODS_CXX), app/build-win.sh and tools/fastbuild.py compile every src/*.cpp into the static library and
link it after the core: nothing of it is in the program until a unit calls it. Once app_mods.cpp calls ModArchive or
ModImport, the zip and 7z readers must be in src/ (archive_raw.h's six functions), or the link fails.
