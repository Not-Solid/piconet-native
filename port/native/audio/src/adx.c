/* CRI ADX, decoded as the game's CRI library decodes it: fn_8004F55C (ADXPD's block decoder) and fn_80046D94
 * (ADX_GetCoefficient) of the decomp, in their arithmetic. */
#include "nax/adx.h"

#include <math.h>
#include <string.h>

static uint16_t be16(const uint8_t* p)
{
  return (uint16_t)((p[0] << 8) | p[1]);
}

static uint32_t be32(const uint8_t* p)
{
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

/* fn_80046D94: every step in single precision as retail rounds it (the angle's cosine in double, then to float; the
 * square roots through a float). The constants are 2*pi as a float, sqrt(2) and 1. */
void nax_adx_coefficients(int cutoff, int rate, int16_t* c0, int16_t* c1)
{
  volatile float sa, sb, vr;
  const float two_pi = 6.2831854820251465f;
  const float x = two_pi * (float)cutoff;
  const float ang = (float)cos((double)(x / (float)rate));
  sa = (float)sqrt(2.0);
  const float d = sa - ang;
  sb = (float)sqrt(2.0);
  const float e = sb - 1.0f;
  float v = (d + e) * (d - e);
  if (v > 0.0f)
  {
    vr = (float)sqrt((double)v);
    v = vr;
  }
  const float t = (d - v) / e;
  *c0 = (int16_t)(4096.0f * (2.0f * t));
  *c1 = (int16_t)(4096.0f * (-t * t));
}

int nax_adx_open(nax_adx* a, const uint8_t* data, size_t size)
{
  memset(a, 0, sizeof(*a));
  if (size < 0x20 || data[0] != 0x80 || data[1] != 0x00)
    return 0;
  a->data = data;
  a->size = size;
  a->data_offset = (uint32_t)be16(data + 2) + 4;
  a->encoding = data[4];
  a->block_size = data[5];
  a->bits = data[6];
  a->channels = data[7];
  a->rate = be32(data + 8);
  a->samples = be32(data + 12);
  a->cutoff = be16(data + 16);
  a->version = data[18];
  a->flags = data[19];
  if (a->encoding != 3 || a->block_size != 18 || a->bits != 4 || a->channels < 1 || a->channels > 2 || a->rate == 0 ||
      a->data_offset > size)
    return 0;
  const uint32_t lo = a->version == 4 ? 0x24 : 0x18;
  if (a->version >= 3 && a->data_offset >= lo + 0x14 && be32(data + lo) != 0)
  {
    a->loop = 1;
    a->loop_start = be32(data + lo + 4);
    a->loop_end = be32(data + lo + 12);
    if (a->loop_end > a->samples || a->loop_start >= a->loop_end)
      a->loop = 0;
  }
  nax_adx_coefficients(a->cutoff, (int)a->rate, &a->coef[0], &a->coef[1]);
  return 1;
}

static int clamp16(int v)
{
  return v < -32768 ? -32768 : v > 32767 ? 32767 : v;
}

static const int8_t LOW_NIBBLE[16] = {0, 1, 2, 3, 4, 5, 6, 7, -8, -7, -6, -5, -4, -3, -2, -1};

int nax_adx_decode_block(const nax_adx* a, nax_adx_channel* ch, int channel, uint32_t block, int16_t out[32])
{
  const size_t at = a->data_offset + ((size_t)block * a->channels + (size_t)channel) * 18u;
  if (at + 18 > a->size)
    return 0;
  const uint8_t* in = a->data + at;
  const int16_t code = (int16_t)be16(in);
  if (code & 0x8000)
    return 0;
  const int16_t gain = (int16_t)(((code ^ ch->key_state) & 0x1FFF) + 1);
  ch->key_state = (int16_t)(a->key_inc + ch->key_state * a->key_mul);
  ch->key_state &= 0x7FFF;
  int previous = ch->prev, older = ch->older;
  const int c0 = a->coef[0], c1 = a->coef[1];
  for (int i = 0; i < 16; ++i)
  {
    const int packed = (int8_t)in[2 + i];
    int decoded = (packed >> 4) * gain + ((c0 * previous + c1 * older) >> 12);
    decoded = clamp16(decoded);
    out[2 * i] = (int16_t)decoded;
    const int low = LOW_NIBBLE[packed & 15];
    previous = low * gain + ((c0 * decoded + c1 * previous) >> 12);
    previous = clamp16(previous);
    out[2 * i + 1] = (int16_t)previous;
    older = decoded;
  }
  ch->prev = previous;
  ch->older = older;
  return 32;
}

size_t nax_adx_decode(const nax_adx* a, int16_t* const* out, size_t count)
{
  nax_adx_channel ch[2];
  memset(ch, 0, sizeof(ch));
  for (int c = 0; c < a->channels; ++c)
    ch[c].key_state = a->key_state;
  size_t written = 0;
  uint32_t s = 0; /* the next sample of the file */
  int16_t blk[2][32];
  uint32_t have_block = 0xFFFFFFFFu;
  const uint32_t end = a->loop ? a->loop_end : a->samples;
  while (written < count)
  {
    if (s >= end)
    {
      if (!a->loop)
        break;
      s = a->loop_start; /* the history runs on from the last decoded block */
    }
    const uint32_t b = s / 32;
    if (b != have_block)
    {
      for (int c = 0; c < a->channels; ++c)
        if (!nax_adx_decode_block(a, &ch[c], c, b, blk[c]))
          return written;
      have_block = b;
    }
    for (int c = 0; c < a->channels; ++c)
      out[c][written] = blk[c][s % 32];
    ++written;
    ++s;
  }
  return written;
}
