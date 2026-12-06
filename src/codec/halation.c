#include <string.h>
#include "fmath.h"
#include "halation.h"

#ifndef EDGE_K
#define EDGE_K 8
#endif
/* Peak estimate of a block = mean + 1/2 * block std (the DC plus half the AC standard deviation): matched the pixel
 * reference best (0 and 2 were tried). */

size_t hal_cells(const jc_info *in) { return (size_t)in->mcus_x * in->comp[0].h * in->mcus_y * in->comp[0].v; }

int hal_init(hal_t *h, const jc_info *in, uint8_t *plane, float strength, float threshold, float radius_px, uint32_t seed)
{
    if (in->ncomp != 3 || in->comp[1].h > in->comp[0].h || in->comp[1].v > in->comp[0].v ||
        in->comp[0].h % in->comp[1].h || in->comp[0].v % in->comp[1].v || in->comp[2].h != in->comp[1].h ||
        in->comp[2].v != in->comp[1].v)
        return JC_ERR_UNSUPPORTED;
    h->info = in; h->g = plane; h->seed = seed;
    h->bw = in->mcus_x * in->comp[0].h; h->bh = in->mcus_y * in->comp[0].v;
    if (h->bw > HAL_LINE_MAX || h->bh > HAL_LINE_MAX) return JC_ERR_UNSUPPORTED;
    h->rx = in->comp[0].h / in->comp[1].h; h->ry = in->comp[0].v / in->comp[1].v;
    h->cbw = h->bw / h->rx; h->cbh = h->bh / h->ry;
    int n = h->rx * h->ry; h->cshift = -1;
    for (int k = 0; k < 4; k++) if (n == 1 << k) h->cshift = k;
    h->thr = threshold < 0 ? 0 : threshold > 254 ? 254 : (int)threshold;
    /* the glow arithmetic is 32-bit: strength is capped at 128 (the useful range is 0..1) */
    h->str_q8 = strength > 128.f ? 128 * 256 : strength < -128.f ? -128 * 256 : (int)(strength * 256.f + 0.5f);
    float sb = radius_px / 8.f, w = fm_sqrt(4.f * sb * sb + 1.f);    /* 3 box passes ~ gaussian of this sigma */
    h->rad = (int)((w - 1.f) / 2.f + 0.5f); if (h->rad < 1) h->rad = 1;
    if (h->rad > 127) h->rad = 127;                                   /* window <= 255 keeps the reciprocal exact */
    h->box_m = (uint32_t)(0x100000000ull / (uint32_t)(2 * h->rad + 1)) + 1;
    return JC_OK;
}

/* Box blur of one line of len values (radius r, edges repeated): src -> dst, both of len entries. Window w = 2r+1,
 * result (sum + w/2) / w by multiplying with the reciprocal m (exact for sums below 2^24 and w <= 255). The two edge
 * clamps are only needed near the ends, so the line is walked in three stretches with them compiled in or out. */
static inline __attribute__((always_inline))
void box_seg(const uint8_t *s, uint8_t *d, int i0, int i1, int r, int len, uint32_t m, int32_t *sum, int in_clamp, int out_clamp)
{
    int32_t t = *sum;                                                  /* rounding term w/2 = r */
    uint8_t s0 = s[0], sl = s[len - 1];
    for (int i = i0; i < i1; i++) {
        d[i] = (uint8_t)(((uint64_t)((uint32_t)t + (uint32_t)r) * m) >> 32);
        t += (in_clamp ? sl : s[i + r + 1]) - (out_clamp ? s0 : s[i - r]);
    }
    *sum = t;
}

static void box(const uint8_t *s, uint8_t *d, int len, int r, uint32_t m)
{
    int32_t sum = 0;
    for (int i = -r; i <= r; i++) sum += s[i < 0 ? 0 : i >= len ? len - 1 : i];
    int a = r, b = len - r - 1; if (b < 0) b = 0;                      /* from a on the outgoing sample is real, from b on the incoming one is clamped */
    int lo = a < b ? a : b, hi = a < b ? b : a;
    if (lo > len) lo = len;
    if (hi > len) hi = len;
    box_seg(s, d, 0, lo, r, len, m, &sum, 0, 1);
    if (a < b) box_seg(s, d, lo, hi, r, len, m, &sum, 0, 0);
    else       box_seg(s, d, lo, hi, r, len, m, &sum, 1, 1);
    box_seg(s, d, hi, len, r, len, m, &sum, 1, 0);
}

