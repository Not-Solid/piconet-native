#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""fastbuild.py: the incremental build of the native program (port/native/build-fast.sh drives it).

  fastbuild.py gen GEN                       the generated tree GEN/tree (only when an input changed)
  fastbuild.py ninja linux|win OUT TREE      write OUT/build.ninja (only when its text changes): every unit of the
                                             generated tree, stage 1, the sim's, the program's own and the link, with
                                             the same flags, lists and link order as sim/build.sh + app/build.sh (Linux)
                                             or sim/build.sh's Windows target + app/build-win.sh (Windows)
  fastbuild.py objlist OUT RSP               OUT/objs.txt, own.txt and tree-failed.tsv from the library's objects
  fastbuild.py table OUT.tsv RSP             winabi.py's table from the SysV signatures RSP lists (in its order)
  fastbuild.py slice TABLE RSP               each unit's rows of the table (the names its Windows IR holds)
  fastbuild.py mvif TMPDIR DIR               move each file of TMPDIR into DIR unless DIR has the same bytes
  fastbuild.py lcnames linux|win L DIR RSP   the tracked units' functions and their copies' maps (lc_copies)
  fastbuild.py lcthunks linux|win NAMES OUT  the thunks that pick a tracked unit's copy (lc_copies)

Every edge's output is written only when its bytes change (ninja's restat), so an edit rebuilds what it reaches and
no more: a site row recompiles its one unit; a C change in gfx/ recompiles that file and links. A unit's object
depends on its own text, its flags and the headers it includes (clang's -MMD list); on Windows also on the rows of
winabi's table its calls use (its .slice), not on the whole table. A tree unit that does not compile leaves an
empty object (and OBJ.err); the lists skip it and tree-failed.tsv names it, as sim/build.sh's tree-failed.tsv does.

The flags and source lists are read from those scripts (one place for each), so the two builds cannot drift.
"""
import os
import re
import shlex
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
N = HERE.parent                     # port/native
PORT = N.parent
HOME_DIR = Path.home().resolve()     # (mapped to `home` in every compile: common_head's $pfx)


# ---- the old scripts' variables ----------------------------------------------------------------------------------

def shvar(text: str, name: str) -> str:
    m = re.search(r'^%s="(.*?)"' % re.escape(name), text, re.M | re.S)
    if not m:
        raise SystemExit(f"fastbuild: {name}=\"...\" not found")
    return " ".join(m.group(1).split())


def config():
    sim_sh = (N / "sim/build.sh").read_text()
    app_sh = (N / "app/build.sh").read_text()
    win_sh = (N / "app/build-win.sh").read_text()
    c = {}
    c["SIM_COMMON"] = shvar(sim_sh, "COMMON")
    tf = shvar(sim_sh, "TREE_FLAGS")
    # SIM_TREE_CFLAGS (as sim/build.sh takes it): more flags for the tree's units, a debugging aid
    # (-fstack-protector-all names the function whose frame a callee overwrote); use a FASTBUILD_OUT of its own
    tf = tf.replace("${SIM_TREE_CFLAGS:-}${SIM_TREE_INCDIR:+ -I $SIM_TREE_INCDIR}",
                    f"{os.environ.get('SIM_TREE_CFLAGS', '')} -DPORTABLE_DEVICES -I {N}/gfx")
    c["TREE_FLAGS"] = " ".join(tf.split())
    c["PPC_SRC"] = shvar(sim_sh, "PPC_SRC").split()
    m = re.search(r'^SIM_SRC="(.*)"$', sim_sh, re.M)      # one line, with a quoted "$here" inside
    if not m:
        raise SystemExit('fastbuild: SIM_SRC="..." not found')
    ss = m.group(1)
    ss = ss.replace("""$(cd "$here" && ls sim_rules*.c | tr '\\n' ' ')""",
                    " ".join(sorted(p.name for p in (N / "sim").glob("sim_rules*.c"))))
    c["SIM_SRC"] = ss.split()
    c["APP_COMMON"] = shvar(app_sh, "COMMON")
    c["APP_SRC"] = shvar(app_sh, "APP_SRC").split()
    c["ENTRY_SRC"] = shvar(app_sh, "ENTRY_SRC").split()
    c["ENTRY_FLAGS"] = shvar(app_sh, "ENTRY_FLAGS")
    c["GFX_SRC"] = shvar(app_sh, "GFX_SRC").split()
    c["MENU_SRC"] = shvar(app_sh, "MENU_SRC").split()
    c["MENU_CXX"] = shvar(app_sh, "MENU_CXX").split()
    c["CXXFLAGS"] = shvar(app_sh, "CXXFLAGS")
    m = re.search(r"native AX mixer.*\n\s*for f in (.*); do", app_sh)
    if not m:
        raise SystemExit("fastbuild: the mixer's units not found in app/build.sh")
    c["NAX_SRC"] = m.group(1).split()
    c["WRAPS"] = sorted(set(re.findall(r"--wrap=([A-Za-z_0-9]+)", app_sh)))
    c["CORE_CXX"] = shvar(app_sh, "CORE_CXX")
    c["FZMODE_CXX"] = shvar(app_sh, "FZMODE_CXX")
    c["MODS_CXX"] = shvar(app_sh, "MODS_CXX")
    disc_sh = (N / "disc/build.sh").read_text()
    c["DISC_SRC"] = shvar(disc_sh, "DISC_SRC").split()
    c["DISC_CXX"] = shvar(disc_sh, "DISC_CXX").split()
    c["CORE_WIN_DEFS"] = shvar(win_sh, "CORE_WIN_DEFS")
    c["WIN_COMMON"] = shvar(win_sh, "COMMON")
    for k, v in c.items():
        if "$" in str(v):
            raise SystemExit(f"fastbuild: {k} still has a shell expansion: {v}")
    return c


# ---- ninja ------------------------------------------------------------------------------------------------------

def esc(p) -> str:
    return str(p).replace("$", "$$").replace(" ", "$ ").replace(":", "$:")


class Ninja:
    """`rule(..., cache=...)`: the compile through the shared build cache (buildcache.py run; README.md "The shared
    build cache") unless BUILD_SHARED_CACHE=0: `cache` names the outputs besides $out (implicit outputs, `opt`ional
    ones a failing step leaves, the depfile). `rel`: the rule compiles from the worktree's folder with the source named
    relative to it ($cdir, $rin), so the name the compiler hashes (MS C++'s anonymous namespaces) is the same in every
    worktree. `objname`: $objname, the object's name in CodeView (S_OBJNAME) relative to the build folder."""

    def __init__(self, out: Path = None):
        self.lines = []
        self.out = out
        self.rel_rules, self.obj_rules = set(), set()
        self.cvobj = ""                  # ($cvobj in a rule's command: the Windows target's CodeView flags)

    def var(self, k, v):
        self.lines.append(f"{k} = {v}")

    def rule(self, name, command, cache=None, rel=False, objname=False, **kw):
        if rel:
            self.rel_rules.add(name)
        if objname:
            self.obj_rules.add(name)
        command = command.replace("$cvobj", self.cvobj)
        if cache is not None and shared_cache() is not None:
            command = cached(command, **cache)
        self.lines.append(f"rule {name}")
        self.lines.append(f"  command = {command}")
        for k, v in kw.items():
            self.lines.append(f"  {k} = {v}")

    def build(self, outs, rule, ins=(), implicit=(), order=(), implicit_outs=(), **vars_):
        outs = [outs] if isinstance(outs, (str, Path)) else outs
        ins = [ins] if isinstance(ins, (str, Path)) else ins
        if rule in self.rel_rules:
            src = Path(ins[0])
            # (only the runner checkout's sources: a generated one in the build folder keeps its whole name, which
            # $pfx maps to fastbuild/..., wherever the build folder is)
            vars_["rin"] = esc(src.relative_to(WT) if src.is_relative_to(PORT.parent) else src)
        if rule in self.obj_rules:
            o = Path(outs[0])
            vars_["objname"] = esc("fastbuild/" + str(o.relative_to(self.out.parent)) if o.is_relative_to(self.out.parent)
                                   else o.name)
        io = (" | " + " ".join(esc(o) for o in implicit_outs)) if implicit_outs else ""
        s = f"build {' '.join(esc(o) for o in outs)}{io}: {rule} {' '.join(esc(i) for i in ins)}"
        if implicit:
            s += " | " + " ".join(esc(i) for i in implicit)
        if order:
            s += " || " + " ".join(esc(i) for i in order)
        self.lines.append(s)
        for k, v in vars_.items():
            self.lines.append(f"  {k} = {v}")

    def text(self):
        return "\n".join(self.lines) + "\n"


# the folder that holds the runner checkout (~/projects/NAME): compiles of `rel` rules run there
WT = PORT.parent.parent


def cached(cmd: str, outs=("$out",), opt=(), dep="$out.d", ins="$in", lists=()) -> str:
    """cmd through buildcache.py run: its outputs (outs; opt: may be absent), its depfile and its inputs (ins, and
    the files each of `lists` names)"""
    a = "".join(f" -o {o}" for o in outs) + "".join(f" -x {o}" for o in opt) + (f" -d {dep}" if dep else "")
    a += "".join(f" -l {x}" for x in lists)
    return f"$bc{a} -i {ins} -- " + shlex.quote(cmd)


# a compile from the worktree's folder ($cdir) of the source named relative to it ($rin); clang's depfile then names
# the source (and headers beside it) relative to $cdir, which absdeps writes out whole for ninja
def relcc(compiler: str, extra: str = "") -> str:
    return (f"cd $cdir && $L/{compiler} $flags $pfx{extra} -MMD -MF $out.d -c $rin -o $out && "
            "$fb absdeps $out.d $cdir")


# a command whose output is written only when it changes: OUT is made as OUT.tmp first
def mvif(out="$out"):
    return f"(cmp -s {out}.tmp {out} && rm -f {out}.tmp || mv -f {out}.tmp {out})"


def lc_tracked():
    """sim/lc-tracked.tsv: the units built twice, plain and with SIM_LC_TRACKED (sim_mem.h: the locked cache's record)"""
    lines = (N / "sim/lc-tracked.tsv").read_text().splitlines()
    return {x.strip() for x in lines if x.strip() and not x.startswith("#")}


LC_TRACKED = set()
# A measuring build's second copies (never the players'). FASTBUILD_LC_AB="<flags>": each tracked unit's second copy is
# built with these flags and -DSIM_AB_COPY instead of -DSIM_LC_TRACKED, and the thunks pick it while the thread-local
# sim_ab_side is set (ppc_mem.c), which app_step.c's APP_COPIES=ab flips step by step (its -DAPP_MTX_AB code, which
# this switch compiles in): the same units built two ways in one process under the same load, e.g.
# FASTBUILD_LC_AB=-DPPC_PLAIN_FORMS=0 for ppc_ops.h's tested forms against the plain ones. Such a program runs with
# per-machine rollback off only (its second copies record nothing). The same FASTBUILD_OUT serves: the manifest is
# made again when the switch changes, and ninja builds what its flags reach.
LC_AB = os.environ.get("FASTBUILD_LC_AB", "")
LC_SECOND = f" {LC_AB} -DSIM_AB_COPY" if LC_AB else " -DSIM_LC_TRACKED"
LC_SIDE = "sim_ab_side" if LC_AB else "sim_lc_from"


# The tracked units' two copies (sim/lc-tracked.tsv, sim_mem.h "the locked cache's record"). Each is compiled plain
# (obj.raw.o) and with SIM_LC_TRACKED (obj.lct.raw.o); llvm-objcopy renames the functions the units define, in
# definitions and calls alike: fn_X becomes fn_X__plain in every plain copy and fn_X__lct in every tracked one, so a
# copy's calls into the set stay in its own copy. fn_X itself is a thunk (lc/lc_thunks.s) that every other caller,
# and every function pointer of the table, reaches: it jumps to the tracked copy while the running thread is in a
# batch of per-machine rollback (sim_lc_from set: app_partial.cpp BeginRun) and to the plain copy otherwise
# (CarUpdate, the rollback worker's threads, a race with per-machine off, a "check" batch's whole run). With no batch
# the tracked copy's every test falls through to the plain access, so the two copies compute the same; the record
# decides speed, never what a step computes. The plain copy keeps the unit's object name (obj.o: the host data rows,
# tree-failed.tsv); the tracked one is obj.lct.o. `pairs`: (raw, tracked raw, obj) a unit; the copies' objects and
# the thunks' are returned for the library.
LC_MAP_SUFFIX = {"plain": "__plain", "lct": "__lct"}


def lc_copies(nj: Ninja, out: Path, pairs, target: str, asflags: str, clang: str):
    d = out / "lc"
    names, pmap, lmap = d / "names.txt", d / "plain.map", d / "lct.map"
    nj.rule("lcnames", f"$fb lcnames {target} $L $builddir/lc $rsp", rspfile="$rsp", rspfile_content="$in",
            restat="1", description="the tracked units' functions")
    nj.build([names, pmap, lmap], "lcnames", [x for p in pairs for x in p[:2]], implicit=[HERE / "fastbuild.py"],
             rsp=esc(d / "names.rsp"))
    # (a unit that did not compile, an empty object, stays empty: tree-failed.tsv names it once)
    nj.rule("lcren", "if [ -s $in ]; then $L/llvm-objcopy --redefine-syms=$map $in $out.tmp; else : > $out.tmp; fi && "
            + mvif(), restat="1", description="copy $out")
    objs = []
    for raw, lraw, o in pairs:
        lo = o.with_name(o.name[:-2] + ".lct.o")
        nj.build(o, "lcren", raw, implicit=[pmap], map=esc(pmap))
        nj.build(lo, "lcren", lraw, implicit=[lmap], map=esc(lmap))
        objs.append(lo)
    th_s, th = d / "lc_thunks.s", d / "lc_thunks.o"
    nj.rule("lcthunks", f"$fb lcthunks {target} $in $out.tmp {LC_SIDE} && {mvif()}", restat="1", description="thunks $out")
    nj.build(th_s, "lcthunks", names, implicit=[HERE / "fastbuild.py"])
    nj.rule("lcas", f"$L/clang {asflags} -c $in -o $out", description="as $out")
    nj.build(th, "lcas", th_s, implicit=[clang])
    return objs + [th]


def lc_raw(o: Path, tracked: bool) -> Path:
    return o.with_name(o.name[:-2] + (".lct.raw.o" if tracked else ".raw.o"))


def tree_units(tree: Path):
    src = tree / "src"
    return sorted(str(p.relative_to(src)) for p in src.rglob("*.c"))


def write_if_changed(p: Path, text: str) -> bool:
    if p.exists() and p.read_text() == text:
        return False
    p.parent.mkdir(parents=True, exist_ok=True)
    tmp = p.with_name(p.name + ".tmp")
    tmp.write_text(text)
    os.replace(tmp, p)
    return True


def common_head(nj: Ninja, out: Path, L: str):
    nj.var("ninja_required_version", "1.10")
    nj.var("builddir", esc(out))
    nj.var("L", L)
    nj.var("py", "python3 -I")
    nj.var("fb", "python3 -I " + esc(HERE / "fastbuild.py"))
    # the worktree's own folders are mapped out of what a compile writes (debug info, __FILE__): the same sources
    # give the same objects in every worktree, so the shared cache's objects are those a compile here would write.
    # The home folder first, as `home`: every other folder under it (the third-party sources, the toolchain, the
    # protocol's checkout) so that no compile writes the building user's name (handbook/app.md "Private names in
    # shipped files"). Clang takes the LAST map that matches, so the worktree's and the build folder's come after it.
    nj.var("pfx", f"-ffile-prefix-map={esc(HOME_DIR)}=home "
                  f"-ffile-prefix-map={esc(PORT.parent)}=runner -ffile-prefix-map={esc(out.parent)}=fastbuild "
                  "-fdebug-compilation-dir=.")
    nj.var("cdir", esc(WT))
    # (W: the folder that holds the checkout, where the `rel` compiles run: `cd W` in their commands)
    nj.var("bc", f"python3 -I -S {esc(HERE / 'buildcache.py')} run --root R={esc(PORT.parent)} --root O={esc(out.parent)}"
                 f" --root W={esc(WT)}")
    # gen_facts.py: the sim's facts header (restat: the same facts leave every unit alone)
    nj.rule("facts", f"$py {esc(N / 'sim/gen_facts.py')} $out.tmp && {mvif()}", restat="1", description="facts $out")
    nj.build(out / "gen/sim_facts.h", "facts", implicit=[N / "sim/gen_facts.py", PORT / "facts/generated/facts.py",
                                                       PORT / "core/src/mode.h", PORT / "image/routines/memmap.py",
                                                       PORT / "image/routines/untracked.py", PORT / "image/routines/native.py"])
    # gen_courses.py: Quick Play's courses, the demo's list, from the protocol (the folder above its generated headers)
    proto = Path(os.environ.get("PROTOCOL_GENERATED", str(PORT.parent / "external/protocol/protocol/generated"))).parent.parent
    nj.rule("courses", f"$py {esc(N / 'sim/gen_courses.py')} {esc(proto)} $out.tmp && {mvif()}", restat="1",
            description="courses $out")
    nj.build(out / "gen/sim_courses.h", "courses", implicit=[N / "sim/gen_courses.py",
                                                            proto / "net/src/Online.Protocol/CoursePool.cs",
                                                            proto / "protocol/courses.toml", proto / "protocol/courses.py"])
    # gen_modes.py: the Practice page's built-in modes (app_modes.c), Quick Play's set from the protocol's quickplay folder
    qp = proto / "protocol/quickplay"
    nj.rule("modes", f"$py {esc(N / 'app/gen_modes.py')} {esc(proto)} $out.tmp && {mvif()}", restat="1",
            description="modes $out")
    nj.build(out / "gen/app_modes.g.h", "modes", implicit=[N / "app/gen_modes.py", qp / "quickplay.toml"]
             + sorted(qp.glob("*.fzmode")) + sorted((N / "app/modes").glob("*.fzmode"))
             + sorted((proto / "protocol/packs").glob("*.fzstats")))


APP_CXX = ("app_partial", "app_lanes", "app_worker", "app_dialog", "app_presets", "app_kdiag", "app_acou")   # app/build.sh's APP_CXX


def core_units(nj: Ninja, out: Path, c: dict, T: str, implicit, facts, extra: str = "", fz: str = ""):
    """the recomp's core (app/build.sh: port/core/src/*.cpp, then app_core.cpp), C++20 with the sim's float rules
    (CORE_CXX); the protocol's generated headers from external/protocol (PROTOCOL_GENERATED overrides). `T` the
    target's flags, `extra` more include folders and definitions (Windows: build-win.sh's). Then the .fzmode
    compiler (port/native/fzmode, app_core.cpp's --mode-file) with `fz`, the target's flags and FZMODE_CXX, among the
    core's objects"""
    proto = os.environ.get("PROTOCOL_GENERATED", str(PORT.parent / "external/protocol/protocol/generated"))
    core = PORT / "core"
    inc = f"-I {core}/include -I {core}/src -I {core}/third_party/picojson -I {proto}{extra}"
    nj.rule("cxx", relcc("clang++", " $cvobj"), deps="gcc", depfile="$out.d", restat="1", description="c++ $out",
            rel=True, objname=True, cache={})
    objs = []
    for f in sorted((core / "src").glob("*.cpp")):
        o = out / "core" / (f.stem + ".o")
        nj.build(o, "cxx", f, implicit=implicit, flags=f"{T} -w {inc}")
        objs.append(o)
    fzm = N / "fzmode"
    for f in sorted((fzm / "src").glob("*.cpp")):
        o = out / "core" / ("fzmode_" + f.stem + ".o")
        nj.build(o, "cxx", f, implicit=implicit, flags=f"{fz} -Wall -Wextra -I {fzm}/include -I {fzm}/src")
        objs.append(o)
    o = out / "obj" / "app_core.o"
    nj.build(o, "cxx", N / "app/app_core.cpp", implicit=implicit, order=facts,
             flags=f"{T} -Wall -Wextra {inc} -I {N}/app -I {fzm}/include -DAPP_ZSTD -I {ZSTD_DIR}/lib -DAPP_XXHASH -I {XXHASH_DIR}")
    # the program's other C++ units over the core (per-machine rollback, the rollback worker's context): app_core.cpp's
    # flags, linked with the core's objects
    for name in APP_CXX:
        p = out / "obj" / (name + ".o")
        # (app_acou: the bake's tracer's header, embree_units; no errno from the C library's math, whose sqrt the Linux
        # tree defines as the game's: embree_units checks its object too)
        emb = f" {EMBREE_INC} -fno-math-errno" if name == "app_acou" else ""
        nj.build(p, "cxx", N / "app" / (name + ".cpp"), implicit=implicit, order=facts,
                 flags=f"{T} -Wall -Wextra {inc} -I {N}/app -I {N}/sim -DAPP_XXHASH -I {XXHASH_DIR}{emb}")
        objs.append(p)
    # Practice's modes (app_modes.cpp: the list, its worker, the compiler's calls), as app_core.cpp, with the built-ins
    mo = out / "obj" / "app_modes.o"
    nj.build(mo, "cxx", N / "app/app_modes.cpp", implicit=implicit, order=facts,
             flags=f"{T} -Wall -Wextra {inc} -I {N}/app -I {fzm}/include -I {out / 'gen'}")
    objs.append(mo)
    # the stat packs' list (app_balance.cpp: Create's Balance), with the built-in packs' text
    bo = out / "obj" / "app_balance.o"
    nj.build(bo, "cxx", N / "app/app_balance.cpp", implicit=implicit, order=facts,
             flags=f"{T} -Wall -Wextra {inc} -I {N}/app -I {out / 'gen'}")
    objs.append(bo)
    # the player's mods (app_mods.cpp over port/native/mods: Create's Mods)
    mdo = out / "obj" / "app_mods.o"
    nj.build(mdo, "cxx", N / "app/app_mods.cpp", implicit=implicit, order=facts,
             flags=f"{T} -Wall -Wextra {inc} -I {N}/app -I {N}/mods/include -I {N}/menu/third_party")
    objs.append(mdo)
    return objs, o
def mods_units(nj: Ninja, out: Path, flags: str, implicit, archive: str):
    """the mod library (port/native/mods, app/build.sh's MODS_CXX): every src/*.cpp (the zip and 7z readers too, when
    they are there) with `flags` (the target's, the core's includes), into one static library, so that only what the
    program calls is linked. `archive`: the archiver's command for $out from $in (llvm-ar on Linux, llvm-lib on
    Windows)"""
    m = N / "mods"
    proto = os.environ.get("PROTOCOL_GENERATED", str(PORT.parent / "external/protocol/protocol/generated"))
    core = PORT / "core"
    inc = (f"-I {m}/include -I {m}/src -I {core}/include -I {core}/src -I {core}/third_party/picojson -I {proto} "
           f"-I {N}/disc -I {N}/menu/third_party")
    nj.rule("modscxx", relcc("clang++", " $cvobj"), deps="gcc", depfile="$out.d", restat="1", description="c++ $out",
            rel=True, objname=True, cache={})
    nj.rule("modsar", archive, description="lib $out")
    objs = []
    for f in sorted((m / "src").glob("*.cpp")):
        o = out / "mods" / (f.stem + ".o")
        nj.build(o, "modscxx", f, implicit=implicit, flags=f"{flags} -Wall -Wextra {inc}")
        objs.append(o)
    lib = out / "mods" / ("mods.lib" if "llvm-lib" in archive else "libmods.a")
    nj.build(lib, "modsar", objs)
    return lib


# xxHash (the undo log's page hash, app_core.cpp ArenaHost::PageHash: XXH3 as the recomp's adapter's) from Dolphin's
# Externals/xxhash, header only (XXH_INLINE_ALL)
XXHASH_DIR = os.environ.get("XXHASH_DIR", str(Path.home() / "linux-build/v061/work/ModernGekko/vendor/dolphin/Externals/xxhash/xxHash"))
IMGUI_DIR = os.environ.get("IMGUI_DIR", "/mnt/d/FZero/aurora-r3/aurora/deps/imgui-src")
# zstd (the undo log's packer, app_core.cpp ArenaHost::Pack: the recomp's adapter's, replay_host.cpp) from Dolphin's
# Externals/zstd, the copy the runner's own build links; plain C, no assembly (app/build.sh ZSTD_SRCS)
ZSTD_DIR = os.environ.get("ZSTD_DIR", str(Path.home() / "linux-build/v061/work/ModernGekko/vendor/dolphin/Externals/zstd/zstd"))


def zstd_units(nj: Ninja, out: Path, flags: str, implicit):
    """zstd's lib/common, compress and decompress as objects (out/zstd), with `flags` (the target's C flags)"""
    nj.rule("czs", "$L/clang $flags $pfx -MMD -MF $out.d -c $in -o $out", deps="gcc", depfile="$out.d", restat="1",
            description="cc $out", cache={})
    objs = []
    for d in ("common", "compress", "decompress"):
        for f in sorted(Path(ZSTD_DIR, "lib", d).glob("*.c")):
            o = out / "zstd" / f"{d}_{f.stem}.o"
            nj.build(o, "czs", f, implicit=implicit, flags=f"{flags} -O2 -w -DZSTD_DISABLE_ASM -DZSTD_MULTITHREAD=0 -I {ZSTD_DIR}/lib")
            objs.append(o)
    return objs


# the lobby link (port/native/net, README.md there): curl's ws API (curl 8.23.0 from curl.se), with mbedTLS 3.6.7 LTS
# (github.com/Mbed-TLS) on Linux and Schannel (the system's TLS and certificates) on Windows; static, from their
# release sources in ~/projects/native-dev/third_party-src (each checked against its published SHA-256: net/README.md)
NET_SRC_ROOT = Path.home() / "projects/native-dev/third_party-src"
NET_CURL = os.environ.get("NET_CURL", str(NET_SRC_ROOT / "curl-8.23.0/src/curl-8.23.0"))
NET_MBEDTLS = os.environ.get("NET_MBEDTLS", str(NET_SRC_ROOT / "mbedtls-3.6.7/src/mbedtls-3.6.7"))
NET_WIN_LIBS = "advapi32.lib crypt32.lib secur32.lib bcrypt.lib iphlpapi.lib"   # (curl with Schannel, SSPI)
# Velopack's C library (the program's updates, net/net_update.cpp): the release's own files, as downloaded
# (~/projects/velopack-libc/README.md: the source and its SHA-256). Its header on both systems; Windows: the import
# library of lib/velopack_libc_win_x64_msvc.dll, which names it velopack_libc.dll (the name it ships under: land-lib.sh
# VELOPACK_DLL), delay-loaded; Linux: nothing linked (net_update.cpp loads lib/velopack_libc_linux_x64_gnu.so, shipped as
# velopack_libc.so by tools/package-linux.sh, by dlopen). A program folder without it starts and runs, with its updates
# off (net_update.cpp Load)
VELOPACK_LIBC = os.environ.get("VELOPACK_LIBC", str(Path.home() / "projects/velopack-libc/1.2.161"))
VELOPACK_IMPLIB = f"{VELOPACK_LIBC}/lib/velopack_libc_win_x64_msvc.dll.lib"
VELOPACK_WIN_LINK = f"{VELOPACK_IMPLIB} delayimp.lib /delayload:velopack_libc.dll"
# net/build-net.sh's lists (the old scripts' build of the same objects): the lobby's C++; curl's parts the link does
# without (cookies, AWS signing and the header API, its only qsort callers); the C library's names the game's tree defines as the
# game's own functions (dol/qsort.o and the like: guest code over guest addresses), which in this static link a call
# from curl, mbedTLS or the lobby would reach: the check edge refuses objects that name one
_NET_SH = (N / "net/build-net.sh").read_text()
NET_SRC = shvar(_NET_SH, "NET_SRC").split()
NET_CURL_OFF = shvar(_NET_SH, "NET_CURL_OFF")
NET_TREE_LIBC = shvar(_NET_SH, "NET_TREE_LIBC").split()
NET_CURL_HTTP_ONLY = shvar(_NET_SH, "NET_CURL_HTTP_ONLY")


def net_units(nj: Ninja, out: Path, win: bool, cflags: str, cxxflags: str, implicit):
    """curl (and on Linux mbedTLS) as objects (out/curl, out/mbedtls) and the lobby link's C++ (out/net), for the
    program's link; tests/lobby_probe.cpp's object (out/net), for the probe's:
    (the program's objects, the probe's own). `cflags`/`cxxflags`: the target's C and C++ flags"""
    curl, mbed = Path(NET_CURL), Path(NET_MBEDTLS)
    proto = Path(os.environ.get("PROTOCOL_GENERATED", str(PORT.parent / "external/protocol/protocol/generated")))
    nj.rule("netcc", "$L/clang $flags $pfx -MMD -MF $out.d -c $in -o $out", deps="gcc", depfile="$out.d", restat="1",
            description="cc $out", cache={})
    nj.rule("netcxx", relcc("clang++", " $cvobj"), deps="gcc", depfile="$out.d", restat="1", description="c++ $out",
            rel=True, objname=True, cache={})
    objs = []
    if win:
        # curl's own lib/config-win32.h without its MSVC 2010-2013 guard (net/third_party/curl-config.py --win:
        # curl-win/curl_config.h; no configure step), Schannel and SSPI
        defs = (f"-DHAVE_CONFIG_H -DBUILDING_LIBCURL -DCURL_STATICLIB {NET_CURL_HTTP_ONLY} -DUSE_SCHANNEL -DUSE_WINDOWS_SSPI "
                "-DUSE_IPV6 -DNOMINMAX -DWIN32_LEAN_AND_MEAN")
        curl_f = f"{cflags} -O2 -w {defs} {NET_CURL_OFF} -I {N}/net/third_party/curl-win -I {curl}/include -I {curl}/lib"
    else:
        # curl's configure step done once, without its CMake (net/third_party/curl-config.py: curl-linux/curl_config.h)
        curl_f = (f"{cflags} -O2 -w -fvisibility=hidden -DHAVE_CONFIG_H -DBUILDING_LIBCURL -DCURL_STATICLIB -DCURL_HIDDEN_SYMBOLS "
                  f"{NET_CURL_OFF} -D_GNU_SOURCE -I {N}/net/third_party/curl-linux -I {curl}/include -I {curl}/lib -I {mbed}/include")
        for f in sorted((mbed / "library").glob("*.c")):
            o = out / "mbedtls" / (f.stem + ".o")
            nj.build(o, "netcc", f, implicit=implicit, flags=f"{cflags} -O2 -w -I {mbed}/include -I {mbed}/library")
            objs.append(o)
    for d in ("", "vtls", "vauth", "curlx", "vquic", "vssh", "vdns"):
        for f in sorted((curl / "lib" / d).glob("*.c")):
            o = out / "curl" / ((d + "_" if d else "") + f.stem + ".o")
            nj.build(o, "netcc", f, implicit=implicit + [N / "net/third_party" / ("curl-win" if win else "curl-linux") / "curl_config.h"],
                     flags=curl_f)
            objs.append(o)
    inc = f"-I {N}/net -I {proto} -I {proto.parent}/cxx -I {curl}/include -DCURL_STATICLIB -I {N}/fzmode/include"   # (fzmode.h: host_mode_file.cpp)
    # (Velopack's header on both: Windows links its import library, Linux loads velopack_libc.so by dlopen)
    inc += f" -I {VELOPACK_LIBC}/include"
    implicit = implicit + [f"{VELOPACK_LIBC}/include/Velopack.h"]
    for f in NET_SRC:
        # C++17 but the thread's (relay_packets.g.h is C++20): json_wire.h's Value holds a vector of pairs of itself,
        # which C++20's constexpr vector cannot take while Value is incomplete (the lobby tests' C++17 too)
        std = "-std=c++20" if f == "net_thread.cpp" else "-std=c++17 -Wno-c++20-extensions"
        o = out / "net" / (f[:-4] + ".o")
        nj.build(o, "netcxx", N / "net" / f, implicit=implicit, flags=f"{cxxflags} {std} -Wall -Wextra {inc}")
        objs.append(o)
    # app_sha1.c again as the lobby's own net_sha1_hex: on Windows the program's app_sha1.o is winabi's (the SysV
    # build's convention), which plain C++ cannot call
    o = out / "net/net_sha1.o"
    nj.build(o, "netcc", N / "app/app_sha1.c", implicit=implicit, flags=f"{cflags} -O2 -Wall -Wextra -Dapp_sha1_hex=net_sha1_hex")
    objs.append(o)
    probe = [out / "net/lobby_probe.o"]
    nj.build(probe[0], "netcxx", N / "net/tests/lobby_probe.cpp", implicit=implicit,
             flags=f"{cxxflags} -std=c++17 -Wno-c++20-extensions -Wall -Wextra {inc}")
    # the check: none of these objects calls a C library name the game's tree defines (NET_TREE_LIBC)
    names = "|".join(NET_TREE_LIBC)
    nj.rule("netcheck", f"$L/llvm-nm -A -u $in | grep -E ' U ({names})$$' > $out.bad; "
            "if [ -s $out.bad ]; then echo 'net: these call a C library name the game defines:'; cat $out.bad; exit 1; fi; "
            "rm -f $out.bad; : > $out", description="net: no game C library names")
    stamp = out / "net/libc-check.stamp"
    nj.build(stamp, "netcheck", objs)
    return objs, probe, stamp


# Embree 4.4.1 (github.com/RenderKit/embree, Apache-2.0: THIRD-PARTY-NOTICES.md), the acoustics bake's ray tracer
# (audio/acoustics/acou_bake.cpp, linked through app_acou.cpp): static, from its release source in
# ~/projects/native-dev/third_party-src (audio/third_party/embree/README.md: the archive's SHA-256), its configure step
# done once (that folder's config.h, hash.h and include/embree4/rtcore_config.h: triangles only, AVX2 only, its own
# task system). build-embree.sh's lists and flags (the old scripts' build of the same objects)
EMBREE_SRC = os.environ.get("EMBREE_SRC", str(NET_SRC_ROOT / "embree-4.4.1/src/embree-4.4.1"))
EMBREE_CFG = N / "audio/third_party/embree"
_EMB_SH = (EMBREE_CFG / "build-embree.sh").read_text()
EMBREE_LOW = shvar(_EMB_SH, "EMBREE_LOW").split()
EMBREE_ISA = shvar(_EMB_SH, "EMBREE_ISA").split()
EMBREE_COM = shvar(_EMB_SH, "EMBREE_COM").split()
EMBREE_DEFS = shvar(_EMB_SH, "EMBREE_DEFS")
EMBREE_STD_LINUX, EMBREE_STD_WIN = shvar(_EMB_SH, "EMBREE_STD_LINUX"), shvar(_EMB_SH, "EMBREE_STD_WIN")
# (the bake's own unit: Embree's header, which includes the configured rtcore_config.h)
EMBREE_INC = f"-I {EMBREE_CFG}/include -I {EMBREE_CFG}/include/embree4 -I {EMBREE_SRC}/include"


def embree_units(nj: Ninja, out: Path, cflags: str, implicit, arm: bool = False):
    """Embree's objects (out/embree) with `cflags` (the target's C++ flags), as build-embree.sh builds them: the
    LOWEST_ISA units, the AVX2 units, the common library's; then the check that none of them, nor the bake's own unit
    (core_units' app_acou.o), calls a C library name the game's tree defines (NET_TREE_LIBC: the stamp holds the
    offending names, empty when there are none). (the objects, the check's stamp)"""
    e = Path(EMBREE_SRC)
    nj.rule("embcxx", "$L/clang++ $flags $pfx -MMD -MF $out.d -c $in -o $out", deps="gcc", depfile="$out.d", restat="1",
            description="c++ $out", cache={})
    cfg = [EMBREE_CFG / "config.h", EMBREE_CFG / "hash.h", EMBREE_CFG / "include/embree4/rtcore_config.h"]
    objs = []
    sets = (("low", EMBREE_LOW, " -DEMBREE_LOWEST_ISA"), ("avx2", EMBREE_ISA, ""), ("com", EMBREE_COM, ""))
    if arm:   # (AArch64: the lowest ISA's kernels only, Embree's NEON through its own SSE emulation)
        sets = tuple(x for x in sets if x[0] != "avx2")
    for pfx, units, x in sets:
        for f in units:
            o = out / "embree" / (pfx + "_" + f[:-4].replace("/", "_") + ".o")
            nj.build(o, "embcxx", e / f, implicit=implicit + cfg, flags=f"{cflags} {EMBREE_DEFS}{x} {EMBREE_INC}")
            objs.append(o)
    names = "|".join(NET_TREE_LIBC)
    nj.rule("embcheck", f"$L/llvm-nm -A -u $in | grep -E ' U ({names})$$' > $out; "
            "if [ -s $out ]; then echo 'embree: these call a C library name the game defines:'; cat $out; exit 1; fi",
            description="embree: no game C library names")
    stamp = out / "embree/libc-check.txt"
    nj.build(stamp, "embcheck", objs + [out / "obj" / "app_acou.o"])
    return objs, stamp


def cursor_data(nj: Ninja, out: Path, flags: str, clang: str) -> Path:
    """the cursor set (app/cursors) as data: tools/mkcursors.py's app_cursor_data.c (app/build.sh's step), compiled on
    its own (data only: on Windows outside winabi's rewrite); its object"""
    cur = N / "app/cursors"
    src = out / "cursors/app_cursor_data.c"
    nj.rule("mkcursors", f"$py {esc(N / 'app/tools/mkcursors.py')} {esc(cur)} $out", restat="1", description="cursors $out")
    nj.build(src, "mkcursors", [], implicit=[N / "app/tools/mkcursors.py", cur / "hotspots.txt"] + sorted(cur.glob("set/*.png")))
    nj.rule("cursorcc", "$L/clang $flags $pfx $cvobj -MMD -MF $out.d -c $in -o $out", deps="gcc", depfile="$out.d",
            description="cc $out", objname=True, cache={})
    o = out / "obj/app_cursor_data.o"
    nj.build(o, "cursorcc", src, implicit=[clang, N / "app/app_cursor.h"], flags=f"{flags} -w -I {N}/app")
    return o


def art_data(nj: Ninja, out: Path, flags: str, clang: str) -> Path:
    """the menu's pictures (menu/art: m-overlay's skin, Kenney's glyphs) as data: tools/mkart.py's menu_art_data.c
    (app/build.sh's step), compiled on its own (data only: on Windows outside winabi's rewrite); its object"""
    art = N / "menu/art"
    src = out / "art/menu_art_data.c"
    nj.rule("mkart", f"$py {esc(N / 'app/tools/mkart.py')} {esc(art)} $out", restat="1", description="art $out")
    nj.build(src, "mkart", [], implicit=[N / "app/tools/mkart.py", N / "app/tools/mkcursors.py"] + sorted(art.glob("*/*.png")))
    nj.rule("artcc", "$L/clang $flags $pfx $cvobj -MMD -MF $out.d -c $in -o $out", deps="gcc", depfile="$out.d",
            description="cc $out", objname=True, cache={})
    o = out / "obj/menu_art_data.o"
    nj.build(o, "artcc", src, implicit=[clang, N / "menu/menu_art.h", N / "menu/menu_gx.h"], flags=f"{flags} -w -I {N}/menu")
    return o


MBEDTLS_DIR = os.environ.get("MBEDTLS_DIR", NET_MBEDTLS)   # (the lobby link's: one mbed TLS in the program)


def disc_units(nj: Ninja, out: Path, c: dict, cflags: str, cxxflags: str, implicit, linux: bool, own_tls: bool = True):
    """the disc checks (port/native/disc, app/build.sh's step): its units, the pins as data (tools/mkpins.py), and on
    Linux mbed TLS's SHA-256 (Windows: BCrypt). Linked beside the core: they define none of the tree's names.
    own_tls False: mbed TLS's objects come from net_units (the program links the lobby link's whole mbed TLS)"""
    d = N / "disc"
    nj.rule("mkpins", f"$py {esc(d / 'tools/mkpins.py')} $in $out", restat="1", description="pins $out")
    pins = out / "disc/disc_pins_data.c"
    nj.build(pins, "mkpins", d / "DiscPins.json", implicit=[d / "tools/mkpins.py"])
    nj.rule("dcc", relcc("clang", " $cvobj"), deps="gcc", depfile="$out.d", description="cc $out", rel=True,
            objname=True, cache={})
    tls = f" -I {MBEDTLS_DIR}/include" if linux else ""
    objs = []
    for f in c["DISC_SRC"]:
        o = out / "disc" / (f[:-2] + ".o")
        nj.build(o, "dcc", d / f, implicit=implicit, flags=f"{cflags} -Wall -Wextra -I {d}{tls}")
        objs.append(o)
    for f in c["DISC_CXX"]:
        o = out / "disc" / (f[:-4] + ".o")
        nj.build(o, "dcc", d / f, implicit=implicit, flags=f"{cxxflags} -Wall -Wextra -I {d} -I {PORT}/core/third_party/picojson")
        objs.append(o)
    o = out / "disc/disc_pins_data.o"
    nj.build(o, "dcc", pins, implicit=implicit, flags=f"{cflags} -w -I {d}")
    objs.append(o)
    if linux and own_tls:
        for f in ("sha256.c", "platform_util.c"):
            o = out / "disc" / ("mbedtls_" + f[:-2] + ".o")
            nj.build(o, "dcc", Path(MBEDTLS_DIR, "library", f), implicit=implicit, flags=f"{cflags} -w -I {MBEDTLS_DIR}/include")
            objs.append(o)
    return objs


# The arm64 targets (L-ARM.5; handbook/app.md "Building for arm64"): the same units, flags and link as linux, for
#   linux-arm64     an executable for AArch64 Linux: --target=aarch64-unknown-linux-gnu, ARM64_SYSROOT (a Debian/Ubuntu
#                   arm64 sysroot: its libc, libstdc++, liblzma) as --sysroot when set
#   android-arm64   libmain.so, the library SDL's Android activity loads (port/android): the NDK's clang
#                   (ANDROID_NDK_HOME, API level ANDROID_API, default 29), position-independent code, libc++ static
# What differs from x86-64 is said here and nowhere else: no -march (the floor is ARMv8.0-A: app/entry_cpu.c), the
# entry unit as any other, Embree's AVX2 units left out (its lowest-ISA units carry the bake: build-embree.sh).
ARM_TARGETS = ("linux-arm64", "android-arm64")


def arm_triple(target: str) -> str:
    if target == "android-arm64":
        return f"--target=aarch64-linux-android{os.environ.get('ANDROID_API', '29')}"
    sysroot = os.environ.get("ARM64_SYSROOT")
    return "--target=aarch64-unknown-linux-gnu" + (f" --sysroot={sysroot}" if sysroot else "")


def arm_text(text: str, target: str) -> str:
    """the x86-64 manifest's text made the arm64 target's: the x86 flags out, and for Android PIC and a shared library"""
    for flag in ("-march=x86-64-v3", "-march=x86-64", "-mf16c", "-mavx2", "-mfma", "-mlzcnt", "-mbmi2", "-mbmi",
                 "-DEMBREE_TARGET_AVX2"):
        text = text.replace(" " + flag + " ", " ").replace(" " + flag + "\n", "\n")
    if target == "android-arm64":
        text = text.replace("-fno-pic", "-fPIC").replace(" -no-pie ", " -shared ")
        text = text.replace(" -Wl,-Bstatic -lstdc++ -Wl,-Bdynamic", " -static-libstdc++").replace(" -llzma", "")
        text = text.replace(" -lpthread", "")
        text = text.replace(" -ldl", " -ldl -llog", 1)   # (liblog: entry_cpu.c says the processor check there)
    return text


def gen_linux(out: Path, tree: Path, c: dict, target: str = "linux") -> str:
    L = os.environ.get("LLVM_BIN", str(Path.home() / "linux-build/tools/LLVM-20.1.8-Linux-X64/bin"))
    if target == "android-arm64":
        ndk = os.environ.get("ANDROID_NDK_HOME") or os.environ.get("ANDROID_NDK_ROOT")
        if not ndk:
            raise SystemExit("fastbuild: android-arm64 needs ANDROID_NDK_HOME")
        L = str(Path(ndk) / "toolchains/llvm/prebuilt/linux-x86_64/bin")
    RC = str(N / "render")  # the renderer, in this repo (its include/gxruntime/aurora_present.h: the DLL's ABI)
    SDL_INC = os.environ.get("SDL_INC", str(Path.home() / "linux-build/v061/work/ModernGekko/vendor/dolphin/Externals/SDL/SDL/include"))
    DECOMP = os.environ.get("DECOMP", os.path.expanduser("~/build/fzgx-native-src-d81aab3f0"))
    SPLIT = os.environ.get("SPLIT", os.path.expanduser("~/build/fzgx-native-split-d81aab3f0"))
    T = "--target=x86_64-unknown-linux-gnu -march=x86-64-v3" if target == "linux" else arm_triple(target)
    LCT = "--target=x86_64-unknown-linux-gnu" if target == "linux" else arm_triple(target)
    # FASTBUILD_SANITIZE (a debugging aid, a FASTBUILD_OUT of its own): every unit and the link with
    # -fsanitize=VALUE (address, thread, ...); the link then exports every symbol (the runtime's interceptors must be
    # what the shared libraries' malloc and free reach)
    # FASTBUILD_SANITIZE_TREE=1: the tree's units too (else they stay as built: the game's code, a long first build)
    san = os.environ.get("FASTBUILD_SANITIZE", "")
    T_tree = T
    if san:
        T += f" -fsanitize={san} -fno-omit-frame-pointer"
        if os.environ.get("FASTBUILD_SANITIZE_TREE") == "1":
            T_tree = T
    sim, ppc, gen = N / "sim", N / "ppc", out / "gen"
    nj = Ninja(out)
    common_head(nj, out, L)
    clang = f"{L}/clang"
    # the library's units (sim/build.sh)
    nj.rule("cc", "$L/clang $flags $pfx -MMD -MF $out.d -c $in -o $out", deps="gcc", depfile="$out.d", cache={},
            description="cc $out")
    # a tree unit that does not compile: an empty object and the error (sim/build.sh lists it in tree-failed.tsv)
    nj.rule("cc_tree", "$L/clang $flags $pfx -MMD -MT $out -MF $out.d -c $in -o $out.tmp 2> $out.err && rm -f $out.err && "
            + mvif() + " || { rm -f $out.tmp; $L/clang $flags -M -MT $out -MF $out.d $in > /dev/null 2>&1 || "
            "printf '%s: %s\\n' $out $in > $out.d; : > $out.tmp; " + mvif() + "; }",
            deps="gcc", depfile="$out.d", restat="1", description="cc $out", cache=dict(opt=("$out.err",)))
    # FASTBUILD_SIM_DEFS: flags more for the tree's, ppc/'s and sim/'s units alike (a measuring build of its own
    # FASTBUILD_OUT: -DSIM_MEM_AUDIT, the lanes' audit, app/app_lanes.cpp)
    sim_defs = os.environ.get("FASTBUILD_SIM_DEFS", "")
    tree_f = f"{T_tree} {c['SIM_COMMON']} {c['TREE_FLAGS']} {sim_defs} -I {tree}/include -I {ppc}/.. -I {ppc} -I {sim} -I {gen}"
    lib_objs, own = [], []
    facts = [gen / "sim_facts.h", gen / "sim_courses.h", gen / "app_modes.g.h"]
    lc_pairs = []   # (lc_copies: the tracked units, each built plain and tracked)

    def unit(o, rule, src, flags, kind, name, **kw):
        if f"{kind}/{name}" not in LC_TRACKED:
            nj.build(o, rule, src, flags=flags, **kw)
            return
        nj.build(lc_raw(o, False), rule, src, flags=flags, **kw)
        nj.build(lc_raw(o, True), rule, src, flags=flags + LC_SECOND, **kw)
        lc_pairs.append((lc_raw(o, False), lc_raw(o, True), o))

    for u in tree_units(tree):
        o = out / "tree" / (u[:-2] + ".o")
        unit(o, "cc_tree", tree / "src" / u, tree_f, "tree", u, implicit=[clang], order=facts)
        lib_objs.append(o)
    for f in c["PPC_SRC"]:
        o = out / "ppc" / (f[:-2] + ".o")
        unit(o, "cc", ppc / f, f"{T} {c['SIM_COMMON']} {sim_defs} -ffreestanding -nostdlibinc -Wall -Wextra -Wno-unused-function -I {ppc} -I {sim}",
             "ppc", f, implicit=[clang])
        lib_objs.append(o)
    lib_objs += lc_copies(nj, out, lc_pairs, "linux", LCT, clang)
    for f in c["SIM_SRC"] + ["sim_os_posix.c"]:
        o = out / "sim" / (f[:-2] + ".o")
        nj.build(o, "cc", sim / f, implicit=[clang], order=facts,
                 flags=f"{T} {c['SIM_COMMON']} {sim_defs} -Wall -Wextra -I {sim} -I {gen} -I {ppc}")
        lib_objs.append(o)
        own.append(o)
    host_data = lib_tail(nj, out, tree, lib_objs, own, L)
    # the program (app/build.sh)
    ob = out / "obj"
    A = c["APP_COMMON"]
    INC = f"-I {N}/app -I {sim} -I {ppc} -I {gen} -I {N}/audio/include -I {N}/disc"
    app_objs = []
    for f in c["APP_SRC"]:
        o = ob / (f[:-2] + ".o")
        nj.build(o, "cc", N / "app" / f, implicit=[clang], order=facts,
                 flags=f"{T} {A} -Wall -Wextra -Wno-unused-parameter {INC} -I {N}/gfx -I {N}/menu -I {SDL_INC}"
                       + (" -DAPP_MTX_AB" if LC_AB and f == "app_step.c" else ""))
        app_objs.append(o)
    for f in c["MENU_SRC"]:
        o = ob / ("menu_" + f[:-2] + ".o")
        nj.build(o, "cc", N / "menu" / f, implicit=[clang], order=facts,
                 flags=f"{T} {A} -Wall -Wextra {INC} -I {N}/gfx -I {N}/menu -I {RC}/include -I {SDL_INC}")
        app_objs.append(o)
    # the tuning panel (C++, Dear ImGui as vendored with Aurora): app/build.sh's MENU_CXX
    for f in c["MENU_CXX"]:
        o = ob / ("menu_" + f[:-4] + ".o")
        nj.build(o, "cc", N / "menu" / f, implicit=[clang],
                 flags=f"{T} {c['CXXFLAGS']} -fno-pic -I {N}/menu -I {sim} -I {IMGUI_DIR}")
        app_objs.append(o)
    nj.rule("cc_weak", "$L/clang $flags $pfx -MMD -MF $out.d -c $in -o $out && $L/llvm-objcopy --weaken $out",
            deps="gcc", depfile="$out.d", description="cc $out (weak)", cache={})
    for f in c["GFX_SRC"]:
        o = ob / ("gfx_" + f[:-2] + ".o")
        nj.build(o, "cc_weak" if f == "gfx_sdk.c" else "cc", N / "gfx" / f, implicit=[clang], order=facts,
                 flags=f"{T} {A} -Wall -Wextra {INC} -I {N}/gfx -I {RC}/include")
        app_objs.append(o)
    for f in c["NAX_SRC"]:
        o = ob / ("nax_" + f[:-2] + ".o")
        nj.build(o, "cc", N / "audio/src" / f, implicit=[clang], flags=f"{T} {A} -Wall -Wextra -I {N}/audio/include")
        app_objs.append(o)
    o = ob / "sim_sdk_app.o"
    nj.build(o, "cc_weak", sim / "sim_sdk.c", implicit=[clang], order=facts,
             flags=f"{T} {A} -ffreestanding -nostdlibinc -w {INC}")
    app_objs.append(o)
    app_objs.append(cursor_data(nj, out, f"{T} {A}", clang))
    app_objs.append(art_data(nj, out, f"{T} {A}", clang))
    core_objs, o = core_units(nj, out, c, f"{T} {c['CORE_CXX']}", [clang], facts, fz=f"{T} {c['FZMODE_CXX']}")
    core_objs += zstd_units(nj, out, f"{T} -fno-pic", [clang])
    net_objs, probe, net_check = net_units(nj, out, False, f"{T} -fno-pic", f"{T} -O2 -g -fno-pic", [clang])
    core_objs += net_objs
    emb_objs, emb_check = embree_units(nj, out, f"{T} -fno-pic {EMBREE_STD_LINUX}", [clang], arm=target != "linux")
    core_objs += emb_objs
    core_objs += disc_units(nj, out, c, f"{T} {A}", f"{T} {c['CORE_CXX']}", [clang], True, own_tls=False)
    # the entry unit (app/build.sh ENTRY_SRC: the processor check before any x86-64-v3 instruction), any x86-64
    for f in c["ENTRY_SRC"]:
        eo = out / "core" / (f[:-2] + ".o")
        nj.build(eo, "cc", N / "app" / f, implicit=[clang, gen / "app_build.g.h"],
                 flags=f"{T.replace('-march=x86-64-v3', '')} {A} {c['ENTRY_FLAGS']} -Wall -Wextra {INC}")
        core_objs.append(eo)
    core_objs.append(mods_units(nj, out, f"{T} {c['MODS_CXX']}", [clang], "$L/llvm-ar rcs $out $in"))
    app_objs.append(o)
    app_objs.sort(key=lambda p: p.name)       # `ls "$O"/obj/*.o`
    ad = out / "app"
    mkapp(nj, out, tree, app_objs, L, DECOMP, SPLIT)
    stubs, fntab = ob / "app_stubs.o", ob / "app_fntab.o"
    nj.build(stubs, "cc", ad / "app_stubs.c", implicit=[clang], flags=f"{T} {A} -w {INC}")
    nj.build(fntab, "cc", ad / "app_fntab.c", implicit=[clang], flags=f"{T} {A} -w {INC} -I {tree}/include")
    link_objs = sorted(app_objs + [stubs, fntab], key=lambda p: p.name)
    wraps = " ".join(f"-Wl,--wrap={w}" for w in c["WRAPS"])
    nj.rule("exports", "printf '{ local: *; };\\n' > $out", description="exports.map")
    nj.build(out / "exports.map", "exports")
    nj.rule("link", "grep -v -e '/sim/sim_sdk.o$$' $objs > $out.rsp && $L/clang " + T +
            " -fuse-ld=lld -no-pie -o $out $appobjs $coreobjs @$out.rsp -Wl,--allow-multiple-definition"
            + ("" if san else " -Wl,--version-script=$exports") + " $datald -ldl -lm -lpthread -Wl,-Bstatic -lstdc++ -Wl,-Bdynamic -llzma "
            + wraps + " 2> $out.link.txt || "
            "{ head -40 $out.link.txt; exit 1; }", description="link $out")
    nj.build(out / "piconet-native", "link", link_objs + core_objs, implicit=[ad / "objs.txt", ad / "app_data.ld",
             out / "exports.map", clang, net_check, emb_check, host_data] + lib_objs, coreobjs=" ".join(esc(p) for p in core_objs),
             objs=esc(ad / "objs.txt"), exports=esc(out / "exports.map"), datald=esc(ad / "app_data.ld"),
             appobjs=" ".join(esc(p) for p in link_objs))
    # the lobby link without the game (net/tests/lobby_probe.cpp): the same objects, for the transport's tests
    nj.rule("probelink", f"$L/clang {T} -fuse-ld=lld -no-pie -o $out $in -lpthread -lm -Wl,-Bstatic -lstdc++ -Wl,-Bdynamic",
            description="link $out")
    # (the .fzmode compiler's objects too: host_mode_file.cpp compiles a host's own mode file)
    fzm_objs = [p for p in core_objs if p.name.startswith("fzmode_")]
    nj.build(out / "lobby_probe", "probelink", probe + net_objs + fzm_objs, implicit=[clang])
    nj.lines.append(f"default {esc(out / 'piconet-native')} {esc(out / 'lobby_probe')}")
    if target == "linux":
        return nj.text()
    text = arm_text(nj.text(), target)
    if target == "android-arm64":   # (the probe is a desktop tool; build-fast.sh names the library libmain.so)
        text = text.replace(f"default {esc(out / 'piconet-native')} {esc(out / 'lobby_probe')}",
                            f"default {esc(out / 'piconet-native')}")
    return text


def lib_tail(nj: Ninja, out: Path, tree: Path, lib_objs, own, L):
    """objs.txt (the compiled ones), then mklink.py (the stubs' lists the program's link settles)"""
    nj.rule("objlist", "$fb objlist $builddir $rsp", rspfile="$rsp", rspfile_content="$in", restat="1",
            description="objects list")
    ownf = out / "own.list"
    write_if_changed(ownf, "".join(f"{o}\n" for o in sorted(map(str, own))))
    nj.build([out / "objs.txt", out / "own.txt", out / "tree-failed.tsv"], "objlist", lib_objs, implicit=[ownf, HERE / "fastbuild.py"],
             rsp=esc(out / "objlist.rsp"))
    outs = ["link.tsv", "dupes.tsv", "sim_stubs.c", "sim_stubs.ld", "fntab-no-row.tsv"]
    mk_ins = [N / "sim/mklink.py", tree / "tables/functions.tsv", tree / "tables/crossings.tsv", tree / "src/portable/sim_fntab.c"]
    nj.rule("mklink", f"rm -rf $builddir/mklink.tmp && mkdir -p $builddir/mklink.tmp && $py {esc(N / 'sim/mklink.py')} "
            f"--objs $builddir/objs.txt --own $builddir/own.txt --tree {esc(tree)} --nm $L/llvm-nm "
            f"--objdump $L/llvm-objdump --out $builddir/mklink.tmp > $builddir/mklink.txt && "
            f"$fb mvif $builddir/mklink.tmp $builddir", restat="1", description="mklink",
            # (through the cache: its inputs are the lists, every object objs.txt names and the tree's tables)
            cache=dict(outs=tuple(f"$builddir/{o}" for o in outs), opt=("$builddir/mklink.txt",), dep=None,
                       lists=("$builddir/objs.txt",), ins="$in " + " ".join(esc(p) for p in mk_ins)))
    nj.build([out / o for o in outs], "mklink", [out / "objs.txt", out / "own.txt"], implicit=lib_objs + mk_ins)
    # what the step's objects keep outside the arena (tools/hostdata.py, sim/step-host-data.tsv): the link waits for it
    hd_ins = [HERE / "hostdata.py", N / "sim/step-host-data.tsv", tree / "tables/functions.tsv"]
    # (the lanes' audit build, FASTBUILD_SIM_DEFS=-DSIM_MEM_AUDIT: its accesses keep a few never-written statics as
    # symbols that the plain build folds away, listed in a table of its own)
    audit_allow = ""
    if "SIM_MEM_AUDIT" in os.environ.get("FASTBUILD_SIM_DEFS", ""):
        hd_ins.append(N / "sim/step-host-data-audit.tsv")
        audit_allow = f" --allow {esc(N / 'sim/step-host-data-audit.tsv')}"
    nj.rule("hostdata", f"$py {esc(HERE / 'hostdata.py')} --readobj $L/llvm-readobj --allow {esc(N / 'sim/step-host-data.tsv')}{audit_allow} "
            f"--objs $builddir/objs.txt --base $builddir --functions {esc(tree / 'tables/functions.tsv')} "
            f"--out $out > $builddir/hostdata.txt || {{ cat $builddir/hostdata.txt; exit 1; }}", description="host data check")
    nj.build(out / "host-data.tsv", "hostdata", [out / "objs.txt"], implicit=lib_objs + hd_ins)
    return out / "host-data.tsv"


def mkapp(nj: Ninja, out: Path, tree: Path, app_objs, L, DECOMP, SPLIT):
    ad = out / "app"
    lst = out / "app-objs.txt"
    write_if_changed(lst, "".join(f"{o}\n" for o in app_objs))
    outs = ["app_stubs.c", "app_fntab.c", "app_data.ld", "app_data.s", "objs.txt", "link-app.tsv"]
    nj.rule("mkapp", f"rm -rf $builddir/app.tmp && mkdir -p $builddir/app.tmp $builddir/app && $py {esc(N / 'app/mkapp.py')} "
            f"--build $builddir --tree {esc(tree)} --decomp {esc(DECOMP)} --portable {esc(N / 'portable')} "
            f"--app-objs {esc(lst)} --nm $L/llvm-nm --split {esc(SPLIT)} --out $builddir/app.tmp > $builddir/mkapp.txt && "
            f"$fb mvif $builddir/app.tmp $builddir/app", restat="1", description="mkapp")
    nj.build([ad / o for o in outs], "mkapp", [out / "link.tsv", out / "objs.txt"] + app_objs,
             implicit=[lst, N / "app/mkapp.py", N / "portable/simset.py", tree / "src/portable/sim_fntab.c"])


def gen_win(out: Path, tree: Path, c: dict) -> str:
    L = os.environ.get("LLVM_BIN", str(Path.home() / "linux-build/tools/LLVM-20.1.8-Linux-X64/bin"))
    RC = str(N / "render")  # the renderer, in this repo (its include/gxruntime/aurora_present.h: the DLL's ABI)
    SDL3_DIR = os.environ.get("SDL3_DIR", "/mnt/d/FZero/aurora-r3/aurora/deps/sdl3_prebuilt-src")
    DECOMP = os.environ.get("DECOMP", os.path.expanduser("~/build/fzgx-native-src-d81aab3f0"))
    SPLIT = os.environ.get("SPLIT", os.path.expanduser("~/build/fzgx-native-split-d81aab3f0"))
    try:
        WIN_T, WIN_TREE_T, WIN_INC, WIN_LIBPATH = (" ".join(os.environ[k].split()) for k in
                                                   ("WIN_T", "WIN_TREE_T", "WIN_INC", "WIN_LIBPATH"))
    except KeyError as e:
        raise SystemExit(f"fastbuild: {e} not set (build-fast.sh sources tools/win-toolchain.sh)")
    sim, ppc, gen = N / "sim", N / "ppc", out / "gen"
    clang = f"{L}/clang"
    WA = HERE / "winabi.py"
    nj = Ninja(out)
    common_head(nj, out, L)
    # CodeView: no command line (it names this worktree's folders), the object named relative to the build folder
    nj.cvobj = "-gno-codeview-command-line -object-file-name=$objname"
    S = c["SIM_COMMON"]
    float_fix = os.environ.get("WINABI_FLOAT_FIX", "")
    # wincc.sh's two steps, split so that each output is remade only when its own inputs change:
    #   sig   the unit's SysV signatures (its Linux IR at -O0; winabi.py sig)
    #   wir   the unit's Windows IR and the names it holds (.names: what of winabi's table its patch reads)
    #   wobj  winabi.py patch over the unit's rows of the table (.slice), then code (no second optimisation)
    nj.rule("sig", "$L/clang --target=x86_64-unknown-linux-gnu -march=x86-64-v3 $flags $pfx -O0 -S -emit-llvm -MMD -MF $out.d "
            "-o $out.ll $in 2> $out.err && $py " + esc(WA) + " sig $out.ll $out.tmp && rm -f $out.ll $out.err && " + mvif() +
            " || { rm -f $out.ll; $L/clang --target=x86_64-unknown-linux-gnu -march=x86-64-v3 $flags -M -MF $out.d $in "
            "> /dev/null 2>&1 || printf '%s: %s\\n' $out $in > $out.d; : > $out.tmp; " + mvif() + "; }",
            deps="gcc", depfile="$out.d", restat="1", description="sig $out", cache=dict(opt=("$out.err",)))
    # a game unit that does not compile leaves empty outputs (tree-failed.tsv); the program's own units must compile
    wir = ("$L/clang $flags $pfx -S -emit-llvm -MMD -MT $out -MF $out.d -o $out.tmp $in 2> $out.err && rm -f $out.err && "
           + mvif() + " && "
           "{ grep -oE '@[[:alnum:]_.$$]+' $out | sort -u > $names.tmp; " + mvif("$names") + "; }")
    nj.rule("wir", wir + " || { rm -f $out.tmp; $L/clang $flags -M -MT $out -MF $out.d $in > /dev/null 2>&1 || "
            "printf '%s: %s\\n' $out $in > $out.d; : > $out.tmp; " + mvif() + "; : > $names.tmp; " + mvif("$names") + "; }",
            deps="gcc", depfile="$out.d", restat="1", description="ir $out",
            cache=dict(outs=("$out", "$names"), opt=("$out.err",)))
    nj.rule("wir_own", wir + " || { cat $out.err; exit 1; }", deps="gcc", depfile="$out.d", restat="1",
            description="ir $out", cache=dict(outs=("$out", "$names"), opt=("$out.err",)))
    wobj = (f"WINABI_GAME=$game WINABI_FLOAT_FIX={float_fix} $py {esc(WA)} patch $slice $sig $wll $out.p.ll 2> $out.err && "
            "$L/clang $flags $pfx $cvobj -Wno-unused-command-line-argument -Xclang -disable-llvm-passes -c $out.p.ll -o $out 2>> $out.err "
            "&& rm -f $out.p.ll $out.err")
    nj.rule("wobj", "if [ -s $wll ]; then " + wobj + " || { rm -f $out.p.ll; : > $out; }; else : > $out; fi",
            description="obj $out", objname=True, cache=dict(opt=("$out.err", "$out.p.ll"), dep=None))
    # (a unit that did not compile before and does not now keeps its empty object: `: >` rewrites it, which is
    # harmless, the lists skip it)
    nj.rule("wobj_own", wobj + " || { cat $out.err; exit 1; }", description="obj $out", objname=True,
            cache=dict(opt=("$out.err", "$out.p.ll"), dep=None))
    nj.rule("table", "$fb table $out $out.rsp", rspfile="$out.rsp", rspfile_content="$in", restat="1",
            description="winabi table")
    nj.rule("slice", "$fb slice $table $rsp", rspfile="$rsp", rspfile_content="$pairs", restat="1",
            description="winabi slices")
    py_deps = [WA, N / "sim/mklink.py"]
    facts = [gen / "sim_facts.h", gen / "sim_courses.h", gen / "app_modes.g.h"]
    empty = out / "empty.sig"
    write_if_changed(empty, "")
    units = []            # (kind, src, sigpath, wll, obj, wirflags, game)
    sigs_app, sigs_tree, sigs_ppc, sigs_sim = [], [], [], []

    def sig(src, s, flags):
        nj.build(s, "sig", src, implicit=[clang, WA], order=facts, flags=flags)

    # 1. the signatures (wincc-lib.sh: Linux's flags)
    tree_lin = f"{S} {c['TREE_FLAGS']} -I {tree}/include -I {ppc}/.. -I {ppc} -I {sim} -I {gen}"
    tree_win = f"{WIN_TREE_T} {tree_lin}"
    lc_pairs = []   # (lc_copies: the tracked units, each built plain and tracked)

    def game_unit(kind, name, src, s, wll, o, flags):
        if f"{kind}/{name}" not in LC_TRACKED:
            units.append((kind, src, s, wll, o, flags, "1"))
            return
        units.append((kind, src, s, wll.with_name(wll.name[:-5] + ".raw.w.ll"), lc_raw(o, False), flags, "1"))
        units.append((kind, src, s, wll.with_name(wll.name[:-5] + ".lct.w.ll"), lc_raw(o, True),
                      flags + LC_SECOND, "1"))
        lc_pairs.append((lc_raw(o, False), lc_raw(o, True), o))

    for u in tree_units(tree):
        s = out / "sig/tree" / (u[:-2] + ".sig")
        sig(tree / "src" / u, s, tree_lin)
        sigs_tree.append(s)
        game_unit("tree", u, tree / "src" / u, s, out / "wll/tree" / (u[:-2] + ".w.ll"), out / "tree" / (u[:-2] + ".o"),
                  tree_win)
    for f in c["PPC_SRC"]:
        s = out / "sig/ppc" / (f[:-2] + ".sig")
        sig(ppc / f, s, f"{S} -ffreestanding -nostdlibinc -I {ppc} -I {sim}")
        sigs_ppc.append(s)
        game_unit("ppc", f, ppc / f, s, out / "wll/ppc" / (f[:-2] + ".w.ll"), out / "ppc" / (f[:-2] + ".o"),
                  f"{WIN_TREE_T} {S} -ffreestanding -nostdlibinc -Wall -Wextra -Wno-unused-function -I {ppc} -I {sim}")
    for f in c["SIM_SRC"] + ["sim_os_posix.c"]:
        s = out / "sig/sim" / (f[:-2] + ".sig")
        sig(sim / f, s, f"{S} -I {sim} -I {gen} -I {ppc}")
        sigs_sim.append(s)
    for f in c["SIM_SRC"] + ["sim_os_win.c"]:
        s = out / "sig/sim" / (f[:-2] + ".sig")
        units.append(("sim", sim / f, s if f != "sim_os_win.c" else empty, out / "wll/sim" / (f[:-2] + ".w.ll"),
                      out / "sim" / (f[:-2] + ".o"),
                      f"{S} {WIN_T} {WIN_INC} -Wall -Wextra -I {sim} -I {gen} -I {ppc}", ""))
    APPINC = (f"-I {N}/app -I {sim} -I {ppc} -I {gen} -I {N}/gfx -I {RC}/include -I {N}/audio/include "
              f"-I {N}/menu -I {SDL3_DIR}/include -I {N}/disc")
    for p in sorted((N / "app").glob("app_*.c")):
        s = out / "sig/app" / (p.stem + ".sig")
        sig(p, s, f"{S} {APPINC}")
        sigs_app.append(s)
    for p in sorted((N / "gfx").glob("gfx*.c")):
        s = out / "sig/app" / ("gfx_" + p.stem + ".sig")
        sig(p, s, f"{S} {APPINC}")
        sigs_app.append(s)
    for p in sorted((N / "menu").glob("menu*.c")):
        s = out / "sig/app" / ("menu_" + p.stem + ".sig")
        sig(p, s, f"{S} {APPINC} -I {RC}/include")
        sigs_app.append(s)
    for p in sorted((N / "audio/src").glob("*.c")):
        s = out / "sig/app" / ("nax_" + p.stem + ".sig")
        sig(p, s, f"{S} -I {N}/audio/include")
        sigs_app.append(s)
    # 2. the table, in wincc-lib.sh's order: the program's SDK layer, the tree, stage 1, sim/, the stand-ins last
    sigs_app.sort(key=lambda p: str(p))
    sigs_tree.sort(key=lambda p: str(p))
    sigs_ppc.sort(key=lambda p: str(p))
    sigs_sim.sort(key=lambda p: str(p))
    gsdk, ssdk = out / "sig/app/gfx_gfx_sdk.sig", out / "sig/sim/sim_sdk.sig"
    order = [s for s in sigs_app if s != gsdk] + sigs_tree + sigs_ppc + [s for s in sigs_sim if s != ssdk] + [gsdk, ssdk]
    table = out / "winabi-table.tsv"
    nj.build(table, "table", order, implicit=[WA, HERE / "fastbuild.py"])
    # the program's units (build-win.sh), the same steps
    W = c["WIN_COMMON"]
    INC = f"-I {N}/app -I {sim} -I {ppc} -I {gen} -I {N}/audio/include -I {N}/menu -I {SDL3_DIR}/include -I {N}/disc"
    sd = out / "sig/app"
    ob, last = out / "obj", out / "last"
    app_objs = []
    for f in c["APP_SRC"]:
        o = ob / (f[:-2] + ".o")
        units.append(("app", N / "app" / f, sd / (f[:-2] + ".sig"), out / "wll/app" / (f[:-2] + ".w.ll"), o,
                      f"{WIN_T} {WIN_INC} {W} -Wall -Wextra -Wno-unused-parameter {INC} -I {N}/gfx"
                      + (" -DAPP_MTX_AB" if LC_AB and f == "app_step.c" else ""), ""))
        app_objs.append(o)
    for f in c["GFX_SRC"]:
        o = (last if f == "gfx_sdk.c" else ob) / ("gfx_" + f[:-2] + ".o")
        units.append(("app", N / "gfx" / f, sd / ("gfx_" + f[:-2] + ".sig"), out / "wll/app" / ("gfx_" + f[:-2] + ".w.ll"), o,
                      f"{WIN_T} {WIN_INC} {W} -Wall -Wextra {INC} -I {N}/gfx -I {RC}/include", ""))
        app_objs.append(o)
    for f in c["NAX_SRC"]:
        o = ob / ("nax_" + f[:-2] + ".o")
        units.append(("app", N / "audio/src" / f, sd / ("nax_" + f[:-2] + ".sig"), out / "wll/app" / ("nax_" + f[:-2] + ".w.ll"),
                      o, f"{WIN_T} {WIN_INC} {W} -Wall -Wextra -I {N}/audio/include", ""))
        app_objs.append(o)
    for f in c["MENU_SRC"]:
        o = ob / ("menu_" + f[:-2] + ".o")
        units.append(("app", N / "menu" / f, sd / ("menu_" + f[:-2] + ".sig"), out / "wll/app" / ("menu_" + f[:-2] + ".w.ll"),
                      o, f"{WIN_T} {WIN_INC} {W} -Wall -Wextra {INC} -I {N}/gfx -I {RC}/include", ""))
        app_objs.append(o)
    # the recomp's core and liblzma (build-win.sh: Dolphin's Externals/liblzma, its LZMA_SRCS)
    LZ = os.environ.get("LZMA_DIR", str(Path.home() / "linux-build/v061/work/ModernGekko/vendor/dolphin/Externals/liblzma"))
    # clang's own intrinsics headers ahead of MSVC's (build-win.sh: the MSVC STL's AVX2 paths)
    res = subprocess.run([clang, "-print-resource-dir"], capture_output=True, text=True, check=True).stdout.strip()
    wcxx = f"{WIN_T} -isystem {res}/include {WIN_INC} {c['CORE_CXX'].replace(' -fno-pic', '')} -gcodeview {c['CORE_WIN_DEFS']}"
    core_objs, o = core_units(nj, out, c, wcxx, [clang], facts, f" -I {LZ}/api",
                              fz=f"{WIN_T} -isystem {res}/include {WIN_INC} {c['FZMODE_CXX'].replace(' -fno-pic', '')} "
                                 f"-gcodeview {c['CORE_WIN_DEFS']}")
    app_objs.append(o)
    lz_srcs = [x.strip() for x in re.search(r"^set\(LZMA_SRCS(.*?)^\)", Path(LZ, "CMakeLists.txt").read_text(), re.M | re.S)
               .group(1).split() if x.strip().endswith(".c")]
    lz_inc = " ".join(f"-I {LZ}/{d}" for d in ("", "api", "check", "common", "delta", "lz", "lzma", "rangecoder", "simple", "tuklib"))
    nj.rule("wlz", "$L/clang $flags $pfx -MMD -MF $out.d -c $in -o $out", deps="gcc", depfile="$out.d",
            description="cc $out", cache={})
    for f in lz_srcs:
        lo = out / "lzma" / (f.replace("/", "_")[:-2] + ".o")
        nj.build(lo, "wlz", Path(LZ, f), implicit=[clang], flags=f"{WIN_T} {WIN_INC} -O2 -w -DHAVE_CONFIG_H -DLZMA_API_STATIC {lz_inc}")
        core_objs.append(lo)
    core_objs += zstd_units(nj, out, f"{WIN_T} -isystem {res}/include {WIN_INC}", [clang])   # (clang's intrinsics first)
    net_objs, probe, net_check = net_units(nj, out, True, f"{WIN_T} -isystem {res}/include {WIN_INC}",
                                f"{WIN_T} -isystem {res}/include {WIN_INC} -O2 -g -gcodeview -DNOMINMAX "
                                "-DWIN32_LEAN_AND_MEAN -D_CRT_SECURE_NO_WARNINGS", [clang])
    core_objs += net_objs
    # (plain Windows objects, outside winabi's rewrite, as the lobby link's: they call none of the program's functions)
    emb_objs, emb_check = embree_units(nj, out, f"{WIN_T} -isystem {res}/include {WIN_INC} -DNOMINMAX -DWIN32_LEAN_AND_MEAN "
                                       f"{EMBREE_STD_WIN}", [clang])
    core_objs += emb_objs
    core_objs += disc_units(nj, out, c, f"{WIN_T} {WIN_INC} {c['WIN_COMMON']}", wcxx, [clang], False)
    # the entry unit (app/build.sh ENTRY_SRC: the process's entry point, the processor check before the C library
    # starts): any x86-64, a host unit (no winabi rewrite: Windows' convention for every caller)
    nj.rule("wentry", "$L/clang $flags $pfx $cvobj -MMD -MF $out.d -c $in -o $out", deps="gcc", depfile="$out.d",
            description="cc $out", objname=True, cache={})
    for f in c["ENTRY_SRC"]:
        eo = out / "core" / (f[:-2] + ".o")
        nj.build(eo, "wentry", N / "app" / f, implicit=[clang, gen / "app_build.g.h"],
                 flags=f"{WIN_T.replace('-march=x86-64-v3', '')} {WIN_INC} {W} {c['ENTRY_FLAGS']} -Wall -Wextra {INC}")
        core_objs.append(eo)
    core_objs.append(mods_units(nj, out, f"{WIN_T} -isystem {res}/include {WIN_INC} {c['MODS_CXX'].replace(' -fno-pic', '')} "
                                f"-gcodeview {c['CORE_WIN_DEFS']} -I {LZ}/api", [clang], "$L/llvm-lib /nologo /out:$out $in"))
    # the tuning panel (C++): a plain Windows object outside winabi's rewrite (it calls none of the program's
    # functions; the program calls its two through SIM_HOSTCALL pointers), as build-win.sh makes it
    nj.rule("wcxx", relcc("clang", " $cvobj"), deps="gcc", depfile="$out.d", description="c++ $out", rel=True,
            objname=True, cache={})
    for f in c["MENU_CXX"]:
        o = ob / ("menu_" + f[:-4] + ".o")
        nj.build(o, "wcxx", N / "menu" / f, implicit=[clang],
                 flags=f"{WIN_T} {WIN_INC} {c['CXXFLAGS']} -gcodeview -I {N}/menu -I {sim} -I {IMGUI_DIR}")
        app_objs.append(o)
    app_objs.append(cursor_data(nj, out, f"{WIN_T} {WIN_INC} {W}", clang))
    app_objs.append(art_data(nj, out, f"{WIN_T} {WIN_INC} {W}", clang))
    o = last / "sim_sdk_app.o"
    units.append(("app", sim / "sim_sdk.c", ssdk, out / "wll/app/sim_sdk_app.w.ll", o,
                  f"{WIN_TREE_T} {W} -ffreestanding -nostdlibinc -w {INC}", ""))
    app_objs.append(o)
    pairs = []
    lib_objs, own = [], []
    for kind, src, s, wll, o, flags, game in units:
        names, sl = wll.with_suffix(".names"), out / "slice" / wll.relative_to(out / "wll")
        sl = sl.with_name(sl.name[:-len(".w.ll")] + ".slice")
        own_unit = kind != "tree"
        nj.build(wll, "wir_own" if own_unit else "wir", src, implicit=[clang], order=facts, implicit_outs=[names],
                 flags=flags, names=esc(names))
        pairs.append((names, sl))
        nj.build(o, "wobj_own" if own_unit else "wobj", [wll, s, sl], implicit=[clang] + py_deps, flags=flags, game=game,
                 wll=esc(wll), sig=esc(s), slice=esc(sl))
        if kind in ("tree", "ppc", "sim") and not o.name.endswith(".raw.o"):
            lib_objs.append(o)
        if kind == "sim":
            own.append(o)
    lib_objs += [p[2] for p in lc_pairs]
    lib_objs += lc_copies(nj, out, lc_pairs, "win", "--target=x86_64-pc-windows-msvc", clang)
    nj.build([p[1] for p in pairs], "slice", [table] + [p[0] for p in pairs], implicit=[HERE / "fastbuild.py"],
             table=esc(table), rsp=esc(out / "slice.rsp"), pairs=" ".join(f"{esc(a)} {esc(b)}" for a, b in pairs))
    host_data = lib_tail(nj, out, tree, lib_objs, own, L)
    # the program: mkapp.py over the program's objects (obj/*.o then last/*.o, as build-win.sh lists them)
    app_list = sorted((p for p in app_objs if p.parent == ob), key=lambda p: p.name) + \
        sorted((p for p in app_objs if p.parent == last), key=lambda p: p.name)
    mkapp(nj, out, tree, app_list, L, DECOMP, SPLIT)
    ad = out / "app"
    stubs, fntab, data = ob / "app_stubs.o", ob / "app_fntab.o", ob / "app_data.o"
    # the loud stubs: a game unit (made after the link lists: its slice is its own edge)
    nj.build(out / "wll/app_stubs.w.ll", "wir_own", ad / "app_stubs.c", implicit=[clang], flags=f"{WIN_TREE_T} {W} -w {INC}",
             implicit_outs=[out / "wll/app_stubs.names"], names=esc(out / "wll/app_stubs.names"))
    sstub = out / "slice/app_stubs.slice"
    nj.build(sstub, "slice", [table, out / "wll/app_stubs.names"], implicit=[HERE / "fastbuild.py"], table=esc(table),
             rsp=esc(out / "slice-stubs.rsp"), pairs=f"{esc(out / 'wll/app_stubs.names')} {esc(sstub)}")
    nj.build(stubs, "wobj_own", [out / "wll/app_stubs.w.ll", empty, sstub], implicit=[clang] + py_deps,
             flags=f"{WIN_TREE_T} {W} -w {INC}", game="1", wll=esc(out / "wll/app_stubs.w.ll"), sig=esc(empty),
             slice=esc(sstub))
    nj.rule("wcc", "$L/clang $flags $pfx $cvobj -c $in -o $out", description="cc $out", objname=True)
    nj.build(fntab, "wcc", ad / "app_fntab.c", implicit=[clang], flags=f"{WIN_TREE_T} {W} -w {INC} -I {tree}/include")
    nj.build(data, "wcc", ad / "app_data.s", implicit=[clang], flags=WIN_TREE_T)
    first = sorted([p for p in app_list if p.parent == ob] + [stubs, fntab, data], key=lambda p: p.name)
    lasts = [p for p in app_list if p.parent == last]
    wraps = " ".join(f"-wrap:{w}" for w in c["WRAPS"])
    exe = out / "piconet-native.exe"
    # (/pdbaltpath:%_PDB%: the program names its pdb by the file's name alone, not the build folder's path, which holds
    # the building user's name; a debugger finds the pdb by that name and its GUID in the symbol folder it is given)
    nj.rule("wlink", "grep -v -e '/sim/sim_sdk.o$$' $objs > $exe.rsp && $L/lld-link /nologo /out:$exe /subsystem:windows "
            "/entry:app_cpu_entry "
            "/machine:x64 /base:0x400000 /dynamicbase:no /debug /pdb:$pdb /pdbaltpath:%_PDB% /force:multiple /opt:ref $first $coreobjs @$exe.rsp $lasts "
            f"{wraps} {WIN_LIBPATH} msvcrt.lib msvcprt.lib ucrt.lib vcruntime.lib oldnames.lib legacy_stdio_definitions.lib kernel32.lib "
            "user32.lib shell32.lib gdi32.lib ws2_32.lib dbghelp.lib " + NET_WIN_LIBS + " " + VELOPACK_WIN_LINK + " /nodefaultlib:libcmt.lib /manifest:embed /manifestinput:$manifest $res > $exe.link.txt 2>&1 || { grep -v 'duplicate symbol\\|>>> defined' "
            "$exe.link.txt | head -40; exit 1; }", description="link $exe")
    # the program's own manifest (app/piconet-native.manifest: the recomp's per-monitor v2 DPI awareness from the start,
    # app/README.md "The pointer's look"; UTF-8 as the system's code page for the program's narrow text)
    manifest = N / "app/piconet-native.manifest"
    # the program's icon (app/piconet-native.rc: app/piconet.ico, the launcher's, as icon group 1): a .res the link takes
    res = out / "piconet-native.res"
    nj.rule("wrc", "$L/llvm-rc /no-preprocess /fo $out $in", description="rc $out")
    nj.build(res, "wrc", N / "app/piconet-native.rc", implicit=[N / "app/piconet.ico", f"{L}/llvm-rc"])
    nj.build([exe, out / "piconet-native.pdb"], "wlink", first + lasts + core_objs,
             implicit=[ad / "objs.txt", f"{L}/lld-link", manifest, net_check, emb_check, host_data, res, VELOPACK_IMPLIB] + lib_objs,
             manifest=esc(manifest),
             res=esc(res),
             objs=esc(ad / "objs.txt"), coreobjs=" ".join(esc(p) for p in core_objs), exe=esc(exe), pdb=esc(out / "piconet-native.pdb"),
             first=" ".join(esc(p) for p in first), lasts=" ".join(esc(p) for p in lasts))
    # the lobby link without the game (net/tests/lobby_probe.cpp), as on Linux
    probe_exe = out / "lobby_probe.exe"
    nj.rule("wprobelink", f"$L/lld-link /nologo /out:$out /subsystem:console /machine:x64 $in {WIN_LIBPATH} msvcrt.lib "
            "msvcprt.lib ucrt.lib vcruntime.lib oldnames.lib kernel32.lib ws2_32.lib " + NET_WIN_LIBS + " " + VELOPACK_WIN_LINK +
            " /nodefaultlib:libcmt.lib > $out.link.txt 2>&1 || { head -40 $out.link.txt; exit 1; }", description="link $out")
    fzm_objs = [p for p in core_objs if p.name.startswith("fzmode_")]   # (host_mode_file.cpp's compiler, as on Linux)
    nj.build(probe_exe, "wprobelink", probe + net_objs + fzm_objs, implicit=[f"{L}/lld-link", VELOPACK_IMPLIB])
    nj.lines.append(f"default {esc(exe)} {esc(probe_exe)}")
    return nj.text()


# ---- the generator step ------------------------------------------------------------------------------------------

def combined_sites() -> str:
    """The site table app/gen_tree.sh and sim/gen_tree.sh give the generator, byte for byte: stage 0's rows, then
    gfx-sites.tsv's rows stage 0's table does not carry, app-sites.tsv's, then every rule-sites*.tsv."""
    def rows(text):
        return [l for l in text.split("\n") if l.strip() and not l.startswith(("#", "decomp commit"))]

    def grep_v(text, *pats):
        lines = text.split("\n")
        if lines and lines[-1] == "":
            lines.pop()
        return "".join(l + "\n" for l in lines if not l.startswith(pats))

    base = (N / "portable/site-overrides.tsv").read_text()
    have = {(r.split("\t")[1], r.split("\t")[3].strip()) for r in rows(base)}
    gfx = [r for r in rows((N / "gfx/gfx-sites.tsv").read_text()) if (r.split("\t")[1], r.split("\t")[3].strip()) not in have]
    out = base + "\n" + "".join(r + "\n" for r in gfx) + grep_v((N / "app/app-sites.tsv").read_text(), "decomp commit", "#")
    out += "\n" + "".join(grep_v(p.read_text(), "decomp commit") for p in sorted((N / "sim").glob("rule-sites*.tsv")))
    if True:   # the modules' own rows (native/gp-spike; the original game's modules in the default tree since
        # native/origgame): a row for a unit of a module not taken in is left out (src/rel/<module>/...; main.rel's
        # rows always). Taken: simset.py's MODULE_CLOSURES and NATIVE_MODULES's
        sys.path.insert(0, str(N / "portable"))
        import simset
        taken = set(simset.MODULE_CLOSURES) | set(m for m in os.environ.get("NATIVE_MODULES", "").split(",") if m)
        mod_rows = grep_v((N / "portable/site-overrides-modules.tsv").read_text(), "decomp commit", "#")
        out += "".join(l for l in mod_rows.splitlines(keepends=True)
                       if not (lambda m: m and m.group(1) not in taken and m.group(1) != "main_rel")(
                           re.match(r"[^\t]*\tsrc/rel/([a-z_]+)/", l)))
    return out


def cmd_gen(gen_dir):
    """The generated tree in GEN/tree, regenerated only when an input of it changed (GEN/stamp): the generator's
    files, the site tables, stage 1's matrix header, the decomp's commit and state, the split's commit, the clang.
    The generator writes only the files whose text changed (portable.py's Tree.write)."""
    import hashlib
    import subprocess
    import time
    t0 = time.monotonic()
    g = Path(gen_dir)
    g.mkdir(parents=True, exist_ok=True)
    decomp = os.environ.get("DECOMP", os.path.expanduser("~/build/fzgx-native-src-d81aab3f0"))
    split = os.environ.get("SPLIT", os.path.expanduser("~/build/fzgx-native-split-d81aab3f0"))
    clang = os.environ.get("LLVM_BIN", str(Path.home() / "linux-build/tools/LLVM-20.1.8-Linux-X64/bin")) + "/clang"
    sites_text = combined_sites()
    write_if_changed(g / "site-overrides.tsv", sites_text)
    h = hashlib.sha256()
    files = sorted(list((N / "portable").glob("*.py")) + list((N / "portable").glob("*.tsv"))) + \
        [N / "ppc/ppc_mtx.h", N / "app/gen_tree.sh", N / "sim/gen_tree.sh"]
    for p in files:
        h.update(str(p.relative_to(N)).encode() + b"\0" + p.read_bytes() + b"\0")
    h.update(sites_text.encode())
    git = lambda *a: subprocess.run(["git", "-C", decomp] + list(a), capture_output=True, text=True).stdout
    h.update(git("rev-parse", "HEAD").encode())
    h.update(git("status", "--porcelain", "--untracked-files=no", "--", "src", "include", "config").encode())
    sc = Path(split) / "DECOMP_COMMIT"
    h.update(sc.read_bytes() if sc.exists() else b"")
    st = os.stat(clang)
    h.update(f"{clang} {st.st_size} {st.st_mtime_ns}".encode())
    tree = g / "tree"
    env = dict(os.environ, PORTABLE_SITES=str(g / "site-overrides.tsv"), PORTABLE_PPC_MTX=str(N / "ppc/ppc_mtx.h"))
    # the shared build cache (README.md "The shared build cache"; BUILD_SHARED_CACHE=0: this folder's own caches
    # only): the AST pass's results, the memo's units and whole trees, by their inputs' content
    shared = shared_cache()
    cache = os.environ.get("PORTABLE_CACHE") or (str(shared / "gen/astcache") if shared else str(g / "astcache"))
    if shared:
        env["PORTABLE_MEMO_SHARED"] = str(shared / "gen/memo")
    cmd = ["python3", str(N / "portable/portable.py"), "generate", "--decomp", decomp, "--split", split, "--out",
           str(tree), "--clang", clang, "--presentation", "--cache", cache, "--memo", str(g / "memo.pickle")]
    # NATIVE_MODULES=winning,interview: more of the game's modules in the tree (portable.py --modules; the Grand Prix
    # spike, native/gp-spike, work in progress). Unset: the tree as before.
    extra = [m for m in os.environ.get("NATIVE_MODULES", "").split(",") if m]
    if extra:
        cmd += ["--modules", ",".join(extra)]
    # the tree's key in the shared cache: the stamp's inputs without this worktree's folders (the generator's files
    # by their names under port/native, the decomp's, the split's and the clang's own paths are the same for all)
    tk = hashlib.sha256(b"fastbuild-tree-v1\0" + h.digest())
    tk.update(" ".join(cmd[3:7] + cmd[9:12]).encode())
    if extra:
        tk.update((" --modules " + ",".join(extra)).encode())
    tkey = tk.hexdigest()
    h.update(" ".join(cmd).encode())
    stamp = h.hexdigest()
    if (g / "stamp").exists() and (g / "stamp").read_text().strip() == stamp and (tree / "PIN.json").exists():
        print(f"generator: inputs unchanged ({time.monotonic() - t0:.2f} s)")
        return 0
    (g / "stamp").unlink(missing_ok=True)
    bc = ["python3", "-I", str(HERE / "buildcache.py")]
    if shared and subprocess.run(bc + ["tree-get", tkey, str(tree)], stdout=subprocess.DEVNULL).returncode == 0:
        (g / "stamp").write_text(stamp + "\n")
        print(f"generator: tree {tkey[:12]} from the shared cache ({shared}): {time.monotonic() - t0:.1f} s")
        return 0
    with open(g / "gen.txt", "w") as log:
        r = subprocess.run(cmd, env=env, stdout=log, stderr=subprocess.STDOUT)
    text = (g / "gen.txt").read_text()
    if r.returncode != 0:
        print(text[-3000:])
        print(f"generator: failed (log {g / 'gen.txt'})")
        return 1
    (g / "stamp").write_text(stamp + "\n")
    if shared:
        subprocess.run(bc + ["tree-put", tkey, str(tree)])
    last = [l for l in text.splitlines() if l.startswith(("portable: ", "astpass cache"))]
    print("\n".join("generator: " + l for l in last) + f"\ngenerator: {time.monotonic() - t0:.1f} s")
    return 0


def shared_cache():
    """The shared build cache's folder (BUILDCACHE_DIR, default ~/projects/build-cache), or None with
    BUILD_SHARED_CACHE=0"""
    if os.environ.get("BUILD_SHARED_CACHE", "1") == "0":
        return None
    return Path(os.environ.get("BUILDCACHE_DIR") or Path.home() / "projects/build-cache")


# ---- the build-time tools ---------------------------------------------------------------------------------------

def rsp(path):
    return Path(path).read_text().split()


def cmd_objlist(out, rspf):
    out = Path(out)
    objs = rsp(rspf)
    good = sorted(o for o in objs if os.path.getsize(o) > 0)
    tree = str(out / "tree") + "/"
    failed = []
    for o in sorted(objs):
        if o.startswith(tree) and os.path.getsize(o) == 0 and not o.endswith(".lct.o"):   # (a copy: lc_copies)
            err = Path(o + ".err")
            first = ""
            if err.exists():
                first = next((ln for ln in err.read_text(errors="replace").splitlines() if "error:" in ln), "")[:300]
            failed.append(f"{o[len(tree):-2]}.c\t{first}\n")
    own = set((out / "own.list").read_text().split())
    write_if_changed(out / "objs.txt", "".join(o + "\n" for o in good))
    write_if_changed(out / "own.txt", "".join(o + "\n" for o in good if o in own))
    write_if_changed(out / "tree-failed.tsv", "".join(failed))


def cmd_lcnames(target, L, d, rspf):
    """lc_copies' names: the functions the tracked units define (names.txt) and the two copies' renaming maps
    (plain.map, lct.map), each written only when its text changes. RSP: each unit's plain then tracked object. Fails
    when a unit's two copies define different functions, when a tracked copy defines writable data (a second copy of
    the plain one's: ppc_mtx.c's tables are the plain build's only; read-only constants, the generator's pool tables,
    are the tracked copies' own under the lct map's names), or (ELF) when a copy takes a set
    function's address rather than calling it (the address would be a copy's, which the function table does not
    know: sim_fn_guest stops on it). COFF objects use one relocation kind for both: the Linux build checks the same
    sources."""
    items = rsp(rspf)
    names, consts, bad, elf = set(), set(), [], []

    def defs(o):
        r = subprocess.run([f"{L}/llvm-nm", "--defined-only", "--extern-only", o], capture_output=True, text=True, check=True)
        return [ln.split()[1:3] for ln in r.stdout.splitlines() if len(ln.split()) == 3]

    for plain, lct in zip(items[0::2], items[1::2]):
        sp, sl = os.path.getsize(plain), os.path.getsize(lct)
        if sp == 0 or sl == 0:
            if sp != sl:
                bad.append(f"{plain}: one copy compiled and the other did not")
            continue
        dp, dl = defs(plain), defs(lct)
        fp = {n for k, n in dp if k == "T"}
        fl = {n for k, n in dl if k == "T"}
        if fp != fl:
            bad.append(f"{lct}: the copies define other functions: {sorted(fp ^ fl)[:5]}")
        consts |= {n for k, n in dl if k == "R"}
        extra = sorted(n for k, n in dl if k not in "TR" and not n.startswith(("__real@", "__xmm@", "__ymm@", "??_C@")))
        if extra:
            bad.append(f"{lct}: the tracked copy defines {extra[:5]} (guard its definition with !SIM_LC_TRACKED)")
        names |= fp
        if target == "linux":
            elf += [plain, lct]
    for o in elf:
        r = subprocess.run([f"{L}/llvm-objdump", "-r", o], capture_output=True, text=True, check=True)
        for ln in r.stdout.splitlines():
            f = ln.split()
            if len(f) == 3 and f[1] != "R_X86_64_PLT32" and re.sub(r"[-+]0x[0-9a-f]+$", "", f[2]) in names:
                bad.append(f"{o}: {f[1]} {f[2]}: a set function's address taken, not called")
    if bad:
        raise SystemExit("fastbuild lcnames: the tracked units' two copies (sim/lc-tracked.tsv):\n  " + "\n  ".join(bad[:20]))
    d = Path(d)
    write_if_changed(d / "names.txt", "".join(n + "\n" for n in sorted(names)))
    for kind, sfx in LC_MAP_SUFFIX.items():
        write_if_changed(d / f"{kind}.map", "".join(f"{n} {n}{sfx}\n" for n in sorted(names | (consts if kind == "lct" else set()))))


def cmd_lcthunks(target, names, out, side="sim_lc_from"):
    """lc_copies' thunks: fn_X jumps to fn_X__lct while the running thread is in a batch (SIDE: sim_lc_from, or a
    measuring build's sim_ab_side, FASTBUILD_LC_AB; `__thread`, not
    NULL), else to fn_X__plain. Two jumps and no frame: every argument register, the stack and the return address are
    left as the caller set them (r10 and r11 are scratch in both conventions and carry no argument)."""
    lines = ["# Generated by port/native/tools/fastbuild.py lcthunks (lc_copies): the tracked units' thunks.", "\t.text"]
    for n in Path(names).read_text().split():
        if target == "linux":
            lines += [f"\t.globl {n}", f"\t.type {n},@function", "\t.p2align 4", f"{n}:",
                      f"\tmovq {side}@GOTTPOFF(%rip), %r11", "\tcmpq $0, %fs:(%r11)",
                      f"\tjne {n}__lct", f"\tjmp {n}__plain", f"\t.size {n}, .-{n}"]
        else:
            lines += [f"\t.def {n}", "\t.scl 2", "\t.type 32", "\t.endef", f"\t.globl {n}", "\t.p2align 4", f"{n}:",
                      "\tmovl _tls_index(%rip), %r11d", "\tmovq %gs:88, %r10", "\tmovq (%r10,%r11,8), %r10",
                      f"\tcmpq $0, {side}@SECREL32(%r10)", f"\tjne {n}__lct", f"\tjmp {n}__plain"]
    if target == "linux":
        lines.append('\t.section .note.GNU-stack,"",@progbits')
    Path(out).write_text("\n".join(lines) + "\n")


def cmd_table(out, rspf):
    sys.path.insert(0, str(HERE))
    import winabi
    tmp = out + ".tmp"
    winabi.cmd_table(tmp, rsp(rspf))
    if Path(out).exists() and Path(out).read_bytes() == Path(tmp).read_bytes():
        os.unlink(tmp)
    else:
        os.replace(tmp, out)


def cmd_slice(table, rspf):
    rows = {}
    for line in Path(table).read_text().splitlines(keepends=True):
        rows[line.split("\t", 1)[0]] = line
    items = rsp(rspf)
    for names, sl in zip(items[0::2], items[1::2]):
        want = [n[1:] for n in Path(names).read_text().split()]
        text = "".join(rows[n] for n in sorted(set(want)) if n in rows)
        p = Path(sl)
        if p.exists() and p.read_text() == text:
            continue
        p.parent.mkdir(parents=True, exist_ok=True)
        tmp = p.with_name(p.name + ".tmp")
        tmp.write_text(text)
        os.replace(tmp, p)


def cmd_mvif(tmpdir, dest):
    for p in sorted(Path(tmpdir).iterdir()):
        d = Path(dest) / p.name
        if d.exists() and d.read_bytes() == p.read_bytes():
            p.unlink()
        else:
            os.replace(p, d)
    Path(tmpdir).rmdir()


def cmd_absdeps(depfile, base):
    """a depfile's relative paths (a `rel` rule's: the source and the headers beside it) made whole against `base`"""
    p = Path(depfile)
    text = p.read_text()
    out = []
    for i, ln in enumerate(text.split("\n")):
        words = re.split(r"(?<!\\)( +)", ln)
        for k, w in enumerate(words):
            if w and not w.isspace() and w != "\\" and not w.startswith("/") and not (i == 0 and k == 0):
                words[k] = base.rstrip("/") + "/" + w
        out.append("".join(words))
    new = "\n".join(out)
    if new != text:
        tmp = p.with_name(p.name + ".tmp")
        tmp.write_text(new)
        os.replace(tmp, p)


def json_env() -> str:
    import json
    return json.dumps({k: os.environ.get(k) for k in ("LLVM_BIN", "SDL_INC", "SDL3_DIR", "IMGUI_DIR", "DECOMP", "SPLIT",
                                                      "WIN_T", "WIN_TREE_T", "WIN_INC", "WIN_LIBPATH", "WINABI_FLOAT_FIX",
                                                      "PROTOCOL_GENERATED", "HOME", "NET_CURL", "NET_MBEDTLS",
                                                      "MBEDTLS_DIR", "BUILD_SHARED_CACHE", "BUILDCACHE_DIR",
                                                      "FASTBUILD_SIM_DEFS", "FASTBUILD_LC_AB")},
                      sort_keys=True)


def build_stamp(header: Path):
    """gen/app_build.g.h (app/app_version.h, entry_cpu.c): the commit the build is made from, written only when its text
    changes (one unit includes it): `git rev-parse HEAD` of this checkout, "+changes" when tracked files differ from it
    (a clean tree's build names its commit alone: the same text for the same commit); "unknown" outside a checkout"""
    root = PORT.parent
    git = lambda *a: subprocess.run(["git", "-C", str(root)] + list(a), capture_output=True, text=True)
    head = git("rev-parse", "HEAD")
    commit = head.stdout.strip() if head.returncode == 0 and re.fullmatch(r"[0-9a-f]{40}", head.stdout.strip()) else ""
    if commit:
        dirty = git("status", "--porcelain", "--untracked-files=no").stdout.strip() != ""
        full, short = commit + ("+changes" if dirty else ""), commit[:12] + ("+changes" if dirty else "")
    else:
        full = short = "unknown"
    write_if_changed(header, "/* the build's commit (tools/fastbuild.py build_stamp; app/app_version.h) */\n"
                             f'#define APP_BUILD_COMMIT "{full}"\n#define APP_BUILD_SHORT "{short}"\n')


def main():
    cmd = sys.argv[1]
    if cmd == "ninja":
        target, out, tree = sys.argv[2], Path(sys.argv[3]).resolve(), Path(sys.argv[4]).resolve()
        # the manifest is a function of the tree's list of units (functions.tsv names each unit), the scripts it
        # reads, the folders whose sources it lists and the environment it reads: unchanged, it is not made again
        import hashlib
        h = hashlib.sha256()
        for p in [tree / "tables/functions.tsv", HERE / "fastbuild.py", N / "sim/build.sh", N / "app/build.sh",
                  N / "sim/lc-tracked.tsv",
                  N / "app/build-win.sh", N / "net/build-net.sh"]:   # (build-net.sh: NET_SRC, the lobby's C++ units)
            h.update(p.read_bytes() + b"\0")
        for d in ("app", "gfx", "menu", "audio/src", "sim"):
            h.update(" ".join(sorted(q.name for q in (N / d).glob("*.c"))).encode() + b"\0")
        h.update(" ".join(sorted(q.name for q in (PORT / "core/src").glob("*.cpp"))).encode() + b"\0")
        h.update(" ".join(sorted(q.name for q in (N / "fzmode/src").glob("*.cpp"))).encode() + b"\0")
        h.update(" ".join(sorted(q.name for q in (N / "mods/src").glob("*.cpp"))).encode() + b"\0")
        h.update(" ".join(sorted(q.name for q in (N / "app/cursors/set").glob("*.png"))).encode() + b"\0")   # (cursor_data's inputs)
        h.update(" ".join(sorted(str(q.relative_to(N)) for q in (N / "menu/art").glob("*/*.png"))).encode() + b"\0")   # (art_data's)
        h.update(json_env().encode())
        h.update(str(PORT).encode() + b"\0")   # (the checkout: a build folder another worktree used wrote its sources' paths)
        build_stamp(out / "gen" / "app_build.g.h")
        stamp = out / "build.ninja.stamp"
        key = f"{target} {tree} {h.hexdigest()}"
        if (out / "build.ninja").exists() and stamp.exists() and stamp.read_text() == key:
            print(f"fastbuild: {out / 'build.ninja'} unchanged")
            return
        c = config()
        LC_TRACKED.update(lc_tracked())
        text = gen_win(out, tree, c) if target == "win" else gen_linux(out, tree, c, target)
        changed = write_if_changed(out / "build.ninja", text)
        stamp.write_text(key)
        print(f"fastbuild: {out / 'build.ninja'} {'written' if changed else 'unchanged'}")
    elif cmd == "gen":
        sys.exit(cmd_gen(sys.argv[2]))
    elif cmd == "objlist":
        cmd_objlist(sys.argv[2], sys.argv[3])
    elif cmd == "lcnames":
        cmd_lcnames(*sys.argv[2:6])
    elif cmd == "lcthunks":
        cmd_lcthunks(*sys.argv[2:6])
    elif cmd == "table":
        cmd_table(sys.argv[2], sys.argv[3])
    elif cmd == "slice":
        cmd_slice(sys.argv[2], sys.argv[3])
    elif cmd == "mvif":
        cmd_mvif(sys.argv[2], sys.argv[3])
    elif cmd == "absdeps":
        cmd_absdeps(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
