/* app_sound_render.h: the sound renderer's place in the program (app_sound_render.c; the renderer itself:
 * audio/include/nax/render.h). SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_SOUND_RENDER_H
#define APP_SOUND_RENDER_H
#include <stdint.h>
#include "nax/nax.h"
#include "app_sound_records.h"

/* The game's sound is made by the renderer: the control step on the game's thread (its records), the voices made at
 * the device's pull. (Until the cut-over, 12-06, Options' "Low-delay sound" chose between it and the exact mixer's
 * lists through the sound's queue.) */
/* The voices' character (Options' SOUND "Console sound", settings.json "consoleSound", default
 * APP_CONSOLE_SOUND_DEFAULT in app_core.h; the test word --sound-character console|clean over it): 1 the console's
 * (each voice linearly interpolated onto the AI's 32 kHz timeline, as the console's DSP does), 0 the clean conversion.
 * Only what is heard: the same delay, control step, records, race. Any time: a 10 ms crossfade (nax_rnd_set_conversion) */
void app_sound_set_character(int console);
/* Spatial audio (Options' SOUND "Spatial audio", settings.json "spatialAudio", default APP_SPATIAL_AUDIO_DEFAULT in
 * app_core.h; the test word --sound-spatial-audio over it): APP_SPATIAL_STEREO (plain stereo, nothing placed: as before,
 * sample for sample), _HEADPHONES (around, binaural on 2 channels: nax/render.h), _51 and _71 (around, over 6 or 8
 * speakers; a device with fewer channels plays the nearest it can, the saved choice kept: app_sound.c spatial_choice).
 * Between Stereo and Headphones at once (2 ms); a change of the channels the device is opened with opens it again
 * (app_sound.c). Split screen stays plain stereo (app_sound_dir.c). The test word alone also takes headphones-noair
 * (APP_SPATIAL_VALUES: no air absorption by distance; the air's default is NAX_RND_AIR in nax/render.h) */
void app_sound_set_spatial_audio(int mode);
extern int app_sound_spatial_forced;   /* --sound-spatial-audio: -1 none, else the value (the setting does not move it) */
/* the open device's own channels (0: no device opened yet), and whether a Spatial audio value fits a device of `hw`
 * channels (5.1 needs 6, 7.1 needs 8; Stereo and Headphones any): Options greys the others */
int app_sound_device_hw(void);
int app_sound_spatial_fits(int value, int hw);
extern int app_sound_device_channels;  /* --sound-device-channels N (a test's): the device taken as N channels (2 4 6 8) */
extern int app_sound_character_forced; /* --sound-character: -1 none, else the value (the setting does not move it) */

/* ---- the game's thread ---- */
/* the records are wanted (always: the renderer, its WAV) */
int snd_rnd_records(void);
/* a list's record made (app_sound_records.c snd_rec_before): its voices into the renderer's record. `pbs`: the 64 PBs
 * as the DSP reads them (console order) */
void snd_rnd_stage(const snd_record *r, const uint8_t *pbs, const uint32_t *flags);
/* the AI tick's end (app_sound.c app_sound_tick, after the driver's frame): what the driver set for the next list
 * joins this list's record (a new voice heard a list sooner than on the console), and the record goes to the device */
void snd_rnd_tick_end(void);
/* a field's lists begin (app_sound_field) */
void snd_rnd_field(void);
/* a write into ARAM (ARQ) of the race being heard */
void snd_rnd_aram(const uint8_t *aram, uint32_t dst, uint32_t len);
/* the voices' gain (app_sound.c race_sounds_gain), asked for each running voice of each list */
extern nax_voice_gain snd_rnd_gain;
/* the race's records state let go (its sound freed) */
void snd_rnd_race_free(void);
/* --sound-click-test: a click in the next record (with the press's read time, ms on nax_rnd_clock_ms) */
void snd_rnd_click(double read_ms);
/* (once a list) the log's lines from the device's side (a click's hand-off, an effect not rendered) */
void snd_rnd_say(void);
/* the output level (app_sound_fade, Piconet TV's hold) for the renderer */
void snd_rnd_level(float level);
/* the renderer's numbers for the run log at the end */
void snd_rnd_end_say(void);
/* the last field's hand-off (its push to the pull that took it), ms (APP_SOUND_LOG) */
double snd_rnd_last_handoff_ms(void);
/* (each AI tick, the shown race) a log line when the game's aux effects change: which, their settings, the sound
 * driver's choice (fn_8006331C) and the race's course word */
void snd_fx_watch(void);
/* --sound-fx-check (a test word): the game's effects (the exact mixer's way) against this program's at 32 kHz, list
 * by list (snd_fx_check_list after each list), the totals by snd_fx_check_say (every 4000 lists, at the end) */
extern int app_sound_fx_check;
/* --sound-device-rate HZ (a test's): the renderer's stream opened at HZ whatever the device's own rate (SDL converts
 * between them if the device keeps its own): the owner's 192 kHz on SDL's dummy device */
extern int app_sound_device_rate;
void snd_fx_check_list(void);
void snd_fx_check_say(void);

/* the device runs (its thread pulls) or not: records are made only while it runs (none wait in the link behind a
 * paused stream); the first after a start carries ARAM and the voices whole */
void snd_rnd_device(int running);

/* --wav in the renderer's way: a renderer of its own at `rate`, given each record on the game's thread and rendered
 * a list at a time into `put` (the WAV). 0 made */
int snd_rnd_wav(double rate, void (*put)(const int16_t *lr, int frames));

/* ---- the device's thread ---- */
/* (re)made for a device at `rate` with `channels` (2, 4, 6, 8) and the placement's `way` (NAX_SUR_*) (the game's thread, the
 * device stopped) */
int snd_rnd_open(double rate, int channels, int way);
/* the placement's way now (NAX_SUR_*, with its flags; on 2 channels: any thread, at once) */
void snd_rnd_set_way(int way);
/* `frames` frames into `out` (16-bit, the channels snd_rnd_open was given, interleaved) at the pull */
void snd_rnd_pull(int16_t *out, int frames);
#endif
