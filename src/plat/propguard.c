/*
 * propguard.c - whitelist, range table and the checks in front of every Canon property write.
 * No camera calls here: see propguard.h.
 */
#include <string.h>
#include "propguard.h"

static const struct pg_entry pg_table[] = {
    { PLAT_PROP_PICSET_STD + 0, 0x18, PG_PICSET },
    { PLAT_PROP_PICSET_STD + 1, 0x18, PG_PICSET },
    { PLAT_PROP_PICSET_STD + 2, 0x18, PG_PICSET },
    { PLAT_PROP_PICSET_STD + 3, 0x18, PG_PICSET },
    { PLAT_PROP_PICSET_STD + 4, 0x18, PG_PICSET },
    { PLAT_PROP_PICSET_STD + 5, 0x18, PG_PICSET },
    { PLAT_PROP_PICTURE_STYLE, 4, PG_STYLE },
    { PLAT_PROP_WBS_GM, 4, PG_WBS },
    { PLAT_PROP_WBS_BA, 4, PG_WBS },
    { PLAT_PROP_WB_MODE_LV, 4, PG_WBMODE },
    { PLAT_PROP_WB_KELVIN_LV, 4, PG_KELVIN },
    { PLAT_PROP_WB_MODE_PH, 4, PG_WBMODE },
    { PLAT_PROP_WB_KELVIN_PH, 4, PG_KELVIN },
};
#define pg_N_TABLE (sizeof pg_table / sizeof pg_table[0])

const struct pg_entry *pg_find(unsigned id)
{
    for (unsigned i = 0; i < pg_N_TABLE; i++)
        if (pg_table[i].id == id)
            return &pg_table[i];
    return NULL;
}

unsigned pg_count(void)
{
    return pg_N_TABLE;
}

const struct pg_entry *pg_at(unsigned i)
{
    return i < pg_N_TABLE ? &pg_table[i] : NULL;
}

static int pg_word(const unsigned char *b, int i)
{
    int v;
    memcpy(&v, b + 4 * i, 4);
    return v;
}

static int pg_in(int v, int lo, int hi)
{
    return v >= lo && v <= hi;
}

int pg_check_value(const struct pg_entry *e, const void *buf, unsigned len)
{
    const unsigned char *b = buf;
    if (e == NULL || buf == NULL)
        return PLAT_PS_NOT_ALLOWED;
    if (len != e->len)
        return PLAT_PS_LEN;
    switch (e->kind) {
    case PG_STYLE: {
        int v = pg_word(b, 0);
        return pg_in(v, 0x81, 0x86) || pg_in(v, 0x21, 0x23) ? PLAT_PS_OK : PLAT_PS_RANGE;
    }
    case PG_PICSET:     /* words 4 and 5 are checked against Canon's own pg_set, not here */
        return pg_in(pg_word(b, 0), -4, 4) && pg_in(pg_word(b, 1), 0, 7) &&
               pg_in(pg_word(b, 2), -4, 4) && pg_in(pg_word(b, 3), -4, 4) ? PLAT_PS_OK : PLAT_PS_RANGE;
    case PG_WBMODE: {
        int v = pg_word(b, 0);
        return pg_in(v, 0, 6) || v == 8 || v == 9 ? PLAT_PS_OK : PLAT_PS_RANGE;
    }
    case PG_KELVIN:
        return pg_in(pg_word(b, 0), 2500, 10000) ? PLAT_PS_OK : PLAT_PS_RANGE;
    case PG_WBS: {
        /* Canon keeps a signed byte in a 4-byte value; ML writes it sign-extended. Accept that and the
         * zero-extended form (a value Canon itself delivered), nothing else. */
        unsigned v = (unsigned)pg_word(b, 0);
        int s = (signed char)(v & 0xFF);
        if (!pg_in(s, -9, 9))
            return PLAT_PS_RANGE;
        return v == (unsigned)s || v == (v & 0xFF) ? PLAT_PS_OK : PLAT_PS_RANGE;
    }
    }
    return PLAT_PS_NOT_ALLOWED;
}

