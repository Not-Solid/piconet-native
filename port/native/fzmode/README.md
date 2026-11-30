# port/native/fzmode: the .fzmode compiler in C++

The game modes' compiler for the native program, which has no .NET: a C++17 port of the protocol's C# compiler
(`external/protocol`, `net/src/Online.Protocol/Modes`), file for file and byte for byte. For the same text it gives the
same package, hash, share code, budget, errors and warnings (each at its line) as the C#, and for the same package and
values the same match start and race terms. Ported from protocol `33d9c8c`. A static library, CMake, nothing but the
C++ standard library.

## What is ported

| C# (Modes/) | C++ (src/) |
|---|---|
| ModeLexer, ModeParser, ModeLibrary (std.fzmode), ModeLimits, ModeSyntax | lexer.cpp, parser.cpp, library.cpp, common.h |
| ModeEmitter (3 files), ModeOldWords | emitter.cpp, emitter_expressions.cpp, emitter_statements.cpp |
| ModeOperators, ModeMaths (the game's square root), ModeNames, ModeTypes | operators.cpp |
| ModeCompiler, ModeSubCalls; CourseNames, CoursePool, GameMachines | compiler.cpp, subcalls.cpp |
| ModePackage: Write, Hash (SHA-256), ShareCode; the tag/say/results/stats texts | package.cpp, sha256.cpp |
| ModePackage.Read, ModeCode (Decode, Check) | read.cpp, code.cpp |
| ModePackage.Start, ValuesRefusal, LapsFor; ModeStart.ToJson (System.Text.Json's web options and escaping) | start.cpp |
| ModeTerms, ModeTeams, ModeMachines.Of (SettingRange, CpuFillMode, ...) | terms.cpp |
| ModeParams, ModeLevels | params.cpp, levels.cpp |

The vocabulary (ModeWords), the host rules, the courses and std.fzmode come from the protocol through
`tools/gen_tables.py` into `src/gen/fzmode_tables.g.h` (checked in; the gate checks it is what the protocol gives).
Run it again after a protocol change: `python3 -I tools/gen_tables.py ../../../external/protocol src/gen/fzmode_tables.g.h`.

How the port is written: a C# record is a struct of the same fields, a static class a namespace, the names the same,
the checks in the same order and the messages the same text (numbers formatted as .NET formats them: `NetFloat`,
`NetDouble`). Strings are UTF-8; where the C# counts or reads UTF-16 units (lengths, the lexer) the C++ does too.
Inside the library a compile error is thrown (`ModeCompileException`) as in the C#, and what the C# would throw past
its catch is a `ModeInternalError` with the C# exception's name; the C entry point catches everything.

Not ported: `ModeDisassembler` (the package's listing) and `ModeRuleLines` (the lobby's plain-words lines of a
mode). Neither is on the compile or start path.

## C API (include/fzmode.h)

```c
fzmode_result* r = fzmode_compile(text, length, NULL, NULL);    // resolver NULL: the built-in std.fzmode
if (fzmode_ok(r)) {
    size_t n; const uint8_t* package = fzmode_package(r, &n);    // the .fzmp, and fzmode_hash, fzmode_share_code
    const char* mode = fzmode_start_json(r, NULL, -1, NULL, -1); // the match file's setup.mode, the defaults
    const char* rules = fzmode_terms_rules_json(r, NULL, -1);    // {"laps":3,"cpu-fill":0,...}: the race's terms
    int laps = fzmode_laps_for(r, course, NULL, -1);             // -1: the mode does not say
} else {
    int line; puts(fzmode_error(r, 0, &line, NULL));             // "line N: message", as the C# says it
}
fzmode_free(r);
fzmode_result* p = fzmode_read(bytes, length);                   // a package checked as the service checks one
```

- Values are the parameters' values in the package's order (a real's bits), `-1` for the defaults;
  `fzmode_values_refusal` says why values cannot start the mode; teams are each seat's team, `-1` for none.
- The resolver is asked for `std.fzmode` only (the language has no include; the library is the one other text).
- Errors: the compiler stops at the first, so there is one; it counts lines, not columns (`*column` is 0).
- An internal error (a bug: what the C# would throw out of its compile) is the error `internal error: Type: message`
  at line 0, and `fzmode_internal_error` is 1.
- A string returned lives until the next call of the same function on `r`, or `fzmode_free`.

A page reads a mode through these too (the native Practice page, app/app_modes.cpp):

- `fzmode_name`, `fzmode_about`, `fzmode_badge`: the mode's words.
- `fzmode_param_count`, `fzmode_param` (`fzmode_param_info`: name, label, its `or` word, unit; kind Number 0, Delay 1
  (steps, 60 a second), Switch 2, Choice 3; real; least, most, top, step, default) and `fzmode_param_choice`. With an
  `or` word, `most` is the `or` value and `top` the last value before it; reals are a float's bits.
- `fzmode_terms_courses(r, values, n, out, max)`: the courses the mode races on those values (0: any course).
- `fzmode_terms_machines(r, values, n, out, max, &customs_off)`: the machines it allows (-1: all).

`tools/fzmodec` is the command line over the C API only: `fzmodec [--library FILE] [--start] [--out F.fzmp] FILE...`
or `--stdin-list`, printing the blocks the gate compares.

## The native program's `--mode-file`

`piconet-native --config LAUNCH.json --mode-file FILE.fzmode`: right after the launch file is read, the program
compiles the file and puts its match start (the defaults) into the launch file's match as `setup.mode`; the core then
takes it as it takes the launcher's (app/app_core.cpp `app_core_mode_file`; app/README.md). A compile error is printed
with its line and the program does not start; so does a launch file with no match, or one whose match has a mode
already. Without `--mode-file` the program is unchanged. Proven on Linux: a practice with
`protocol/quickplay/practice.fzmode` given this way and the same mode given precompiled in the launch file give
byte-equal trace.csv, .states and core traces over 3000 frames.

## The gate (tests/gate.sh)

```
tests/oracle/build.sh            # once: the C# oracles, into ../../../../fzmode-oracle (FZMODE_ORACLE_OUT)
tests/gate.sh [--win] [--record] # everything; ORACLE=none: against the records only, no dotnet
```

1. The tables against the protocol.
2. The Linux build (CMake + Ninja, `-Werror`); `--win` also compiles and links `fzmodec.exe` with the native
   program's Windows toolchain (not run).
3. The compile: `fzmodec` against the C#'s `ModeCompiler.Compile` on every .fzmode of the protocol and every source of
   the record `tests/corpus.jsonl.xz`: 278 mode files found in ~/projects' checkouts (many with errors: older words),
   the 1250 sources the protocol's own test suite compiles (error cases included) and its 2 with another library, 600
   fuzz variants, and 300 new fuzz variants (`tests/fuzz.py`: lines deleted, doubled, moved; tokens deleted, swapped,
   replaced; extreme numbers; characters put in; files cut short).
4. The C entry points past the compile (the start's package and hash are the compile's; the package reads back).
5. `tests/gate_read.sh`: `ModePackage.Read` and `ModeCode.Check` on every compiled package and 4000 broken ones
   (`tests/read_fuzz.py`, 18 ways: same accept or refuse, the same exception and message, the same fields, the same
   bytes written back).
6. `tests/gate_terms.sh`: `Start`, `ToJson`, `ModeTerms`, `ModeMachines.Of` for every mode over a spread of parameter
   values (defaults, least, top, most, unset, random, refused) and teams.

Last run: 2480 sources, 5009 packages, 1111 modes x 4951 vectors, all equal; once also 3000 more compile fuzz
variants and 31067 read ones, all equal, and everything clean under ASan and UBSan.

With the oracles (the default when `tests/oracle/build.sh` has built them; or `ORACLE`, `ORACLE_READ`,
`ORACLE_TERMS`) everything is compared live, and a record that no longer matches the C# fails (the protocol
changed). Without them (`ORACLE=none`, or no dotnet) the records' sources are compared with the C#'s answers kept in
the records (`tests/corpus.jsonl.xz`, `tests/read.expected.xz`, `tests/terms.expected.xz`); the protocol's files and
new fuzz variants are then not compared.

After a protocol change: update the submodule, run `tools/gen_tables.py`, port what changed in the C#, then
`tests/oracle/build.sh dump` (the oracles, and the protocol test suite's compiled sources in
`fzmode-oracle/test-sources/`: put them into the record's `tests` kind if the suite changed) and
`tests/gate.sh --record`, and review the records' diff.

`tests/oracle/`: the oracles' sources (small console programs linking the protocol's own C# sources, read only;
`dump/` runs the protocol's test suite with a ModeCompiler that keeps each source it compiles). They build with
dotnet 10 from the NuGet cache only (Tomlyn, xunit.v3); nothing is written in the repository.

## Open

- `ModeDisassembler` and `ModeRuleLines` are not ported.
- `--mode-file` takes the defaults: choosing the parameters' values and the teams for a practice (the C API takes
  them) has no option or menu yet.
- The `--mode-file` path is taken as given, not looked up in the user folder.
