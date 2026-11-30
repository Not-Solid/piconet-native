# hotbench: the race's simulation steps alone, in the port's form and with the memory rule's non-exact parts free

A measuring tool (render1-vk64, 2026-11-26), never part of the game: nothing here is compiled by the game's builds.
`build.sh` (or CMake with `-DPICONET_HOTBENCH=ON`, OFF by default) builds it on Linux x86-64.

## What it runs
The arena from the native game's dump of a frame (`APP_MOMENT_DUMP_DRAWN=STEP:PREFIX`: PREFIX-drawn-live-STEP.ram,
.win, .lc; give the .lc as the snapshot's .l1, which must be the 256 KiB window), opened at one fixed address in every
form. K steps of the race (`sim_race_step`, seat 0's demo record: the menu's demo race, every seat a CPU; the
presentation's tasks skipped, as simrun's native body) are run R times, the arena put back between repetitions,
outside the timing. Printed: the steps' time (median, min, p10, p90, max), the step's groups (sim_split_ticks: AI,
CarCalc, CarUpdate, course, ...), fn_1_15578 inclusive (the course collision's ray query: the hottest root of the
simulation's samples), the low-page tests taken, the write-gather stores, the program hooks met (host.c), and a hash of
main memory, the locked cache's first 16 KiB and the data window after the K steps: every form must print the same.

- `--cold MB`: before each step MB MiB of another buffer read and written (outside the timing): the caches as a frame
  of the game leaves them.
- `--count OUT`: the K steps once in a child single-stepped by ptrace: every executed instruction's address and count.
  `~/projects/render1-vk64-out/tools/hotcount.py` names and classifies them.

## The forms
| form | what | exact? |
|---|---|---|
| a | the tree with the game's own flags (`-DPORTABLE_DEVICES`, port/native/gfx): the objects are byte-identical to the game's | the game |
| b | the same source; the arena's base a constant (`fixed_bias.h`: sim_mem.h with its `__thread ppc_mem_bias` declaration replaced) and no write-gather page test on stores (no `PORTABLE_DEVICES`); byte order, 32-bit guest pointers and the low-page tests kept | same hash as a on the race measured |
| b2 | b without the low-page tests | not runnable on a race: the race takes ~720 low-page reads and ~120 low-page stores a step (NULL plus k is the game's own behaviour) |
| cov | a with clang's source-based coverage: line counts for mapping onto retail's code | same hash as a |

A step that writes the write-gather pipe (the race's 17 a step, fn_1_5948's viewport) goes to `gfx_wg_put*` in form a
(counted here) and into the arena's register page in form b; neither is main memory.

## Use
```
flock -w 1800 ~/projects/render1-out/build-one.lock port/native/tools/hotbench/build.sh TREE OUT a b
taskset -c 2 OUT/hotbench-a PREFIX --steps 10 --reps 100 [--cold 32]
```
