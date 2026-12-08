/* app_driver_proto.c: the driver's wire protocol as pure functions over bytes (app_driver_proto.h says what and why).
 * Nothing here keeps state between calls, opens a file, reads the clock or the environment, or touches the program.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_driver_proto.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void app_sha1_hex(const void *data, uint64_t size, char hex[41]);   /* app_sha1.c */

/* ---- framing ---- */
/* the length of the UTF-8 sequence at b (RFC 3629: no overlong form, no surrogate, nothing past U+10FFFF), 0 none */
static size_t utf8_len(const unsigned char *b, size_t n)
{
    const unsigned c = b[0];
    if (c < 0x80)
        return 1;
    size_t k;
    unsigned lo = 0x80, hi = 0xBF;
    if (c >= 0xC2 && c <= 0xDF)
        k = 2;
    else if (c >= 0xE0 && c <= 0xEF) {
        k = 3;
        if (c == 0xE0)
            lo = 0xA0;
        else if (c == 0xED)
            hi = 0x9F;
    } else if (c >= 0xF0 && c <= 0xF4) {
        k = 4;
        if (c == 0xF0)
            lo = 0x90;
        else if (c == 0xF4)
            hi = 0x8F;
    } else
        return 0;
    if (n < k || b[1] < lo || b[1] > hi)
        return 0;
    for (size_t i = 2; i < k; i++)
        if (b[i] < 0x80 || b[i] > 0xBF)
            return 0;
    return k;
}

int adp_line_check(const char *b, size_t n)
{
    if (n > ADP_LINE_MOST)
        return ADP_LINE_LONG;
    const unsigned char *u = (const unsigned char *)b;
    for (size_t i = 0; i < n;) {
        if (u[i] == 0)
            return ADP_LINE_NUL;
        const size_t k = utf8_len(u + i, n - i);
        if (!k)
            return ADP_LINE_UTF8;
        i += k;
    }
    return ADP_LINE_OK;
}

const char *adp_line_why(int code)
{
    switch (code) {
    case ADP_LINE_UTF8: return "the line is not UTF-8";
    case ADP_LINE_NUL: return "the line holds a NUL byte";
    case ADP_LINE_LONG: return "the line is longer than 64 KiB";
    default: return "the line is well formed";
    }
}

/* ---- JSON: the reader ---- */
static void *arena_take(adp_arena *a, size_t n)
{
    n = (n + 7) & ~(size_t)7;
    if (!a || !a->mem || a->cap - a->used < n)
        return NULL;
    void *p = a->mem + a->used;
    a->used += n;
    return p;
}

typedef struct {
    const char *s;
    size_t n, at;
    adp_arena *a;
    char *why;
    size_t why_n;
    int failed;
} reader;