static uint32_t isqrt64(uint64_t v) { uint64_t r = 0, b = 1ull << 62; while (b > v) b >>= 2;
    while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; } return (uint32_t)r; }

/* floor(sqrt(v)) */
static uint32_t isqrt32(uint32_t v)
{
    if (!v) return 0;
    uint32_t r = 0, b = 1u << ((31 - __builtin_clz(v)) & ~1);
    while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; }
    return r;
}

int hal_analyze(hal_t *h, jc_work *w, jc_read rd, void *rctx)
{
    const jc_info *in = h->info; jc_dec *d = &w->dec;
    int rc = jc_parse_stream(w, rd, rctx);          /* re-reads the headers; w->info gets the same content */
    if (rc) return rc;
    if ((rc = jc_dec_init(d, in, &w->in))) return rc;
    const int q0 = in->dqt[in->comp[0].tq][0];
    const int span = 255 - h->thr, thr = h->thr;
    uint8_t lut[256];                               /* excess above the threshold -> 0..255, without a division per block */
    for (int i = 0; i <= span; i++) lut[i] = (uint8_t)(i * 255 / span);
    for (int my = 0; my < in->mcus_y; my++)
        for (int mx = 0; mx < in->mcus_x; mx++) {
            if ((rc = jc_dec_mcu_scan(d))) return rc;
            for (int i = 0; i < in->nblk; i++) {
                if (in->blk_comp[i]) continue;
                int bx = mx * in->comp[0].h + in->blk_dx[i], by = my * in->comp[0].v + in->blk_dy[i];
                int base = d->dcv[i] * q0 / 8 + 128;                      /* block mean */
                uint64_t m = in->e2[i] >> 8;                               /* peak = mean + std/2, std = sqrt(e2)/8: sqrt(e2)/16 = sqrt(e2 >> 8) */
                int ex, need = thr + 1 - base;                             /* excess >= 1 needs sqrt(m) >= need */
                if (base >= thr + span) ex = span;
                else if (need > 0 && m < (uint64_t)need * (uint64_t)need) ex = 0;
                else {
                    ex = base + (int)(m > 0xFFFFFFFFu ? isqrt64(m) : isqrt32((uint32_t)m)) - thr;
                    ex = ex < 0 ? 0 : ex > span ? span : ex;
                }
                h->g[by * h->bw + bx] = lut[ex];                            /* 0..255 */
            }
        }
    /* in place, one line at a time through a small buffer */
    uint8_t line[HAL_LINE_MAX], out[HAL_LINE_MAX];
    for (int pass = 0; pass < 3; pass++) {
        for (int y = 0; y < h->bh; y++) { uint8_t *row = h->g + y * h->bw; box(row, out, h->bw, h->rad, h->box_m); memcpy(row, out, (size_t)h->bw); }
        for (int x = 0; x < h->bw; x++) {
            for (int y = 0; y < h->bh; y++) line[y] = h->g[y * h->bw + x];
            box(line, out, h->bh, h->rad, h->box_m);
            for (int y = 0; y < h->bh; y++) h->g[y * h->bw + x] = out[y];
        }
    }
    return JC_OK;
}

static int cl(int v, int hi) { return v < 0 ? 0 : v >= hi ? hi - 1 : v; }

/* (a * b) >> sh through one 32x32 -> 64 multiply: the wide intermediate without 64-bit variables */
static inline int32_t mul_sh(int32_t a, int32_t b, int sh) { return (int32_t)(((int64_t)a * b) >> sh); }

/* Glow at a block of component c (0 luma, 1/2 chroma), pixel levels in Q12. Chroma blocks average the luma blocks they cover. */
static int32_t glow(const hal_t *h, int c, int x, int y)
{
    if (!c) return ((int32_t)h->g[cl(y, h->bh) * h->bw + cl(x, h->bw)] << 4) * h->str_q8;   /* Q4 -> Q12 levels */
    x = cl(x, h->cbw); y = cl(y, h->cbh);
    int32_t s = 0;
    for (int j = 0; j < h->ry; j++) for (int i = 0; i < h->rx; i++) s += h->g[(y * h->ry + j) * h->bw + x * h->rx + i];
    return (h->cshift >= 0 ? (s << 4) >> h->cshift : (s << 4) / (h->rx * h->ry)) * h->str_q8;
}

/* floor(x / (q * 512)) for q >= 1 */
static inline int32_t qdiv(int32_t x, int q)
{
    int32_t d = q << 9, t = x / d;
    return (x % d < 0) ? t - 1 : t;
}

