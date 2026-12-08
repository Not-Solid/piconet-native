/* menu_garage_shop.inc: the Garage's SHOP station (README.md "The game's progression"), part of menu_garage_ui.c's
 * unit (included after its drawing helpers, which it uses). It stands at 0 degrees only with Options' "Follow the
 * game's progression" on (menu_progress.h). The owner's word (2026-11-14): "The FZero shop should just list the entries
 * like how the base game does it" (DESIGN.md "SHOP", out/shop-list.png): MACHINES, PARTS and ITEMS as customize.rel's
 * three shops (SMD_CUST_CAR_SHOP_MENU, SMD_CUST_SHOP_MENU, SMD_CUST_ITEM_SHOP), one row an entry, the price in tickets or
 * Owned; A buys as the game's shops buy (menu_progress.c progress_buy_*), L and R change the page.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */

enum { SP_MACHINES, SP_PARTS, SP_ITEMS, SHOP_PAGES };
#define SHOP_ROWS 8
#define SHOP_X 852.0f                  /* the list's left edge (1080ths) */
#define SHOP_Y 380.0f                  /* the first row's middle */
#define SHOP_STEP 60.0f
static struct {
    int page, cur[SHOP_PAGES], top[SHOP_PAGES];
    int page_from, dir;
    double page_t0, rest_t, said_t;
    char said[96];                     /* a buy's answer, under the list for a moment */
    int previewed;
    int free;                          /* the scroll bar moved the list: the focus is not brought into view until it moves */
    mui_bar bar;                       /* the list's scroll bar (menu_ui.h, in rows) */
} SH = {.page_t0 = -1e9, .said_t = -1e9};

/* the page's entries in the order the game lists them: MACHINES all 41 by number (the game's 7 x 7 grid), PARTS those
 * on sale or owned by kind then the parts table's order (fn_3_7038's sort by kind), ITEMS those on sale or owned
 * (fn_1_F9244) in the item table's order */
static int shop_list(int page, int *out)
{
    int n = 0;
    if (page == SP_MACHINES)
        for (int i = 0; i < PROGRESS_MACHINES; i++)
            out[n++] = i;
    else if (page == SP_PARTS)
        for (int k = 0; k < 3; k++)
            for (int i = 0; i < PROGRESS_PARTS; i++) {
                const progress_entry *e = progress_part(i);
                if (e && e->kind == k && e->offered)
                    out[n++] = i;
            }
    else
        for (int i = 0; i < PROGRESS_ITEMS; i++) {
            const progress_entry *e = progress_item(i);
            if (e && e->offered)
                out[n++] = i;
        }
    return n;
}
static const progress_entry *shop_entry(int page, int id)
{
    return page == SP_MACHINES ? progress_machine(id) : page == SP_PARTS ? progress_part(id) : progress_item(id);
}
/* a machine the shop does not sell yet shows no name (the game shows its place empty) */
static int shop_hidden(int page, const progress_entry *e) { return page == SP_MACHINES && e && !e->offered; }

static void shop_enter(double now)
{
    SH.page_t0 = -1e9, SH.rest_t = now, SH.previewed = 0, SH.free = 0;
}

static void shop_preview_off(void)
{
    if (SH.previewed)
        garage_preview_end(), SH.previewed = 0;
}

