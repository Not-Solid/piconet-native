/* sim_rules_geom.c: fzr's geometry at load, the game's side (rule-sites-geom.tsv; the host's side gfx/gfx_fzr_geom.c, Aurora
 * lib/fzr/geom.hpp). The drawing library's model files (GMA) are told where the game itself makes and frees them, so the
 * renderer knows a model's meshes from its load to its free, whatever the game loaded (a course, a Garage part, a mod):
 *
 *   geom_load      fn_80078DA8 (the model file's set-up, the one every loader ends in: from a file fn_80070F44, from the
 *                  sound memory fn_80071044, from memory fn_80071100), at its end: the file's header (count, the models'
 *                  base, the {model, name} entries, all fixed up)
 *   geom_free      fn_800711A8 (the model file's free), at its entry: the same header, still whole
 *   and the host's own free of a race's whole memory (sim_arena_close: sim_geom_arena_gone): its files freed with it.
 *
 * Reads only: nothing is written that a step or a picture reads. The files loaded now are kept in a table of the host's own
 * memory (the file's address and its race's memory: files are loaded before the renderer starts and it must learn them too);
 * without the host's hooks (the module off, the original game, a build without the host) nothing else happens.
 * Presentation memory (sim_arena.h SIM_ARENA_PRES) is one block at the same guest address in every arena: a file there is
 * the same file whichever instance loaded or frees it (the Garage's instance loads the menu's and the Garage's machines
 * there, the race shown draws them), so there a file is known by its guest address alone.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include "sim_image.h"
#include "sim_mem.h"
#include "sim_arena.h"
#include "sim_inst.h"

/* gfx_fzr_geom.c sets them (else 0) */
void (*sim_fzr_geom_files)(void);   /* a file was set up or freed: tell what is pending, if this thread can (sim_geom_pending) */
/* (render1-vk133, gfx_fzr_given.c: no-late-reads.md) THE FILE's COPY made at its set-up, on the loading race's own thread (what the
 * renderer decodes: it never reads the file's memory later); freed here when the file goes before its LOAD is told */
void *(*sim_fzr_geom_copy)(uint32_t gma, uint32_t *size);
void (*sim_fzr_geom_copy_free)(void *copy);
void (*sim_fzr_geom_race_gone)(uint64_t bias);
void (*sim_fzr_geom_file_gone)(uint64_t bias, uint32_t gma);   /* (render1-vk138: a file left the table: its objects leave the watch) */
void (*sim_fzr_geom_range_gone)(uint64_t bias, uint32_t lo, uint32_t hi);   /* (render1-vk138: a range of a race's memory died) */
unsigned long long sim_geom_heaps_made[2];   /* (render1-vk138) heaps made (OSCreateHeap) seen on a race's thread, files they freed */
unsigned long long sim_geom_worker_files[2];   /* (render1-vk138) a sim worker's loads and frees, never told (its writes reach no one) */

/* the model files loaded now, of every race's memory (an instance's thread loads its own: one lock) */
typedef struct {
    uint64_t bias;    /* the race's memory: host address = bias + guest address */
    uint32_t gma;     /* the file's header (guest) */
    uint32_t state;   /* 0 its load not told yet, 1 told, 2 told and freed since (its free not told yet) */
    void *copy;       /* (render1-vk133) its copy while its load is not told (the LOAD carries it; 0 after) */
    uint32_t checked; /* (render1-vk148) its race's frame start compared its copy with memory since its set-up (sim_geom_checked) */
    uint32_t due;     /* (render1-vk151) its copy not taken yet: taken once, after the set-up (sim_geom_checked, sim_geom_pending) */
    uint64_t born;    /* (render1-vk156) its set-up's time (ns, TIME_UTC): a copy still due at its telling says how long it waited */
    uint32_t size;    /* (render1-vk167) its copy's bytes (0: none taken yet): what its telling behind spends of the frame's share */
} geom_file;
/* (render1-vk156) THE TELLING's COPIES: copies still due taken at the telling (its own race's, the presentation part's), their ns, the
 * oldest one's wait since its set-up (ns); and the frame starts' (sim_geom_checked): copies taken, stops at the budget, calls. Read and
 * reset by gfx_fzr_geom.c's line over a telling that took more than 1 ms */
