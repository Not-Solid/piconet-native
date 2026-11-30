# M2DISC: the disc checks in C, and the 0.6.5 prepared folder accepted (milestone M2, first start alone)

Branch `native/m2disc` (worktree `~/projects/native-dev/wt-m2disc`), from `native/dev` de16cd09. Local only.
Plan: scratchpad `launcherport/PLAN.md` (M2); research: `nativeinfra/FINDINGS.md` section 3.

The owner has not chosen between copying the game's files out of the image (as the launcher's DiscPrep does) and
checking the image once and reading it at run time (nod). This branch builds what both need; neither is chosen.

## What is here (port/native/disc)

| File | What | From (Launcher.Core, release-065 6907a9a) |
|---|---|---|
| `disc_source.h` | the one interface the checks read through: the 5 system files by number, a table file by entry; three failure kinds (DISC_ENDS / DISC_LIMIT / DISC_IO = InvalidData / DiscLimit / IOException) | - |
| `disc_image.c` | the file's kind by its first bytes; the plain ISO/GCM block reader (`disc_iso_raw`, the exact-parity fallback); the image's layout over any block reader (`disc_image_source`) | `DiscImage.cs` (Kind, Open, the constructor, Part, DolSize, Read) |
| `disc_folder.c` | a game folder as a source; written words put back to stock on every read (`disc_words_restore`, also used by app_disc.c); `.orig` preferred for a hand-extracted folder | Refresh's word reversal, read only |
| `disc_table.c` | TableOf, Table (a path twice, case-insensitive), CanonicalTable | `DiscImage.Table.cs`, `DiscImage.cs` Table() |
| `disc_check.c` | Refusal (kind, id, disc, revision), DiscCheck's page status, the whole check (Extract without writing, a sink sees every file's bytes), ContentDigest, FolderDigest | `DiscPrep.Game.cs`, `DiscPrep.Copy.cs`, `DiscPrep.Words.cs`, `DiscPrep.Record.cs`, `DiscCheck.cs` |
| `disc_record.cpp`, `disc_prepared.c` | prepared.json read (picojson, the core's), the prepared folder found (data folder / recomp-game / game folder), Status (record, named files, Unexpected, Emptied) | `DiscPrep.Record.cs`, `DiscPrep.Status.cs` |
| `disc_sha256.c` | SHA-256: BCrypt on Windows (pseudo-handle, no provider opened), mbed TLS 2.28.0 on Linux (Dolphin's vendored copy, `MBEDTLS_DIR`; the same library the Linux TLS plan uses). port/core's `Sha256Hex` is one-shot only, so not used | - |
| `DiscPins.json`, `tools/mkpins.py` | the launcher's pins copied unchanged (last changed 44ffe51, 0.5.0); C data generated at build | `DiscPins.json` |
| `tools/disccheck.c`, `build.sh` | the checks from the command line (key=value lines), Linux and Windows | - |
| `tools/gate/` | `DiscGate` (C#, references the launcher's built Launcher.Core.dll in place; no packages), `gate.py`, `win-disccheck.sh` | - |

Not ported (not needed either way, or the launcher's own): the bundle's patch list reader (ExecutableWords; the
check takes the word list instead, e.g. from a record), the preparation's writing (MakeRoom, the lock, staging and
Swap, the record writer), Refresh, Verify/HashFolder (the whole check over a folder source does what Verify does).
Status's words-against-the-bundle compare is left out on purpose: native boots the stock files.

## The native start (port/native/app)

`--disc` (and `--game`, `--build-pipelines --game`) now takes a 0.6.5 launcher's data folder (`C:\Piconet\data`),
its `recomp-game` folder, or a game folder. With a record beside the game folder, `app_disc_open` runs Status (0.4 s
warm on Windows for the live folder: the walk and 4,585 one-byte reads), refuses a damaged or stale folder with the
launcher's sentence, and keeps the record's words: `app_disc_sys_file` and `app_disc_read` put the stock word back
into any bytes read that cover one (checked: the folder must hold the written or the stock word). So `sys/main.dol`
reads as the retail file (SHA-1 421c8810...) and `files/fze.sample.rel` as the stock one. Nothing is ever written.
Without a record the folder is read as before (`main.dol.orig` preferred by app_boot.c).

Build: the disc units are in `app/build.sh`, `app/build-win.sh` and `tools/fastbuild.py` (beside the core, outside
winabi's rewrite on Windows, `bcrypt.lib`); `tools/wincc-lib.sh` and the fast build's signature step get `-I disc`.
This worktree has no `external/protocol` checkout: built with
`FASTBUILD_OUT=~/projects/native-dev/fastbuild-m2disc PROTOCOL_GENERATED=~/projects/native-dev/runner/external/protocol/protocol/generated`
(the same submodule commit 33d9c8c6).

## Facts found on the way

- The real image: `D:\FZero\F-Zero GX (USA).iso`, 1,459,978,240 bytes, SHA-256 a96ad7d7...6dd9 (sha256sum, the
  Linux and the Windows disccheck agree). The live record (`C:\Piconet\data\recomp-game\prepared.json`, 2026-10-20)
  names `R:\Nintendo\Gamecube\F-Zero GX (USA).iso`, the same size (R: is not mounted here). Its header layout words
  are the pinned ones.
- The image's own table (the hand-extracted `D:\FZero\release-060\work\extracted\GFZE01\sys\fst.bin`, 75f27c43...) is
  NOT the canonical one (41cb0f2a..., what DiscPrep writes, the pin, and what Dolphin's DirectoryBlob lays out for the
  recomp). Native from the hand-extracted folder has the retail file places; from a 0.6.5 prepared folder the canonical
  ones. In a 900-frame demo race the traces are identical; the arena differs in 4,705 words: the 4,605 file places
  of the FST at the top of memory and 100 copies of places (the game's file infos, 0x813AE330 on, and three words
  in .data/.bss). For any RAM comparison of native against the recomp, the prepared folder is the closer one.
- The live record holds 5 words (pin, linked, sound_queue, present_copy in main.dol; mainrel-pad in fze.sample.rel),
  from an older bundle: the installed 0.6.5 bundle's `linked`/`sound_queue`/`present_copy` words differ, so the
  launcher's own Status (with that bundle) calls the folder Stale and Refreshes it on its next start. Native does not
  care: it takes every word back.
- picojson keeps the last of two equal keys; .NET's record reader refuses a record with one (ToDictionary). Only a
  hand-made record can tell; not handled.
- The C# Bytes() lets an IOException of the image (a read error in the system area or a named file) out to
  Prepare's catch, which reports it as "could not be written to {dataFolder}" (Failed). The C says "The disc image
  cannot be read: ..." (DamagedImage). Not reachable by the gate (it needs a failing disk).

## Gate (C against the 0.6.5 C#, dotnet 10.0.401 in WSL, nothing restored from the network)

`gate.py` runs both on each case and compares outcome, message, file, DiscCheck status, and when taken the content,
files and folder digests, files bytes, total bytes, file count. The C# side is the real `DiscPrep.Prepare` into a
scratch data folder (1.4 GB written and removed when an image is taken). Cases: the real image (pins only, and with
the installed 0.6.5 bundle's words: the C reads them from the record the C# wrote); 18 small files for the kinds
and the early cuts (RVZ, WIA, GCZ, CISO, WBFS, zip, rar, 7z, Wii, NKit, random, empty, 3 bytes, header cut, header
only, cut in the apploader, before and inside main.dol); missing file, a folder; 32 changed copies of the image (game
id for Europe/Japan/no region/another game, disc 2, revision 1, another title, a byte in each system file, a layout
word (taken), a byte in a pinned file and in line__.bin, a renamed pinned and unpinned file, a colon and a byte past
0x7F in a name, two names equal but for case, a length one byte less, a file turned into a folder, table sizes past
4 and 24 MiB, entry count 0, a file past the end, a folder with a bad end, a byte in an unpinned file (the content
digest), a file moved into filler (a rebuilt image: taken, same digests), cut to 1.2 GB, cut inside the table);
12 Status cases on a C#-prepared folder (as prepared, a byte of main.dol, a named file cut short / missing, record
of format 1 / another disc / cut in half / an end that is no number, an extra file, an unpinned file missing /
emptied, put back).

Results (2026-11-14, logs in `tools/gate/last-linux.txt`, `last-windows.txt`):
- **Linux build: 62 cases, 0 failed** (50 image/file cases + 12 Status cases).
- **Windows build** (`win-disccheck.sh`, Windows paths): 62 cases, 60 identical; the 2 others (missing file, a
  folder) differ only in how the path is spelt inside "There is no disc image at PATH." (`\\wsl.localhost\...` against
  the C#'s `/tmp/...`); outcome and status identical.
- **Linux build with mbedTLS 3.6.7** (2026-11-15, native/netlibs: SHA-256 from the release source in place of
  Dolphin's 2.28): 62 cases, 0 failed.

Other checks: `disccheck folder C:\Piconet\data` (the live prepared folder, read only): status ready, every file
read through the folder source with the words taken back gives the pinned content digest 61b1bb6f... and the
record's folder digest 2b1cafc9.... `disccheck folder ...extracted\GFZE01 --orig`: the same content digest. Windows
BCrypt hashes the 1.46 GB image in 0.98 s (warm), the whole check takes 1.0 s; Linux through /mnt/d 10 s (I/O).

## What is left for M2

1. The owner's choice, then one of:
   - **copy out**: a sink for `disc_check` that writes `files/` into a staging folder as the bytes go by (file_begin
     / file_bytes / file_end already carry the path, the bytes, the hash and the last non-zero byte for the record's
     `ends`), then the system files (boot.bin with the pinned layout, the canonical fst.bin; stock main.dol: native
     needs no words, the 0.6.5 runner would), the record writer (format 2), the lock, free space, the staging rename
     (DiscPrep's MakeRoom/Only/Swap/Recover). About 300 lines.
   - **read in place**: an `app_disc` backend over a `disc_source` (today app_disc reads host files only): the table
     the game sees is the canonical one (`disc_canonical_table`), a read of entry n goes to the image's own place of
     the same path; a small record of the checked image (path, size, mtime, the verdict) so the 1.4 GB check runs
     once. Then nod as a second block reader (`disc_raw` over `nod_disc_open` + the data partition's seek/read, ~80
     lines; `disc_refusal` then takes nod's kinds instead of refusing RVZ/GCZ/WIA/CISO/WBFS). nod is prebuilt for
     Windows in Aurora's deps; a Linux nod was not found here.
2. The picker and progress UI: SDL3's `SDL_ShowOpenFileDialog` gives a UTF-8 path (`disc_fopen` takes UTF-8 on
   Windows); `disc_page_status` + the verdict's sentence for the page; `disc_check` on a worker thread with the
   sink's `progress` (bytes done of total, files done) and its return value to cancel. The sentences say "the
   launcher" (kept for the gate): reword for native when the UI lands.
3. Where native keeps the disc: a first-start setting (the image's path or the prepared folder) and the migration
   from a 0.6.5 install (find `C:\Piconet\data` / the settings' data folder; accepted as it is by this branch).
4. Not M2DISC's: the background pipeline build with progress and the stamp rule, the AVX2 check (M2's other items).

## The image read in place (native/storage-iso, 2026-11-16)

Branch `native/storage-iso` (worktree `~/projects/storage/iso`, from native/dev d0f182ea). The owner's ask: native reads
the ISO directly, if it does not cost read speed. It does not: it ties warm and wins cold (below).

**What.** `app_disc_open(d, PATH)` (app/app_disc.h) takes a plain ISO/GCM file (by its first bytes) as well as the
folders: `disc_refusal` (the kind, the header, the system files' places, GFZE01 disc 1 revision 0; every other kind
refused with the launcher's sentence), then the image's own table (`disc_table_of` checks every file lies inside the
image), then each read at `entry offset + at` through `disc_image_source`'s file read. No second parser: the header and
system files are `disc_image.c`'s, the table check `disc_table.c`'s. `disc_iso_raw` now reads by place (Windows
`ReadFile` with the offset in an OVERLAPPED on one handle, else `pread`; same sentences), so the races' two threads share
the handle with no lock; `disc_iso_map` maps the whole file (`DISC_ISO_MAP=1`). The program's units call the source's
ops through `disc_source_sys_size/_sys_read/_file_read/_free` (disc_image.c): on Windows the program is SysV
(winabi) and a call through `s->ops` from there would not match the library's convention. `app_disc_probe(path, why,
n)` (and `--disc-probe PATH`): the open's checks, a folder's header id, and the executable the boot takes is the
retail one (SHA-1 421c8810...); nothing of the image's 1.4 GB is read. The whole check (`disccheck check` on the ISO
through the new reader) still gives Prepared and the pinned content digest 61b1bb6f... (Windows 2.5 s, Linux 9.8 s).

**Which table.** The image's own (75f27c43..., the retail one), not `disc_canonical_table`: the hand-extracted folder
menu-dev runs today has that table too, so an ISO run is byte-equal to today's folder runs (the file places in the
arena included). A launcher-prepared folder keeps the canonical table (the recomp's places; "Facts found on the way").
The ISO's sys/boot.bin and bi2.bin are byte-equal to the hand-extracted folder's; its main.dol is the retail one
(SHA-1 421c8810..., the folder's main.dol.orig; the folder's main.dol has the pin's 4 bytes). Of files/, the 4,605
table files are byte-equal to the folder's but fze.sample.rel (the folder's copy holds the pin word at 0x104; its
fze.sample.rel.orig is stock); native never opens fze.sample.rel (main.rel is enemy_line/line__.bin; no DVDOpen of it
in any run), so that difference is never read.

**Every reader of disc files** goes through app_disc now (README "A disc image read in place"): the DVD layer, the
system files, music and sound, the menu's art, the core, Aurora's file names (`app_disc_name`), the rays' models
again, the graphics' preparation and the pipeline build (the table listed, not files/ walked: the same 1766 files,
248 MB; `--build-pipelines --game IMAGE` checked, it lists them and stops when stdin closes). Nothing still needs a
folder.

**The launcher's preparation** (Launcher.Core Files/DiscPrep*.cs, 0.6.5) does nothing beyond the copy that native
needs: files/ is the image's files byte for byte (CopyFiles), bi2.bin and apploader.img as they are, then boot.bin with
the 8 layout words set to the pins (for this retail image they are the image's own words already), a canonical fst.bin
made anew (file places only; names and sizes are the image's), the pin and bundle words into main.dol and
fze.sample.rel (native puts every recorded word back, `disc_words_restore`), and recomp-game/prepared.json (the record:
read by native only for the status and the words). No file native reads exists only in the preparation, and nothing
outside sys/ and files/ is game data. So the image alone gives native everything. One case would differ: an image
rebuilt with other places (a moved file is accepted by the check) has other layout words than the pins; native from
the image takes its own header (the table at the top of memory by its own max size), the prepared folder the pinned one.

**Mods.** Native takes no mods today, from a folder or an image: `--module`/`--no-mods` are taken and left, the
launch file's "overlay" is parsed by the core (files_launch.cpp `ReadOverlay`, `Options::overlay`) and the guard is
there (`fzgx::mod_files::Choose`), but nothing lays a file over the disc (the pipeline build says "0 of the mods'
files"). The launcher's design (ModOverlay.cs, ModTree.cs): a list of {disc path under files/, from: a whole host
path, raceSame}, the top mod's file last and kept. Its place in native is app_disc, above the source, so it is the
same for a folder or an image: entry n of an overlaid path read from its `from` file (kept open like a folder's file),
and the table the game sees carrying the overlay's length (the recomp's Dolphin lays a new table; here
`disc_canonical_table` from the names and the new sizes, or the image's own table with the lengths patched: a choice
for that work, with the arena-equality cost of the canonical one noted above). Not built here.

**Byte-equal** (Windows, this branch's program, the same binary on both, menu-dev's Aurora runtime; hidden, muted,
lockstep, blocking draws, picture sums):

| run | from the ISO | from the extracted folder |
|---|---|---|
| a demo race alone (`--race-from race.win --demo --demo-frames 0`, 3000 frames, 2882 steps): trace / states / sums | 82d6216f... / 175fa230... / 698e97a7... | the same three |
| a replay played back (`--config m27-win.json`, a recorded race, 3000 frames, 2051 steps): trace / states / sums | 16464ce5... / ec3c8597... / 2901 of 2901 pictures equal | the same |
| `--race-from race.win` alone (the race waits at its intro: 0 steps), picture sums | 0856f266... | 0856f266... |
| the start check's flow (publish-dev's menu script, 5400 frames, `APP_TRACE_RACES=1`) | each race's trace and states equal or a prefix of the other's (race 1 equal; the race from Solo's 62 steps equal) | |

The start check's flow is not repeatable even folder against folder (the course switches' cuts follow wall time: a
second folder run differed in 4011 of 5192 pictures and in which race came last), so it is compared race by race.
Linux (headless, no Aurora): the demo race's trace and states equal too (5e60a29e... / b9f87f2a...).

**Timings** (Windows, the owner's PC, Defender on as it is, other agents' runs beside; the start check's flow through
wincheck.sh `--paced` (hidden window, 59.94/s, the publish check's menu script, 5400 frames); each cold round a new copy
of the ISO and of the folder made with `robocopy /J` (unbuffered: not in the file cache, never opened before), the
order alternated (round 1 ISO first, 2 folder first, 3 ISO first), each warm run right after on the same copies; 3 cold
and 3 warm runs of each; ms, mean (range)):

| event | ISO cold | folder cold | ISO warm | folder warm |
|---|---|---|---|---|
| the disc opened (`app_disc_open`) | 8 (7-10) | 5 (5-6) | 2 | under 1 |
| the boot's files read (since the process started) | 68 (63-75) | 70 (69-71) | 56 (55-57) | 56 (54-58) |
| the start: the menu on (since the process started) | **1622** (1563-1674) | **2524** (2488-2556) | 1505 (1478-1527) | 1594 (1535-1636) |
| the start's load (the frames that showed nothing) | **665** (650-688) | **1567** (1559-1573) | 581 (576-586) | 638 (622-652) |
| the first Garage swap (the followed seat's machine and pilot) | **5** | **49** (48-49) | 4 | 5 (4-6) |
| CHOOSE's 41 machines loaded | 91 (84-101) | 86 (83-90) | 86 (84-88) | 91 (86-102) |
| the Garage's stand | 2 | 1 | 2 | 1 |
| the race from Solo's load | 62 (57-67) | 63 (57-69) | 58 (54-61) | 65 (60-68) |
| the first course switch's race ready (since made) | 442 (429-467) | 473 (427-510) | 419 (395-448) | 506 (459-548) |
| the course switches' mean (13-14 a run) | 622 (550-690) | 535 (504-592) | 558 (542-579) | 596 (570-641) |
| the graphics' preparation: its list (4,605 files' first bytes) | **500** | **19,700** (19,600-19,900) | 0 (under 50) | 533 (500-600) |
| the graphics' preparation done (s, from its start) | **38-40 s** | **55-60 s** | 37 s | 37-38 s |
| the game's reads: time inside them (all run; of it in opens) | 315 (0) | 1874 (1640) | 154 (0) | 270 (72) |
| the walks' reads (the preparation's) | 643 | 20,301 | 84 | 821 |

The course switches are CPU-bound (the background race's slices) and equal within their noise. The mapped image
(`DISC_ISO_MAP=1`, one cold and one warm run): the same events (menu on 1583 / 1495, start's load 652 / 580), the
game's read time lower (210 / 77) and the walks' higher (785 / 127): no gain, and a map turns a read error into an
exception and counts the image in the process's working set, so plain reads by place stay the default.

**Defender.** No scan of the 1.4 GB file shows: the new copy's open took 7-10 ms (2 ms warm) and the boot's first reads
came at 63-75 ms after the process started (55-57 warm). The cost Defender does add is per file opened: a new folder's
4,605 opens cost the graphics' preparation ~19 s more and the start ~0.9 s; the image is opened once. (Defender may
have looked at the copy while robocopy wrote it; a freshly dumped ISO is written by its own tool the same way.)

**Verdict:** the ISO is equal warm and better cold (the start 0.9 s sooner, the graphics prepared ~17 s sooner on a
first start, the Garage's first swap 5 ms instead of 49 ms), byte-equal in every repeatable run. Switch the default.

**RVZ, CISO and the rest.** A second block reader under `disc_image_source`: `disc_raw` over nod's disc reader (the
Rust nod's C API, prebuilt for Windows in Aurora's deps; no Linux build found here): open, the GameCube partition read
by offset, ~80 lines, and `disc_refusal` taking nod's kinds instead of refusing RVZ/GCZ/WIA/CISO/WBFS. RVZ/WIA/GCZ
decompress per chunk (RVZ's 128 KiB+ chunks, zstd or lzma), so each read costs CPU and a read must keep the last
chunks decoded; nod's reader is per handle, so the two threads need a lock or one reader each. CISO alone is a block
map over a plain file (a header of present blocks), small enough to read here without nod. Each needs the same
measurement as above before it is offered.

**Left:** the default (the caller's Storage work); the mods' overlay in app_disc (above); the sentences still say "the
launcher" (kept for the gate); `disc_kind` NKit images are refused (as the launcher).
