/* Reference copy of the halation code as it was before the speed work (src/codec/halation.c at b2c6ca4), every name
 * prefixed ref_. test_codec_fast.c runs it next to the real code on random blocks: the fast code must give exactly the
 * same coefficients. Not used anywhere else. */
#ifndef REF_HALATION_H
#define REF_HALATION_H
#include <string.h>
#include "../../src/codec/jpegc.h"
#include "../../src/codec/fmath.h"
#define ref_HAL_LINE_MAX 1024
typedef struct {
    const jc_info *info;
    uint8_t *g;                 /* caller-provided, ref_hal_cells() entries: the ref_glow plane, 0..255, blurred in place */
    int bw, bh;                 /* luma block grid */
    int thr, rad, str_q8;       /* threshold 0..254, ref_box radius in blocks, strength * 256 */
    int rx, ry;                 /* luma blocks per chroma block, horizontally / vertically */
    int cbw, cbh;               /* chroma block grid */
    uint32_t seed;
} ref_hal_t;
#ifndef ref_EDGE_K
#define ref_EDGE_K 8
#endif
#ifndef ref_STD_NUM
#define ref_STD_NUM 1
#endif
/* peak estimate = mean + ref_STD_NUM/2 * block std; 1 matched the pixel reference best (0, 2 tried) */

size_t ref_hal_cells(const jc_info *in) { return (size_t)in->mcus_x * in->comp[0].h * in->mcus_y * in->comp[0].v; }

int ref_hal_init(ref_hal_t *h, const jc_info *in, uint8_t *plane, float strength, float threshold, float radius_px, uint32_t seed)
{
    if (in->ncomp != 3 || in->comp[1].h > in->comp[0].h || in->comp[1].v > in->comp[0].v ||
        in->comp[0].h % in->comp[1].h || in->comp[0].v % in->comp[1].v || in->comp[2].h != in->comp[1].h ||
        in->comp[2].v != in->comp[1].v)
        return JC_ERR_UNSUPPORTED;
    h->info = in; h->g = plane; h->seed = seed;
    h->bw = in->mcus_x * in->comp[0].h; h->bh = in->mcus_y * in->comp[0].v;
    if (h->bw > ref_HAL_LINE_MAX || h->bh > ref_HAL_LINE_MAX) return JC_ERR_UNSUPPORTED;
    h->rx = in->comp[0].h / in->comp[1].h; h->ry = in->comp[0].v / in->comp[1].v;
    h->cbw = h->bw / h->rx; h->cbh = h->bh / h->ry;
    h->thr = threshold < 0 ? 0 : threshold > 254 ? 254 : (int)threshold;
    h->str_q8 = (int)(strength * 256.f + 0.5f);
    float sb = radius_px / 8.f, w = fm_sqrt(4.f * sb * sb + 1.f);    /* 3 ref_box passes ~ gaussian of this sigma */
    h->rad = (int)((w - 1.f) / 2.f + 0.5f); if (h->rad < 1) h->rad = 1;
    return JC_OK;
}

/* Box blur of one line of len values (radius r, edges repeated): src -> dst, both of len entries. */
static void ref_box(const uint8_t *s, uint8_t *d, int len, int r)
{
    int32_t sum = 0; int w = 2 * r + 1;
    for (int i = -r; i <= r; i++) sum += s[i < 0 ? 0 : i >= len ? len - 1 : i];
    for (int i = 0; i < len; i++) {
        d[i] = (uint8_t)((sum + w / 2) / w);
        int a = i + r + 1, o = i - r;
        sum += s[a >= len ? len - 1 : a] - s[o < 0 ? 0 : o];
    }
}

static uint32_t ref_isqrt64(uint64_t v) { uint64_t r = 0, b = 1ull << 62; while (b > v) b >>= 2;
    while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; } return (uint32_t)r; }

