#!/usr/bin/env python3
"""hrtf_grid.py D1.zip OUT.h [--report] [--taps N]: the headphones' head-related filters (render.c "Headphones",
surround-2) from the SADIE II database's dummy head D1 (Neumann KU100), its 48 kHz HRIRs (D1.zip's
D1/D1_HRIR_WAV/48K_24bit, 256 taps, two channels: left ear, right ear), read straight from the archive.

SADIE II: University of York, Copyright 2018, Apache License 2.0 (zenodo.org/records/12092466; Armstrong, Thresh,
Murphy, Kearney, "A Perceptual Evaluation of Individual and Non-Individual HRTFs: A Case Study of the SADIE II
Database", Applied Sciences 8(11) 2029, 2018, doi:10.3390/app8112029). The table this writes is a modified form of
those measurements (the changes below); THIRD-PARTY-NOTICES.md says so.

Method (sources: Kulkarni, Isabelle, Colburn, JASA 105(5) 1999 and Plogsties et al., AES 108 2000: a minimum-phase
response plus the right broadband delay is heard as the measured one; Andreopoulou and Katz, JASA 142(2) 2017: the
between-ears time difference best estimated by the first onset at -30 dB of the responses low-passed at 3 kHz;
Larcher, Jot, Vandernoot, AES 105 1998: diffuse-field equalisation for headphones and many listeners; Minnaar et al.,
JAES 53(10) 2005 and Arend et al. 2023: a few degrees of grid with time-aligned responses interpolate inaudibly):
  1. a grid of directions: the rings ELEVATIONS (degrees, + up), 72 azimuths each (5 degrees), and the two poles;
  2. for each direction and ear the onset: the response low-passed at 3 kHz, 8 times oversampled, the first sample at
     -30 dB of its peak; the between-ears time difference ITD = onset(left) - onset(right), in 48 kHz samples
     (+: the left ear later, the source on the right);
  3. the diffuse-field equaliser: the two ears' power averaged over the sphere (each ring weighted by its solid
     angle), smoothed to a third of an octave, taken out (minimum phase, limited to -20..+12 dB, flat above 18 kHz),
     so the sphere's average reaches the two ears with the power of a centred dry stereo sound (1);
  4. each ear's response, equalised, made minimum phase (real cepstrum, 1024 points) and cut to TAPS taps with a
     raised-cosine end over the last 8: the renderer applies it after the ear's own delay (render.c).
The report checks: energy kept by the cut, the equaliser's flatness, the ITD along the horizon, and the error of
the renderer's interpolation (bilinear on the grid) against measured directions between grid points.
Pure Python (no libraries), run once (a few minutes); the table is checked in. Run with python3 -I.
SPDX-License-Identifier: MPL-2.0
This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""
import cmath
import math
import re
import struct
import sys
import zipfile

RATE = 48000
NFFT = 1024
ELEVATIONS = [-81.0, -64.8, -54.0, -45.0, -35.3, -25.0, -15.0, 0.0, 15.0, 25.0, 35.3, 45.0, 54.0, 64.8, 75.0]
AZ_STEP = 5
NAZ = 360 // AZ_STEP
PREFIX = "D1/D1_HRIR_WAV/48K_24bit/"


def read_wav(b):
    assert b[:4] == b"RIFF" and b[8:12] == b"WAVE"
    i, fmt, data = 12, None, None
    while i + 8 <= len(b):
        cid, n = b[i:i + 4], struct.unpack("<I", b[i + 4:i + 8])[0]
        body = b[i + 8:i + 8 + n]
        if cid == b"fmt ":
            fmt = struct.unpack("<HHIIHH", body[:16])
        elif cid == b"data":
            data = body
        i += 8 + n + (n & 1)
    tag, ch, rate, _, align, bits = fmt
    assert ch == 2 and rate == RATE and bits == 24, (ch, rate, bits)
    out = ([], [])
    for k in range(0, len(data) - align + 1, align):
        for c in range(2):
            out[c].append(int.from_bytes(data[k + 3 * c:k + 3 * c + 3], "little", signed=True) / 8388608.0)
    return out


_tw = {}


def fft(x, inv=False):
    """iterative radix-2 FFT of a list of complex (length a power of two)"""
    n = len(x)
    a = list(x)
    j = 0
    for i in range(1, n):
        bit = n >> 1
        while j & bit:
            j ^= bit
            bit >>= 1
        j |= bit
        if i < j:
            a[i], a[j] = a[j], a[i]
    s = 1 if inv else -1
    m = 2
    while m <= n:
        key = (m, s)
        if key not in _tw:
            _tw[key] = [cmath.exp(s * 2j * math.pi * k / m) for k in range(m // 2)]
        w = _tw[key]
        h = m // 2
        for st in range(0, n, m):
            for k in range(h):
                t = w[k] * a[st + k + h]
                u = a[st + k]
                a[st + k], a[st + k + h] = u + t, u - t
        m <<= 1
    if inv:
        a = [v / n for v in a]
    return a


def spectrum(h, n=NFFT):
    return fft([complex(v) for v in h] + [0j] * (n - len(h)))


def minphase_from_mag(mag):
    """a minimum-phase spectrum (NFFT bins) of the magnitude `mag` (bins 0..NFFT/2), by the real cepstrum"""
    full = mag + mag[-2:0:-1]
    c = fft([complex(math.log(max(v, 1e-9))) for v in full], True)
    w = [0.0] * NFFT
    w[0] = c[0].real
    for k in range(1, NFFT // 2):
        w[k] = 2 * c[k].real
    w[NFFT // 2] = c[NFFT // 2].real
    return [cmath.exp(v) for v in fft([complex(v) for v in w])]


def smooth_pow(p):
    """a power spectrum (bins 0..NFFT/2) averaged over a third of an octave"""
    out = []
    for k in range(NFFT // 2 + 1):
        if k == 0:
            out.append(p[0])
            continue
        lo, hi = max(1, int(k / 2 ** (1 / 6))), min(NFFT // 2, int(math.ceil(k * 2 ** (1 / 6))))
        out.append(sum(p[lo:hi + 1]) / (hi - lo + 1))
    return out


def onset(h, over=8, cut=3000.0, db=-30.0):
    """the first onset (48 kHz samples, fractional): the response low-passed at `cut` (a raised-cosine band edge from
    0.8 to 1.2 x cut), `over` times oversampled, the first sample at `db` of its peak (linear between samples)"""
    n = 512
    X = spectrum(h, n)
    m = n * over
    Y = [0j] * m
    for k in range(n // 2 + 1):
        f = k * RATE / n
        g = 1.0 if f <= 0.8 * cut else 0.0 if f >= 1.2 * cut else 0.5 + 0.5 * math.cos(math.pi * (f - 0.8 * cut) / (0.4 * cut))
        Y[k] = X[k] * g
        if 0 < k < n // 2:
            Y[m - k] = X[n - k] * g
    y = [v.real * over for v in fft(Y, True)]
    pk = max(abs(v) for v in y)
    th = pk * 10 ** (db / 20)
    for i in range(1, len(y)):
        if abs(y[i]) >= th:
            a0, a1 = abs(y[i - 1]), abs(y[i])
            fr = (th - a0) / (a1 - a0) if a1 > a0 else 0.0
            return (i - 1 + fr) / over
    return 0.0


def fmt_el(e):
    return ("%.1f" % e).replace(".", ",")


class Data:
    def __init__(self, zpath):
        self.z = zipfile.ZipFile(zpath)
        self.names = {}
        for x in self.z.namelist():
            if x.startswith(PREFIX) and x.endswith(".wav"):
                m = re.search(r"azi_([\d,]+)_ele_(-?[\d,]+)\.wav", x)
                self.names[(float(m.group(1).replace(",", ".")), float(m.group(2).replace(",", ".")))] = x
        self.sign = None

    def get(self, az, el):
        """(left, right) for our azimuth az (+ right, degrees) and elevation el (+ up)"""
        if self.sign is None:
            l, r = read_wav(self.z.read(self.names[(90.0, 0.0)]))
            self.sign = -1 if sum(v * v for v in l) > sum(v * v for v in r) else 1  # (files: 90 = left?)
        if abs(el) >= 89.9:
            key = (0.0, 90.0 if el > 0 else -90.0)
        else:
            key = (float((az * self.sign) % 360), el)
        return read_wav(self.z.read(self.names[key]))


def grid():
    """the directions in the table's order: the bottom pole, the rings (az 0, 5, .., 355 each: + right), the top pole"""
    g = [(0.0, -90.0)]
    for e in ELEVATIONS:
        for a in range(NAZ):
            g.append((float(a * AZ_STEP), e))
    g.append((0.0, 90.0))
    return g


