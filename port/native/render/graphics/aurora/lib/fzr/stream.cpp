// fzr::stream (stream.hpp): THE RECORD READER of the GONE build (F step 2; worker nogx5). The stream's bytes framed by the framing table
// own table, ONE dispatch by command kind. Nothing of the GX path (no g_gxState, no decode, no settle): the draws come from the
// packets and the RECORDS the native reader put in the stream (rec.hpp), the copies from the COPY packet (render1-vk27)
// (render1-vk111: no list taker: the host counts its list calls). CORE: no game symbol, address, file format or rule row (the host commands are Aurora's protocol, GXAurora.h).
#include "stagecpu.hpp"
#include "stream.hpp"
#include "tlist.hpp"

#include "fzr.hpp"
#include "rec.hpp"
#include "../gfx/recording.hpp"
#include "../gx/gx.hpp"
#include "../gx/mblur.hpp"
#include "../gx/mirror_vk.hpp"
#include "../gx/recomp.hpp"
#include "../gx/sload.hpp"
#include "../gx/texture.hpp"

#include <dolphin/gx/GXAurora.h>
#include <dolphin/gx/GXTexture.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace aurora::gx::fifo {
extern bool g_drawingOff;    // (pipe.cpp: set_drawing_off, Patch 25)
extern bool g_coverPending;  // (pipe.cpp: the host's cover)
extern bool g_keepLift;      // (pipe.cpp: set_keep_lift, render1-a4q)
}  // namespace aurora::gx::fifo

// THE FRAMING TABLE (render1-vk31: moved here with the immediate route's deletion; the exe binds aurora_present_rec_host_length by name).
// (render1-vk111) only host commands reach the framing now (a layer's replayed bytes, a put of several host commands): no GX command,
// no draw, no register write comes as stream bytes, so every other byte is not a command (read as one byte, counted)
namespace {
// the header bytes of the command that `op` starts (a host command: 3, its full length then from its sub-command); 0: not a command
uint32_t command_length(uint8_t op) noexcept { return op == 0x50 ? 3u : 0u; }
}  // namespace

extern "C" {
uint32_t aurora_present_rec_host_length(uint32_t sub) {
  switch (sub) {
  case 0x0034: return 11;     // GX_AURORA_DESTROY_COPY_TEX: a u64
  case 0x0042: return 4;      // GX_AURORA_SET_DRAWS_BLOCKING: a byte
  case 0x0068: return 11;     // GX_AURORA_POST: the cut flags and the shutter
  case 0x0075: return 11;     // GX_AURORA_MEM_WRITTEN: address, size
  case 0x007D: return 19;     // GX_AURORA_MEM_WRITTEN_IN: a u64, address, size (render1-vk96)
  case 0x0076: return 11;     // GX_AURORA_RAM_BASE: a u64
  case 0x0077: return 23;     // GX_AURORA_LAYER: layer, flags, a u64, the cull mask
  case 0x0078: return 15;     // GX_AURORA_COPY_DEST_HOST: a u32 and a u64
  case 0x0079: return 9;      // GX_AURORA_FZR: part, op, a u32 size; its bytes follow
  case 0x007A: return 7;      // GX_AURORA_SCENE_LOAD: a u32 size; its bytes follow
  case 0x007C: return 7;      // GX_AURORA_PACKET (render1 step 2): a u32 size; the packet follows
  case 0x0090: return 23;     // GX_AURORA_PREPARE_TEXTURE: five u32
  default: return 7;          // a u32 (COVER 0x62, KEEP 0x64, MOTION_STILL 0x69, TEX_WRITES 0x74)
  }
}
}  // extern "C"

