#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""make_masks.py: the chat texts the mask is held to (tests/run.sh record): the launcher's own ChatMaskTests cases,
the server's ChatWordsTests texts, every term of the lists written each way WordList finds (and ways it must not),
and seeded random texts. One text a line, its UTF-8 in hex; Record chatmask writes what ChatMask.Of shows for each."""
import random
import re
import sys

HERE = sys.argv[1] if len(sys.argv) > 1 else "."
rng = random.Random(1115)

texts = [
    # Launcher.Tests ChatMaskTests.TheMaskCoversTheWordsAsWritten
    "what the fuck", "F U C K this", "you sp1c", "sh!tty boost", "nice cockpit, great class",
    "Scunthorpe hell damn", "こんにちは",
    # Online.Tests ChatWordsTests
    "you nigger", "NIGGER", "Nígger", "nіgger", "ｎｉｇｇｅｒ", "𝐧𝐢𝐠𝐠𝐞𝐫", "n​i​gger", "nïgger",
    "n1gg3r", "n!gg@", "niiiigggggerrrr", "n.i.g.g.e.r", "n i g g e r", "niggers everywhere", "go back, f a g",
    "$p!c", "white-power", "whitepower", "WHITE   POWER", "Sieg Heil", "Scunthorpe United won", "Niger and Nigeria",
    "don't snigger", "a raccoon and a cocoon", "Pakistan", "spicy food, spice", "the cockpit and the booster",
    "I love this course", "negro means black in Spanish", "good race everyone, gg", "is it a hit or a miss",
    "fagin's gang", "e.g. this one", "1.5 seconds faster", "going to.  see you", "gg wp", "lap 2. ok",
    "", " ", "a", "**", "motherfucker", "fuckfuckfuck", "f.u.c.k.i.n.g", "FuCkInG hell", "shit-head",
]

# the lists' terms, as chat_tables.inc carries them (the swear words, then the always-blocked words)
inc = open(f"{HERE}/../chat_tables.inc", encoding="utf-8").read()
terms = []
for name in ("kChatSwears", "kChatBlocked"):
    body = re.search(name + r'\[\] = R"CHATWORDS\((.*?)\)CHATWORDS"', inc, re.S).group(1)
    for line in body.split("\n"):
        line = line.split("#", 1)[0].strip().lower()
        if line and line not in terms:
            terms.append(line)

LEET = {"a": "4@", "b": "8", "e": "3", "g": "96", "i": "1!|", "l": "1|", "o": "0", "s": "5$", "t": "7+", "u": "v",
        "z": "2"}
LOOK = {"a": "аáàâ", "c": "сç", "e": "еé", "o": "оöø", "p": "р", "x": "х", "y": "уý", "i": "іí", "n": "ñ", "u": "ü",
        "k": "к", "h": "һ", "s": "ѕ"}
FILL = ["", "the ", "you ", "lol ", "gg "]
TAIL = ["", " now", "!", " lol", "...", "s", "ing", "er"]


def leet(w):
    return "".join(rng.choice(LEET[c]) if c in LEET and rng.random() < 0.5 else c for c in w)


def look(w):
    return "".join(rng.choice(LOOK[c]) if c in LOOK and rng.random() < 0.4 else c for c in w)


def fullwidth(w):
    return "".join(chr(ord(c) - 0x21 + 0xFF01) if "!" <= c <= "~" else c for c in w)


def bold(w):
    return "".join(chr(0x1D41A + ord(c) - 97) if "a" <= c <= "z" else c for c in w)


for t in terms:
    core = t.strip("*")
    words = core.split(" ")
    variants = [core, core.upper(), core.title(), leet(core), look(core), fullwidth(core), bold(core),
                "".join(c * rng.randint(1, 3) for c in core),
                ".".join(core), "_".join(core), " ".join(core), "  ".join(core), "​".join(core),
                "".join(c + "́" if c.isalpha() and rng.random() < 0.3 else c for c in core),
                core + "s", core + "$", core + "z", core + "es", "mega" + core, core + "ing", "x" + core + "x",
                core[:-1] if len(core) > 3 else core + core, core.replace(" ", "-"), core.replace(" ", ""),
                core.replace(" ", " . "), core[0] + "." + core[1:]]
    for v in variants:
        texts.append(rng.choice(FILL) + v + rng.choice(TAIL))

POOL = ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789" "     .,!?-_@$|+*'\"#()"
        "аеорсухіАЕОРСУХ" "éèêëñçøåßæœþð" "́̈​­‍" "ｆｕｃｋ" "𝐟𝐮𝐜𝐤" "😀🏁" "日本語" "ⓕⓤ🅵")
for _ in range(3000):
    n = rng.randint(1, 60)
    texts.append("".join(rng.choice(POOL) for _ in range(n)))
# random texts with a term in them
for _ in range(1500):
    t = rng.choice(terms).strip("*")
    w = rng.choice([leet, look, lambda x: x, lambda x: " ".join(x), lambda x: x.upper()])(t)
    texts.append("".join(rng.choice(POOL) for _ in range(rng.randint(0, 20))) + w +
                 "".join(rng.choice(POOL) for _ in range(rng.randint(0, 20))))
# long lines (a chat line is 200 characters at most)
for t in terms[:20]:
    core = t.strip("*")
    texts.append((" ".join(core) + " ") * (200 // (2 * len(core) + 1) + 1))
    texts.append(("".join(c * 6 for c in core) + ".") * 3)

seen = set()
print("# make_masks.py: a text a line, UTF-8 in hex")
for t in texts:
    if t not in seen:
        seen.add(t)
        print(t.encode("utf-8").hex())