def bilinear(az, el):
    """the renderer's interpolation (render.c hrtf_weights): [(grid index, weight)] for a direction"""
    az = az % 360.0
    rings = [-90.0] + ELEVATIONS + [90.0]
    el = max(-90.0, min(90.0, el))
    k = 0
    while k < len(rings) - 2 and el > rings[k + 1]:
        k += 1
    e0, e1 = rings[k], rings[k + 1]
    t = (el - e0) / (e1 - e0)
    out = []
    for ring, w in ((k, 1 - t), (k + 1, t)):
        if w <= 0:
            continue
        if ring == 0:
            out.append((0, w))
        elif ring == len(rings) - 1:
            out.append((1 + len(ELEVATIONS) * NAZ, w))
        else:
            base = 1 + (ring - 1) * NAZ
            a = az / AZ_STEP
            i0 = int(math.floor(a)) % NAZ
            f = a - math.floor(a)
            out.append((base + i0, w * (1 - f)))
            out.append((base + (i0 + 1) % NAZ, w * f))
    return out


def ring_weight(el):
    """the solid angle a ring of the grid stands for (its band between the midpoints to its neighbours), per direction"""
    rings = [-90.0] + ELEVATIONS + [90.0]
    i = rings.index(el)
    lo = (rings[i - 1] + el) / 2 if i > 0 else -90.0
    hi = (rings[i + 1] + el) / 2 if i < len(rings) - 1 else 90.0
    band = math.sin(math.radians(hi)) - math.sin(math.radians(lo))
    return band / (1 if abs(el) >= 89.9 else NAZ)


