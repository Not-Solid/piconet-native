// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// aurora-trace.dll: the frame traces' recorder (fzr batch 5, harness D; ~/projects/fzr5-traces/README.md "DESIGN").
//
// A proxy for aurora-present.dll at its C interface (include/gxruntime/aurora_present.h): the program is started with
// `--aurora <this DLL>`; this DLL loads the real aurora-present.dll from the program's own folder (AURORA_TRACE_REAL: another
// path) and hands every call on unchanged, so the run is the run it would have been. Every export of the real DLL is
// forwarded by a jump stub made from the real DLL's own export table when this is built (build.sh: exports.inc); only the
// calls below are looked at on their way. With AURORA_TRACE=PREFIX (a Windows path) it writes:
//   PREFIX.stream   the stream's bytes and the frame ends, in the native program's stream-file format (nogxC2 B2p: the bytes are
//                   the ORIGINAL bytes the typed frame list's entries carry, aurora_present_list_put, in their order: the same
//                   bytes aurora_present_write was handed before the typed list became the only way)
//                   (port/native/gfx/gfx_stream.c: 'B' u32 n + n bytes; 'M' u32 3, u32 copy; little-endian), so
//                   port/native/gfx/tools/gxstream.py reads it
//   PREFIX.calls    the plain-data calls beside the stream, each with the stream position it came at:
//                   u64 position, u32 id (CALL_*; | CALL_BEFORE_START), u32 n, n bytes
//   PREFIX.txt      the start's config and the process's AURORA_*, DOL_*, DAWN_*, SDL_* and RECOMP_* environment
//   PREFIX-COPY.ram main memory (config.ram, ram_size bytes) as it is when aurora_present_frame(COPY) is called, for each
//                   COPY in AURORA_TRACE_RAM (comma-separated). A frame's bytes are decoded only after its
//                   aurora_present_frame (aurora_present.cpp: write appends to `building`, frame queues it), and an exact run
//                   holds the game until they are (GFX_AURORA_WAIT_DRAWN), so this is the memory that frame is read from.
//   PREFIX.rec      THE RECORDER'S EXPORTS (fzr9-trace2): every aurora_present_rec_* export of the real DLL, by ONE rule from
//                   its C prototype (genrec.py: a scalar's value, a handle, the memory a const pointer points at, what an
//                   output pointer and the return got), each with the stream position and the frame ends it came at, from the
//                   process's first call on (the recorder's state is its whole history: kept even before AURORA_TRACE_FROM):
//                   "FZRREC1\n", u32 count, count x (u32 n, the export's name); then records: u64 position, u64 frame ends,
//                   u32 export (0xFFFFFFFF: KEEP, the stream's kept bytes begin here), u32 flags (1: before the start), u32 n,
//                   n bytes. build.sh fails when an export of the prefix cannot be recorded by the rule.
// AURORA_TRACE_FROM=COPY: stream bytes are kept from the frame after that copy on (the files of a long run); 0: all.
// Without AURORA_TRACE it only forwards. tracereplay.c replays the files with no game.
// (wincheck.sh greps a DLL for the switch AURORA_TEST_PICTURE_SUMS before a --sums run: the real DLL's, named here too.)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gxruntime/aurora_present.h"

enum {
#define X(name) IDX_##name,
#include "exports.inc"
#undef X
  IDX_COUNT
};
static const char* const kNames[IDX_COUNT] = {
#define X(name) #name,
#include "exports.inc"
#undef X
};
void* aurora_trace_real[IDX_COUNT];  // (the stubs jump through it: stubs.c)

enum { CALL_SETTINGS = 1, CALL_MOTION_BLUR = 2, CALL_PPL = 3, CALL_PICTURE_SHAPE = 4, CALL_BEFORE_START = 0x80000000u };

