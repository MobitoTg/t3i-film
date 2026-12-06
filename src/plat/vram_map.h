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

/* Copy a w*h rectangle between `vram` and `buf`. The rectangle starts at (x,y) on screen and at
 * (buf_x0,buf_y0) in buf, whose rows are buf_stride bytes apart. to_vram=0 reads the screen.
 * With skip_zero, zero buffer pixels leave the screen alone. */
static inline void plat_vram_copy(unsigned char *vram, int to_vram, unsigned char *buf,
                                  int buf_stride, int buf_x0, int buf_y0,
                                  int x, int y, int w, int h, int skip_zero)
{
    int sx, sy;
    if (!vram || !plat_vram_clip(&x, &y, &w, &h, &sx, &sy))
        return;
    for (int r = 0; r < h; r++) {
        unsigned char *v = vram + plat_vram_index(x, y + r);
        unsigned char *b = buf + (buf_y0 + sy + r) * buf_stride + buf_x0 + sx;
        for (int c = 0; c < w; c++) {
            if (!to_vram)
                b[c] = v[c];
            else if (!skip_zero || b[c])
                v[c] = b[c];
        }
    }
}

#endif
