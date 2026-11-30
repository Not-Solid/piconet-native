// THE IMMEDIATE FORMS' SEED (imm_seed.hpp). Nothing of a game in here: whatever keys the packet route met in the sweep's runs
#include "imm_seed.hpp"
#include "imm_seed_file.hpp"
#include "imm_seed_expand.hpp"
#include "form_key.hpp"

#include "batch.hpp"
#include "handlers.hpp"
#include "../gfx/hash.hpp"
#include "../io.hpp"

#include <SDL3/SDL_filesystem.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_set>

namespace aurora::fzr::imm_seed {
namespace {
constexpr const char* kName = "fzr_imm_seed.bin";

std::mutex g_lock;
bool g_read = false;
std::vector<gx::PipelineConfig> g_seed;   // (the shipped seed, as read)
std::unordered_set<uint64_t> g_seedKeys;  // (its keys' hashes: the route's own, form_key canonical's hash)
std::vector<gx::PipelineConfig> g_met;    // (stream thread: the keys met this run, in their order)
std::vector<imm_seed_file::Who> g_metWho;  // (render1 step 10 (3b): each met key's caller, beside it; a key met again by another
                                           // caller is kept again with that caller, so the file holds each key's every caller)
size_t g_expanded = 0, g_withCaller = 0, g_metKeys = 0;  // (render1 step 10 (3b): the seed's keys its callers' combos added; its records with a caller)
uint64_t g_notIn = 0, g_notInAfter = 0;
bool g_wasHolding = false, g_lifted = false;
uint64_t g_frames = 0;
thread_local uint32_t t_who = 0, t_part = 0;
struct Named {  // (render1-b5m2: a key not in the seed, named in the count line: its drawer, its frame, the nearest seed key)
  size_t met;   // (its index in g_met)
  uint32_t who, part;
  uint64_t frame;
  bool after;
};
std::vector<Named> g_named;

void read_seed() noexcept {  // (under g_lock)
  if (g_read)
    return;
  g_read = true;
  if (const char* base = SDL_GetBasePath(); base != nullptr) {
    const std::string path = io::fs_path_to_string(io::fs_path_from_string(base) / kName);
    std::vector<imm_seed_file::Who> who;
    std::vector<gx::PipelineConfig> keys;
    if (read_file(path.c_str(), keys, &who)) {
      std::vector<gx::PipelineConfig> more;
      for (size_t i = 0; i < keys.size(); i++)
        if (who[i].who != 0)
          ++g_withCaller, imm_seed_expand::expand(keys[i], who[i].who, more);
      g_seed.reserve(keys.size() + more.size());
      size_t own = 0;
      for (auto* set : {&keys, &more}) {
        for (auto& c : *set)  // (THE FORM KEY, form_key.hpp: the seed by structure; its values are every draw's own data)
          if (form_key::canon(c); g_seedKeys.insert(xxh3_hash(c)).second)
            g_seed.push_back(c);
        own = own == 0 ? g_seed.size() : own;
      }
      const size_t records = keys.size();
      g_expanded = g_seed.size() - own;
      // THE SEED FROM DATA (step 10 lane A item 4, A3; DESIGN INVARIANTS 0 and 2): a draw's pipeline is its FAMILY and its real
      // pipeline STATE, and the code puts no rule between the two (any state a caller sets may meet any structure it draws), so the
      // seed is every family of the keys above (their structures, canon'd) times every state of them (the callers' combos, the
      // handlers' table: code), never a pairing met in a run. (render1-vk52, form_key.hpp (7): the depth and the cull are the draw's
      // own state, canon() leaves them out, so a state here is the blend, the masks and the destination alpha alone)
      const size_t pairs = g_seed.size();
      std::vector<gx::ShaderConfig> fams;
      std::vector<gx::PipelineConfig> states;
      {
        std::unordered_set<uint64_t> f, st;
        for (const auto& c : g_seed) {
          if (f.insert(xxh3_hash(c.shaderConfig)).second)
            fams.push_back(c.shaderConfig);
          gx::PipelineConfig t = c;
          t.shaderConfig = gx::ShaderConfig{};
          if (st.insert(xxh3_hash(t)).second)
            states.push_back(t);
        }
      }
      for (const auto& t : states)
        for (const auto& sc : fams) {
          gx::PipelineConfig c = t;
          c.shaderConfig = sc;
          if (form_key::canon(c); g_seedKeys.insert(xxh3_hash(c)).second)
            g_seed.push_back(c);
        }
      std::fprintf(stderr, "[fzr-imm] THE SEED FROM DATA (lane A item 4): families %zu x states %zu: %zu keys (the keys' own pairs %zu)\n",
                   fams.size(), states.size(), g_seed.size(), pairs);
      std::fprintf(stderr, "[fzr-imm] the immediate forms' seed %s: %zu keys (%zu records, %zu with a caller; the callers' combos added %zu)\n",
                   path.c_str(), g_seed.size(), records, g_withCaller, g_expanded);
    } else {
      std::fprintf(stderr, "[fzr-imm] the immediate forms' seed: none beside the program (%s)\n", path.c_str());
    }
  }
}
}  // namespace

// (render1-a3r2) format 2, the compact form (imm_seed_file.hpp): the shaders once, small records
bool read_file(const char* path, std::vector<gx::PipelineConfig>& out, std::vector<imm_seed_file::Who>* callers) noexcept {
  std::FILE* in = std::fopen(path, "rb");
  if (in == nullptr)
    return false;
  std::vector<uint8_t> b;
  uint8_t chunk[1 << 16];
  for (size_t n; (n = std::fread(chunk, 1, sizeof chunk, in)) != 0;)
    b.insert(b.end(), chunk, chunk + n);
  std::fclose(in);
  return imm_seed_file::decode(b.data(), b.size(), out, callers);
}
bool write_file(const char* path, const std::vector<gx::PipelineConfig>& keys, const std::vector<imm_seed_file::Who>* callers) noexcept {
  std::FILE* f = std::fopen(path, "wb");
  if (f == nullptr)
    return false;
  const auto b = imm_seed_file::encode(keys, callers);
  const bool ok = std::fwrite(b.data(), 1, b.size(), f) == b.size();
  return std::fclose(f) == 0 && ok;
}

size_t configs(std::vector<gx::PipelineConfig>& out) noexcept {
  const std::lock_guard lock{g_lock};
  read_seed();
  out.insert(out.end(), g_seed.begin(), g_seed.end());
  return g_seed.size();
}

const std::vector<gx::PipelineConfig>& all() noexcept {
  const std::lock_guard lock{g_lock};
  read_seed();
  return g_seed;
}

bool has(const gx::PipelineConfig& key) noexcept {
  const uint64_t h = xxh3_hash(form_key::canonical(key));
  const std::lock_guard lock{g_lock};
  read_seed();
  return g_seedKeys.contains(h);
}

void met(const gx::PipelineConfig& key) noexcept {
  const std::lock_guard lock{g_lock};
  read_seed();
  // (render1-b5i3) one key once a run: two routes meet it (rec::intern_form, the packet's; packet_imm::call_draw, a list call's span)
  static std::unordered_set<uint64_t> seen, seenWho;
  const uint64_t h = xxh3_hash(form_key::canonical(key));  // (THE FORM KEY: the seed's own keys are canon's)
  if (!seen.insert(h).second) {
    if (t_who != 0 && seenWho.insert(h ^ (uint64_t{t_who} * 0x9E3779B97F4A7C15ull)).second)  // (render1 step 10 (3b): another caller)
      g_met.push_back(key), g_metWho.push_back({t_who, t_part});
    return;
  }
  seenWho.insert(h ^ (uint64_t{t_who} * 0x9E3779B97F4A7C15ull));
  ++g_metKeys;
  g_met.push_back(key), g_metWho.push_back({t_who, t_part});
  if (!g_seedKeys.contains(h)) {
    ++g_notIn, g_notInAfter += g_lifted ? 1u : 0u;
    g_named.push_back({g_met.size() - 1, t_who, t_part, g_frames, g_lifted});
  }
}
std::atomic<uint64_t> g_lastCaller{0};  // (render1 step 10 (3a): the last caller for the forms' loud line, any thread)
// (render1-vk77, E9: the callers' sets met this run, an insert at every IMM packet only to count them, are gone with their lines)
void caller(uint32_t who, uint32_t part) noexcept {
  t_who = who, t_part = part;
  g_lastCaller.store(uint64_t{part} << 32 | who, std::memory_order_relaxed);
}
void last_caller(uint32_t& who, uint32_t& part) noexcept {
  const uint64_t v = g_lastCaller.load(std::memory_order_relaxed);
  who = static_cast<uint32_t>(v), part = static_cast<uint32_t>(v >> 32);
}

void frame() noexcept {
  ++g_frames;
  if (g_lifted)
    return;
  const bool holding = cover_holding();
  g_wasHolding = g_wasHolding || holding;
  g_lifted = g_wasHolding && !holding;
}

void finish() noexcept {
  const std::lock_guard lock{g_lock};
  std::fprintf(stderr, "[fzr-imm] immediate forms not in the seed: %llu (after the lift: %llu); met this run %zu, the seed %zu\n",
               static_cast<unsigned long long>(g_notIn), static_cast<unsigned long long>(g_notInAfter), g_metKeys, g_seed.size());
  std::fprintf(stderr, "[fzr-imm] %s\n", handlers::line().c_str());
  // (render1-a3r14) every key not in the seed is kept: the first 16 are printed, the whole list goes to "<AURORA_FZR_IMM_SEED_OUT>.unmet.txt"
  const char* out = std::getenv("AURORA_FZR_IMM_SEED_OUT");
  const bool toFile = out != nullptr && out[0] != '\0';
  std::string all;
  size_t shown = 0;
  for (const Named& n : g_named) {  // (each: the byte offsets where it differs from the nearest seed key, the first 12)
    if (shown >= 16 && !toFile)
      break;
    const auto* k = reinterpret_cast<const uint8_t*>(&g_met[n.met]);
    size_t best = SIZE_MAX, bestN = SIZE_MAX;
    for (size_t i = 0; i < g_seed.size(); i++) {
      const auto* s = reinterpret_cast<const uint8_t*>(&g_seed[i]);
      size_t d = 0;
      for (size_t b = 0; b < sizeof(gx::PipelineConfig) && d < bestN; b++)
        d += k[b] != s[b] ? 1u : 0u;
      if (d < bestN)
        best = i, bestN = d;
    }
    std::string at;
    if (best != SIZE_MAX) {
      const auto* s = reinterpret_cast<const uint8_t*>(&g_seed[best]);
      for (size_t b = 0, w = 0; b < sizeof(gx::PipelineConfig) && w < 12; b++)
        if (k[b] != s[b]) {
          char t[32];
          std::snprintf(t, sizeof t, " %zu:%u>%u", b, s[b], k[b]);
          at += t, w++;
        }
    }
    char near[96] = "no seed read";
    if (best != SIZE_MAX)
      std::snprintf(near, sizeof near, "the nearest seed key %zu differs in %zu bytes (offset:seed>this):", best, bestN);
    char line[1024];
    std::snprintf(line, sizeof line, "[fzr-imm]   not in the seed: key %016llx from %s, the last IMM's caller 0x%x, frame %llu%s; %s%s\n",
                 static_cast<unsigned long long>(xxh3_hash(g_met[n.met])),
                 n.part == 2 ? "a list call's span (packet_imm call_draw; its mark)" : n.part != 0 ? "a part's packet (burners / effects)" : "an immediate packet", n.who, static_cast<unsigned long long>(n.frame),
                 n.after ? " (after the lift)" : "", near, at.c_str());
    if (shown++ < 16)
      std::fputs(line, stderr);
    all += line;
  }
  if (!toFile)
    return;
  {
    const std::string path = std::string(out) + ".unmet.txt";
    FILE* f = std::fopen(path.c_str(), "wb");
    const bool wrote = f != nullptr && std::fwrite(all.data(), 1, all.size(), f) == all.size();
    if (f != nullptr)
      std::fclose(f);
    std::fprintf(stderr, "[fzr-imm] the unmet list: %zu keys %s %s\n", g_named.size(), wrote ? "written to" : "NOT written to", path.c_str());
  }
  const bool ok = write_file(out, g_met, &g_metWho);
  std::fprintf(stderr, "[fzr-imm] AURORA_FZR_IMM_SEED_OUT: %zu records (key, caller) %s %s\n", g_met.size(), ok ? "written to" : "NOT written to", out);
}
}  // namespace aurora::fzr::imm_seed
