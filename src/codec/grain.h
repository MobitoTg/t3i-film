/*
 * grain: luma film grain added directly to quantized DCT coefficients (jc_mcu_cb compatible).
 * Setup uses float once; the per-MCU path is integer only (the camera's ARM has no FPU).
 * Deterministic: each 8x8 block is seeded from (seed, block x, block y), so the result does not
 * depend on processing order and a resumed run reproduces the same grain.
 */
#ifndef GRAIN_H
#define GRAIN_H
#include "jpegc.h"

typedef struct {
    uint32_t seed;
    int32_t sig[64];        /* per zigzag coefficient: std dev in quantized units, Q24 / Irwin-Hall std */
    int32_t quiet[64];      /* C = (2^31-1)/|sig| (capped): |r * tone weight| <= C rounds to no change */
    int kmax;               /* last zigzag index with non-zero sigma */
    int dc_q;               /* luma DC quantizer, to read the block's tone from its DC */
    int16_t lim_dc, lim_ac;
} grain_t;

/* strength: std dev of the grain in 8-bit pixel levels (about 2 subtle, 5 clear, 10 heavy).
 * size: 1.0 = finest the quantizer allows, larger = clumpier (softer, lower-frequency) grain. */
void grain_init(grain_t *g, const jc_info *info, uint32_t seed, float strength, float size);
void grain_mcu(void *ctx, const jc_info *info, int mx, int my, int16_t blk[][64]);

#endif
