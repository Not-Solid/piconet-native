/* app_paths_move.c: a folder's files moved (app_paths.h "moving a folder's files"): copy, check, then remove the old;
 * never through a link. The launcher's DataMove (Launcher.Core Files/DataMove.cs) is the model: a file is copied beside
 * its place, read back and compared before it takes its name, so a file at the new place is whole or not there; links are
 * counted and left out. Unlike DataMove (which copies an older copy's data and leaves it), a move removes the old files,
 * and only once every file of every pair is in and checked; a link is never removed or entered (the owner, 2026-11-16: a
 * robocopy /MOVE once followed a link and emptied a folder).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_paths.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#if defined(_WIN32)
#include <windows.h>
#define SEP "\\"
#else
#include <dirent.h>
#include <pthread.h>
#include <unistd.h>
#define SEP "/"
#endif

#define PATH_N 1040
typedef struct entry {
    char *rel;           /* under its pair's folder */
    int pair, dir;       /* a folder (removed at the end when empty) */
    uint64_t size;
    int fate;            /* 0 to copy, 1 copied, 2 the same there, 3 kept (other bytes there: the old one stays) */
} entry;
typedef struct job {
    int n;
    char from[APP_MOVE_PAIRS][PATH_N], to[APP_MOVE_PAIRS][PATH_N];
    entry *e;
    int count, cap;
    int copy;            /* app_copy_now: the old files are never removed */
} job;

static app_move_state s_state;
static int s_lock;
static void lock(void)
{
    while (__atomic_exchange_n(&s_lock, 1, __ATOMIC_ACQUIRE))
        ;
}
static void unlock(void) { __atomic_store_n(&s_lock, 0, __ATOMIC_RELEASE); }
static void say(app_move_state *st, const char *line)
{
    lock();
    snprintf(st->line, sizeof st->line, "%s", line);
    unlock();
}

static void add(job *j, int pair, const char *rel, int dir, uint64_t size)
{
    if (j->count == j->cap) {
        j->cap = j->cap ? j->cap * 2 : 256;
        j->e = (entry *)realloc(j->e, (size_t)j->cap * sizeof *j->e);
    }
    entry *e = &j->e[j->count++];
    const size_t k = strlen(rel) + 1;
    e->rel = (char *)malloc(k);
    memcpy(e->rel, rel, k);
    e->pair = pair, e->dir = dir, e->size = size, e->fate = 0;
}

/* every file and folder under dir (rel: its path under the pair's folder), links counted and never entered */
static int walk(job *j, int pair, const char *dir, const char *rel, app_move_state *st)
{
#if defined(_WIN32)
    char spec[PATH_N];
    snprintf(spec, sizeof spec, "%s\\*", dir);
    WIN32_FIND_DATAA f;
    HANDLE h = FindFirstFileA(spec, &f);
    if (h == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND ? 0 : -1;
    do {
        if (!strcmp(f.cFileName, ".") || !strcmp(f.cFileName, ".."))
            continue;
        char full[PATH_N], r[PATH_N];
        snprintf(full, sizeof full, "%s\\%s", dir, f.cFileName);
        snprintf(r, sizeof r, "%s%s%s", rel, *rel ? SEP : "", f.cFileName);
        if (f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            st->links++;   /* a junction, a symbolic link, any reparse point: never followed nor touched */
        else if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (walk(j, pair, full, r, st) != 0) {
                FindClose(h);
                return -1;
            }
            add(j, pair, r, 1, 0);
        } else if (strlen(f.cFileName) < 8 || strcmp(f.cFileName + strlen(f.cFileName) - 8, ".copying"))
            add(j, pair, r, 0, (uint64_t)f.nFileSizeHigh << 32 | f.nFileSizeLow);
    } while (FindNextFileA(h, &f));
    FindClose(h);
    return 0;
#else
    DIR *d = opendir(dir);
    if (!d)
        return 0;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
            continue;
        char full[PATH_N], r[PATH_N];
        snprintf(full, sizeof full, "%s/%s", dir, de->d_name);
        snprintf(r, sizeof r, "%s%s%s", rel, *rel ? SEP : "", de->d_name);
        struct stat s;
        if (lstat(full, &s) != 0)
            continue;
        if (S_ISLNK(s.st_mode))
            st->links++;
        else if (S_ISDIR(s.st_mode)) {
            if (walk(j, pair, full, r, st) != 0) {
                closedir(d);
                return -1;
            }
            add(j, pair, r, 1, 0);
        } else if (S_ISREG(s.st_mode) &&
                   (strlen(de->d_name) < 8 || strcmp(de->d_name + strlen(de->d_name) - 8, ".copying")))
            add(j, pair, r, 0, (uint64_t)s.st_size);
    }
    closedir(d);
    return 0;
#endif
}