extern const char* const* const kRecNamesP;
extern const int kRecCount;
static FILE *s_stream, *s_calls, *s_rec;
static CRITICAL_SECTION s_rec_lock;
static uint64_t s_frame_calls;  // aurora_present_frame calls so far (kept or not): the .rec records' second key
static uint64_t s_rec_records, s_rec_bytes;
static int s_opened;
static char s_prefix[1024];
static const uint8_t* s_ram;
static uint32_t s_ram_size;
static uint64_t s_position;  // stream bytes handed over so far (kept or not)
static uint64_t s_from;      // AURORA_TRACE_FROM
static int s_keeping, s_started;
static uint64_t s_ram_copies[64];
static int s_ram_count;
static uint64_t s_kept_bytes, s_frames;
static const char kSumsSwitch[] = "AURORA_TEST_PICTURE_SUMS";

static int env(const char* name, char* out, DWORD size) {
  const DWORD n = GetEnvironmentVariableA(name, out, size);
  return n > 0 && n < size;
}

static void put32(FILE* f, uint32_t v) { fwrite(&v, 1, 4, f); }

static void call_record(uint32_t id, const void* data, uint32_t n) {
  if (s_calls == NULL)
    return;
  fwrite(&s_position, 1, 8, s_calls);
  put32(s_calls, id | (s_started ? 0u : CALL_BEFORE_START));
  put32(s_calls, n);
  fwrite(data, 1, n, s_calls);
  fflush(s_calls);
}

static void rec_keep(void);
static void open_files(void) {
  char path[1100], text[256];
  if (s_opened)
    return;
  s_opened = 1;
  if (!env("AURORA_TRACE", s_prefix, sizeof s_prefix))
    return;
  snprintf(path, sizeof path, "%s.stream", s_prefix);
  s_stream = fopen(path, "wb");
  snprintf(path, sizeof path, "%s.calls", s_prefix);
  s_calls = fopen(path, "wb");
  if (s_stream == NULL || s_calls == NULL) {
    fprintf(stderr, "[aurora-trace] cannot write %s.stream / .calls: nothing recorded\n", s_prefix);
    s_stream = s_calls = NULL;
    return;
  }
  setvbuf(s_stream, NULL, _IOFBF, 4u << 20);
  snprintf(path, sizeof path, "%s.rec", s_prefix);
  if ((s_rec = fopen(path, "wb")) != NULL) {
    setvbuf(s_rec, NULL, _IOFBF, 4u << 20);
    fwrite("FZRREC1\n", 1, 8, s_rec);
    put32(s_rec, (uint32_t)kRecCount);
    for (int i = 0; i < kRecCount; ++i) {
      put32(s_rec, (uint32_t)strlen(kRecNamesP[i]));
      fwrite(kRecNamesP[i], 1, strlen(kRecNamesP[i]), s_rec);
    }
  } else
    fprintf(stderr, "[aurora-trace] cannot write %s: the recorder's exports are not recorded\n", path);
  s_from = env("AURORA_TRACE_FROM", text, sizeof text) ? strtoull(text, NULL, 10) : 0;
  s_keeping = s_from == 0;
  if (s_keeping)
    rec_keep();
  if (env("AURORA_TRACE_RAM", text, sizeof text))
    for (char* at = text; *at != 0 && s_ram_count < 64;) {
      char* end;
      s_ram_copies[s_ram_count++] = strtoull(at, &end, 10);
      at = *end != 0 ? end + 1 : end;
    }
}

