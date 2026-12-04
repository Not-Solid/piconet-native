/* sim_rules_mode.c: the game mode's rule sites (rule-sites-mode.tsv; the image's sites_mode.py, sites_combat.py and
 * sites_wreck.py). Each function is its image routine read instruction by instruction: the same words read in the same
 * order, the same float operations at the same widths (ppc_ops.h), the same fallbacks. With the mode word 0 (a plain
 * start), no mode block (memmap.MODES +4 is 0: every race made before modes) or a word of the block at 0, each gives
 * back the stock value or does nothing, so the game's own path runs unchanged. The race block's RACE_WRECK_SLIDE gates
 * the wreck's two sites the same way.
 *
 * The display sites (sites_modehud.py) are presentation: sim_rules_modehud.c (mode_banners, called by the mode point
 * here; mode_story is sim_rules_preload.c).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "sim_image.h"
#include "sim_arena.h"
#include "ppc_ops.h"
#include "ppc_mtx.h"

/* a seat record's flags (sites_mode.py; port/core/src/mode.h) */
#define SEAT_HELD 4u
#define SEAT_EXPLODE 16u
#define SEAT_DAMAGE 128u
/* never held: frozen, broken down, out of the course, finished, retired, destroyed (sites_mode.py NOT_HELD) */
#define NOT_HELD (0x8000u | 0x80u | 0x800u | 0x10000u | 0x08000000u | 0x40000000u)
#define RESTORING 0x214u                         /* M+0x214: the restore's countdown (u16) */
#define FN_HURT 0x24F10u                         /* fn_1_24F10: the game's damage (r3 the machine, f1 the amount) */
#define FN_DESTROY 0x25004u                      /* fn_1_25004: the game's explosion (r3 the machine) */
#define DOUBLE_216 216.0                         /* the stack's 0x406B0000_00000000: 1 m a step = 216 km/h */

/* The mode test and the block: 0 when the site takes the stock way (`test` then MODES +4 and `cmplwi 12, 0`). */
static uint32_t mode_block(void) { return sim_img_race_on() ? sim_img_modes() : 0u; }

/* the host call HOST_MODE (`@bl host_mode`) */
static void host_mode(const char *site)
{
    if (sim_host_mode)
        sim_host_mode();
    else
        sim_missing(site);
}

/* ---- the hold (mode_held, mode_hold) ---- */

/* mode_held: the record says HELD this step and the machine is in none of the NOT_HELD states */
static int held(uint32_t m, uint32_t rec)
{
    if (!(sim_g32(rec) & SEAT_HELD))
        return 0;
    return (sim_g32(m) & NOT_HELD) == 0;
}

/* P's squared length as the routine sums it: fmuls, fmadds, fmadds */
static float momentum_squared(uint32_t m)
{
    float x = sim_gf(m + 0x94u), y = sim_gf(m + 0x98u), z = sim_gf(m + 0x9Cu);
    float s = ppc_fmuls(x, x);
    s = ppc_fmadds(y, y, s);
    return ppc_fmadds(z, z, s);
}

