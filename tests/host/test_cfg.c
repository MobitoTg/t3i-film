/* ORIG.CFG / STATE.CFG formats (damage detection) and the atomic replace with a power cut at every step. */
#include <string.h>
#include <stdlib.h>
#include "t3i_test.h"
#include "../../src/app/cfg.c"
#include "../../src/plat/fio_atomic.h"

static struct tf_snap mk(unsigned n)
{
    struct tf_snap s;
    memset(&s, 0, sizeof s);
    s.n = n;
    for (unsigned i = 0; i < n; i++) {
        s.p[i].id = 0x02060001 + i;
        s.p[i].len = i % 2 ? 4 : 0x18;
        for (unsigned k = 0; k < s.p[i].len; k++)
            s.p[i].data[k] = (unsigned char)(i * 31 + k * 7 + 1);
    }
    return s;
}

static void orig_round_trip(void)
{
    char buf[TF_CFG_MAX];
    struct tf_snap a = mk(13), b;
    int n = tf_orig_encode(&a, buf, sizeof buf);
    CHECK(n > 0 && n < TF_CFG_MAX);
    CHECK(tf_cfg_valid(buf, (unsigned)n));
    CHECK_EQ(tf_orig_decode(buf, (unsigned)n, &b), 0);
    CHECK_EQ(b.n, 13u);
    for (unsigned i = 0; i < 13; i++) {
        CHECK_EQ(b.p[i].id, a.p[i].id);
        CHECK_EQ(b.p[i].len, a.p[i].len);
        CHECK(!memcmp(b.p[i].data, a.p[i].data, a.p[i].len));
    }
    CHECK(strncmp(buf, "T3IFILM ORIG 1\nP 02060001 24 ", 29) == 0);
    CHECK(tf_snap_find(&b, 0x02060003) != NULL);
    CHECK(tf_snap_find(&b, 0x1234) == NULL);
    /* does not fit */
    CHECK_EQ(tf_orig_encode(&a, buf, 100), -1);
    /* unusable snapshots */
    struct tf_snap e = mk(0);
    CHECK_EQ(tf_orig_encode(&e, buf, sizeof buf), -1);
    a.p[2].len = 0;
    CHECK_EQ(tf_orig_encode(&a, buf, sizeof buf), -1);
    a.p[2].len = TF_VAL_MAX + 1;
    CHECK_EQ(tf_orig_encode(&a, buf, sizeof buf), -1);
}

static void orig_damage_is_always_detected(void)
{
    char buf[TF_CFG_MAX], t[TF_CFG_MAX];
    struct tf_snap a = mk(5), b;
    int n = tf_orig_encode(&a, buf, sizeof buf);
    /* every truncation */
    for (int k = 0; k < n; k++)
        CHECK(tf_orig_decode(buf, (unsigned)k, &b) != 0);
    /* every single-byte change */
    for (int k = 0; k < n; k++) {
        memcpy(t, buf, (size_t)n);
        t[k] ^= 0x01;
        CHECK(tf_orig_decode(t, (unsigned)n, &b) != 0 || !memcmp(t, buf, (size_t)n));
    }
    /* trailing garbage, wrong magic, version */
    memcpy(t, buf, (size_t)n); t[n] = 'x';
    CHECK(tf_orig_decode(t, (unsigned)n + 1, &b) != 0);
    memcpy(t, buf, (size_t)n); t[13] = '2';
    CHECK(tf_orig_decode(t, (unsigned)n, &b) != 0);
    CHECK(!tf_cfg_valid("", 0));
    CHECK(!tf_cfg_valid("hello\n", 6));
}

/* A hand-made file with a correct checksum but wrong content must still be refused. */
static int seal(char *out, const char *body)
{
    unsigned s = 0;
    for (const char *p = body; *p; p++) s += (unsigned char)*p;
    return snprintf(out, TF_CFG_MAX, "%sEND %08x\n", body, s);
}

