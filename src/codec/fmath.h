/* Tiny float helpers so the codec needs no libm on the camera (newlib's libm is not linked there).
 * Used only for per-image setup, never per MCU. */
#ifndef FMATH_H
#define FMATH_H

/* sqrt for x >= 0, Newton iteration */
__attribute__((unused)) static float fm_sqrt(float x)
{
    if (x <= 0.f) return 0.f;
    float r = x > 1.f ? x : 1.f;
    for (int i = 0; i < 24; i++) r = 0.5f * (r + x / r);
    return r;
}

/* exp(-x) for x >= 0: (1 - x/n + (x/n)^2/2 - (x/n)^3/6)^n with n = 32, accurate to ~1e-4 for the range we use */
__attribute__((unused)) static float fm_exp_neg(float x)
{
    if (x > 20.f) return 0.f;
    float t = x / 32.f, e = 1.f - t + t * t * 0.5f - t * t * t * (1.f / 6.f);
    for (int i = 0; i < 5; i++) e *= e;
    return e;
}
#endif
