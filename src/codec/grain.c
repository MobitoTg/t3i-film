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
        g->sig[z] = (int32_t)(sq * (float)(1 << 24) / 147.8f + 0.5f);   /* 147.8 = std of sum of 4 bytes */
        if (g->sig[z]) g->kmax = z;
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
        int r = (int)(s & 255) + (int)(s >> 8 & 255) + (int)(s >> 16 & 255) + (int)(s >> 24) - 510;
        int64_t t = (int64_t)g->sig[z] * r * tw;            /* Q24 * Q8 */
        int d = (int)((t + ((int64_t)1 << 31)) >> 32);
        int v = b[z] + d, lim = z ? g->lim_ac : g->lim_dc;
        b[z] = (int16_t)(v < -lim ? -lim : v > lim ? lim : v);
    }
}

void grain_mcu(void *ctx, const jc_info *info, int mx, int my, int16_t blk[][64])
{
    const grain_t *g = ctx;
    for (int i = 0; i < info->nblk; i++)
        if (info->blk_comp[i] == 0)
            grain_block(g, mx * info->comp[0].h + info->blk_dx[i], my * info->comp[0].v + info->blk_dy[i], blk[i]);
}
