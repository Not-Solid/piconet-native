/* fifo.c: Dolphin's Mixer::MixerFifo in C (nax/fifo.h), from the recomp's core: forks/recompcore
 * Source/Core/AudioCommon/Mixer.cpp (MixerFifo::Mix, Enqueue, Dequeue; Mixer::PushSamples, Mixer::Mix) and Mixer.h
 * (MixerFifo::PushSample, the constants). The same arithmetic in the same order; what the recomp does not need here is
 * left out: the emulation speed's pitch (the recomp runs at speed 1.0), the volume (the DMA mixer's stays 256, unity;
 * the output's gain is the device stream's), the save states.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later (Dolphin's Mixer: GPL-2.0-or-later, Copyright Dolphin Emulator Project) */
#include "nax/fifo.h"

#include <math.h>
#include <string.h>

#define GRANULE_SIZE NAX_FIFO_GRANULE
#define GRANULE_OVERLAP (GRANULE_SIZE / 2)
#define GRANULE_MASK (GRANULE_SIZE - 1)
#define GRANULE_BITS 8u
#define GRANULE_FRAC_BITS (32u - GRANULE_BITS)
#define MAX_GRANULE_QUEUE_SIZE NAX_FIFO_QUEUE
#define GRANULE_QUEUE_MASK (MAX_GRANULE_QUEUE_SIZE - 1)
#define INDEX_HALF 0x80000000u
#define FADE_IN_RC 0.008
#define FADE_OUT_RC 0.064