static void fail(reader *r, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void fail(reader *r, const char *fmt, ...)
{
    if (r->failed)
        return;
    r->failed = 1;
    if (r->why && r->why_n) {
        va_list ap;
        va_start(ap, fmt);
        char w[200];
        vsnprintf(w, sizeof w, fmt, ap);
        va_end(ap);
        snprintf(r->why, r->why_n, "%s (at byte %zu)", w, r->at);
    }
}
static void space(reader *r)
{
    while (r->at < r->n && (r->s[r->at] == ' ' || r->s[r->at] == '\t' || r->s[r->at] == '\n' || r->s[r->at] == '\r'))
        r->at++;
}
static adj *node(reader *r, adj_kind k)
{
    adj *v = (adj *)arena_take(r->a, sizeof *v);
    if (!v) {
        fail(r, "the line holds too many values");
        return NULL;
    }
    memset(v, 0, sizeof *v);
    v->kind = k;
    return v;
}
static int hex4(const char *p, unsigned *out)
{
    unsigned v = 0;
    for (int i = 0; i < 4; i++) {
        const char c = p[i];
        v <<= 4;
        if (c >= '0' && c <= '9')
            v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f')
            v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            v |= (unsigned)(c - 'A' + 10);
        else
            return 0;
    }
    *out = v;
    return 1;
}
static size_t put_utf8(char *o, unsigned cp)
{
    if (cp < 0x80)
        return o[0] = (char)cp, 1;
    if (cp < 0x800)
        return o[0] = (char)(0xC0 | cp >> 6), o[1] = (char)(0x80 | (cp & 0x3F)), 2;
    if (cp < 0x10000)
        return o[0] = (char)(0xE0 | cp >> 12), o[1] = (char)(0x80 | (cp >> 6 & 0x3F)), o[2] = (char)(0x80 | (cp & 0x3F)), 3;
    o[0] = (char)(0xF0 | cp >> 18), o[1] = (char)(0x80 | (cp >> 12 & 0x3F)), o[2] = (char)(0x80 | (cp >> 6 & 0x3F));
    o[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}
/* a string at r->at (its opening quote): into the arena, NUL-ended */
static int read_string(reader *r, const char **out, size_t *len, int *has_nul)
{
    const size_t from = ++r->at;
    /* its decoded size is at most its written size */
    size_t end = from;
    while (end < r->n && r->s[end] != '"') {
        if (r->s[end] == '\\')
            end++;
        end++;
    }
    if (end >= r->n) {
        fail(r, "a string is not closed");
        return -1;
    }
    char *o = (char *)arena_take(r->a, end - from + 1);
    if (!o) {
        fail(r, "the line holds too much text");
        return -1;
    }
    size_t k = 0;
    *has_nul = 0;
    while (r->at < r->n) {
        const unsigned char c = (unsigned char)r->s[r->at];
        if (c == '"') {
            r->at++;
            o[k] = 0;
            *out = o, *len = k;
            return 0;
        }
        if (c < 0x20) {
            fail(r, "a control character in a string");
            return -1;
        }
        if (c == '\\') {
            if (r->at + 1 >= r->n) {
                fail(r, "a string is not closed");
                return -1;
            }
            const char e = r->s[r->at + 1];
            r->at += 2;
            switch (e) {
            case '"': o[k++] = '"'; break;
            case '\\': o[k++] = '\\'; break;
            case '/': o[k++] = '/'; break;
            case 'b': o[k++] = '\b'; break;
            case 'f': o[k++] = '\f'; break;
            case 'n': o[k++] = '\n'; break;
            case 'r': o[k++] = '\r'; break;
            case 't': o[k++] = '\t'; break;
            case 'u': {
                unsigned cp;
                if (r->at + 4 > r->n || !hex4(r->s + r->at, &cp)) {
                    fail(r, "a \\u escape without four hex digits");
                    return -1;
                }
                r->at += 4;
                if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    fail(r, "a \\u escape of a low surrogate alone");
                    return -1;
                }
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    unsigned lo;
                    if (r->at + 6 > r->n || r->s[r->at] != '\\' || r->s[r->at + 1] != 'u' || !hex4(r->s + r->at + 2, &lo) ||
                        lo < 0xDC00 || lo > 0xDFFF) {
                        fail(r, "a \\u escape of a high surrogate alone");
                        return -1;
                    }
                    r->at += 6;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                }
                if (cp == 0)
                    *has_nul = 1;
                k += put_utf8(o + k, cp);   /* (6 or 12 bytes written: at most 4 out) */
                break;
            }
            default:
                fail(r, "a string's escape \\%c is not JSON's", (unsigned char)e >= 0x20 && (unsigned char)e < 0x7F ? e : '?');
                return -1;
            }
            continue;
        }
        const size_t u = utf8_len((const unsigned char *)r->s + r->at, r->n - r->at);
        if (!u) {
            fail(r, "a string is not UTF-8");
            return -1;
        }
        memcpy(o + k, r->s + r->at, u);
        k += u, r->at += u;
    }
    fail(r, "a string is not closed");
    return -1;
}
static int is_digit(char c) { return c >= '0' && c <= '9'; }
static adj *read_number(reader *r)
{
    const size_t from = r->at;
    int frac = 0;
    if (r->at < r->n && r->s[r->at] == '-')
        r->at++;
    if (r->at >= r->n || !is_digit(r->s[r->at])) {
        fail(r, "not a JSON value");
        return NULL;
    }
    if (r->s[r->at] == '0')
        r->at++;
    else
        while (r->at < r->n && is_digit(r->s[r->at]))
            r->at++;
    if (r->at < r->n && r->s[r->at] == '.') {
        frac = 1, r->at++;
        if (r->at >= r->n || !is_digit(r->s[r->at])) {
            fail(r, "a number with no digit after its point");
            return NULL;
        }
        while (r->at < r->n && is_digit(r->s[r->at]))
            r->at++;
    }
    if (r->at < r->n && (r->s[r->at] == 'e' || r->s[r->at] == 'E')) {
        frac = 1, r->at++;
        if (r->at < r->n && (r->s[r->at] == '+' || r->s[r->at] == '-'))
            r->at++;
        if (r->at >= r->n || !is_digit(r->s[r->at])) {
            fail(r, "a number with no digit in its exponent");
            return NULL;
        }
        while (r->at < r->n && is_digit(r->s[r->at]))
            r->at++;
    }
    const size_t len = r->at - from;
    if (len > 400) {
        fail(r, "a number of %zu characters", len);
        return NULL;
    }
    char t[404];
    memcpy(t, r->s + from, len);
    t[len] = 0;
    const double d = strtod(t, NULL);
    if (!isfinite(d)) {
        fail(r, "a number too large to be one");
        return NULL;
    }
    adj *v = node(r, ADJ_NUM);
    if (!v)
        return NULL;
    v->num = d;
    if (!frac) {
        /* an integer: exact when it has at most 16 digits (then |v| < 10^16 < 2^54) and |v| <= 2^53 */
        const size_t digits = len - (t[0] == '-');
        if (digits <= 16 && fabs(d) <= 9007199254740992.0)
            v->is_int = 1, v->i = strtoll(t, NULL, 10);
    }
    return v;
}
static adj *read_value(reader *r, int depth);
static adj *read_container(reader *r, int depth, int obj)
{
    adj *v = node(r, obj ? ADJ_OBJ : ADJ_ARR);
    if (!v)
        return NULL;
    r->at++;
    space(r);
    const char close = obj ? '}' : ']';
    if (r->at < r->n && r->s[r->at] == close) {
        r->at++;
        return v;
    }
    adj **tail = &v->first;
    for (;;) {
        const char *key = NULL;
        size_t key_len = 0;
        if (obj) {
            space(r);
            if (r->at >= r->n || r->s[r->at] != '"') {
                fail(r, "an object's member has no name");
                return NULL;
            }
            int nul;
            if (read_string(r, &key, &key_len, &nul) != 0)
                return NULL;
            if (nul) {
                fail(r, "a member's name holds a NUL");
                return NULL;
            }
            for (const adj *m = v->first; m; m = m->next)
                if (m->key_len == key_len && !memcmp(m->key, key, key_len)) {
                    fail(r, "the member \"%.60s\" is given twice", key);
                    return NULL;
                }
            space(r);
            if (r->at >= r->n || r->s[r->at] != ':') {
                fail(r, "a member's name with no ':' after it");
                return NULL;
            }
            r->at++;
        }
        adj *item = read_value(r, depth + 1);
        if (!item)
            return NULL;
        item->key = key, item->key_len = key_len;
        *tail = item, tail = &item->next;
        v->n++;
        space(r);
        if (r->at >= r->n) {
            fail(r, obj ? "an object is not closed" : "an array is not closed");
            return NULL;
        }
        if (r->s[r->at] == close) {
            r->at++;
            return v;
        }
        if (r->s[r->at] != ',') {
            fail(r, obj ? "an object's members without a ',' between them" : "an array's items without a ',' between them");
            return NULL;
        }
        r->at++;
    }
}
static int word(reader *r, const char *w)
{
    const size_t k = strlen(w);
    if (r->n - r->at >= k && !memcmp(r->s + r->at, w, k)) {
        r->at += k;
        return 1;
    }
    return 0;
}
static adj *read_value(reader *r, int depth)
{
    space(r);
    if (depth > ADP_DEPTH) {
        fail(r, "nested deeper than %d", ADP_DEPTH);
        return NULL;
    }
    if (r->at >= r->n) {
        fail(r, "a value is missing");
        return NULL;
    }
    const char c = r->s[r->at];
    if (c == '{' || c == '[')
        return read_container(r, depth, c == '{');
    if (c == '"') {
        adj *v = node(r, ADJ_STR);
        if (!v || read_string(r, &v->s, &v->len, &v->has_nul) != 0)
            return NULL;
        return v;
    }
    if (word(r, "true") || word(r, "false")) {
        adj *v = node(r, ADJ_BOOL);
        if (v)
            v->b = c == 't';
        return v;
    }
    if (word(r, "null"))
        return node(r, ADJ_NULL);
    return read_number(r);
}

