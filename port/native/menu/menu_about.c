/* menu_about.c: Options' ABOUT page (menu_about.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "menu_about.h"
#include "menu_internal.h"
#include "menu_tune.h"
#include "menu_2d.h"
#include "menu_ui.h"
#include "app_version.h"   /* (APP_VERSION: macros only) */
#include "app_paths.h"     /* (Layout: which layout runs) */

const char *(*menu_about_build)(void);

/* the repository's own texts, carried in the program (C23's #embed, clang's extension in gnu17) */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
static const char s_notices[] = {
#embed "../../../THIRD-PARTY-NOTICES.md"
    , 0};
static const char s_licence[] = {
#embed "../../../LICENSE"
    , 0};
#pragma clang diagnostic pop

#define ROW_HEAD (-3)              /* (menu_options.c's) */
#define TEXT_SIZE 28.0f
#define LINE_H 36.0f

/* ---- the rows ---- */
enum { A_VERSION, A_SOURCE, A_PICONET, A_DECOMP, A_UNLEASHED, A_GAME, A_TEXTURES, A_LAYOUT, A_GXPLUS, A_PART0 };
/* the notices' parts by their heading (a word of it): the row's name and its licence in short (the full text is the
 * part's own). A heading not named here keeps its own words and no licence word; "The runtime libraries" is only the
 * line over the libraries that follow it */
static const struct { const char *match, *name, *licence; } s_known[] = {
    {"profanity-list", "profanity-list (chat's word lists)", "MIT"},
    {"m-overlay", "m-overlay (input display art)", "MIT"},
    {"Kenney", "Kenney Input Prompts", "CC0"},
    {"stb_image", "stb_image", "MIT or public domain"},
    {"stb_truetype", "stb_truetype (font letters)", "MIT or public domain"},
    {"picojson", "picojson", "BSD-2-Clause"},
    {"liblzma", "liblzma (replay packing)", "Public domain"},
    {"Zstandard", "Zstandard and xxHash", "BSD"},
    {"curl", "curl", "curl licence"},
    {"Mbed TLS", "Mbed TLS", "Apache 2.0"},
    {"Embree", "Embree (the sound's ray tracing)", "Apache 2.0"},
    {"Update.exe", "Velopack's installer: Rust libraries", "MIT and others"},
    {"Rust crates", "Velopack's Rust libraries", "MIT and others"},
    {"Velopack", "Velopack (installer and updates)", "MIT"},
    {"Aurora", "The renderer, with lines from Aurora", "MPL-2.0, MIT and others"},
    {"FreeType", "FreeType (the renderer's letters)", "FreeType License"},
    {"Dawn", "Dawn (WebGPU)", "BSD-3-Clause"},
    {"libusb", "libusb", "LGPL-2.1"},
    {"SDL", "SDL", "zlib"},
    {"libpng", "libpng", "libpng"},
    {"zlib-ng", "zlib-ng", "zlib"},
    {"Visual C++", "Visual C++ runtime", "Microsoft"},
    {"fonts", "Saira fonts", "SIL OFL 1.1"},
    {"Apache License", "Apache License 2.0", "Licence text"},
    {"The runtime libraries", NULL, NULL},
};
typedef struct {
    char name[64];
    const char *licence;
    int start, end;                /* the part's text in s_notices (after its heading's line) */
    int known;                     /* its s_known row (-1 none: its heading's own words) */
} part;
static part s_part[MENU_ABOUT_ITEMS - A_PART0];
static int s_nparts = -1;

static void parts_read(void)
{
    if (s_nparts >= 0)
        return;
    s_nparts = 0;
    const char *s = s_notices;
    int at = -1;                   /* the part being read */
    for (const char *p = s; *p;) {
        const char *e = strchr(p, '\n');
        const int len = e ? (int)(e - p) : (int)strlen(p);
        const int head = len > 3 && p[0] == '#' && p[1] == '#' && (p[2] == ' ' || (p[2] == '#' && p[3] == ' '));
        if (head) {
            if (at >= 0)
                s_part[at].end = (int)(p - s);
            at = -1;
            const char *h = p + (p[2] == ' ' ? 3 : 4);
            char words[96];
            snprintf(words, sizeof words, "%.*s", (int)(p + len - h), h);
            const char *name = words, *lic = NULL;
            int skip = 0, known = -1;
            for (size_t k = 0; k < sizeof s_known / sizeof s_known[0]; k++)
                if (strstr(words, s_known[k].match)) {
                    skip = !s_known[k].name, name = s_known[k].name, lic = s_known[k].licence, known = (int)k;
                    break;
                }
            if (!skip && s_nparts < (int)(sizeof s_part / sizeof s_part[0])) {
                part *q = &s_part[s_nparts];
                snprintf(q->name, sizeof q->name, "%s", name);
                q->licence = lic;
                q->known = known;
                q->start = e ? (int)(e + 1 - s) : (int)(p + len - s);
                q->end = (int)strlen(s);
                at = s_nparts++;
            }
        }
        p = e ? e + 1 : p + len;
    }
}

