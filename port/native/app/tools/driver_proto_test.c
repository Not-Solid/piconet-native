/* driver_proto_test.c: the unit test of the driver's wire protocol (app/app_driver_proto.c, PROTOCOL.md version 1):
 * framing, the JSON reader and writer, the handshake's HMAC, every command's members, the conditions and the state's
 * leaf test. Pure functions only: no game, no socket.
 *   port/native/app/tools/driver-test.sh        (builds it with the sanitizers and runs it; Linux)
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_driver_keys.h"
#include "app_driver_proto.h"
#include "menu_tree.h"

static int s_failed, s_checks;
#define CHECK(c, ...)                                                                                                      \
    do {                                                                                                                   \
        s_checks++;                                                                                                        \
        if (!(c)) {                                                                                                        \
            s_failed++;                                                                                                    \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                                    \
            printf(__VA_ARGS__);                                                                                           \
            printf("\n");                                                                                                  \
        }                                                                                                                  \
    } while (0)

static char s_mem[4 << 20];
static adp_arena s_a = {s_mem, sizeof s_mem, 0};

static adj *parse(const char *t, char *why)
{
    adj *v = NULL;
    s_a.used = 0;
    return adj_parse(t, strlen(t), &s_a, &v, why, 200) == 0 ? v : NULL;
}
/* a request: 0 decoded, else -1 and the error's code in code */
static int req(const char *t, adp_req *r, char *code)
{
    char why[200];
    adj *v = parse(t, why);
    adp_err e;
    code[0] = 0;
    if (!v) {
        strcpy(code, "bad-json");
        return -1;
    }
    const int rc = adp_decode(v, &s_a, r, &e);
    if (rc)
        strcpy(code, e.code);
    return rc;
}
static void expect_ok(const char *t)
{
    adp_req r;
    char code[24];
    CHECK(req(t, &r, code) == 0, "%s: %s", t, code);
}
static void expect_err(const char *t, const char *want)
{
    adp_req r;
    char code[24];
    CHECK(req(t, &r, code) != 0 && !strcmp(code, want), "%s: wanted %s, got %s", t, want, code[0] ? code : "ok");
}

static void test_framing(void)
{
    CHECK(adp_line_check("{}", 2) == ADP_LINE_OK, "plain");
    CHECK(adp_line_check("\xc3\xa9", 2) == ADP_LINE_OK, "e acute");
    CHECK(adp_line_check("\xf0\x9f\x98\x80", 4) == ADP_LINE_OK, "emoji");
    CHECK(adp_line_check("\xc3", 1) == ADP_LINE_UTF8, "cut");
    CHECK(adp_line_check("\xc0\xaf", 2) == ADP_LINE_UTF8, "overlong");
    CHECK(adp_line_check("\xed\xa0\x80", 3) == ADP_LINE_UTF8, "surrogate");
    CHECK(adp_line_check("\xf4\x90\x80\x80", 4) == ADP_LINE_UTF8, "past U+10FFFF");
    CHECK(adp_line_check("\xff", 1) == ADP_LINE_UTF8, "ff");
    CHECK(adp_line_check("a\0b", 3) == ADP_LINE_NUL, "nul");
    static char big[ADP_LINE_MOST + 2];
    memset(big, ' ', sizeof big);
    CHECK(adp_line_check(big, ADP_LINE_MOST) == ADP_LINE_OK, "64 KiB");
    CHECK(adp_line_check(big, ADP_LINE_MOST + 1) == ADP_LINE_LONG, "64 KiB + 1");
}

