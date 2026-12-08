/* app_install.c: the kind of copy, Velopack's hooks and the file types (app_install.h says the design).
 *
 * The store is one interface with two bodies, chosen by its kind (a switch, not function pointers: the registry's body
 * exists only on Windows, and a Windows-only function stored in a program's pointer would be called with the wrong
 * convention, handbook/app.md "ABI rules"). Tests use the table (install-types-test.c, and PICONET_TEST_CLASSES's
 * file for a hook run): no test writes the PC's registry.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#include <shlobj.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

#include "app_report.h"
#include "app_install.h"
#include "app_version.h"

#if defined(_WIN32)
#define SEP '\\'
#else
#define SEP '/'
#endif

/* ---- small helpers ---- */
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if (lower((unsigned char)*a) != lower((unsigned char)*b))
            return 0;
    return *a == *b;
}
int app_same_program(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        const int x = *a == '/' ? '\\' : lower((unsigned char)*a), y = *b == '/' ? '\\' : lower((unsigned char)*b);
        if (x != y)
            return 0;
    }
    return *a == *b;
}
static int file_there(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    fclose(f);
    return 1;
}
/* the folder part of path (no separator at its end) into out; "" none */
static void folder_of(const char *path, char *out, size_t n)
{
    const char *s = strrchr(path, '\\'), *t = strrchr(path, '/');
    if (t > s)
        s = t;
    const size_t k = s ? (size_t)(s - path) : 0;
    snprintf(out, n, "%.*s", (int)(k < n ? k : n - 1), path);
}
static const char *name_of(const char *path)
{
    const char *s = strrchr(path, '\\'), *t = strrchr(path, '/');
    if (t > s)
        s = t;
    return s ? s + 1 : path;
}
static int join(char *out, size_t n, const char *folder, const char *name)
{
    const int k = snprintf(out, n, "%s%c%s", folder, SEP, name);
    return k > 0 && (size_t)k < n ? 0 : -1;
}
/* the text of <tag>...</tag> in an XML text (sq.version's members have no attributes and no nesting) */
static void xml_member(const char *text, const char *tag, char *out, size_t n)
{
    char open[64], close[64];
    out[0] = 0;
    snprintf(open, sizeof open, "<%s>", tag), snprintf(close, sizeof close, "</%s>", tag);
    const char *a = strstr(text, open);
    if (!a)
        return;
    a += strlen(open);
    const char *b = strstr(a, close);
    if (!b)
        return;
    const size_t k = (size_t)(b - a);
    snprintf(out, n, "%.*s", (int)(k < n ? k : n - 1), a);
}

/* ---- the kind of copy (Install.cs, Velopack's WindowsVelopackLocator and its Linux locator) ---- */
const char *app_install_kind_name(app_install_kind k)
{
    return k == APP_INSTALL_INSTALLED  ? "installed"
           : k == APP_INSTALL_PORTABLE ? "portable"
           : k == APP_INSTALL_APPIMAGE ? "AppImage"
                                       : "dev";
}
const char *app_install_launch(const app_install *in)
{
    return in->kind == APP_INSTALL_APPIMAGE && in->root[0] ? in->root : in->program;
}

/* the package's sq.version (Velopack's manifest) into out: 1 when it has an id and a version (else Velopack's locator
 * refuses it: not Velopack's) */
static int read_manifest(const char *path, app_install *out)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    char text[16384];
    const size_t k = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[k] = 0;
    xml_member(text, "id", out->id, sizeof out->id);
    xml_member(text, "version", out->version, sizeof out->version);
    xml_member(text, "channel", out->channel, sizeof out->channel);
    xml_member(text, "mainExe", out->main_exe, sizeof out->main_exe);
    if (out->id[0] && out->version[0])
        return 1;
    out->id[0] = out->version[0] = out->channel[0] = out->main_exe[0] = 0;
    return 0;
}
#if !defined(_WIN32)
static int same_folder(const char *a, const char *b)
{
    size_t m = strlen(a), n = strlen(b);
    while (m > 1 && a[m - 1] == '/')
        m--;
    while (n > 1 && b[n - 1] == '/')
        n--;
    return m == n && !strncmp(a, b, m);
}
static int ends_with_ci(const char *s, const char *end)
{
    const size_t m = strlen(s), n = strlen(end);
    return m >= n && ieq(s + m - n, end);
}
#endif

int app_install_of(const char *program, app_install *out)
{
    memset(out, 0, sizeof *out);
    snprintf(out->program, sizeof out->program, "%s", program);
#if defined(_WIN32)
    for (char *p = out->program; *p; p++)
        if (*p == '/')
            *p = '\\';
#endif
    if (!file_there(out->program))
        return -1;
    char dir[1024], root[1024], path[1100];
    folder_of(out->program, dir, sizeof dir);
    folder_of(dir, root, sizeof root);
    if (ieq(name_of(dir), "current") && root[0] && join(path, sizeof path, root, "Update.exe") == 0 && file_there(path) &&
        join(path, sizeof path, dir, "sq.version") == 0 && read_manifest(path, out)) {
        out->velopack = 1;
        snprintf(out->root, sizeof out->root, "%s", root);
        snprintf(out->current, sizeof out->current, "%s", dir);
        join(out->update_exe, sizeof out->update_exe, root, "Update.exe");
        join(out->packages, sizeof out->packages, root, "packages");
        join(out->manifest, sizeof out->manifest, dir, "sq.version");
        out->kind = join(path, sizeof path, root, ".portable") == 0 && file_there(path) ? APP_INSTALL_PORTABLE : APP_INSTALL_INSTALLED;
        return 0;
    }
#if !defined(_WIN32)
    /* Velopack's AppImage, as its Linux locator reads one: the program in APPDIR/usr/bin (the runtime's mount), UpdateNix
     * and sq.version beside it, APPIMAGE the AppImage file (what UpdateNix replaces), the packages in
     * /var/tmp/velopack/ID/packages. Only the AppImage the runtime names: an AppDir run without it (extracted) is dev */
    {
        const char *appdir = getenv("APPDIR"), *appimage = getenv("APPIMAGE");
        char bin[1100];
        struct stat st;
        if (appdir && appdir[0] && appimage && appimage[0] == '/' && stat(appimage, &st) == 0 && S_ISREG(st.st_mode) &&
            join(bin, sizeof bin, appdir, "usr/bin") == 0 && same_folder(bin, dir) && join(path, sizeof path, dir, "UpdateNix") == 0 &&
            file_there(path) && join(path, sizeof path, dir, "sq.version") == 0 && read_manifest(path, out)) {
            out->kind = APP_INSTALL_APPIMAGE, out->velopack = 1;
            snprintf(out->root, sizeof out->root, "%s", appimage);
            snprintf(out->current, sizeof out->current, "%s", dir);
            join(out->update_exe, sizeof out->update_exe, dir, "UpdateNix");
            join(out->manifest, sizeof out->manifest, dir, "sq.version");
            snprintf(out->packages, sizeof out->packages, "/var/tmp/velopack/%s/packages", out->id);
            return 0;
        }
    }
    /* another copy's AppImage file (the program a .desktop file names): an AppImage copy */
    if (ends_with_ci(out->program, ".AppImage")) {
        out->kind = APP_INSTALL_APPIMAGE;
        snprintf(out->root, sizeof out->root, "%s", out->program);
        return 0;
    }
#endif
    if (join(path, sizeof path, dir, "portable.txt") == 0 && file_there(path))   /* (app_paths.h's portable copy) */
        out->kind = APP_INSTALL_PORTABLE;
    return 0;
}

