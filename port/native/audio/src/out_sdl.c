/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "nax/out_sdl.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

struct nax_sdl
{
  SDL_AudioStream* stream;
};

nax_sdl* nax_sdl_open(int rate, float volume)
{
  if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
    return NULL;
  const SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, rate};
  SDL_AudioStream* st = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
  if (!st)
    return NULL;
  nax_sdl* s = (nax_sdl*)calloc(1, sizeof(nax_sdl));
  if (!s)
  {
    SDL_DestroyAudioStream(st);
    return NULL;
  }
  s->stream = st;
  SDL_SetAudioStreamGain(st, volume);
  SDL_ResumeAudioStreamDevice(st);
  return s;
}

const char* nax_sdl_error(void)
{
  return SDL_GetError();
}

int nax_sdl_push(nax_sdl* s, const int16_t* lr, int frames)
{
  return SDL_PutAudioStreamData(s->stream, lr, frames * 4) ? 1 : 0;
}

int nax_sdl_queued(nax_sdl* s)
{
  const int bytes = SDL_GetAudioStreamQueued(s->stream);
  return bytes < 0 ? 0 : bytes / 4;
}

void nax_sdl_set_volume(nax_sdl* s, float volume)
{
  SDL_SetAudioStreamGain(s->stream, volume);
}

void nax_sdl_wait(nax_sdl* s, int frames)
{
  if (frames <= 0)
    SDL_FlushAudioStream(s->stream); /* the resampler keeps a few samples back until the stream is flushed */
  const Uint64 give_up = SDL_GetTicks() + 2000;
  while (nax_sdl_queued(s) > frames && SDL_GetTicks() < give_up)
    SDL_Delay(1);
}

void nax_sdl_close(nax_sdl* s)
{
  if (!s)
    return;
  SDL_FlushAudioStream(s->stream);
  SDL_DestroyAudioStream(s->stream);
  free(s);
}
