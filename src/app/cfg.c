/*
 * cfg.c - ORIG.CFG and STATE.CFG text formats (see cfg.h). Pure C: tests/host link it unchanged.
 */
#include <string.h>
#include "cfg.h"

static const char cfg_hexd[] = "0123456789abcdef";

static unsigned cfg_sum_of(const char *b, unsigned n)
{
    unsigned s = 0;
    for (unsigned i = 0; i < n; i++)
        s += (unsigned char)b[i];
    return s;
}

struct cfg_out {
    char *p;
    unsigned n, max;
    int bad;
};

static void cfg_put(struct cfg_out *o, const char *s, unsigned n)
{
    if (o->n + n > o->max) {
        o->bad = 1;
        return;
    }
    memcpy(o->p + o->n, s, n);
    o->n += n;
}

static void cfg_put_s(struct cfg_out *o, const char *s)
{
    cfg_put(o, s, (unsigned)strlen(s));
}

static void cfg_put_hex(struct cfg_out *o, unsigned v, int digits)
{
    char t[8];
    for (int i = 0; i < digits; i++)
        t[i] = cfg_hexd[(v >> (4 * (digits - 1 - i))) & 15];
    cfg_put(o, t, (unsigned)digits);
}

static void cfg_put_uint(struct cfg_out *o, unsigned v)
{
    char t[10];
    int n = 0;
    do { t[n++] = '0' + v % 10; v /= 10; } while (v);
    for (int i = 0; i < n / 2; i++) {
        char c = t[i]; t[i] = t[n - 1 - i]; t[n - 1 - i] = c;
    }
    cfg_put(o, t, (unsigned)n);
}

static int cfg_finish(struct cfg_out *o)
{
    unsigned s = cfg_sum_of(o->p, o->n);
    cfg_put_s(o, "END ");
    cfg_put_hex(o, s, 8);
    cfg_put_s(o, "\n");
    return o->bad ? -1 : (int)o->n;
}

int tf_orig_encode(const struct tf_snap *s, char *out, unsigned max)
{
    struct cfg_out o = { out, 0, max, 0 };
    if (s->n == 0 || s->n > TF_SNAP_MAX)
        return -1;
    cfg_put_s(&o, "T3IFILM ORIG 1\n");
    for (unsigned i = 0; i < s->n; i++) {
        const struct tf_prop_val *v = &s->p[i];
        if (v->len == 0 || v->len > TF_VAL_MAX)
            return -1;
        cfg_put_s(&o, "P ");
        cfg_put_hex(&o, v->id, 8);
        cfg_put_s(&o, " ");
        cfg_put_uint(&o, v->len);
        cfg_put_s(&o, " ");
        for (unsigned k = 0; k < v->len; k++)
            cfg_put_hex(&o, v->data[k], 2);
        cfg_put_s(&o, "\n");
    }
    return cfg_finish(&o);
}

/* Lines of a frame: first line, body lines, END line. Returns the body start/end offsets, or 0 if not a frame. */
static int cfg_frame(const char *b, unsigned len, const char *magic, unsigned *body0, unsigned *body1)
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
    if (want != cfg_sum_of(b, e) || (e > 0 && b[e - 1] != '\n'))
        return 0;
    *body0 = ml + 1;
    *body1 = e;
    return 1;
}

int tf_cfg_valid(const void *buf, unsigned len)
{
    const char *b = buf;
    unsigned a, z;
    return cfg_frame(b, len, "T3IFILM ORIG 1", &a, &z) || cfg_frame(b, len, "T3IFILM STATE 1", &a, &z);
}

static int cfg_hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int tf_orig_decode(const char *b, unsigned len, struct tf_snap *s)
{
    unsigned i, end;
    memset(s, 0, sizeof *s);
    if (!cfg_frame(b, len, "T3IFILM ORIG 1", &i, &end))
        return -1;
    while (i < end) {
        if (s->n >= TF_SNAP_MAX || end - i < 2 || b[i] != 'P' || b[i + 1] != ' ')
            return -1;
        i += 2;
        struct tf_prop_val *v = &s->p[s->n];
        for (int k = 0; k < 8; k++, i++) {      /* id: exactly 8 hex digits */
            int h = i < end ? cfg_hexval(b[i]) : -1;
            if (h < 0)
                return -1;
            v->id = v->id << 4 | (unsigned)h;
        }
        if (i >= end || b[i++] != ' ')
            return -1;
        unsigned dl = 0, nd = 0;
        while (i < end && b[i] >= '0' && b[i] <= '9' && nd < 3) {
            dl = dl * 10 + (unsigned)(b[i++] - '0');
            nd++;
        }
        if (nd == 0 || dl == 0 || dl > TF_VAL_MAX || i >= end || b[i++] != ' ')
            return -1;
        v->len = dl;
        for (unsigned k = 0; k < dl; k++, i += 2) {
            int h1 = i + 1 < end ? cfg_hexval(b[i]) : -1, h2 = i + 1 < end ? cfg_hexval(b[i + 1]) : -1;
            if (h1 < 0 || h2 < 0)
                return -1;
            v->data[k] = (unsigned char)(h1 << 4 | h2);
        }
        if (i >= end || b[i++] != '\n')
            return -1;
        for (unsigned k = 0; k < s->n; k++)
            if (s->p[k].id == v->id)
                return -1;
        s->n++;
    }
    return s->n ? 0 : -1;
}

const struct tf_prop_val *tf_snap_find(const struct tf_snap *s, unsigned id)
{
    for (unsigned i = 0; i < s->n; i++)
        if (s->p[i].id == id)
            return &s->p[i];
    return NULL;
}

static int cfg_name_ok(const char *s, unsigned n)
{
    if (n == 0 || n > 12)
        return 0;
    for (unsigned i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'))
            return 0;
    }
    return 1;
}

int tf_state_encode(const char *recipe, char *out, unsigned max)
{
    struct cfg_out o = { out, 0, max, 0 };
    unsigned n = (unsigned)strlen(recipe);
    if (n && !cfg_name_ok(recipe, n))
        return -1;
    cfg_put_s(&o, "T3IFILM STATE 1\nrecipe=");
    cfg_put_s(&o, n ? recipe : "STOCK");
    cfg_put_s(&o, "\n");
    return cfg_finish(&o);
}

int tf_state_decode(const char *b, unsigned len, char recipe[13])
{
    unsigned i, end;
    int found = 0;
    recipe[0] = 0;
    if (!cfg_frame(b, len, "T3IFILM STATE 1", &i, &end))
        return -1;
    while (i < end) {
        unsigned e = i;
        while (e < end && b[e] != '\n')
            e++;
        if (e - i > 7 && memcmp(b + i, "recipe=", 7) == 0 && !found) {
            unsigned n = e - i - 7;
            if (n == 5 && memcmp(b + i + 7, "STOCK", 5) == 0) {
                recipe[0] = 0;
            } else if (cfg_name_ok(b + i + 7, n)) {
                memcpy(recipe, b + i + 7, n);
                recipe[n] = 0;
            } else {
                return -1;
            }
            found = 1;
        }
        i = e + 1;
    }
    return found ? 0 : -1;
}
