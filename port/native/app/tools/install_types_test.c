/* install_types_test.c: the file types' values, taken over and released (app_install.c over a table, never the
 * registry), and the kinds of copy on hand-made folders: ReplayFileTypeTests' cases for .fzrp and .fzmode. On Linux
 * also the AppImage copy and the XDG form: over a table, then the XDG body itself in DIR's own profile (DIR/profile:
 * PICONET_LOCALAPPDATA, so the player's ~/.local/share and ~/.config are never touched), with the desktop's
 * update-mime-database when it is on PATH.
 *   clang -I port/native/app port/native/app/tools/install_types_test.c port/native/app/app_install.c -o T && T DIR
 * DIR: a new folder the test makes its copies in (it is left there).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "app_install.h"

static int s_bad;
#define CHECK(c, ...)                                                                                                   \
    do {                                                                                                                \
        if (!(c)) {                                                                                                     \
            s_bad++;                                                                                                    \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                                \
            printf(__VA_ARGS__);                                                                                        \
            printf("\n");                                                                                               \
        }                                                                                                               \
    } while (0)

static void put(const char *path, const char *text)
{
    FILE *f = fopen(path, "wb");
    if (!f) {
        printf("cannot write %s\n", path);
        exit(2);
    }
    fputs(text, f);
    fclose(f);
}
static const char *value(app_classes *s, const char *key, const char *name)
{
    static char out[1100];
    return app_classes_read(s, key, name, out, sizeof out) ? out : NULL;
}
static int is(app_classes *s, const char *key, const char *name, const char *want)
{
    const char *v = value(s, key, name);
    if (v && !strcmp(v, want))
        return 1;
    printf("  %s [%s] = %s, want %s\n", key, name, v ? v : "(none)", want);
    return 0;
}

#if !defined(_WIN32)
#include <unistd.h>
static int has(const char *path, const char *text)
{
    static char buf[1 << 16];
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    const size_t k = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[k] = 0;
    return !text || strstr(buf, text) != NULL;
}
static void xdg_cases(const char *d);
#endif

static const char *SQ = "<?xml version=\"1.0\"?><package><metadata><id>Piconet.Test</id><version>0.7.0</version>"
                        "<channel>test-native</channel><mainExe>Piconet.exe</mainExe></metadata></package>";

int main(int argc, char **argv)
{
    if (argc < 2) {
        printf("install_types_test DIR\n");
        return 2;
    }
    const char *d = argv[1];
    char p[1024], inst[1024], port[1024], dev[1024], vport[1024], old[1024], gone[1024];
    if (mkdir(d, 0755) != 0) {
        printf("%s: cannot make it (it must be new)\n", d);
        return 2;
    }
    /* an installed copy (Setup's layout), Velopack's portable zip, a portable.txt copy, a dev copy, a 0.6.x launcher */
    snprintf(p, sizeof p, "%s/inst", d), mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/inst/current", d), mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/inst/Update.exe", d), put(p, "stand-in");
    snprintf(p, sizeof p, "%s/inst/current/sq.version", d), put(p, SQ);
    snprintf(inst, sizeof inst, "%s/inst/current/Piconet.exe", d), put(inst, "program");
    snprintf(p, sizeof p, "%s/zip", d), mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/zip/current", d), mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/zip/Update.exe", d), put(p, "stand-in");
    snprintf(p, sizeof p, "%s/zip/.portable", d), put(p, "");
    snprintf(p, sizeof p, "%s/zip/current/sq.version", d), put(p, SQ);
    snprintf(vport, sizeof vport, "%s/zip/current/Piconet.exe", d), put(vport, "program");
    snprintf(p, sizeof p, "%s/copy", d), mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/copy/portable.txt", d), put(p, "");
    snprintf(port, sizeof port, "%s/copy/Piconet.exe", d), put(port, "program");
    snprintf(p, sizeof p, "%s/build", d), mkdir(p, 0755);
    snprintf(dev, sizeof dev, "%s/build/piconet-native.exe", d), put(dev, "program");
    snprintf(p, sizeof p, "%s/launcher", d), mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/launcher/current", d), mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/launcher/Update.exe", d), put(p, "stand-in");
    snprintf(p, sizeof p, "%s/launcher/current/sq.version", d),
        put(p, "<package><metadata><id>Piconet.Launcher</id><version>0.6.5</version><channel>beta</channel>"
               "<mainExe>Launcher.App.exe</mainExe></metadata></package>");
    snprintf(old, sizeof old, "%s/launcher/current/Launcher.App.exe", d), put(old, "launcher");
    snprintf(gone, sizeof gone, "%s/nowhere/current/Launcher.App.exe", d);

    app_install I, Z, C, D, L;
    CHECK(app_install_of(inst, &I) == 0 && I.kind == APP_INSTALL_INSTALLED && I.velopack, "installed: %s", app_install_kind_name(I.kind));
    CHECK(!strcmp(I.id, "Piconet.Test") && !strcmp(I.version, "0.7.0") && !strcmp(I.channel, "test-native") &&
              !strcmp(I.main_exe, "Piconet.exe"), "sq.version: %s %s %s %s", I.id, I.version, I.channel, I.main_exe);
    CHECK(strstr(I.root, "/inst") && !strstr(I.root, "current"), "root %s", I.root);
    CHECK(app_install_of(vport, &Z) == 0 && Z.kind == APP_INSTALL_PORTABLE && Z.velopack, "zip: %s", app_install_kind_name(Z.kind));
    CHECK(app_install_of(port, &C) == 0 && C.kind == APP_INSTALL_PORTABLE && !C.velopack, "copy: %s", app_install_kind_name(C.kind));
    CHECK(app_install_of(dev, &D) == 0 && D.kind == APP_INSTALL_DEV && !D.velopack, "dev: %s", app_install_kind_name(D.kind));
    CHECK(app_install_of(old, &L) == 0 && L.kind == APP_INSTALL_INSTALLED, "0.6.x launcher: %s", app_install_kind_name(L.kind));
    app_install G;
    CHECK(app_install_of(gone, &G) == -1, "a program that is not there");

    /* 1. an installed copy on an empty store: ten values, the launcher's names and form */
    app_classes *s = app_classes_table();
    CHECK(app_types_claim(s, &I) == 10, "claim on empty");
    char cmd[1100], icon[1100];
    snprintf(cmd, sizeof cmd, "\"%s\" \"%%1\"", inst), snprintf(icon, sizeof icon, "\"%s\",0", inst);
    CHECK(is(s, ".fzrp", "", "Piconet.Replay") && is(s, ".fzrp\\OpenWithProgids", "Piconet.Replay", "") &&
              is(s, "Piconet.Replay", "", "Piconet replay") && is(s, "Piconet.Replay\\DefaultIcon", "", icon) &&
              is(s, "Piconet.Replay\\shell\\open\\command", "", cmd), ".fzrp's values");
    CHECK(is(s, ".fzmode", "", "Piconet.Mode") && is(s, ".fzmode\\OpenWithProgids", "Piconet.Mode", "") &&
              is(s, "Piconet.Mode", "", "Piconet game mode") && is(s, "Piconet.Mode\\shell\\open\\command", "", cmd),
          ".fzmode's values");
    CHECK(app_classes_count(s) == 10, "10 values, %d", app_classes_count(s));
    CHECK(app_types_claim(s, &I) == 0, "a second claim writes nothing");

    /* 2. a portable copy and a dev copy leave an installed copy's types; the zip too */
    CHECK(app_types_claim(s, &C) == 0 && app_types_claim(s, &Z) == 0 && app_types_claim(s, &D) == 0, "others leave it");
    CHECK(is(s, "Piconet.Replay\\shell\\open\\command", "", cmd), "still the installed copy's");

    /* 3. release by another program leaves it; release by the owner takes both types away, the store empty */
    CHECK(app_types_release(s, port) == 0 && app_classes_count(s) == 10, "another's release");
    CHECK(app_types_release(s, inst) == 2 && app_classes_count(s) == 0, "the owner's release: %d left", app_classes_count(s));

    /* 4. a 0.6.x installed launcher's .fzrp (its own values) taken over by the update's hook (the installed copy) */
    app_classes *t = app_classes_table();
    char lcmd[1100];
    snprintf(lcmd, sizeof lcmd, "\"%s\" \"%%1\"", old);
    app_types_claim(t, &L);   /* (the launcher's registration is the same set of values for its program) */
    CHECK(is(t, "Piconet.Replay\\shell\\open\\command", "", lcmd), "the launcher's");
    CHECK(app_types_claim(t, &C) == 0, "a portable copy does not take an installed launcher's that is there");
    CHECK(app_types_claim(t, &I) == 4, "the update takes both: 2 + 2 values differ (icon, command)");
    CHECK(is(t, "Piconet.Replay\\shell\\open\\command", "", cmd) && is(t, "Piconet.Mode\\shell\\open\\command", "", cmd),
          "now the installed copy's");
    CHECK(app_types_release(t, old) == 0, "the old launcher's uninstall would leave the new owner's");
    app_classes_free(t);

    /* 5. a portable copy takes it from a program that has gone, from another portable copy, never a dev copy */
    t = app_classes_table();
    app_install O = I;
    snprintf(O.program, sizeof O.program, "%s", gone);
    app_types_claim(t, &O);   /* (as an installed copy wrote it, before it was deleted) */
    CHECK(app_types_claim(t, &D) == 0, "a dev copy never takes it");
    CHECK(app_types_claim(t, &C) == 4, "a portable copy takes a gone program's");
    CHECK(app_types_claim(t, &Z) == 4, "the zip takes another portable copy's");
    app_classes_free(t);

    /* 6. the file store: written and read back whole */
    snprintf(p, sizeof p, "%s/classes.txt", d);
    app_types_claim(s, &I);
    CHECK(app_classes_save(s, p) == 0, "save");
    t = app_classes_table();
    CHECK(app_classes_load(t, p) == 0 && app_classes_count(t) == 10 && is(t, "Piconet.Mode\\DefaultIcon", "", icon), "load");
    app_classes_free(t);
    app_classes_free(s);
    CHECK(app_same_program("C:\\A\\current\\Piconet.exe", "c:/a/CURRENT/piconet.EXE"), "same program");