static int program_file(char *out, size_t n)
{
#if defined(_WIN32)
    const DWORD k = GetModuleFileNameA(NULL, out, (DWORD)n);   /* (UTF-8: the manifest's code page) */
    return k > 0 && k < n ? 0 : -1;
#else
    const ssize_t k = readlink("/proc/self/exe", out, n - 1);
    if (k <= 0)
        return -1;
    out[k] = 0;
    return 0;
#endif
}

const app_install *app_install_this(void)
{
    static app_install s_this;
    static int s_made;
    if (!s_made) {
        char p[1024];
        s_made = 1;
        if (program_file(p, sizeof p) != 0 || app_install_of(p, &s_this) != 0) {
            memset(&s_this, 0, sizeof s_this);
            snprintf(s_this.program, sizeof s_this.program, "%s", p);
            app_report("layout", "dev", "no Velopack layout around %s (a build or a test copy: never updated)", p);
        } else if (s_this.velopack)
            app_report("layout", app_install_kind_name(s_this.kind), "Velopack's layout: %s, package %s %s on channel %s",
                       s_this.root, s_this.id[0] ? s_this.id : "(no id)", s_this.version[0] ? s_this.version : "(no version)",
                       s_this.channel[0] ? s_this.channel : "(none)");
        else
            app_report("layout", app_install_kind_name(s_this.kind), "no Velopack layout around %s", s_this.program);
    }
    return &s_this;
}

/* ---- the store ---- */
enum { STORE_REGISTRY = 1, STORE_TABLE = 2, STORE_XDG = 3, TABLE_MOST = 64, VALUE_MOST = 4096 };
enum { FORM_REGISTRY = 0, FORM_XDG = 1 };
typedef struct { char key[256], name[128], value[VALUE_MOST]; } class_value;
struct app_classes {
    int kind;
    int form;         /* the values' form: FORM_REGISTRY or FORM_XDG (app_install.h) */
    int failed;
    int n;
    class_value v[TABLE_MOST];
    /* the XDG body's */
    char data[1024], config[1024];   /* the player's XDG data and config folders */
    char icon[1100];                 /* the program's icon (copied with the .desktop file; "" none) */
    int wait;                        /* the desktop's databases waited for at the free */
    int changed;                     /* something written or removed: the databases updated at the free */
};

static app_classes *table_of(int form)
{
    app_classes *t = (app_classes *)calloc(1, sizeof *t);
    if (t)
        t->kind = STORE_TABLE, t->form = form;
    return t;
}
app_classes *app_classes_table(void) { return table_of(FORM_REGISTRY); }
app_classes *app_classes_table_xdg(void) { return table_of(FORM_XDG); }
int app_classes_is_xdg(app_classes *s) { return s->form == FORM_XDG; }
const char *app_classes_where(app_classes *s) { return s->kind == STORE_XDG ? s->data : ""; }
int app_classes_failed(app_classes *s) { return s->failed; }
int app_classes_count(app_classes *s) { return s->kind == STORE_TABLE ? s->n : 0; }

/* (the file's line form: key TAB name TAB value; an XDG table's values are whole files, their line ends written \n) */
int app_classes_load(app_classes *t, const char *file)
{
    t->n = 0;
    FILE *f = fopen(file, "rb");
    if (!f)
        return 0;   /* (none yet: empty) */
    static char line[VALUE_MOST + 512];
    while (fgets(line, sizeof line, f) && t->n < TABLE_MOST) {
        line[strcspn(line, "\r\n")] = 0;
        char *a = strchr(line, '\t'), *b = a ? strchr(a + 1, '\t') : NULL;
        if (!b)
            continue;
        *a = *b = 0;
        class_value *v = &t->v[t->n++];
        snprintf(v->key, sizeof v->key, "%s", line), snprintf(v->name, sizeof v->name, "%s", a + 1);
        if (t->form == FORM_XDG) {
            size_t k = 0;
            for (const char *c = b + 1; *c && k + 1 < sizeof v->value; c++)
                v->value[k++] = c[0] == '\\' && c[1] == 'n' ? (c++, '\n') : *c;
            v->value[k] = 0;
        } else
            snprintf(v->value, sizeof v->value, "%s", b + 1);
    }
    fclose(f);
    return 0;
}
int app_classes_save(app_classes *t, const char *file)
{
    FILE *f = fopen(file, "wb");
    if (!f)
        return -1;
    for (int i = 0; i < t->n; i++) {
        fprintf(f, "%s\t%s\t", t->v[i].key, t->v[i].name);
        for (const char *c = t->v[i].value; *c; c++)
            if (*c == '\n' && t->form == FORM_XDG)
                fputs("\\n", f);
            else
                fputc(*c, f);
        fputc('\n', f);
    }
    return fclose(f) == 0 ? 0 : -1;
}