static void test_json(void)
{
    char why[200];
    adj *v = parse("{\"a\":[1,-2.5,1e3,true,false,null,\"x\\u00e9\\ud83d\\ude00\\n\"],\"b\":{}}", why);
    CHECK(v && v->kind == ADJ_OBJ && v->n == 2, "object: %s", v ? "" : why);
    if (v) {
        const adj *a = adj_get(v, "a");
        CHECK(a && a->kind == ADJ_ARR && a->n == 7, "array");
        CHECK(a && a->first->is_int && a->first->i == 1, "int");
        CHECK(a && !a->first->next->is_int && a->first->next->num == -2.5, "frac");
        CHECK(a && !a->first->next->next->is_int, "1e3 is no whole number by the protocol");
        adp_out o;
        ao_init(&o);
        ao_json(&o, v);
        CHECK(o.b && !strcmp(o.b, "{\"a\":[1,-2.5,1000,true,false,null,\"x\xc3\xa9\xf0\x9f\x98\x80\\u000a\"],\"b\":{}}"), "write back: %s", o.b);
        ao_free(&o);
    }
    static const char *const bad[] = {
        "", " ", "{", "}", "[1,]", "{\"a\":1,}", "{\"a\" 1}", "{a:1}", "01", "1.", ".5", "-", "1e", "+1", "\"abc", "\"\\x\"",
        "\"\\u12\"", "\"\\ud800\"", "\"\\udc00\"", "\"\\ud800\\u0041\"", "tru", "nul", "[1 2]", "{\"a\":1,\"a\":2}", "1 2",
        "\"a\tb\"", "1e999", "-1e400", "{\"a\":1}x", "\"\xc3\"", NULL};
    for (int i = 0; bad[i]; i++)
        CHECK(parse(bad[i], why) == NULL, "not JSON, read as JSON: [%s]", bad[i]);
    /* depth */
    char deep[200];
    int k = 0;
    for (int i = 0; i < ADP_DEPTH; i++)
        deep[k++] = '[';
    for (int i = 0; i < ADP_DEPTH; i++)
        deep[k++] = ']';
    deep[k] = 0;
    CHECK(parse(deep, why) != NULL, "nested %d deep: %s", ADP_DEPTH, why);
    k = 0;
    for (int i = 0; i < ADP_DEPTH + 2; i++)
        deep[k++] = '[';
    for (int i = 0; i < ADP_DEPTH + 2; i++)
        deep[k++] = ']';
    deep[k] = 0;
    CHECK(parse(deep, why) == NULL, "nested too deep");
    /* the arena runs out: an error, not a crash */
    char small[256];
    adp_arena sa = {small, sizeof small, 0};
    adj *out;
    CHECK(adj_parse("[1,2,3,4,5,6,7,8,9,10,11,12,13]", 31, &sa, &out, why, sizeof why) != 0, "arena too small: refused");
    /* NUL in a string is kept and flagged */
    v = parse("\"a\\u0000b\"", why);
    CHECK(v && v->has_nul && v->len == 3, "a NUL kept as one");
    /* numbers written */
    adp_out o;
    ao_init(&o);
    ao_num(&o, 0.1), ao_raw(&o, " "), ao_num(&o, 16.666666666666668), ao_raw(&o, " "), ao_num(&o, 1.0 / 0.0), ao_raw(&o, " "),
        ao_num(&o, -3);
    CHECK(!strcmp(o.b, "0.1 16.666666666666668 null -3"), "numbers: %s", o.b);
    ao_clear(&o);
    ao_strn(&o, "q\"\\\x01\xff", 5);
    CHECK(!strcmp(o.b, "\"q\\\"\\\\\\u0001\\ufffd\""), "escapes: %s", o.b);
    ao_free(&o);
}

static void test_handshake(void)
{
    uint8_t key[32];
    char hex[65];
    for (int i = 0; i < 32; i++)
        sprintf(hex + 2 * i, "%02x", i);
    CHECK(adp_key_parse(hex, key) == 0 && key[31] == 31, "the key");
    CHECK(adp_key_parse("00", key) != 0, "a short key");
    char bad[65];
    memcpy(bad, hex, 65);
    bad[10] = 'g';
    CHECK(adp_key_parse(bad, key) != 0, "a key with a non-hex digit");
    adp_key_parse(hex, key);
    char mac[41];
    const char *m = "game\nabc\ndef\n123\n1";
    adp_hmac_hex(key, m, strlen(m), mac);
    CHECK(!strcmp(mac, "a7f137f4e751abbab9bd6e7c04609d0879181a9e"), "HMAC-SHA1 (Python's hmac): %s", mac);
    adp_hmac_hex(key, "", 0, mac);
    CHECK(!strcmp(mac, "b459b2a1c9fc2f668c6509f6907d41f2209f507c"), "HMAC of nothing: %s", mac);
    CHECK(adp_equal_ct("abc", "abc", 3) && !adp_equal_ct("abc", "abd", 3), "constant-time compare");
    int proto;
    char nonce[33], why[200], mac2[41];
    const char *h = "{\"driver\":\"piconet\",\"proto\":1,\"nonce\":\"0123456789abcdef0123456789abcdef\"}";
    CHECK(adp_hello_parse(h, strlen(h), &s_a, &proto, nonce, why, sizeof why) == 0 && proto == 1, "hello: %s", why);
    const char *h2 = "{\"driver\":\"piconet\",\"proto\":2,\"nonce\":\"0123456789abcdef0123456789abcdef\"}";
    CHECK(adp_hello_parse(h2, strlen(h2), &s_a, &proto, nonce, why, sizeof why) == 0 && proto == 2, "hello 2 is read (refused later)");
    static const char *const bad_hello[] = {
        "{\"driver\":\"piconet\",\"proto\":1}", "{\"driver\":\"other\",\"proto\":1,\"nonce\":\"0123456789abcdef0123456789abcdef\"}",
        "{\"driver\":\"piconet\",\"proto\":1,\"nonce\":\"0123456789ABCDEF0123456789abcdef\"}",
        "{\"driver\":\"piconet\",\"proto\":1,\"nonce\":\"0123456789abcdef0123456789abcdef\",\"x\":1}", "[]", "nonsense", NULL};
    for (int i = 0; bad_hello[i]; i++)
        CHECK(adp_hello_parse(bad_hello[i], strlen(bad_hello[i]), &s_a, &proto, nonce, why, sizeof why) != 0, "bad hello taken: %s", bad_hello[i]);
    const char *au = "{\"auth\":{\"mac\":\"a7f137f4e751abbab9bd6e7c04609d0879181a9e\"}}";
    CHECK(adp_auth_parse(au, strlen(au), &s_a, mac2, why, sizeof why) == 0 && !strcmp(mac2, "a7f137f4e751abbab9bd6e7c04609d0879181a9e"), "auth: %s", why);
    const char *au2 = "{\"auth\":{\"mac\":\"a7f1\"}}";
    CHECK(adp_auth_parse(au2, strlen(au2), &s_a, mac2, why, sizeof why) != 0, "a short MAC");
    const char *au3 = "{\"auth\":{\"mac\":\"a7f137f4e751abbab9bd6e7c04609d0879181a9e\",\"x\":1}}";
    CHECK(adp_auth_parse(au3, strlen(au3), &s_a, mac2, why, sizeof why) != 0, "auth with a member more");
}

