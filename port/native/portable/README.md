# port/native/portable: the portable pass (native runner, stage 0)

The native runner is compiled from the decomp's C. The decomp's C is written to make MWCC produce retail's
bytes; it does not compile anywhere else, and it does not say which `a*b + c` retail fused. This folder holds a
generator that reads the decomp's simulation functions and writes a tree clang compiles for x86-64-v3 and
AArch64, changed only in mechanical ways.

- **The decomp stays the source.** Nothing is written into it. The output is generated, never edited by hand, and
  not committed: it goes to a build folder. Our names live in `names.py` and `simset.py`, not in edits of its files.
- **Pinned.** `PIN.json` in the output records the decomp commit, the generator's hash and the clang used.
- **Deterministic.** The same inputs give the same bytes (`gate.sh` runs the generator twice and compares).

Stage 1 (`port/native/ppc/`, another owner) writes what the generated code calls: the exact-float helpers
(`ppc/ppc_ops.h`), the DOL's matrix library in C (`ppc/ppc_mtx.h`) and the functions that exist only as assembly.

## Use

```
# once per decomp commit: dtk's split (assembly per function), outside the decomp's tree
./split.sh DECOMP ORIG SPLIT [DTK]

# the tree (about 10 s)
./portable.py generate --decomp DECOMP --split SPLIT --out OUT --clang CLANG --stubs

# the gate: generate twice, compile both targets (against stage 1's headers with PPC), classify the diff, tests
./gate.sh DECOMP SPLIT OUT SIM CLANG [PPC]

# proof of the fused sites with the compiler that made retail (needs a built decomp checkout: wibo + MWCC)
./portable.py generate ... --fma-variants VARIANTS
./verify_fma.py VARIANTS --decomp DECOMP --decomp-build BUILT [--repair]
```

`DECOMP` is a clean checkout of karamzov123/fzero-gx-decomp at the commit to generate from. `ORIG` holds the
user's own `GFZE01/sys/main.dol` and `GFZE01/files/...` as the decomp's `tools/prepare_orig.py` leaves them
(no game file is copied; the split links to it). `CLANG` is the port's pinned clang (`port/setup/linux-tools.sh`,
LLVM 20.1.8). `--stubs` adds throwaway declarations of stage 1's names under `OUT/stubs/` so the tree can be
compiled before stage 1 exists; `check.py --ppc DIR` compiles against the real headers instead. `SIM` (`check.py
--sim DIR`, required) is stage 2's `port/native/sim`: every unit includes its `sim_mem.h`.

### Speed: workers, the tree written in place, `--memo`

- **Workers.** The per-unit passes run in `--jobs` forked workers: the macros, the text passes, the final texts,
  the names table's lexing and `memrule.width_edits`. Each is a function of its unit and of state every unit shares,
  and the results are taken in the units' order. The tree is the same bytes as one process writes. With every AST
  result cached, a run went from 53 s to about 17 s.
- **The tree written in place.** `--out` may hold an earlier tree. A file whose text is unchanged is left alone,
  its time too. Changed files are written and files the new tree lacks are removed, so a build sees only what
  changed.
