/* The replay's streams: the music, ADX files the game decodes (CRI's ADX on AXRNA) into rings of PCM16 in ARAM that
 * looping PCM16 voices play. A stream is given as FILE.adx@RING:FRAME[:CHANNEL...] (see streams_add). */
#ifndef NAX_TOOLS_STREAM_H
#define NAX_TOOLS_STREAM_H
#include <stdint.h>
#include "axlog.h"
typedef struct streams
{
  int count;
  void* s[8];
} streams;
void streams_init(streams* ss);
int streams_add(streams* ss, const char* spec);
void streams_frame(streams* ss, uint8_t* aram, const axlog_frame* f);
void streams_report(const streams* ss);
/* Every *.adx of `folder` against the PCM16 voices starting in log frame `start_frame`: prints the scores. */
int streams_scan(const char* log_path, const char* folder, uint32_t start_frame);
#endif