static void test_requests(void)
{
    adp_req r;
    char code[24];
    expect_ok("{\"id\":1,\"cmd\":\"ping\"}");
    expect_err("{\"id\":1,\"cmd\":\"ping\",\"x\":1}", "unknown-member");
    expect_err("{\"id\":1,\"cmd\":\"pong\"}", "unknown-cmd");
    expect_err("{\"cmd\":\"ping\"}", "bad-value");
    expect_err("{\"id\":0,\"cmd\":\"ping\"}", "bad-value");
    expect_err("{\"id\":1.5,\"cmd\":\"ping\"}", "bad-value");
    expect_err("{\"id\":\"1\",\"cmd\":\"ping\"}", "bad-value");
    expect_err("{\"id\":1}", "bad-value");
    expect_err("[1]", "bad-json");
    expect_err("not json", "bad-json");
    expect_ok("{\"id\":2,\"cmd\":\"clock\",\"mode\":\"held\"}");
    expect_err("{\"id\":2,\"cmd\":\"clock\",\"mode\":\"Held\"}", "bad-value");
    expect_err("{\"id\":2,\"cmd\":\"clock\"}", "bad-value");
    expect_ok("{\"id\":3,\"cmd\":\"advance\",\"frames\":36000}");
    expect_err("{\"id\":3,\"cmd\":\"advance\",\"frames\":36001}", "bad-value");
    expect_err("{\"id\":3,\"cmd\":\"advance\",\"frames\":0}", "bad-value");
    expect_err("{\"id\":3,\"cmd\":\"advance\",\"frames\":\"10\"}", "bad-value");
    expect_err("{\"id\":3,\"cmd\":\"advance\",\"frame\":10}", "unknown-member");
    expect_ok("{\"id\":4,\"cmd\":\"pad.plug\",\"pad\":1}");
    CHECK(req("{\"id\":4,\"cmd\":\"pad.plug\",\"pad\":4,\"type\":\"gamecube\"}", &r, code) == 0 && r.pad == 4 && r.pad_type == 3, "plug type");
    expect_err("{\"id\":4,\"cmd\":\"pad.plug\",\"pad\":5}", "bad-value");
    expect_err("{\"id\":4,\"cmd\":\"pad.plug\",\"pad\":1,\"type\":\"nes\"}", "bad-value");
    expect_ok("{\"id\":5,\"cmd\":\"pad.unplug\",\"pad\":2}");
    CHECK(req("{\"id\":6,\"cmd\":\"pad\",\"pad\":1,\"buttons\":[\"a\",\"dright\"],\"lx\":-1,\"ly\":0.5,\"rt\":1}", &r, code) == 0 &&
              r.buttons == (1u << 0 | 1u << 14) && r.axes_given == (1u | 2u | 32u) && r.axes[0] == -1.0f && r.axes[5] == 1.0f,
          "pad: %s", code);
    expect_err("{\"id\":6,\"cmd\":\"pad\",\"pad\":1,\"buttons\":[\"A\"]}", "bad-value");
    expect_err("{\"id\":6,\"cmd\":\"pad\",\"pad\":1,\"buttons\":\"a\"}", "bad-value");
    expect_err("{\"id\":6,\"cmd\":\"pad\",\"pad\":1,\"lx\":1.01}", "bad-value");
    expect_err("{\"id\":6,\"cmd\":\"pad\",\"pad\":1,\"lt\":-0.1}", "bad-value");
    expect_err("{\"id\":6,\"cmd\":\"pad\",\"pad\":1,\"type\":\"xbox\"}", "unknown-member");
    CHECK(req("{\"id\":7,\"cmd\":\"key\",\"key\":\"Shift\",\"down\":true}", &r, code) == 0 && r.key == APP_DRIVER_KEY_SHIFT && r.down,
          "key Shift");
    CHECK(!strcmp(adp_key_name(APP_DRIVER_KEY_CTRL), "Ctrl") && !strcmp(adp_key_name(APP_DRIVER_KEY_ALT), "Alt"), "modifier rows");
    expect_err("{\"id\":7,\"cmd\":\"key\",\"key\":\"Shoft\",\"down\":true}", "bad-value");
    expect_err("{\"id\":7,\"cmd\":\"key\",\"key\":\"Enter\"}", "bad-value");
    expect_err("{\"id\":7,\"cmd\":\"key\",\"key\":\"Enter\",\"down\":1}", "bad-value");
    expect_ok("{\"id\":8,\"cmd\":\"text\",\"text\":\"h\xc3\xa9llo \xf0\x9f\x98\x80\"}");
    expect_err("{\"id\":8,\"cmd\":\"text\",\"text\":\"\"}", "bad-value");
    expect_err("{\"id\":8,\"cmd\":\"text\",\"text\":\"a\\u0000\"}", "bad-value");
    {
        char t[2000];
        int k = sprintf(t, "{\"id\":8,\"cmd\":\"text\",\"text\":\"");
        for (int i = 0; i < 257; i++)
            t[k++] = 'x';
        strcpy(t + k, "\"}");
        expect_err(t, "bad-value");
        t[k - 1] = '"', t[k] = '}', t[k + 1] = 0;
        expect_ok(t);
    }
    CHECK(req("{\"id\":9,\"cmd\":\"mouse\",\"x\":0.25,\"y\":1,\"buttons\":[\"left\",\"middle\"],\"wheel\":-2}", &r, code) == 0 &&
              r.has_x && r.has_y && r.mbuttons == 5 && r.wheel == -2, "mouse");
    expect_ok("{\"id\":9,\"cmd\":\"mouse\",\"leave\":true}");
    expect_err("{\"id\":9,\"cmd\":\"mouse\",\"leave\":true,\"x\":0.5}", "bad-value");
    expect_err("{\"id\":9,\"cmd\":\"mouse\",\"x\":2}", "bad-value");
    expect_err("{\"id\":9,\"cmd\":\"mouse\",\"wheel\":0.5}", "bad-value");
    expect_ok("{\"id\":10,\"cmd\":\"tree\"}");
    expect_ok("{\"id\":10,\"cmd\":\"tree\",\"under\":\"options\"}");
    expect_ok("{\"id\":11,\"cmd\":\"state\"}");
    expect_ok("{\"id\":12,\"cmd\":\"report\"}");
    expect_ok("{\"id\":13,\"cmd\":\"quit\"}");
    CHECK(req("{\"id\":14,\"cmd\":\"shot\",\"file\":\"shot-0001.png\",\"width\":480}", &r, code) == 0 && r.width == 480, "shot");
    static const char *const bad_files[] = {"../x.png", "a/b.png", "a\\\\b.png", "C:x.png", "/tmp/x.png", ".png", ".x.png",
                                            "x.PNG", "x.png ", "x", "\xc3\xa9.png", NULL};
    for (int i = 0; bad_files[i]; i++) {
        char t[300];
        snprintf(t, sizeof t, "{\"id\":14,\"cmd\":\"shot\",\"file\":\"%s\"}", bad_files[i]);
        expect_err(t, "bad-path");
    }
    expect_err("{\"id\":14,\"cmd\":\"shot\",\"file\":\"a.png\",\"width\":63}", "bad-value");
    expect_err("{\"id\":14,\"cmd\":\"shot\"}", "bad-value");
}