int adj_parse(const char *text, size_t n, adp_arena *a, adj **out, char *why, size_t why_n)
{
    reader r = {text, n, 0, a, why, why_n, 0};
    if (why && why_n)
        why[0] = 0;
    adj *v = read_value(&r, 0);
    if (v) {
        space(&r);
        if (r.at != n)
            fail(&r, "text after the value");
    }
    if (r.failed || !v)
        return -1;
    *out = v;
    return 0;
}

const adj *adj_get(const adj *obj, const char *key)
{
    if (!obj || obj->kind != ADJ_OBJ)
        return NULL;
    const size_t k = strlen(key);
    for (const adj *m = obj->first; m; m = m->next)
        if (m->key_len == k && !memcmp(m->key, key, k))
            return m;
    return NULL;
}

const char *adj_kind_name(adj_kind k)
{
    static const char *const names[] = {"null", "a bool", "a number", "a string", "an array", "an object"};
    return (unsigned)k < 6 ? names[k] : "?";
}

/* ---- JSON: the writer ---- */
void ao_init(adp_out *o) { memset(o, 0, sizeof *o); }
void ao_free(adp_out *o)
{
    free(o->b);
    memset(o, 0, sizeof *o);
}
void ao_clear(adp_out *o) { o->n = 0, o->over = 0, o->failed = 0; }
static int ao_room(adp_out *o, size_t k)
{
    if (o->over || o->failed)
        return 0;
    if (o->n + k + 1 > ADP_OUT_MOST) {
        o->over = 1;
        return 0;
    }
    if (o->n + k + 1 > o->cap) {
        size_t c = o->cap ? o->cap : 4096;
        while (c < o->n + k + 1)
            c *= 2;
        if (c > ADP_OUT_MOST)
            c = ADP_OUT_MOST;
        char *nb = (char *)realloc(o->b, c);
        if (!nb) {
            o->failed = 1;
            return 0;
        }
        o->b = nb, o->cap = c;
    }
    return 1;
}
void ao_rawn(adp_out *o, const char *s, size_t n)
{
    if (!ao_room(o, n))
        return;
    memcpy(o->b + o->n, s, n);
    o->n += n;
    o->b[o->n] = 0;
}
void ao_raw(adp_out *o, const char *s) { ao_rawn(o, s, strlen(s)); }
void ao_strn(adp_out *o, const char *s, size_t n)
{
    ao_raw(o, "\"");
    const unsigned char *u = (const unsigned char *)s;
    for (size_t i = 0; i < n;) {
        const unsigned char c = u[i];
        char esc[8];
        if (c == '"' || c == '\\') {
            esc[0] = '\\', esc[1] = (char)c;
            ao_rawn(o, esc, 2);
            i++;
        } else if (c < 0x20 || c == 0x7F) {
            snprintf(esc, sizeof esc, "\\u%04x", c);
            ao_rawn(o, esc, 6);
            i++;
        } else if (c < 0x80) {   /* (a run of plain ASCII in one copy) */
            size_t j = i + 1;
            while (j < n && u[j] >= 0x20 && u[j] < 0x7F && u[j] != '"' && u[j] != '\\')
                j++;
            ao_rawn(o, s + i, j - i), i = j;
        } else {
            const size_t k = utf8_len(u + i, n - i);
            if (k)
                ao_rawn(o, s + i, k), i += k;
            else
                ao_raw(o, "\\ufffd"), i++;
        }
    }
    ao_raw(o, "\"");
}
void ao_str(adp_out *o, const char *s) { ao_strn(o, s ? s : "", s ? strlen(s) : 0); }
void ao_int(adp_out *o, long long v)
{
    char t[32];
    snprintf(t, sizeof t, "%lld", v);
    ao_raw(o, t);
}
void ao_num(adp_out *o, double v)
{
    if (!isfinite(v)) {
        ao_raw(o, "null");
        return;
    }
    if (v == floor(v) && fabs(v) < 9007199254740992.0) {
        ao_int(o, (long long)v);
        return;
    }
    char t[40];
    for (int p = 1; p <= 17; p++) {   /* the shortest that reads back */
        snprintf(t, sizeof t, "%.*g", p, v);
        if (strtod(t, NULL) == v)
            break;
    }
    ao_raw(o, t);
}
void ao_bool(adp_out *o, int v) { ao_raw(o, v ? "true" : "false"); }
void ao_json(adp_out *o, const adj *v)
{
    if (!v) {
        ao_raw(o, "null");
        return;
    }
    switch (v->kind) {
    case ADJ_NULL: ao_raw(o, "null"); break;
    case ADJ_BOOL: ao_bool(o, v->b); break;
    case ADJ_NUM:
        if (v->is_int)
            ao_int(o, v->i);
        else
            ao_num(o, v->num);
        break;
    case ADJ_STR: ao_strn(o, v->s, v->len); break;
    case ADJ_ARR:
    case ADJ_OBJ:
        ao_raw(o, v->kind == ADJ_ARR ? "[" : "{");
        for (const adj *m = v->first; m; m = m->next) {
            if (m != v->first)
                ao_raw(o, ",");
            if (v->kind == ADJ_OBJ)
                ao_strn(o, m->key, m->key_len), ao_raw(o, ":");
            ao_json(o, m);
        }
        ao_raw(o, v->kind == ADJ_ARR ? "]" : "}");
        break;
    }
}

