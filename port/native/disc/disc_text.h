/* disc_text.h: the small text helpers the disc checks' sentences need, in the C# launcher's forms.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef DISC_TEXT_H
#define DISC_TEXT_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* A number as .NET's "N0" in the invariant culture writes it (1,459,978,240) into out[32]; returns out. */
const char *disc_n0(int64_t n, char out[32]);

/* Bytes as .NET's Encoding.ASCII decodes them (every byte past 0x7F is '?') into out, which holds n + 1. */
void disc_ascii(const uint8_t *bytes, size_t n, char *out);

#ifdef __cplusplus
}
#endif
#endif
