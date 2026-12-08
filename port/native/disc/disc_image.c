/* disc_image.c: a plain GameCube image (disc_source.h): the file's kind, the block reader over a plain ISO/GCM
 * file, and the image's layout read as Launcher.Core's Files/DiscImage.cs reads it (the same checks in the same
 * order, the same sentences).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "disc_source.h"
#include "disc_text.h"

#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

const char *const disc_sys_names[DISC_SYS_COUNT] = {"sys/boot.bin", "sys/bi2.bin", "sys/apploader.img", "sys/main.dol",
                                                    "sys/fst.bin"};

#define GAMECUBE_MAGIC 0xC2339F3Du
#define WII_MAGIC 0x5D1C9EA3u
#define LOADER_AT (DISC_HEADER_SIZE + DISC_INFO_SIZE)
#define DOL_HEADER_SIZE 0x100u

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

/* ---- files by UTF-8 path ---- */
FILE *disc_fopen(const char *path, const char *mode)
{
#ifdef _WIN32
    wchar_t wpath[4096], wmode[16];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wpath, 4096) ||
        !MultiByteToWideChar(CP_UTF8, 0, mode, -1, wmode, 16))
        return NULL;
    return _wfopen(wpath, wmode);
#else
    return fopen(path, mode);
#endif
}

static int seek64(FILE *f, int64_t at, int whence)
{
#ifdef _WIN32
    return _fseeki64(f, at, whence);
#else
    return fseeko(f, (off_t)at, whence);
#endif
}

static int64_t tell64(FILE *f)
{
#ifdef _WIN32
    return _ftelli64(f);
#else
    return (int64_t)ftello(f);
#endif
}

int64_t disc_file_size(const char *path)
{
    FILE *f = disc_fopen(path, "rb");
    if (!f)
        return -1;
    const int64_t n = seek64(f, 0, SEEK_END) == 0 ? tell64(f) : -1;
    fclose(f);
    return n;
}

/* ---- the kind ---- */
disc_kind disc_kind_of(const uint8_t *s, size_t n)
{
    if (n >= 4) {
        if (!memcmp(s, "RVZ\x01", 4))
            return DISC_KIND_RVZ;
        if (!memcmp(s, "WIA\x01", 4))
            return DISC_KIND_WIA;
        if (!memcmp(s, "\x01\xC0\x0B\xB1", 4))
            return DISC_KIND_GCZ;
        if (!memcmp(s, "CISO", 4))
            return DISC_KIND_CISO;
        if (!memcmp(s, "WBFS", 4))
            return DISC_KIND_WBFS;
        if (!memcmp(s, "PK\x03\x04", 4) || !memcmp(s, "Rar!", 4) || !memcmp(s, "\x37\x7A\xBC\xAF", 4))
            return DISC_KIND_ARCHIVE;
    }
    if (n >= 0x20 && be32(s + 0x18) == WII_MAGIC)
        return DISC_KIND_WII;
    if (n >= 0x20 && be32(s + 0x1C) == GAMECUBE_MAGIC)
        return n >= 0x204 && !memcmp(s + 0x200, "NKIT", 4) ? DISC_KIND_NKIT : DISC_KIND_GAMECUBE;
    return DISC_KIND_UNKNOWN;
}

const char *disc_kind_name(disc_kind k)
{
    static const char *const names[] = {"Unknown", "GameCube", "Wii", "Rvz", "Wia", "Gcz", "Ciso", "Wbfs", "NKit", "Archive"};
    return (unsigned)k < sizeof names / sizeof *names ? names[k] : "Unknown";
}

int disc_kind_path(const char *path, disc_kind *kind, char *why)
{
    FILE *f = disc_fopen(path, "rb");
    if (!f) {
        snprintf(why, DISC_WHY, "%s cannot be opened.", path);
        return DISC_IO;
    }
    uint8_t start[DISC_HEADER_SIZE];
    const size_t n = fread(start, 1, sizeof start, f);
    const int bad = ferror(f);
    fclose(f);
    if (bad) {
        snprintf(why, DISC_WHY, "%s cannot be read.", path);
        return DISC_IO;
    }
    *kind = disc_kind_of(start, n);
    return DISC_OK;
}

/* ---- the plain file ----
 * Read by place, never through a shared file position: one handle serves the reads of every thread at once (the native
 * program's background race reads on its I/O thread while the window's thread reads for the shown race). Windows: ReadFile
 * with the offset in an OVERLAPPED on a handle opened for plain (synchronous) reads, which reads at that offset whatever
 * the handle's position; elsewhere pread. Or the whole file mapped (disc_iso_map): a read is a copy out of the view. */
typedef struct iso_raw {
    disc_raw raw;
#ifdef _WIN32
    HANDLE h, mapping;
#else
    int fd;
#endif
    const uint8_t *view;   /* disc_iso_map: the whole file */
} iso_raw;

