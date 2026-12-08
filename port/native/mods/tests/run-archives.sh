#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# run-archives.sh [BUILD]: builds and runs test_archives.cpp (the zip and 7z readers) on Linux. BUILD (default
# ~/projects/native-create-arc-build/linux) is a folder of its own: the test binaries and BUILD/work, the made-up archives
# (rewritten on every run, never deleted here). The made-up and hostile cases run under AddressSanitizer and UBSan; the
# owner's real archives (read only, skipped when not there) with -O2, for time and peak memory.
# Run under the house locks: flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); M=$(cd "$here/.." && pwd); N=$(cd "$M/.." && pwd)
B=${1:-$HOME/projects/native-create-arc-build/linux}
mkdir -p "$B/work/py/deflate" "$B/work/py/stream"
SRC="$M/src/archive_zip.cpp $M/src/archive_7z.cpp $here/test_archives.cpp"
FLAGS="-std=c++17 -g -Wall -Wextra -I $M/src -I $N/menu/third_party"
g++ $FLAGS -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined $SRC -llzma -o "$B/test_archives_asan" &
g++ $FLAGS -O2 $SRC -llzma -o "$B/test_archives" &
wait %1 && wait %2
# zips Python's zipfile makes: deflate, data descriptors (written to a stream that cannot seek), 70,000 entries (the
# zip64 end record); each entry's bytes beside them, by its index
python3 -I - "$B/work/py" <<'PY'
import io, os, random, sys, zipfile
d = sys.argv[1]
rnd = random.Random(1)
entries = [("dir/", None), ("dir/text.txt", b"hello world\n" * 5000),
           ("dir/random.bin", bytes(rnd.getrandbits(8) for _ in range(200000))), ("empty.txt", b""),
           ("mixed.bin", b"".join(bytes([rnd.getrandbits(8)]) * rnd.randrange(1, 40) for _ in range(20000)))]
class Stream(io.RawIOBase):
    def __init__(self, f): self.f = f
    def writable(self): return True
    def write(self, b): return self.f.write(b)
    def tell(self): raise OSError("cannot tell")
for name in ("deflate", "stream"):
    with open(f"{d}/{name}.zip", "wb") as f:
        with zipfile.ZipFile(f if name == "deflate" else Stream(f), "w", zipfile.ZIP_DEFLATED) as z:
            for i, (n, b) in enumerate(entries):
                if b is None:
                    z.writestr(n, b"")
                else:
                    z.writestr(n, b)
                    open(f"{d}/{name}/{i}", "wb").write(b)
with zipfile.ZipFile(f"{d}/many.zip", "w", zipfile.ZIP_STORED) as z:
    for i in range(70000):
        z.writestr(f"f/{i}.txt", f"f/{i}.txt")
PY
D="${MOD_ARCHIVES:-$HOME/Downloads}"; S=/mnt/d/FZero/mod-study
"$B/test_archives_asan" made "$B/work" "$D/tron_aeropolis.7z" "$D/am_tron_gf_tron.7z"
for z in luminouscity.zip gxtreme_v5.zip f-zero_gx_unleashed_504_all_versions_.zip; do "$B/test_archives" zip "$D/$z"; done
"$B/test_archives" 7z "$D/tron_aeropolis.7z" "$S/tron-aero"
"$B/test_archives" 7z "$D/am_tron_gf_tron.7z" "$S/tron-am"
# one solid block of 384 MiB: streamed, so reading it holds one entry at most
"$B/test_archives" bigmake "$B/work/big.7z"
"$B/test_archives" bigread "$B/work/big.7z" last
"$B/test_archives" bigread "$B/work/big.7z" all
echo "archives: all passed"