int mab_rows(mab_row *out, int max)
{
    parts_read();
    int n = 0;
#define ROW(i, l, ln) do { if (n < max) out[n++] = (mab_row){(i), (l), (ln)}; } while (0)
    ROW(ROW_HEAD, "PICONET", 0);
    ROW(MENU_ABOUT_ITEM0 + A_VERSION, "Version", 0);
    ROW(MENU_ABOUT_ITEM0 + A_LAYOUT, "Layout", 0);
    ROW(MENU_ABOUT_ITEM0 + A_PICONET, "Made by", "Piconet: F-Zero GX online, on the PC. piconet.live");
    ROW(MENU_ABOUT_ITEM0 + A_SOURCE, "Source code",
        "github.com/piconet-live/piconet-native. Free software under the Mozilla Public License 2.0.");
    ROW(ROW_HEAD, "CREDITS", 0);
    ROW(MENU_ABOUT_ITEM0 + A_DECOMP, "Game code",
        "The game is built from the F-Zero GX decompilation (karamzov123/fzero-gx-decomp), compiled for the PC. Thanks to everyone who works on it.");
    ROW(MENU_ABOUT_ITEM0 + A_UNLEASHED, "GX Unleashed", "The Stats offline races run on by default, by AKC12 and Twilight.");
    ROW(MENU_ABOUT_ITEM0 + A_GXPLUS, "F-Zero GX+", "Stats a race can run on: a rebalance of every machine and custom part, by Emarcee.");
    ROW(MENU_ABOUT_ITEM0 + A_GAME, "F-Zero GX",
        "F-Zero GX is Nintendo's game, made with Sega's Amusement Vision. Piconet holds none of it: it plays from your own game disc.");
    ROW(MENU_ABOUT_ITEM0 + A_TEXTURES, "Custom textures", "Texture packs made for the Dolphin emulator load as they are.");
    ROW(ROW_HEAD, "LIBRARIES AND ART", 0);
    for (int k = 0; k < s_nparts; k++)
        ROW(MENU_ABOUT_ITEM0 + A_PART0 + k, s_part[k].name, "Its notice and licence, in full.");
#undef ROW
    return n;
}
/* a row's key in the driver's tree (menu_tree.h): the row's name in the code, a part's by the word that matches its
 * heading (s_known's: "sdl", "mbed_tls"), never the words shown */
