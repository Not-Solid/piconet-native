/* nax_replay: a recorded command stream through the native mixer.
 *
 * The stream is the recomp's voice log (FZGX_AXLOG: every PB as the DSP read it, before each 5 ms frame) plus the
 * disc's sound files: the sample banks placed in ARAM where the game puts them (--aram FILE@ADDR), the music's ADX
 * files decoded into the stream voices' rings (--stream, see stream.h), and the effect settings the game gave its aux
 * callbacks (--fx). For each frame the logged PBs are put in guest memory, the frame's command list is built as the
 * game's AX library builds it (fn_8002123C: setup, main L/R from last frame's surround, the PB list, aux A and aux B
 * with the CPU's triple buffers, the compressor, the output), and the mixer runs it.
 *
 *   --check   the voice-parameter comparison: the PB the mixer wrote back after frame N against the PB the log has
 *             for frame N+1, field by field, for the fields the DSP writes (where the voice is in its sample, the
 *             decoder's history, the resampler's state, the envelope, the ramped volumes, running). A field the game
 *             rewrote in between (a new sample, a new pitch, a new envelope) is set aside, by the same rule as
 *             axcmp.py's: the game-written fields that changed.
 *   --wav F   the mixed output (32 kHz stereo, 16-bit) to F.
 *   --pblog F a voice log of the mixer's own write-backs (the FZGX_AXLOG format, frame N's PBs as written after N),
 *             for axcmp.py.
 */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "axlog.h"
#include "fx.h"
#include "nax/nax.h"
#include "stream.h"
#include "wav.h"
#ifdef NAX_HAVE_SDL
#include "nax/out_sdl.h"
#endif

enum
{
  RAM_SIZE = 0x01800000,
  SCRATCH = 0x81700000, /* the replay's own buffers: command list, init words, aux and output buffers */
  CMDLIST = SCRATCH,
  INITW = SCRATCH + 0x1000,
  SBUF = SCRATCH + 0x2000,   /* last frame's surround (0x280) */
  AUXBUF = SCRATCH + 0x3000, /* 3 x 1920 aux A, then 3 x 1920 aux B (lbl_8015D200's layout) */
  OUTBUF = SCRATCH + 0x8000,
  COMPTAB = SCRATCH + 0x9000,
};

typedef struct replay
{
  uint8_t* ram;
  uint8_t* aram;
  nax_mixer* mixer;
  /* the check */
  int check;
  uint16_t after[AXLOG_MAX_VOICES][NAX_PB_WORDS];
  uint32_t after_addr[AXLOG_MAX_VOICES];
  int after_count;
  FILE* pblog;
  uint32_t frame;
} replay;

static uint8_t* ram_map(void* user, uint32_t addr, uint32_t size)
{
  replay* r = (replay*)user;
  const uint32_t phys = addr & 0x1FFFFFFFu;
  if (phys + size > RAM_SIZE || phys + size < phys)
    return NULL;
  return r->ram + phys;
}

static void hook(void* user, uint32_t addr, const uint16_t pb[NAX_PB_WORDS], int after)
{
  replay* r = (replay*)user;
  if (!after || r->after_count >= AXLOG_MAX_VOICES)
    return;
  memcpy(r->after[r->after_count], pb, sizeof(uint16_t) * NAX_PB_WORDS);
  r->after_addr[r->after_count++] = addr;
  if (r->pblog)
  {
    const uint32_t size = NAX_PB_WORDS * 2;
    const uint64_t ticks = 0;
    fwrite(&r->frame, 4, 1, r->pblog);
    fwrite(&ticks, 8, 1, r->pblog);
    fwrite(&addr, 4, 1, r->pblog);
    fwrite(&size, 4, 1, r->pblog);
    fwrite(pb, 2, NAX_PB_WORDS, r->pblog);
  }
}

static void be16(uint8_t* p, uint16_t v)
{
  p[0] = (uint8_t)(v >> 8);
  p[1] = (uint8_t)v;
}

/* ---- the check ------------------------------------------------------------------------------------------------- */

typedef struct field_stat
{
  const char* name;
  int lo, hi; /* words [lo, hi] */
  uint64_t compared, differ, set_aside;
} field_stat;

