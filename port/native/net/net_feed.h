/* net_feed.h: a Velopack feed's files fetched, on the lobby link's libcurl (HTTP and HTTPS; Schannel on Windows) or
 * from a folder: the bytes of the program's updates. What is newer, which packages to take (a full one, or deltas),
 * their checks and the apply are Velopack's own library's (net_update.h, whose source of files this is); when to
 * look is app/app_update.h's. The feed is what `vpk pack` makes and the release uploads: releases.CHANNEL.json beside
 * the packages, a plain web folder (GitHub's releases/latest/download link answers from its file servers, no API
 * call).
 *
 * Plain C calls of a C++ unit (no callback of the program's: README-windows.md "Calls"); every call blocks, so only a
 * thread of its own calls them (app_update.c's, through net_update.cpp). SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef NET_FEED_H
#define NET_FEED_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* a file's name as a feed may give it: no folder, letters, digits, '.', '-', '_' only, not starting with '.', no
 * "..", ending with `ending` (".nupkg", ".json"); it is joined to the feed and, for a package, written in packages/ */
int net_feed_plain_name(const char *name, const char *ending);

/* FEED/NAME (a small text: the feed file) read whole into *out (malloc's: the caller frees it): 0, -1 failed (why:
 * the feed not reached, or the file over 4 MiB). `feed` is an http(s) URL or a folder; `agent` the User-Agent. */
int net_feed_text(const char *feed, const char *name, const char *agent, char **out, char *why, size_t n);

/* FEED/FILE fetched into PATH, appended from PATH's own size when it is there (a fetch held or cut before: a resume,
 * from nothing again when the server cannot). While *hold is nonzero (read atomically) the fetch stops: 1 held. 0 the
 * whole file is there, -1 failed (why). *have (when given; written atomically) is PATH's size as it grows. The
 * caller checks the size and the hash (Velopack's library does). */
int net_feed_fetch(const char *feed, const char *file, const char *path, const char *agent, const int *hold,
                   uint64_t *have, char *why, size_t n);

#ifdef __cplusplus
}
#endif
#endif