// Main memory's readable parts at their places (the range has parts never mapped: the gap after the data window; one write
// of the whole range fails there), the rest zeros; the file is ram_size bytes
static size_t dump_ram(FILE* f) {
  size_t wrote = 0, off = 0;
  int last_readable = 0;
  while (off < s_ram_size) {
    MEMORY_BASIC_INFORMATION mi;
    if (VirtualQuery(s_ram + off, &mi, sizeof mi) == 0)
      break;
    size_t end = (size_t)((const uint8_t*)mi.BaseAddress + mi.RegionSize - s_ram);
    if (end > s_ram_size)
      end = s_ram_size;
    if (end <= off)
      break;
    last_readable = mi.State == MEM_COMMIT && (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) == 0;
    if (last_readable) {
      _fseeki64(f, (long long)off, SEEK_SET);
      wrote += fwrite(s_ram + off, 1, end - off, f);
    }
    off = end;
  }
  if (!last_readable || off < s_ram_size) {
    _fseeki64(f, (long long)s_ram_size - 1, SEEK_SET);
    fputc(0, f);
  }
  return wrote;
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID reserved) {
  (void)self, (void)reserved;
  if (reason != DLL_PROCESS_ATTACH)
    return TRUE;
  InitializeCriticalSection(&s_rec_lock);
  char path[MAX_PATH + 32];
  if (!env("AURORA_TRACE_REAL", path, MAX_PATH)) {
    const DWORD n = GetModuleFileNameA(NULL, path, MAX_PATH);
    char* slash = n > 0 && n < MAX_PATH ? strrchr(path, '\\') : NULL;
    if (slash == NULL)
      return FALSE;
    strcpy(slash + 1, "aurora-present.dll");
  }
  const HMODULE real = LoadLibraryExA(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
  if (real == NULL) {
    fprintf(stderr, "[aurora-trace] cannot load the real %s (error %lu)\n", path, GetLastError());
    return FALSE;
  }
  for (int i = 0; i < IDX_COUNT; ++i) {
    aurora_trace_real[i] = (void*)GetProcAddress(real, kNames[i]);
    if (aurora_trace_real[i] == NULL) {
      fprintf(stderr, "[aurora-trace] %s has no %s: this proxy was built from another aurora-present.dll\n", path, kNames[i]);
      return FALSE;
    }
  }
  fprintf(stderr, "[aurora-trace] forwarding %d exports to %s (%s)\n", IDX_COUNT, path, kSumsSwitch);
  return TRUE;
}

#define REAL(name, type) ((type)aurora_trace_real[IDX_##name])

// ---- THE RECORDER'S EXPORTS (genrec.py's wrappers call these): one record a call, built on the calling thread, written whole
typedef struct RecBuf {
  uint64_t at, frames;
  uint32_t flags, n;
  int on;
} RecBuf;
static __declspec(thread) uint8_t* t_buf;
static __declspec(thread) uint32_t t_cap;
static void rec_begin(RecBuf* b) {
  open_files();
  b->on = s_rec != NULL;
  b->at = s_position, b->frames = s_frame_calls, b->flags = s_started ? 0u : 1u, b->n = 0;
}
static void rec_put(RecBuf* b, const void* p, uint32_t n) {
  if (!b->on || n == 0)
    return;
  if (b->n + n > t_cap) {
    uint32_t cap = t_cap ? t_cap : 4096;
    while (b->n + n > cap)
      cap *= 2;
    uint8_t* m = (uint8_t*)realloc(t_buf, cap);
    if (m == NULL) {
      b->on = 0;
      return;
    }
    t_buf = m, t_cap = cap;
  }
  memcpy(t_buf + b->n, p, n);
  b->n += n;
}
// how much of [p, p + n) can be read: the memory a pointer points at is recorded AS FAR AS IT IS READABLE (a reader may hand a
// count the call never reads to its end: an XF write past the registers' range is not read at all, and its count can run past
// main memory's committed part). The last readable region is kept, so most calls make no VirtualQuery.
static __declspec(thread) uintptr_t t_ok_lo, t_ok_hi;
static uint32_t readable(const void* p, uint32_t n) {
  const uintptr_t lo = (uintptr_t)p, hi = lo + n;
  if (lo >= t_ok_lo && hi <= t_ok_hi)
    return n;
  uintptr_t at = lo;
  while (at < hi) {
    MEMORY_BASIC_INFORMATION mi;
    if (VirtualQuery((const void*)at, &mi, sizeof mi) == 0 || mi.State != MEM_COMMIT ||
        (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0 || mi.Protect == 0)
      break;
    const uintptr_t end = (uintptr_t)mi.BaseAddress + mi.RegionSize;
    if (at == lo || at == t_ok_hi)
      t_ok_lo = at == lo ? (uintptr_t)mi.BaseAddress : t_ok_lo, t_ok_hi = end;
    at = end;
  }
  return at >= hi ? n : (uint32_t)(at - lo);
}
static void rec_whole(RecBuf* b, const void* p, uint32_t n) {  // u32 n, then the n bytes p points at (a struct the callee reads or wrote whole)
  rec_put(b, &n, 4);
  rec_put(b, p, n);
}
static void rec_mem(RecBuf* b, const void* p, uint32_t n) {  // u32 n, then the n bytes p points at (as far as readable)
  if (!b->on)
    return;
  if (n != 0)
    n = readable(p, n);
  rec_put(b, &n, 4);
  rec_put(b, p, n);
}
static void rec_write(uint64_t at, uint64_t frames, uint32_t k, uint32_t flags, const void* p, uint32_t n) {
  EnterCriticalSection(&s_rec_lock);
  if (s_rec != NULL) {
    fwrite(&at, 1, 8, s_rec);
    fwrite(&frames, 1, 8, s_rec);
    put32(s_rec, k);
    put32(s_rec, flags);
    put32(s_rec, n);
    if (n != 0)
      fwrite(p, 1, n, s_rec);
    ++s_rec_records, s_rec_bytes += 28u + n;
  }
  LeaveCriticalSection(&s_rec_lock);
}
static void rec_end(RecBuf* b, uint32_t k) {
  if (b->on)
    rec_write(b->at, b->frames, k, b->flags, t_buf, b->n);
}
static void rec_keep(void) { rec_write(s_position, s_frame_calls, 0xFFFFFFFFu, s_started ? 0u : 1u, NULL, 0); }
#include "rec_record.inc"
const char* const* const kRecNamesP = kRecNames;
const int kRecCount = REC_EXPORTS;

int aurora_present_start(const AuroraPresentConfig* config) {
  open_files();
  if (s_stream != NULL && config != NULL) {
    char path[1100];
    snprintf(path, sizeof path, "%s.txt", s_prefix);
    FILE* f = fopen(path, "wb");
    if (f != NULL) {
      fprintf(f, "trace 2\nabi %u\nram_size %u\nwidth %u\nheight %u\nscale %u\nmost_behind %u\nwindow %d\nram_host %llu\n",
              config->abi, config->ram_size, config->width, config->height, config->scale, config->most_behind,
              config->window != NULL, (unsigned long long)(uintptr_t)config->ram);
      char* block = GetEnvironmentStringsA();
      for (const char* at = block; at != NULL && *at != 0; at += strlen(at) + 1)
        if ((!strncmp(at, "AURORA_", 7) || !strncmp(at, "DOL_", 4) || !strncmp(at, "DAWN_", 5) || !strncmp(at, "SDL_", 4) ||
             !strncmp(at, "RECOMP_", 7)) && strncmp(at, "AURORA_TRACE", 12) != 0)
          fprintf(f, "env %s\n", at);
      if (block != NULL)
        FreeEnvironmentStringsA(block);
      fclose(f);
    }
    s_ram = config->ram;
    s_ram_size = config->ram_size;
  }
  const int r = REAL(aurora_present_start, int (*)(const AuroraPresentConfig*))(config);
  s_started = 1;
  return r;
}

// (nogxC2 B2p) a typed frame list's piece: its entries (lib/fzr/tlist.hpp: an 8-byte head, u8 kind, u8 complete, u16 the command's
// length, u32 size; then `size` ORIGINAL stream bytes) are the stream's bytes in order: each entry's bytes are kept as a 'B' record
// and counted in the stream's position, exactly as aurora_present_write's bytes were
void aurora_present_list_put(void* buffer, uint32_t used, uint32_t flags) {
  const uint8_t* p = (const uint8_t*)buffer;
  for (uint32_t at = 0; p != NULL && at + 8 <= used;) {
    uint32_t size;
    memcpy(&size, p + at + 4, 4);
    at += 8;
    if (size > used - at)
      size = used - at;
    /* (render1-s10j (a)(ii)) a packet by reference (kind 5): its bytes where they are; a packet buffer's give (kind 6): none */
    const uint8_t kind = p[at - 8];
    const uint8_t* bytes = p + at;
    uint32_t n = size;
    if (kind == 5 && size == 16) {
      uint64_t a;
      memcpy(&a, p + at, 8), memcpy(&n, p + at + 8, 4);
      bytes = (const uint8_t*)(uintptr_t)a;
    } else if (kind == 6)
      n = 0;
    if (s_stream != NULL && s_keeping && n != 0) {
      fputc('B', s_stream);
      put32(s_stream, n);
      fwrite(bytes, 1, n, s_stream);
      s_kept_bytes += n;
    }
    s_position += n;
    at += size;
  }
  REAL(aurora_present_list_put, void (*)(void*, uint32_t, uint32_t))(buffer, used, flags);
}

void aurora_present_frame(uint64_t copy) {
  EnterCriticalSection(&s_rec_lock);
  ++s_frame_calls;
  LeaveCriticalSection(&s_rec_lock);
  if (s_stream != NULL) {
    if (s_keeping) {
      fputc('M', s_stream);
      put32(s_stream, 3u);
      put32(s_stream, (uint32_t)copy);
      ++s_frames;
    }
    for (int i = 0; i < s_ram_count; ++i)
      if (s_ram_copies[i] == copy && s_ram != NULL) {
        char path[1100];
        snprintf(path, sizeof path, "%s-%llu.ram", s_prefix, (unsigned long long)copy);
        FILE* f = fopen(path, "wb");
        const size_t n = f != NULL ? dump_ram(f) : 0;
        if (f != NULL)
          fclose(f);
        fflush(s_stream);
        fprintf(stderr, "[aurora-trace] copy %llu: %zu readable of %u bytes of main memory -> %s; stream position %llu, %llu bytes kept in %llu frames\n",
                (unsigned long long)copy, n, s_ram_size, path, (unsigned long long)s_position,
                (unsigned long long)s_kept_bytes, (unsigned long long)s_frames);
      }
    if (!s_keeping && s_from != 0 && copy >= s_from)
      s_keeping = 1, rec_keep();
    if (s_rec != NULL) {
      EnterCriticalSection(&s_rec_lock);
      fflush(s_rec);
      LeaveCriticalSection(&s_rec_lock);
    }
  }
  REAL(aurora_present_frame, void (*)(uint64_t))(copy);
}

void aurora_present_settings(const AuroraPictureSettings* settings) {
  if (settings != NULL)
    call_record(CALL_SETTINGS, settings, settings->size <= sizeof *settings ? settings->size : (uint32_t)sizeof *settings);
  REAL(aurora_present_settings, void (*)(const AuroraPictureSettings*))(settings);
}

void aurora_present_motion_blur(int on) {
  call_record(CALL_MOTION_BLUR, &on, sizeof on);
  REAL(aurora_present_motion_blur, void (*)(int))(on);
}

void aurora_present_per_pixel_lighting(int on) {
  call_record(CALL_PPL, &on, sizeof on);
  REAL(aurora_present_per_pixel_lighting, void (*)(int))(on);
}

void aurora_present_picture_shape(float width_over_height) {
  call_record(CALL_PICTURE_SHAPE, &width_over_height, sizeof width_over_height);
  REAL(aurora_present_picture_shape, void (*)(float))(width_over_height);
}

void aurora_present_stop(void) {
  if (s_stream != NULL) {
    fflush(s_stream);
    fprintf(stderr, "[aurora-trace] stop: %llu stream bytes handed over, %llu kept in %llu frames -> %s.stream; the recorder's exports: %llu calls, %llu bytes -> %s.rec\n",
            (unsigned long long)s_position, (unsigned long long)s_kept_bytes, (unsigned long long)s_frames, s_prefix,
            (unsigned long long)s_rec_records, (unsigned long long)s_rec_bytes, s_prefix);
    if (s_rec != NULL) {
      EnterCriticalSection(&s_rec_lock);
      fflush(s_rec);
      LeaveCriticalSection(&s_rec_lock);
    }
  }
  REAL(aurora_present_stop, void (*)(void))();
}
