/* disc_accept.h: the first start's disc check (app/app_setup.c), on a thread of its own, with direct calls only (no
 * callback crosses into the caller: on Windows the native program's units and the disc units take different calling
 * conventions, so the caller polls).
 *
 * A file: Refusal (its kind, the game, disc and revision), then the whole check (disc_check: every file read and hashed
 * against the pins, the content digest), nothing written: the image is then read in place by app_disc.c. A folder: a
 * launcher's prepared game (its record's Status) or a hand-extracted game folder (its header's ids).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef DISC_ACCEPT_H
#define DISC_ACCEPT_H
#include "disc_check.h"
#ifdef __cplusplus
extern "C" {
#endif

enum { DISC_JOB_RUNNING, DISC_JOB_ACCEPTED, DISC_JOB_REFUSED };
typedef struct disc_job disc_job;
disc_job *disc_job_start(const char *path);
/* DISC_JOB_*; while running *share is the check's share read (0..1); once done v, kind (a file's disc_kind), folder
 * (1 a folder) and content (the content digest, accepted) are filled (each may be NULL) */
int disc_job_poll(disc_job *j, double *share, disc_verdict *v, int *kind, int *folder, char content[65]);
void disc_job_free(disc_job *j);   /* once it is done */
const char *disc_kind_word(int kind);   /* "Rvz", ... */

#ifdef __cplusplus
}
#endif
#endif
