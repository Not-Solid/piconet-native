# The renderer's seed

The one file of this folder: `fzr_imm_seed.bin`, THE RECORDS of the immediate forms' seed (lib/fzr/imm_seed.hpp). (render1-vk25,
2026-11-26: Dawn's pipeline seed `initial_pipeline_cache.tar.xz` and fzr's stock list `fzr_stock.tar.xz` are deleted; their
history: git log of this folder.)

## What the seed is (gpu-2, 2026-12-06: its two halves)
The immediate route's form keys (whole gx::PipelineConfig records) told ahead, so nothing of the route is made after the cover
lifts. Two halves, both by THE RULE (lib/fzr/imm_seed_expand.hpp per_caller: a family is told only the states its own drawers
can set; gpu-seed-1):

- THE BUILD's HALF. The renderer's build copies this file beside the library (port/native/render/CMakeLists.txt), then
  render/tools/fzr_spirv_pack runs the rule over its records and writes the told keys beside it, `fzr_imm_told.bin` (the same
  format, every record caller 0), and compiles their stages into `fzr_spirv.bin`. The start reads the told keys as they are: no
  expansion in the start. All three files ship (land-lib.sh FZR_LISTS, release-stage.sh, package-linux.sh).
- THE WALK's HALF. Every model mesh's record comes from THE DISC WALK (lib/fzr/disc_walk.cpp imm_record): the disc's model files
  with the mods' files laid over them, each mesh list's key as the game's GX state holds it (its structure and its own material
  state; the engine's neutral K2 / K3 post stages cut, gma.cpp's neutralTail; its Per-pixel lighting form, look_keys.hpp
  per_pixel_applies), caller 0. The walk's thread runs the rule over this file's records plus the walk's and keeps the keys it
  adds with its result (`fzr_walk.bin`, keyed on the files, the build and both seed files). The seed is complete when that part
  is told; the cover waits for it.

A change of gx::PipelineConfig (its size or GXPipelineConfigVersion) makes the file unread: re-key it.

## The file, format 3 (lib/fzr/imm_seed_file.hpp)
Each distinct ShaderConfig once; each record its shader's index, its CALLER (the handlers' table name of the code that drew it,
lib/fzr/handlers.hpp; 0: no drawer named) and route, and the config's other bytes.

## What remains in it and where each part comes from (gpu-2 cut-over)
348 records (md5 f35b539b). Before the cut 38,531 records (md5 b51cf5a0), told 7,346 keys; 472 route pipelines (one colour
layout, SDR). Dropped:

- 37,497 caller-0 records whose canonical key (lib/fzr/form_key.hpp) the walk makes from the unmodded disc;
- 686 caller-0 records of an older key form (a bump texgen keyed from TEXCOORDn: neither route keys one so today; program.cpp
  SetTexCoordGen2 and shadow.cpp state_of key it as TEX0 with the emboss source n). Re-keyed so, every one of them (28 canonical
  pairs) is a form the walk makes. Their 238 old-form pipelines were made for a key no route asks.

What is left:

- 149 records with a drawer named (the handlers' table): the code-set immediate draws (the HUD, the effects, the host's menu).
  Their CALLER TAGS COME FROM RECORDED RUNS (render1 step 10 (3b): the sweep's games on a program that wrote each key's drawer).
  The rule tells each named caller's families with that caller's states (its records and its code's combos,
  app/tools/handlers-census.py's handlers_combos.inc, from the generated tree).
- 199 caller-0 records in 79 canonical pairs that no model file gives: no normal with a vertex colour (21 pairs: GXBegin's
  code-set forms), no normal and no vertex colour (28), a line mode (3: the line drawers), a normal (27: lit 20, unlit 7; among
  them the model forms with a post stage ON, which the walk never turns on: the K2 / K3 post stages are the code's,
  models_entry.cpp's words 17 and 18). These records come from recorded runs too (the met forms the deleted rule joined whole,
  render1-a3r14).

Said plainly: run-derived records and caller tags remain, for the code-set half only. What would replace them is a census of each
drawer's GX set-up from the generated code (the handlers' table already names the drawers and handlers-census.py already reads
their state combos from the generated tree; it would need each drawer's vertex format, TEV and texgen set-up the same way), and,
for the post stages, the walk crossing K2 / K3 on where the code can turn them on.

The cut was made offline with no game and no GPU from the walk's kept result of an unmodded start: gpu-2's tool
(`cutover SEED.bin fzr_walk.bin OUT.bin`, kept in the worker's out folder, not in the repo). Its counts: the cut file alone (the
build's half): 1,460 told keys, 124 route pipelines, 14 ms of the rule; the cut file plus the walk's records (the walk's half
joined): 10,550 told keys, 578 route pipelines, ~210 ms on the walk's thread (kept with its result). No key of the build's half is
missing from the joined seed (the rule is monotone). The start's log says the walk's check: `[fzr-walk] (gpu-2) THE SEED's WALK
PART: ... the records file's caller-0 keys the walk also makes N` (0 with this file).

The file is never extended from runs. A run that meets a form outside the complete seed says so: the lift line's
`the immediate forms NOT IN THE SEED (made in play) N` (land-lib.sh's seed check: 0, or the landing fails).