static void orig_rejects_well_framed_nonsense(void)
{
    char t[TF_CFG_MAX];
    struct tf_snap b;
    int n;
    n = seal(t, "T3IFILM ORIG 1\nP 02060001 4 01020304\n");                 CHECK_EQ(tf_orig_decode(t, (unsigned)n, &b), 0);
    n = seal(t, "T3IFILM ORIG 1\n");                                        CHECK(tf_orig_decode(t, (unsigned)n, &b) != 0);    /* no settings */
    n = seal(t, "T3IFILM ORIG 1\nP 02060001 4 010203\n");                   CHECK(tf_orig_decode(t, (unsigned)n, &b) != 0);    /* short data */
    n = seal(t, "T3IFILM ORIG 1\nP 02060001 4 0102030405\n");               CHECK(tf_orig_decode(t, (unsigned)n, &b) != 0);    /* long data */
    n = seal(t, "T3IFILM ORIG 1\nP 02060001 4 0102030g\n");                 CHECK(tf_orig_decode(t, (unsigned)n, &b) != 0);
    n = seal(t, "T3IFILM ORIG 1\nP 2060001 4 01020304\n");                  CHECK(tf_orig_decode(t, (unsigned)n, &b) != 0);    /* id not 8 digits */
    n = seal(t, "T3IFILM ORIG 1\nP 02060001 0 \n");                         CHECK(tf_orig_decode(t, (unsigned)n, &b) != 0);
    n = seal(t, "T3IFILM ORIG 1\nP 02060001 33 00\n");                      CHECK(tf_orig_decode(t, (unsigned)n, &b) != 0);
    n = seal(t, "T3IFILM ORIG 1\nQ 02060001 4 01020304\n");                 CHECK(tf_orig_decode(t, (unsigned)n, &b) != 0);
    n = seal(t, "T3IFILM ORIG 1\nP 02060001 4 01020304\nP 02060001 4 01020304\n"); CHECK(tf_orig_decode(t, (unsigned)n, &b) != 0);   /* repeated id */
    n = seal(t, "T3IFILM ORIG 1\nP 02060001 4 01020304");                   CHECK(tf_orig_decode(t, (unsigned)n, &b) != 0);    /* no newline: END glued on */
    char big[TF_CFG_MAX] = "T3IFILM ORIG 1\n";
    for (int i = 0; i < TF_SNAP_MAX + 1; i++)
        snprintf(big + strlen(big), sizeof big - strlen(big), "P 0206%04x 4 01020304\n", i + 1);
    n = seal(t, big);                                                        CHECK(tf_orig_decode(t, (unsigned)n, &b) != 0);    /* too many */
}

static void state_round_trip_and_damage(void)
{
    char buf[TF_CFG_MAX], r[13];
    int n = tf_state_encode("WARM.RCP", buf, sizeof buf);
    CHECK(n > 0);
    CHECK(tf_cfg_valid(buf, (unsigned)n));
    CHECK_EQ(tf_state_decode(buf, (unsigned)n, r), 0);
    CHECK(!strcmp(r, "WARM.RCP"));
    n = tf_state_encode("", buf, sizeof buf);
    CHECK(strstr(buf, "recipe=STOCK\n") != NULL);
    CHECK_EQ(tf_state_decode(buf, (unsigned)n, r), 0);
    CHECK(!strcmp(r, ""));
    CHECK_EQ(tf_state_encode("lower.rcp", buf, sizeof buf), -1);          /* 8.3 upper case only */
    CHECK_EQ(tf_state_encode("TOOLONGNAME.RCP", buf, sizeof buf), -1);
    CHECK_EQ(tf_state_encode("A/B.RCP", buf, sizeof buf), -1);
    n = tf_state_encode("WARM.RCP", buf, sizeof buf);
    for (int k = 0; k < n; k++)
        CHECK(tf_state_decode(buf, (unsigned)k, r) != 0);
    char t[TF_CFG_MAX];
    n = seal(t, "T3IFILM STATE 1\nfuture=1\nrecipe=BW.RCP\nmore=2\n");       /* unknown keys are ignored */
    CHECK_EQ(tf_state_decode(t, (unsigned)n, r), 0);
    CHECK(!strcmp(r, "BW.RCP"));
    n = seal(t, "T3IFILM STATE 1\nfuture=1\n");                              CHECK(tf_state_decode(t, (unsigned)n, r) != 0);
    n = seal(t, "T3IFILM STATE 1\nrecipe=../X\n");                           CHECK(tf_state_decode(t, (unsigned)n, r) != 0);
    n = seal(t, "T3IFILM STATE 1\nrecipe=\n");                               CHECK(tf_state_decode(t, (unsigned)n, r) != 0);
    CHECK(tf_state_decode("T3IFILM ORIG 1\n", 15, r) != 0);
}

