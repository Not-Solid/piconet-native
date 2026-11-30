#!/usr/bin/env python3
"""imm-seed-merge.py OUT IN [IN...]: join the immediate forms' key files (AURORA_FZR_IMM_SEED_OUT, render1 step 5, decision 19;
the census's --list-out) into the one seed `fzr_imm_seed.bin`, format 3 (render1-a3r2, render1 step 10 (3b); lib/fzr/imm_seed_file.hpp:
a 36-byte head "fzrimms\\0", u32 format 3, u32 the config's size, u32 the config's version, u32 the record count, u32 the shader's
size, u32 its offset in the config, u32 the shader count; the shaders' bytes once each; then each record u32 its shader's index,
u32 its caller, u32 its route, and the config's other bytes). An input of format 2 is read with caller 0 (a rule's key), and so is one of format 1 (render1 step 10, the kept key files' merge:
a 24-byte head "fzrimms\\0", u32 format 1, u32 the config's size, u32 its version, u32 the count; then the whole configs), whose
config's size and version must be the first format 2 / 3 file's. Every
input's form must match the first's (one build's config); a (key, caller, route) met in several files is kept once, and a key's
caller-0 record is dropped where the same key has a caller (the program expands a key by its caller: caller 0 adds nothing); the
records come out sorted by their whole bytes, so the same records make the same file. Prints the count of each input and of the
seed (records, distinct keys, records with a caller)."""
import struct
import sys

HEAD = struct.Struct("<8sIIIIIII")
HEAD1 = struct.Struct("<8sIIII")  # (format 1: no shader table)


def read(path):
    with open(path, "rb") as f:
        data = f.read()
    magic, fmt, size, version, count = HEAD1.unpack_from(data, 0)
    if magic == b"fzrimms\0" and fmt == 1:
        if len(data) != HEAD1.size + count * size:
            sys.exit(f"{path}: {len(data)} bytes, the head says {count} configs of {size}")
        return (size, version, None, None), [(data[HEAD1.size + i * size:HEAD1.size + (i + 1) * size], 0, 0) for i in range(count)]
    magic, fmt, size, version, count, ssize, sat, shaders = HEAD.unpack_from(data, 0)
    if magic != b"fzrimms\0" or fmt not in (2, 3):
        sys.exit(f"{path}: not an immediate forms' key file of format 1, 2 or 3")
    head = 12 if fmt == 3 else 4
    rec = head + size - ssize
    if len(data) != HEAD.size + shaders * ssize + count * rec:
        sys.exit(f"{path}: {len(data)} bytes, the head says {shaders} shaders and {count} records")
    table = [data[HEAD.size + i * ssize:HEAD.size + (i + 1) * ssize] for i in range(shaders)]
    at, keys = HEAD.size + shaders * ssize, []
    for i in range(count):
        r = data[at + i * rec:at + (i + 1) * rec]
        (s,) = struct.unpack_from("<I", r, 0)
        who, part = struct.unpack_from("<II", r, 4) if fmt == 3 else (0, 0)
        keys.append((r[head:head + sat] + table[s] + r[head + sat:], who, part))
    return (size, version, ssize, sat), keys


def write(path, form, keys):
    size, version, ssize, sat = form
    index, table, recs = {}, [], []
    for k, who, part in keys:
        sh = k[sat:sat + ssize]
        if sh not in index:
            index[sh] = len(table)
            table.append(sh)
        recs.append(struct.pack("<III", index[sh], who, part) + k[:sat] + k[sat + ssize:])
    with open(path, "wb") as f:
        f.write(HEAD.pack(b"fzrimms\0", 3, size, version, len(keys), ssize, sat, len(table)))
        f.writelines(table)
        f.writelines(recs)


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    form, keys = None, set()
    for path in sys.argv[2:]:
        f, recs = read(path)
        if form is not None and (f[:2] != form[:2] or (f[2] is not None and form[2] is not None and f != form)):
            sys.exit(f"{path}: config form {f}, the first file's {form}")
        if form is None or form[2] is None:
            form = f
        keys.update(recs)
        print(f"{path}: {len(recs)} keys")
    if form[2] is None:
        sys.exit("no input of format 2 or 3 (the shader's place in the config)")
    named = {k for k, who, _ in keys if who != 0}
    out = sorted(r for r in keys if r[1] != 0 or r[0] not in named)
    write(sys.argv[1], form, out)
    print(f"{sys.argv[1]}: {len(out)} records, {len({k for k, _, _ in out})} keys, {sum(1 for r in out if r[1] != 0)} with a caller "
          f"(config {form[0]} bytes, version {form[1]})")


main()
