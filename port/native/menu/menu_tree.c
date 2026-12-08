/* menu_tree.c: the interface's tree for the driver (menu_tree.h; PROTOCOL.md "The tree"). The game's thread only.
 * Nothing here changes what is drawn, what the pointer finds or what a page decides: the drawing's calls are written
 * down, and at the frame's place (menu_tree_frame) they and the drawing's hit regions (menu_gx_hits_drawn, a read)
 * become the tree the requests read.
 *
 * Two trees: the one being said (C, by the drawing now) and the one read (P, the last finished frame's). A drawing
 * starting (menu_gx_begin) lets go of what C held, so the last drawing of a frame is its tree, as its hit regions are
 * the pointer's. menu_tree_frame finishes C (ids checked, rects, the unnamed regions, its JSON) and swaps them.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "menu_tree.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "menu_gx.h"

uint32_t menu_gx_efb_width(void);    /* menu_gx.c: the picture's EFB size (the hit regions' pixels) */
uint32_t menu_gx_efb_height(void);
unsigned menu_gx_drawing(void);
extern int menu_gx_mask_pass;
/* menu_gx.c: a box in the space loaded now (as menu_gx_hit_rect's), on the screen through the scissor: EFB pixels
 * x0 y0 x1 y1; 0 when nothing of it shows */
int menu_gx_screen_box(float x0, float y0, float x1, float y1, float box[4]);

int menu_tree_on;

static const char *const s_role[MT_ROLES] = {
    "page", "dialog", "panel", "tab", "list", "item", "row", "button", "switch", "choice", "stepper", "slider", "range",
    "field", "slot", "pip", "card", "text", "image", "meter", "hud"};
enum { R_ERROR = MT_ROLES, R_UNNAMED };
static const char *const s_is[7] = {"focused", "selected", "checked", "disabled", "open", "editing", "busy"};
static const char *role_name(int r) { return r < MT_ROLES ? s_role[r] : r == R_ERROR ? "error" : "unnamed"; }

enum { NODES = 2048, STRS = 1 << 18, CLAIMS = 2048, DEPTH = 24 };
typedef struct {
    int id, label, value;          /* string offsets (-1 none) */
    int parent;                    /* node index, -1 the root */
    int role;
    unsigned is;
    int hit;                       /* its hit region's id (0 none) */
    int count, first;              /* a list's (-1 none) */
    float rect[4];
    int rect_src;                  /* 0 none, 1 mt_rect, 2 its hit regions, 3 its children */
    int box;                       /* a container (mt_push): pushed again in the frame, it is opened again */
    int gone;                      /* an empty container (nothing under it, no words, no region): not in the tree */
} node_t;
typedef struct {
    node_t n[NODES];
    int nn;
    char s[STRS];
    int ns;
    struct { int node, hit; } claim[CLAIMS];
    int nc;
    int page, changing;            /* page: a string offset, -1 none said */
    int full;                      /* something did not fit (said once in the log) */
} tree_t;
static tree_t s_t[2];
static tree_t *C = &s_t[0], *P = &s_t[1];
static int s_stack[DEPTH], s_sp, s_last = -1;
static int s_away[DEPTH], s_away_n = -1;   /* the containers put aside by mt_away */
static int s_hush;                 /* mt_hush's depth: above 0, the calls say nothing */
static int s_collect;              /* a drawing is under way (menu_tree_drawing) and the tree is on */
static uint64_t s_frame;
static unsigned s_drawing_seen;
static uint64_t s_hash, s_still;   /* the tree's hash, and the frames it has stood equal (1: this frame only) */
static adp_out s_body;             /* P's JSON after "frame": "page":..,"changing":..,"nodes":[..] */
static int s_unnamed;              /* P's unnamed nodes */