unsigned long long sim_geom_tell_copies[4], sim_geom_start_copies[3];
static uint64_t ns_now(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
unsigned long long sim_geom_lazy[2];   /* (render1-vk151) copies taken after the set-up; files freed before their copy was due */
static geom_file *files;
static uint32_t files_n, files_cap;
static int files_lock;
static int files_untold;   /* 1: the table holds a load or a free not told yet (read without the lock: sim_geom_untold) */
/* (shopfix-1) THE COPY AT THE FIRST DRAW: 1 on this thread while a model's entry (sim_rule_geom_model) or a race's frame going in
 * (sim_geom_race_drawn) tells what is pending: a file of this thread's race (or the presentation part) whose copy is still due is told
 * (its copy taken) only then, not at a load's or a free's telling. The game binds a file's layers to their textures after its set-up,
 * in the same frame (a race's start: its machines' parts to their paint and common files, the select screens' parts), so a copy taken
 * at the load's telling was taken before them and the file was set up again at its first draw (a race start: 46+ files, 6-24 ms of
 * the frame). Taken at the first draw (or at a frame start, sim_geom_checked), it is the file as drawn */
static __thread int s_tell_due;
int sim_geom_untold(void);
/* (shopfix-1) what is pending told now, the copies still due taken: a draw is coming on this thread (a model's entry, a race's frame
 * going in, the held course's frame: gfx_fzr_world.c) */
void sim_geom_tell_drawn(void)
{
    if (sim_fzr_geom_files && sim_geom_untold()) {
        s_tell_due = 1;
        sim_fzr_geom_files();
        s_tell_due = 0;
    }
}
static void lock(void) { while (__atomic_exchange_n(&files_lock, 1, __ATOMIC_ACQUIRE)) { } }
static void unlock(void) { __atomic_store_n(&files_lock, 0, __ATOMIC_RELEASE); }
/* (render1-vk167, what-made-it-run.md 15) A RACE NOT SHOWN IS TOLD A SHARE A FRAME: the renderer decodes a model file whole in the stream
 * frame its LOAD arrives in (its meshes, its kits, their textures made), and a coming race's files were told all at once (its first frame
 * start behind, or its first drawn frame): 40-70 ms of Aurora's stream thread at each course change. The loads of every race but the
 * shown one are told TELL_BEHIND_BYTES of their copies a shown frame (the first of a frame always; sim_geom_shown_frame starts a frame's
 * share), and a race held at its gate is ready only once all of its are told (sim_geom_copies_behind). What was told of each race behind
 * (files, bytes, the frames that told any, the most bytes in a frame) for THE CUT CHECK (app_races.c). Under the lock */
enum { TELL_BEHIND_BYTES = 2u << 20, BEHIND_RACES = 8 };
static struct {
    long long left;      /* this shown frame's share left (bytes) */
    uint64_t frame;      /* the shown frames counted */
    uint64_t seen;       /* the frame sim_geom_copies_behind last ran in */
    struct { uint64_t bias, frame; unsigned long long told[4], frame_bytes; uint64_t drawn; } r[BEHIND_RACES];
} behind;
/* (render1-vk171, course-missing-with-picture.md) A RACE DRAWN IS NOT BEHIND: a race whose frames go into the shown stream (a view's
 * picture, the outgoing race of a fade: gfx_dev.c gfx_layer_send, sim_geom_race_drawn) has its files told at once, no share: its rows
 * are drawn now. Only a race not drawn (the coming one at its gate) spreads its files over the shown frames. (locked) */
static int race_drawn(uint64_t bias)
{
    for (uint32_t k = 0; k < BEHIND_RACES; k++)
        if (behind.r[k].bias == bias)
            return behind.r[k].drawn && behind.frame - behind.r[k].drawn <= 2u;
    return 0;
}
static void behind_told(uint64_t bias, uint32_t size)
{
    uint32_t k = 0;
    for (; k < BEHIND_RACES && behind.r[k].bias != bias; k++) { }
    if (k == BEHIND_RACES) {   /* (a new race: a free entry, else the first) */
        for (k = 0; k < BEHIND_RACES && behind.r[k].bias; k++) { }
        if (k == BEHIND_RACES)
            k = 0;
        memset(&behind.r[k], 0, sizeof behind.r[k]), behind.r[k].bias = bias;
    }
    if (behind.r[k].frame != behind.frame || !behind.r[k].told[2])
        behind.r[k].frame = behind.frame, behind.r[k].frame_bytes = 0, behind.r[k].told[2]++;
    behind.r[k].frame_bytes += size;
    behind.r[k].told[0]++, behind.r[k].told[1] += size;
    if (behind.r[k].frame_bytes > behind.r[k].told[3])
        behind.r[k].told[3] = behind.r[k].frame_bytes;
}
static void behind_forget(uint64_t bias)
{
    for (uint32_t k = 0; k < BEHIND_RACES; k++)
        if (behind.r[k].bias == bias)
            memset(&behind.r[k], 0, sizeof behind.r[k]);
}
/* (gfx_fzr_given.c, the shown race's frame start) a shown frame's share of telling behind */
void sim_geom_shown_frame(void)
{
    lock();
    behind.left = TELL_BEHIND_BYTES, behind.frame++;
    unlock();
}

/* What the host has not been told yet, in the order it happened: each load (told), each free of a told file (untold). The
 * host calls it where its packets reach the stream (a thread that draws; a worker's writes are dropped): at a load or free
 * on such a thread, and at each mesh draw while its check is on. */
int sim_geom_untold(void) { return __atomic_load_n(&files_untold, __ATOMIC_ACQUIRE); }
int sim_geom_shared(uint32_t gma) { return gma >= SIM_ARENA_PRES && gma - SIM_ARENA_PRES < SIM_ARENA_PRES_SIZE; }
static void copy_free(geom_file *f)
{
    if (f->copy && sim_fzr_geom_copy_free)
        sim_fzr_geom_copy_free(f->copy);
    f->copy = 0;
}
void sim_geom_pending(void (*told)(uint64_t bias, uint32_t gma, void *copy), void (*untold)(uint64_t bias, uint32_t gma))
{
    lock();
    __atomic_store_n(&files_untold, 0, __ATOMIC_RELEASE);
    uint32_t n = 0;
    const uint64_t here = (uint64_t)(uintptr_t)ppc_mem_bias;
    for (uint32_t i = 0; i < files_n; i++) {
        if (files[i].state == 0u && !files[i].checked && files[i].bias != here && !sim_geom_shared(files[i].gma)) {
            /* (render1-vk148) a race behind's file waits for its race's next frame start: the game binds a file's textures after its
             * set-up (fn_800712E4, fn_800713E0), and only that race's own thread may compare the copy with its memory
             * (sim_geom_checked); this thread checks its own and the presentation part's at their telling (gfx_given_load_true) */
            __atomic_store_n(&files_untold, 1, __ATOMIC_RELEASE);
        } else if (files[i].state == 0u && files[i].bias != here && !sim_geom_shared(files[i].gma) && behind.left <= 0 &&
                   !race_drawn(files[i].bias)) {
            /* (render1-vk171: the presentation part is every race's, the shown one's too, and a race drawn is not behind: neither is
             * told a share) */
            __atomic_store_n(&files_untold, 1, __ATOMIC_RELEASE);   /* (render1-vk167: the frame's share told: the rest at the next) */
        } else if (files[i].state == 0u && files[i].due && !s_tell_due && sim_fzr_geom_copy &&
                   (files[i].bias == here || sim_geom_shared(files[i].gma))) {
            __atomic_store_n(&files_untold, 1, __ATOMIC_RELEASE);   /* (shopfix-1: its copy at its first draw or its frame start) */
        } else if (files[i].state == 0u) {
            files[i].state = 1u;
            if (files[i].due && sim_fzr_geom_copy && (files[i].bias == here || sim_geom_shared(files[i].gma))) {
                uint32_t size = 0;   /* (render1-vk151: its copy at its telling, on the telling thread: its memory or the presentation part) */
                const uint64_t t0 = ns_now();
                files[i].copy = sim_fzr_geom_copy(files[i].gma, &size), files[i].due = 0, files[i].size = size, sim_geom_lazy[0]++;
                const uint64_t t1 = ns_now();
                sim_geom_tell_copies[sim_geom_shared(files[i].gma) ? 1 : 0]++, sim_geom_tell_copies[2] += t1 - t0;
                if (files[i].born && t0 - files[i].born > sim_geom_tell_copies[3])
                    sim_geom_tell_copies[3] = t0 - files[i].born;
            }
            if (files[i].bias != here && !sim_geom_shared(files[i].gma))   /* (render1-vk167: told behind, the frame's share spent) */
                behind.left -= (long long)files[i].size + 1, behind_told(files[i].bias, files[i].size);
            told(files[i].bias, files[i].gma, files[i].copy);   /* (render1-vk133: the copy is the LOAD's now) */
            files[i].copy = 0;
        } else if (files[i].state == 2u) {
            untold(files[i].bias, files[i].gma);
            continue;   /* (gone from the table) */
        }
        files[n++] = files[i];
    }
    files_n = n;
    unlock();
}

/* (render1-vk133, gfx_fzr_geom.c at Aurora's start) the files set up before the copies were made (before the renderer started): their
 * copies made now, on this thread, for the ones in its own memory (nothing of theirs was freed meanwhile: a free leaves the table) */
void sim_geom_copy_untold(void)
{
    if (!sim_fzr_geom_copy)
        return;
    const uint64_t bias = (uint64_t)(uintptr_t)ppc_mem_bias;
    lock();
    for (uint32_t i = 0; i < files_n; i++)
        if (files[i].state == 0u && !files[i].copy && files[i].bias == bias) {
            uint32_t size = 0;
            files[i].copy = sim_fzr_geom_copy(files[i].gma, &size), files[i].due = 0, files[i].size = size;
        }
    unlock();
}
/* (locked) the file loaded now at this place leaves the table, or stays as a free to tell */
static void forget(uint64_t bias, uint32_t gma, int freed)
{
    for (uint32_t i = 0; i < files_n; i++)
        if ((files[i].bias == bias || sim_geom_shared(gma)) && files[i].gma == gma && files[i].state != 2u) {
            if (freed && sim_fzr_geom_file_gone)   /* (render1-vk138; a file made over it: its new copy has dropped them already) */
                sim_fzr_geom_file_gone(files[i].bias, gma);
            if (files[i].state == 1u) {
                files[i].state = 2u;
                __atomic_store_n(&files_untold, 1, __ATOMIC_RELEASE);
                return;
            }
            sim_geom_lazy[1] += files[i].due;
            copy_free(&files[i]);
            for (uint32_t k = i + 1; k < files_n; k++)
                files[k - 1] = files[k];
            files_n--;
            return;
        }
}

/* (render1-vk151, render1-vk156) the copies still due of the race at `bias` taken on this thread, up to `budget_ns` (the first always),
 * the presentation part's files it loaded too when `shared`. 1: none of its copies is due now. The caller's ppc_mem_bias is that race's */
static int take_due(uint64_t bias, int shared, long long budget_ns)
{
    struct timespec t0, tn;
    timespec_get(&t0, TIME_UTC);
    for (int guard = 0; guard < 4096; guard++) {
        timespec_get(&tn, TIME_UTC);
        if (guard && (tn.tv_sec - t0.tv_sec) * 1000000000ll + (tn.tv_nsec - t0.tv_nsec) > budget_ns)
            break;
        uint32_t gma = 0;
        lock();
        for (uint32_t i = 0; i < files_n && !gma; i++)
            if (files[i].bias == bias && files[i].state == 0u && files[i].due == 1u && (shared || !sim_geom_shared(files[i].gma)))
                gma = files[i].gma, files[i].due = 2u;   /* (2: being copied by this thread) */
        unlock();
        if (!gma)
            return 1;
        uint32_t size = 0;
        void *copy = sim_fzr_geom_copy ? sim_fzr_geom_copy(gma, &size) : 0;
        lock();
        int took = 0;
        for (uint32_t i = 0; i < files_n && !took; i++)
            if (files[i].bias == bias && files[i].gma == gma && files[i].state == 0u && files[i].due == 2u)
                copy_free(&files[i]), files[i].copy = copy, files[i].due = 0, files[i].size = size, took = 1, sim_geom_lazy[0]++,
                sim_geom_start_copies[0]++;
        unlock();
        if (!took && copy && sim_fzr_geom_copy_free)
            sim_fzr_geom_copy_free(copy);
    }
    int left = 0;
    lock();
    for (uint32_t i = 0; i < files_n && !left; i++)
        left = files[i].bias == bias && files[i].state == 0u && files[i].due && (shared || !sim_geom_shared(files[i].gma));
    unlock();
    return !left;
}
/* (render1-vk156) THE COMING RACE's COPIES, TAKEN BEHIND (no-late-reads.md, the cut frame's cost): a race readied behind and held
 * at its gate (app_races.c: R_READY, its thread not running, so its memory stands as its set-up left it) runs no frame start of its
 * own, and its files' copies (its course, its 30 machines, the presentation part's files it loaded: 6-20 ms) were all still due at
 * the cut, taken at their telling in the cut's frame (12-17 ms course switches, 40-53 ms a quit's). The shown race's frame takes them
 * here, `budget_ms` a frame, in that race's memory (ppc_mem_bias the held race's for the call), as the next race's textures are sent
 * (gfx_next_textures_step). 1: none is due (the cut has none to take). Never a worker's */
int sim_geom_copies_behind(const void *race_bias, double budget_ms)
{
    if (sim_on_worker || !race_bias || !sim_fzr_geom_copy)
        return 1;
    uint8_t *const was = ppc_mem_bias;
    ppc_mem_bias = (uint8_t *)(uintptr_t)race_bias;
    const uint64_t bias = (uint64_t)(uintptr_t)race_bias;
    const int done = take_due(bias, 1, (long long)(budget_ms * 1e6));
    ppc_mem_bias = was;
    /* (render1-vk167) ITS FILES TOLD BEHIND, a share a shown frame (pending's budget): a copy taken here was taken from its memory as its
     * set-up left it (it runs no frame of its own while held: app_races.c R_READY), so it stands as sim_geom_checked's would, and its
     * LOAD goes to the renderer now, on this (the shown race's) thread, not in the coming race's first drawn frame. Ready once all are */
    lock();
    if (behind.seen == behind.frame)   /* (no shown frame start since its last call: a frame of its own, never none) */
        behind.left = TELL_BEHIND_BYTES, behind.frame++;
    behind.seen = behind.frame;
    for (uint32_t i = 0; i < files_n; i++)
        if (files[i].bias == bias && files[i].state == 0u && !files[i].due && !files[i].checked)
            files[i].checked = 1u, __atomic_store_n(&files_untold, 1, __ATOMIC_RELEASE);
    unlock();
    if (sim_fzr_geom_files)
        sim_fzr_geom_files();
    int left = 0;
    lock();
    for (uint32_t i = 0; i < files_n && !left; i++)
        left = files[i].bias == bias && files[i].state == 0u;
    unlock();
    return done && !left;
}
/* (render1-vk171, gfx_dev.c gfx_layer_send, the shown race's thread) the race at `bias` is drawn now (its layer's frame goes in): what of
 * its files can be told is told now, before that frame (sim_fzr_geom_files); 1: a file of it is still not told (its copy is taken at its
 * own next frame start: sim_geom_checked), so its frame waits; `out`: what it waits for (files, copies due, checked, the presentation
 * part's, the first one's place) */
int sim_geom_race_drawn(uint64_t bias, uint32_t out[5])
{
    lock();
    uint32_t k = 0;
    for (; k < BEHIND_RACES && behind.r[k].bias != bias; k++) { }
    if (k == BEHIND_RACES) {
        for (k = 0; k < BEHIND_RACES && behind.r[k].bias; k++) { }
        if (k == BEHIND_RACES)
            k = 0;
        memset(&behind.r[k], 0, sizeof behind.r[k]), behind.r[k].bias = bias;
    }
    behind.r[k].drawn = behind.frame ? behind.frame : 1u;
    unlock();
    sim_geom_tell_drawn();   /* (shopfix-1: its frame goes in: every file of it told, copies due taken) */
    memset(out, 0, 5 * sizeof out[0]);
    lock();
    for (uint32_t i = 0; i < files_n; i++)   /* (what its frame waits for: files not told, of them copies due, checked, the presentation
                                               * part's, the first one's place) */
        if (files[i].bias == bias && files[i].state == 0u)
            out[0]++, out[1] += files[i].due != 0, out[2] += files[i].checked != 0, out[3] += sim_geom_shared(files[i].gma),
            out[4] = out[4] ? out[4] : files[i].gma;
    unlock();
    return out[0] != 0;
}
/* (render1-vk167) THE CUT CHECK's counts of the race at `race_bias` (app_races.c, where it is first drawn): [0] its loads not told yet
 * (the cut tells them: the renderer decodes them in that frame), [1] their copies' bytes; [2..5] told behind: files, bytes, the frames
 * that told any, the most bytes in a frame (0 when it was never held behind). `shown`: it is shown from here (no share any more) */
void sim_geom_behind_counts(const void *race_bias, unsigned long long out[6], int shown)
{
    const uint64_t bias = (uint64_t)(uintptr_t)race_bias;
    memset(out, 0, 6 * sizeof out[0]);
    lock();
    for (uint32_t i = 0; i < files_n; i++)
        if (files[i].bias == bias && files[i].state == 0u)
            out[0]++, out[1] += files[i].size;
    for (uint32_t k = 0; k < BEHIND_RACES; k++)
        if (behind.r[k].bias == bias)
            memcpy(out + 2, behind.r[k].told, sizeof behind.r[k].told);
    if (shown)
        behind_forget(bias);   /* (shown now: its files are told where it draws) */
    unlock();
}

/* (render1-vk148, no-late-reads.md "THE ONE WATCH") A FILE SET UP AGAIN for the renderer: its read set (gfx_fzr_given.c: the bytes the
 * renderer's decode read and draws by) moved since its copy was taken: whatever the game wrote into it after its set-up (the machines'
 * parts bound to their paint and common textures by fn_800713E0 / fn_800712E4, which had a rule row each until this). A new copy now,
 * on this thread, while it is true; a file whose LOAD is not told yet takes it in the old copy's place, a told one is told as a free and
 * a load in order. The entry keeps its race (a presentation file by its guest address alone, whichever race's frame start found it).
 * 0: a file the table does not hold; 1: its copy replaced before its LOAD; 2: set up again (told). Never the worker's */
void sim_geom_checked(void)
{
    if (sim_on_worker)
        return;
    const uint64_t bias = (uint64_t)(uintptr_t)ppc_mem_bias;
    /* (render1-vk151) THE COPY ONCE, AFTER THE SET-UP: a file's copy is taken here, at its race's next frame start (or at its telling,
     * sim_geom_pending), not inside its set-up: the game binds a file's layers to their textures after the set-up (fn_800712E4: every
     * machine's numbers, grilles and decals to the machines' common file; fn_800713E0: a part to its paint), so a copy taken inside it
     * was taken again at the next frame start for every machine of a race (64 files in one frame, 2-6 ms). Its memory is the game's
     * until then: a file freed before its copy was due is never copied. At most ~1 ms of copies a frame start (a race's whole set of
     * files, its course and 30 machines, is ~10 ms): the rest at its next ones; a file is told only once copied, and a race shown
     * with copies still due takes them at their telling (sim_geom_pending) */
    sim_geom_start_copies[2]++;
    if (!take_due(bias, 0, 1000000ll))
        sim_geom_start_copies[1]++;
    lock();
    for (uint32_t i = 0; i < files_n; i++)
        if (files[i].bias == bias && files[i].state == 0u && !files[i].due)
            files[i].checked = 1u;
    unlock();
}
int sim_geom_set_up_again(uint32_t at)
{
    if (sim_on_worker || !sim_fzr_geom_copy)
        return 0;
    const uint64_t bias = (uint64_t)(uintptr_t)ppc_mem_bias;
    int known = 0;
    lock();
    for (uint32_t i = 0; i < files_n && !known; i++)
        known = (files[i].bias == bias || sim_geom_shared(at)) && files[i].gma == at && files[i].state != 2u;
    unlock();
    if (!known)
        return 0;
    uint32_t size = 0;
    void *copy = sim_fzr_geom_copy(at, &size);
    int how = 0;
    lock();
    for (uint32_t i = 0; i < files_n && !how; i++) {
        geom_file *f = &files[i];
        if (!((f->bias == bias || sim_geom_shared(at)) && f->gma == at && f->state != 2u))
            continue;
        if (f->state == 0u) {
            copy_free(f);
            f->copy = copy, copy = 0, how = 1, f->due = 0;
            break;
        }
        if (files_n == files_cap) {
            const uint32_t cap = files_cap ? files_cap * 2u : 64u;
            geom_file *grown = (geom_file *)realloc(files, (size_t)cap * sizeof *files);
            if (!grown)
                break;
            files = grown, files_cap = cap, f = &files[i];
        }
        f->state = 2u;   /* (its free told first, then the new load: the table's order) */
        files[files_n++] = (geom_file){f->bias, at, 0, copy};
        copy = 0, how = 2;
        __atomic_store_n(&files_untold, 1, __ATOMIC_RELEASE);
    }
    unlock();
    if (copy && sim_fzr_geom_copy_free)
        sim_fzr_geom_copy_free(copy);
    if (how == 2 && sim_fzr_geom_files)
        sim_fzr_geom_files();
    return how;
}

void sim_rule_geom_load(const void *gma)
{
    if (sim_on_worker) {   /* (render1-vk138: a sim worker's file (the replay's front edge, a rollback job) is in its own memory, never
                            * drawn: not in the table, not told; its loads were the "loads with no copy") */
        sim_geom_worker_files[0]++;
        return;
    }
    const uint64_t bias = (uint64_t)(uintptr_t)ppc_mem_bias;
    const uint32_t at = SIM_A(gma);
    /* (render1-vk151) its copy is due, not taken here: sim_geom_checked's head */
    lock();
    forget(bias, at, 0);   /* (a file made again at the same place without a free between) */
    if (files_n == files_cap) {
        const uint32_t cap = files_cap ? files_cap * 2u : 64u;
        geom_file *grown = (geom_file *)realloc(files, (size_t)cap * sizeof *files);
        if (!grown) {
            unlock();
            return;
        }
        files = grown, files_cap = cap;
    }
    files[files_n++] = (geom_file){bias, at, 0, 0, 0, sim_fzr_geom_copy ? 1u : 0u, ns_now()};
    __atomic_store_n(&files_untold, 1, __ATOMIC_RELEASE);
    unlock();
    if (sim_fzr_geom_files)
        sim_fzr_geom_files();
}

/* (sim_arena.c sim_arena_close, the host's own free of a race's memory: a course switch's old race, a view, freed whole once
 * Aurora has decoded every frame that may read it) every file that race loaded goes with it, as if freed: the game frees
 * none of them itself. Its files in presentation memory too (a race's lease there goes with the race) */
void sim_geom_arena_gone(const void *arena_bias)
{
    const uint64_t bias = (uint64_t)(uintptr_t)arena_bias;
    lock();
    behind_forget(bias);   /* (render1-vk167: a race behind gone) */
    uint32_t n = 0;
    for (uint32_t i = 0; i < files_n; i++) {
        if (files[i].bias == bias && files[i].state != 2u && sim_fzr_geom_file_gone)
            sim_fzr_geom_file_gone(bias, files[i].gma);
        if (files[i].bias == bias && files[i].state == 0u) {
            copy_free(&files[i]);
            continue;   /* (never told: gone from the table) */
        }
        if (files[i].bias == bias && files[i].state == 1u) {
            files[i].state = 2u;
            __atomic_store_n(&files_untold, 1, __ATOMIC_RELEASE);
        }
        files[n++] = files[i];
    }
    files_n = n;
    unlock();
    if (sim_fzr_geom_race_gone)   /* (render1-vk133: what was given of its memory: gfx_fzr_given.c's tables) */
        sim_fzr_geom_race_gone(bias);
}

/* (render1-vk138, rule-sites-geom.tsv heap_made: OSCreateHeap fn_80008FB0's entry) a heap made over [lo, hi) of this race's memory (or
 * the presentation part, every race's): what lived there is dead. Its model files freed (told as frees), and what was given of the
 * range told gone (gfx_fzr_given.c). A sim worker's: its own memory, never told */
void sim_rule_heap_made(uint32_t lo, uint32_t hi)
{
    if (sim_on_worker || hi <= lo)
        return;
    const uint64_t bias = (uint64_t)(uintptr_t)ppc_mem_bias;
    sim_geom_heaps_made[0]++;
    lock();
    uint32_t n = 0;
    for (uint32_t i = 0; i < files_n; i++) {
        geom_file *f = &files[i];
        if ((f->bias == bias || sim_geom_shared(f->gma)) && f->gma >= lo && f->gma < hi && f->state != 2u) {
            sim_geom_heaps_made[1]++;
            if (sim_fzr_geom_file_gone)
                sim_fzr_geom_file_gone(f->bias, f->gma);
            if (f->state == 0u) {
                copy_free(f);
                continue;   /* (never told: gone from the table) */
            }
            f->state = 2u;
            __atomic_store_n(&files_untold, 1, __ATOMIC_RELEASE);
        }
        files[n++] = *f;
    }
    files_n = n;
    unlock();
    if (sim_fzr_geom_range_gone)
        sim_fzr_geom_range_gone(bias, lo, hi);
    if (sim_fzr_geom_files)
        sim_fzr_geom_files();
}
void sim_rule_geom_free(const void *gma)
{
    if (sim_on_worker) {   /* (render1-vk138: a sim worker's: its own memory's file, never in the table) */
        sim_geom_worker_files[1]++;
        return;
    }
    const uint64_t bias = (uint64_t)(uintptr_t)ppc_mem_bias;
    const uint32_t at = SIM_A(gma);
    lock();
    forget(bias, at, 1);
    unlock();
    if (sim_fzr_geom_files)
        sim_fzr_geom_files();
}

/* geom_fog (render1 step 2): every write of the fog register 0xF1 (GXSetFog fn_800377F8's type row, fn_80072168 / fn_800720B0's
 * whole word) into the shadow below, for the immediate draws' register file */
/* (render1-a3b, G3) the BP registers our rows see sent, by register (the register byte included; 0 never); (render1-a3c) [272]: the
 * konst bank (BP 0xE0 .. 0xE7 with type bit 23 set: GXSetTevKColor) at [0x100 + register - 0xE0], as rec::Shadow's bp, so the TEV
 * colour registers of the same numbers (type 0) keep [0xE0 .. 0xE7]. sim_geom_changed: 1 once any row wrote the shadow (BP or XF)
 * since the last VALUES packet (gfx_fzr_geom.c pk_values clears it): the one dirty flag every sender of VALUES reads */
SIM_INST uint32_t sim_geom_bp[272];
SIM_INST uint32_t sim_geom_changed;
void sim_rule_geom_fog(uint32_t reg)
{
    if ((reg >> 24) == 0xF1u && sim_geom_bp[0xF1] != reg)   /* (render1-a3b, G3) fn_80072168 / fn_800720B0 send the whole fog
                                                               * register 0xF1 word; (render1-a3h) the BP group's bit, on a change */
        sim_geom_bp[0xF1] = reg, sim_geom_changed |= 1u;
}
/* (render1-a3b, step 3 item 1: THE VALUE GAPS G1-G3) THE HARDWARE'S MATRIX MEMORY AND FOG REGISTERS AS SENT, the race's own (its
 * GX), shadows of our own where no game memory holds them (the SDK writes them straight to the FIFO): rows at the matrix loaders
 * GXLoadPosMtxImm / GXLoadNrmMtxImm / GXLoadTexMtxImm (each its entry: the words it is about to send) and at the stitched
 * matrices' loads of u_gxutil_upload_some_mtx (asm: the position matrix and its 3x3 as the normal matrix; its callers
 * fn_80078BC4 / fn_80078C28 carry the row); the fog's five registers at GXSetFog fn_800377F8 (the words it sends; a word
 * whose register byte is not its own is not written there, as on the hardware: the orthographic case sends 0 for 0xEF / 0xF0).
 * (render1-a3c) [0x6E0]: [0x680 + k] is the XF REGISTER 0x1000 + k (k < 0x60: the channels' colours 0x100A .., their controls
 * 0x100E .., the texgens 0x1040 .. / 0x1050 ..), written by sim_rule_geom_xfr; their 4-word rows 0x1A0 .. 0x1B7 go in VALUES as the
 * memory's rows do.
 * XF words in host order (a float's bits), memory 0 .. 0x67F (the lights too: GXLoadLightObjImm fn_800356B8); a 4-word row's bit in sim_geom_xf_dirty when written (the
 * packet clears what it sent). fn_80072558 (asm: matrix 0 and its normal from the locked cache 0xE0000000) has no row: the
 * packet's mtxA is that matrix (gfx_fzr_geom.c VALUES) */
SIM_INST uint32_t sim_geom_xf[0x6E0];
SIM_INST uint32_t sim_geom_xf_dirty[(0x6E0 / 4 + 31) / 32];
static void xf_put(uint32_t addr, uint32_t w)
{
    if (addr < 0x6E0u && sim_geom_xf[addr] != w) {   /* (render1-a3h) a row is dirty only when a word changes: bit 16, a row written */
        sim_geom_xf[addr] = w, sim_geom_xf_dirty[addr >> 7] |= 1u << (addr >> 2 & 31u), sim_geom_changed |= 16u;
    }
}
static void mem_put(uint32_t addr, uint32_t w)   /* XF memory only (0 .. 0x67F): an address past it is not a register */
{
    if (addr < 0x680u)
        xf_put(addr, w);
}
static uint32_t be_word(const void *p, uint32_t i)
{
    const uint8_t *b = (const uint8_t *)p + 4u * i;
    return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
}
void sim_rule_geom_xfm(const void *mtx, uint32_t addr, uint32_t count)   /* GXLoadPosMtxImm / GXLoadTexMtxImm: rows of 4 */
{
    for (uint32_t i = 0; i < count; i++)
        mem_put(addr + i, be_word(mtx, i));
}
void sim_rule_geom_nrm(const void *mtx, uint32_t addr)   /* GXLoadNrmMtxImm: the 3x3 of a 3x4 */
{
    for (uint32_t r = 0; r < 3; r++)
        for (uint32_t c = 0; c < 3; c++)
            mem_put(addr + 3u * r + c, be_word(mtx, 4u * r + c));
}
void sim_rule_geom_pnm(uint32_t src, uint32_t slot)   /* u_gxutil_upload_some_mtx(src, slot): position matrix + its 3x3 */
{
    const void *m = SIM_PA(const uint8_t, src);
    sim_rule_geom_xfm(m, slot * 12u, 12);
    sim_rule_geom_nrm(m, 0x400u + slot * 9u);
}
void sim_rule_geom_bp(uint32_t w)   /* GXSetFogRangeAdj's words, GXSetScissorBoxOffset's, the fog colour's, GXSetTevKColor's */
{
    const uint32_t r = w >> 24, i = r - 0xE0u < 8u && (w >> 23 & 1u) ? 0x100u + (r - 0xE0u) : r;
    if (sim_geom_bp[i] == w)
        return;
    sim_geom_bp[i] = w;
    /* (render1-a3h) the register's group, set by its writer on a change (render1-vk104: the immediate rows' state export reads and
     * gfx_fzr_geom.c clears them): 8 the maps (0x80 .. 0x9B, 0xA0 .. 0xBB: render1-vk104, the palette words too), 1 k_vbp's (0x06 ..
     * 0x0E, 0x10 .. 0x1F, 0x59, 0xE0 .. 0xF3, the konst bank 0x100 .. 0x107); any other register is in no group */
    const uint32_t g = i - 0x80u < 0x1Cu || i - 0xA0u < 0x1Cu                                                  ? 8u
                       : i - 0x06u < 0x09u || i - 0x10u < 0x10u || i == 0x59u || i - 0xE0u < 0x14u || i >= 0x100u ? 1u
                                                                                                                   : 0u;
    sim_geom_changed |= g;
}
/* (render1-a3c) an XF REGISTER write (0x1000 .. 0x105F) into sim_geom_xf[0x680 + k]: the channels' colours XF 0x100A .. 0x100D
 * (ambient 0 / 1, material 0 / 1) by the SDK's GXSetChanAmbColor / GXSetChanMatColor (fn_80035734 / fn_80035828) and by the DOL's
 * own writes past the SDK (fn_80072614 / fn_800725DC, ambient 0 / material 0: they leave GXData's ambColor / matColor stale) */
SIM_INST uint32_t sim_geom_xfr_seen[3];   /* bit k: XF register 0x1000 + k written at least once */
void sim_rule_geom_xfr(uint32_t reg, uint32_t w)
{
    const uint32_t k = reg - 0x1000u;
    if (k < 0x60u) {
        xf_put(0x680u + k, w);
        if (!(sim_geom_xfr_seen[k >> 5] >> (k & 31u) & 1u))   /* (render1-a3h) the seen group's bit, when a bit is new */
            sim_geom_xfr_seen[k >> 5] |= 1u << (k & 31u), sim_geom_changed |= 4u;
    }
}
/* GXSetIndTexMtx (fn_80036AC4), its three words. Its mtx[6] is a local whose address the generated code takes, so it sits in the
 * race's memory, BIG-ENDIAN (render1-a3c: read as host words it gave 0 for every value: the 6,387 IndMtx draws of v3) */
void sim_rule_geom_indmtx(uint32_t id, const int32_t *m, int32_t se)
{
    for (uint32_t k = 0; k < 3; k++)
        sim_rule_geom_bp((be_word(m, 2 * k) & 0x7FFu) | (be_word(m, 2 * k + 1) & 0x7FFu) << 11 | ((uint32_t)(se >> (2 * k)) & 3u) << 22 |
                         (id * 3u + 6u + k) << 24);
}
void sim_rule_geom_fog5(uint32_t f0, uint32_t f1, uint32_t f2, uint32_t f3, uint32_t fc)
{
    const uint32_t w[5] = {f0, f1, f2, f3, fc};
    for (uint32_t i = 0; i < 5; i++)
        if ((w[i] >> 24) == 0xEEu + i)
            sim_rule_geom_bp(w[i]);
}
/* ==== (render1-vk82, STAGE 1: THE CUT; agent_docs/render1/what-made-it-run.md 10.H rule 1 and 10.I) ====
 * The DOL model renderer's functions that EMIT record what they were asked and return; its functions that WALK keep running (the
 * entries fn_80077F8C, fn_800780A4, fn_800781B8, fn_80077E7C, fn_80077E0C, the mesh loops, fn_80078CDC's end: the flags, the
 * batch word, the scene alpha's reset, the cull cache). THE TEST IS THE MODEL's ATTRS, as the entries' own: a model whose
 * vertices the game rewrites (attrs & 0x18: fn_800786B0 / fn_80078768's path) is not a baked model and keeps every body (the
 * immediate mechanism draws it). Rows (rule-sites-geom.tsv): geom_model at each entry's first line (the model the entry was
 * given); dol_state fn_800756B0, dol_material fn_80075908, dol_mesh fn_800789D8, dol_run fn_80076134, dol_palette fn_80078C28.
 * Nothing here writes game memory: what the bodies wrote was the DOL renderer's own (its cache lbl_801A3220, the stitched
 * table lbl_801A6DA8, the vertex description's cache lbl_801A6D28, the matrix stack's scratch) and the GX library's. The colour
 * hooks, which write the mesh header for its next read, are run by dol_material's row itself. */
static SIM_INST uint32_t s_dol_attrs;   /* the attrs (+4) of the model the last entry was given */
enum { DOL_IMM = 0x18u };
enum { HOOK_COLOUR = 0x80248AE0u,       /* fn_1_8E3A4 (car.c): a machine's colour into the mesh header (+4, +8) */
       HOOK_PAINT = 0x8030C3D8u };      /* fn_1_151C9C (bg_aur.c): the same for machine select, customize, the interview */
/* (render1-vk84, rules 2 and 3) THE RECORDS' WRITER, the app's hook (gfx_fzr_geom.c sets it at the start, with Aurora): `what` 1 the
 * model's state (fn_800756B0: model, the mesh it was given), 2 a mesh's material (fn_80075908: the mesh), 3 a mesh's draw
 * (fn_800789D8: model, mesh, the layer word), 4 a stitched model's palette (fn_80078C28: model). It reads game memory and writes
 * host memory only, and returns at once on the rollback worker */
void (*sim_fzr_dol)(uint32_t what, const void *model, const void *mesh, uint32_t arg);
void (*sim_fzr_geom_drawn)(uint32_t model);   /* (render1-vk151) a model drawn: its file's watch (gfx_fzr_given.c gfx_given_drawn) */
void sim_rule_geom_model(const void *model, uint32_t entry)
{
    (void)entry;
    s_dol_attrs = sim_g32(SIM_A(model) + 4u);
    if (sim_fzr_geom_drawn)
        sim_fzr_geom_drawn(SIM_A(model));
    sim_geom_tell_drawn();   /* (R's RG5: files of background instances told before any row of theirs; shopfix-1: copies due taken) */
}
int sim_rule_dol_state(const void *model, const void *mesh)
{
    if (sim_g32(SIM_A(model) + 4u) & DOL_IMM)
        return 0;
    if (sim_fzr_dol)
        sim_fzr_dol(1u, model, mesh, 0u);
    return 1;
}
int sim_rule_dol_material(uint32_t mesh, uint32_t layers)
{
    (void)layers;
    if (s_dol_attrs & DOL_IMM)
        return 0;
    if (sim_fzr_dol)
        sim_fzr_dol(2u, 0, SIM_PA(const uint8_t, mesh), 0u);
    const uint32_t hook = sim_g32(0x801A6D40u);
    return hook == HOOK_COLOUR || hook == HOOK_PAINT ? 2 : 1;
}
void sim_rule_dol_mesh(const void *model, const void *mesh, uint32_t layers)
{
    if (sim_fzr_dol)
        sim_fzr_dol(3u, model, mesh, layers);
}
int sim_rule_dol_run(void) { return (s_dol_attrs & DOL_IMM) == 0u; }
int sim_rule_dol_palette(const void *model)
{
    if (sim_g32(SIM_A(model) + 4u) & DOL_IMM)
        return 0;
    if (sim_fzr_dol)
        sim_fzr_dol(4u, model, 0, 0u);
    return 1;
}

/* ==== (render1-b5c, lane B, step 5: THE IMMEDIATE DRAW'S ROWS; agent_docs/render1/step5.md) ====
 * The SDK setters whose words no GXData field keeps, into the ONE shadow above (sim_rule_geom_bp / sim_rule_geom_xfr: lane A's
 * layout, the last writer wins as on the hardware). Native only, reads only: each row passes the register words its setter sends.
 *   0 GXSetAlphaCompare     BP 0xF3                 4 GXSetTevColor fn_800371F8     BP 0xE0 + 2 id, 0xE1 + 2 id (type 0)
 *   1 GXSetTexCoordGen2     XF 0x1040 + coordinate  5 GXSetTevColorS10 fn_8003726C  the same two
 *   2 GXSetTexCoordGen2     XF 0x1050 + coordinate  6 GXSetTevIndirect              BP 0x10 + stage
 *   3 GXSetChanCtrl fn_80035960  XF 0x100E + id (COLOR0A0 / COLOR1A1: 0x1010 / 0x1011 too)
 *   7 GXLoadTexObjPreLoaded fn_800361F0  the map's six words (mode 0 / 1, image 0 .. 3: BP 0x80 .. 0x97, 0xA0 .. 0xBB)
 *   8 imm_begin (sim_rules_2d.c: every GXBegin after the SDK's dirty flush)
 *   9 imm_strip (sim_rules_2d.c: every strip head of gfx_asm.c fn_80078884 / fn_80078944, the skinned models' strips the
 *     assembly sends with no GXBegin)
 * sim_b5_calls: each row's calls on the game thread (the end's line, gfx_fzr_imm.c; a rollback worker's are not counted); with sim_b5_tsc (GFX_ROW_TSC=1, a measure) sim_b5_cyc its time
 * stamp counter ticks around the body (gfx_fzr_imm.c takes off the counter's own pair) */
unsigned long long sim_b5_calls[10], sim_b5_cyc[10];
int sim_b5_tsc;
#if defined(__x86_64__) || defined(_M_X64)
#define B5_TSC() __builtin_ia32_rdtsc()
#else
#define B5_TSC() 0ull
#endif
#define B5_ROW(row, body)                                                     \
    do {                                                                      \
        if (__builtin_expect(sim_b5_tsc, 0)) {                                \
            const unsigned long long t0_ = B5_TSC();                          \
            body;                                                             \
            if (!sim_on_worker)                                               \
                sim_b5_cyc[row] += B5_TSC() - t0_;                            \
        } else {                                                              \
            body;                                                             \
        }                                                                     \
        if (!sim_on_worker)                                                   \
            sim_b5_calls[row]++;                                              \
    } while (0)
void sim_rule_b5_bp(uint32_t row, uint32_t w) { B5_ROW(row, sim_rule_geom_bp(w)); }
void sim_rule_b5_bp2(uint32_t row, uint32_t a, uint32_t b) { B5_ROW(row, (sim_rule_geom_bp(a), sim_rule_geom_bp(b))); }
void sim_rule_b5_xfr(uint32_t row, uint32_t reg, uint32_t w) { B5_ROW(row, sim_rule_geom_xfr(reg, w)); }
void sim_rule_b5_chan(uint32_t id, uint32_t v)
{
    B5_ROW(3, (sim_rule_geom_xfr(0x100Eu + (id & 3u), v), id == 4u ? sim_rule_geom_xfr(0x1010u, v) : id == 5u ? sim_rule_geom_xfr(0x1011u, v) : (void)0));
}
void sim_rule_b5_tex(uint32_t mode0, uint32_t mode1, uint32_t image0, uint32_t image1, uint32_t image2, uint32_t image3)
{
    B5_ROW(7, (sim_rule_geom_bp(mode0), sim_rule_geom_bp(mode1), sim_rule_geom_bp(image0), sim_rule_geom_bp(image1),
               sim_rule_geom_bp(image2), sim_rule_geom_bp(image3)));
    extern void (*sim_gx_row)(uint32_t what, uint32_t a, uint32_t b);   /* (render1-vk46, sim_rules_roundtrip.c: the next race's textures) */
    if (sim_gx_row)
        sim_gx_row(3u, mode0, 0u), sim_gx_row(3u, mode1, 0u), sim_gx_row(3u, image0, 0u), sim_gx_row(3u, image3, 0u);
}