static const char *pg_reason(int r)
{
    switch (r) {
    case PLAT_PS_OK:            return "ok";
    case PLAT_PS_SAFE:          return "refused: SAFE file";
    case PLAT_PS_NOT_ALLOWED:   return "refused: not whitelisted";
    case PLAT_PS_BUSY:          return "refused: busy (capture, recording or a Canon screen)";
    case PLAT_PS_UNKNOWN_STATE: return "refused: camera state unknown";
    case PLAT_PS_NO_CURRENT:    return "refused: no current value from Canon";
    case PLAT_PS_LEN:           return "refused: length mismatch";
    case PLAT_PS_RANGE:         return "refused: out of range";
    case PLAT_PS_IMMUTABLE:     return "refused: would change bytes we never change";
    case PLAT_PS_READBACK:      return "FAILED: read-back does not match";
    }
    return "refused";
}

static char *pg_put_hex(char *p, unsigned v, int digits)
{
    static const char d[] = "0123456789abcdef";
    for (int i = digits - 1; i >= 0; i--)
        *p++ = d[(v >> (4 * i)) & 15];
    return p;
}

static char *pg_put_bytes(char *p, const unsigned char *b, unsigned n)
{
    for (unsigned i = 0; i < n; i++)
        p = pg_put_hex(p, b[i], 2);
    return p;
}

static char *pg_put_str(char *p, const char *s)
{
    while (*s)
        *p++ = *s++;
    return p;
}

static char *pg_put_uint(char *p, unsigned v)
{
    char t[10];
    int n = 0;
    do { t[n++] = '0' + v % 10; v /= 10; } while (v);
    while (n)
        *p++ = t[--n];
    return p;
}

/* "prop 02060001 len 24 <what> [old=.. new=..]" */
static void pg_log_line(const struct pg_env *env, unsigned id, unsigned len, const char *what,
                     const unsigned char *old, const unsigned char *nw)
{
    char line[256];     /* longest: id, text, and two 32-byte values in hex is about 200 */
    char *p = pg_put_str(line, "prop ");
    p = pg_put_hex(p, id, 8);
    p = pg_put_str(p, " len ");
    p = pg_put_uint(p, len);
    *p++ = ' ';
    p = pg_put_str(p, what);
    if (old && len <= PG_MAX_LEN) {
        p = pg_put_str(p, " old=");
        p = pg_put_bytes(p, old, len);
    }
    if (nw && len <= PG_MAX_LEN) {
        p = pg_put_str(p, " new=");
        p = pg_put_bytes(p, nw, len);
    }
    *p = 0;
    env->log(line);
}

static int pg_fail(const struct pg_env *env, unsigned id, unsigned len, int r)
{
    pg_log_line(env, id, len, pg_reason(r), NULL, NULL);
    return r;
}

int pg_set(const struct pg_env *env, unsigned id, const void *buf, unsigned len)
{
    unsigned char cur[PG_MAX_LEN], got[PG_MAX_LEN];

    if (env->safe())
        return pg_fail(env, id, len, PLAT_PS_SAFE);
    const struct pg_entry *e = pg_find(id);
    if (e == NULL)
        return pg_fail(env, id, len, PLAT_PS_NOT_ALLOWED);
    int r = pg_check_value(e, buf, len);
    if (r != PLAT_PS_OK)
        return pg_fail(env, id, len, r);
    r = env->busy();
    if (r != 0)
        return pg_fail(env, id, len, r);

    int n = env->cur(id, cur, sizeof cur);
    if (n < 0)
        return pg_fail(env, id, len, PLAT_PS_NO_CURRENT);
    if ((unsigned)n != len)
        return pg_fail(env, id, len, PLAT_PS_LEN);
    if (e->kind == PG_PICSET && memcmp(cur + 16, (const unsigned char *)buf + 16, len - 16) != 0)
        return pg_fail(env, id, len, PLAT_PS_IMMUTABLE);
    if (memcmp(cur, buf, len) == 0) {
        pg_log_line(env, id, len, "unchanged, not written", NULL, NULL);
        return PLAT_PS_OK;
    }

    env->request(id, buf, len);
    for (int i = 0; i < PG_READBACK_STEPS; i++) {
        env->sleep(PG_READBACK_STEP_MS);
        n = env->cur(id, got, sizeof got);
        if (n == (int)len && memcmp(got, buf, len) == 0) {
            pg_log_line(env, id, len, "set, read-back ok", cur, buf);
            return PLAT_PS_OK;
        }
    }
    n = env->cur(id, got, sizeof got);
    pg_log_line(env, id, len, "FAILED: read-back does not match", cur, n == (int)len ? got : NULL);
    return PLAT_PS_READBACK;
}
