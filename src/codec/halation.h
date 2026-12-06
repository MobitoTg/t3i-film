/*
 * halation: film halation (a soft warm glow around bright areas) done on the DCT DC values.
 * Pass 1 (hal_analyze) decodes the file once and keeps one number per 8x8 luma block, a bright-
 * area estimate from the block's DC plus AC energy. That small plane is thresholded and blurred.
 * Pass 2 (hal_mcu, a jc_mcu_cb) adds the glow to each block's luma, Cb and Cr DC, plus the glow's
 * local slope into the first horizontal/vertical AC coefficients, so there are no 8x8 steps.
 * Integer per-block math, deterministic (the DC rounding dither is hashed from block position).
 * Memory: one uint8 plane of hal_cells() entries (280 KB for 18 MP) plus about 2 KB of line buffers on the stack.
 */
#ifndef HALATION_H
#define HALATION_H
#include "jpegc.h"

typedef struct {
    const jc_info *info;
    uint8_t *g;                 /* caller-provided, hal_cells() entries: the glow plane, 0..255, blurred in place */
    int bw, bh;                 /* luma block grid */
    int thr, rad, str_q8;       /* threshold 0..254, box radius in blocks, strength * 256 */
    int rx, ry;                 /* luma blocks per chroma block, horizontally / vertically */
    int cbw, cbh;               /* chroma block grid */
    int cshift;                 /* log2(rx*ry) when that is a power of two, else -1 */
    uint32_t box_m;             /* reciprocal of the box window (2*rad+1) for the blur */
    uint32_t seed;
} hal_t;

#define HAL_LINE_MAX 1024       /* longest block row or column the in-place blur handles (5184 px = 648 blocks)  */
size_t hal_cells(const jc_info *info);
/* strength: glow amount (1.0 = excess brightness above the threshold comes back as that many levels,
 * after blurring); threshold: luma level 0..254 where glow starts; radius_px: blur sigma in pixels. */
int hal_init(hal_t *h, const jc_info *info, uint8_t *plane,
             float strength, float threshold, float radius_px, uint32_t seed);
/* Pass 1: decode only, then blur. w is scratch (it will be re-parsed: pass &w->info to hal_init) and rd/rctx a
 * FRESH reader at the start of the file. */
int hal_analyze(hal_t *h, jc_work *w, jc_read rd, void *rctx);
void hal_mcu(void *ctx, const jc_info *info, int mx, int my, int16_t blk[][64]);

#endif