static int iso_read_at(disc_raw *r, uint64_t offset, void *buf, uint32_t len, char *why)
{
    iso_raw *s = (iso_raw *)r;
    if (offset > r->length || len > r->length - offset)
        goto fail;
    if (s->view) {
        memcpy(buf, s->view + offset, len);
        return DISC_OK;
    }
    for (uint32_t done = 0; done < len;) {
        const uint64_t at = offset + done;
#ifdef _WIN32
        OVERLAPPED o;
        memset(&o, 0, sizeof o);
        o.Offset = (DWORD)at;
        o.OffsetHigh = (DWORD)(at >> 32);
        DWORD got = 0;
        if (!ReadFile(s->h, (uint8_t *)buf + done, len - done, &got, &o) || got == 0)
            goto fail;
#else
        const ssize_t got = pread(s->fd, (uint8_t *)buf + done, len - done, (off_t)at);
        if (got <= 0)
            goto fail;
#endif
        done += (uint32_t)got;
    }
    return DISC_OK;
fail:
    snprintf(why, DISC_WHY, "the file cannot be read at byte %llu.", (unsigned long long)offset);
    return DISC_IO;
}

static void iso_close(disc_raw *r)
{
    iso_raw *s = (iso_raw *)r;
#ifdef _WIN32
    if (s->view)
        UnmapViewOfFile(s->view);
    if (s->mapping)
        CloseHandle(s->mapping);
    CloseHandle(s->h);
#else
    if (s->view)
        munmap((void *)s->view, (size_t)r->length);
    close(s->fd);
#endif
    free(s);
}

static disc_raw *iso_open(const char *path, int map, char *why)
{
    iso_raw *s = (iso_raw *)calloc(1, sizeof *s);
    int64_t n = -1;
#ifdef _WIN32
    wchar_t wpath[4096];
    s->h = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wpath, 4096)
               ? CreateFileW(wpath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL)
               : INVALID_HANDLE_VALUE;
    LARGE_INTEGER size;
    if (s->h != INVALID_HANDLE_VALUE && GetFileSizeEx(s->h, &size))
        n = size.QuadPart;
    if (n < 0 && s->h != INVALID_HANDLE_VALUE)
        CloseHandle(s->h);
#else
    s->fd = open(path, O_RDONLY);
    struct stat st;
    if (s->fd >= 0 && fstat(s->fd, &st) == 0 && S_ISREG(st.st_mode))
        n = (int64_t)st.st_size;
    if (n < 0 && s->fd >= 0)
        close(s->fd);
#endif
    if (n < 0) {
        snprintf(why, DISC_WHY, "%s cannot be opened.", path);
        free(s);
        return NULL;
    }
    s->raw.length = (uint64_t)n;
    s->raw.read_at = iso_read_at;
    s->raw.close = iso_close;
    if (map && n > 0) {
#ifdef _WIN32
        s->mapping = CreateFileMappingW(s->h, NULL, PAGE_READONLY, 0, 0, NULL);
        s->view = s->mapping ? (const uint8_t *)MapViewOfFile(s->mapping, FILE_MAP_READ, 0, 0, 0) : NULL;
#else
        void *v = mmap(NULL, (size_t)n, PROT_READ, MAP_SHARED, s->fd, 0);
        s->view = v == MAP_FAILED ? NULL : (const uint8_t *)v;
#endif
        if (!s->view) {
            snprintf(why, DISC_WHY, "%s cannot be mapped.", path);
            iso_close(&s->raw);
            return NULL;
        }
    }
    return &s->raw;
}

disc_raw *disc_iso_raw(const char *path, char *why) { return iso_open(path, 0, why); }
disc_raw *disc_iso_map(const char *path, char *why) { return iso_open(path, 1, why); }

int disc_path_kind(const char *path)
{
#ifdef _WIN32
    wchar_t wpath[4096];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wpath, 4096))
        return DISC_PATH_NONE;
    const DWORD a = GetFileAttributesW(wpath);
    if (a == INVALID_FILE_ATTRIBUTES)
        return DISC_PATH_NONE;
    return a & FILE_ATTRIBUTE_DIRECTORY ? DISC_PATH_FOLDER : DISC_PATH_FILE;
#else
    struct stat st;
    if (stat(path, &st) != 0)
        return DISC_PATH_NONE;
    return S_ISDIR(st.st_mode) ? DISC_PATH_FOLDER : DISC_PATH_FILE;
#endif
}

/* ---- the ops by call (disc_source.h: for callers of another calling convention) ---- */
int disc_source_sys_size(disc_source *s, int which, uint32_t *size, char *why) { return s->ops->sys_size(s, which, size, why); }
int disc_source_sys_read(disc_source *s, int which, uint8_t *buf, char *why) { return s->ops->sys_read(s, which, buf, why); }
int disc_source_file_read(disc_source *s, const disc_file *f, uint64_t at, void *buf, uint32_t len, char *why)
{
    return s->ops->file_read(s, f, at, buf, len, why);
}
void disc_source_free(disc_source *s) { disc_source_close(s); }

/* ---- the image's layout (DiscImage) ---- */
typedef struct image_source {
    disc_source src;
    disc_raw *raw;
    uint64_t sys_at[DISC_SYS_COUNT];
    uint32_t sys_size[DISC_SYS_COUNT];
} image_source;

