/* menu_garage_rows.c: the Garage's placeholder page, rows with a value each (README.md, "The Garage"), on the
 * engine's interface (menu_garage.h) only. The Garage's own elements (Choose, Parts, Paint, Emblem, Setting) replace
 * it once designed.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include "menu_garage.h"

static char s_value[GARAGE_ITEMS][64];

static int wrap(int v, int step, int n) { return ((v + step) % n + n) % n; }

int garage_rows_is_custom(void)
{
    garage_build b;
    garage_get(&b);
    return b.custom;
}

const char *garage_rows_value(int item)
{
    if (item < 0 || item >= GARAGE_ITEMS)
        return "";
    char *v = s_value[item];
    const size_t n = sizeof s_value[0];
    garage_build b;
    garage_get(&b);
    switch (item) {
    case GARAGE_MACHINE:
    case GARAGE_NAME:
        garage_name(&b, v, n);
        break;
    case GARAGE_COLOUR:
        if (b.custom ? b.colour[0] < 0 : b.stock_colour < 0)
            snprintf(v, n, "Own paint");
        else
            snprintf(v, n, "%d / 4", (b.custom ? b.colour[0] : b.stock_colour) + 1);
        break;
    case GARAGE_SETTING:
        snprintf(v, n, "Top speed %d  \xC2\xB7  Acceleration %d", b.setting, 100 - b.setting);
        break;
    case GARAGE_BODY:
    case GARAGE_COCKPIT:
    case GARAGE_BOOSTER:
        garage_part_name(b.part[item - GARAGE_BODY], v, n);
        break;
    case GARAGE_PILOT:
        garage_pilot_name(b.pilot, v, n);
        break;
    }
    return v;
}

void garage_rows_custom(void)
{
    garage_build b, c;
    garage_get(&b);
    garage_first_custom(&b, &c);
    garage_set(&c);
}

void garage_rows_step(int item, int step)
{
    garage_build b;
    garage_get(&b);
    switch (item) {
    case GARAGE_MACHINE:
        if (b.custom)
            b.custom = 0, b.machine = b.pilot;
        else
            b.machine = wrap(b.machine, step, 41);
        break;
    case GARAGE_COLOUR:
        if (b.custom) {
            const int c = wrap(b.colour[0] < 0 ? 0 : b.colour[0], step, 4);
            for (int k = 0; k < 3; k++)
                b.colour[k] = c;
        } else
            b.stock_colour = wrap(b.stock_colour, step, 4);
        break;
    case GARAGE_SETTING:
        b.setting += step;
        b.setting = b.setting < 0 ? 0 : b.setting > 100 ? 100 : b.setting;
        break;
    case GARAGE_BODY:
    case GARAGE_COCKPIT:
    case GARAGE_BOOSTER: {
        const int k = item - GARAGE_BODY;
        b.part[k] = 25 * k + wrap(b.part[k] - 25 * k, step, 25);
        break;
    }
    case GARAGE_PILOT:
        b.pilot = wrap(b.pilot, step, 41);
        break;
    default:
        return;
    }
    garage_set(&b);
}
