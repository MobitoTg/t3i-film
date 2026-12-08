/* plat_prop_set's rules (propguard.c) against a fake Canon: whitelist, lengths, every range edge, SAFE, busy,
 * bytes we never change, no write for an unchanged value, and read-back failure. */
#include <string.h>
#include "t3i_test.h"
#include "../../src/plat/propguard.c"

/* A fake property store: what Canon would deliver for each id. */
static struct { unsigned id; unsigned len; unsigned char d[PG_MAX_LEN]; int have; } store[32];
static int nstore, safe_on, busy_code, requests, sleeps, mode_ignore, mode_mangle;
static unsigned last_req_id;
static char logs[64][400];
static int nlogs;

static void put_cur(unsigned id, const void *d, unsigned len)
{
    for (int i = 0; i < nstore; i++)
        if (store[i].id == id) { memcpy(store[i].d, d, len); store[i].len = len; store[i].have = 1; return; }
    store[nstore].id = id; store[nstore].len = len; store[nstore].have = 1;
    memcpy(store[nstore++].d, d, len);
}
static void put_int(unsigned id, int v) { put_cur(id, &v, 4); }
static int get_int(unsigned id)
{
    int v = 0;
    for (int i = 0; i < nstore; i++)
        if (store[i].id == id) memcpy(&v, store[i].d, 4);
    return v;
}

static int e_safe(void) { return safe_on; }
static int e_busy(void) { return busy_code; }
static int e_cur(unsigned id, void *b, unsigned max)
{
    for (int i = 0; i < nstore; i++)
        if (store[i].id == id && store[i].have) {
            if (store[i].len > max) return -1;
            memcpy(b, store[i].d, store[i].len);
            return (int)store[i].len;
        }
    return -1;
}
static void e_req(unsigned id, const void *b, unsigned len)
{
    requests++; last_req_id = id;
    if (mode_ignore) return;
    unsigned char t[PG_MAX_LEN];
    memcpy(t, b, len);
    if (mode_mangle) t[0] ^= 1;
    put_cur(id, t, len);
}
static void e_sleep(int ms) { (void)ms; sleeps++; }
static void e_log(const char *l) { if (nlogs < 64) snprintf(logs[nlogs++], sizeof logs[0], "%s", l); }
static const struct pg_env env = { e_safe, e_busy, e_cur, e_req, e_sleep, e_log };

static void reset(void)
{
    nstore = safe_on = busy_code = requests = sleeps = mode_ignore = mode_mangle = nlogs = 0;
    memset(store, 0, sizeof store);
    int ps[6] = { 0, 3, 0, 0, (int)0xDEADBEEF, (int)0xDEADBEEF };
    for (unsigned i = 0; i < 6; i++) put_cur(PLAT_PROP_PICSET_STD + i, ps, 24);
    put_int(PLAT_PROP_PICTURE_STYLE, 0x81);
    put_int(PLAT_PROP_WB_MODE_PH, 0); put_int(PLAT_PROP_WB_MODE_LV, 0);
    put_int(PLAT_PROP_WB_KELVIN_PH, 5200); put_int(PLAT_PROP_WB_KELVIN_LV, 5200);
    put_int(PLAT_PROP_WBS_BA, 0); put_int(PLAT_PROP_WBS_GM, 0);
    put_int(PLAT_PROP_AE_COMP, 0);
}

static int set_int(unsigned id, int v) { return pg_set(&env, id, &v, 4); }

