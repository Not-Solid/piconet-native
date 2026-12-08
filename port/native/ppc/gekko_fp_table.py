#!/usr/bin/env python3
# gekko_fp_table.py: writes gekko_fp_table.h, the tables of gekko_fp.h's two estimates (frsqrte, fres), from the
# processor's recorded outputs in vectors/frsqrte_index.tsv and vectors/fres_index.tsv (every value of the input bits
# each estimate reads; vectors/README.md).
#
#   python3 -I port/native/ppc/gekko_fp_table.py          writes the header beside this script
#   python3 -I port/native/ppc/gekko_fp_table.py --check  exits 1 when the header in the tree is not what it writes
#
# What the data shows (and what this script proves on every row before it writes anything):
#   frsqrte: the 65,536 inputs (the exponent's lowest bit, then the top 15 fraction bits) fall in 32 blocks of 2,048;
#            inside a block the output's fraction is exactly  first - step * k  in units of 2^26 of the fraction
#            (k the input's place in its block: its fraction bits 37..47).
#   fres:    the 32,768 inputs (the top 15 fraction bits) fall in 32 blocks of 1,024; inside a block the output's
#            fraction, in units of 2^29 (a single's last place), is  (2 * first - step * k) >> 1:  the step is in
#            half places and the half is dropped (k: fraction bits 37..46).
# So each table is 32 words, one a block: the low 52 bits are the block's first output fraction as it stands in the
# double, the top 12 bits its step (frsqrte: units of 2^26; fres: units of 2^28, half the single's place).
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
FRAC = (1 << 52) - 1


def rows(name):
    out = []
    with open(os.path.join(HERE, "vectors", name)) as f:
        for line in f:
            if line.startswith("#") or not line.strip():
                continue
            a, b = line.split()[:2]
            out.append((int(a, 16), int(b, 16)))
    return out


def fail(why):
    sys.exit("gekko_fp_table.py: " + why)


def blocks(data, size, step_unit, value):
    """One word a block: the first output's fraction | the step << 52. value(word, k) must give every row."""
    words = []
    for b in range(len(data) // size):
        block = data[b * size:(b + 1) * size]
        first = block[0][1] & FRAC
        step = ((block[0][1] & FRAC) - (block[1][1] & FRAC)) // step_unit
        if step_unit == 1 << 28:  # fres: the step in half places; the second row drops ceil(step / 2) places
            cands = [s for s in (step - 1, step) if all(value(first | s << 52, k) == (block[k][1] & FRAC)
                                                        for k in range(size))]
            if not cands:
                fail("fres block %d: no step fits every row" % b)
            step = cands[0]
        word = first | step << 52
        if not 0 <= step < 1 << 12:
            fail("block %d: step %d does not fit 12 bits" % (b, step))
        for k, (_, out) in enumerate(block):
            if value(word, k) != out & FRAC:
                fail("block %d row %d: the block's rule does not give the recorded output" % (b, k))
        words.append(word)
    return words


def main():
    rsq = rows("frsqrte_index.tsv")
    rec = rows("fres_index.tsv")
    if len(rsq) != 65536 or len(rec) != 32768:
        fail("expected 65,536 and 32,768 rows, read %d and %d" % (len(rsq), len(rec)))
    # the inputs are every index in order, as the files' headers say; the outputs' exponents are the code's
    for i, (inp, out) in enumerate(rsq):
        if (inp >> 37) & 0xFFFF != i or inp & ((1 << 37) - 1) or inp >> 53 != 0x1FF:
            fail("frsqrte_index.tsv row %d is not index %d" % (i, i))
        if out >> 52 != (3068 - (inp >> 52)) >> 1:
            fail("frsqrte_index.tsv row %d: its exponent is not (3068 - E) >> 1" % i)
    for i, (inp, out) in enumerate(rec):
        if (inp >> 37) & 0x7FFF != i or inp & ((1 << 37) - 1) or inp >> 52 != 0x3FF:
            fail("fres_index.tsv row %d is not index %d" % (i, i))
        if out >> 52 != 2045 - (inp >> 52):
            fail("fres_index.tsv row %d: its exponent is not 2045 - E" % i)

    rsq_words = blocks(rsq, 2048, 1 << 26, lambda w, k: (w & FRAC) - ((w >> 52) * k << 26))
    rec_words = blocks(rec, 1024, 1 << 28, lambda w, k: ((w & FRAC) - ((w >> 52) * k << 28)) & 0xFFFFFE0000000)

    def table(name, words):
        lines = ["static const uint64_t %s[32] = {" % name]
        for i in range(0, 32, 4):
            lines.append("    " + " ".join("0x%016XULL," % w for w in words[i:i + 4]))
        lines.append("};")
        return "\n".join(lines)

    text = "\n".join([
        "/* gekko_fp_table.h: WRITTEN BY gekko_fp_table.py from vectors/frsqrte_index.tsv and vectors/fres_index.tsv (the",
        " * processor's recorded outputs); do not edit, run the script. One word a block of inputs: the low 52 bits the",
        " * block's first output fraction in place, the top 12 bits its step (gekko_fp_table.py says the rule; gekko_fp.h",
        " * reads them). Included by gekko_fp.h only.",
        " * SPDX-License-Identifier: MPL-2.0",
        " * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not",
        " * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */",
        "#ifndef GEKKO_FP_TABLE_H",
        "#define GEKKO_FP_TABLE_H",
        "#include <stdint.h>",
        "",
        "/* frsqrte: block = (exponent bit 0, fraction bits 51..48); step in units of 2^26 */",
        table("gekko_frsqrte_blocks", rsq_words),
        "",
        "/* fres: block = fraction bits 51..47; step in units of 2^28 (half a single's place) */",
        table("gekko_fres_blocks", rec_words),
        "",
        "#endif",
        "",
    ])
    path = os.path.join(HERE, "gekko_fp_table.h")
    if "--check" in sys.argv[1:]:
        with open(path) as f:
            if f.read() != text:
                fail("gekko_fp_table.h is not what the vectors give: run port/native/ppc/gekko_fp_table.py")
        print("gekko_fp_table.h: the same as the vectors give (32 + 32 blocks, 98,304 rows)")
        return
    with open(path, "w") as f:
        f.write(text)
    print("wrote %s (32 + 32 blocks, every one of 98,304 rows checked)" % path)


main()
