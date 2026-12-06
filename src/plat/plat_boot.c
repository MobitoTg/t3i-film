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
#include "vram_map.h"
#include "fio_append.h"

/* Raw DryOS file calls (stubs.S). They return a handle, or an error value. */
extern FILE *_FIO_OpenFile(const char *name, unsigned mode);
extern FILE *_FIO_CreateFile(const char *name);
extern int _FIO_WriteFile(FILE *f, const void *buf, size_t len);
extern int _FIO_CreateDirectory(const char *name);
extern struct fio_dirent *_FIO_FindFirstEx(const char *dirname, struct fio_file *file);
/* FIO_CloseFile and FIO_SeekSkipFile are declared by fio-ml.h. */
/* Directory entries: error values have bit 0 set. File handles: only NULL and -1 mean failure
 * (fio_handle_ok); treating odd handles as errors made us create LOG.TXT again on every boot. */
#define FIO_BAD(p) (((uintptr_t)(p)) & 1)

extern void plat_gui_hook_install(void);   /* plat_gui.c */
extern void *_AllocateMemory(size_t size);  /* stubs.S; returns NULL or an error value on failure */

/* Called before Canon's init_task. */
void boot_pre_init_task(void)
{
    plat_gui_hook_install();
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
    if (!fio_handle_ok(h))
        return 0;
    FIO_CloseFile(h);
    return 1;
}

static int path_exists(const char *path)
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
    if (path_exists(path))
        return 0;
    return _FIO_CreateDirectory(path) == 0 ? 0 : -1;
}

static void *op_open_rw(const char *p) { return _FIO_OpenFile(p, O_RDWR | O_SYNC); }
static void op_seek_end(void *h) { FIO_SeekSkipFile(h, 0, SEEK_END); }
static int op_write(void *h, const void *b, unsigned n) { return _FIO_WriteFile(h, b, n); }
static void op_close(void *h) { FIO_CloseFile(h); }

int plat_log_append(const char *path, const char *line)
{
    static const struct fio_ops ops = { op_open_rw, (void *(*)(const char *))_FIO_CreateFile,
                                        path_exists, op_seek_end, op_write, op_close };
    return fio_append_line(&ops, path, line);
}

int plat_screen_ready(void)
{
    return bmp_vram_info[1].vram2 != NULL;
}

/* Used by font_draw (vendor/ml/src/font_direct.c). Coordinates are visible-window pixels
 * (see vram_map.h: vram2 already points at the visible origin). */
static uint8_t *text_buf;   /* set while plat_text_to runs: font_draw then writes there instead of VRAM */

void disp_set_pixel(uint32_t x, uint32_t y, uint32_t color)
{
    if (text_buf) {
        if (x < PLAT_SCREEN_W && y < PLAT_SCREEN_H)
            text_buf[x + y * PLAT_SCREEN_W] = color;
        return;
    }
    uint8_t *bmp = bmp_vram_info[1].vram2;
    if (bmp && x < PLAT_VIS_W && y < PLAT_VIS_H)
        bmp[plat_vram_index(x, y)] = color;
}

void plat_text(int x, int y, int color, int scale, const char *text)
{
    if (!plat_screen_ready() || x < 0 || y < 0)
        return;
    /* The 8x8 glyph cell: refuse text that would leave the 720x480 window. */
    int w = strlen(text) * FONTW * scale, h = FONTH * scale;
    if (x + w > 720 || y + h > 480)
        return;
    font_draw(x, y, color, scale, (char *)text);
}

void plat_text_to(unsigned char *buf, int x, int y, int color, int scale, const char *text)
{
    int w = strlen(text) * FONTW * scale, h = FONTH * scale;
    if (!buf || x < 0 || y < 0 || x + w > PLAT_SCREEN_W || y + h > PLAT_SCREEN_H)
        return;
    text_buf = buf;
    font_draw(x, y, color, scale, (char *)text);
    text_buf = NULL;
}

void *plat_alloc(unsigned size)
{
    void *p = _AllocateMemory(size);
    /* Canon signals failure with 0 or an odd value; real blocks are word aligned. */
    return (p == NULL || ((uintptr_t)p & 3)) ? NULL : p;
}

static void bmp_copy(int to_vram, unsigned char *buf, int buf_stride, int buf_x0, int buf_y0,
                     int x, int y, int w, int h, int skip_zero)
{
    plat_vram_copy(bmp_vram_info[1].vram2, to_vram, buf, buf_stride, buf_x0, buf_y0,
                   x, y, w, h, skip_zero);
}

void plat_bmp_blit(const unsigned char *src, int x, int y, int w, int h, int skip_zero)
{
    bmp_copy(1, (unsigned char *)src, PLAT_SCREEN_W, x, y, x, y, w, h, skip_zero);
}

void plat_bmp_save(unsigned char *dst, int x, int y, int w, int h)
{
    bmp_copy(0, dst, w, 0, 0, x, y, w, h, 0);
}

void plat_bmp_restore(const unsigned char *src, int x, int y, int w, int h)
{
    bmp_copy(1, (unsigned char *)src, w, 0, 0, x, y, w, h, 0);
}
