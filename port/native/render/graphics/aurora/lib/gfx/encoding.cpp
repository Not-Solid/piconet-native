// (render1-vk17: Dawn deleted) what is left of the render worker's encoding: the frame's hooks (gfx.hpp) and a test's sums of
// each true frame's recorded data. Every frame is drawn by the Vulkan backend's walk (lib/vk/vk.cpp frame_end).
#include "encoding.hpp"

#include "../gx/gx.hpp"
#include "../gx/pipeline.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include <xxhash.h>

namespace aurora::gfx {
void (*g_beforeFrameSubmit)() = nullptr;
void (*g_afterFrameSubmit)() = nullptr;
void (*g_beforePresent)() = nullptr;
bool g_overlap = false;
bool g_drawingBetween = false;
void (*g_afterDrain)() = nullptr;
void (*g_gpuMark)(const char* what, uint64_t copy) = nullptr;

namespace {
using detail::Command;
using detail::CommandType;
bool is_gx_draw(const Command& cmd) noexcept { return cmd.type == CommandType::Draw && cmd.data.draw.encoder == detail::DrawEncoder::Gx; }
const gx::DrawData& inline_gx(const Command& cmd) noexcept {
  return *reinterpret_cast<const gx::DrawData*>(cmd.data.draw.payload.data());
}
} // namespace

void detail::test_packet_sums(const FramePacket& frame, uint64_t ended) {
  static FILE* const out = [] {
    const char* v = std::getenv("AURORA_TEST_PACKET_SUMS");
    return v != nullptr && v[0] != '\0' ? std::fopen(v, "wb") : nullptr;
  }();
  if (out == nullptr)
    return;
  const auto sum = [](const ByteBuffer& b) { return b.size() != 0 ? XXH3_64bits(b.data(), b.size()) : 0ull; };
  XXH3_state_t draws;
  XXH3_64bits_reset(&draws);
  uint64_t passes = 0, n = 0, other = 0;
  for (const auto& p : frame.renderPasses) {
    ++passes;
    const uint32_t head[4] = {p.colorAttachmentCount, p.msaaSamples, p.colorAttachments[0].size.width, p.colorAttachments[0].size.height};
    XXH3_64bits_update(&draws, head, sizeof head);
    for (const auto& c : p.commands) {
      if (is_gx_draw(c)) {
        const auto& d = inline_gx(c);
        const uint64_t w[12] = {d.pipeline, d.vertRange.offset, d.vertRange.size, d.idxRange.offset, d.idxRange.size, d.uniformRange.offset,
                                d.uniformRange.size, d.vtxCount, d.indexCount, d.instanceCount, d.dstAlpha, 0};
        XXH3_64bits_update(&draws, w, sizeof w);
        XXH3_64bits_update(&draws, &d.immediateData, sizeof d.immediateData);
        ++n;
      } else {
        const uint32_t t = static_cast<uint32_t>(c.type);
        XXH3_64bits_update(&draws, &t, sizeof t);
        if (c.type == CommandType::SetViewport)
          XXH3_64bits_update(&draws, &c.data.setViewport, sizeof c.data.setViewport);
        else if (c.type == CommandType::SetScissor)
          XXH3_64bits_update(&draws, &c.data.setScissor, sizeof c.data.setScissor);
        ++other;
      }
    }
  }
  // AURORA_TEST_PACKET_DUMP=<path prefix> with AURORA_TEST_PACKET_DUMP_FRAME=<n>: that frame's uniforms as they are, raw
  if (const char* dump = std::getenv("AURORA_TEST_PACKET_DUMP"); dump != nullptr) {
    const char* at = std::getenv("AURORA_TEST_PACKET_DUMP_FRAME");
    if (at != nullptr && std::strtoull(at, nullptr, 10) == ended)
      if (FILE* f = std::fopen((std::string(dump) + "-uniforms-" + std::to_string(ended) + ".raw").c_str(), "wb")) {
        std::fwrite(frame.uniforms.data(), 1, frame.uniforms.size(), f);
        std::fclose(f);
      }
    if (at != nullptr && std::strtoull(at, nullptr, 10) == ended)
      if (FILE* f = std::fopen((std::string(dump) + "-draws-" + std::to_string(ended) + ".txt").c_str(), "wb")) {
        uint32_t k = 0;
        for (const auto& p : frame.renderPasses) {
          for (const auto& c : p.commands)
            if (is_gx_draw(c)) {
              const auto& d = inline_gx(c);
              std::fprintf(f, "pass %u '%s' pipeline %016llx uniform %u %u verts %u %u count %u\n", k, p.label.c_str(),
                           static_cast<unsigned long long>(d.pipeline), d.uniformRange.offset, d.uniformRange.size, d.vertRange.offset,
                           d.vertRange.size, d.vtxCount);
            }
          ++k;
        }
        std::fclose(f);
      }
  }
  std::fprintf(out, "%llu,%016llx,%016llx,%016llx,%016llx,%016llx,%016llx,%llu,%llu,%llu,%zu,%zu,%zu\n", static_cast<unsigned long long>(ended),
               sum(frame.verts), sum(frame.indices), sum(frame.uniforms), sum(frame.storage), uint64_t{0},
               static_cast<unsigned long long>(XXH3_64bits_digest(&draws)), static_cast<unsigned long long>(passes),
               static_cast<unsigned long long>(n), static_cast<unsigned long long>(other), frame.verts.size(), frame.uniforms.size(),
               size_t{0});
  std::fflush(out);
}

} // namespace aurora::gfx