- **`--memo FILE`** makes an incremental run (`port/native/build-fast.sh` uses OUT/gen/memo.pickle).
  - A unit's key is its text after the site rows and macros, its rows' and macros' counts, its functions, its
    fused-site overrides and its string ranges. The key is salted with what every unit shares: this folder's code
    (without the site table), the headers after their text passes, the memory rule's globals, stage 1's matrix
    arities, the decomp's and the split's commits, the clang and its version.
  - A unit whose key is the memo's keeps its final text and its rows of every table, without going through the
    passes.
  - The AST pass still combines every unit's definitions. A carried unit whose reads of them changed goes through
    the passes again (`astpass.MemoMiss` names it). Those reads are the forward and voidret classes' reads, and the
    definitions of the names its calls and declarations use (its width edits' inputs). If a second try misses
    again, every unit runs.
  - Checked to give the full run's tree byte for byte: a site row in one unit (4 s instead of 17), a row that
    changes a definition's type (that unit and its three callers again) and no change.
- **Off by default.** `--no-ast`, `--fma-variants` and `--stubs` runs never use the memo.
- **Caches.** With `--cache`, the asm graph and the set are kept by the commits (`CACHE/set/`). A text's macros,
  absolute declarations and ppc names are kept in the memo by the text's hash.
- **`PORTABLE_SITES=FILE`** names the site table to read instead of this folder's, for a build's combined table:
  stage 0's rows, then the program's, as `app/gen_tree.sh` appends them to a copy of this folder.
- **`PORTABLE_TIMES=1`** prints each phase's wall time.

## What comes out

```
OUT/PIN.json                  decomp commit, generator hash, clang, counts
OUT/src/<unit>.c              one file per function, at the decomp's own unit path
OUT/include/...               the decomp's headers those units reach, passed through the same passes
OUT/include/portable/portable.h   ours: sim_mem.h, PORTABLE_RETAIL_LAYOUT 1, 8- and 16-bit bitfield helpers
OUT/src/portable/sim_fntab.c  retail code address <-> C function, for every function in C whose address is taken
OUT/src/portable/memory_rule.c   `portable_memory_rule`: the tree follows sim_mem.h (sim_race_step checks it)
OUT/tables/functions.tsv      the simulation set: function, address, size, closure, C / asm-only / no unit
OUT/tables/changes.tsv        edits per file and class
OUT/tables/fma.tsv            fused multiply-adds per unit: marked, left, and the assembly's count
OUT/tables/mtx.tsv, names.tsv what the tree needs from ppc/: entries, uses, the prototypes the units declared
OUT/tables/kernels.tsv        inline-asm kernels: translated to C, or left as a call
OUT/tables/memory.tsv         the memory rule's edits per file and class
OUT/tables/memory-problems.tsv  what the memory rule left as it was, and why (one row per kind and file)
OUT/tables/globals.tsv        every global a unit names: its place in the image (SIM_G / SIM_REL), or none
OUT/tables/crossings.tsv      calls that leave the set (sound, drawing, SDK, host libc)
OUT/tables/address-taken.tsv  functions outside the set whose address a member takes (task and callback
                              registrations the walk does not follow): where to look for sim code the seeds miss
OUT/tables/diff.tsv           diffcheck.py's line classes per file
OUT/tables/calltypes.tsv      calls whose float or result types disagree with the definition (calltypes.py): cast,
                              flagged, listed
OUT/tables/results.tsv        reads of a result the callee never sets, each with its verdict (calls-known.tsv)
OUT/tables/uninit.tsv         reads of a local before it is set (clang's uninitialized warnings), closure, listed or not
OUT/tables/signatures.tsv     functions whose declarations disagree across units where it changes values natively:
                              a float that is a double, an integer or missing elsewhere; a call through `f()`
                              to a float parameter; a pointer that is a 32-bit integer elsewhere (signatures.py)
OUT/stubs/ppc/*.h             (--stubs) declarations only, never committed
```

One file per function is the decomp's own unit of compilation: a TU file there is a sequence of per-function
blocks, each compiled alone under the file's prologue (`units.py` reproduces `tools/fzgx/tufile.py`'s rule).
Blocks of one TU do not agree on types, so they cannot be joined mechanically.

## The simulation set (`simset.py`)

Walked from seeds through every `bl` and tail branch of dtk's disassembly, on every run, so it follows
upstream's re-splits; a seed is a (module, address) pair. Seeds and stop rules are the study's
(`mode-notes/native-runner-study.md` 1.1, 1.4, 1.5):

| Closure | Seeds | Stops at |
|---|---|---|
| step | the per-step SIM tasks and the routines called through pointers; the segment handler table | presentation TUs, SDK prefixes, host libc |
| frame | phase machine, viewport loop, input layer, task manager | the same, and the step set |
| setup | seats, cars_create, race init, course load and relocation, racing lines | the same |
| ghost | every function of the decomp's `ghost.c` (owner, 2026-11-13: Time Attack's ghosts are in) | the same |
| uncertain | the study's section 1.5 and the SIM rows of its boundary table | the same |

A function belongs to the first closure that reaches it. The DOL's stdio, memory and string functions are left
to the host's libc (`HOST_LIBC`); libm and `qsort` are not, they decide results.

## The passes and their change classes

Before every pass, the per-site overrides (`sites.py`, below) are applied to the decomp's text.

Text passes (`textpass.py`, `compat.py`, `kernels.py`): no types needed.