const char *mab_key(int item)
{
    static const char *const fixed[A_PART0] = {"version", "source", "made_by", "decomp", "unleashed", "game", "textures", "layout", "gx_plus"};
    static char k[MENU_ABOUT_ITEMS][32];
    const int i = item - MENU_ABOUT_ITEM0;
    if (i < 0 || i >= MENU_ABOUT_ITEMS)
        return "unknown";
    if (i < A_PART0)
        return fixed[i];
    parts_read();
    const int p = i - A_PART0;
    if (p < s_nparts && s_part[p].known >= 0) {
        const char *m = s_known[s_part[p].known].match;
        size_t n = 0;
        for (; m[n] && n + 1 < sizeof k[i]; n++)
            k[i][n] = m[n] >= 'A' && m[n] <= 'Z' ? (char)(m[n] + 32) : (m[n] == ' ' || m[n] == '+') ? '_' : m[n];
        k[i][n] = 0;
    } else
        snprintf(k[i], sizeof k[i], "part%d", p);
    return k[i];
}
int mab_is_item(int item) { return item >= MENU_ABOUT_ITEM0 && item < MENU_ABOUT_ITEM0 + MENU_ABOUT_ITEMS; }
static int has_text(int k) { return k == A_SOURCE || (k >= A_PART0 && k - A_PART0 < s_nparts); }
int mab_look(int item, menu_opt_look *o)
{
    const int k = item - MENU_ABOUT_ITEM0;
    memset(o, 0, sizeof *o);
    o->kind = MENU_OPT_ACTION;
    switch (k) {
    case A_VERSION: {
        const char *b = menu_about_build ? menu_about_build() : NULL;
        snprintf(o->value, sizeof o->value, APP_VERSION "%s%s", b && b[0] ? ", build " : "", b ? b : "");
        snprintf(o->line, sizeof o->line, APP_NAME " " APP_VERSION "%s%s.", b && b[0] ? ", built from " : "", b ? b : "");
        break;
    }
    case A_LAYOUT: {   /* (as Storage's Layout row: app_paths.h) */
        const app_layout l = app_paths_layout();
        snprintf(o->value, sizeof o->value, "%s", l == APP_LAYOUT_PORTABLE ? "Portable" : l == APP_LAYOUT_DATA ? "Data folder"
                                                  : l == APP_LAYOUT_NONE ? "None" : "Installed");
        if (l != APP_LAYOUT_NONE)
            snprintf(o->line, sizeof o->line, "%.240s", app_path_default(APP_PATH_USER));
        break;
    }
    case A_PICONET: snprintf(o->value, sizeof o->value, "deep40k"); break;
    case A_SOURCE: snprintf(o->value, sizeof o->value, "MPL-2.0"); break;
    case A_DECOMP: snprintf(o->value, sizeof o->value, "F-Zero GX decompilation"); break;
    case A_UNLEASHED: snprintf(o->value, sizeof o->value, "AKC12 and Twilight"); break;
    case A_GXPLUS: snprintf(o->value, sizeof o->value, "Emarcee"); break;
    case A_GAME: snprintf(o->value, sizeof o->value, "Nintendo, Sega"); break;
    case A_TEXTURES: snprintf(o->value, sizeof o->value, "Dolphin's format"); break;
    default:
        if (k >= A_PART0 && k - A_PART0 < s_nparts)
            snprintf(o->value, sizeof o->value, "%s", s_part[k - A_PART0].licence ? s_part[k - A_PART0].licence : "");
        else
            return 1;
    }
    return 0;
}
const char *mab_ok_word(int item) { return has_text(item - MENU_ABOUT_ITEM0) ? "Read" : NULL; }

/* ---- the viewer: the text cut into lines that fit, once (and again only when the panel's width changes) ---- */
static struct {
    int open, item;
    const char *src;               /* its text and length */
    int len;
    char *text;                    /* the text as shown: indents, `marks` and **bold** marks left out */
    int *ls, *ll, nl, cap;         /* each line's start and length in text */
    float *ly, height;             /* each line's top (a blank line between paragraphs is half a line), all of them */
    float width;                   /* the width it was cut for */
    mui_scroll sc;
    int pwas;
    double last;
    char title[64];
    const char *licence;
} V;