static void whitelist_is_exactly_the_planned_ids(void)
{
    unsigned want[] = { 0x02060001, 0x02060002, 0x02060003, 0x02060004, 0x02060005, 0x02060006, 0x80000028,
                        0x80000010, 0x80000011, 0x80050018, 0x80050019, 0x8000000D, 0x8000000E,
                        0x80000008 /* PROP_AE: exposure compensation */ };
    CHECK_EQ(pg_count(), sizeof want / sizeof want[0]);
    for (unsigned i = 0; i < sizeof want / sizeof want[0]; i++) {
        CHECK(pg_find(want[i]) != NULL);
        CHECK_EQ(pg_at(i)->len, want[i] >= 0x02060001 && want[i] <= 0x02060006 ? 0x18 : 4);
    }
    unsigned no[] = { 0, 0x8000003D /*ALO*/, 0x8000004a /*HTP*/, 0x80000071 /*userdef base (DIGIC 8 layout)*/, 0x0206000a,
                      0x80000066 /*DIGIC 8 settings id*/, 0x80000020, 0x02060007, 0x02060000, 0x8000000C, 0x8000000F,
                      0x80020000, 0x80030033, 0xFFFFFFFF, 0x02020000 /* PROP_CUSTOM_WB's neighbours */, 0x02020001,
                      0x80000009 /* PROP_STROBO_AECOMP: flash comp. is Canon's */, 0x8000000B /* AEB */, 0x80000007 };
    for (unsigned i = 0; i < sizeof no / sizeof no[0]; i++)
        CHECK(pg_find(no[i]) == NULL);
}

static void refuses_everything_off_the_list_without_touching_canon(void)
{
    reset();
    CHECK_EQ(set_int(0x8000003D, 1), PLAT_PS_NOT_ALLOWED);
    CHECK_EQ(set_int(0x8000004a, 1), PLAT_PS_NOT_ALLOWED);
    CHECK_EQ(set_int(0x12345678, 1), PLAT_PS_NOT_ALLOWED);
    CHECK_EQ(requests, 0);
    CHECK_EQ(nlogs, 3);
    CHECK(strstr(logs[0], "not whitelisted") != NULL);
}

static void safe_means_no_writes_at_all(void)
{
    reset();
    safe_on = 1;
    CHECK_EQ(set_int(PLAT_PROP_PICTURE_STYLE, 0x82), PLAT_PS_SAFE);
    CHECK_EQ(set_int(PLAT_PROP_WB_MODE_PH, 1), PLAT_PS_SAFE);
    CHECK_EQ(set_int(0x8000003D, 1), PLAT_PS_SAFE);                      /* also for ids not on the list */
    CHECK_EQ(set_int(PLAT_PROP_PICTURE_STYLE, 0x81), PLAT_PS_SAFE);      /* even a write of the current value */
    CHECK_EQ(requests, 0);
    CHECK_EQ(get_int(PLAT_PROP_PICTURE_STYLE), 0x81);
    safe_on = 0;
    CHECK_EQ(set_int(PLAT_PROP_PICTURE_STYLE, 0x82), PLAT_PS_OK);        /* and the file going away re-enables writes */
}

static void busy_and_unknown_state_refuse(void)
{
    reset();
    busy_code = PLAT_PS_BUSY;
    CHECK_EQ(set_int(PLAT_PROP_PICTURE_STYLE, 0x82), PLAT_PS_BUSY);
    busy_code = PLAT_PS_UNKNOWN_STATE;
    CHECK_EQ(set_int(PLAT_PROP_WBS_BA, 3), PLAT_PS_UNKNOWN_STATE);
    CHECK_EQ(requests, 0);
    busy_code = 0;
    CHECK_EQ(set_int(PLAT_PROP_WBS_BA, 3), PLAT_PS_OK);
    CHECK_EQ(requests, 1);
}

static void length_must_match_the_list_and_canons_own(void)
{
    reset();
    unsigned char b[0x20] = { 0x82 };
    CHECK_EQ(pg_set(&env, PLAT_PROP_PICTURE_STYLE, b, 0), PLAT_PS_LEN);
    CHECK_EQ(pg_set(&env, PLAT_PROP_PICTURE_STYLE, b, 2), PLAT_PS_LEN);
    CHECK_EQ(pg_set(&env, PLAT_PROP_PICTURE_STYLE, b, 8), PLAT_PS_LEN);
    CHECK_EQ(pg_set(&env, PLAT_PROP_PICSET_STD, b, 4), PLAT_PS_LEN);
    CHECK_EQ(pg_set(&env, PLAT_PROP_PICSET_STD, b, 0x20), PLAT_PS_LEN);
    CHECK_EQ(requests, 0);
    /* Canon's value has another length than the list: refuse, even though our length is the listed one */
    int v = 0x81; unsigned char three[3] = { 0x81, 0, 0 };
    put_cur(PLAT_PROP_PICTURE_STYLE, three, 3);
    CHECK_EQ(pg_set(&env, PLAT_PROP_PICTURE_STYLE, &v, 4), PLAT_PS_LEN);
    unsigned char eight[8] = { 0x81 };
    put_cur(PLAT_PROP_PICTURE_STYLE, eight, 8);
    v = 0x82;
    CHECK_EQ(pg_set(&env, PLAT_PROP_PICTURE_STYLE, &v, 4), PLAT_PS_LEN);
    CHECK_EQ(requests, 0);
}

