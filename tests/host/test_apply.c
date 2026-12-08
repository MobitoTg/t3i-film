/* Apply, restore, ORIG.CFG and STATE.CFG (rcp.c) on top of the real safety layer (propguard.c) and a fake
 * Canon: switching and restoring must give back exactly the user's bytes, and every refusal must write nothing. */
#include <string.h>
#include "t3i_test.h"
#include "../../src/app/main.h"
#include "../../src/plat/propguard.c"
#include "../../src/app/recipe.c"
#include "../../src/app/cfg.c"
#include "../../src/app/fmt.c"
#include "../../src/app/rcp.c"

/* --- fake Canon: properties --- */
static struct { unsigned id; unsigned len; unsigned char d[PG_MAX_LEN]; int have; } store[32];
static int nstore, busy_code, requests, side_effect, sext_ec, fail_atomic, mode_dial;
static unsigned ignore_id, req_ids[64];
static void put_cur(unsigned id, const void *d, unsigned len)
{
    for (int i = 0; i < nstore; i++)
        if (store[i].id == id) { memcpy(store[i].d, d, len); store[i].len = len; store[i].have = 1; return; }
    store[nstore].id = id; store[nstore].len = len; store[nstore].have = 1; memcpy(store[nstore++].d, d, len);
}
static void set_int(unsigned id, int v) { put_cur(id, &v, 4); }
static int get_word(unsigned id, int w)
{
    int v = 0;
    for (int i = 0; i < nstore; i++) if (store[i].id == id) memcpy(&v, store[i].d + 4 * w, 4);
    return v;
}
int plat_prop_read(unsigned id, void *b, unsigned max)
{
    for (int i = 0; i < nstore; i++)
        if (store[i].id == id && store[i].have) { if (store[i].len > max) return -1; memcpy(b, store[i].d, store[i].len); return (int)store[i].len; }
    return -1;
}

/* --- fake card --- */
#define NF 24
static struct { char path[64]; char data[4200]; int len; int used; } fs[NF];
static int safe_file, atomic_writes, removes;
static int fidx(const char *p) { for (int i = 0; i < NF; i++) if (fs[i].used && !strcmp(fs[i].path, p)) return i; return -1; }
static void put_file(const char *p, const char *d)
{
    int i = fidx(p);
    if (i < 0) for (i = 0; fs[i].used; i++) ;
    fs[i].used = 1; strcpy(fs[i].path, p); fs[i].len = (int)strlen(d); memcpy(fs[i].data, d, (size_t)fs[i].len);
}
static char logbuf[200][160];
static int nlog;
int plat_file_exists(const char *p) { return fidx(p) >= 0 || (!strcmp(p, TF_APP_DIR "/SAFE") && safe_file); }
int plat_log_append(const char *p, const char *l) { (void)p; if (nlog < 200) snprintf(logbuf[nlog++], 160, "%s", l); return 0; }
int plat_file_read(const char *p, void *b, unsigned max) { int i = fidx(p); if (i < 0) return -1; if ((unsigned)fs[i].len > max) return -2; memcpy(b, fs[i].data, (size_t)fs[i].len); return fs[i].len; }
int plat_file_write_atomic(const char *p, const void *b, unsigned n) { if (fail_atomic) return -1; atomic_writes++; int i = fidx(p); if (i < 0) for (i = 0; fs[i].used; i++) ; fs[i].used = 1; strcpy(fs[i].path, p); memcpy(fs[i].data, b, n); fs[i].len = (int)n; return 0; }
int plat_file_remove(const char *p) { int i = fidx(p); if (i >= 0) { fs[i].used = 0; removes++; } return 0; }
int plat_file_recover(const char *p, int (*v)(const void *, unsigned), void *s, unsigned m) { (void)v; (void)s; (void)m; return fidx(p) >= 0; }
int plat_dir_list(const char *dir, int (*cb)(const char *, void *), void *arg)
{
    int n = 0, dl = (int)strlen(dir);
    for (int i = 0; i < NF; i++)
        if (fs[i].used && !strncmp(fs[i].path, dir, (size_t)dl) && fs[i].path[dl] == '/' && !strchr(fs[i].path + dl + 1, '/')) {
            n++;
            if (cb(fs[i].path + dl + 1, arg)) break;
        }
    return n;
}

