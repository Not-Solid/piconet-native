#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""switches.py: the program's test switches, gathered from the source so the list in SWITCHES.md cannot rot.

  python3 -I port/native/driver/switches.py            the table's skeleton: every name, where it is read (file and
                                                       function), who uses it (scripts and handbook lines), and the
                                                       comment beside the read as a hint for "what it does"
  python3 -I port/native/driver/switches.py --check    exit 1 when a name read in the tree is missing from SWITCHES.md,
                                                       a row there names nothing the tree reads, or an environment
                                                       read takes a computed name this script does not know
  python3 -I port/native/driver/switches.py --count    the counts only (the ratchet's numbers)
  python3 -I port/native/driver/switches.py --gate     land.sh's gate "switches" (land-gates.txt): --check, and the
                                                       environment reads outside app/entry_cpu.c may not be more
                                                       than switches-reads.max says (the number may only go down:
                                                       a branch that retires a read lowers it in the same commit)

What it reads (the program's own units: port/native/app, menu, net, gfx; not their tools/, tests/ or third_party/):
- environment variables: `getenv("NAME")` / `std::getenv("NAME")`, the units' own readers that take a literal name
  (READERS below), and the reads whose name is computed (INDIRECT below: a new one fails --check until it is added);
- the command line's words: `strcmp(argv[i], "--word")` (and strncmp) in the same units.
Standard library only. Comments are taken out before the reads are looked for; a name in a comment is no read.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
NATIVE = os.path.normpath(os.path.join(HERE, '..'))
REPO = os.path.normpath(os.path.join(NATIVE, '..', '..'))
ROOTS = ['app', 'menu', 'net', 'gfx']
SKIP_DIRS = {'tools', 'tests', 'vectors', 'third_party', 'art', 'cursors'}   # (vectors: test programs, not units)
EXTS = ('.c', '.cpp', '.cc', '.h', '.hpp', '.inc', '.m', '.mm')
DOC = os.path.join(HERE, 'SWITCHES.md')
START_FILE = 'app/entry_cpu.c'   # the start's latch: where the review's one start plan would read the environment
MAX_FILE = os.path.join(HERE, 'switches-reads.max')   # --gate: the most environment reads outside START_FILE

# the units' own readers whose arguments are the names (file relative to port/native, function names)
READERS = {
    'app/app_paths.c': ['env'],
    'menu/menu.c': ['env_once'],
    'app/entry_cpu.c': ['env_on', 'env_text', 'secret_take'],
    'app/app_core.cpp': ['EnvironmentBefore', 'value', 'number'],
    'app/app_input.c': ['virt_attach'],
}
# reads with a computed name: (file, the call's text as written) -> the names it reads
INDIRECT = {
    ('app/app_input.c', 'getenv(name)'): ['FZGX_PAD2', 'FZGX_PAD3', 'FZGX_PAD4'],    # snprintf "FZGX_PAD%d", i + 2
    ('app/app_input.c', 'getenv(script_var)'): [],      # virt_attach's: its callers' literals (READERS)
    ('app/app_input.c', 'getenv(type_var)'): [],
    ('app/app_original.c', 'getenv(SPAWN)'): ['APP_ORIGINAL_SPAWN'],                 # static const char SPAWN[]
    ('app/app_core.cpp', 'std::getenv(name)'): [],      # EnvironmentBefore's: its callers' literals (READERS)
    ('app/app_core.cpp', 'std::getenv(sw.name.c_str('): [],   # SetSwitches: Aurora's own switches (Aurora reads them)
    ('app/app_paths.c', 'getenv(name)'): [],            # env(): its callers' literals (READERS)
    ('menu/menu.c', 'getenv(name)'): [],                # env_once(): its callers' literals (READERS)
    ('app/entry_cpu.c', 'GetEnvironmentVariableA(name'): [],     # env_text(): its callers' literals (READERS)
}
# a name in Aurora's switches lambda is Aurora's (aurora::Switches hands the lambda each name it reads)
LAMBDA_READS = re.compile(r'\[\]\s*\(\s*const\s+char\s*\*\s*name\s*\)\s*\{\s*return\s+std::getenv\(name\);\s*\}')

NAME = re.compile(r'^[A-Z][A-Z0-9_]*$')
DIRECT = re.compile(r'\b(?:std::)?getenv\s*\(\s*"([^"\\]+)"\s*\)')
ANY_ENV = re.compile(r'\b((?:std::)?getenv|GetEnvironmentVariableA)\s*\(([^)]*)\)?')
WORD = re.compile(r'\bstrn?cmp\s*\(\s*([A-Za-z_][\w\[\]\.\->+ ]*)\s*,\s*"(--?[a-z][a-z0-9-]*)"')
FUNC = re.compile(r'^(?![#\s}{/*])(?!(?:typedef|struct|enum|union|return|else|if|for|while|do|switch)\b)'
                  r'[^;=()]*?\b([A-Za-z_]\w*)\s*\([^;]*$')


def strip_comments(text):
    """the text with // and /* */ comments blanked (newlines kept, so lines keep their numbers); strings kept"""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if c == '"' or c == "'":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == '\\' else 1
            out.append(text[i:j + 1])
            i = j + 1
        elif text.startswith('//', i):
            j = text.find('\n', i)
            j = n if j < 0 else j
            out.append(' ' * (j - i))
            i = j
        elif text.startswith('/*', i):
            j = text.find('*/', i + 2)
            j = n if j < 0 else j + 2
            out.append(''.join('\n' if ch == '\n' else ' ' for ch in text[i:j]))
            i = j
        else:
            out.append(c)
            i += 1
    return ''.join(out)


def sources():
    for root in ROOTS:
        for d, dirs, files in os.walk(os.path.join(NATIVE, root)):
            dirs[:] = sorted(x for x in dirs if x not in SKIP_DIRS)
            for f in sorted(files):
                if f.endswith(EXTS):
                    yield os.path.relpath(os.path.join(d, f), NATIVE)


def function_at(lines, k):
    """the function the line k (0-based) is in: the nearest header above it that starts at column 0"""
    for j in range(k, -1, -1):
        m = FUNC.match(lines[j])
        if m and not lines[j].rstrip().endswith(';'):
            return m.group(1)
    return '-'


def hint(raw_lines, k):
    """the comment on the read's line, else the comment lines just above it, shortened"""
    line = raw_lines[k]
    for mark in ('/*', '//'):
        if mark in line:
            return line.split(mark, 1)[1].strip(' */')[:150]
    above = []
    for j in range(k - 1, max(-1, k - 4), -1):
        s = raw_lines[j].strip()
        if s.startswith(('/*', '*', '//')):
            above.insert(0, s.strip('/* '))
        else:
            break
    return ' '.join(above)[:150]


def gather():
    """{name: [(file, function, line, hint)]}, {word: [...]}, [problems]"""
    env, words, problems = {}, {}, []
    for rel in sources():
        with open(os.path.join(NATIVE, rel), encoding='utf-8', errors='replace') as f:
            raw = f.read()
        code = strip_comments(raw)
        lines, raw_lines = code.split('\n'), raw.split('\n')
        readers = READERS.get(rel, [])
        reader_re = re.compile(r'\b(' + '|'.join(map(re.escape, readers)) + r')\s*\(([^;{}]*)') if readers else None

        def add(table, name, k):
            table.setdefault(name, []).append((rel, function_at(lines, k), k + 1, hint(raw_lines, k)))

        for k, line in enumerate(lines):
            for m in DIRECT.finditer(line):
                add(env, m.group(1), k)
            for m in ANY_ENV.finditer(line):
                call = m.group(0)
                if DIRECT.match(call) or (m.group(1) == 'GetEnvironmentVariableA' and '"' in m.group(2)):
                    continue
                if LAMBDA_READS.search(line):
                    continue
                key = next((ck for (cf, ck) in INDIRECT if cf == rel and call.startswith(ck)), None)
                if key is None:
                    problems.append(f'{rel}:{k + 1}: an environment read with a computed name this script does not '
                                    f'know: {call.strip()} (add it to INDIRECT with the names it reads)')
                    continue
                for name in INDIRECT[(rel, key)]:
                    add(env, name, k)
            if reader_re:
                for m in reader_re.finditer(line):
                    for lit in re.findall(r'"([^"\\]*)"', m.group(2)):
                        if NAME.match(lit) and ('_' in lit or lit in ('HOME', 'PATH', 'DISPLAY', 'APPDIR', 'APPIMAGE')):
                            add(env, lit, k)
            for m in WORD.finditer(line):
                add(words, m.group(2), k)
    return env, words, problems


def users(names):
    """{name: [where it is used: a script or a handbook page, with the line]} from the tools, the driver and the docs"""
    places = []
    for d in ['port/native/app/tools', 'port/native/tools', 'port/native/driver', 'port/native/net/tests',
              'port/native/gfx/tools', 'handbook']:
        top = os.path.join(REPO, d)
        for dd, dirs, files in os.walk(top):
            dirs[:] = sorted(x for x in dirs if x not in ('__pycache__', 'vectors', 'record', 'menu-dev'))
            for f in sorted(files):
                path = os.path.join(dd, f)
                if f.endswith(('.sh', '.py', '.md', '.txt', '.cmd', '.tsv')) and path not in (DOC, os.path.abspath(__file__)) \
                        and os.sep + 'migrated' + os.sep not in path:
                    places.append(path)
    found = {n: [] for n in names}
    pat = re.compile(r'(?<![A-Za-z0-9_-])(' + '|'.join(sorted(map(re.escape, names), key=len, reverse=True)) + r')(?![A-Za-z0-9_])')
    for p in places:
        with open(p, encoding='utf-8', errors='replace') as f:
            for k, line in enumerate(f, 1):
                for m in pat.finditer(line):
                    lst = found[m.group(1)]
                    where = f'{os.path.relpath(p, REPO)}:{k}'
                    if len(lst) < 4 and not any(x.startswith(os.path.relpath(p, REPO) + ':') for x in lst):
                        lst.append(where)
    return found


def doc_names():
    """the names SWITCHES.md's table gives (under "## The table": the first cell of each row, in backticks)"""
    if not os.path.isfile(DOC):
        return set()
    got, inside = set(), False
    with open(DOC, encoding='utf-8') as f:
        for line in f:
            if line.startswith('## '):
                inside = line.strip() == '## The table'
            m = re.match(r'\|\s*`([^`]+)`\s*\|', line)
            if inside and m:
                got.add(m.group(1))
    return got


def main(argv):
    env, words, problems = gather()
    if '--count' in argv:
        reads = sum(len(v) for v in env.values())
        app = sum(1 for n in env if n.startswith('APP_'))
        out_names = {n for n, r in env.items() if any(f != START_FILE for f, *_ in r)}
        out_reads = sum(1 for r in env.values() for f, *_ in r if f != START_FILE)
        print(f'environment: {len(env)} names ({app} APP_*), {reads} reads; command line: {len(words)} words; '
              f'computed names unknown: {len(problems)}; outside {START_FILE}: {len(out_names)} names, {out_reads} reads')
        return 0
    if '--gate' in argv:   # land.sh's gate "switches": --check, and the reads outside the start's latch may only go down
        rc = main(['--check'])
        out_reads = sum(1 for r in env.values() for f, *_ in r if f != START_FILE)
        try:
            with open(MAX_FILE, encoding='ascii') as f:
                most = int(f.read().split()[0])
        except (OSError, ValueError, IndexError):
            print(f'switches: {MAX_FILE} must hold one number (the most environment reads outside {START_FILE})')
            return 1
        if out_reads > most:
            print(f'switches: FAILED: {out_reads} environment reads outside {START_FILE}, the most allowed is {most} '
                  f'({os.path.relpath(MAX_FILE, REPO)}): a new getenv. Read it in the start, or retire another read; the number '
                  'may only go down')
            return 1
        if out_reads < most:
            print(f'switches: {out_reads} environment reads outside {START_FILE}, fewer than the {most} allowed: lower '
                  f'{os.path.relpath(MAX_FILE, REPO)} to {out_reads} in this branch, so the count stays down')
        else:
            print(f'switches: {out_reads} environment reads outside {START_FILE}, the most allowed')
        return rc
    if '--check' in argv:
        have = doc_names()
        tree = set(env) | set(words)
        missing = sorted(tree - have)
        stale = sorted(have - tree)
        for p in problems:
            print('switches: ' + p)
        for n in missing:
            r = (env.get(n) or words.get(n))[0]
            print(f'switches: {n} is read at {r[0]}:{r[2]} ({r[1]}) and has no row in SWITCHES.md')
        for n in stale:
            print(f'switches: SWITCHES.md has a row for {n}, which nothing in the tree reads now (take it out)')
        ok = not (problems or missing or stale)
        print(f'switches: {"ok" if ok else "FAILED"}: {len(env)} environment names, {len(words)} command-line words, '
              f'{len(have)} rows in SWITCHES.md')
        return 0 if ok else 1
    use = users(list(env) + list(words))
    print('| Name | Read at (file: function) | Users | Hint (the comment at the read) |')
    print('|---|---|---|---|')
    for table in (env, words):
        for n in sorted(table):
            where = '; '.join(sorted({f'{f}: {fn}' for f, fn, _, _ in table[n]}))
            h = next((x[3] for x in table[n] if x[3]), '')
            print(f'| `{n}` | {where} | {", ".join(use[n]) or "-"} | {h.replace("|", "/")} |')
    for p in problems:
        print('switches: ' + p, file=sys.stderr)
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