static int table_find(app_classes *t, const char *key, const char *name)
{
    for (int i = 0; i < t->n; i++)
        if (t->form == FORM_XDG ? !strcmp(t->v[i].key, key) && !strcmp(t->v[i].name, name)   /* (files: case counts) */
                                : ieq(t->v[i].key, key) && ieq(t->v[i].name, name))
            return i;
    return -1;
}
static void table_drop(app_classes *t, int i)
{
    memmove(&t->v[i], &t->v[i + 1], (size_t)(t->n - i - 1) * sizeof t->v[0]);
    t->n--;
}
/* key, or a key under it (the registry's keys are case-blind) */
static int under(const char *k, const char *key)
{
    const size_t n = strlen(key);
    if (strlen(k) < n)
        return 0;
    for (size_t i = 0; i < n; i++)
        if (lower((unsigned char)k[i]) != lower((unsigned char)key[i]))
            return 0;
    return k[n] == 0 || k[n] == '\\';
}

#if defined(_WIN32)
static app_classes s_registry = {STORE_REGISTRY, FORM_REGISTRY};
app_classes *app_classes_registry(void) { return &s_registry; }

static int wide(const char *utf8, wchar_t *out, int n) { return MultiByteToWideChar(CP_UTF8, 0, utf8, -1, out, n) > 0 ? 0 : -1; }
static int class_key(const char *key, wchar_t *out, int n)
{
    char k[400];
    snprintf(k, sizeof k, "Software\\Classes\\%s", key);
    return wide(k, out, n);
}
static int reg_read(const char *key, const char *name, char *out, size_t n)
{
    wchar_t k[400], v[160], text[1100];
    DWORD size = sizeof text;
    if (class_key(key, k, 400) || wide(name, v, 160) ||
        RegGetValueW(HKEY_CURRENT_USER, k, v, RRF_RT_REG_SZ, NULL, text, &size) != ERROR_SUCCESS)
        return 0;
    return WideCharToMultiByte(CP_UTF8, 0, text, -1, out, (int)n, NULL, NULL) > 0;
}
static int reg_write(const char *key, const char *name, const char *value)
{
    wchar_t k[400], v[160], text[1100];
    HKEY h;
    if (class_key(key, k, 400) || wide(name, v, 160) || wide(value, text, 1100) ||
        RegCreateKeyExW(HKEY_CURRENT_USER, k, 0, NULL, 0, KEY_SET_VALUE, NULL, &h, NULL) != ERROR_SUCCESS)
        return -1;
    const LONG r = RegSetValueExW(h, v, 0, REG_SZ, (const BYTE *)text, (DWORD)((wcslen(text) + 1) * sizeof(wchar_t)));
    RegCloseKey(h);
    return r == ERROR_SUCCESS ? 0 : -1;
}
static int reg_delete_value(const char *key, const char *name)
{
    wchar_t k[400], v[160];
    if (class_key(key, k, 400) || wide(name, v, 160))
        return -1;
    const LONG r = RegDeleteKeyValueW(HKEY_CURRENT_USER, k, v);
    return r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND ? 0 : -1;
}
static int reg_delete_tree(const char *key)
{
    wchar_t k[400];
    if (class_key(key, k, 400))
        return -1;
    LONG r = RegDeleteTreeW(HKEY_CURRENT_USER, k);
    if (r == ERROR_SUCCESS)
        r = RegDeleteKeyW(HKEY_CURRENT_USER, k);
    return r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND ? 0 : -1;
}
static int reg_delete_if_empty(const char *key)
{
    wchar_t k[400];
    HKEY h;
    DWORD keys = 1, values = 1;
    if (class_key(key, k, 400) || RegOpenKeyExW(HKEY_CURRENT_USER, k, 0, KEY_QUERY_VALUE, &h) != ERROR_SUCCESS)
        return 0;
    RegQueryInfoKeyW(h, NULL, NULL, NULL, &keys, NULL, NULL, &values, NULL, NULL, NULL, NULL);
    RegCloseKey(h);
    if (keys || values)
        return 0;
    const LONG r = RegDeleteKeyW(HKEY_CURRENT_USER, k);
    return r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND ? 0 : -1;
}
#else
app_classes *app_classes_registry(void) { return NULL; }
#endif

