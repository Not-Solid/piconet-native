#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# arity.py SRC: direct calls in the decomp source that pass fewer arguments than the callee's definition takes.
# On the Gekko the missing ones are the r3..r10 the retail code left; natively they are whatever the x86 registers
# held, which is often the same value by luck (an argument passed straight through) and sometimes not. One line a
# call: callee, the definition's count, the call's count, file, line, text. A name defined twice (statics) can
# give false lines; each line is a lead to check against the asm, not a finding.
import os, re, sys
root = sys.argv[1]
defn = re.compile(r'^(?!\s*(?:return|if|while|for|switch|else)\b)[A-Za-z_][\w \t\*]*?\b([A-Za-z_]\w*)\s*\(([^;{}]*?)\)\s*\{', re.M)
ident = re.compile(r'\b([A-Za-z_]\w*)\s*\(')
def nparams(p):
    p = re.sub(r'\([^()]*\)', '', re.sub(r'\([^()]*\)', '', p)).strip()
    if p in ('', 'void'): return 0
    if '...' in p: return None
    return p.count(',') + 1
def strip_comments(t):
    t = re.sub(r'/\*.*?\*/', lambda m: re.sub(r'[^\n]', ' ', m.group(0)), t, flags=re.S)
    return re.sub(r'//[^\n]*', '', t)
files = []
for d, _, fs in os.walk(root):
    for f in fs:
        if f.endswith('.c') and f != 'sim_fntab.c':
            p = os.path.join(d, f); files.append((p, strip_comments(open(p, errors='replace').read())))
defs = {}
for p, t in files:
    for m in defn.finditer(t):
        k = nparams(m.group(2))
        if k is not None: defs.setdefault(m.group(1), k)
def args_at(t, i):
    depth = 0; n = 0; nonempty = False
    for j in range(i, min(len(t), i + 4000)):
        c = t[j]
        if c == '(':
            depth += 1
            if depth > 1: nonempty = True
        elif c == ')':
            depth -= 1
            if depth == 0: return (n + 1 if nonempty else 0), j
        elif depth == 1:
            if c == ',': n += 1
            elif not c.isspace(): nonempty = True
    return None, i
out = 0
for p, t in files:
    for m in ident.finditer(t):
        name = m.group(1)
        if name not in defs: continue
        line_start = t.rfind('\n', 0, m.start()) + 1
        pre = t[line_start:m.start()]
        if re.search(r'^\s*(extern\b|static\b|typedef\b|#)', pre) or re.match(r'^[A-Za-z_][\w \t\*]*$', pre) and not re.search(r'[=(,]', pre) and re.match(r'^\s*(u8|u16|u32|s8|s16|s32|f32|f64|void|int|char|unsigned|uint\w*|int\w*|struct\s+\w+|[A-Z]\w*)\b', pre):
            continue                                    # a declaration or definition
        n, end = args_at(t, m.end() - 1)
        if n is None or n >= defs[name]: continue
        ln = t.count('\n', 0, m.start()) + 1
        out += 1
        print(f'{name}\t{defs[name]}\t{n}\t{os.path.relpath(p, root)}\t{ln}\t{" ".join(t[m.start():end+1].split())[:120]}')
print(out, 'calls pass fewer arguments than the definition takes', file=sys.stderr)
