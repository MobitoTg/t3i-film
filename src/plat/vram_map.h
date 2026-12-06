/*
 * vram_map.h - where a visible pixel lives in Canon's bitmap VRAM, and the clipped copies.
 *
 * bmp_vram_info[1].vram2 on the 600D (0x...7100) already points at the visible 720x480
 * window's top-left pixel; rows are 960 bytes apart. ML's BMP_W_MINUS/BMP_H_MINUS (-120/-30)
 * are for the full 960x540 buffer that starts before it: adding them again shifts everything
 * right and down by 120/30 (the slice 2 hardware photo). So: index = x + y * 960, nothing more.
 *
 * Header-only and free of Canon headers so tests/host can run it on a plain array.
 */
#ifndef T3I_VRAM_MAP_H
#define T3I_VRAM_MAP_H

#define PLAT_VRAM_PITCH 960
#define PLAT_VIS_W 720
#define PLAT_VIS_H 480

static inline unsigned plat_vram_index(int x, int y)
{
    return (unsigned)x + (unsigned)y * PLAT_VRAM_PITCH;
}

/* Clip a rectangle to the visible window; *sx,*sy = how much was cut off left/top.
 * Returns 0 if nothing is left. */
static inline int plat_vram_clip(int *x, int *y, int *w, int *h, int *sx, int *sy)
{
    *sx = *sy = 0;
    if (*x < 0) { *sx = -*x; *w += *x; *x = 0; }
    if (*y < 0) { *sy = -*y; *h += *y; *y = 0; }
    if (*x + *w > PLAT_VIS_W) *w = PLAT_VIS_W - *x;
    if (*y + *h > PLAT_VIS_H) *h = PLAT_VIS_H - *y;
    return *w > 0 && *h > 0;
}

/* 32-bit words, and 16 bytes at a time on the camera (ARM ldm/stm bursts: the byte loops took 27-36 ms
 * per full screen on the real VRAM). may_alias because the buffers are really byte arrays. */
typedef unsigned __attribute__((may_alias)) plat_word;

static void plat_copy16(plat_word *d, const plat_word *s)
{
#if defined(__arm__) && !defined(PLAT_HOST_COPY)
    __asm__ volatile("ldmia %1!, {r2-r5}\n\tstmia %0!, {r2-r5}"
                     : "+r"(d), "+r"(s) : : "r2", "r3", "r4", "r5", "memory");
#else
    d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3];
#endif
}

#define PLAT_HAS_ZERO_BYTE(w) (((w) - 0x01010101u) & ~(w) & 0x80808080u)

/* Copy n bytes, src to dst. Word bursts when both pointers share alignment, bytes for the edges.
 * With skip_zero (overlay semantics) a zero source byte leaves the destination alone; words with
 * no zero byte, which is every word of an opaque menu, still go through as words. */
static void plat_copy_run(unsigned char *dst, const unsigned char *src, int n, int skip_zero)
{
    int i = 0;
    if ((((unsigned long)dst ^ (unsigned long)src) & 3) == 0) {
        for (; i < n && ((unsigned long)(dst + i) & 3); i++)
            if (!skip_zero || src[i]) dst[i] = src[i];
        for (; i + 16 <= n; i += 16) {
            const plat_word *s = (const plat_word *)(src + i);
            if (skip_zero && (PLAT_HAS_ZERO_BYTE(s[0]) | PLAT_HAS_ZERO_BYTE(s[1]) |
                              PLAT_HAS_ZERO_BYTE(s[2]) | PLAT_HAS_ZERO_BYTE(s[3]))) {
                for (int k = 0; k < 16; k++)            /* transparent pixels in here: byte by byte */
                    if (src[i + k]) dst[i + k] = src[i + k];
            } else {
                plat_copy16((plat_word *)(dst + i), s);
            }
        }
        for (; i + 4 <= n; i += 4) {
            plat_word w = *(const plat_word *)(src + i);
            if (!skip_zero || !PLAT_HAS_ZERO_BYTE(w))
                *(plat_word *)(dst + i) = w;
            else
                for (int k = 0; k < 4; k++)
                    if (src[i + k]) dst[i + k] = src[i + k];
        }
    }
    for (; i < n; i++)
        if (!skip_zero || src[i]) dst[i] = src[i];
}

/* Copy a w*h rectangle between `vram` and `buf`. The rectangle starts at (x,y) on screen and at
 * (buf_x0,buf_y0) in buf, whose rows are buf_stride bytes apart. to_vram=0 reads the screen.
 * With skip_zero, zero buffer pixels leave the screen alone. */
static void plat_vram_copy(unsigned char *vram, int to_vram, unsigned char *buf,
                           int buf_stride, int buf_x0, int buf_y0,
                           int x, int y, int w, int h, int skip_zero)
{
    int sx, sy;
    if (!vram || !plat_vram_clip(&x, &y, &w, &h, &sx, &sy))
        return;
    for (int r = 0; r < h; r++) {
        unsigned char *v = vram + plat_vram_index(x, y + r);
        unsigned char *b = buf + (buf_y0 + sy + r) * buf_stride + buf_x0 + sx;
        if (to_vram)
            plat_copy_run(v, b, w, skip_zero);
        else
            plat_copy_run(b, v, w, 0);
    }
}

#endif