/* --- fake card with a power cut --- */
#define NF 6
static struct { char path[64]; char data[TF_CFG_MAX]; unsigned len; int used; } fs[NF];
static int cut_at, ops_done, dead;
static int fake_open_fail;

static int idx(const char *p)
{
    for (int i = 0; i < NF; i++) if (fs[i].used && !strcmp(fs[i].path, p)) return i;
    return -1;
}
static int mutate(void) { if (dead) return 0; if (cut_at >= 0 && ops_done >= cut_at) { dead = 1; return 0; } ops_done++; return 1; }
struct h { int i; unsigned pos; int w; };
static struct h hs[8];
static int nh;
static void *f_open_ro(const char *p)
{
    int i = idx(p);
    if (i < 0 || fake_open_fail) return (void *)-1;
    struct h *h = &hs[nh++ % 8];
    h->i = i; h->pos = 0; h->w = 0;
    return h;
}
static void *f_create(const char *p)
{
    if (!mutate()) return (void *)-1;
    int i = idx(p);
    if (i < 0) { for (i = 0; i < NF && fs[i].used; i++) ; if (i == NF) return (void *)-1; }
    fs[i].used = 1; strcpy(fs[i].path, p); fs[i].len = 0;
    struct h *h = &hs[nh++ % 8]; h->i = i; h->pos = 0; h->w = 1; return h;
}
static int f_exists(const char *p) { return idx(p) >= 0; }
static int f_read(void *hh, void *b, unsigned n) { struct h *h = hh; unsigned left = fs[h->i].len - h->pos; if (n > left) n = left; memcpy(b, fs[h->i].data + h->pos, n); h->pos += n; return (int)n; }
static int f_write(void *hh, const void *b, unsigned n)
{
    struct h *h = hh;
    int was_dead = dead;
    if (!mutate()) {
        if (!was_dead) {                    /* the cut lands inside this write: the first half is on the card */
            memcpy(fs[h->i].data + fs[h->i].len, b, n / 2); fs[h->i].len += n / 2;
        }
        return -1;
    }
    memcpy(fs[h->i].data + fs[h->i].len, b, n); fs[h->i].len += n; return (int)n;
}
static void f_close(void *h) { (void)h; }
static int f_remove(const char *p) { if (!mutate()) return -1; int i = idx(p); if (i < 0) return -1; fs[i].used = 0; return 0; }
static int f_rename(const char *a, const char *b)
{
    if (!mutate()) return -1;
    int i = idx(a);
    if (i < 0 || idx(b) >= 0) return -1;                                  /* Canon will not overwrite */
    strcpy(fs[i].path, b);
    return 0;
}
static const struct fa_ops ops = { f_open_ro, f_create, f_exists, f_read, f_write, f_close, f_remove, f_rename };

static void put_file(const char *p, const char *d)
{
    int i; for (i = 0; fs[i].used; i++) ;
    fs[i].used = 1; strcpy(fs[i].path, p); fs[i].len = (unsigned)strlen(d); memcpy(fs[i].data, d, fs[i].len);
}
static void wipe(void) { memset(fs, 0, sizeof fs); ops_done = dead = 0; cut_at = -1; fake_open_fail = 0; }

static void tmp_naming(void)
{
    char t[64];
    CHECK_EQ(fa_tmp_name("B:/T3IFILM/STATE.CFG", t, sizeof t), 0); CHECK(!strcmp(t, "B:/T3IFILM/STATE.TMP"));
    CHECK_EQ(fa_tmp_name("B:/T3.IFILM/X", t, sizeof t), 0);         CHECK(!strcmp(t, "B:/T3.IFILM/X.TMP"));
    CHECK_EQ(fa_tmp_name("B:/T3IFILM/ORIG.CFG", t, 10), -1);
}

static void atomic_replace_works_and_leaves_no_tmp(void)
{
    wipe();
    CHECK_EQ(fa_write_atomic(&ops, "B:/T/S.CFG", "one", 3), 0);          /* new file */
    CHECK(f_exists("B:/T/S.CFG") && !f_exists("B:/T/S.TMP"));
    CHECK_EQ(fa_write_atomic(&ops, "B:/T/S.CFG", "second", 6), 0);       /* replace */
    char b[16];
    CHECK_EQ(fa_read_all(&ops, "B:/T/S.CFG", b, sizeof b), 6);
    CHECK(!memcmp(b, "second", 6));
    CHECK(!f_exists("B:/T/S.TMP"));
    CHECK_EQ(fa_read_all(&ops, "B:/T/S.CFG", b, 5), -2);                 /* longer than the buffer */
    CHECK_EQ(fa_read_all(&ops, "B:/T/S.CFG", b, 6), 6);                  /* exactly fits */
    CHECK_EQ(fa_read_all(&ops, "B:/T/NOPE.CFG", b, 6), -1);
    put_file("B:/T/S.TMP", "stale half");                                /* a leftover tmp is replaced, not appended to */
    CHECK_EQ(fa_write_atomic(&ops, "B:/T/S.CFG", "third", 5), 0);
    CHECK_EQ(fa_read_all(&ops, "B:/T/S.CFG", b, sizeof b), 5);
    CHECK(!f_exists("B:/T/S.TMP"));
}

