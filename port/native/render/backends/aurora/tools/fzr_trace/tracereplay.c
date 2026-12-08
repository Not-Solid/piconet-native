// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// tracereplay: a frame trace replayed with no game (fzr batch 5, harness D; ~/projects/fzr5-traces/README.md "DESIGN").
//
//   tracereplay --trace PREFIX --ram FILE --dll aurora-present.dll --data DIR [--to COPY] [--shots PREFIX --shot COPY ...]
//
// PREFIX.stream / .calls / .txt and FILE are aurora-trace.dll's (aurora_trace.c). The real aurora-present.dll is loaded and
// given what the program gave it: a main memory of its own holding FILE, the recorded start, every byte and every frame end
// in order (each frame's bytes as one typed list piece of one BYTES entry, put_bytes: nogxC2 B2p), the
// recorded plain-data calls before the frame they came in. After each frame it waits for aurora_present_decoded, as the
// program's exact run does (GFX_AURORA_WAIT_DRAWN). Pictures: Aurora's own test outputs, AURORA_TEST_PICTURE_SUMS=FILE in the
// environment (copy,hash a frame) and --shots / --shot (PREFIX-aurora-COPY.png). The environment is the caller's (trace.sh
// sets the recorded one: this program sets nothing, so the DLL's C runtime reads what the process was started with).
// Host addresses in the stream: the geometry packets' bias (GX_AURORA_FZR part 9: u64 bias, host = bias + guest address) is
// rewritten to this process's memory; main memory moved (GX_AURORA_RAM_BASE), layers, host textures and host copy keys are
// counted by their byte patterns and said: a trace holding them is not replayed right yet.
// The trace's form (PREFIX.txt "trace N"): 2 from engine7 (batch 15), where GX_AURORA_LAYER carries its fourth word, the kinds
// the layer never draws (GXAurora.h). A trace of form 1 (recorded before: t-lc2, the corpus) is read in the new form: each
// LAYER command found by its pattern gets the word the host now sends (the old core's own rule, the replayer standing in for
// the host that recorded it: layers 1 and up the HUD and 2D kinds 8, 10 and 13, layer 0 none); the core keeps no old form.
//
// THE RECORDER'S EXPORTS (fzr9-trace2): when PREFIX.rec is there (aurora_trace.c), every recorded aurora_present_rec_* call
// is called back in its order between the stream's writes and frame ends (a frame's bytes are handed in pieces at the calls'
// positions), by genrec.py's dispatch (rec_replay.inc: the same rule that recorded it); handles are mapped to the replay's
// own; each call's outputs and return are compared with the recorded ones: `tracereplay: the recorder's exports: N calls
// called back, D differed` (D: outputs / returns not equal). A trace without PREFIX.rec replays as before.
// It refuses to start unless AURORA_HIDDEN_WINDOW=1 (no window is ever shown by a replay).
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gxruntime/aurora_present.h"

enum { CALL_SETTINGS = 1, CALL_MOTION_BLUR = 2, CALL_PPL = 3, CALL_PICTURE_SHAPE = 4, CALL_BEFORE_START = 0x80000000u };

static int fail(const char* what, const char* arg) {
  fprintf(stderr, "tracereplay: %s%s\n", what, arg ? arg : "");
  return 2;
}

typedef struct Call {
  uint64_t at;
  uint32_t id, n;
  uint8_t data[64];
} Call;

