/* app_driver_proto.h: the driver's wire protocol as pure functions over bytes (port/native/driver/PROTOCOL.md, version 1;
 * handbook/driver.md). No socket, no thread, no state of the program's: the unit test (tools/driver-proto-test.c) and the
 * fuzzer (tools/driver-fuzz.sh) call these directly, and app_driver.c is their only other caller.
 *
 *   framing     adp_line_check: a line's bytes (UTF-8, no NUL)
 *   JSON        adj_parse: RFC 8259 text into a small tree in an arena (strict: no duplicate member, no trailing text,
 *               at most ADP_DEPTH deep); adp_out: the writer (escaped strings, numbers as JSON has them)
 *   handshake   adp_hello_parse, adp_auth_parse, adp_hmac_hex, adp_equal_ct (HMAC-SHA1 over app_sha1.c)
 *   requests    adp_decode: one request line into adp_req, every member checked (unknown-member, bad-value), the
 *               `wait` condition into adp_cond
 *   conditions  adp_state_test: a `state` leaf against the state's own JSON
 *
 * Why a reader of its own and not picojson (the tree's JSON reader; app_json.h is its pre-check): the driver's units are
 * C program units (winabi's SysV on Windows), picojson is C++ and a host unit's call on every line would cross the ABI
 * rule (handbook/app.md "ABI rules"); and the protocol must refuse what picojson takes silently (a member given twice:
 * picojson keeps the last, so `{"frames":1,"frames":36000}` would pass as a typo's default).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_DRIVER_PROTO_H
#define APP_DRIVER_PROTO_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ADP_PROTO 1
#define ADP_LINE_MOST (64 * 1024)          /* a line to the game, its \n left out */
#define ADP_OUT_MOST (4 * 1024 * 1024)     /* a line to the client */
#define ADP_DEPTH 32                       /* JSON nested at most this deep */
#define ADP_COND_DEPTH 16                  /* `wait`'s all/any/not at most this deep */
#define ADP_TEXT_MOST 256                  /* `text`'s code points */
#define ADP_FRAMES_MOST 36000              /* `advance` and `wait` */
#define ADP_NAME_MOST 128                  /* `shot`'s file name */

/* ---- framing ---- */
enum { ADP_LINE_OK = 0, ADP_LINE_UTF8 = 1, ADP_LINE_NUL = 2, ADP_LINE_LONG = 3 };
/* the line's bytes (without its \n): ADP_LINE_OK, or why the framing cannot go on (the game then says `fatal`) */
int adp_line_check(const char *b, size_t n);
const char *adp_line_why(int code);

/* ---- JSON ---- */
typedef enum { ADJ_NULL, ADJ_BOOL, ADJ_NUM, ADJ_STR, ADJ_ARR, ADJ_OBJ } adj_kind;
typedef struct adj {
    adj_kind kind;
    int b;                    /* ADJ_BOOL */
    double num;               /* ADJ_NUM */
    int is_int;               /* ADJ_NUM written with no fraction and no exponent, |value| <= 2^53 */
    long long i;              /* ... then its value */
    const char *s;            /* ADJ_STR: UTF-8, NUL-ended (a \u0000 in it: has_nul) */
    size_t len;
    int has_nul;
    const char *key;          /* a member's name (in an object), NUL-ended */
    size_t key_len;
    struct adj *first, *next; /* ADJ_ARR's items, ADJ_OBJ's members, in order */
    int n;                    /* their count */
} adj;
typedef struct adp_arena {
    char *mem;
    size_t cap, used;
} adp_arena;
/* parse TEXT (n bytes) whole into the arena: 0 and *out, or -1 and why (plain words) */
int adj_parse(const char *text, size_t n, adp_arena *a, adj **out, char *why, size_t why_n);
const adj *adj_get(const adj *obj, const char *key);   /* an object's member, NULL none */
const char *adj_kind_name(adj_kind k);

/* the writer: a line built in memory, at most ADP_OUT_MOST bytes (past it `over` is set and nothing more is kept) */
typedef struct adp_out {
    char *b;
    size_t n, cap;
    int over, failed;
} adp_out;
void ao_init(adp_out *o);
void ao_free(adp_out *o);
void ao_clear(adp_out *o);
void ao_raw(adp_out *o, const char *s);
void ao_rawn(adp_out *o, const char *s, size_t n);
void ao_str(adp_out *o, const char *s);              /* a JSON string (escaped; bytes that are not UTF-8 as U+FFFD) */
void ao_strn(adp_out *o, const char *s, size_t n);
void ao_int(adp_out *o, long long v);
void ao_num(adp_out *o, double v);                   /* a finite number, shortest form that reads back; else null */
void ao_bool(adp_out *o, int v);
void ao_json(adp_out *o, const adj *v);              /* a parsed value written again */

/* ---- the handshake ---- */
/* hello: {"driver":"piconet","proto":N,"nonce":"<32 hex>"}: 0 and *proto, nonce (33 bytes), or -1 and why */
int adp_hello_parse(const char *line, size_t n, adp_arena *a, int *proto, char nonce[33], char *why, size_t why_n);
/* auth: {"auth":{"mac":"<40 hex>"}}: 0 and mac (41 bytes), or -1 and why */
int adp_auth_parse(const char *line, size_t n, adp_arena *a, char mac[41], char *why, size_t why_n);
/* 64 hex digits into 32 bytes: 0, else -1 */
int adp_key_parse(const char *hex, uint8_t key[32]);
/* HMAC-SHA1 (RFC 2104) of MSG under the 32-byte key, as 40 lower-case hex digits */
void adp_hmac_hex(const uint8_t key[32], const char *msg, size_t n, char hex[41]);
/* 1 when the n bytes are equal, in time that does not depend on where they differ */
int adp_equal_ct(const char *a, const char *b, size_t n);
/* 1 when s (NUL-ended) is exactly n lower-case hex digits */
int adp_is_hex(const char *s, size_t n);

