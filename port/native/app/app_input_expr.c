/* app_input_expr.c: the mapping expressions (app_input_expr.h says what a text means).
 * A recursive reader by levels: each level reads the next tighter one, then its own operators left to right.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "app_input_expr.h"

#define DEEPEST 200   /* parentheses and prefixes nested deeper than this: not an expression (the stack stays small) */

typedef struct {
    const char *s;
    size_t at, n;
    int bad;
    int depth;
    app_expr_node *nodes;
    int *count, cap;
    int (*add_name)(void *, const char *, size_t);
    void *ctx;
} reader;

/* spaces and comments; an unclosed comment spoils the text */
static void blank(reader *r)
{
    for (;;) {
        while (r->at < r->n && (r->s[r->at] == ' ' || r->s[r->at] == '\t' || r->s[r->at] == '\r' || r->s[r->at] == '\n'))
            r->at++;
        if (r->at + 1 < r->n && r->s[r->at] == '/' && r->s[r->at + 1] == '*') {
            const char *end = NULL;
            for (size_t k = r->at + 2; k + 1 < r->n; k++)
                if (r->s[k] == '*' && r->s[k + 1] == '/') {
                    end = r->s + k;
                    break;
                }
            if (!end) {
                r->bad = 1;
                r->at = r->n;
                return;
            }
            r->at = (size_t)(end - r->s) + 2;
            continue;
        }
        return;
    }
}

static int node(reader *r, int op, int a, int b, double num)
{
    if (*r->count >= r->cap) {
        r->bad = 1;
        return -1;
    }
    app_expr_node *e = &r->nodes[(*r->count)++];
    e->op = (uint8_t)op, e->a = a, e->b = b, e->num = num;
    return *r->count - 1;
}

static int is_digit(char c) { return c >= '0' && c <= '9'; }
static int is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

/* a number's text: digits, at most one dot, digits (optionally signed when quoted); anything else is 0 */
static double number_of(const char *s, size_t n, int sign_ok)
{
    size_t k = 0;
    if (sign_ok && k < n && (s[k] == '-' || s[k] == '+'))
        k++;
    const size_t first = k;
    int dots = 0;
    for (; k < n; k++) {
        if (s[k] == '.')
            dots++;
        else if (!is_digit(s[k]))
            return 0;
    }
    if (dots > 1 || k == first || !is_digit(s[first]))
        return 0;
    char buf[64];
    if (n >= sizeof buf)
        return 0;
    memcpy(buf, s, n);
    buf[n] = 0;
    return strtod(buf, NULL);
}

static int level(reader *r, int lowest);

static int operand(reader *r)
{
    blank(r);
    if (r->bad || r->at >= r->n) {
        r->bad = 1;
        return -1;
    }
    const char c = r->s[r->at];
    if (c == '!' || c == '-' || c == '+') {   /* prefix */
        r->at++;
        if (++r->depth > DEEPEST) {
            r->bad = 1;
            return -1;
        }
        const int a = operand(r);
        r->depth--;
        return r->bad ? -1 : node(r, c == '!' ? EX_NOT : c == '-' ? EX_NEG : EX_POS, a, -1, 0);
    }
    if (c == '(') {
        r->at++;
        if (++r->depth > DEEPEST) {
            r->bad = 1;
            return -1;
        }
        const int a = level(r, 0);
        r->depth--;
        blank(r);
        if (r->bad || r->at >= r->n || r->s[r->at] != ')') {
            r->bad = 1;
            return -1;
        }
        r->at++;
        return a;
    }
    if (c == '`' || c == '\'') {   /* `a name`, 'a number' */
        const char *end = memchr(r->s + r->at + 1, c, r->n - r->at - 1);
        if (!end) {
            r->bad = 1;
            return -1;
        }
        const char *from = r->s + r->at + 1;
        const size_t len = (size_t)(end - from);
        r->at = (size_t)(end - r->s) + 1;
        if (c == '\'')
            return node(r, EX_NUM, -1, -1, number_of(from, len, 1));
        const int id = r->add_name(r->ctx, from, len);
        if (id < 0) {
            r->bad = 1;
            return -1;
        }
        return node(r, EX_NAME, id, -1, 0);
    }
    if (is_digit(c)) {
        const size_t from = r->at;
        while (r->at < r->n && (is_digit(r->s[r->at]) || r->s[r->at] == '.'))
            r->at++;
        return node(r, EX_NUM, -1, -1, number_of(r->s + from, r->at - from, 0));
    }
    if (is_letter(c)) {   /* a bare word is a name */
        const size_t from = r->at;
        while (r->at < r->n && (is_letter(r->s[r->at]) || is_digit(r->s[r->at]) || r->s[r->at] == '_'))
            r->at++;
        const int id = r->add_name(r->ctx, r->s + from, r->at - from);
        if (id < 0) {
            r->bad = 1;
            return -1;
        }
        return node(r, EX_NAME, id, -1, 0);
    }
    r->bad = 1;   /* anything else ($, @, ?, =, a stray operator) */
    return -1;
}

