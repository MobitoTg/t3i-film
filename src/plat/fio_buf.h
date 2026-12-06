/*
 * fio_buf.h - read-ahead and write-behind over Canon's file calls, so the card sees big requests.
 *
 * The develop passes ask for 16 KB at a time; a card read or write call has a large fixed cost, so one call of
 * 128 KB is much faster than eight of 16 KB. fb_read serves small reads out of one big buffered read, fb_write
 * collects small writes into one big write. The buffer is the caller's (on the camera: an uncached DMA buffer, see
 * plat_file.c). Write errors show up when the buffer is flushed: fb_write returns a short count from then on, and
 * fb_flush (call it before closing) reports whether everything reached the card.
 *
 * Header-only with function pointers, so tests/host can drive it with a fake card.
 */
#ifndef T3I_FIO_BUF_H
#define T3I_FIO_BUF_H

#include <string.h>

struct fb_ops {
    int (*read)(void *h, void *buf, unsigned n);            /* bytes read, 0 at the end, negative on error */
    int (*write)(void *h, const void *buf, unsigned n);     /* n on success */
};

struct fb {
    unsigned char *buf;
    unsigned size, pos, len;        /* read: buf[pos..len) is unread. write: buf[0..len) is waiting to be written */
    int eof, err;
};

static void fb_init(struct fb *f, unsigned char *buf, unsigned size)
{
    f->buf = buf; f->size = size; f->pos = f->len = 0; f->eof = f->err = 0;
}

/* Fills n bytes unless the file ends first: the count (0 at the end), or a negative error if nothing was read. */
static int fb_read(const struct fb_ops *o, void *h, struct fb *f, void *dst, unsigned n)
{
    unsigned char *d = dst;
    unsigned got = 0;
    while (got < n) {
        if (f->pos == f->len) {
            if (f->eof)
                break;
            int r = o->read(h, f->buf, f->size);
            if (r < 0)
                return got ? (int)got : r;
            if (r == 0) {
                f->eof = 1;
                break;
            }
            f->pos = 0;
            f->len = (unsigned)r;
        }
        unsigned c = f->len - f->pos;
        if (c > n - got)
            c = n - got;
        memcpy(d + got, f->buf + f->pos, c);
        f->pos += c;
        got += c;
    }
    return (int)got;
}

/* Writes what is waiting. 0 on success; -1 (and every later call fails) if the card refused. */
static int fb_flush(const struct fb_ops *o, void *h, struct fb *f)
{
    if (f->err)
        return -1;
    if (f->len) {
        if (o->write(h, f->buf, f->len) != (int)f->len) {
            f->err = 1;
            return -1;
        }
        f->len = 0;
    }
    return 0;
}

/* n if accepted; less (or negative) once the card has refused something. */
static int fb_write(const struct fb_ops *o, void *h, struct fb *f, const void *src, unsigned n)
{
    const unsigned char *s = src;
    unsigned done = 0;
    while (done < n) {
        if (f->err)
            return -1;
        unsigned c = f->size - f->len;
        if (c > n - done)
            c = n - done;
        memcpy(f->buf + f->len, s + done, c);
        f->len += c;
        done += c;
        if (f->len == f->size && fb_flush(o, h, f))
            return -1;
    }
    return (int)done;
}

#endif
