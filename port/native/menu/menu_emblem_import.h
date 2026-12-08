/* menu_emblem_import.h: emblems and machines brought in from files (README.md "Emblems: imports"). Nothing here draws
 * or reads buttons: the EMBLEM station's import screens do (menu_garage_import.c).
 *
 * What comes in, by its contents (never its name):
 *   - a picture (PNG, its alpha kept, or JPG; stb_image, menu/third_party) for the import screen: cropped square,
 *     shrunk to 64 x 64 and fitted to the game's RGB5A3 (eimp_render);
 *   - an emblem file (the game's .gci, "fze" kind 4): copied into the emblem folder, so it shows in MINE;
 *   - a garage file (the game's .gci, "fzc" kind 3, 18 blocks: four machines of 0x81C0 bytes): each machine a saved
 *     build (garage-builds.json) with its four emblems kept for it (menu_emblem_store.h). Every field is checked
 *     (eimp_garage_check): the record is a known attack surface (a part index of 0x84 at 0x81A4 / 0x81B4), and
 *     nothing of it reaches the game but what passes, rewritten in our own record (emblem_record_fill).
 * How it comes in (all to eimp_offer_*, from any thread): the station's file list and its Browse (the system's open
 * dialog), Ctrl+V (a PNG on the clipboard), a file dropped on the window, a file opened with the program (app_open),
 * and the watched Import folder (a picture there is fitted with the screen's first settings and kept in MINE at once).
 * Files are read and pictures decoded on a worker thread of ours; the game's thread only takes the results.
 *
 * Every folder is named by one function, eimp_folder (the program's own through app_paths.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_EMBLEM_IMPORT_H
#define MENU_EMBLEM_IMPORT_H
#include <stddef.h>
#include <stdint.h>
#include "menu_emblem.h"
#include "menu_garage.h"

/* ---- folders: the one place that names them ---- */
enum { EIMP_DIR_EMBLEMS, EIMP_DIR_IMPORT, EIMP_DIRS };
/* the folder in UTF-8 (the paths of this module are UTF-8: any file name opens): the game's own, Emblems and Import
 * (app_paths.h APP_PATH_EMBLEMS, APP_PATH_IMPORT, made when missing; none in a run without folders). Only the game's
 * folders are read (the owner, 2026-11-20: never the Desktop; the player's Pictures, Downloads and Desktop were
 * sources until then). 0, or -1 when there is none */
int eimp_folder(int which, char *out, size_t n);
/* a path in the system's encoding (app_paths.h's, argv's) into UTF-8; 0, or -1 */
int eimp_utf8_of_system(const char *in, char *out, size_t n);

/* ---- a picture ---- */
#define EIMP_FILE_MAX (64u << 20)          /* a file read at most (bytes) */
#define EIMP_SIDE_MAX 8192                 /* a picture's side at most, checked before it is decoded */
#define EIMP_KEEP_MAX 1024                 /* a decoded picture is kept at most this large (shrunk by area) */
typedef struct eimp_src {
    int w, h;                              /* as kept */
    int file_w, file_h;                    /* as the file has it */
    int alpha;                             /* some pixel is not opaque */
    uint8_t *rgba;                         /* w x h x 4, straight alpha */
    char name[96];                         /* the file's name (or "Pasted picture") */
} eimp_src;
/* a PNG or JPG in memory decoded (STBI_ONLY_PNG / STBI_ONLY_JPEG, its size checked first); 0, or -1 and a plain
 * reason. Thread-safe only from one thread at a time (the worker) */
int eimp_decode(const uint8_t *bytes, size_t n, eimp_src *out, char *why, size_t wn);
void eimp_src_free(eimp_src *s);
/* RGBA shrunk by area (alpha-weighted), w x h into ow x oh */
void eimp_shrink(const uint8_t *in, int w, int h, uint8_t *out, int ow, int oh);

/* The import screen's settings */
#define EIMP_ZOOM_MAX 8.0f
typedef struct eimp_opts {
    float cx, cy;                          /* the square's middle (source pixels) */
    float zoom;                            /* 1: the square is the picture's shorter side; eimp_zoom_min the whole */
    int pixel;                             /* shrink: 0 smooth (area average), 1 pixel art (nearest) */
    int dither;                            /* Floyd-Steinberg into the texels' 5 or 4 bits */
    int bright, contrast;                  /* -100..100 */
    int remove_bg, tolerance;              /* the background by its edge colour (a picture without alpha), 0..100 */
    uint8_t erased[64 * 64];               /* texels the eraser took */
} eimp_opts;
float eimp_zoom_min(const eimp_src *s);
/* the first settings: centred, the whole picture for one with alpha, its shorter side else; pixel art for a picture
 * no larger than 128 x 128; dithering on but for pixel art */
void eimp_opts_default(const eimp_src *s, eimp_opts *o);
/* the square in source pixels after the limits (o's middle kept in the picture) */
void eimp_square(const eimp_src *s, eimp_opts *o, float *x0, float *y0, float *side);
/* The picture made: `pic` the game's 64 x 64 RGB5A3 (tiled), `shown` 64 x 64 RGBA as the game draws it (each
 * translucent texel's alpha doubled, min(1, 2a): README "An emblem's alpha") */
