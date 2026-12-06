/*
 * plat_boot.c - hooks called by Magic Lantern's boot code
 * (vendor/ml/src/boot-d45-ch.c) and the M0 plat API on top of DryOS.
 *
 * Linked into the same GPLv2 binary as the ML code; see NOTICE.
 */
#include "dryos.h"
#include "bmp.h"
#include "vram.h"
#include "font_direct.h"
#include "disp_direct.h"
#include "plat.h"

/* Raw DryOS file calls (stubs.S). They return a handle, or an error value. */
extern FILE *_FIO_OpenFile(const char *name, unsigned mode);
extern FILE *_FIO_CreateFile(const char *name);
extern int _FIO_WriteFile(FILE *f, const void *buf, size_t len);
extern int _FIO_CreateDirectory(const char *name);
extern struct fio_dirent *_FIO_FindFirstEx(const char *dirname, struct fio_file *file);
/* FIO_CloseFile and FIO_SeekSkipFile are declared by fio-ml.h. */
/* Canon returns error values with bit 0 set (-1 and friends); valid handles are even. */
#define FIO_BAD(p) (((uintptr_t)(p)) & 1)

/* Called before Canon's init_task. Nothing to do yet. */
void boot_pre_init_task(void)
{
}

/* Called right after Canon's init_task while Canon's own init continues. */
void boot_post_init_task(void)
{
    app_main();
}

void plat_sleep(int ms)
{
    msleep(ms);
}

void plat_task(const char *name, int prio, int stack_size, void (*fn)(void *), void *arg)
{
    task_create(name, prio, stack_size, fn, arg);
}

void plat_led(int on)
{
    MEM(CARD_LED_ADDRESS) = on ? LEDON : LEDOFF;
}

int plat_file_exists(const char *path)
{
    FILE *h = _FIO_OpenFile(path, O_RDONLY);
    if (FIO_BAD(h))
        return 0;
    FIO_CloseFile(h);
    return 1;
}

static int dir_exists(const char *path)
{
    struct fio_file info;
    struct fio_dirent *d = _FIO_FindFirstEx(path, &info);
    if (d == NULL || FIO_BAD(d))
        return 0;
    FIO_FindClose(d);
    return 1;
}

int plat_mkdir(const char *path)
{
    if (dir_exists(path))
        return 0;
    return _FIO_CreateDirectory(path) == 0 ? 0 : -1;
}

int plat_log_append(const char *path, const char *line)
{
    size_t n = strlen(line);
    FILE *h = _FIO_OpenFile(path, O_RDWR | O_SYNC);
    if (!FIO_BAD(h))
        FIO_SeekSkipFile(h, 0, SEEK_END);
    else
        h = _FIO_CreateFile(path);
    if (FIO_BAD(h))
        return -1;
    int ok = _FIO_WriteFile(h, line, n) == (int)n && _FIO_WriteFile(h, "\n", 1) == 1;
    FIO_CloseFile(h);
    return ok ? 0 : -1;
}

int plat_screen_ready(void)
{
    return bmp_vram_info[1].vram2 != NULL;
}

/* Used by font_draw (vendor/ml/src/font_direct.c). Coordinates are in the
 * 960x540 buffer, which starts BMP_W_MINUS/BMP_H_MINUS before the visible area. */
void disp_set_pixel(uint32_t x, uint32_t y, uint32_t color)
{
    uint8_t *bmp = bmp_vram_info[1].vram2;
    if (bmp && x < BMPPITCH && y < 540)
        bmp[x + y * BMPPITCH] = color;
}

void plat_text(int x, int y, int color, int scale, const char *text)
{
    if (!plat_screen_ready() || x < 0 || y < 0)
        return;
    /* The 8x8 glyph cell: refuse text that would leave the 720x480 window. */
    int w = strlen(text) * FONTW * scale, h = FONTH * scale;
    if (x + w > 720 || y + h > 480)
        return;
    font_draw(x - BMP_W_MINUS, y - BMP_H_MINUS, color, scale, (char *)text);
}