static int shop_input(double now, uint32_t pr)
{
    int list[PROGRESS_PARTS + PROGRESS_MACHINES];
    const int n = shop_list(SH.page, list);
    int *cur = &SH.cur[SH.page];
    if (*cur >= n)
        *cur = n > 0 ? n - 1 : 0;
    const int was = *cur;
    {   /* the scroll bar's asks (menu_ui.h mui_bar, in rows): a drag or a page moves the rows shown (to the row nearest),
         * the wheel's turns the focus as the wheel's over a row */
        float at, turns;
        const int a = mui_bar_take(&SH.bar, &at, &turns), most = n > SHOP_ROWS ? n - SHOP_ROWS : 0;
        if (a & (MUI_BAR_DRAG | MUI_BAR_PAGE)) {
            const int t = (int)floorf(at + 0.5f);
            SH.top[SH.page] = t < 0 ? 0 : t > most ? most : t, SH.free = 1;
        }
        if (a & MUI_BAR_WHEEL)
            pr |= turns > 0 ? MENU_BTN_UP : MENU_BTN_DOWN;
    }
    if ((pr & MENU_BTN_UP) && *cur > 0)
        (*cur)--;
    if ((pr & MENU_BTN_DOWN) && *cur < n - 1)
        (*cur)++;
    if (*cur != was)
        SH.rest_t = now, SH.free = 0;
    if (pr & (MENU_BTN_L | MENU_BTN_R)) {
        const int to = SH.page + ((pr & MENU_BTN_R) ? 1 : -1);
        if (to >= 0 && to < SHOP_PAGES) {
            shop_preview_off();
            SH.page_from = SH.page, SH.dir = to > SH.page ? 1 : -1, SH.page = to, SH.page_t0 = now, SH.rest_t = now;
            SH.free = 0;
        }
        return GUI_STAY;
    }
    int *top = &SH.top[SH.page];
    if (*cur < *top && !SH.free)
        *top = *cur;
    if (*cur >= *top + SHOP_ROWS && !SH.free)
        *top = *cur - SHOP_ROWS + 1;
    if (pr & MENU_BTN_BACK) {
        shop_preview_off();
        return GUI_LEAVE;
    }
    if ((pr & MENU_BTN_OK) && n > 0) {
        const int id = list[*cur];
        const progress_entry *e = shop_entry(SH.page, id);
        int r = -1;
        if (e && e->owned)
            snprintf(SH.said, sizeof SH.said, "You have it already");
        else if (e && !e->offered)
            snprintf(SH.said, sizeof SH.said, "Not in the shop yet");
        else if (e && progress_tickets() < (uint32_t)e->price)
            snprintf(SH.said, sizeof SH.said, "Not enough tickets");
        else {
            r = SH.page == SP_MACHINES ? progress_buy_machine(id) : SH.page == SP_PARTS ? progress_buy_part(id) : progress_buy_item(id);
            snprintf(SH.said, sizeof SH.said, "%s", r == 0 ? "Bought" : "Not for sale");
        }
        SH.said_t = now;
        fprintf(stderr, "garage: shop: %s %d: %s (%u tickets)\n", SH.page == SP_MACHINES ? "machine" : SH.page == SP_PARTS ? "part" : "item",
                id, SH.said, progress_tickets());
    }
    /* MACHINES: the row at rest a moment puts its machine on the stand (one the shop shows) */
    if (SH.page == SP_MACHINES && n > 0 && now - SH.rest_t > 0.15) {
        const progress_entry *e = progress_machine(list[*cur]);
        static int shown = -1;
        if (e && e->offered && (!SH.previewed || shown != list[*cur])) {
            garage_build b;
            memset(&b, 0, sizeof b);
            b.machine = list[*cur], b.setting = GARAGE_SETTING_DEFAULT;
            garage_preview(&b), SH.previewed = 1, shown = list[*cur];
        } else if (e && !e->offered)
            shop_preview_off();
    }
    return GUI_STAY;
}

/* the pointer: a page's name changes to it, a row is focused (clicked again: bought), the wheel scrolls the list */
static int shop_click(double now, int it, uint32_t btn)
{
    const int wheel = btn != MENU_BTN_OK;
    if (it >= IT_SHOP && it < IT_SHOP + SHOP_PAGES) {
        const int d = it - IT_SHOP - SH.page;
        return wheel ? 0 : d > 0 ? MENU_BTN_R : d < 0 ? MENU_BTN_L : 0;
    }
    if (it >= IT_SHOPROW && it < IT_SHOPROW + SHOP_ROWS) {
        if (wheel)
            return btn == MENU_BTN_RIGHT ? MENU_BTN_UP : MENU_BTN_DOWN;
        const int i = SH.top[SH.page] + it - IT_SHOPROW;
        if (i == SH.cur[SH.page])
            return MENU_BTN_OK;
        SH.cur[SH.page] = i, SH.rest_t = now;
    }
    return 0;
}

/* the pointer over a shop line (gui_hover): it takes the focus, as Up and Down give it */
static int shop_hover(double now, int it, int apply)
{
    if (it >= IT_SHOP && it < IT_SHOP + SHOP_PAGES)
        return it - IT_SHOP == SH.page;                    /* (the page shown has its bar: no tone) */
    if (it < IT_SHOPROW || it >= IT_SHOPROW + SHOP_ROWS)
        return 0;
    const int i = SH.top[SH.page] + it - IT_SHOPROW;
    if (apply && i != SH.cur[SH.page])
        SH.cur[SH.page] = i, SH.rest_t = now;
    return 1;
}

/* the ticket: a leaning white plate with a black hole */
static void ticket_mark(float x, float y, float h)
{
    plate(x, y, h * 1.5f, h, WHITE);
    disc(x + h * 0.42f, y, h * 0.13f, BLACK);
}
static float price_at(float xr, float y, int price, int black)
{
    char p[16];
    snprintf(p, sizeof p, "%d", price);
    const float w = tw(MENU_DISPLAY, p, 38);
    tx(xr, y, MENU_DISPLAY, p, 38, 1, black ? BLACK : WHITE);
    ticket_mark(xr - w - 14 - 52, y, 34);
    return w;
}