int ref_hal_analyze(ref_hal_t *h, jc_work *w, jc_read rd, void *rctx)
{
    const jc_info *in = h->info; jc_dec *d = &w->dec; int16_t (*blk)[64] = w->blk;
    int rc = jc_parse_stream(w, rd, rctx);          /* re-reads the headers; w->info gets the same content */
    if (rc) return rc;
    if ((rc = jc_dec_init(d, in, &w->in))) return rc;
    const uint16_t *q = in->dqt[in->comp[0].tq];
    int span = 255 - h->thr;
    for (int my = 0; my < in->mcus_y; my++)
        for (int mx = 0; mx < in->mcus_x; mx++) {
            if ((rc = jc_dec_mcu(d, blk))) return rc;
            for (int i = 0; i < in->nblk; i++) {
                if (in->blk_comp[i]) continue;
                int bx = mx * in->comp[0].h + in->blk_dx[i], by = my * in->comp[0].v + in->blk_dy[i];
                uint64_t e2 = 0;
                for (int k = 1; k < 64; k++) { int64_t c = (int64_t)blk[i][k] * q[k]; e2 += (uint64_t)(c * c); }
                int hint = blk[i][0] * q[0] / 8 + 128 + (int)(ref_isqrt64(e2) * ref_STD_NUM / 16);   /* std = sqrt(e2)/8 */
                int ex = hint - h->thr; ex = ex < 0 ? 0 : ex > span ? span : ex;
                h->g[by * h->bw + bx] = (uint8_t)(ex * 255 / span);        /* 0..255 */
            }
        }
    /* in place, one line at a time through a small buffer */
    uint8_t line[ref_HAL_LINE_MAX], out[ref_HAL_LINE_MAX];
    for (int pass = 0; pass < 3; pass++) {
        for (int y = 0; y < h->bh; y++) { uint8_t *row = h->g + y * h->bw; ref_box(row, out, h->bw, h->rad); memcpy(row, out, (size_t)h->bw); }
        for (int x = 0; x < h->bw; x++) {
            for (int y = 0; y < h->bh; y++) line[y] = h->g[y * h->bw + x];
            ref_box(line, out, h->bh, h->rad);
            for (int y = 0; y < h->bh; y++) h->g[y * h->bw + x] = out[y];
        }
    }
    return JC_OK;
}

static int ref_cl(int v, int hi) { return v < 0 ? 0 : v >= hi ? hi - 1 : v; }

/* Glow at a block of component c (0 luma, 1/2 chroma), pixel levels in Q12. Chroma blocks average the luma blocks they cover. */
static int32_t ref_glow(const ref_hal_t *h, int c, int x, int y)
{
    if (!c) return ((int32_t)h->g[ref_cl(y, h->bh) * h->bw + ref_cl(x, h->bw)] << 4) * h->str_q8;   /* Q4 -> Q12 levels */
    x = ref_cl(x, h->cbw); y = ref_cl(y, h->cbh);
    int32_t s = 0;
    for (int j = 0; j < h->ry; j++) for (int i = 0; i < h->rx; i++) s += h->g[(y * h->ry + j) * h->bw + x * h->rx + i];
    return ((s << 4) / (h->rx * h->ry)) * h->str_q8;
}

static int64_t ref_fdiv(int64_t a, int64_t b) { int64_t q = a / b; return (a % b && ((a < 0) != (b < 0))) ? q - 1 : q; }

/* coefficient = n / (q << 20), rounded with a dither u in [0,1) given as r/256 */
static int ref_qround(int64_t n, int q, unsigned r)
{
    int64_t den = (int64_t)q << 20;
    return (int)ref_fdiv(n + (den * (2 * (int64_t)r + 1)) / 512, den);
}

static unsigned ref_hash8(uint32_t s, int x, int y, int c)
{
    uint32_t v = s ^ ((uint32_t)x * 0x9E3779B1u) ^ ((uint32_t)y * 0x85EBCA6Bu) ^ ((uint32_t)c * 0xC2B2AE35u);
    v ^= v >> 16; v *= 0x7feb352dU; v ^= v >> 15; v *= 0x846ca68bU; v ^= v >> 16;
    return v & 255;
}

/* Glow light, as RGB weights (1, .35, .05) in Q8 */
static const int ref_K_Q8[3] = { 256, 90, 13 };

static int64_t ref_clip255(int64_t v) { return v < 0 ? 0 : v > (255 << 12) ? (255 << 12) : v; }

/* Slope terms: the ref_glow ramps across the block; a ramp of s levels per pixel is coefficient -18.22 s,
 * and the neighbouring blocks' centres are 16 px apart. rho (Q8) scales it where clipping ate the ref_glow. */
static void ref_slope(const ref_hal_t *h, int c, int x, int y, int64_t w_q8, int rho_q8, int16_t *b, const uint16_t *q)
{
    int64_t dx = ref_glow(h, c, x + 1, y) - ref_glow(h, c, x - 1, y), dy = ref_glow(h, c, x, y + 1) - ref_glow(h, c, x, y - 1);
    dx = dx * w_q8 * rho_q8 >> 8; dy = dy * w_q8 * rho_q8 >> 8;
    int a = b[1] + ref_qround(-(dx * 1166 >> 10), q[1], ref_hash8(h->seed, x, y, c + 3));
    int e = b[2] + ref_qround(-(dy * 1166 >> 10), q[2], ref_hash8(h->seed, x, y, c + 6));
    b[1] = (int16_t)(a < -1023 ? -1023 : a > 1023 ? 1023 : a);
    b[2] = (int16_t)(e < -1023 ? -1023 : e > 1023 ? 1023 : e);
}