/* DiscImage.Read: the range inside the image, or "The image ends inside WHAT." */
static int image_read(image_source *s, uint64_t offset, void *buf, uint32_t len, const char *what, char *why)
{
    if (offset + len > s->src.length || offset + len < offset) {
        snprintf(why, DISC_WHY, "The image ends inside %s.", what);
        return DISC_ENDS;
    }
    return s->raw->read_at(s->raw, offset, buf, len, why);
}

static int image_sys_size(disc_source *src, int which, uint32_t *size, char *why)
{
    (void)why;
    *size = ((image_source *)src)->sys_size[which];
    return DISC_OK;
}

static int image_sys_read(disc_source *src, int which, uint8_t *buf, char *why)
{
    image_source *s = (image_source *)src;
    return image_read(s, s->sys_at[which], buf, s->sys_size[which], disc_sys_names[which], why);
}

static int image_file_read(disc_source *src, const disc_file *f, uint64_t at, void *buf, uint32_t len, char *why)
{
    return image_read((image_source *)src, f->offset + at, buf, len, f->path, why);
}

static void image_close(disc_source *src)
{
    image_source *s = (image_source *)src;
    s->raw->close(s->raw);
    free(s);
}

static const disc_source_ops image_ops = {image_sys_size, image_sys_read, image_file_read, image_close};

/* DiscImage.Part: a system file inside the image and the console's memory */
static int part(image_source *s, int which, uint64_t offset, uint64_t size, char *why)
{
    if (size > DISC_CONSOLE_MEMORY) {
        char a[32], b[32];
        snprintf(why, DISC_WHY, "Its %s is %s bytes, and the console loads that file whole into %s bytes of memory.",
                 disc_sys_names[which], disc_n0((int64_t)size, a), disc_n0(DISC_CONSOLE_MEMORY, b));
        return DISC_LIMIT;
    }
    if (size == 0 || offset + size > s->src.length) {
        snprintf(why, DISC_WHY, "The image ends inside %s.", disc_sys_names[which]);
        return DISC_ENDS;
    }
    s->sys_at[which] = offset;
    s->sys_size[which] = (uint32_t)size;
    return DISC_OK;
}

/* DiscImage.DolSize: the end of the executable's last section (18: offsets at 0, sizes at 0x90) */
static uint64_t dol_size(const uint8_t *h)
{
    uint64_t size = DOL_HEADER_SIZE;
    for (int i = 0; i < 18; i++) {
        const uint64_t at = be32(h + 4 * i), n = be32(h + 0x90 + 4 * i);
        if (n > 0 && at + n > size)
            size = at + n;
    }
    return size;
}

int disc_image_source(disc_raw *raw, disc_source **out, char *why)
{
    *out = NULL;
    image_source *s = (image_source *)calloc(1, sizeof *s);
    s->src.ops = &image_ops;
    s->src.length = raw->length;
    s->src.image = 1;
    s->raw = raw;
    uint8_t header[DISC_HEADER_SIZE], loader[0x20], dol[DOL_HEADER_SIZE];
    const uint32_t have = raw->length < DISC_HEADER_SIZE ? (uint32_t)raw->length : DISC_HEADER_SIZE;
    int r = raw->read_at(raw, 0, header, have, why);
    if (r == DISC_OK) {
        const disc_kind k = disc_kind_of(header, have);
        if (k != DISC_KIND_GAMECUBE && k != DISC_KIND_NKIT) {
            snprintf(why, DISC_WHY, "Not a plain GameCube disc image.");
            r = DISC_ENDS;
        } else if (have < DISC_HEADER_SIZE) {
            snprintf(why, DISC_WHY, "The image ends inside its header.");
            r = DISC_ENDS;
        }
    }
    if (r == DISC_OK)
        r = image_read(s, LOADER_AT, loader, sizeof loader, "sys/apploader.img", why);
    const uint64_t loader_size = 0x20ull + be32(loader + 0x14) + be32(loader + 0x18);
    const uint64_t dol_at = be32(header + 0x420), table_at = be32(header + 0x424), table_size = be32(header + 0x428);
    if (r == DISC_OK)
        r = image_read(s, dol_at, dol, sizeof dol, "sys/main.dol", why);
    if (r == DISC_OK)
        r = part(s, DISC_SYS_BOOT, 0, DISC_HEADER_SIZE, why);
    if (r == DISC_OK)
        r = part(s, DISC_SYS_BI2, DISC_HEADER_SIZE, DISC_INFO_SIZE, why);
    if (r == DISC_OK)
        r = part(s, DISC_SYS_APPLOADER, LOADER_AT, loader_size, why);
    if (r == DISC_OK)
        r = part(s, DISC_SYS_DOL, dol_at, dol_size(dol), why);
    if (r == DISC_OK)
        r = part(s, DISC_SYS_FST, table_at, table_size, why);
    if (r != DISC_OK) {
        image_close(&s->src);
        return r;
    }
    *out = &s->src;
    return DISC_OK;
}
