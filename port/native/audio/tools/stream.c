/* The replay's streams. AXRNA (CRI's ADX-on-AX renderer, axrna_update_play in the decomp) plays a stream through one
 * looping PCM16 voice per channel over a ring in ARAM (0x1000 samples here), and refills each half of the ring with
 * the decoder's next 2048 samples once the voice has played past it; the voice's current address, written back by the
 * mixer, is how the CPU knows. So the sample a voice reads at ring offset o, after P samples played since it started,
 * is the stream's sample P: the replay writes those into the ring ahead of each frame, from the disc's ADX file decoded
 * as the game decodes it.
 *
 * A stream: FILE@FRAME, the ADX file for the PCM16 voices that start in log frame FRAME, the first of them (in list
 * order) channel 0 (left), the second channel 1. streams_scan finds the file: every *.adx of a folder against the
 * samples the voices' logged history says were read. */
#include "stream.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nax/adx.h"

enum { MAX_DECODE = 44100 * 60 * 8 }; /* eight minutes at 44.1 kHz, per channel */

typedef struct stream
{
  char path[1024];
  uint32_t start_frame;
  int bound;
  int active;
  int nvoices;
  uint32_t voice[2];
  uint32_t base[2], size[2];
  uint32_t last_off[2];
  uint64_t played[2];
  int16_t* pcm[2];
  size_t pcm_len;
  int channels;
  uint64_t frames_fed, past_end;
} stream;

void streams_init(streams* ss)
{
  memset(ss, 0, sizeof(*ss));
}

int streams_add(streams* ss, const char* spec)
{
  if (ss->count >= 8)
    return 0;
  const char* at = strrchr(spec, '@');
  if (!at)
    return 0;
  stream* s = (stream*)calloc(1, sizeof(stream));
  snprintf(s->path, sizeof(s->path), "%.*s", (int)(at - spec), spec);
  s->start_frame = (uint32_t)strtoul(at + 1, NULL, 10);
  ss->s[ss->count++] = s;
  return 1;
}

static uint8_t* read_file(const char* path, size_t* size)
{
  FILE* f = fopen(path, "rb");
  if (!f)
    return NULL;
  fseek(f, 0, SEEK_END);
  const long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t* d = (uint8_t*)malloc((size_t)n);
  if (d && fread(d, 1, (size_t)n, f) != (size_t)n)
  {
    free(d);
    d = NULL;
  }
  fclose(f);
  *size = (size_t)n;
  return d;
}

/* Decodes up to `limit` samples per channel of an ADX file; 0 when it is not one. */
static int decode_file(const char* path, size_t limit, int16_t* pcm[2], size_t* len, int* channels)
{
  size_t size;
  uint8_t* d = read_file(path, &size);
  if (!d)
    return 0;
  nax_adx a;
  if (!nax_adx_open(&a, d, size))
  {
    free(d);
    return 0;
  }
  pcm[0] = (int16_t*)malloc(limit * 2);
  pcm[1] = (int16_t*)malloc(limit * 2);
  int16_t* outs[2] = {pcm[0], a.channels > 1 ? pcm[1] : pcm[0]};
  *len = nax_adx_decode(&a, outs, limit);
  *channels = a.channels;
  free(d);
  return 1;
}

/* The PCM16 voices that start running in this frame. */
static void bind(stream* s, const axlog_frame* f)
{
  for (int i = 0; i < f->count && s->nvoices < 2; ++i)
  {
    const uint16_t* pb = f->v[i].pb;
    if (pb[NAX_PB_RUNNING] != 1 || pb[NAX_PB_FORMAT] != 0x0A)
      continue;
    const uint32_t loop = ((uint32_t)pb[NAX_PB_LOOP_HI] << 16) | pb[NAX_PB_LOOP_HI + 1];
    const uint32_t end = ((uint32_t)pb[NAX_PB_END_HI] << 16) | pb[NAX_PB_END_HI + 1];
    const uint32_t cur = ((uint32_t)pb[NAX_PB_CUR_HI] << 16) | pb[NAX_PB_CUR_HI + 1];
    const int k = s->nvoices++;
    s->voice[k] = f->v[i].addr;
    s->base[k] = loop;
    s->size[k] = end - loop + 1;
    s->last_off[k] = cur - loop;
    s->played[k] = 0;
  }
  s->bound = s->nvoices > 0;
}