/* --- the real guard on the fake Canon --- */
static int e_safe(void) { return plat_file_exists(TF_APP_DIR "/SAFE"); }
static int e_busy(void) { return busy_code; }
static void e_req(unsigned id, const void *b, unsigned len)
{
    if (requests < 64) req_ids[requests] = id;
    requests++;
    if (id == ignore_id) return;
    put_cur(id, b, len);
    if (sext_ec && id == PLAT_PROP_AE_COMP && len == 4) {  /* Canon reports exposure comp. sign-extended */
        int v = (signed char)((const unsigned char *)b)[0];
        put_cur(id, &v, 4);
    }
    if (side_effect && id == PLAT_PROP_PICTURE_STYLE) {     /* Canon "helpfully" changes another style when the style changes */
        int w[6] = { 3, 3, 3, 3, (int)0xDEADBEEF, (int)0xDEADBEEF };
        put_cur(PLAT_PROP_PICSET_STD, w, 24);
    }
}
static void e_sleep(int ms) { (void)ms; }
static void e_log(const char *l) { plat_log_append("", l); }
static const struct pg_env env = { e_safe, e_busy, plat_prop_read, e_req, e_sleep, e_log };
int plat_prop_set(unsigned id, const void *b, unsigned len) { return pg_set(&env, id, b, len); }
int plat_prop_busy(void) { return e_safe() ? PLAT_PS_SAFE : e_busy(); }
void plat_sleep(int ms) { (void)ms; }
int plat_prop_get(unsigned id, int *v)
{
    CHECK_EQ(id, PLAT_PROP_SHOOTING_MODE);
    if (mode_dial < 0) return -1;
    *v = mode_dial;
    return 0;
}
static int ec_requests(void)
{
    int n = 0;
    for (int i = 0; i < requests && i < 64; i++) n += req_ids[i] == PLAT_PROP_AE_COMP;
    return n;
}

/* The user's camera before we touch it. */
static void camera(void)
{
    nstore = busy_code = requests = ignore_id = side_effect = sext_ec = fail_atomic = 0;
    mode_dial = 2;                                                       /* Av */
    memset(store, 0, sizeof store);
    for (unsigned i = 0; i < 6; i++) {
        int w[6] = { (int)i - 2, 2 + (int)i, 1 - (int)i, (int)i % 3, (int)0xDEADBEEF, (int)0xDEADBEEF };
        put_cur(PLAT_PROP_PICSET_STD + i, w, 24);
    }
    set_int(PLAT_PROP_PICTURE_STYLE, 0x83);                  /* the user shoots Landscape */
    set_int(PLAT_PROP_WB_MODE_LV, 2); set_int(PLAT_PROP_WB_MODE_PH, 2);
    set_int(PLAT_PROP_WB_KELVIN_LV, 5600); set_int(PLAT_PROP_WB_KELVIN_PH, 5200);
    set_int(PLAT_PROP_WBS_BA, 1); set_int(PLAT_PROP_WBS_GM, 0xFD);   /* -3 as Canon reports it: low byte, rest zero */
    set_int(PLAT_PROP_AE_COMP, 8);                                      /* the user shoots at +1 stop */
}

static void card(void)
{
    memset(fs, 0, sizeof fs);
    safe_file = atomic_writes = removes = nlog = 0;
    put_file(TF_APP_DIR "/RECIPES/TSTWARM.RCP",
             "name=Test warm\nbase=portrait contrast=-1 saturation=1 tone=2 sharpness=3\nwb=kelvin kelvin=3800 wbs_ba=4 wbs_gm=-2\n");
    put_file(TF_APP_DIR "/RECIPES/TSTBW.RCP", "name=Test B&W\nbase=monochrome contrast=2 sharpness=5\nmono_filter=red alo=low htp=on\n");
    put_file(TF_APP_DIR "/RECIPES/TSTBAD.RCP", "name=Test bad\nbase=standard contrast=9\n");
    put_file(TF_APP_DIR "/RECIPES/README.TXT", "not a recipe\n");
    put_file(TF_APP_DIR "/LOG.TXT", "x");
}

static struct tf_snap snap(void)
{
    struct tf_snap s;
    memset(&s, 0, sizeof s);
    for (unsigned i = 0; i < tf_rcp_managed_count(); i++) {
        s.p[i].id = tf_rcp_managed_id(i);
        s.p[i].len = (unsigned)plat_prop_read(s.p[i].id, s.p[i].data, TF_VAL_MAX);
    }
    s.n = tf_rcp_managed_count();
    return s;
}
static int same(const struct tf_snap *a, const struct tf_snap *b)
{
    if (a->n != b->n) return 0;
    for (unsigned i = 0; i < a->n; i++)
        if (a->p[i].id != b->p[i].id || a->p[i].len != b->p[i].len || memcmp(a->p[i].data, b->p[i].data, a->p[i].len)) return 0;
    return 1;
}
static int logged(const char *needle)
{
    for (int i = 0; i < nlog; i++) if (strstr(logbuf[i], needle)) return 1;
    return 0;
}

static void boot(void)
{
    card(); camera();
    tf_rcp_init();
    tf_rcp_refresh();
}

