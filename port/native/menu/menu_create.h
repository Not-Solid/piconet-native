/* menu_create.h: Create (menu_create.c; README.md "Create"): the main page's CREATE and its pages, the home of what a
 * player makes or collects. Today MODS (texture, model and sound packs laid over the disc's files: the launcher's Mods
 * section, 0.6.5 Launcher.App ModsViewModel / ModsView) and BALANCE (the stat packs: the built-ins and the player's own
 * .fzstats files). Tracks and Rulesets come with their features; nothing is shown for them until then.
 * The data path is the Replays page's (menu_replays.h): plain-C views of fixed-width types the program fills
 * (app/app_mods.cpp over port/native/mods, app/app_balance.cpp), the player's acts passed back. A view's rows stay the
 * program's until the next get: the menu reads them only between two gets. Nothing here reads a file or waits.
 * A mod's card is its name and its picture, on or off, its place in the order and remove; never what it changes. The
 * other things shown are the launcher's: the tags "Single player" (files a race does not use) and "Code not used",
 * their reasons on hover; "Stat pack" where its car data changes the race (then "Show pack"); its parts' tree.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_CREATE_H
#define MENU_CREATE_H
#include <stdint.h>

/* ---- MODS ---- */
#define MC_WHYS 3
typedef struct mc_mod {
    char id[16];            /* the mod's id (its folder's name: 12 hex digits) */
    char name[64];          /* UTF-8 */
    uint8_t on;
    uint8_t single;         /* files of its ticked parts are used in single player only: the tag "Single player" */
    char why[MC_WHYS][96];  /* the tag's reasons for the hover (the import's words), "" none */
    uint8_t parts;          /* it has parts to tick (more than one) */
    uint8_t code;           /* it has code files, never used: the tag "Code not used" */
    char code_why[96];      /* ... its reason for the hover */
    uint8_t tree;           /* it has a tree to open: parts to tick, or text files of its own (menu_mods_tree) */
    uint8_t tree_open;      /* its tree is open under the card */
    uint8_t can_pack;       /* its car data changes the race: "Stat pack" makes a pack of it (MC_PACK) */
    char pack[64];          /* the pack made of it this run, by name (Balance lists it): "Show pack"; "" none */
    char pack_why[160];     /* why no pack could be made of it ("" none) */
    int16_t course[4];      /* the courses its files touch, in order, -1 after the last: the disc's picture of the first
                             * that has one, where it has no picture of its own */
    char initial[8];        /* its name's first letter (UTF-8), where there is no picture at all */
    uint32_t picture;       /* its picture's version (0: it has none, or none decoded yet): menu_mods_picture's */
    int16_t pic_w, pic_h;   /* the picture's size as menu_mods_picture gives it */
} mc_mod;

/* a row of a mod's tree (the launcher's ModTreeRow): a folder as the mod ships it (the top row: the whole mod), with its
 * tick where it holds parts; or one of the mod's text files, which opens to its words */
typedef struct mc_tree_row {
    char name[96];          /* UTF-8 */
    int node;               /* its place in the whole tree (the acts' `text`, in decimal) */
    uint8_t depth;
    uint8_t box;            /* it has a tick: there are parts in it */
    uint8_t tick;           /* 0 none of it, 1 some, 2 all */
    uint8_t arrow;          /* it opens: a folder with something in it, or a text file */
    uint8_t open;
    uint8_t text;           /* a text file's row */
    uint8_t top;            /* the mod's own row */
    const char *words;      /* an open text file's words ('\n' lines), NULL not read yet: the program's until the next get */
} mc_tree_row;

typedef struct menu_tree_view {
    int count;
    const mc_tree_row *rows;   /* the rows shown: the top's, and those inside a row that is open */
    int editable;           /* the ticks can change (a mod imported before the parts had them is shown only) */
    int any_on;             /* some part is ticked (the chooser's IMPORT) */
} menu_tree_view;

/* a .zip, a .7z or a folder the player put in the Mods folder that is no mod yet: shown ready to import */
typedef struct mc_waiting {
    char name[96];          /* its file or folder name (UTF-8) */
    char path[520];         /* its path (the system's encoding: MC_ADD_PATH's text) */
} mc_waiting;

typedef struct menu_mods_view {
    uint32_t version;       /* grows with every new list (a read done, a switch, a move, a remove, an import) */
    int read;               /* a read has finished once (before it: nothing to show yet) */
    int count;
    const mc_mod *rows;     /* the player's order: the first is on top, its files win */
    int restart;            /* the mods as they stand are not the ones this start laid over the disc: they are from
                             * the next start */
    int importing;          /* a mod is looked at or unpacked: done of total files, its name */
    int done, total;
    char import_name[64];   /* (also the chooser's: the mod's name) */
    int choosing;           /* the chooser shows: the mod being imported has several parts to tick (menu_mods_tree "") */
    char notice[160];       /* the last import's refusal ("No game files", "Every file is the disc's own" ...), "" none */
    char folder[520];       /* the Mods folder ("" none: a run without folders) */
    int waiting;            /* the Mods folder's files and folders that are no mod yet (as the last read found them), */
    const mc_waiting *waits;   /* by name; one imported (a mod of its name in the list) shows no more */
} menu_mods_view;

