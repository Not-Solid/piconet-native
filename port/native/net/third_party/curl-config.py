#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""curl-config.py TEMPLATE VALUES OUT [--note TEXT] [--define NAME=VALUE ...]: curl's lib/curl_config-cmake.h.in filled in as CMake's
configure_file fills it, with the values a configured curl_config.h already holds (VALUES: the last one made here),
so curl's own CMake scripts never run on a downloaded tree (net/README.md, "The libraries").

  #cmakedefine NAME ...   -> VALUES' "#define NAME ..." line when VALUES defines NAME, else "/* #undef NAME */"
  #cmakedefine01 NAME     -> "#define NAME 0|1" as VALUES has it (0 when VALUES lacks it)
  ${SIZEOF_X_CODE}        -> VALUES' "#define SIZEOF_X ..." line (CMake's check_type_size output)
  other lines             -> as they are ("${..}"/"@..@" left in them are an error)

--define NAME=VALUE: a value decided here (a name new in the template, its probe read in curl's CMakeLists.txt),
taken before VALUES'. A name the template asks for that VALUES does not know is printed: it is undefined in OUT, and someone decides.
Check: given an older curl's template and the header CMake made from it, the output is that header's body again.

curl-config.py --win CONFIG_WIN32_H OUT [--note TEXT]: Windows. curl's own lib/config-win32.h (hand-made by curl for
MSVC's IDE projects) with its one guard taken out: since 8.17 it stops any compiler newer than MSVC 2013, where
CMake's configure would serve. The native program's clang targets MSVC 19.x, past every "_MSC_VER >= 1800" in it.
"""
import re
import sys


WIN_GUARD = ["#if !defined(_MSC_VER) || _MSC_VER > 1800",
             "#error This manual configuration requires MSVC 2010-2013 (IDE Project builds)",
             "#endif"]


def win(src, out, note):
    lines = open(src, encoding="utf-8").read().split("\n")
    for i in range(len(lines) - 2):
        if lines[i:i + 3] == WIN_GUARD:
            lines[i:i + 3] = ["/* (curl-config.py --win: the guard for MSVC 2010-2013 taken out; see its header) */"]
            break
    else:
        sys.exit("curl-config: %s has no guard as curl 8.23's: read it again before using it" % src)
    with open(out, "w", encoding="utf-8") as f:
        if note:
            f.write(note.rstrip("\n") + "\n")
        f.write("\n".join(lines))
    print("curl-config: %s (%d lines)" % (out, len(lines)))


def main():
    args = sys.argv[1:]
    note = None
    if "--note" in args:
        i = args.index("--note")
        note = args[i + 1]
        del args[i:i + 2]
    defines = {}
    while "--define" in args:
        i = args.index("--define")
        n, v = args[i + 1].split("=", 1)
        defines[n] = "#define %s %s" % (n, v)
        del args[i:i + 2]
    if args and args[0] == "--win":
        if len(args) != 3:
            sys.exit(__doc__)
        return win(args[1], args[2], note)
    if len(args) != 3:
        sys.exit(__doc__)
    template, values, out = args
    have = {}
    for line in open(values, encoding="utf-8"):
        m = re.match(r"#define (\w+)\b", line)
        if m:
            have.setdefault(m.group(1), line.rstrip("\n"))
    have.update(defines)
    seen_undef = set(re.findall(r"/\* #undef (\w+) \*/", open(values, encoding="utf-8").read()))
    lines, unknown = [], []
    for line in open(template, encoding="utf-8"):
        line = line.rstrip("\n")
        m = re.match(r"#cmakedefine01\s+(\w+)\s*$", line)
        if m:
            n = m.group(1)
            v = have.get(n)
            if v is None and n not in seen_undef:
                unknown.append(n)
            lines.append(v if v is not None else "#define %s 0" % n)
            continue
        m = re.match(r"#cmakedefine\s+(\w+)\b", line)
        if m:
            n = m.group(1)
            if n in have:
                lines.append(have[n])
            else:
                if n not in seen_undef:
                    unknown.append(n)
                lines.append("/* #undef %s */" % n)
            continue
        m = re.match(r"\$\{(SIZEOF_\w+)_CODE\}\s*$", line)
        if m:
            n = m.group(1)
            if n not in have:
                sys.exit("curl-config: VALUES has no %s (the template's ${%s_CODE})" % (n, n))
            lines.append(have[n])
            continue
        if "${" in line or re.search(r"@\w+@", line):
            sys.exit("curl-config: a substitution this script does not know: %s" % line)
        lines.append(line)
    with open(out, "w", encoding="utf-8") as f:
        if note:
            f.write(note.rstrip("\n") + "\n")
        f.write("\n".join(lines) + "\n")
    for n in unknown:
        print("curl-config: %s is new (not in VALUES): left undefined" % n)
    print("curl-config: %s (%d lines, %d names new)" % (out, len(lines), len(unknown)))


if __name__ == "__main__":
    main()
