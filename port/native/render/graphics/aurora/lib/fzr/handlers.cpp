// fzr::handlers: the handlers' table (handlers.hpp says what and why).
#include "handlers.hpp"

#include <algorithm>
#include <cstdio>
#include <iterator>

namespace aurora::fzr::handlers {
namespace {
constexpr Row kRows[] = {
#include "handlers_table.inc"
};
static_assert(std::size(kRows) == FZR_HANDLERS_ROWS, "the table's rows as the census wrote them");
constexpr Combo kCombos[FZR_HANDLERS_COMBOS + 1] = {
#include "handlers_combos.inc"
};
}  // namespace

const Row* find(uint32_t name) noexcept {
  const auto it = std::lower_bound(std::begin(kRows), std::end(kRows), name, [](const Row& r, uint32_t n) { return r.name < n; });
  return it != std::end(kRows) && it->name == name ? it : nullptr;
}
const Row* rows(size_t& count) noexcept {
  count = std::size(kRows);
  return kRows;
}
const Combo* combos(const Row& row) noexcept { return kCombos + row.combo; }
uint32_t list_writes() noexcept {
  static constexpr uint32_t kListCallers[] = {FZR_HANDLERS_LIST_CALLERS};
  uint32_t out = 1u << 3;  // (colour and alpha written: the state the game holds where no path sets them)
  for (const uint32_t name : kListCallers) {
    const Row* r = find(name);
    if (r == nullptr)
      continue;
    const Combo* cs = combos(*r);
    for (uint32_t i = 0; i < r->combos; ++i) {
      const int16_t c = cs[i].v[Combo::ColourWrite], a = cs[i].v[Combo::AlphaWrite];
      out |= 1u << ((c < 0 || c != 0 ? 2u : 0u) | (a < 0 || a != 0 ? 1u : 0u));
    }
  }
  return out;
}
std::string name_of(uint32_t name) {
  char b[24];
  if (name == FZR_HANDLERS_MENU_GX)  // (render1-s10l, main's ruling (b)) the host's menu drawer's own caller id
    return "menu_gx";
  if (name >= 0x80000000u)
    std::snprintf(b, sizeof b, "fn_%08X", name);
  else
    std::snprintf(b, sizeof b, "fn_%u_%X", name >> 24, name & 0xFFFFFFu);
  return b;
}
std::string line() {
  char b[96];
  std::snprintf(b, sizeof b, "callers found %u / table rows %zu / no run-time axes %u", FZR_HANDLERS_FOUND, std::size(kRows),
                FZR_HANDLERS_NO_AXES);
  return b;
}
}  // namespace aurora::fzr::handlers
