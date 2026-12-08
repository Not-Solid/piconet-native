/* menu_tune.c: the menu's numbers from a text file, read again when it changes, and the panel's edits written back
 * (menu_tune.h, README.md "Live tuning").
 *
 * The file: one "name value..." line a number (colours #RRGGBB or #RRGGBBAA), # to the line's end a comment. A name
 * the file leaves out keeps its default; with no file every value is the default. Numbers are kept as doubles and
 * turned into the floats menu.c reads only at the end (MT's derived values in double first), so the defaults equal
 * the constants they replaced bit for bit.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "menu_tune.h"
#include "menu_internal.h"

menu_tune_values MT;

#define MAX_ENTRIES 160
static menu_tune_entry s_e[MAX_ENTRIES];
static int s_n;

/* MT's own numbers, in the order the file and the panel show them (their defaults the constants of menu.c's before
 * this file: menu.c d156a0e8) */
enum {
    E_LEAN, E_PLATE_LEAN, E_PLATE_SOFT, E_IDLE, E_LENS, E_FOLD, E_SLIDE,
    E_HOVER, E_PRESS, E_ENTER, E_STAGGER, E_SHUT, E_GONE, E_OPEN, E_ORBIT_AT, E_ORBIT, E_OPEN_AT, E_TITLE_IN, E_TITLE,
    E_EASE_D, E_EASE_ORBIT, E_EASE_IN,
    E_SP_DIP, E_SP_DIP_AT, E_SP_OVER, E_SP_OVER_AT,
    E_WHITE, E_DIM, E_ACCENT, E_BLACK, E_HALO,
    E_OWN
};

static void own(int i, const char *name, int n, double a, double b, double c, double d, double lo, double hi, const char *help)
{
    menu_tune_entry *e = &s_e[i];
    snprintf(e->name, sizeof e->name, "%s", name);
    e->help = help, e->kind = MENU_TUNE_NUMBER, e->n = n, e->lo = lo, e->hi = hi;
    e->def[0] = a, e->def[1] = b, e->def[2] = c, e->def[3] = d;
    memcpy(e->v, e->def, sizeof e->v);
}
static void own_colour(int i, const char *name, uint32_t rgba, const char *help)
{
    own(i, name, 1, (double)rgba, 0, 0, 0, 0, 0, help);
    s_e[i].kind = MENU_TUNE_COLOUR;
}

