#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Tests of the portable pass. Run: python3 -m unittest discover -s port/native/portable/tests

No decomp and no game file is needed: every input is a few lines written here. The cases about fused
multiply-adds are the probe functions MWCC GC/1.3.2 was measured on (README, "How MWCC contracts"); the
expected output is what that compiler emitted. They need clang (PORTABLE_CLANG, or clang on PATH) and are
skipped without it.
"""
import os
import shutil
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import astpass      # noqa: E402
import clex         # noqa: E402
import kernels      # noqa: E402
import macros       # noqa: E402
import memrule      # noqa: E402
import signatures   # noqa: E402
import sites        # noqa: E402
import textpass     # noqa: E402
import units        # noqa: E402

CLANG = os.environ.get("PORTABLE_CLANG") or shutil.which("clang")
MTX = {"lbl_8006DBAC", "lbl_8006D0B4"}


def run(src, header=False):
    r = textpass.run(src, MTX, is_header=header, add_includes=False)
    return textpass.finish(r), r


class Lexer(unittest.TestCase):
    def test_comments_and_strings_are_not_code(self):
        toks = clex.lex('int a; /* long b; */ char *s = "long"; // long\n')
        self.assertNotIn("long", [t.text for t in toks if t.kind == "id"])

    def test_directive_is_one_token(self):
        toks = clex.lex("#define A(x) \\\n  ((x) + 1)\nint y;\n")
        self.assertEqual([t.kind for t in toks][:2], ["pp", "id"])

    def test_nested_edits(self):
        src = "x = a * f(b) + c;"
        ed = clex.Edits(src)
        ed.replace(8, 9, "g", "rename")                              # f -> g
        ed.rearrange(4, 16, ["fma(", (4, 5), ", ", (8, 12), ", ", (15, 16), ")"], "fma")
        self.assertEqual(ed.apply(), "x = fma(a, g(b), c);")

    def test_masked_keeps_length_and_lines(self):
        src = "__declspec(x) int\nlong y;\n"
        ed = clex.Edits(src)
        ed.replace(0, 14, "", "declspec")
        ed.replace(18, 22, "int", "long")
        m = ed.masked()
        self.assertEqual(len(m), len(src))
        self.assertEqual(m.count("\n"), src.count("\n"))
        self.assertIn("int ", m)


class Units(unittest.TestCase):
    TU = "#include \"types.h\"\n\n/* fzgx:begin fn_a */\nint fn_a(void) { return 1; }\n/* fzgx:end fn_a */\n\n" \
         "/* fzgx:begin fn_b noprologue */\nint fn_b(void) { return 2; }\n/* fzgx:end fn_b */\n"

    def test_prologue_rule(self):
        tf = units.parse(self.TU)
        self.assertTrue(tf.unit_text("fn_a").startswith('#include "types.h"'))
        self.assertEqual(tf.unit_text("fn_b"), "int fn_b(void) { return 2; }\n")
        self.assertIsNone(tf.unit_text("fn_c"))


class TextPasses(unittest.TestCase):
    def test_pool_primer_goes_real_function_stays(self):
        src = ('#pragma section code_type ".fzgxpool"\n'
               '__declspec(section ".fzgxpool") static void fzgx_pool_prime1(void) {\n    volatile float s;\n    s = 1.0f;\n}\n'
               '#pragma section code_type ".text"\n'
               "static const u32 fzgx_pool_table1[2] = {1, 2};\n"
               "f32 fn_1(f32 a) { return a; }\n")
        out, r = run(src)
        self.assertEqual(out, "f32 fn_1(f32 a) { return a; }\n")
        self.assertEqual(r.counts["pool"], 2)

    def test_section_push_pop(self):
        src = ('#pragma push\n#pragma section code_type ".fzgxpool"\nstatic void fzgx_primer(void) { }\n#pragma pop\n'
               "void real(void) { }\n")
        out, _ = run(src)
        self.assertEqual(out, "void real(void) { }\n")

    def test_pool_section_helper_named_outside_stays(self):
        # bg_lig.c fn_1_D6C10: a static inline helper between the primers, inlined into the real function
        src = ('#pragma section code_type ".fzgxpool"\n'
               "static inline f32 helper(void) { return 0.0f; }\n"
               "static void fzgx_pool_prime2(void) { volatile float s; s = helper(); }\n"
               '#pragma section code_type ".text"\n'
               "f32 fn_2(void) { return helper(); }\n")
        out, _ = run(src)
        self.assertIn("static inline f32 helper(void)", out)
        self.assertNotIn("fzgx_pool_prime2", out)

    def test_param_tag_gets_file_scope(self):
        import compat
        from clex import Edits, lex
        src = "extern s32 f(struct Arg0 *);\nstruct Arg0 { u32 a; };\nextern s32 f(struct Arg0 *);\n"
        ed = Edits(src)
        compat.param_tags(ed, lex(src))
        out = ed.apply()
        self.assertTrue(out.startswith("struct Arg0;\nextern s32 f(struct Arg0 *);"), out)
        self.assertEqual(out.count("struct Arg0;"), 1)

    def test_pool_object_in_use_stays(self):
        src = "static u32 fzgx_pool_native_w[1] = {7};\n#define FLAGS fzgx_pool_native_w\nu32 f(void) { return FLAGS[0]; }\n"
        out, _ = run(src)
        self.assertIn("fzgx_pool_native_w[1]", out)

    def test_renames(self):
        src = ("extern void lbl_8006DBAC(void *);\n"
               "extern u32 __OSBusClock : 0x800000F8;\n"
               "#define ABSF(x) __fabs(x)\n"
               "unsigned long f(void *p, f32 x) { lbl_8006DBAC(p); return __rlwinm(1, 2, 3, 4) + __cntlzw(5); }\n")
        out, r = run(src)
        self.assertNotIn("extern void lbl_8006DBAC", out)
        self.assertIn("ppc_mtx_lbl_8006DBAC(p);", out)
        self.assertIn("extern u32 __OSBusClock;", out)
        self.assertIn("#define ABSF(x) ppc_fabs(x)", out)
        self.assertIn("unsigned int f(", out)
        self.assertIn("ppc_rlwinm(1, 2, 3, 4) + ppc_cntlzw(5)", out)
        self.assertEqual(r.mtx_protos["lbl_8006DBAC"], ["extern void lbl_8006DBAC ( void * ) ;"])

    def test_mtx_prototype_list_goes(self):
        # sel_static_disp's fn_1_14267C: one statement declares two entries; it conflicted with ppc_mtx.h's prototypes
        src = ("extern u32 lbl_8006DBAC(u32),lbl_8006D0B4(u32);\n"
               "extern u32 lbl_8006DBAC(u32),g(u32);\n"
               "void f(void) { lbl_8006DBAC(32768); lbl_8006D0B4(-16384); }\n")
        out, r = run(src)
        self.assertNotIn("lbl_8006D0B4(u32)", out)
        self.assertIn("ppc_mtx_lbl_8006DBAC(32768); ppc_mtx_lbl_8006D0B4(-16384);", out)
        self.assertIn("extern u32 ppc_mtx_lbl_8006DBAC(u32),g(u32);", out)   # a mixed list stays for clang
        self.assertEqual(len(r.mtx_protos["lbl_8006D0B4"]), 1)

    def test_stage1_prototypes_go(self):
        out, r = run("extern s32 __cvt_fp2unsigned(f32);\nextern int fn_1_15578();\nint g(void);\n"
                     "u32 h(f32 x) { return __cvt_fp2unsigned(x); }\n")
        self.assertNotIn("extern s32 __cvt_fp2unsigned", out)
        self.assertNotIn("fn_1_15578", out)
        self.assertIn("int g(void);", out)
        self.assertIn("return __cvt_fp2unsigned(x);", out)
        self.assertEqual(r.counts.get("ppc-decl"), 2)

    def test_long_long_stays(self):
        out, _ = run("long long a; unsigned long b; long double c; long int d;\n")
        self.assertEqual(out, "long long a; unsigned int b; double c; int d;\n")

    def test_pack_pragma_stays(self):
        out, _ = run("#pragma pack(push, 1)\nstruct s { u8 a; u32 b; };\n#pragma pack(pop)\n#pragma peephole off\n")
        self.assertEqual(out, "#pragma pack(push, 1)\nstruct s { u8 a; u32 b; };\n#pragma pack(pop)\n")

    def test_contraction_off_ranges(self):
        src = "int a;\n#pragma fp_contract off\nint b;\n#pragma fp_contract reset\nint c;\n"
        _, r = run(src)
        (s, e), = r.contract_off
        self.assertEqual(src[s:e].strip().splitlines()[1], "int b;")

    def test_compat(self):
        src = ("extern struct never_defined tbl[];\n"
               "extern void g(int, int);\nextern void g();\n"
               "static u32 t[2] = {(u32)sym_a, 5};\n"
               "void f(void) { g(1, 2, 3); }\n")
        out, r = textpass.finish(textpass.run(src, MTX, add_includes=False)), None
        self.assertNotIn("never_defined", out)
        self.assertNotIn("g(int, int)", out)
        self.assertIn("{(u32)sym_a, 5}", out)     # the memory rule makes it the image address (memrule.py)

    def test_unprototyped_keeps_a_float_prototype(self):
        # through `g()` the float would travel as a double: the prototype stays and clang refuses the call
        src = "extern void g(int, f32);\nextern void g();\nvoid f(void) { g(1, 2.0f, 3); }\n"
        out, _ = run(src)
        self.assertIn("extern void g(int, f32);", out)

    def test_function_guard_helper(self):
        self.assertEqual(textpass.defined_functions("static int a(void) { return 0; }\nint b(int x);\n"), {"a"})


class Kernels(unittest.TestCase):
    def conv(self, src):
        ed = clex.Edits(src)
        ks = kernels.rewrite(src, ed, clex.lex(src))
        return ed.apply(), ks

    def test_scale_add(self):
        src = ("static inline void k(const register void *acc, const register void *v, register f32 s, register void *dst) {\n"
               "    register f32 axy, vxy, az, vz;\n    asm {\n        psq_l axy, 0(acc), 0, 0\n        psq_l vxy, 0(v), 0, 0\n"
               "        lfs az, 8(acc)\n        lfs vz, 8(v)\n        ps_madds0 axy, vxy, s, axy\n        fmadds az, vz, s, az\n"
               "        psq_st axy, 0(dst), 0, 0\n        stfs az, 8(dst)\n    }\n}\n")
        out, ks = self.conv(src)
        self.assertTrue(ks[0].translated)
        self.assertNotIn("asm", out)
        self.assertIn("ppc_fmadds(vxy, s, axy)", out)
        self.assertIn("ppc_fmadds(vxy_ps1, s, axy_ps1)", out)
        self.assertIn("az = ppc_fmadds(vz, s, az);", out)

    def test_what_is_not_understood_is_left(self):
        src = "static inline s32 fl(register f32 x) {\n    register f64 t;\n    asm {\n        mffs t\n        fctiw t, x\n    }\n    return 0;\n}\n"
        out, ks = self.conv(src)
        self.assertFalse(ks[0].translated)
        self.assertIn("s32 fl(f32 x);", out)

    def test_paired_loads_and_stores_go_through_a_register(self):
        src = ("static inline void k(register void *s, register void *d) {\n    register f32 xy;\n    asm {\n"
               "        psq_l xy, 0(s), 0, 0\n        psq_st xy, 0(d), 0, 0\n    }\n}\n")
        out, ks = self.conv(src)
        self.assertTrue(ks[0].translated)
        self.assertIn("ppc_psq_l(&(*(f32 *)((u8 *)(s) + 4)))", out)
        self.assertIn("ppc_psq_st(&(*(f32 *)((u8 *)(d) + 0)), xy);", out)

    def test_fmr_writes_the_first_lane_only(self):
        # the second lane of `a` is not known after fmr: storing the pair cannot be translated
        src = ("static inline void k(register void *d, register f32 v) {\n    register f32 a;\n    asm {\n"
               "        fmr a, v\n        psq_st a, 0(d), 0, 0\n    }\n}\n")
        _, ks = self.conv(src)
        self.assertFalse(ks[0].translated)

    def test_fpscr_floor_is_the_stage_1_helper(self):
        src = ("static inline s32 fpscr_floor(register f32 x) {\n    register f64 t;\n    register f64 fpscr;\n"
               "    s32 w[2];\n    asm {\n        mffs fpscr\n        mtfsb1 30\n        mtfsb1 31\n        fctiw t, x\n"
               "        stfd t, w\n        mtfsf 255, fpscr\n    }\n    return w[1];\n}\n")
        out, ks = self.conv(src)
        self.assertTrue(ks[0].translated)
        self.assertIn("s32 fpscr_floor(f32 x) {\n    return ppc_fctiw_floor(x);\n}", out)
        # another rounding mode is not the floor
        _, ks = self.conv(src.replace("mtfsb1 30", "mtfsb0 30"))
        self.assertFalse(ks[0].translated)

    def test_fpscr_trunc_is_the_stage_1_helper(self):
        src = ("static inline s32 fpscr_trunc(register f32 x) {\n    register f64 t;\n    s32 w[2];\n    asm {\n"
               "        fctiwz t, x\n        stfd t, w\n    }\n    return w[1];\n}\n")
        out, ks = self.conv(src)
        self.assertTrue(ks[0].translated)
        self.assertIn("s32 fpscr_trunc(f32 x) {\n    return ppc_fctiwz(x);\n}", out)
        # fctiw (the current rounding mode) is not the truncation
        _, ks = self.conv(src.replace("fctiwz", "fctiw"))
        self.assertFalse(ks[0].translated)

    def test_second_lane_must_be_known(self):
        src = "static inline void k(register void *d, register f32 v) {\n    asm {\n        psq_st v, 0(d), 0, 0\n    }\n}\n"
        _, ks = self.conv(src)
        self.assertFalse(ks[0].translated)


class Signatures(unittest.TestCase):
    def kinds(self, ref, other):
        return signatures.compare(signatures.shape(ref), signatures.shape(other))

    def test_integer_types_only_agree(self):
        self.assertEqual(self.kinds("void (int, unsigned int)", "void (unsigned int, int)"), [])

    def test_a_hidden_float_argument(self):
        # the curve wrappers: defined with integers, called with a float and for a float result
        self.assertEqual(self.kinds("void (unsigned int, unsigned int)", "float (float, unsigned int, unsigned int)"),
                         ["float"])

    def test_float_against_double(self):
        self.assertEqual(self.kinds("double (double)", "double (float)"), ["float"])

    def test_call_without_prototype(self):
        self.assertEqual(self.kinds("void (int, float)", "void ()"), ["noproto"])
        self.assertEqual(self.kinds("void (int, double)", "void ()"), [])

    def test_pointer_against_word(self):
        self.assertEqual(self.kinds("void (float *)", "void (unsigned int)"), ["width"])

    def test_aggregate_by_value_against_pointer(self):
        # fn_800725DC: defined with u32 *, declared with a Color4 by value (MWCC passes a pointer to a copy)
        self.assertEqual(self.kinds("void (unsigned int *)", "void (struct Color4)"), ["byvalue"])
        self.assertEqual(self.kinds("void (struct Color4)", "void (struct Color4)"), [])

    def test_aggregate_by_value_against_a_word(self):
        # fn_800371F8 (GXSetTevColor) is defined with the copy's guest address, `u32 fzgx_color` (site-overrides.tsv);
        # customize.rel's fn_3_BF1C declares and passes its colour by value: the call passes a copy's guest address
        # and the prototype takes the word (before: the colour's bytes were read as the address 0xA0000000)
        defs = {"f": "void (int, unsigned int)"}
        call = ["f", (0, 20), [(2, 3), (5, 10)], ["int", "struct C"], "void", None, [False, False], [False, True]]
        edits, count = memrule.width_edits(defs, [call], [])
        self.assertEqual(count, {"f": 1})
        self.assertEqual(len(edits), 1)
        self.assertEqual(edits[0][:2], (5, 10))
        self.assertEqual(edits[0][2][0], "SIM_A(")
        self.assertEqual(edits[0][2][2], (5, 10))
        self.assertIn("__builtin_alloca", edits[0][2][3])
        self.assertEqual(edits[0][2][-1], ")")
        proto = ["f", None, [[(0, 3), "", "int", False], [(4, 12), "", "C", True]], "void (int, C)", "void"]
        self.assertEqual(memrule.width_edits(defs, [], [proto])[0], [(4, 12, ["uint32_t"], "mem-signature", 5)])
        # a typedef of an unnamed enum is spelt as a record would be, and is an integer: left as it is
        enum = ["f", (0, 20), [(2, 3), (5, 10)], ["int", "GXTexFmt"], "void", None, [False, False], [False, False]]
        self.assertEqual(memrule.width_edits(defs, [enum], [])[0], [])
        proto = ["f", None, [[(0, 3), "", "int", False], [(4, 12), "", "GXTexFmt", False]], "void (int, GXTexFmt)",
                 "void"]
        self.assertEqual(memrule.width_edits(defs, [], [proto])[0], [])

    def test_short_against_pointer(self):
        # fn_1_13750C is defined with four void *; custom_memcard's fn_1_132774 declares (s32, s32, s16, s16): the
        # shorts are converted as the ints are (SIM_P of the value), the declaration takes void * (before: the s16 in
        # a 64-bit register's low half, its stale upper bits read as a host pointer: Classic's Time Attack stopped)
        defs = {"f": "void (void *, void *, void *, void *)", "g": "void (int, short)"}
        call = ["f", (0, 30), [(2, 3), (5, 6), (8, 12), (14, 19)], ["int", "int", "short", "short"], "void", None,
                [False] * 4, [False] * 4]
        edits, count = memrule.width_edits(defs, [call], [])
        self.assertEqual(count, {"f": 1})
        self.assertEqual([e[:2] for e in edits], [(2, 3), (5, 6), (8, 12), (14, 19)])
        self.assertEqual([e[2][0] for e in edits], ["SIM_P(void, ", "SIM_P(void, ", "SIM_P(void, (short)(", "SIM_P(void, (short)("])
        self.assertEqual(edits[2][2][2], "))")
        proto = ["f", None, [[(0, 3), "", "int", False], [(4, 7), "", "int", False], [(8, 11), "", "short", False],
                             [(12, 15), "", "unsigned char", False]], "void (int, int, short, unsigned char)", "void"]
        self.assertEqual([e[:3] for e in memrule.width_edits(defs, [], [proto])[0]],
                         [(0, 3, ["void *"]), (4, 7, ["void *"]), (8, 11, ["void *"]), (12, 15, ["void *"])])
        # a short where the definition takes an integer is left to the C call's own conversion
        call = ["g", (0, 20), [(2, 3), (5, 10)], ["int", "short"], "void", None, [False, False], [False, False]]
        self.assertEqual(memrule.width_edits(defs, [call], [])[0], [])

    def test_result_of_a_void_definition(self):
        # fn_1_45E98: defined void, its callers read the status it leaves in r3
        self.assertEqual(self.kinds("void (unsigned int, void *)", "int (unsigned int, void **)"), ["voidret"])
        self.assertEqual(self.kinds("void (unsigned int, void *)", "int ()"), ["voidret"])

    def test_fewer_integer_arguments(self):
        # fn_80009830: defined (s32, s32), called through a one-argument prototype (r4 is the caller's)
        self.assertEqual(self.kinds("void *(int, int)", "unsigned int (unsigned int)"), ["arity"])
        self.assertEqual(self.kinds("void (int, ...)", "void (int)"), [])


class SiteOverrides(unittest.TestCase):
    def rows(self, *rs):
        return [sites.Row(k, "c0", f, o, a, b, "") for k, (f, o, a, b) in enumerate(rs, 1)]

    def test_one_occurrence_and_all(self):
        rows = self.rows(("src/a.c", "1", "f(x)", "f()"), ("src/*.c", "*", "int g;", "long g;"))
        used = {}
        text, n = sites.apply("f(x); f(x);\nint g; int g;\n", "src/a.c", rows, used)
        self.assertEqual(text, "f(x); f();\nlong g; long g;\n")
        self.assertEqual((n, used), (3, {1: 1, 2: 2}))

    def test_a_named_file_without_its_text_is_stale(self):
        with self.assertRaises(SystemExit):
            sites.apply("g();\n", "src/a.c", self.rows(("src/a.c", "0", "f(x)", "f()")), {})

    def test_a_glob_skips_files_without_the_text(self):
        self.assertEqual(sites.apply("g();\n", "src/b.c", self.rows(("src/*.c", "*", "f(x)", "f()")), {}),
                         ("g();\n", 0))

    def test_another_commits_table_stops_the_run(self):
        with self.assertRaises(SystemExit):
            sites.for_commit(self.rows(("src/a.c", "0", "x", "y")), "c1")
        self.assertEqual(sites.for_commit([], "c1"), [])

    def test_escapes(self):
        self.assertEqual(sites._unescape("a\\nb\\tc\\\\d"), "a\nb\tc\\d")


@unittest.skipUnless(CLANG, "needs clang (PORTABLE_CLANG)")
class Fused(unittest.TestCase):
    """Each case: C as the decomp writes it -> what MWCC GC/1.3.2 -O4,p -fp_contract on emitted for it."""
    CASES = [
        ("return a*b + c*d;", "return ppc_fmadds(a, b, c*d);"),                 # the left product fuses
        ("return a*b - c*d;", "return ppc_fmsubs(a, b, c*d);"),
        ("return c - a*b;", "return ppc_fnmsubs(a, b, c);"),
        ("return -(a*b + c);", "return ppc_fnmadds(a, b, c);"),
        ("return -(a*b - c);", "return ppc_fnmsubs(a, b, c);"),
        ("return -(a*b) + c;", "return ppc_fnmsubs(a, b, c);"),
        ("return -(a*b) - c;", "return -(a*b) - c;"),                           # fneg, fsubs
        ("return c - -(a*b);", "return ppc_fmadds(a, b, c);"),
        ("return -(c - a*b);", "return -(ppc_fnmsubs(a, b, c));"),              # fnmsubs, fneg
        ("float x = a*b; x += c; return x;", "float x = a*b; x += c; return x;"),  # not across statements
        ("float x = c; x += a*b; return x;", "float x = c; x = ppc_fmadds(a, b, x); return x;"),
        ("float x = c; x -= a*b; return x;", "float x = c; x = ppc_fnmsubs(a, b, x); return x;"),
        ("return (float)(a*b) + c;", "return (float)(a*b) + c;"),               # a cast stops it
        ("return a*b + c*d + a*d;", "return ppc_fmadds(a, d, ppc_fmadds(a, b, c*d));"),
        ("return 2.0f*3.0f + c*a;", "return ppc_fmadds(c, a, 2.0f*3.0f);"),     # constants fold: no product
        ("return a*b/c + c;", "return a*b/c + c;"),
        ("return a/b*c + c;", "return ppc_fmadds(a/b, c, c);"),
        ("return p[0]*p[0] + p[1]*p[2];", "return ppc_fmadds(p[1], p[2], p[0]*p[0]);"),  # square of a load
        ("return p[0]*p[0] + c;", "return p[0]*p[0] + c;"),
        ("float x = c; x += p[0]*p[0]; return x;", "float x = c; x = ppc_fmadds(p[0], p[0], x); return x;"),
        ("return a*a + c;", "return ppc_fmadds(a, a, c);"),
    ]

    def body(self, code):
        return "float f(float a, float b, float c, float d, float *p) { " + code + " }\n"

    def test_rule(self):
        for src, want in self.CASES:
            with self.subTest(src=src):
                self.assertEqual(astpass.mark_source(CLANG, self.body(src)), self.body(want))

    def test_double_and_mixed(self):
        src = "double g(double a, double b, double c, float x) { return a*b + c; }\n" \
              "double h(float a, float b, double c) { return a*b + c; }\n"
        out = astpass.mark_source(CLANG, src)
        self.assertIn("return ppc_fmadd(a, b, c);", out)
        self.assertIn("double h(float a, float b, double c) { return a*b + c; }", out)   # float product, double sum

    def test_contraction_follows_the_emitting_function(self):
        src = "static inline float h(float a, float b, float c) { return a*b + c; }\n" \
              "#pragma fp_contract off\nfloat f(float a, float b, float c) { return h(a, b, c) + a*b; }\n"
        off = [(src.index("#pragma"), len(src))]
        self.assertEqual(astpass.mark_source(CLANG, src, off), src)

    def test_site_in_a_macro_body(self):
        src = "#define MADD(x, y, z) ((x) * (y) + (z))\nfloat f(float a, float b, float c) { return MADD(a, b, c); }\n"
        out = astpass.mark_source(CLANG, src)
        self.assertIn("#define MADD(x, y, z) (ppc_fmadds((x), (y), (z)))", out)

    def test_site_of_pasted_tokens(self):
        # clang spells pasted tokens in its scratch space: the sites are found in the #define's text
        src = ("#define TC(p, sc) \\\n p##s=(sc); \\\n p##z=p##z*p##s+p##w; p##y=p##y - p##y*p##s\n"
               "float f(float *m) { float as, az = m[0], ay = m[1], aw = m[2]; TC(a, m[3]); TC(a, m[4]); return az + ay; }\n")
        out = astpass.mark_source(CLANG, src)
        self.assertIn("p##z=ppc_fmadds(p##z, p##s, p##w); p##y=ppc_fnmsubs(p##y, p##s, p##y)\n", out)

    def test_pasted_site_of_another_shape_is_not_guessed(self):
        # the tree has an fnmadds (a minus over the fused sum); the body scan finds an fmadds: no match, no mark
        src = ("#define TC(p) p##z = -(p##z*p##s+p##w)\n"
               "float f(float az, float as, float aw) { TC(a); return az; }\n")
        self.assertEqual(astpass.mark_source(CLANG, src), src)

    def test_macro_operand(self):
        src = "extern float tbl[4];\n#define T0 tbl[0]\nfloat f(float a, float b) { return a * b + T0; }\n"
        self.assertIn("return ppc_fmadds(a, b, T0);", astpass.mark_source(CLANG, src))

    def test_variable_shifts(self):
        src = ("int f(int a, unsigned int b, int n, unsigned char *c) { *c <<= n; b >>= n;\n"
               "    return (a << n) + (a >> n) + (int)(b >> n) + (a << 3) + (1 << n); }\n")
        out = astpass.mark_source(CLANG, src)
        self.assertIn("*c = ((int)ppc_slw(*c, n));", out)
        self.assertIn("b = ppc_srw(b, n);", out)
        self.assertIn("return (((int)ppc_slw(a, n))) + (ppc_sraw(a, n)) + (int)(ppc_srw(b, n)) + (a << 3) "
                      "+ (((int)ppc_slw(1, n)));", out)

    def test_float_to_int(self):
        src = "int f(float x, unsigned char *o, unsigned int *u, short *s) { *o = x; *u = x * 2.0f; *s += x; return (int)x + (int)3.5f; }\n"
        out = astpass.mark_source(CLANG, src)
        self.assertIn("*o = ppc_fctiwz(x);", out)
        self.assertIn("*u = ppc_cvt_fp2unsigned(x * 2.0f);", out)
        self.assertIn("*s = ppc_fctiwz(*s + (x));", out)
        self.assertIn("return (int)ppc_fctiwz(x) + (int)3.5f;", out)


class Macros(unittest.TestCase):
    def test_function_like_written_out(self):
        src = "#define U(p, o) (*(unsigned *)((char *)(p) + (o)))\nint f(char *q) { U(q, 4) = U(q, 8); return 0; }\n"
        out, n = macros.expand(src)
        self.assertEqual(n, 2)
        self.assertIn("{ (*(unsigned *)((char *)(q) + (4))) = (*(unsigned *)((char *)(q) + (8))) ; return 0; }", out)
        self.assertTrue(out.startswith("#define U(p, o)"))          # the #define stays

    def test_kept(self):
        src = "#define CHECK_SIZE(t, n) int x[sizeof(t) == (n)]\n#define K 4\n#define Q a##_x\nCHECK_SIZE(int, K); int Q;\n"
        self.assertEqual(macros.expand(src), (src, 0))

    def test_paste_written_out(self):
        # fn_1_26F34: K(n) K_##n, a store's value; the paste made as the preprocessor makes it
        src = "#define K_C 0.0f\n#define K(n) K_##n\nvoid f(float *p) { *p =K(C); }\n"
        out, n = macros.expand(src)
        self.assertEqual(n, 1)
        self.assertIn("{ *p = K_C ; }", out)

    def test_alias_and_stringize(self):
        src = "#define H lbl_8000\n#define S(x) #x\nconst char *f(void) { return S(H + 1); }\nint g(void) { return H; }\n"
        out, _ = macros.expand(src)
        self.assertIn('return "H + 1" ;', out)
        self.assertIn("return lbl_8000 ;", out)


@unittest.skipUnless(CLANG, "needs clang (PORTABLE_CLANG)")
class UninitReads(unittest.TestCase):
    """astpass.uninit_reads: a local read before it is set, by function and variable (portable.py's gate)."""

    def reads(self, src: str):
        import tempfile
        with tempfile.TemporaryDirectory(prefix="portable-uninit-") as tmp:
            t = Path(tmp)
            (t / "prelude.h").write_text(astpass.PRELUDE)
            (t / "u.c").write_text(src)
            r = astpass.run_file({"clang": CLANG, "prelude": str(t / "prelude.h"), "includes": [], "funclike": [],
                                  "rel": "u.c", "path": str(t / "u.c"), "off": [], "roots": [], "asm": None})
        return [x[:2] + [x[3]] for x in r["mem"]["uninit"]]

    def test_contact_shape(self):
        # fn_1_24A4C's shape: set on one branch, read after it
        src = "int f(int a, int b) {\n    int contact;\n    if (a) {\n        contact = 1;\n    }\n" \
              "    return b && contact != 0;\n}\n"
        self.assertEqual(self.reads(src), [["f", "contact", "conditional-uninitialized"]])

    def test_sometimes_and_set(self):
        src = "int g(int a) {\n    int v;\n    if (a) v = 2;\n    if (a > 3) return 0;\n    return v;\n}\n" \
              "int h(int a) {\n    int v = 0;\n    if (a) v = 2;\n    return v;\n}\n"
        got = self.reads(src)
        self.assertEqual([x[:2] for x in got], [["g", "v"]])
        self.assertIn(got[0][2], ("sometimes-uninitialized", "conditional-uninitialized"))


@unittest.skipUnless(CLANG, "needs clang (PORTABLE_CLANG)")
class Memory(unittest.TestCase):
    """The memory rule (memrule.py, stage 2's sim_mem.h): retail memory is big-endian, pointers in it 4 bytes."""

    def setUp(self):
        self.saved = memrule.GLOBALS
        memrule.GLOBALS = memrule.Globals({"lbl_80001000": 0x80001000}, {"lbl_1_bss_10": (6, 0x10)}, {}, {})

    def tearDown(self):
        memrule.GLOBALS = self.saved

    def mem(self, src):
        return astpass.mark_source(CLANG, src, memory=True)

    def test_loads_stores_and_pointer_members(self):
        out = self.mem("typedef int s32;\nstruct S { struct S *next; s32 v; };\n"
                       "s32 f(struct S *s) { s->v = 3; return s->next->v; }\n")
        self.assertIn("struct S { sim_ptr32 next; s32 v; };", out)
        # mem-null: s is checked once at the entry, for its reads and (SIM_NZW: guest 0's writes are dropped, as
        # Dolphin's) for its writes; s->next, read only to be read through, is its guest address
        self.assertIn("{ __typeof__(s) portable_nz_s = SIM_NZ(s); __typeof__(s) portable_nzw_s = SIM_NZW(s); "
                      "sim_st32(&(portable_nzw_s->v), 3); "
                      "return ((int)sim_ld32(&(SIM_LDPA(struct S, portable_nz_s->next)->v)));", out)

    def test_compound_literal_passed_by_value_to_an_address(self):
        # name_entry's fn_10_261E4 passes `(Color){...}` by value to fn_800081C8, defined with the copies' guest
        # addresses (`u32 fzgx_arg0`, site-overrides.tsv): the call is recorded (a compound literal's braces are part
        # of an argument) and the copy is the outer edit, around the literal's own statement expression
        src = ("typedef unsigned char u8;\ntypedef struct { u8 r, g, b, a; } Color;\n"
               "extern unsigned int blend(Color, Color, float);\n"
               "unsigned int f(Color c) { return blend((Color){0xA0, 0x50, 0x50, 0x00}, c, 1.0f); }\n")
        out = astpass.mark_source(CLANG, src, memory=True,
                                  defs={"blend": "unsigned int (unsigned int, unsigned int, float)"})
        self.assertIn("extern unsigned int blend(uint32_t, uint32_t, float);", out)
        self.assertIn("return blend(SIM_A(({ __auto_type portable_v_ = (({ Color _cl1; __builtin_memset(&(_cl1), 0, "
                      "sizeof(_cl1)); sim_st8(&(_cl1.r), 0xA0);", out)
        self.assertIn("SIM_A(({ __auto_type portable_v_ = (SIM_LCR(c));", out)

    def test_compound_assignment_addresses_once(self):
        out = self.mem("void f(int *p, unsigned char *c) { *p += 2; (*c)++; }\n")
        self.assertIn("({ __auto_type _sa0 = &(*portable_nzw_p); sim_st32(&((*_sa0)), ((int)sim_ld32(&((*_sa0)))) + (2)); });",
                      out)
        self.assertIn("({ __auto_type _sa0 = &((*portable_nzw_c)); sim_st8(&((*_sa0)), sim_ld8(&((*_sa0))) + 1); });", out)

    def test_record_defined_in_a_cast(self):
        # a struct defined in the cast's type name (fn_1_438AC, fn_1_71CA0): its braces and semicolons are the type's,
        # so the access is located and goes in retail order like any other
        out = self.mem("typedef unsigned char u8; typedef float f32;\n"
                       "void f(void *a, f32 s) { ((struct { u8 pad[184]; f32 x, y; } *)a)->x *= s; "
                       "((struct { u8 pad[184]; f32 x, y; } *)a)->y = s; }\n")
        self.assertIn("({ __auto_type _sa0 = &(((struct { u8 pad[184]; f32 x, y; } *)portable_nzw_a)->x); "
                      "sim_stf(&((*_sa0)), sim_ldf(&((*_sa0))) * (s)); });", out)
        self.assertIn("sim_stf(&(((struct { u8 pad[184]; f32 x, y; } *)portable_nzw_a)->y), s);", out)

    def test_pointer_integer_casts(self):
        out = self.mem("unsigned int f(int *p) { return (unsigned int)p + 4; }\n"
                       "int *g(unsigned int a) { return (int *)a; }\n")
        self.assertIn("return SIM_A(p) + 4;", out)
        self.assertIn("return SIM_P(int, a);", out)

    def test_bitfields(self):
        out = self.mem("struct B { unsigned int a : 3; unsigned int b : 5; unsigned int c : 24; };\n"
                       "unsigned int f(struct B *x) { x->b = 7; return x->a; }\n")
        self.assertIn("struct B { uint32_t _bf_a_0; };", out)
        self.assertIn("sim_bf_set32(_sa0, 3, 5, 7);", out)
        self.assertIn("return sim_bf_get32(&(portable_nz_x)->_bf_a_0, 0, 3);", out)

    def test_globals_are_places(self):
        out = self.mem("extern int lbl_80001000;\nextern float lbl_1_bss_10[4];\n"
                       "float f(void) { lbl_80001000 = 1; return lbl_1_bss_10[2]; }\n")
        self.assertIn("#define lbl_80001000 SIM_G(int, 0x80001000)", out)
        self.assertIn("#define lbl_1_bss_10 SIM_REL(__typeof__(float[4]), 6, 0x10)", out)
        self.assertNotIn("extern", out)
        self.assertIn("sim_st32(&(lbl_80001000), 1); return sim_ldf(&(lbl_1_bss_10[2]));", out)

    def test_indirect_call_passes_the_pointer(self):
        # a task or hook pointer typed with a u32 parameter: the function it reaches takes the (host) pointer
        out = self.mem("typedef unsigned int u32;\ntypedef u32 (*Fn0)(u32);\nstruct R { int a; };\n"
                       "void f(struct R *r, u32 v, u32 k) { ((Fn0)v)((u32)r); ((Fn0)v)(k); }\n")
        self.assertIn("((u32(*)(void *))((SIM_FN(Fn0, v))))(r); (SIM_FN(Fn0, v))(k);", out)

    def test_stage1_pointer_parameters(self):
        # stage 1's matrix entry takes a float pointer (stage1-pointers.tsv); the decomp passes an integer
        # (the type passes see the decomp's name; the text pass renames it ppc_mtx_lbl_8006DB74)
        out = self.mem("typedef unsigned int u32;\nextern u32 lbl_8006DB74(u32);\n"
                       "void f(char *p, u32 a) { lbl_8006DB74((u32)(p + 236)); lbl_8006DB74(a); }\n")
        # stage 1 reads the pointer itself: the parameter's checked value (mem-null)
        self.assertIn("{ __typeof__(p) portable_nz_p = SIM_NZ(p); lbl_8006DB74(portable_nz_p + 236); "
                      "lbl_8006DB74(SIM_P(void, a)); }", out)

    def test_table_of_function_pointers(self):
        # a table of handlers in memory holds 4-byte code addresses: `D *` (D a function pointer typedef) indexes by 4
        out = self.mem("typedef void (*D)(void *, int);\nextern char tbl[];\n"
                       "void f(void *a, int i, D *dp) { ((D *)tbl)[i](a, i); dp[i](a, 1); }\n")
        self.assertIn("void f(void *a, int i, sim_ptr32 *dp) { __typeof__(dp) portable_nz_dp = SIM_NZ(dp); "
                      "SIM_FN(D, sim_ld32(&(((sim_ptr32 *)tbl)[i])))(a, i); SIM_FN(D, sim_ld32(&(portable_nz_dp[i])))(a, 1); }",
                      out)

    def test_locals(self):
        # a scalar local stays a host value unless its address is taken; an aggregate local is memory
        out = self.mem("void h(int *);\nint f(int k) { int n = 1; int m = k; h(&n); return n + m; }\n")
        self.assertIn("int n; sim_st32(&(n), 1); int m = k; h(&n); return ((int)sim_ld32(&(n))) + m;", out)
        out = self.mem("struct V { float x, y; };\nfloat f(struct V *b) { struct V v = *b; v.y = 2.0f; return v.x; }\n")
        self.assertIn("struct V v = *portable_nz_b; sim_stf(&(v.y), 2.0f); return sim_ldf(&(v.x));", out)

    def test_guest_zero_reads(self):
        # mem-null: a read through a pointer value that may be guest 0 (NULL here) reads guest address k there
        out = self.mem("typedef unsigned int u32;\nstruct S { int a; struct S *n; int b[4]; };\nextern struct S g;\n"
                       "struct C { int w[3]; };\nextern struct C cg;\n"
                       "int f(struct S *s, u32 x, int i) {\n"
                       "  struct S *q = &g; struct S *r = s; struct S *t = q;\n"
                       "  if (i) { r = r->n; }\n"
                       "  t = (struct S *)((char *)t + 8);\n"
                       "  cg = *(struct C *)&r->b[1];\n"
                       "  return q->a + t->a + r->a + ((struct S *)x)->a + s->n->a + g.b[i]; }\n")
        # a parameter never assigned: once at the entry; a local only ever a named object's address: no check
        self.assertIn("__typeof__(s) portable_nz_s = SIM_NZ(s);", out)
        self.assertIn("((int)sim_ld32(&(q->a)))", out)
        self.assertIn("((int)sim_ld32(&(t->a)))", out)
        # a local that may hold anything: a check at the read; a struct copied whole through it too
        self.assertIn("((int)sim_ld32(&(SIM_NZ(r)->a)))", out)
        self.assertIn("cg = *(struct C *)&SIM_NZ(r)->b[1];", out)
        self.assertIn("r = SIM_LDP(struct S, SIM_NZ(r)->n);", out)
        # a guest value cast to be read through and a pointer read only to be read through: the guest address
        self.assertIn("((int)sim_ld32(&((SIM_PA(struct S, x))->a)))", out)
        self.assertIn("((int)sim_ld32(&(SIM_LDPA(struct S, portable_nz_s->n)->a)))", out)
        # a named object is never guest 0
        self.assertIn("((int)sim_ld32(&(g.b[i])))", out)

    def test_pointer_to_pointer_return(self):
        # a function returning a pointer to a table of pointers returns `sim_ptr32 *`, as its parameter is
        # written: the caller's [k] steps 4 bytes, as retail's table (fn_1_58994_array_read)
        out = self.mem("typedef void (*H)(int);\nstruct T { H a[4]; };\nextern struct T g;\n"
                       "static inline H *rd(H *t) { return t; }\n"
                       "int **pp(int **q);\n"
                       "void f(int k) { rd(g.a)[k](k); }\n")
        self.assertIn("static inline sim_ptr32 *rd(sim_ptr32 *t)", out)
        self.assertIn("sim_ptr32 *pp(sim_ptr32 *q);", out)


if __name__ == "__main__":
    unittest.main()