// ---- THE RECORDER'S EXPORTS: the record reader and what rec_replay.inc's dispatch needs
static int take(const uint8_t** at, const uint8_t* end, void* out, size_t n) {
  if ((size_t)(end - *at) < n)
    return 0;
  memcpy(out, *at, n);
  *at += n;
  return 1;
}
static int take_mem(const uint8_t** at, const uint8_t* end, const uint8_t** p, uint32_t* n) {
  if (!take(at, end, n, 4) || (size_t)(end - *at) < *n)
    return 0;
  *p = *at;
  *at += *n;
  return 1;
}
static void* scratch(int which, uint32_t n) {  // an output's buffer (a few a call)
  static uint8_t* m[8];
  static uint32_t cap[8];
  if (n > cap[which & 7]) {
    m[which & 7] = (uint8_t*)realloc(m[which & 7], n);
    cap[which & 7] = n;
  }
  return m[which & 7];
}
static struct { uint64_t live; void* mine; } s_handles[256];
static uint32_t s_handle_count;
static void* handle_of(uint64_t live) {
  for (uint32_t i = 0; i < s_handle_count; ++i)
    if (s_handles[i].live == live)
      return s_handles[i].mine;
  return NULL;
}
static void handle_made(uint64_t live, void* mine) {
  for (uint32_t i = 0; i < s_handle_count; ++i)
    if (s_handles[i].live == live) {
      s_handles[i].mine = mine;
      return;
    }
  if (s_handle_count < 256)
    s_handles[s_handle_count].live = live, s_handles[s_handle_count++].mine = mine;
}
#include "rec_replay.inc"

typedef struct RecRecord {
  uint64_t at, frames;
  uint32_t k, flags, n;
  uint8_t* data;
  uint32_t cap;
  int have;
} RecRecord;
static FILE* s_recf;
static uint32_t s_rec_map[1024], s_rec_named;  // the trace's export number -> this table's (UINT32_MAX: not in it)
static RecRecord s_next;
static uint64_t s_rec_called, s_rec_differed, s_rec_unmapped, s_rec_by[REC_EXPORTS], s_rec_diff_by[REC_EXPORTS];
static int s_rec_bad;
static void rec_read_next(void) {
  s_next.have = 0;
  if (s_recf == NULL)
    return;
  RecRecord* r = &s_next;
  if (fread(&r->at, 8, 1, s_recf) != 1 || fread(&r->frames, 8, 1, s_recf) != 1 || fread(&r->k, 4, 1, s_recf) != 1 ||
      fread(&r->flags, 4, 1, s_recf) != 1 || fread(&r->n, 4, 1, s_recf) != 1)
    return;
  if (r->n > r->cap) {
    r->data = (uint8_t*)realloc(r->data, r->n);
    r->cap = r->n;
  }
  if (r->n != 0 && fread(r->data, 1, r->n, s_recf) != r->n)
    return;
  r->have = 1;
}
static volatile uint32_t s_rec_last = UINT32_MAX;  // (the fault line: the export being called back)
static volatile uint64_t s_frames_handed;
static LONG CALLBACK on_fault(EXCEPTION_POINTERS* e) {  // a fault says where (module + offset) and what the replay was doing
  const DWORD code = e->ExceptionRecord->ExceptionCode;
  if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_STACK_OVERFLOW && code != EXCEPTION_ILLEGAL_INSTRUCTION)
    return EXCEPTION_CONTINUE_SEARCH;
  HMODULE m = NULL;
  char name[MAX_PATH] = "?";
  void* at = e->ExceptionRecord->ExceptionAddress;
  if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)at, &m))
    GetModuleFileNameA(m, name, sizeof name);
  fprintf(stderr, "tracereplay: FAULT 0x%08lX at %s +0x%llX (thread %lu; %s); the recorder's call being made: %s (%llu called back), %llu frames handed\n",
          code, name, (unsigned long long)((uintptr_t)at - (uintptr_t)m), GetCurrentThreadId(),
          e->ExceptionRecord->NumberParameters >= 2 ? "a read or write" : "", s_rec_last == UINT32_MAX ? "none" : kRecNames[s_rec_last],
          (unsigned long long)s_rec_called, (unsigned long long)s_frames_handed);
  fflush(stderr);
  return EXCEPTION_CONTINUE_SEARCH;
}
static void rec_issue_next(void) {  // the record in hand, called back; then the next read
  if (s_next.k != 0xFFFFFFFFu) {
    const uint32_t k = s_next.k < s_rec_named ? s_rec_map[s_next.k] : UINT32_MAX;
    s_rec_last = k;
    const int r = k == UINT32_MAX ? -3 : rec_call(k, s_next.data, s_next.data + s_next.n);
    if (r < 0) {
      if (s_rec_bad++ < 5)
        fprintf(stderr, "tracereplay: a recorder's call not called back (%s, record %u at position %llu): %s\n",
                k == UINT32_MAX ? "?" : kRecNames[k], s_next.k, (unsigned long long)s_next.at,
                r == -2 ? "its handle was never made" : r == -3 ? "the export is not this replayer's" : "a short record");
      if (r == -2)
        ++s_rec_unmapped;
    } else {
      ++s_rec_called, ++s_rec_by[k];
      if (r)
        ++s_rec_differed, ++s_rec_diff_by[k];
    }
    s_rec_last = UINT32_MAX;
  }
  rec_read_next();
}