/* ---- the XDG body (Linux): the player's own desktop files ---- */
#if !defined(_WIN32)
/* key's file: "data/REST" in the data folder, "config/REST" in the config folder; -1 another key (or one going up) */
static int xdg_file(app_classes *s, const char *key, char *out, size_t n)
{
    const char *root = !strncmp(key, "data/", 5) ? s->data : !strncmp(key, "config/", 7) ? s->config : NULL;
    if (!root || strstr(key, ".."))
        return -1;
    const int k = snprintf(out, n, "%s/%s", root, strchr(key, '/') + 1);
    return k > 0 && (size_t)k < n ? 0 : -1;
}
static int read_text(const char *path, char *out, size_t n)
{
    out[0] = 0;
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    const size_t k = fread(out, 1, n - 1, f);
    fclose(f);
    out[k] = 0;
    return 1;
}
/* the folders above path made (mode 0755, as the desktop makes its own) */
static void make_parents(const char *path)
{
    char p[1100];
    snprintf(p, sizeof p, "%s", path);
    for (char *c = p + 1; *c; c++)
        if (*c == '/') {
            *c = 0;
            mkdir(p, 0755);
            *c = '/';
        }
}
/* text written whole: to a new file beside it, then renamed over (a reader never sees half of it) */
static int write_text(const char *path, const char *text, size_t len)
{
    char tmp[1200];
    make_parents(path);
    snprintf(tmp, sizeof tmp, "%s.%d.new", path, (int)getpid());
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return -1;
    const int ok = fwrite(text, 1, len, f) == len;
    if (fclose(f) != 0 || !ok || rename(tmp, path) != 0) {
        remove(tmp);
        return -1;
    }
    return 0;
}
/* an ini value's name "[Section]key" into its parts */
static int ini_name(const char *name, char *section, size_t sn, char *key, size_t kn)
{
    const char *e = name[0] == '[' ? strchr(name, ']') : NULL;
    if (!e || !e[1])
        return -1;
    snprintf(section, sn, "%.*s", (int)(e - name - 1), name + 1);
    snprintf(key, kn, "%s", e + 1);
    return 0;
}
static size_t put_bytes(char *out, size_t n, size_t o, const char *p, size_t len)
{
    if (o + len < n)
        memcpy(out + o, p, len), o += len;
    return o;
}
/* the file's text with key's line in section set to value (NULL: removed); the rest as it was. 1 changed */
static int ini_edit(const char *text, const char *section, const char *key, const char *value, char *out, size_t n)
{
    size_t o = 0;
    int in = 0, seen = 0, done = 0, changed = 0;
    const size_t klen = strlen(key);
#define PUT(p, len) (o = put_bytes(out, n, o, (p), (len)))
    char line[1200];
    for (const char *c = text; *c;) {
        const char *e = strchr(c, '\n');
        const size_t len = e ? (size_t)(e - c) : strlen(c);
        snprintf(line, sizeof line, "%.*s", (int)(len < sizeof line ? len : sizeof line - 1), c);
        const int header = line[0] == '[';
        if (header && in && !done && value) {   /* (the section ends: the key goes at its end) */
            PUT(key, klen), PUT("=", 1), PUT(value, strlen(value)), PUT("\n", 1);
            done = changed = 1;
        }
        if (header) {
            const char *b = strchr(line, ']');
            in = b && (size_t)(b - line - 1) == strlen(section) && !strncmp(line + 1, section, strlen(section));
            seen |= in;
        }
        if (!header && in && !strncmp(line, key, klen) && line[klen] == '=') {
            if (value && !done) {
                if (strcmp(line + klen + 1, value))
                    changed = 1;
                PUT(key, klen), PUT("=", 1), PUT(value, strlen(value)), PUT("\n", 1);
                done = 1;
            } else
                changed = 1;   /* (removed; or a second line of the key) */
        } else {
            PUT(c, len), PUT("\n", 1);
        }
        c = e ? e + 1 : c + len;
    }
    if (value && !done) {
        if (!seen) {
            if (o && out[o - 1] != '\n')
                PUT("\n", 1);
            PUT("[", 1), PUT(section, strlen(section)), PUT("]\n", 2);
        }
        PUT(key, klen), PUT("=", 1), PUT(value, strlen(value)), PUT("\n", 1);
        changed = 1;
    }
#undef PUT
    out[o < n ? o : n - 1] = 0;
    return changed;
}
static int ini_read(const char *text, const char *section, const char *key, char *out, size_t n)
{
    int in = 0;
    const size_t klen = strlen(key);
    out[0] = 0;
    for (const char *c = text; *c;) {
        const char *e = strchr(c, '\n');
        const size_t len = e ? (size_t)(e - c) : strlen(c);
        if (c[0] == '[') {
            const char *b = memchr(c, ']', len);
            in = b && (size_t)(b - c - 1) == strlen(section) && !strncmp(c + 1, section, strlen(section));
        } else if (in && len > klen && !strncmp(c, key, klen) && c[klen] == '=') {
            snprintf(out, n, "%.*s", (int)(len - klen - 1), c + klen + 1);
            return 1;
        }
        c = e ? e + 1 : c + len;
    }
    return 0;
}
static const char DESKTOP_KEY[] = "data/applications/piconet.desktop";
static const char ICON_FILE[] = "icons/hicolor/256x256/apps/piconet.png";
static int copy_file(const char *from, const char *to)
{
    FILE *f = fopen(from, "rb");
    if (!f)
        return -1;
    static char buf[1 << 20];
    const size_t k = fread(buf, 1, sizeof buf, f);
    fclose(f);
    FILE *g = fopen(to, "rb");   /* (the same bytes there: nothing written) */
    if (g) {
        static char have[1 << 20];
        const size_t h = fread(have, 1, sizeof have, g);
        fclose(g);
        if (h == k && !memcmp(have, buf, k))
            return 0;
    }
    return write_text(to, buf, k);
}
static int xdg_read(app_classes *s, const char *key, const char *name, char *out, size_t n)
{
    char path[1100], section[128], k[256];
    static char text[1 << 16];
    out[0] = 0;
    if (xdg_file(s, key, path, sizeof path) != 0 || !read_text(path, text, sizeof text))
        return 0;
    if (!name[0]) {
        snprintf(out, n, "%s", text);
        return 1;
    }
    return ini_name(name, section, sizeof section, k, sizeof k) == 0 && ini_read(text, section, k, out, n);
}
static int xdg_write(app_classes *s, const char *key, const char *name, const char *value)
{
    char path[1100], section[128], k[256];
    static char text[1 << 16], out[1 << 16];
    if (xdg_file(s, key, path, sizeof path) != 0)
        return -1;
    s->changed = 1;
    if (!name[0]) {
        if (write_text(path, value, strlen(value)) != 0)
            return -1;
        if (!strcmp(key, DESKTOP_KEY) && s->icon[0]) {   /* (the .desktop's Icon=piconet: the program's own picture) */
            char icon[1100];
            snprintf(icon, sizeof icon, "%s/%s", s->data, ICON_FILE);
            make_parents(icon);
            if (copy_file(s->icon, icon) != 0)
                return -1;
        }
        return 0;
    }
    if (ini_name(name, section, sizeof section, k, sizeof k) != 0)
        return -1;
    read_text(path, text, sizeof text);
    if (!ini_edit(text, section, k, value, out, sizeof out))
        return 0;
    return write_text(path, out, strlen(out));
}
static int xdg_delete(app_classes *s, const char *key, const char *name)
{
    char path[1100], section[128], k[256];
    static char text[1 << 16], out[1 << 16];
    if (xdg_file(s, key, path, sizeof path) != 0)
        return -1;
    if (!name[0]) {
        if (remove(path) == 0)
            s->changed = 1;
        else if (errno != ENOENT)
            return -1;
        if (!strcmp(key, DESKTOP_KEY)) {
            char icon[1100];
            snprintf(icon, sizeof icon, "%s/%s", s->data, ICON_FILE);
            remove(icon);   /* (ours: written with the .desktop file) */
        }
        return 0;
    }
    if (ini_name(name, section, sizeof section, k, sizeof k) != 0)
        return -1;
    if (!read_text(path, text, sizeof text) || !ini_edit(text, section, k, NULL, out, sizeof out))
        return 0;
    s->changed = 1;
    return write_text(path, out, strlen(out));
}

/* a program on PATH (never installed by us): its full path, 0 none */
static int on_path(const char *name, char *out, size_t n)
{
    const char *p = getenv("PATH");
    for (const char *c = p ? p : "/usr/bin:/bin"; *c;) {
        const char *e = strchr(c, ':');
        const size_t len = e ? (size_t)(e - c) : strlen(c);
        if (len && snprintf(out, n, "%.*s/%s", (int)len, c, name) > 0 && access(out, X_OK) == 0)
            return 1;
        c = e ? e + 1 : c + len;
    }
    return 0;
}
/* the desktop's databases of the player's own folder (what xdg-mime install and desktop-file-install run): the MIME
 * types' globs from mime/packages, the .desktop files' MIME types (mimeinfo.cache). Their output to /dev/null */
