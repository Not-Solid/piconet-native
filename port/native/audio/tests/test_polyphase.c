/* test_polyphase [dsp_coef.bin]: the built table against Dolphin's free dsp_coef.bin (big-endian words), when given. */
#include <stdio.h>
#include "nax/nax.h"
int main(int argc, char** argv)
{
  int16_t t[0x800];
  nax_polyphase_table(t);
  if (argc < 2) { printf("polyphase: built (no file to compare)\n"); return 0; }
  FILE* f = fopen(argv[1], "rb");
  unsigned char b[0x1000];
  if (!f || fread(b, 1, sizeof b, f) != sizeof b) { printf("cannot read %s\n", argv[1]); return 2; }
  fclose(f);
  int diff = 0, maxd = 0;
  for (int i = 0; i < 0x800; ++i) {
    int16_t v = (int16_t)((b[2 * i] << 8) | b[2 * i + 1]);
    if (v != t[i]) { if (diff < 8) printf("  word %03x: file %d built %d\n", i, v, t[i]); diff++; int d = v - t[i]; if (d < 0) d = -d; if (d > maxd) maxd = d; }
  }
  printf("polyphase: %d of 2048 words differ (largest %d)\n", diff, maxd);
  return diff != 0;
}
