/* app_report.h: the start report. Every unit of the program says what it decided at the start and why, at the moment
 * and in the place it decides (never a second copy of the decision): one row each, kept in a small fixed table and
 * written as one log line `start: UNIT: DECIDED: WHY` in EVERY run, driver or not, so that no unit is ever switched off
 * without a word in the log again (the updates and Discord status were, until native/r070-fix-a). The driver's `report`
 * command reads the table (app_report_json; port/native/driver/PROTOCOL.md "The start report").
 *
 * Units (PROTOCOL.md): run window sound pads disc paths layout updates discord lobby mods driver. A row never holds a
 * secret or a whole settings value (the player's key, a server address): it says "official" or "custom".
 *
 * Safe from any thread: a row is claimed by an atomic counter, written by its caller alone and then published (a
 * release store); readers take only published rows. Its log line is written once, by whichever of the caller and
 * app_report_log_ready gets it first (an atomic exchange), so rows said before the log has its place (app_start_output)
 * are written then. Nothing is allocated: the table is static; a row past its size is counted and said once.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_REPORT_H
#define APP_REPORT_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
#if defined(__cplusplus) && defined(_WIN32)
#define APP_REPORT_ABI __attribute__((sysv_abi))   /* (a host unit's call into the program's: README-windows.md "Calls") */
#else
#define APP_REPORT_ABI
#endif

/* a row: UNIT (a word of the list above), DECIDED (a few words: "on", "off", "hidden", "official" ...), WHY (formatted,
 * bounded: what said so, by the variable, word, setting or rule and its value) */
void app_report(const char *unit, const char *decided, const char *why_fmt, ...) __attribute__((format(printf, 3, 4)));
/* the same, WHY as it is (C++ units: no variadic call across the ABI line) */
APP_REPORT_ABI void app_report_text(const char *unit, const char *decided, const char *why);
/* the log has its place now (app_main.c, after app_start_output): the rows said before it are written, every later
 * row at once */
void app_report_log_ready(void);
/* the published rows as a JSON array `[{"unit":..,"decided":..,"why":..,"at":"start"|"first frame"},...]` into OUT
 * (CAP bytes, always ended by NUL when CAP > 0); returns the length the whole array needs (>= CAP: cut, still valid
 * JSON only when it fit) */
size_t app_report_json(char *out, size_t cap);
/* how many rows are published */
int app_report_rows(void);

#ifdef __cplusplus
}
#endif
#endif
