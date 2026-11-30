/* The AX mixer: Dolphin's DSP HLE for the AX ucode (Source/Core/Core/HW/DSPHLE/UCodes/AX.cpp, AXVoice.h and the
 * accelerator of Source/Core/Core/DSP/DSPAccelerator.cpp, GPL-2.0-or-later), in C, for the one ucode F-Zero GX uses
 * (CRC 0x07F88145). Every arithmetic step is Dolphin's, in its order and widths, so a recorded command stream mixes
 * to Dolphin's samples. */
#include "nax/nax.h"

#include <stdlib.h>
#include <string.h>

enum
{
  BUS_MAIN_L,
  BUS_MAIN_R,
  BUS_MAIN_S,
  BUS_AUXA_L,
  BUS_AUXA_R,
  BUS_AUXA_S,
  BUS_AUXB_L,
  BUS_AUXB_R,
  BUS_AUXB_S,
  BUS_COUNT
};

/* Internal mixer-control bits (Dolphin's AXMixControl). */
enum
{
  MIX_MAIN_L = 0x000001,
  MIX_MAIN_L_RAMP = 0x000002,
  MIX_MAIN_R = 0x000004,
  MIX_MAIN_R_RAMP = 0x000008,
  MIX_MAIN_S = 0x000010,
  MIX_MAIN_S_RAMP = 0x000020,
  MIX_AUXA_L = 0x000040,
  MIX_AUXA_L_RAMP = 0x000080,
  MIX_AUXA_R = 0x000100,
  MIX_AUXA_R_RAMP = 0x000200,
  MIX_AUXA_S = 0x000400,
  MIX_AUXA_S_RAMP = 0x000800,
  MIX_AUXB_L = 0x001000,
  MIX_AUXB_L_RAMP = 0x002000,
  MIX_AUXB_R = 0x004000,
  MIX_AUXB_R_RAMP = 0x008000,
  MIX_AUXB_S = 0x010000,
  MIX_AUXB_S_RAMP = 0x020000,
};

enum
{
  SRC_POLYPHASE = 0,
  SRC_LINEAR = 1,
  SRC_NEAREST = 2,
};

enum
{
  MAIL_STATE_SIZE,
  MAIL_STATE_ADDRESS,
  MAIL_STATE_NEXT_TASK,
};

struct nax_mixer
{
  nax_config cfg;
  uint32_t aram_mask;
  int32_t buf[BUS_COUNT][NAX_FRAME_SAMPLES];
  uint16_t cmdlist[512];
  uint16_t cmdlist_size;
  int mail_state;
  int16_t poly[0x800];
  int have_poly;
  uint16_t compressor_pos;
  int16_t out[2 * NAX_FRAME_SAMPLES];
  nax_stats stats;
  int32_t gain; /* the voice in hand: how much of it the buses get (Q15, nax_voice_gain) */
};

/* ---- guest memory ---------------------------------------------------------------------------------------------- */

static uint8_t* map(nax_mixer* m, uint32_t addr, uint32_t size)
{
  uint8_t* p = m->cfg.bus.map ? m->cfg.bus.map(m->cfg.bus.user, addr, size) : NULL;
  if (!p)
    m->stats.unmapped++;
  return p;
}

static uint16_t ld16(const nax_mixer* m, const uint8_t* p)
{
  if (m->cfg.bus.host_order)
  {
    uint16_t v;
    memcpy(&v, p, 2);
    return v;
  }
  return (uint16_t)((p[0] << 8) | p[1]);
}

static void st16(const nax_mixer* m, uint8_t* p, uint16_t v)
{
  if (m->cfg.bus.host_order)
  {
    memcpy(p, &v, 2);
    return;
  }
  p[0] = (uint8_t)(v >> 8);
  p[1] = (uint8_t)v;
}

