/*
 * fio_append.h - append a line to a file without ever creating a second directory entry.
 *
 * Canon's create call does not check for an existing name: calling it on a file that is there
 * adds a duplicate entry (seen on the real card: LOG.TXT listed once per boot). So we create only
 * when a separate existence check says the file is absent, and an open that "fails" on a file
 * that exists is an error, not a reason to create. Failure of a Canon open is -1 (ML's
 * PTR_INVALID) or NULL; any other value is a handle, odd or not.
 *
 * Header-only with function pointers so tests/host can drive it with a fake card.
 */
#ifndef T3I_FIO_APPEND_H
#define T3I_FIO_APPEND_H

struct fio_ops {
    void *(*open_rw)(const char *path);          /* O_RDWR | O_SYNC */
    void *(*create)(const char *path);
    int   (*exists)(const char *path);           /* directory lookup, independent of open */
    void  (*seek_end)(void *h);
    int   (*write)(void *h, const void *buf, unsigned len);
    void  (*close)(void *h);
};

static inline int fio_handle_ok(const void *h)
{
    return h != 0 && h != (const void *)-1;
}

/* 0 on success, -1 on failure. */
static inline int fio_append_line(const struct fio_ops *o, const char *path, const char *line)
{
    unsigned n = 0;
    while (line[n])
        n++;
    void *h = o->open_rw(path);
    if (fio_handle_ok(h))
        o->seek_end(h);
    else if (o->exists(path))
        return -1;                      /* it is there but would not open: never create over it */
    else
        h = o->create(path);
    if (!fio_handle_ok(h))
        return -1;
    int ok = o->write(h, line, n) == (int)n && o->write(h, "\n", 1) == 1;
    o->close(h);
    return ok ? 0 : -1;
}

#endif
