/*
 * fio_atomic.h - replace a file so that a power cut leaves either the old or the new one, never half of it.
 *
 * Canon's rename does not overwrite (and its create does not check for an existing name, see
 * fio_append.h), so the sequence is: write NAME.TMP, read it back, remove NAME, rename NAME.TMP to NAME.
 * The only gap is between the remove and the rename; fa_recover closes it at the next boot.
 *
 * Header-only (plain static, not inline: -Winline would reject a big one the compiler declines to inline) with function pointers so tests/host can drive it with a fake card that "loses power"
 * at any step.
 */
#ifndef T3I_FIO_ATOMIC_H
#define T3I_FIO_ATOMIC_H

#include "fio_append.h"     /* fio_handle_ok */

struct fa_ops {
    void *(*open_ro)(const char *path);                   /* handle or failure value (fio_handle_ok) */
    void *(*create)(const char *path);
    int   (*exists)(const char *path);
    int   (*read)(void *h, void *buf, unsigned len);      /* bytes read, or negative */
    int   (*write)(void *h, const void *buf, unsigned len);
    void  (*close)(void *h);
    int   (*remove)(const char *path);                    /* 0 on success */
    int   (*rename)(const char *from, const char *to);    /* 0 on success; target must not exist */
};

#define FA_PATH_MAX 64

/* "B:/T3IFILM/STATE.CFG" -> "B:/T3IFILM/STATE.TMP". 0 on success, -1 if it does not fit. */
static int fa_tmp_name(const char *path, char *out, unsigned max)
{
    unsigned n = 0, dot = 0;
    while (path[n]) {
        if (path[n] == '.')
            dot = n;
        else if (path[n] == '/')
            dot = 0;
        n++;
    }
    if (dot == 0)
        dot = n;
    if (dot + 5 > max)
        return -1;
    for (unsigned i = 0; i < dot; i++)
        out[i] = path[i];
    out[dot] = '.'; out[dot + 1] = 'T'; out[dot + 2] = 'M'; out[dot + 3] = 'P'; out[dot + 4] = 0;
    return 0;
}

/* Whole file into buf: its length, -1 if it cannot be opened, -2 if longer than max. */
static int fa_read_all(const struct fa_ops *o, const char *path, void *buf, unsigned max)
{
    void *h = o->open_ro(path);
    if (!fio_handle_ok(h))
        return -1;
    unsigned char *b = buf;
    unsigned got = 0;
    int r = 0;
    while (got < max && (r = o->read(h, b + got, max - got)) > 0)
        got += (unsigned)r;
    if (r < 0) {
        o->close(h);
        return -1;
    }
    int more = 0;
    if (got == max) {                   /* exactly full: is there more? */
        unsigned char extra;
        more = o->read(h, &extra, 1) > 0;
    }
    o->close(h);
    return more ? -2 : (int)got;
}

static int fa_same(const struct fa_ops *o, const char *path, const void *buf, unsigned len)
{
    unsigned char chunk[128];
    const unsigned char *b = buf;
    void *h = o->open_ro(path);
    if (!fio_handle_ok(h))
        return 0;
    unsigned done = 0;
    int ok = 1;
    while (ok && done < len) {
        unsigned want = len - done < sizeof chunk ? len - done : (unsigned)sizeof chunk;
        int r = o->read(h, chunk, want);
        if (r != (int)want) {
            ok = 0;
            break;
        }
        for (unsigned i = 0; i < want; i++)
            if (chunk[i] != b[done + i])
                ok = 0;
        done += want;
    }
    if (ok && o->read(h, chunk, 1) > 0)
        ok = 0;                         /* longer than what we wrote */
    o->close(h);
    return ok;
}

/* 0 on success, -1 on failure (the old file, if any, is then still there or recoverable by fa_recover). */
static int fa_write_atomic(const struct fa_ops *o, const char *path, const void *buf, unsigned len)
{
    char tmp[FA_PATH_MAX];
    if (fa_tmp_name(path, tmp, sizeof tmp))
        return -1;
    if (o->exists(tmp) && o->remove(tmp) != 0)
        return -1;
    void *h = o->create(tmp);
    if (!fio_handle_ok(h))
        return -1;
    int ok = o->write(h, buf, len) == (int)len;
    o->close(h);
    if (!ok || !fa_same(o, tmp, buf, len)) {
        o->remove(tmp);
        return -1;
    }
    if (o->exists(path) && o->remove(path) != 0) {
        o->remove(tmp);
        return -1;
    }
    if (o->rename(tmp, path) != 0)
        return -1;                      /* tmp is complete and stays for fa_recover */
    return o->exists(path) && !o->exists(tmp) ? 0 : -1;
}

/* After a power cut: finish an interrupted replace. 1 if path exists afterwards, else 0. */
static int fa_recover(const struct fa_ops *o, const char *path,
                             int (*valid)(const void *, unsigned), void *scratch, unsigned max)
{
    char tmp[FA_PATH_MAX];
    if (fa_tmp_name(path, tmp, sizeof tmp) || !o->exists(tmp))
        return o->exists(path);
    if (o->exists(path)) {
        o->remove(tmp);                 /* the old file is complete; a leftover tmp may be half written */
        return 1;
    }
    int n = fa_read_all(o, tmp, scratch, max);
    if (n > 0 && valid(scratch, (unsigned)n) && o->rename(tmp, path) == 0)
        return 1;
    if (n != -1)
        o->remove(tmp);                 /* unreadable or invalid: never promote it */
    return 0;
}

#endif