static void draw_shop_in(double now);
static void draw_shop(double now)
{
    if (U.ov != ST_SHOP && U.ov_from != ST_SHOP)
        return;
    mt_push("shop", MT_PANEL, U.ov == ST_SHOP ? "SHOP" : NULL, 0, MT_IF(U.ov == ST_SHOP, MT_OPEN));   /* (the driver's tree: the pages by key, a row by
                                                                             * its machine's, part's or item's number) */
    draw_shop_in(now);
    mt_pop();
}
static void draw_shop_in(double now)
{
    static const char *const page[SHOP_PAGES] = {"MACHINES", "PARTS", "ITEMS"};
    static const char *const page_key[SHOP_PAGES] = {"machines", "parts", "items"}, *const row_kind[SHOP_PAGES] = {"machine", "part", "item"};
    const float xr = s_W - 100;
    /* the tickets at the top right, where the other stations' headline stands */
    {
        group(s_W - 52, row_fold(ST_SHOP, now, 0), 1);
        char t[16];
        snprintf(t, sizeof t, "%u", progress_tickets());
        const float w = tw(MENU_DISPLAY, t, 64);
        tx(s_W - 52, 78, MENU_DISPLAY, t, 64, 1, WHITE);
        GT_NODE("tickets", MT_TEXT, NULL, 0, 0, t);
        ticket_mark(s_W - 52 - w - 24 - 72, 78, 48);
    }
    /* the well: a leaning black field the list stands on */
    group(SHOP_X - 60, row_fold(ST_SHOP, now, 1), 1);
    plate(SHOP_X - 70, 548, s_W - SHOP_X + 140, 790, 0x000000E8u); /* past the right edge: its lean clears the lower rows' prices */
    /* the pages between L and R: the current one white with D's bar */
    mt_push("pages", MT_LIST, NULL, 0, 0);
    lr_glyph(SHOP_X + 22, 226, 0, IT_SHL);
    GT_NODE("prev", MT_BUTTON, NULL, IT_SHL, 0, NULL);
    float x = SHOP_X + 74;
    for (int p = 0; p < SHOP_PAGES; p++) {
        const int on = p == SH.page;
        const float w = tw(MENU_DISPLAY, page[p], 44);
        tx(x, 226, MENU_DISPLAY, page[p], 44, 0, on ? WHITE : DIM);
        if (on)
            plate(x, 270, w, 8, GREEN);
        hit(IT_SHOP + p, x - 10, 196, x + w + 10, 280);
        GT_NODE(page_key[p], MT_TAB, page[p], IT_SHOP + p, MT_IF(on, MT_SELECTED), NULL);
        x += w + 66;
    }
    lr_glyph(x - 66 + 50, 226, 1, IT_SHR);
    GT_NODE("next", MT_BUTTON, NULL, IT_SHR, 0, NULL);
    mt_pop();
    int list[PROGRESS_PARTS + PROGRESS_MACHINES];
    const int n = shop_list(SH.page, list), cur = SH.cur[SH.page] < n ? SH.cur[SH.page] : n - 1, top = SH.top[SH.page];
    /* the column heads: PARTS names the kind in view (the others grey), and the price */
    group(SHOP_X, row_fold(ST_SHOP, now, 2), 1);
    if (SH.page == SP_PARTS && n > 0) {
        static const char *const kind[3] = {"BODY", "COCKPIT", "BOOSTER"};
        const progress_entry *ce = progress_part(list[cur]);
        float kx = SHOP_X;
        for (int k = 0; k < 3; k++) {
            tx(kx, 310, MENU_UI, kind[k], 30, 0, ce && ce->kind == k ? WHITE : FAINT);
            kx += tw(MENU_UI, kind[k], 30) + 26;
        }
    }
    tx(xr, 310, MENU_UI, "Price", 30, 1, DIM);
    line(SHOP_X, 340, xr + 20, 340, 2, 0x5C615CFFu);
    /* the rows: slide in from the side the page was changed toward */
    mt_push("list", MT_LIST, NULL, 0, MT_FOCUSED);
    mt_list(n, top);
    for (int r = 0; r < SHOP_ROWS && top + r < n; r++) {
        const int i = top + r, id = list[i];
        const float k = ease((float)((now - SH.page_t0 - r * T_STAG) / T_FOLD));
        const float dx = (1 - k) * 90.0f * (float)SH.dir;
        group(SHOP_X, row_fold(ST_SHOP, now, 3 + r), k);
        const float y = SHOP_Y + r * SHOP_STEP;
        const progress_entry *e = shop_entry(SH.page, id);
        const int focus = i == cur, hidden = shop_hidden(SH.page, e);
        if (focus)
            plate(SHOP_X - 22 + dx, y, xr - SHOP_X + 50, 56, GREEN);
        char name[80], up[80];
        if (hidden)
            snprintf(name, sizeof name, "? ? ?");
        else if (SH.page == SP_MACHINES)
            garage_machine_name(id, name, sizeof name);
        else if (SH.page == SP_PARTS)
            snprintf(name, sizeof name, "%s", ppick_part_name(id));
        else
            progress_item_name(id, name, sizeof name);
        upper(up, name, sizeof up);
        const uint32_t ink = focus ? BLACK : hidden ? FAINT : WHITE;
        tx(SHOP_X + dx, y, MENU_DISPLAY, up, 38, 0, ink);
        if (e && e->fresh && !e->owned && !hidden) {
            const float nx = SHOP_X + dx + tw(MENU_DISPLAY, up, 38) + 30;
            plate(nx, y, 92, 42, focus ? BLACK : WHITE);
            tx(nx + 46, y, MENU_DISPLAY, "NEW", 28, 2, focus ? WHITE : BLACK);
        }
        if (e && e->owned)
            tx(xr + dx, y, MENU_UI, "Owned", 32, 1, ink);
        else if (e && !hidden)
            price_at(xr + dx, y, e->price, focus);
        hit(IT_SHOPROW + r, SHOP_X - 22, y - 28, xr + 28, y + 28);
        GT_NODE(mt_k("%s_%d", row_kind[SH.page], id), MT_ITEM, up, IT_SHOPROW + r,
                MT_IF(focus, MT_FOCUSED) | MT_IF(e && e->owned, MT_CHECKED) | MT_IF(hidden, MT_DISABLED),
                e && e->owned ? "Owned" : e && !hidden ? mt_k("%d", e->price) : NULL);
    }
    /* the scroll bar at the right (menu_ui.h): only with more entries than the rows */
    group(SHOP_X, row_fold(ST_SHOP, now, 3), 1);
    mui_bar_draw(&SH.bar, xr + 50, SHOP_Y - 28, SHOP_Y + (SHOP_ROWS - 1) * SHOP_STEP + 28, (float)n, SHOP_ROWS, (float)top, 1,
                 m2_rrect);
    mt_pop();
    /* the focused entry's detail line, or a buy's answer for a moment */
    group(SHOP_X, row_fold(ST_SHOP, now, 3 + SHOP_ROWS), 1);
    const float yd = SHOP_Y + SHOP_ROWS * SHOP_STEP + 8;
    line(SHOP_X, yd - 34, xr + 20, yd - 34, 2, 0x5C615CFFu);
    if (now - SH.said_t < 1.6) {
        tx(SHOP_X, yd, MENU_UI, SH.said, 32, 0, !strcmp(SH.said, "Bought") ? GREEN : WHITE);
        return;
    }
    if (n <= 0) {
        tx(SHOP_X, yd, MENU_UI, "Nothing in the shop yet", 32, 0, DIM);
        return;
    }
    const int id = list[cur];
    const progress_entry *e = shop_entry(SH.page, id);
    if (SH.page == SP_MACHINES) {
        if (shop_hidden(SH.page, e)) {
            tx(SHOP_X, yd, MENU_UI, "Not in the shop yet", 32, 0, DIM);
            return;
        }
        garage_build b;
        memset(&b, 0, sizeof b);
        b.machine = id, b.setting = GARAGE_SETTING_DEFAULT;
        garage_stats st;
        if (garage_stats_of(&b, &st) != 0)
            return;
        static const char *const lab[3] = {"BODY", "BOOST", "GRIP"};
        float xx = SHOP_X;
        for (int i = 0; i < 3; i++) {
            tx(xx, yd, MENU_UI, lab[i], 30, 0, DIM);
            xx += tw(MENU_UI, lab[i], 30) + 12;
            letter_tile(xx, yd, st.letter_text[i], 44);
            xx += 44 + 30;
        }
        char wt[24];
        snprintf(wt, sizeof wt, "%d kg", st.weight);
        tx(xx + 10, yd, MENU_UI, wt, 32, 0, WHITE);
    } else if (SH.page == SP_PARTS) {
        static const char *const rates[3] = {"BODY", "GRIP", "BOOST"};
        const int k = e ? e->kind : 0;
        tx(SHOP_X, yd, MENU_UI, rates[k < 0 || k > 2 ? 0 : k], 30, 0, DIM);
        const float lx = SHOP_X + tw(MENU_UI, rates[k < 0 || k > 2 ? 0 : k], 30) + 14;
        letter_tile(lx, yd, ppick_part_grade(id), 44);
        char wt[24];
        snprintf(wt, sizeof wt, "%.0f kg", (double)ppick_part_weight(id));
        tx(lx + 44 + 40, yd, MENU_UI, wt, 32, 0, WHITE);
    } else {
        static const char *const what[4] = {"A story chapter", "An AX course", "A staff ghost", "Extra"};
        const int k = e ? e->kind : 3;
        tx(SHOP_X, yd, MENU_UI, what[k < 0 || k > 3 ? 3 : k], 32, 0, DIM);
    }
}