static void define_own(void)
{
    own(E_LEAN, "text.lean_deg", 1, 12, 0, 0, 0, 0, 30, "the display words' lean (Saira's 12-degree skew)");
    own(E_PLATE_LEAN, "plate.lean_deg", 1, 15, 0, 0, 0, 0, 40, "the green plate's parallelogram angle");
    own(E_PLATE_SOFT, "plate.soft", 1, 0.012, 0, 0, 0, 0, 0.1, "the plate's soft edge, list units");
    own(E_IDLE, "size.idle_scale", 1, 0.8, 0, 0, 0, 0.3, 1.2, "the size order: idle words at this scale of the hovered one");
    own(E_LENS, "camera.lens_mm", 1, 35, 0, 0, 0, 10, 120, "the menu camera's lens on a 36 mm sensor");
    own(E_FOLD, "motion.fold_deg", 1, 88, 0, 0, 0, 0, 180, "how far a row turns as it folds shut");
    own(E_SLIDE, "motion.title_slide", 1, 2.2, 0, 0, 0, 0, 6, "how far the title slides in and out");
    own(E_HOVER, "motion.hover", 1, 0.120, 0, 0, 0, 0, 1, "s: the plate's slide to the next word");
    own(E_PRESS, "motion.press", 1, 0.200, 0, 0, 0, 0, 1, "s: the press spring");
    own(E_ENTER, "motion.enter", 1, 0.100, 0, 0, 0, 0, 1, "s: from the press to the page change");
    own(E_STAGGER, "motion.stagger", 1, 0.020, 0, 0, 0, 0, 0.2, "s: between rows folding or opening");
    own(E_SHUT, "motion.shut", 1, 0.150, 0, 0, 0, 0, 1, "s: a row folds shut");
    own(E_GONE, "motion.gone", 1, 0.0667, 0, 0, 0, 0, 1, "s: a folding row is gone this far in");
    own(E_OPEN, "motion.open", 1, 0.200, 0, 0, 0, 0, 1, "s: a row swings open");
    own(E_ORBIT_AT, "motion.orbit_at", 1, 0.100, 0, 0, 0, 0, 1, "s: the camera's orbit starts");
    own(E_ORBIT, "motion.orbit", 1, 0.500, 0, 0, 0, 0, 2, "s: the camera's orbit");
    own(E_OPEN_AT, "motion.open_at", 1, 0.200, 0, 0, 0, 0, 1, "s: the new page's rows start to open");
    own(E_TITLE_IN, "motion.title_in", 1, 0.4333, 0, 0, 0, 0, 2, "s: the new title starts to slide in");
    own(E_TITLE, "motion.title", 1, 0.320, 0, 0, 0, 0, 1, "s: the title's slide");
    own(E_EASE_D, "ease.out", 4, 0.2, 0.8, 0.2, 1.0, -0.5, 1.5, "cubic-bezier x1 y1 x2 y2: D's EaseOut (plate, rows)");
    own(E_EASE_ORBIT, "ease.orbit", 4, 0.5, 0.0, 0.2, 1.0, -0.5, 1.5, "cubic-bezier x1 y1 x2 y2: the camera's orbit");
    own(E_EASE_IN, "ease.leave_pow", 1, 2.4, 0, 0, 0, 0.5, 6, "the leaving title's curve: t to this power");
    own(E_SP_DIP, "spring.dip", 1, 0.06, 0, 0, 0, 0, 0.3, "the press: the plate shrinks by this");
    own(E_SP_DIP_AT, "spring.dip_at", 1, 0.25, 0, 0, 0, 0.01, 0.98, "... reached at this share of motion.press");
    own(E_SP_OVER, "spring.over", 1, 0.03, 0, 0, 0, 0, 0.3, "then overshoots by this");
    own(E_SP_OVER_AT, "spring.over_at", 1, 0.6, 0, 0, 0, 0.02, 0.99, "... at this share, then settles to 1");
    own_colour(E_WHITE, "colour.white", MENU_WHITE, "Direction D text #FFFFFF: the title, the Solo rows");
    own_colour(E_DIM, "colour.dim", MENU_DIM, "Direction D dim #BCC2BC: idle main words, descriptions");
    own_colour(E_ACCENT, "colour.accent", MENU_ACCENT, "Direction D accent #3DFF6A: the plate");
    own_colour(E_BLACK, "colour.black", MENU_BLACK, "the hovered word on the plate");
    own(E_HALO, "backing.halo", 1, 0.72, 0, 0, 0, 0, 1, "the words' dark backing (MENU_HALO overrides; 0 none)");
    s_n = E_OWN;
}

static double V(int i) { return s_e[i].v[0]; }
static uint32_t C(int i) { return (uint32_t)s_e[i].v[0]; }

