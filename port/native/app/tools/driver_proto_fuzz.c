/* driver_proto_fuzz.c: the driver's protocol reader (app_driver_proto.c) fuzzed: a structured mutation loop over
 * request lines, handshake lines and keys (no coverage guidance; port/core/tests/fuzz.sh's pattern). Built and run by
 * tools/driver-fuzz.sh with the address and undefined-behaviour sanitizers.
 *   driver_proto_fuzz SECONDS SEED DIR     the loop: each input is written to DIR/current.bin before it runs, so a
 *                                          fault leaves it there; prints one line at the end
 *   driver_proto_fuzz --one FILE           one input (a found one again)
 * What each input goes through (a fault, a sanitizer's report, a hang over 5 s, or a broken rule below stops it):
 *   adp_line_check; adj_parse (into an arena of 1 MiB and one of 600 bytes: running out is an error, never a fault);
 *   a parsed value written again (ao_json) parses and writes to the same bytes (the writer and reader agree);
 *   adp_peek_id, adp_decode (a request), every state leaf of a `wait` against a fixed state; adp_hello_parse,
 *   adp_auth_parse; adp_key_parse and adp_is_hex of its first 64 bytes; ao_str/ao_strn of the raw bytes (any bytes in,
 *   valid JSON out: it must parse back to one string).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>

#include "app_driver_proto.h"
#include "menu_tree.h"

static const char *const SEEDS[] = {
    "{\"id\":1,\"cmd\":\"ping\"}",
    "{\"id\":2,\"cmd\":\"clock\",\"mode\":\"held\"}",
    "{\"id\":3,\"cmd\":\"advance\",\"frames\":60}",
    "{\"id\":4,\"cmd\":\"pad.plug\",\"pad\":1,\"type\":\"gamecube\"}",
    "{\"id\":5,\"cmd\":\"pad.unplug\",\"pad\":4}",
    "{\"id\":6,\"cmd\":\"pad\",\"pad\":2,\"buttons\":[\"a\",\"ddown\",\"start\"],\"lx\":-0.5,\"ly\":1,\"rx\":0,\"ry\":-1,\"lt\":0.25,\"rt\":1}",
    "{\"id\":7,\"cmd\":\"key\",\"key\":\"Enter\",\"down\":true}",
    "{\"id\":8,\"cmd\":\"text\",\"text\":\"H\\u00e9llo \\ud83d\\ude00 \\\"q\\\"\"}",
    "{\"id\":9,\"cmd\":\"mouse\",\"x\":0.5,\"y\":0.25,\"buttons\":[\"left\",\"right\"],\"wheel\":-3}",
    "{\"id\":10,\"cmd\":\"mouse\",\"leave\":true}",
    "{\"id\":11,\"cmd\":\"tree\",\"under\":\"options/display\"}",
    "{\"id\":12,\"cmd\":\"wait\",\"until\":{\"page\":\"main\"},\"frames\":600}",
    "{\"id\":13,\"cmd\":\"wait\",\"until\":{\"node\":{\"role\":\"button\",\"label\":\"Online\",\"under\":\"main\"},\"is\":[\"focused\"],\"not\":[\"disabled\"],\"value\":\"On\"},\"frames\":10}",
    "{\"id\":14,\"cmd\":\"wait\",\"until\":{\"all\":[{\"gone\":{\"id\":\"x\"}},{\"any\":[{\"count\":{\"role\":\"unnamed\"},\"op\":\">=\",\"n\":3},{\"not\":{\"still\":30}}]}]},\"frames\":36000}",
    "{\"id\":15,\"cmd\":\"wait\",\"until\":{\"state\":\"race.lap\",\"op\":\">\",\"value\":2},\"frames\":1}",
    "{\"id\":16,\"cmd\":\"wait\",\"until\":{\"any\":[{\"state\":\"scene.kind\",\"op\":\"==\",\"value\":\"race\"},{\"state\":\"race.on\",\"op\":\"!=\",\"value\":false},{\"state\":\"race.board\",\"op\":\"==\",\"value\":null}]},\"frames\":5}",
    "{\"id\":17,\"cmd\":\"state\"}",
    "{\"id\":18,\"cmd\":\"report\"}",
    "{\"id\":19,\"cmd\":\"shot\",\"file\":\"a-b_c.png\",\"width\":640}",
    "{\"id\":20,\"cmd\":\"quit\"}",
    "{\"driver\":\"piconet\",\"proto\":1,\"nonce\":\"0123456789abcdef0123456789abcdef\"}",
    "{\"auth\":{\"mac\":\"a7f137f4e751abbab9bd6e7c04609d0879181a9e\"}}",
    "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f",
    "[1,-0.0,1e308,-1e-308,9007199254740993,1.5e3,\"\\u0000\",true,false,null,{}]",
};
enum { NSEEDS = sizeof SEEDS / sizeof SEEDS[0] };
/* pieces a mutation puts in */
static const char *const TOKENS[] = {
    "{", "}", "[", "]", ",", ":", "\"", "\\", "\\u", "\\ud800", "\\udc00", "\\u0000", "null", "true", "false", "-",
    "0", "1e999", "-1e-999", "9007199254740992", "18446744073709551616", "1.0", "0.5", "NaN", "Infinity", "\"id\"",
    "\"cmd\"", "\"until\"", "\"all\":[", "\"not\":", "\"node\":{", "\"state\":\"race.", "\"op\":\"<=\"", "\"value\":",
    "\"frames\":", "\"pad\":", "\"buttons\":[", "\"file\":\"../x.png\"", "\"file\":\"a.png\"", "\"width\":", "\xc3",
    "\xe2\x82", "\xf0\x9f\x98", "\xff", "\xc0\x80", "\xed\xa0\x80", "\x00", "\n", " ", "\t", "\"\"",
};
enum { NTOKENS = sizeof TOKENS / sizeof TOKENS[0] };
enum { MOST = 70000 };