static void ref_dc_add(const ref_hal_t *h, int c, int x, int y, int16_t *b, const uint16_t *q, int64_t d_q12)
{
    int v = b[0] + ref_qround(d_q12 * 2048, q[0], ref_hash8(h->seed, x, y, c));   /* coefficient = 8 * level change */
    b[0] = (int16_t)(v < -2047 ? -2047 : v > 2047 ? 2047 : v);
}

/* Real decoders clip every sample to 0..255, so adding ref_glow to a bright block cannot raise its luma
 * but would still shift its chroma, turning white sky orange. We therefore add the ref_glow light to the
 * block's mean RGB, clip, convert back, and apply only the resulting change (block-mean clipping). */
void ref_hal_mcu(void *ctx, const jc_info *in, int mx, int my, int16_t blk[][64])
{
    const ref_hal_t *h = ctx;
    int ib = -1, ir = -1;
    for (int i = 0; i < in->nblk; i++) { if (in->blk_comp[i] == 1) ib = i; if (in->blk_comp[i] == 2) ir = i; }
    const uint16_t *qy = in->dqt[in->comp[0].tq], *qb = in->dqt[in->comp[1].tq], *qr = in->dqt[in->comp[2].tq];
    int64_t cb = blk[ib][0] * (int64_t)qb[0] * 512, cr = blk[ir][0] * (int64_t)qr[0] * 512;   /* centred Cb, Cr in Q12 */
    int64_t sdb = 0, sdr = 0; int n = 0, rb = 0;
    for (int i = 0; i < in->nblk; i++) {
        if (in->blk_comp[i]) continue;
        int x = mx * in->comp[0].h + in->blk_dx[i], y = my * in->comp[0].v + in->blk_dy[i];
        int64_t g = ref_glow(h, 0, x, y);                                       /* Q12 levels */
        int64_t yy = (blk[i][0] * (int64_t)qy[0] * 512) + (128 << 12);
        int64_t r0 = yy + (359 * cr >> 8), g0 = yy - (88 * cb >> 8) - (183 * cr >> 8), b0 = yy + (454 * cb >> 8);
        int64_t r0c = ref_clip255(r0), g0c = ref_clip255(g0), b0c = ref_clip255(b0);   /* how the decoder shows it now */
        int64_t r1 = ref_clip255(r0 + (g * ref_K_Q8[0] >> 8)), g1 = ref_clip255(g0 + (g * ref_K_Q8[1] >> 8)), b1 = ref_clip255(b0 + (g * ref_K_Q8[2] >> 8));
        int64_t y0 = (77 * r0c + 150 * g0c + 29 * b0c) >> 8, y1 = (77 * r1 + 150 * g1 + 29 * b1) >> 8;
        int64_t dy_ = y1 - y0;
        int64_t dcb = ((b1 - y1) * 144 >> 8) - ((b0c - y0) * 144 >> 8);     /* Cb = (B-Y)/1.772 */
        int64_t dcr = ((r1 - y1) * 183 >> 8) - ((r0c - y0) * 183 >> 8);     /* Cr = (R-Y)/1.402 */
        /* A block that holds an edge also holds already-white pixels that the decoder clips: a chroma shift would
         * tint them (stair-steps along bright edges). Fade the chroma change with the block's AC energy. */
        uint64_t e2 = 0;
        for (int k = 1; k < 64; k++) { int64_t c = (int64_t)blk[i][k] * qy[k]; e2 += (uint64_t)(c * c); }
        int edge = 256 - (int)(ref_isqrt64(e2) / 8 * ref_EDGE_K);       /* block std in levels * ref_EDGE_K */
        edge = edge < 0 ? 0 : edge;
        dcb = dcb * edge >> 8; dcr = dcr * edge >> 8;
        int64_t full = g * 131 >> 8;                                         /* luma gain with no clipping */
        int rho = full > 0 ? (int)(dy_ * 256 / full) : 0; rho = rho < 0 ? 0 : rho > 256 ? 256 : rho;
        ref_dc_add(h, 0, x, y, blk[i], qy, dy_);
        ref_slope(h, 0, x, y, 131, rho, blk[i], qy);
        sdb += dcb; sdr += dcr; rb += rho; n++;
    }
    int cx = mx * in->comp[1].h, cy = my * in->comp[1].v;
    if (n) {
        ref_dc_add(h, 1, cx, cy, blk[ib], qb, sdb / n); ref_dc_add(h, 2, cx, cy, blk[ir], qr, sdr / n);
        ref_slope(h, 1, cx, cy, -66, rb / n, blk[ib], qb); ref_slope(h, 2, cx, cy, 89, rb / n, blk[ir], qr);
    }
}

#endif
