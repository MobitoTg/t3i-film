/*
 * cfg.c - ORIG.CFG and STATE.CFG text formats (see cfg.h). Pure C: tests/host link it unchanged.
 */
#include <string.h>
#include "cfg.h"
#include "frame.h"

int tf_orig_encode(const struct tf_snap *s, char *out, unsigned max)
{
    struct tf_fr_out o = { out, 0, max, 0 };
    if (s->n == 0 || s->n > TF_SNAP_MAX)
        return -1;
    tf_fr_put_s(&o, "T3IFILM ORIG 1\n");
    for (unsigned i = 0; i < s->n; i++) {
        const struct tf_prop_val *v = &s->p[i];
        if (v->len == 0 || v->len > TF_VAL_MAX)
            return -1;
        tf_fr_put_s(&o, "P ");
        tf_fr_put_hex(&o, v->id, 8);
        tf_fr_put_s(&o, " ");
        tf_fr_put_uint(&o, v->len);
        tf_fr_put_s(&o, " ");
        for (unsigned k = 0; k < v->len; k++)
            tf_fr_put_hex(&o, v->data[k], 2);
        tf_fr_put_s(&o, "\n");
    }
    return tf_fr_finish(&o);
}

int tf_cfg_valid(const void *buf, unsigned len)
{
    const char *b = buf;
    unsigned a, z;
    return tf_fr_parse(b, len, "T3IFILM ORIG 1", &a, &z) || tf_fr_parse(b, len, "T3IFILM STATE 1", &a, &z);
}

int tf_orig_decode(const char *b, unsigned len, struct tf_snap *s)
{
    unsigned i, end;
    memset(s, 0, sizeof *s);
    if (!tf_fr_parse(b, len, "T3IFILM ORIG 1", &i, &end))
        return -1;
    while (i < end) {
        if (s->n >= TF_SNAP_MAX || end - i < 2 || b[i] != 'P' || b[i + 1] != ' ')
            return -1;
        i += 2;
        struct tf_prop_val *v = &s->p[s->n];
        for (int k = 0; k < 8; k++, i++) {      /* id: exactly 8 hex digits */
            int h = i < end ? tf_fr_hexval(b[i]) : -1;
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
            int h1 = i + 1 < end ? tf_fr_hexval(b[i]) : -1, h2 = i + 1 < end ? tf_fr_hexval(b[i + 1]) : -1;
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
    struct tf_fr_out o = { out, 0, max, 0 };
    unsigned n = (unsigned)strlen(recipe);
    if (n && !cfg_name_ok(recipe, n))
        return -1;
    tf_fr_put_s(&o, "T3IFILM STATE 1\nrecipe=");
    tf_fr_put_s(&o, n ? recipe : "STOCK");
    tf_fr_put_s(&o, "\n");
    return tf_fr_finish(&o);
}

int tf_state_decode(const char *b, unsigned len, char recipe[13])
{
    unsigned i, end;
    int found = 0;
    recipe[0] = 0;
    if (!tf_fr_parse(b, len, "T3IFILM STATE 1", &i, &end))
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
