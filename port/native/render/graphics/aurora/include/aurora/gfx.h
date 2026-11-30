#ifndef AURORA_GFX_H
#define AURORA_GFX_H

#ifdef __cplusplus
#include <cstdint>

extern "C" {
#else
#include "stdint.h"
#endif

#if !defined(NDEBUG) && !defined(AURORA_GFX_DEBUG_GROUPS)
#define AURORA_GFX_DEBUG_GROUPS
#endif

void push_debug_group(const char* label);
void pop_debug_group();

typedef struct {
  uint32_t queuedPipelines;
  uint32_t createdPipelines;
  uint32_t drawCallCount;
  uint32_t mergedDrawCallCount;
  uint32_t lastVertSize;
  uint32_t lastUniformSize;
  uint32_t lastIndexSize;
  uint32_t lastStorageSize;
  uint32_t lastTextureUploadSize;
} AuroraStats;

const AuroraStats* aurora_get_stats();
// Draws and pushes left out of frames because a fixed buffer was full, since the start (patch 19)
uint64_t aurora_overflow_drops();
float aurora_get_fps();


/*
 * Present-source readback (GXRuntime patch): arm a one-shot copy of the next
 * submitted frame's present source; take returns tightly packed RGBA8 rows
 * (top-left origin) once the copy completed and consumes the result. The
 * returned pointer stays valid until the next readback completes.
 */
void aurora_request_framebuffer_readback();
/* The same for the next true frame only: a picture between submitted before it (AURORA_PRESENT_OVERLAP: the held frame's pictures
 * go on while the next frame decodes) leaves the request armed. A copy's own picture (picture sums, shots, the player's screenshot). */
void aurora_request_true_framebuffer_readback();
bool aurora_take_framebuffer_readback(const uint8_t** rgba, uint32_t* width, uint32_t* height);
/* After a take: the same picture's own RGBA16Float halves when the present source is float (AURORA_LOOK_RAW with a float display
 * copy: AURORA_LOOK_HDR on an HDR display, AURORA_HDR_CAPTURE=1, AURORA_LOOK_PEAKLOG); the RGBA8 is then that picture cut at white. */
bool aurora_framebuffer_readback_halves(const uint16_t** rgba16f);
/* Frame timing for offline tools (steady clock, ns): when the render worker
 * submitted the last frame, and when the GPU reported that work done. */
uint64_t aurora_timing_last_submit_ns();
uint64_t aurora_timing_last_gpu_done_ns();
/* AURORA_PRESENT_OVERLAP: a true frame's submit to its GPU done, smoothed (ns; 0 before the first). */
uint64_t aurora_timing_true_gpu_lag_ns();
uint64_t aurora_timing_true_submit_seq();
uint64_t aurora_timing_true_done_seq();
uint64_t aurora_timing_true_excess_ns();
/* (render1-vk8, AURORA_BACKEND=vk) THE SHOWN CLOCK, from VK_KHR_present_wait (lib/vk/pace.hpp): the last refresh a present was seen
 * reaching the screen (steady clock ns), its index counted in refreshes since the first, and the refresh's period (ns; 0: not known). */
void aurora_timing_shown(uint64_t* ns, uint64_t* index, uint64_t* period_ns);
/* (render1-vk103) the render worker's last wait for the present before on the screen (vk::pace's latency wait, ns; 0: none), read on
 * the worker after its present: a picture between's place in the queue to the screen, which its cost leaves out. */
uint64_t aurora_timing_last_present_wait_ns();

#ifdef __cplusplus
}
#endif

#endif