static void lists_recipes_in_order_and_flags_invalid_ones(void)
{
    boot();
    CHECK_EQ(tf_rcp_count(), 4);                       /* Stock + 3 .RCP, README.TXT ignored */
    char l[64];
    tf_rcp_label(0, l, sizeof l); CHECK(!strcmp(l, "* Stock (restore)"));
    tf_rcp_label(1, l, sizeof l); CHECK(!strcmp(l, "  Test bad  (invalid)"));
    tf_rcp_label(2, l, sizeof l); CHECK(!strcmp(l, "  Test B&W"));
    tf_rcp_label(3, l, sizeof l); CHECK(!strcmp(l, "  Test warm"));
    CHECK(!tf_rcp_get(1)->valid);
    CHECK(tf_rcp_get(2)->valid && tf_rcp_get(3)->valid);
    tf_rcp_label(3, l, 8); CHECK_EQ(strlen(l), 7u);     /* truncates, still terminated */
}

static void apply_changes_exactly_the_recipe_fields(void)
{
    boot();
    struct tf_snap before = snap();
    const struct tf_recipe *warm = tf_rcp_get(3);
    CHECK_EQ(tf_rcp_apply(warm), TF_RCP_OK);
    unsigned portrait = PLAT_PROP_PICSET_STD + 1;
    CHECK_EQ(get_word(portrait, 0), -1); CHECK_EQ(get_word(portrait, 1), 3);
    CHECK_EQ(get_word(portrait, 2), 1); CHECK_EQ(get_word(portrait, 3), 2);
    CHECK_EQ(get_word(portrait, 4), (int)0xDEADBEEF);                      /* the two words we never touch */
    CHECK_EQ(get_word(PLAT_PROP_PICTURE_STYLE, 0), 0x82);
    CHECK_EQ(get_word(PLAT_PROP_WB_MODE_PH, 0), 9); CHECK_EQ(get_word(PLAT_PROP_WB_MODE_LV, 0), 9);
    CHECK_EQ(get_word(PLAT_PROP_WB_KELVIN_PH, 0), 3800); CHECK_EQ(get_word(PLAT_PROP_WB_KELVIN_LV, 0), 3800);
    CHECK_EQ(get_word(PLAT_PROP_WBS_BA, 0), 4); CHECK_EQ(get_word(PLAT_PROP_WBS_GM, 0), 0xFE);   /* -2 in Canon's form */
    /* nothing else moved */
    struct tf_snap after = snap();
    for (unsigned i = 0; i < before.n; i++) {
        unsigned id = before.p[i].id;
        int touched = id == portrait || id == PLAT_PROP_PICTURE_STYLE || id == PLAT_PROP_WB_MODE_PH || id == PLAT_PROP_WB_MODE_LV ||
                      id == PLAT_PROP_WB_KELVIN_PH || id == PLAT_PROP_WB_KELVIN_LV || id == PLAT_PROP_WBS_BA || id == PLAT_PROP_WBS_GM;
        CHECK_EQ(memcmp(before.p[i].data, after.p[i].data, before.p[i].len) == 0, !touched);
    }
    CHECK(fidx(TF_APP_DIR "/ORIG.CFG") >= 0);
    CHECK(fidx(TF_APP_DIR "/STATE.CFG") >= 0);
    CHECK(strstr(fs[fidx(TF_APP_DIR "/STATE.CFG")].data, "recipe=TSTWARM.RCP") != NULL);
    CHECK(logged("rcp verified"));
    char l[64]; tf_rcp_label(3, l, sizeof l); CHECK(!strcmp(l, "* Test warm"));
    tf_rcp_label(0, l, sizeof l); CHECK(!strcmp(l, "  Stock (restore)"));
}

static void restore_gives_back_the_users_bytes_and_clears_orig(void)
{
    boot();
    struct tf_snap before = snap();
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(3)), TF_RCP_OK);
    struct tf_snap mid = snap();
    CHECK(!same(&before, &mid));
    CHECK_EQ(tf_rcp_restore(), TF_RCP_OK);
    struct tf_snap after = snap();
    CHECK(same(&before, &after));                                          /* byte for byte */
    CHECK(fidx(TF_APP_DIR "/ORIG.CFG") < 0);
    CHECK(strstr(fs[fidx(TF_APP_DIR "/STATE.CFG")].data, "recipe=STOCK") != NULL);
    CHECK(!strcmp(tf_rcp_active(), ""));
    CHECK_EQ(tf_rcp_restore(), TF_RCP_NOTHING);                            /* already stock */
    /* the next apply snapshots the camera as the user has it by then */
    int w[6] = { 4, 4, 4, 4, (int)0xDEADBEEF, (int)0xDEADBEEF };
    put_cur(PLAT_PROP_PICSET_STD + 4, w, 24);                              /* user changes Faithful in Canon's menu */
    struct tf_snap changed = snap();
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(3)), TF_RCP_OK);
    CHECK_EQ(tf_rcp_restore(), TF_RCP_OK);
    struct tf_snap again = snap();
    CHECK(same(&changed, &again));
}