/* mode_hold: r3 the machine, r4 its record, r5 not 0 for the read-out too */
static void hold(uint32_t m, uint32_t rec, int readout)
{
    double d = (double)sim_gf(rec + 12u) / DOUBLE_216;                 /* lfs 1, 12(30); fdiv 3, 1, 2 */
    sim_sf(m + 0x224u, ppc_frsp(d));                                   /* frsp 4, 3; stfs 4, 0x224(31) */
    float t = ppc_frsp(d * (double)sim_gf(m + 0x8u));                  /* lfs 5, 8(31); fmul 6, 3, 5; frsp 6, 6 */
    float s2 = momentum_squared(m);
    if (s2 == 0.0f) {                                                  /* fcmpu 0, 1, 7 (0.0f); beq mhold_nose */
        float n = -t;                                                  /* fneg 6, 6 */
        sim_sf(m + 0x94u, ppc_fmuls(sim_gf(m + 0xF4u), n));
        sim_sf(m + 0x98u, ppc_fmuls(sim_gf(m + 0x104u), n));
        sim_sf(m + 0x9Cu, ppc_fmuls(sim_gf(m + 0x114u), n));
    } else {
        float k = ppc_fdivs(t, ppc_mtx_lbl_8006D0B4((double)s2));      /* bl SQRT; fdivs 0, 6, 1 */
        sim_sf(m + 0x94u, ppc_fmuls(sim_gf(m + 0x94u), k));
        sim_sf(m + 0x98u, ppc_fmuls(sim_gf(m + 0x98u), k));
        sim_sf(m + 0x9Cu, ppc_fmuls(sim_gf(m + 0x9Cu), k));
    }
    if (!readout)
        return;
    float r = ppc_mtx_lbl_8006D0B4((double)momentum_squared(m));
    float q = ppc_fdivs(r, sim_gf(m + 0x8u));                          /* lfs 0, 8(31); fdivs 0, 1, 0 */
    sim_sf(m + 0x17Cu, ppc_frsp(DOUBLE_216 * (double)q));              /* fmul 0, 2, 0; frsp 0, 0 */
}

/* mode_explode: the game's explosion with the motion written back as it was (P, +0xA0 to +0xA8, +0x224, +0x17C) */
static void explode(uint32_t m)
{
    static const uint32_t kept[8] = {0x94u, 0x98u, 0x9Cu, 0xA0u, 0xA4u, 0xA8u, 0x224u, 0x17Cu};
    uint32_t w[8];
    for (int i = 0; i < 8; i++)
        w[i] = sim_g32(m + kept[i]);
    sim_call_v1(SIM_TEXT(FN_DESTROY), m);
    for (int i = 0; i < 8; i++)
        sim_s32(m + kept[i], w[i]);
}

/* ---- mode_point: fn_1_850C4 0x8548C, after the race pass's callbacks ---- */
typedef int32_t (*sim_fn_hurt)(void *, float);
void sim_rule_mode_banners(void);   /* sim_rules_modehud.c: stock_banner's banner for the local seat */

void sim_rule_mode_point(void)
{
    if (!mode_block())
        return;
    host_mode("mode_point: the host's mode engine (memmap.HOST_MODE)");
    sim_rule_mode_banners();                                           /* bl mode_banners (sim_rules_modehud.c) */
    uint32_t blk = sim_img_modes();                                    /* lwz 28, 4(28): read again after the host */
    uint32_t rec = blk + SIM_IMG_MODE_SEATS;
    uint32_t m = sim_g32(SIM_CM + 0x18u);                              /* lwz 27, 0x18(31), r31 the car manager */
    int32_t n = (int8_t)sim_g8(SIM_CM + 0x2Au);                        /* lbz 26, 0x2A(31); extsb. */
    if (n <= 0)
        return;
    uint32_t stat = blk + SIM_IMG_MODE_STATS;                          /* addi 25, 28, MODE_STATS */
    do {
        if (sim_g32(rec) & SEAT_DAMAGE)
            ((sim_fn_hurt)sim_fn_host(SIM_TEXT(FN_HURT)))(sim_host(m),
                ppc_canon(sim_gf(stat + SIM_IMG_MODE_STAT_DAMAGE)));  /* lfs 1, STAT_DAMAGE(25); bl fn_1_24F10 */
        if (sim_g32(rec) & SEAT_EXPLODE)
            explode(m);
        if (held(m, rec) && sim_g16(m + RESTORING) == 0)
            hold(m, rec, 1);
        m += SIM_IMG_MACHINE_SIZE;
        rec += SIM_IMG_MODE_SEAT;
        stat += SIM_IMG_MODE_STAT;
    } while (--n != 0);                                                /* addic. 26, 26, -1; bne */
}

/* ---- mode_pair: fn_1_850C4 0x8514C, a pair's contact (i, j; a = M[i], b = M[j]) ---- */

