#!/usr/bin/env -S python3 -I
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""names-scan.py PATH...: refuse any file that holds the building user's private names or home path.

The names are never written in this repository: they are taken at run time from the environment of the user who runs
it, and it never prints them (a hit says the file, the kind of name and the count):
  - the WSL/Linux user name: $USER and the last part of $HOME
  - the Windows user name: %USERNAME% and the last part of %USERPROFILE% (asked of cmd.exe under WSL; on Linux without
    Windows there is none, and that is said)
  - git's global user.name (on the build PC it is the owner's real name)
  - every line of a list kept OUTSIDE the repository (a real name, an old user name): $PICONET_PRIVATE_NAMES, else
    ~/.config/piconet/private-names (one name a line; blank lines and lines starting with # skipped). A list inside the
    repository is refused: its names would be shipped with the source.
  - the home paths: $HOME, and the Windows profile as C:\\Users\\N, C:/Users/N and /mnt/c/" "Users/N
Each is looked for as UTF-8 (ASCII) and as UTF-16LE, its ASCII letters in any case.

PATH is a file or a folder (every file below it). Packed files are opened and their members scanned too, nested:
zip files (.nupkg, .zip, and a zip appended to a program, as Velopack's Setup.exe carries its package), an AppImage's
squashfs (unsquashfs into a temporary folder), and whole gzip or xz files. A member that cannot be opened is listed
("not opened") without refusing: a delta package's patches (Velopack's .zsdiff, .bsdiff) are compressed against the
version before and cannot be read alone; applied, they give the files of the full package, which is scanned.

Exit 0: no hit. Exit 3: "REFUSED" lines, one per file with a hit (its path; inside a packed file PACKED!MEMBER).
Exit 2: a usage error, a name list inside the repository, or no name to look for.
  --where    with each hit, the places it is in: the section of a program (a pdb path, debug data, a run path, ...)
             and the kind of text around it (a source file path, the pdb path, the build stamp)
  --context  with --where, up to 40 of the words around the hits, every name in them replaced by its kind
  --quiet    print the refusals and the summary only
  --leave-out-symbols  skip the symbol files (*.pdb, *.debug) in a folder: they are kept beside a package, never in it
             (release-stage.sh check; a folder that leaves the PC is scanned whole)
  --notices  also every scanned file against tools/notices-files.tsv (release.sh, over the files that leave this PC):
             a file no row matches ("no notice entry"), or whose row names a part that is not a heading of the
             THIRD-PARTY-NOTICES.md inside the same package (a delta package, whose patches are not read: the
             repository's), is "REFUSED (notices)"; so is a package that holds the program and no THIRD-PARTY-NOTICES.md.
             Exit 3 as for a name.
handbook/app.md "Private names in shipped files"; the notices: handbook/app.md "Known open".
"""
import fnmatch, lzma, gzip, io, mmap, os, re, shutil, struct, subprocess, sys, tempfile, zipfile

REPO = os.path.realpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
NOTICES = "THIRD-PARTY-NOTICES.md"
NOTICES_MAP = os.path.join(os.path.dirname(os.path.abspath(__file__)), "notices-files.tsv")
PROGRAMS = ("piconet.exe", "piconet-native.exe", "piconet-native")   # a package holding one of these must carry NOTICES
PATCH_EXT = (".zsdiff", ".bsdiff", ".diff", ".shasum")   # a delta package's patch or checksum of a file: stands for it
SYMBOLS = (".pdb", ".debug")   # symbol files: kept beside a package for reading crash reports, never in it
SRC_EXT = re.compile(rb"\.(c|cc|cpp|cxx|h|hh|hpp|hxx|inc|inl|ipp|s|asm|rs|m|mm|def|cmake|txt)$", re.I)


def windows_profile():
    """(user name, profile path) from cmd.exe under WSL, else ("", "")"""
    cmd = shutil.which("cmd.exe") or ("/mnt/c/Windows/System32/cmd.exe" if os.path.exists("/mnt/c/Windows/System32/cmd.exe") else None)
    if not cmd:
        return "", ""
    try:
        out = subprocess.run([cmd, "/d", "/c", "echo %USERNAME%^|%USERPROFILE%"], capture_output=True, timeout=30,
                             cwd="/mnt/c" if os.path.isdir("/mnt/c") else None).stdout.decode("utf-8", "replace")
    except (OSError, subprocess.SubprocessError):
        return "", ""
    line = out.strip().splitlines()[-1] if out.strip() else ""
    if "|" not in line or "%" in line:
        return "", ""
    user, prof = (x.strip() for x in line.split("|", 1))
    return user, prof


def needles():
    """[(label, text)]: the strings looked for; a string found under several labels is one needle, its labels joined"""
    found = {}   # text -> [labels]
    def add(label, text):
        text = (text or "").strip()
        if text:
            found.setdefault(text, [])
            if label not in found[text]:
                found[text].append(label)
    home = os.environ.get("HOME", "").rstrip("/")
    add("WSL user name", os.environ.get("USER") or os.environ.get("LOGNAME"))
    add("WSL user name", os.path.basename(home))
    wuser, wprof = windows_profile()
    add("Windows user name", wuser)
    if wprof:
        add("Windows user name", re.split(r"[\\/]", wprof.rstrip("\\/"))[-1])
    try:
        g = subprocess.run(["git", "config", "--global", "user.name"], capture_output=True, timeout=30).stdout
        add("git user.name", g.decode("utf-8", "replace"))
    except (OSError, subprocess.SubprocessError):
        pass
    lst = os.environ.get("PICONET_PRIVATE_NAMES") or os.path.join(home, ".config/piconet/private-names")
    nlist = 0
    if os.path.isfile(lst):
        real = os.path.realpath(lst)
        if real == REPO or real.startswith(REPO + os.sep):
            print("names-scan: the name list is inside the repository (its names would ship with the source): keep it outside",
                  file=sys.stderr)
            sys.exit(2)
        for line in open(lst, encoding="utf-8"):
            line = line.strip()
            if line and not line.startswith("#"):
                add("listed name", line); nlist += 1
    if home and home != "/":
        add("home path", home)
    if wprof:
        n = re.split(r"[\\/]", wprof.rstrip("\\/"))[-1]
        add("home path", wprof)
        add("home path", "C:/Users/" + n)
        add("home path", "/mnt/c/" "Users/" + n)
    short = [t for t in found if len(t) < 3]
    if short:
        print(f"names-scan: {len(short)} name(s) under 3 characters ({', '.join(' / '.join(found[t]) for t in short)}): too short to look for",
              file=sys.stderr)
        sys.exit(2)
    return [(" / ".join(v), k) for k, v in found.items()], bool(wuser), lst if nlist else None


def pattern(text, utf16):
    out = b""
    for ch in text:
        b = ch.encode("utf-16-le" if utf16 else "utf-8")
        if ch.isascii() and ch.isalpha():
            lo, up = ch.lower().encode(), ch.upper().encode()
            out += b"[" + lo + up + b"]" + (b"\x00" if utf16 else b"")
        else:
            out += re.escape(b)
    return re.compile(out)


# ---- the places a hit is in (--where)
def sections(data):
    """[(start, end, name)] of an ELF or PE file's sections in the file, else []"""
    try:
        if data[:4] == b"\x7fELF" and data[4] == 2:
            shoff, = struct.unpack_from("<Q", data, 0x28)
            shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 0x3A)
            hdr = [struct.unpack_from("<IIQQQQ", data, shoff + i * shentsize) for i in range(shnum)]
            stroff = hdr[shstrndx][4]
            out = []
            for name, typ, _, _, off, size in hdr:
                if typ == 8:   # SHT_NOBITS
                    continue
                nm = bytes(data[stroff + name:data.find(b"\0", stroff + name)]).decode("ascii", "replace")
                out.append((off, off + size, nm))
            return out
        if data[:2] == b"MZ":
            pe, = struct.unpack_from("<I", data, 0x3C)
            if data[pe:pe + 4] != b"PE\0\0":
                return []
            nsec, = struct.unpack_from("<H", data, pe + 6)
            optsize, = struct.unpack_from("<H", data, pe + 20)
            s = pe + 24 + optsize
            out = []
            for i in range(nsec):
                name = data[s + 40 * i:s + 40 * i + 8].rstrip(b"\0").decode("ascii", "replace")
                rawsize, rawptr = struct.unpack_from("<II", data, s + 40 * i + 16)
                out.append((rawptr, rawptr + rawsize, name))
            return out
    except (struct.error, ValueError, IndexError):
        return []
    return []


def context(data, at, utf16, nlen):
    """the word of text around offset `at` (bytes, as ASCII): printable, up to a space, quote or other separator
    (a path with a space in it, such as a Windows profile's, is cut there: the hit's own end is kept)"""
    stop = b" \t\"'<>|;,=*?"
    st = 2 if utf16 else 1
    def ok(i):
        return 0 <= i and i + st - 1 < len(data) and 32 <= data[i] < 127 and data[i] not in stop and (not utf16 or data[i + 1] == 0)
    a = at
    while ok(a - st):
        a -= st
    b = at + nlen * st   # (past the name itself, which may hold a space)
    while ok(b):
        b += st
    return bytes(data[a:b:st])


def place(data, secs, at, utf16, name, nlen):
    sec = next((n for s, e, n in secs if s <= at < e), None)
    text = context(data, at, utf16, nlen).rstrip(b"\\/")
    if name.lower().endswith(".pdb") or bytes(data[:24]) == b"Microsoft C/C++ MSF 7.00":
        where = "in a pdb"
    elif sec is None:
        where = "outside any section" if secs else "in the file"
    else:
        where = "section " + sec
    if text.lower().endswith(b".pdb"):
        what = "the pdb path"
    elif re.search(rb"\(build [0-9a-f]{7,}", text):
        what = "a build stamp"
    elif sec in (".dynstr", ".dynamic"):
        what = "a run path or library name"
    elif SRC_EXT.search(text):
        what = "a source file path"
    elif sec and sec.startswith((".debug", ".zdebug")):
        what = "debug data (a folder or other path)"
    elif re.search(rb"[\\/]", text):
        what = "another path"
    else:
        what = "other text"
    return f"{where}: {what}", text


class Scan:
    def __init__(self, needles, where):
        self.needles = needles
        self.pats = [(lbl, len(t), pattern(t, False), pattern(t, True)) for lbl, t in needles]
        self.where = where
        self.files = 0
        self.inner = 0
        self.hits = []        # (path, {label: (ascii, utf16)}, {place: n})
        self.unopened = []    # (path, why)
        self.show = False     # --context: the words around the hits, every name masked
        self.words = {}       # path -> {masked word: n}
        self.seen = []        # (--notices) every file's shown path, packed files' members as PACKED!MEMBER
        self.notices = {}     # (--notices) shown path of each THIRD-PARTY-NOTICES.md -> its text

    def mask(self, text):
        t = text.decode("utf-8", "replace")
        for lbl, _, pa, _ in sorted(self.pats, key=lambda x: -x[1]):
            t = re.sub(pa.pattern.decode("utf-8", "replace"), "<" + lbl.split(" / ")[0] + ">", t)
        return t

    def data(self, path, data, name, depth):
        self.files += 1
        if depth:
            self.inner += 1
        self.seen.append(path)
        if re.split(r"[\\/!]", path)[-1] == NOTICES:
            self.notices[path] = bytes(data).decode("utf-8", "replace")
        counts, places = {}, {}
        secs = sections(data) if self.where else []
        for lbl, nlen, pa, pu in self.pats:
            na = nu = 0
            for utf16, p in ((False, pa), (True, pu)):
                for m in p.finditer(data):
                    if utf16:
                        nu += 1
                    else:
                        na += 1
                    if self.where and lbl != "home path":
                        k, text = place(data, secs, m.start(), utf16, name, nlen)
                        places[k] = places.get(k, 0) + 1
                        if self.show and len(self.words.setdefault(path, {})) < 40:
                            w = self.mask(text)
                            self.words[path][w] = self.words[path].get(w, 0) + 1
            if na or nu:
                c = counts.get(lbl, (0, 0))
                counts[lbl] = (c[0] + na, c[1] + nu)
        if counts:
            self.hits.append((path, counts, places))
        self.unpack(path, data, name, depth)

    def unpack(self, path, data, name, depth):
        if depth > 6:
            return
        low = name.lower()
        head = bytes(data[:8])
        if low.endswith((".zsdiff", ".bsdiff", ".diff")):
            self.unopened.append((path, "a delta's patch (read against the version before; the full package is scanned)"))
            return
        if head[:2] == b"\x1f\x8b":
            try:
                self.data(path + "!(gzip)", gzip.decompress(bytes(data)), low[:-3] if low.endswith(".gz") else low, depth + 1)
            except (OSError, EOFError, zlib_error()):
                self.unopened.append((path, "gzip data that does not open"))
            return
        if head[:6] == b"\xfd7zXZ\x00":
            try:
                self.data(path + "!(xz)", lzma.decompress(bytes(data)), low[:-3] if low.endswith(".xz") else low, depth + 1)
            except lzma.LZMAError:
                self.unopened.append((path, "xz data that does not open"))
            return
        if head[:4] == b"\x28\xb5\x2f\xfd":
            self.unopened.append((path, "zstd data (not opened)"))
            return
        if head[:4] == b"hsqs" or (head[:4] == b"\x7fELF" and data.find(b"hsqs") > 0):
            self.squash(path, data, depth)
        if b"PK\x05\x06" in data[-65557:]:
            try:
                z = zipfile.ZipFile(io.BytesIO(data))
            except zipfile.BadZipFile:
                if head[:4] == b"PK\x03\x04":
                    self.unopened.append((path, "a zip that does not open"))
                return
            for info in z.infolist():
                if info.is_dir():
                    continue
                try:
                    inner = z.read(info)
                except (zipfile.BadZipFile, NotImplementedError, RuntimeError, OSError) as e:
                    self.unopened.append((path + "!" + info.filename, f"a zip member that does not open ({type(e).__name__})"))
                    continue
                self.data(path + "!" + info.filename, inner, info.filename, depth + 1)

    def squash(self, path, data, depth):
        off = 0
        if data[:4] == b"\x7fELF":   # an AppImage: the squashfs starts where its runtime's ELF file ends
            shoff, = struct.unpack_from("<Q", data, 40)
            shentsize, shnum = struct.unpack_from("<HH", data, 58)
            off = shoff + shentsize * shnum
            if data[off:off + 4] != b"hsqs":
                return
        if not shutil.which("unsquashfs"):
            self.unopened.append((path, "a squashfs (no unsquashfs on this PC)"))
            return
        with tempfile.TemporaryDirectory(prefix="names-scan-") as t:
            img = os.path.join(t, "img")
            with open(img, "wb") as f:
                f.write(data[off:])
            out = os.path.join(t, "root")
            r = subprocess.run(["unsquashfs", "-no-progress", "-q", "-d", out, img], capture_output=True)
            if r.returncode != 0 and not os.path.isdir(out):
                self.unopened.append((path, "a squashfs that unsquashfs could not open"))
                return
            os.remove(img)
            for dp, dn, fn in os.walk(out):
                dn.sort()
                for n in sorted(fn):
                    p = os.path.join(dp, n)
                    if os.path.islink(p) or not os.path.isfile(p):
                        continue
                    rel = os.path.relpath(p, out)
                    with open(p, "rb") as f:
                        self.data(path + "!" + rel, f.read(), n, depth + 1)

    def file(self, p, shown):
        with open(p, "rb") as f:
            if os.fstat(f.fileno()).st_size == 0:
                self.files += 1
                self.seen.append(shown)
                return
            with mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
                self.data(shown, m, os.path.basename(p), 0)


def zlib_error():
    import zlib
    return zlib.error


# ---- --notices: every shipped file has its notice (notices-files.tsv)
def notices_map(path=NOTICES_MAP):
    """[(pattern, [parts] or None for "ours")] from notices-files.tsv, in its order"""
    rows = []
    for n, line in enumerate(open(path, encoding="utf-8"), 1):
        line = line.rstrip("\n")
        if not line.strip() or line.startswith("#"):
            continue
        if "\t" not in line:
            raise ValueError(f"{os.path.basename(path)} line {n}: no tab between the pattern and its parts")
        pat, parts = (x.strip() for x in line.split("\t", 1))
        rows.append((pat, None if parts == "ours" else [p.strip() for p in parts.split(";") if p.strip()]))
    return rows


def headings(text):
    return [l.lstrip("#").strip().lower() for l in text.splitlines() if l.startswith("#")]


def check_notices(seen, notices, tops, rows):
    """-> (refusals [(path, why)], counts {"ours": n, "third": n}). seen: every file's shown path; notices: the
    THIRD-PARTY-NOTICES.md texts by shown path; tops: the paths named on the command line"""
    def top_of(p):
        outer = p.split("!")[0]
        for t in tops:
            if outer == t or outer.startswith(t.rstrip("/") + "/"):
                return t, outer
        return outer, outer

    def member(p):
        if "!" in p:
            return p.rsplit("!", 1)[1].replace("\\", "/")
        t, outer = top_of(p)
        return os.path.relpath(outer, t).replace("\\", "/") if outer != t else os.path.basename(outer)

    def match(m):
        low = m.lower()
        for ext in PATCH_EXT:
            if low.endswith(ext):
                low = low[:-len(ext)]
                break
        base = low.rsplit("/", 1)[-1]
        for pat, parts in rows:
            p = pat.lower()
            if "/" in p:
                if low == p or low.endswith("/" + p) or fnmatch.fnmatchcase(low, p) or fnmatch.fnmatchcase(low, "*/" + p):
                    return pat, parts
            elif base == p or fnmatch.fnmatchcase(base, p):
                return pat, parts
        return None

    repo_text = open(os.path.join(REPO, NOTICES), encoding="utf-8").read() if os.path.isfile(os.path.join(REPO, NOTICES)) else ""
    groups = {}
    for p in seen:
        if re.search(r"!\((gzip|xz)\)$", p):
            continue   # (a whole gzip or xz file's content: the file itself is matched)
        groups.setdefault(top_of(p)[0], []).append(p)
    refused, counts = [], {"ours": 0, "third": 0}
    for top, paths in groups.items():
        texts = [notices[p] for p in paths if p in notices]
        names = [member(p) for p in paths]
        delta = any(n.lower().endswith(PATCH_EXT) for n in names)
        program = any(n.lower().rsplit("/", 1)[-1] in PROGRAMS for n in names)
        if texts:
            heads = [h for t in texts for h in headings(t)]
        elif delta or not program:
            heads = headings(repo_text)   # (a delta's patches are not read; a lone file is held to the repository's)
        else:
            refused.append((top, f"holds the program but no {NOTICES}"))
            heads = []
        for p, n in zip(paths, names):
            m = match(n)
            if m is None:
                refused.append((p, f"no notice entry (no row of tools/notices-files.tsv matches {n})"))
                continue
            pat, parts = m
            if parts is None:
                counts["ours"] += 1
                continue
            counts["third"] += 1
            missing = [w for w in parts if not any(w.lower() in h for h in heads)]
            if missing and heads:
                refused.append((p, f"its notice part(s) {', '.join(repr(w) for w in missing)} (tools/notices-files.tsv {pat}) "
                                   f"are not headings of the {NOTICES} it ships with"))
    return refused, counts


def main(argv):
    nosym = "--leave-out-symbols" in argv
    show = "--context" in argv
    where = "--where" in argv or show
    quiet = "--quiet" in argv
    want_notices = "--notices" in argv
    paths = [a for a in argv if a not in ("--where", "--quiet", "--context", "--leave-out-symbols", "--notices")]
    if not paths or any(a.startswith("-") for a in paths):
        print(__doc__.split("\n\n")[0], file=sys.stderr)
        return 2
    ns, have_win, lst = needles()
    kinds = sorted({k for lbl, _ in ns for k in lbl.split(" / ")})
    if not ns:
        print("names-scan: no name to look for (no USER, HOME or other source)", file=sys.stderr)
        return 2
    s = Scan(ns, where)
    # what is printed never holds a name: the paths given (under the home folder, a Windows profile) are printed with
    # the home folder as ~ and any other name replaced by its kind
    homes = sorted({h for h in (os.environ.get("HOME", "").rstrip("/"), os.path.realpath(os.environ.get("HOME", "/")))
                    if len(h) > 1}, key=len, reverse=True)
    def say(text, err=False):
        for h in homes:
            text = text.replace(h + "/", "~/")
        print(s.mask(text.encode("utf-8", "replace")), file=sys.stderr if err else sys.stdout)
    left = 0
    s.show = show
    for top in paths:
        if os.path.isdir(top):
            for dp, dn, fn in os.walk(top):
                dn.sort()
                for n in sorted(fn):
                    p = os.path.join(dp, n)
                    if not os.path.islink(p) and os.path.isfile(p):
                        if nosym and n.lower().endswith(SYMBOLS):
                            left += 1
                            continue
                        s.file(p, p)
        elif os.path.isfile(top):
            s.file(top, top)
        else:
            say(f"names-scan: no file or folder {top}", True)
            return 2
    for path, counts, places in s.hits:
        said = "; ".join(f"{lbl} {a + u} times ({a} UTF-8, {u} UTF-16)" for lbl, (a, u) in sorted(counts.items()))
        say(f"names-scan: REFUSED: {path}: {said}")
        if path.lower().endswith(SYMBOLS):
            print("    (a symbol file: kept for reading crash reports, never given to players: leave it out of the folder)")
        if where:
            for k, n in sorted(places.items(), key=lambda x: -x[1]):
                print(f"    {n:7d}  {k}")
            for w, n in sorted(s.words.get(path, {}).items(), key=lambda x: -x[1]):
                print(f"        {n:5d}x  {w}")   # (masked already: Scan.mask)
    if not quiet:
        for path, why in s.unopened:
            say(f"names-scan: not opened: {path}: {why}")
    src = ", ".join(kinds) + ("" if have_win else "; no Windows user (no cmd.exe)") + (f"; the list {lst}" if lst else "")
    say(f"names-scan: {len(s.hits)} file(s) with a hit, of {s.files} scanned ({s.inner} inside packed files); "
          f"{len(ns)} strings looked for ({src}), as UTF-8 and UTF-16LE"
          + (f"; {left} symbol file(s) left out (--leave-out-symbols)" if nosym else ""))
    nref = []
    if want_notices:
        try:
            rows = notices_map()
        except (OSError, ValueError) as e:
            say(f"names-scan: notices: {e}", True)
            return 2
        nref, counts = check_notices(s.seen, s.notices, paths, rows)
        for path, why in nref:
            say(f"names-scan: REFUSED (notices): {path}: {why}")
        say(f"names-scan: notices: {len(nref)} refusal(s); {counts['third']} third-party file(s) with their notice parts, "
            f"{counts['ours']} of our own; {len(s.notices)} {NOTICES} read (tools/notices-files.tsv)")
    return 3 if s.hits or nref else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