void eimp_render(const eimp_src *s, eimp_opts *o, uint8_t pic[EMBLEM_BYTES], uint8_t shown[64 * 64 * 4]);
/* one texel by the import's alpha rule: alpha >= 0xE0 opaque 5:5:5, else 3:4:4:4 at the level nearest half the alpha
 * (0-3: levels 4-7 only spend colour bits, as the game doubles alpha) */
uint16_t eimp_texel(int r, int g, int b, int a);

/* ---- the game's save files ---- */
enum { EIMP_KIND_NONE, EIMP_KIND_PICTURE, EIMP_KIND_EMBLEM, EIMP_KIND_GARAGE };
int eimp_kind(const uint8_t *head, size_t n);          /* by the first bytes: PNG, JPG, a .gci's "fze" or "fzc" */
#define EIMP_GARAGE_MACHINES 4
#define EIMP_GARAGE_BYTES (0x40u + 0x24000u)   /* a garage .gci: the card's entry and 18 blocks */
typedef struct eimp_machine {
    garage_build b;
    emblem_set set;
    int refused;                           /* slots left off by the checks */
} eimp_machine;
/* a garage .gci read field by field: the frame (progress_gci_check: "fzc", kind 3, version 1, the checksum), then each
 * used record's flags, machine or parts (each part's id in its kind's range), the slot count, and each used slot's
 * part, flags, angles, eye and target (the editor's shape: eye = target + (0, 0, 5)), size (W = H) and every number
 * finite. A record that fails is left out, a slot that fails is left off (counted). The machines (0-4) or -1 and a
 * plain reason. Slots are checked against the machine (emblem_slot_check) by eimp_garage_apply, on the game's
 * thread */
int eimp_garage_check(const uint8_t *file, size_t n, eimp_machine out[EIMP_GARAGE_MACHINES], char *why, size_t wn);

/* ---- what comes in ---- */
/* a path (a dropped or opened file, the dialog's choice, the list's): queued, read on the worker. `how` a literal
 * for the log ("drop", "open", "browse", "list", "paste", "folder") */
void eimp_offer_path(const char *path, const char *how);
/* bytes (a pasted PNG: malloc'd, taken over) */
void eimp_offer_bytes(uint8_t *bytes, size_t n, const char *name, const char *how);
/* Ctrl+V on the window (not while a field types): the clipboard's PNG read at the next eimp_frame */
void eimp_paste_key(void);
/* the program's side of the system (app_import.c): the clipboard's PNG (malloc'd; 0, or -1 none), the system's open
 * dialog (app_dialog.cpp: 0 shown) and its answer, asked each eimp_frame while it is open (1 and the path in the
 * system's encoding, -1 closed with nothing, 0 not yet) */
typedef int (*eimp_clipboard_fn)(uint8_t **bytes, size_t *n);
typedef int (*eimp_browse_fn)(void);
typedef int (*eimp_browse_take_fn)(char *path, size_t n);
void eimp_hooks(eimp_clipboard_fn clipboard, eimp_browse_fn browse, eimp_browse_take_fn browse_take);
int eimp_browse(void);                     /* 0 the dialog shown; -1 none on this system */

/* once a menu frame, on the game's thread: results taken (emblem and garage files brought in, a picture made
 * ready), the Import folder looked at every 2 s */
void eimp_frame(double now);
int eimp_picture_waiting(void);            /* a picture decoded for the import screen */
int eimp_picture_take(eimp_src *out);      /* it, taken over (eimp_src_free); 0, or -1 none */
int eimp_busy(void);                       /* a file being opened (the list's "Opening") */
/* the last thing brought in, in plain words, for `secs` after it (NULL: none) */
const char *eimp_notice(double now, double secs);
/* a count that moves when an emblem file came into the emblem folder (MINE read again), and that file's picture */
uint32_t eimp_mine_changes(void);
int eimp_mine_last(uint8_t pic[EMBLEM_BYTES]);

/* ---- the station's file list (one function behind it, eimp_list_scan, to be swapped for a shared one) ---- */
#define EIMP_LIST_FOLDERS 2                /* Import, Emblems (its pictures: its emblem files are MINE) */
#define EIMP_LIST_MAX 400
typedef struct eimp_entry {
    char path[1024];
    char name[96];
    long long when;
    int kind;                              /* EIMP_KIND_* once its thumbnail is read (0 before) */
    int bad;                               /* it cannot be read as one */
} eimp_entry;
const char *eimp_list_word(int folder);   /* "IMPORT", "EMBLEMS" */
/* the folder's pictures and save files, newest first, read on the worker: 1 and the list once read, 0 while reading */
int eimp_list(int folder, const eimp_entry **at, int *count);
void eimp_list_refresh(void);              /* read again at the next eimp_list */
/* an entry's thumbnail (64 x 64, menu_gx RGBA8), asked for once; 0 while it is read */
int eimp_list_thumb(int folder, int i);    /* menu_gx_image */
void eimp_list_close(void);                /* thumbnails given back */

#endif
