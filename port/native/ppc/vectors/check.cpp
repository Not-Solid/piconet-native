// check.cpp: every row of the float vectors held to gekko_fp.h, ppc_fp.c's fused single operations and fzmode's
// GameSqrt (port/core's GameSqrt: port/core/tests/test_mode.cpp, the same gamesqrt.tsv). Built and run by check.sh.
//   check FOLDER...   each folder's files by their names (vectors/README.md); prints rows checked and rows different
//                     per file; exit 1 when a row differs, or when the first folder lacks a file (later folders: the
//                     full sets, a file that is not there is said and skipped).
// The sim's rows run in the sim's float mode (ppc_fpenv_enter), the mode interpreter's in the host's IEEE default.
// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../gekko_fp.h"
#include "../../fzmode/src/operators.h"

extern "C" {
float ppc_fmadds_slow(float a, float b, float c);
float ppc_fmadds_d(double a, double c, double b);
float ppc_fmsubs_d(double a, double c, double b);
void ppc_fpenv_enter(void);
void ppc_fpenv_leave(void);
}

namespace {

// a row's hex columns, then its kind (fmadds_d.tsv's last word: tie-, tie0, tie+, near, rnd, spec) as a code
struct Row : std::vector<uint64_t> {
    bool negated_sub = false;  // fmadds_d.tsv's tie and near rows: see FmaddsD
};
uint64_t dbits(double d) { uint64_t b; std::memcpy(&b, &d, 8); return b; }
double dval(uint64_t b) { double d; std::memcpy(&d, &b, 8); return d; }
uint32_t fbits(float f) { uint32_t b; std::memcpy(&b, &f, 4); return b; }
float fval(uint64_t b) { float f; uint32_t w = uint32_t(b); std::memcpy(&f, &w, 4); return f; }

// the hex columns of every row (a trailing word such as a row's kind is left out); false: no file
bool Read(const std::string& path, size_t columns, std::vector<Row>& rows) {
    std::ifstream f(path);
    if (!f) return false;
    std::string line;
    while (std::getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream s(line);
        Row r;
        std::string w;
        while (r.size() < columns && s >> w) r.push_back(std::strtoull(w.c_str(), nullptr, 16));
        if (r.size() != columns) {
            std::fprintf(stderr, "check: %s: a row with fewer than %zu columns: %s\n", path.c_str(), columns, line.c_str());
            std::exit(2);
        }
        std::string kind;
        if (s >> kind) r.negated_sub = kind == "tie-" || kind == "tie0" || kind == "tie+" || kind == "near";
        rows.push_back(r);
    }
    return true;
}

struct File {
    const char* name;
    size_t columns;
    bool sim;                         // the sim's float mode
    int (*differs)(const Row& r);     // the number of outputs of the row that differ
};

int Rsqrte(const Row& r) { return dbits(gekko_frsqrte(dval(r[0]))) != r[1]; }
int Res(const Row& r) { return dbits(gekko_fres(dval(r[0]))) != r[1]; }
int Round25(const Row& r) { return dbits(gekko_round25(dval(r[0]))) != r[1]; }
// fmadds_d.tsv's fmsubs column: on the random and special rows it is fmsubs(a, c, b); on the tie and near rows it is
// fmsubs(a, c, -b), the same midpoint as the row's fmadds (on every such row it equals the fmadds column, while
// fmsubs(a, c, b) differs on about half). The header names only fmsubs(a, c, b); this is how the rows read.
int FmaddsD(const Row& r) {
    double b = r.negated_sub ? -dval(r[2]) : dval(r[2]);
    return (fbits(ppc_fmadds_d(dval(r[0]), dval(r[1]), dval(r[2]))) != r[3]) +
           (fbits(ppc_fmsubs_d(dval(r[0]), dval(r[1]), b)) != r[4]);
}
int FmaddsSingle(const Row& r) { return fbits(ppc_fmadds_slow(fval(r[0]), fval(r[1]), fval(r[2]))) != r[3]; }
// the mode interpreter's fused single as GameSqrt makes it: the multiplier through gekko_round25, the result narrowed
// plainly (port/core mode.cpp, fzmode operators.cpp). The rows were recorded from the old SingleFma(a, c, addend),
// which took c to 25 bits itself (on the random rows with a c that is no single the plain gekko_fma_single_d(a, c, b)
// differs); GameSqrt's c is a single, where gekko_round25 is the identity.
int SingleFmaMode(const Row& r) {
    return fbits(float(gekko_fma_single_d(dval(r[0]), gekko_round25(dval(r[1])), dval(r[2])))) != r[3];
}
int GameSqrt(const Row& r) { return fbits(fzmode::ModeMaths::GameSqrt(fval(r[0]))) != r[1]; }

const File files[] = {
    {"frsqrte_index.tsv", 2, true, Rsqrte},   {"frsqrte_special.tsv", 2, true, Rsqrte},
    {"frsqrte_random.tsv", 2, true, Rsqrte},  {"fres_index.tsv", 2, true, Res},
    {"fres_special.tsv", 2, true, Res},       {"fres_random.tsv", 2, true, Res},
    {"round25.tsv", 2, false, Round25},       {"fmadds_d.tsv", 5, true, FmaddsD},
    {"fmadds_single.tsv", 4, true, FmaddsSingle}, {"singlefma_mode.tsv", 4, false, SingleFmaMode},
    {"gamesqrt.tsv", 2, false, GameSqrt},
};

// gamesqrt.tsv's header: FNV-1a 64 over GameSqrt's outputs for every single in input order, the outputs as 32-bit
// words XORed in: h = (h ^ word) * prime a word. Expected 24ed83a7e5cf3c28 (the header's value).
uint64_t GameSqrtHash() {
    uint64_t h = 0xCBF29CE484222325ull;
    for (uint64_t i = 0; i <= 0xFFFFFFFFull; ++i) h = (h ^ fbits(fzmode::ModeMaths::GameSqrt(fval(i)))) * 0x100000001B3ull;
    return h;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: check [--hash] FOLDER...\n");
        return 2;
    }
    int bad = 0, first = 1;
    bool hash = false;
    for (int a = 1; a < argc; ++a) {
        std::string dir = argv[a];
        if (dir == "--hash") { hash = true; continue; }
        for (const File& f : files) {
            std::vector<Row> rows;
            if (!Read(dir + "/" + f.name, f.columns, rows)) {
                std::printf("%-60s missing\n", (dir + "/" + f.name).c_str());
                if (first) bad = 1;
                continue;
            }
            if (f.sim) ppc_fpenv_enter();
            long long differ = 0, outputs = 0;
            for (const Row& r : rows) {
                int d = f.differs(r);
                if (d && differ < 5) {
                    std::printf("  different:");
                    for (uint64_t v : r) std::printf(" %016" PRIx64, v);
                    std::printf("\n");
                }
                differ += d != 0;
                outputs += d;
            }
            if (f.sim) ppc_fpenv_leave();
            std::printf("%-60s rows %8zu  different %lld\n", (dir + "/" + f.name).c_str(), rows.size(), differ);
            if (differ) bad = 1;
        }
        first = 0;
    }
    if (hash) {
        uint64_t h = GameSqrtHash();
        std::printf("GameSqrt over all 2^32 singles: FNV-1a 64 %016" PRIx64 " (expected 24ed83a7e5cf3c28)\n", h);
        if (h != 0x24ED83A7E5CF3C28ull) bad = 1;
    }
    std::printf(bad ? "check: DIFFERENT\n" : "check: every row the same\n");
    return bad;
}
