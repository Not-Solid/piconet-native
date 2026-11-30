#!/usr/bin/env python3
"""chunks.py NM CHUNKS INDEX ADDR...: the module's chunk objects a test links: the chunks of the given guest
addresses and, transitively, every chunk whose function their code calls (func_ADDR, func_ADDR_closed,
func_ADDR_budget). INDEX caches each chunk's defined and undefined symbols (built on first use)."""
import os, re, subprocess, sys

nm, chunks, index, roots = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
if not os.path.exists(index):
    files = sorted(f for f in os.listdir(chunks) if f.endswith(".o"))
    out = []
    for i in range(0, len(files), 400):
        part = [os.path.join(chunks, f) for f in files[i:i + 400]]
        out.append(subprocess.run([nm, "--no-sort"] + part, check=True, capture_output=True, text=True).stdout)
    with open(index + ".tmp", "w") as f:
        f.write("".join(out))
    os.replace(index + ".tmp", index)

defines, uses, cur = {}, {}, None
fn = re.compile(r"^func_([0-9A-F]{8})(?:_closed|_budget)?$")
for line in open(index):
    line = line.rstrip("\n")
    if line.endswith(".o:"):
        cur = line[:-1]
        uses[cur] = set()
        continue
    parts = line.split()
    if not parts or cur is None:
        continue
    m = fn.match(parts[-1])
    if not m:
        continue
    if parts[0] == "U":
        uses[cur].add(m.group(1))
    else:
        defines[m.group(1)] = cur

todo = [r.upper() for r in roots]
seen, objs = set(), set()
while todo:
    a = todo.pop()
    if a in seen:
        continue
    seen.add(a)
    o = defines.get(a)
    if o is None:
        sys.exit(f"chunks.py: no chunk defines func_{a}")
    if o in objs:
        continue
    objs.add(o)
    todo.extend(uses[o])
print("\n".join(sorted(objs)))
