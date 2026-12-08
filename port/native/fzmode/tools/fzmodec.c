/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* fzmodec: the fzmode compiler's command line, through the C entry point alone (include/fzmode.h). Prints, for each
 * file, the block the C# oracle prints (tests/gate.sh compares the two):
 *   == FILE / errors N / E ... / warnings N / W ... / budget B / hash H / share S / package HEX
 * (an internal error: "exception TYPE: MESSAGE" after the "==" line). '\n', '\r' and '\\' in a message are written
 * escaped. --start adds, for a file that compiles, its match start's setup.mode with the defaults (start), its race
 * terms (rules) and the package read back (read: its hash, or the refusal). Usage: fzmodec [--library FILE] [--start] [--out FILE.fzmp] FILE... | fzmodec [--library FILE] --stdin-list < paths */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fzmode.h"

static char* read_file(const char* path, size_t* length) {
    FILE* f = fopen(path, "rb");
    char* buf;
    long n;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = (char*)malloc((size_t)n + 1);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    buf[n] = 0;
    *length = (size_t)n;
    return buf;
}

static char* library_text;
static size_t library_length;

static int resolver(void* user, const char* name, const char** text, size_t* length) {
    (void)user;
    if (!library_text || strcmp(name, "std.fzmode") != 0) return 0;
    *text = library_text;
    *length = library_length;
    return 1;
}

static void put_escaped(const char* s) {
    for (; *s; s++) {
        if (*s == '\n') fputs("\\n", stdout);
        else if (*s == '\r') fputs("\\r", stdout);
        else if (*s == '\\') fputs("\\\\", stdout);
        else putchar(*s);
    }
    putchar('\n');
}

static const char* out_path;
static int start;

static void one(const char* path) {
    size_t length = 0, i, n;
    char* text = read_file(path, &length);
    fzmode_result* r;
    printf("== %s\n", path);
    if (!text) {
        printf("unreadable IOException: %s\n", path);
        return;
    }
    r = fzmode_compile(text, length, library_text ? resolver : NULL, NULL);
    free(text);
    if (!r) {
        printf("exception OutOfMemoryException: out of memory\n");
        return;
    }
    if (fzmode_internal_error(r)) {
        const char* e = fzmode_error(r, 0, NULL, NULL);
        printf("exception ");
        put_escaped(e + strlen("internal error: "));
        fzmode_free(r);
        return;
    }
    printf("errors %zu\n", fzmode_error_count(r));
    for (i = 0; i < fzmode_error_count(r); i++) {
        fputs("E ", stdout);
        put_escaped(fzmode_error(r, i, NULL, NULL));
    }
    printf("warnings %zu\n", fzmode_warning_count(r));
    for (i = 0; i < fzmode_warning_count(r); i++) {
        fputs("W ", stdout);
        put_escaped(fzmode_warning(r, i, NULL, NULL));
    }
    printf("budget %lld\n", (long long)fzmode_budget(r));
    printf("hash %s\n", fzmode_ok(r) ? fzmode_hash(r) : "-");
    printf("share %s\n", fzmode_ok(r) ? fzmode_share_code(r) : "-");
    if (fzmode_ok(r)) {
        const unsigned char* p = fzmode_package(r, &n);
        fputs("package ", stdout);
        for (i = 0; i < n; i++) printf("%02x", p[i]);
        putchar('\n');
        if (start) {
            const char* json = fzmode_start_json(r, NULL, -1, NULL, -1);
            const char* rules = fzmode_terms_rules_json(r, NULL, -1);
            fzmode_result* back = fzmode_read(p, n);
            printf("start %s\n", json ? json : fzmode_refusal(r));
            printf("rules %s\n", rules ? rules : "-");
            printf("read %s\n", fzmode_ok(back) ? fzmode_hash(back) : fzmode_error(back, 0, NULL, NULL));
            fzmode_free(back);
        }
        if (out_path) {
            FILE* f = fopen(out_path, "wb");
            if (!f || fwrite(p, 1, n, f) != n) fprintf(stderr, "fzmodec: cannot write %s\n", out_path);
            if (f) fclose(f);
        }
    } else {
        puts("package -");
    }
    fzmode_free(r);
}

int main(int argc, char** argv) {
    int i, stdin_list = 0;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--library") == 0 && i + 1 < argc) {
            library_text = read_file(argv[++i], &library_length);
            if (!library_text) {
                fprintf(stderr, "fzmodec: cannot read %s\n", argv[i]);
                return 2;
            }
        } else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) {
            out_path = argv[++i];
        } else if (strcmp(argv[i], "--start") == 0) {
            start = 1;
        } else if (strcmp(argv[i], "--stdin-list") == 0) {
            stdin_list = 1;
        } else {
            one(argv[i]);
        }
    }
    if (stdin_list) {
        char line[4096];
        while (fgets(line, sizeof line, stdin)) {
            size_t n = strlen(line);
            while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
            if (n) one(line);
        }
    }
    return 0;
}
