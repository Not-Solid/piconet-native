// THE IMMEDIATE FORMS' SEED (imm_seed.hpp): the build's told keys read at the first frame, the walk's part added when it is ready
#include "imm_seed.hpp"
#include "imm_forms.hpp"
#include "form_key.hpp"

#include "../gfx/hash.hpp"
#include "../gfx/pipeline_cache.hpp"
#include "../io.hpp"

#include <SDL3/SDL_filesystem.h>

#include <atomic>
#include <cstdio>
#include <mutex>
#include <string>
#include <unordered_set>

namespace aurora::fzr::imm_seed {
namespace {
std::mutex g_lock;
bool g_recordsRead = false, g_toldRead = false;
std::vector<gx::PipelineConfig> g_records;  // (the records file, as read)
std::vector<uint32_t> g_recordsWho;
uint64_t g_recordsId = 0;
std::vector<gx::PipelineConfig> g_told;    // (the build's told keys, as read)
uint64_t g_toldId = 0;
std::unordered_set<uint64_t> g_seedKeys;   // (the told keys' and the walk part's hashes: canonical keys)
std::atomic<bool> g_complete{false};

std::string beside(const char* name) {
  const char* base = SDL_GetBasePath();
  return base != nullptr ? io::fs_path_to_string(io::fs_path_from_string(base) / name) : std::string{};
}
bool slurp(const std::string& path, std::vector<uint8_t>& b) noexcept {
  std::FILE* in = path.empty() ? nullptr : std::fopen(path.c_str(), "rb");
  if (in == nullptr)
    return false;
  uint8_t chunk[1 << 16];
  for (size_t n; (n = std::fread(chunk, 1, sizeof chunk, in)) != 0;)
    b.insert(b.end(), chunk, chunk + n);
  std::fclose(in);
  return true;
}
void read_told() noexcept {  // (under g_lock)
  if (g_toldRead)
    return;
  g_toldRead = true;
  const double t0 = gfx::ms_since_process_start();
  const std::string path = beside(kToldName);
  std::vector<uint8_t> b;
  if (!slurp(path, b) || !imm_seed_file::decode(b.data(), b.size(), g_told)) {
    g_told.clear();
    std::fprintf(stderr, "[fzr-imm] !!! THE SEED: no told keys beside the program (%s: absent or of another config form): the "
                 "immediate route tells nothing ahead !!!\n", path.c_str());
    return;
  }
  g_toldId = xxh3_hash_s(b.data(), b.size()) ^ (uint64_t{b.size()} << 1);
  for (const auto& c : g_told)
    g_seedKeys.insert(xxh3_hash(c));
  std::fprintf(stderr, "[fzr-imm] THE SEED (gpu-2: the build's told keys of the records, the rule run when the renderer was built): %zu "
               "keys read in %.1f ms (%s)\n", g_told.size(), gfx::ms_since_process_start() - t0, path.c_str());
}
}  // namespace

bool read_file(const char* path, std::vector<gx::PipelineConfig>& out, std::vector<imm_seed_file::Who>* callers) noexcept {
  std::vector<uint8_t> b;
  return slurp(path, b) && imm_seed_file::decode(b.data(), b.size(), out, callers);
}
bool write_file(const char* path, const std::vector<gx::PipelineConfig>& keys, const std::vector<imm_seed_file::Who>* callers) noexcept {
  std::FILE* f = std::fopen(path, "wb");
  if (f == nullptr)
    return false;
  const auto b = imm_seed_file::encode(keys, callers);
  const bool ok = std::fwrite(b.data(), 1, b.size(), f) == b.size();
  return std::fclose(f) == 0 && ok;
}

void told_of(const std::vector<gx::PipelineConfig>& records, const std::vector<uint32_t>& who, std::vector<gx::PipelineConfig>& out,
             imm_seed_expand::PerCaller* stats) {
  imm_seed_expand::per_caller(
      records, who, [](const void* p, size_t n) { return static_cast<uint64_t>(xxh3_hash_s(p, n)); },
      [](const gx::PipelineConfig& c) { return form_key::canonical(c); }, out, stats);
}

const std::vector<gx::PipelineConfig>& records(const std::vector<uint32_t>** who) noexcept {
  const std::lock_guard lock{g_lock};
  if (!g_recordsRead) {
    g_recordsRead = true;
    std::vector<imm_seed_file::Who> w;
    std::vector<uint8_t> b;
    if (!slurp(beside(kRecordsName), b) || !imm_seed_file::decode(b.data(), b.size(), g_records, &w))
      g_records.clear(), w.clear();
    else
      g_recordsId = xxh3_hash_s(b.data(), b.size()) ^ (uint64_t{b.size()} << 1);
    g_recordsWho.resize(w.size());
    for (size_t i = 0; i < w.size(); i++)
      g_recordsWho[i] = w[i].who;
  }
  if (who != nullptr)
    *who = &g_recordsWho;
  return g_records;
}

const std::vector<gx::PipelineConfig>& all() noexcept {
  const std::lock_guard lock{g_lock};
  read_told();
  return g_told;
}
uint64_t told_identity() noexcept {
  const std::lock_guard lock{g_lock};
  read_told();
  return g_toldId;
}

uint64_t records_identity() noexcept {
  (void)records();
  const std::lock_guard lock{g_lock};
  return g_recordsId;
}

void walk_part(const std::vector<gx::PipelineConfig>& walkRecords, std::vector<gx::PipelineConfig>& out, size_t* fileMade,
               imm_seed_expand::PerCaller* stats) {
  const std::vector<uint32_t>* who = nullptr;
  const std::vector<gx::PipelineConfig>& recs = records(&who);
  std::vector<gx::PipelineConfig> keys;
  std::vector<uint32_t> callers;
  keys.reserve(recs.size() + walkRecords.size()), callers.reserve(recs.size() + walkRecords.size());
  keys.insert(keys.end(), recs.begin(), recs.end()), callers.insert(callers.end(), who->begin(), who->end());
  keys.insert(keys.end(), walkRecords.begin(), walkRecords.end()), callers.resize(keys.size(), 0u);
  std::vector<gx::PipelineConfig> joint;
  told_of(keys, callers, joint, stats);
  std::unordered_set<uint64_t> built;
  for (const auto& c : all())
    built.insert(xxh3_hash(c));
  out.clear();
  for (const auto& c : joint)
    if (!built.contains(xxh3_hash(c)))
      out.push_back(c);
  if (fileMade != nullptr) {
    std::unordered_set<uint64_t> walked;
    for (const auto& c : walkRecords)
      walked.insert(xxh3_hash(form_key::canonical(c)));
    size_t n = 0;
    for (size_t i = 0; i < recs.size(); i++)
      n += (*who)[i] == 0 && walked.contains(xxh3_hash(form_key::canonical(recs[i]))) ? 1u : 0u;
    *fileMade = n;
  }
}

void add(const std::vector<gx::PipelineConfig>* part) noexcept {
  {
    const std::lock_guard lock{g_lock};
    read_told();
    if (part != nullptr)
      for (const auto& c : *part)
        g_seedKeys.insert(xxh3_hash(c));
  }
  g_complete.store(true, std::memory_order_release);
  if (part != nullptr && !part->empty())
    imm_forms::told_ahead_kept(part->data(), part->size());
  imm_forms::seed_complete();  // (the forms asked before it judged now)
}
bool complete() noexcept { return g_complete.load(std::memory_order_acquire); }

bool has(const gx::PipelineConfig& key) noexcept {
  const uint64_t h = xxh3_hash(form_key::canonical(key));
  const std::lock_guard lock{g_lock};
  read_told();
  return g_seedKeys.contains(h);
}
}  // namespace aurora::fzr::imm_seed
