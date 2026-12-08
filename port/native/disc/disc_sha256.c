/* disc_sha256.c: SHA-256 from the platform (disc_sha256.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "disc_sha256.h"

#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")

/* BCRYPT_SHA256_ALG_HANDLE: the provider's pseudo-handle (Windows 10 and later), so nothing is opened or closed;
 * the hash object is the system's own (no buffer passed) */
typedef struct win_hash {
    BCRYPT_HASH_HANDLE hash;
} win_hash;
_Static_assert(sizeof(win_hash) <= sizeof(((disc_sha256 *)0)->u.space), "disc_sha256's space");

void disc_sha256_begin(disc_sha256 *h)
{
    memset(h, 0, sizeof *h);
    win_hash *w = (win_hash *)h->u.space;
    if (!BCRYPT_SUCCESS(BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &w->hash, NULL, 0, NULL, 0, 0))) {
        w->hash = NULL;
        h->failed = 1;
    }
}

void disc_sha256_add(disc_sha256 *h, const void *data, size_t size)
{
    win_hash *w = (win_hash *)h->u.space;
    const unsigned char *p = (const unsigned char *)data;
    while (!h->failed && size > 0) {
        const ULONG n = size > 0x40000000u ? 0x40000000u : (ULONG)size;
        if (!BCRYPT_SUCCESS(BCryptHashData(w->hash, (PUCHAR)p, n, 0)))
            h->failed = 1;
        p += n;
        size -= n;
    }
}

int disc_sha256_end(disc_sha256 *h, uint8_t out[32])
{
    win_hash *w = (win_hash *)h->u.space;
    int failed = h->failed;
    if (!failed && !BCRYPT_SUCCESS(BCryptFinishHash(w->hash, out, 32, 0)))
        failed = 1;
    if (w->hash)
        BCryptDestroyHash(w->hash);
    w->hash = NULL;
    return failed ? -1 : 0;
}

#else
#include "mbedtls/version.h"
#include "mbedtls/sha256.h"
#if MBEDTLS_VERSION_NUMBER < 0x03000000   /* (2.28's names; 3.x's return int under the plain names) */
#define mbedtls_sha256_starts mbedtls_sha256_starts_ret
#define mbedtls_sha256_update mbedtls_sha256_update_ret
#define mbedtls_sha256_finish mbedtls_sha256_finish_ret
#endif
_Static_assert(sizeof(mbedtls_sha256_context) <= sizeof(((disc_sha256 *)0)->u.space), "disc_sha256's space");

void disc_sha256_begin(disc_sha256 *h)
{
    memset(h, 0, sizeof *h);
    mbedtls_sha256_context *c = (mbedtls_sha256_context *)h->u.space;
    mbedtls_sha256_init(c);
    h->failed = mbedtls_sha256_starts(c, 0) != 0;
}

void disc_sha256_add(disc_sha256 *h, const void *data, size_t size)
{
    if (!h->failed && size > 0)
        h->failed = mbedtls_sha256_update((mbedtls_sha256_context *)h->u.space, (const unsigned char *)data, size) != 0;
}

int disc_sha256_end(disc_sha256 *h, uint8_t out[32])
{
    mbedtls_sha256_context *c = (mbedtls_sha256_context *)h->u.space;
    int failed = h->failed || mbedtls_sha256_finish(c, out) != 0;
    mbedtls_sha256_free(c);
    return failed ? -1 : 0;
}
#endif

void disc_hex(const uint8_t *bytes, size_t size, char *out)
{
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < size; i++) {
        out[2 * i] = digits[bytes[i] >> 4];
        out[2 * i + 1] = digits[bytes[i] & 15];
    }
    out[2 * size] = 0;
}

int disc_sha256_hex(const void *data, size_t size, char hex[65])
{
    disc_sha256 h;
    uint8_t d[32];
    disc_sha256_begin(&h);
    disc_sha256_add(&h, data, size);
    const int r = disc_sha256_end(&h, d);
    disc_hex(d, 32, hex);
    return r;
}