namespace aurora::fzr {
// (render1-a4i, part_copies.cpp) the pictures the game keeps, in a frame not drawn: copies made in a kept target, and lost
extern uint64_t g_copiesKept, g_copiesLost;
extern uint64_t g_keepLifts, g_keepKept;  // (part_copies.cpp; render1-a4q)
bool copies_kept_open() noexcept;
}  // namespace aurora::fzr
namespace aurora::fzr::stream {
namespace {
// (render1-vk111) THE PACKETS the stream reads at their place (the host's gfx_fzr.c "THE PACKETS' TRANSPORT"; u8 kind, u8 a, u8 b, u8 c,
// then the kind's bytes): kHost, a host command and its following bytes (render1-s10e); kCopy, a copy's record in front of the copy
// command (render1-vk27: rec.hpp fzr_rec_copy; flag 1 THE START, no copy; flag 2 a copy to the display). No other kind is written (the
// FRAME / FRAME_END / VIEW marks had no reader and went with render1-vk111): another is a writer's bug, counted on the stream's line
constexpr uint8_t kPacketHost = 4, kPacketCopy = 34;
inline uint32_t be32(const uint8_t* p) noexcept {
  return uint32_t{p[0]} << 24 | uint32_t{p[1]} << 16 | uint32_t{p[2]} << 8 | p[3];
}
inline uint64_t be64(const uint8_t* p) noexcept { return uint64_t{be32(p)} << 32 | be32(p + 4); }
inline float bef(const uint8_t* p) noexcept {
  const uint32_t w = be32(p);
  float f;
  std::memcpy(&f, &w, 4);
  return f;
}

Counts g_n;
uint32_t g_layerCull = 0;  // (nogx6t) GX_AURORA_LAYER's cull word, kept at the layer switch as command_processor.cpp's sLayerCull
// (render1-vk27, cut D1) THE LAYER THE STREAM DRAWS NOW: GX_AURORA_LAYER's own words (the layer, its flags), kept at the switch
// (the recorder's TAG slot 10 took the same words at the same command: a NO_COPY_WAIT or DROP command switches nothing)
uint32_t g_layerTo = 0, g_layerFlags = 0;

// the framing state (a command whole; its following bytes collected)
uint8_t g_buf[96];
uint32_t g_have = 0, g_need = 0;
uint64_t g_skip = 0;  // (the open host command's following bytes still to collect)
uint64_t g_pieces = 0, g_piecesBusy = 0;  // (render1-a3s23: walk's pieces, and those begun not idle)
std::vector<uint8_t> g_payload;  // the bytes that follow a host command (a packet's, a scene load's)
uint8_t g_cmd[96];               // the host command they follow
uint32_t g_cmdLen = 0;
// the copy's host name (GX_AURORA_COPY_DEST_HOST)
const void* g_hostCopyDest = nullptr;
bool g_keepLifted = false;  // (render1-a4q) drawing back on for a kept tile in a frame left out (GX_AURORA_KEEP)
uint32_t g_hostCopyPhys = UINT32_MAX;

void not_taken(const char* who) noexcept {
  ++g_n.hostNotTaken;
  rec::fallback(who, rec::kNotDrawn);
}

void packet(const uint8_t* c, const uint8_t* data, uint32_t size) noexcept {
  const uint8_t part = c[3], op = c[4];  // (the command's bytes in place: the stream's g_cmd, or the typed list's entry)
  ++g_n.packets;
  FZR_STAGE_SAMPLED("dr_packet");  // (nogxT: every host packet)
  // (nogxA2) under AURORA_STAGE_CPU_EVERY only (a measure): each packet clocked whole by its part and op ("pk_PP_OO"), so a
  // STALL line names the packet a long drain held; with the default stride no clock here
  const bool pkLive = stagecpu::g_stride == 1 && stagecpu::on() && part < 32;
  const uint64_t pk0 = pkLive ? stagecpu::tsc() : 0;
  fzr::packet(part, op, data, size);  // (a part's packet, in the stream's order; part 13, the recorder's, is gone: render1-vk30)
  if (pkLive) {
    static char names[32][256][12];  // (the drain's thread only)
    char* nm = names[part][op];
    if (nm[0] == 0)
      std::snprintf(nm, sizeof names[0][0], "pk_%02X_%02X", part, op);
    const uint64_t t = stagecpu::tsc() - pk0;
    stagecpu::add(nm, t, t, 1, 0, t);
  }
}

// (nogxZ) under AURORA_STAGE_CPU_EVERY only (stride 1: a measure): each host command and copy clocked whole by its kind, so a
// single stall inside the drain names its command ("dr_host_0079" = a packet, ...); with the default stride no clock here
struct EveryStage {
  const char* what;
  bool live;
  uint64_t t0 = 0;
  explicit EveryStage(const char* w) noexcept : what(w), live(stagecpu::g_stride == 1 && stagecpu::on()) {
    if (live)
      t0 = stagecpu::tsc();
  }
  ~EveryStage() {
    if (live) {
      const uint64_t t = stagecpu::tsc() - t0;
      stagecpu::add(what, t, t, 1, 0, t);
    }
  }
};
const char* host_stage_name(uint32_t sub) noexcept {
  static char names[256][16];
  if (sub > 0xFF)
    return "dr_host_other";
  if (names[sub][0] == 0)
    std::snprintf(names[sub], sizeof names[sub], "dr_host_%04X", sub);
  return names[sub];
}

// A COPY from its COPY packet's record (rec::copy_now: taken in packet_in, right in front of the copy command)
void copy(uint32_t value) noexcept {
  EveryStage every{"dr_copy"};
  FZR_STAGE_SAMPLED("dr_copy_s");  // (render1-vk23)
  ++g_n.copies;
  const bool toDisplay = (value >> 14 & 1u) != 0;
  const rec::CopyRecord* c = rec::copy_now();
  if (toDisplay && g_keepLifted) {  // (render1-a4q: a kept tile's span ends at the latest with its frame)
    gx::fifo::g_drawingOff = true, g_keepLifted = false;
  }
  if (gx::fifo::g_drawingOff) {  // (a frame not drawn copies nothing ... outside a target: part_copies.cpp, render1-a4i)
    if (!toDisplay)
      ++g_copiesLost;
    return;
  }
  if (c == nullptr) {
    rec::fallback("stream.cpp copy", rec::kNoRecord);
    return;
  }
  if (toDisplay) {
    if (g_layerTo == 0)
      gx::sload::display_copy();  // (render1-vk165, THE COVER: a world change's frame is never presented without its command)
    gx::copy_xfb(value);
    ++g_n.frames;
  } else {
    const void* dest = nullptr;
    if (g_hostCopyDest != nullptr && c->destPhys == g_hostCopyPhys) {
      dest = g_hostCopyDest;
    } else {
      const uint32_t w = std::max(c->width, 1u), h = std::max(c->height, 1u);
      const uint32_t bytes = w <= 0xFFFF && h <= 0xFFFF ? GXGetTexBufferSize(static_cast<u16>(w), static_cast<u16>(h), c->format, GX_FALSE, 0) : 0;
      uint32_t avail = 0;
      if (!gx::recomp::resolve_guest_address(c->destPhys, std::max(bytes, 1u), &dest, &avail))
        dest = nullptr;
    }
    if (dest == nullptr)
      return rec::fallback("stream.cpp copy: no destination", rec::kNotDrawn);
    gx::copy_tex(dest, c->clear ? GX_TRUE : GX_FALSE);
    if (copies_kept_open())
      ++g_copiesKept;
  }
}

void packet_in(const uint8_t* p, uint32_t n) noexcept;
// A HOST COMMAND, whole (its following bytes in `data` when it has them)
void host(const uint8_t* c, uint32_t len, const uint8_t* data, uint32_t size) noexcept {
  const uint32_t sub = uint32_t{c[1]} << 8 | c[2];
  EveryStage every{stagecpu::g_stride == 1 ? host_stage_name(sub) : nullptr};
  ++g_n.host;
  switch (sub) {
  case GX_AURORA_FZR:
    return packet(c, data, size);
  case GX_AURORA_SCENE_LOAD:  // (render1-vk22: the scene load on the Vulkan walk, gx/sload.hpp)
    return gx::sload::command(data, size, gx::fifo::g_drawingOff);
  case GX_AURORA_PACKET:  // (render1 step 2: a layer's or a traced run's packet, read as bytes)
    return packet_in(data, size);
  case GX_AURORA_POST:
    if (!gx::fifo::g_drawingOff) {
      gx::mblur::post(be32(c + 3), bef(c + 7));
      // (Mirror mode: after the blur's task, which reads the world as drawn; before the scene load's keep, which keeps it as shown)
      gx::mirror::post((be32(c + 3) & GX_AURORA_POST_MIRROR_MASK) >> GX_AURORA_POST_MIRROR_SHIFT);
      gx::sload::posted();  // (the HUD's share kept)
    }
    return;
  case GX_AURORA_MOTION_STILL:
    gx::mblur::set_still(be32(c + 3));
    return;
  case GX_AURORA_HUD_END:  // (render1-vk144: the game's HUD's pass ends; the scene load's hold laid back here)
    if (!gx::fifo::g_drawingOff && be32(c + 3) == GX_AURORA_HUD_END_WORD)
      gx::sload::hud_end();
    return;
  case GX_AURORA_SET_DRAWS_BLOCKING:
    gfx::set_draws_blocking(c[3] != 0);
    return;
  case GX_AURORA_DESTROY_COPY_TEX:
    return gx::evict_copy_texture(reinterpret_cast<const void*>(be64(c + 3)));
  case GX_AURORA_COPY_DEST_HOST:
    g_hostCopyDest = reinterpret_cast<const void*>(be64(c + 7));
    g_hostCopyPhys = g_hostCopyDest != nullptr ? be32(c + 3) : UINT32_MAX;
    return;
  case GX_AURORA_TEX_WRITES:
    return gx::texture::set_write_tracking(be32(c + 3));
  case GX_AURORA_MEM_WRITTEN:
    return gx::texture::mem_written(be32(c + 3), be32(c + 7));
  case GX_AURORA_MEM_WRITTEN_IN:
    return gx::texture::mem_written_in(reinterpret_cast<const void*>(be64(c + 3)), be32(c + 11), be32(c + 15));
  case GX_AURORA_PREPARE_TEXTURE:  // (five words: mode0, mode1, image0, image3, size; the texels follow)
    return gx::texture::prepare_static_texture(data, size, be32(c + 3), be32(c + 7), be32(c + 11), be32(c + 15));
  case GX_AURORA_RAM_BASE:
    gx::sload::world_moved();  // (render1-vk165: THE COVER's frames after it are of the world the change goes to)
    return gx::recomp::ram_moved(reinterpret_cast<const void*>(be64(c + 3)));
  case GX_AURORA_LAYER: {
    const uint32_t flags = be32(c + 7);
    const auto* ram = reinterpret_cast<const void*>(be64(c + 11));
    if ((flags & GX_AURORA_LAYER_NO_COPY_WAIT) != 0)
      return;  // (the drop shadows' copy waits: the GX path's regs.cpp counter; the parts' copies wait by their own rule)
    if ((flags & GX_AURORA_LAYER_DROP) != 0)
      return gx::drop_copy_textures(ram);
    g_layerCull = be32(c + 19);  // (nogx6t) the kinds this layer never draws (the GX path's sLayerCull, the same place)
    g_layerTo = be32(c + 3), g_layerFlags = flags;
    gx::layer_check::drawn(g_layerTo, flags);  // (render1-vk172: THE LAYER CHECK)
    if (ram != nullptr)
      gx::recomp::move_ram(ram);  // (another race's memory, nothing moved)
    return;
  }
  case GX_AURORA_COVER:
    // (nogx6t) THE HOST'S FULL COVER (0x0062, inside the host groups' range, so it was read past before: the frame stayed drawing off
    // from aurora_present's set_cover_pending to its end, every list culled, its copies left out, "cover's bytes but no cover command"):
    // what came before in this frame is seen by no one; drawing on from here, as the GX path's command processor does
    if (be32(c + 3) == GX_AURORA_COVER_WORD) {
      if (gx::fifo::g_coverPending) {
        gx::fifo::g_coverPending = false;
        gx::fifo::g_drawingOff = false;
      }
    }
    return;
  case GX_AURORA_KEEP: {
    // (render1-a4q) A KEPT TILE IN A FRAME LEFT OUT: drawing back on from the tile's start (TILE) to the copy's KEEP (or the
    // tile's end), so the picture kept is the one a drawn frame keeps; the rest of the frame stays left out (catch-up holds)
    const uint32_t word = be32(c + 3);
    if (word == GX_AURORA_KEEP_TILE) {
      if (gx::fifo::g_keepLift && gx::fifo::g_drawingOff && !gx::fifo::g_coverPending && !g_keepLifted)
        gx::fifo::g_drawingOff = false, g_keepLifted = true, ++g_keepLifts;
    } else if ((word == GX_AURORA_KEEP_WORD || word == GX_AURORA_KEEP_TEND) && g_keepLifted) {
      gx::fifo::g_drawingOff = true, g_keepLifted = false;
      g_keepKept += word == GX_AURORA_KEEP_WORD ? 1u : 0u;
    }
    return;
  }
    break;
  }
  static uint32_t said = 0;
  if (said++ < 8)
    std::fprintf(stderr, "[fzr-stream] host command %04X: no taker\n", sub);
  not_taken("stream.cpp a host command with no taker");
  (void)len;
}

// the bytes that follow a host command (its payload: a packet's, a scene load's, texels)
uint64_t follow_of(const uint8_t* c, uint32_t sub) noexcept {
  if (sub == GX_AURORA_FZR)
    return be32(c + 5);
  if (sub == GX_AURORA_SCENE_LOAD || sub == GX_AURORA_PACKET)
    return be32(c + 3);
  if (sub == GX_AURORA_PREPARE_TEXTURE)
    return be32(c + 19);
  return 0;
}

// (render1-s10e, step 10 (a)(i)) A PACKET AT ITS PLACE: a HOST packet (kPacketHost: u8 4, three 0, the command, its following bytes)
// is the host command, run here as the typed list's kHost entry runs it; a COPY packet makes its copy
void packet_in(const uint8_t* p, uint32_t n) noexcept {
  if (p[0] == kPacketCopy && n == 4u + sizeof(fzr_rec_copy)) {  // (render1-vk27) THE COPY PACKET: the copy made here
    fzr_rec_copy raw;
    std::memcpy(&raw, p + 4, sizeof raw);
    rec::copy_take(raw);
    gfx::detail::frame_start_resolve();  // (a frame begun before the START: its start from it now)
    if ((p[1] & 1u) == 0) {
      copy(raw.control);
      rec::copy_done();
    }
    return;
  }
  if (n >= 4u + 3u && p[0] == kPacketHost && p[4] == 0x50) {
    const uint8_t* c = p + 4;
    const uint32_t sub = uint32_t{c[1]} << 8 | c[2];
    const uint32_t len = aurora_present_rec_host_length(sub);
    if (len >= 3u && 4u + uint64_t{len} <= n) {
      const uint64_t follow = follow_of(c, sub);
      if (4u + len + follow == n) {
        ++g_n.hostPackets;
        if (follow == 0)
          host(c, len, nullptr, 0);
        else
          host(c, len, c + len, static_cast<uint32_t>(follow));
        return;
      }
    }
  }
  ++g_n.hostPacketsBad;  // (a writer's bug: a bad framing or a kind no one writes; counted on the stream's line, never drawn from)
}

// a whole command (its header; a host command whole). (render1-vk111) only host commands are framed: nothing else is a command
void command() noexcept {
  const uint8_t* c = g_buf;
  ++g_n.commands;
  const uint32_t sub = uint32_t{c[1]} << 8 | c[2];
  const uint64_t follow = follow_of(c, sub);
  if (follow == 0)
    return host(c, g_have, nullptr, 0);
  std::memcpy(g_cmd, c, g_have);
  g_cmdLen = g_have;
  g_payload.clear();
  g_skip = follow;
}
}  // namespace

void read(const uint8_t* p, uint32_t n) noexcept {
  static const bool ready = (parts(), true);  // (nogx5e's ask: init_parts has run, so the list taker is set, before the first command)
  (void)ready;
  FZR_STAGE_SAMPLED("dr_read");  // (render1-vk23: stream bytes framed command by command)
  g_n.bytes += n;
  while (n != 0) {
    if (g_skip != 0) {
      const uint32_t k = g_skip < n ? static_cast<uint32_t>(g_skip) : n;
      g_payload.insert(g_payload.end(), p, p + k);
      g_skip -= k, p += k, n -= k;
      if (g_skip == 0)
        host(g_cmd, g_cmdLen, g_payload.data(), static_cast<uint32_t>(g_payload.size()));
      continue;
    }
    // (nogxM, P5 step 1) A WHOLE COMMAND IN THE BYTES GIVEN is taken at once (its length as the byte-by-byte way below works it
    // out): one copy of its few bytes, no loop pass a byte. A command cut by the end of the bytes goes the old way
    if (g_have == 0 && n >= 3) {
      uint32_t whole = command_length(p[0]);
      if (whole != 0 && p[0] == 0x50)
        whole = aurora_present_rec_host_length(uint32_t{p[1]} << 8 | p[2]);
      if (whole != 0 && whole <= n && whole <= sizeof g_buf) {
        std::memcpy(g_buf, p, whole);
        g_have = g_need = whole, p += whole, n -= whole;
        command();
        g_have = 0;
        continue;
      }
    }
    g_buf[g_have++] = *p++, n--;
    if (g_have == 1) {
      g_need = command_length(g_buf[0]);
      if (g_need == 0) {
        ++g_n.unknown, g_have = 0;  // (not a command byte: read as one byte, counted)
        continue;
      }
    } else if (g_have == 3 && g_buf[0] == 0x50) {
      g_need = aurora_present_rec_host_length(uint32_t{g_buf[1]} << 8 | g_buf[2]);
    }
    if (g_have < g_need)
      continue;
    command();
    g_have = 0;
  }
}

// THE TYPED FRAME LIST (nogxW, P5; tlist.hpp): entries in order. THE ONE RULE: in place only when the framing above is idle (no
// command half read, nothing following being taken or skipped) and the entry is whole by this reader's own tables (its length,
// its follow); every other entry's original bytes are read as stream bytes. So every taker is called as the stream would call it
void walk(const uint8_t* p, uint32_t n) noexcept {
  static const bool ready = (parts(), true);  // (as read's: init_parts has run before the first command)
  (void)ready;
  // (render1-a3s23) a piece must begin at a whole command (the exe cuts only there: gfx_dev.c out_flush_soft); one that begins
  // while the framing is not idle (a command half read, a draw's bytes being skipped) eats its first entries as those bytes
  ++g_pieces;
  if (!(g_have == 0 && g_skip == 0))
    ++g_piecesBusy;
  while (n >= sizeof(tlist::Head)) {
    tlist::Head h;
    std::memcpy(&h, p, sizeof h);
    const uint8_t* body = p + sizeof h;
    const uint64_t whole = sizeof h + uint64_t{h.size};
    if (whole > n) {  // (a writer's bug: never cut an entry; what is there is read as bytes)
      read(body, n - static_cast<uint32_t>(sizeof h));
      return;
    }
    p += whole, n -= static_cast<uint32_t>(whole);
    const bool idle = g_have == 0 && g_skip == 0;
    if (h.kind == tlist::kPacketGive && h.size == 8) {  // (render1-s10j (a)(ii): a packet buffer read to its end)
      uint64_t a;
      std::memcpy(&a, body, 8);
      tlist::give(reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(a)));
      continue;
    }
    if (h.kind == tlist::kPacketAt && h.size == 16) {  // (render1-s10j (a)(ii): a packet where the host put it, read in place)
      uint64_t a;
      uint32_t z;
      std::memcpy(&a, body, 8), std::memcpy(&z, body + 8, 4);
      const uint8_t* q = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(a));
      if (idle && h.complete != 0 && z >= 7 && q[0] == 0x50 && (uint32_t{q[1]} << 8 | q[2]) == GX_AURORA_PACKET && be32(q + 3) == z - 7u) {
        g_n.bytes += z;
        ++g_n.commands;
        packet_in(q + 7, z - 7u);
      } else {
        read(q, z);
      }
      continue;
    }
    if (idle && h.complete != 0 && h.kind == tlist::kHost && h.size >= 3 && body[0] == 0x50) {
      const uint32_t sub = uint32_t{body[1]} << 8 | body[2];
      const uint32_t len = aurora_present_rec_host_length(sub);
      if (len == h.cmdLen && len <= h.size && len <= sizeof g_buf) {
        const uint64_t follow = follow_of(body, sub);
        if (len + follow == h.size) {
          g_n.bytes += h.size;
          ++g_n.commands;
          if (follow == 0)
            host(body, len, nullptr, 0);
          else
            host(body, len, body + len, static_cast<uint32_t>(follow));
          continue;
        }
      }
    }
    g_n.framed += h.size;  // (render1-vk111: the bytes the framing reads: a layer's replayed frame, a put of several host commands)
    read(body, h.size);
  }
  if (n != 0)
    read(p, n);  // (a writer's bug: a cut head; read as bytes)
}

