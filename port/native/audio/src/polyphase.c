/* The polyphase resampler's table: the free replacement Dolphin ships as Data/Sys/GC/dsp_coef.bin, rebuilt from its
 * generator (Docs/DSP/free_dsp_rom/generate_coefs.py, GPL-2.0-or-later): three windowed-sinc filters of 512 taps
 * folded into 128 phases of 4 taps, normalised to the largest phase sum, then the words the GBA ucode needs. Built
 * at start, so no file of the DSP ROM is needed. */
#include "nax/nax.h"

#include <math.h>

static const double PI = 3.14159265358979323846;

/* numpy.i0 is a Chebyshev fit; the series is as exact in double for the arguments used here (up to 9/4 pi). */
static double bessel_i0(double x)
{
  double sum = 1.0, term = 1.0;
  const double q = x * x / 4.0;
  for (int k = 1; k < 200; ++k)
  {
    term *= q / ((double)k * k);
    sum += term;
    if (term < sum * 1e-18)
      break;
  }
  return sum;
}

static double sinc(double x)
{
  if (x == 0.0)
    return 1.0;
  const double y = PI * x;
  return sin(y) / y;
}

static void convert(const double* c, int16_t* out)
{
  /* cw[k] = (c[127-k], c[255-k], c[383-k], c[511-k]); m = max(sum(cw[k])) */
  double m = -1e300;
  for (int k = 0; k < 128; ++k)
  {
    const double s = ((c[127 - k] + c[255 - k]) + c[383 - k]) + c[511 - k];
    if (s > m)
      m = s;
  }
  for (int k = 0; k < 128; ++k)
    for (int j = 0; j < 4; ++j)
      out[4 * k + j] = (int16_t)(uint16_t)((int32_t)nearbyint(c[128 * j + 127 - k] / m * 32767.0) & 0xFFFF);
}

int nax_polyphase_table(int16_t out[0x800])
{
  enum { M = 512 };
  double x[M], c[M];
  const double step = 4.0 / (M - 1);
  const double beta = PI * 9.0 / 4.0;
  const double alpha = (M - 1) / 2.0;
  const double i0b = bessel_i0(beta);
  for (int n = 0; n < M; ++n)
    x[n] = n * step + -2.0;
  for (int f = 0; f < 3; ++f)
  {
    for (int n = 0; n < M; ++n)
    {
      const double hamming = 0.54 - 0.46 * cos(2.0 * PI * n / (M - 1));
      const double r = (n - alpha) / alpha;
      const double kaiser = bessel_i0(beta * sqrt(1.0 - r * r)) / i0b;
      const double scale = f == 0 ? 0.5 : f == 1 ? 0.75 : 1.0;
      c[n] = sinc(x[n] * scale) * (f == 1 ? kaiser : hamming);
    }
    convert(c, out + 512 * f);
  }
  for (int i = 0x600; i < 0x800; ++i)
    out[i] = 0;
  static const uint16_t gba[][2] = {
      {0x03b, 0x0065}, {0x043, 0x0076}, {0x0ca, 0x3461}, {0x0e2, 0x376f}, {0x1b8, 0x007f}, {0x1b8, 0x007f},
      {0x1f8, 0x0009}, {0x1fc, 0x0003}, {0x229, 0x657c}, {0x231, 0x64fc}, {0x259, 0x6143}, {0x285, 0x5aff},
      {0x456, 0x102f}, {0x468, 0xf808}, {0x491, 0x6a0f}, {0x5f1, 0x0200}, {0x5f6, 0x7f65}, {0x65b, 0x0000},
      {0x66b, 0x0000}, {0x66c, 0x06f2}, {0x6fe, 0x0008}, {0x723, 0xffe0}, {0x766, 0x0273},
  };
  for (size_t i = 0; i < sizeof(gba) / sizeof(gba[0]); ++i)
    out[gba[i][0]] = (int16_t)gba[i][1];
  return 0;
}
