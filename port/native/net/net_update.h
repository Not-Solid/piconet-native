/* net_update.h: the program's updates through Velopack's own C library (velopack_libc 1.2.161: `velopack_libc.dll`
 * beside the program, from ~/projects/velopack-libc, whose README says where it came from). The library decides
 * everything Velopack decides: what the feed's newest version is, whether it is reached by delta packages from the
 * full package this copy came from (kept in `packages`) or by the full package, the patching (`Update.exe patch`), the
 * rebuilt package's checksum, the package waiting from an earlier run, and the apply (`Update.exe apply`). Its source
 * of files is ours (net_feed.h, a "custom source"): the lobby link's libcurl with Windows' own TLS and certificates,
 * a download that stops while a race runs and goes on from where it was after it. When to look is app/app_update.h's.
 *
 * Windows and Linux. The library is loaded at the first call (Windows: a delay-loaded import; Linux: dlopen of
 * `velopack_libc.so` beside the program, its calls by name): a copy without it, a dev build's folder, starts and runs;
 * its updates are off. On Linux `w` is an AppImage's (app_install.h): root the AppImage file, update_exe its UpdateNix.
 *
 * Plain C calls of a C++ unit (the callbacks Velopack calls are this unit's own, never the program's:
 * README-windows.md "Calls"). Every call but net_update_progress blocks: only the updates' own
 * thread calls them (app_update.c), and net_update_apply the game thread once the other calls are over (a package is
 * ready). SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef NET_UPDATE_H
#define NET_UPDATE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* the installed copy, said outright (app_install.h's reading of Velopack's layout: one rule in the program) */
typedef struct net_update_where {
    const char *root;         /* Velopack's folder: the one above `current` */
    const char *update_exe;   /* ROOT\Update.exe */
    const char *packages;     /* ROOT\packages */
    const char *manifest;     /* ROOT\current\sq.version */
    const char *current;      /* ROOT\current */
    int portable;             /* Velopack's portable zip */
} net_update_where;

/* a version to take, as Velopack's look answered */
typedef struct net_update_found {
    char version[64];
    char file[256];           /* its full package's name (in packages\ once ready) */
    uint64_t full_size;       /* the full package's size */
    int deltas;               /* the delta packages Velopack takes in its place (0: the full package) */
    uint64_t delta_size;      /* their sizes together */
    char base[64];            /* the version they start from: this copy's full package in packages\ ("" none there) */
} net_update_found;

/* what a download fetched */
typedef struct net_update_done {
    int deltas;               /* delta packages fetched */
    int full;                 /* the full package fetched (alone, or after deltas that could not be used) */
    uint64_t bytes;           /* bytes fetched in all */
} net_update_done;

/* Velopack's update manager for the copy `w` over the feed (an http(s) URL or a folder): 0, -1 (why: no library beside
 * the program, the layout not read). *hold: nonzero while a race runs (a download waits); *stop: the program ends
 * (both read atomically, for as long as the program runs). said: the id and version the library reads. */
int net_update_open(const char *feed, const net_update_where *w, const char *agent, const int *hold, const int *stop,
                    char *said, size_t said_n, char *why, size_t n);

/* a package downloaded in an earlier run and not applied (UpdatePendingRestart): 1 (into *out), 0 none */
int net_update_pending(net_update_found *out);

/* the look: 1 a newer version (into *out), 0 none, -1 failed (why) */
int net_update_look(net_update_found *out, char *why, size_t n);

/* the last look's version downloaded into packages\ (the delta packages and Velopack's patch, or the full package;
 * checked by Velopack): 1 ready, 0 stopped with the program, -1 failed (why). *done says what was fetched. */
int net_update_download(net_update_done *done, char *why, size_t n);

/* the ready package handed to Velopack's Update.exe, which waits for this program to end and applies it (silent: no
 * window of its own; restart: the new version started after): 0, -1 (why) */
int net_update_apply(int silent, int restart, char *why, size_t n);

/* the running download: bytes fetched and bytes to fetch (0, 0 none); any thread, never waits */
void net_update_progress(uint64_t *have, uint64_t *total);

#ifdef __cplusplus
}
#endif
#endif
