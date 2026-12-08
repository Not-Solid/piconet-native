#!/usr/bin/env python3
"""piccmp.py: a native picture against the recomp's of the same frame (README.md, "The check").

    piccmp.py REF NATIVE [--side F.png] [--diff F.png] [--name NAME] [--scale K]

REF and NATIVE are pictures of one size (PPM or PNG). Per pixel the largest channel difference (0..255) is taken; the
line printed is the status board's:

    NAME  equal 97.12%  within 2/255 98.40%  over 16/255 0.85%  mean 0.71  max 255  PSNR 38.2 dB  -> CLOSE

equal: every channel the same; within 2/255: a renderer's rounding; over 16/255: a visible difference. The verdict:
SAME (all equal), CLOSE (within 2/255 for 99% and over 16/255 for under 0.5% of the pixels), DIFFERS otherwise.
--side writes REF | NATIVE | the difference (bright: larger), scaled by 1/K (default 2) for a small file;
--diff writes the difference alone at full size. Exact pixels are not expected across renderers; the same renderer
(Aurora) draws both here, so a difference is the stream's (the drawing's), not a renderer's.
SPDX-License-Identifier: MPL-2.0
This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""
from __future__ import annotations

import argparse
import math
import sys

from PIL import Image, ImageChops


def verdict(equal: float, within2: float, over16: float) -> str:
    if equal >= 100.0:
        return "SAME"
    if within2 >= 99.0 and over16 < 0.5:
        return "CLOSE"
    return "DIFFERS"


def compare(ref: Image.Image, nat: Image.Image) -> dict:
    if ref.size != nat.size:
        raise SystemExit(f"piccmp: sizes differ: {ref.size} and {nat.size}")
    diff = ImageChops.difference(ref.convert("RGB"), nat.convert("RGB"))
    r, g, b = diff.split()
    worst = ImageChops.lighter(ImageChops.lighter(r, g), b)       # per pixel, the largest channel difference
    hist = worst.histogram()
    n = ref.size[0] * ref.size[1]
    sq = sum(hist[v] * v * v for v in range(256))
    # PSNR over all three channels
    se = 0
    for ch in (r, g, b):
        h = ch.histogram()
        se += sum(h[v] * v * v for v in range(256))
    mse = se / (3 * n)
    return {
        "equal": 100.0 * hist[0] / n,
        "within2": 100.0 * sum(hist[:3]) / n,
        "over16": 100.0 * sum(hist[17:]) / n,
        "mean": sum(hist[v] * v for v in range(256)) / n,
        "rms": math.sqrt(sq / n),
        "max": max(v for v in range(256) if hist[v]),
        "psnr": float("inf") if mse == 0 else 10 * math.log10(255 * 255 / mse),
        "worst": worst,
    }


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("ref")
    ap.add_argument("native")
    ap.add_argument("--side")
    ap.add_argument("--diff")
    ap.add_argument("--name", default="frame")
    ap.add_argument("--scale", type=int, default=2)
    a = ap.parse_args(argv)
    ref = Image.open(a.ref).convert("RGB")
    nat = Image.open(a.native).convert("RGB")
    m = compare(ref, nat)
    v = verdict(m["equal"], m["within2"], m["over16"])
    psnr = "inf" if math.isinf(m["psnr"]) else f"{m['psnr']:.1f}"
    print(f"{a.name}  equal {m['equal']:.2f}%  within 2/255 {m['within2']:.2f}%  over 16/255 {m['over16']:.2f}%  "
          f"mean {m['mean']:.2f}  max {m['max']}  PSNR {psnr} dB  -> {v}")
    # the difference made visible: x4, clipped
    vis = m["worst"].point(lambda x: min(255, 4 * x)).convert("RGB")
    if a.diff:
        vis.save(a.diff)
    if a.side:
        w, h = ref.size
        k = max(1, a.scale)
        sw, sh = w // k, h // k
        out = Image.new("RGB", (3 * sw + 8, sh), (0, 0, 0))
        for i, im in enumerate((ref, nat, vis)):
            out.paste(im.resize((sw, sh), Image.BILINEAR), (i * (sw + 4), 0))
        out.save(a.side)
    return 0


if __name__ == "__main__":
    sys.exit(main())
