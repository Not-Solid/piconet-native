/* disc_sha256.h: SHA-256 (FIPS 180-4) for the disc checks, one pass over any number of bytes. The system's own on
 * Windows (BCrypt, the CNG primitive provider: SHA-NI where the processor has it); on Linux mbed TLS's (the
 * vendored copy Dolphin carries, MBEDTLS_DIR: the library the Linux TLS build uses too). No implementation of our own.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef DISC_SHA256_H
#define DISC_SHA256_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* A hash in progress. The space holds the platform's context (checked in disc_sha256.c). */
typedef struct disc_sha256 {
    union {
        uint64_t align;
        unsigned char space[256];
    } u;
    int failed; /* a step of the platform's hash failed: disc_sha256_end says so */
} disc_sha256;

void disc_sha256_begin(disc_sha256 *h);
void disc_sha256_add(disc_sha256 *h, const void *data, size_t size);
/* The hash into out; h is finished (begin it again for another). 0, or -1 when the platform's hash failed. */
int disc_sha256_end(disc_sha256 *h, uint8_t out[32]);

/* Lower-case hex of bytes: out holds 2 * size + 1. */
void disc_hex(const uint8_t *bytes, size_t size, char *out);
/* The lower-case hex SHA-256 of some bytes into hex[65]. 0, or -1. */
int disc_sha256_hex(const void *data, size_t size, char hex[65]);

#ifdef __cplusplus
}
#endif
#endif