static void test_conditions(void)
{
    adp_req r;
    char code[24];
    CHECK(req("{\"id\":1,\"cmd\":\"wait\",\"frames\":600,\"until\":{\"all\":[{\"page\":\"online\"},{\"node\":{\"role\":\"row\","
              "\"label\":\"ONLINE\"},\"is\":[\"focused\"],\"not\":[\"disabled\"]},{\"not\":{\"gone\":{\"id\":\"a/b\"}}},"
              "{\"count\":{\"role\":\"slot\",\"under\":\"lobby/slots\"},\"op\":\">=\",\"n\":30},{\"state\":\"race.lap\",\"op\":\"==\","
              "\"value\":3},{\"any\":[{\"still\":10},{\"state\":\"scene.kind\",\"op\":\"!=\",\"value\":\"menu\"}]}]}}",
              &r, code) == 0,
          "a whole condition: %s", code);
    if (!code[0]) {
        const adp_cond *c = r.until;
        CHECK(c->kind == ADC_ALL && c->n_kids == 6, "all of six");
        CHECK(c->kids[1].kind == ADC_NODE && c->kids[1].n_is == 1 && c->kids[1].n_not == 1, "node is/not");
        CHECK(c->kids[2].kind == ADC_NOT && c->kids[2].kids[0].kind == ADC_GONE, "not gone");
        CHECK(c->kids[3].op == ADP_OP_GE && c->kids[3].n == 30, "count");
    }
    expect_err("{\"id\":1,\"cmd\":\"wait\",\"until\":{\"page\":\"x\"}}", "bad-value");   /* frames missing */
    expect_err("{\"id\":1,\"cmd\":\"wait\",\"frames\":1}", "bad-value");
    expect_err("{\"id\":1,\"cmd\":\"wait\",\"frames\":1,\"until\":{}}", "bad-value");
    expect_err("{\"id\":1,\"cmd\":\"wait\",\"frames\":1,\"until\":{\"page\":\"x\",\"op\":\"==\"}}", "unknown-member");
    expect_err("{\"id\":1,\"cmd\":\"wait\",\"frames\":1,\"until\":{\"node\":{\"role\":\"rowz\"}}}", "bad-value");
    expect_err("{\"id\":1,\"cmd\":\"wait\",\"frames\":1,\"until\":{\"node\":{\"rol\":\"row\"}}}", "unknown-member");
    expect_err("{\"id\":1,\"cmd\":\"wait\",\"frames\":1,\"until\":{\"node\":{}}}", "bad-value");
    expect_err("{\"id\":1,\"cmd\":\"wait\",\"frames\":1,\"until\":{\"node\":{\"id\":\"x\"},\"is\":[\"focussed\"]}}", "bad-value");
    expect_err("{\"id\":1,\"cmd\":\"wait\",\"frames\":1,\"until\":{\"state\":\"race.lapp\",\"op\":\"==\",\"value\":1}}", "bad-value");
    expect_err("{\"id\":1,\"cmd\":\"wait\",\"frames\":1,\"until\":{\"state\":\"scene.kind\",\"op\":\"<\",\"value\":\"menu\"}}", "bad-value");
    expect_err("{\"id\":1,\"cmd\":\"wait\",\"frames\":1,\"until\":{\"state\":\"race.lap\",\"op\":\"=\",\"value\":1}}", "bad-value");
    expect_err("{\"id\":1,\"cmd\":\"wait\",\"frames\":1,\"until\":{\"state\":\"race.lap\",\"op\":\"==\"}}", "bad-value");
    expect_err("{\"id\":1,\"cmd\":\"wait\",\"frames\":1,\"until\":{\"all\":[]}}", "bad-value");
    expect_err("{\"id\":1,\"cmd\":\"wait\",\"frames\":1,\"until\":{\"still\":0}}", "bad-value");
    expect_err("{\"id\":1,\"cmd\":\"wait\",\"frames\":1,\"until\":{\"count\":{\"role\":\"row\"},\"op\":\"==\"}}", "bad-value");
    /* nesting: 16 deep passes, 17 is refused */
    char t[2000];
    for (int depth = ADP_COND_DEPTH; depth <= ADP_COND_DEPTH + 1; depth++) {
        int k = sprintf(t, "{\"id\":1,\"cmd\":\"wait\",\"frames\":1,\"until\":");
        for (int i = 0; i < depth; i++)
            k += sprintf(t + k, "{\"not\":");
        k += sprintf(t + k, "{\"still\":1}");
        for (int i = 0; i < depth; i++)
            t[k++] = '}';
        strcpy(t + k, "}");
        if (depth == ADP_COND_DEPTH)
            expect_ok(t);
        else
            expect_err(t, "bad-value");
    }
}