static void run_tool(const char *tool, const char *folder)
{
    char exe[1100];
    if (!on_path(tool, exe, sizeof exe))
        return;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    char *argv[] = {exe, (char *)folder, NULL};
    pid_t pid;
    if (posix_spawn(&pid, exe, &fa, NULL, argv, environ) == 0)
        while (waitpid(pid, NULL, 0) < 0 && errno == EINTR)
            ;
    posix_spawn_file_actions_destroy(&fa);
}
typedef struct { char mime[1100], apps[1100]; } xdg_folders;
static void *databases(void *arg)
{
    xdg_folders *f = (xdg_folders *)arg;
    run_tool("update-mime-database", f->mime);
    run_tool("update-desktop-database", f->apps);
    free(f);
    return NULL;
}
app_classes *app_classes_xdg(const char *icon_png, int wait)
{
    app_classes *s = (app_classes *)calloc(1, sizeof *s);
    if (!s)
        return NULL;
    s->kind = STORE_XDG, s->form = FORM_XDG, s->wait = wait;
    const char *local = getenv("PICONET_LOCALAPPDATA"), *docs = getenv("PICONET_DOCUMENTS");
    const char *home = getenv("HOME"), *xd = getenv("XDG_DATA_HOME"), *xc = getenv("XDG_CONFIG_HOME");
    if (local && local[0] && docs && docs[0]) {   /* (a test's profile, as app_paths.c makes one: never the player's) */
        snprintf(s->data, sizeof s->data, "%s/data", local);
        snprintf(s->config, sizeof s->config, "%s/config", local);
    } else {
        if (xd && xd[0] == '/')
            snprintf(s->data, sizeof s->data, "%s", xd);
        else if (home && home[0])
            snprintf(s->data, sizeof s->data, "%s/.local/share", home);
        if (xc && xc[0] == '/')
            snprintf(s->config, sizeof s->config, "%s", xc);
        else if (home && home[0])
            snprintf(s->config, sizeof s->config, "%s/.config", home);
    }
    if (!s->data[0] || !s->config[0]) {
        free(s);
        return NULL;
    }
    if (icon_png && file_there(icon_png))
        snprintf(s->icon, sizeof s->icon, "%s", icon_png);
    return s;
}
#else
app_classes *app_classes_xdg(const char *icon_png, int wait)
{
    (void)icon_png, (void)wait;
    return NULL;
}
#endif

void app_classes_free(app_classes *s)
{
    if (!s || s->kind == STORE_REGISTRY)
        return;
#if !defined(_WIN32)
    if (s->kind == STORE_XDG && s->changed) {
        xdg_folders *f = (xdg_folders *)calloc(1, sizeof *f);
        if (f) {
            snprintf(f->mime, sizeof f->mime, "%s/mime", s->data);
            snprintf(f->apps, sizeof f->apps, "%s/applications", s->data);
            pthread_t t;
            if (s->wait || pthread_create(&t, NULL, databases, f) != 0)
                databases(f);
            else
                pthread_detach(t);
        }
    }
#endif
    free(s);
}

int app_classes_read(app_classes *s, const char *key, const char *name, char *out, size_t n)
{
    out[0] = 0;
#if defined(_WIN32)
    if (s->kind == STORE_REGISTRY)
        return reg_read(key, name, out, n);
#else
    if (s->kind == STORE_XDG)
        return xdg_read(s, key, name, out, n);
#endif
    const int i = table_find(s, key, name);
    if (i < 0)
        return 0;
    snprintf(out, n, "%s", s->v[i].value);
    return 1;
}
static void store_write(app_classes *s, const char *key, const char *name, const char *value)
{
#if defined(_WIN32)
    if (s->kind == STORE_REGISTRY) {
        s->failed |= reg_write(key, name, value) != 0;
        return;
    }
#else
    if (s->kind == STORE_XDG) {
        s->failed |= xdg_write(s, key, name, value) != 0;
        return;
    }
#endif
    int i = table_find(s, key, name);
    if (i < 0) {
        if (s->n >= TABLE_MOST) {
            s->failed = 1;
            return;
        }
        i = s->n++;
        snprintf(s->v[i].key, sizeof s->v[i].key, "%s", key), snprintf(s->v[i].name, sizeof s->v[i].name, "%s", name);
    }
    snprintf(s->v[i].value, sizeof s->v[i].value, "%s", value);
}
static void store_delete_value(app_classes *s, const char *key, const char *name)
{
#if defined(_WIN32)
    if (s->kind == STORE_REGISTRY) {
        s->failed |= reg_delete_value(key, name) != 0;
        return;
    }
#else
    if (s->kind == STORE_XDG) {
        s->failed |= xdg_delete(s, key, name) != 0;
        return;
    }
#endif
    const int i = table_find(s, key, name);
    if (i >= 0)
        table_drop(s, i);
}
static void store_delete_tree(app_classes *s, const char *key)
{
#if defined(_WIN32)
    if (s->kind == STORE_REGISTRY) {
        s->failed |= reg_delete_tree(key) != 0;
        return;
    }
#endif
    if (s->kind == STORE_XDG)
        return;   /* (the registry's form only) */
    for (int i = s->n - 1; i >= 0; i--)
        if (under(s->v[i].key, key))
            table_drop(s, i);
}
static void store_delete_if_empty(app_classes *s, const char *key)
{
#if defined(_WIN32)
    if (s->kind == STORE_REGISTRY) {
        s->failed |= reg_delete_if_empty(key) != 0;
        return;
    }
#endif
    (void)s, (void)key;   /* (a table's keys are only the values': an empty one is not there) */
}

/* ---- the file types (ReplayFileType.cs) ---- */
const app_file_type app_file_types[APP_TYPES] = {
    {".fzrp", "Piconet.Replay", "replay", "application/x-piconet-replay"},   /* the launcher's own (Branding.ReplayTypeName "Piconet replay") */
    {".fzmode", "Piconet.Mode", "game mode", "application/x-piconet-mode"},
};