/* ---- requests ---- */
typedef enum {
    ADP_PING, ADP_CLOCK, ADP_ADVANCE, ADP_PAD_PLUG, ADP_PAD_UNPLUG, ADP_PAD, ADP_KEY, ADP_TEXT, ADP_MOUSE, ADP_TREE,
    ADP_WAIT, ADP_STATE, ADP_REPORT, ADP_SHOT, ADP_QUIT, ADP_CMD_COUNT
} adp_cmd;
const char *adp_cmd_name(adp_cmd c);

/* SDL's gamepad buttons, by the protocol's names (bit b: SDL_GamepadButton b) */
enum { ADP_BUTTON_COUNT = 15 };
const char *adp_button_name(int b);   /* a b x y back guide start ls rs lb rb dup ddown dleft dright */
/* the pad types (`pad.plug` type): 0 xbox 1 playstation 2 switch 3 gamecube 4 steam */
enum { ADP_PAD_TYPES = 5 };
const char *adp_pad_type_name(int t);
/* the keys (app_driver_keys.h rows) */
int adp_key_count(void);
const char *adp_key_name(int k);

/* the axes of `pad`: lx ly rx ry (-1..1, SDL's: x right +, y down +), lt rt (0..1) */
enum { ADP_AXES = 6 };

typedef struct adp_loc {
    const char *id, *role, *label, *label_has, *under;   /* NULL: not given */
} adp_loc;
typedef enum { ADC_PAGE, ADC_NODE, ADC_GONE, ADC_COUNT, ADC_STATE, ADC_STILL, ADC_ALL, ADC_ANY, ADC_NOT } adp_ckind;
enum { ADP_OP_EQ, ADP_OP_NE, ADP_OP_LT, ADP_OP_LE, ADP_OP_GT, ADP_OP_GE };
typedef struct adp_cond {
    adp_ckind kind;
    const adj *src;                 /* the condition as sent (written back in a timeout's `failed`) */
    const char *page;               /* ADC_PAGE */
    adp_loc loc;                    /* ADC_NODE, ADC_GONE, ADC_COUNT */
    const char **is, **not_;        /* ADC_NODE: "is" and "not" (n_is, n_not) */
    int n_is, n_not;
    const char *value;              /* ADC_NODE: "value", NULL none */
    int op;                         /* ADC_COUNT, ADC_STATE */
    long long n;                    /* ADC_COUNT */
    const char *path;               /* ADC_STATE: a dotted path into `state` */
    const adj *want;                /* ADC_STATE: the value compared with (a number, string, bool or null) */
    long long still;                /* ADC_STILL: frames */
    struct adp_cond *kids;          /* ADC_ALL, ADC_ANY (n_kids), ADC_NOT (one) */
    int n_kids;
} adp_cond;

typedef struct adp_req {
    int has_id;
    long long id;
    adp_cmd cmd;
    int held;                       /* clock: 1 held, 0 free */
    long long frames;               /* advance, wait */
    int pad;                        /* pad.plug, pad.unplug, pad: 1..4 */
    int pad_type;                   /* pad.plug */
    int has_buttons;
    uint32_t buttons;               /* pad: SDL button bits */
    uint32_t axes_given;            /* pad: bit a set when axis a was given */
    float axes[ADP_AXES];
    int key, down;                  /* key */
    const char *text;               /* text: UTF-8, its code points <= ADP_TEXT_MOST */
    size_t text_len;
    int has_x, has_y;               /* mouse */
    float x, y;
    int has_mbuttons;
    uint32_t mbuttons;              /* bit 0 left, 1 right, 2 middle */
    int wheel, leave;
    const char *under;              /* tree: NULL none */
    adp_cond *until;                /* wait */
    const char *file;               /* shot: a plain file name (no folder), ends .png */
    int width;                      /* shot: 0 full */
} adp_req;

typedef struct adp_err {
    char code[24];                  /* PROTOCOL.md's error codes */
    char message[300];
} adp_err;

/* a request line's parsed object into r (strings point into the arena's tree): 0, or -1 and the error. r->has_id says
 * whether an id was read (the error's reply then carries it, else "id":null) */
int adp_decode(const adj *line, adp_arena *a, adp_req *r, adp_err *e);
/* the id alone from a line (for `busy` and errors before the rest is read): 1 and *id, 0 none */
int adp_peek_id(const adj *line, long long *id);

/* a ADC_STATE leaf against STATE (the `state` reply's object): 1 true, 0 false, -1 the state has no such member now
 * (`wait` fails at once: no-state); INSTEAD gets what was there (JSON) */
int adp_state_test(const adp_cond *c, const adj *state, adp_out *instead);
/* the op's word (== != < <= > >=) */
const char *adp_op_name(int op);
/* compare two numbers by op */
int adp_op_num(int op, double a, double b);

#ifdef __cplusplus
}
#endif
#endif
