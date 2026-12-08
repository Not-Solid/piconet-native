"""asmcheck.py FN.s FILE.c: the float instructions (lfs from a register, ps_*, psq_*) of a decomp assembly function in order,
against its register-for-register C transcription in FILE.c (the function of the same name: `fX = ps_op(...)`, PSQ_L,
PSQ_ST, lfs). Prints EQUAL or the first difference. SPDX-License-Identifier: MPL-2.0
This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/."""
import re, sys
S, C = sys.argv[1], sys.argv[2]
def norm_off(o):
    o = o.strip()
    return hex(int(o, 16)) if o else '0x0'
asm = []
started = False
for line in open(S):
    m = re.search(r'\*/\s*(\S+)\s*(.*)$', line)
    if not m: continue
    op, args = m.group(1), m.group(2).replace(' ', '')
    if not (op.startswith('ps') or op == 'lfs' and '@sda21' not in args): continue
    if op == 'lfs':  # lfs f8, 0x0(r28)
        d, mem = args.split(',', 1); off, reg = re.match(r'(.*)\((r\d+)\)', mem).groups()
        asm.append(f'lfs {d} {reg}'); continue
    a = args.split(',')
    if op in ('psq_l', 'psq_st') and '(r1)' in a[1]:
        continue   # the prologue's and epilogue's saves of nonvolatile pairs
    if op in ('psq_l', 'psq_st'):
        off, reg = re.match(r'(.*)\((r\d+)\)', a[1]).groups()
        asm.append(f'{op} {a[0]} {reg}+{norm_off(off)} w{a[2]} {a[3]}')
    elif op in ('psq_lu', 'psq_stu'):
        off, reg = re.match(r'(.*)\((r\d+)\)', a[1]).groups()
        asm.append(f'{op} {a[0]} {reg}+={norm_off(off)} w{a[2]} {a[3]}')
    elif op == 'psq_stux':
        asm.append(f'psq_stux {a[0]} {a[1]}+={a[2]} w{a[3]} {a[4]}')
    else:
        asm.append(f'{op} ' + ' '.join(a))
# C
name = re.search(r'\.fn (\w+)', open(S).read()).group(1)
src = open(C).read()
body = re.search(r'\n(?:void|u32|s32) ' + name + r'\(.*?\n\{(.*?)\n\}', src, re.S).group(1)
cs = []
for line in body.splitlines():
    line = line.strip()
    m = re.match(r'(f\d+) = (ps_\w+)\((.*)\);', line)
    if m:
        d, op, args = m.groups(); args = [x.strip() for x in args.split(',')]
        # C order: madd(a, c, b) -> asm d,a,c,b ; add(a,b) ; mul(a,c) ; merge(a,b)
        cs.append(f'{op} {d} ' + ' '.join(args)); continue
    m = re.match(r'(f\d+) = PSQ_L\((r\d+)(?: \+ (0x[0-9A-Fa-f]+))?, (\d), (\d)\);', line)
    if m:
        d, r, o, w, q = m.groups(); cs.append(f'psq_l {d} {r}+{hex(int(o or "0", 16))} w{w} qr{q}'); continue
    m = re.match(r'PSQ_ST\((r\d+)(?: \+ (0x[0-9A-Fa-f]+))?, (f\d+), (\d), (\d)\);', line)
    if m:
        r, o, d, w, q = m.groups(); cs.append(f'psq_st {d} {r}+{hex(int(o or "0", 16))} w{w} qr{q}'); continue
    m = re.match(r'(f\d+) = PSQ_L\((r\d+) \+= (0x[0-9A-Fa-f]+|\d+), (\d), (\d)\);', line)
    if m:
        d, r, o, w, q = m.groups(); cs.append(f'psq_lu {d} {r}+={hex(int(o, 0))} w{w} qr{q}'); continue
    m = re.match(r'PSQ_ST\((r\d+) \+= (0x[0-9A-Fa-f]+|\d+|r\d+), (f\d+), (\d), (\d)\);', line)
    if m:
        r, o, d, w, q = m.groups()
        if o.startswith('r'): cs.append(f'psq_stux {d} {r}+={o} w{w} qr{q}')
        else: cs.append(f'psq_stu {d} {r}+={hex(int(o, 0))} w{w} qr{q}')
        continue
    m = re.match(r'(f\d+) = lfs\((r\d+)\);', line)
    if m: cs.append(f'lfs {m.group(1)} {m.group(2)}'); continue
    if re.search(r'\bf\d+\b.*=|PSQ|ps_', line) and not line.startswith('pair') and not line.startswith('f27') and 'lfs(0x' not in line:
        cs.append('UNPARSED ' + line)
ok = asm == cs
print(name, 'asm', len(asm), 'C', len(cs), 'EQUAL' if ok else 'DIFFER')
if not ok:
    for i, (a, c) in enumerate(zip(asm, cs)):
        if a != c: print(i, 'asm:', a, '| C:', c); break
    if len(asm) != len(cs): print('tail asm', asm[len(cs):len(cs)+3], 'tail C', cs[len(asm):len(asm)+3])