static void switching_recipes_leaves_nothing_of_the_first(void)
{
    boot();
    struct tf_snap before = snap();
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(3)), TF_RCP_OK);                      /* warm: kelvin WB, portrait style */
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(2)), TF_RCP_OK);                      /* B&W: monochrome, no WB fields */
    CHECK_EQ(get_word(PLAT_PROP_PICTURE_STYLE, 0), 0x86);
    CHECK_EQ(get_word(PLAT_PROP_WB_MODE_PH, 0), 2);                        /* back to the user's own WB */
    CHECK_EQ(get_word(PLAT_PROP_WB_KELVIN_PH, 0), 5200);
    CHECK_EQ(get_word(PLAT_PROP_WBS_BA, 0), 1);
    CHECK_EQ(get_word(PLAT_PROP_WBS_GM, 0), 0xFD);
    unsigned mono = PLAT_PROP_PICSET_STD + 5;
    CHECK_EQ(get_word(mono, 0), 2); CHECK_EQ(get_word(mono, 1), 5);
    CHECK_EQ(get_word(mono, 2), 1 - 5);                                    /* saturation/tone slots of Monochrome untouched */
    CHECK_EQ(get_word(PLAT_PROP_PICSET_STD + 1, 0), -1);                   /* portrait's sliders: back to the user's */
    CHECK(logged("rcp skipped"));                                          /* alo/htp/mono_filter named, not written */
    CHECK_EQ(tf_rcp_restore(), TF_RCP_OK);
    struct tf_snap after = snap();
    CHECK(same(&before, &after));
}

static void applying_twice_writes_nothing_the_second_time(void)
{
    boot();
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(3)), TF_RCP_OK);
    int r = requests, aw = atomic_writes;
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(3)), TF_RCP_OK);
    CHECK_EQ(requests, r);
    CHECK_EQ(atomic_writes, aw);                                           /* STATE.CFG only on change, ORIG.CFG once */
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(2)), TF_RCP_OK);
    CHECK_EQ(atomic_writes, aw + 1);                                       /* new recipe: STATE.CFG once more */
}

static void invalid_recipe_is_never_applied(void)
{
    boot();
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(1)), TF_RCP_INVALID);
    CHECK_EQ(requests, 0);
    CHECK_EQ(atomic_writes, 0);
    CHECK(fidx(TF_APP_DIR "/ORIG.CFG") < 0);
    tf_rcp_pick(1);
    CHECK(strstr(tf_rcp_status(), "Invalid recipe: contrast") != NULL);
    CHECK_EQ(requests, 0);
}

static void safe_busy_and_unknown_state_write_nothing(void)
{
    boot();
    safe_file = 1;
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(3)), TF_RCP_SAFE);
    tf_rcp_pick(3);
    CHECK(strstr(tf_rcp_status(), "SAFE") != NULL);
    CHECK_EQ(requests, 0); CHECK_EQ(atomic_writes, 0);
    safe_file = 0;
    busy_code = PLAT_PS_BUSY;
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(3)), TF_RCP_BUSY);
    busy_code = PLAT_PS_UNKNOWN_STATE;
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(3)), TF_RCP_BUSY);
    CHECK_EQ(requests, 0); CHECK_EQ(atomic_writes, 0);
    CHECK(fidx(TF_APP_DIR "/ORIG.CFG") < 0);                               /* not even the snapshot */
    busy_code = 0;
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(3)), TF_RCP_OK);
}

static void settings_canon_has_not_delivered_refuse(void)
{
    boot();
    for (int i = 0; i < nstore; i++) if (store[i].id == PLAT_PROP_WBS_GM) store[i].have = 0;
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(3)), TF_RCP_NO_PROPS);
    CHECK_EQ(requests, 0); CHECK_EQ(atomic_writes, 0);
}

static void a_damaged_orig_is_never_overwritten_or_used(void)
{
    boot();
    put_file(TF_APP_DIR "/ORIG.CFG", "T3IFILM ORIG 1\nP 02060001 24 00\nEND 00000000\n");
    tf_rcp_init();
    CHECK(logged("orig=UNUSABLE"));
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(3)), TF_RCP_ORIG_BAD);
    CHECK_EQ(tf_rcp_restore(), TF_RCP_ORIG_BAD);
    CHECK_EQ(requests, 0); CHECK_EQ(atomic_writes, 0);
    CHECK(fidx(TF_APP_DIR "/ORIG.CFG") >= 0);
    tf_rcp_pick(3);
    CHECK(strstr(tf_rcp_status(), "ORIG.CFG") != NULL);
}

