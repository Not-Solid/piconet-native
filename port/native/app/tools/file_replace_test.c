/* file_replace_test.c: app_file_replace (app_paths.h), the one "write beside, then name" of a player's file, never
 * leaves neither file. On files under DIR:
 *   a plain replace (the new bytes under the name, the finished file gone);
 *   the finished file missing (the replace fails): the old file as it was;
 *   the name a folder (the replace fails): the folder as it was, the finished file removed;
 *   Windows: the old file held open without delete sharing (a reader, a backup): the replace fails, the old file as it
 *     was, the finished file removed; the finished file held open without delete sharing (an antivirus' scan of a new
 *     file): the replace fails, the old file as it was.
 * -DOLD_WAY builds it over the form every writer had before modeloss-1 (Windows: remove the old, then rename): the
 * held-finished and missing-finished cases then FAIL (the old file gone).
 *   Linux:   cc -I port/native/app port/native/app/tools/file_replace_test.c port/native/app/app_paths.c -o T && T DIR
 *   Windows: as tools/paths_inside_test.c (this file and app_paths.c), then T.exe DIR
 * DIR: a new folder (left there). SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#if defined(_WIN32)
#include <windows.h>
#define SEP "\\"
#else
#define SEP "/"
#endif

#include "app_paths.h"

void app_report(const char *unit, const char *decided, const char *why_fmt, ...) { (void)unit, (void)decided, (void)why_fmt; }

#if defined(OLD_WAY)
static int replace(const char *finished, const char *path)
{
    remove(path);   /* (before modeloss-1: "rename does not replace on Windows") */
    if (rename(finished, path) != 0) {
        remove(finished);
        return -1;
    }
    return 0;
}
#else
#define replace app_file_replace
#endif

static int s_bad, s_run;
#define CHECK(c, ...) do { s_run++; if (!(c)) { s_bad++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void put(const char *p, const char *text)
{
    FILE *f = fopen(p, "wb");
    if (!f || fputs(text, f) < 0 || fclose(f) != 0) {
        printf("cannot write %s\n", p);
        exit(2);
    }
}
/* 1 when the file holds exactly text */
static int holds(const char *p, const char *text)
{
    char b[256] = "";
    FILE *f = fopen(p, "rb");
    if (!f)
        return 0;
    const size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    b[n] = 0;
    return !strcmp(b, text);
}
static int there(const char *p)
{
    struct stat s;
    return stat(p, &s) == 0;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        printf("file_replace_test DIR (a new folder)\n");
        return 2;
    }
    char d[1040], path[1100], fin[1100];
    if (there(argv[1]) || app_path_absolute(argv[1], d, sizeof d) != 0 || app_paths_make_dirs(d) != 0) {
        printf("%s: not a new folder\n", argv[1]);
        return 2;
    }
    snprintf(path, sizeof path, "%s" SEP "garage-builds.json", d);
    snprintf(fin, sizeof fin, "%s.native-tmp", path);

    /* 1. a plain replace */
    put(path, "old"), put(fin, "new");
    CHECK(replace(fin, path) == 0 && holds(path, "new") && !there(fin), "a plain replace");
    /* 2. the finished file missing */
    put(path, "old");
    CHECK(replace(fin, path) != 0 && holds(path, "old"), "the finished file missing: the old file %s",
          there(path) ? "changed" : "GONE");
    /* 3. the name a folder */
    char dir[1100];
    snprintf(dir, sizeof dir, "%s" SEP "a folder", d);
    app_paths_make_dirs(dir);
    put(fin, "new");
    CHECK(replace(fin, dir) != 0 && there(dir) && !there(fin), "the name a folder");
#if defined(_WIN32)
    /* 4. the old file held open without delete sharing */
    put(path, "old"), put(fin, "new");
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(h != INVALID_HANDLE_VALUE, "the old file opened");
    const int r4 = replace(fin, path);
    CloseHandle(h);
    CHECK(r4 != 0 && holds(path, "old") && !there(fin), "the old file held: replaced %d, the old %s, the finished %s", r4 == 0,
          holds(path, "old") ? "as it was" : there(path) ? "changed" : "GONE", there(fin) ? "left" : "removed");
    /* 5. the finished file held open without delete sharing (an antivirus scanning the new file) */
    put(path, "old"), put(fin, "new");
    h = CreateFileA(fin, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(h != INVALID_HANDLE_VALUE, "the finished file opened");
    const int r5 = replace(fin, path);
    CloseHandle(h);
    CHECK(r5 != 0 && holds(path, "old"), "the finished file held: replaced %d, the old %s", r5 == 0,
          holds(path, "old") ? "as it was" : there(path) ? "changed" : "GONE");
    remove(fin);
#endif
    printf("%s (%d checks)\n", s_bad ? "file_replace_test: FAILED" : "file_replace_test: PASS", s_run);
    return s_bad ? 1 : 0;
}