/* The coefficient change for a Q12 level change n >> 11 (n in units of 1/2^11 Q12 levels... see below), dithered: this is
 * floor((n + den * (2r + 1) / 512) / den) with den = q << 20 and r the hashed dither in 0..255, which simplifies to
 * floor(((n >> 11) + q * (2r + 1)) / (q << 9)) because den / 512 = q << 11 (the shift floors, so it is exact). */
static inline int32_t qround(int32_t n_sh11, int q, unsigned r) { return qdiv(n_sh11 + q * (int32_t)(2 * r + 1), q); }

static unsigned hash8(uint32_t s, int x, int y, int c)
{
    uint32_t v = s ^ ((uint32_t)x * 0x9E3779B1u) ^ ((uint32_t)y * 0x85EBCA6Bu) ^ ((uint32_t)c * 0xC2B2AE35u);
    v ^= v >> 16; v *= 0x7feb352dU; v ^= v >> 15; v *= 0x846ca68bU; v ^= v >> 16;
    return v & 255;
}

#define CLIP_HI (255 << 12)
static inline int32_t clip255(int32_t v) { return v < 0 ? 0 : v > CLIP_HI ? CLIP_HI : v; }
static inline int c11(int v) { return v < -2047 ? -2047 : v > 2047 ? 2047 : v; }

/* Slope terms: the glow ramps across the block; a ramp of s levels per pixel is coefficient -18.22 s,
 * and the neighbouring blocks' centres are 16 px apart. rho (Q8) scales it where clipping ate the glow. */
static void slope(const hal_t *h, int c, int x, int y, int w_q8, int rho_q8, int16_t *b, const uint16_t *q)
{
    int64_t wr = w_q8 * rho_q8;
    int64_t dx = ((int64_t)(glow(h, c, x + 1, y) - glow(h, c, x - 1, y)) * wr) >> 8;
    int64_t dy = ((int64_t)(glow(h, c, x, y + 1) - glow(h, c, x, y - 1)) * wr) >> 8;
    int a = b[1] + qround((int32_t)(-(dx * 1166 >> 10) >> 11), q[1], hash8(h->seed, x, y, c + 3));
    int e = b[2] + qround((int32_t)(-(dy * 1166 >> 10) >> 11), q[2], hash8(h->seed, x, y, c + 6));
    b[1] = (int16_t)(a < -1023 ? -1023 : a > 1023 ? 1023 : a);
    b[2] = (int16_t)(e < -1023 ? -1023 : e > 1023 ? 1023 : e);
}

/* d_q12: level change in Q12; the coefficient is 8 x the level change, so the shifted numerator is d_q12 itself */
static void dc_add(const hal_t *h, int c, int x, int y, int16_t *b, const uint16_t *q, int32_t d_q12)
{
    int v = b[0] + qround(d_q12, q[0], hash8(h->seed, x, y, c));
    b[0] = (int16_t)(v < -2047 ? -2047 : v > 2047 ? 2047 : v);
}

/* Nothing in this MCU's neighbourhood glows: every term below is exactly zero (the dither alone never moves a zero
 * change), so the block is left as it is. Covers the luma blocks, their slope neighbours and the chroma neighbours. */
static int dark(const hal_t *h, int mx, int my, const jc_info *in)
{
    int x0 = mx * in->comp[0].h - 1, x1 = x0 + in->comp[0].h + 1, y0 = my * in->comp[0].v - 1, y1 = y0 + in->comp[0].v + 1;
    int cx = mx * in->comp[1].h, cy = my * in->comp[1].v;
    int cx0 = (cx - 1) * h->rx, cx1 = (cx + 1) * h->rx + h->rx - 1, cy0 = (cy - 1) * h->ry, cy1 = (cy + 1) * h->ry + h->ry - 1;
    if (cx0 < x0) x0 = cx0;
    if (cx1 > x1) x1 = cx1;
    if (cy0 < y0) y0 = cy0;
    if (cy1 > y1) y1 = cy1;
    x0 = cl(x0, h->bw); x1 = cl(x1, h->bw); y0 = cl(y0, h->bh); y1 = cl(y1, h->bh);
    for (int y = y0; y <= y1; y++) {
        const uint8_t *r = h->g + y * h->bw;
        for (int x = x0; x <= x1; x++) if (r[x]) return 0;
    }
    return 1;
}