static void a_refused_write_stops_and_stock_still_restores(void)
{
    boot();
    struct tf_snap before = snap();
    ignore_id = PLAT_PROP_WB_MODE_PH;                                      /* Canon never reports this one */
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(3)), TF_RCP_WRITE);
    CHECK_EQ(tf_rcp_last_ps(), PLAT_PS_READBACK);
    CHECK(fidx(TF_APP_DIR "/STATE.CFG") < 0);                              /* not recorded as applied */
    tf_rcp_pick(3);
    CHECK(strstr(tf_rcp_status(), "Pick Stock") != NULL);
    ignore_id = 0;
    CHECK_EQ(tf_rcp_restore(), TF_RCP_OK);
    struct tf_snap after = snap();
    CHECK(same(&before, &after));
}

static void a_side_effect_is_caught_by_the_final_verify(void)
{
    boot();
    struct tf_snap before = snap();
    side_effect = 1;
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(3)), TF_RCP_VERIFY);
    CHECK(logged("VERIFY FAILED"));
    side_effect = 0;
    CHECK_EQ(tf_rcp_restore(), TF_RCP_OK);
    struct tf_snap after = snap();
    CHECK(same(&before, &after));
}

static void init_reads_state_and_a_leftover_orig(void)
{
    boot();
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(2)), TF_RCP_OK);
    tf_rcp_init();                                                          /* a reboot: files survive, memory does not */
    CHECK(!strcmp(tf_rcp_active(), "TSTBW.RCP"));
    CHECK(logged("orig=yes state=TSTBW.RCP"));
    tf_rcp_refresh();
    char l[64]; tf_rcp_label(2, l, sizeof l); CHECK(!strcmp(l, "* Test B&W"));
    CHECK_EQ(tf_rcp_restore(), TF_RCP_OK);                                  /* the snapshot from before the reboot is used */
}

static void pick_sets_a_status_line(void)
{
    boot();
    tf_rcp_pick(3); CHECK(!strcmp(tf_rcp_status(), "Applied: Test warm"));
    tf_rcp_pick(0); CHECK(!strcmp(tf_rcp_status(), "Stock settings restored"));
    tf_rcp_pick(0); CHECK(strstr(tf_rcp_status(), "Already stock") != NULL);
    int r = requests;
    tf_rcp_pick(9); tf_rcp_pick(-1);
    CHECK_EQ(requests, r);
    busy_code = PLAT_PS_BUSY;
    tf_rcp_pick(3); CHECK(strstr(tf_rcp_status(), "Not now") != NULL);
}

static void a_full_card_of_recipes_is_capped(void)
{
    card(); camera();
    for (int i = 0; i < 20 && i < NF - 8; i++) {
        char p[64];
        snprintf(p, sizeof p, TF_APP_DIR "/RECIPES/R%02d.RCP", i);
        put_file(p, "base=standard\n");
    }
    tf_rcp_init();
    tf_rcp_refresh();
    CHECK(tf_rcp_count() <= TF_RCP_MAX + 1);
    CHECK(tf_rcp_count() > 8);
}

/* --- exposure compensation (ec=) --- */

/* ZEC.RCP sorts last: row 4 */
static const struct tf_recipe *ec_recipe(const char *ec)
{
    char t[96];
    snprintf(t, sizeof t, "name=EC test\nbase=portrait contrast=-1\nec=%s\n", ec);
    put_file(TF_APP_DIR "/RECIPES/ZEC.RCP", t);
    tf_rcp_refresh();
    const struct tf_recipe *r = tf_rcp_get(4);
    CHECK(r && r->valid && !strcmp(r->file, "ZEC.RCP"));
    return r;
}
static void drop(unsigned id) { for (int i = 0; i < nstore; i++) if (store[i].id == id) store[i].have = 0; }
static int orig_has_ec(void)
{
    int i = fidx(TF_APP_DIR "/ORIG.CFG");
    return i >= 0 && strstr(fs[i].data, "P 80000008 4 ") != NULL;
}