/* MixerFifo::Enqueue's GRANULE_WINDOW (a DPSS window convolved with a box, normalised so the halves overlap to 1) */
static const float GRANULE_WINDOW[GRANULE_SIZE] = {
    0.0000016272f, 0.0000050749f, 0.0000113187f, 0.0000216492f, 0.0000377350f, 0.0000616906f, 0.0000961509f, 0.0001443499f,
    0.0002102045f, 0.0002984010f, 0.0004144844f, 0.0005649486f, 0.0007573262f, 0.0010002765f, 0.0013036694f, 0.0016786636f,
    0.0021377783f, 0.0026949534f, 0.0033656000f, 0.0041666352f, 0.0051165029f, 0.0062351752f, 0.0075441359f, 0.0090663409f,
    0.0108261579f, 0.0128492811f, 0.0151626215f, 0.0177941726f, 0.0207728499f, 0.0241283062f, 0.0278907219f, 0.0320905724f,
    0.0367583739f, 0.0419244083f, 0.0476184323f, 0.0538693708f, 0.0607049996f, 0.0681516192f, 0.0762337261f, 0.0849736833f,
    0.0943913952f, 0.1045039915f, 0.1153255250f, 0.1268666867f, 0.1391345431f, 0.1521323012f, 0.1658591025f, 0.1803098534f,
    0.1954750915f, 0.2113408944f, 0.2278888303f, 0.2450959552f, 0.2629348550f, 0.2813737361f, 0.3003765625f, 0.3199032396f,
    0.3399098438f, 0.3603488941f, 0.3811696664f, 0.4023185434f, 0.4237393998f, 0.4453740162f, 0.4671625177f, 0.4890438330f,
    0.5109561670f, 0.5328374823f, 0.5546259838f, 0.5762606002f, 0.5976814566f, 0.6188303336f, 0.6396511059f, 0.6600901562f,
    0.6800967604f, 0.6996234375f, 0.7186262639f, 0.7370651450f, 0.7549040448f, 0.7721111697f, 0.7886591056f, 0.8045249085f,
    0.8196901466f, 0.8341408975f, 0.8478676988f, 0.8608654569f, 0.8731333133f, 0.8846744750f, 0.8954960085f, 0.9056086048f,
    0.9150263167f, 0.9237662739f, 0.9318483808f, 0.9392950004f, 0.9461306292f, 0.9523815677f, 0.9580755917f, 0.9632416261f,
    0.9679094276f, 0.9721092781f, 0.9758716938f, 0.9792271501f, 0.9822058274f, 0.9848373785f, 0.9871507189f, 0.9891738421f,
    0.9909336591f, 0.9924558641f, 0.9937648248f, 0.9948834971f, 0.9958333648f, 0.9966344000f, 0.9973050466f, 0.9978622217f,
    0.9983213364f, 0.9986963306f, 0.9989997235f, 0.9992426738f, 0.9994350514f, 0.9995855156f, 0.9997015990f, 0.9997897955f,
    0.9998556501f, 0.9999038491f, 0.9999383094f, 0.9999622650f, 0.9999783508f, 0.9999886813f, 0.9999949251f, 0.9999983728f,
    0.9999983728f, 0.9999949251f, 0.9999886813f, 0.9999783508f, 0.9999622650f, 0.9999383094f, 0.9999038491f, 0.9998556501f,
    0.9997897955f, 0.9997015990f, 0.9995855156f, 0.9994350514f, 0.9992426738f, 0.9989997235f, 0.9986963306f, 0.9983213364f,
    0.9978622217f, 0.9973050466f, 0.9966344000f, 0.9958333648f, 0.9948834971f, 0.9937648248f, 0.9924558641f, 0.9909336591f,
    0.9891738421f, 0.9871507189f, 0.9848373785f, 0.9822058274f, 0.9792271501f, 0.9758716938f, 0.9721092781f, 0.9679094276f,
    0.9632416261f, 0.9580755917f, 0.9523815677f, 0.9461306292f, 0.9392950004f, 0.9318483808f, 0.9237662739f, 0.9150263167f,
    0.9056086048f, 0.8954960085f, 0.8846744750f, 0.8731333133f, 0.8608654569f, 0.8478676988f, 0.8341408975f, 0.8196901466f,
    0.8045249085f, 0.7886591056f, 0.7721111697f, 0.7549040448f, 0.7370651450f, 0.7186262639f, 0.6996234375f, 0.6800967604f,
    0.6600901562f, 0.6396511059f, 0.6188303336f, 0.5976814566f, 0.5762606002f, 0.5546259838f, 0.5328374823f, 0.5109561670f,
    0.4890438330f, 0.4671625177f, 0.4453740162f, 0.4237393998f, 0.4023185434f, 0.3811696664f, 0.3603488941f, 0.3399098438f,
    0.3199032396f, 0.3003765625f, 0.2813737361f, 0.2629348550f, 0.2450959552f, 0.2278888303f, 0.2113408944f, 0.1954750915f,
    0.1803098534f, 0.1658591025f, 0.1521323012f, 0.1391345431f, 0.1268666867f, 0.1153255250f, 0.1045039915f, 0.0943913952f,
    0.0849736833f, 0.0762337261f, 0.0681516192f, 0.0607049996f, 0.0538693708f, 0.0476184323f, 0.0419244083f, 0.0367583739f,
    0.0320905724f, 0.0278907219f, 0.0241283062f, 0.0207728499f, 0.0177941726f, 0.0151626215f, 0.0128492811f, 0.0108261579f,
    0.0090663409f, 0.0075441359f, 0.0062351752f, 0.0051165029f, 0.0041666352f, 0.0033656000f, 0.0026949534f, 0.0021377783f,
    0.0016786636f, 0.0013036694f, 0.0010002765f, 0.0007573262f, 0.0005649486f, 0.0004144844f, 0.0002984010f, 0.0002102045f,
    0.0001443499f, 0.0000961509f, 0.0000616906f, 0.0000377350f, 0.0000216492f, 0.0000113187f, 0.0000050749f, 0.0000016272f,
};

#define LOAD(x) __atomic_load_n(&(x), __ATOMIC_ACQUIRE)
#define LOAD_RELAXED(x) __atomic_load_n(&(x), __ATOMIC_RELAXED)
#define STORE(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELEASE)
#define STORE_RELAXED(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELAXED)
#define COUNT(x) __atomic_add_fetch(&(x), 1u, __ATOMIC_RELAXED)

void nax_fifo_init(nax_fifo *f, double in_rate, double out_rate, unsigned buffer_ms, int fill_gaps)
{
    memset(f, 0, sizeof *f);
    f->in_rate = in_rate, f->out_rate = out_rate, f->buffer_ms = buffer_ms, f->fill_gaps = fill_gaps;
    f->fade_volume = 1.0f;
    f->running = 1;
}

void nax_fifo_set_running(nax_fifo *f, int running) { STORE_RELAXED(f->running, running ? 1 : 0); }

/* MixerFifo::Enqueue: the next buffer, windowed, as a granule at the queue's head */
static void enqueue(nax_fifo *f)
{
    const size_t head = LOAD(f->head);
    /* Check if we run out of space in the circular queue. (rare) */
    const size_t next_head = (head + 1) & GRANULE_QUEUE_MASK;
    if (next_head == LOAD(f->tail)) {
        COUNT(f->counts.drops);
        return;
    }
    const size_t start_index = f->next_index;
    for (size_t i = 0; i < GRANULE_SIZE; ++i) {
        const nax_fifo_pair s = f->next[(i + start_index) & GRANULE_MASK];
        f->queue[head][i].l = s.l * GRANULE_WINDOW[i];
        f->queue[head][i].r = s.r * GRANULE_WINDOW[i];
    }
    STORE(f->head, next_head);
    STORE_RELAXED(f->fading, 0);
    STORE_RELAXED(f->looping, 0);
}

