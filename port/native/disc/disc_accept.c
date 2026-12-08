/* disc_accept.c: the first start's disc check on a thread of its own (disc_accept.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "disc_accept.h"
#include "disc_record.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <pthread.h>
#include <sys/stat.h>
#endif

struct disc_job {
    char path[2048];
    volatile int state;          /* DISC_JOB_RUNNING, _ACCEPTED, _REFUSED */
    volatile int64_t done, total; /* the whole check's bytes */
    volatile int stop;
    int kind;                    /* the file's kind (disc_kind), DISC_KIND_UNKNOWN for a folder */
    int folder;                  /* 1: a game folder or a launcher's data folder */
    disc_verdict v;
    char content[65];
};

static int on_progress(void *user, int64_t done, int64_t total, uint32_t files_done, uint32_t files_total)
{
    (void)files_done, (void)files_total;
    disc_job *j = (disc_job *)user;
    j->total = total, j->done = done;
    return j->stop;
}

static int is_dir(const char *path)
{
#if defined(_WIN32)
    wchar_t w[4096];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 4096))
        return 0;
    const DWORD a = GetFileAttributesW(w);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

static void say(disc_job *j, disc_outcome o, const char *message)
{
    j->v.outcome = o;
    snprintf(j->v.message, sizeof j->v.message, "%s", message);
    j->v.file[0] = 0;
}

/* a folder: a launcher's prepared game (its record's cheap status) or a hand-extracted one (its header's ids) */
static void check_folder(disc_job *j)
{
    disc_prepared p;
    j->folder = 1;
    if (disc_prepared_find(j->path, &disc_pins_game, &p) != 0) {
        say(j, DISC_NOT_A_DISC, "This folder holds no game files (sys and files) and no Piconet data.");
        j->state = DISC_JOB_REFUSED;
        return;
    }
    disc_prepared_status(&p, &disc_pins_game);
    if (p.state == DISC_READY) {
        snprintf(j->content, sizeof j->content, "%s", p.record.content_sha256);
        disc_prepared_free(&p);
        say(j, DISC_ALREADY_READY, "Game files ready");
        j->state = DISC_JOB_ACCEPTED;
        return;
    }
    if (p.state != DISC_NOT_PREPARED) {
        char m[1400];
        snprintf(m, sizeof m, "%s%s%s.", p.message, p.file[0] ? ": " : "", p.file);
        disc_prepared_free(&p);
        say(j, DISC_DAMAGED_IMAGE, m);
        j->state = DISC_JOB_REFUSED;
        return;
    }
    char why[DISC_WHY];
    disc_source *s = disc_folder_source(p.game, NULL, 0, 1, why);
    disc_prepared_free(&p);
    if (!s) {
        say(j, DISC_NOT_A_DISC, why);
        j->state = DISC_JOB_REFUSED;
        return;
    }
    const int refused = disc_identity(s, &disc_pins_game, &j->v);
    disc_source_close(s);
    if (!refused)
        say(j, DISC_ALREADY_READY, "Game files ready");
    j->state = refused ? DISC_JOB_REFUSED : DISC_JOB_ACCEPTED;
}

static void run(disc_job *j)
{
    if (is_dir(j->path)) {
        check_folder(j);
        return;
    }
    char why[DISC_WHY];
    disc_kind k = DISC_KIND_UNKNOWN;
    if (disc_kind_path(j->path, &k, why) == DISC_OK)
        j->kind = (int)k;
    disc_source *s = NULL;
    if (disc_refusal(j->path, &disc_pins_game, &j->v, &s) != 0) {
        j->state = DISC_JOB_REFUSED;
        return;
    }
    /* the whole check: every file read and hashed against the pins (nothing written; the image stays where it is) */
    disc_sink sink;
    memset(&sink, 0, sizeof sink);
    sink.user = j, sink.progress = on_progress;
    disc_checked out;
    const int refused = disc_check(s, &disc_pins_game, NULL, 0, &sink, &j->v, &out);
    disc_source_close(s);
    if (!refused)
        snprintf(j->content, sizeof j->content, "%s", out.content_sha256);
    j->state = refused ? DISC_JOB_REFUSED : DISC_JOB_ACCEPTED;
}

#if defined(_WIN32)
static DWORD WINAPI thread_main(LPVOID p) { run((disc_job *)p); return 0; }
#else
static void *thread_main(void *p) { run((disc_job *)p); return NULL; }
#endif

disc_job *disc_job_start(const char *path)
{
    disc_job *j = (disc_job *)calloc(1, sizeof *j);
    if (!j)
        return NULL;
    snprintf(j->path, sizeof j->path, "%s", path ? path : "");
    j->state = DISC_JOB_RUNNING;
#if defined(_WIN32)
    HANDLE t = CreateThread(NULL, 0, thread_main, j, 0, NULL);
    if (!t) {
        run(j);
        return j;
    }
    CloseHandle(t);
#else
    pthread_t t;
    if (pthread_create(&t, NULL, thread_main, j) != 0) {
        run(j);
        return j;
    }
    pthread_detach(t);
#endif
    return j;
}

int disc_job_poll(disc_job *j, double *share, disc_verdict *v, int *kind, int *folder, char content[65])
{
    const int st = __atomic_load_n(&j->state, __ATOMIC_ACQUIRE);
    if (share) {
        const int64_t t = j->total, d = j->done;
        *share = t > 0 ? (double)d / (double)t : 0.0;
    }
    if (st != DISC_JOB_RUNNING) {
        if (v)
            *v = j->v;
        if (kind)
            *kind = j->kind;
        if (folder)
            *folder = j->folder;
        if (content)
            memcpy(content, j->content, 65);
    }
    return st;
}

void disc_job_free(disc_job *j)
{
    /* (only once it is done: the thread holds it until then) */
    free(j);
}

const char *disc_kind_word(int kind) { return disc_kind_name((disc_kind)kind); }
