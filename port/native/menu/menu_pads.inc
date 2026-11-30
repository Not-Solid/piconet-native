/* menu_pads.inc: made by app/tools/mkpads.py from Kenney's controller shapes (menu/art/pads-src, CC0); do
 * not edit. Per kind: its picture, the shape's bounds (units of Kenney's 64-unit box), and each part's callout
 * point and its hole's picture ("" none: a part the shape has no hole for). */

static const mpad_part s_parts_xbox[] = {
    {MP_SOUTH, 43.000f, 29.000f, "pads/xbox_south"},
    {MP_EAST, 47.000f, 25.000f, "pads/xbox_east"},
    {MP_WEST, 39.000f, 25.000f, "pads/xbox_west"},
    {MP_NORTH, 43.000f, 21.000f, "pads/xbox_north"},
    {MP_LB, 21.000f, 16.300f, ""},
    {MP_RB, 43.000f, 16.300f, ""},
    {MP_LT, 16.900f, 17.600f, ""},
    {MP_RT, 47.100f, 17.600f, ""},
    {MP_LS, 20.500f, 23.500f, "pads/xbox_ls"},
    {MP_RS, 36.000f, 32.000f, "pads/xbox_rs"},
    {MP_DPAD, 25.500f, 32.500f, "pads/xbox_dpad"},
    {MP_START, 35.400f, 24.800f, ""},
    {MP_BACK, 28.600f, 24.800f, ""},
};
static const mpad_part s_parts_ps[] = {
    {MP_SOUTH, 46.500f, 29.500f, "pads/ps_south"},
    {MP_EAST, 49.500f, 26.500f, "pads/ps_east"},
    {MP_WEST, 43.500f, 26.500f, "pads/ps_west"},
    {MP_NORTH, 46.500f, 23.500f, "pads/ps_north"},
    {MP_LB, 18.600f, 16.900f, ""},
    {MP_RB, 45.400f, 16.900f, ""},
    {MP_LT, 13.900f, 18.600f, ""},
    {MP_RT, 50.100f, 18.600f, ""},
    {MP_LS, 25.000f, 32.000f, "pads/ps_ls"},
    {MP_RS, 39.000f, 32.000f, "pads/ps_rs"},
    {MP_DPAD, 18.000f, 26.000f, "pads/ps_dpad"},
    {MP_START, 41.800f, 19.200f, ""},
    {MP_BACK, 22.200f, 19.200f, ""},
};
static const mpad_part s_parts_gc[] = {
    {MP_SOUTH, 46.000f, 24.000f, "pads/gc_south"},
    {MP_EAST, 50.500f, 22.850f, ""},
    {MP_WEST, 39.500f, 26.500f, "pads/gc_west"},
    {MP_NORTH, 44.850f, 19.400f, ""},
    {MP_RB, 44.400f, 16.400f, ""},
    {MP_LT, 17.400f, 16.800f, ""},
    {MP_RT, 48.600f, 17.200f, ""},
    {MP_LS, 18.000f, 25.000f, "pads/gc_ls"},
    {MP_RS, 40.000f, 37.000f, "pads/gc_rs"},
    {MP_DPAD, 24.000f, 37.000f, "pads/gc_dpad"},
    {MP_START, 32.000f, 25.000f, ""},
};
static const mpad_part s_parts_steam[] = {
    {MP_SOUTH, 37.500f, 35.500f, "pads/steam_south"},
    {MP_EAST, 40.500f, 32.500f, "pads/steam_east"},
    {MP_WEST, 34.500f, 32.500f, "pads/steam_west"},
    {MP_NORTH, 37.500f, 29.500f, "pads/steam_north"},
    {MP_LB, 19.500f, 17.000f, ""},
    {MP_RB, 44.500f, 17.000f, ""},
    {MP_LT, 14.500f, 18.200f, ""},
    {MP_RT, 49.500f, 18.200f, ""},
    {MP_LS, 26.500f, 32.500f, "pads/steam_ls"},
    {MP_RS, 45.000f, 25.000f, "pads/steam_rs"},
    {MP_DPAD, 19.000f, 25.000f, "pads/steam_dpad"},
    {MP_START, 35.400f, 25.000f, ""},
    {MP_BACK, 28.600f, 25.000f, ""},
};
static const mpad_part s_parts_steam2026[] = {
    {MP_SOUTH, 42.000f, 29.000f, "pads/steam2026_south"},
    {MP_EAST, 46.000f, 25.000f, "pads/steam2026_east"},
    {MP_WEST, 38.000f, 25.000f, "pads/steam2026_west"},
    {MP_NORTH, 42.000f, 21.000f, "pads/steam2026_north"},
    {MP_LB, 19.500f, 16.400f, ""},
    {MP_RB, 44.500f, 16.400f, ""},
    {MP_LT, 14.500f, 17.600f, ""},
    {MP_RT, 49.500f, 17.600f, ""},
    {MP_LS, 24.475f, 36.500f, "pads/steam2026_ls"},
    {MP_RS, 39.500f, 36.500f, "pads/steam2026_rs"},
    {MP_DPAD, 21.000f, 25.000f, "pads/steam2026_dpad"},
    {MP_START, 35.000f, 22.000f, ""},
    {MP_BACK, 29.000f, 22.000f, ""},
};

static const mpad_kind s_pad_kinds[] = {
    {"xbox", "pads/xbox", 16, {7.993f, 15.000f, 56.007f, 48.000f}, s_parts_xbox, 13},
    {"ps", "pads/ps", 16, {7.997f, 16.050f, 56.003f, 48.000f}, s_parts_ps, 13},
    {"gc", "pads/gc", 16, {8.002f, 13.500f, 55.998f, 50.513f}, s_parts_gc, 11},
    {"steam", "pads/steam", 16, {8.022f, 16.000f, 56.006f, 49.013f}, s_parts_steam, 13},
    {"steam2026", "pads/steam2026", 16, {8.000f, 15.100f, 56.000f, 49.012f}, s_parts_steam2026, 13},
    {"keyboard", "pads/keyboard", 16, {8.000f, 28.000f, 56.000f, 56.000f}, NULL, 0},
};
