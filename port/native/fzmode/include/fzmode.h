/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* fzmode: the .fzmode game-mode compiler, a C++17 port of the protocol's C# compiler (external/protocol,
 * net/src/Online.Protocol/Modes), byte for byte: the same package, hash, share code, budget, errors and warnings
 * (tests/gate.sh holds it to the C# on every mode file and test source). A C entry point: no exception crosses it.
 *
 *   fzmode_result* r = fzmode_compile(text, length, NULL, NULL);
 *   if (fzmode_ok(r)) { size_t n; const uint8_t* package = fzmode_package(r, &n); ... }
 *   else for (size_t i = 0; i < fzmode_error_count(r); i++) { int line; puts(fzmode_error(r, i, &line, NULL)); }
 *   fzmode_free(r);
 */
#ifndef FZMODE_H
#define FZMODE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct fzmode_result fzmode_result;

/* The text a mode compiles with besides its own: asked for "std.fzmode", the standard library (the language has no
 * include of its own; the library is the one text a file is compiled with). Set *text and *length (UTF-8, valid until
 * fzmode_compile returns) and return 1; return 0 for the library this build carries (the C#'s embedded std.fzmode). */
typedef int (*fzmode_resolver)(void* user, const char* name, const char** text, size_t* length);

/* Compiles a mode file's text (UTF-8; a leading BOM is dropped and a byte that is not UTF-8 read as U+FFFD, as .NET's
 * File.ReadAllText reads it). resolver may be NULL. Returns NULL only when out of memory. */
fzmode_result* fzmode_compile(const char* source, size_t length, fzmode_resolver resolver, void* user);

/* 1: compiled (a package), 0: errors. */
int fzmode_ok(const fzmode_result* r);
/* The package (.fzmp) bytes; NULL with *length 0 when the file has an error. */
const uint8_t* fzmode_package(const fzmode_result* r, size_t* length);
/* The package's content hash (64 hex digits) and share code; "" when the file has an error. */
const char* fzmode_hash(const fzmode_result* r);
const char* fzmode_share_code(const fzmode_result* r);
/* The static budget: the operations a step at worst. */
int64_t fzmode_budget(const fzmode_result* r);
/* The errors (the compiler stops at the first: at most one) and warnings, each as the C# gives it, "line N: message";
 * *line is N (0: none) and *column 0 (the compiler counts lines only); either pointer may be NULL. An internal error
 * (what the C# would throw out of its compile: a bug) is an error "internal error: Type: message" at line 0. */
size_t fzmode_error_count(const fzmode_result* r);
const char* fzmode_error(const fzmode_result* r, size_t i, int* line, int* column);
size_t fzmode_warning_count(const fzmode_result* r);
const char* fzmode_warning(const fzmode_result* r, size_t i, int* line, int* column);
/* 1 when the error is an internal one. */
int fzmode_internal_error(const fzmode_result* r);
void fzmode_free(fzmode_result* r);

/* ---- the match start of a compiled mode (C#'s ModePackage.Start, ModeTerms): what offline practice needs ----
 * values: the parameters' values in the package's order (a real's bits), nvalues < 0 for the defaults; teams: each
 * seat's team, nteams < 0 for none (every seat its own). A string returned lives until the next call of the same
 * function on r, or fzmode_free. */

/* Why these values cannot start the mode (the C#'s ValuesRefusal); NULL: they can (or r did not compile). */
const char* fzmode_values_refusal(fzmode_result* r, const int32_t* values, ptrdiff_t nvalues);
/* The match file's setup.mode, as the launcher writes it (ModeStart.ToJson: {"package":base64,"hash",...}); NULL
 * when r did not compile or the values or teams are refused (fzmode_refusal(r) says why). */
const char* fzmode_start_json(fzmode_result* r, const int32_t* values, ptrdiff_t nvalues, const int32_t* teams, ptrdiff_t nteams);
/* The race's terms (ModeTerms.Of(mode, values).Rules()): a JSON object of the host rules a mode sets, by the rules'
 * names in their order ({"laps":3,"cpu-fill":1,...}); NULL when r did not compile. */
const char* fzmode_terms_rules_json(fzmode_result* r, const int32_t* values, ptrdiff_t nvalues);
/* The stat pack the mode races on these values (ModeTerms.Pack): its name; "" the disc's own stats (a mode that
 * names none, or `stats stock`); NULL when r did not compile. *from_file (may be NULL): 1 when the mode asks for the
 * host's own pack file (a parameter's "file" choice: the name is then ""). */
const char* fzmode_terms_pack(fzmode_result* r, const int32_t* values, ptrdiff_t nvalues, int* from_file);
/* The parameter whose choice says the mode's stat pack (ModeTerms.PackParam: `stats NAME` with a parameter's name);
 * -1: the mode states its pack itself, or none. */
int fzmode_terms_pack_param(fzmode_result* r);
/* 1: the mode's file states its pack itself (`stats "NAME"`, `stats stock`), whatever its parameters' values; 0: it
 * says none, or a parameter's choice says it (fzmode_terms_pack_param). A host with a stat pack setting of its own
 * (the native program's Stats) races its pack in the second case. */
int fzmode_terms_pack_stated(fzmode_result* r);
/* The laps on a course (LapsFor): -1 when the mode does not say. */
int fzmode_laps_for(fzmode_result* r, int course, const int32_t* values, ptrdiff_t nvalues);
/* The last refusal of fzmode_start_json, "" none. */
const char* fzmode_refusal(const fzmode_result* r);

/* ---- a package read back (C#'s ModePackage.Read with ModeCode.Check), as a match start's package is taken ----
 * fzmode_ok: taken; else fzmode_error(r, 0, ...) is the refusal, "Type: message" (InvalidDataException: ...).
 * A taken package gives fzmode_package (written again: the same bytes), fzmode_hash, fzmode_share_code and the
 * fzmode_start_json/terms calls as a compile does. */
fzmode_result* fzmode_read(const uint8_t* package, size_t length);

/* ---- the mode as a page shows it (the native program's Practice page): its name, its line, its parameters and the
 * courses and machines it races. Not the C#'s: plain reads of the compiled package's and ModeTerms' fields ---- */
const char* fzmode_name(const fzmode_result* r);    /* the mode "..." name; "" when r did not compile */
const char* fzmode_about(const fzmode_result* r);   /* its `about` line, "" none */
const char* fzmode_badge(const fzmode_result* r);   /* its `badge`, "" none */
/* A parameter (ModeParam): kind 0 number, 1 delay (steps, 60 a second), 2 switch, 3 choice; real 1 for a number of
 * reals (the cells are a binary32's bits); least, most, step and the default as the package's cells (with an `or` word
 * the most is that word's value, `or_word` its text, and top the last value before it); a choice's names through
 * fzmode_param_choice. The strings live as long as r. */
typedef struct fzmode_param_info {
    const char *name, *label, *or_word, *unit;
    int kind, real;
    int32_t least, most, top, step, value_default;
    int choices;
} fzmode_param_info;
size_t fzmode_param_count(const fzmode_result* r);
int fzmode_param(const fzmode_result* r, size_t i, fzmode_param_info* out);   /* 1, or 0 out of range */
const char* fzmode_param_choice(const fzmode_result* r, size_t i, int choice);  /* NULL out of range */
/* The courses the mode races on these values (ModeTerms Course, Courses): their numbers into out (up to max); returns
 * the count, 0 for every course (none named, or `courses all`). */
int fzmode_terms_courses(fzmode_result* r, const int32_t* values, ptrdiff_t nvalues, int32_t* out, int max);
/* The machines it allows (ModeTerms Machines): returns the count, -1 for every one; customs_off 1 when `customs off`. */
int fzmode_terms_machines(fzmode_result* r, const int32_t* values, ptrdiff_t nvalues, int32_t* out, int max, int* customs_off);

/* ---- what a custom lobby's host panel reads of a host's own mode file (the launcher's HostModeFile: the text as read,
 * a parameter as the protocol's ModeParam, ModeTerms' racers and course list). Plain reads, not a C# entry ---- */
/* The text compiled, as .NET's File.ReadAllText gives it (the BOM dropped, a byte that is not UTF-8 as U+FFFD), and
 * its length in UTF-16 units (C#'s string.Length) into *units (may be NULL); "" when r is NULL. Lives as long as r. */
const char* fzmode_source(const fzmode_result* r, size_t* units);
/* A parameter's ModeType (0 int, 1 real, 2 bool, 3 seat, 4 seats, 5 vec) and its host rule's name ("" none); -1 and
 * NULL out of range. */
int fzmode_param_type(const fzmode_result* r, size_t i);
const char* fzmode_param_rule(const fzmode_result* r, size_t i);
/* ModeTerms.Racers on these values: 1 and its least and most (either pointer may be NULL), 0 the mode states none. */
int fzmode_terms_racers(fzmode_result* r, const int32_t* values, ptrdiff_t nvalues, int32_t* least, int32_t* most);
/* ModeTerms.Courses alone (not Course, a pinned one): the count into out (up to max), -1 when it is null. */
int fzmode_terms_course_list(fzmode_result* r, const int32_t* values, ptrdiff_t nvalues, int32_t* out, int max);

#ifdef __cplusplus
}
#endif

#endif
