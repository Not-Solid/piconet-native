/* fncheck: one function of the race step, the recompiled game's body run on the memory the native step had when it
 * called the same function, for finding which function a native difference starts in.
 *
 *   fncheck BEFORE OUT ENTRY SP R3 [R4 ... R10]
 *
 * BEFORE.ram and BEFORE.l1 are main memory and the locked cache just before the native call (a debug copy of the
 * tree writes them: tools/README.md, "Finding the function"). ENTRY is the function's guest address (hex), SP the
 * guest stack pointer to give it (hex, an unused place: its frame is written below it), R3.. its integer arguments
 * (hex). The recompiled body (the kept Linux module build's chunk objects, as port/native/ppc/test links them)
 * runs from BEFORE; main memory after it goes to OUT.ram, and r3 and f1 are printed. ramdiff.py OUT.ram against the
 * native side's memory just after its call names every byte the two left differently (the stack below SP aside).
 *
 * Built by fncheck.sh, which links the chunks the function reaches. Float arguments are not given (none of the
 * functions this has been used on take one). */
#include "harness.h"
#include "closed_syms.h"

static int load(const char *path, uint8_t *to, size_t n) {
    FILE *f = fopen(path, "rb");
    if (!f || fread(to, 1, n, f) != n) {
        fprintf(stderr, "fncheck: cannot read %zu bytes of %s\n", n, path);
        return -1;
    }
    fclose(f);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 6) {
        fprintf(stderr, "usage: fncheck BEFORE OUT ENTRY SP R3 [R4 ... R10]\n");
        return 2;
    }
    harness_init(0, argv, NULL);
    closed_enable_all();
    char p[4096];
    snprintf(p, sizeof p, "%s.ram", argv[1]);
    if (load(p, g_ram, RAM_SIZE))
        return 1;
    snprintf(p, sizeof p, "%s.l1", argv[1]);
    if (load(p, g_lc, LC_SIZE - 8)) /* the last 8 bytes: the module's write-tracking pointer, null */
        return 1;
    const uint32_t entry = (uint32_t)strtoul(argv[3], 0, 16);
    G.gpr[1] = (uint32_t)strtoul(argv[4], 0, 16);
    for (int i = 5; i < argc && i < 13; i++)
        G.gpr[i - 2] = (uint32_t)strtoul(argv[i], 0, 16);
    const int bad = call_guest(entry);
    printf("fncheck: %08X returned r3 %08x f1 %a; recompiled bodies run: %ld closed (%ld left part way), %ld ordinary\n",
           entry, G.gpr[3], G.fpr[1], ran_closed, ran_escaped, ran_ordinary);
    snprintf(p, sizeof p, "%s.ram", argv[2]);
    FILE *f = fopen(p, "wb");
    if (!f || fwrite(g_ram, 1, RAM_SIZE, f) != RAM_SIZE || fclose(f)) {
        fprintf(stderr, "fncheck: cannot write %s\n", p);
        return 1;
    }
    return bad;
}
