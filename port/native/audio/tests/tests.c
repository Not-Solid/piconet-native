/* nax_tests: the mixer's arithmetic on small cases whose answers are known by hand, the ADX coefficients, the
 * effects' bookkeeping. The voice-by-voice proof against Dolphin is the replay's --check over a recording. */
#include <stdio.h>
#include <string.h>

#include "nax/adx.h"
#include "nax/fx.h"
#include "nax/nax.h"

static int failures;
#define CHECK(c)                                          \
  do                                                      \
  {                                                       \
    if (!(c))                                             \
    {                                                     \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
      failures++;                                         \
    }                                                     \
  } while (0)

static uint8_t ram[0x10000];
static uint8_t aram[0x10000];

static uint8_t* map(void* user, uint32_t addr, uint32_t size)
{
  (void)user;
  addr &= 0xFFFF;
  return addr + size <= sizeof(ram) ? ram + addr : NULL;
}

static void w16(uint32_t a, uint16_t v)
{
  ram[a & 0xFFFF] = (uint8_t)(v >> 8);
  ram[(a + 1) & 0xFFFF] = (uint8_t)v;
}

static uint16_t r16(uint32_t a)
{
  return (uint16_t)((ram[a & 0xFFFF] << 8) | ram[(a + 1) & 0xFFFF]);
}

/* A PCM16 voice at ratio 1.0 (no conversion), volume 0x8000 (unity), to main left only. */
static nax_mixer* pcm16_voice(uint32_t pb, uint16_t end_offset)
{
  uint16_t w[NAX_PB_WORDS];
  memset(w, 0, sizeof(w));
  w[NAX_PB_SRC_TYPE] = 2;
  w[NAX_PB_MIXER_CONTROL] = 0x0001;
  w[NAX_PB_RUNNING] = 1;
  w[NAX_PB_MIXER] = 0x8000;
  w[NAX_PB_VE] = 0x7FFF;
  w[NAX_PB_FORMAT] = 0x0A;
  w[NAX_PB_LOOP_HI + 1] = 0x800;
  w[NAX_PB_END_HI + 1] = (uint16_t)(0x800 + end_offset);
  w[NAX_PB_CUR_HI + 1] = 0x800;
  w[NAX_PB_ADPCM + 16] = 0x0800; /* gain 1.0 */
  w[NAX_PB_SRC] = 1;             /* ratio 1.0 */
  for (int i = 0; i < NAX_PB_WORDS; ++i)
    w16(pb + 2 * i, w[i]);
  nax_config c;
  memset(&c, 0, sizeof(c));
  c.bus.map = map;
  c.aram = aram;
  c.aram_size = sizeof(aram);
  return nax_create(&c);
}

static void test_pcm16_unity(void)
{
  memset(ram, 0, sizeof(ram));
  memset(aram, 0, sizeof(aram));
  for (int i = 0; i < 400; ++i)
  {
    const int16_t s = (int16_t)(i * 37 - 5000);
    aram[0x1000 + 2 * i] = (uint8_t)((uint16_t)s >> 8);
    aram[0x1000 + 2 * i + 1] = (uint8_t)s;
  }
  const uint32_t pb = 0x100;
  nax_mixer* m = pcm16_voice(pb, 399);
  const uint16_t list[] = {0x02, 0, pb, 0x03, 0x0E, 0, 0x2000, 0, 0x3000, 0x0F};
  nax_run_words(m, list, sizeof(list) / 2);
  const int16_t* out = nax_output(m);
  int same = 0;
  for (int i = 0; i < 160; ++i)
  {
    const int16_t in = (int16_t)(i * 37 - 5000);
    const int16_t env = (int16_t)(((int32_t)in * 0x7FFF) >> 15); /* the envelope 0x7FFF is one step under unity */
    same += out[2 * i] == env && out[2 * i + 1] == 0;
  }
  CHECK(same == 160);
  const uint32_t cur = ((uint32_t)r16(pb + 2 * NAX_PB_CUR_HI) << 16) | r16(pb + 2 * NAX_PB_CUR_HI + 2);
  CHECK(cur == 0x800 + 160);
  /* the guest's output buffer: right then left, big-endian */
  CHECK((int16_t)r16(0x3000 + 2) == out[0] && (int16_t)r16(0x3000) == out[1]);
  nax_destroy(m);
}

/* A one-shot voice that ends: running drops to 0 and the rest of its millisecond is silence. */
static void test_end_stops(void)
{
  memset(ram, 0, sizeof(ram));
  memset(aram, 0x11, sizeof(aram));
  const uint32_t pb = 0x100;
  nax_mixer* m = pcm16_voice(pb, 9);
  const uint16_t list[] = {0x02, 0, pb, 0x03, 0x0E, 0, 0x2000, 0, 0x3000, 0x0F};
  nax_run_words(m, list, sizeof(list) / 2);
  const int16_t* out = nax_output(m);
  CHECK(out[2 * 9] != 0 && out[2 * 10] == 0 && out[2 * 40] == 0);
  CHECK(r16(pb + 2 * NAX_PB_RUNNING) == 0);
  nax_destroy(m);
}

