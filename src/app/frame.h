#ifndef T3I_FRAME_H
#define T3I_FRAME_H
/*
 * frame.h - the checksummed ASCII frame shared by cfg.c (ORIG.CFG, STATE.CFG) and dq.c (QUEUE.DAT):
 *     <magic line>\n
 *     ...body lines...
 *     END <8 hex digits: sum of every byte above>\n
 * A half-written or damaged file fails the sum and is never trusted. Pure C, header-only (static), so
 * the host tests include it with the code that uses it.
 */
#include <string.h>

/* Plain static, not inline: the camera build is -Werror=inline and rejects what the compiler declines to inline. */
#define TF_FR static __attribute__((unused))

static const char tf_fr_hexd[] = "0123456789abcdef";

TF_FR unsigned tf_fr_sum(const char *b, unsigned n)
{
    unsigned s = 0;
    for (unsigned i = 0; i < n; i++)
        s += (unsigned char)b[i];
    return s;
}

struct tf_fr_out {
    char *p;
    unsigned n, max;
    int bad;
};

TF_FR void tf_fr_put(struct tf_fr_out *o, const char *s, unsigned n)
{
    if (o->n + n > o->max) {
        o->bad = 1;
        return;
    }
    memcpy(o->p + o->n, s, n);
    o->n += n;
}

TF_FR void tf_fr_put_s(struct tf_fr_out *o, const char *s)
{
    tf_fr_put(o, s, (unsigned)strlen(s));
}

TF_FR void tf_fr_put_hex(struct tf_fr_out *o, unsigned v, int digits)
{
    char t[8];
    for (int i = 0; i < digits; i++)
        t[i] = tf_fr_hexd[(v >> (4 * (digits - 1 - i))) & 15];
    tf_fr_put(o, t, (unsigned)digits);
}

TF_FR void tf_fr_put_uint(struct tf_fr_out *o, unsigned v)
{
    char t[10];
    int n = 0;
    do { t[n++] = '0' + v % 10; v /= 10; } while (v);
    for (int i = 0; i < n / 2; i++) {
        char c = t[i]; t[i] = t[n - 1 - i]; t[n - 1 - i] = c;
    }
    tf_fr_put(o, t, (unsigned)n);
}

TF_FR int tf_fr_finish(struct tf_fr_out *o)
{
    unsigned s = tf_fr_sum(o->p, o->n);
    tf_fr_put_s(o, "END ");
    tf_fr_put_hex(o, s, 8);
    tf_fr_put_s(o, "\n");
    return o->bad ? -1 : (int)o->n;
}

/* Lines of a frame: first line, body lines, END line. Returns the body start/end offsets, or 0 if not a frame. */
TF_FR int tf_fr_parse(const char *b, unsigned len, const char *magic, unsigned *body0, unsigned *body1)
{
    unsigned ml = (unsigned)strlen(magic);
    if (len < ml + 1 + 13 || memcmp(b, magic, ml) != 0 || b[ml] != '\n' || b[len - 1] != '\n')
        return 0;
    unsigned e = len - 13;              /* "END " + 8 hex + "\n" */
    if (memcmp(b + e, "END ", 4) != 0)
        return 0;
    unsigned want = 0;
    for (unsigned i = 0; i < 8; i++) {
        char c = b[e + 4 + i];
        unsigned d;
        if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a' + 10);
        else return 0;
        want = want << 4 | d;
    }
    if (want != tf_fr_sum(b, e) || (e > 0 && b[e - 1] != '\n'))
        return 0;
    *body0 = ml + 1;
    *body1 = e;
    return 1;
}

TF_FR int tf_fr_hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

#endif
