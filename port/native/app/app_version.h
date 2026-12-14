/* app_version.h: the program's name, version and build, in one place (handbook/app.md "The start").
 *
 *   APP_NAME     the name players read: the window's, the messages', the log's first line
 *   APP_VERSION  the version: native is line 0.7 (net_lobby.cpp's hello says the line, APP_LINE)
 *   the build    the commit the program was built from (entry_cpu.c app_build_commit): stamped by the build into
 *                gen/app_build.g.h (tools/fastbuild.py build_stamp: `git rev-parse HEAD`, "+changes" when the tree had
 *                edits); the same commit gives the same text, so a clean tree's build is reproducible
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_VERSION_H
#define APP_VERSION_H

#define APP_NAME "Piconet"
#define APP_VERSION "0.7.60"
#define APP_LINE "0.7"
/* what a recording says ran the game (fzgx::Host::Recorder's engine): "native" and "jit" are the recomp's (its module,
 * the emulator's JIT); this program is the game's code compiled from the decomp */
#define APP_ENGINE "decomp"

#ifdef __cplusplus
extern "C" {
#endif
/* (entry_cpu.c: a unit of its own, compiled for any x86-64, outside the Windows ABI rewrite: a host function to every
 * caller, README-windows.md "Calls") */
const char *app_build_commit(void);   /* the commit, 40 hex digits (+ "+changes"), or "unknown" */
const char *app_build_short(void);    /* its first 12 digits (+ "+changes") */
/* "Piconet 0.7.0 (build 1a2b3c4d5e6f, Windows x86-64-v3)" (arm64 builds: "Linux arm64", "Android arm64"): the log's first line and --version's answer */
const char *app_build_line(void);
#ifdef __cplusplus
}
#endif
#endif