static void no_current_value_refuses(void)
{
    reset();
    for (int i = 0; i < nstore; i++)
        if (store[i].id == PLAT_PROP_WBS_GM) store[i].have = 0;
    CHECK_EQ(set_int(PLAT_PROP_WBS_GM, 1), PLAT_PS_NO_CURRENT);
    CHECK_EQ(requests, 0);
}

static void range_edges(void)
{
    reset();
    struct { unsigned id; int lo, hi; } r[] = {
        { PLAT_PROP_WB_KELVIN_PH, 2500, 10000 }, { PLAT_PROP_WB_KELVIN_LV, 2500, 10000 },
    };
    for (unsigned k = 0; k < sizeof r / sizeof r[0]; k++) {
        CHECK_EQ(set_int(r[k].id, r[k].lo - 1), PLAT_PS_RANGE);
        CHECK_EQ(set_int(r[k].id, r[k].hi + 1), PLAT_PS_RANGE);
        CHECK_EQ(set_int(r[k].id, r[k].lo), PLAT_PS_OK);
        CHECK_EQ(set_int(r[k].id, r[k].hi), PLAT_PS_OK);
    }
    CHECK_EQ(set_int(PLAT_PROP_WB_KELVIN_PH, 0), PLAT_PS_RANGE);
    CHECK_EQ(set_int(PLAT_PROP_WB_KELVIN_PH, -5200), PLAT_PS_RANGE);
    CHECK_EQ(set_int(PLAT_PROP_WB_KELVIN_PH, 0x7FFFFFFF), PLAT_PS_RANGE);
    /* Canon's form is the signed byte in the low byte, upper bytes 0 (body log: -1 is 0x000000FF) */
    for (int v = -9; v <= 9; v++) {
        CHECK_EQ(set_int(PLAT_PROP_WBS_GM, v & 0xFF), PLAT_PS_OK);
        CHECK_EQ(get_int(PLAT_PROP_WBS_GM), v & 0xFF);
        CHECK_EQ(set_int(PLAT_PROP_WBS_BA, v & 0xFF), PLAT_PS_OK);
    }
    CHECK_EQ(set_int(PLAT_PROP_WBS_GM, -1), PLAT_PS_RANGE);              /* sign-extended: never reads back equal */
    CHECK_EQ(set_int(PLAT_PROP_WBS_GM, -9), PLAT_PS_RANGE);
    CHECK_EQ(set_int(PLAT_PROP_WBS_GM, 0xF6), PLAT_PS_RANGE);            /* -10 */
    CHECK_EQ(set_int(PLAT_PROP_WBS_GM, 10), PLAT_PS_RANGE);
    CHECK_EQ(set_int(PLAT_PROP_WBS_GM, 0x100), PLAT_PS_RANGE);
    CHECK_EQ(set_int(PLAT_PROP_WBS_GM, 0x1F7), PLAT_PS_RANGE);
    CHECK_EQ(set_int(PLAT_PROP_WBS_GM, 0xFF0), PLAT_PS_RANGE);
    CHECK_EQ(set_int(PLAT_PROP_WBS_GM, (int)0x80000000), PLAT_PS_RANGE);
    int modes_ok[] = { 0, 1, 2, 3, 4, 5, 6, 8, 9 };
    for (int v = -2; v < 12; v++) {
        int ok = 0;
        for (unsigned i = 0; i < sizeof modes_ok / sizeof modes_ok[0]; i++) ok |= modes_ok[i] == v;
        CHECK_EQ(set_int(PLAT_PROP_WB_MODE_PH, v), ok ? PLAT_PS_OK : PLAT_PS_RANGE);
        CHECK_EQ(set_int(PLAT_PROP_WB_MODE_LV, v), ok ? PLAT_PS_OK : PLAT_PS_RANGE);
    }
    for (int v = 0x20; v < 0x90; v++) {
        int ok = (v >= 0x81 && v <= 0x87) || (v >= 0x21 && v <= 0x23);
        CHECK_EQ(set_int(PLAT_PROP_PICTURE_STYLE, v), ok ? PLAT_PS_OK : PLAT_PS_RANGE);
    }
    CHECK_EQ(set_int(PLAT_PROP_PICTURE_STYLE, 0), PLAT_PS_RANGE);
    CHECK_EQ(set_int(PLAT_PROP_PICTURE_STYLE, -1), PLAT_PS_RANGE);
}

