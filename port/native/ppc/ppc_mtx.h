/* ppc_mtx.h: the game's hand-written math library (main.dol 0x8006D044..0x8006E5B4) in C.
 *
 * Retail wrote these in paired-single assembly; no C exists for them. Each function here is named
 * ppc_mtx_<the decomp's symbol> and gives, for the same inputs, the same bits as the recompiled game's body
 * (proven by the former ppc/test harness, removed 2026-12-07; now the exact gate and APP_MTX=check). mtxA and mtxB
 * are the two matrices in the locked cache (ppc_mem.h); a matrix is float[3][4].
 * Memory follows the memory rule (ppc_mem.h): matrices and vectors, wherever the pointers lead, are big-endian.
 *
 * Arguments the assembly narrows itself (frsp) are double here, so that a caller holding a double passes it
 * unrounded, as retail does; a float argument converts exactly.
 * Where the assembly leaves a second result in f2 the function returns a pair. */
#ifndef PPC_MTX_H
#define PPC_MTX_H
#include <stdint.h>
#include "ppc_mem.h"
#ifdef __cplusplus
extern "C" {
#endif

/* The library's tables in main.dol's data: sine (0x80132820, 0x4001 floats, a quarter turn), tangent (0x80142840,
 * 0x4001 floats), arc tangent (0x80152860, 0x2000 floats: pairs). The embedder sets these to host-order copies of
 * them, made once (stage 2's sim_step.c, mtx_tables): the one host-side buffer the library reads (ppc_mem.h).
 * Every other pointer argument of the library is retail memory, read and written big-endian. */
extern const float *ppc_mtx_sin_table, *ppc_mtx_tan_table, *ppc_mtx_atan_table;

typedef struct {
    float sin, cos;
} ppc_sincos_t;

/* square roots (frsqrte and two Newton steps) */
float ppc_mtx_lbl_8006D0B4(double x);                 /* sqrt(x); 0 for x <= 0 */
float ppc_mtx_lbl_8006D0E8(double x);                 /* 1/sqrt(x); +inf for x <= 0 */
float ppc_mtx_lbl_8006D118(float *root, double x);    /* *root = sqrt(x), returns 1/sqrt(x) */

/* angles: 0x10000 is a turn */
float ppc_mtx_lbl_8006D188(int32_t angle);                               /* sine */
void ppc_mtx_lbl_8006D1B8(int32_t angle, float *sin_cos);                /* sin_cos[0], sin_cos[1] */
void ppc_mtx_lbl_8006D1BC(int32_t angle, float *sin_out, float *cos_out);
ppc_sincos_t ppc_mtx_lbl_8006D1C4(int32_t angle);                        /* f1 = sine, f2 = cosine */
float ppc_mtx_lbl_8006D21C(int32_t angle);                               /* tangent */

/* arc functions: the angle sign-extended from 16 bits */
int32_t ppc_mtx_lbl_8006D24C(double y, double x);     /* atan2 */
int32_t ppc_mtx_lbl_8006D2AC(double x);               /* atan */
int32_t ppc_mtx_lbl_8006D3D0(float x);                /* asin */
int32_t ppc_mtx_lbl_8006D46C(float x);                /* acos */

/* vectors: float[3] */
float ppc_mtx_lbl_8006D534(const float *a, const float *b);                    /* cosine of the angle between a and b */
void ppc_mtx_lbl_8006D5A4(const float *a, const float *b, float *out, float t); /* out = a + t (b - a) */
void ppc_mtx_lbl_8006D5F0(const float *src, float *dst, float len);            /* dst = src at length len */
float ppc_mtx_lbl_8006D668(float *v);                                          /* normalise in place; the length */
float ppc_mtx_lbl_8006D6FC(const float *a, const float *b);                    /* as D534, no class test */

/* matrices: float[12], three rows of four */
void ppc_mtx_lbl_8006D758(void);                              /* mtxA = identity */
void ppc_mtx_lbl_8006D784(float *m);                          /* m = identity */
void ppc_mtx_lbl_8006D7B0(void);                              /* mtxA 3x3 = identity */
void ppc_mtx_lbl_8006D7DC(const float *v);                    /* mtxA = translation */
void ppc_mtx_lbl_8006D7F4(float x, float y, float z);
void ppc_mtx_lbl_8006D848(float s);                           /* mtxA = scale */
void ppc_mtx_lbl_8006D860(float x, float y, float z);
void ppc_mtx_lbl_8006D890(int32_t angle);                     /* mtxA = rotation about X */
void ppc_mtx_lbl_8006D89C(float sin, float cos);
void ppc_mtx_lbl_8006D8D8(int32_t angle);                     /* about Y */
void ppc_mtx_lbl_8006D8E4(float sin, float cos);
void ppc_mtx_lbl_8006D91C(int32_t angle);                     /* about Z */
void ppc_mtx_lbl_8006D95C(int32_t angle);                     /* mtxA 3x3 = rotation about Y */
void ppc_mtx_lbl_8006D998(int32_t angle);                     /* mtxA 3x3 = rotation about Z */
void ppc_mtx_lbl_8006D9D8(const float *v);                    /* mtxA = mtxB * translation */
void ppc_mtx_lbl_8006D9E8(float x, float y, float z);
void ppc_mtx_lbl_8006DA50(void);                              /* mtxA's columns to unit length */
void ppc_mtx_lbl_8006DAEC(void);                              /* push mtxA */
void ppc_mtx_lbl_8006DB30(void);                              /* pop mtxA */
void ppc_mtx_lbl_8006DB74(float *m);                          /* m = mtxA */
void ppc_mtx_lbl_8006DBAC(const float *m);                    /* mtxA = m */
void ppc_mtx_lbl_8006DBE4(void);                              /* mtxA = the stack's top */
void ppc_mtx_lbl_8006DC20(void);                              /* drop the stack's top */
void ppc_mtx_lbl_8006DC34(float *m);                          /* m 3x3 = mtxA 3x3 */
void ppc_mtx_lbl_8006DC6C(const float *m);                    /* mtxA 3x3 = m 3x3 */
void ppc_mtx_lbl_8006DCA4(void);                              /* mtxA = mtxB */
void ppc_mtx_lbl_8006DCDC(void);                              /* mtxB = mtxA */
void ppc_mtx_lbl_8006DD14(const float *src, float *dst);      /* dst = src */
void ppc_mtx_lbl_8006DD48(const float *src, float *dst);      /* dst 3x3 = src 3x3 */
void ppc_mtx_lbl_8006DD7C(void);                              /* mtxA = inverse */
void ppc_mtx_lbl_8006DF44(void);                              /* mtxA = rigid inverse */
void ppc_mtx_lbl_8006DFC4(const float *m);                    /* mtxA = mtxA * m */
void ppc_mtx_lbl_8006DFD8(const float *m);                    /* mtxA = m * mtxA */
void ppc_mtx_lbl_8006DFE8(const float *m);                    /* mtxA = mtxB * m */
void ppc_mtx_lbl_8006DFFC(const float *l, const float *r, float *dst); /* dst = l * r */
void ppc_mtx_lbl_8006E0A4(const float *v);                    /* mtxA = mtxA * translation */
void ppc_mtx_lbl_8006E0B4(float x, float y, float z);
void ppc_mtx_lbl_8006E0C8(const float *v);                    /* by -v */
void ppc_mtx_lbl_8006E0D8(float x, float y, float z);
void ppc_mtx_lbl_8006E13C(const float *v);                    /* mtxA = mtxA * scale */
void ppc_mtx_lbl_8006E14C(float s);
void ppc_mtx_lbl_8006E15C(float x, float y, float z);
void ppc_mtx_lbl_8006E1B0(const float *src, float *dst);      /* dst = mtxA * point */
void ppc_mtx_lbl_8006E1C0(const float *src, float *dst);      /* dst = mtxA * direction */
void ppc_mtx_lbl_8006E1D8(float *dst, float x, float y, float z);
void ppc_mtx_lbl_8006E1F0(float *dst, float x, float y, float z);
void ppc_mtx_fn_8006E250(const float *src, float *dst);       /* dst = point in mtxA's frame */
void ppc_mtx_fn_8006E294(float *dst);                         /* dst = the origin in mtxA's frame */
void ppc_mtx_fn_8006E2B0(const float *src, float *dst);       /* dst = direction in mtxA's frame */
void ppc_mtx_lbl_8006E2C0(float *dst, float x, float y, float z);
void ppc_mtx_mathutil_mtxA_rotate_x(int32_t angle);           /* mtxA = mtxA * rotation */
void ppc_mtx_mathutil_mtxA_rotate_y(int32_t angle);
void ppc_mtx_mathutil_mtxA_rotate_z(int32_t angle);
/* the rotations' second entries (0x8006E330, 0x8006E430), after the sine and cosine: the decomp's
 * mathutil_mtxA_rotate_x/z__fzgx_offset_C */
void ppc_mtx_mathutil_mtxA_rotate_x__fzgx_offset_C(float sin, float cos);
void ppc_mtx_mathutil_mtxA_rotate_z__fzgx_offset_C(float sin, float cos);
void ppc_mtx_mathutil_quat_mult(float *dst, const float *a, const float *b);
void ppc_mtx_mathutil_mtxA_from_quat(const float *q);          /* mtxA = rotation of a unit quaternion */

#ifdef __cplusplus
}
#endif
#endif
