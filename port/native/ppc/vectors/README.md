# Float vectors: measurements of the old program's outputs

Black-box test data for `gekko_fp.h` and the ppc fused single operations. Every file is a **measurement of the outputs
of the program as it was at rel-073 8aa350c2** (inputs chosen, the old code run, its outputs written down), recorded by
cut-1 on 2026-12-06. They say nothing about how the old code computed anything. A replacement must give the same
bits on every row.

Format: TSV, hexadecimal bit patterns (doubles 16 digits, singles 8), `#` lines are comments; each file's header says
its columns and how its inputs were chosen (random rows: splitmix64 with the seed named there).

| File | Function (what it is) | Rows here |
|---|---|---|
| `frsqrte_index.tsv` | frsqrte: every value of the bits the estimate reads (16 bits: the exponent's lowest bit and the top 15 of the fraction) | 65,536 |
| `frsqrte_special.tsv` | frsqrte: zeros, denormals, infinities, NaNs, negatives, every exponent | 6,233 |
| `frsqrte_random.tsv` | frsqrte: random doubles | 20,000 |
| `fres_index.tsv` | fres: every value of the top 15 fraction bits | 32,768 |
| `fres_special.tsv`, `fres_random.tsv` | fres: as frsqrte's | 6,233 + 20,000 |
| `round25.tsv` | the multiplier rounded to 25 bits | 26,000 |
| `fmadds_d.tsv` | ppc_fmadds_d / ppc_fmsubs_d (doubles in, single out, the sim's mode: flush to zero) | 34,096 |
| `fmadds_single.tsv` | ppc_fmadds_slow (singles in, single out, the sim's mode) | 32,000 |
| `singlefma_mode.tsv` | the mode interpreter's once-rounded single fused multiply-add (IEEE mode, denormals kept) | 40,000 |
| `mtx/mtx.tsv` | the matrix library (ppc_mtx.c), every entry: hashes of 20,000 calls each, recorded from the x86-64-v3 fast paths (mtx/mtx_check.c; L-ARM.3) | 76 |
| `gamesqrt.tsv` | GameSqrt (port/core and fzmode), plus a hash over all 2^32 inputs | 65,553 |

The full sets (about 62 MB: 200,000 random rows per estimate, 204,096 / 236,555 / 250,000 fused rows, 196,620 GameSqrt rows)
are in the cut-1 out folder named in SPEC-float.md; these files are their first rows.

The estimates' data: `frsqrte_index.tsv` and `fres_index.tsv` are COMPLETE: the processor's estimate outputs for
every value of the input bits each estimate depends on, recorded from the current program. They are facts of the
processor (they must stay bit-identical: races, old replays), given as black-box data: a replacement builds its own
table, in its own layout, from these rows, and its own code around it from the processor's documented behaviour and
IEEE 754 (SPEC-float.md). The other files are the check.