static int set_ps(unsigned id, int c, int sh, int sa, int t, int w4, int w5)
{
    int w[6] = { c, sh, sa, t, w4, w5 };
    return pg_set(&env, id, w, 24);
}

static void picture_style_settings_ranges_and_untouched_words(void)
{
    reset();
    unsigned id = PLAT_PROP_PICSET_STD + 2;
    int d = (int)0xDEADBEEF;
    CHECK_EQ(set_ps(id, 4, 7, 4, 4, d, d), PLAT_PS_OK);
    CHECK_EQ(set_ps(id, -4, 0, -4, -4, d, d), PLAT_PS_OK);
    CHECK_EQ(set_ps(id, 5, 0, 0, 0, d, d), PLAT_PS_RANGE);
    CHECK_EQ(set_ps(id, -5, 0, 0, 0, d, d), PLAT_PS_RANGE);
    CHECK_EQ(set_ps(id, 0, 8, 0, 0, d, d), PLAT_PS_RANGE);
    CHECK_EQ(set_ps(id, 0, -1, 0, 0, d, d), PLAT_PS_RANGE);
    CHECK_EQ(set_ps(id, 0, 0, 5, 0, d, d), PLAT_PS_RANGE);
    CHECK_EQ(set_ps(id, 0, 0, -5, 0, d, d), PLAT_PS_RANGE);
    CHECK_EQ(set_ps(id, 0, 0, 0, 5, d, d), PLAT_PS_RANGE);
    CHECK_EQ(set_ps(id, 0, 0, 0, -5, d, d), PLAT_PS_RANGE);
    /* the two words we never change must stay what Canon holds */
    CHECK_EQ(set_ps(id, 1, 1, 1, 1, 0, d), PLAT_PS_IMMUTABLE);
    CHECK_EQ(set_ps(id, 1, 1, 1, 1, d, 0), PLAT_PS_IMMUTABLE);
    CHECK_EQ(set_ps(id, 1, 1, 1, 1, d, d), PLAT_PS_OK);
    /* only the six preset styles are on the list */
    CHECK_EQ(set_ps(PLAT_PROP_PICSET_STD + 6, 0, 0, 0, 0, d, d), PLAT_PS_NOT_ALLOWED);
    CHECK_EQ(set_ps(PLAT_PROP_PICSET_STD - 1, 0, 0, 0, 0, d, d), PLAT_PS_NOT_ALLOWED);
}

/* What the emulator holds for Monochrome: words 2 and 3 are 0xDEADBEEF. Words that stay as they are are never range-checked. */
static void monochrome_only_changes_contrast_and_sharpness(void)
{
    reset();
    unsigned id = PLAT_PROP_PICSET_STD + 5;
    int d = (int)0xDEADBEEF, cur[6] = { 0, 3, d, d, 0, 0 };
    put_cur(id, cur, 24);
    CHECK_EQ(set_ps(id, 2, 5, d, d, 0, 0), PLAT_PS_OK);
    CHECK_EQ(set_ps(id, 2, 5, 1, d, 0, 0), PLAT_PS_IMMUTABLE);
    CHECK_EQ(set_ps(id, 2, 5, d, 1, 0, 0), PLAT_PS_IMMUTABLE);
    CHECK_EQ(set_ps(id, 2, 5, d, d, 1, 0), PLAT_PS_IMMUTABLE);
    CHECK_EQ(set_ps(id, 5, 5, d, d, 0, 0), PLAT_PS_RANGE);
    CHECK_EQ(set_ps(id, 2, 8, d, d, 0, 0), PLAT_PS_RANGE);
}