typedef struct { char key[256], name[128], value[VALUE_MOST]; } type_value;
/* the five values of t's registration for program (ReplayFileType.Values) */
static void values_of(const app_file_type *t, const char *program, type_value v[5])
{
    snprintf(v[0].key, sizeof v[0].key, "%s", t->ext), v[0].name[0] = 0, snprintf(v[0].value, sizeof v[0].value, "%s", t->prog_id);
    snprintf(v[1].key, sizeof v[1].key, "%s\\OpenWithProgids", t->ext), snprintf(v[1].name, sizeof v[1].name, "%s", t->prog_id);
    v[1].value[0] = 0;
    snprintf(v[2].key, sizeof v[2].key, "%s", t->prog_id), v[2].name[0] = 0;
    snprintf(v[2].value, sizeof v[2].value, "%s %s", APP_NAME, t->what);
    snprintf(v[3].key, sizeof v[3].key, "%s\\DefaultIcon", t->prog_id), v[3].name[0] = 0;
    snprintf(v[3].value, sizeof v[3].value, "\"%s\",0", program);
    snprintf(v[4].key, sizeof v[4].key, "%s\\shell\\open\\command", t->prog_id), v[4].name[0] = 0;
    snprintf(v[4].value, sizeof v[4].value, "\"%s\" \"%%1\"", program);
}

/* ---- the XDG form: one registration for both types (a .desktop file, a MIME package, the defaults) ---- */
enum { XDG_VALUES = 2 + APP_TYPES };
static const char XDG_DESKTOP_NAME[] = "piconet.desktop";
/* a program path the .desktop's Exec can name in plain quotes: none of the characters its quoting would escape (", `,
 * $, \), no field code (%) and no control character */
static int exec_plain(const char *p)
{
    if (p[0] != '/')
        return 0;
    for (const unsigned char *c = (const unsigned char *)p; *c; c++)
        if (*c < 0x20 || *c == 0x7f || *c == '"' || *c == '`' || *c == '$' || *c == '\\' || *c == '%')
            return 0;
    return 1;
}
static void xdg_values_of(const char *program, type_value v[XDG_VALUES])
{
    memset(v, 0, sizeof(type_value) * XDG_VALUES);
    char mimes[256] = "";
    for (int k = 0; k < APP_TYPES; k++)
        snprintf(mimes + strlen(mimes), sizeof mimes - strlen(mimes), "%s;", app_file_types[k].mime);
    snprintf(v[0].key, sizeof v[0].key, "data/applications/%s", XDG_DESKTOP_NAME);
    snprintf(v[0].value, sizeof v[0].value,
             "[Desktop Entry]\nType=Application\nName=%s\nExec=\"%s\" %%f\nIcon=piconet\nTerminal=false\n"
             "Categories=Game;ArcadeGame;\nMimeType=%s\nStartupWMClass=%s\n",
             APP_NAME, program, mimes, APP_NAME);
    snprintf(v[1].key, sizeof v[1].key, "data/mime/packages/piconet.xml");
    int o = snprintf(v[1].value, sizeof v[1].value,
                     "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                     "<mime-info xmlns=\"http://www.freedesktop.org/standards/shared-mime-info\">\n");
    for (int k = 0; k < APP_TYPES; k++)
        o += snprintf(v[1].value + o, sizeof v[1].value - (size_t)o,
                      "  <mime-type type=\"%s\">\n    <comment>%s %s</comment>\n    <icon name=\"piconet\"/>\n"
                      "    <glob pattern=\"*%s\"/>\n  </mime-type>\n",
                      app_file_types[k].mime, APP_NAME, app_file_types[k].what, app_file_types[k].ext);
    snprintf(v[1].value + o, sizeof v[1].value - (size_t)o, "</mime-info>\n");
    for (int k = 0; k < APP_TYPES; k++) {
        snprintf(v[2 + k].key, sizeof v[2 + k].key, "config/mimeapps.list");
        snprintf(v[2 + k].name, sizeof v[2 + k].name, "[Default Applications]%s", app_file_types[k].mime);
        snprintf(v[2 + k].value, sizeof v[2 + k].value, "%s", XDG_DESKTOP_NAME);
    }
}
/* the program a .desktop text's Exec names (its first word, unquoted): 1, 0 none */
static int desktop_exec(const char *text, char *out, size_t n)
{
    out[0] = 0;
    for (const char *c = text; c && *c; c = strchr(c, '\n') ? strchr(c, '\n') + 1 : NULL) {
        if (strncmp(c, "Exec=", 5))
            continue;
        c += 5;
        size_t k;
        if (*c == '"') {
            const char *e = strchr(c + 1, '"');
            if (!e || e == c + 1)
                return 0;
            c++, k = (size_t)(e - c);
        } else
            k = strcspn(c, " \n");
        if (!k)
            return 0;
        snprintf(out, n, "%.*s", (int)(k < n ? k : n - 1), c);
        return 1;
    }
    return 0;
}

int app_types_owner(app_classes *s, const app_file_type *t, char *out, size_t n)
{
    char key[256];
    static char command[VALUE_MOST];
    out[0] = 0;
    if (s->form == FORM_XDG) {   /* (both types: the .desktop file's program) */
        snprintf(key, sizeof key, "data/applications/%s", XDG_DESKTOP_NAME);
        return app_classes_read(s, key, "", command, sizeof command) && desktop_exec(command, out, n);
    }
    snprintf(key, sizeof key, "%s\\shell\\open\\command", t->prog_id);
    if (!app_classes_read(s, key, "", command, sizeof command))
        return 0;
    const char *c = command;
    while (*c == ' ' || *c == '\t')
        c++;
    if (!*c)
        return 0;
    size_t k;
    if (*c == '"') {
        const char *e = strchr(c + 1, '"');
        if (!e || e == c + 1)
            return 0;
        c++, k = (size_t)(e - c);
    } else
        k = strcspn(c, " ");
    snprintf(out, n, "%.*s", (int)(k < n ? k : n - 1), c);
    return 1;
}

/* ReplayFileType.IsInstalledLauncher: the program file is there and is an installed copy's (Velopack's layout, an
 * AppImage; or the launcher's own marker installed-copy.txt beside it, Install.cs, with no Velopack portable zip's
 * .portable above) */
static int installed_program(const char *program)
{
    app_install in;
    if (app_install_of(program, &in) != 0)
        return 0;
    if (in.kind == APP_INSTALL_INSTALLED || in.kind == APP_INSTALL_APPIMAGE)
        return 1;
    char dir[1024], root[1024], path[1100];
    folder_of(in.program, dir, sizeof dir);
    folder_of(dir, root, sizeof root);
    return join(path, sizeof path, dir, "installed-copy.txt") == 0 && file_there(path) &&
           !(join(path, sizeof path, root, ".portable") == 0 && file_there(path));
}

