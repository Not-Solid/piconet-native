#!/usr/bin/env python3
"""hostcheck.py TARGET: every host unit of the program compiled (to an object, then dropped) for a target, from
this repository alone: no disc, no decomp tree, no renderer package (L-ARM.5; handbook/sim.md "x86-only spots").
    python3 -I port/native/tools/hostcheck.py x86-64|linux-arm64|android-arm64 [-j N]
The units and their flags are fastbuild.py's (its config(): sim/build.sh's and app/build.sh's lists): ppc/, sim/, app/
(C and C++), menu/, gfx/, the mixer, the entry unit, port/core, the .fzmode compiler, disc/. The generated headers it
needs (facts, courses, modes) are made into a temporary folder first.
What it cannot reach says so and is skipped, never counted as passed: the game's tree (it is generated from the decomp),
units whose third-party sources live outside the repository (XXHASH_DIR, ZSTD_DIR, IMGUI_DIR, MBEDTLS_DIR, EMBREE_SRC: set them to
include those units), the lobby link (net/) and the renderer (render/, its own CMake build with Dawn).
Environment: SDL_INC (SDL3's include folder; required), LZMA_INC (liblzma's API headers, else the system's), CLANG (default clang), ANDROID_NDK_HOME (android-arm64: the
NDK's clang and sysroot, API level ANDROID_API, default 29). Exit 1 when a unit fails.
SPDX-License-Identifier: MPL-2.0
This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""
import concurrent.futures as cf
import os
import shlex
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import fastbuild as fb  # noqa: E402  (config(), the unit lists, the third-party folders' defaults)

N, PORT = fb.N, fb.PORT
TARGETS = {
    "x86-64": "--target=x86_64-unknown-linux-gnu -march=x86-64-v3",
    "linux-arm64": "--target=aarch64-unknown-linux-gnu",
    "android-arm64": "--target=aarch64-linux-android{api}",
}


def compilers(target: str):
    if target != "android-arm64":
        cc = os.environ.get("CLANG", "clang")
        cxx = cc[:-len("clang")] + "clang++" if cc.endswith("clang") else cc.replace("clang", "clang++", 1)
        return cc, cxx, TARGETS[target]
    ndk = os.environ.get("ANDROID_NDK_HOME") or os.environ.get("ANDROID_NDK_ROOT")
    if not ndk:
        raise SystemExit("hostcheck: android-arm64 needs ANDROID_NDK_HOME")
    b = Path(ndk) / "toolchains/llvm/prebuilt/linux-x86_64/bin"
    t = TARGETS[target].format(api=os.environ.get("ANDROID_API", "29"))
    return str(b / "clang"), str(b / "clang++"), t


def gen_headers(d: Path):
    proto = PORT.parent / "external/protocol"
    for args in ([N / "sim/gen_facts.py", d / "sim_facts.h"], [N / "sim/gen_courses.py", proto, d / "sim_courses.h"],
                 [N / "app/gen_modes.py", proto, d / "app_modes.g.h"]):
        subprocess.run(["python3", "-I"] + [str(a) for a in args], check=True)


def units(c: dict, T: str, gen: Path, sdl: str, target: str):
    """(source, C or C++, flags) for every unit, and the list of what was skipped and why"""
    sim, ppc, app, rc = N / "sim", N / "ppc", N / "app", N / "render"
    inc = f"-I {app} -I {sim} -I {ppc} -I {gen} -I {N}/audio/include -I {N}/disc"
    A, out, skipped = c["APP_COMMON"], [], []
    if target == "android-arm64":   # (the program is a shared library there: position-independent code)
        A = A.replace("-fno-pic", "-fPIC")
    pic = "-fPIC" if target == "android-arm64" else "-fno-pic"
    for f in c["PPC_SRC"]:
        out.append((ppc / f, "c", f"{T} {c['SIM_COMMON']} -ffreestanding -Wno-unused-function -I {ppc} -I {sim}"))
    for f in c["SIM_SRC"] + ["sim_os_posix.c"]:
        out.append((sim / f, "c", f"{T} {c['SIM_COMMON']} -I {sim} -I {gen} -I {ppc}"))
    for f in c["APP_SRC"]:
        out.append((app / f, "c", f"{T} {A} -Wno-unused-parameter {inc} -I {N}/gfx -I {N}/menu -I {sdl}"))
    for f in c["MENU_SRC"]:
        out.append((N / "menu" / f, "c", f"{T} {A} {inc} -I {N}/gfx -I {N}/menu -I {rc}/include -I {sdl}"))
    for f in c["GFX_SRC"]:
        out.append((N / "gfx" / f, "c", f"{T} {A} {inc} -I {N}/gfx -I {rc}/include"))
    for f in c["NAX_SRC"]:
        out.append((N / "audio/src" / f, "c", f"{T} {A} -I {N}/audio/include"))
    out.append((sim / "sim_sdk.c", "c", f"{T} {A} -ffreestanding -w {inc}"))
    for f in c["ENTRY_SRC"]:
        ef = c["ENTRY_FLAGS"] if target == "x86-64" else c["ENTRY_FLAGS"].replace("-march=x86-64", "")
        out.append((app / f, "c", f"{T} {A} {ef} {inc}"))
    # C++: the core, the .fzmode compiler, the program's units over the core
    proto = os.environ.get("PROTOCOL_GENERATED", str(PORT.parent / "external/protocol/protocol/generated"))
    core = PORT / "core"
    cinc = f"-I {core}/include -I {core}/src -I {core}/third_party/picojson -I {proto}"
    if os.environ.get("LZMA_INC"):   # (liblzma's API: the replay format; else the system's)
        cinc += f" -I {os.environ['LZMA_INC']}"
    cxx = c["CORE_CXX"].replace("-fno-pic", pic)
    for f in sorted((core / "src").glob("*.cpp")):
        out.append((f, "c++", f"{T} {cxx} -w {cinc}"))
    fzm = N / "fzmode"
    for f in sorted((fzm / "src").glob("*.cpp")):
        out.append((f, "c++", f"{T} {c['FZMODE_CXX'].replace('-fno-pic', pic)} -I {fzm}/include -I {fzm}/src"))
    have = lambda d: Path(d).is_dir()
    xx, zs = fb.XXHASH_DIR, fb.ZSTD_DIR
    for name in fb.APP_CXX + ("app_core", "app_modes", "app_balance", "app_mods"):
        extra = f"-I {app} -I {sim} -I {fzm}/include -I {gen} -I {N}/mods/include -I {N}/menu/third_party"
        need = []
        if name in fb.APP_CXX or name == "app_core":
            extra += f" -DAPP_XXHASH -I {xx}"
            need += [("XXHASH_DIR", xx)]
        if name == "app_core":
            extra += f" -DAPP_ZSTD -I {zs}/lib"
            need += [("ZSTD_DIR", zs)]
        if name == "app_acou":
            extra += f" {fb.EMBREE_INC} -fno-math-errno"
            need += [("EMBREE_SRC", fb.EMBREE_SRC)]
        missing = [k for k, d in need if not have(d)]
        if missing:
            skipped.append(f"app/{name}.cpp (needs {', '.join(missing)})")
            continue
        out.append((app / f"{name}.cpp", "c++", f"{T} {cxx} {cinc} {extra}"))
    for f in c["MENU_CXX"]:
        if not have(fb.IMGUI_DIR):
            skipped.append(f"menu/{f} (needs IMGUI_DIR)")
            continue
        out.append((N / "menu" / f, "c++", f"{T} {c['CXXFLAGS'].replace('-fno-pic', pic)} -I {N}/menu -I {sim} -I {fb.IMGUI_DIR}"))
    d = N / "disc"
    for f in c["DISC_SRC"]:
        if f == "disc_sha256.c":
            if not have(fb.MBEDTLS_DIR):
                skipped.append(f"disc/{f} (needs MBEDTLS_DIR)")
                continue
            out.append((d / f, "c", f"{T} {A} -I {d} -I {fb.MBEDTLS_DIR}/include"))
            continue
        out.append((d / f, "c", f"{T} {A} -I {d}"))
    for f in c["DISC_CXX"]:
        out.append((d / f, "c++", f"{T} {cxx} -I {d} -I {core}/third_party/picojson"))
    skipped += ["the game's tree (generated from the decomp: the owner's build)", "net/ (the lobby link: its third-party "
                "sources)", "render/ (aurora-present: its own CMake build with Dawn)"]
    return out, skipped


def main() -> int:
    args = sys.argv[1:]
    if not args or args[0] not in TARGETS:
        print(__doc__.split("\n")[1].strip(), file=sys.stderr)
        return 2
    target = args[0]
    jobs = int(args[args.index("-j") + 1]) if "-j" in args else os.cpu_count() or 4
    sdl = os.environ.get("SDL_INC")
    if not sdl:
        raise SystemExit("hostcheck: SDL_INC (SDL3's include folder) is required")
    cc, cxx, T = compilers(target)
    c = fb.config()
    with tempfile.TemporaryDirectory() as tmp:
        gen = Path(tmp)
        gen_headers(gen)
        todo, skipped = units(c, T, gen, sdl, target)

        def run(u):
            src, lang, flags = u
            comp = cxx if lang == "c++" else cc
            if lang == "c++":
                flags = flags.replace("-std=gnu17", "")
            cmd = [comp] + shlex.split(flags) + ["-c", "-o", os.devnull, "-Wno-everything", str(src)]
            r = subprocess.run(cmd, capture_output=True, text=True)
            return src, r.returncode, r.stderr

        bad = 0
        with cf.ThreadPoolExecutor(jobs) as ex:
            for src, rc, err in ex.map(run, todo):
                if rc:
                    bad += 1
                    lines = [l for l in err.splitlines() if "error" in l][:4]
                    print(f"FAIL {src.relative_to(PORT)}")
                    for l in lines:
                        print("    " + l.replace(str(PORT) + "/", ""))
    for s in skipped:
        print(f"not checked: {s}")
    print(f"hostcheck {target}: {len(todo)} units, {len(todo) - bad} compile, {bad} fail; {len(skipped)} parts not checked")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