static void unchanged_value_is_not_written(void)
{
    reset();
    CHECK_EQ(set_int(PLAT_PROP_WB_KELVIN_PH, 5200), PLAT_PS_OK);
    CHECK_EQ(requests, 0);
    CHECK(strstr(logs[0], "unchanged") != NULL);
    CHECK_EQ(set_int(PLAT_PROP_WB_KELVIN_PH, 5300), PLAT_PS_OK);
    CHECK_EQ(requests, 1);
    CHECK_EQ(last_req_id, PLAT_PROP_WB_KELVIN_PH);
    CHECK_EQ(get_int(PLAT_PROP_WB_KELVIN_PH), 5300);
}

static void readback_is_checked_and_logged(void)
{
    reset();
    CHECK_EQ(set_int(PLAT_PROP_WB_KELVIN_PH, 6000), PLAT_PS_OK);
    CHECK(strstr(logs[0], "set, read-back ok") != NULL);
    CHECK(strstr(logs[0], "prop 8000000e len 4") == logs[0]);
    CHECK(strstr(logs[0], "old=50140000 new=70170000") != NULL);         /* 5200 and 6000, little endian */

    reset(); mode_ignore = 1;                                            /* Canon never reports the change */
    CHECK_EQ(set_int(PLAT_PROP_WB_KELVIN_PH, 6000), PLAT_PS_READBACK);
    CHECK_EQ(requests, 1);
    CHECK_EQ(sleeps, PG_READBACK_STEPS);
    CHECK(strstr(logs[nlogs - 1], "FAILED") != NULL);

    reset(); mode_mangle = 1;                                            /* Canon reports something else */
    CHECK_EQ(set_int(PLAT_PROP_WB_KELVIN_PH, 6000), PLAT_PS_READBACK);
    CHECK(strstr(logs[nlogs - 1], "new=71170000") != NULL);              /* the log shows what Canon says it holds */
}

static void every_refusal_is_logged(void)
{
    reset();
    set_int(PLAT_PROP_WB_KELVIN_PH, 1);
    busy_code = PLAT_PS_BUSY; set_int(PLAT_PROP_WB_KELVIN_PH, 6000);
    safe_on = 1; set_int(PLAT_PROP_WB_KELVIN_PH, 6000);
    CHECK_EQ(nlogs, 3);
    CHECK(strstr(logs[0], "out of range") != NULL);
    CHECK(strstr(logs[1], "busy") != NULL);
    CHECK(strstr(logs[2], "SAFE") != NULL);
}

/* PROP_AE in 1/8 stop: the low-byte form (and Canon's sign-extended form) of every third and half step in +-5 stops */
static void exposure_comp_range_forms_and_steps(void)
{
    reset();
    for (int x = -45; x <= 45; x++) {
        int r = (x < 0 ? -x : x) % 8;
        int ok = x >= -40 && x <= 40 && (r == 0 || r == 3 || r == 4 || r == 5);
        CHECK_EQ(set_int(PLAT_PROP_AE_COMP, x & 0xFF), ok ? PLAT_PS_OK : PLAT_PS_RANGE);
        if (ok) CHECK_EQ(get_int(PLAT_PROP_AE_COMP), x & 0xFF);
        if (x < 0) CHECK_EQ(set_int(PLAT_PROP_AE_COMP, x), ok ? PLAT_PS_OK : PLAT_PS_RANGE);   /* sign-extended */
    }
    CHECK_EQ(set_int(PLAT_PROP_AE_COMP, (int)0xFFFFFF05), PLAT_PS_RANGE);    /* upper bytes set on a positive value */
    CHECK_EQ(set_int(PLAT_PROP_AE_COMP, 0x100), PLAT_PS_RANGE);
    CHECK_EQ(set_int(PLAT_PROP_AE_COMP, 0x0103), PLAT_PS_RANGE);
    CHECK_EQ(set_int(PLAT_PROP_AE_COMP, 0x80), PLAT_PS_RANGE);               /* -128 */
    CHECK_EQ(set_int(PLAT_PROP_AE_COMP, (int)0x80000000), PLAT_PS_RANGE);
    int e;
    unsigned char b[4] = { 0xFB, 0, 0, 0 };
    CHECK(plat_ec_decode(b, &e)); CHECK_EQ(e, -5);
    b[1] = b[2] = b[3] = 0xFF;
    CHECK(plat_ec_decode(b, &e)); CHECK_EQ(e, -5);
    b[3] = 0x7F;
    CHECK(!plat_ec_decode(b, &e));
}

