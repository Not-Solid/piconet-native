#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# genrec.py NAMES OUT_DIR HEADER...: THE RECORDER'S EXPORTS, recorded by ONE rule (fzr9-trace2; build.sh runs it).
#
# Every export in NAMES (the real DLL's own export table, build.sh) whose name begins with PREFIX (aurora_present_rec_) is
# recorded by the proxy and called back by the replayer, from its C prototype as the headers declare it, never from a list
# of record kinds. THE RULE, by the parameter's C type (and, for a byte pointer's unit, its name):
#   a scalar (uint8/16/32/64_t, int, unsigned, float, double)  its value
#   a pointer to an OPAQUE type (declared, never defined in the headers)  a HANDLE: its value; the replayer maps the live
#                         handle to the one the replayed call made (an export returning it), so later calls get the replay's
#   const T* p (T a scalar), then an integer count   the memory it points at: count x sizeof(T) bytes (a parameter named `words`: 4-byte
#                         words, the stream's XF words), recorded at the call AS FAR AS IT IS READABLE (aurora_trace.c readable:
#                         a reader may hand a count the callee never reads to its end)
#   const T* p (T a struct, or no count) sizeof(T) bytes (NULL: none)
#   T* p (+ count or not)                AN OUTPUT: what the call wrote, recorded after it; the replayer starts the buffer from
#                         the recorded bytes and compares what its call left (a byte the DLL does not write stays equal)
#   the return value                     a scalar: recorded and compared; a handle: mapped
# Anything else FAILS THE BUILD: a new export with a parameter this rule cannot size is caught here, never forwarded
# unrecorded (so is an export of PREFIX whose prototype is in none of the headers).
# Out: gen/rec_names.txt (the recorded exports: build.sh makes no jump stub for them), gen/rec_record.inc (the proxy's
# wrappers), gen/rec_replay.inc (the replayer's table and its dispatch).
import os
import re
import sys

PREFIX = "aurora_present_rec_"
SCALARS = {"uint8_t": 1, "uint16_t": 2, "uint32_t": 4, "uint64_t": 8, "int8_t": 1, "int16_t": 2, "int32_t": 4, "int64_t": 8,
           "int": 4, "unsigned": 4, "float": 4, "double": 8}
COUNTS = {"uint32_t", "uint64_t", "int", "unsigned", "uint16_t"}


def die(msg):
    print("genrec: " + msg, file=sys.stderr)
    sys.exit(1)


def strip_comments(s):
    s = re.sub(r"/\*.*?\*/", " ", s, flags=re.S)
    return re.sub(r"//[^\n]*", " ", s)