static uint64_t s_rng;
static uint64_t rnd(void)
{
    s_rng ^= s_rng << 13, s_rng ^= s_rng >> 7, s_rng ^= s_rng << 17;
    return s_rng;
}
static size_t below(size_t n) { return n ? (size_t)(rnd() % n) : 0; }

static char s_arena_big[1 << 20], s_arena_small[600], s_arena_2[1 << 20];
static int s_errors;
#define RULE(c, what)                                                                                                 \
    do {                                                                                                              \
        if (!(c)) {                                                                                                   \
            fprintf(stderr, "driver_proto_fuzz: rule broken: %s\n", what);                                            \
            abort();                                                                                                  \
        }                                                                                                             \
    } while (0)

/* the fixed state the state leaves are tested against */
static const char STATE[] = "{\"frame\":5,\"frames\":{\"shown\":5,\"steps\":2},\"scene\":{\"kind\":\"menu\",\"course\":3,"
                            "\"loading\":false},\"race\":{\"on\":true,\"online\":false,\"lap\":2,\"laps\":3,\"speed\":812.5,"
                            "\"pos\":[1,2,3],\"paused\":false},\"perf\":{\"frame_ms_mean\":1.5},\"mem\":{\"host_mb\":900}}";

/* the tree's side (menu/menu_tree.c, linked in): a fixed small tree of a stubbed drawing, made once */
int menu_gx_mask_pass;
static unsigned s_drawing;
uint32_t menu_gx_efb_width(void) { return 640; }
uint32_t menu_gx_efb_height(void) { return 480; }
unsigned menu_gx_drawing(void) { return s_drawing; }
int menu_gx_hits_drawn(void) { return 3; }
int menu_gx_hit_drawn(int i, int *id, float box[4])
{
    if (i < 0 || i > 2)
        return 0;
    *id = 100 + i;   /* (102: a region no node names) */
    box[0] = 10, box[1] = 40.0f * (float)i, box[2] = 300, box[3] = 40.0f * (float)i + 38;
    return 1;
}
int menu_gx_screen_box(float x0, float y0, float x1, float y1, float box[4])
{
    box[0] = x0, box[1] = y0, box[2] = x1, box[3] = y1;
    return 1;
}
static void tree_make(void)
{
    menu_tree_on = 1;
    for (uint64_t f = 1; f <= 3; f++) {
        s_drawing++;
        menu_tree_drawing();
        mt_page("main", 0);
        mt_push("main", MT_PAGE, NULL, 0, 0);
        mt_list(7, 0);
        mt_node("online", MT_ROW, "Online", 100, MT_FOCUSED, "On");
        mt_node("x", MT_BUTTON, "Online", 101, MT_DISABLED, NULL);
        mt_push("options", MT_PANEL, "x", 0, 0);
        mt_node("display", MT_TAB, "x", 0, MT_SELECTED, NULL);
        mt_rect(0, 0, 640, 480);
        mt_pop();
        mt_pop();
        menu_tree_frame(f);
    }
}
static void json_rule(const adp_out *o, const char *what)
{
    if (o->over || o->failed || !o->n)
        return;
    adj *v;
    char why[200];
    adp_arena a = {s_arena_2, sizeof s_arena_2, 0};
    RULE(adj_parse(o->b, o->n, &a, &v, why, sizeof why) == 0, what);
}