/* the no-contact row's bit for the other seat: rlwnm. 0, row, (other + 1), 31, 31 */
static uint32_t row_bit(uint32_t row, uint32_t other)
{
    uint32_t n = (other + 1u) & 31u;
    return (n ? (row << n) | (row >> (32u - n)) : row) & 1u;
}

/* 1: the mode keeps the pair apart (no call, the answer 0; both machines get the game's own immunity bit) */
int32_t sim_rule_pair_apart(void *a, void *b, uint32_t i, uint32_t j)
{
    uint32_t blk = mode_block();
    if (!blk || sim_g32(blk + SIM_IMG_MODE_NC_ANY) == 0)
        return 0;
    if (!row_bit(sim_g32(blk + SIM_IMG_MODE_NC + (i << 2)), j) &&
        !row_bit(sim_g32(blk + SIM_IMG_MODE_NC + (j << 2)), i))
        return 0;
    uint32_t ma = SIM_A(a), mb = SIM_A(b);
    sim_s32(ma + 0x514u, sim_g32(ma + 0x514u) | sim_srw(0x80000000u, j));
    sim_s32(mb + 0x514u, sim_g32(mb + 0x514u) | sim_srw(0x80000000u, i));
    return 1;
}

/* the call's answer: not 0 goes into both touching rows; the answer is given back as it was */
int32_t sim_rule_pair_touch(int32_t answer, uint32_t i, uint32_t j)
{
    uint32_t blk = mode_block();
    if (!blk || answer == 0)
        return answer;
    uint32_t ti = blk + SIM_IMG_MODE_TOUCH + (i << 2), tj = blk + SIM_IMG_MODE_TOUCH + (j << 2);
    sim_s32(ti, sim_g32(ti) | sim_srw(0x80000000u, j));                /* lis 0, 0x8000; srw 0, 0, 27 */
    sim_s32(tj, sim_g32(tj) | sim_srw(0x80000000u, i));
    return answer;
}

/* ---- mode_begin: fn_1_34924's entry, the countdown task ---- */
void sim_rule_mode_begin(void)
{
    uint32_t blk = mode_block();
    if (!blk || sim_g32(blk + SIM_IMG_MODE_RUNS) != 0)
        return;
    host_mode("mode_begin: the host's mode engine, game_start (memmap.HOST_MODE)");
}

/* ---- mode_rolls (fn_1_34924 0x34988), mode_monitors (fn_1_1049E0 0x104BFC): a rolling start ---- */
/* The window flag alone, after the mode test (no block test, as the image's two routines) */
int sim_rule_rolling(void)
{
    return sim_img_race_on() && (sim_g32(SIM_IMG_MODE_HUD_FLAGS) & SIM_IMG_MODE_ROLLING) != 0;
}

int sim_rule_monitors_turn(int stock) { return sim_rule_rolling() ? 1 : stock; }

/* ---- mode_speed: fn_1_236CC 0x23854, after the air drag ---- */
void sim_rule_mode_speed(void *machine)
{
    uint32_t m = SIM_A(machine);
    uint32_t blk = mode_block();
    if (!blk)
        return;
    uint32_t seat = (uint32_t)(int32_t)(int16_t)sim_g16(m + 4u);       /* lha 4, 4(30) */
    uint32_t rec = blk + seat * SIM_IMG_MODE_SEAT;                     /* mulli 4, 4, SEAT; add 4, 4, 12 */
    if (held(m, rec))
        hold(m, rec, 0);
    uint32_t mv = sim_img_modes() + seat * SIM_IMG_MODE_MOVE + SIM_IMG_MODE_MOVES;
    uint32_t kind = sim_g32(mv);
    if (kind == 0 || sim_g16(m + RESTORING) != 0 || (sim_g32(m) & NOT_HELD) != 0)
        return;
    if (kind == 1u) {                                                  /* a push: P += the move (fadds) */
        sim_sf(m + 0x94u, ppc_fadds(sim_gf(m + 0x94u), sim_gf(mv + 4u)));
        sim_sf(m + 0x98u, ppc_fadds(sim_gf(m + 0x98u), sim_gf(mv + 8u)));
        sim_sf(m + 0x9Cu, ppc_fadds(sim_gf(m + 0x9Cu), sim_gf(mv + 12u)));
    } else {                                                           /* a velocity: the words as they are */
        sim_s32(m + 0x94u, sim_g32(mv + 4u));
        sim_s32(m + 0x98u, sim_g32(mv + 8u));
        sim_s32(m + 0x9Cu, sim_g32(mv + 12u));
    }
}

