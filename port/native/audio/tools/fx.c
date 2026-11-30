/* The replay's aux callbacks: the reverb and the delay with the parameters the game's init routines left in their
 * structs, read from a whole-RAM dump of the recorded run (FZGX_DUMP_RAM): --fx DUMP.ram:REVERB:DELAY, the two
 * structs' addresses (the AX aux contexts, lbl_801A6AC8 and lbl_801A6ACC: 0x80193680 and 0x801932A8 in F-Zero GX).
 * Either address may be 0 for none. */
#include "fx.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nax/fx.h"

static uint32_t be32(const uint8_t* p)
{
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static float bef(const uint8_t* p)
{
  uint32_t u = be32(p);
  float f;
  memcpy(&f, &u, 4);
  return f;
}

int fx_init(fx_state* s, const char* spec)
{
  memset(s, 0, sizeof(*s));
  if (!spec)
    return 1;
  char path[1024];
  const char* c1 = strchr(spec, ':');
  if (!c1)
    return 0;
  snprintf(path, sizeof(path), "%.*s", (int)(c1 - spec), spec);
  unsigned long ra = 0, da = 0;
  if (sscanf(c1 + 1, "%lx:%lx", &ra, &da) != 2)
    return 0;
  FILE* f = fopen(path, "rb");
  if (!f)
    return 0;
  static uint8_t ram[0x1800000];
  const size_t n = fread(ram, 1, sizeof(ram), f);
  fclose(f);
  if (n < 0x1800000)
    return 0;
  if (ra)
  {
    const uint8_t* b = ram + (ra & 0x1FFFFFF);
    nax_reverb_hi_params p;
    memset(&p, 0, sizeof(p));
    for (int i = 0; i < 9; ++i)
    {
      p.ap_len[i] = be32(b + 0x14 * i + 8) / 4;
      p.comb_len[i] = be32(b + 0xB4 + 0x14 * i + 8) / 4;
    }
    const uint32_t lead = (be32(b + 4) - be32(b + 0) + be32(b + 8)) % be32(b + 8);
    p.lead = lead / 4;
    p.ap_coef = bef(b + 0x168);
    for (int i = 0; i < 9; ++i)
      p.comb_coef[i] = bef(b + 0x16C + 4 * i);
    p.level = bef(b + 0x19C);
    p.lp_coef = bef(b + 0x1A0);
    p.predelay = be32(b + 0x1A4);
    p.crosstalk = bef(b + 0x1A8);
    nax_reverb_hi* r = (nax_reverb_hi*)calloc(1, sizeof(nax_reverb_hi));
    if (!r || !nax_reverb_hi_init(r, &p))
      return 0;
    s->a = r;
    s->aux_a = 1;
    fprintf(stderr,
            "fx: aux A reverb (hi): all-pass %u %u %u / %u %u %u / %u %u %u, combs %u %u %u, lead %u, all-pass coefficient %g, "
            "comb %g %g %g, level %g, low-pass %g, pre-delay %u, crosstalk %g%s\n",
            p.ap_len[0], p.ap_len[1], p.ap_len[2], p.ap_len[3], p.ap_len[4], p.ap_len[5], p.ap_len[6], p.ap_len[7], p.ap_len[8],
            p.comb_len[0], p.comb_len[1], p.comb_len[2], p.lead, p.ap_coef, p.comb_coef[0], p.comb_coef[1], p.comb_coef[2], p.level,
            p.lp_coef, p.predelay, p.crosstalk, b[0x1C4] ? " (disabled at the dump)" : "");
  }
  if (da)
  {
    const uint8_t* b = ram + (da & 0x1FFFFFF);
    nax_delay_params p;
    for (int c = 0; c < 3; ++c)
    {
      p.frames[c] = be32(b + 4 * c);
      p.feedback[c] = (int32_t)be32(b + 0x18 + 4 * c);
      p.output[c] = (int32_t)be32(b + 0x24 + 4 * c);
    }
    nax_delay* d = (nax_delay*)calloc(1, sizeof(nax_delay));
    if (!d || !nax_delay_init(d, &p))
      return 0;
    s->b = d;
    s->aux_b = 1;
    fprintf(stderr, "fx: aux B delay: frames %u %u %u, feedback %d %d %d /128, output %d %d %d /128\n", p.frames[0], p.frames[1],
            p.frames[2], p.feedback[0], p.feedback[1], p.feedback[2], p.output[0], p.output[1], p.output[2]);
  }
  return 1;
}

static void to_host(const uint8_t* src, int32_t* dst)
{
  for (int i = 0; i < 480; ++i)
    dst[i] = (int32_t)be32(src + 4 * i);
}

static void to_guest(const int32_t* src, uint8_t* dst)
{
  for (int i = 0; i < 480; ++i)
  {
    const uint32_t u = (uint32_t)src[i];
    dst[4 * i] = (uint8_t)(u >> 24);
    dst[4 * i + 1] = (uint8_t)(u >> 16);
    dst[4 * i + 2] = (uint8_t)(u >> 8);
    dst[4 * i + 3] = (uint8_t)u;
  }
}

void fx_run(fx_state* s, uint8_t* aux_a, uint8_t* aux_b)
{
  int32_t buf[480];
  if (s->a)
  {
    to_host(aux_a, buf);
    nax_reverb_hi_process((nax_reverb_hi*)s->a, buf, buf + 160, buf + 320);
    to_guest(buf, aux_a);
  }
  if (s->b)
  {
    to_host(aux_b, buf);
    nax_delay_process((nax_delay*)s->b, buf, buf + 160, buf + 320);
    to_guest(buf, aux_b);
  }
}