/* Canon may hold the value sign-extended: the same setting is neither rewritten nor a read-back failure */
static void exposure_comp_compares_by_value(void)
{
    reset();
    put_int(PLAT_PROP_AE_COMP, -5);                                          /* 0xFFFFFFFB */
    CHECK_EQ(set_int(PLAT_PROP_AE_COMP, 0xFB), PLAT_PS_OK);
    CHECK_EQ(requests, 0);
    CHECK(strstr(logs[nlogs - 1], "unchanged") != NULL);
    CHECK_EQ(set_int(PLAT_PROP_AE_COMP, 0xFD), PLAT_PS_OK);                  /* -3 */
    CHECK_EQ(requests, 1);
    CHECK_EQ(get_int(PLAT_PROP_AE_COMP), 0xFD);
    reset(); mode_mangle = 1;                                                /* Canon reports 3 ^ 1 = 2/8: another value */
    CHECK_EQ(set_int(PLAT_PROP_AE_COMP, 3), PLAT_PS_READBACK);
    reset(); mode_ignore = 1;
    CHECK_EQ(set_int(PLAT_PROP_AE_COMP, 5), PLAT_PS_READBACK);
    CHECK(strstr(logs[nlogs - 1], "FAILED") != NULL);
}

/* Canon delivers PROP_AE with a length other than 4: refuse, write nothing */
static void exposure_comp_refused_when_canons_length_differs(void)
{
    reset();
    unsigned char two[2] = { 0, 0 };
    put_cur(PLAT_PROP_AE_COMP, two, 2);
    CHECK_EQ(set_int(PLAT_PROP_AE_COMP, 5), PLAT_PS_LEN);
    unsigned char eight[8] = { 0 };
    put_cur(PLAT_PROP_AE_COMP, eight, 8);
    CHECK_EQ(set_int(PLAT_PROP_AE_COMP, 5), PLAT_PS_LEN);
    CHECK_EQ(pg_set(&env, PLAT_PROP_AE_COMP, two, 2), PLAT_PS_LEN);
    CHECK_EQ(requests, 0);
    CHECK(strstr(logs[nlogs - 1], "length mismatch") != NULL);
    safe_on = 1; put_int(PLAT_PROP_AE_COMP, 0);
    CHECK_EQ(set_int(PLAT_PROP_AE_COMP, 5), PLAT_PS_SAFE);
    safe_on = 0; busy_code = PLAT_PS_BUSY;
    CHECK_EQ(set_int(PLAT_PROP_AE_COMP, 5), PLAT_PS_BUSY);
    CHECK_EQ(requests, 0);
}

int main(void)
{
    RUN(whitelist_is_exactly_the_planned_ids);
    RUN(refuses_everything_off_the_list_without_touching_canon);
    RUN(safe_means_no_writes_at_all);
    RUN(busy_and_unknown_state_refuse);
    RUN(length_must_match_the_list_and_canons_own);
    RUN(no_current_value_refuses);
    RUN(range_edges);
    RUN(picture_style_settings_ranges_and_untouched_words);
    RUN(monochrome_only_changes_contrast_and_sharpness);
    RUN(unchanged_value_is_not_written);
    RUN(readback_is_checked_and_logged);
    RUN(every_refusal_is_logged);
    RUN(exposure_comp_range_forms_and_steps);
    RUN(exposure_comp_compares_by_value);
    RUN(exposure_comp_refused_when_canons_length_differs);
    return TEST_RESULT;
}
