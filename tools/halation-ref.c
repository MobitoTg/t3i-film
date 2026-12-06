/* DEV ONLY (does not ship): pixel-domain halation reference + comparison with the DC-plane result.
 *   halation-ref ORIG.ppm DC.ppm REF_OUT.ppm STRENGTH THRESHOLD SIGMA_PX
 * Reference: per-pixel luma threshold -> 3 box blurs (~gaussian) -> add (1,.35,.05)*glow to RGB, clip.
 * Prints how far the DC result's glow (DC - ORIG) is from the reference's glow (REF - ORIG), and a
 * blockiness figure: mean |step| across 8x8 block borders / mean |step| inside blocks, of the glow. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *ppm(const char *p, int *w, int *h)
{
    FILE *f = fopen(p, "rb"); int mx; if (!f || fscanf(f, "P6 %d %d %d", w, h, &mx) != 3) { perror(p); exit(1); }
    fgetc(f); size_t n = (size_t)*w * *h * 3; unsigned char *b = malloc(n);
    if (fread(b, 1, n, f) != n) exit(1); fclose(f); return b;
}

static void box(const float *s, float *d, int len, int stride, int r)
{
    double sum = 0; int w = 2 * r + 1;
    for (int i = -r; i <= r; i++) sum += s[(i < 0 ? 0 : i >= len ? len - 1 : i) * stride];
    for (int i = 0; i < len; i++) {
        d[i * stride] = (float)(sum / w);
        int a = i + r + 1, o = i - r;
        sum += s[(a >= len ? len - 1 : a) * stride] - s[(o < 0 ? 0 : o) * stride];
    }
}

static double blockiness(const float *d, int w, int h)
{
    double bs = 0, is = 0; long bn = 0, in = 0;
    for (int y = 0; y < h; y += 3) for (int x = 1; x < w; x++) {
        double v = fabs(d[y * w + x] - d[y * w + x - 1]);
        if (x % 8 == 0) { bs += v; bn++; } else { is += v; in++; }
    }
    return (bs / bn) / (is / in + 1e-9);
}

int main(int argc, char **argv)
{
    if (argc != 7) return 2;
    int w, h, w2, h2; unsigned char *o = ppm(argv[1], &w, &h), *c = ppm(argv[2], &w2, &h2);
    float st = (float)atof(argv[4]), th = (float)atof(argv[5]), sg = (float)atof(argv[6]);
    size_t n = (size_t)w * h;
    float *a = malloc(n * 4), *b = malloc(n * 4);
    for (size_t i = 0; i < n; i++) {
        float y = .299f * o[3 * i] + .587f * o[3 * i + 1] + .114f * o[3 * i + 2];
        float e = y - th; e = e < 0 ? 0 : e > 255 - th ? 255 - th : e;
        a[i] = e * 255.f / (255.f - th);
    }
    int bw = (int)(sqrtf(4 * sg * sg + 1) + .5f) | 1, r = bw / 2;
    for (int p = 0; p < 3; p++) {
        for (int y = 0; y < h; y++) box(a + (size_t)y * w, b + (size_t)y * w, w, 1, r);
        for (int x = 0; x < w; x++) box(b + x, a + x, h, w, r);
    }
    unsigned char *ro = malloc(n * 3); const float k[3] = { 1.f, .35f, .05f };
    float *dr = b, *dd = malloc(n * 4);       /* luma of the glow: reference and DC version */
    double sr = 0, sd = 0, se = 0, srr = 0, sdd = 0, srd = 0, mx = 0;
    for (size_t i = 0; i < n; i++) {
        float g = st * a[i]; float yr = 0, yd = 0;
        for (int ch = 0; ch < 3; ch++) {
            float v = o[3 * i + ch] + g * k[ch]; v = v > 255 ? 255 : v; ro[3 * i + ch] = (unsigned char)(v + .5f);
        }
        for (int ch = 0; ch < 3; ch++) { float wt = ch == 0 ? .299f : ch == 1 ? .587f : .114f;
            yr += wt * ((int)ro[3 * i + ch] - o[3 * i + ch]); yd += wt * ((int)c[3 * i + ch] - o[3 * i + ch]); }
        dr[i] = yr; dd[i] = yd;
        sr += fabs(yr); sd += fabs(yd); se += fabs(yr - yd); if (yr > mx) mx = yr;
        srr += yr * yr; sdd += yd * yd; srd += yr * yd;
    }
    printf("glow (luma levels): mean ref %.3f  mean DC %.3f  max ref %.1f\n", sr / n, sd / n, mx);
    printf("mean abs error DC vs ref: %.3f levels (%.0f%% of mean ref glow)\n", se / n, 100 * se / (sr + 1e-9));
    printf("correlation DC vs ref glow: %.4f\n", srd / sqrt(srr * sdd + 1e-9));
    printf("blockiness of glow (1.0 = none): DC %.2f  ref %.2f\n", blockiness(dd, w, h), blockiness(dr, w, h));
    FILE *f = fopen(argv[3], "wb"); fprintf(f, "P6\n%d %d\n255\n", w, h); fwrite(ro, 1, n * 3, f); fclose(f);
    return 0;
}