static void test_state(void)
{
    char why[200];
    adp_req r;
    char code[24];
    /* the state first, the request after (one arena: the request's tree after the state's) */
    s_a.used = 0;
    const char *st = "{\"frame\":120,\"scene\":{\"kind\":\"menu\",\"loading\":false},\"race\":{\"on\":false}}";
    adj *state = NULL;
    CHECK(adj_parse(st, strlen(st), &s_a, &state, why, sizeof why) == 0, "state: %s", why);
    static const struct { const char *cond; int want; } cases[] = {
        {"{\"state\":\"frame\",\"op\":\">=\",\"value\":120}", 1},
        {"{\"state\":\"frame\",\"op\":\">\",\"value\":120}", 0},
        {"{\"state\":\"scene.kind\",\"op\":\"==\",\"value\":\"menu\"}", 1},
        {"{\"state\":\"scene.kind\",\"op\":\"!=\",\"value\":\"menu\"}", 0},
        {"{\"state\":\"scene.loading\",\"op\":\"==\",\"value\":false}", 1},
        {"{\"state\":\"race.on\",\"op\":\"==\",\"value\":true}", 0},
        {"{\"state\":\"race.lap\",\"op\":\"==\",\"value\":1}", -1},    /* absent: no-state */
        {"{\"state\":\"race.lap\",\"op\":\"!=\",\"value\":1}", -1},    /* absent: no-state either way */
        {"{\"state\":\"frame\",\"op\":\"==\",\"value\":\"120\"}", 0},  /* a string is not the number */
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const size_t keep = s_a.used;
        char t[400];
        snprintf(t, sizeof t, "{\"id\":1,\"cmd\":\"wait\",\"frames\":1,\"until\":%s}", cases[i].cond);
        adj *v;
        adp_err e;
        if (adj_parse(t, strlen(t), &s_a, &v, why, sizeof why) != 0 || adp_decode(v, &s_a, &r, &e) != 0) {
            CHECK(0, "%s: did not decode", cases[i].cond);
            continue;
        }
        adp_out o;
        ao_init(&o);
        const int got = adp_state_test(r.until, state, &o);
        CHECK(got == cases[i].want, "%s: %d (was %s)", cases[i].cond, got, o.b ? o.b : "");
        ao_free(&o);
        s_a.used = keep;
    }
    (void)code;
}