void streams_frame(streams* ss, uint8_t* aram, const axlog_frame* f)
{
  for (int i = 0; i < ss->count; ++i)
  {
    stream* s = (stream*)ss->s[i];
    if (!s->bound && f->frame == s->start_frame)
    {
      bind(s, f);
      if (!s->bound)
        continue;
      if (!decode_file(s->path, MAX_DECODE, s->pcm, &s->pcm_len, &s->channels))
      {
        fprintf(stderr, "stream: cannot decode %s\n", s->path);
        continue;
      }
      s->active = 1;
    }
    if (!s->active)
      continue;
    for (int k = 0; k < s->nvoices; ++k)
    {
      const axlog_voice* v = axlog_find(f, s->voice[k]);
      if (!v || v->pb[NAX_PB_RUNNING] != 1 || v->pb[NAX_PB_FORMAT] != 0x0A ||
          (((uint32_t)v->pb[NAX_PB_LOOP_HI] << 16) | v->pb[NAX_PB_LOOP_HI + 1]) != s->base[k])
      {
        if (f->frame != s->start_frame)
          s->active = 0; /* the stream ended: its voice stopped or another sound took it */
        continue;
      }
      const uint32_t cur = ((uint32_t)v->pb[NAX_PB_CUR_HI] << 16) | v->pb[NAX_PB_CUR_HI + 1];
      const uint32_t o = cur - s->base[k];
      if (f->frame != s->start_frame)
        s->played[k] += (o + s->size[k] - s->last_off[k]) % s->size[k];
      s->last_off[k] = o;
      const int16_t* src = s->pcm[k < s->channels ? k : 0];
      /* a frame reads at most 160 x 4 samples (the ratio's limit): fill well past that */
      for (uint32_t j = 0; j < 1024 && j < s->size[k]; ++j)
      {
        const uint64_t p = s->played[k] + j;
        int16_t smp = 0;
        if (p < s->pcm_len)
          smp = src[p];
        else if (j < 300)
          s->past_end++;
        const uint32_t a = (s->base[k] + (o + j) % s->size[k]) * 2;
        aram[a & 0xFFFFFF] = (uint8_t)((uint16_t)smp >> 8);
        aram[(a + 1) & 0xFFFFFF] = (uint8_t)smp;
      }
    }
    s->frames_fed++;
  }
}

void streams_report(const streams* ss)
{
  for (int i = 0; i < ss->count; ++i)
  {
    const stream* s = (const stream*)ss->s[i];
    printf("stream %s from frame %u: %d voices, %llu frames fed, %zu samples decoded per channel, %llu reads past the end\n",
           s->path, s->start_frame, s->nvoices, (unsigned long long)s->frames_fed, s->pcm_len, (unsigned long long)s->past_end);
  }
}

/* The samples the logged history says each voice read (the accelerator's yn1 is the last one) against a candidate. */
static int score(const stream* s0, int16_t* const pcm[2], size_t len, const axlog_frame* frames, int nframes)
{
  stream s = *s0;
  int good = 0;
  for (int fi = 1; fi < nframes; ++fi)
    for (int k = 0; k < s.nvoices; ++k)
    {
      const axlog_voice* v = axlog_find(&frames[fi], s.voice[k]);
      if (!v || v->pb[NAX_PB_FORMAT] != 0x0A)
        continue;
      const uint32_t cur = ((uint32_t)v->pb[NAX_PB_CUR_HI] << 16) | v->pb[NAX_PB_CUR_HI + 1];
      const uint32_t o = cur - s.base[k];
      s.played[k] += (o + s.size[k] - s.last_off[k]) % s.size[k];
      s.last_off[k] = o;
      if (s.played[k] >= 1 && s.played[k] - 1 < len)
        good += (int16_t)v->pb[NAX_PB_YN1] == pcm[k][s.played[k] - 1] ? 1 : -1;
    }
  return good;
}

int streams_scan(const char* log_path, const char* folder, uint32_t start_frame)
{
  axlog l;
  if (!axlog_open(&l, log_path))
    return 0;
  enum { NF = 40 };
  static axlog_frame frames[NF];
  static axlog_frame f;
  int n = 0;
  while (n < NF && axlog_next(&l, &f))
    if (f.frame >= start_frame)
      frames[n++] = f;
  axlog_close(&l);
  stream s;
  memset(&s, 0, sizeof(s));
  if (n > 0)
    bind(&s, &frames[0]);
  if (!s.bound)
  {
    printf("no PCM16 voice starts in frame %u\n", start_frame);
    return 0;
  }
  DIR* dir = opendir(folder);
  if (!dir)
    return 0;
  struct dirent* e;
  int best = -1000000;
  char best_path[1200] = "";
  while ((e = readdir(dir)))
  {
    const size_t len = strlen(e->d_name);
    if (len < 5 || strcmp(e->d_name + len - 4, ".adx"))
      continue;
    char path[1200];
    snprintf(path, sizeof(path), "%s/%s", folder, e->d_name);
    int16_t* pcm[2] = {NULL, NULL};
    size_t got = 0;
    int ch = 0;
    if (!decode_file(path, 65536, pcm, &got, &ch))
      continue;
    int16_t* const use[2] = {pcm[0], ch > 1 ? pcm[1] : pcm[0]};
    const int sc = score(&s, use, got, frames, n);
    if (sc > 0)
      printf("  %s: score %d\n", path, sc);
    if (sc > best)
    {
      best = sc;
      snprintf(best_path, sizeof(best_path), "%s", path);
    }
    free(pcm[0]);
    free(pcm[1]);
  }
  closedir(dir);
  printf("stream at frame %u (%d voices): best %s (score %d of %d)\n", start_frame, s.nvoices, best_path, best, (n - 1) * s.nvoices);
  return best > 0;
}
