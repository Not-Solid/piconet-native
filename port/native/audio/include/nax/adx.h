/* CRI ADX (the game's music and long sounds, files/snd/adx_bgm and char_bgm): the header and the 4-bit ADPCM, decoded
 * as the game's own CRI library decodes it (the decomp's fn_8004F55C, ADXPD's block decoder, and fn_80046D94,
 * ADX_GetCoefficient), so the samples are the ones the game writes into its ARAM rings. Encrypted files (header
 * flag 8) take the key's three words; F-Zero GX's files are not encrypted. */
#ifndef NAX_ADX_H
#define NAX_ADX_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nax_adx
{
  const uint8_t* data; /* the whole file, the caller's */
  size_t size;
  uint32_t data_offset;  /* the first block */
  uint8_t encoding;      /* 3: ADX with the cutoff's coefficients (the only one decoded here) */
  uint8_t block_size;    /* 18 */
  uint8_t bits;          /* 4 */
  uint8_t channels;
  uint32_t rate;
  uint32_t samples;      /* per channel */
  uint16_t cutoff;
  uint8_t version, flags;
  int loop;              /* the file loops */
  uint32_t loop_start, loop_end; /* samples */
  int16_t coef[2];
  /* encryption (flags 8): the key's state, multiplier, increment */
  int16_t key_state, key_mul, key_inc;
} nax_adx;

/* Parses the header; 0 when it is not an ADX the decoder knows. */
int nax_adx_open(nax_adx* a, const uint8_t* data, size_t size);
/* The prediction coefficients for a cutoff and rate, as CRI computes them (single-precision steps). */
void nax_adx_coefficients(int cutoff, int rate, int16_t* c0, int16_t* c1);

/* A channel's decoder: its history and the block it is at. */
typedef struct nax_adx_channel
{
  int32_t prev, older;   /* CRI's delay[0], delay[1] */
  int16_t key_state;
} nax_adx_channel;

/* Decodes the frame (32 samples) `block` of `channel` into out[32], advancing the channel's history. Returns 32, or 0
 * at the end marker or past the data. Blocks are decoded in order; a loop continues the history (as CRI does: the
 * stream reads on from the loop's first block with the delay it has). */
int nax_adx_decode_block(const nax_adx* a, nax_adx_channel* ch, int channel, uint32_t block, int16_t out[32]);

/* Decodes `count` samples of every channel from the start, following the loop: out[c] receives channel c's samples
 * (count each). For the replay and the tests; the game streams the same sequence. Returns the samples written. */
size_t nax_adx_decode(const nax_adx* a, int16_t* const* out, size_t count);

#ifdef __cplusplus
}
#endif

#endif
