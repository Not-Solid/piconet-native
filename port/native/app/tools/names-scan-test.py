#!/usr/bin/env -S python3 -I
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""names-scan-test.py [CLEAN...]: names-scan.py's refusals, and release-stage.sh check's.

The planted names are made up here (a fake user, home and listed name: never a real one): each row runs names-scan.py
with HOME, USER and PICONET_PRIVATE_NAMES of a fake user in a temporary folder (removed at the end), plants the fake
names in files of every kind it opens (text, UTF-16, upper case, a nupkg's nested zip, a program with a zip appended as
Velopack's Setup, an AppImage's squashfs, gzip, a pdb), and checks the refusal names the file and the count and never
the name. Then release-stage.sh check on a fake Windows stage of HEAD: passes clean, refuses a planted file.
CLEAN: folders (a real stage, a package) scanned with THIS user's own names: each must pass (exit 0).
Exit 0: every row passed. handbook/app.md "Private names in shipped files".
"""
import gzip, hashlib, io, os, re, shutil, struct, subprocess, sys, tempfile, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
SCAN = os.path.join(HERE, "names-scan.py")
STAGE = os.path.join(HERE, "release-stage.sh")
REPO = os.path.realpath(os.path.join(HERE, "../../../.."))
FAKE_USER = "zqplantuser"
FAKE_LISTED = "Zq Planted Realname"
FAILS = []
ROWS = 0


def row(name, ok, why=""):
    global ROWS
    ROWS += 1
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else ": " + why))
    if not ok:
        FAILS.append(name)


def run(args, env, cwd=None):
    r = subprocess.run(args, capture_output=True, text=True, env=env, cwd=cwd)
    return r.returncode, r.stdout + r.stderr


def leaks(out):
    low = out.lower()
    return [n for n in (FAKE_USER, FAKE_LISTED) if n.lower() in low]


def main(clean):
    with tempfile.TemporaryDirectory(prefix="names-scan-test-") as t:
        home = os.path.join(t, "home", FAKE_USER)
        os.makedirs(home)
        lst = os.path.join(t, "private-names")
        with open(lst, "w") as f:
            f.write("# a made-up real name\n" + FAKE_LISTED + "\n")
        env = dict(os.environ, HOME=home, USER=FAKE_USER, LOGNAME=FAKE_USER, PICONET_PRIVATE_NAMES=lst)
        env.pop("XDG_CONFIG_HOME", None)

        def scan_one(rowname, fname, data, want_label, want_n, extra=(), path_has=None):
            d = os.path.join(t, "case-" + rowname)
            os.makedirs(d)
            with open(os.path.join(d, fname), "wb") as f:
                f.write(data)
            with open(os.path.join(d, "clean.txt"), "w") as f:
                f.write("nothing private here\n")
            rc, out = run([SCAN, *extra, d], env)
            ref = [l for l in out.splitlines() if "REFUSED" in l]
            why = []
            if rc != 3:
                why.append(f"exit {rc}, not 3")
            # (the line of the file planted; an AppImage's small file may also stand unpacked in the image itself)
            mine = [l for l in ref if re.search(rf"[:;] {want_label} {want_n} times \(\d+ UTF-8, \d+ UTF-16\)(;|$)", l)
                    and re.search(re.escape(path_has or fname) + r"(!\(\w+\))?: ", l)]
            if len(mine) != 1 or len(ref) > 1 + (fname.endswith(".AppImage")):
                why.append(f"refusal lines {ref}")
            if leaks(out):
                why.append("the output holds a planted name")
            row(rowname, not why, "; ".join(why) + "\n" + out)

        u = FAKE_USER
        scan_one("ascii-user", "notes.txt", f"built in /tmp/{u}/x.c\n".encode(), "WSL user name", 1)
        scan_one("utf16-upper-listed", "prog.exe", b"MZ" + b"\0" * 62 + FAKE_LISTED.upper().encode("utf-16-le"), "listed name", 1)
        scan_one("home-path", "lib.so", b"\x7fELF" + b"\0" * 60 + (home + "/src/a.c\0").encode(), "home path", 1)
        # a nupkg holding a zip holding the name
        inner = io.BytesIO()
        with zipfile.ZipFile(inner, "w", zipfile.ZIP_DEFLATED) as z:
            z.writestr("deep/file.dll", b"..." + u.encode("utf-16-le") + b"...")
        outer = io.BytesIO()
        with zipfile.ZipFile(outer, "w", zipfile.ZIP_DEFLATED) as z:
            z.writestr("lib/app/clean.dll", b"clean")
            z.writestr("lib/app/inner.zip", inner.getvalue())
        scan_one("nested-zip", "Piconet-0.0.1-full.nupkg", outer.getvalue(), "WSL user name", 1,
                 path_has="Piconet-0.0.1-full.nupkg!lib/app/inner.zip!deep/file.dll")
        # a program with its package appended (Velopack's Setup.exe)
        pkg = io.BytesIO()
        with zipfile.ZipFile(pkg, "w", zipfile.ZIP_DEFLATED) as z:
            z.writestr("lib/app/Piconet.exe", b"pdb path /tmp/" + u.encode() + b"/p.pdb")
        scan_one("setup-appended-zip", "Piconet-Setup.exe", b"MZ" + b"\0" * 200 + pkg.getvalue(), "WSL user name", 1,
                 path_has="Piconet-Setup.exe!lib/app/Piconet.exe")
        scan_one("gzip", "data.gz", gzip.compress(f"owner {FAKE_LISTED} was here".encode()), "listed name", 1)
        # an AppImage: an ELF runtime (its section headers last), then a squashfs holding the name
        if shutil.which("mksquashfs"):
            sq = os.path.join(t, "sqroot")
            os.makedirs(os.path.join(sq, "usr/bin"))
            with open(os.path.join(sq, "usr/bin/piconet-native"), "wb") as f:
                f.write(b"\x7fELF fake " + f"/tmp/{u}/build".encode())
            img = os.path.join(t, "sq.img")
            subprocess.run(["mksquashfs", sq, img, "-quiet", "-no-progress", "-noappend"], check=True, capture_output=True)
            elf = bytearray(64)
            elf[:4] = b"\x7fELF"
            elf[4] = 2
            struct.pack_into("<Q", elf, 40, 64)      # e_shoff: the section headers right after the header
            struct.pack_into("<HH", elf, 58, 64, 0)  # e_shentsize, e_shnum 0: the squashfs starts at 64
            with open(img, "rb") as f:
                scan_one("appimage-squashfs", "Piconet.AppImage", bytes(elf) + f.read(), "WSL user name", 1,
                         path_has="Piconet.AppImage!usr/bin/piconet-native")
        else:
            row("appimage-squashfs", False, "no mksquashfs on this PC: not tested")
        # a pdb: refused when scanned, left out with --leave-out-symbols
        scan_one("pdb-refused", "piconet-native.pdb", b"Microsoft C/C++ MSF 7.00\r\n" + f"/tmp/{u}/a.c".encode(), "WSL user name", 1)
        d = os.path.join(t, "case-pdb-left-out")
        os.makedirs(d)
        with open(os.path.join(d, "piconet-native.pdb"), "wb") as f:
            f.write(f"/tmp/{u}/a.c".encode())
        rc, out = run([SCAN, "--leave-out-symbols", d], env)
        row("pdb-left-out", rc == 0 and "1 symbol file(s) left out" in out and not leaks(out), out)
        # a name list inside the repository is refused (its names would ship with the source): the repository's LICENSE
        rc, out = run([SCAN, d], dict(env, PICONET_PRIVATE_NAMES=os.path.join(REPO, "LICENSE")))
        row("list-in-repository", rc == 2 and "inside the repository" in out, out)
        # a clean folder passes
        d = os.path.join(t, "case-clean")
        os.makedirs(d)
        with open(os.path.join(d, "a.txt"), "w") as f:
            f.write("home runner fastbuild render\n")
        rc, out = run([SCAN, d], env)
        row("clean-folder", rc == 0 and "0 file(s) with a hit" in out, out)

        # --notices (notices-files.tsv): a package whose files all have their notice parts passes; a file with no row, a
        # row's part missing from the package's own THIRD-PARTY-NOTICES.md, a program without the file: each refused
        repo_notices = open(os.path.join(REPO, "THIRD-PARTY-NOTICES.md"), encoding="utf-8").read()
        def notices_case(name, files):
            d = os.path.join(t, "notices-" + name)
            for rel, b in files.items():
                os.makedirs(os.path.dirname(os.path.join(d, rel)), exist_ok=True)
                with open(os.path.join(d, rel), "wb") as f:
                    f.write(b)
            return run([SCAN, "--quiet", "--notices", d], env)
        good = {"THIRD-PARTY-NOTICES.md": repo_notices.encode(), "LICENSE.txt": b"licence", "SDL3.dll": b"MZ sdl",
                "fonts/OFL.txt": b"ofl", "fonts/SairaCondensed-Bold.ttf": b"font", ".portable": b""}
        rc, out = notices_case("pass", good)
        row("notices-pass", rc == 0 and "names-scan: notices: 0 refusal(s); 3 third-party" in out, out)
        rc, out = notices_case("no-entry", dict(good, **{"mystery.dll": b"MZ"}))
        row("notices-no-entry", bool(rc == 3 and re.search(r"REFUSED \(notices\): \S*/mystery\.dll: no notice entry", out)
            and out.count("REFUSED") == 1), out)
        rc, out = notices_case("part-missing", dict(good, **{"THIRD-PARTY-NOTICES.md": repo_notices.replace("### libusb", "### usb").encode()}))
        row("notices-part-missing", bool(rc == 3 and re.search(r"REFUSED \(notices\): \S*/SDL3\.dll: its notice part\(s\) 'libusb'", out)
            and out.count("REFUSED") == 1), out)
        pkg = io.BytesIO()
        with zipfile.ZipFile(pkg, "w") as z:
            z.writestr("lib/app/Piconet.exe", b"MZ program")
        rc, out = notices_case("program-without", {"Piconet-0.0.1-full.nupkg": pkg.getvalue()})
        row("notices-program-without", rc == 3 and "holds the program but no THIRD-PARTY-NOTICES.md" in out, out)

        # the output never holds a name: a folder under the (fake) home folder is printed as ~/...
        d = os.path.join(home, "out")
        os.makedirs(d)
        with open(os.path.join(d, "x.txt"), "w") as f:
            f.write(u)
        rc, out = run([SCAN, d], env)
        row("output-masks-home", rc == 3 and "REFUSED: ~/out/x.txt: WSL user name 1 times" in out and not leaks(out), out)

        # player-folder.sh: a stage with a pdb (left out) passes; with a planted file it is refused and marked
        pf = os.path.join(HERE, "player-folder.sh")
        st = os.path.join(t, "pf-stage")
        os.makedirs(os.path.join(st, "fonts"))
        with open(os.path.join(st, "piconet-native.exe"), "wb") as f:
            f.write(b"MZ program")
        with open(os.path.join(st, "piconet-native.pdb"), "wb") as f:
            f.write(f"/tmp/{u}/a.c".encode())
        rc, out = run([pf, st, os.path.join(t, "pf-out1")], env)
        ok = (rc == 0 and os.path.isfile(os.path.join(t, "pf-out1/NAMES-CHECKED.txt"))
              and not os.path.exists(os.path.join(t, "pf-out1/piconet-native.pdb")) and not leaks(out))
        row("player-folder-clean", ok, out)
        with open(os.path.join(st, "fonts", "planted.ttf"), "wb") as f:
            f.write(FAKE_LISTED.encode("utf-16-le"))
        rc, out = run([pf, st, os.path.join(t, "pf-out2")], env)
        ok = (rc == 1 and "REFUSED" in out and os.path.isfile(os.path.join(t, "pf-out2/NOT-FOR-PLAYERS.txt"))
              and not os.path.exists(os.path.join(t, "pf-out2/NAMES-CHECKED.txt")) and not leaks(out)
              and not leaks(open(os.path.join(t, "pf-out2/NOT-FOR-PLAYERS.txt")).read()))
        row("player-folder-planted", ok, out)

        # release-stage.sh check: a fake Windows stage of HEAD (release-test.sh's mkstage), clean, then planted
        head = subprocess.run(["git", "-C", REPO, "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
        seed = subprocess.run(["git", "-C", REPO, "show", "HEAD:port/native/render/backends/aurora/seed/fzr_imm_seed.bin"],
                              capture_output=True).stdout
        st = os.path.join(t, "stage")
        os.makedirs(st)
        files = {"piconet-native.exe": f"fake Piconet (build {head[:12]}, Windows x86-64-v3)\n".encode(),
                 "aurora-present.dll": b"fake renderer\n", "fzr_imm_seed.bin": seed}
        for n, b in files.items():
            with open(os.path.join(st, n), "wb") as f:
                f.write(b)
        with open(os.path.join(st, "piconet-native.pdb"), "wb") as f:   # a symbol file: left out of the check
            f.write(f"/tmp/{u}/a.c".encode())
        with open(os.path.join(st, "STAGED_FROM"), "w") as f:
            f.write(f"release-stage: made by names-scan-test.py\ncommit {head}\nsystem win\n")
            for n, b in files.items():
                f.write(f"built {hashlib.md5(b).hexdigest()} {n}\n")
        rc, out = run([STAGE, "check", "win", st, head], env)
        row("stage-check-clean", rc == 0 and "0 file(s) with a hit" in out and not leaks(out), out)
        os.makedirs(os.path.join(st, "fonts"))
        with open(os.path.join(st, "fonts", "planted.ttf"), "wb") as f:
            f.write(b"\0\1" + FAKE_LISTED.encode("utf-16-le"))
        rc, out = run([STAGE, "check", "win", st, head], env)
        ok = rc == 3 and re.search(r"REFUSED: \S*fonts/planted\.ttf: listed name 1 times", out) and not leaks(out)
        row("stage-check-planted", bool(ok), out)

    # the user's own names over real folders (a stage, a package): each must pass
    for c in clean:
        rc, out = run([SCAN, "--leave-out-symbols", c], dict(os.environ))
        row("clean " + c, rc == 0, "\n".join(l for l in out.splitlines() if "REFUSED" in l or "with a hit" in l))
        print("    " + out.strip().splitlines()[-1])
    print(f"names-scan-test: {'PASS' if not FAILS else 'FAIL'}: {ROWS - len(FAILS)} of {ROWS} rows")
    return 1 if FAILS else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