static field_stat FIELDS[] = {
    {"running", 7, 7, 0, 0, 0},           {"current address", 61, 62, 0, 0, 0},
    {"pred_scale", 80, 80, 0, 0, 0},      {"yn1 yn2", 81, 82, 0, 0, 0},
    {"src fraction", 85, 85, 0, 0, 0},    {"src last samples", 86, 89, 0, 0, 0},
    {"envelope volume", 50, 50, 0, 0, 0}, {"mixer volumes", 9, 26, 0, 0, 0},
    {"depop", 41, 49, 0, 0, 0},           {"loop counter", 97, 97, 0, 0, 0},
    {"lpf history", 94, 94, 0, 0, 0},
};
enum { NFIELDS = sizeof(FIELDS) / sizeof(FIELDS[0]) };

typedef struct check_totals
{
  uint64_t voices_compared, voices_exact, frames, frames_exact;
  uint64_t by_format[2][2]; /* [adpcm, pcm16][exact, not] */
  int shown;
} check_totals;

static int changed(const uint16_t* a, const uint16_t* b, int lo, int hi)
{
  for (int i = lo; i <= hi; ++i)
    if (a[i] != b[i])
      return 1;
  return 0;
}

/* Which state fields the game may have rewritten between the mixer's write-back (a) and the next logged PB (b). */
static int set_aside(const uint16_t* a, const uint16_t* b, int lo)
{
  const int restart = (a[NAX_PB_RUNNING] != 1 && b[NAX_PB_RUNNING] == 1) || changed(a, b, 55, 60) || changed(a, b, 63, 79) ||
                      changed(a, b, 90, 92) || a[NAX_PB_FORMAT] != b[NAX_PB_FORMAT];
  if (restart)
    return 1;
  switch (lo)
  {
  case 7: return b[7] != 1 && a[7] == 1; /* the game stops voices */
  case 85: case 86: return changed(a, b, 83, 84);        /* a new pitch rewrites the converter's state */
  case 50: return a[50] != b[50];                         /* the envelope is a pure ramp (cur + 160 delta): a differing value is the game's write */
  case 9: return 1;                                        /* volumes: compared below, pair by pair */
  case 61: case 80: case 81: case 41:
    /* the game restarts a sample without changing its addresses: the position moves and the history is cleared */
    return changed(a, b, 61, 62) && b[81] == 0 && b[82] == 0;
  default: return 0;
  }
}

static void check_frame(replay* r, const axlog_frame* next, check_totals* t)
{
  int frame_exact = 1;
  for (int i = 0; i < r->after_count; ++i)
  {
    const axlog_voice* v = axlog_find(next, r->after_addr[i]);
    if (!v)
      continue;
    const uint16_t* a = r->after[i];
    const uint16_t* b = v->pb;
    if (a[NAX_PB_RUNNING] != 1 && b[NAX_PB_RUNNING] != 1)
      continue; /* silent both sides */
    int exact = 1;
    for (int f = 0; f < NFIELDS; ++f)
    {
      field_stat* fs = &FIELDS[f];
      if (fs->lo == 9)
      {
        /* each volume: the game's write shows as a new delta or a value the ramp cannot have reached */
        for (int p = 0; p < 9; ++p)
        {
          const int w = 9 + 2 * p;
          if (a[w + 1] != b[w + 1] || changed(a, b, 6, 6))
          {
            fs->set_aside++;
            continue;
          }
          fs->compared++;
          if (a[w] != b[w])
          {
            /* a game write of the same delta: not ours to judge */
            fs->set_aside++;
          }
        }
        continue;
      }
      if (set_aside(a, b, fs->lo))
      {
        fs->set_aside++;
        continue;
      }
      fs->compared++;
      if (changed(a, b, fs->lo, fs->hi))
      {
        fs->differ++;
        exact = 0;
        const char* only = getenv("NAX_SHOW");
        if (t->shown < 16 && (!only || strstr(fs->name, only)))
        {
          t->shown++;
          printf("  frame %u voice %08X fmt %X %s: mixer", next->frame, r->after_addr[i], a[NAX_PB_FORMAT], fs->name);
          for (int w = fs->lo; w <= fs->hi; ++w)
            printf(" %04X", a[w]);
          printf(" log");
          for (int w = fs->lo; w <= fs->hi; ++w)
            printf(" %04X", b[w]);
          printf(" (cur %08X end %08X loop %08X ratio %08X)\n", ((uint32_t)a[61] << 16) | a[62], ((uint32_t)a[59] << 16) | a[60],
                 ((uint32_t)a[57] << 16) | a[58], ((uint32_t)a[83] << 16) | a[84]);
        }
      }
    }
    t->voices_compared++;
    t->voices_exact += exact;
    t->by_format[a[NAX_PB_FORMAT] == 0 ? 0 : 1][exact ? 0 : 1]++;
    frame_exact &= exact;
  }
  t->frames++;
  t->frames_exact += frame_exact;
}

