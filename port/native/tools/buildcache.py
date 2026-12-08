#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""buildcache.py: the build cache every worktree's build-fast.sh shares (README.md "The shared build cache").

  buildcache.py run --root TOK=DIR... [-o OUT]... [-x OPT]... [-d DEPFILE] [-l LIST]... [-i IN...] -- CMD
        one compile step (a ninja edge) through the cache: a hit writes the step's outputs as CMD would have (only
        those whose bytes differ, so ninja's restat holds), a miss runs CMD (sh -c) and stores what it wrote.
        -l LIST: LIST and every file it names (one a line) are inputs too (mklink.py's objects)
  buildcache.py toolkey LLVM_BIN FILE...    the tools' key (printed): the compilers' identity, these files' text
  buildcache.py tree-get KEY TREE           the generated tree KEY into TREE (exit 1: not in the cache)
  buildcache.py tree-put KEY TREE           store TREE as KEY
  buildcache.py evict [--cap GB] [--force]  oldest-first eviction down to the cap (BUILDCACHE_CAP_GB, default 25)
  buildcache.py stats                       size and entry counts

The cache folder is BUILDCACHE_DIR (default ~/projects/build-cache): obj/ (the compile steps), blobs/ (file contents
by SHA-256), gen/ (the generator's caches: astcache, units, trees). Every file is written to a temporary name and
renamed into place, so a reader sees a whole file or none; a missing or unreadable file is a miss, never an error.

A compile step's key (ccache's "direct mode", stricter): the manifest key M is SHA-256 of the tools' key
(BUILDCACHE_TOOLKEY: clang/lld identity, winabi.py, mklink.py, this file), the environment that changes what a
compiler or script does (locale, CPATH...), the command, its outputs' names and the contents of its explicit inputs
(-i). Each worktree's own folders (--root: the runner checkout, the build folder) are written as tokens in the
command, the names and the contents, so two worktrees whose files hold the same bytes share entries. Under M, a
manifest lists candidates: the headers the compile read (its depfile), each with its content's hash (inside a root)
or its size and time (outside: the LLVM, MSVC and SDK headers), and the include paths that did not exist then (a
header added later in an earlier search folder would shadow one: such a candidate no longer matches). The result
key R hashes M with those; R names the outputs' blobs.

An output is stored with the roots written as tokens when it is text where a path may be written over freely
(depfiles, error text, names lists, LLVM IR outside string constants); an output that holds a root anywhere else (an
object file with a worktree's path in its debug info, IR with __FILE__) is "bound": stored under R plus the roots,
so only the same folders reuse it. fastbuild.py's compile flags map the roots out of the debug info
(-ffile-prefix-map ...), so bound entries are the exception.
"""
import hashlib
import json
import os
import sys

VERSION = b"buildcache-v1"
TEXT_EXT = (".d", ".err", ".names", ".ll", ".sig", ".slice", ".txt", ".tsv", ".c", ".h", ".ld")
ENV_KEYS = ("LC_ALL", "LC_COLLATE", "LC_CTYPE", "LANG", "CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH",
            "OBJC_INCLUDE_PATH", "SOURCE_DATE_EPOCH", "PYTHONHASHSEED", "WINABI_FLOAT_FIX", "WINABI_GAME")
MAX_CANDIDATES = 8


def cache_dir() -> str:
    return os.environ.get("BUILDCACHE_DIR") or os.path.join(os.path.expanduser("~"), "projects", "build-cache")


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def read(p: str) -> bytes:
    with open(p, "rb") as f:
        return f.read()


def write_atomic(p: str, data: bytes) -> None:
    d = os.path.dirname(p)
    os.makedirs(d, exist_ok=True)
    tmp = "%s.%d.tmp" % (p, os.getpid())
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, p)


def touch(p: str) -> None:
    try:
        os.utime(p)
    except OSError:
        pass


class Roots:
    """The worktree's own folders and their tokens; longest first, so a root inside another is written as its own."""

    def __init__(self, pairs):
        # (one spelling per root, the one build.ninja uses: fastbuild.py's resolved paths)
        rs = [(d.rstrip("/").encode(), ("@@BC:%s@@" % tok).encode()) for tok, d in pairs if d.rstrip("/")]
        self.rs = sorted(rs, key=lambda r: -len(r[0]))
        self.dirs = [r[0].decode() for r in self.rs]

    def norm(self, b: bytes) -> bytes:
        for raw, tok in self.rs:
            if raw in b:
                b = b.replace(raw, tok)
        return b

    def denorm(self, b: bytes) -> bytes:
        for raw, tok in self.rs:
            if tok in b:
                b = b.replace(tok, raw)
        return b

    def has_root(self, b: bytes) -> bool:
        return any(raw in b for raw, _ in self.rs)

    def has_token(self, b: bytes) -> bool:
        return b"@@BC:" in b

    def inside(self, p: str) -> bool:
        return any(p == d or p.startswith(d + "/") for d in self.dirs)

    def ident(self) -> bytes:
        return b"\0".join(raw for raw, _ in self.rs)


def parse_depfile(text: str):
    """The prerequisites of a Make-syntax depfile (clang's -MMD/-MD), in order, without the target(s)."""
    text = text.replace("\\\r\n", " ").replace("\\\n", " ")
    words, cur, i, n = [], [], 0, len(text)
    while i < n:
        c = text[i]
        if c == "\\" and i + 1 < n and text[i + 1] in " #":
            cur.append(text[i + 1]); i += 2; continue
        if c == "$" and i + 1 < n and text[i + 1] == "$":
            cur.append("$"); i += 2; continue
        if c.isspace():
            if cur:
                words.append("".join(cur)); cur = []
            i += 1; continue
        cur.append(c); i += 1
    if cur:
        words.append("".join(cur))
    out, past = [], False
    for w in words:
        if not past:
            if w.endswith(":"):
                past = True
            continue
        out.append(w)
    return out


def search_dirs(cmd: str, srcs):
    """The include folders a compile searches: each source's own folder, then -I/-iquote/-isystem/-idirafter's."""
    import shlex
    try:
        toks = shlex.split(cmd)
    except ValueError:
        toks = cmd.split()
    cwd = None
    if len(toks) >= 3 and toks[0] == "cd":
        cwd = toks[1]
    out = [os.path.dirname(s) for s in srcs]
    flags = ("-I", "-iquote", "-isystem", "-idirafter")
    i = 0
    while i < len(toks):
        t = toks[i]
        d = None
        if t in flags and i + 1 < len(toks):
            d = toks[i + 1]; i += 1
        else:
            for f in flags:
                if t.startswith(f) and len(t) > len(f):
                    d = t[len(f):]; break
        if d is not None:
            if not d.startswith("/") and cwd:
                d = os.path.join(cwd, d)
            out.append(d.rstrip("/"))
        i += 1
    seen, res = set(), []
    for d in out:
        if d and d not in seen:
            seen.add(d); res.append(d)
    return res


class Step:
    def __init__(self, argv):
        self.roots_args, self.outs, self.opts, self.dep, self.ins, self.cmd = [], [], [], None, [], None
        self.lists = []
        i = 0
        while i < len(argv):
            a = argv[i]
            if a == "--":
                self.cmd = " ".join(argv[i + 1:]); break
            if a == "--root":
                tok, d = argv[i + 1].split("=", 1); self.roots_args.append((tok, d)); i += 2; continue
            if a == "-o":
                self.outs.append(argv[i + 1]); i += 2; continue
            if a == "-x":
                self.opts.append(argv[i + 1]); i += 2; continue
            if a == "-d":
                self.dep = argv[i + 1]; i += 2; continue
            if a == "-l":
                self.lists.append(argv[i + 1]); i += 2; continue
            if a == "-i":
                i += 1
                while i < len(argv) and argv[i] != "--" and not argv[i].startswith("-"):
                    self.ins.append(argv[i]); i += 1
                continue
            raise SystemExit("buildcache run: unknown argument %r" % a)
        if self.cmd is None:
            raise SystemExit("buildcache run: no command (-- CMD)")
        self.roots = Roots(self.roots_args)
        self.base = cache_dir()

    # -- keys
    def content_hash(self, p: str) -> str:
        return sha(self.roots.norm(read(p)))

    def manifest_key(self) -> str:
        h = hashlib.sha256(VERSION + b"\0")
        h.update(os.environ.get("BUILDCACHE_TOOLKEY", "").encode() + b"\0")
        for k in ENV_KEYS:
            h.update(("%s=%s\0" % (k, os.environ.get(k, "\x01"))).encode())
        h.update(self.roots.norm(self.cmd.encode()) + b"\0")
        for p in self.outs + ["?"] + self.opts + ["?", self.dep or ""]:
            h.update(self.roots.norm(p.encode()) + b"\0")
        for p in self.ins:
            h.update(self.roots.norm(p.encode()) + b"\0" + self.content_hash(p).encode() + b"\0")
        for lst in self.lists:
            h.update(b"list\0" + self.roots.norm(lst.encode()) + b"\0")
            for p in read(lst).decode().split():
                h.update(self.roots.norm(p.encode()) + b"\0" + self.content_hash(p).encode() + b"\0")
        return h.hexdigest()

    def dep_value(self, p: str) -> str:
        if self.roots.inside(p):
            return "h" + self.content_hash(p)
        st = os.stat(p)
        return "s%d:%d" % (st.st_size, st.st_mtime_ns)

    def result_key(self, m: str, deps, neg, bound: bool) -> str:
        h = hashlib.sha256((m + "\0").encode())
        for p, v in deps:
            h.update(p.encode() + b"\0" + v.encode() + b"\0")
        h.update(b"neg\0")
        for q in neg:
            h.update(q.encode() + b"\0")
        if bound:
            h.update(b"bound\0" + self.roots.ident())
        return h.hexdigest()

    def path(self, kind: str, key: str) -> str:
        return os.path.join(self.base, kind, key[:2], key)

    # -- lookup
    def lookup(self, m: str):
        try:
            cands = json.loads(read(self.path("obj/m", m)))
        except (OSError, ValueError):
            return None
        for c in cands:
            try:
                deps = [(p, v) for p, v in c["deps"]]
                ok = all(self.dep_value(self.roots.denorm(p.encode()).decode()) == v for p, v in deps)
                if ok:
                    ok = not any(os.path.lexists(self.roots.denorm(q.encode()).decode()) for q in c["neg"])
            except (OSError, KeyError, TypeError, ValueError):
                ok = False
            if ok:
                return self.result_key(m, deps, c["neg"], c.get("bound", False))
        return None

    def restore(self, r: str) -> bool:
        try:
            res = json.loads(read(self.path("obj/r", r)))
            data = []
            for name, blob, mode in res["outs"]:
                p = self.roots.denorm(name.encode()).decode()
                if blob is None:
                    data.append((p, None, None)); continue
                b = read(self.path("blobs", blob))
                if sha(b) != blob:
                    return False
                if mode == "t":
                    b = self.roots.denorm(b)
                data.append((p, b, blob))
        except (OSError, ValueError, KeyError, TypeError):
            return False
        want = set(self.outs) | set(self.opts) | ({self.dep} if self.dep else set())
        if {p for p, _, _ in data} != want:
            return False
        for p, b, blob in data:
            if b is None:
                if os.path.lexists(p):
                    os.unlink(p)
                continue
            try:
                if os.path.getsize(p) == len(b) and read(p) == b:
                    continue
            except OSError:
                pass
            write_atomic(p, b)
        for p in [self.path("obj/r", r)] + [self.path("blobs", blob) for _, _, blob in data if blob]:
            touch(p)
        return True

    # -- store
    def store(self, m: str) -> None:
        deps, neg = [], []
        own = set(self.ins) | set(self.outs) | set(self.opts)
        if self.dep and os.path.exists(self.dep):
            seen = set()
            for p in parse_depfile(read(self.dep).decode("utf-8", "surrogateescape")):
                if not p.startswith("/"):
                    return                       # (a relative header: not ours to place)
                if p in own or p in seen:
                    continue
                seen.add(p)
                deps.append((self.roots.norm(p.encode()).decode(), self.dep_value(p)))
            # the paths that would shadow a header read: the same spelling in another folder searched
            dirs = search_dirs(self.cmd, self.ins)
            mine = [d for d in dirs if self.roots.inside(d)]
            negs = set()
            for p in seen:
                for d in dirs:
                    if not p.startswith(d + "/"):
                        continue
                    s = p[len(d) + 1:]
                    for e in mine:
                        if e == d:
                            continue
                        q = e + "/" + s          # (as the compiler would spell it; the kernel resolves the ..)
                        if not os.path.lexists(q):
                            negs.add(self.roots.norm(q.encode()).decode())
            neg = sorted(negs)
        outs, raws, bound = [], [], False
        for p in self.outs + self.opts + ([self.dep] if self.dep else []):
            if not os.path.lexists(p):
                if p in self.outs:
                    return                       # (a step that did not write its output: nothing to keep)
                outs.append((p, None, None)); raws.append((p, None, None)); continue
            b = read(p)
            raws.append((p, b, "b"))
            mode = "b"
            if self.roots.has_token(b):
                bound = True
            elif self.roots.has_root(b):
                if p.endswith(TEXT_EXT) and (not p.endswith(".ll") or ll_paths_free(b, self.roots)):
                    b, mode = self.roots.norm(b), "t"
                else:
                    bound = True
            outs.append((p, b, mode))
        if bound:                                # stored as written: only these folders reuse it
            outs = raws
        r = self.result_key(m, deps, neg, bound)
        entry = []
        for p, b, mode in outs:
            name = self.roots.norm(p.encode()).decode()
            if b is None:
                entry.append([name, None, None]); continue
            blob = sha(b)
            bp = self.path("blobs", blob)
            if not os.path.exists(bp):
                write_atomic(bp, b)
            else:
                touch(bp)
            entry.append([name, blob, mode])
        write_atomic(self.path("obj/r", r), json.dumps({"outs": entry}).encode())
        mp = self.path("obj/m", m)
        try:
            cands = json.loads(read(mp))
        except (OSError, ValueError):
            cands = []
        new = {"deps": deps, "neg": neg, "bound": bound}
        cands = [new] + [c for c in cands if not (c.get("deps") == deps and c.get("neg") == neg)]
        write_atomic(mp, json.dumps(cands[:MAX_CANDIDATES]).encode())

    def run(self) -> int:
        import subprocess
        if not os.environ.get("BUILDCACHE_TOOLKEY"):
            return subprocess.call(["/bin/sh", "-c", self.cmd])
        try:
            m = self.manifest_key()
        except OSError:
            return subprocess.call(["/bin/sh", "-c", self.cmd])
        try:
            r = self.lookup(m)
            if r is not None and self.restore(r):
                touch(self.path("obj/m", m))
                log("hit " + self.outs[0])
                return 0
        except OSError as e:                     # (a hit that could not be written: the step runs as without the cache)
            print("buildcache: %s: not restored (%s); compiling" % (self.outs[0], e), file=sys.stderr)
        rc = subprocess.call(["/bin/sh", "-c", self.cmd])
        if rc == 0:
            try:
                self.store(m)
            except OSError as e:
                print("buildcache: not stored (%s)" % e, file=sys.stderr)
        log("miss " + self.outs[0])
        return rc


def ll_paths_free(b: bytes, roots: Roots) -> bool:
    """LLVM IR where a root may be written over: only in the module's name, source_filename and metadata (DIFile's
    strings have no length in their type), never in a constant (c"...": its type carries the length)."""
    for line in b.split(b"\n"):
        if roots.has_root(line) and not (line.startswith(b"; ModuleID") or line.startswith(b"source_filename")
                                         or line.startswith(b"!")):
            return False
    return True


def log(what: str) -> None:
    p = os.environ.get("BUILDCACHE_LOG")
    if p:
        try:
            with open(p, "a") as f:
                f.write(what + "\n")
        except OSError:
            pass


# ---- the tools' key -----------------------------------------------------------------------------------------------

def cmd_toolkey(llvm_bin: str, files) -> str:
    h = hashlib.sha256(VERSION + b"\0")
    for name in sorted(os.listdir(llvm_bin)):
        p = os.path.join(llvm_bin, name)
        try:
            st = os.stat(p)
        except OSError:
            continue
        h.update(("%s %s %d %d\0" % (name, os.path.realpath(p), st.st_size, st.st_mtime_ns)).encode())
    for f in [__file__] + list(files):
        h.update(f.rsplit("/", 1)[-1].encode() + b"\0" + read(f) + b"\0")
    h.update(sys.version.encode())
    st = os.stat(sys.executable)
    h.update(("%s %d %d" % (os.path.realpath(sys.executable), st.st_size, st.st_mtime_ns)).encode())
    return h.hexdigest()


# ---- the generated tree -------------------------------------------------------------------------------------------

TREE_SUBS = ("src", "include", "tables", "stubs")


def tree_files(tree: str):
    out = []
    for sub in TREE_SUBS:
        top = os.path.join(tree, sub)
        for d, _, fs in os.walk(top):
            for f in fs:
                out.append(os.path.relpath(os.path.join(d, f), tree))
    if os.path.exists(os.path.join(tree, "PIN.json")):
        out.append("PIN.json")
    return sorted(out)


def cmd_tree_put(key: str, tree: str) -> int:
    base = cache_dir()
    man = {}
    for rel in tree_files(tree):
        b = read(os.path.join(tree, rel))
        blob = sha(b)
        bp = os.path.join(base, "blobs", blob[:2], blob)
        if not os.path.exists(bp):
            write_atomic(bp, b)
        else:
            touch(bp)
        man[rel] = blob
    if "PIN.json" not in man:
        return 1
    write_atomic(os.path.join(base, "gen/trees", key[:2], key), json.dumps(man, sort_keys=True).encode())
    return 0


def cmd_tree_get(key: str, tree: str) -> int:
    """KEY's tree into TREE as the generator writes one (portable.py Tree.write): a file whose bytes are the same
    keeps its time, the others are written, files the tree does not have are removed. Every blob is read before
    anything is written, so a blob evicted meanwhile leaves TREE as it was."""
    base = cache_dir()
    mp = os.path.join(base, "gen/trees", key[:2], key)
    try:
        man = json.loads(read(mp))
        data = {}
        for rel, blob in man.items():
            b = read(os.path.join(base, "blobs", blob[:2], blob))
            if sha(b) != blob:
                return 1
            data[rel] = b
    except (OSError, ValueError):
        return 1
    if os.path.exists(tree) and os.listdir(tree) and not os.path.exists(os.path.join(tree, "PIN.json")):
        print("buildcache: %s is not a generated tree (no PIN.json): not touching it" % tree)
        return 1
    for rel in tree_files(tree):
        if rel not in data:
            os.unlink(os.path.join(tree, rel))
    for sub in TREE_SUBS:
        for d, ds, fs in sorted(os.walk(os.path.join(tree, sub), topdown=False)):
            if not os.listdir(d):
                os.rmdir(d)
    written = 0
    for rel in sorted(data, key=lambda r: (r == "PIN.json", r)):     # (PIN.json last: a whole tree only then)
        p = os.path.join(tree, rel)
        b = data[rel]
        try:
            if os.path.getsize(p) == len(b) and read(p) == b:
                continue
        except OSError:
            pass
        write_atomic(p, b)
        written += 1
    touch(mp)
    for blob in set(man.values()):
        touch(os.path.join(base, "blobs", blob[:2], blob))
    print("buildcache: tree %s from the cache (%d files, %d written)" % (key[:12], len(data), written))
    return 0


# ---- size ---------------------------------------------------------------------------------------------------------

def walk_files(base: str):
    for d, _, fs in os.walk(base):
        for f in fs:
            p = os.path.join(d, f)
            try:
                st = os.lstat(p)
            except OSError:
                continue
            yield p, st


def cmd_evict(cap_gb: float, force: bool) -> int:
    """Least recently used first down to 90% of the cap. At most once in 10 minutes unless --force;
    one evictor at a time (a lock file; a reader that finds a file gone takes it as a miss)."""
    import fcntl
    import time
    base = cache_dir()
    os.makedirs(base, exist_ok=True)
    stamp = os.path.join(base, ".evicted")
    if not force:
        try:
            if time.time() - os.stat(stamp).st_mtime < 600:
                return 0
        except OSError:
            pass
    with open(os.path.join(base, ".evict.lock"), "w") as lk:
        try:
            fcntl.flock(lk, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            return 0
        with open(stamp, "w"):
            pass
        # (last use: a hit touches what it read; the generator's AST cache is only read, so its reads count by the
        # access time, which the disk keeps to within a day: relatime)
        files = [(max(st.st_mtime, st.st_atime), st.st_blocks * 512, p) for p, st in walk_files(base)
                 if not os.path.basename(p).startswith(".")]
        total = sum(s for _, s, _ in files)
        cap = int(cap_gb * 1024 ** 3)
        if total <= cap:
            return 0
        goal = int(cap * 0.9)
        files.sort()
        n = 0
        for _, s, p in files:
            if total <= goal:
                break
            try:
                os.unlink(p)
                total -= s
                n += 1
            except OSError:
                pass
        print("buildcache: evicted %d files, %.1f GB left (cap %.0f GB)" % (n, total / 1024 ** 3, cap_gb))
    return 0


def cmd_stats() -> int:
    base = cache_dir()
    for sub in ("obj/m", "obj/r", "blobs", "gen/astcache", "gen/memo", "gen/trees"):
        n = s = 0
        for _, st in walk_files(os.path.join(base, sub)):
            n += 1
            s += st.st_blocks * 512
        print("%-14s %8d files %8.1f MB" % (sub, n, s / 1024 ** 2))
    return 0


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    c = sys.argv[1]
    if c == "run":
        sys.exit(Step(sys.argv[2:]).run())
    if c == "toolkey":
        print(cmd_toolkey(sys.argv[2], sys.argv[3:]))
        return
    if c == "tree-get":
        sys.exit(cmd_tree_get(sys.argv[2], sys.argv[3]))
    if c == "tree-put":
        sys.exit(cmd_tree_put(sys.argv[2], sys.argv[3]))
    if c == "evict":
        cap = float(os.environ.get("BUILDCACHE_CAP_GB", "25"))
        if "--cap" in sys.argv:
            cap = float(sys.argv[sys.argv.index("--cap") + 1])
        sys.exit(cmd_evict(cap, "--force" in sys.argv))
    if c == "stats":
        sys.exit(cmd_stats())
    raise SystemExit(__doc__)


if __name__ == "__main__":
    main()