/* the values into MT and menu.c's floats */
static void apply(void)
{
    const double rad = 3.14159265358979323846 / 180.0;
    MT.lean = (float)tan(V(E_LEAN) * rad);
    MT.plate_lean = (float)tan(V(E_PLATE_LEAN) * rad);
    MT.plate_soft = (float)V(E_PLATE_SOFT);
    MT.idle_scale = (float)V(E_IDLE);
    MT.tan_half_hfov = (float)(18.0 / (V(E_LENS) > 1 ? V(E_LENS) : 1));
    MT.fold_deg = (float)V(E_FOLD);
    MT.title_slide = (float)V(E_SLIDE);
    /* the durations a motion divides by stay above zero */
#define DUR(i) (float)(V(i) > 1e-4 ? V(i) : 1e-4)
    MT.t_hover = DUR(E_HOVER), MT.t_press = DUR(E_PRESS), MT.t_enter = (float)V(E_ENTER), MT.t_stagger = (float)V(E_STAGGER);
    MT.t_shut = DUR(E_SHUT), MT.t_gone = (float)V(E_GONE), MT.t_open = DUR(E_OPEN), MT.t_orbit_at = (float)V(E_ORBIT_AT);
    MT.t_orbit = DUR(E_ORBIT), MT.t_open_at = (float)V(E_OPEN_AT), MT.t_title_in = (float)V(E_TITLE_IN), MT.t_title = DUR(E_TITLE);
#undef DUR
    for (int k = 0; k < 4; k++)
        MT.ease_d[k] = (float)s_e[E_EASE_D].v[k], MT.ease_orbit[k] = (float)s_e[E_EASE_ORBIT].v[k];
    MT.ease_in_pow = (float)V(E_EASE_IN);
    double t1 = V(E_SP_DIP_AT), t2 = V(E_SP_OVER_AT);
    if (t2 < t1 + 0.01)
        t2 = t1 + 0.01;
    if (t2 > 0.99)
        t2 = 0.99;
    if (t1 > t2 - 0.01)
        t1 = t2 - 0.01;
    MT.sp_t1 = (float)t1, MT.sp_t2 = (float)t2;
    MT.sp_dip = (float)V(E_SP_DIP);
    MT.sp_low = (float)(1 - V(E_SP_DIP));
    MT.sp_rise = (float)(V(E_SP_DIP) + V(E_SP_OVER));
    MT.sp_len2 = (float)(t2 - t1);
    MT.sp_high = (float)(1 + V(E_SP_OVER));
    MT.sp_fall = (float)V(E_SP_OVER);
    MT.sp_len3 = (float)(1 - t2);
    MT.white = C(E_WHITE), MT.dim = C(E_DIM), MT.accent = C(E_ACCENT), MT.black = C(E_BLACK);
    MT.halo = (float)V(E_HALO);
    for (int i = E_OWN; i < s_n; i++)
        for (int k = 0; k < s_e[i].n; k++)
            s_e[i].f[k] = (float)s_e[i].v[k];
}

uint32_t menu_tune_colour(uint32_t token)
{
    switch (token) {
    case MENU_WHITE: return MT.white;
    case MENU_DIM: return MT.dim;
    case MENU_ACCENT: return MT.accent;
    case MENU_BLACK: return MT.black;
    default: return token;
    }
}

void menu_tune_float(const char *name, float *v, int n, float lo, float hi, const char *help)
{
    if (s_n == 0)
        define_own();
    if (s_n >= MAX_ENTRIES || n < 1 || n > 4)
        return;
    menu_tune_entry *e = &s_e[s_n++];
    memset(e, 0, sizeof *e);
    snprintf(e->name, sizeof e->name, "%s", name);
    e->help = help, e->kind = MENU_TUNE_NUMBER, e->n = n, e->lo = lo, e->hi = hi, e->f = v;
    for (int k = 0; k < n; k++)
        e->def[k] = e->v[k] = (double)v[k];
}

/* ---- the file ---- */
static char s_path[1024];
static char s_status[1200];
static int s_started;
static double s_clock, s_next_poll, s_write_at;
static int s_dirty;
static unsigned s_frames;
static struct { unsigned long long time, size; int there; } s_seen;

static void exe_dir(char *out, size_t size)
{
    out[0] = 0;
#ifdef _WIN32
    DWORD n = GetModuleFileNameA(NULL, out, (DWORD)size);
    if (n == 0 || n >= size)
        return (void)(out[0] = 0);
#else
    ssize_t n = readlink("/proc/self/exe", out, size - 1);
    if (n <= 0)
        return (void)(out[0] = 0);
    out[n] = 0;
#endif
    char *s = strrchr(out, '/'), *b = strrchr(out, '\\');
    if (b > s)
        s = b;
    if (s)
        s[1] = 0;
    else
        out[0] = 0;
}

/* the program's folder, with its separator (the Garage's saved builds beside the program too) */
void menu_tune_exe_dir(char *out, size_t size) { exe_dir(out, size); }

/* the file's write time and size (0 there: no file) */
static void look(unsigned long long *time, unsigned long long *size, int *there)
{
    *time = *size = 0, *there = 0;
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExA(s_path, GetFileExInfoStandard, &a))
        return;
    *time = (unsigned long long)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
    *size = (unsigned long long)a.nFileSizeHigh << 32 | a.nFileSizeLow;