static void add_line(int s, int l)
{
    if (V.nl == V.cap) {
        const int cap = V.cap ? V.cap * 2 : 512;
        int *a = realloc(V.ls, sizeof(int) * (size_t)cap), *b = a ? realloc(V.ll, sizeof(int) * (size_t)cap) : NULL;
        if (a)
            V.ls = a;
        if (b)
            V.ll = b;
        float *y = b ? realloc(V.ly, sizeof(float) * (size_t)cap) : NULL;
        if (!y)
            return;
        V.ly = y, V.cap = cap;
    }
    V.ls[V.nl] = s, V.ll[V.nl] = l, V.ly[V.nl] = V.height, V.nl++;
    V.height += l ? LINE_H : LINE_H / 2;
}
static void cut(float width)
{
    V.width = width, V.nl = 0, V.height = 0;
    static int starts[512];
    for (int p = 0; p < V.len;) {
        int e = p;
        while (e < V.len && V.text[e] != '\n')
            e++;
        if (e == p)
            add_line(p, 0);
        else {   /* (the line ended in place for the cut, then given its newline back) */
            const char was = V.text[e];
            V.text[e] = 0;
            const int n = mui_wrap(MENU_UI, V.text + p, TEXT_SIZE, width, starts, 512);
            for (int i = 0; i < n; i++) {
                int l = (i + 1 < n ? starts[i + 1] : e - p) - starts[i];
                while (l > 0 && V.text[p + starts[i] + l - 1] == ' ')
                    l--;
                add_line(p + starts[i], l);
            }
            V.text[e] = was;
        }
        p = e + 1;
    }
}
/* the width of the licence text (indented 4) that starts at p: its longest line, trailing spaces left out */
static int code_width(const char *src, int p, int len)
{
    int w = 0;
    while (p < len) {
        int e = p;
        while (e < len && src[e] != '\n')
            e++;
        int t = e;
        while (t > p && (src[t - 1] == ' ' || src[t - 1] == '\r'))
            t--;
        if (t > p && (e - p < 4 || memcmp(src + p, "    ", 4)))
            break;                             /* (a line not indented: the text has ended) */
        if (t - p - 4 > w)
            w = t - p - 4;
        p = e + 1;
    }
    return w > 0 ? w : 1;
}
/* a line that starts an item of a list ("1." "2)" "(a)" "(iv)" "a)" "-" "*") or a copyright line */
static int item_start(const char *s, int n)
{
    int i = 0;
    if (n >= 9 && !memcmp(s, "Copyright", 9))
        return 1;
    if (n >= 2 && (s[0] == '-' || s[0] == '*') && s[1] == ' ')
        return 1;
    if (n >= 1 && s[0] == '(') {
        i = 1;
        while (i < n && i <= 5 && isalnum((unsigned char)s[i]))
            i++;
        return i > 1 && i < n && s[i] == ')';
    }
    while (i < n && isdigit((unsigned char)s[i]))
        i++;
    if (i == 0 && n >= 2 && isalpha((unsigned char)s[0]) && s[1] == ')')
        i = 1;
    return i > 0 && i < n && (s[i] == '.' || s[i] == ')') && (i + 1 == n || s[i + 1] == ' ');
}
void mab_open(int item)
{
    const int k = item - MENU_ABOUT_ITEM0;
    if (!has_text(k))
        return;
    const char *src = s_licence;
    int len = (int)strlen(s_licence);
    if (k == A_SOURCE)
        snprintf(V.title, sizeof V.title, "MOZILLA PUBLIC LICENSE 2.0"), V.licence = NULL;
    else {
        const part *q = &s_part[k - A_PART0];
        src = s_notices + q->start, len = q->end - q->start;
        snprintf(V.title, sizeof V.title, "%s", q->name), V.licence = q->licence;
        for (char *c = V.title; *c; c++)   /* (the display face: capitals) */
            *c = (char)toupper((unsigned char)*c);
    }
    free(V.text);
    V.text = malloc((size_t)len + 2);   /* (a newline added after the last line, and the end) */
    if (!V.text)
        return;
    const int md = k != A_SOURCE;             /* (the notices are markdown; LICENSE is plain text, its ` kept) */
    int n = 0, prose = 0;                     /* (the last line written was prose, not ended yet) */
    int was_long = 0, was_ind = 0, block = 0; /* (the last licence line: near its block's width, its indent; that width) */
    for (int p = 0; p < len;) {               /* line by line: the markdown's marks out */
        int e = p;
        while (e < len && src[e] != '\n')
            e++;
        int s = p;
        const int code = e - s >= 4 && !memcmp(src + s, "    ", 4);
        if (code)
            s += 4;
        const int blank = e == s || (e - s == 1 && src[s] == '\r');
        int ind = 0;
        while (s + ind < e && src[s + ind] == ' ')
            ind++;
        if (!code)
            block = 0;
        else if (!block)
            block = code_width(src, p, len);
        /* prose is cut into lines in the file only to be read there: its lines run on as one paragraph (a blank line, a
         * list's "- " or a heading ends it). A licence's text (indented) is cut the same way for its file's width: a
         * line near that width runs on into the next, unless the next starts an item ("1.", "(a)", "-", "Copyright") or steps
         * back left; a short line (a title, a copyright line) ends where it is. Its indents are left out */
        if (prose && !code && !blank && src[s] != '-' && src[s] != '#')
            V.text[n - 1] = ' ';
        else if (code && !blank && was_long && ind >= was_ind && ind <= 12 && !item_start(src + s + ind, e - s - ind))
            V.text[n - 1] = ' ';
        if (blank && n >= 2 && V.text[n - 1] == '\n' && V.text[n - 2] == '\n') {   /* (one blank line, never two) */
            p = e + 1;
            continue;
        }
        {
            int t = e;
            while (t > s && (src[t - 1] == ' ' || src[t - 1] == '\r'))
                t--;
            was_long = code && !blank && ind <= 12 && (t - (p + 4)) * 10 >= block * 6;   /* (deeper: a title, centred) */
            was_ind = ind;
        }
        s += ind;   /* (indents left out: every paragraph starts at the left) */
        for (int i = s; i < e; i++) {
            if (src[i] == '\r' || (md && (src[i] == '`' || (src[i] == '*' && i + 1 < e && src[i + 1] == '*' && (i++, 1)))))
                continue;
            if (src[i] == ' ' && n > 0 && V.text[n - 1] == ' ')   /* (one space between words, as the face is drawn) */
                continue;
            V.text[n++] = src[i];
        }
        V.text[n++] = '\n';
        prose = !code && !blank;
        p = e + 1;
    }
    while (n > 0 && (V.text[n - 1] == '\n'))   /* (the blank lines at the end) */
        n--;
    {   /* and at the start */
        int s = 0;
        while (s < n && V.text[s] == '\n')
            s++;
        memmove(V.text, V.text + s, (size_t)(n - s)), n -= s;
    }
    V.text[n] = 0, V.len = n;
    V.width = 0, V.open = 1, V.item = item, V.pwas = 0, V.last = 0;
    mui_scroll_init(&V.sc, LINE_H, 0);
}
int mab_viewing(void) { return V.open; }
void mab_close(void) { V.open = 0; }
void mab_update(double now, uint32_t pr, uint32_t held)
{
    if (!V.open)
        return;
    if (pr & MENU_BTN_BACK) {
        V.open = 0;
        return;
    }
    const double dt = V.last > 0 && now > V.last ? now - V.last : 0;
    V.last = now;
    const int dir = (held & MENU_BTN_DOWN) ? 1 : (held & MENU_BTN_UP) ? -1 : (pr & MENU_BTN_DOWN) ? 1 : (pr & MENU_BTN_UP) ? -1 : 0;
    mui_scroll_update(&V.sc, dir, dt > 0.1 ? 0.1 : dt);
    if (pr & MENU_BTN_R)
        mui_scroll_page(&V.sc, 1);
    else if (pr & MENU_BTN_L)
        mui_scroll_page(&V.sc, -1);
}
void mab_wheel(float turns)
{
    if (V.open)
        mui_scroll_wheel(&V.sc, turns);
}
void mab_pointer(float y, int valid, int held, double now)
{
    if (!V.open)
        return;
    const int pressed = valid && held && !V.pwas;
    V.pwas = held;
    if (valid || !held)
        mui_scroll_pointer(&V.sc, y, pressed, held, now);
}
void mab_draw(float x0, float y0, float x1, float y1, float a, double now)
{
    (void)now;
    if (!V.open)
        return;
    const float tx = x0 + 40, ty = y0 + 30, w = x1 - x0 - 80 - 24;
    m2_tx(tx, ty, MENU_DISPLAY, V.title, 34, 0, TC(MENU_WHITE));
    if (V.licence && V.licence[0])
        m2_tx(x1 - 48, ty, MENU_UI, V.licence, 28, 1, TC(MENU_DIM));
    const float vy0 = y0 + 78, vy1 = y1;
    m2_line(x0 + 24, vy0 - 8, x1 - 24, vy0 - 8, 2, 0x2A2E2AFFu);
    if (w != V.width)
        cut(w);
    mui_scroll_set_content(&V.sc, V.height, vy1 - vy0);
    const float off = V.sc.offset;
    int first = 0, last = V.nl;   /* (the first line whose bottom is in view: a halving search over the tops) */
    while (first < last) {
        const int mid = (first + last) / 2;
        if (V.ly[mid] + LINE_H <= off)
            first = mid + 1;
        else
            last = mid;
    }
    char buf[1200];
    for (int i = first; i < V.nl; i++) {
        const float top = vy0 + V.ly[i] - off;
        if (top > vy1)
            break;
        /* a line only partly in view fades by how much of it is out (the panel has no clip of its own) */
        const float out = top < vy0 ? (vy0 - top) / LINE_H : top + LINE_H > vy1 ? (top + LINE_H - vy1) / LINE_H : 0;
        if (out >= 1 || !V.ll[i])
            continue;
        const int l = V.ll[i] < (int)sizeof buf - 1 ? V.ll[i] : (int)sizeof buf - 1;
        memcpy(buf, V.text + V.ls[i], (size_t)l), buf[l] = 0;
        m2_group(0, 1, a * (1 - out) * (1 - out));
        m2_tx(tx, top + LINE_H / 2, MENU_UI, buf, TEXT_SIZE, 0, TC(MENU_WHITE));
    }
    m2_group(0, 1, a);
    mui_scroll_draw_bar(&V.sc, x1 - 14, vy0, vy1, a);
}