static void ec_is_set_switched_back_and_restored(void)
{
    boot();
    struct tf_snap before = snap();
    CHECK_EQ(before.n, 14u);
    CHECK_EQ(tf_rcp_apply(ec_recipe("+2/3")), TF_RCP_OK);
    CHECK_EQ(get_word(PLAT_PROP_AE_COMP, 0), 5);                        /* 2/3 stop = 5/8 */
    CHECK(orig_has_ec());
    CHECK(logged("rcp verified: all 14 settings"));
    CHECK_EQ(tf_rcp_apply(ec_recipe("-1/3")), TF_RCP_OK);
    CHECK_EQ(get_word(PLAT_PROP_AE_COMP, 0), 0xFD);                     /* -3/8 in the low-byte form */
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(2)), TF_RCP_OK);                   /* B&W has no ec=: back to the user's +1 */
    CHECK_EQ(get_word(PLAT_PROP_AE_COMP, 0), 8);
    CHECK_EQ(tf_rcp_apply(ec_recipe("-2")), TF_RCP_OK);
    CHECK_EQ(get_word(PLAT_PROP_AE_COMP, 0), 0xF0);
    tf_rcp_pick(0);
    CHECK(!strcmp(tf_rcp_status(), "Stock settings restored"));
    struct tf_snap after = snap();
    CHECK(same(&before, &after));
    CHECK(fidx(TF_APP_DIR "/ORIG.CFG") < 0);
    requests = 0;
    CHECK_EQ(tf_rcp_apply(ec_recipe("+1")), TF_RCP_OK);                 /* the user's own +1: nothing to write for EC */
    CHECK_EQ(ec_requests(), 0);
}

static void ec_in_canons_sign_extended_form_still_verifies(void)
{
    boot();
    sext_ec = 1;
    set_int(PLAT_PROP_AE_COMP, -5);                                     /* the user at -2/3, Canon's bytes FB FF FF FF */
    struct tf_snap before = snap();
    CHECK_EQ(tf_rcp_apply(ec_recipe("-1/3")), TF_RCP_OK);
    CHECK_EQ(get_word(PLAT_PROP_AE_COMP, 0), -3);
    CHECK_EQ(tf_rcp_apply(ec_recipe("-2/3")), TF_RCP_OK);
    CHECK_EQ(ec_requests(), 2);
    CHECK_EQ(get_word(PLAT_PROP_AE_COMP, 0), -5);
    CHECK_EQ(tf_rcp_apply(ec_recipe("-2/3")), TF_RCP_OK);              /* Canon already holds it, sign-extended: not written */
    CHECK_EQ(ec_requests(), 2);
    CHECK_EQ(tf_rcp_restore(), TF_RCP_OK);
    struct tf_snap after = snap();
    CHECK(same(&before, &after));
}

static void ec_safe_and_busy_write_nothing(void)
{
    boot();
    const struct tf_recipe *r = ec_recipe("+1/3");
    safe_file = 1;
    CHECK_EQ(tf_rcp_apply(r), TF_RCP_SAFE);
    tf_rcp_pick(4); CHECK(strstr(tf_rcp_status(), "SAFE") != NULL);
    safe_file = 0; busy_code = PLAT_PS_BUSY;
    CHECK_EQ(tf_rcp_apply(r), TF_RCP_BUSY);
    CHECK_EQ(requests, 0); CHECK_EQ(atomic_writes, 0);
    CHECK_EQ(get_word(PLAT_PROP_AE_COMP, 0), 8);
}

/* An ORIG.CFG from the build before ec=: thirteen settings, no exposure compensation. */
static void put_old_orig(void)
{
    struct tf_snap o = snap();
    o.n = 13;                                                            /* drop EC, the last managed setting */
    static char b[TF_CFG_MAX];
    int n = tf_orig_encode(&o, b, sizeof b);
    CHECK(n > 0);
    b[n] = 0;
    put_file(TF_APP_DIR "/ORIG.CFG", b);
    put_file(TF_APP_DIR "/STATE.CFG", "");
    tf_rcp_init();
}

static void ec_old_orig_gets_the_current_value_added(void)
{
    boot();
    set_int(PLAT_PROP_AE_COMP, 0xFB);                                   /* the user at -2/3 */
    struct tf_snap user = snap();
    put_old_orig();
    struct tf_snap old;
    int oi = fidx(TF_APP_DIR "/ORIG.CFG");
    CHECK_EQ(tf_orig_decode(fs[oi].data, (unsigned)fs[oi].len, &old), 0);
    CHECK(logged("orig=yes (no exposure comp.)"));
    CHECK_EQ(tf_rcp_apply(ec_recipe("+2/3")), TF_RCP_OK);
    CHECK(logged("ORIG.CFG had no exposure comp.: added"));
    CHECK_EQ(get_word(PLAT_PROP_AE_COMP, 0), 5);
    struct tf_snap now;                                                   /* the old thirteen, unchanged, plus EC */
    oi = fidx(TF_APP_DIR "/ORIG.CFG");
    CHECK_EQ(tf_orig_decode(fs[oi].data, (unsigned)fs[oi].len, &now), 0);
    CHECK_EQ(now.n, 14u);
    for (unsigned i = 0; i < 13; i++)
        CHECK(now.p[i].id == old.p[i].id && now.p[i].len == old.p[i].len && !memcmp(now.p[i].data, old.p[i].data, old.p[i].len));
    CHECK(now.p[13].id == PLAT_PROP_AE_COMP && now.p[13].data[0] == 0xFB);
    tf_rcp_init();                                                        /* survives a reboot */
    CHECK(logged("orig=yes state=ZEC.RCP"));
    CHECK_EQ(tf_rcp_restore(), TF_RCP_OK);
    struct tf_snap after = snap();
    CHECK(same(&user, &after));
}