/* Mixer::PushSamples / MixerFifo::PushSample: a granule each half granule (they overlap by half) */
void nax_fifo_push(nax_fifo *f, const int16_t *lr, size_t frames)
{
    for (size_t n = 0; n < frames; n++, lr += 2) {
        f->next[f->next_index].l = (float)lr[0];
        f->next[f->next_index].r = (float)lr[1];
        f->next_index = (f->next_index + 1) & GRANULE_MASK;
        if (f->next_index == 0 || f->next_index == GRANULE_SIZE / 2)
            enqueue(f);
    }
}

/* MixerFifo::Dequeue: the next granule for the pull; 1 when it should fade out (looping again) */
static int dequeue(nax_fifo *f, nax_fifo_pair *granule)
{
    const size_t granule_queue_size = LOAD_RELAXED(f->granule_queue_size);
    const size_t head = LOAD(f->head);
    size_t tail = LOAD(f->tail);
    /* Checks to see if the queue has gotten too long. */
    if (granule_queue_size < ((head - tail) & GRANULE_QUEUE_MASK)) {
        /* Jump the playhead to half the queue size behind the head. */
        const size_t gap = (granule_queue_size >> 1) + 1;
        tail = (head - gap) & GRANULE_QUEUE_MASK;
        COUNT(f->counts.jumps);
    }
    /* Checks to see if the queue is empty. */
    size_t next_tail = (tail + 1) & GRANULE_QUEUE_MASK;
    if (next_tail == head) {
        /* Only fill gaps when running to prevent stutter on pause. */
        if (f->fill_gaps && LOAD_RELAXED(f->running)) {
            /* Jump the playhead to half the queue size behind the head. */
            const size_t half = granule_queue_size >> 1;
            const size_t gap = (half > 2 ? half : 2) - 1;
            next_tail = (head - gap) & GRANULE_QUEUE_MASK;
            const int looping = LOAD_RELAXED(f->looping);
            STORE_RELAXED(f->fading, looping);
            STORE_RELAXED(f->looping, 1);
            COUNT(f->counts.fills);
        } else {
            memset(granule, 0, GRANULE_SIZE * sizeof *granule);
            STORE_RELAXED(f->fading, 0);
            STORE_RELAXED(f->looping, 0);
            COUNT(f->counts.silent);
            return 0;
        }
    }
    memcpy(granule, f->queue[tail], GRANULE_SIZE * sizeof *granule);
    STORE(f->tail, next_tail);
    COUNT(f->counts.granules);
    return LOAD_RELAXED(f->fading);
}

static int16_t saturate16(long v) { return (int16_t)(v < -32768 ? -32768 : v > 32767 ? 32767 : v); }
static float clamp1(float v) { return v < -1.0f ? -1.0f : v > 1.0f ? 1.0f : v; }

