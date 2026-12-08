# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Mode files made wrong on purpose, for the gate: each variant is a seed file with one to three changes (a line deleted,
doubled or moved, a token deleted, swapped with the next or replaced, a number made extreme, a character put in, the
file cut short). The same seed number gives the same variants.

    python3 -I fuzz.py SEED COUNT OUTDIR FILE...      writes OUTDIR/fuzz-NNNN.fzmode, prints their paths"""
import os
import random
import re
import sys

TOKEN = re.compile(r'"(?:[^"\\\n]|\\.)*"|[A-Za-z_][A-Za-z_0-9]*|[0-9][0-9.]*(?:[a-z%]+)?|\.\.|==|!=|<=|>=|[+\-*/]=|\S')
NUMBERS = ["0", "-1", "1", "2147483647", "2147483648", "-2147483648", "99999999999999999999", "1.5", "0.0", "1e40",
           "3.4028235e38", "0x7FFFFFFF", "0xFFFFFFFF", "65536", "255", "256", "30", "31", "64", "65", "0.5s", "10min", "1000 km/h"]
CHARS = list("{}()[];,.=<>+-*/%&\"#\n\t ") + ["é", "×", "\U0001F600", " ", "\\", "0", "a"]


def tokens(text):
    return [(m.start(), m.end()) for m in TOKEN.finditer(text)]


def mutate(text, rng):
    lines = text.split("\n")
    kind = rng.randrange(10)
    if kind == 0 and len(lines) > 1:
        del lines[rng.randrange(len(lines))]
        return "\n".join(lines)
    if kind == 1 and lines:
        i = rng.randrange(len(lines))
        lines.insert(i, lines[i])
        return "\n".join(lines)
    if kind == 2 and len(lines) > 1:
        i, j = rng.randrange(len(lines)), rng.randrange(len(lines))
        lines[i], lines[j] = lines[j], lines[i]
        return "\n".join(lines)
    spans = tokens(text)
    if not spans:
        return text + rng.choice(CHARS)
    if kind == 3:
        a, b = rng.choice(spans)
        return text[:a] + text[b:]
    if kind == 4 and len(spans) > 1:
        i = rng.randrange(len(spans) - 1)
        (a, b), (c, d) = spans[i], spans[i + 1]
        return text[:a] + text[c:d] + text[b:c] + text[a:b] + text[d:]
    if kind == 5:
        a, b = rng.choice(spans)
        c, d = rng.choice(spans)
        return text[:a] + text[c:d] + text[b:]
    if kind == 6:
        numbers = [s for s in spans if text[s[0]].isdigit()]
        a, b = rng.choice(numbers or spans)
        return text[:a] + rng.choice(NUMBERS) + text[b:]
    if kind == 7:
        at = rng.randrange(len(text) + 1)
        return text[:at] + rng.choice(CHARS) + text[at:]
    if kind == 8:
        return text[:rng.randrange(len(text) + 1)]
    # a block's or a rule's line twice over: a name declared twice, a rule doubled
    a, b = rng.choice(spans)
    return text[:b] + " " + text[a:b] + text[b:]


def main(argv):
    seed, count, out = int(argv[1]), int(argv[2]), argv[3]
    files = sorted(argv[4:])
    seeds = []
    for f in files:
        with open(f, encoding="utf-8-sig") as h:
            seeds.append(h.read())
    rng = random.Random(seed)
    os.makedirs(out, exist_ok=True)
    for n in range(count):
        text = rng.choice(seeds)
        for _ in range(1 + rng.randrange(3)):
            text = mutate(text, rng)
        path = os.path.join(out, f"fuzz-{n:04d}.fzmode")
        with open(path, "w", encoding="utf-8", newline="") as h:
            h.write(text)
        print(path)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