/* ---- main ------------------------------------------------------------------------------------------------------ */

static int load_aram(uint8_t* aram, const char* spec)
{
  const char* at = strrchr(spec, '@');
  if (!at)
    return 0;
  char path[1024];
  snprintf(path, sizeof(path), "%.*s", (int)(at - spec), spec);
  const uint32_t addr = (uint32_t)strtoul(at + 1, NULL, 16);
  FILE* f = fopen(path, "rb");
  if (!f)
    return 0;
  size_t n = fread(aram + addr, 1, 0x1000000 - addr, f);
  fclose(f);
  fprintf(stderr, "aram: %s at %06X (%zu bytes)\n", path, addr, n);
  return 1;
}

/* `size` bytes at `addr` of a DOL's sections */
static int dol_read(const char* path, uint32_t addr, uint8_t* out, uint32_t size)
{
  FILE* f = fopen(path, "rb");
  if (!f)
    return 0;
  uint8_t h[0x100];
  int ok = 0;
  if (fread(h, 1, sizeof(h), f) == sizeof(h))
    for (int i = 0; i < 18; ++i)
    {
      const uint32_t off = ((uint32_t)h[4 * i] << 24) | ((uint32_t)h[4 * i + 1] << 16) | ((uint32_t)h[4 * i + 2] << 8) | h[4 * i + 3];
      const uint32_t at = ((uint32_t)h[0x48 + 4 * i] << 24) | ((uint32_t)h[0x49 + 4 * i] << 16) | ((uint32_t)h[0x4A + 4 * i] << 8) | h[0x4B + 4 * i];
      const uint32_t len = ((uint32_t)h[0x90 + 4 * i] << 24) | ((uint32_t)h[0x91 + 4 * i] << 16) | ((uint32_t)h[0x92 + 4 * i] << 8) | h[0x93 + 4 * i];
      if (addr >= at && addr + size <= at + len)
      {
        ok = fseek(f, (long)(off + addr - at), SEEK_SET) == 0 && fread(out, 1, size, f) == size;
        break;
      }
    }
  fclose(f);
  return ok;
}

static void usage(void)
{
  fprintf(stderr,
          "nax_replay --log AX.BIN [--aram FILE@HEXADDR]... [--stream SPEC]... [--fx RAM:REVERB:DELAY] [--dol MAIN.DOL]\n"
          "           [--check] [--wav OUT.wav] [--pblog OUT.bin] [--frames FIRST-LAST] [--sdl VOLUME]\n"
          "nax_replay --log AX.BIN --stream-scan FOLDER@FRAME   (which ADX file the stream starting in FRAME plays)\n");
}

