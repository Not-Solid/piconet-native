#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""cache-evict.py: the shared build cache's size (buildcache.py's cache; README.md "The shared build cache").

  cache-evict.py after-build MISSES [--no-walk]   build-fast.sh's last step: MISSES compiles were stored by this
        build. Cheap (a few small files read, no walk): the cache's size is estimated as the last walk's total plus
        the misses since, each at that walk's average for a stored compile. Only when the estimate is over the cap
        (BUILDCACHE_CAP_GB, default 60), or the last walk is older than a day (builds from copies older than this
        file report no misses), a walk is started: a process of its own, with none of the caller's files open (the
        build queue, the build folder's lock, a landing's lock, the house locks) and not waited for.
        --no-walk: count the misses, never start a walk (a landing's build: BUILD_CACHE_EVICT=0).
  cache-evict.py walk [--cap GB]                  the walk itself, one at a time (.evict.lock): every file's size;
        over the cap, the least recently used go until 90% of it is left. Prints what it did.
  cache-evict.py state                            the last walk and the estimate now

Why not at every build: on 2026-11-17 a walk took 10-15 minutes in disk wait (the generator's AST cache alone is
hundreds of thousands of files), one started at the end of a build every 10 minutes, so one was nearly always
running: the disk was busy with it and every step of every build waited for the disk (a landing's build of 127
steps took 414 s instead of ~10 s), and the build that started it waited for it.

Files in the cache folder: .evict-state (the last walk: time, bytes, files, bytes for a miss, seconds), .grown (a
line for each build since: its misses), .evict.log (what each walk did), .evict.lock. .evicted is the stamp of
buildcache.py's own `evict`, which build-fast.sh copies from before this file still run: it is kept dated ahead,
so those copies neither walk nor evict at their cap of 25 GB. (buildcache.py keeps that command because its text
is in every compile's key: a change to it empties the cache for every worktree. Take it out with the next change
that has to touch buildcache.py anyway.)
"""
import fcntl
import json
import os
import subprocess
import sys
import time

sys.dont_write_bytecode = True                 # (no __pycache__ beside the build's tools)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from buildcache import cache_dir, walk_files  # noqa: E402

CAP_GB = 60.0
RESYNC_S = 24 * 3600
AHEAD_S = 10 * 365 * 24 * 3600


def cap_bytes() -> int:
    gb = float(os.environ.get("BUILDCACHE_CAP_GB", CAP_GB))
    if "--cap" in sys.argv:
        gb = float(sys.argv[sys.argv.index("--cap") + 1])
    return int(gb * 1024 ** 3)


def read_state(base: str):
    try:
        with open(os.path.join(base, ".evict-state")) as f:
            s = json.load(f)
        return s if isinstance(s.get("bytes"), int) and isinstance(s.get("time"), (int, float)) else None
    except (OSError, ValueError, AttributeError):
        return None


def grown(base: str) -> int:
    n = 0
    try:
        with open(os.path.join(base, ".grown")) as f:
            for line in f:
                if line.strip().isdigit():
                    n += int(line)
    except OSError:
        pass
    return n


def estimate(base: str):
    """(the state, the estimated bytes now); (None, None) before the first walk"""
    s = read_state(base)
    if s is None:
        return None, None
    return s, s["bytes"] + grown(base) * int(s.get("per_miss", 0))


def old_stamp_ahead(base: str) -> None:
    p = os.path.join(base, ".evicted")
    try:
        t = time.time() + AHEAD_S
        if not os.path.exists(p):
            with open(p, "w"):
                pass
        if os.stat(p).st_mtime < t - 24 * 3600:
            os.utime(p, (t, t))
    except OSError:
        pass


def walking(base: str) -> bool:
    try:
        with open(os.path.join(base, ".evict.lock"), "a") as lk:
            fcntl.flock(lk, fcntl.LOCK_EX | fcntl.LOCK_NB)
        return False
    except OSError:
        return True


def cmd_after_build(misses: int, no_walk: bool) -> int:
    base = cache_dir()
    os.makedirs(base, exist_ok=True)
    old_stamp_ahead(base)
    if misses > 0:
        with open(os.path.join(base, ".grown"), "a") as f:
            f.write("%d\n" % misses)
    if no_walk:
        return 0
    s, est = estimate(base)
    cap = cap_bytes()
    if s is None:
        why = "no walk yet"
    elif est > cap:
        why = "about %.1f GB, over the cap of %.0f GB" % (est / 1024 ** 3, cap / 1024 ** 3)
    elif time.time() - s["time"] > RESYNC_S:
        why = "the last walk is a day old"
    else:
        return 0
    if walking(base):
        return 0
    with open(os.path.join(base, ".evict.log"), "a") as log:
        subprocess.Popen([sys.executable, "-I", os.path.abspath(__file__), "walk", "--cap", repr(cap / 1024 ** 3)],
                         stdin=subprocess.DEVNULL, stdout=log, stderr=log, close_fds=True, start_new_session=True,
                         cwd=base)
    print("cache-evict: the cache's size is being checked on the side (%s); nothing waits for it" % why)
    return 0


def cmd_walk() -> int:
    base = cache_dir()
    os.makedirs(base, exist_ok=True)
    cap = cap_bytes()
    with open(os.path.join(base, ".evict.lock"), "a") as lk:
        try:
            fcntl.flock(lk, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            print("cache-evict: another walk is running")
            return 0
        t0 = time.time()
        # the misses counted from here on stay for the next estimate (this walk sees some of them: over, not under)
        try:
            os.unlink(os.path.join(base, ".grown"))
        except OSError:
            pass
        # (last use: a hit touches what it read; the generator's AST cache is only read, so its reads count by the
        # access time, which the disk keeps to within a day: relatime)
        files = [(max(st.st_mtime, st.st_atime), st.st_blocks * 512, p) for p, st in walk_files(base)
                 if not os.path.basename(p).startswith(".")]
        total = sum(s for _, s, _ in files)
        results = sum(1 for _, _, p in files if "/obj/r/" in p)
        per_miss = total // max(1, results)        # everything a stored compile brings (its blobs, its manifest)
        n = 0
        if total > cap:
            goal = int(cap * 0.9)
            files.sort()
            for _, s, p in files:
                if total <= goal:
                    break
                try:
                    os.unlink(p)
                    total -= s
                    n += 1
                except OSError:
                    pass
        secs = time.time() - t0
        state = {"time": time.time(), "bytes": total, "files": len(files) - n, "per_miss": per_miss,
                 "walk_s": round(secs, 1), "evicted": n}
        tmp = os.path.join(base, ".evict-state.tmp.%d" % os.getpid())
        with open(tmp, "w") as f:
            json.dump(state, f)
        os.replace(tmp, os.path.join(base, ".evict-state"))
        old_stamp_ahead(base)
        print("cache-evict: %s: %d files, %.1f GB (cap %.0f GB), %d removed, walked in %.0f s"
              % (time.strftime("%Y-%m-%d %H:%M"), len(files) - n, total / 1024 ** 3, cap / 1024 ** 3, n, secs))
    return 0


def cmd_state() -> int:
    base = cache_dir()
    s, est = estimate(base)
    if s is None:
        print("cache-evict: no walk yet (%s)" % base)
        return 0
    print("cache-evict: last walk %s: %d files, %.1f GB, %d removed, %.0f s; %d misses since, about %.1f GB now "
          "(cap %.0f GB)" % (time.strftime("%Y-%m-%d %H:%M", time.localtime(s["time"])), s.get("files", 0),
                             s["bytes"] / 1024 ** 3, s.get("evicted", 0), s.get("walk_s", 0), grown(base),
                             est / 1024 ** 3, cap_bytes() / 1024 ** 3))
    return 0


def main() -> int:
    c = sys.argv[1] if len(sys.argv) > 1 else ""
    if c == "after-build" and len(sys.argv) > 2 and sys.argv[2].isdigit():
        return cmd_after_build(int(sys.argv[2]), "--no-walk" in sys.argv)
    if c == "walk":
        return cmd_walk()
    if c == "state":
        return cmd_state()
    sys.stderr.write(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
