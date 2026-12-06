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

int plat_dir_list(const char *dir, int (*cb)(const char *name, void *arg), void *arg)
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
        if (cb(f.name, arg))
            break;
    } while (FIO_FindNextEx(d, &f) == 0);
    FIO_FindClose(d);
    return n;
}

/* --- streaming files (M4): the develop hook reads and writes JPEGs in pieces --- */

void *plat_fopen_r(const char *path)
{
    void *h = _FIO_OpenFile(path, O_RDONLY);
    return fio_handle_ok(h) ? h : NULL;
}

void *plat_fopen_w(const char *path)
{
    void *h = _FIO_CreateFile(path);
    return fio_handle_ok(h) ? h : NULL;
}

/* Canon's file calls move data by DMA, which bypasses the CPU's data cache. A cacheable buffer then holds stale
 * lines on a read (the CPU sees old bytes) and a write sends memory that misses the CPU's dirty lines. Magic Lantern
 * therefore always gives FIO a DMA buffer (fio_malloc, uncached alias). We do the same: one 16 KB staging buffer from
 * Canon's heap, only ever touched through its uncached alias (UNCACHEABLE: address | 0x40000000), cleaned once. */
#define STAGE_SIZE 16384
static unsigned char *stage;

static unsigned char *stage_get(void)
{
    if (!stage) {
        unsigned char *p = plat_alloc(STAGE_SIZE);
        if (!p)
            return NULL;
        _sync_caches();                     /* no dirty line of this block may be written back over DMA data later */
        stage = UNCACHEABLE(p);
    }
    return stage;
}

/* Fills n bytes unless the file ends first: returns the count (0 at the end), or a negative error if nothing was read. */
int plat_fread(void *h, void *buf, unsigned n)
{
    unsigned char *st = stage_get(), *d = buf;
    unsigned got = 0;
    if (!st)
        return -1;
    while (got < n) {
        unsigned want = n - got < STAGE_SIZE ? n - got : STAGE_SIZE;
        int r = _FIO_ReadFile(h, st, want);
        if (r <= 0)
            return got ? (int)got : (r < 0 ? r : 0);
        memcpy(d + got, st, (unsigned)r);
        got += (unsigned)r;
    }
    return (int)got;
}

/* n on success; less than n (or negative) if the card refused. */
int plat_fwrite(void *h, const void *buf, unsigned n)
{
    unsigned char *st = stage_get();
    const unsigned char *s = buf;
    unsigned done = 0;
    if (!st)
        return -1;
    while (done < n) {
        unsigned c = n - done < STAGE_SIZE ? n - done : STAGE_SIZE;
        memcpy(st, s + done, c);
        int w = _FIO_WriteFile(h, st, c);
        if (w != (int)c)
            return done + (w > 0 ? (unsigned)w : 0);
        done += c;
    }
    return (int)done;
}
void plat_fclose(void *h) { FIO_CloseFile(h); }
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
