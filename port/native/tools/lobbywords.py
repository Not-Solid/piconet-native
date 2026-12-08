#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""lobbywords.py: the lobby's words and clocks have one source (menu/menu_lobby_words.h; render1-vk140).

  python3 -I port/native/tools/lobbywords.py --gate    exit 1 when a lobby screen goes around the record:
    - a string literal that is one of the term table's words (menu_lobby_words.c s_terms, either form), outside that file;
    - a clock written by hand: a literal with "%d:%02d" (every lobby clock is lw_clock's m:ss), or "%d'%02d" outside a
      race time (a time with its thousandths, "%d'%02d\\"%03d", or a function named race_time: the race's own form);
    - lw_word() outside menu_lobby_words.c and the Discord card (app/app_presence.c);
    - a face decided outside ml_face (menu_lobby.c): "MO_AVATAR_SHOWN" read in a lobby screen anywhere but ml_face.
Run by build-fast.sh on every build (a failure stops it). Comments are taken out first. Standard library only.
"""
import os
import re
import sys

NATIVE = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
TABLE = 'menu/menu_lobby_words.c'
SCREENS = ['menu/menu_lobby.c', 'menu/menu_online.c', 'menu/menu_quick.c', 'menu/menu_custom.c', 'menu/menu_social.c',
           'menu/menu_vote.c', 'app/app_presence.c']
WORD_OK = {'app/app_presence.c'}
FACE_FILE, FACE_FN = 'menu/menu_lobby.c', 'ml_face'
RACE_TIME_FNS = {'race_time'}
FN = re.compile(r'^[A-Za-z_][\w \*]*?\b(\w+)\s*\(')


def uncommented(text):
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if c == '"' or c == "'":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == '\\' else 1
            out.append(text[i:j + 1])
            i = j + 1
        elif text.startswith('/*', i):
            j = text.find('*/', i + 2)
            j = n if j < 0 else j + 2
            out.append('\n' * text.count('\n', i, j))
            i = j
        elif text.startswith('//', i):
            j = text.find('\n', i)
            i = n if j < 0 else j
        else:
            out.append(c)
            i += 1
    return ''.join(out)


LIT = re.compile(r'"((?:[^"\\\n]|\\.)*)"')


def main():
    table = uncommented(open(os.path.join(NATIVE, TABLE), encoding='utf-8').read())
    terms = set()
    for m in re.finditer(r'\[LW_\w+\]\s*=\s*\{"([^"]*)",\s*"([^"]*)"\}', table):
        terms.update(t for t in m.groups() if t)
    if len(terms) < 10:
        print('lobbywords: FAIL: the term table was not read from %s' % TABLE)
        return 1
    bad = []
    for f in SCREENS:
        text = uncommented(open(os.path.join(NATIVE, f), encoding='utf-8').read())
        fn = None
        for ln, line in enumerate(text.split('\n'), 1):
            m = FN.match(line)
            if m and not line.rstrip().endswith(';') and m.group(1) not in ('if', 'for', 'while', 'switch', 'return'):
                fn = m.group(1)
            for m in LIT.finditer(line):
                s = m.group(1)
                if s in terms:
                    bad.append('%s:%d: the term "%s" written here, not taken from the record' % (f, ln, s))
                if "%d:%02d" in s or ("%d'%02d" in s and '%03d' not in s and fn not in RACE_TIME_FNS):
                    bad.append('%s:%d: a clock written by hand ("%s"): lw_clock' % (f, ln, s))
            if 'lw_word(' in line and f not in WORD_OK:
                bad.append('%s:%d: lw_word() outside the Discord card: take the record\'s word' % (f, ln))
            if 'MO_AVATAR_SHOWN' in line and not (f == FACE_FILE and fn == FACE_FN):
                bad.append('%s:%d: a face decided here (MO_AVATAR_SHOWN in %s): ml_face' % (f, ln, fn))
    for b in bad:
        print(b)
    print('lobbywords: %s: %d terms, %d screens%s' % ('FAIL' if bad else 'PASS', len(terms), len(SCREENS),
                                                     ', %d places around the record' % len(bad) if bad else ''))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main() if '--gate' in sys.argv[1:] else (print(__doc__) or 0))