#if !defined(_WIN32)
    xdg_cases(d);
#endif
    printf("%s: %d failed\n", s_bad ? "install types test FAILED" : "install types test passed", s_bad);
    return s_bad ? 1 : 0;
}

#if !defined(_WIN32)
/* 7-11: Linux. The AppImage copy (Velopack's Linux locator: APPDIR/usr/bin, UpdateNix and sq.version there, APPIMAGE
 * the file), then the XDG form over a table, then the XDG body in d/profile */
static void xdg_cases(const char *d)
{
    char p[1024], bin[1024], prog[1024], image[1024], image2[1024], other[1024];
    snprintf(p, sizeof p, "%s/mnt", d), mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/mnt/usr", d), mkdir(p, 0755);
    snprintf(bin, sizeof bin, "%s/mnt/usr/bin", d), mkdir(bin, 0755);
    snprintf(prog, sizeof prog, "%s/piconet-native", bin), put(prog, "program");
    snprintf(p, sizeof p, "%s/UpdateNix", bin), put(p, "stand-in");
    snprintf(p, sizeof p, "%s/sq.version", bin), put(p, SQ);
    snprintf(p, sizeof p, "%s/mnt/usr/share", d), mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/mnt/usr/share/icons", d), mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/mnt/usr/share/icons/hicolor", d), mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/mnt/usr/share/icons/hicolor/256x256", d), mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/mnt/usr/share/icons/hicolor/256x256/apps", d), mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/mnt/usr/share/icons/hicolor/256x256/apps/piconet.png", d), put(p, "\x89PNG picture");
    snprintf(image, sizeof image, "%s/Piconet.AppImage", d), put(image, "appimage");
    snprintf(image2, sizeof image2, "%s/Downloads-Piconet-0.7.1.AppImage", d), put(image2, "appimage");
    snprintf(p, sizeof p, "%s/mnt", d);

    /* 7. the kinds: the runtime's APPDIR and APPIMAGE make it an AppImage copy; without them (an AppDir extracted) dev */
    app_install A, X, Y, F;
    unsetenv("APPDIR"), unsetenv("APPIMAGE");
    CHECK(app_install_of(prog, &X) == 0 && X.kind == APP_INSTALL_DEV && !X.velopack, "no runtime: %s", app_install_kind_name(X.kind));
    setenv("APPDIR", p, 1), setenv("APPIMAGE", image, 1);
    CHECK(app_install_of(prog, &A) == 0 && A.kind == APP_INSTALL_APPIMAGE && A.velopack, "AppImage: %s", app_install_kind_name(A.kind));
    CHECK(!strcmp(A.root, image) && !strcmp(app_install_launch(&A), image) && !strcmp(A.current, bin), "root %s current %s", A.root, A.current);
    CHECK(strstr(A.update_exe, "/usr/bin/UpdateNix") && strstr(A.manifest, "/usr/bin/sq.version") &&
              !strcmp(A.packages, "/var/tmp/velopack/Piconet.Test/packages") && !strcmp(A.channel, "test-native"),
          "places %s %s %s %s", A.update_exe, A.manifest, A.packages, A.channel);
    setenv("APPDIR", bin, 1);   /* (another mount than the program's) */
    CHECK(app_install_of(prog, &Y) == 0 && Y.kind == APP_INSTALL_DEV, "another APPDIR: %s", app_install_kind_name(Y.kind));
    setenv("APPDIR", p, 1);
    CHECK(app_install_of(image2, &F) == 0 && F.kind == APP_INSTALL_APPIMAGE && !F.velopack, "an AppImage file: %s", app_install_kind_name(F.kind));

    /* 8. the XDG form over a table: four values (the .desktop file, the MIME package, two defaults), once */
    app_classes *s = app_classes_table_xdg();
    CHECK(app_classes_is_xdg(s), "XDG form");
    CHECK(app_types_claim(s, &A) == 4, "claim on empty: 4");
    char exec[1100];
    snprintf(exec, sizeof exec, "Exec=\"%s\" %%f\n", image);
    const char *desk = value(s, "data/applications/piconet.desktop", "");
    CHECK(desk && strstr(desk, exec) && strstr(desk, "MimeType=application/x-piconet-replay;application/x-piconet-mode;\n") &&
              strstr(desk, "Name=Piconet\n") && strstr(desk, "Icon=piconet\n"), "the .desktop: %s", desk ? desk : "(none)");
    const char *xml = value(s, "data/mime/packages/piconet.xml", "");
    CHECK(xml && strstr(xml, "<glob pattern=\"*.fzrp\"/>") && strstr(xml, "<glob pattern=\"*.fzmode\"/>") &&
              strstr(xml, "<comment>Piconet replay</comment>"), "the MIME package");
    CHECK(is(s, "config/mimeapps.list", "[Default Applications]application/x-piconet-replay", "piconet.desktop") &&
              is(s, "config/mimeapps.list", "[Default Applications]application/x-piconet-mode", "piconet.desktop"), "the defaults");
    CHECK(app_types_claim(s, &A) == 0, "a second claim writes nothing");
    char owner[1100];
    CHECK(app_types_owner(s, &app_file_types[1], owner, sizeof owner) && !strcmp(owner, image), "owner %s", owner);

    /* 9. a dev copy never takes it; a portable copy leaves an AppImage that is there; another AppImage takes it */
    app_install D, C, B = A;
    snprintf(other, sizeof other, "%s/build/piconet-native", d);
    app_install_of(other, &D);
    CHECK(D.kind == APP_INSTALL_DEV && app_types_claim(s, &D) == 0, "dev leaves it");
    snprintf(other, sizeof other, "%s/copy/Piconet.exe", d);
    app_install_of(other, &C);
    CHECK(C.kind == APP_INSTALL_PORTABLE && app_types_claim(s, &C) == 0, "portable leaves an AppImage that is there");
    snprintf(B.root, sizeof B.root, "%s", image2);
    CHECK(app_types_claim(s, &B) == 1 && app_types_owner(s, &app_file_types[0], owner, sizeof owner) && !strcmp(owner, image2),
          "another AppImage takes it (the .desktop alone differs): %s", owner);
    CHECK(app_types_release(s, image) == 0 && app_classes_count(s) == 4, "a release by the one before leaves it");
    /* (the table round trip with whole files in it) */
    snprintf(p, sizeof p, "%s/classes-xdg.txt", d);
    CHECK(app_classes_save(s, p) == 0, "save");
    app_classes *t = app_classes_table_xdg();
    CHECK(app_classes_load(t, p) == 0 && app_classes_count(t) == 4 &&
              !strcmp(value(t, "data/mime/packages/piconet.xml", "") ? value(t, "data/mime/packages/piconet.xml", "") : "", xml ? xml : "-"),
          "load: the MIME package whole");
    app_classes_free(t);
    CHECK(app_types_release(s, image2) == 2 && app_classes_count(s) == 0, "the owner's release: %d left", app_classes_count(s));
    /* 10. a path the .desktop's quoting would escape is not written */
    snprintf(B.root, sizeof B.root, "%s/a$b.AppImage", d);
    CHECK(app_types_claim(s, &B) == 0 && app_classes_failed(s), "a $ in the path: refused");
    app_classes_free(s);

    /* 11. the XDG body: d/profile is the run's profile (PICONET_LOCALAPPDATA and _DOCUMENTS), so the files go to
     * d/profile/data and d/profile/config; a mimeapps.list of the player's own is kept but for our lines */
    char prof[1024], data[1024], config[1024], f[1100];
    snprintf(prof, sizeof prof, "%s/profile", d), mkdir(prof, 0755);
    snprintf(data, sizeof data, "%s/data", prof);
    snprintf(config, sizeof config, "%s/config", prof), mkdir(config, 0755);
    snprintf(f, sizeof f, "%s/mimeapps.list", config);
    put(f, "[Default Applications]\ntext/plain=org.gnome.TextEditor.desktop\n\n[Added Associations]\nimage/png=eog.desktop;\n");
    setenv("PICONET_LOCALAPPDATA", prof, 1), setenv("PICONET_DOCUMENTS", prof, 1);
    snprintf(p, sizeof p, "%s/mnt/usr/share/icons/hicolor/256x256/apps/piconet.png", d);
    s = app_classes_xdg(p, 1);
    CHECK(s && !strcmp(app_classes_where(s), data), "the body's folder %s", s ? app_classes_where(s) : "(none)");
    if (!s)
        return;
    CHECK(app_types_claim(s, &A) == 4 && !app_classes_failed(s), "claim into the folders");
    app_classes_free(s);   /* (update-mime-database and update-desktop-database, waited for) */
    snprintf(f, sizeof f, "%s/applications/piconet.desktop", data);
    CHECK(has(f, exec), "%s", f);
    snprintf(f, sizeof f, "%s/mime/packages/piconet.xml", data);
    CHECK(has(f, "*.fzmode"), "%s", f);
    snprintf(f, sizeof f, "%s/icons/hicolor/256x256/apps/piconet.png", data);
    CHECK(has(f, "PNG picture"), "%s", f);
    snprintf(f, sizeof f, "%s/mimeapps.list", config);
    CHECK(has(f, "text/plain=org.gnome.TextEditor.desktop\n") && has(f, "application/x-piconet-replay=piconet.desktop\n") &&
              has(f, "[Added Associations]\nimage/png=eog.desktop;\n"), "mimeapps.list kept and ours added");
    char tool[1100];
    if (access("/usr/bin/update-mime-database", X_OK) == 0) {
        snprintf(f, sizeof f, "%s/mime/application/x-piconet-replay.xml", data);
        CHECK(has(f, "*.fzrp"), "update-mime-database's output %s", f);
    } else
        printf("(no update-mime-database: its output not checked)\n");
    (void)tool;
    s = app_classes_xdg(p, 1);
    CHECK(app_types_claim(s, &A) == 0, "the next start writes nothing");
    CHECK(app_types_release(s, image) == 2, "release");
    app_classes_free(s);
    snprintf(f, sizeof f, "%s/applications/piconet.desktop", data);
    CHECK(!has(f, NULL), "the .desktop removed");
    snprintf(f, sizeof f, "%s/icons/hicolor/256x256/apps/piconet.png", data);
    CHECK(!has(f, NULL), "the icon removed");
    snprintf(f, sizeof f, "%s/mime/packages/piconet.xml", data);
    CHECK(!has(f, NULL), "the MIME package removed");
    snprintf(f, sizeof f, "%s/mimeapps.list", config);
    CHECK(has(f, "text/plain=org.gnome.TextEditor.desktop\n") && !has(f, "piconet") && has(f, "image/png=eog.desktop;"),
          "mimeapps.list: only our lines gone");
    unsetenv("PICONET_LOCALAPPDATA"), unsetenv("PICONET_DOCUMENTS"), unsetenv("APPDIR"), unsetenv("APPIMAGE");
}
#endif