/* ---- respawns: fn_1_32600 0x32628, the game's verdict: the rule's Restore bit, or in a race the machine's flag 0x1 */
uint32_t sim_rule_respawns(uint32_t rule_bit, void *machine)
{
    if (!sim_img_race_on())
        return rule_bit;
    return rule_bit | (sim_g32(SIM_A(machine)) & SIM_IMG_MACHINE_FLAG_RESTORE);
}

/* ---- mode_timer: fn_1_3A330 0x3A36C: under a mode's clock_limit the game's countdown is skipped ---- */
uint32_t sim_rule_mode_timer(uint32_t timed)
{
    if (!sim_img_race_on() || timed == 0)
        return timed;
    uint32_t blk = sim_img_modes();
    if (blk && sim_g32(blk + SIM_IMG_MODE_CLOCK) != 0)
        return 0;
    return timed;
}

/* ---- the combat values (sites_combat.py): the mode's live word, 0 the game's own ---- */
#define COMBAT(off) (SIM_IMG_MODE_COMBAT + (off))

/* the block when the word at `off` is not 0 (`guarded`), else 0 */
static uint32_t combat_on(uint32_t off)
{
    uint32_t blk = mode_block();
    return blk && sim_g32(blk + off) != 0 ? blk : 0u;
}

float sim_rule_combat_factor(float stock)
{
    uint32_t blk = combat_on(COMBAT(SIM_IMG_MODE_COMBAT_FACTOR));
    return blk ? sim_gf(blk + COMBAT(SIM_IMG_MODE_COMBAT_FACTOR)) : stock;
}

float sim_rule_combat_knock(float scale)
{
    uint32_t blk = combat_on(COMBAT(SIM_IMG_MODE_COMBAT_KNOCK));
    return blk ? ppc_fmuls(scale, sim_gf(blk + COMBAT(SIM_IMG_MODE_COMBAT_KNOCK))) : scale;  /* fmuls 31, 31, 0 */
}

float sim_rule_combat_wall(float damage)
{
    uint32_t blk = combat_on(COMBAT(SIM_IMG_MODE_COMBAT_WALL));
    return blk ? ppc_fmuls(damage, sim_gf(blk + COMBAT(SIM_IMG_MODE_COMBAT_WALL))) : damage;  /* fmuls 3, 3, 0 */
}

float sim_rule_combat_bounce(float e)
{
    uint32_t blk = combat_on(COMBAT(SIM_IMG_MODE_COMBAT_BOUNCE));
    if (!blk)
        return e;
    float b = sim_gf(blk + COMBAT(SIM_IMG_MODE_COMBAT_BOUNCE)), one = sim_gf(blk + COMBAT(SIM_IMG_MODE_COMBAT_ONE));
    return ppc_fadds(ppc_fmuls(ppc_fsubs(e, one), b), one);            /* fsubs 1, 1, 2; fmuls 1, 1, 0; fadds 1, 1, 2 */
}

void sim_rule_combat_spin(void *machine)
{
    uint32_t m = SIM_A(machine);
    if (combat_on(COMBAT(SIM_IMG_MODE_COMBAT_SPIN)))
        sim_s32(m, sim_g32(m) & ~SIM_IMG_MACHINE_FLAG_SPIN);
}