def main():
    if len(sys.argv) < 4:
        die("NAMES OUT_DIR HEADER...")
    names = [l.strip() for l in open(sys.argv[1]) if l.strip()]
    out = sys.argv[2]
    headers = sys.argv[3:]
    text = {}
    for h in headers:
        text[h] = strip_comments(open(h, encoding="utf-8", errors="replace").read())
    alltext = "\n".join(text.values())
    defined = set(re.findall(r"\bstruct\s+(\w+)\s*\{", alltext))
    opaque = set(re.findall(r"\btypedef\s+struct\s+(\w+)\s+\w+\s*;", alltext)) - defined
    typedef_struct = {}
    for tag, alias in re.findall(r"\btypedef\s+struct\s+(\w+)\s+(\w+)\s*;", alltext):
        typedef_struct[alias] = tag
    for tag, alias in re.findall(r"\btypedef\s+struct\s+(\w+)\s*\{.*?\}\s*(\w+)\s*;", alltext, flags=re.S):
        typedef_struct[alias] = tag

    recorded = [n for n in names if n.startswith(PREFIX)]
    if not recorded:
        die("the DLL has no %s* export (nothing to record: is it the recorder's DLL?)" % PREFIX)
    protos, used = [], []
    for n in recorded:
        found = None
        for h in headers:
            m = re.search(r"([A-Za-z_][\w \t\*]*?)\b" + re.escape(n) + r"\s*\(([^()]*)\)\s*;", text[h])
            if m:
                found = (h, m)
                break
        if not found:
            die("%s is in the DLL's export table but in none of the headers: the proxy cannot record it (add its header to build.sh)" % n)
        h, m = found
        if h not in used:
            used.append(h)
        ret = re.sub(r"\b[A-Z][A-Z0-9_]*_API\b", " ", m.group(1))
        ret = re.sub(r"\b(extern|static|inline)\b", " ", ret)
        ret = " ".join(ret.replace("*", " * ").split())
        params = [p.strip() for p in m.group(2).split(",")]
        if params == ["void"] or params == [""]:
            params = []
        ps = []
        for p in params:
            p = " ".join(p.replace("*", " * ").split())
            mm = re.match(r"^(.*?)(\w+)$", p)
            if not mm or not mm.group(1).strip():
                die("%s: a parameter without a name (%r): the rule needs names" % (n, p))
            ps.append({"type": mm.group(1).strip(), "name": mm.group(2)})
        protos.append({"name": n, "ret": ret, "params": ps})

    def classify(t, what):
        const = re.search(r"\bconst\b", t) is not None
        stars = t.count("*")
        base = " ".join(re.sub(r"\bconst\b", " ", t).replace("*", " ").split())
        if base.startswith("struct "):
            base = base[7:]
        if stars == 0:
            if base in SCALARS:
                return {"kind": "scalar", "base": base}
            if base == "void" and what.endswith(" return"):
                return {"kind": "void"}
            die("%s: %r is not a type the rule records" % (what, t))
        if stars != 1:
            die("%s: %r (a pointer to a pointer): the rule cannot size it" % (what, t))
        tag = typedef_struct.get(base, base)
        if tag in opaque or base in opaque:
            return {"kind": "handle", "base": base}
        if base in SCALARS or tag in defined:
            return {"kind": "in" if const else "out", "base": base}
        die("%s: %r points at a type the headers do not define (not opaque either): the rule cannot size it" % (what, t))

    for pr in protos:
        pr["retc"] = classify(pr["ret"], pr["name"] + " return")
        ps = pr["params"]
        for i, p in enumerate(ps):
            c = classify(p["type"], "%s(%s)" % (pr["name"], p["name"]))
            if c["kind"] in ("in", "out"):
                nxt = ps[i + 1] if i + 1 < len(ps) else None
                if nxt and " ".join(nxt["type"].split()) in COUNTS and c["base"] in SCALARS:  # (a run of scalars; a struct pointer is one struct)
                    c["count"] = nxt["name"]
                    c["unit"] = "4" if p["name"] == "words" else "sizeof(%s)" % c["base"]
                elif c["base"] in SCALARS and c["base"] != "void":
                    c["unit"] = "sizeof(%s)" % c["base"]
                else:
                    c["unit"] = "sizeof(%s)" % c["base"]
            p["c"] = c

    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "rec_names.txt"), "w") as f:
        for pr in protos:
            f.write(pr["name"] + "\n")
    inc = "".join('#include "%s"\n' % os.path.basename(h) for h in used)

    def size_expr(p, prefix=""):
        c = p["c"]
        if "count" in c:
            return "(uint32_t)((uint64_t)(%s%s) * %s)" % (prefix, c["count"], c["unit"])
        return "(uint32_t)%s" % c["unit"]

    def decl(p):
        return "%s %s" % (p["type"], p["name"])

    # ---- the proxy's wrappers
    r = ["/* made by genrec.py from the DLL's export table and the headers: every %s* export, recorded by the rule */" % PREFIX, inc,
         "enum { REC_EXPORTS = %d };" % len(protos),
         "static const char* const kRecNames[REC_EXPORTS] = {%s};" % ", ".join('"%s"' % p["name"] for p in protos)]
    for k, pr in enumerate(protos):
        ps = pr["params"]
        sig = ", ".join(decl(p) for p in ps) or "void"
        ret = pr["ret"]
        rk = pr["retc"]["kind"]
        call_args = ", ".join(p["name"] for p in ps)
        ptype = "%s (*)(%s)" % (ret, ", ".join(p["type"] for p in ps) or "void")
        body = []
        body.append("  RecBuf b; rec_begin(&b);")
        for p in ps:
            c = p["c"]
            if c["kind"] == "scalar":
                body.append("  rec_put(&b, &%s, sizeof %s);" % (p["name"], p["name"]))
            elif c["kind"] == "handle":
                body.append("  { const uint64_t h = (uint64_t)(uintptr_t)%s; rec_put(&b, &h, 8); }" % p["name"])
            elif c["kind"] == "in":  # (a counted run: as far as it is readable; a struct: whole, the callee reads it all)
                body.append("  %s(&b, %s, %s ? %s : 0);" % ("rec_mem" if "count" in c else "rec_whole", p["name"], p["name"], size_expr(p)))
        if rk == "void":
            body.append("  REAL(%s, %s)(%s);" % (pr["name"], ptype, call_args))
        else:
            body.append("  %s ret = REAL(%s, %s)(%s);" % (ret, pr["name"], ptype, call_args))
        for p in ps:
            if p["c"]["kind"] == "out":  # (what the call wrote: whole)
                body.append("  rec_whole(&b, %s, %s ? %s : 0);" % (p["name"], p["name"], size_expr(p)))
        if rk == "scalar":
            body.append("  rec_put(&b, &ret, sizeof ret);")
        elif rk == "handle":
            body.append("  { const uint64_t h = (uint64_t)(uintptr_t)ret; rec_put(&b, &h, 8); }")
        body.append("  rec_end(&b, %d);" % k)
        if rk != "void":
            body.append("  return ret;")
        r.append("%s %s(%s) {\n%s\n}" % (ret, pr["name"], sig, "\n".join(body)))
    open(os.path.join(out, "rec_record.inc"), "w").write("\n".join(r) + "\n")

    # ---- the replayer's dispatch: rec_call(k, payload, n) -> 0 equal, 1 an output / return differed, -1 a bad record
    q = ["/* made by genrec.py: the replayer's side of the rule (rec_record.inc's records, called back in their order) */", inc,
         "enum { REC_EXPORTS = %d };" % len(protos),
         "static const char* const kRecNames[REC_EXPORTS] = {%s};" % ", ".join('"%s"' % p["name"] for p in protos),
         "static void* s_rec_fn[REC_EXPORTS];",
         "static int rec_call(uint32_t k, const uint8_t* at, const uint8_t* end) {",
         "  int differed = 0;",
         "  switch (k) {"]
    for k, pr in enumerate(protos):
        ps = pr["params"]
        rk = pr["retc"]["kind"]
        ptype = "%s (*)(%s)" % (pr["ret"], ", ".join(p["type"] for p in ps) or "void")
        q.append("  case %d: {  /* %s */" % (k, pr["name"]))
        for p in ps:
            c = p["c"]
            nm = "a_" + p["name"]
            if c["kind"] == "scalar":
                q.append("    %s %s; if (!take(&at, end, &%s, sizeof %s)) return -1;" % (c["base"], nm, nm, nm))
            elif c["kind"] == "handle":
                q.append("    uint64_t h_%s; if (!take(&at, end, &h_%s, 8)) return -1;" % (p["name"], p["name"]))
                q.append("    %s %s = (%s)handle_of(h_%s); if (h_%s && !%s) return -2;" % (p["type"], nm, p["type"], p["name"], p["name"], nm))
            elif c["kind"] == "in":
                q.append("    uint32_t n_%s; const uint8_t* m_%s; if (!take_mem(&at, end, &m_%s, &n_%s)) return -1;" % ((p["name"],) * 4))
                q.append("    %s %s = (%s)(n_%s ? (const void*)m_%s : NULL);" % (p["type"], nm, p["type"], p["name"], p["name"]))
            elif c["kind"] == "out":
                q.append("    %s %s = NULL; uint8_t* w_%s = NULL;" % (p["type"], nm, p["name"]))
        outs = [p for p in ps if p["c"]["kind"] == "out"]
        # outputs follow the inputs in the record: read them now (the buffers start as the live call left them)
        for p in outs:
            nm = "a_" + p["name"]
            q.append("    uint32_t n_%s; const uint8_t* m_%s; if (!take_mem(&at, end, &m_%s, &n_%s)) return -1;" % ((p["name"],) * 4))
            q.append("    if (n_%s) { w_%s = (uint8_t*)scratch(%d, n_%s); memcpy(w_%s, m_%s, n_%s); %s = (%s)(void*)w_%s; }" % (
                p["name"], p["name"], outs.index(p), p["name"], p["name"], p["name"], p["name"], nm, p["type"], p["name"]))
        args = ", ".join("a_" + p["name"] for p in ps)
        if rk == "void":
            q.append("    ((%s)s_rec_fn[%d])(%s);" % (ptype, k, args))
        else:
            q.append("    %s got = ((%s)s_rec_fn[%d])(%s);" % (pr["ret"], ptype, k, args))
        for p in outs:
            q.append("    if (n_%s && memcmp(w_%s, m_%s, n_%s) != 0) differed = 1;" % ((p["name"],) * 4))
        if rk == "scalar":
            q.append("    %s want; if (!take(&at, end, &want, sizeof want)) return -1; if (memcmp(&want, &got, sizeof got) != 0) differed = 1;" % pr["ret"])
        elif rk == "handle":
            q.append("    uint64_t want; if (!take(&at, end, &want, 8)) return -1; handle_made(want, (void*)got);")
        q.append("    break; }")
    q += ["  default: return -1;", "  }", "  return at == end ? differed : -1;", "}"]
    open(os.path.join(out, "rec_replay.inc"), "w").write("\n".join(q) + "\n")
    print("genrec: %d %s* exports recorded by the rule (%s); headers %s" % (
        len(protos), PREFIX, " ".join(p["name"][len(PREFIX):] for p in protos), " ".join(os.path.basename(h) for h in used)))


main()
