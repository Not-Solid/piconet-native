# The joined native program on Windows

`piconet-native.exe` is the Windows build of the joined native program (app/README.md). It is cross-built from
the WSL shell with the LLVM on disk, against the installed MSVC and Windows SDK. It runs the same tree, sim, devices,
Aurora and native mixer as the Linux build. Branch: native/win, which merges native/app as it moves.

## What runs (2026-11-14)

- **Boot and race.** Over f2's rows (1500 frames, 551 steps), the race's trace is identical to the Linux build's
  (`trace.csv`: all 551 lines). Over the demo race (`--demo`, 2400 frames, 1451 steps), the trace is identical too.
- **Picture.** Aurora (aurora-present.dll from the 0.6.1 runner, ABI 5) runs on the GPU (an RTX 4090 here). It
  takes 1401 frames in and draws 1401, with test pictures of the course intro and the race start
  (`--shots`).
- **Sound.** The native mixer's frames go to `--wav` (24.9 s of 32 kHz stereo over 1500 frames, peak 13045). The
  device path (SDL3's audio stream) opens SDL3 from SDL3.dll, which aurora-present loads. Agents' runs are muted,
  so that path has not been heard yet.
- **The start menu over the demo race** (`--demo --menu FONTDIR`). The menu draws over the race on the 4090 and
  reads a scripted run's buttons. Its page and hover log equals Linux's frame for frame.
- **Long runs.** With native/app 5caa076a and native/menu 9e62a978 merged, the demo with the menu runs 45000
  frames unpaced (12.5 min of race) on the 4090 with no stop. The race clock advances and the watchdog stays quiet.
  Through the owner's start file, hidden and muted, it runs 9300 frames paced (156 s) with every frame drawn.
- **The program's own window** (`--show`, app_window.c). A borderless window covers the primary monitor and
  Aurora presents into it. It has been checked hidden (RECOMP_NO_SHOW=1): 1400 of 1400 frames drawn, paced on the
  clock.
- **The drawing stream.** In the demo, it matches the Linux build's draw for draw (the same draw count and stream
  sizes each frame) once the Linux build's fn_1_ABAC result is fixed (see "Linux's own bugs"). Without that fix,
  the Linux build's camera view word is stale and Linux draws less.

## Build

You need:

- WSL with LLVM 20.1.8 at `~/linux-build/tools/LLVM-20.1.8-Linux-X64/bin`.
- VS 2022 Build Tools (MSVC 14.44.35207) and Windows SDK 10.0.26100.0, read in place through `/mnt/c`.
- `tools/win-toolchain.sh`, which links both into `~/projects/native-win/sysroot` (WIN_VC, WIN_SDK and WIN_SDK_VER
  override the defaults).

Nothing is downloaded.

```sh
# 1. the tree, as for Linux
port/native/app/gen_tree.sh port/native/portable DECOMP SPLIT OUT/t
# 2. the library for the Windows target (the same variables as Linux's build)
PROTOCOL_GENERATED=... SIM_TREE_CFLAGS=-DPORTABLE_DEVICES SIM_TREE_INCDIR=$PWD/port/native/gfx \
  SIM_TARGETS=x86-64-v3-win OBJCACHE=DIR port/native/sim/build.sh OUT/t/tree port/native/ppc OUT/b
# 3. the program
port/native/app/build-win.sh OUT/t/tree OUT/b OUT/n      # OUT/n/piconet-native.exe and .pdb
```

- `build-win.sh` takes its unit lists from `build.sh` (APP_SRC, GFX_SRC, the mixer's units, MENU_SRC once
  build.sh has one) and its `--wrap` names, so there is one list for both systems.
- The menu's four units (MENU_SRC) compile against SDL3's headers (SDL3_DIR, default
  `/mnt/d/FZero/aurora-r3/aurora/deps/sdl3_prebuilt-src`). They link nothing of SDL's; the input module (app_input.c)
  looks SDL's functions up in SDL3.dll.