void sim_rule_combat_side(void *machine)
{
    uint32_t m = SIM_A(machine);
    if (combat_on(COMBAT(SIM_IMG_MODE_COMBAT_SIDE)))
        sim_s32(m, sim_g32(m) & ~SIM_IMG_MACHINE_FLAG_SIDE_ATTACK);
}

/* combat_immune_a/_b: the machine does not take the pair's damage (the compare's "equal": 0) */
int sim_rule_combat_immune(void *machine, int take)
{
    if (combat_on(COMBAT(SIM_IMG_MODE_COMBAT_IMMUNE)) && (sim_g32(SIM_A(machine)) & SIM_IMG_MACHINE_FLAG_SPIN))
        return 0;
    return take;
}

/* combat_cap: the image tells a contact's call (fn_1_239C4 0x245D8, 0x246C4) by the link register in the leaf
 * fn_1_24F10; here the two calls set this flag around themselves (rule-sites-mode.tsv), every other call has it 0.
 * The running thread's own (SIM_THREAD, sim_inst.h), as the link register is: the rollback worker steps on threads of
 * its own while the game's thread steps, and a call outside a contact on one must never see the other's contact (it
 * would take the mode's cap: other damage, a desync). Cleared at every step's start (sim_frame.c), so a step left in
 * the middle of a contact (a worker's job given up at a fault) leaves nothing for the thread's next step. */
static SIM_THREAD int contact_call;

void sim_rule_contact_clear(void) { contact_call = 0; }

void *sim_rule_contact_begin(void *machine)
{
    contact_call = 1;
    return machine;
}

int sim_rule_contact_end(int answer)
{
    contact_call = 0;
    return answer;
}

float sim_rule_combat_cap(float stock)
{
    uint32_t blk = mode_block();
    if (!blk)
        return stock;
    if (sim_g32(blk + SIM_IMG_MODE_NO_CAP) != 0)                       /* damage_cap off: every caller */
        return sim_gf(blk + SIM_IMG_MODE_NO_CAP);
    if (sim_g32(blk + COMBAT(SIM_IMG_MODE_COMBAT_CAP)) == 0 || !contact_call)
        return stock;
    return sim_gf(blk + COMBAT(SIM_IMG_MODE_COMBAT_CAP));
}

/* ---- the wreck's slide (sites_wreck.py), gated on the race block's RACE_WRECK_SLIDE ---- */
static int wreck_on(void) { return sim_img_race_on() && sim_img_race(SIM_IMG_RACE_WRECK_SLIDE) != 0; }

/* wreck_slide: fn_1_24A4C 0x24CB8, before fn_1_248C0(car, 1) */
void sim_rule_wreck_slide(void *machine)
{
    uint32_t m = SIM_A(machine);
    if (!wreck_on())
        return;
    uint32_t f = sim_g32(m);
    if (!(f & SIM_IMG_MACHINE_FLAG_RESTORE) || !(f & SIM_IMG_MACHINE_FLAG_BROKEN_DOWN) ||
        (f & SIM_IMG_MACHINE_FLAG_FINISHED) || sim_g16(m + RESTORING) != 0)
        return;
    if (sim_img_out(m, 0))                                             /* out without Restore: the restore starts */
        return;
    sim_s32(m, sim_g32(m) & ~SIM_IMG_MACHINE_FLAG_RESTORE);            /* racing: slides as without Restore */
}

/* wreck_step: fn_1_850C4 0x85260, around fn_1_24A4C(car): a machine that had flag 0x1 has it again after */
int32_t sim_rule_wreck_had(void *machine)
{
    return wreck_on() && (sim_g32(SIM_A(machine)) & SIM_IMG_MACHINE_FLAG_RESTORE) != 0;
}

void sim_rule_wreck_back(void *machine)
{
    uint32_t m = SIM_A(machine);
    sim_s32(m, sim_g32(m) | SIM_IMG_MACHINE_FLAG_RESTORE);
}
