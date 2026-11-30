// The motion blur's numbers (mblur.hpp): the host's GX_AURORA_POST as an encoder task of the frame, the held machine, the fields a
// picture spans. The blur itself is drawn by the Vulkan backend at the frame's WorldDrawn point (mblur_vk.cpp).
#include "mblur.hpp"

#include "fifo.hpp"
#include "gbuffer.hpp"
#include "rt_format.hpp"
#include "../screen/screen.hpp"

#include <aurora/gfx.hpp>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>

namespace aurora::gx::mblur {
namespace {
u32 s_still = 0;  // 1 + the held machine, 0 none (the stream's thread)
std::atomic<gfx::EncoderTaskId> s_task{gfx::InvalidEncoderTask};
struct Payload {
  float shutter = 0;  // seconds
  u32 flags = 0;      // GX_AURORA_POST_*
};
std::atomic<float> s_trueFields{1}, s_betweenFields{1};
std::atomic<bool> s_trueCut{true};
} // namespace

bool set_still(u32 machine) noexcept {
  if (machine == s_still)
    return false;
  s_still = machine;
  return true;
}

u32 draw_flags(u32 tag, u32 still) noexcept {
  if (still == 0)
    return 0;
  const u32 kind = rt::tag_kind(tag);
  // AURORA_TAG_BODY's low byte is 1 + the machine (racer order); a burner's is its slot in the game's pool, no machine's:
  // the flames stay blurred
  return kind == 1u && (tag & 0xFFu) == still ? 1u : 0u;
}

u32 draw_flags(u32 tag) noexcept { return draw_flags(tag, s_still); }

bool post_of(uint64_t type, const void* payload, uint32_t size, float& shutter, u32& flags) noexcept {
  if (type == gfx::InvalidEncoderTask || type != s_task.load(std::memory_order_acquire) || size < sizeof(Payload))
    return false;
  Payload p;
  std::memcpy(&p, payload, sizeof p);
  shutter = p.shutter, flags = p.flags;
  return true;
}

void post(u32 flags, float shutter) noexcept {
  static bool told = false;
  if (!told) {
    told = true;
    std::fprintf(stderr, "aurora: motion blur: the host's first post: shutter %.1f ms, flags %u; the motion target %s%s\n",
                 shutter * 1000.0f, flags,
                 gbuffer::kept() ? "on" : gbuffer::on() ? "off (the host's Motion Blur is off)" : "off (no AURORA_MBLUR=1 at the start)",
                 screen::g_graphicsConfig.gbuffer ? ", AURORA_GBUF's buffers on: no blur" : "");
  }
  if (!gbuffer::on() || screen::g_graphicsConfig.gbuffer)
    return;  // (no motion attachment of the blur's: none; the G-buffer's debug buffers are not blurred over)
  shutter = std::max(shutter, 0.f);  // (0: Motion Blur off, the place alone)
  if (s_task.load(std::memory_order_relaxed) == gfx::InvalidEncoderTask)
    s_task.store(gfx::register_encoder_task_type({.label = "Motion blur", .again = true}), std::memory_order_release);
  const Payload p{.shutter = std::min(shutter, 0.1f), .flags = flags};
  const fifo::HoldDrain hold;  // (from inside the stream: no drain of it)
  gfx::push_encoder_task(s_task.load(std::memory_order_relaxed), &p, sizeof p);
}

void note_true_frame(float fields, bool cut) noexcept { s_trueFields.store(fields), s_trueCut.store(cut); }
void note_between(float fields) noexcept { s_betweenFields.store(fields); }
float fields(bool between) noexcept { return (between ? s_betweenFields : s_trueFields).load(); }
bool true_cut() noexcept { return s_trueCut.load(); }
} // namespace aurora::gx::mblur