int app_types_takes(app_classes *s, const app_file_type *t, const app_install *in)
{
    if (in->kind == APP_INSTALL_INSTALLED || in->kind == APP_INSTALL_APPIMAGE)
        return 1;
    if (in->kind != APP_INSTALL_PORTABLE)
        return 0;
    char owner[1100];
    const char *mine = app_install_launch(in);
    return !app_types_owner(s, t, owner, sizeof owner) || app_same_program(owner, mine) || !installed_program(owner);
}

int app_types_claim(app_classes *s, const app_install *in)
{
    int written = 0;
    const char *program = app_install_launch(in);
    static char now[VALUE_MOST];
    if (s->form == FORM_XDG) {
        if (!app_types_takes(s, &app_file_types[0], in))
            return 0;
        if (!exec_plain(program)) {   /* (a path the .desktop's quoting would have to escape: not written, said) */
            s->failed = 1;
            return 0;
        }
        type_value v[XDG_VALUES];
        xdg_values_of(program, v);
        for (int i = 0; i < XDG_VALUES; i++)
            if (!app_classes_read(s, v[i].key, v[i].name, now, sizeof now) || strcmp(now, v[i].value) != 0)
                store_write(s, v[i].key, v[i].name, v[i].value), written++;
        return written;
    }
    for (int k = 0; k < APP_TYPES; k++) {
        const app_file_type *t = &app_file_types[k];
        if (!app_types_takes(s, t, in))
            continue;
        type_value v[5];
        values_of(t, program, v);
        for (int i = 0; i < 5; i++) {
            if (!app_classes_read(s, v[i].key, v[i].name, now, sizeof now) || strcmp(now, v[i].value) != 0)
                store_write(s, v[i].key, v[i].name, v[i].value), written++;
        }
    }
    return written;
}

int app_types_release(app_classes *s, const char *program)
{
    int released = 0;
    char owner[1100];
    if (s->form == FORM_XDG) {
        if (!app_types_owner(s, &app_file_types[0], owner, sizeof owner) || !app_same_program(owner, program))
            return 0;
        type_value v[XDG_VALUES];
        xdg_values_of(program, v);
        store_delete_value(s, v[0].key, "");   /* (the .desktop file, and its icon with it) */
        store_delete_value(s, v[1].key, "");   /* (our MIME package) */
        for (int k = 0; k < APP_TYPES; k++) {   /* (a default the player gave another program is theirs: left) */
            char now[256];
            if (app_classes_read(s, v[2 + k].key, v[2 + k].name, now, sizeof now) && !strcmp(now, XDG_DESKTOP_NAME))
                store_delete_value(s, v[2 + k].key, v[2 + k].name);
        }
        return APP_TYPES;
    }
    for (int k = 0; k < APP_TYPES; k++) {
        const app_file_type *t = &app_file_types[k];
        char now[256], key[256];
        if (!app_types_owner(s, t, owner, sizeof owner) || !app_same_program(owner, program))
            continue;
        store_delete_tree(s, t->prog_id);
        if (app_classes_read(s, t->ext, "", now, sizeof now) && strcmp(now, t->prog_id) == 0)
            store_delete_value(s, t->ext, "");
        snprintf(key, sizeof key, "%s\\OpenWithProgids", t->ext);
        store_delete_value(s, key, t->prog_id);
        store_delete_if_empty(s, key);
        store_delete_if_empty(s, t->ext);
        released++;
    }
    return released;
}

/* the store a hook or a start writes: the test's table (PICONET_TEST_CLASSES), else the system's (Windows' registry,
 * Linux's XDG folders); *table: it is the test's */
static app_classes *store_for(const app_install *in, const char *test, int wait)
{
    if (test && test[0]) {
#if defined(_WIN32)
        app_classes *s = app_classes_table();
#else
        app_classes *s = app_classes_table_xdg();
#endif
        if (s && app_classes_load(s, test) != 0)
            fprintf(stderr, "%s: the test's classes file %s could not be read\n", APP_NAME, test);
        return s;
    }
#if defined(_WIN32)
    (void)in, (void)wait;
    return app_classes_registry();
#else
    /* the icon the AppDir carries (package-linux.sh): APPDIR/usr/share/icons/hicolor/256x256/apps/piconet.png */
    char icon[1100] = "";
    if (in->current[0])
        snprintf(icon, sizeof icon, "%s/../share/%s", in->current, ICON_FILE);
    return app_classes_xdg(icon[0] ? icon : NULL, wait);
#endif
}

/* ---- Velopack's hooks (ReplayOpening.Hooks; Velopack ends the process after each: so does main) ---- */
int app_install_hook(int argc, char **argv)
{
    static const char *const words[] = {"--veloapp-install", "--veloapp-updated", "--veloapp-obsolete", "--veloapp-uninstall"};
    int w = -1;
    for (int k = 0; argc > 1 && k < 4; k++)
        if (!strcmp(argv[1], words[k]))
            w = k;
    if (w < 0)
        return 0;
    const app_install *in = app_install_this();
    /* (standard error only: a hook has no window and makes no folder; Velopack's own log has its start and end) */
    fprintf(stderr, "%s: %s %s: the %s copy %s\n", APP_NAME, words[w], argc > 2 ? argv[2] : "", app_install_kind_name(in->kind),
            app_install_launch(in));
    if (w == 2)
        return 1;   /* --veloapp-obsolete: nothing to do */
    if (in->kind == APP_INSTALL_PORTABLE && w != 3) {
        /* (a portable copy writes no file types by itself: only when the player asks, Options > Storage > File types,
         * app_install_types_claim) */
        fprintf(stderr, "%s: file types: none written (a portable copy: only when the player asks)\n", APP_NAME);
        fflush(stderr);
        return 1;
    }
    const char *test = getenv("PICONET_TEST_CLASSES");
    app_classes *s = store_for(in, test, 1);
    if (!s) {
        fprintf(stderr, "%s: no file types on this system\n", APP_NAME);
        return 1;
    }
    int changed = 0;
    if (w == 3) {
        changed = app_types_release(s, app_install_launch(in));
        fprintf(stderr, "%s: file types released: %d\n", APP_NAME, changed);
    } else {
        changed = app_types_claim(s, in);
        fprintf(stderr, "%s: file types (.fzrp, .fzmode): %d values written%s%s\n", APP_NAME, changed,
                app_classes_where(s)[0] ? " in " : "", app_classes_where(s));
    }
    if (app_classes_failed(s))
        fprintf(stderr, "%s: a write of the file types failed\n", APP_NAME);
    if (s != app_classes_registry()) {
        if (test && test[0])
            fprintf(stderr, "%s: the test's classes file %s: %s (%d values)\n", APP_NAME, test,
                    app_classes_save(s, test) == 0 ? "written" : "NOT written", app_classes_count(s));
        app_classes_free(s);
    } else {
#if defined(_WIN32)
        if (changed)
            SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);   /* (the types' icon and name show at once) */
#endif
    }
    /* An update from a 0.6.x launcher leaves that launcher's stub beside `current`: vpk names a stub after the pack's
     * title, not its main program, so every real 0.6.x install has `ROOT\Piconet Launcher.exe` (the released 0.6.5 full
     * package's `lib/app/Piconet Launcher_ExecutionStub.exe`) and none ever had `ROOT\Launcher.App.exe`, which this
     * hook removed until native/r070-fix-a (dead code: deleted). This program's own stub is `ROOT\Piconet.exe`.
     * TODO (left on purpose until the installed-swap rehearsal in a separate Windows account, README "The rehearsal
     * plan", steps 4-5): whether `Piconet Launcher.exe` is removed here. The old Desktop and Start menu shortcuts target
     * it, so removing it is right only if `Update.exe apply` re-targets them to Piconet.exe first; the portable
     * rehearsal saw the old stub still start 0.7 (it is Velopack's generic stub). Run alone in a throwaway layout, this
     * hook left it where it was (~/projects/release-070/rehearsal/REHEARSAL.md, step 3). Nothing is removed until then. */
    fflush(stderr);
    return 1;
}