| Class | What |
|---|---|
| site | a row of `site-overrides.tsv`: one decision about one site, taken from the asm (below) |
| pool | the matching harness: every function in the `.fzgxpool` code section (pool and layout primers) and the `fzgx_pool_*` objects nothing else names |
| pragma | `#pragma` lines (their `fp_contract` state is kept for the fused pass); `#pragma pack` stays, it sets layout and clang reads it |
| declspec | `__declspec(...)` |
| absolute | `extern T x : 0xADDR;` -> `extern T x;` |
| intrinsic | `__fabs`, `__fmadds`, `__rlwinm`, `__cntlzw`, `__frsqrte`, ... -> `ppc_*` (`names.py`) |
| mtx | a call into the DOL's math library (any symbol in 0x8006D044..0x8006E5FC, stage 1's range, and its `__fzgx_offset_` aliases): `lbl_8006Dxxx(...)` -> `ppc_mtx_lbl_8006Dxxx(...)`, `mathutil_mtxA_rotate_x(...)` -> `ppc_mtx_mathutil_mtxA_rotate_x(...)`; the unit's own prototypes of the entries are dropped. An entry is its ADDRESS: a symbol ppc_mtx.h does not declare is written as the entry ppc_mtx.h declares at its address (simset.LibraryNames.bind; decomp d81aab3f's `mathutil_mtxA_rotate_z_s_c` = 0x8006E430 -> `ppc_mtx_mathutil_mtxA_rotate_z__fzgx_offset_C`; the generator prints the line `matrix library: N decomp names written as stage 1's entry`) |
| long | `long` is 32 bits in retail: `long` -> `int`, `long double` -> `double` |
| kernel | a `static inline` function whose body is an `asm { }` block: translated to C (paired-single loads and stores through `ppc_psq_l`/`ppc_psq_st`; `fpscr_floor` is `ppc_fctiw_floor`), or left as a prototype |
| ppc-decl | a unit's own prototype of a function stage 1 writes in C (`names.STAGE1_DECLS`: `__cvt_fp2unsigned`, `fn_1_15578`, `PSMTXQuat`, ...): stage 1's header declares it, so every call is held to that one prototype |
| include | the five include lines every unit gets (stage 1's `ppc_ops.h`, `ppc_mtx.h`, `ppc_rt.h`, `ppc_rel.h`, and ours) |
| layout-check | the decomp's `CHECK_SIZE`/`CHECK_OFFSET` lines go under `#if PORTABLE_RETAIL_LAYOUT` |
| incomplete-array, unprototyped, scoped-redecl, param-tag, knr | five things MWCC accepts and clang refuses (`compat.py` says what and why; param-tag: a struct tag first named inside a file-scope prototype's parameters gets a file-scope `struct T;` before it) |

Type passes (`astpass.py`): clang parses each unit and the pass reads its tree.

| Class | What |
|---|---|
| fma | `a*b + c` where retail fused it -> `ppc_fmadds(a, b, c)` and the seven siblings; a site of pasted tokens (`p##z*p##s + p##w`) is marked in the `#define`'s text when that text's sites match the tree's, use by use |
| fctiwz | float -> integer of 32 bits or less -> `ppc_fctiwz(x)` |
| fp2unsigned | float -> unsigned 32 (retail calls its runtime's `__cvt_fp2unsigned`) -> `ppc_cvt_fp2unsigned(x)` |
| prototype | a call sending a float as a double, or reading a char or short result wider, through a cast of the callee to the definition's float and result types (calltypes.py, "Call types" below) |
| shift | `x << n`, `x >> n` (and `<<=`, `>>=`) on 32-bit integers with a count that is not a constant -> `ppc_slw`/`ppc_srw`/`ppc_sraw` (stage 1's; a count's low 6 bits, 32..63 shift every bit out); a signed left shift keeps its type, `((int)ppc_slw(x, n))`. The assembly's slw/srw/sraw counts are listed, not matched: MWCC unrolls loops and spells 64-bit shifts with them |

## The memory rule (`memrule.py`, `macros.py`)

The generated code runs on stage 2's arena (`port/native/sim/README.md`, items 1-9, and `sim_mem.h`): retail's
memory is one big-endian block, a pointer stored in it is a 4-byte guest address (0 is NULL), and C values (locals,
parameters, results) are host pointers. The pass rewrites, from clang's tree of each unit and header:

| Class | What |
|---|---|
| macro | (first, before every pass) the unit's own function-like macros, and object-like ones that view memory or rename a global, written out at each use, so every read and write has its own text (`macros.py` says which stay) |
| mem-load, mem-store | a scalar read or write of memory -> `sim_ld8/16/32/64/f/d(&(place))`, `sim_st*(&(place), value)`; a pointer read from memory -> `SIM_LDP(T, place)`, written -> `SIM_STP(place, p)`; a function pointer -> `SIM_FN(T, place)` / `SIM_FA(f)` |
| mem-rmw | `x op= v`, `++`, `--` of memory: the place's address once, `({ __auto_type _sa0 = &(x); sim_st32(_sa0, sim_ld32(_sa0) op v); })`; another pass's compound edit (fma, shift, fctiwz) is merged into the same form |
| mem-decl | a pointer member, a pointer to a pointer and an array of pointers -> `sim_ptr32`; `register` dropped from a memory local; a `__typeof__(global)` respelled |
| mem-bitfield | bitfields -> storage units of 1, 2 or 4 bytes (`uint32_t _bf_<first>_<n>`) read and written through `sim_bf_get32/set32` (`portable_bf_*` for 8 and 16) with retail's bit numbering (MSB first) |
| mem-null | a read through a pointer value -> `SIM_NZ(p)` (a never-assigned parameter: once at the entry, `portable_nz_p`), a pointer read only to be read through -> `SIM_LDPA`, an integer cast -> `SIM_PA`: guest 0 + k reads guest k (zeros below 64 KiB, as Dolphin); a write -> `SIM_NZW(p)` (a sink: dropped). A function returning a pointer to pointers returns `sim_ptr32 *`. A cast of a host global's own address (`*(u32 *)g`) is a host read (app/README.md, "Guest 0") |
| arity | a call passing fewer arguments than the definition (arity.py): the missing ones the caller's asm passes (its untouched parameter, one `li`), through a cast of the callee to the definition's parameters; every one in tables/arity.tsv, a flagged one not in arity-known.tsv stops the generator |
| mem-cast | a pointer converted to an integer -> `SIM_A(p)`, an integer to a pointer -> `SIM_P(T, a)` |
| mem-global | a global of the image has no definition: `#define g SIM_REL(T, section, 0xOFF)` (main.rel: .text 1, .ctors 2, .dtors 3, .rodata 4, .data 5, .bss 6, splits.txt's order) or `SIM_G(T, 0x80......)` (main.dol), from the symbol tables, `x : ADDR`, `lbl_*` names, `__fzgx_offset_N` and the harness's `fzgx_obj_*` / `fzgx_pool_*` names. A global with its own struct keeps it as `typedef ... sim_t_<g>`. The decomp's own view `#define g (*(T *)&g)` is kept over the place |
| mem-init, mem-param | an initialiser list of a memory local -> `__builtin_memset` and one store per element (also for a `typedef struct {...} T;` whose record has no name, and for a compound literal `(T){...}`, which becomes a statement expression over a memory temporary; a function's `static` with an initialiser keeps its storage and its `const`, each scalar of the initialiser written as the constant whose bytes are the console's (`__builtin_bswap16(4)`; a float through `__builtin_bit_cast`), so it reads right through sim_ld like every object of the rule: d81aab3f's SELECT MODE table, read byte-swapped before, never chose Story; a pointer in it stays a row; the same constants for a FILE-scope const host object (no place in the arena) whose bytes reach memory (copied whole into a record, or its address passed, stored or used as a pointer) and whose constants read differently in the two byte orders: it then reads as memory too (memrule `arena_host_scan`, 56 at d81aab3f: effect_car's `{0, 0.1f, 1.5f}` offsets were read byte-swapped; the rest are reported per escape with a byte-order verdict in tables/memory-problems.tsv)); a parameter whose address is taken is stored into its place on entry |
| mem-signature; parameters are matched by register (integers and pointers r3.., floats f1.., two banks as in both native ABIs), so `(float, int)` meets `(int, float)` | a declaration whose pointer/integer width differs from the function's definition takes the definition's (`uint32_t` / `void *`), and the calls through it convert with `SIM_A` / `SIM_P`; a char or short declared where the definition takes a pointer is converted as an int is (`SIM_P` of the value, extended as its type says: custom_memcard's fn_1_132774 passed fn_1_13750C's two s16s in registers whose upper bits were stale, and Classic's Time Attack stopped on the store rule). A struct or union passed by value where the definition takes a pointer or a 32-bit integer (MWCC passes an aggregate as a pointer to a copy; the colour-by-reference rows of site-overrides.tsv define GXSetTevColor & co. with `u32 fzgx_color`) passes a copy on the sim's stack: its address, `SIM_A` of it for the integer (native/classic-fault: customize.rel's fn_3_BF1C passed its colour's bytes, read as the address 0xA0000000). The copy is the outermost edit of its argument, a compound literal's statement expression inside it (`(Color){...}`: a call with one is recorded, astpass `enclosed(literals=True)`). The reverse, a definition taking a struct by value that callers pass a pointer to, is a site row per function (`u32 fzgx_<name>` and a copy at the entry: GXSetTevColor, fn_800081C8, the font's and the 2D driver's colour functions, native/byvalue-colours). A typedef of an unnamed enum is spelt like a record and stays an integer (`by_value_record`: a record the unit defines). Parameters are matched by register (integers and pointers r3.., floats f1.., two banks as in both native ABIs), so `(float, int)` meets `(int, float)` |
| mem-call | `(u32)p` passed where the callee takes a pointer: through a function pointer (tasks, callbacks, hooks: the call goes through the same type with `void *` there) and to stage 1's functions (`stage1-pointers.tsv`, from stage 1's headers at 043508f; an integer there passes `SIM_P(void, x)`). Not seen by the rule: a word read from memory and passed through a slot typed `(u32)` to a callback that takes a pointer (the rule cannot know the slot's functions): a site row per call, the word cast to `void *` through a `void *` slot (fn_80041BF8, fn_1_12C060, customize's fn_3_39F0: Classic's Garage stopped after every card save that left a callback, reg-1 2026-12-09) |

A local stays a host value unless its address is taken or it is an aggregate (then it is memory, big-endian, like
the arena). A global the tables do not place (`tables/globals.tsv`, place empty) stays a host object: zero-initialised
ones are read and written as memory; initialised ones are read as host values (so a data change in the image does not reach them: `global-places.tsv` places the step's, each read off the asm and its bytes checked); one whose initialiser holds addresses
is left `extern` (a loud data stub at link time). `tables/memory-problems.tsv` counts every site the rule did not
rewrite. Struct assignment between two places is a byte copy and stays as written. `PORTABLE_RETAIL_LAYOUT` is 1:
with 4-byte pointer members every struct has retail's size and offsets, and the decomp's layout checks hold.

**A unit's .bss by the split's own layout (2026-11-22, native/pin2; main: "Game state lives in the arena").** At the
decomp pin d81aab3f0 the movie module's movie.c names its ~45 statics (sPlayer, sPrevMain, ...) with no label, so they had
no place and were host objects (at 15729eaa its units used the labels). The rule now, for every unit whose split entry
(its module's splits.txt) has a .bss / .sbss range: its zero-initialised file-scope definitions that are not const and
not absolute (`T x[N] : ADDR`) are placed in that range in the order the unit defines them, each at its type's
alignment (4 at least for an object of 4 bytes or more), main.dol's objects of at most 8 bytes in .sbss (`-sdata 8`).
The offsets are the C compiler's own (enum constants chained definition by definition from sizeof / _Alignof of the
retail memory type: `portable_bo_NAME`), never a table or a row; the unit proves its layout when it compiles
(_Static_assert): a labelled definition lands on its label, every referenced one on one of the split's labels in its
section, and the chain ends inside the range (a unit whose layout is wrong does not compile: tree-failed.tsv names it).
A unit without an unlabelled definition is left exactly as it was. The generator's check line `.bss/.sbss definitions
of the units: N, P in the arena, H host objects not in the arena (R in units whose split entry has a .bss range)` and
`tables/bss.tsv` list every one; R counts function-local statics (GXInit.c 4, VI.c 1), H the units with no split .bss
range: both still host objects, the next step of the same rule.

**A file-scope host object stops the generator (2026-12-09, native/ghost-1).** ghost.c's fn_1_ED540 unit (GhostDisp's
state 2: the racing ghosts' draw, Time Attack's and the Story's) named its twenty words with no label (ghostActive,
ghostCount, ghostObj, ...) and its split entry has no .bss range, so they were host objects: the unit read ghostActive 0
and returned, while fn_1_ECE04 and the rest of the game used the same words by their labels in the arena. No racing ghost
had a body: only its burners moved, and the Story's chapter 9 apparition (fn_1_F23E8) kept
its burners at the start line all race, since fn_1_ED540 is what removes them (fn_1_984F0(&ghostObj[1])).
global-places.tsv places the twenty at their retail .bss offsets (read off fn_1_ED540's asm, r31 = lbl_1_bss_7B180), and
the check line is now a check: every file-scope definition left a host object is listed in `host-objects-known.tsv` with
why nothing needs it in the arena (three paddings at 12-09), or the generator stops. Function-local statics (`size` in
live_camera.c and som.c) are not checked.


## How MWCC contracts (measured)

The C does not say where retail has `fmadds`: MWCC's `-fp_contract on` decides. These rules were measured on
MWCC GC/1.3.2 `-O4,p` with probe functions (the cases are in `tests/test_portable.py`, with what the compiler
emitted):

1. Only inside one expression tree. The product must be a direct operand of the `+` or `-`; parentheses do not
   matter, a cast does (even to the same type), a statement boundary does.
2. `P + c` and `P - c` fuse the left product (`fmadd`, `fmsub`). Otherwise `c + P` and `c - P` fuse the right one
   (`fmadd`, `fnmsub`). So `a*b + c*d` is `fmadd(a, b, c*d)`.
3. `-(P) + c` and `c + -(P)` are `fnmsub`; `c - -(P)` is `fmadd`; `-(P) - c` is not fused.
4. `x += P` and `x -= P` fuse (`fmadd`, `fnmsub`), also when `x` is a float and `P` a double product.
5. A minus directly over a fused `P + c` or `P - c` joins it (`fnmadd`, `fnmsub`).
6. A product of two constants is folded and is no product.
7. `M*M + c` where `M` is read through a pointer is not fused (the load is shared); `x += M*M` is.
8. A product that occurs more than once is computed once and then not fused anywhere (common subexpression).
9. The `fp_contract` setting is taken where a function is emitted: an inlined helper contracts as its caller
   does, wherever the helper's text stands.

Rules 8 and 9, and constants MWCC folds through `const` variables, depend on the compiler's dataflow. So the
marking is checked twice:

- **against the assembly** (always): per unit, the fused instructions the rules predict are counted against
  dtk's disassembly by kind; `tables/fma.tsv` has the verdict. The gate (`diffcheck.py`) fails when a site the rule fuses has no
  edit (column "fused, not marked") and lists the units whose assembly has other counts.
- **against the compiler** (`verify_fma.py`, when a built decomp checkout is at hand): each unit is compiled
  with MWCC twice, as the decomp builds it and with every marked site spelt as an intrinsic and contraction
  OFF. Equal code means MWCC fused exactly the marked sites with exactly the marked operands. `--repair` finds,
  for a unit that differs, the one marked site that must stay unfused; those rows are `fma-overrides.tsv`
  (read by the generator; valid for the commit they were made on).

## Per-site overrides (`sites.py`, `site-overrides.tsv`)

Where the decomp's C is right for the Gekko and wrong anywhere else, one call or one declaration at a time, the
decision is a row of `site-overrides.tsv`: the commit it was checked on, the file (`src/<unit>` or a glob, for a TU
prologue's line that every unit of the TU repeats), which occurrence, the decomp's exact text, its replacement in
the decomp's vocabulary (the text passes run over it afterwards), and the asm evidence. Never an edit of the decomp
or of the output. A row whose text is gone, or a table made on another commit, stops the run: the sites must be
checked against the new commit's asm. `diffcheck.py` applies the same rows before it classifies (class `site`).

At 5ccb4540 the rows are: stage 1's resolutions of the calls into its library (an argument riding in a register
from earlier code: D8D8, DAEC, DBE4, DC6C; a result read from f1: D6FC into D46C; D5F0's argument order; the camera
getter that returns `lbl_1_bss_108C`; fn_1_2BF8C's void library calls), and the float rows of
`tables/signatures.tsv`, each against the asm: a wrapper that passes f1 through takes and passes the float (the
curve wrappers 9E14C/9E170/9E194, the libm wrappers, fn_1_875EC, fn_80038EEC, fn_1_18FFC, the fn_1_18214
callbacks); a float result declared `void` is a float; a definition whose float parameter the asm never reads
loses it; arguments in their registers' order; arguments the decomp passes through the stack frame
(fn_1_2A500's two stack words of fn_1_15578); the rule's fused sites the C cannot show (fn_1_28F08: across an
inlined helper; rows marked `fused:` are spelt with MWCC's intrinsics, so `verify_fma.py` checks them); and
fn_1_239C4's macro shifts. `tables/sites.tsv` lists each row with its replacement count.

A row's replacement must be code the memory rule can rewrite. When the memory pass reports a "not located" problem
whose text holds a name that a used row brought in (and the unit's own text lacks), the run stops (portable.py
`sites_unlocated`): that access would stay in host order. The usual cause is a statement expression `({ ... })`
in a subscript or argument. Write the row as a plain call instead: a helper function, declared by a row of its own,
or the call in a block of its own. Two cases of this were found 2026-11-14: rule-sites-hudmove's mask word in
fn_1_CEB38 and fn_1_CDC8C, read byte-swapped (the stray CLEAR TIME / YOU LOSE! / BOMB!); and rule-sites-rumble's
kind and frame count in fn_1_F7338, which were already correct through the helper.

A row that changes a call's argument count leaves the unit's own prototype as the decomp wrote it, so clang
cannot type the call (a RecoveryExpr). The memory rule reads such an expression's operands as a call's arguments
(clang leaves out their LValueToRValue casts); until 2026-11-14 it did not visit them, and fn_8006EFB4's
`lbl_8006D8D8(arg0->unk_2)` read the camera's angle byte-swapped (m102's camera, step 1231), bg_san fn_1_D9D8C a
length. Every such expression is listed in `recovery-known.tsv` with why its generated text is right (39 at
15729eaa: 13 without operands, 6 in units that do not compile, the rest addresses or rewritten reads); a new one stops
the generator (`portable.py`), as a new flagged short call does.

An access the memory rule cannot locate (a load, store, compound assignment, record copy or pointer/integer cast
whose source range astpass cannot match to one expression) is left as the decomp wrote it, so in host order. Until
2026-11-18 such sites were only counted in `tables/memory-problems.tsv`; one in fn_1_438AC,
`((struct { u8 pad[184]; f32 x, y, z; } *)arg1)->x *= scale.x` (`Walker.enclosed()` took the braces and
semicolons of a record defined in a cast for statements'), left every character bone's x scale at zero: the
pilots and the reporter of the Grand Prix interview were drawn crushed (native/charanim; fn_1_71CA0's s16 store had
the same cause). `enclosed()` now reads such a record as one token, and every site still not located is listed in
`unlocated-known.tsv` with why its text is right (14 texts at 3550b902, 22 sites: compound literals copied whole,
whose elements are already stored big-endian into their temporary, and the write-gather pipe's address cast in GX
macros, which `gfx_wg_is` recognises by its low 32 bits); a new one stops the generator.

Two asm-only functions are settled outside the table: fn_80072558 (loads mtxA into the graphics FIFO) leaves the
set (`simset.STOP_FUNCTIONS`), and fn_8000B8AC (waits for the locked cache's DMA queue) is written natively as a
no-op that returns its argument (`names.ASM_NATIVE`, `src/portable/asm_native.c`).

## Exactness audits against the asm (`tables/fma.tsv`, printed by `diffcheck.py`)

- **NaN sense.** MWCC compiles a float `<=`/`>=` through `cror` (false on a NaN, as C) or, where it branches
  around the code, as one bit (`fcmpo; bgt skip`: true on a NaN, so the site must be `ppc_ngt`/`ppc_nlt`). `<`, `>`,
  `==`, `!=` are NaN-correct in every branch form. Per unit, the C's float `<=`/`>=` (with the helpers MWCC
  inlines) are counted against the asm's compares read through `cror`; a unit with more in the C is listed. At
  5ccb4540: 202 and 202, no unit differs, no site needs `ppc_ngt`/`ppc_nlt`.
- **25-bit multiplier.** A single multiply whose multiplier frC holds a double (after `fres`, `frsqrte`, a double
  load or a double operation) rounds frC to 25 bits first: `ppc_fmuls_d`/`ppc_fmadds_d`/`ppc_fmsubs_d`. Per unit,
  the asm's single multiplies whose frC was last written by such an instruction are counted. At 5ccb4540: none.
- **Fused counts.** Units whose asm has other fused counts than the rule's, checked by hand and right as marked,
  are rows of `fma-settled.tsv` (loops MWCC unrolls, a fused sum it computes once); the gate prints them as settled.

## Boundary with stage 1

The generated code includes stage 1's headers and calls names from them; `tables/names.tsv`
lists every one with its use count and whether it was agreed. An asm-only function outside the math library
keeps the decomp's own name and is simply called (`tables/functions.tsv`, status `asm-only` / `no-unit`). The
matrix entries' prototypes are stage 1's: the decomp's units declare some entries with other parameter lists
(`tables/mtx.tsv`), because an argument can ride in a register from earlier code, and those calls are where
`check.py --ppc` (or `gate.sh`'s fifth argument) fails against the real headers. A call that leaves an argument
in a register, or reads a result the C never names, is not mechanical: it needs a decision per site.

`tables/signatures.tsv` is the same question between the decomp's own units: a function whose declarations
disagree on a float, or that is called through `f()` with one, computes other values natively. Its rows are a list,
not a check. The float and `noproto` rows were settled at 5ccb4540 (site overrides, above), and the README said so
until 2026-12-05; new rows came with the d81aab3f0 pin and nothing stopped the generator on them: fn_1_85F90 sent
the start set-up fn_1_23500 its speed through `extern void fn_1_23500();`, so Story's chapters 4 to 6 placed their
machines at speed 0 (fzgx-docs research/unprototyped-calls.md). The calls are now held to their definitions by
`calltypes.py` (below). The `width` rows (a pointer in one declaration, a 32-bit integer in another: 145 at
5ccb4540) are settled by the memory rule's class mem-signature, which also gives a written-out prototype the
definition's float parameters and narrow result. Two units' static helpers of one name are not compared.

### Call types (`calltypes.py`, `calls-known.tsv`)

Every direct call to a function the tree defines is held to the definition, register by register (integers and
pointers r3.., floats f1.., as both native ABIs fill their two banks), after the memory rule's mem-signature has
rewritten the prototypes the units write out:

- **class prototype.** A float the call sends as a double (no prototype, or the `...` of a variadic declaration),
  where the definition reads a float, and a char or short result read as a wider integer: the call is made through a
  cast of the callee, `((void (*)(void *, float))fn_1_23500)(obj, a)`, in the call's own argument order with its own
  integer and pointer types, only the floats and the result the definition's. A promoted float is exact, so the
  cast passes what the Gekko's callee reads; a true double sent to a float parameter is flagged, never cast. At
  d81aab3f0: 14 float calls (5 callers) and 8 results read wider (the Linux build read their upper bits; Windows'
  winabi.py extended them); every call is a row of `tables/calltypes.tsv`.
- **The gate.** The generator stops on a call the rule cannot settle (`flag`: a true double, an unspellable type;
  `missing`: a float register the definition reads and the call does not fill, where arity.py does not take it)
  and on a read of a result the callee never sets (a void definition, a `return;`, a fall off its end: clang's
  -Wreturn-type; followed through `return f();`), unless `calls-known.tsv` gives its verdict. `tables/results.tsv`
  lists the reads. Where the asm says what the console's caller gets, the repair is a site row (fn_80013428,
  fn_12_A7B0, fn_12_2FA90, fn_12_354BC at d81aab3f0); the result rows marked `baseline` were in the tree when the gate
  came and are listed, not read off the asm.

### Locals read before they are set (`astpass.uninit_reads`, `uninit-known.tsv`)

The tree's compile turns every warning off (`-w`), so a local the decomp's C reads on a path that never set it was
invisible. On the console such a read takes whatever its register or stack slot last held (a nonvolatile register:
the caller's value); natively clang may fold it to a constant or read a leftover, and the two targets need not
agree. fn_1_24A4C's `contact` (the restore's +90 test) was one: the console's r30 is never 0 there, and clang
happened to fold the read to 1 on both targets (wreck-2, now a site row).

- **The pass.** The AST pass's own clang parse carries -Wuninitialized, -Wsometimes-uninitialized and
  -Wconditional-uninitialized; each warning in the unit becomes [function, variable, line, kind] (line of the unit as
  the decomp writes it, site rows applied). The results ride in the AST cache and the memo with the unit's others.
- **The gate.** A hit in the race's closures (`UNINIT_RACE_CLOSURES`: step, frame, setup, ghost, uncertain) stops
  the generator unless `uninit-known.tsv` lists its function and variable with a verdict read off the asm:
  `cannot happen` (no path that runs reads it unset), `cannot matter` (read, value unused), `explicit by site row`,
  or `open` (real; what to do changes a race and is the owner's call). Every hit, race or not, is a row of
  `tables/uninit.tsv`. At d81aab3f0: 186 hits, 59 in the race's closures (all listed: 2 open, both outside the race state).
- **Cost.** clang's analysis runs inside the parse the pass already does. Measured 2026-12-09 (PC not quiet, 4 jobs):
  clang over all 5372 units 47.6 s CPU without the three warnings, 51.2 s with (+3.6 s, about +1 s wall); the whole
  generator with no cache 152.9 s before, 140.1 s and 153.3 s after (no difference beyond noise). With the AST cache
  or the memo only changed units are parsed again, and their results carry the hits.
- The decomp's text and the generated tree can differ in what clang flags (fn_1_1EBD4's `t`, `t2` show only in the
  generated tree); both are listed.

## Tests

`python3 -m unittest discover -s tests`: the lexer and edit list, the unit rule, each text pass, the kernel
translator, the contraction rules against the compiler's measured output, macro write-out and the memory rule. No decomp or game file needed;
the type-pass cases need clang (`PORTABLE_CLANG`).

## More of the game's modules (`--modules`, native/gp-spike, 2026-11-17, work in progress)

fze.winning.rel (module 15, the cup's ceremony) is a default module since native/grandprix's ceremony (2026-11-17:
simset.MODULE_NUMBER / MODULE_CLOSURES, walked after OPT); its rows are in the default tables. The modules' walk also
takes CRI's AHX decoder the ceremony attaches (simset.MODULE_TAKE_DOL: fn_80051E64 down, 50 functions of main.dol).
The others below stay behind the switch.

`portable.py generate --presentation --modules interview[,sel,movie,movie_module]` (build-fast.sh:
`NATIVE_MODULES=...`) walks each named module as the Options module is walked (simset.MODULE_IDS, enable_modules:
every function a seed, opt_stopped's rule, after OPT); its own site rows are `site-overrides-modules.tsv`, appended by
tools/fastbuild.py only then. Off by default: the default tree is byte for byte the same. `PORTABLE_MEASURE=1` turns the
three stops (new arity flags, unlocated site code, new RecoveryExprs) into prints, for counting only: a tree made so is
never one to run. The Grand Prix spike's counts and what is left: scratchpad solo-modes/gp-spike.md. Known open: module
17 (interview) is past sim_mem.h's 16 section rows and app_module.c's / sim_step.c's id < 16; the arity flags and
link stubs listed there.