/* the infix operator at the reader (not taken), and its level 0 (,) .. 6 (* / %); -1 none */
static int infix(reader *r, int *op)
{
    blank(r);
    if (r->bad || r->at >= r->n)
        return -1;
    switch (r->s[r->at]) {
    case '*': *op = EX_MUL; return 6;
    case '/': *op = EX_DIV; return 6;
    case '%': *op = EX_MOD; return 6;
    case '+': *op = EX_ADD; return 5;
    case '-': *op = EX_SUB; return 5;
    case '<': *op = EX_LT; return 4;
    case '>': *op = EX_GT; return 4;
    case '&': *op = EX_AND; return 3;
    case '^': *op = EX_XOR; return 2;
    case '|': *op = EX_OR; return 1;
    case ',': *op = EX_COMMA; return 0;
    default: return -1;
    }
}

/* the operators of level `lowest` and tighter, left to right */
static int level(reader *r, int lowest)
{
    int left = operand(r);
    for (int op; !r->bad;) {
        const int lv = infix(r, &op);
        if (lv < lowest)
            break;
        r->at++;
        const int right = level(r, lv + 1);
        if (r->bad)
            break;
        left = node(r, op, left, right, 0);
    }
    return r->bad ? -1 : left;
}

int app_expr_parse(const char *text, size_t len, app_expr_node *nodes, int *n, int cap,
                   int (*add_name)(void *ctx, const char *s, size_t n), void *ctx)
{
    reader r = {text, 0, len, 0, 0, nodes, n, cap, add_name, ctx};
    blank(&r);
    if (r.bad)
        return -2;
    if (r.at >= r.n)
        return -1;
    const int root = level(&r, 0);
    blank(&r);
    return r.bad || r.at < r.n || root < 0 ? -2 : root;
}

/* A NaN that an operation makes from two numbers (0 / 0, an infinity minus itself) is x86's default NaN, the negative
 * one, as the vectors measured it (expressions.tsv "0 / 0"); AArch64's own is positive (L-ARM.1, the arm64 runner).
 * A NaN operand goes through as the host passes it (both keep its sign). Compiled out on x86. */
static double made(double r, double a, double b)
{
#if !(defined(__x86_64__) || defined(_M_X64))
    if (r != r && a == a && b == b) {
        const unsigned long long x86_default = 0xFFF8000000000000ull;
        memcpy(&r, &x86_default, sizeof r);
    }
#else
    (void)a, (void)b;
#endif
    return r;
}

double app_expr_value(const app_expr_node *nodes, int root, double (*name)(void *ctx, int number), void *ctx)
{
    if (root < 0)
        return 0;
    const app_expr_node *e = &nodes[root];
    if (e->op == EX_NUM)
        return e->num;
    if (e->op == EX_NAME) {
        const double v = name(ctx, e->a);
        return v > 0 ? v : 0;
    }
    const double a = app_expr_value(nodes, e->a, name, ctx);
    switch (e->op) {
    case EX_NEG: return -a;
    case EX_NOT: return 1 - a;
    case EX_POS: return a;
    default: break;
    }
    const double b = app_expr_value(nodes, e->b, name, ctx);
    switch (e->op) {
    case EX_MUL: return made(a * b, a, b);
    case EX_DIV: {
        const double q = made(a / b, a, b);
        return b == 0 && isinf(q) ? 0 : q;
    }
    case EX_MOD: return b == 0 ? 0 : made(fmod(a, b), a, b);
    case EX_ADD: return made(a + b, a, b);
    case EX_SUB: return made(a - b, a, b);
    case EX_LT: return a < b ? 1 : 0;
    case EX_GT: return a > b ? 1 : 0;
    case EX_AND: return a < b ? a : b;
    case EX_XOR: {
        const double p = 1 - a < b ? 1 - a : b, q = a < 1 - b ? a : 1 - b;
        return p > q ? p : q;
    }
    case EX_OR: return a > b ? a : b;
    default: return b;   /* EX_COMMA */
    }
}