/* The mailbox: a list arrives as 0xBABE0000 | size, then its address. */
static void test_mail(void)
{
  memset(ram, 0, sizeof(ram));
  memset(aram, 0, sizeof(aram));
  const uint32_t pb = 0x100;
  nax_mixer* m = pcm16_voice(pb, 399);
  const uint16_t list[] = {0x02, 0, pb, 0x03, 0x0E, 0, 0x2000, 0, 0x3000, 0x0F};
  for (unsigned i = 0; i < sizeof(list) / 2; ++i)
    w16(0x4000 + 2 * i, list[i]);
  CHECK(nax_mail(m, 0xBABE0000u | (uint32_t)(sizeof(list) / 2)) == 0);
  CHECK(nax_mail(m, 0x4000) == 1);
  CHECK(nax_get_stats(m)->lists == 1);
  nax_mail(m, 0xCDD10003u);
  CHECK(nax_mail(m, 0xBABE0000u | (uint32_t)(sizeof(list) / 2)) == 0 && nax_mail(m, 0x4000) == 1);
  CHECK(nax_get_stats(m)->lists == 2);
  nax_destroy(m);
}

static void w32(uint32_t a, int32_t v)
{
  w16(a, (uint16_t)((uint32_t)v >> 16));
  w16(a + 2, (uint16_t)v);
}

/* The surround modes' commands, no voices: the game's mode 1 starts a frame with SET_OPPOSITE_LR from the previous
 * frame's surround (L = -S, R = S); mode 2 (Dolby Pro Logic II) mixes aux B back with MIX_AUXB_LR (0x10) or
 * SEND_AUX_AND_MIX (0x13). Expected values from Dolphin's AXUCode::SetOppositeLR, MixAUXBLR and SendAUXAndMix. */
static int32_t sv(int i)
{
  return i * 100 - 3000;
}

static const int16_t* run_surround(const uint16_t* list, size_t words)
{
  memset(ram, 0, sizeof(ram));
  memset(aram, 0, sizeof(aram));
  for (int i = 0; i < 160; ++i)
    w32(0x5000 + 4 * i, sv(i));
  static nax_mixer* m;
  if (m)
    nax_destroy(m);
  m = pcm16_voice(0x100, 0);
  nax_run_words(m, list, words);
  return nax_output(m);
}

static void test_surround_commands(void)
{
  const uint16_t opposite[] = {0x11, 0, 0x5000, 0x0E, 0, 0x2000, 0, 0x3000, 0x0F};
  const int16_t* out = run_surround(opposite, sizeof(opposite) / 2);
  int same = 0;
  for (int i = 0; i < 160; ++i)
    same += out[2 * i] == -sv(i) && out[2 * i + 1] == sv(i);
  CHECK(same == 160);
  CHECK(r16(0x2000 + 4 * 7) == 0 && r16(0x2000 + 4 * 7 + 2) == 0); /* surround cleared, uploaded as zeros */

  /* SET_LR then MIX_AUXB_LR from the same buffer: its download is L then R (the next 160 words, zeros here), so main L
   * doubles and R stays; the empty aux B uploaded */
  const uint16_t auxb_lr[] = {0x07, 0, 0x5000, 0x10, 0, 0x6000, 0, 0x5000, 0x0E, 0, 0x2000, 0, 0x3000, 0x0F};
  ram[0x6000 + 9] = 0x55;
  out = run_surround(auxb_lr, sizeof(auxb_lr) / 2);
  same = 0;
  for (int i = 0; i < 160; ++i)
    same += out[2 * i] == 2 * sv(i) && out[2 * i + 1] == sv(i);
  CHECK(same == 160);
  CHECK(ram[0x6000 + 9] == 0);

  /* SET_LR then SEND_AUX_AND_MIX with all four downloads from the buffer: main L and R doubled */
  const uint16_t send[] = {0x07, 0,      0x5000, 0x13,   0, 0x6000, 0, 0x6800, 0, 0x5000, 0, 0x5000,
                           0,    0x5000, 0,      0x5000, 0x0E, 0, 0x2000, 0, 0x3000, 0x0F};
  out = run_surround(send, sizeof(send) / 2);
  same = 0;
  for (int i = 0; i < 160; ++i)
    same += out[2 * i] == 2 * sv(i) && out[2 * i + 1] == 2 * sv(i);
  CHECK(same == 160);
}

static void test_adx_coefficients(void)
{
  int16_t c0, c1;
  nax_adx_coefficients(500, 44100, &c0, &c1);
  printf("adx coefficients, 500 Hz at 44100 Hz: %d %d\n", c0, c1);
  /* the values with which the decoder reproduces the game's samples (the replay's stream scan, 78 of 78) */
  CHECK(c0 == 7334 && c1 == -3283);
}

static void test_delay(void)
{
  nax_delay d;
  nax_delay_params p = {{2, 2, 2}, {64, 64, 64}, {128, 128, 128}};
  CHECK(nax_delay_init(&d, &p));
  int32_t l[160], r[160], s[160];
  const int32_t expect[6] = {0, 0, 1000, 0, 500, 0};
  for (int f = 0; f < 6; ++f)
  {
    for (int i = 0; i < 160; ++i)
      l[i] = r[i] = s[i] = f == 0 ? 1000 : 0;
    nax_delay_process(&d, l, r, s);
    CHECK(l[0] == expect[f] && s[159] == expect[f]);
  }
  nax_delay_free(&d);
}

int main(void)
{
  int16_t t[0x800];
  nax_polyphase_table(t);
  CHECK(t[0x600] == 0 && t[0x3b] == 0x0065);
  test_pcm16_unity();
  test_end_stops();
  test_mail();
  test_surround_commands();
  test_adx_coefficients();
  test_delay();
  printf(failures ? "nax_tests: %d FAILED\n" : "nax_tests: all passed\n", failures);
  return failures != 0;
}