/* Cut the power at every mutating step of a replace, then recover: the file is always the whole old
 * or the whole new content, never a mixture, and nothing is left behind. */
static void power_cut_at_every_step(void)
{
    char oldc[TF_CFG_MAX], newc[TF_CFG_MAX], scratch[TF_CFG_MAX], got[TF_CFG_MAX];
    int n = tf_state_encode("OLD.RCP", oldc, sizeof oldc);
    int m = tf_state_encode("NEW.RCP", newc, sizeof newc);
    int steps = 0;
    for (int c = 0; c < 20; c++) {
        wipe();
        cut_at = c;
        put_file("B:/T/S.CFG", oldc); fs[0].len = (unsigned)n;
        int rc = fa_write_atomic(&ops, "B:/T/S.CFG", newc, (unsigned)m);
        int finished = rc == 0;
        dead = 0; cut_at = -1;                                             /* power is back */
        int have = fa_recover(&ops, "B:/T/S.CFG", tf_cfg_valid, scratch, sizeof scratch);
        CHECK(have);
        int g = fa_read_all(&ops, "B:/T/S.CFG", got, sizeof got);
        int is_old = g == n && !memcmp(got, oldc, (size_t)n), is_new = g == m && !memcmp(got, newc, (size_t)m);
        CHECK(is_old || is_new);
        if (finished) CHECK(is_new);
        CHECK(!f_exists("B:/T/S.TMP"));
        steps++;
        if (finished) break;
    }
    CHECK(steps >= 5);                                                     /* the replace really has several steps */
}

static void recover_never_promotes_a_half_written_tmp(void)
{
    char buf[TF_CFG_MAX], scratch[TF_CFG_MAX];
    wipe();
    int n = tf_state_encode("NEW.RCP", buf, sizeof buf);
    put_file("B:/T/S.TMP", buf); fs[0].len = (unsigned)n - 5;               /* target gone, tmp cut short */
    CHECK_EQ(fa_recover(&ops, "B:/T/S.CFG", tf_cfg_valid, scratch, sizeof scratch), 0);
    CHECK(!f_exists("B:/T/S.CFG") && !f_exists("B:/T/S.TMP"));
    wipe();
    put_file("B:/T/S.TMP", buf); fs[0].len = (unsigned)n;                   /* target gone, tmp whole: finish the job */
    CHECK_EQ(fa_recover(&ops, "B:/T/S.CFG", tf_cfg_valid, scratch, sizeof scratch), 1);
    CHECK(f_exists("B:/T/S.CFG") && !f_exists("B:/T/S.TMP"));
    wipe();
    put_file("B:/T/S.CFG", "keep"); put_file("B:/T/S.TMP", "junk");        /* both there: the target wins */
    CHECK_EQ(fa_recover(&ops, "B:/T/S.CFG", tf_cfg_valid, scratch, sizeof scratch), 1);
    CHECK(!f_exists("B:/T/S.TMP"));
    CHECK_EQ(fa_read_all(&ops, "B:/T/S.CFG", scratch, 16), 4);
    wipe();                                                                 /* nothing at all */
    CHECK_EQ(fa_recover(&ops, "B:/T/S.CFG", tf_cfg_valid, scratch, sizeof scratch), 0);
}

int main(void)
{
    RUN(orig_round_trip);
    RUN(orig_damage_is_always_detected);
    RUN(orig_rejects_well_framed_nonsense);
    RUN(state_round_trip_and_damage);
    RUN(tmp_naming);
    RUN(atomic_replace_works_and_leaves_no_tmp);
    RUN(power_cut_at_every_step);
    RUN(recover_never_promotes_a_half_written_tmp);
    return TEST_RESULT;
}
