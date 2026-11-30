#pragma once
// THE IMMEDIATE FORMS' SEED (render1 step 5, main's decision 19): the packet route's form keys (whole gx::PipelineConfig records,
// not shaders and not hashes) met over every screen a player reaches, shipped beside the program as `fzr_imm_seed.bin`. The start's
// walk (batch.cpp) reads them once by configs() and tells them to the immediate module (imm_forms::told_ahead), which makes each for the
// scene's layout and every other layout asked: so nothing of the immediate route is made after the cover lifts, cold or warm.
// THE FILE: format 3 (render1-a3r2, imm_seed_file.hpp; render1 step 10 (3b)): each distinct ShaderConfig once, then each key a small
// record (its shader's index, its CALLER and route, the config's other bytes). A head of another format, size or version: not read.
// THE EXPANSION (render1 step 10 (3b)): a key with a caller is read with its caller's per-path combos applied (handlers.hpp Combo),
// so a state the caller's code sets on another path is prepared with the key; the rule's keys (caller 0) are read as they are.
// THE COLLECTION (a test word, for the sweep that makes the seed): AURORA_FZR_IMM_SEED_OUT=<file>: every key the packet route
// interns in the run (rec::intern_form's first sight) is written there at the run's end, a file of the same form;
// app/tools/imm-seed-merge.py joins several runs' files into the one seed. THE COUNT (every run): "immediate forms not in the
// seed: N (after the lift: M)" at the run's end. Stream thread for met(); configs() any thread.
#include "../gx/pipeline.hpp"
#include "imm_seed_file.hpp"

#include <cstddef>
#include <vector>

namespace aurora::fzr::imm_seed {
// the shipped seed's configs (read once beside the program; later calls answer from that read): the count
size_t configs(std::vector<gx::PipelineConfig>& out) noexcept;
// (render1-a3r9, item 2b) the same configs in place: read once, never changed after, so the reference stands for the run (no copy)
const std::vector<gx::PipelineConfig>& all() noexcept;
// the packet route met a key for the first time this run (rec::intern_form), or a list call's span drew by it (packet_imm::call_draw,
// render1-b5i3: the same plain key its pipeline takes, so the seed collects and counts the list spans too); a key met again: nothing
void met(const gx::PipelineConfig& key) noexcept;
// (render1-vk105, any thread) the seed holds `key`'s form (its canonical key's hash among the seed's keys)
bool has(const gx::PipelineConfig& key) noexcept;
// (render1-b5m2) the drawer of the next key met: the last IMM's caller and the route (0 an immediate packet, 1 a part's packet of
// draw bytes: the burners' / effects'; 2 a list call's span, `who` its draw mark), for the count line's names of the keys not in the seed
void caller(uint32_t who, uint32_t part) noexcept;
// (render1 step 10 (3a)) the last caller() told, from any thread (the forms' loud line names it)
void last_caller(uint32_t& who, uint32_t& part) noexcept;
// a frame ended (the cover's lift is latched here: a key met after it is counted apart)
void frame() noexcept;
// the run's end: the count line, and the collected keys written when AURORA_FZR_IMM_SEED_OUT names a file
void finish() noexcept;
// the file's two halves (the merge tool's twin): false when the file is not a seed of this build's config form
// (render1 step 10 (3b)) `callers` (when given) each key's caller and route, beside it (format 3)
bool read_file(const char* path, std::vector<gx::PipelineConfig>& out, std::vector<imm_seed_file::Who>* callers = nullptr) noexcept;
bool write_file(const char* path, const std::vector<gx::PipelineConfig>& keys, const std::vector<imm_seed_file::Who>* callers = nullptr) noexcept;
}  // namespace aurora::fzr::imm_seed
