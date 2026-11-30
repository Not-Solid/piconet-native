/* ppc_stcoli.c: stcoli.c's functions that exist only as assembly, in C (see ppc_rel.h). Written from the
 * functions' PowerPC instructions as the community decompilation's build disassembles them; no game bytes are in
 * this file. */
/* the game's own code: the arena's base read once a function (sim_mem.h SIM_BIAS) */
#define SIM_BIAS_ONCE 1
#include "ppc_rel.h"
#include "ppc_ops.h"
#include "ppc_mtx.h"

/* the functions these call: the decomp's C (stage 0) */
int16_t fn_1_7B054(void); /* the course */
/* ---- the memory rule (ppc_mem.h): main.rel's data at its retail addresses, every scalar read and written
 * big-endian. The vec3 arguments are retail memory too, and so are the local vec3s these functions pass to the
 * matrix library or a callee (a, b, d, p, keep: the callees read them big-endian), and the stack slots whose
 * address goes to fn_1_14F18 (t28, t24, t20). Their bytes are copied as they are (copy3: lwz / stw). ---- */
#define REL_RODATA_AT 0x80319D70u
#define REL_DATA_AT 0x80327C60u
#define REL_BSS_AT 0x803746A0u
#define COURSE_COLLISION (REL_BSS_AT + 0x3BE0u) /* lbl_1_bss_3BE0: the course's collision header (a guest pointer) */
#define MATH_SCRATCH 0x801A66CCu                 /* lbl_801A66CC (main.dol .sbss): a pointer to the maths scratch block */

PPC_INLINE uint32_t rd_u32(uint32_t ea) { return sim_ld32(PPC_AT(ea)); }
PPC_INLINE int32_t rd_s32(uint32_t ea) { return (int32_t)sim_ld32(PPC_AT(ea)); }
PPC_INLINE float rd_f(uint32_t ea) { return sim_ldf(PPC_AT(ea)); }
PPC_INLINE float rd_ps(uint32_t ea) { return ppc_psq_l((const float *)PPC_AT(ea)); }
PPC_INLINE int16_t rd_s16(uint32_t ea) { return (int16_t)sim_ld16(PPC_AT(ea)); }
PPC_INLINE uint16_t rd_u16(uint32_t ea) { return sim_ld16(PPC_AT(ea)); }
PPC_INLINE uint8_t rd_u8(uint32_t ea) { return sim_ld8(PPC_AT(ea)); }
PPC_INLINE void wr_u32(uint32_t ea, uint32_t v) { sim_st32(PPC_AT(ea), v); }
PPC_INLINE void wr_f(uint32_t ea, float v) { sim_stf(PPC_AT(ea), v); }
PPC_INLINE void wr_ps(uint32_t ea, float v) { ppc_psq_st((float *)PPC_AT(ea), v); }
/* a float of retail memory at a host pointer (an argument, a local vec3): lfs / stfs */
#define LDF(p) sim_ldf(p)
#define STF(p, v) sim_stf((p), (v))
/* lwz / stw of a vec3: the bits, untouched */
PPC_INLINE void copy3(void *dst, const void *src) { __builtin_memcpy(dst, src, 12); }

/* fn_1_163BC and fn_1_15578 were here until the decomp pin 15729eaa, fn_1_20A5C until d81aab3f0 (2026-11-22): the
 * decomp has their C, generated from it since. */