/* ---- the tree (menu/menu_tree.c, linked in: the drawing's side stubbed here) ---- */
int menu_gx_mask_pass;
static unsigned s_drawing;
static struct { int id; float b[4]; } s_hits[8];
static int s_nhits;
uint32_t menu_gx_efb_width(void) { return 640; }
uint32_t menu_gx_efb_height(void) { return 480; }
unsigned menu_gx_drawing(void) { return s_drawing; }
int menu_gx_hits_drawn(void) { return s_nhits; }
int menu_gx_hit_drawn(int i, int *id, float box[4])
{
    if (i < 0 || i >= s_nhits)
        return 0;
    *id = s_hits[i].id;
    memcpy(box, s_hits[i].b, sizeof s_hits[i].b);
    return 1;
}
int menu_gx_screen_box(float x0, float y0, float x1, float y1, float box[4])   /* (the loaded space is EFB pixels) */
{
    box[0] = x0, box[1] = y0, box[2] = x1, box[3] = y1;
    return 1;
}
static void hit(int id, float x0, float y0, float x1, float y1)
{
    s_hits[s_nhits].id = id;
    s_hits[s_nhits].b[0] = x0, s_hits[s_nhits].b[1] = y0, s_hits[s_nhits].b[2] = x1, s_hits[s_nhits].b[3] = y1;
    s_nhits++;
}
/* one frame of a small page: options with a list of rows (ROWS in all, the drawn from FIRST), one focused; a second
 * row with the same key when DUP; a hit region no node names when STRAY; the page changing when CHANGING */