static void ec_old_orig_that_cannot_be_extended_skips_ec(void)
{
    boot();
    put_old_orig();
    int oi = fidx(TF_APP_DIR "/ORIG.CFG");
    char keep[4200]; int klen = fs[oi].len; memcpy(keep, fs[oi].data, (size_t)klen);
    ec_recipe("+1/3");
    fail_atomic = 1;                                                     /* the card refuses the new ORIG.CFG */
    tf_rcp_pick(4);
    CHECK(strstr(tf_rcp_status(), "Applied, except exposure comp.: EC test") != NULL);
    CHECK(logged("ORIG.CFG unchanged"));
    CHECK(logged("exposure comp. NOT set: ORIG.CFG has no original value"));
    CHECK_EQ(ec_requests(), 0);
    CHECK_EQ(get_word(PLAT_PROP_AE_COMP, 0), 8);
    CHECK_EQ(get_word(PLAT_PROP_PICTURE_STYLE, 0), 0x82);                /* the rest of the recipe is applied */
    CHECK(fs[oi].len == klen && !memcmp(fs[oi].data, keep, (size_t)klen));
    fail_atomic = 0;
    CHECK_EQ(tf_rcp_restore(), TF_RCP_OK);                               /* EC was never ours: Stock is complete */
    CHECK(logged("exposure comp. left alone: ORIG.CFG has no original value"));
    CHECK_EQ(ec_requests(), 0);

    boot();                                                              /* old ORIG.CFG, Canon has not sent EC */
    put_old_orig();
    drop(PLAT_PROP_AE_COMP);
    CHECK_EQ(tf_rcp_apply(ec_recipe("+1")), TF_RCP_PARTIAL);
    CHECK(logged("NOT set: Canon has not delivered it"));
    CHECK(!orig_has_ec());
    CHECK_EQ(tf_rcp_restore(), TF_RCP_OK);
}

static void ec_refused_when_canons_length_differs(void)
{
    boot();
    unsigned char two[2] = { 8, 0 };
    put_cur(PLAT_PROP_AE_COMP, two, 2);
    CHECK_EQ(tf_rcp_apply(ec_recipe("+1/3")), TF_RCP_PARTIAL);
    CHECK(logged("NOT set: Canon's length is not 4"));
    CHECK_EQ(ec_requests(), 0);
    CHECK_EQ(plat_prop_set(PLAT_PROP_AE_COMP, (int[]){ 3 }, 4), PLAT_PS_LEN);   /* and the guard itself refuses */
    CHECK_EQ(ec_requests(), 0);
    CHECK_EQ(get_word(PLAT_PROP_PICTURE_STYLE, 0), 0x82);
    CHECK_EQ(tf_rcp_restore(), TF_RCP_OK);                              /* ORIG.CFG holds EC as 2 bytes: left alone */
}

static void ec_only_on_p_tv_av_and_stock_finishes_later(void)
{
    int modes[] = { 3 /* M */, 9 /* Full Auto */, 20, -1 /* not delivered */ };
    for (unsigned k = 0; k < 4; k++) {
        boot();
        mode_dial = modes[k];
        CHECK_EQ(tf_rcp_apply(ec_recipe("+1/3")), TF_RCP_PARTIAL);
        CHECK_EQ(ec_requests(), 0);
        CHECK(logged("NOT set: mode dial not on P, Tv or Av"));
    }
    for (int m = 0; m <= 2; m++) {
        boot();
        mode_dial = m;
        CHECK_EQ(tf_rcp_apply(ec_recipe("+1/3")), TF_RCP_OK);
        CHECK_EQ(get_word(PLAT_PROP_AE_COMP, 0), 3);
    }
    /* applied in Av, then the dial goes to M and the user picks Stock: everything else back, ORIG.CFG kept */
    boot();
    struct tf_snap before = snap();
    CHECK_EQ(tf_rcp_apply(ec_recipe("+5/3")), TF_RCP_OK);
    CHECK_EQ(get_word(PLAT_PROP_AE_COMP, 0), 13);
    mode_dial = 3;
    tf_rcp_pick(0);
    CHECK(strstr(tf_rcp_status(), "Stock restored, except exposure comp.") != NULL);
    CHECK_EQ(get_word(PLAT_PROP_AE_COMP, 0), 13);
    CHECK_EQ(get_word(PLAT_PROP_PICTURE_STYLE, 0), 0x83);
    CHECK(fidx(TF_APP_DIR "/ORIG.CFG") >= 0);
    CHECK(!strcmp(tf_rcp_active(), ""));
    mode_dial = 0;
    CHECK_EQ(tf_rcp_restore(), TF_RCP_OK);
    struct tf_snap after = snap();
    CHECK(same(&before, &after));
    CHECK(fidx(TF_APP_DIR "/ORIG.CFG") < 0);
    /* a recipe without ec= in M after one with: the old EC cannot be undone, so it says so */
    boot();
    CHECK_EQ(tf_rcp_apply(ec_recipe("-1")), TF_RCP_OK);
    mode_dial = 3;
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(3)), TF_RCP_PARTIAL);
    CHECK_EQ(get_word(PLAT_PROP_AE_COMP, 0), 0xF8);
}