- The library build (wincc-lib.sh) puts the menu units' signatures into winabi's table. gfx's hooks call
  menu_view and menu_overlay through pointers, and without table rows those two were built with Windows'
  convention: their arguments arrived shifted, and the menu never drew.
- A full library build is about 3 minutes at -j16, under the locks. Every unit goes through `tools/wincc.sh`
  (below), cached in OBJCACHE.
- 35 or 36 tree units do not compile, the same units as on Linux.

### Fast build

`port/native/build-fast.sh win` builds the same program incrementally (app/README.md, "Fast build"). It writes
OUT/win/piconet-native.exe and .pdb. It splits wincc.sh's two steps into four, each remade only when its own inputs
change:

| step | output | inputs |
|---|---|---|
| `sig` | OUT/win/sig/…/UNIT.sig, the unit's SysV signatures (Linux IR at -O0, `winabi.py sig`) | the unit, its headers, Linux's flags |
| `wir` | OUT/win/wll/…/UNIT.w.ll, the unit's Windows IR, and UNIT.w.names, every `@name` in it | the unit, its headers, the Windows flags |
| `table`, `slice` | OUT/win/winabi-table.tsv as wincc-lib.sh makes it, then each unit's rows of it (OUT/win/slice/…), the rows of the names its IR holds | every .sig; the table and each .names |
| `wobj` | the object: `winabi.py patch` over the unit's slice, then code with no second optimisation | the IR, the unit's .sig, its slice |

- **The patch reads only the slice's rows.** `winabi.py patch` looks rows up only for names in the unit's IR, so its
  output over the slice is its output over the whole table.
- **A new function or a changed signature** rewrites the table. Only the units whose slices changed are patched and
  coded again, usually none but the edited unit.
- **The old object cache.** wincc.sh's OBJCACHE keys hold the absolute -I paths of the tree and of the build folder,
  so a build into a new folder never hit. The fast build keeps one folder and needs no cache.

## Run

The folder needs the exe and the 0.6.1 runner's DLLs beside it or on the path:

- aurora-present.dll
- SDL3.dll (aurora-present's own SDL, which the sound and the menu use)
- VCRUNTIME140.dll and VCRUNTIME140_1.dll
- MSVCP140*.dll
- libpng16.dll and zlib1.dll

```bat
piconet-native.exe --disc D:/FZero/release-060/work/extracted/GFZE01 --race-from RACE.win --demo --menu FONTDIR ^
  --show --frames 1000000000 --aurora aurora-present.dll --aurora-data aur
```

- **Agent test runs** add `--mute` and `--wav FILE`, and set RECOMP_NO_SHOW=1, AURORA_HIDDEN_WINDOW=1,
  SDL_AUDIODRIVER=dummy and SDL_JOYSTICK_HIDAPI_GAMECUBE=0 (scratchpad `win/run.sh`).
- **The owner's start file** sets none of these. It adds `--show` and a large `--frames`.
- `--frames` defaults to 600.
- `--show`: the picture in a borderless window over the primary monitor. Alt+F4 ends the program.
- FONTDIR holds the Saira fonts, for example the launcher's `Launcher.App/Assets/Fonts`.
- `--menu-script FILE` drives the menu in tests (lines `FRAME KEYS`, counted from the menu's start at the go).
  Test pictures (`--shots`) need the hidden window, not `--show`, because a shown window reads nothing back.
- `GFX_AURORA_STATS=1` prints Aurora's counts every 100 frames.

## The owner's dev folder (tools/land.sh)

`D:\FZero\menu-dev` always holds native/dev's build of the menu demo; the try folders stay frozen. It changes only
through `tools/land.sh BRANCH "one plain sentence"` (app/README.md, "Landing"), which moves native/dev and menu-dev
together after the build, the start check (`tools/start-check.sh`) and the exactness gate (`tools/exact-gate.sh`)
pass. Since 2026-11-17 a landing never waits for a running game: staged in `menu-dev-next`, each build is renamed
in as a folder of its own, `menu-dev\builds\TIME-COMMIT`, and no file of another build is touched. The start file
at the top opens the newest complete build through that build's `run.cmd`, which reads the owner's files at the top
by full path (data\, menu-tune.txt, last-run.txt: one copy for every build; never moved by a script). The newest 3
builds stay, and any build a game runs from. The start file, `run.cmd` and READ-ME.txt are in `tools/menu-dev/`.
Aurora's cache (`aur`, or `aur-TIME-COMMIT` after an Aurora change) is at the top and shared by the builds with the
same runtime. The layout: `tools/land-lib.sh`'s header. The check's log stays at
`D:\FZero\menu-dev-check-last-run.txt`.

## What differs from Linux

| Part | Linux | Windows |
| --- | --- | --- |
| OS layer | `sim_os_posix.c` | `sim_os_win.c`: VirtualAlloc reserve at a 4 GiB boundary (an aligned retry), commit, VirtualProtect, CreateFile reads, WriteFile to stderr |
| Faults | SIGSEGV/SIGFPE handlers | A vectored exception handler plus an unhandled filter. Frame-based SEH stops at the stack switch, so faults on the sim's stack (a C runtime call the game made) are reported too. The app's dump and trap hooks are `sim_os_fault_hook` and `sim_os_trap_hook`. |
| Stack switch | asm `sim_call_on_stack` | `sim_call_on_stack_raw` (SysV registers, SEH unwind directives) inside `sim_call_on_stack`, which sets the TEB's StackBase and StackLimit to the sim's stack while the sim runs on it |
| Aurora | dlopen | LoadLibraryExA with the altered search path (backslashes). Before the game goes on, the program waits for Aurora's first frame: fed at full speed from the start, Aurora drew nothing. |
| SDL3 (sound, menu) | dlsym in aurora-present | GetModuleHandle("SDL3.dll") and GetProcAddress (aurora-present links SDL3 as its own DLL). The input module (app_input.c) the same way. |
| C runtime | glibc | The DLL CRT (ucrtbase and VCRUNTIME140, plus legacy_stdio_definitions). The tree defines C library names (floor, qsort), and the DLL CRT keeps its own calls inside its DLL. |
| Clock and backtraces | clock_gettime, backtrace | QueryPerformanceCounter, RtlCaptureStackBackTrace |
| Link | ld | lld-link /force:multiple: the first definition stands, so the stand-ins gfx_sdk.o and sim_sdk_app.o are linked last instead of weakened. Also /base:0x400000 /dynamicbase:no (a low image, as the fault reports expect) and `-wrap:` for build.sh's `--wrap`. |

### Calls (tools/winabi.py, tools/wincc.sh)

The tree is built from the decomp's own declarations, and these often disagree with the definitions in several ways:

- integer widths;
- int and float order;
- arity;
- the pointer types of the dispatch tables.

Linux behaves as SysV's registers make it behave. Windows x64's convention differs on every point: positional
registers, the fifth argument on the stack, nothing extended. So every unit compiles in two steps:

1. Its SysV signatures come from Linux IR at -O0, and a table collects every definition's signature and
   convention.
2. Its Windows IR is rewritten before code generation.

What the rewrite does:

- The program's own functions, the direct calls to them and every call through a pointer take `x86_64_sysvcc`. A
  call through a mismatched pointer type therefore behaves as on Linux. ColiDispatch to fn_1_18FFC had ints and a
  float in other places and stopped the race at the gate.
- Windows' convention stays for:
  - main;
  - variadic definitions;
  - functions handed to the host (atexit, the exception handlers);
  - the memcpy/ldexp names the code generator calls itself;
  - the host's functions;
  - pointers declared `SIM_HOSTCALL` (sim_os.h: `__vectorcall` as a mark, which winabi turns into win64cc). Aurora's
    and SDL's function pointers are declared this way.
- A Windows-only function (a host unit's own, so absent from the SysV table) whose address goes to a program pointer
  is marked `SIM_PROGCALL` (sim_os.h: `sysv_abi`), with the pointer: sim_os_win.c's trap and fault hooks (app_main.c
  `on_trap`, `on_fault_dump`), menu_ui.h's clipboard pointers (app_window.c `clip_get`, `clip_set`, app_menu.c
  `script_clip`). Unmarked, the call came in SysV registers to a Win64 body: `clip_set` read its text from the wrong
  register. winabi `patch` now fails the build on any unmarked function outside the table whose address is stored
  into a global or a global's initializer (`escapes`).
- Small-integer arguments, fifth and sixth arguments, narrow results and the order of arguments to variadic
  definitions are adjusted to what SysV's caller and callee do.

### Argument order (tools/win-toolchain.sh)

The tree and stage 1 compile for `x86_64-pc-windows-itanium`. Its C objects are the same as windows-msvc's, but it
evaluates call arguments left to right, as Linux does. The MS C++ ABI's target evaluates them right to left. That
order is unspecified in C, and in fn_1_C3A0C, `fn_1_17920(fn_1_214C4(&t, ...), 0, t)` read `t` before the call that
writes it, which moved the CPU lines.

The `--sysroot` points at a folder that does not exist, so this target never sees the Linux shell's
`/usr/include`.

The host units (app, gfx, sim's own, the mixer) stay windows-msvc, for the system headers.

## Linux's own bugs found here (the generator's classes: they belong in the rows or the generator, for both builds)

- **A narrow result read wide.** fn_1_ABAC declares `s32 fn_1_40BB4(void)`, but the function returns a u8.
  - The Linux build reads rax's stale upper bits there (0x80380000). As a result, the camera's view word gets
    stale value 221 instead of being clamped to 0..3, and the race camera differs from the start (frame 952).
  - winabi's result rule extends the value on Windows. With that one declaration fixed in a scratch tree, the Linux
    demo draws what Windows draws.
  - `winabi.py audit` counts 257 declarations of this kind.
- **A float passed where the definition reads a double.** There are 10 declarations of this kind (cos, sin and
  log10's callers: fn_80088624 → fn_80087E80, fn_80088600 → fn_800883E8, fn_8005C7C0 and others →
  fn_80088578).
  - The callee reads the register's stale upper half on both systems. The spot lights' coefficients and a fog
    register (BP 0xE4) differ between the two builds.
  - fn_80088578 (log10) is also generated returning `unsigned int`.
  - `WINABI_FLOAT_FIX=1` converts these calls on Windows. It is off by default, so that this build's results stay
    comparable with Linux's.

## Open

- **app_pad.c is still a stub,** so the game's pad is at rest. The menu reads the pads through SDL itself
  (SDL_UpdateGamepads each frame, since nothing pumps SDL's events) and the keys through the window.
- **The sound device path has not been heard.** Agents' runs are muted, and an unmuted run with SDL's dummy driver
  was refused by the permission system. With sound, the device paces the frames; without it, a shown window paces
  them on the clock.
- **`--show` is Windows only.** On Linux it says so, and the picture stays hidden.

## Debugging on Windows

- `SIM_WATCH=GUESTADDR` (sim_os_win.c) prints every write to that word, with the pc and the program's stack words.
  It uses the CPU's debug register 0, armed from the vectored handler, and stops after SIM_WATCH_MAX lines (default
  200). This is how the camera's split from Linux was found.
- `llvm-symbolizer --obj=piconet-native.exe ADDR...` names the pcs; the pdb sits beside the exe.
- `--dump FILE` writes main memory and the locked cache, as on Linux. Comparing two dumps (`cmp -l`) at a frame
  narrows a divergence to its frame. The known differences are:
  - 0x80177A6C and 0x80177B7C: saved sim stack pointers;
  - 0x801878C8, 0x80190178 and 0x80190B70: host code addresses kept in guest memory.