#else
    struct stat st;
    if (stat(s_path, &st) != 0)
        return;
    *time = (unsigned long long)st.st_mtim.tv_sec * 1000000000ull + (unsigned long long)st.st_mtim.tv_nsec;
    *size = (unsigned long long)st.st_size;
#endif
    *there = 1;
}

static menu_tune_entry *find(const char *name)
{
    for (int i = 0; i < s_n; i++)
        if (strcmp(s_e[i].name, name) == 0)
            return &s_e[i];
    return 0;
}

static int parse_colour(const char *t, double *out)
{
    if (*t == '#')
        t++;
    const size_t n = strlen(t);
    char *end;
    const unsigned long v = strtoul(t, &end, 16);
    if (*end || (n != 6 && n != 8))
        return 0;
    *out = (double)(n == 6 ? (uint32_t)v << 8 | 0xFFu : (uint32_t)v);
    return 1;
}

/* every value its default, then the file's lines over them; 0 when there is no file */
static int read_file(void)
{
    for (int i = 0; i < s_n; i++)
        memcpy(s_e[i].v, s_e[i].def, sizeof s_e[i].v), s_e[i].from_file = 0;
    FILE *f = fopen(s_path, "r");
    if (!f)
        return 0;
    char line[512], unknown[96] = "";
    int set = 0, bad = 0, lineno = 0;
    while (fgets(line, sizeof line, f)) {
        lineno++;
        if (lineno == 1 && (unsigned char)line[0] == 0xEF && (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF)
            memmove(line, line + 3, strlen(line + 3) + 1);   /* a UTF-8 mark (an editor's) */
        /* a # at the start or after a space begins a comment, unless a colour's digits follow it ("#3DFF6A") */
        for (char *p = line, *h; (h = strchr(p, '#')); p = h + 1)
            if (h == line || h[-1] == ' ' || h[-1] == '\t') {
                if (h != line && strspn(h + 1, "0123456789abcdefABCDEF") >= 6)
                    continue;
                *h = 0;
                break;
            }
        char *tok[6];
        int nt = 0;
        for (char *s = strtok(line, " \t\r\n"); s && nt < 6; s = strtok(0, " \t\r\n"))
            tok[nt++] = s;
        if (nt == 0)
            continue;
        menu_tune_entry *e = find(tok[0]);
        if (!e) {
            if (!unknown[0])
                snprintf(unknown, sizeof unknown, "%s (line %d)", tok[0], lineno);
            bad++;
            continue;
        }
        if (e->kind == MENU_TUNE_COLOUR) {
            double c;
            if (nt >= 2 && parse_colour(tok[1], &c))
                e->v[0] = c, e->from_file = 1, set++;
            else
                bad++;
            continue;
        }
        int ok = nt - 1 >= e->n;
        double v[4];
        for (int k = 0; ok && k < e->n; k++) {
            char *end;
            /* a float of menu.c's: read as a float (its shortest text gives it back exactly) */
            v[k] = e->f ? (double)strtof(tok[1 + k], &end) : strtod(tok[1 + k], &end);
            ok = *end == 0 && isfinite(v[k]);
        }
        if (!ok) {
            bad++;
            continue;
        }
        memcpy(e->v, v, sizeof(double) * (size_t)e->n);
        e->from_file = 1, set++;
    }
    fclose(f);
    snprintf(s_status, sizeof s_status, "%s: %d set%s%s%s", s_path, set, bad ? ", lines not understood: " : "",
             bad ? (unknown[0] ? unknown : "a value") : "", bad > 1 ? " ..." : "");
    fprintf(stderr, "menu tune: read %s at menu frame %u: %d values set, %d lines not understood%s%s\n", s_path, s_frames, set, bad,
            unknown[0] ? ", first " : "", unknown);
    return 1;
}

/* the shortest text that gives the number back: a float's (menu.c's floats) or a double's */
static void number_text(char *out, size_t size, double v, int is_float)
{
    for (int p = 1; p <= 17; p++) {
        snprintf(out, size, "%.*g", p, v);
        if (is_float ? (double)strtof(out, 0) == v : strtod(out, 0) == v)
            return;
    }
}

static void write_file(void)
{
    FILE *f = fopen(s_path, "w");
    if (!f) {
        snprintf(s_status, sizeof s_status, "%s: cannot be written", s_path);
        fprintf(stderr, "menu tune: %s cannot be written\n", s_path);
        return;
    }
    fprintf(f, "# menu-tune.txt: the start menu's numbers (port/native/menu/README.md, \"Live tuning\").\n"
               "# The program reads this file again whenever it changes; F1 opens the panel, which writes it back.\n"
               "# One \"name value...\" a line; colours #RRGGBB or #RRGGBBAA; times in seconds. A line left out (or this\n"
               "# whole file) gives the default, today's constant.\n");
    char group[48] = "";
    for (int i = 0; i < s_n; i++) {
        const menu_tune_entry *e = &s_e[i];
        const char *dot = strchr(e->name, '.');
        const size_t gl = dot ? (size_t)(dot - e->name) : strlen(e->name);
        if (strlen(group) != gl || strncmp(group, e->name, gl) != 0) {
            snprintf(group, sizeof group, "%.*s", (int)gl, e->name);
            fprintf(f, "\n");
        }
        char line[256];
        int at = snprintf(line, sizeof line, "%s", e->name);
        if (e->kind == MENU_TUNE_COLOUR) {
            const uint32_t c = (uint32_t)e->v[0];
            at += (c & 0xFF) == 0xFF ? snprintf(line + at, sizeof line - (size_t)at, " #%06X", c >> 8)
                                     : snprintf(line + at, sizeof line - (size_t)at, " #%08X", c);
        } else
            for (int k = 0; k < e->n; k++) {
                char num[40];
                number_text(num, sizeof num, e->v[k], e->f != 0);
                at += snprintf(line + at, sizeof line - (size_t)at, " %s", num);
            }
        fprintf(f, "%-36s # %s\n", line, e->help ? e->help : "");
    }
    fclose(f);
    look(&s_seen.time, &s_seen.size, &s_seen.there);   /* our own write: not read again */
    snprintf(s_status, sizeof s_status, "%s: written", s_path);
    fprintf(stderr, "menu tune: wrote %s at menu frame %u\n", s_path, s_frames);
}

static void poll(void)
{
    unsigned long long t, z;
    int there;
    look(&t, &z, &there);
    if (there == s_seen.there && t == s_seen.time && z == s_seen.size)
        return;
    s_seen.time = t, s_seen.size = z, s_seen.there = there;
    if (!read_file()) {
        snprintf(s_status, sizeof s_status, "%s: no file (the defaults)", s_path);
        fprintf(stderr, "menu tune: no %s at menu frame %u: the defaults\n", s_path, s_frames);
    }
    apply();
}

/* ---- the panel ---- */
static const menu_tune_panel_fns *s_panel;
static char s_font[1024];
static int s_open, s_font_state;   /* 0 not tried, 1 uploaded, -1 failed */
static int s_wants_keys;
static menu_tune_input s_in;
static menu_tune_draw_list s_list;

void menu_tune_set_panel(const menu_tune_panel_fns *fns)
{
    s_panel = fns;
    const char *o = getenv("MENU_TUNE_PANEL");          /* tests: the panel open from the start */
    if (fns && o && o[0] == '1' && !s_open)
        menu_tune_toggle();
}
int menu_tune_open(void) { return s_open; }
int menu_tune_wants_keys(void) { return s_open && s_wants_keys; }
int menu_tune_toggle(void)
{
    s_open = s_panel ? !s_open : 0;
    s_wants_keys = 0;
    memset(&s_list, 0, sizeof s_list);
    fprintf(stderr, "menu tune: the panel %s at menu frame %u\n", s_open ? "opened" : s_panel ? "closed" : "is not in this build",
            s_frames);
    return s_open;
}
void menu_tune_display(int w, int h)
{
    if (w > 0 && h > 0)
        s_in.display_w = w, s_in.display_h = h;
}
void menu_tune_mouse(float x, float y) { s_in.mouse_x = x, s_in.mouse_y = y; }
void menu_tune_button(int b, int down)
{
    if (b >= 0 && b < 3)
        s_in.buttons[b] = down, s_in.presses[b] += down != 0;
}
void menu_tune_wheel(float notches) { s_in.wheel += notches; }
void menu_tune_key(int key, int down)
{
    if (key > 0 && key < MENU_TUNE_KEYS)
        s_in.keys[key] = down, s_in.key_presses[key] += down != 0;
}
void menu_tune_char(unsigned int c)
{
    if (s_in.char_count < 16)
        s_in.chars[s_in.char_count++] = c;
}

void menu_tune_start(const char *font_dir)
{
    if (s_n == 0)
        define_own();
    const char *p = getenv("MENU_TUNE");
    if (p && p[0])
        snprintf(s_path, sizeof s_path, "%s", p);
    else {
        char d[1024];
        exe_dir(d, sizeof d);
        snprintf(s_path, sizeof s_path, "%smenu-tune.txt", d);
    }
    snprintf(s_font, sizeof s_font, "%s/SairaSemiCondensed-SemiBold.ttf", font_dir ? font_dir : ".");
    s_seen.there = -1;
    s_started = 1;
    poll();
    const char *w = getenv("MENU_TUNE_WRITE");          /* tests: every value as it is now into that file (not watched) */
    if (w && w[0]) {
        char keep[sizeof s_path];
        memcpy(keep, s_path, sizeof keep);
        snprintf(s_path, sizeof s_path, "%s", w);
        write_file();
        memcpy(s_path, keep, sizeof keep);
        look(&s_seen.time, &s_seen.size, &s_seen.there);
    }
    if (s_in.display_w <= 0)
        s_in.display_w = 1920, s_in.display_h = 1080;   /* no window (tests): a 1080p screen's */
}

static void reset_all(void)
{
    for (int i = 0; i < s_n; i++)
        memcpy(s_e[i].v, s_e[i].def, sizeof s_e[i].v);
    apply();
}

void menu_tune_frame(double seconds)
{
    if (!s_started)
        return;
    s_frames++;
    s_clock += seconds > 0 ? seconds : 0;
    if (s_clock >= s_next_poll) {
        s_next_poll = s_clock + 0.25;
        poll();
    }
    if (s_open && s_panel) {
        if (s_font_state == 0) {
            menu_tune_font_call fc = {s_font, (float)(s_in.display_h / 54 < 14 ? 14 : s_in.display_h / 54 > 40 ? 40 : s_in.display_h / 54), 0, 0, 0};
            s_panel->font(&fc);
            s_font_state = fc.alpha && menu_gx_panel_font(fc.alpha, fc.w, fc.h) == 0 ? 1 : -1;
            fprintf(stderr, "menu tune: the panel's font %dx%d %s\n", fc.w, fc.h, s_font_state > 0 ? "in the game's memory" : "failed: no panel");
        }
        if (s_font_state > 0) {
            s_in.seconds = seconds > 1e-4 ? seconds : 1e-4;
            menu_tune_frame_call c;
            memset(&c, 0, sizeof c);
            c.in = &s_in, c.entries = s_e, c.count = s_n, c.status = s_status;
            s_panel->frame(&c);
            s_list = c.out;
            s_wants_keys = c.wants_keys;
            if (c.changed) {
                apply();
                s_dirty = 1, s_write_at = s_clock + 0.3;
            }
            if (c.ask == 1) {
                reset_all();
                s_dirty = 1, s_write_at = s_clock;
            } else if (c.ask == 2)
                s_dirty = 1, s_write_at = s_clock;
        }
    }
    s_in.wheel = 0, s_in.char_count = 0;
    memset(s_in.presses, 0, sizeof s_in.presses), memset(s_in.key_presses, 0, sizeof s_in.key_presses);
    if (s_dirty && s_clock >= s_write_at) {
        s_dirty = 0;
        write_file();
    }
}

void menu_tune_draw(void)
{
    if (s_open && s_font_state > 0 && s_list.idx_count > 0)
        menu_gx_panel(&s_list);
}