static void ec_not_delivered_on_a_fresh_card(void)
{
    boot();
    drop(PLAT_PROP_AE_COMP);
    CHECK_EQ(tf_rcp_apply(tf_rcp_get(3)), TF_RCP_OK);                   /* no ec=: nothing missed */
    CHECK(!orig_has_ec());
    CHECK_EQ(tf_rcp_apply(ec_recipe("+2/3")), TF_RCP_PARTIAL);
    CHECK_EQ(ec_requests(), 0);
    CHECK_EQ(tf_rcp_restore(), TF_RCP_OK);
}

static void ec_half_stop_camera_takes_only_whole_stops(void)
{
    boot();
    set_int(PLAT_PROP_AE_COMP, 4);                                      /* +1/2: C.Fn set to half stops */
    CHECK_EQ(tf_rcp_apply(ec_recipe("+1/3")), TF_RCP_PARTIAL);
    CHECK(logged("1/2-stop"));
    CHECK_EQ(ec_requests(), 0);
    CHECK_EQ(tf_rcp_apply(ec_recipe("+1")), TF_RCP_OK);
    CHECK_EQ(get_word(PLAT_PROP_AE_COMP, 0), 8);
    CHECK_EQ(tf_rcp_restore(), TF_RCP_OK);
    CHECK_EQ(get_word(PLAT_PROP_AE_COMP, 0), 4);
}

static void ec_readback_failure_stops_and_stock_restores(void)
{
    boot();
    struct tf_snap before = snap();
    ignore_id = PLAT_PROP_AE_COMP;
    CHECK_EQ(tf_rcp_apply(ec_recipe("-1/3")), TF_RCP_WRITE);
    CHECK_EQ(tf_rcp_last_ps(), PLAT_PS_READBACK);
    ignore_id = 0;
    CHECK_EQ(tf_rcp_restore(), TF_RCP_OK);
    struct tf_snap after = snap();
    CHECK(same(&before, &after));
}

int main(void)
{
    RUN(lists_recipes_in_order_and_flags_invalid_ones);
    RUN(apply_changes_exactly_the_recipe_fields);
    RUN(restore_gives_back_the_users_bytes_and_clears_orig);
    RUN(switching_recipes_leaves_nothing_of_the_first);
    RUN(applying_twice_writes_nothing_the_second_time);
    RUN(invalid_recipe_is_never_applied);
    RUN(safe_busy_and_unknown_state_write_nothing);
    RUN(settings_canon_has_not_delivered_refuse);
    RUN(a_damaged_orig_is_never_overwritten_or_used);
    RUN(a_refused_write_stops_and_stock_still_restores);
    RUN(a_side_effect_is_caught_by_the_final_verify);
    RUN(init_reads_state_and_a_leftover_orig);
    RUN(pick_sets_a_status_line);
    RUN(a_full_card_of_recipes_is_capped);
    RUN(ec_is_set_switched_back_and_restored);
    RUN(ec_in_canons_sign_extended_form_still_verifies);
    RUN(ec_safe_and_busy_write_nothing);
    RUN(ec_old_orig_gets_the_current_value_added);
    RUN(ec_old_orig_that_cannot_be_extended_skips_ec);
    RUN(ec_refused_when_canons_length_differs);
    RUN(ec_only_on_p_tv_av_and_stock_finishes_later);
    RUN(ec_not_delivered_on_a_fresh_card);
    RUN(ec_half_stop_camera_takes_only_whole_stops);
    RUN(ec_readback_failure_stops_and_stock_restores);
    return TEST_RESULT;
}