static void tree_frame(uint64_t f, int focus, int first, int dup, int stray, int changing)
{
    s_drawing++, s_nhits = 0;
    menu_tree_drawing();
    mt_page("options", changing);
    mt_push("options", MT_PAGE, NULL, 0, 0);
    mt_push("display", MT_PANEL, "DISPLAY", 0, 0);
    mt_list(40, first);
    for (int i = first; i < first + 4; i++) {
        hit(100 + i, 10, 40.0f * (float)(i - first), 300, 40.0f * (float)(i - first) + 38);
        mt_node(mt_k("row%d", i), MT_SWITCH, "Row", 100 + i, MT_IF(i == focus, MT_FOCUSED) | MT_IF(i == 2, MT_CHECKED),
                i == 2 ? "On" : "Off");
    }
    if (dup)
        mt_node(mt_k("row%d", first), MT_ROW, "Again", 0, 0, NULL);
    mt_pop();
    mt_node("bad key!", MT_BUTTON, "x", 0, 0, NULL);   /* (a bad key: logged once, not in the tree) */
    mt_pop();
    if (stray)
        hit(900, 500, 400, 600, 470);
    menu_tree_frame(f);
}
static int tree_cond(const char *cond, adp_out *o, char *code)
{
    char t[600], why[200];
    snprintf(t, sizeof t, "{\"id\":1,\"cmd\":\"wait\",\"frames\":1,\"until\":%s}", cond);
    adj *v;
    adp_err e;
    adp_req r;
    memset(&e, 0, sizeof e);
    code[0] = 0;
    if (adj_parse(t, strlen(t), &s_a, &v, why, sizeof why) != 0 || adp_decode(v, &s_a, &r, &e) != 0) {
        snprintf(code, 24, "decode");
        return -2;
    }
    memset(&e, 0, sizeof e);
    const int got = menu_tree_test(r.until, o, &e);
    if (got < 0)
        snprintf(code, 24, "%s", e.code[0] ? e.code : "?");
    return got;
}
static void test_tree(void)
{
    menu_tree_on = 1;
    s_a.used = 0;
    tree_frame(1, 1, 0, 0, 0, 0);
    int unnamed = -1;
    CHECK(menu_tree_nodes(&unnamed) == 7 && unnamed == 0, "nodes %d unnamed %d", menu_tree_nodes(NULL), unnamed);
    CHECK(menu_tree_has("options/display/row1") && !menu_tree_has("options/display/row9"), "has");
    adp_out o;
    ao_init(&o);
    menu_tree_json(&o, NULL);
    CHECK(o.b && strstr(o.b, "\"page\":\"options\"") && strstr(o.b, "\"changing\":false"), "json page: %s", o.b);
    CHECK(o.b && strstr(o.b, "\"id\":\"options/display/row1\"") && strstr(o.b, "\"focused\""), "json row: %s", o.b);
    CHECK(o.b && strstr(o.b, "\"count\":40") && strstr(o.b, "\"first\":0"), "json list: %s", o.b);
    CHECK(o.b && strstr(o.b, "{\"id\":\"options/bad key!\",\"role\":\"error\""), "a bad key is an error node: %s", o.b);
    CHECK(o.b && strstr(o.b, "\"rect\":[0.0156,0,0.4688,0.0792]"), "rect 0..1 of the picture: %s", o.b);
    ao_free(&o);
    ao_init(&o);
    menu_tree_json(&o, "options/display");
    CHECK(o.b && strstr(o.b, "row0") && !strstr(o.b, "\"id\":\"options\","), "under: %s", o.b);
    ao_free(&o);
    static const struct { const char *cond; int want; const char *code, *instead; } cases[] = {
        {"{\"page\":\"options\"}", 1, "", ""},
        {"{\"page\":\"main\"}", 0, "", "\"page\":\"options\""},
        {"{\"node\":{\"id\":\"options/display/row1\"}}", 1, "", ""},
        {"{\"node\":{\"id\":\"options/display/row1\"},\"is\":[\"focused\"]}", 1, "", ""},
        {"{\"node\":{\"id\":\"options/display/row0\"},\"is\":[\"focused\"]}", 0, "", "\"is\":[]"},
        {"{\"node\":{\"id\":\"options/display/row2\"},\"is\":[\"checked\"],\"value\":\"On\"}", 1, "", ""},
        {"{\"node\":{\"id\":\"options/display/row2\"},\"not\":[\"checked\"]}", 0, "", "\"value\":\"On\""},
        {"{\"node\":{\"id\":\"options/display/row3\"},\"value\":\"On\"}", 0, "", "\"value\":\"Off\""},
        {"{\"node\":{\"id\":\"options/display/rov3\"}}", 0, "", "\"nearest\""},
        {"{\"node\":{\"role\":\"switch\"}}", -1, "ambiguous", "options/display/row3"},
        {"{\"node\":{\"role\":\"switch\",\"label\":\"Row\",\"under\":\"options/display\"}}", -1, "ambiguous", ""},
        {"{\"node\":{\"role\":\"panel\",\"label\":\"DISPLAY\"}}", 1, "", ""},
        {"{\"node\":{\"role\":\"unnamed\"}}", 0, "", ""},
        {"{\"gone\":{\"id\":\"options/display/row9\"}}", 1, "", ""},
        {"{\"gone\":{\"id\":\"options/display/row1\"}}", 0, "", "\"matches\":1"},
        {"{\"count\":{\"role\":\"switch\"},\"op\":\"==\",\"n\":4}", 1, "", ""},
        {"{\"count\":{\"role\":\"switch\"},\"op\":\">\",\"n\":4}", 0, "", "\"count\":4"},
        {"{\"still\":1}", 1, "", ""},
        {"{\"still\":5}", 0, "", "\"still\":1"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const size_t keep = s_a.used;
        char code[24];
        ao_init(&o);
        const int got = tree_cond(cases[i].cond, &o, code);
        CHECK(got == cases[i].want && !strcmp(code, cases[i].code) && (!cases[i].instead[0] || (o.b && strstr(o.b, cases[i].instead))),
              "%s: %d %s (instead %s)", cases[i].cond, got, code, o.b ? o.b : "");
        ao_free(&o);
        s_a.used = keep;
    }
    /* still counts equal frames: the same drawing four more times */
    for (uint64_t f = 2; f <= 5; f++)
        tree_frame(f, 1, 0, 0, 0, 0);
    char code[24];
    ao_init(&o);
    CHECK(tree_cond("{\"still\":5}", &o, code) == 1, "still 5: %s", o.b ? o.b : "");
    ao_free(&o);
    /* the focus moved: no longer still; the page changing: page fails, says changing */
    tree_frame(6, 2, 0, 0, 0, 1);
    ao_init(&o);
    CHECK(tree_cond("{\"still\":2}", &o, code) == 0, "still after a change: %s", o.b ? o.b : "");
    ao_free(&o);
    ao_init(&o);
    CHECK(tree_cond("{\"page\":\"options\"}", &o, code) == 0 && o.b && strstr(o.b, "\"changing\":true"), "changing: %s",
          o.b ? o.b : "");
    ao_free(&o);
    /* a duplicate id: an error node, the first kept */
    tree_frame(7, 1, 0, 1, 0, 0);
    ao_init(&o);
    menu_tree_json(&o, NULL);
    CHECK(o.b && strstr(o.b, "\"role\":\"error\""), "duplicate: %s", o.b);
    ao_free(&o);
    ao_init(&o);
    CHECK(tree_cond("{\"node\":{\"id\":\"options/display/row0\"}}", &o, code) == 1, "duplicate: the first kept: %s %s", code,
          o.b ? o.b : "");
    ao_free(&o);
    /* a stray hit region: one unnamed node, only a bare role locator finds it */
    tree_frame(8, 1, 0, 0, 1, 0);
    CHECK(menu_tree_nodes(&unnamed) == 8 && unnamed == 1, "unnamed %d", unnamed);
    ao_init(&o);
    CHECK(tree_cond("{\"node\":{\"role\":\"unnamed\"}}", &o, code) == 1, "unnamed found: %s", o.b ? o.b : "");
    ao_free(&o);
    /* a scrolled list: only the drawn rows, count all, first the first drawn */
    tree_frame(9, 13, 12, 0, 0, 0);
    ao_init(&o);
    menu_tree_json(&o, NULL);
    CHECK(o.b && strstr(o.b, "\"count\":40") && strstr(o.b, "\"first\":12") && strstr(o.b, "row15") && !strstr(o.b, "row11")
              && !strstr(o.b, "row16"), "long list: %s", o.b);
    ao_free(&o);
    /* no drawing this frame: an empty tree, the page null */
    menu_tree_frame(10);
    CHECK(menu_tree_nodes(NULL) == 0, "no drawing: %d nodes", menu_tree_nodes(NULL));
    ao_init(&o);
    menu_tree_json(&o, NULL);
    CHECK(o.b && strstr(o.b, "\"page\":null"), "no drawing: %s", o.b);
    ao_free(&o);
    /* the driver off: nothing collected, no argument evaluated */
    menu_tree_on = 0;
    int evaluated = 0;
    s_drawing++;
    menu_tree_drawing();
    mt_node(mt_k("x%d", ++evaluated), MT_ROW, NULL, 0, 0, NULL);
    CHECK(evaluated == 0, "an argument was evaluated with the driver off");
    s_a.used = 0;
}

int main(void)
{
    test_framing();
    test_json();
    test_handshake();
    test_requests();
    test_conditions();
    test_state();
    test_tree();
    printf("driver_proto_test: %s (%d checks, %d failed)\n", s_failed ? "FAILED" : "PASS", s_checks, s_failed);
    return s_failed ? 1 : 0;
}
