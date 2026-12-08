/* disc_text.c: disc_text.h.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "disc_text.h"

#include <stdio.h>
#include <string.h>

const char *disc_n0(int64_t n, char out[32])
{
    char digits[24];
    const int negative = n < 0;
    const unsigned long long v = negative ? 0ull - (unsigned long long)n : (unsigned long long)n;
    const int len = snprintf(digits, sizeof digits, "%llu", v);
    int w = 0;
    if (negative)
        out[w++] = '-';
    for (int i = 0; i < len; i++) {
        if (i > 0 && (len - i) % 3 == 0)
            out[w++] = ',';
        out[w++] = digits[i];
    }
    out[w] = 0;
    return out;
}

void disc_ascii(const uint8_t *bytes, size_t n, char *out)
{
    for (size_t i = 0; i < n; i++)
        out[i] = bytes[i] < 0x80 ? (char)bytes[i] : '?';
    out[n] = 0;
}