/* ---- an AppImage copy's start (Linux): Velopack runs no hooks for an AppImage, so its start claims the types ---- */
void app_install_start(int player_start)
{
#if defined(_WIN32)
    (void)player_start;
#else
    const app_install *in = app_install_this();
    if (in->kind != APP_INSTALL_APPIMAGE)
        return;   /* (Windows' copies have Setup's and the updates' hooks; a dev copy never takes them) */
    const char *test = getenv("PICONET_TEST_CLASSES"), *local = getenv("PICONET_LOCALAPPDATA"), *docs = getenv("PICONET_DOCUMENTS");
    const int profile = local && local[0] && docs && docs[0];
    if (!player_start && !profile && !(test && test[0]))
        return;   /* (a hidden run without a test's profile: no player's folder is written) */
    const char *wsl = getenv("WSL_DISTRO_NAME");
    if (wsl && wsl[0] && !profile && !(test && test[0])) {
        fprintf(stderr, "app: file types: not registered under WSL (its desktop puts a .desktop file on Windows' Start menu)\n");
        return;
    }
    app_classes *s = store_for(in, test, 0);
    if (!s) {
        fprintf(stderr, "app: file types: no XDG folder (no HOME): not registered\n");
        return;
    }
    char owner[1100] = "";
    const int had = app_types_owner(s, &app_file_types[0], owner, sizeof owner);
    const int written = app_types_claim(s, in);
    if (app_classes_failed(s))
        fprintf(stderr, "app: file types: not all written in %s for the AppImage %s (a path the .desktop file cannot name, or a "
                        "write refused)\n", test && test[0] ? test : app_classes_where(s), in->root);
    else if (written)
        fprintf(stderr, "app: file types (.fzrp, .fzmode): %d values written in %s for the AppImage %s%s%s%s\n", written,
                test && test[0] ? test : app_classes_where(s), in->root, had && !app_same_program(owner, in->root) ? " (taken from " : "",
                had && !app_same_program(owner, in->root) ? owner : "", had && !app_same_program(owner, in->root) ? ")" : "");
    else
        fprintf(stderr, "app: file types (.fzrp, .fzmode): the AppImage %s %s\n", in->root,
                app_types_takes(s, &app_file_types[0], in) ? "has them already" : "does not take them");
    if (test && test[0])
        app_classes_save(s, test);
    app_classes_free(s);
#endif
}

/* ---- the file types when the player asks (Options > Storage > File types) ---- */
static int s_types_state = -2;   /* (read once, again after a claim: the menu asks each frame) */
int app_install_types_state(void)
{
    if (s_types_state != -2)
        return s_types_state;
    s_types_state = -1;
    const app_install *in = app_install_this();
    if (in->kind == APP_INSTALL_DEV)
        return s_types_state;
    const char *test = getenv("PICONET_TEST_CLASSES");
#if !defined(_WIN32)
    if (!(test && test[0]))
        return s_types_state;   /* (Linux: the desktop's types are an AppImage copy's start's, app_install_start) */
#endif
    app_classes *s = store_for(in, test, 1);
    if (!s)
        return s_types_state;
    char owner[1100];
    int mine = 0, other = 0;
    for (int k = 0; k < APP_TYPES; k++)
        if (app_types_owner(s, &app_file_types[k], owner, sizeof owner)) {
            if (app_same_program(owner, app_install_launch(in)))
                mine++;
            else
                other++;
        }
    if (s != app_classes_registry())
        app_classes_free(s);
    return s_types_state = other ? 2 : mine == APP_TYPES ? 1 : 0;
}
int app_install_types_claim(void)
{
    const app_install *in = app_install_this();
    if (in->kind == APP_INSTALL_DEV)
        return -1;
    const char *test = getenv("PICONET_TEST_CLASSES");
#if !defined(_WIN32)
    if (!(test && test[0]))
        return -1;
#endif
    app_classes *s = store_for(in, test, 1);
    if (!s)
        return -1;
    /* the player's word: both types this copy's, whoever had them (as an installed copy takes them) */
    app_install me = *in;
    if (me.kind == APP_INSTALL_PORTABLE)
        me.kind = APP_INSTALL_INSTALLED;
    const int written = app_types_claim(s, &me);
    const int failed = app_classes_failed(s);
    s_types_state = -2;
    fprintf(stderr, "app: file types (.fzrp, .fzmode): %d values written for %s, the player's choice%s\n", written,
            app_install_launch(in), failed ? " (a write failed)" : "");
    if (s != app_classes_registry()) {
        if (test && test[0])
            app_classes_save(s, test);
        app_classes_free(s);
    } else {
#if defined(_WIN32)
        if (written)
            SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
#endif
    }
    return failed ? -1 : written;
}
