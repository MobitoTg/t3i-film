/*
 * plat_file.c - whole-file read, atomic replace, remove and directory listing on the card (M3).
 *
 * Raw DryOS calls from stubs.S, same conventions as plat_boot.c: a handle is anything but NULL and -1
 * (fio_handle_ok); directory entries signal errors with bit 0 set. The replace logic itself is in
 * fio_atomic.h, where the host tests exercise it with power cuts at every step.
 *
 * Linked into the same GPLv2 binary as the ML code; see NOTICE.
 */
#include "dryos.h"
#include "plat.h"
#include <string.h>
#include "fio_atomic.h"
#include "fio_buf.h"

extern FILE *_FIO_OpenFile(const char *name, unsigned mode);
extern FILE *_FIO_CreateFile(const char *name);
extern int _FIO_ReadFile(FILE *f, void *buf, size_t len);
extern int _FIO_WriteFile(FILE *f, const void *buf, size_t len);
extern int _FIO_RemoveFile(const char *name);
extern int _FIO_RenameFile(const char *from, const char *to);
extern struct fio_dirent *_FIO_FindFirstEx(const char *dirname, struct fio_file *file);
/* FIO_CloseFile, FIO_FindNextEx and FIO_FindClose are declared by fio-ml.h. */
#define FIO_BAD(p) (((uintptr_t)(p)) & 1)

static void *op_open_ro(const char *p) { return _FIO_OpenFile(p, O_RDONLY); }
static void *op_create(const char *p) { return _FIO_CreateFile(p); }
static int op_exists(const char *p) { return plat_file_exists(p); }
static int op_read(void *h, void *b, unsigned n) { return _FIO_ReadFile(h, b, n); }
static int op_write(void *h, const void *b, unsigned n) { return _FIO_WriteFile(h, b, n); }
static void op_close(void *h) { FIO_CloseFile(h); }
static int op_remove(const char *p) { return _FIO_RemoveFile(p); }
static int op_rename(const char *a, const char *b) { return _FIO_RenameFile(a, b); }

static const struct fa_ops ops = { op_open_ro, op_create, op_exists, op_read, op_write, op_close,
                                   op_remove, op_rename };

int plat_file_read(const char *path, void *buf, unsigned max)
{
    return fa_read_all(&ops, path, buf, max);
}

int plat_file_write_atomic(const char *path, const void *buf, unsigned len)
{
    return fa_write_atomic(&ops, path, buf, len);
}

int plat_file_recover(const char *path, int (*valid)(const void *, unsigned), void *scratch, unsigned max)
{
    return fa_recover(&ops, path, valid, scratch, max);
}

int plat_file_remove(const char *path)
{
    if (plat_file_exists(path))
        _FIO_RemoveFile(path);
    return plat_file_exists(path) ? -1 : 0;
}

int plat_dir_list_sz(const char *dir, int (*cb)(const char *name, unsigned size, void *arg), void *arg)
{
    struct fio_file f;
    struct fio_dirent *d = _FIO_FindFirstEx(dir, &f);
    if (d == NULL || FIO_BAD(d))
        return -1;
    int n = 0;
    do {
        if (f.mode & ATTR_DIRECTORY)
            continue;
        n++;
        if (cb(f.name, f.size, arg))
            break;
    } while (FIO_FindNextEx(d, &f) == 0);
    FIO_FindClose(d);
    return n;
}

struct dl_adapt { int (*cb)(const char *, void *); void *arg; };
static int dl_adapt_cb(const char *name, unsigned size, void *arg)
{
    struct dl_adapt *a = arg;
    (void)size;
    return a->cb(name, a->arg);
}

int plat_dir_list(const char *dir, int (*cb)(const char *name, void *arg), void *arg)
{
    struct dl_adapt a = { cb, arg };
    return plat_dir_list_sz(dir, dl_adapt_cb, &a);
}

/* --- streaming files (M4): the develop hook reads and writes JPEGs in pieces --- */

