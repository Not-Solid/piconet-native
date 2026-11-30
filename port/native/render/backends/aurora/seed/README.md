# The renderer's seed

The one file of this folder the renderer reads: `fzr_imm_seed.bin`, beside the program. (render1-vk25, 2026-11-26: Dawn's pipeline
seed `initial_pipeline_cache.tar.xz` and its README sections are deleted: Dawn is gone and the last reader of its database, the
generator's unit pass tests/fzr_gen_unit, reads this seed now; fzr's stock list `fzr_stock.tar.xz` (fzr_forms_seed.txt) had no
reader left and is deleted too. Their history: git log of this folder.)

## fzr_imm_seed.bin (render1 step 5, decision 19)
The immediate forms' seed: the packet route's form keys (whole gx::PipelineConfig records, lib/fzr/imm_seed.hpp) met over the
screens a player reaches. Shipped beside the program (the renderer's build copies it beside the library, port/native/render/CMakeLists.txt; land.sh,
package.sh, package-linux.sh and release.sh ship it: land-lib.sh FZR_LISTS); the start's walk reads it by
imm_seed::configs and tells the keys ahead. Made by runs with AURORA_FZR_IMM_SEED_OUT=<file>, joined by
app/tools/imm-seed-merge.py. A change of gx::PipelineConfig (its size or GXPipelineConfigVersion) makes the file unread: make it again.

Since render1 step 10 (3b) the file is FORMAT 3: each record carries its key's CALLER (the handlers' table name of the code that
drew it, lib/fzr/handlers.hpp; 0 for the rule's keys) and route. The program reads a key with a caller EXPANDED across that
caller's per-path state combos (lib/fzr/imm_seed_expand.hpp; the combos are app/tools/handlers-census.py's handlers_combos.inc,
from the generated tree), so a state the caller's code sets on another call path is prepared with the key. The callers come from
a re-collect: the sweep's games (app/tools/imm-seed-sweep/test_imm_seed_sweep.py) on a program that writes format 3, merged over
the rule's file: `imm-seed-merge.py fzr_imm_seed.bin <the rule's file> sweep-*.bin` (a key's caller-0 record is dropped where it
has a caller).

Since render1-a3r14 (decision 37 + decision 32) the file is THE RULE's output, 21,050 keys (format 2, 9.5 MB, md5 02d387d6), made
with no game and no GPU by the census (backends/aurora/tools/list_rule.hpp: the callers' table k_callers, the placed objects of
init/race.gma, the swap axis, the code-set forms, the line drawers' rule, the Per-pixel lighting look crossed):

    pipeline_census --disc EXTRACTED/files --list-rule callers --list-base <the 394-key base, git show 91239f0:<this file>>
      --list-check met-seed2.bin,run1-keys.txt,seed-walk-not-in-394.bin,sweep-a3r13-d3.bin --list-patch patch.txt
      --list-look ppl --list-out fzr_imm_seed.bin

(the --list-check files are runs' AURORA_FZR_IMM_SEED_OUT keys: the met forms no mesh makes join whole as code-set forms; kept in
render1's out folders, named in agent_docs/render1/step3.md "CHECKPOINT render1-a3r14"). A run with AURORA_FZR_IMM_SEED_OUT=<file>
also writes every key it met outside the seed to <file>.unmet.txt (the log prints the first 16).