static int32_t ld32(const nax_mixer* m, const uint8_t* p)
{
  if (m->cfg.bus.host_order)
  {
    int32_t v;
    memcpy(&v, p, 4);
    return v;
  }
  return (int32_t)(((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]);
}

static void st32(const nax_mixer* m, uint8_t* p, int32_t v)
{
  if (m->cfg.bus.host_order)
  {
    memcpy(p, &v, 4);
    return;
  }
  uint32_t u = (uint32_t)v;
  p[0] = (uint8_t)(u >> 24);
  p[1] = (uint8_t)(u >> 16);
  p[2] = (uint8_t)(u >> 8);
  p[3] = (uint8_t)u;
}

/* A bus of NAX_FRAME_SAMPLES 32-bit samples to guest memory (Dolphin's CopyToEmuSwapped of an int array). */
static void upload(nax_mixer* m, uint32_t addr, const int32_t* src, uint32_t count)
{
  uint8_t* p = map(m, addr, count * 4);
  if (!p)
    return;
  for (uint32_t i = 0; i < count; ++i)
    st32(m, p + 4 * i, src[i]);
}

/* ---- the accelerator (DSPAccelerator.cpp with the HLE's exceptions) -------------------------------------------- */

typedef struct accel
{
  uint32_t start, end, cur;
  uint16_t format;
  int16_t yn1, yn2;
  int16_t gain;
  uint16_t pred_scale;
  int reads_stopped;
  uint16_t* pb; /* the voice: the end exception reads and writes it */
  const uint8_t* aram;
  uint32_t aram_mask;
} accel;

static uint8_t aram_byte(const accel* a, uint32_t address)
{
  return a->aram[address & a->aram_mask];
}

static void acc_set_cur(accel* a, uint32_t address)
{
  a->cur = address & 0xBFFFFFFFu;
}

static uint16_t acc_current_sample(const accel* a)
{
  uint16_t val = 0;
  switch (a->format & 3)
  {
  case 0: /* 4 bit */
    val = aram_byte(a, a->cur >> 1);
    if (a->cur & 1)
      val &= 0xF;
    else
      val >>= 4;
    break;
  case 1: /* 8 bit */
    val = aram_byte(a, a->cur);
    break;
  case 2: /* 16 bit */
    val = (uint16_t)((aram_byte(a, a->cur * 2) << 8) | aram_byte(a, a->cur * 2 + 1));
    break;
  default: /* produces garbage, but affects the current address */
    break;
  }
  return val;
}

static void acc_set_yn2(accel* a, int16_t v)
{
  a->yn2 = v;
  a->reads_stopped = 0;
}

/* HLEAccelerator::OnSampleReadEndException */
static void acc_end_exception(accel* a)
{
  uint16_t* pb = a->pb;
  if (pb[NAX_PB_LOOPING])
  {
    a->pred_scale = pb[NAX_PB_ADPCM_LOOP + 0] & 0x7F;
    if (pb[NAX_PB_IS_STREAM] != 1)
    {
      a->yn1 = (int16_t)pb[NAX_PB_ADPCM_LOOP + 1];
      acc_set_yn2(a, (int16_t)pb[NAX_PB_ADPCM_LOOP + 2]);
    }
    else
    {
      acc_set_yn2(a, a->yn2); /* resumes the reads */
      pb[NAX_PB_LOOP_COUNTER]++;
    }
  }
  else
  {
    pb[NAX_PB_RUNNING] = 0;
  }
}

static int16_t clamp_s16(int64_t v)
{
  return v < -0x8000 ? -0x8000 : v > 0x7FFF ? 0x7FFF : (int16_t)v;
}

/* Accelerator::ReadSample */
static uint16_t acc_read_sample(accel* a, const int16_t* coefs)
{
  if (a->reads_stopped)
    return 0;
  uint16_t val = 0;
  uint8_t step_size = 0;
  int16_t raw;
  const uint16_t decode = (a->format >> 2) & 3;
  if (decode == 1 || decode == 3)
    raw = 0; /* MMIO input: the AX ucode never uses it (Dolphin's m_input, 0) */
  else
    raw = (int16_t)acc_current_sample(a);

  const int coef_idx = (a->pred_scale >> 4) & 7;
  const int32_t coef1 = coefs[coef_idx * 2 + 0];
  const int32_t coef2 = coefs[coef_idx * 2 + 1];

  switch (decode)
  {
  case 0: /* ADPCM */
  {
    raw &= 0xF;
    const int scale = 1 << (a->pred_scale & 0xF);
    if (raw >= 8)
      raw -= 16;
    int32_t v = (scale * raw) + ((0x400 + coef1 * a->yn1 + coef2 * a->yn2) >> 11);
    v = v < -0x7FFF ? -0x7FFF : v > 0x7FFF ? 0x7FFF : v;
    val = (uint16_t)(int16_t)v;
    step_size = 2;
    a->yn2 = a->yn1;
    a->yn1 = (int16_t)val;
    a->cur += 1;
    if ((a->end & 0xF) == 0 && a->cur == a->end)
    {
      a->cur = a->start + 1;
    }
    else if ((a->end & 0xF) == 1 && a->cur == a->end - 1)
    {
      a->cur = a->start;
    }
    else if ((a->cur & 15) == 0)
    {
      a->pred_scale = aram_byte(a, (a->cur & ~15u) >> 1); /* a plain register write: not masked */
      a->cur += 2;
      step_size += 2;
    }
    break;
  }
  case 1:
  case 2:
  case 3:
  {
    uint8_t gain_shift = 0;
    switch ((a->format >> 4) & 3)
    {
    case 0: gain_shift = 11; break;
    case 1: gain_shift = 0; break;
    case 2: gain_shift = 16; break;
    default: break;
    }
    int32_t v = (((int32_t)a->gain * raw) >> gain_shift) + (((coef1 * a->yn1) >> gain_shift) + ((coef2 * a->yn2) >> gain_shift));
    val = (uint16_t)(int16_t)v;
    a->yn2 = a->yn1;
    a->yn1 = (int16_t)val;
    step_size = 2;
    if (decode != 1)
      a->cur += 1;
    break;
  }
  }

  if (a->cur == a->end + step_size - 1)
  {
    a->cur = a->start;
    a->reads_stopped = 1;
    acc_end_exception(a);
  }
  acc_set_cur(a, a->cur);
  return val;
}

/* ---- one voice --------------------------------------------------------------------------------------------------- */

#define HILO(pb, i) (((uint32_t)(pb)[i] << 16) | (pb)[(i) + 1])

static void accel_setup(nax_mixer* m, accel* a, uint16_t* pb)
{
  a->pb = pb;
  a->aram = m->cfg.aram;
  a->aram_mask = m->aram_mask;
  a->start = HILO(pb, NAX_PB_LOOP_HI) & 0x3FFFFFFFu;
  a->end = HILO(pb, NAX_PB_END_HI) & 0x3FFFFFFFu;
  acc_set_cur(a, HILO(pb, NAX_PB_CUR_HI));
  a->format = pb[NAX_PB_FORMAT];
  a->yn1 = (int16_t)pb[NAX_PB_YN1];
  acc_set_yn2(a, (int16_t)pb[NAX_PB_YN2]);
  a->gain = (int16_t)pb[NAX_PB_ADPCM + 16];
  a->pred_scale = pb[NAX_PB_PRED_SCALE] & 0x7F;
}

/* ResampleAudio + GetInputSamples: `count` output samples at the voice's ratio. */
static void get_input_samples(nax_mixer* m, uint16_t* pb, int16_t* out, uint32_t count)
{
  accel a;
  accel_setup(m, &a, pb);
  const int16_t* coefs = (const int16_t*)&pb[NAX_PB_ADPCM];
  const int16_t* poly = m->have_poly ? m->poly + pb[NAX_PB_COEF_SELECT] * 0x200 : NULL;
  int16_t* last = (int16_t*)&pb[NAX_PB_SRC + 3];
  uint32_t curr_pos = pb[NAX_PB_SRC + 2];
  const uint32_t ratio = HILO(pb, NAX_PB_SRC);
  const int srctype = pb[NAX_PB_SRC_TYPE];

  if (poly && srctype == SRC_POLYPHASE)
  {
    int16_t temp[4];
    uint32_t idx = 0;
    temp[idx++ & 3] = last[0];
    temp[idx++ & 3] = last[1];
    temp[idx++ & 3] = last[2];
    temp[idx++ & 3] = last[3];
    for (uint32_t i = 0; i < count; ++i)
    {
      curr_pos += ratio;
      while (curr_pos >= 0x10000)
      {
        temp[idx++ & 3] = (int16_t)acc_read_sample(&a, coefs);
        curr_pos -= 0x10000;
      }
      const uint16_t frac = (uint16_t)(((curr_pos & 0xFFFF) >> 9) << 2);
      const int16_t* c = &poly[frac];
      const int64_t t0 = temp[idx++ & 3];
      const int64_t t1 = temp[idx++ & 3];
      const int64_t t2 = temp[idx++ & 3];
      const int64_t t3 = temp[idx++ & 3];
      const int64_t s = (t0 * c[0] + t1 * c[1] + t2 * c[2] + t3 * c[3]) >> 15;
      out[i] = clamp_s16(s);
    }
    last[3] = temp[--idx & 3];
    last[2] = temp[--idx & 3];
    last[1] = temp[--idx & 3];
    last[0] = temp[--idx & 3];
  }
  else if (srctype == SRC_LINEAR || srctype == SRC_POLYPHASE)
  {
    int16_t temp[4];
    uint32_t idx = 0;
    temp[idx++ & 3] = last[0];
    temp[idx++ & 3] = last[1];
    temp[idx++ & 3] = last[2];
    temp[idx++ & 3] = last[3];
    for (uint32_t i = 0; i < count; ++i)
    {
      curr_pos += ratio;
      while (curr_pos >= 0x10000)
      {
        temp[idx++ & 3] = (int16_t)acc_read_sample(&a, coefs);
        curr_pos -= 0x10000;
      }
      const uint16_t curr_frac = (uint16_t)(curr_pos & 0xFFFF);
      const uint16_t inv_curr_frac = (uint16_t)-curr_frac;
      int16_t sample;
      if (curr_frac)
      {
        const int32_t s0 = temp[idx++ & 3];
        const int32_t s1 = temp[idx++ & 3];
        sample = (int16_t)(((s0 * inv_curr_frac) + (s1 * curr_frac)) >> 16);
        idx += 2;
      }
      else
      {
        sample = temp[idx++ & 3];
        idx += 3;
      }
      out[i] = sample;
    }
    last[3] = temp[--idx & 3];
    last[2] = temp[--idx & 3];
    last[1] = temp[--idx & 3];
    last[0] = temp[--idx & 3];
  }
  else /* nearest: no conversion */
  {
    for (uint32_t i = 0; i < count; ++i)
      out[i] = (int16_t)acc_read_sample(&a, coefs);
    memcpy(last, out + count - 4, 4 * sizeof(int16_t));
  }
  pb[NAX_PB_SRC + 2] = (uint16_t)(curr_pos & 0xFFFF);
  pb[NAX_PB_CUR_HI] = (uint16_t)(a.cur >> 16);
  pb[NAX_PB_CUR_HI + 1] = (uint16_t)a.cur;
  pb[NAX_PB_YN1] = (uint16_t)a.yn1;
  pb[NAX_PB_YN2] = (uint16_t)a.yn2;
  pb[NAX_PB_PRED_SCALE] = a.pred_scale;
}

/* MixAdd: volume (and its ramp) applied, the sample clamped, added to the bus; the last sample kept for the depop. */
static void mix_add(int32_t* out, const int16_t* in, uint32_t count, uint16_t* vd, uint16_t* dpop, int ramp, int32_t gain)
{
  uint16_t volume = vd[0];
  const uint16_t delta = ramp ? vd[1] : 0;
  for (uint32_t i = 0; i < count; ++i)
  {
    int64_t s = in[i];
    s *= volume;
    s >>= 15;
    const int16_t s16 = clamp_s16((int32_t)s);
    out[i] += gain == 32768 ? s16 : (int32_t)(((int64_t)s16 * gain) >> 15); /* the depop word is the voice's own */
    volume = (uint16_t)(volume + delta);
    *dpop = (uint16_t)s16;
  }
  vd[0] = volume;
}

/* ConvertMixerControl, the newer GameCube ucodes' bits. */
static uint32_t mixer_control(uint16_t mc)
{
  uint32_t r = 0;
  if (mc & 0x0001) r |= MIX_MAIN_L;
  if (mc & 0x0002) r |= MIX_MAIN_R;
  if (mc & 0x0004) r |= MIX_MAIN_S;
  if (mc & 0x0008) r |= MIX_MAIN_L_RAMP | MIX_MAIN_R_RAMP | MIX_MAIN_S_RAMP;
  if (mc & 0x0010) r |= MIX_AUXA_L;
  if (mc & 0x0020) r |= MIX_AUXA_R;
  if (mc & 0x0040) r |= MIX_AUXA_L_RAMP | MIX_AUXA_R_RAMP;
  if (mc & 0x0080) r |= MIX_AUXA_S;
  if (mc & 0x0100) r |= MIX_AUXA_S_RAMP;
  if (mc & 0x0200) r |= MIX_AUXB_L;
  if (mc & 0x0400) r |= MIX_AUXB_R;
  if (mc & 0x0800) r |= MIX_AUXB_L_RAMP | MIX_AUXB_R_RAMP;
  if (mc & 0x1000) r |= MIX_AUXB_S;
  if (mc & 0x2000) r |= MIX_AUXB_S_RAMP;
  /* 0x4000 (Dolby Pro Logic II's aux B surround input) is not handled, as in Dolphin */
  return r;
}

/* ProcessVoice: 1 ms (32 samples) of one voice into the buses at `ofs`. */
static void process_voice(nax_mixer* m, uint16_t* pb, uint32_t ofs)
{
  enum { N = 32 };
  if (pb[NAX_PB_RUNNING] != 1)
    return;
  m->stats.voice_ms_running++;
  int16_t s[N];
  get_input_samples(m, pb, s, N);

  for (uint32_t i = 0; i < N; ++i)
  {
    const int32_t volume = (int16_t)pb[NAX_PB_VE]; /* signed on GameCube */
    const int32_t v = ((int32_t)s[i] * volume) >> 15;
    s[i] = clamp_s16(v);
    pb[NAX_PB_VE] = (uint16_t)(pb[NAX_PB_VE] + pb[NAX_PB_VE + 1]);
  }

  if (pb[NAX_PB_LPF] != 0)
  {
    int16_t yn1 = (int16_t)pb[NAX_PB_LPF + 1];
    const int32_t a0 = pb[NAX_PB_LPF + 2]; /* u16 */
    const int32_t b0 = (int16_t)pb[NAX_PB_LPF + 3];
    for (uint32_t i = 0; i < N; ++i)
      yn1 = s[i] = clamp_s16((a0 * (int32_t)s[i] + b0 * (int32_t)yn1) >> 15);
    pb[NAX_PB_LPF + 1] = (uint16_t)yn1;
  }

  const uint32_t mc = mixer_control(pb[NAX_PB_MIXER_CONTROL]);
  uint16_t* mix = &pb[NAX_PB_MIXER];
  uint16_t* dpop = &pb[NAX_PB_DPOP];
  /* bus, PB mixer pair, dpop word, on bit, ramp bit (Dolphin's order) */
  static const struct
  {
    uint8_t bus, pair, dpop;
    uint32_t on, ramp;
  } route[9] = {
      {BUS_MAIN_L, 0, 0, MIX_MAIN_L, MIX_MAIN_L_RAMP}, {BUS_MAIN_R, 1, 3, MIX_MAIN_R, MIX_MAIN_R_RAMP},
      {BUS_MAIN_S, 7, 6, MIX_MAIN_S, MIX_MAIN_S_RAMP}, {BUS_AUXA_L, 2, 1, MIX_AUXA_L, MIX_AUXA_L_RAMP},
      {BUS_AUXA_R, 3, 4, MIX_AUXA_R, MIX_AUXA_R_RAMP}, {BUS_AUXA_S, 8, 7, MIX_AUXA_S, MIX_AUXA_S_RAMP},
      {BUS_AUXB_L, 4, 2, MIX_AUXB_L, MIX_AUXB_L_RAMP}, {BUS_AUXB_R, 5, 5, MIX_AUXB_R, MIX_AUXB_R_RAMP},
      {BUS_AUXB_S, 6, 8, MIX_AUXB_S, MIX_AUXB_S_RAMP},
  };
  for (int r = 0; r < 9; ++r)
  {
    if (mc & route[r].on)
      mix_add(m->buf[route[r].bus] + ofs, s, N, &mix[2 * route[r].pair], &dpop[route[r].dpop], (mc & route[r].ramp) != 0,
              m->gain);
  }
  /* the initial time delay (pb ITD) is not implemented, as in Dolphin */
}

/* ---- the command list ------------------------------------------------------------------------------------------ */

static void setup_processing(nax_mixer* m, uint32_t init_addr)
{
  uint8_t* p = map(m, init_addr, 3 * BUS_COUNT * 2);
  if (!p)
    return;
  for (int i = 0; i < BUS_COUNT; ++i)
  {
    const int32_t value = (int32_t)(((uint32_t)ld16(m, p + 6 * i) << 16) | ld16(m, p + 6 * i + 2));
    const int16_t delta = (int16_t)ld16(m, p + 6 * i + 4);
    if (value == 0)
      memset(m->buf[i], 0, sizeof(m->buf[i]));
    else
      for (int j = 0; j < NAX_FRAME_SAMPLES; ++j)
        m->buf[i][j] = value + j * delta;
  }
}

static void download_and_mix(nax_mixer* m, uint32_t addr, uint16_t vol_main, uint16_t vol_auxa, uint16_t vol_auxb)
{
  const uint16_t volumes[3] = {vol_main, vol_auxa, vol_auxb};
  uint8_t* p = map(m, addr, 3 * NAX_FRAME_SAMPLES * 4);
  if (!p)
    return;
  /* as Dolphin: the same three buses' worth of input for each of main, aux A, aux B */
  for (int i = 0; i < 3; ++i)
  {
    const uint8_t* q = p;
    for (int j = 0; j < 3; ++j)
      for (int k = 0; k < NAX_FRAME_SAMPLES; ++k, q += 4)
      {
        int64_t s = ld32(m, q);
        s *= volumes[i];
        m->buf[3 * i + j][k] += (int32_t)(s >> 15);
      }
  }
}

static void process_pb_list(nax_mixer* m, uint32_t pb_addr)
{
  uint16_t pb[NAX_PB_WORDS];
  while (pb_addr)
  {
    uint8_t* p = map(m, pb_addr, NAX_PB_WORDS * 2);
    if (!p)
      return;
    for (int i = 0; i < NAX_PB_WORDS; ++i)
      pb[i] = ld16(m, p + 2 * i);
    m->stats.voices++;

    /* the per-millisecond updates (PBUpdates): pairs (word offset, value) at data hi/lo */
    uint16_t upd[64];
    uint32_t nupd = 0;
    for (int i = 0; i < 5; ++i)
      nupd += pb[NAX_PB_UPDATES + i];
    if (nupd)
    {
      if (nupd > 32)
        nupd = 32;
      uint8_t* u = map(m, HILO(pb, NAX_PB_UPDATES + 5), 32 * 4);
      if (u)
        for (uint32_t i = 0; i < 2 * nupd; ++i)
          upd[i] = ld16(m, u + 2 * i);
      else
        nupd = 0;
    }
    if (m->cfg.pb_hook)
      m->cfg.pb_hook(m->cfg.hook_user, pb_addr, pb, 0);
    m->gain = m->cfg.voice_gain ? m->cfg.voice_gain(m->cfg.gain_user, pb_addr, pb) : 32768;
    m->gain = m->gain < 0 ? 0 : m->gain > 32768 ? 32768 : m->gain;

    uint32_t start = 0;
    for (int ms = 0; ms < 5; ++ms)
    {
      const uint16_t n = pb[NAX_PB_UPDATES + ms];
      for (uint32_t i = start; i < start + n && i < nupd; ++i)
        if (upd[2 * i] < NAX_PB_WORDS)
          pb[upd[2 * i]] = upd[2 * i + 1];
      start += n;
      process_voice(m, pb, (uint32_t)ms * 32);
    }

    for (int i = 0; i < NAX_PB_WORDS; ++i)
      st16(m, p + 2 * i, pb[i]);
    if (m->cfg.pb_hook)
      m->cfg.pb_hook(m->cfg.hook_user, pb_addr, pb, 1);
    pb_addr = HILO(pb, NAX_PB_NEXT_HI);
  }
}

static void mix_aux(nax_mixer* m, int aux, uint32_t write_addr, uint32_t read_addr)
{
  const int b0 = aux == 0 ? BUS_AUXA_L : BUS_AUXB_L;
  if (write_addr)
    for (int i = 0; i < 3; ++i, write_addr += NAX_FRAME_SAMPLES * 4)
      upload(m, write_addr, m->buf[b0 + i], NAX_FRAME_SAMPLES);
  uint8_t* p = map(m, read_addr, 3 * NAX_FRAME_SAMPLES * 4);
  if (!p)
    return;
  for (int i = 0; i < 3; ++i)
    for (int k = 0; k < NAX_FRAME_SAMPLES; ++k, p += 4)
      m->buf[BUS_MAIN_L + i][k] += ld32(m, p);
}

static void upload_lrs(nax_mixer* m, uint32_t dst)
{
  for (int i = 0; i < 3; ++i, dst += NAX_FRAME_SAMPLES * 4)
    upload(m, dst, m->buf[BUS_MAIN_L + i], NAX_FRAME_SAMPLES);
}

static void set_main_lr(nax_mixer* m, uint32_t src, int opposite)
{
  uint8_t* p = map(m, src, NAX_FRAME_SAMPLES * 4);
  if (!p)
    return;
  for (int i = 0; i < NAX_FRAME_SAMPLES; ++i)
  {
    const int32_t s = ld32(m, p + 4 * i);
    m->buf[BUS_MAIN_L][i] = opposite ? -s : s;
    m->buf[BUS_MAIN_R][i] = s;
    m->buf[BUS_MAIN_S][i] = 0;
  }
}

static void run_compressor(nax_mixer* m, uint16_t threshold, uint16_t release_frames, uint32_t table)
{
  enum { MILLIS = 5, FRAME_BYTES = 32 * MILLIS * 2, ATTACK_ENTRIES = 11 };
  int triggered = 0;
  for (int i = 0; i < 32 * MILLIS; ++i)
  {
    if (abs(m->buf[BUS_MAIN_L][i]) > (int)threshold || abs(m->buf[BUS_MAIN_R][i]) > (int)threshold)
    {
      triggered = 1;
      break;
    }
  }
  uint32_t offset;
  if (triggered)
  {
    offset = (uint32_t)m->compressor_pos * FRAME_BYTES;
    m->compressor_pos = release_frames;
  }
  else if (m->compressor_pos)
  {
    --m->compressor_pos;
    offset = (uint32_t)(ATTACK_ENTRIES + m->compressor_pos) * FRAME_BYTES;
  }
  else
  {
    return;
  }
  uint8_t* p = map(m, table + offset, 32 * MILLIS * 2);
  if (!p)
    return;
  m->stats.compressor_frames++;
  for (int i = 0; i < 32 * MILLIS; ++i)
  {
    const uint16_t coef = ld16(m, p + 2 * i);
    m->buf[BUS_MAIN_L][i] = (int32_t)(((int64_t)m->buf[BUS_MAIN_L][i] * coef) >> 15);
    m->buf[BUS_MAIN_R][i] = (int32_t)(((int64_t)m->buf[BUS_MAIN_R][i] * coef) >> 15);
  }
}

static void output_samples(nax_mixer* m, uint32_t lr_addr, uint32_t surround_addr)
{
  upload(m, surround_addr, m->buf[BUS_MAIN_S], NAX_FRAME_SAMPLES);
  for (int i = 0; i < NAX_FRAME_SAMPLES; ++i)
  {
    m->out[2 * i + 0] = clamp_s16(m->buf[BUS_MAIN_L][i]);
    m->out[2 * i + 1] = clamp_s16(m->buf[BUS_MAIN_R][i]);
  }
  /* guest layout: right then left, 16-bit words (big-endian in the console's layout) */
  uint8_t* p = map(m, lr_addr, NAX_FRAME_SAMPLES * 4);
  if (!p)
    return;
  for (int i = 0; i < NAX_FRAME_SAMPLES; ++i)
  {
    st16(m, p + 4 * i, (uint16_t)m->out[2 * i + 1]);
    st16(m, p + 4 * i + 2, (uint16_t)m->out[2 * i + 0]);
  }
}

static void mix_auxb_lr(nax_mixer* m, uint32_t ul, uint32_t dl)
{
  upload(m, ul, m->buf[BUS_AUXB_L], NAX_FRAME_SAMPLES);
  upload(m, ul + NAX_FRAME_SAMPLES * 4, m->buf[BUS_AUXB_R], NAX_FRAME_SAMPLES);
  uint8_t* p = map(m, dl, 2 * NAX_FRAME_SAMPLES * 4);
  if (!p)
    return;
  for (int c = 0; c < 2; ++c)
    for (int i = 0; i < NAX_FRAME_SAMPLES; ++i, p += 4)
    {
      const int32_t s = ld32(m, p);
      m->buf[BUS_AUXB_L + c][i] = s;
      m->buf[BUS_MAIN_L + c][i] += s;
    }
}

static void send_aux_and_mix(nax_mixer* m, uint32_t auxa_up, uint32_t auxb_s_up, const uint32_t dl[4])
{
  for (int i = 0; i < 3; ++i)
    upload(m, auxa_up + (uint32_t)i * NAX_FRAME_SAMPLES * 4, m->buf[BUS_AUXA_L + i], NAX_FRAME_SAMPLES);
  upload(m, auxb_s_up, m->buf[BUS_AUXB_S], NAX_FRAME_SAMPLES);
  static const int bus[4] = {BUS_MAIN_L, BUS_MAIN_R, BUS_AUXB_L, BUS_AUXB_R};
  for (int i = 0; i < 4; ++i)
  {
    uint8_t* p = map(m, dl[i], NAX_FRAME_SAMPLES * 4);
    if (!p)
      continue;
    for (int j = 0; j < NAX_FRAME_SAMPLES; ++j)
      m->buf[bus[i]][j] += ld32(m, p + 4 * j);
  }
}

static int copy_list(nax_mixer* m, uint32_t addr, uint16_t size)
{
  if (size >= 512)
    return 0;
  uint8_t* p = map(m, addr, (uint32_t)size * 2);
  if (!p)
    return 0;
  for (uint16_t i = 0; i < size; ++i)
    m->cmdlist[i] = ld16(m, p + 2 * i);
  return 1;
}

static void handle_list(nax_mixer* m)
{
  uint32_t pb_addr = 0;
  uint32_t idx = 0;
  const uint16_t* c = m->cmdlist;
#define NEXT() (idx < 512 ? c[idx++] : (idx++, 0))
#define ADDR() (idx += 2, ((uint32_t)(idx - 2 < 512 ? c[idx - 2] : 0) << 16) | (idx - 1 < 512 ? c[idx - 1] : 0))
  m->stats.lists++;
  for (;;)
  {
    if (idx >= 512)
      return;
    const uint16_t cmd = NEXT();
    switch (cmd)
    {
    case 0x00: setup_processing(m, ADDR()); break;
    case 0x01:
    {
      const uint32_t a = ADDR();
      const uint16_t v0 = NEXT(), v1 = NEXT(), v2 = NEXT();
      download_and_mix(m, a, v0, v1, v2);
      break;
    }
    case 0x02: pb_addr = ADDR(); break;
    case 0x03: process_pb_list(m, pb_addr); break;
    case 0x04:
    case 0x05:
    {
      const uint32_t w = ADDR();
      const uint32_t r = ADDR();
      mix_aux(m, cmd - 0x04, w, r);
      break;
    }
    case 0x06: upload_lrs(m, ADDR()); break;
    case 0x07: set_main_lr(m, ADDR(), 0); break;
    case 0x08: idx += 10; break;
    case 0x09: mix_aux(m, 1, 0, ADDR()); break;
    case 0x0A:
    case 0x0B:
    case 0x0C: break;
    case 0x0D:
    {
      const uint32_t a = ADDR();
      const uint16_t size = NEXT();
      if (!copy_list(m, a, size))
        return;
      idx = 0;
      break;
    }
    case 0x0E:
    {
      const uint32_t surround = ADDR();
      const uint32_t lr = ADDR();
      output_samples(m, lr, surround);
      break;
    }
    case 0x0F: return;
    case 0x10:
    {
      const uint32_t ul = ADDR();
      const uint32_t dl = ADDR();
      mix_auxb_lr(m, ul, dl);
      break;
    }
    case 0x11: set_main_lr(m, ADDR(), 1); break;
    case 0x12:
    {
      const uint16_t threshold = NEXT();
      const uint16_t frames = NEXT();
      run_compressor(m, threshold, frames, ADDR());
      break;
    }
    case 0x13:
    {
      const uint32_t up_a = ADDR();
      const uint32_t up_bs = ADDR();
      uint32_t dl[4];
      for (int i = 0; i < 4; ++i)
        dl[i] = ADDR();
      send_aux_and_mix(m, up_a, up_bs, dl);
      break;
    }
    default: m->stats.unknown_commands++; return;
    }
  }
#undef NEXT
#undef ADDR
}

/* ---- the interface --------------------------------------------------------------------------------------------- */

nax_mixer* nax_create(const nax_config* config)
{
  if (!config || !config->aram || !config->aram_size || (config->aram_size & (config->aram_size - 1)))
    return NULL;
  nax_mixer* m = (nax_mixer*)calloc(1, sizeof(nax_mixer));
  if (!m)
    return NULL;
  m->cfg = *config;
  m->aram_mask = config->aram_size - 1;
  if (!config->no_polyphase)
  {
    if (config->polyphase)
      memcpy(m->poly, config->polyphase, sizeof(m->poly));
    else
      nax_polyphase_table(m->poly);
    m->have_poly = 1;
  }
  nax_reset(m);
  return m;
}

void nax_destroy(nax_mixer* m)
{
  free(m);
}

void nax_reset(nax_mixer* m)
{
  memset(m->buf, 0, sizeof(m->buf));
  memset(m->out, 0, sizeof(m->out));
  m->cmdlist_size = 0;
  m->mail_state = MAIL_STATE_SIZE;
  m->compressor_pos = 0;
}

int nax_mail(nax_mixer* m, uint32_t mail)
{
  switch (m->mail_state)
  {
  case MAIL_STATE_SIZE:
    if ((mail & 0xFFFF0000u) == 0xBABE0000u)
    {
      m->cmdlist_size = (uint16_t)mail;
      m->mail_state = MAIL_STATE_ADDRESS;
    }
    return 0;
  case MAIL_STATE_ADDRESS:
    nax_run_list(m, mail, m->cmdlist_size);
    m->cmdlist_size = 0;
    m->mail_state = MAIL_STATE_NEXT_TASK;
    return 1;
  default:
    /* the task mails (resume, continue, new ucode, reset): back to waiting for a list */
    m->mail_state = MAIL_STATE_SIZE;
    return 0;
  }
}

void nax_run_list(nax_mixer* m, uint32_t addr, uint16_t words)
{
  if (!copy_list(m, addr, words))
    return;
  handle_list(m);
}

void nax_run_words(nax_mixer* m, const uint16_t* words, size_t count)
{
  if (count > 512)
    count = 512;
  memcpy(m->cmdlist, words, count * 2);
  if (count < 512)
    memset(m->cmdlist + count, 0, (512 - count) * 2);
  handle_list(m);
}

const int16_t* nax_output(const nax_mixer* m)
{
  return m->out;
}

const nax_stats* nax_get_stats(const nax_mixer* m)
{
  return &m->stats;
}

const int32_t* nax_bus_samples(const nax_mixer* m, int bus)
{
  return bus >= 0 && bus < BUS_COUNT ? m->buf[bus] : NULL;
}
