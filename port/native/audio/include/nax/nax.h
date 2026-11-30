/* nax: the native AX mixer (port/native/audio). The DSP's half of the game's sound: it takes the command lists the
 * game's AX library sends (mail 0xBABE0000|size, then the list's address), reads the voices' parameter blocks (PBs)
 * from main memory, decodes their samples from ARAM (4-bit ADPCM, PCM8, PCM16), resamples, applies the volume
 * envelope, the low-pass filter and the mixer volumes with their ramps, mixes into the main, aux A and aux B buses
 * (left, right, surround), hands the aux buses to the CPU and takes them back, runs the compressor, and writes the
 * 5 ms frame of 32 kHz stereo where the game asks for it. It writes every PB back, as the DSP does: the game reads
 * a voice's state from there (AXRNA's stream position, the voice's running flag).
 *
 * It is a high-level mixer at the command level, the behaviour of Dolphin's DSP HLE for the AX ucode F-Zero GX
 * loads (CRC 0x07F88145: the PB with the low-pass filter, the newer mixer-control bits), not a DSP emulator.
 *
 * Memory is the caller's: a map from guest addresses to host bytes (the recomp's RAM, a recorded stream's, or the
 * native program's), and ARAM as bytes in the console's order (16-bit samples big-endian, as the disc has them). */
#ifndef NAX_H
#define NAX_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum
{
  NAX_FRAME_SAMPLES = 160, /* one command list: 5 ms at 32 kHz */
  NAX_RATE = 32000,
  NAX_PB_WORDS = 122, /* the AXPB of this ucode, in 16-bit words */
};

/* The parameter block, word for word (Dolphin's AXPB for ucodes with the low-pass filter). Index constants for the
 * fields the tools name. */
enum
{
  NAX_PB_NEXT_HI = 0,
  NAX_PB_SRC_TYPE = 4,
  NAX_PB_COEF_SELECT = 5,
  NAX_PB_MIXER_CONTROL = 6,
  NAX_PB_RUNNING = 7,
  NAX_PB_IS_STREAM = 8,
  NAX_PB_MIXER = 9,          /* 9 (volume, delta) pairs: main L, R, aux A L, R, aux B L, R, aux B S, main S, aux A S */
  NAX_PB_ITD = 27,           /* 7 words */
  NAX_PB_UPDATES = 34,       /* num_updates[5], data hi, lo */
  NAX_PB_DPOP = 41,          /* 9 words */
  NAX_PB_VE = 50,            /* cur_volume, cur_volume_delta */
  NAX_PB_LOOPING = 55,
  NAX_PB_FORMAT = 56,
  NAX_PB_LOOP_HI = 57,
  NAX_PB_END_HI = 59,
  NAX_PB_CUR_HI = 61,
  NAX_PB_ADPCM = 63,         /* coefs[16], gain, pred_scale, yn1, yn2 */
  NAX_PB_PRED_SCALE = 80,
  NAX_PB_YN1 = 81,
  NAX_PB_YN2 = 82,
  NAX_PB_SRC = 83,           /* ratio hi, lo, cur_addr_frac, last_samples[4] */
  NAX_PB_ADPCM_LOOP = 90,    /* pred_scale, yn1, yn2 */
  NAX_PB_LPF = 93,           /* on, yn1, a0, b0 */
  NAX_PB_LOOP_COUNTER = 97,
};

/* Main memory as the mixer sees it. map() returns a host pointer to `size` bytes at guest address `addr`, or NULL
 * when the range is not memory (the command is then skipped and counted). host_order 0: 16- and 32-bit words in
 * that memory are big-endian, the console's layout (the recomp's RAM, a recording); 1: they are in the host's order
 * (a native program's own structs). */
typedef struct nax_bus
{
  void* user;
  uint8_t* (*map)(void* user, uint32_t addr, uint32_t size);
  int host_order;
} nax_bus;

/* Called around each PB the list processes: before (as read, after the per-ms updates are known) and after (as
 * written back). For logs and checks; NULL for none. */
typedef void (*nax_pb_hook)(void* user, uint32_t pb_addr, const uint16_t pb[NAX_PB_WORDS], int after);

/* How much of a voice is heard, Q15 (32768: all, as the console mixes it; 0: none), asked once for each PB the list
 * visits, after the hook's `before`. It scales only what the voice adds to the buses: the voice runs as ever and the
 * PB written back (its volume ramps, its depop words included) is the same whatever it says. NULL: all heard. */
typedef int32_t (*nax_voice_gain)(void* user, uint32_t pb_addr, const uint16_t pb[NAX_PB_WORDS]);

typedef struct nax_config
{
  nax_bus bus;
  uint8_t* aram;        /* ARAM bytes, console order */
  uint32_t aram_size;   /* a power of two (16 MiB on the GameCube); addresses wrap as the hardware's do */
  /* The polyphase resampler's table (0x800 words, the DSP ROM's): NULL builds the free table Dolphin ships
   * (nax_polyphase_table). F-Zero GX's voices all use the linear resampler; the table is there for any that do not. */
  const int16_t* polyphase;
  int no_polyphase;     /* 1: no table at all; polyphase voices fall back to linear, as Dolphin does without one */
  nax_pb_hook pb_hook;
  void* hook_user;
  nax_voice_gain voice_gain; /* NULL: every voice heard in full */
  void* gain_user;
} nax_config;

typedef struct nax_stats
{
  uint64_t lists;             /* command lists run */
  uint64_t voices;            /* PB visits */
  uint64_t voice_ms_running;  /* 1 ms slices of running voices mixed */
  uint64_t unmapped;          /* accesses to guest memory the bus did not map */
  uint64_t unknown_commands;
  uint64_t compressor_frames; /* frames the compressor changed */
} nax_stats;

typedef struct nax_mixer nax_mixer;

nax_mixer* nax_create(const nax_config* config);
void nax_destroy(nax_mixer* m);
void nax_reset(nax_mixer* m); /* the state after the ucode's start: buffers clear, the mail state waiting */

/* The mailbox: the CPU's mails to the DSP, in order. Returns 1 when the mail completed a command list (it has run). */
int nax_mail(nax_mixer* m, uint32_t mail);
/* A command list in guest memory: `words` 16-bit words at `addr` (what the two mails carry). */
void nax_run_list(nax_mixer* m, uint32_t addr, uint16_t words);
/* A command list given directly (host-order words). */
void nax_run_words(nax_mixer* m, const uint16_t* words, size_t count);

/* The last frame the OUTPUT command produced, host order, interleaved left, right (NAX_FRAME_SAMPLES pairs). */
const int16_t* nax_output(const nax_mixer* m);
const nax_stats* nax_get_stats(const nax_mixer* m);

/* The 9 mixing buses (main L R S, aux A L R S, aux B L R S), NAX_FRAME_SAMPLES each: for tests. */
const int32_t* nax_bus_samples(const nax_mixer* m, int bus);

/* Builds the free polyphase table (Dolphin's Docs/DSP/free_dsp_rom/generate_coefs.py, GBA corrections included):
 * 0x800 words. Returns 0. */
int nax_polyphase_table(int16_t out[0x800]);

#ifdef __cplusplus
}
#endif

#endif