void frame_end() noexcept {
  fzr::frame_end();
  // (render1-vk77, E9) THE WINDOW's LINES (this one, the parts', the packets', the routes', the lists') every 300 stream frames ONLY
  // WITH THE STATS SWITCH (AURORA_PART_STATS; AURORA_FZR_STREAM_LINE is gone): a hot thread writes no line by line to the log in play
  static const uint32_t every = partstats_on() ? 300u : 0u;
  static uint32_t frames = 0;
  if (every != 0 && ++frames % every == 0) {
    const Counts& c = g_n;
    std::fprintf(stderr,
                 "[fzr-stream] the record reader (F step 2), %u stream frames: %llu bytes (through the framing %llu: a layer's replayed "
                 "frames, puts of several host commands), %llu commands (%llu unknown bytes); packets %llu; copies %llu (to the display "
                 "%llu); host commands %llu, no taker %llu (as HOST packets %llu, bad packets %llu)\n",
                 frames, (unsigned long long)c.bytes, (unsigned long long)c.framed, (unsigned long long)c.commands,
                 (unsigned long long)c.unknown, (unsigned long long)c.packets, (unsigned long long)c.copies, (unsigned long long)c.frames,
                 (unsigned long long)c.host, (unsigned long long)c.hostNotTaken, (unsigned long long)c.hostPackets,
                 (unsigned long long)c.hostPacketsBad);
    std::fprintf(stderr, "[fzr-stream] pieces walked %llu, begun not idle (inside a command: must stay 0) %llu\n",
                 (unsigned long long)g_pieces, (unsigned long long)g_piecesBusy);
    if (tlist::on())
      tlist::line("the window");  // (nogxW, P5)
    tlist::mem_line("the window");  // (nogxW: both settings, the page faults by window)
    // THE PARTS' AND ENGINES' OWN LINES (nogx6m, main 15:3x): in GONE nobody else calls fzr::lines (command_processor.cpp's partstats
    // is not built), so a NO_GX run was blind to what each part did with the draws it took. Here, at the reader's window, always:
    // `[fzr-parts]` (the dispatch: offered / taken / given back), `[fzr-engine]` (each engine:
    // taken, given back by cause, drawn / not drawn), then every part's own line, each over this window's frames
    fzr::lines(static_cast<double>(every));
    std::fflush(stderr);
  }
}

uint32_t layer_now() noexcept { return g_layerTo; }
uint32_t layer_flags() noexcept { return g_layerFlags; }
bool layer_culls(uint32_t kind) noexcept {
  return (g_layerCull != 0 && kind < 32u && ((g_layerCull >> kind) & 1u) != 0);
}
const Counts& counts() noexcept { return g_n; }
}  // namespace aurora::fzr::stream