/* ---- the handshake ---- */
int adp_is_hex(const char *s, size_t n)
{
    if (!s || strlen(s) != n)
        return 0;
    for (size_t i = 0; i < n; i++)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f')))
            return 0;
    return 1;
}
static int hexval(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
int adp_key_parse(const char *hex, uint8_t key[32])
{
    if (!hex || strlen(hex) != 64)
        return -1;
    for (int i = 0; i < 32; i++) {
        const int a = hexval(hex[2 * i]), b = hexval(hex[2 * i + 1]);
        if (a < 0 || b < 0)
            return -1;
        key[i] = (uint8_t)(a << 4 | b);
    }
    return 0;
}
static void sha1_raw(const void *data, size_t n, uint8_t out[20])
{
    char hex[41];
    app_sha1_hex(data, n, hex);
    for (int i = 0; i < 20; i++)
        out[i] = (uint8_t)(hexval(hex[2 * i]) << 4 | hexval(hex[2 * i + 1]));
}
void adp_hmac_hex(const uint8_t key[32], const char *msg, size_t n, char hex[41])
{
    /* RFC 2104 with a key shorter than SHA-1's block: K padded with zeros to 64 bytes */
    enum { MSG_MOST = 1024 };
    static const char digits[] = "0123456789abcdef";
    uint8_t buf[64 + MSG_MOST], inner[20];
    if (n > MSG_MOST)
        n = MSG_MOST;   /* (the handshake's texts are a few dozen bytes) */
    for (int i = 0; i < 64; i++)
        buf[i] = (uint8_t)((i < 32 ? key[i] : 0) ^ 0x36);
    memcpy(buf + 64, msg, n);
    sha1_raw(buf, 64 + n, inner);
    for (int i = 0; i < 64; i++)
        buf[i] = (uint8_t)((i < 32 ? key[i] : 0) ^ 0x5C);
    memcpy(buf + 64, inner, 20);
    uint8_t outer[20];
    sha1_raw(buf, 84, outer);
    for (int i = 0; i < 20; i++)
        hex[2 * i] = digits[outer[i] >> 4], hex[2 * i + 1] = digits[outer[i] & 15];
    hex[40] = 0;
    memset(buf, 0, sizeof buf);
}
int adp_equal_ct(const char *a, const char *b, size_t n)
{
    volatile unsigned char d = 0;
    for (size_t i = 0; i < n; i++)
        d |= (unsigned char)(a[i] ^ b[i]);
    return d == 0;
}

static int members_only(const adj *o, const char *const *allowed, char *why, size_t why_n)
{
    for (const adj *m = o->first; m; m = m->next) {
        int ok = 0;
        for (int i = 0; allowed[i]; i++)
            ok |= !strcmp(m->key, allowed[i]);
        if (!ok) {
            snprintf(why, why_n, "the member \"%.60s\" is not the handshake's", m->key);
            return 0;
        }
    }
    return 1;
}
int adp_hello_parse(const char *line, size_t n, adp_arena *a, int *proto, char nonce[33], char *why, size_t why_n)
{
    adj *v;
    a->used = 0;
    if (adp_line_check(line, n) != ADP_LINE_OK) {
        snprintf(why, why_n, "%s", adp_line_why(adp_line_check(line, n)));
        return -1;
    }
    if (adj_parse(line, n, a, &v, why, why_n) != 0)
        return -1;
    static const char *const allowed[] = {"driver", "proto", "nonce", 0};
    if (v->kind != ADJ_OBJ) {
        snprintf(why, why_n, "the client's first line is not an object");
        return -1;
    }
    if (!members_only(v, allowed, why, why_n))
        return -1;
    const adj *d = adj_get(v, "driver"), *p = adj_get(v, "proto"), *nc = adj_get(v, "nonce");
    if (!d || d->kind != ADJ_STR || strcmp(d->s, "piconet") != 0) {
        snprintf(why, why_n, "the client's first line has no \"driver\":\"piconet\"");
        return -1;
    }
    if (!p || p->kind != ADJ_NUM || !p->is_int || p->i < 0 || p->i > 1000000) {
        snprintf(why, why_n, "the client's first line has no whole \"proto\"");
        return -1;
    }
    if (!nc || nc->kind != ADJ_STR || !adp_is_hex(nc->s, 32)) {
        snprintf(why, why_n, "the client's nonce is not 32 lower-case hex digits");
        return -1;
    }
    *proto = (int)p->i;
    memcpy(nonce, nc->s, 33);
    return 0;
}
int adp_auth_parse(const char *line, size_t n, adp_arena *a, char mac[41], char *why, size_t why_n)
{
    adj *v;
    a->used = 0;
    if (adp_line_check(line, n) != ADP_LINE_OK) {
        snprintf(why, why_n, "%s", adp_line_why(adp_line_check(line, n)));
        return -1;
    }
    if (adj_parse(line, n, a, &v, why, why_n) != 0)
        return -1;
    static const char *const top[] = {"auth", 0}, *const in[] = {"mac", 0};
    const adj *au = v->kind == ADJ_OBJ ? adj_get(v, "auth") : NULL;
    if (!au || au->kind != ADJ_OBJ || !members_only(v, top, why, why_n) || !members_only(au, in, why, why_n)) {
        if (!why[0] || !strstr(why, "member"))
            snprintf(why, why_n, "the client's second line is not {\"auth\":{\"mac\":...}}");
        return -1;
    }
    const adj *m = adj_get(au, "mac");
    if (!m || m->kind != ADJ_STR || !adp_is_hex(m->s, 40)) {
        snprintf(why, why_n, "the client's MAC is not 40 lower-case hex digits");
        return -1;
    }
    memcpy(mac, m->s, 41);
    return 0;
}

/* ---- names ---- */
static const char *const s_cmds[ADP_CMD_COUNT] = {"ping", "clock", "advance", "pad.plug", "pad.unplug", "pad", "key", "text",
                                                  "mouse", "tree", "wait", "state", "report", "shot", "quit"};
const char *adp_cmd_name(adp_cmd c) { return (unsigned)c < ADP_CMD_COUNT ? s_cmds[c] : "?"; }
static const char *const s_buttons[ADP_BUTTON_COUNT] = {"a", "b", "x", "y", "back", "guide", "start", "ls", "rs", "lb", "rb",
                                                        "dup", "ddown", "dleft", "dright"};
const char *adp_button_name(int b) { return b >= 0 && b < ADP_BUTTON_COUNT ? s_buttons[b] : "?"; }
static const char *const s_pad_types[ADP_PAD_TYPES] = {"xbox", "playstation", "switch", "gamecube", "steam"};
const char *adp_pad_type_name(int t) { return t >= 0 && t < ADP_PAD_TYPES ? s_pad_types[t] : "?"; }
#define K(name, vk, scan, ext, sdlk, sdlscan) name,
#include "app_driver_keys.h"
static const char *const s_keys[] = {APP_DRIVER_KEYS};
#undef K
int adp_key_count(void) { return (int)(sizeof s_keys / sizeof s_keys[0]); }
const char *adp_key_name(int k) { return k >= 0 && k < adp_key_count() ? s_keys[k] : "?"; }
static const char *const s_ops[] = {"==", "!=", "<", "<=", ">", ">="};
const char *adp_op_name(int op) { return op >= 0 && op < 6 ? s_ops[op] : "?"; }
int adp_op_num(int op, double a, double b)
{
    switch (op) {
    case ADP_OP_EQ: return a == b;
    case ADP_OP_NE: return a != b;
    case ADP_OP_LT: return a < b;
    case ADP_OP_LE: return a <= b;
    case ADP_OP_GT: return a > b;
    case ADP_OP_GE: return a >= b;
    default: return 0;
    }
}
/* the roles and the states a node can have (PROTOCOL.md "The tree"; "unnamed" a hit region no page named) */
static const char *const s_roles[] = {"page", "dialog", "panel", "tab", "list", "item", "row", "button", "switch", "choice",
                                      "stepper", "slider", "range", "field", "slot", "pip", "card", "text", "image", "meter",
                                      "hud", "unnamed", 0};
static const char *const s_states[] = {"focused", "selected", "checked", "disabled", "open", "editing", "busy", 0};
/* the members of `state` a condition may name (PROTOCOL.md "State"; a member the program does not read yet is false in
 * a wait, with the reason) */
static const char *const s_state_paths[] = {
    "frame", "frames.shown", "frames.steps", "scene.kind", "scene.course", "scene.loading", "race.on", "race.online",
    "race.demo", "race.lap", "race.laps", "race.laps_done", "race.seat", "race.machine", "race.custom", "race.pilot",
    "race.place", "race.racers", "race.speed",
    "race.finished", "race.out", "race.paused", "race.mines_off", "race.mines_back", "race.followed", "perf.frame_ms_mean",
    "perf.frame_ms_max", "perf.long_frames", "perf.since",
    "sound.music", "sound.music_gain", "sound.host_music_gain", "sound.effects_gain", "sound.level", "sound.music_voices",
    "sound.music_track", "sound.music_played", "sound.music_lists", "sound.music_stalls", "sound.music_jumps", "sound.deck_s", "sound.host_track",
    "sound.game_level", "sound.game_out", "sound.game_held", "sound.frames_out",
    "mem.host_mb", "mem.commit_mb", "mem.images", "mem.images_pool", "game_options.state", "game_options.sub",
    "game_options.game_2d", 0};
static int in_list(const char *s, const char *const *l)
{
    for (int i = 0; l[i]; i++)
        if (!strcmp(s, l[i]))
            return 1;
    return 0;
}
static void list_words(char *o, size_t n, const char *const *l, int count)
{
    size_t k = 0;
    o[0] = 0;
    for (int i = 0; (count < 0 ? l[i] != NULL : i < count) && k + 2 < n; i++)
        k += (size_t)snprintf(o + k, n - k, "%s%s", i ? " " : "", l[i]);
}

/* ---- requests ---- */
static int err(adp_err *e, const char *code, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static int err(adp_err *e, const char *code, const char *fmt, ...)
{
    snprintf(e->code, sizeof e->code, "%s", code);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(e->message, sizeof e->message, fmt, ap);
    va_end(ap);
    return -1;
}
static int want_int(const adj *v, const char *name, long long lo, long long hi, long long *out, adp_err *e)
{
    if (v->kind != ADJ_NUM || !v->is_int)
        return err(e, "bad-value", "\"%s\" must be a whole number, not %s", name, v->kind == ADJ_NUM ? "a fraction" : adj_kind_name(v->kind));
    if (v->i < lo || v->i > hi)
        return err(e, "bad-value", "\"%s\" must be %lld..%lld, not %lld", name, lo, hi, v->i);
    *out = v->i;
    return 0;
}
static int want_num(const adj *v, const char *name, double lo, double hi, float *out, adp_err *e)
{
    if (v->kind != ADJ_NUM)
        return err(e, "bad-value", "\"%s\" must be a number, not %s", name, adj_kind_name(v->kind));
    if (!(v->num >= lo && v->num <= hi))
        return err(e, "bad-value", "\"%s\" must be %g..%g, not %g", name, lo, hi, v->num);
    *out = (float)v->num;
    return 0;
}
static int want_bool(const adj *v, const char *name, int *out, adp_err *e)
{
    if (v->kind != ADJ_BOOL)
        return err(e, "bad-value", "\"%s\" must be true or false, not %s", name, adj_kind_name(v->kind));
    *out = v->b;
    return 0;
}
static int want_str(const adj *v, const char *name, const char **out, adp_err *e)
{
    if (v->kind != ADJ_STR)
        return err(e, "bad-value", "\"%s\" must be a string, not %s", name, adj_kind_name(v->kind));
    if (v->has_nul)
        return err(e, "bad-value", "\"%s\" holds a NUL", name);
    *out = v->s;
    return 0;
}
static int want_word(const adj *v, const char *name, const char *const *words, int count, int *out, adp_err *e)
{
    const char *s;
    if (want_str(v, name, &s, e) != 0)
        return -1;
    for (int i = 0; count < 0 ? words[i] != NULL : i < count; i++)
        if (!strcmp(s, words[i])) {
            *out = i;
            return 0;
        }
    char l[400];
    list_words(l, sizeof l, words, count);
    return err(e, "bad-value", "\"%s\" is \"%.40s\", not one of: %s", name, s, l);
}
static int unknown(const adj *m, adp_cmd c, const char *const *allowed, adp_err *e)
{
    char l[300];
    list_words(l, sizeof l, allowed, -1);
    return err(e, "unknown-member", "the member \"%.60s\" is not one of %s's (%s)", m->key, adp_cmd_name(c), l[0] ? l : "none");
}

static int parse_loc(const adj *v, const char *name, adp_loc *loc, adp_err *e)
{
    memset(loc, 0, sizeof *loc);
    if (v->kind != ADJ_OBJ)
        return err(e, "bad-value", "\"%s\" must be a locator (an object), not %s", name, adj_kind_name(v->kind));
    if (!v->n)
        return err(e, "bad-value", "\"%s\" is an empty locator: give id, or role, label, label_has, under", name);
    for (const adj *m = v->first; m; m = m->next) {
        const char **slot = !strcmp(m->key, "id") ? &loc->id : !strcmp(m->key, "role") ? &loc->role
                            : !strcmp(m->key, "label") ? &loc->label : !strcmp(m->key, "label_has") ? &loc->label_has
                            : !strcmp(m->key, "under") ? &loc->under : NULL;
        if (!slot)
            return err(e, "unknown-member", "the locator's member \"%.60s\" is not one of id role label label_has under", m->key);
        if (want_str(m, m->key, slot, e) != 0)
            return -1;
    }
    if (loc->role && !in_list(loc->role, s_roles)) {
        char l[400];
        list_words(l, sizeof l, s_roles, -1);
        return err(e, "bad-value", "the role \"%.40s\" is not one of: %s", loc->role, l);
    }
    return 0;
}
static int parse_states(const adj *v, const char *name, adp_arena *a, const char ***out, int *n, adp_err *e)
{
    if (v->kind != ADJ_ARR)
        return err(e, "bad-value", "\"%s\" must be an array of states, not %s", name, adj_kind_name(v->kind));
    const char **l = (const char **)arena_take(a, sizeof *l * (size_t)(v->n + 1));
    if (!l)
        return err(e, "bad-value", "\"%s\": too many", name);
    int k = 0;
    for (const adj *m = v->first; m; m = m->next) {
        int w;
        if (want_word(m, name, s_states, -1, &w, e) != 0)
            return -1;
        l[k++] = s_states[w];
    }
    *out = l, *n = k;
    return 0;
}
static int parse_op(const adj *o, int *op, adp_err *e)
{
    const adj *v = adj_get(o, "op");
    if (!v)
        return err(e, "bad-value", "the condition has no \"op\" (one of == != < <= > >=)");
    return want_word(v, "op", s_ops, 6, op, e);
}
static int parse_cond(const adj *v, adp_arena *a, adp_cond *c, int depth, adp_err *e)
{
    memset(c, 0, sizeof *c);
    c->src = v;
    if (depth > ADP_COND_DEPTH)
        return err(e, "bad-value", "the condition is nested deeper than %d", ADP_COND_DEPTH);
    if (v->kind != ADJ_OBJ)
        return err(e, "bad-value", "a condition must be an object, not %s", adj_kind_name(v->kind));
    static const char *const heads[] = {"page", "node", "gone", "count", "state", "still", "all", "any", "not", 0};
    const adj *head = NULL;
    for (int i = 0; heads[i] && !head; i++)
        if ((head = adj_get(v, heads[i])) != NULL)
            c->kind = (adp_ckind)i;
    if (!head)
        return err(e, "bad-value", "a condition needs one of: page node gone count state still all any not");
    /* (with "node", "not" is the node's states it must not have; else it is a condition's negation) */
    static const char *const allowed[][5] = {
        {"page", 0}, {"node", "is", "not", "value", 0}, {"gone", 0}, {"count", "op", "n", 0}, {"state", "op", "value", 0},
        {"still", 0}, {"all", 0}, {"any", 0}, {"not", 0}};
    for (const adj *m = v->first; m; m = m->next) {
        int ok = 0;
        for (int i = 0; allowed[c->kind][i]; i++)
            ok |= !strcmp(m->key, allowed[c->kind][i]);
        if (!ok)
            return err(e, "unknown-member", "the condition's member \"%.60s\" does not go with \"%s\"", m->key, heads[c->kind]);
    }
    long long n;
    switch (c->kind) {
    case ADC_PAGE:
        return want_str(head, "page", &c->page, e);
    case ADC_NODE: {
        if (parse_loc(head, "node", &c->loc, e) != 0)
            return -1;
        const adj *is = adj_get(v, "is"), *nt = adj_get(v, "not"), *val = adj_get(v, "value");
        if (is && parse_states(is, "is", a, &c->is, &c->n_is, e) != 0)
            return -1;
        if (nt && parse_states(nt, "not", a, &c->not_, &c->n_not, e) != 0)
            return -1;
        if (val && want_str(val, "value", &c->value, e) != 0)
            return -1;
        return 0;
    }
    case ADC_GONE:
        return parse_loc(head, "gone", &c->loc, e);
    case ADC_COUNT: {
        const adj *nn = adj_get(v, "n");
        if (parse_loc(head, "count", &c->loc, e) != 0 || parse_op(v, &c->op, e) != 0)
            return -1;
        if (!nn)
            return err(e, "bad-value", "the count condition has no \"n\"");
        return want_int(nn, "n", 0, 100000, &c->n, e);
    }
    case ADC_STATE: {
        if (want_str(head, "state", &c->path, e) != 0 || parse_op(v, &c->op, e) != 0)
            return -1;
        if (!in_list(c->path, s_state_paths)) {
            char l[1200];
            list_words(l, sizeof l, s_state_paths, -1);
            return err(e, "bad-value", "the state member \"%.60s\" is not one of: %s", c->path, l);
        }
        const adj *want = adj_get(v, "value");
        if (!want)
            return err(e, "bad-value", "the state condition has no \"value\"");
        if (want->kind == ADJ_ARR || want->kind == ADJ_OBJ)
            return err(e, "bad-value", "the state condition's \"value\" must be a number, a string, a bool or null");
        if (want->kind != ADJ_NUM && c->op != ADP_OP_EQ && c->op != ADP_OP_NE)
            return err(e, "bad-value", "\"%s\" compares numbers only; %s takes == or !=", adp_op_name(c->op), adj_kind_name(want->kind));
        c->want = want;
        return 0;
    }
    case ADC_STILL:
        if (want_int(head, "still", 1, ADP_FRAMES_MOST, &n, e) != 0)
            return -1;
        c->still = n;
        return 0;
    case ADC_ALL:
    case ADC_ANY: {
        if (head->kind != ADJ_ARR || head->n == 0)
            return err(e, "bad-value", "\"%s\" must be an array of conditions, at least one", heads[c->kind]);
        c->kids = (adp_cond *)arena_take(a, sizeof *c->kids * (size_t)head->n);
        if (!c->kids)
            return err(e, "bad-value", "the condition is too large");
        c->n_kids = head->n;
        int i = 0;
        for (const adj *m = head->first; m; m = m->next, i++)
            if (parse_cond(m, a, &c->kids[i], depth + 1, e) != 0)
                return -1;
        return 0;
    }
    case ADC_NOT:
        c->kids = (adp_cond *)arena_take(a, sizeof *c->kids);
        if (!c->kids)
            return err(e, "bad-value", "the condition is too large");
        c->n_kids = 1;
        return parse_cond(head, a, c->kids, depth + 1, e);
    }
    return err(e, "bad-value", "a condition needs one of: page node gone count state still all any not");
}

int adp_peek_id(const adj *line, long long *id)
{
    const adj *v = line && line->kind == ADJ_OBJ ? adj_get(line, "id") : NULL;
    if (!v || v->kind != ADJ_NUM || !v->is_int || v->i < 1)
        return 0;
    *id = v->i;
    return 1;
}

int adp_decode(const adj *line, adp_arena *a, adp_req *r, adp_err *e)
{
    memset(r, 0, sizeof *r);
    memset(e, 0, sizeof *e);
    if (!line || line->kind != ADJ_OBJ)
        return err(e, "bad-json", "a request must be a JSON object, not %s", line ? adj_kind_name(line->kind) : "nothing");
    const adj *id = adj_get(line, "id"), *cmd = adj_get(line, "cmd");
    if (!id)
        return err(e, "bad-value", "the request has no \"id\"");
    long long idv;
    if (want_int(id, "id", 1, 9007199254740992LL, &idv, e) != 0)
        return -1;
    r->has_id = 1, r->id = idv;
    if (!cmd)
        return err(e, "bad-value", "the request has no \"cmd\"");
    const char *name;
    if (want_str(cmd, "cmd", &name, e) != 0)
        return -1;
    int c = -1;
    for (int i = 0; i < ADP_CMD_COUNT; i++)
        if (!strcmp(name, s_cmds[i]))
            c = i;
    if (c < 0) {
        char l[300];
        list_words(l, sizeof l, s_cmds, ADP_CMD_COUNT);
        return err(e, "unknown-cmd", "\"%.60s\" is not a command: %s", name, l);
    }
    r->cmd = (adp_cmd)c;
    static const char *const members[ADP_CMD_COUNT][12] = {
        [ADP_PING] = {0},
        [ADP_CLOCK] = {"mode", 0},
        [ADP_ADVANCE] = {"frames", 0},
        [ADP_PAD_PLUG] = {"pad", "type", 0},
        [ADP_PAD_UNPLUG] = {"pad", 0},
        [ADP_PAD] = {"pad", "buttons", "lx", "ly", "rx", "ry", "lt", "rt", 0},
        [ADP_KEY] = {"key", "down", 0},
        [ADP_TEXT] = {"text", 0},
        [ADP_MOUSE] = {"x", "y", "buttons", "wheel", "leave", 0},
        [ADP_TREE] = {"under", 0},
        [ADP_WAIT] = {"until", "frames", 0},
        [ADP_STATE] = {0},
        [ADP_REPORT] = {0},
        [ADP_SHOT] = {"file", "width", 0},
        [ADP_QUIT] = {0},
    };
    const char *const *allowed = members[c];
    for (const adj *m = line->first; m; m = m->next) {
        if (!strcmp(m->key, "id") || !strcmp(m->key, "cmd"))
            continue;
        int ok = 0;
        for (int i = 0; allowed[i]; i++)
            ok |= !strcmp(m->key, allowed[i]);
        if (!ok)
            return unknown(m, r->cmd, allowed, e);
    }
    long long n;
    const adj *v;
#define NEED(member)                                                                                                       \
    if (!(v = adj_get(line, member)))                                                                                      \
        return err(e, "bad-value", "%s needs \"%s\"", s_cmds[c], member);
    switch (r->cmd) {
    case ADP_PING: case ADP_STATE: case ADP_REPORT: case ADP_QUIT:
        return 0;
    case ADP_CLOCK: {
        static const char *const modes[] = {"held", "free", 0};
        int m;
        NEED("mode");
        if (want_word(v, "mode", modes, -1, &m, e) != 0)
            return -1;
        r->held = m == 0;
        return 0;
    }
    case ADP_ADVANCE:
        NEED("frames");
        return want_int(v, "frames", 1, ADP_FRAMES_MOST, &r->frames, e);
    case ADP_PAD_PLUG: case ADP_PAD_UNPLUG: case ADP_PAD:
        NEED("pad");
        if (want_int(v, "pad", 1, 4, &n, e) != 0)
            return -1;
        r->pad = (int)n;
        if (r->cmd == ADP_PAD_PLUG && (v = adj_get(line, "type")) != NULL)
            return want_word(v, "type", s_pad_types, ADP_PAD_TYPES, &r->pad_type, e);
        if (r->cmd == ADP_PAD) {
            if ((v = adj_get(line, "buttons")) != NULL) {
                if (v->kind != ADJ_ARR)
                    return err(e, "bad-value", "\"buttons\" must be an array of button names, not %s", adj_kind_name(v->kind));
                r->has_buttons = 1;
                for (const adj *m = v->first; m; m = m->next) {
                    int b;
                    if (want_word(m, "buttons", s_buttons, ADP_BUTTON_COUNT, &b, e) != 0)
                        return -1;
                    r->buttons |= 1u << b;
                }
            }
            static const char *const axes[ADP_AXES] = {"lx", "ly", "rx", "ry", "lt", "rt"};
            for (int k = 0; k < ADP_AXES; k++)
                if ((v = adj_get(line, axes[k])) != NULL) {
                    if (want_num(v, axes[k], k < 4 ? -1.0 : 0.0, 1.0, &r->axes[k], e) != 0)
                        return -1;
                    r->axes_given |= 1u << k;
                }
        }
        return 0;
    case ADP_KEY: {
        NEED("key");
        if (v->kind == ADJ_STR && !v->has_nul) {
            r->key = -1;
            for (int k = 0; k < adp_key_count(); k++)
                if (!strcmp(v->s, s_keys[k]))
                    r->key = k;
            if (r->key < 0)
                return err(e, "bad-value", "\"%.40s\" is not a key the driver presses (app/app_driver_keys.h lists them: "
                                           "Enter Escape Space Tab Backspace ... Up Down Left Right Shift Ctrl Alt F1..F12 A..Z 0..9)", v->s);
        } else
            return err(e, "bad-value", "\"key\" must be a key's name, not %s", adj_kind_name(v->kind));
        NEED("down");
        return want_bool(v, "down", &r->down, e);
    }
    case ADP_TEXT: {
        NEED("text");
        if (want_str(v, "text", &r->text, e) != 0)
            return -1;
        r->text_len = v->len;
        size_t cps = 0;
        for (size_t i = 0; i < v->len; i++)
            cps += ((unsigned char)v->s[i] & 0xC0) != 0x80;
        if (cps == 0)
            return err(e, "bad-value", "\"text\" is empty");
        if (cps > ADP_TEXT_MOST)
            return err(e, "bad-value", "\"text\" has %zu code points; %d at most a request", cps, ADP_TEXT_MOST);
        return 0;
    }
    case ADP_MOUSE:
        if ((v = adj_get(line, "x")) != NULL) {
            if (want_num(v, "x", 0.0, 1.0, &r->x, e) != 0)
                return -1;
            r->has_x = 1;
        }
        if ((v = adj_get(line, "y")) != NULL) {
            if (want_num(v, "y", 0.0, 1.0, &r->y, e) != 0)
                return -1;
            r->has_y = 1;
        }
        if ((v = adj_get(line, "buttons")) != NULL) {
            static const char *const mb[] = {"left", "right", "middle", 0};
            if (v->kind != ADJ_ARR)
                return err(e, "bad-value", "\"buttons\" must be an array of left right middle, not %s", adj_kind_name(v->kind));
            r->has_mbuttons = 1;
            for (const adj *m = v->first; m; m = m->next) {
                int b;
                if (want_word(m, "buttons", mb, -1, &b, e) != 0)
                    return -1;
                r->mbuttons |= 1u << b;
            }
        }
        if ((v = adj_get(line, "wheel")) != NULL) {
            if (want_int(v, "wheel", -100, 100, &n, e) != 0)
                return -1;
            r->wheel = (int)n;
        }
        if ((v = adj_get(line, "leave")) != NULL && want_bool(v, "leave", &r->leave, e) != 0)
            return -1;
        if (r->leave && (r->has_x || r->has_y || r->has_mbuttons || r->wheel))
            return err(e, "bad-value", "\"leave\" takes the pointer out: it goes with nothing else");
        return 0;
    case ADP_TREE:
        if ((v = adj_get(line, "under")) != NULL)
            return want_str(v, "under", &r->under, e);
        return 0;
    case ADP_WAIT: {
        NEED("frames");
        if (want_int(v, "frames", 1, ADP_FRAMES_MOST, &r->frames, e) != 0)
            return -1;
        NEED("until");
        r->until = (adp_cond *)arena_take(a, sizeof *r->until);
        if (!r->until)
            return err(e, "bad-value", "the condition is too large");
        return parse_cond(v, a, r->until, 0, e);
    }
    case ADP_SHOT: {
        NEED("file");
        if (want_str(v, "file", &r->file, e) != 0)
            return -1;
        const size_t k = strlen(r->file);
        int plain = k >= 5 && k <= ADP_NAME_MOST && r->file[0] != '.' && !strcmp(r->file + k - 4, ".png");
        for (size_t i = 0; plain && i < k; i++) {
            const char ch = r->file[i];
            plain = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
                    ch == '.';
        }
        if (!plain)
            return err(e, "bad-path", "\"file\" must be a plain name inside the start's PICONET_DRIVER_OUT folder: letters, "
                                      "digits, - _ ., ending .png, %d characters at most, no folder (not \"%.60s\")", ADP_NAME_MOST, r->file);
        if ((v = adj_get(line, "width")) != NULL) {
            if (want_int(v, "width", 64, 3840, &n, e) != 0)
                return -1;
            r->width = (int)n;
        }
        return 0;
    }
    default:
        return err(e, "unknown-cmd", "no such command");
    }
#undef NEED
}

/* ---- a state leaf ---- */
int adp_state_test(const adp_cond *c, const adj *state, adp_out *instead)
{
    const adj *v = state;
    const char *p = c->path;
    while (v && *p) {
        const char *dot = strchr(p, '.');
        const size_t k = dot ? (size_t)(dot - p) : strlen(p);
        char part[64];
        if (k >= sizeof part)
            return ao_raw(instead, "null"), -1;
        memcpy(part, p, k);
        part[k] = 0;
        v = adj_get(v, part);
        p += k + (dot != NULL);
    }
    if (!v) {   /* (a member the program cannot say now: the wait fails at once, no-state) */
        ao_raw(instead, "{\"absent\":");
        ao_str(instead, c->path);
        ao_raw(instead, "}");
        return -1;
    }
    ao_json(instead, v);
    const adj *w = c->want;
    if (w->kind == ADJ_NUM)
        return v->kind == ADJ_NUM && adp_op_num(c->op, v->num, w->num);
    int eq;
    if (v->kind != w->kind)
        eq = 0;
    else if (w->kind == ADJ_STR)
        eq = v->len == w->len && !memcmp(v->s, w->s, w->len);
    else if (w->kind == ADJ_BOOL)
        eq = v->b == w->b;
    else
        eq = 1;   /* (null) */
    return c->op == ADP_OP_EQ ? eq : !eq;
}