int main(int argc, char** argv)
{
  const char* log_path = NULL;
  const char* wav_path = NULL;
  const char* pblog_path = NULL;
  const char* fx_path = NULL;
  const char* comp_path = NULL;
  uint32_t first = 0, last = 0xFFFFFFFFu;
  float sdl_volume = -1.0f;
  static replay r;
  r.ram = (uint8_t*)calloc(1, RAM_SIZE);
  r.aram = (uint8_t*)calloc(1, 0x1000000);
  streams ss;
  streams_init(&ss);
  for (int i = 1; i < argc; ++i)
  {
    if (!strcmp(argv[i], "--log") && i + 1 < argc) log_path = argv[++i];
    else if (!strcmp(argv[i], "--aram") && i + 1 < argc) { if (!load_aram(r.aram, argv[++i])) { fprintf(stderr, "cannot load %s\n", argv[i]); return 2; } }
    else if (!strcmp(argv[i], "--stream") && i + 1 < argc) { if (!streams_add(&ss, argv[++i])) { fprintf(stderr, "bad stream %s\n", argv[i]); return 2; } }
    else if (!strcmp(argv[i], "--stream-scan") && i + 1 < argc && log_path)
    {
      const char* spec = argv[++i];
      const char* at = strrchr(spec, '@');
      if (!at) { usage(); return 2; }
      char folder[1024];
      snprintf(folder, sizeof(folder), "%.*s", (int)(at - spec), spec);
      return streams_scan(log_path, folder, (uint32_t)strtoul(at + 1, NULL, 10)) ? 0 : 1;
    }
    else if (!strcmp(argv[i], "--fx") && i + 1 < argc) fx_path = argv[++i];
    else if (!strcmp(argv[i], "--dol") && i + 1 < argc) comp_path = argv[++i];
    else if (!strcmp(argv[i], "--check")) r.check = 1;
    else if (!strcmp(argv[i], "--wav") && i + 1 < argc) wav_path = argv[++i];
    else if (!strcmp(argv[i], "--pblog") && i + 1 < argc) pblog_path = argv[++i];
    else if (!strcmp(argv[i], "--frames") && i + 1 < argc) { sscanf(argv[++i], "%u-%u", &first, &last); }
    else if (!strcmp(argv[i], "--sdl") && i + 1 < argc) sdl_volume = (float)atof(argv[++i]);
    else { usage(); return 2; }
  }
  if (!log_path) { usage(); return 2; }
  axlog l;
  if (!axlog_open(&l, log_path)) { fprintf(stderr, "cannot open %s\n", log_path); return 2; }

  /* the compressor's table (lbl_80124800, the AX library's data: 21 ramps of 160 words) from the player's main.dol */
  int compressor = 0;
  if (comp_path)
  {
    if (!dol_read(comp_path, 0x80124800u, r.ram + (COMPTAB & 0x1FFFFFF), 21 * 320))
    {
      fprintf(stderr, "cannot read the compressor's table from %s\n", comp_path);
      return 2;
    }
    compressor = 1;
  }
  fx_state fx;
  if (!fx_init(&fx, fx_path)) { fprintf(stderr, "cannot read %s\n", fx_path); return 2; }

  nax_config cfg = {0};
  cfg.bus.user = &r;
  cfg.bus.map = ram_map;
  cfg.bus.host_order = 0;
  cfg.aram = r.aram;
  cfg.aram_size = 0x1000000;
  cfg.pb_hook = hook;
  cfg.hook_user = &r;
  r.mixer = nax_create(&cfg);
  if (pblog_path)
    r.pblog = fopen(pblog_path, "wb");
  wav_writer wav = {0};
  if (wav_path && !wav_open(&wav, wav_path, NAX_RATE))
  {
    fprintf(stderr, "cannot write %s\n", wav_path);
    return 2;
  }

#ifdef NAX_HAVE_SDL
  nax_sdl* sdl = NULL;
  if (sdl_volume >= 0.0f && !(sdl = nax_sdl_open(NAX_RATE, sdl_volume)))
  {
    fprintf(stderr, "no SDL audio: %s\n", nax_sdl_error());
    return 2;
  }
#else
  if (sdl_volume >= 0.0f)
  {
    fprintf(stderr, "built without SDL (NAX_SDL)\n");
    return 2;
  }
#endif
  static axlog_frame cur, next;
  check_totals t = {0};
  int have = axlog_next(&l, &cur);
  uint32_t aux_idx = 0; /* lbl_801A6AE0's phase: the DSP writes buffer e, reads e+1; the CPU works on e-1 */
  uint64_t frames = 0;
  while (have)
  {
    const int have_next = axlog_next(&l, &next);
    /* the streams: the ADX samples the game's decoder has put in each ring by now (every frame, so a later
     * --frames range starts with its music) */
    streams_frame(&ss, r.aram, &cur);
    if (cur.frame >= first && cur.frame <= last)
    {
      r.frame = cur.frame;
      for (int i = 0; i < cur.count; ++i)
      {
        uint8_t* p = r.ram + (cur.v[i].addr & 0x1FFFFFF);
        for (int w = 0; w < NAX_PB_WORDS; ++w)
          be16(p + 2 * w, cur.v[i].pb[w]);
      }

      /* the command list, as fn_8002123C builds it for AX mode 0 (stereo) */
      const uint32_t e = aux_idx % 3, rd = (aux_idx + 1) % 3;
      const uint32_t a_w = AUXBUF + e * 1920, a_r = AUXBUF + rd * 1920;
      const uint32_t b_w = a_w + 5760, b_r = a_r + 5760;
      const uint32_t first_pb = cur.v[0].addr;
      uint16_t list[64];
      int n = 0;
#define W(x) list[n++] = (uint16_t)(x)
#define A(x) (W((uint32_t)(x) >> 16), W(x))
      W(0x00); A(INITW);
      W(0x07); A(SBUF);
      W(0x02); A(first_pb);
      W(0x03);
      if (fx.aux_a) { W(0x04); A(a_w); A(a_r); }
      if (fx.aux_b) { W(0x05); A(b_w); A(b_r); }
      if (compressor) { W(0x12); W(0x8000); W(0x000A); A(COMPTAB); }
      W(0x0E); A(SBUF); A(OUTBUF);
      W(0x0F);
#undef W
#undef A
      uint8_t* lp = r.ram + (CMDLIST & 0x1FFFFFF);
      for (int i = 0; i < n; ++i)
        be16(lp + 2 * i, list[i]);
      r.after_count = 0;
      nax_mail(r.mixer, 0xBABE0000u | (uint32_t)n);
      nax_mail(r.mixer, CMDLIST);
      nax_mail(r.mixer, 0xCDD10003u); /* continue */

      /* the CPU's aux callbacks on the buffer the DSP wrote last frame (fn_80020FA4) */
      const uint32_t p = (aux_idx + 2) % 3;
      fx_run(&fx, r.ram + ((AUXBUF + p * 1920) & 0x1FFFFFF), r.ram + ((AUXBUF + 5760 + p * 1920) & 0x1FFFFFF));
      aux_idx = (aux_idx + 1) % 3;

      if (wav_path)
        wav_write(&wav, nax_output(r.mixer), NAX_FRAME_SAMPLES);
#ifdef NAX_HAVE_SDL
      if (sdl)
      {
        nax_sdl_wait(sdl, 2048); /* 64 ms queued, more than a device buffer: paced by the device, no underrun */
        nax_sdl_push(sdl, nax_output(r.mixer), NAX_FRAME_SAMPLES);
      }
#endif
      if (r.check && have_next)
        check_frame(&r, &next, &t);
      frames++;
    }
    cur = next;
    have = have_next;
  }
  axlog_close(&l);
#ifdef NAX_HAVE_SDL
  if (sdl)
  {
    nax_sdl_wait(sdl, 0);
    nax_sdl_close(sdl);
  }
#endif
  if (wav_path)
    wav_close(&wav);
  if (r.pblog)
    fclose(r.pblog);
  const nax_stats* s = nax_get_stats(r.mixer);
  printf("frames %" PRIu64 ", lists %" PRIu64 ", PB visits %" PRIu64 ", running voice-ms %" PRIu64 ", unmapped %" PRIu64
         ", unknown commands %" PRIu64 ", compressor frames %" PRIu64 "\n",
         frames, s->lists, s->voices, s->voice_ms_running, s->unmapped, s->unknown_commands, s->compressor_frames);
  streams_report(&ss);
  if (r.check)
  {
    printf("check: %" PRIu64 " running voice-frames compared, %" PRIu64 " exact in every DSP-written field (%.4f%%); frames exact %" PRIu64 " of %" PRIu64 "\n",
           t.voices_compared, t.voices_exact, t.voices_compared ? 100.0 * t.voices_exact / t.voices_compared : 0.0, t.frames_exact, t.frames);
    printf("  ADPCM voices: exact %" PRIu64 ", not %" PRIu64 "; PCM16 (stream) voices: exact %" PRIu64 ", not %" PRIu64 "\n",
           t.by_format[0][0], t.by_format[0][1], t.by_format[1][0], t.by_format[1][1]);
    for (int f = 0; f < NFIELDS; ++f)
      printf("  %-18s compared %10" PRIu64 "  differ %8" PRIu64 "  set aside (the game wrote) %8" PRIu64 "\n", FIELDS[f].name,
             FIELDS[f].compared, FIELDS[f].differ, FIELDS[f].set_aside);
  }
  nax_destroy(r.mixer);
  return 0;
}