static void conds(const adp_cond *c, const adj *state, int depth)
{
    RULE(depth < 64, "a condition nested past the depth limit");
    if (c->kind == ADC_PAGE || c->kind == ADC_NODE || c->kind == ADC_GONE || c->kind == ADC_COUNT || c->kind == ADC_STILL) {
        adp_out o;
        adp_err e;
        memset(&e, 0, sizeof e);
        ao_init(&o);
        const int r = menu_tree_test(c, &o, &e);
        RULE(r >= -1 && r <= 1, "a tree leaf's answer out of range");
        RULE(r >= 0 || !strcmp(e.code, "ambiguous"), "a tree leaf's error not ambiguous");
        json_rule(&o, "a tree leaf's instead is not JSON");
        ao_free(&o);
    }
    if (c->kind == ADC_STATE) {
        adp_out o;
        ao_init(&o);
        (void)adp_state_test(c, state, &o);
        if (!o.over && !o.failed && o.n) {   /* what was there instead is JSON */
            adj *v;
            char why[200];
            adp_arena a = {s_arena_2, sizeof s_arena_2, 0};
            RULE(adj_parse(o.b, o.n, &a, &v, why, sizeof why) == 0, "a state leaf's instead is not JSON");
        }
        ao_free(&o);
    }
    if (c->kind == ADC_ALL || c->kind == ADC_ANY)
        for (int i = 0; i < c->n_kids; i++)
            conds(&c->kids[i], state, depth + 1);
    if (c->kind == ADC_NOT)
        conds(&c->kids[0], state, depth + 1);
}