/* Canon's file calls move data by DMA, which bypasses the CPU's data cache. A cacheable buffer then holds stale
 * lines on a read (the CPU sees old bytes) and a write sends memory that misses the CPU's dirty lines. Magic Lantern
 * therefore always gives FIO a DMA buffer (fio_malloc, uncached alias). We do the same: every file we stream owns a
 * buffer from Canon's heap, only ever touched through its uncached alias (UNCACHEABLE: address | 0x40000000), cleaned once.
 *
 * Read-ahead / write-behind (fio_buf.h): the callers ask for 16 KB, the card is asked for up to 64 KB at a time (2 x 64 KB
 * of Canon's heap: more would risk starving Canon; one #define to try 128 KB once the body shows what the 16 -> 64 step buys).
 * The big buffers come from plat_io_boost(), called after the working memory is allocated so they cannot take the
 * heap away from it; before that (and if the heap cannot spare them) a file gets 16 KB. */
#define IO_SMALL 16384
#define IO_BIG   65536
#define IO_SLOTS 2

struct fslot { void *h; int used; struct fb fb; };
static struct fslot slots[IO_SLOTS];
static struct { unsigned char *p; unsigned size; } iobuf[IO_SLOTS];

static int fb_op_read(void *h, void *b, unsigned n) { return _FIO_ReadFile(h, b, n); }
static int fb_op_write(void *h, const void *b, unsigned n) { return _FIO_WriteFile(h, b, n); }
static const struct fb_ops fb_ops = { fb_op_read, fb_op_write };

static int io_alloc(int i, unsigned size)
{
    unsigned char *p = plat_alloc(size);
    if (!p)
        return 0;
    _sync_caches();                         /* no dirty line of this block may be written back over DMA data later */
    iobuf[i].p = UNCACHEABLE(p);
    iobuf[i].size = size;
    return 1;
}

unsigned plat_io_buf_size(void) { return iobuf[0].size < iobuf[1].size ? iobuf[0].size : iobuf[1].size; }

void plat_io_boost(void)
{
    for (int i = 0; i < IO_SLOTS; i++)
        if (!slots[i].used && iobuf[i].size < IO_BIG)
            for (unsigned sz = IO_BIG; sz > iobuf[i].size && !io_alloc(i, sz); sz >>= 1)
                ;
}

static void *fopen_slot(void *h, int reading)
{
    if (!fio_handle_ok(h))
        return NULL;
    for (int i = 0; i < IO_SLOTS; i++) {
        if (slots[i].used)
            continue;
        if (!iobuf[i].p && !io_alloc(i, IO_SMALL)) {
            FIO_CloseFile(h);
            return NULL;
        }
        /* reads go to the card 16 KB at a time, the size that is proven on the body; writes are collected into the big buffer */
        fb_init(&slots[i].fb, iobuf[i].p, reading && iobuf[i].size > IO_SMALL ? IO_SMALL : iobuf[i].size);
        slots[i].h = h;
        slots[i].used = 1;
        return &slots[i];
    }
    FIO_CloseFile(h);
    return NULL;
}

void *plat_fopen_r(const char *path) { return fopen_slot(_FIO_OpenFile(path, O_RDONLY), 1); }
void *plat_fopen_w(const char *path) { return fopen_slot(_FIO_CreateFile(path), 0); }

/* Fills n bytes unless the file ends first: returns the count (0 at the end), or a negative error if nothing was read. */
int plat_fread(void *h, void *buf, unsigned n)
{
    struct fslot *s = h;
    return fb_read(&fb_ops, s->h, &s->fb, buf, n);
}

/* n on success; less than n (or negative) if the card refused (possibly an earlier write: see plat_fflush). */
int plat_fwrite(void *h, const void *buf, unsigned n)
{
    struct fslot *s = h;
    return fb_write(&fb_ops, s->h, &s->fb, buf, n);
}

/* Writes what is still buffered. 0 if everything written so far reached the card. */
int plat_fflush(void *h)
{
    struct fslot *s = h;
    return fb_flush(&fb_ops, s->h, &s->fb);
}

void plat_fclose(void *h)
{
    struct fslot *s = h;
    FIO_CloseFile(s->h);
    s->used = 0;
}
int plat_file_rename(const char *from, const char *to) { return _FIO_RenameFile(from, to); }

int plat_subdir_list(const char *dir, int (*cb)(const char *name, void *arg), void *arg)
{
    struct fio_file f;
    struct fio_dirent *d = _FIO_FindFirstEx(dir, &f);
    if (d == NULL || FIO_BAD(d))
        return -1;
    int n = 0;
    do {
        if (!(f.mode & ATTR_DIRECTORY) || f.name[0] == '.')
            continue;
        n++;
        if (cb(f.name, arg))
            break;
    } while (FIO_FindNextEx(d, &f) == 0);
    FIO_FindClose(d);
    return n;
}
