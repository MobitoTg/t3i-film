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
    { PLAT_PROP_AE_COMP, 4, PG_EC },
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

int plat_ec_decode(const void *b, int *eighths)
{
    unsigned v;
    memcpy(&v, b, 4);
    int x = (signed char)(v & 0xFF);
    unsigned hi = v >> 8;
    if (!(hi == 0 || (hi == 0xFFFFFF && x < 0)))
        return 0;
    int r = (x < 0 ? -x : x) % 8;
    if (!pg_in(x, -40, 40) || !(r == 0 || r == 3 || r == 4 || r == 5))
        return 0;
    *eighths = x;
    return 1;
}

/* Same setting? Bytes for everything but exposure compensation, which compares by value. */
static int pg_same(const struct pg_entry *e, const unsigned char *a, const unsigned char *b, unsigned len)
{
    int x, y;
    if (e->kind == PG_EC)
        return len == 4 && plat_ec_decode(a, &x) && plat_ec_decode(b, &y) && x == y;
    return memcmp(a, b, len) == 0;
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
        /* 0x87 is Canon's Auto style, which the 600D has: only ever written to restore what the user had */
        return pg_in(v, 0x81, 0x87) || pg_in(v, 0x21, 0x23) ? PLAT_PS_OK : PLAT_PS_RANGE;
    }
    case PG_PICSET:     /* the words that may change are range-checked in pg_set, which knows Canon's values */
        return PLAT_PS_OK;
    case PG_WBMODE: {
        int v = pg_word(b, 0);
        return pg_in(v, 0, 6) || v == 8 || v == 9 ? PLAT_PS_OK : PLAT_PS_RANGE;
    }
    case PG_KELVIN:
        return pg_in(pg_word(b, 0), 2500, 10000) ? PLAT_PS_OK : PLAT_PS_RANGE;
    case PG_WBS: {
        /* Canon keeps the signed byte in the LOW byte and zeroes the rest (body log: -1 reads back as
         * 0x000000FF). A sign-extended 0xFFFFFFFF is accepted by Canon but never reads back equal, so it is
         * refused here: the only form we write is the form Canon reports. */
        unsigned v = (unsigned)pg_word(b, 0);
        return v <= 0xFF && pg_in((signed char)v, -9, 9) ? PLAT_PS_OK : PLAT_PS_RANGE;
    }
    case PG_EC: {
        int x;
        return plat_ec_decode(b, &x) ? PLAT_PS_OK : PLAT_PS_RANGE;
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
    if (e->kind == PG_PICSET) {
        /* Words 0 contrast, 1 sharpness, 2 saturation, 3 tone may change, within range; words 4 and 5 never.
         * On Monochrome (the last preset) words 2 and 3 hold something else on the 600D (0xDEADBEEF in the
         * emulator), so they never change either. A word that equals Canon's own is not range-checked. */
        const unsigned char *nb = buf;
        int mono = id == PLAT_PROP_PICSET_STD + 5;
        for (int w = 0; w < 6; w++) {
            if (memcmp(cur + 4 * w, nb + 4 * w, 4) == 0)
                continue;
            int v = pg_word(nb, w);
            if (w >= 4 || (mono && w >= 2))
                return pg_fail(env, id, len, PLAT_PS_IMMUTABLE);
            if (w == 1 ? !pg_in(v, 0, 7) : !pg_in(v, -4, 4))
                return pg_fail(env, id, len, PLAT_PS_RANGE);
        }
    }
    if (pg_same(e, cur, buf, len)) {
        pg_log_line(env, id, len, "unchanged, not written", NULL, NULL);
        return PLAT_PS_OK;
    }

    env->request(id, buf, len);
    for (int i = 0; i < PG_READBACK_STEPS; i++) {
        env->sleep(PG_READBACK_STEP_MS);
        n = env->cur(id, got, sizeof got);
        if (n == (int)len && pg_same(e, got, buf, len)) {
            pg_log_line(env, id, len, "set, read-back ok", cur, buf);
            return PLAT_PS_OK;
        }
    }
    n = env->cur(id, got, sizeof got);
    pg_log_line(env, id, len, "FAILED: read-back does not match", cur, n == (int)len ? got : NULL);
    return PLAT_PS_READBACK;
}
