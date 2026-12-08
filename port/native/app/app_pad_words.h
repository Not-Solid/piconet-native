/* app_pad_words.h: a controller's side of the serial bus and the SDK's first step over it, as pure functions (app_pad.c
 * calls them; vectors/input/check_more.c runs padstatus.tsv through them): the controller's two status words for a
 * status in the SDK's analog mode, its origin, and the SDK's unpacking of the words (SPEC2_MakeStatus) with the origin
 * taken off (UpdateOrigin, ClampS8/ClampU8). SPEC-input.md "The serial words", "The origin".
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_PAD_WORDS_H
#define APP_PAD_WORDS_H
#include <stdint.h>
#include "app_input.h"

#define APP_PAD_ERR_NO_CONTROLLER (-1)
#define APP_PAD_ERR_TRANSFER (-3)

/* the SDK's analog mode word as the bus reads it: 0x000..0x700, any other bits set: 0x300 */
uint32_t app_pad_analog_mode(uint32_t word);

/* one channel's origin: the device's (the status that last asked for it) and the SDK's (UpdateOrigin's) */
typedef struct app_pad_sdk {
    app_gcpad si_origin;
    int8_t stick[4];
    uint8_t trig[2];
    int was_connected, origin_set;
} app_pad_sdk;

/* a controller's origin before it ever sent one: both sticks centred, triggers and analog A/B 0, no buttons */
void app_pad_default_origin(app_pad_sdk *s);
/* UpdateOrigin: the device's origin as the SDK keeps it in analog mode `mode` (0x000..0x700) */
void app_pad_update_origin(app_pad_sdk *s, uint32_t mode);
/* the two status words a controller sends for status g in analog mode `mode` */
void app_pad_words(const app_gcpad *g, uint32_t mode, uint32_t *hi, uint32_t *low);

/* the SDK's read of a channel's status before the game's share of it: 0 a read in r (its buttons may ask for the
 * origin: then the caller takes the origin again and reads a transfer error), or APP_PAD_ERR_NO_CONTROLLER (not
 * connected), APP_PAD_ERR_TRANSFER (the status says no controller in that adapter channel) */
typedef struct app_pad_read {
    uint16_t button;
    int8_t sx, sy, cx, cy;
    uint8_t tl, tr, aa, ab;
} app_pad_read;
int app_pad_sdk_read(app_pad_sdk *s, const app_gcpad *g, uint32_t mode, app_pad_read *r);
#endif
