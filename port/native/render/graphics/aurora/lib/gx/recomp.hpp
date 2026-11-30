#pragma once

// The static-recomp seam: a retail GX stream addresses display lists, vertex arrays, textures, TLUTs and copy destinations by
// guest address, written as raw CP/BP registers. (render1-vk39, 2b) ONE VIEW of the game's main memory answers them: the host's
// block (aurora_present_start's config->ram), an address its physical offset (the mask 0x1FFFFFFF, virtual or physical alike),
// in place of GXRuntime's resolver chain (the host's resolver, the backend's setter, its bridge, the setter here). No view: none
// resolve.

#include <cstdint>

struct GXTexObj_;
struct GXTlutObj_;

namespace aurora::gx::recomp {

// The host's main memory, at the start (its size fixed from there): base null, none
void set_ram(const void* base, std::uint32_t size) noexcept;
// The block somewhere else (GX_AURORA_RAM_BASE: a second race's cut moves it; GX_AURORA_LAYER another race's), on the stream's
// thread: the block it was
const void* move_ram(const void* base) noexcept;
// (render1-vk43) GX_AURORA_RAM_BASE, the stream's thread: the block moved (a second race's cut), the copies kept in it (the menu's, a
// picture kept over the cut) found at the same guest addresses from its new place, said in one line; GX_AURORA_LAYER's is move_ram
void ram_moved(const void* base) noexcept;
// (render1-vk167) the cuts so far (ram_moved's count): the cut's line (core.cpp)
std::uint64_t ram_moves() noexcept;
const void* ram() noexcept;  // the block now (any thread; null: none)
std::uint32_t ram_size() noexcept;
bool has_ram() noexcept;
// `address` (a guest address, its physical offset taken) as host memory: `data` there, `available` the bytes from it to the
// block's end. False (data null, available 0) with no view, size 0 or an address past the block
bool resolve_guest_address(std::uint32_t address, std::uint32_t size, const void** data, std::uint32_t* available);

std::uint32_t texture_byte_size(const GXTexObj_& obj) noexcept;
// (render1-vk133, no-late-reads.md) THE ONE GATE: an object with no texels given (obj.data null) is REFUSED here, counted and said as a
// FAILURE: game memory is never read on a renderer thread. retail_mips: the retail mip rule; gate_line: the stop's count
bool resolve_texture_data(GXTexObj_& obj) noexcept;
bool retail_mips(const GXTexObj_& obj) noexcept;
void gate_line() noexcept;
// (tex1) a palette from the TEXTURE record's upload: (render1-vk133) REFUSED by the gate (a read of game memory): never a palette
bool resolve_tlut_at(std::uint32_t physical, std::uint32_t entries, std::uint32_t format, std::uint32_t objId, std::uint32_t version,
                     GXTlutObj_* out) noexcept;

} // namespace aurora::gx::recomp