static void one(const char *in, size_t n)
{
    /* an exact-size copy: a read past the end is the sanitizer's */
    char *b = (char *)malloc(n ? n : 1);
    memcpy(b, in, n);
    char why[300];
    const int lc = adp_line_check(b, n);
    RULE(adp_line_why(lc) != NULL, "a line check without words");
    /* any bytes written as a JSON string come back as one string */
    {
        adp_out o;
        ao_init(&o);
        ao_strn(&o, b, n);
        adj *v;
        adp_arena a = {s_arena_2, sizeof s_arena_2, 0};
        if (!o.over && !o.failed) {
            RULE(adj_parse(o.b, o.n, &a, &v, why, sizeof why) == 0 && v->kind == ADJ_STR, "ao_strn's output does not read back");
            if (lc == ADP_LINE_OK && !memchr(b, 0, n))
                RULE(v->len == n && !memcmp(v->s, b, n), "ao_strn of valid UTF-8 does not read back the same");
        }
        ao_free(&o);
    }
    /* the key and the hex test */
    {
        uint8_t key[32];
        char k[65];
        const size_t m = n < 64 ? n : 64;
        memcpy(k, b, m), k[m] = 0;
        (void)adp_key_parse(k, key);
        (void)adp_is_hex(k, m);   /* (a NUL-ended string, as its callers give) */
    }
    if (lc == ADP_LINE_OK) {
        adj *v = NULL;
        adp_arena small = {s_arena_small, sizeof s_arena_small, 0};
        (void)adj_parse(b, n, &small, &v, why, sizeof why);
        adp_arena a = {s_arena_big, sizeof s_arena_big, 0};
        if (adj_parse(b, n, &a, &v, why, sizeof why) == 0) {
            /* written again, it reads back and writes the same */
            adp_out o1, o2;
            ao_init(&o1), ao_init(&o2);
            ao_json(&o1, v);
            if (!o1.over && !o1.failed) {
                adj *w;
                adp_arena a2 = {s_arena_2, sizeof s_arena_2, 0};
                RULE(adj_parse(o1.b, o1.n, &a2, &w, why, sizeof why) == 0, "a parsed value written again does not parse");
                ao_json(&o2, w);
                RULE(o1.n == o2.n && !memcmp(o1.b, o2.b, o1.n), "a parsed value written twice differs");
            }
            ao_free(&o1), ao_free(&o2);
            long long id;
            (void)adp_peek_id(v, &id);
            adp_req r;
            adp_err e;
            memset(&r, 0, sizeof r);
            memset(&e, 0, sizeof e);
            if (adp_decode(v, &a, &r, &e) == 0) {
                RULE(r.cmd >= 0 && adp_cmd_name(r.cmd), "a decoded command without a name");
                if (r.cmd == ADP_WAIT && r.until) {
                    adj *st;
                    adp_arena sa = {s_arena_small, sizeof s_arena_small, 0};
                    (void)sa;
                    static char stmem[8192];
                    adp_arena sta = {stmem, sizeof stmem, 0};
                    RULE(adj_parse(STATE, sizeof STATE - 1, &sta, &st, why, sizeof why) == 0, "the fixed state");
                    conds(r.until, st, 0);
                }
                if (r.cmd == ADP_TREE) {   /* (the tree, whole or under any id: JSON either way) */
                    adp_out o;
                    ao_init(&o);
                    menu_tree_json(&o, r.under);
                    json_rule(&o, "the tree's JSON does not parse");
                    ao_free(&o);
                    (void)menu_tree_has(r.under ? r.under : "");
                }
                if (r.cmd == ADP_SHOT)
                    RULE(r.file && !strchr(r.file, '/') && !strchr(r.file, '\\') && r.file[0] != '.', "a shot's file with a folder");
                if (r.cmd == ADP_TEXT)
                    RULE(r.text && r.text_len > 0 && !memchr(r.text, 0, r.text_len), "a text with a NUL or empty");
            } else {
                RULE(e.code[0] && e.message[0], "an error without a code or words");
                s_errors++;
            }
        }
        int proto;
        char nonce[33], mac[41];
        adp_arena h = {s_arena_2, sizeof s_arena_2, 0};
        (void)adp_hello_parse(b, n, &h, &proto, nonce, why, sizeof why);
        h.used = 0;
        (void)adp_auth_parse(b, n, &h, mac, why, sizeof why);
    }
    free(b);
}

