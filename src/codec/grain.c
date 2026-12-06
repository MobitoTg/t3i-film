#include "fmath.h"
#include "grain.h"

void grain_init(grain_t *g, const jc_info *info, uint32_t seed, float strength, float size)
{
    const uint16_t *q = info->dqt[info->comp[0].tq];
    if (size < 1.f) size = 1.f;
    float k = (size - 1.f) * 0.35f, amp = fm_sqrt(size);
    g->seed = seed; g->kmax = 0; g->dc_q = q[0];
    g->lim_dc = 2047; g->lim_ac = 1023;
    for (int z = 0; z < 64; z++) {
        int n = jc_zigzag[z], u = n & 7, v = n >> 3;        /* orthonormal DCT: pixel std == coefficient std */
        float r2 = (float)(u * u + v * v);
        float w = amp * fm_exp_neg(0.5f * k * k * r2);
        if (z == 0) w *= 0.5f;                              /* block-to-block brightness jitter: keep modest */
        float sq = strength * w / (float)q[z];              /* in quantized units */
        float sg = sq * (float)(1 << 24) / 147.8f;                  /* 147.8 = std of sum of 4 bytes */
        g->sig[z] = (int32_t)(sg + 0.5f);
        /* |noise| <= 510 and the tone weight <= 256: below this the rounded change is always 0, so those coefficients
         * need neither noise nor a clamp (same result as computing them) */
        if (g->sig[z] >= 16449) g->kmax = z;
        {   /* |r * tw| <= 510 * 256 < 2^18: a larger C means the same as 2^18 */
            int32_t a = g->sig[z] < 0 ? -g->sig[z] : g->sig[z];
            int32_t c = a ? (int32_t)(2147483647 / a) : 0x3FFFF;
            g->quiet[z] = c > 0x3FFFF ? 0x3FFFF : c;
        }
    }
}

static uint32_t mix(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return x;
}

static void grain_block(const grain_t *g, int bx, int by, int16_t *b)
{
    uint32_t s = mix(g->seed ^ mix((uint32_t)bx * 0x9E3779B1u + (uint32_t)by * 0x85EBCA6Bu + 1u));
    if (!s) s = 1;
    /* film grain is strongest in the midtones: scale by 4p(1-p) with a floor */
    int p = b[0] * g->dc_q / 8 + 128;
    p = p < 0 ? 0 : p > 255 ? 255 : p;
    int tw = 90 + (4 * p * (255 - p) / 255) * 166 / 255;    /* 90..256 */
    for (int z = 0; z <= g->kmax; z++) {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;            /* xorshift32 */
        /* Irwin-Hall: the sum of the four bytes of s, in two 16-bit lanes and one multiply */
        uint32_t l = (s & 0x00FF00FFu) + ((s >> 8) & 0x00FF00FFu);
        int r = (int)((l * 0x10001u) >> 16) - 510;
        int a = r * tw;
        /* |sig * a| < 2^31 rounds to no change: that is most coefficients, decided without the 64-bit multiply */
        if ((unsigned)(a + g->quiet[z]) <= 2u * (unsigned)g->quiet[z]) continue;
        int d = (int)(((int64_t)g->sig[z] * a + ((int64_t)1 << 31)) >> 32);          /* Q24 * Q8 */
        if (d) {
            int v = b[z] + d, lim = z ? g->lim_ac : g->lim_dc;
            if ((unsigned)(v + lim) > 2u * (unsigned)lim) v = v < 0 ? -lim : lim;     /* clamp (rare) */
            b[z] = (int16_t)v;
        }
    }
}

void grain_mcu(void *ctx, const jc_info *info, int mx, int my, int16_t blk[][64])
{
    const grain_t *g = ctx;
    for (int i = 0; i < info->nblk; i++)
        if (info->blk_comp[i] == 0)
            grain_block(g, mx * info->comp[0].h + info->blk_dx[i], my * info->comp[0].v + info->blk_dy[i], blk[i]);
}