/* Mixer::Mix (silence, then the fifo mixed in) with MixerFifo::Mix */
void nax_fifo_pull(nax_fifo *f, int16_t *samples, size_t num_samples)
{
    memset(samples, 0, num_samples * 2 * sizeof *samples);
    /* We need at least a double because the index jump has 24 bits of fractional precision. */
    const double out_sample_rate = f->out_rate;
    const double in_sample_rate = f->in_rate;
    const double base = (double)(1u << GRANULE_FRAC_BITS);
    const uint32_t index_jump = (uint32_t)lround(base * in_sample_rate / out_sample_rate);
    /* These fade in / out multiplier are tuned to match a constant fade speed regardless of the input or the output
     * sample rate. */
    const float fade_in_mul = (float)-expm1(-1.0 / (out_sample_rate * FADE_IN_RC));
    const float fade_out_mul = (float)-expm1(-1.0 / (out_sample_rate * FADE_OUT_RC));
    /* Calculate the ideal length of the granule queue. */
    const size_t buffer_size_samples = (size_t)llround(f->buffer_ms * in_sample_rate / 1000.0);
    /* Limit the possible queue sizes to any number between 4 and 64. */
    size_t buffer_size_granules = buffer_size_samples / (GRANULE_SIZE >> 1);
    buffer_size_granules = buffer_size_granules < 4 ? 4 : buffer_size_granules > MAX_GRANULE_QUEUE_SIZE ? MAX_GRANULE_QUEUE_SIZE : buffer_size_granules;
    int fade_audio = LOAD_RELAXED(f->fading);
    STORE_RELAXED(f->granule_queue_size, buffer_size_granules);

    while (num_samples-- > 0) {
        /* The indexes for the front and back buffers are offset by 50% of the granule size. We use the modular nature
         * of 32-bit integers to wrap around the granule size. */
        f->current_index += index_jump;
        const uint32_t front_index = f->current_index;
        const uint32_t back_index = f->current_index + INDEX_HALF;
        /* If either index is less than the index jump, that means we reached the end of the of the buffer and need to
         * load the next granule. */
        if (front_index < index_jump)
            fade_audio = dequeue(f, f->front);
        else if (back_index < index_jump)
            fade_audio = dequeue(f, f->back);
        /* The Granules are pre-windowed, so we can just add them together */
        const size_t ft = front_index >> GRANULE_FRAC_BITS;
        const size_t bt = back_index >> GRANULE_FRAC_BITS;
        nax_fifo_pair s[6];
        for (int k = 0; k < 6; k++) {
            s[k].l = f->front[(ft + k - 2) & GRANULE_MASK].l + f->back[(bt + k - 2) & GRANULE_MASK].l;
            s[k].r = f->front[(ft + k - 2) & GRANULE_MASK].r + f->back[(bt + k - 2) & GRANULE_MASK].r;
        }
        /* Polynomial Interpolators for High-Quality Resampling of Over Sampled Audio by Olli Niemitalo, October 2001.
         * Page 43 -- 6-point, 3rd-order Hermite */
        const uint32_t t_frac = f->current_index & ((1u << GRANULE_FRAC_BITS) - 1);
        const float t1 = (float)t_frac / (float)(1u << GRANULE_FRAC_BITS);
        const float t2 = t1 * t1;
        const float t3 = t2 * t1;
        const float c[6] = {
            (+0.0f + 1.0f * t1 - 2.0f * t2 + 1.0f * t3) / 12.0f, (+0.0f - 8.0f * t1 + 15.0f * t2 - 7.0f * t3) / 12.0f,
            (+3.0f + 0.0f * t1 - 7.0f * t2 + 4.0f * t3) / 3.0f,  (+0.0f + 2.0f * t1 + 5.0f * t2 - 4.0f * t3) / 3.0f,
            (+0.0f - 1.0f * t1 - 6.0f * t2 + 7.0f * t3) / 12.0f, (+0.0f + 0.0f * t1 + 1.0f * t2 - 1.0f * t3) / 12.0f};
        nax_fifo_pair sample = {s[0].l * c[0], s[0].r * c[0]};
        for (int k = 1; k < 6; k++)
            sample.l = sample.l + s[k].l * c[k], sample.r = sample.r + s[k].r * c[k];
        /* Apply Fade In / Fade Out depending on if we are looping */
        if (fade_audio)
            f->fade_volume += fade_out_mul * (0.0f - f->fade_volume);
        else
            f->fade_volume += fade_in_mul * (1.0f - f->fade_volume);
        /* Apply the fade volume (and the regular volume, unity here) to the sample */
        sample.l *= f->fade_volume, sample.r *= f->fade_volume;
        /* This quantization method prevents accumulated error but does not do noise shaping. */
        sample.l += samples[0] - f->quantization_error.l;
        samples[0] = saturate16(lroundf(sample.l));
        f->quantization_error.l = clamp1(samples[0] - sample.l);
        sample.r += samples[1] - f->quantization_error.r;
        samples[1] = saturate16(lroundf(sample.r));
        f->quantization_error.r = clamp1(samples[1] - sample.r);
        samples += 2;
    }
}

size_t nax_fifo_depth(const nax_fifo *f) { return (LOAD(f->head) - LOAD(f->tail)) & GRANULE_QUEUE_MASK; }

nax_fifo_counts nax_fifo_counts_now(const nax_fifo *f)
{
    nax_fifo_counts c;
    c.jumps = LOAD_RELAXED(f->counts.jumps), c.fills = LOAD_RELAXED(f->counts.fills);
    c.silent = LOAD_RELAXED(f->counts.silent), c.drops = LOAD_RELAXED(f->counts.drops);
    c.granules = LOAD_RELAXED(f->counts.granules);
    return c;
}