/* ---- the log: each kind of fault once ---- */
static uint32_t s_said[256];
static int s_said_n;
static uint32_t fnv(const char *s)
{
    uint32_t x = 2166136261u;
    while (*s)
        x = (x ^ (unsigned char)*s++) * 16777619u;
    return x;
}
static void say_once(const char *what, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void say_once(const char *what, const char *fmt, ...)
{
    const uint32_t h = fnv(what);
    for (int i = 0; i < s_said_n; i++)
        if (s_said[i] == h)
            return;
    if (s_said_n < 256)
        s_said[s_said_n++] = h;
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "driver: tree: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
}

/* ---- the collection ---- */
static int str_put(const char *s, size_t n)
{
    if (C->ns + (int)n + 1 > STRS) {
        C->full = 1;
        return -1;
    }
    const int at = C->ns;
    memcpy(C->s + at, s, n);
    C->s[at + n] = 0;
    C->ns += (int)n + 1;
    return at;
}
static const char *str_at(const tree_t *t, int off) { return off >= 0 ? t->s + off : NULL; }
static int on_now(void) { return s_collect && !menu_gx_mask_pass && !s_hush; }

void menu_tree_drawing(void)
{
    s_collect = menu_tree_on;
    C->nn = C->ns = C->nc = 0;
    C->page = -1, C->changing = 0, C->full = 0;
    s_sp = 0, s_last = -1, s_away_n = -1, s_hush = 0;
}

void mt_page_(const char *page, int changing)
{
    if (!on_now() || !page)
        return;
    C->page = str_put(page, strlen(page));
    C->changing = changing != 0;
}

const char *mt_k(const char *fmt, ...)
{
    if (!on_now())
        return "";
    char b[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (n < 0)
        n = 0;
    if (n >= (int)sizeof b)
        n = (int)sizeof b - 1;
    const int at = str_put(b, (size_t)n);
    return at >= 0 ? C->s + at : "";
}

const char *mt_kid(const char *prefix, const char *raw)
{
    if (!on_now())
        return "";
    char b[128];
    size_t n = 0;
    for (const char *p = prefix ? prefix : ""; *p && n + 1 < sizeof b; p++)
        b[n++] = *p;
    for (const char *p = raw ? raw : ""; *p && n + 1 < sizeof b; p++) {
        const char c = *p >= 'A' && *p <= 'Z' ? (char)(*p + 32) : *p;
        b[n++] = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' ? c : '_';
    }
    const int at = str_put(b, n);
    return at >= 0 ? C->s + at : "";
}
static int key_ok(const char *k)
{
    if (!k || !*k)
        return 0;
    for (; *k; k++)
        if (!((*k >= 'a' && *k <= 'z') || (*k >= '0' && *k <= '9') || *k == '_' || *k == '-' || *k == '.'))
            return 0;
    return 1;
}
static int add(const char *key, int role, const char *label, int hit, unsigned is, const char *value)
{
    if (C->nn >= NODES) {
        C->full = 1;
        return -1;
    }
    const int parent = s_sp > 0 ? s_stack[s_sp - 1] : -1;
    const char *pid = parent >= 0 ? str_at(C, C->n[parent].id) : NULL;
    if (!key_ok(key))
        say_once(key ? key : "(null)", "the key \"%s\" under \"%s\" is not lower case [a-z0-9_.-] (menu_tree.h \"Ids\")",
                 key ? key : "(null)", pid ? pid : "");
    char id[512];
    snprintf(id, sizeof id, "%s%s%s", pid ? pid : "", pid ? "/" : "", key ? key : "");
    node_t *n = &C->n[C->nn];
    n->id = str_put(id, strlen(id));
    n->label = label ? str_put(label, strlen(label)) : -1;
    n->value = value ? str_put(value, strlen(value)) : -1;
    if (n->id < 0)
        return -1;
    n->parent = parent, n->role = role >= 0 && role < MT_ROLES ? role : MT_TEXT, n->is = is, n->hit = hit;
    if (!key_ok(key)) {   /* (a bad key: the node an error, its id as said, so a test sees it and the log says why) */
        n->role = R_ERROR, n->is = 0, n->value = -1;
        n->label = str_put("a key that is not lower case [a-z0-9_.-]", 41);
    }
    n->count = n->first = -1;
    n->rect_src = 0, n->box = 0, n->gone = 0;
    s_last = C->nn;
    return C->nn++;
}
int mt_push_(const char *key, int role, const char *label, int hit, unsigned is)
{
    if (!on_now())
        return -1;
    /* a container said again in the frame (a page drawn in parts: its rows, then its hints) is opened again */
    const int parent = s_sp > 0 ? s_stack[s_sp - 1] : -1;
    int i = -1;
    for (int k = 0; k < C->nn && i < 0 && key; k++)
        if (C->n[k].box && C->n[k].parent == parent) {
            const char *id = str_at(C, C->n[k].id), *tail = strrchr(id, '/');
            if (!strcmp(tail ? tail + 1 : id, key))
                i = k;
        }
    if (i >= 0) {
        C->n[i].is |= is;
        if (label && C->n[i].label < 0)
            C->n[i].label = str_put(label, strlen(label));
        s_last = i;
    } else {
        i = add(key, role, label, hit, is, NULL);
        if (i >= 0)
            C->n[i].box = 1;
    }
    if (s_sp >= DEPTH) {
        say_once("depth", "containers nested deeper than %d (under \"%s\")", DEPTH, key ? key : "");
        return i;
    }
    s_stack[s_sp++] = i;   /* (-1 when it did not fit: its children go under nothing, the tree said full) */
    return i;
}
void mt_pop_(void)
{
    if (!on_now())
        return;
    if (s_sp <= 0) {
        say_once("pop", "mt_pop with no container open");
        return;
    }
    s_sp--;
}
void mt_away_(void)
{
    if (!on_now() || s_away_n >= 0)
        return;
    memcpy(s_away, s_stack, sizeof s_stack);
    s_away_n = s_sp, s_sp = 0;
}
void mt_home_(void)
{
    if (!on_now() || s_away_n < 0)
        return;
    memcpy(s_stack, s_away, sizeof s_stack);
    s_sp = s_away_n, s_away_n = -1;
}
void mt_hush_(int on)
{
    if (on)
        s_hush++;
    else if (s_hush > 0)
        s_hush--;
    else
        say_once("hush", "mt_hush(0) with none open");
}
int mt_node_(const char *key, int role, const char *label, int hit, unsigned is, const char *value)
{
    return on_now() ? add(key, role, label, hit, is, value) : -1;
}
static node_t *last(void) { return on_now() && s_last >= 0 && s_last < C->nn ? &C->n[s_last] : NULL; }
void mt_rect_efb_(const float b[4])
{
    node_t *n = last();
    if (!n)
        return;
    memcpy(n->rect, b, sizeof n->rect);
    n->rect_src = 1;
}
void mt_rect_(float x0, float y0, float x1, float y1)
{
    node_t *n = last();
    float b[4];
    if (!n)
        return;
    if (menu_gx_screen_box(x0, y0, x1, y1, b))
        mt_rect_efb_(b);
}
void mt_claim_(int hit)
{
    if (!last() || hit <= 0)
        return;
    if (C->nc >= CLAIMS) {
        C->full = 1;
        return;
    }
    C->claim[C->nc].node = s_last, C->claim[C->nc].hit = hit;
    C->nc++;
}
void mt_list_(int count, int first)
{
    if (!on_now())
        return;
    const int i = s_sp > 0 ? s_stack[s_sp - 1] : s_last;
    if (i < 0)
        return;
    C->n[i].count = count, C->n[i].first = first;
}
void mt_value_(const char *v)
{
    node_t *n = last();
    if (n && v)
        n->value = str_put(v, strlen(v));
}
void mt_is_(unsigned is)
{
    node_t *n = last();
    if (n)
        n->is |= is;
}

/* ---- finishing a frame's tree ---- */
static void box_union(float *r, const float *b, int *has)
{
    if (!*has) {
        memcpy(r, b, 4 * sizeof *r);
        *has = 1;
        return;
    }
    r[0] = fminf(r[0], b[0]), r[1] = fminf(r[1], b[1]), r[2] = fmaxf(r[2], b[2]), r[3] = fmaxf(r[3], b[3]);
}
/* the drawing's hit regions, one box an id (its quads together) */
enum { HITS_MOST = 1024 };
static struct { int id; float b[4]; int named; } s_hb[HITS_MOST];
static int s_hn;
static int hit_box(int id)
{
    for (int i = 0; i < s_hn; i++)
        if (s_hb[i].id == id)
            return i;
    return -1;
}
static void hits_read(void)
{
    s_hn = 0;
    const int n = menu_gx_hits_drawn();
    for (int i = 0; i < n && s_hn < HITS_MOST; i++) {
        int id;
        float b[4];
        if (!menu_gx_hit_drawn(i, &id, b) || b[2] <= b[0] || b[3] <= b[1])
            continue;   /* (cut away whole by its scissor: nothing of it shows) */
        int k = hit_box(id), has = k >= 0;
        if (k < 0)
            k = s_hn++, s_hb[k].id = id, s_hb[k].named = 0;
        box_union(s_hb[k].b, b, &has);
    }
}
static float q4(float v) { return roundf(v * 10000.0f) / 10000.0f; }

/* ids twice in a frame: the second and later become error nodes */
enum { IDS = 4096 };
static int s_ids[IDS];
static void ids_check(tree_t *t)
{
    for (int i = 0; i < IDS; i++)
        s_ids[i] = -1;
    for (int i = 0; i < t->nn; i++) {
        node_t *n = &t->n[i];
        const char *id = str_at(t, n->id);
        uint32_t h = fnv(id) & (IDS - 1);
        int dup = 0;
        for (int probe = 0; probe < IDS; probe++, h = (h + 1) & (IDS - 1)) {
            if (s_ids[h] < 0) {
                s_ids[h] = i;
                break;
            }
            if (!strcmp(str_at(t, t->n[s_ids[h]].id), id)) {
                dup = 1;
                break;
            }
        }
        if (!dup)
            continue;
        say_once(id, "the id \"%s\" was said twice in one frame: the second is an error node (menu_tree.h \"Ids\")", id);
        char e[560];
        snprintf(e, sizeof e, "%s#dup%d", id, i);
        const int eid = str_put(e, strlen(e));   /* (t is C: its strings go on) */
        if (eid >= 0)
            n->id = eid;
        n->label = str_put("a second node with this id", 26);
        n->role = R_ERROR, n->is = 0, n->value = -1;
    }
}

/* V to 4 places, the shortest that reads back (as ao_num would write the rounded value: 0.0297, 0.25, 1, 0), without
 * ao_num's search (a rect's four numbers on every node, every frame: the `still` hash writes the tree each frame) */
static void num4(adp_out *o, float v)
{
    long long k = llround((double)v * 10000.0);
    char t[32], *e = t + sizeof t, *p = e;
    const int neg = k < 0;
    k = neg ? -k : k;
    long long frac = k % 10000, whole = k / 10000;
    int places = 4;
    while (places > 0 && frac % 10 == 0)
        frac /= 10, places--;
    for (int i = 0; i < places; i++)
        *--p = (char)('0' + frac % 10), frac /= 10;
    if (places)
        *--p = '.';
    do
        *--p = (char)('0' + whole % 10), whole /= 10;
    while (whole);
    if (neg && (p[0] != '0' || p[1] == '.'))
        *--p = '-';
    ao_rawn(o, p, (size_t)(e - p));
}
static void node_json(adp_out *o, const tree_t *t, const node_t *n)
{
    if (n->role == R_UNNAMED) {
        ao_raw(o, "{\"role\":\"unnamed\"");
    } else {
        ao_raw(o, "{\"id\":");
        ao_str(o, str_at(t, n->id));
        ao_raw(o, ",\"role\":\"");
        ao_raw(o, role_name(n->role));
        ao_raw(o, "\"");
        if (n->label >= 0) {
            ao_raw(o, ",\"label\":");
            ao_str(o, str_at(t, n->label));
        }
    }
    if (n->rect_src) {
        ao_raw(o, ",\"rect\":[");
        for (int k = 0; k < 4; k++) {
            if (k)
                ao_raw(o, ",");
            num4(o, n->rect[k]);
        }
        ao_raw(o, "]");
    }
    if (n->is) {
        ao_raw(o, ",\"is\":[");
        int k = 0;
        for (int b = 0; b < 7; b++)
            if (n->is & (1u << b)) {
                ao_raw(o, k++ ? ",\"" : "\"");
                ao_raw(o, s_is[b]);
                ao_raw(o, "\"");
            }
        ao_raw(o, "]");
    }
    if (n->value >= 0) {
        ao_raw(o, ",\"value\":");
        ao_str(o, str_at(t, n->value));
    }
    if (n->parent >= 0) {
        ao_raw(o, ",\"parent\":");
        ao_str(o, str_at(t, t->n[n->parent].id));
    }
    if (n->hit > 0) {
        ao_raw(o, ",\"hit\":");
        ao_int(o, n->hit);
    }
    if (n->count >= 0) {
        ao_raw(o, ",\"count\":");
        ao_int(o, n->count);
        ao_raw(o, ",\"first\":");
        ao_int(o, n->first);
    }
    ao_raw(o, "}");
}

static void finish(tree_t *t)
{
    if (s_sp > 0)
        say_once("open", "%d container(s) left open at the drawing's end (the first: \"%s\"): each mt_push needs its mt_pop",
                 s_sp, s_stack[0] >= 0 ? str_at(t, t->n[s_stack[0]].id) : "?");
    s_sp = 0;
    ids_check(t);
    hits_read();
    const float w = (float)menu_gx_efb_width(), h = (float)menu_gx_efb_height();
    /* the nodes' hit regions and claims: their rects, and the regions named */
    for (int i = 0; i < t->nn; i++) {
        node_t *n = &t->n[i];
        if (n->hit > 0) {
            const int k = hit_box(n->hit);
            if (k >= 0) {
                s_hb[k].named = 1;
                if (n->rect_src != 1) {
                    int has = n->rect_src == 2;
                    box_union(n->rect, s_hb[k].b, &has);
                    n->rect_src = 2;
                }
            }
        }
    }
    for (int c = 0; c < t->nc; c++) {
        const int k = hit_box(t->claim[c].hit);
        if (k < 0)
            continue;
        s_hb[k].named = 1;
        node_t *n = &t->n[t->claim[c].node];
        if (n->rect_src != 1) {
            int has = n->rect_src == 2;
            box_union(n->rect, s_hb[k].b, &has);
            n->rect_src = 2;
        }
    }
    /* containers: their children's (the children come after their parents) */
    for (int i = t->nn - 1; i >= 0; i--) {
        node_t *n = &t->n[i];
        if (!n->rect_src || n->parent < 0)
            continue;
        node_t *p = &t->n[n->parent];
        if (p->rect_src == 0 || p->rect_src == 3) {
            int has = p->rect_src == 3;
            box_union(p->rect, n->rect, &has);
            p->rect_src = 3;
        }
    }
    /* containers with nothing under them, no words and no region of their own: not drawn, so not in the tree */
    static int kids[NODES];
    memset(kids, 0, sizeof(int) * (size_t)t->nn);
    for (int i = t->nn - 1; i >= 0; i--) {
        node_t *n = &t->n[i];
        if (n->box && !kids[i] && n->hit <= 0 && n->label < 0 && n->rect_src != 1)
            n->gone = 1;
        else if (n->parent >= 0)
            kids[n->parent]++;
    }
    /* the regions no node names */
    s_unnamed = 0;
    for (int k = 0; k < s_hn && t->nn < NODES; k++) {
        if (s_hb[k].named)
            continue;
        node_t *n = &t->n[t->nn++];
        memset(n, 0, sizeof *n);
        n->id = n->label = n->value = -1, n->parent = -1, n->role = R_UNNAMED, n->hit = s_hb[k].id, n->gone = 0;
        n->count = n->first = -1;
        memcpy(n->rect, s_hb[k].b, sizeof n->rect);
        n->rect_src = 2;
        s_unnamed++;
    }
    for (int i = 0; i < t->nn; i++)
        if (t->n[i].rect_src)
            for (int j = 0; j < 4; j++)
                t->n[i].rect[j] = w > 0 && h > 0 ? q4(t->n[i].rect[j] / (j & 1 ? h : w)) : 0;
    if (t->full)
        say_once("full", "a frame's tree did not fit (%d nodes, %d bytes of words at most): the rest is left out", NODES, STRS);
}

static void body_write(const tree_t *t)
{
    ao_clear(&s_body);
    ao_raw(&s_body, ",\"page\":");
    if (t->page >= 0)
        ao_str(&s_body, str_at(t, t->page));
    else
        ao_raw(&s_body, "null");
    ao_raw(&s_body, ",\"changing\":");
    ao_bool(&s_body, t->changing);
    if (t->full)
        ao_raw(&s_body, ",\"full\":true");
    ao_raw(&s_body, ",\"nodes\":[");
    for (int i = 0, k = 0; i < t->nn; i++) {
        if (t->n[i].gone)
            continue;
        if (k++)
            ao_raw(&s_body, ",");
        node_json(&s_body, t, &t->n[i]);
    }
    ao_raw(&s_body, "]");
}

void menu_tree_frame(uint64_t frame)
{
    s_frame = frame;
    const unsigned drawing = menu_gx_drawing();
    if (drawing != s_drawing_seen && s_collect) {
        s_drawing_seen = drawing;
        finish(C);
        tree_t *x = P;
        P = C, C = x;
    } else {   /* (no drawing of the menu's since the last frame: nothing it shows is named) */
        P->nn = P->ns = P->nc = 0, P->page = -1, P->changing = 0, P->full = 0;
        s_unnamed = 0;
    }
    C->nn = C->ns = C->nc = 0, C->page = -1;
    s_collect = 0;   /* (until the next drawing starts) */
    body_write(P);
    uint64_t x = 1469598103934665603ull;   /* FNV-1a over what the tree says */
    for (size_t k = 0; k < s_body.n; k++)
        x = (x ^ (unsigned char)s_body.b[k]) * 1099511628211ull;
    s_still = x == s_hash && s_still ? s_still + 1 : 1;
    s_hash = x;
}

int menu_tree_nodes(int *unnamed)
{
    if (unnamed)
        *unnamed = s_unnamed;
    int n = 0;
    for (int i = 0; i < P->nn; i++)
        n += !P->n[i].gone;
    return n;
}

/* ---- the reader ---- */
static int find_id(const char *id)
{
    for (int i = 0; i < P->nn; i++)
        if (P->n[i].role != R_UNNAMED && !P->n[i].gone && !strcmp(str_at(P, P->n[i].id), id))
            return i;
    return -1;
}
static int is_under(int i, int anc)
{
    for (int d = 0, p = P->n[i].parent; p >= 0 && d <= DEPTH; d++, p = P->n[p].parent)
        if (p == anc)
            return 1;
    return 0;
}

void menu_tree_json(adp_out *o, const char *under)
{
    ao_raw(o, "{\"frame\":");
    ao_int(o, (long long)s_frame);
    if (!under) {
        ao_rawn(o, s_body.b ? s_body.b : "", s_body.n);
        ao_raw(o, "}");
        return;
    }
    const int u = find_id(under);
    ao_raw(o, ",\"page\":");
    if (P->page >= 0)
        ao_str(o, str_at(P, P->page));
    else
        ao_raw(o, "null");
    ao_raw(o, ",\"changing\":");
    ao_bool(o, P->changing);
    ao_raw(o, ",\"under\":");
    ao_str(o, under);
    ao_raw(o, ",\"nodes\":[");
    int k = 0;
    for (int i = 0; u >= 0 && i < P->nn; i++)
        if (!P->n[i].gone && is_under(i, u)) {
            if (k++)
                ao_raw(o, ",");
            node_json(o, P, &P->n[i]);
        }
    ao_raw(o, "]}");
}
int menu_tree_has(const char *id) { return find_id(id) >= 0; }

static int matches(int i, const adp_loc *l)
{
    const node_t *n = &P->n[i];
    if (n->gone)
        return 0;
    if (n->role == R_UNNAMED)
        return !l->id && !l->label && !l->label_has && !l->under && l->role && !strcmp(l->role, "unnamed");
    if (l->id && strcmp(str_at(P, n->id), l->id))
        return 0;
    if (l->role && strcmp(role_name(n->role), l->role))
        return 0;
    const char *lab = str_at(P, n->label);
    if (l->label && (!lab || strcmp(lab, l->label)))
        return 0;
    if (l->label_has && (!lab || !strstr(lab, l->label_has)))
        return 0;
    if (l->under) {
        const int u = find_id(l->under);
        if (u < 0 || !is_under(i, u))
            return 0;
    }
    return 1;
}
static int count(const adp_loc *l, adp_out *list, int most, int *one)
{
    int k = 0;
    for (int i = 0; i < P->nn; i++)
        if (matches(i, l)) {
            if (one && !k)
                *one = i;
            if (list && k < most) {
                if (k)
                    ao_raw(list, ",");
                node_json(list, P, &P->n[i]);
            }
            k++;
        }
    return k;
}

/* the edit distance of two words (at most 64 bytes of each: a measure for "nearest", not a proof) */
static int distance(const char *a, const char *b)
{
    int la = (int)strlen(a), lb = (int)strlen(b);
    la = la > 64 ? 64 : la, lb = lb > 64 ? 64 : lb;
    int row[65];
    for (int j = 0; j <= lb; j++)
        row[j] = j;
    for (int i = 1; i <= la; i++) {
        int diag = row[0];
        row[0] = i;
        for (int j = 1; j <= lb; j++) {
            const int up = row[j];
            const int sub = diag + (a[i - 1] != b[j - 1]);
            const int m = up + 1 < row[j - 1] + 1 ? up + 1 : row[j - 1] + 1;
            row[j] = sub < m ? sub : m;
            diag = up;
        }
    }
    return row[lb];
}
static void page_words(adp_out *o)
{
    ao_raw(o, "\"page\":");
    if (P->page >= 0)
        ao_str(o, str_at(P, P->page));
    else
        ao_raw(o, "null");
    ao_raw(o, ",\"changing\":");
    ao_bool(o, P->changing);
}
/* no node matched: the page, the nearest five by id and label, and an `under` that is not in the tree */
static void nearest(const adp_loc *l, adp_out *o)
{
    ao_raw(o, "{");
    page_words(o);
    ao_raw(o, ",\"nodes\":");
    ao_int(o, P->nn);
    if (l->under && find_id(l->under) < 0) {
        ao_raw(o, ",\"under_missing\":");
        ao_str(o, l->under);
    }
    int best[5], bd[5], nb = 0;
    for (int i = 0; i < P->nn; i++) {
        const node_t *n = &P->n[i];
        if (n->role == R_UNNAMED || n->gone)
            continue;
        int d = 1 << 20;
        if (l->id)
            d = distance(l->id, str_at(P, n->id));
        const char *lab = str_at(P, n->label);
        const char *want = l->label ? l->label : l->label_has;
        if (want && lab) {
            const int dl = l->label_has && strstr(lab, l->label_has) ? 0 : distance(want, lab);
            d = dl < d ? dl : d;
        }
        if (!l->id && !want)
            d = l->role && !strcmp(role_name(n->role), l->role) ? 0 : 1 << 19;
        int at = nb;
        while (at > 0 && bd[at - 1] > d)
            at--;
        if (at >= 5)
            continue;
        if (nb < 5)
            nb++;
        for (int j = nb - 1; j > at; j--)
            best[j] = best[j - 1], bd[j] = bd[j - 1];
        best[at] = i, bd[at] = d;
    }
    ao_raw(o, ",\"nearest\":[");
    for (int j = 0; j < nb; j++) {
        const node_t *n = &P->n[best[j]];
        ao_raw(o, j ? ",{\"id\":" : "{\"id\":");
        ao_str(o, str_at(P, n->id));
        ao_raw(o, ",\"role\":\"");
        ao_raw(o, role_name(n->role));
        ao_raw(o, "\"");
        if (n->label >= 0) {
            ao_raw(o, ",\"label\":");
            ao_str(o, str_at(P, n->label));
        }
        ao_raw(o, "}");
    }
    ao_raw(o, "]}");
}
static int has_is(unsigned is, const char *word)
{
    for (int b = 0; b < 7; b++)
        if (!strcmp(s_is[b], word))
            return (is >> b) & 1;
    return 0;
}

int menu_tree_test(const adp_cond *c, adp_out *instead, adp_err *e)
{
    switch (c->kind) {
    case ADC_PAGE: {
        const char *pg = str_at(P, P->page);
        if (pg && !strcmp(pg, c->page) && !P->changing)
            return 1;
        ao_raw(instead, "{");
        page_words(instead);
        ao_raw(instead, "}");
        return 0;
    }
    case ADC_NODE: {
        int one = -1;
        const int k = count(&c->loc, NULL, 0, &one);
        if (k > 1) {
            snprintf(e->code, sizeof e->code, "ambiguous");
            snprintf(e->message, sizeof e->message, "the locator matches %d nodes where one is asked for", k);
            ao_raw(instead, "[");
            count(&c->loc, instead, 20, NULL);
            ao_raw(instead, "]");
            return -1;
        }
        if (k == 0) {
            nearest(&c->loc, instead);
            return 0;
        }
        const node_t *n = &P->n[one];
        int ok = 1;
        for (int i = 0; i < c->n_is && ok; i++)
            ok = has_is(n->is, c->is[i]);
        for (int i = 0; i < c->n_not && ok; i++)
            ok = !has_is(n->is, c->not_[i]);
        if (ok && c->value) {
            const char *v = str_at(P, n->value);
            ok = v && !strcmp(v, c->value);
        }
        if (ok)
            return 1;
        ao_raw(instead, "{\"id\":");
        if (n->role == R_UNNAMED)
            ao_raw(instead, "null");
        else
            ao_str(instead, str_at(P, n->id));
        ao_raw(instead, ",\"is\":[");
        int w = 0;
        for (int b = 0; b < 7; b++)
            if (n->is & (1u << b)) {
                ao_raw(instead, w++ ? ",\"" : "\"");
                ao_raw(instead, s_is[b]);
                ao_raw(instead, "\"");
            }
        ao_raw(instead, "],\"value\":");
        if (n->value >= 0)
            ao_str(instead, str_at(P, n->value));
        else
            ao_raw(instead, "null");
        ao_raw(instead, "}");
        return 0;
    }
    case ADC_GONE: {
        const int k = count(&c->loc, NULL, 0, NULL);
        if (!k)
            return 1;
        ao_raw(instead, "{\"matches\":");
        ao_int(instead, k);
        ao_raw(instead, ",\"nodes\":[");
        count(&c->loc, instead, 5, NULL);
        ao_raw(instead, "]}");
        return 0;
    }
    case ADC_COUNT: {
        const int k = count(&c->loc, NULL, 0, NULL);
        if (adp_op_num(c->op, (double)k, (double)c->n))
            return 1;
        ao_raw(instead, "{\"count\":");
        ao_int(instead, k);
        ao_raw(instead, ",");
        page_words(instead);
        ao_raw(instead, "}");
        return 0;
    }
    case ADC_STILL:
        if ((long long)s_still >= c->still)
            return 1;
        ao_raw(instead, "{\"still\":");
        ao_int(instead, (long long)s_still);
        ao_raw(instead, "}");
        return 0;
    default:
        ao_raw(instead, "\"not a tree condition\"");
        return 0;
    }
}