static int is_dir(const char *p)
{
#if defined(_WIN32)
    const DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    struct stat s;
    return lstat(p, &s) == 0 && S_ISDIR(s.st_mode);
#endif
}
static int is_link(const char *p)
{
#if defined(_WIN32)
    const DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    struct stat s;
    return lstat(p, &s) == 0 && S_ISLNK(s.st_mode);
#endif
}
static int file_exists(const char *p)
{
    struct stat s;
    return stat(p, &s) == 0;
}

/* 0 when a and b are two files (each read: Windows' volume serial and file index, else the device and the inode), 1 the
 * same file under two names (a link, a junction, a subst drive, a share, a short name of a folder on the way), -1 not
 * known (either not read). Only 0 lets an old file go: "the same bytes there" must never be the file itself */
static int same_file(const char *a, const char *b)
{
#if defined(_WIN32)
    BY_HANDLE_FILE_INFORMATION i[2];
    const char *p[2] = {a, b};
    for (int k = 0; k < 2; k++) {
        HANDLE h = CreateFileA(p[k], 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (h == INVALID_HANDLE_VALUE)
            return -1;
        const BOOL ok = GetFileInformationByHandle(h, &i[k]);
        CloseHandle(h);
        if (!ok)
            return -1;
    }
    return i[0].dwVolumeSerialNumber == i[1].dwVolumeSerialNumber && i[0].nFileIndexHigh == i[1].nFileIndexHigh &&
           i[0].nFileIndexLow == i[1].nFileIndexLow;
#else
    struct stat x, y;
    if (stat(a, &x) != 0 || stat(b, &y) != 0)
        return -1;
    return x.st_dev == y.st_dev && x.st_ino == y.st_ino;
#endif
}

/* 1 when both files hold the same bytes */
static int same_bytes(const char *a, const char *b)
{
    FILE *x = fopen(a, "rb"), *y = fopen(b, "rb");
    enum { CHUNK = 1 << 16 };
    uint8_t *bx = (uint8_t *)malloc(2 * CHUNK), *by = bx ? bx + CHUNK : NULL;
    int same = x && y && bx;
    while (same) {
        const size_t n = fread(bx, 1, CHUNK, x), m = fread(by, 1, CHUNK, y);
        if (n != m || memcmp(bx, by, n))
            same = 0;
        if (n < CHUNK)
            break;
    }
    free(bx);
    if (same && (ferror(x) || ferror(y)))
        same = 0;
    if (x)
        fclose(x);
    if (y)
        fclose(y);
    return same;
}
static int copy_file(const char *from, const char *to, app_move_state *st)
{
    FILE *x = fopen(from, "rb"), *y = x ? fopen(to, "wb") : NULL;
    enum { CHUNK = 1 << 16 };
    uint8_t *b = (uint8_t *)malloc(CHUNK);
    int ok = x && y && b;
    while (ok) {
        const size_t n = fread(b, 1, CHUNK, x);
        if (n && fwrite(b, 1, n, y) != n)
            ok = 0;
        lock();
        st->bytes += n;
        unlock();
        if (n < CHUNK) {
            ok = ok && !ferror(x);
            break;
        }
    }
    free(b);
    if (x)
        fclose(x);
    if (y && fclose(y) != 0)
        ok = 0;
    return ok ? 0 : -1;
}
static int make_parent(const char *path)
{
    char p[PATH_N];
    snprintf(p, sizeof p, "%s", path);
    char *a = strrchr(p, '/'), *b = strrchr(p, '\\'), *s = a > b ? a : b;
    if (!s)
        return 0;
    *s = 0;
    return app_paths_make_dirs(p);
}
static int remove_file(const char *p)
{
    if (is_link(p))
        return -1;   /* (never: the walk does not list links; checked again at the moment of removing) */
#if defined(_WIN32)
    return DeleteFileA(p) ? 0 : -1;
#else
    return unlink(p);
#endif
}
static int remove_empty_dir(const char *p)
{
    if (!is_dir(p))
        return -1;   /* a link stays (is_dir is false for one) */
#if defined(_WIN32)
    return RemoveDirectoryA(p) ? 0 : -1;   /* only an empty folder goes */
#else
    return rmdir(p);
#endif
}

static int run(job *j, app_move_state *st)
{
    char a[PATH_N], b[PATH_N], line[256];
    for (int p = 0; p < j->n; p++)
        if (is_dir(j->from[p]) && walk(j, p, j->from[p], "", st) != 0) {
            snprintf(line, sizeof line, "%s could not be read. Nothing was moved.", j->from[p]);
            say(st, line);
            return -1;
        } else if (is_link(j->from[p]))
            st->links++;   /* the folder itself a link: left as it is */
    lock();
    for (int i = 0; i < j->count; i++)
        if (!j->e[i].dir)
            st->files_all++, st->bytes_all += j->e[i].size;
    unlock();
    say(st, "Copying.");
    /* 1. every file copied beside its place, read back and compared, then named */
    for (int i = 0; i < j->count; i++) {
        entry *e = &j->e[i];
        if (e->dir)
            continue;
        snprintf(a, sizeof a, "%s" SEP "%s", j->from[e->pair], e->rel);
        snprintf(b, sizeof b, "%s" SEP "%s", j->to[e->pair], e->rel);
        if (file_exists(b)) {
            const int same = same_file(a, b);
            if (same != 0) {   /* (the new folder leads back to the old one: nothing to move, nothing to remove) */
                if (same == 1)   /* (the owner's words, 2026-12-10) */
                    snprintf(line, sizeof line, "%s is already in the new folder. Nothing was removed.", a);
                else
                    snprintf(line, sizeof line, "%s could not be copied. Nothing was removed: your files are all where they were.", a);
                say(st, line);
                return -1;
            }
            e->fate = same_bytes(a, b) ? 2 : 3;
            lock();
            st->bytes += e->size;
            e->fate == 2 ? st->same++ : st->kept++;
            unlock();
        } else {
            char part[PATH_N + 16];
            snprintf(part, sizeof part, "%s.copying", b);
            if (make_parent(b) != 0 || copy_file(a, part, st) != 0 || !same_bytes(a, part) || app_file_replace(part, b) != 0) {
                remove_file(part);
                snprintf(line, sizeof line, "%s could not be copied. Nothing was removed: your files are all where they were.", a);
                say(st, line);
                return -1;
            }
            e->fate = 1;
            lock();
            st->copied++;
            unlock();
        }
        lock();
        st->files++;
        unlock();
    }
    if (j->copy) {   /* (a copy: each file was compared before it took its name; the old ones stay) */
        snprintf(line, sizeof line, "Copied %d file%s.%s%s", st->copied, st->copied == 1 ? "" : "s",
                 st->kept + st->same ? " Some were there already." : "", st->links ? " Links left out." : "");
        say(st, line);
        return 0;
    }
    /* 2. every copy checked once more against its original, then the originals removed (a kept one stays) */
    say(st, "Checking.");
    for (int i = 0; i < j->count; i++) {
        const entry *e = &j->e[i];
        if (e->dir || e->fate == 3)
            continue;
        snprintf(a, sizeof a, "%s" SEP "%s", j->from[e->pair], e->rel);
        snprintf(b, sizeof b, "%s" SEP "%s", j->to[e->pair], e->rel);
        const int same = same_file(a, b);
        if (!same_bytes(a, b) || same != 0) {
            if (same == 1)   /* (the same file under another name: the owner's words, 2026-12-10) */
                snprintf(line, sizeof line, "%s is already in the new folder. Nothing was removed.", a);
            else
                snprintf(line, sizeof line, "%s changed while it was copied. Nothing was removed.", a);
            say(st, line);
            return -1;
        }
    }
    int left = 0;
    for (int i = 0; i < j->count; i++) {
        const entry *e = &j->e[i];
        if (e->dir || e->fate == 3)
            continue;
        snprintf(a, sizeof a, "%s" SEP "%s", j->from[e->pair], e->rel);
        snprintf(b, sizeof b, "%s" SEP "%s", j->to[e->pair], e->rel);
        if (same_file(a, b) == 0 && remove_file(a) == 0) {   /* (asked again at the moment: only another file lets it go) */
            lock();
            st->removed++;
            unlock();
        } else
            left++;
    }
    /* 3. the emptied folders, the deepest first (the walk lists a folder after what is in it); one that still holds
     * anything (a link, a kept file) stays */
    for (int i = 0; i < j->count; i++)
        if (j->e[i].dir) {
            snprintf(a, sizeof a, "%s" SEP "%s", j->from[j->e[i].pair], j->e[i].rel);
            remove_empty_dir(a);
        }
    for (int p = 0; p < j->n; p++)
        remove_empty_dir(j->from[p]);
    char tail[160] = "";
    int w = 0;
    if (st->kept)
        w += snprintf(tail + w, sizeof tail - (size_t)w, " %d kept where they were (a different file of the same name is there).", st->kept);
    if (st->links)
        w += snprintf(tail + w, sizeof tail - (size_t)w, " %d link%s left where %s, not followed.", st->links,
                      st->links == 1 ? "" : "s", st->links == 1 ? "it is" : "they are");
    if (left)
        snprintf(tail + w, sizeof tail - (size_t)w, " %d could not be removed from the old folder (in use?).", left);
    snprintf(line, sizeof line, "Moved %d file%s.%s", st->copied + st->same, st->copied + st->same == 1 ? "" : "s", tail);
    say(st, line);
    return 0;
}

static void job_free(job *j)
{
    for (int i = 0; i < j->count; i++)
        free(j->e[i].rel);
    free(j->e);
    free(j);
}
/* The program's own folder, which an update replaces and an uninstall removes: Velopack's `current` (its portable zip:
 * the player's files beside it are the copy's own), and for an installed copy Velopack's whole root (`current`'s
 * parent with Update.exe in it: the uninstall takes it all). None for portable.txt (the player's files are in the
 * program's folder by its own rule) or --data. 0, or -1 none. */
static int program_home(char *out, size_t n)
{
    const app_layout l = app_paths_layout();
    if (l == APP_LAYOUT_NONE || l == APP_LAYOUT_DATA || app_paths_portable() == APP_PORTABLE_TXT ||
        app_path_absolute(app_paths_program_dir(), out, n) != 0)
        return -1;
    char *s = strrchr(out, SEP[0]);
#if defined(_WIN32)
    if (l == APP_LAYOUT_INSTALLED && s && s > out && !_stricmp(s + 1, "current")) {
#else
    if (l == APP_LAYOUT_INSTALLED && s && s > out && !strcmp(s + 1, "current")) {
#endif
        char up[PATH_N + 16];
        snprintf(up, sizeof up, "%.*s" SEP "Update%s", (int)(s - out), out,
#if defined(_WIN32)
                 ".exe"
#else
                 ""
#endif
        );
        if (file_exists(up))
            *s = 0;
    }
    return 0;
}

/* the pair refused (why said), or 0. Every question both as text and as the system resolves the names
 * (app_path_lies_in): a folder that is another's under another name (a link, a junction, a subst drive, a share, a
 * short name) is that folder */
static int refused(const char *f, const char *t, char *why, size_t wn)
{
    /* never a folder that holds the program or its settings, nor a drive's or the system's root */
    const char *prog = app_path(APP_PATH_PROGRAM);
#if defined(_WIN32)
    const int root = strlen(f) <= 3;
#else
    const int root = !strcmp(f, "/");
#endif
    if (root || app_path_lies_in(app_paths_program_dir(), f) || (*prog && app_path_lies_in(prog, f))) {
        snprintf(why, wn, "%s holds the program or its settings: it is not moved.", f);
        return -1;
    }
    if (app_path_lies_in(t, f) || app_path_lies_in(f, t)) {
        snprintf(why, wn, "%s and %s are inside each other. Choose a folder outside the old one.", f, t);
        return -1;
    }
    /* never into the program's own folder: an update or an uninstall would take the files there (the owner's words,
     * 2026-12-10: the folder refused printed as program_home gives it, by the layout) */
    char home[PATH_N];
    if (program_home(home, sizeof home) == 0 && app_path_lies_in(t, home)) {
        if (app_paths_layout() == APP_LAYOUT_PORTABLE)   /* (the auto-updating portable zip's `current`) */
            snprintf(why, wn, "Updates replace everything in %s. Choose a folder outside it.", home);
        else                                             /* (an installed copy's install folder) */
            snprintf(why, wn, "Uninstalling removes everything in %s. Choose a folder outside it.", home);
        return -1;
    }
    return 0;
}

int app_move_check(const char *const *from, const char *const *to, int n, char *why, size_t wn)
{
    if (n < 1 || n > APP_MOVE_PAIRS) {
        snprintf(why, wn, "Too many folders at once.");
        return -1;
    }
    for (int i = 0; i < n; i++) {
        char f[PATH_N], t[PATH_N];
        if (app_path_absolute(from[i], f, sizeof f) != 0 || app_path_absolute(to[i], t, sizeof t) != 0) {
            snprintf(why, wn, "That is not a folder.");
            return -1;
        }
        if (!app_path_same(f, t) && refused(f, t, why, wn) != 0)
            return -1;
    }
    return 0;
}

static job *job_make(const char *const *from, const char *const *to, int n, char *why, size_t wn)
{
    if (app_move_check(from, to, n, why, wn) != 0)
        return NULL;
    job *j = (job *)calloc(1, sizeof *j);
    for (int i = 0; i < n; i++) {
        char f[PATH_N], t[PATH_N];
        if (app_path_absolute(from[i], f, sizeof f) != 0 || app_path_absolute(to[i], t, sizeof t) != 0) {
            snprintf(why, wn, "That is not a folder.");
            free(j);
            return NULL;
        }
        if (app_path_same(f, t))
            continue;
        snprintf(j->from[j->n], PATH_N, "%s", f);
        snprintf(j->to[j->n], PATH_N, "%s", t);
        j->n++;
    }
    return j;
}

int app_move_now(const char *const *from, const char *const *to, int n, app_move_state *out)
{
    app_move_state st;
    memset(&st, 0, sizeof st);
    job *j = job_make(from, to, n, st.line, sizeof st.line);
    int r = -1;
    if (j) {
        r = run(j, &st);
        job_free(j);
    }
    st.done = 1, st.failed = r != 0;
    if (out)
        *out = st;
    return r;
}

int app_copy_now(const char *const *from, const char *const *to, int n, app_move_state *out)
{
    app_move_state st;
    memset(&st, 0, sizeof st);
    job *j = job_make(from, to, n, st.line, sizeof st.line);
    int r = -1;
    if (j) {
        j->copy = 1;
        r = run(j, &st);
        job_free(j);
    }
    st.done = 1, st.failed = r != 0;
    if (out)
        *out = st;
    return r;
}

#if defined(_WIN32)
static DWORD WINAPI move_thread(LPVOID arg)
#else
static void *move_thread(void *arg)
#endif
{
    job *j = (job *)arg;
    const int r = run(j, &s_state);
    job_free(j);
    lock();
    s_state.done = 1, s_state.failed = r != 0, s_state.running = 0;
    unlock();
    fprintf(stderr, "paths: move %s: %s\n", r ? "stopped" : "done", s_state.line);
#if defined(_WIN32)
    return 0;
#else
    return NULL;
#endif
}

int app_move_start(const char *const *from, const char *const *to, int n)
{
    lock();
    const int busy = s_state.running;
    unlock();
    if (busy)
        return -1;
    char why[256] = "";
    job *j = job_make(from, to, n, why, sizeof why);
    lock();
    memset(&s_state, 0, sizeof s_state);
    snprintf(s_state.line, sizeof s_state.line, "%s", j ? "Looking at the files." : why);
    s_state.running = j != NULL, s_state.done = j == NULL, s_state.failed = j == NULL;
    unlock();
    if (!j)
        return -1;
    for (int i = 0; i < j->n; i++)
        fprintf(stderr, "paths: moving %s to %s\n", j->from[i], j->to[i]);
#if defined(_WIN32)
    HANDLE h = CreateThread(NULL, 256 * 1024, move_thread, j, 0, NULL);
    if (!h)
#else
    pthread_t t;
    if (pthread_create(&t, NULL, move_thread, j) != 0)
#endif
    {
        job_free(j);
        lock();
        s_state.running = 0, s_state.done = 1, s_state.failed = 1;
        snprintf(s_state.line, sizeof s_state.line, "The move could not start.");
        unlock();
        return -1;
    }
#if defined(_WIN32)
    CloseHandle(h);
#else
    pthread_detach(t);
#endif
    return 0;
}

void app_move_state_get(app_move_state *out)
{
    lock();
    *out = s_state;
    unlock();
}

int app_path_has_files(const char *dir)
{
    if (!dir || !*dir || !is_dir(dir))
        return 0;
    job j;
    memset(&j, 0, sizeof j);
    app_move_state st;
    memset(&st, 0, sizeof st);
    walk(&j, 0, dir, "", &st);
    int files = st.links;
    for (int i = 0; i < j.count; i++)
        files += !j.e[i].dir, free(j.e[i].rel);
    free(j.e);
    return files > 0;
}