static struct {
  int (*start)(const AuroraPresentConfig*);
  void* (*list_alloc)(uint32_t, uint32_t*);
  void (*list_put)(void*, uint32_t, uint32_t);
  void (*frame)(uint64_t);
  uint64_t (*decoded)(void);
  void (*stats)(AuroraPresentStats*);
  void (*stop)(void);
  void (*settings)(const AuroraPictureSettings*);
  void (*motion_blur)(int);
  void (*ppl)(int);
  void (*shape)(float);
} a;

// (render1-vk111) the piece's flags as the host's writer sets them (gfx_dev.c tl_packet): a GX_AURORA_COVER or GX_AURORA_KEEP command
// with its word among the bytes (the library no longer searches a piece's bytes for them)
static int has_command(const uint8_t* p, uint32_t n, uint8_t sub, uint32_t word) {
  for (uint32_t i = 0; i + 7u <= n; i++)
    if (p[i] == 0x50 && p[i + 1] == 0 && p[i + 2] == sub && p[i + 3] == (uint8_t)(word >> 24) && p[i + 4] == (uint8_t)(word >> 16) &&
        p[i + 5] == (uint8_t)(word >> 8) && p[i + 6] == (uint8_t)word)
      return 1;
  return 0;
}
// (nogxC2 B2p) the stream's bytes handed over as ONE typed frame list piece holding ONE BYTES entry (lib/fzr/tlist.hpp: an 8-byte head,
// u8 kind 3, u8 complete 1, u16 0, u32 size; then the bytes): the library reads them as the stream's bytes, as it read
// aurora_present_write's (gone with the stream)
static void put_bytes(const uint8_t* p, uint32_t n) {
  if (n == 0)
    return;
  uint32_t got = 0;
  uint8_t* b = (uint8_t*)a.list_alloc(n + 8u, &got);
  if (b == NULL || got < n + 8u) {
    fprintf(stderr, "tracereplay: the library gave no list buffer of %u bytes\n", n + 8u);
    exit(1);
  }
  b[0] = 3, b[1] = 1, b[2] = 0, b[3] = 0;
  memcpy(b + 4, &n, 4);
  memcpy(b + 8, p, n);
  a.list_put(b, n + 8u, (has_command(p, n, 0x62, 0x434F5652u) ? AURORA_LIST_COVER : 0u) | (has_command(p, n, 0x64, 0x4B454550u) ? AURORA_LIST_KEEP : 0u));
}

static void issue(const Call* c) {
  if ((c->id & ~CALL_BEFORE_START) == CALL_SETTINGS) {
    AuroraPictureSettings s;
    memset(&s, 0, sizeof s);
    memcpy(&s, c->data, c->n < sizeof s ? c->n : sizeof s);
    a.settings(&s);
  } else if ((c->id & ~CALL_BEFORE_START) == CALL_MOTION_BLUR) {
    int v;
    memcpy(&v, c->data, sizeof v);
    a.motion_blur(v);
  } else if ((c->id & ~CALL_BEFORE_START) == CALL_PPL) {
    int v;
    memcpy(&v, c->data, sizeof v);
    a.ppl(v);
  } else if ((c->id & ~CALL_BEFORE_START) == CALL_PICTURE_SHAPE) {
    float v;
    memcpy(&v, c->data, sizeof v);
    a.shape(v);
  }
}