/* Real decoders clip every sample to 0..255, so adding glow to a bright block cannot raise its luma
 * but would still shift its chroma, turning white sky orange. We therefore add the glow light to the
 * block's mean RGB, clip, convert back, and apply only the resulting change (block-mean clipping). */
void hal_mcu(void *ctx, const jc_info *in, int mx, int my, int16_t blk[][64])
{
    const hal_t *h = ctx;
    if (dark(h, mx, my, in)) return;
    int ib = -1, ir = -1;
    for (int i = 0; i < in->nblk; i++) { if (in->blk_comp[i] == 1) ib = i; if (in->blk_comp[i] == 2) ir = i; }
    const uint16_t *qy = in->dqt[in->comp[0].tq], *qb = in->dqt[in->comp[1].tq], *qr = in->dqt[in->comp[2].tq];
    int32_t cb = c11(blk[ib][0]) * (int32_t)qb[0] * 512, cr = c11(blk[ir][0]) * (int32_t)qr[0] * 512;   /* centred Cb, Cr in Q12 */
    int32_t sdb = 0, sdr = 0; int n = 0, rb = 0;
    for (int i = 0; i < in->nblk; i++) {
        if (in->blk_comp[i]) continue;
        int x = mx * in->comp[0].h + in->blk_dx[i], y = my * in->comp[0].v + in->blk_dy[i];
        int32_t g = glow(h, 0, x, y);                                       /* Q12 levels */
        int32_t yy = c11(blk[i][0]) * (int32_t)qy[0] * 512 + (128 << 12);
        int32_t r0 = yy + mul_sh(359, cr, 8), g0 = yy - mul_sh(88, cb, 8) - mul_sh(183, cr, 8), b0 = yy + mul_sh(454, cb, 8);
        int32_t r0c = clip255(r0), g0c = clip255(g0), b0c = clip255(b0);   /* how the decoder shows it now */
        int32_t r1 = clip255(r0 + g), g1 = clip255(g0 + mul_sh(g, 90, 8)), b1 = clip255(b0 + mul_sh(g, 13, 8));   /* light weights 1 : .35 : .05 */
        int32_t y0 = (77 * r0c + 150 * g0c + 29 * b0c) >> 8, y1 = (77 * r1 + 150 * g1 + 29 * b1) >> 8;
        int32_t dy_ = y1 - y0;
        int32_t dcb = (((b1 - y1) * 144) >> 8) - (((b0c - y0) * 144) >> 8);     /* Cb = (B-Y)/1.772 */
        int32_t dcr = (((r1 - y1) * 183) >> 8) - (((r0c - y0) * 183) >> 8);     /* Cr = (R-Y)/1.402 */
        /* A block that holds an edge also holds already-white pixels that the decoder clips: a chroma shift would
         * tint them (stair-steps along bright edges). Fade the chroma change with the block's AC energy:
         * edge = 256 - block std in levels * EDGE_K, where std = sqrt(e2) / 8 = sqrt(e2 >> 6), e2 from the decoder. */
        uint64_t m = in->e2[i] >> 6;
        int edge = 0;
        if (m < (uint64_t)((256 + EDGE_K - 1) / EDGE_K) * ((256 + EDGE_K - 1) / EDGE_K)) edge = 256 - (int)isqrt32((uint32_t)m) * EDGE_K;
        if (edge < 0) edge = 0;
        dcb = dcb * edge >> 8; dcr = dcr * edge >> 8;
        int32_t full = mul_sh(g, 131, 8);                                    /* luma gain with no clipping */
        int rho = 0;
        if (full > 0 && dy_ > 0) rho = dy_ >= full ? 256 : dy_ * 256 / full;
        dc_add(h, 0, x, y, blk[i], qy, dy_);
        slope(h, 0, x, y, 131, rho, blk[i], qy);
        sdb += dcb; sdr += dcr; rb += rho; n++;
    }
    int cx = mx * in->comp[1].h, cy = my * in->comp[1].v;
    if (n) {
        if (n == 2) { sdb = (sdb + (sdb < 0)) >> 1; sdr = (sdr + (sdr < 0)) >> 1; rb = rb >> 1; }   /* C division: toward zero */
        else { sdb /= n; sdr /= n; rb /= n; }
        dc_add(h, 1, cx, cy, blk[ib], qb, sdb); dc_add(h, 2, cx, cy, blk[ir], qr, sdr);
        slope(h, 1, cx, cy, -66, rb, blk[ib], qb); slope(h, 2, cx, cy, 89, rb, blk[ir], qr);
    }
}
