/* app_report.c: the start report (app_report.h). A fixed table of rows, each claimed by an atomic counter, written by
 * its caller and published; its log line written once by the caller or by app_report_log_ready, whichever first.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_report.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

uint64_t app_frame_number(void);   /* app_main.c: shown frames so far (0 before the first) */

enum { ROWS = 48, UNIT = 16, DECIDED = 96, WHY = 480 };
typedef struct {
    char unit[UNIT], decided[DECIDED], why[WHY];
    int first_frame;   /* said after the first frame began: a unit that decides lazily, at its first frame */
    int ready;         /* published (release) */
    int logged;        /* its log line written (exchanged) */
} report_row;
static report_row s_rows[ROWS];
static int s_next;          /* rows claimed */
static int s_log_ready;     /* the log has its place */
static int s_dropped;       /* rows past the table */

static void copy(char *to, size_t n, const char *from)
{
    size_t k = 0;
    for (; from && from[k] && k + 1 < n; k++)
        to[k] = from[k] == '\n' || from[k] == '\r' ? ' ' : from[k];   /* (one line each) */
    to[k] = 0;
}

static void log_row(report_row *r)
{
    if (__atomic_exchange_n(&r->logged, 1, __ATOMIC_SEQ_CST))
        return;
    char line[UNIT + DECIDED + WHY + 32];
    snprintf(line, sizeof line, "start: %s: %s: %s\n", r->unit, r->decided, r->why);
    fputs(line, stderr);   /* (one write: never two threads' lines interleaved, as app_say) */
}

static report_row *claim(void)
{
    const int i = __atomic_fetch_add(&s_next, 1, __ATOMIC_SEQ_CST);
    if (i < ROWS)
        return &s_rows[i];
    if (__atomic_fetch_add(&s_dropped, 1, __ATOMIC_SEQ_CST) == 0)
        fputs("start: report: the table is full (48 rows): later rows are not kept (app_report.c ROWS)\n", stderr);
    return NULL;
}

static void publish(report_row *r)
{
    r->first_frame = app_frame_number() > 0;
    __atomic_store_n(&r->ready, 1, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&s_log_ready, __ATOMIC_SEQ_CST))
        log_row(r);
}

void app_report(const char *unit, const char *decided, const char *why_fmt, ...)
{
    report_row *r = claim();
    if (!r)
        return;
    copy(r->unit, sizeof r->unit, unit);
    copy(r->decided, sizeof r->decided, decided);
    va_list ap;
    va_start(ap, why_fmt);
    char why[WHY];
    const int n = vsnprintf(why, sizeof why, why_fmt, ap);
    va_end(ap);
    if (n >= (int)sizeof why)
        memcpy(why + sizeof why - 4, "...", 4);   /* (bounded: the cut said) */
    copy(r->why, sizeof r->why, why);
    publish(r);
}

void app_report_text(const char *unit, const char *decided, const char *why)
{
    app_report(unit, decided, "%s", why ? why : "");
}

void app_report_log_ready(void)
{
    __atomic_store_n(&s_log_ready, 1, __ATOMIC_SEQ_CST);
    const int n = __atomic_load_n(&s_next, __ATOMIC_SEQ_CST);
    for (int i = 0; i < n && i < ROWS; i++)
        if (__atomic_load_n(&s_rows[i].ready, __ATOMIC_SEQ_CST))
            log_row(&s_rows[i]);
}

int app_report_rows(void)
{
    int k = 0;
    const int n = __atomic_load_n(&s_next, __ATOMIC_ACQUIRE);
    for (int i = 0; i < n && i < ROWS; i++)
        k += __atomic_load_n(&s_rows[i].ready, __ATOMIC_ACQUIRE) != 0;
    return k;
}

/* JSON text of S (a string's inside), counted whole, written while it fits */
static size_t put(char *out, size_t cap, size_t at, const char *s, int quote)
{
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        char esc[8];
        const char *w = esc;
        if (quote && (*p == '"' || *p == '\\'))
            esc[0] = '\\', esc[1] = (char)*p, esc[2] = 0;
        else if (quote && *p < 0x20)
            snprintf(esc, sizeof esc, "\\u%04x", *p);
        else
            esc[0] = (char)*p, esc[1] = 0;
        for (; *w; w++, at++)
            if (at + 1 < cap)
                out[at] = *w;
    }
    return at;
}

size_t app_report_json(char *out, size_t cap)
{
    size_t at = put(out, cap, 0, "[", 0);
    const int n = __atomic_load_n(&s_next, __ATOMIC_ACQUIRE);
    int k = 0;
    for (int i = 0; i < n && i < ROWS; i++) {
        const report_row *r = &s_rows[i];
        if (!__atomic_load_n(&r->ready, __ATOMIC_ACQUIRE))
            continue;
        at = put(out, cap, at, k++ ? ",{\"unit\":\"" : "{\"unit\":\"", 0);
        at = put(out, cap, at, r->unit, 1);
        at = put(out, cap, at, "\",\"decided\":\"", 0);
        at = put(out, cap, at, r->decided, 1);
        at = put(out, cap, at, "\",\"why\":\"", 0);
        at = put(out, cap, at, r->why, 1);
        at = put(out, cap, at, r->first_frame ? "\",\"at\":\"first frame\"}" : "\",\"at\":\"start\"}", 0);
    }
    at = put(out, cap, at, "]", 0);
    if (cap)
        out[at < cap ? at : cap - 1] = 0;
    return at;
}