/* a mutation of BUF (N bytes) in place, at most MOST */
static size_t mutate(char *buf, size_t n)
{
    const int k = 1 + (int)below(4);
    for (int t = 0; t < k; t++) {
        switch (below(9)) {
        case 0:   /* a byte flipped */
            if (n)
                buf[below(n)] ^= (char)(1u << below(8));
            break;
        case 1:   /* a byte set */
            if (n)
                buf[below(n)] = (char)rnd();
            break;
        case 2: { /* a token put in */
            const char *tk = TOKENS[below(NTOKENS)];
            size_t tl = strlen(tk);
            if (!strcmp(tk, "\x00"))
                tl = 1;
            if (n + tl < MOST) {
                const size_t at = below(n + 1);
                memmove(buf + at + tl, buf + at, n - at);
                memcpy(buf + at, tk, tl);
                n += tl;
            }
            break;
        }
        case 3: { /* a span cut out */
            if (n) {
                const size_t at = below(n), l = 1 + below(n - at < 16 ? n - at : 16);
                memmove(buf + at, buf + at + l, n - at - l);
                n -= l;
            }
            break;
        }
        case 4: { /* a span repeated */
            if (n) {
                const size_t at = below(n), l = 1 + below(n - at < 32 ? n - at : 32);
                const size_t times = 1 + below(below(8) == 0 ? 2000 : 4);
                for (size_t i = 0; i < times && n + l < MOST; i++) {
                    memmove(buf + at + l, buf + at, n - at);
                    n += l;
                }
            }
            break;
        }
        case 5: { /* another seed spliced in */
            const char *s = SEEDS[below(NSEEDS)];
            const size_t sl = strlen(s), from = below(sl), l = below(sl - from + 1);
            const size_t at = below(n + 1);
            if (n + l < MOST) {
                memmove(buf + at + l, buf + at, n - at);
                memcpy(buf + at, s + from, l);
                n += l;
            }
            break;
        }
        case 6:   /* cut short */
            n = below(n + 1);
            break;
        case 7: { /* a digit run made long or a number's edge */
            static const char *const nums[] = {"0", "-0", "1e308", "1e309", "4.9e-324", "36000", "36001", "-1", "65",
                                               "3840", "3841", "63", "2147483648", "0.9999999999999999", "1.0000001"};
            const char *s = nums[below(sizeof nums / sizeof nums[0])];
            const size_t sl = strlen(s), at = below(n + 1);
            if (n + sl < MOST) {
                memmove(buf + at + sl, buf + at, n - at);
                memcpy(buf + at, s, sl);
                n += sl;
            }
            break;
        }
        default: { /* nesting: [[[[ or {"a":{"a": deep */
            const size_t d = 1 + below(below(4) == 0 ? 200 : 40);
            const int obj = (int)below(2);
            const size_t at = below(n + 1), l = d * (obj ? 5 : 1);
            if (n + l < MOST) {
                memmove(buf + at + l, buf + at, n - at);
                for (size_t i = 0; i < d; i++)
                    memcpy(buf + at + i * (obj ? 5 : 1), obj ? "{\"a\":" : "[", obj ? 5 : 1);
                n += l;
            }
            break;
        }
        }
    }
    return n;
}

static void on_alarm(int sig)
{
    (void)sig;
    static const char m[] = "driver_proto_fuzz: hang (one input over 5 s)\n";
    (void)!write(2, m, sizeof m - 1);
    abort();
}

int main(int argc, char **argv)
{
    static char buf[MOST + 64];
    if (argc == 3 && !strcmp(argv[1], "--one")) {
        FILE *f = fopen(argv[2], "rb");
        if (!f)
            return 2;
        const size_t n = fread(buf, 1, MOST, f);
        fclose(f);
        tree_make();
        one(buf, n);
        printf("driver_proto_fuzz: the input ran (%zu bytes)\n", n);
        return 0;
    }
    if (argc != 4) {
        fprintf(stderr, "usage: driver_proto_fuzz SECONDS SEED DIR | --one FILE\n");
        return 2;
    }
    tree_make();
    const long secs = atol(argv[1]);
    s_rng = (uint64_t)strtoull(argv[2], NULL, 10) * 0x9E3779B97F4A7C15ull | 1;
    char cur[4096];
    snprintf(cur, sizeof cur, "%s/current.bin", argv[3]);
    const int fd = open(cur, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return 2;
    signal(SIGALRM, on_alarm);
    const time_t end = time(NULL) + secs;
    unsigned long long runs = 0;
    while (time(NULL) < end) {
        for (int k = 0; k < 256; k++) {
            const char *s = SEEDS[below(NSEEDS)];
            size_t n = strlen(s);
            memcpy(buf, s, n);
            n = mutate(buf, n);
            if (pwrite(fd, buf, n, 0) != (ssize_t)n || ftruncate(fd, (off_t)n) != 0)
                return 2;
            alarm(5);
            one(buf, n);
            alarm(0);
            runs++;
        }
    }
    close(fd);
    printf("driver_proto_fuzz: %llu inputs, %d decode errors (each with a code), no fault\n", runs, s_errors);
    return 0;
}