/* the player's acts (menu_mods_act; `id` a mod's): MC_READ the folder read again (the page shows); MC_ON, MC_OFF;
 * MC_UP, MC_DOWN its place in the order; MC_REMOVE the mod deleted; MC_ADD_FILE ("Import..."), MC_ADD_FOLDER
 * ("Folder...") the system's dialog for a .zip / .7z or a mod's folder; MC_ADD_PATH `text` looked at (a path): a mod
 * with several parts then shows the chooser (`choosing`), else it is imported; MC_CANCEL the chooser closed, or the
 * import under way stopped; MC_SHOW the Mods folder in the system's file browser; MC_TREE the card's tree opened or
 * shut; MC_TICK, MC_OPEN a tree's row `text` (its node, in decimal) ticked or opened (`id` "": the chooser's);
 * MC_IMPORT the chooser's IMPORT; MC_PACK a stat pack made of its car data (into the Balance folder) */
enum { MC_READ, MC_ON, MC_OFF, MC_UP, MC_DOWN, MC_REMOVE, MC_ADD_FILE, MC_ADD_FOLDER, MC_ADD_PATH, MC_CANCEL, MC_SHOW,
       MC_TREE, MC_TICK, MC_OPEN, MC_IMPORT, MC_PACK };

/* set by the program (app/app_menu.c over app/app_mods.h); NULL: no mods (a tool without the program) */
extern void (*menu_mods_get)(menu_mods_view *out);
extern void (*menu_mods_act)(int act, const char *id, const char *text);
/* 1 when this start's mods lay files of the stock machine whose files are named `name` (menu_garage.h
 * garage_machine_file): the machine picker's MODS shelf (menu_mpick.c). NULL: none */
extern int (*menu_mods_machine)(const char *name);
/* a mod's picture, RGBA8 rows top first, pic_w x pic_h (at most 512 x 288, the mod's own picture scaled to fit): the
 * pixels stay the program's until the next menu_mods_get. NULL: none */
extern const uint8_t *(*menu_mods_picture)(const char *id);
/* a mod's tree as it shows (`id` "": the chooser's), its rows the program's until the next get. NULL: none */
extern void (*menu_mods_tree)(const char *id, menu_tree_view *out);

/* ---- BALANCE ---- */
enum { MC_PACK_STOCK, MC_PACK_BUILT_IN, MC_PACK_YOURS };
typedef struct mc_pack {
    char name[64];          /* "GX Unleashed", "F-Zero GX+", "Stock", a file's pack's name */
    char label[64];         /* the name as the row shows it, with the pack's version: "GX Unleashed v5"; "" the name */
    char author[64];        /* "" none */
    uint8_t group;          /* MC_PACK_* */
    char file[160];         /* a player's file's name; "" otherwise */
} mc_pack;

typedef struct menu_balance_view {
    uint32_t version;
    int count;
    const mc_pack *rows;    /* GX Unleashed, the other built-ins, Stock, then the player's by name */
    char notice[160];       /* the last add's refusal, "" none */
    char folder[520];       /* the Balance folder ("" none) */
} menu_balance_view;

/* MB_READ the folder read again (the page shows); MB_ADD the system's dialog for a .fzstats ("Choose a stat pack"),
 * then added; MB_REMOVE the player's file of row `i` deleted (after the page's Remove, Keep); MB_SHOW the Balance folder
 * in the system's file browser */
enum { MB_READ, MB_ADD, MB_REMOVE, MB_SHOW };
extern void (*menu_balance_get)(menu_balance_view *out);
extern void (*menu_balance_act)(int act, int i);

/* ---- the pages (menu_create.c): menu.c's PAGE_MODS and PAGE_BALANCE are its own, as PAGE_REPLAYS is Replays' ---- */
enum { MC_PAGE_MODS, MC_PAGE_BALANCE };
void mc_enter(int page, double now);
/* GUI_STAY, GUI_LEAVE, or MC_TO_BALANCE: a card's "Show pack" (the Balance page, the pack focused) */
enum { MC_TO_BALANCE = 2 };
int mc_update(int page, double now, uint32_t pressed, uint32_t held, uint32_t repeat);
void mc_draw(int page, double now, float appear, int word_at_rest, float aspect, uint32_t picture_width);
int mc_pointer_at(int page, float x, float y, int *look);
void mc_click(int page, int item, uint32_t button);
int mc_hover(int page, int item, int apply);
void mc_pointer(int page, float x, float y, int valid, int held, float wheel);
void mc_tune(void);
/* the CREATE page's two rows' values: how many mods are on ("3 on", "" none), and nothing for Balance yet */
const char *mc_row_value(int page);

#endif