int main(int argc, char** argv) {
  const char *trace = NULL, *ram_path = NULL, *dll = NULL, *data = NULL, *shots_prefix = NULL;
  uint64_t to = UINT64_MAX, shots[64];
  uint32_t shot_count = 0;
  for (int i = 1; i < argc; ++i) {
    const char* next = i + 1 < argc ? argv[i + 1] : NULL;
    if (!strcmp(argv[i], "--trace") && next) trace = next, ++i;
    else if (!strcmp(argv[i], "--ram") && next) ram_path = next, ++i;
    else if (!strcmp(argv[i], "--dll") && next) dll = next, ++i;
    else if (!strcmp(argv[i], "--data") && next) data = next, ++i;
    else if (!strcmp(argv[i], "--to") && next) to = strtoull(next, NULL, 10), ++i;
    else if (!strcmp(argv[i], "--shots") && next) shots_prefix = next, ++i;
    else if (!strcmp(argv[i], "--shot") && next && shot_count < 64) shots[shot_count++] = strtoull(next, NULL, 10), ++i;
    else return fail("unknown argument ", argv[i]);
  }
  if (!trace || !ram_path || !dll || !data)
    return fail("--trace PREFIX --ram FILE --dll aurora-present.dll --data DIR [--to COPY] [--shots PREFIX --shot COPY ...]", NULL);
  AddVectoredExceptionHandler(1, on_fault);
  char hidden[8];
  if (GetEnvironmentVariableA("AURORA_HIDDEN_WINDOW", hidden, sizeof hidden) != 1 || hidden[0] != '1')
    return fail("AURORA_HIDDEN_WINDOW=1 is not set: a replay never shows a window", NULL);

  // the start's record
  char path[1100], line[4096];
  unsigned abi = 0, ram_size = 0, width = 0, height = 0, scale = 0, most_behind = 0, form = 1;
  unsigned long long ram_host = 0;
  snprintf(path, sizeof path, "%s.txt", trace);
  FILE* f = fopen(path, "rb");
  if (!f)
    return fail("cannot read ", path);
  while (fgets(line, sizeof line, f)) {
    sscanf(line, "trace %u", &form);
    sscanf(line, "abi %u", &abi), sscanf(line, "ram_size %u", &ram_size), sscanf(line, "width %u", &width);
    sscanf(line, "height %u", &height), sscanf(line, "scale %u", &scale), sscanf(line, "most_behind %u", &most_behind);
    sscanf(line, "ram_host %llu", &ram_host);
  }
  fclose(f);
  if (abi != AURORA_PRESENT_ABI || ram_size == 0)
    return fail("the trace's start is not this interface's (abi, ram_size): ", path);

  // main memory
  uint8_t* ram = (uint8_t*)VirtualAlloc(NULL, ram_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  f = fopen(ram_path, "rb");
  if (!ram || !f)
    return fail("cannot read ", ram_path);
  const size_t ram_read = fread(ram, 1, ram_size, f);
  fclose(f);
  const uint64_t old_bias = ram_host - 0x80000000ull, new_bias = (uint64_t)(uintptr_t)ram - 0x80000000ull;

  // the calls beside the stream
  static Call calls[4096];
  uint32_t call_count = 0, call_at = 0;
  snprintf(path, sizeof path, "%s.calls", trace);
  if ((f = fopen(path, "rb")) != NULL) {
    Call c;
    while (call_count < 4096 && fread(&c.at, 1, 8, f) == 8 && fread(&c.id, 1, 4, f) == 4 && fread(&c.n, 1, 4, f) == 4 &&
           c.n <= sizeof c.data && fread(c.data, 1, c.n, f) == c.n)
      calls[call_count++] = c;
    fclose(f);
  }

  const HMODULE lib = LoadLibraryExA(dll, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
  if (!lib)
    return fail("cannot load ", dll);
#define SYM(field, name) if ((*(void**)&a.field = (void*)GetProcAddress(lib, name)) == NULL) return fail("the DLL has no ", name)
  SYM(start, "aurora_present_start"); SYM(list_alloc, "aurora_present_list_alloc"); SYM(list_put, "aurora_present_list_put"); SYM(frame, "aurora_present_frame");
  SYM(decoded, "aurora_present_decoded"); SYM(stats, "aurora_present_stats"); SYM(stop, "aurora_present_stop");
  SYM(settings, "aurora_present_settings"); SYM(motion_blur, "aurora_present_motion_blur");
  SYM(ppl, "aurora_present_per_pixel_lighting"); SYM(shape, "aurora_present_picture_shape");

  // the recorder's exports (PREFIX.rec): the trace's names mapped to this table's; the calls before the start called back now
  uint64_t keep_at = 0, keep_frames = 0;
  snprintf(path, sizeof path, "%s.rec", trace);
  if ((s_recf = fopen(path, "rb")) != NULL) {
    setvbuf(s_recf, NULL, _IOFBF, 4u << 20);
    char magic[8];
    uint32_t count = 0;
    if (fread(magic, 1, 8, s_recf) != 8 || memcmp(magic, "FZRREC1\n", 8) != 0 || fread(&count, 4, 1, s_recf) != 1 || count > 1024)
      return fail("not a recorder's file: ", path);
    for (uint32_t i = 0; i < count; ++i) {
      uint32_t len = 0;
      char nm[256];
      if (fread(&len, 4, 1, s_recf) != 1 || len >= sizeof nm || fread(nm, 1, len, s_recf) != len)
        return fail("a short name table: ", path);
      nm[len] = 0;
      s_rec_map[i] = UINT32_MAX;
      for (uint32_t j = 0; j < REC_EXPORTS; ++j)
        if (!strcmp(nm, kRecNames[j]))
          s_rec_map[i] = j;
      if (s_rec_map[i] == UINT32_MAX)
        return fail("the trace recorded an export this replayer does not know (rebuild it from the trace's DLL): ", nm);
    }
    s_rec_named = count;
    for (uint32_t j = 0; j < REC_EXPORTS; ++j)
      if ((s_rec_fn[j] = (void*)GetProcAddress(lib, kRecNames[j])) == NULL)
        return fail("the DLL has no ", kRecNames[j]);
    rec_read_next();
    fprintf(stderr, "tracereplay: the recorder's exports from %s (%u named)\n", path, count);
  }

  for (; call_at < call_count && (calls[call_at].id & CALL_BEFORE_START); ++call_at)
    issue(&calls[call_at]);
  while (s_next.have && (s_next.flags & 1u) && s_next.k != 0xFFFFFFFFu)
    rec_issue_next();
  AuroraPresentConfig c;
  memset(&c, 0, sizeof c);
  c.abi = AURORA_PRESENT_ABI, c.ram = ram, c.ram_size = ram_size, c.data_dir = data;
  c.shot_prefix = shot_count ? shots_prefix : NULL, c.shots = shots, c.shot_count = shots_prefix ? shot_count : 0;
  c.width = width, c.height = height, c.most_behind = most_behind, c.scale = scale;
  if (!a.start(&c))
    return fail("aurora_present_start refused", NULL);

  snprintf(path, sizeof path, "%s.stream", trace);
  if ((f = fopen(path, "rb")) == NULL)
    return fail("cannot read ", path);
  setvbuf(f, NULL, _IOFBF, 4u << 20);
  size_t cap = 1u << 20, n = 0;
  uint8_t* frame = (uint8_t*)malloc(cap);
  uint64_t position = 0, handed = 0, bias_rewritten = 0, moved = 0, layers = 0, host_textures = 0, host_copies = 0, last_copy = 0;
  uint64_t layers_rewritten = 0;  // (form 1: LAYER commands given their cull word)
  size_t* layer_at = NULL;        // (form 1: where this frame's LAYER commands end their old 19 bytes)
  size_t layer_cap = 0, layer_n = 0;
  int bad = 0;
  // the calls up to the KEEP record (the stream's kept bytes begin there: the calls of the frames not kept, in their order)
  for (int kept = 0; s_next.have && !kept;) {
    if (s_next.k == 0xFFFFFFFFu)
      keep_at = s_next.at, keep_frames = s_next.frames, kept = 1;
    rec_issue_next();
  }
  const DWORD began = GetTickCount();
  // TRACEREPLAY_WAIT_S (30): the longest one frame's decode may take before the replay says it stalled and ends
  const char* ws = getenv("TRACEREPLAY_WAIT_S");
  const DWORD wait_ms = (ws != NULL && atoi(ws) > 0 ? (DWORD)atoi(ws) : 30u) * 1000u;
  for (int t; (t = fgetc(f)) != EOF && !bad;) {
    uint32_t w[2];
    if (t == 'B') {
      if (fread(w, 4, 1, f) != 1)
        break;
      if (n + w[0] > cap) {
        while (n + w[0] > cap)
          cap *= 2;
        frame = (uint8_t*)realloc(frame, cap);
      }
      if (fread(frame + n, 1, w[0], f) != w[0])
        break;
      n += w[0];
    } else if (t == 'M') {
      if (fread(w, 4, 2, f) != 2)
        break;
      if (w[0] != 3)
        continue;
      // host addresses, by pattern: 0x50, the u16 command, then what holds the address
      for (size_t i = 0; i + 21 <= n; ++i) {
        if (frame[i] != 0x50 || frame[i + 1] != 0x00)
          continue;
        const uint8_t* p = frame + i;
        if (p[2] == 0x79 && p[3] == 9 && p[4] >= 1 && p[4] <= 3 && p[5] == 0 && p[6] == 0 && p[7] == 0 && (p[8] == 12 || p[8] == 20) &&
            !memcmp(p + 9, &old_bias, 8)) {
          memcpy(frame + i + 9, &new_bias, 8);
          ++bias_rewritten;
        } else if (p[2] == 0x76 && p[3] == 0 && p[4] == 0)
          ++moved;
        else if (p[2] == 0x77 && p[11] == 0 && p[12] == 0 && p[3] == 0 && p[4] == 0 && p[5] == 0 && p[6] < 11) {
          ++layers;
          if (form < 2) {  // (the old form: its cull word goes in after its 19 bytes, below)
            if (layer_n == layer_cap)
              layer_cap = layer_cap ? layer_cap * 2 : 16, layer_at = (size_t*)realloc(layer_at, layer_cap * sizeof *layer_at);
            layer_at[layer_n++] = i + 19;
          }
          i += form < 2 ? 18 : 22;
        }
        else if (p[2] == 0x30 && p[4] == 0 && p[5] == 0 && p[3] < 8)
          ++host_textures;
        else if (p[2] == 0x78 && p[7] == 0 && p[8] == 0)
          ++host_copies;
      }
      if (layer_n != 0) {  // (form 1: each LAYER command's cull word, from the end backwards: HUD 8, FLAT 10, QUEUE2D 13 off a layer)
        while (n + 4 * layer_n > cap)
          cap *= 2, frame = (uint8_t*)realloc(frame, cap);
        size_t end = n;
        n += 4 * layer_n;
        for (size_t k = layer_n; k-- > 0;) {
          const size_t at = layer_at[k];
          memmove(frame + at + 4 * (k + 1), frame + at, end - at);
          const uint32_t cull = frame[at - 13] != 0 ? (1u << 8) | (1u << 10) | (1u << 13) : 0u;  // (the layer's low byte)
          uint8_t* w4 = frame + at + 4 * k;
          w4[0] = (uint8_t)(cull >> 24), w4[1] = (uint8_t)(cull >> 16), w4[2] = (uint8_t)(cull >> 8), w4[3] = (uint8_t)cull;
          end = at;
        }
        layers_rewritten += layer_n;
        layer_n = 0;
      }
      // the frame's bytes, in pieces at the recorder's calls' positions (this frame's: frame ends so far == keep_frames + handed)
      size_t piece = 0;
      while (s_next.have && s_next.frames <= keep_frames + handed && s_next.at <= keep_at + position + n) {
        const size_t upto = s_next.frames < keep_frames + handed || s_next.at < keep_at + position ? piece : (size_t)(s_next.at - keep_at - position);
        if (upto > piece)
          put_bytes(frame + piece, (uint32_t)(upto - piece)), piece = upto;
        rec_issue_next();
      }
      if (n > piece)
        put_bytes(frame + piece, (uint32_t)(n - piece));
      position += n;
      n = 0;
      for (; call_at < call_count && calls[call_at].at <= position; ++call_at)
        issue(&calls[call_at]);
      a.frame(w[1]);
      last_copy = w[1];
      s_frames_handed = ++handed;
      for (DWORD waited = GetTickCount();;) {
        const uint64_t d = a.decoded();
        if (d == UINT64_MAX) {
          bad = 1;
          break;
        }
        if (d >= handed)
          break;
        if (GetTickCount() - waited > wait_ms) {
          // (a stall says so before any outer timeout: trace.sh's is 175 s, a frame decodes in well under a second; and
          // where Aurora stands: decoded vs handed, drawn, pictures)
          AuroraPresentStats now;
          memset(&now, 0, sizeof now);
          a.stats(&now);
          fprintf(stderr, "tracereplay: copy %u was not decoded in %lu s: decoded %llu of %llu handed; Aurora: %llu in, %llu drawn, %llu pictures, "
                  "most behind %llu, stopped %u failed %u fatal %u\n", w[1], (unsigned long)(wait_ms / 1000u), (unsigned long long)d,
                  (unsigned long long)handed, (unsigned long long)now.frames_in, (unsigned long long)now.frames_drawn,
                  (unsigned long long)now.pictures, (unsigned long long)now.most_behind, now.stopped, now.failed, now.fatal);
          fflush(stderr);
          bad = 1;
          break;
        }
        Sleep(0);
      }
      if (handed % 20 == 0) {  // (progress: where a replay that does not end stood)
        fprintf(stderr, "tracereplay: copy %u decoded at %lu ms\n", w[1], (unsigned long)(GetTickCount() - began));
        fflush(stderr);
      }
      if (w[1] >= to)
        break;
    } else {
      fprintf(stderr, "tracereplay: an unknown record 0x%02X at %ld\n", t, ftell(f));
      bad = 1;
    }
  }
  fclose(f);
  AuroraPresentStats st;
  memset(&st, 0, sizeof st);
  for (int i = 0; i < 2000 && !bad; ++i) {  // (the last frames' pictures: read back by Aurora's thread after their decode)
    a.stats(&st);
    if (st.frames_drawn >= handed && st.pictures >= handed - 1)
      break;
    Sleep(5);
  }
  a.stats(&st);
  a.stop();
  printf("tracereplay: %llu frames handed (last copy %llu), %llu stream bytes, main memory %zu of %u bytes, %u calls; Aurora: %llu in, %llu drawn, "
         "%llu pictures, stopped %u failed %u fatal %u; %.1f s\n",
         (unsigned long long)handed, (unsigned long long)last_copy, (unsigned long long)position, ram_read, ram_size, call_at,
         (unsigned long long)st.frames_in, (unsigned long long)st.frames_drawn, (unsigned long long)st.pictures, st.stopped,
         st.failed, st.fatal, (GetTickCount() - began) / 1000.0);
  if (s_recf != NULL) {
    printf("tracereplay: the recorder's exports: %llu calls called back, %llu differed (outputs / returns), %llu with a handle never made, %d not called back; by export:",
           (unsigned long long)s_rec_called, (unsigned long long)s_rec_differed, (unsigned long long)s_rec_unmapped, s_rec_bad);
    for (uint32_t j = 0; j < REC_EXPORTS; ++j)
      if (s_rec_by[j] != 0)
        printf(" %s %llu%s", kRecNames[j] + 19, (unsigned long long)s_rec_by[j], s_rec_diff_by[j] ? " (differed)" : "");
    printf("\n");
  }
  printf("tracereplay: host addresses: %llu geometry packets' bias rewritten; by pattern %llu memory moves, %llu layers (trace form %u: %llu given "
         "their cull word), %llu host textures, %llu host copy keys%s\n",
         (unsigned long long)bias_rewritten, (unsigned long long)moved, (unsigned long long)layers, form, (unsigned long long)layers_rewritten,
         (unsigned long long)host_textures, (unsigned long long)host_copies,
         moved + layers + host_textures != 0 ? " (NOT replayed right: README \"What cannot be traced\")" : "");
  return bad || st.stopped || st.failed || st.fatal ? 1 : 0;
}
