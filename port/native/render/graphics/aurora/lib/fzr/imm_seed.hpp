#pragma once
// THE IMMEDIATE FORMS' SEED (render1 step 5, main's decision 19; gpu-2: its two halves): the immediate route's form keys (whole
// gx::PipelineConfig records, not shaders and not hashes) told ahead, so nothing of the route is made after the cover lifts.
// THE RECORDS (`fzr_imm_seed.bin` beside the program, format 3: imm_seed_file.hpp): what the game's CODE sets that no model file
// gives: the immediate draws' own forms (the HUD, the effects, the lines, the host's menu), some with the drawer that drew them (its
// CALLER, the handlers' table name). Since gpu-2 the file holds no model mesh's record: those come from THE DISC WALK (disc_walk.cpp),
// which reads every model file of the disc with the mods' files laid over them and hands the seed, for every mesh list, the record the
// rule makes of it (its structure and its own material state, no drawer named: caller 0), kept between starts with the walk's result.
// THE RULE (gpu-seed-1, imm_seed_expand.hpp per_caller) over the records: a family is told only the states its own drawers can set.
// WHERE IT RUNS (gpu-2): never in the start's frame. The build runs it over the file (render/tools/fzr_spirv_pack: told_of) and ships
// the told keys beside the program (`fzr_imm_told.bin`, kToldName), which all() reads at the first frame; the walk's thread runs it
// over the file's records AND the walk's (walk_part) when it walks, and keeps the keys the walk adds with its result; add() tells them
// when the walk is ready. Until then the seed is not COMPLETE: a form asked before it is made in front and judged when it completes
// (imm_forms.cpp find: "NOT IN THE SEED" only for a form the complete seed lacks).
#include "../gx/pipeline.hpp"
#include "imm_seed_file.hpp"
#include "imm_seed_expand.hpp"

#include <cstddef>
#include <vector>

namespace aurora::fzr::imm_seed {
constexpr const char* kRecordsName = "fzr_imm_seed.bin";  // the records (committed: port/native/render/backends/aurora/seed/)
constexpr const char* kToldName = "fzr_imm_told.bin";     // the build's told keys of the records (made by fzr_spirv_pack)
// THE RULE over records (each with its drawer: 0 none): the told keys, canonical (form_key), in a fixed order
void told_of(const std::vector<gx::PipelineConfig>& records, const std::vector<uint32_t>& who, std::vector<gx::PipelineConfig>& out,
             imm_seed_expand::PerCaller* stats = nullptr);
// (any thread) the records file beside the program (read once; empty when absent or of another config form), with its drawers
const std::vector<gx::PipelineConfig>& records(const std::vector<uint32_t>** who = nullptr) noexcept;
// (any thread) THE BUILD's TOLD KEYS beside the program (fzr_imm_told.bin, read once, never expanded at the start; the reference
// stands for the run): what the first frame tells
const std::vector<gx::PipelineConfig>& all() noexcept;
// (any thread) the told file's and the records file's bytes' hash and size (the walk's kept result is keyed on them: another seed,
// another walk part)
uint64_t told_identity() noexcept;
uint64_t records_identity() noexcept;
// (the walk's thread) THE WALK's PART: the rule over the records and the walk's own (caller 0), less the build's told keys; `fileMade`
// (when given) the records file's caller-0 keys the walk also makes (0 once the file holds no mesh record)
void walk_part(const std::vector<gx::PipelineConfig>& walkRecords, std::vector<gx::PipelineConfig>& out, size_t* fileMade = nullptr,
               imm_seed_expand::PerCaller* stats = nullptr);
// (stream thread, once) the walk's part told ahead (it stays put for the run: by pointer) and the seed COMPLETE; null: no walk part
// (no disc walk): complete as it is
void add(const std::vector<gx::PipelineConfig>* part) noexcept;
// (any thread) the seed is complete (the walk's part told, or no walk)
bool complete() noexcept;
// (any thread) the seed holds `key`'s form (its canonical key's hash among the told keys and the walk's part)
bool has(const gx::PipelineConfig& key) noexcept;
// the file's two halves: false when the file is not a seed of this build's config form; `callers` (when given) each key's drawer
bool read_file(const char* path, std::vector<gx::PipelineConfig>& out, std::vector<imm_seed_file::Who>* callers = nullptr) noexcept;
bool write_file(const char* path, const std::vector<gx::PipelineConfig>& keys, const std::vector<imm_seed_file::Who>* callers = nullptr) noexcept;
}  // namespace aurora::fzr::imm_seed