def band_db_spec(X, lo, hi):
    k0, k1 = int(lo * NFFT / RATE), int(hi * NFFT / RATE)
    return 10 * math.log10(sum(abs(X[k]) ** 2 for k in range(k0, k1 + 1)) / (k1 - k0 + 1) + 1e-20)


def main():
    zpath, out = sys.argv[1], sys.argv[2]
    report = "--report" in sys.argv
    taps = int(sys.argv[sys.argv.index("--taps") + 1]) if "--taps" in sys.argv else 64
    D = Data(zpath)
    G = grid()
    raw = [D.get(a, e) for a, e in G]
    sys.stderr.write("read %d directions\n" % len(G))
    specs = [(spectrum(l), spectrum(r)) for l, r in raw]
    # the diffuse-field equaliser
    acc = [0.0] * (NFFT // 2 + 1)
    wsum = 0.0
    for (a, e), (XL, XR) in zip(G, specs):
        w = ring_weight(e)
        wsum += w
        for k in range(NFFT // 2 + 1):
            acc[k] += w * (abs(XL[k]) ** 2 + abs(XR[k]) ** 2)
    df = smooth_pow([v / wsum for v in acc])
    inv = []
    for k, p in enumerate(df):
        g = 1.0 / math.sqrt(max(p, 1e-18))
        if k * RATE / NFFT > 18000:
            g = inv[-1]
        inv.append(min(max(g, 10 ** (-20 / 20)), 10 ** (12 / 20)))
    sys.stderr.write("equaliser done\n")
    # each ear: the onset, then the equalised minimum-phase response cut to `taps`
    itd, filt, kept = [], [], []
    tail = 8
    for idx, ((a, e), (l, r), (XL, XR)) in enumerate(zip(G, raw, specs)):
        itd.append(onset(l) - onset(r))
        pair = []
        for X in (XL, XR):
            mp = minphase_from_mag([abs(X[k]) * inv[k] for k in range(NFFT // 2 + 1)])
            h = [v.real for v in fft(mp, True)]
            full = sum(v * v for v in h)
            t = h[:taps]
            t = [v * (0.5 + 0.5 * math.cos(math.pi * (i - (taps - tail)) / tail)) if i >= taps - tail else v
                 for i, v in enumerate(t)]
            kept.append(sum(v * v for v in t) / full if full > 0 else 1.0)
            pair.append(t)
        filt.append(pair)
        if idx % 100 == 0:
            sys.stderr.write("%d/%d\n" % (idx, len(G)))
    itd_raw = list(itd)
    # the ITD left/right symmetric (the KU100 is a symmetric head: what differs is the measurement's) and smoothed
    # along each ring over +-10 degrees (weights 1 2 3 2 1): the far ear's onset is weak beside the head and its
    # threshold crossing jumps by several samples between neighbours 5 degrees apart (measured: 262 degrees -31.1
    # samples, 260 and 265 degrees -37.1 and -37.4)
    itd[0], itd[-1] = 0.0, 0.0
    for r in range(len(ELEVATIONS)):
        base = 1 + r * NAZ
        sym = [(itd_raw[base + a] - itd_raw[base + (NAZ - a) % NAZ]) / 2 for a in range(NAZ)]
        for a in range(NAZ):
            itd[base + a] = sum(w * sym[(a + k) % NAZ] for k, w in ((-2, 1), (-1, 2), (0, 3), (1, 2), (2, 1))) / 9
    lines = []
    lines.append("grid: %d directions (rings %s degrees up, %d azimuths each; the poles); files' azimuth: %s" %
                 (len(G), " ".join("%g" % e for e in ELEVATIONS), NAZ,
                  "90 = left (counter-clockwise)" if D.sign == -1 else "90 = right"))
    lines.append("taps %d: energy kept, the least %.4f, mean %.5f" % (taps, min(kept), sum(kept) / len(kept)))
    # the equaliser's check: the sphere's average both ears' power after it, by band
    acc2 = [0.0] * (NFFT // 2 + 1)
    for (a, e), pair in zip(G, filt):
        w = ring_weight(e)
        S = [spectrum(h) for h in pair]
        for k in range(NFFT // 2 + 1):
            acc2[k] += w * (abs(S[0][k]) ** 2 + abs(S[1][k]) ** 2)
    bands = ((100, 500), (500, 2000), (2000, 5000), (5000, 10000), (10000, 16000))

    def bdb(p, lo, hi):
        k0, k1 = int(lo * NFFT / RATE), int(hi * NFFT / RATE)
        return 10 * math.log10(sum(p[k0:k1 + 1]) / (k1 - k0 + 1) / wsum)
    lines.append("diffuse-field check: the sphere's two ears' power after the equaliser, 0.1-0.5 / 0.5-2 / 2-5 / 5-10 / "
                 "10-16 kHz: %s dB" % " ".join("%+.2f" % bdb(acc2, lo, hi) for lo, hi in bands))
    h0 = [itd[1 + ELEVATIONS.index(0.0) * NAZ + i] for i in range(NAZ)]
    r0 = [itd_raw[1 + ELEVATIONS.index(0.0) * NAZ + i] for i in range(NAZ)]
    lines.append("ITD on the horizon (48 kHz samples, + the left ear later), every 30 degrees from ahead: %s; the largest %.2f "
                 "(%.0f us); as measured before symmetry and smoothing: %s" %
                 (" ".join("%+.2f" % h0[i] for i in range(0, NAZ, 30 // AZ_STEP)), max(abs(v) for v in h0),
                  max(abs(v) for v in h0) * 1e6 / RATE, " ".join("%+.2f" % r0[i] for i in range(0, NAZ, 30 // AZ_STEP))))
    # front against behind, as the table has it: the near ear's 2-5 kHz against its 0.5-2 kHz, at +-30 and +-150
    for az in (30, 150, 60, 120):
        i = 1 + ELEVATIONS.index(0.0) * NAZ + az // AZ_STEP
        S = spectrum(filt[i][1])
        lines.append("near (right) ear at %d degrees: 2-5 kHz against 0.5-2 kHz %+.1f dB, 5-10 kHz %+.1f dB" %
                     (az, band_db_spec(S, 2000, 5000) - band_db_spec(S, 500, 2000),
                      band_db_spec(S, 5000, 10000) - band_db_spec(S, 500, 2000)))
    # the interpolation's error against measured directions between grid points
    if report:
        tests = [(az + 2.0, 0.0) for az in range(0, 360, 20)] + [(az + 3.0, 17.5) for az in range(0, 360, 40)] + \
                [(az + 2.0, -30.0) for az in range(10, 360, 40)] + [(az + 2.0, 60.0) for az in range(10, 360, 40)]
        errs, itd_errs = {b: [] for b in bands}, []
        for az, el in tests:
            l, r = D.get(az, el)
            mi = onset(l) - onset(r)
            wts = bilinear(az, el)
            pi = sum(w * itd[i] for i, w in wts)
            itd_errs.append(abs(pi - mi) * 1e6 / RATE)
            for ear, h in enumerate((l, r)):
                X = spectrum(h)
                meas = [abs(X[k]) * inv[k] for k in range(NFFT // 2 + 1)]
                ip = [0.0] * taps
                for i, w in wts:
                    for j in range(taps):
                        ip[j] += w * filt[i][ear][j]
                Y = spectrum(ip)
                for lo, hi in bands:
                    k0, k1 = int(lo * NFFT / RATE), int(hi * NFFT / RATE)
                    pm = sum(meas[k] ** 2 for k in range(k0, k1 + 1))
                    py = sum(abs(Y[k]) ** 2 for k in range(k0, k1 + 1))
                    errs[(lo, hi)].append(abs(10 * math.log10(py / pm)))
        lines.append("interpolation against %d measured directions between grid points (the horizon, 17.5, -30, 60 "
                     "degrees, 2-3 degrees off the grid): level error by band, mean / largest dB: %s; ITD error mean %.1f us, largest %.1f us" %
                     (len(tests), "; ".join("%g-%g kHz %.2f / %.2f" % (lo / 1000, hi / 1000, sum(errs[(lo, hi)]) / len(errs[(lo, hi)]),
                                                                        max(errs[(lo, hi)])) for lo, hi in bands),
                      sum(itd_errs) / len(itd_errs), max(itd_errs)))
        print("\n".join(lines))
    scale = max(max(abs(v) for v in h) for pair in filt for h in pair)
    q = 32767.0 / scale
    with open(out, "w") as f:
        f.write("/* render_hrtf.h: the headphones' head-related filters (render.c \"Headphones\", surround-2), written by\n"
                " * audio/tools/hrtf_grid.py from the SADIE II database (University of York, Copyright 2018, Apache License\n"
                " * 2.0; doi:10.3390/app8112029; zenodo.org/records/12092466): dummy head D1 (Neumann KU100), 48 kHz HRIRs.\n"
                " * Modified: a grid of directions taken, each ear's onset measured (the between-ears time difference kept\n"
                " * apart), diffuse-field equalised, made minimum phase, cut to %d taps, stored as 16-bit integers.\n"
                " * Do not edit: run the tool again.\n" % taps)
        for ln in lines:
            f.write(" * %s\n" % ln)
        f.write(" * The data's licence: THIRD-PARTY-NOTICES.md (SADIE II), the Apache License 2.0; this file, a modified form of it,\n"
                " * is distributed with the program under its MPL-2.0.\n"
                " * SPDX-License-Identifier: MPL-2.0 AND Apache-2.0\n"
                " * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not\n"
                " * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */\n")
        f.write("#ifndef NAX_RENDER_HRTF_H\n#define NAX_RENDER_HRTF_H\n#include <stdint.h>\n")
        f.write("#define NAX_HRTF_TAPS %d\n#define NAX_HRTF_RINGS %d\n#define NAX_HRTF_AZ %d\n#define NAX_HRTF_AZ_STEP %d\n"
                "#define NAX_HRTF_DIRS %d\n" % (taps, len(ELEVATIONS), NAZ, AZ_STEP, len(G)))
        f.write("/* the coefficients are k_hrtf[...] x NAX_HRTF_SCALE */\n#define NAX_HRTF_SCALE %.9gf\n" % (1.0 / q))
        f.write("/* the rings' elevations, degrees (+ up); direction 0 is the bottom pole, then ring r's azimuth a (0, %d, ..\n"
                " * degrees, + right) is 1 + r x NAX_HRTF_AZ + a, the last the top pole */\n" % AZ_STEP)
        f.write("static const float k_hrtf_el[NAX_HRTF_RINGS] = {%s};\n" % ", ".join("%.1ff" % e for e in ELEVATIONS))
        f.write("/* the between-ears time difference per direction, 48 kHz samples (+: the left ear later) */\n")
        f.write("static const float k_hrtf_itd[NAX_HRTF_DIRS] = {\n")
        for i in range(0, len(itd), 12):
            f.write("  " + ", ".join("%.3ff" % v for v in itd[i:i + 12]) + ",\n")
        f.write("};\n/* [direction][ear: left, right][tap]: minimum phase, diffuse-field equalised */\n")
        f.write("static const int16_t k_hrtf[NAX_HRTF_DIRS][2][NAX_HRTF_TAPS] = {\n")
        for pair in filt:
            f.write("  {{" + ",".join("%d" % int(round(v * q)) for v in pair[0]) + "},\n   {" +
                    ",".join("%d" % int(round(v * q)) for v in pair[1]) + "}},\n")
        f.write("};\n#endif\n")


if __name__ == "__main__":
    main()
