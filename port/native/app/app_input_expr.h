/* app_input_expr.h: the mapping expressions of GCPadNew.ini (the texts a control is set to: "`Button S` | `Shift`"),
 * read into a small tree and valued. Pure: no SDL, no device; a name's state comes from the caller.
 *
 * What a text means (SPEC-input.md "The expression language"; the check is vectors/input/expressions.tsv):
 *   operands   `DEVICE:Name` or `Name` (backticks), a bare word (a letter, then letters, digits, _), a number (digits
 *              with dots: 2, 0.5; one that is not a number, 1.5.2, is 0), a 'quoted number' (anything else quoted: 0)
 *   operators  tightest first: prefix ! (1 - x) - +; * / %; + -; < > (1 or 0); & (the smaller); ^ (the larger of
 *              min(1-a, b) and min(a, 1-b)); | (the larger); , (the right-hand value). Left to right within a level.
 *              Parentheses, comments. x / 0 is 0 (0 / 0 stays not a number), x % 0 is 0.
 *   not read   functions, assignments, ?:, $variables, @hotkeys, an unbalanced parenthesis, an unclosed comment or
 *              name, a dangling operator: such a text is not an expression (the map reads it as one input's name)
 * A name's value in an expression is never negative (a negative state counts 0); only the arithmetic makes one.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_INPUT_EXPR_H
#define APP_INPUT_EXPR_H
#include <stddef.h>
#include <stdint.h>

enum {
    EX_NUM, EX_NAME,                                       /* leaves */
    EX_NEG, EX_NOT, EX_POS,                                /* prefix (a) */
    EX_MUL, EX_DIV, EX_MOD, EX_ADD, EX_SUB, EX_LT, EX_GT,  /* infix (a, b) */
    EX_AND, EX_XOR, EX_OR, EX_COMMA
};
typedef struct app_expr_node {
    uint8_t op;
    int32_t a, b;    /* children (node indices); EX_NAME: a = the name's number (the add_name callback's) */
    double num;      /* EX_NUM */
} app_expr_node;

/* Reads text[0..len) into nodes (at most cap of them, from *n on; *n grows). Every name found is handed to
 * add_name(ctx, s, n) (s the name without its backticks) which returns its number (or -1: then the text is refused).
 * Returns the root's index; -1 when the text is empty (spaces and comments only); -2 when it is not an expression
 * (nodes added stay unused). cap of len + 1 nodes is always enough. */
int app_expr_parse(const char *text, size_t len, app_expr_node *nodes, int *n, int cap,
                   int (*add_name)(void *ctx, const char *s, size_t n), void *ctx);
/* The value of the tree at root (-1: 0); name(ctx, number) gives a name's state now */
double app_expr_value(const app_expr_node *nodes, int root, double (*name)(void *ctx, int number), void *ctx);
#endif
