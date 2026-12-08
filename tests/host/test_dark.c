/* The darkroom worker (src/app/dark.c) on a fake card with a fake clock and scripted Canon state. The real develop, the real
 * queue model and the real atomic-file code run; only the plat layer is fake.
 *
 * The centre piece is the power-cut sweep: a 5-photo run (3 on the card at boot, 2 arriving later through a capture that
 * bumps the job-state sequence) is cut before every mutating card operation (create, write, remove, rename), and again with
 * the cut tearing the write in half. After each cut the "camera" reboots (tf_dark_boot) and finishes. Whatever the cut:
 * the originals are byte-identical, every developed file is byte-identical to the host tool's output for that look, nothing
 * of ours is left over, the queue is valid and empty, and all five photos are done exactly once. */
#pragma GCC diagnostic ignored "-Wunused-function"
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>
#include "t3i_test.h"
#include "../../src/app/main.h"
#include "plat.h"
#include "../../src/app/fmt.c"
#include "../../src/app/dq.c"
#include "../../src/codec/jpegc.c"
#include "../../src/codec/jc_mem.h"
#include "../../src/codec/grain.c"
#include "../../src/codec/halation.c"
#include "synth_jpeg.h"
#include "../../src/plat/fio_atomic.h"

/* ---- the fake card ---- */
#define NF 160
#define MAXLOG 6000
static struct { char path[64]; uint8_t *d; unsigned n; int used; } fs[NF];
static struct { int f, pos, w; } hd[8];
static unsigned fake_us;
static char logbuf[MAXLOG][128]; static int nlog;
static int card_calls;                                    /* every card call except the ones a cut cannot change */
static int op_count, cut_at, cut_torn; static jmp_buf cut_jb; static int cut_armed;
static int write_limit_on, write_limit_for, rename_fail_n, atomic_violations, atomic_writes;
static void *allocs[64]; static int nallocs;

static int find(const char *p) { for (int i = 0; i < NF; i++) if (fs[i].used && !strcmp(fs[i].path, p)) return i; return -1; }
static void put_file(const char *p, const uint8_t *d, unsigned n)
{
    int i = find(p); if (i < 0) { for (i = 0; fs[i].used; i++); }
    fs[i].used = 1; snprintf(fs[i].path, 64, "%s", p); free(fs[i].d); fs[i].d = malloc(n + 1); memcpy(fs[i].d, d, n); fs[i].n = n;
}
static void del(int i) { free(fs[i].d); memset(&fs[i], 0, sizeof fs[i]); }
static int files_named(const char *prefix) { int n = 0; for (int i = 0; i < NF; i++) if (fs[i].used && !strncmp(fs[i].path, prefix, strlen(prefix))) n++; return n; }
static int has_suffix(const char *s, const char *suf) { size_t a = strlen(s), b = strlen(suf); return a >= b && !strcmp(s + a - b, suf); }

/* A mutating card operation: the place where the power can go. 1 means "cut now". */
static int mutating(void)
{
    card_calls++;
    op_count++;
    fake_us += 1000;
    return cut_armed && cut_at && op_count == cut_at;
}
static void power_cut(void) { longjmp(cut_jb, 1); }

int plat_file_exists(const char *p) { card_calls++; if (!strcmp(p, "B:/T3IFILM/SAFE")) return 0; return find(p) >= 0; }
int plat_mkdir(const char *p) { (void)p; card_calls++; return 0; }
int plat_prop_busy(void) { return 0; }
int plat_test_and_set(volatile int *f) { int o = *f; *f = 1; return o; }
void *plat_alloc(unsigned n) { if (nallocs >= 64) return NULL; return allocs[nallocs++] = calloc(1, n); }
void plat_io_boost(void) {}
unsigned plat_io_buf_size(void) { return 65536; }

int plat_log_append(const char *p, const char *l)
{
    (void)p;
    card_calls++;
    if (nlog < MAXLOG) snprintf(logbuf[nlog], 128, "%s", l);
    nlog++;
    return 0;
}
static int lq_drain(int max);
static int logged(const char *s) { lq_drain(1000); for (int i = 0; i < nlog && i < MAXLOG; i++) if (strstr(logbuf[i], s)) return 1; return 0; }
static int logged_count(const char *s) { lq_drain(1000); int n = 0; for (int i = 0; i < nlog && i < MAXLOG; i++) if (strstr(logbuf[i], s)) n++; return n; }

int plat_subdir_list(const char *dir, int (*cb)(const char *, void *), void *arg)
{
    card_calls++;
    char seen[16][16]; int ns = 0, n = 0; size_t l = strlen(dir);
    for (int k = 0; k < NF; k++) {
        if (!fs[k].used || strncmp(fs[k].path, dir, l) || fs[k].path[l] != '/') continue;
        const char *r = fs[k].path + l + 1, *e = strchr(r, '/');
        if (!e) continue;
        char nm[16]; snprintf(nm, 16, "%.*s", (int)(e - r), r);
        int dup = 0; for (int i = 0; i < ns; i++) if (!strcmp(seen[i], nm)) dup = 1;
        if (dup || ns >= 16) continue;
        strcpy(seen[ns++], nm); n++;
        if (cb(nm, arg)) return n;
    }
    return n;
}
static int dcim_listings;
int plat_dir_list_sz(const char *dir, int (*cb)(const char *, unsigned, void *), void *arg)
{
    card_calls++;
    if (!strncmp(dir, "B:/DCIM/", 8)) dcim_listings++;
    int n = 0; size_t l = strlen(dir);
    for (int k = 0; k < NF; k++)
        if (fs[k].used && !strncmp(fs[k].path, dir, l) && fs[k].path[l] == '/' && !strchr(fs[k].path + l + 1, '/')) {
            n++; fake_us += 400;
            if (cb(fs[k].path + l + 1, fs[k].n, arg)) break;
        }
    return n;
}
static int adapt_cb(const char *name, unsigned size, void *arg) { (void)size; return ((int (*)(const char *, void *))((void **)arg)[0])(name, ((void **)arg)[1]); }
int plat_dir_list(const char *dir, int (*cb)(const char *, void *), void *arg) { void *a[2] = { (void *)cb, arg }; return plat_dir_list_sz(dir, adapt_cb, a); }

/* handles: reads and writes through the same table (streams and the atomic-file ops) */
static void *open_h(const char *p, int writing)
{
    int i = find(p); if (i < 0) return NULL;
    for (int h = 0; h < 8; h++) if (!hd[h].f) { hd[h].f = i + 1; hd[h].pos = 0; hd[h].w = writing; return &hd[h]; }
    return NULL;
}
static void *create_h(const char *p)
{
    if (find(p) >= 0) return NULL;                           /* Canon's create does not check: our code must remove first */
    if (mutating()) power_cut();
    put_file(p, (const uint8_t *)"", 0);
    return open_h(p, 1);
}
static int read_h(void *h, void *b, unsigned n)
{
    card_calls++;
    __typeof__(hd[0]) *x = h; unsigned a = fs[x->f - 1].n - (unsigned)x->pos; if (a > n) a = n;
    memcpy(b, fs[x->f - 1].d + x->pos, a); x->pos += (int)a; fake_us += 300; return (int)a;
}
static int write_h(void *h, const void *b, unsigned n)
{
    __typeof__(hd[0]) *x = h; int i = x->f - 1;
    int cut = mutating();
    unsigned take = cut ? (cut_torn ? n / 2 : 0) : n;
    if (!cut && write_limit_on && strstr(fs[i].path, "T3I_000") && fs[i].path[strlen(fs[i].path) - 5] == '0' + write_limit_for
        && (int)fs[i].n + (int)n > 200) {                     /* "card full" for one photo's output */
        take = 0;
        return 0;
    }
    fs[i].d = realloc(fs[i].d, fs[i].n + take + 1); memcpy(fs[i].d + fs[i].n, b, take); fs[i].n += take;
    if (cut) power_cut();
    fake_us += 300;
    return (int)n;
}
static void close_h(void *h) { card_calls++; ((__typeof__(hd[0]) *)h)->f = 0; }
static int remove_f(const char *p) { card_calls++; int i = find(p); if (i < 0) return -1; if (mutating()) power_cut(); del(i); return 0; }
static int rename_f(const char *a, const char *b)
{
    card_calls++;
    int i = find(a); if (i < 0 || find(b) >= 0) return -1;
    if (mutating()) power_cut();
    if (rename_fail_n > 0 && has_suffix(b, ".JPG") && strstr(b, "/DEV/")) { rename_fail_n--; return -1; }
    snprintf(fs[i].path, 64, "%s", b); return 0;
}
static void *fa_open_ro(const char *p) { card_calls++; return open_h(p, 0); }
static int fa_exists(const char *p) { return find(p) >= 0; }
static const struct fa_ops fops = { fa_open_ro, create_h, fa_exists, read_h, write_h, close_h, remove_f, rename_f };

void *plat_fopen_r(const char *p) { card_calls++; return open_h(p, 0); }
void *plat_fopen_w(const char *p) { return create_h(p); }
int plat_fread(void *h, void *b, unsigned n);
int plat_fwrite(void *h, const void *b, unsigned n) { return write_h(h, b, n); }
int plat_fflush(void *h) { (void)h; return 0; }
void plat_fclose(void *h) { close_h(h); }
int plat_file_remove(const char *p) { if (find(p) < 0) return 0; return remove_f(p); }
int plat_file_rename(const char *a, const char *b) { return rename_f(a, b); }
int plat_file_read(const char *p, void *b, unsigned max) { return fa_read_all(&fops, p, b, max); }

/* the queue file's rewrites must only ever happen on RUN, never right after a pause (checked here, at the card) */
static int rewrite_check(void);
int plat_file_write_atomic(const char *p, const void *b, unsigned n)
{
    if (strstr(p, "QUEUE.DAT")) { atomic_writes++; if (!rewrite_check()) atomic_violations++; }
    return fa_write_atomic(&fops, p, b, n);
}
int plat_file_recover(const char *p, int (*valid)(const void *, unsigned), void *s, unsigned max) { return fa_recover(&fops, p, valid, s, max); }

/* ---- the fake Canon: properties, GUI mode, half-shutter, clock ---- */
struct fprop { unsigned id; int val, deliv; unsigned seq; };
static struct fprop P[] = {
    { PLAT_PROP_GUI_STATE, 0, 0, 0 }, { PLAT_PROP_JOB_STATE, 0, 0, 0 }, { PLAT_PROP_MVR_REC_START, 0, 0, 0 }, { PLAT_PROP_SHOOTING_MODE, 0, 0, 0 }, { PLAT_PROP_LV_ACTION, 0, 0, 0 },
    { PLAT_PROP_FREE_SPACE, 0, 0, 0 }, { PLAT_PROP_CLUSTER_SIZE, 0, 0, 0 }, { PLAT_PROP_BATTERY_POWER, 0, 0, 0 }, { PLAT_PROP_AUTO_POWEROFF, 0, 0, 0 },
};
static struct fprop *fp(unsigned id) { for (unsigned i = 0; i < sizeof P / sizeof P[0]; i++) if (P[i].id == id) return &P[i]; return NULL; }
static void setp(unsigned id, int v) { struct fprop *p = fp(id); p->val = v; p->deliv = 1; p->seq++; }
static void unsetp(unsigned id) { fp(id)->deliv = 0; }
int plat_prop_get(unsigned id, int *v) { struct fprop *p = fp(id); if (!p || !p->deliv) return -1; *v = p->val; return 0; }
unsigned plat_prop_seq(unsigned id) { struct fprop *p = fp(id); return p ? p->seq : 0; }
static int g_mode, g_half;
int plat_gui_mode(void) { return g_mode; }
int plat_halfshutter(void) { return g_half; }

unsigned plat_us(void) { return fake_us & 0xFFFFF; }
static int sleeps;
static void (*sleep_hook)(int ms);
struct ev { unsigned ms; void (*fn)(int); int arg; int fired; };
static struct ev evs[16]; static int nev;
static void add_ev(unsigned ms, void (*fn)(int), int arg) { evs[nev++] = (struct ev){ ms, fn, arg, 0 }; }
void plat_sleep(int ms)
{
    fake_us += (unsigned)ms * 1000; sleeps++;
    for (int i = 0; i < nev; i++)
        if (!evs[i].fired && fake_us / 1000 >= evs[i].ms) { evs[i].fired = 1; evs[i].fn(evs[i].arg); }
    if (sleep_hook) sleep_hook(ms);
}
void plat_task(const char *n, int p, int s, void (*f)(void *), void *a) { (void)n; (void)p; (void)s; (void)f; (void)a; }

/* the code under test */
#include "../../src/app/dark_gate.c"
#include "../../src/app/develop.c"
#include "../../src/app/dark.c"

/* read hook: scripts act at the Nth read of a develop (plat_fread is what develop's callbacks call) */
static int read_calls, read_script_at, read_script_kind;
static void press_stop_twice(void);
int plat_fread(void *h, void *b, unsigned n)
{
    ++read_calls;
    if (read_script_at && read_calls == read_script_at) {
        if (read_script_kind == 1) g_half = 1;
        if (read_script_kind == 2) g_mode = TF_DARK_GM_PLAY;
        if (read_script_kind == 3) g_mode = 0x10;
        if (read_script_kind == 4) press_stop_twice();
        read_script_at = 0;
    }
    return read_h(h, b, n);
}
#include "../../src/app/dark_text.c"
static int stop_seen, stop_text_ok;
static void press_stop_twice(void)
{
    struct tf_dark_status s;
    tf_dark_menu_develop();                                    /* SET on "Stop developing" */
    tf_dark_status_get(&s);
    stop_seen = s.stopping && !s.forced;
    char row[48]; tf_dark_row_develop(&s, row, sizeof row);
    stop_text_ok = !strncmp(row + 2, "Stopping", 8);
    tf_dark_menu_develop();                                    /* a second SET while stopping */
}
static int rewrite_check(void)
{
    struct tf_dark_snap s;
    take_snap(&s, clk_ms);
    return tf_dark_decide(&s) == TF_DARK_RUN && clk_ms >= hold_until;
}

/* ---- the photos ---- */
#define NPH 6
static uint8_t img[NPH][100000]; static unsigned imglen[NPH];
static uint8_t *expect[NPH]; static unsigned expectlen[NPH];
static uint8_t bigimg[200000]; static unsigned biglen;
static struct { int w, h; } dims[NPH] = { {0, 0}, { 160, 48 }, { 160, 32 }, { 128, 48 }, { 160, 48 }, { 96, 48 } };

static void make_image_wh(uint8_t *dst, unsigned *len, int w, int h)
{
    static mem_t m; jc_info info; header(&m, w, h, 0); jc_parse_mem(&info, m.b, m.n);
    jc_enc e; jc_enc_init(&e, &info, mem_sink, &m);
    for (int i = 0; i < info.mcus_x * info.mcus_y; i++) { int16_t t[10][64]; for (int k = 0; k < 4; k++) { rand_block(t[k]); t[k][0] = (int16_t)(k < 2 ? 600 + (int)(rnd() % 300) : (int)(rnd() % 100) - 50); } jc_enc_mcu(&e, t); }
    jc_enc_finish(&e); m.b[m.n++] = 0xFF; m.b[m.n++] = 0xD9;
    memcpy(dst, m.b, m.n); *len = (unsigned)m.n;
}

typedef struct { hal_t *h; grain_t *g; } refcombo_t;
static void ref_mcu(void *c, const jc_info *in, int mx, int my, int16_t blk[][64]) { refcombo_t *k = c; hal_mcu(k->h, in, mx, my, blk); grain_mcu(k->g, in, mx, my, blk); }
static mem_t refout;
static void reference(const uint8_t *b, unsigned n, unsigned seed)       /* the host tool's recipe for the M4 look, written out again */
{
    jc_info info; CHECK_EQ(jc_parse_mem(&info, b, n), 0);
    grain_t g; grain_init(&g, &info, seed, 2.0f, 1.5f);
    hal_t hal; uint8_t *pa = malloc(hal_cells(&info)); jc_work *w = malloc(sizeof *w); jc_mem mm = { b, n, 0, 0 };
    CHECK_EQ(hal_init(&hal, &info, pa, 0.6f, 200.f, 24.f, seed), 0);
    CHECK_EQ(hal_analyze(&hal, w, jc_mem_read, &mm), 0);
    refcombo_t c = { &hal, &g };
    refout.n = 0;
    CHECK_EQ(jc_process_mem(b, n, ref_mcu, &c, mem_sink, &refout, NULL), 0);
    free(pa); free(w);
}

static void make_photos(void)
{
    for (int n = 1; n < NPH; n++) {
        make_image_wh(img[n], &imglen[n], dims[n].w, dims[n].h);
        reference(img[n], imglen[n], (unsigned)n);
        expect[n] = malloc(refout.n); memcpy(expect[n], refout.b, refout.n); expectlen[n] = (unsigned)refout.n;
    }
    make_image_wh(bigimg, &biglen, 320, 80);
}

static char pth[NPH][64], outp[NPH][64];
static const char *src_path(int n) { snprintf(pth[n], 64, "B:/DCIM/100CANON/IMG_%04d.JPG", n); return pth[n]; }
static const char *out_path(int n) { snprintf(outp[n], 64, "B:/T3IFILM/DEV/100CANON/T3I_%04d.JPG", n); return outp[n]; }
static void add_photo(int n) { put_file(src_path(n), img[n], imglen[n]); }

/* the capture of a photo: job state 0x0B, 0x0A, then 0 (the sequence S0 saw), and the file appears with it */
static void ev_job(int v) { setp(PLAT_PROP_JOB_STATE, v); }
static void ev_arrive(int n) { add_photo(n); }
static void capture(unsigned at_ms, int n)
{
    add_ev(at_ms, ev_job, 0x0B); add_ev(at_ms + 300, ev_job, 0x0A); add_ev(at_ms + 400, ev_arrive, n); add_ev(at_ms + 600, ev_job, 0);
}

static void world(void)
{
    for (int i = 0; i < NF; i++) if (fs[i].used) del(i);
    memset(hd, 0, sizeof hd);
    nlog = card_calls = op_count = cut_at = cut_torn = cut_armed = nev = 0;
    write_limit_on = rename_fail_n = atomic_violations = atomic_writes = dcim_listings = 0;
    sleeps = 0; sleep_hook = 0; read_calls = read_script_at = 0; g_mode = g_half = 0;
    plane_of.valid = 0; dev_flag = 0; gate_fn = 0;
    for (unsigned i = 0; i < sizeof P / sizeof P[0]; i++) { P[i].deliv = 0; P[i].seq = 0; }
    setp(PLAT_PROP_GUI_STATE, 0); setp(PLAT_PROP_JOB_STATE, 0); setp(PLAT_PROP_MVR_REC_START, 0); setp(PLAT_PROP_SHOOTING_MODE, 2);
    setp(PLAT_PROP_LV_ACTION, 1); setp(PLAT_PROP_FREE_SPACE, 880532); setp(PLAT_PROP_CLUSTER_SIZE, 32768); setp(PLAT_PROP_BATTERY_POWER, 2);
    setp(PLAT_PROP_AUTO_POWEROFF, 240);
    in_seq = 0; force_flag = 0;
}

static char qfile[DQ_FILE_MAX];
static void put_queue(const struct dq *x) { int n = dq_encode(x, qfile, sizeof qfile); CHECK(n > 0); put_file("B:/T3IFILM/QUEUE.DAT", (const uint8_t *)qfile, (unsigned)n); }
static void put_initial_queue(void) { static struct dq x; dq_init(&x); dq_first_enable(&x, "100CANON", 0); put_queue(&x); }
static int queue_on_card(struct dq *out)
{
    int i = find("B:/T3IFILM/QUEUE.DAT");
    if (i < 0) return -1;
    return dq_load(out, (const char *)fs[i].d, fs[i].n);
}

/* ---- running the worker like the task does ---- */
static int pending_events(void);
static int settled(void)
{
    return !off && q && q->n == 0 && !dirty && !scan_due && lq_tail == lq_head && clk_ms >= boot_until && pending_events() == 0;
}
static int pending_events(void) { int n = 0; for (int i = 0; i < nev; i++) n += !evs[i].fired; return n; }

static int run_until(int (*done)(void), int max_steps)
{
    for (int i = 0; i < max_steps; i++) {
        if (done()) return i;
        if (tf_dark_step()) plat_sleep(20); else plat_sleep(250);
    }
    return -1;
}

/* power lost: RAM and open handles are gone, the card is what it is */
static void power_loss(void)
{
    memset(hd, 0, sizeof hd);
    plane_of.valid = 0; dev_flag = 0; gate_fn = 0; cut_armed = 0;
}

/* One whole scenario: boot, the five photos, settle. cut_at (set by the caller) cuts the power at that card operation. */
static int scenario(int k, int torn, int *ops_out)
{
    world();
    add_photo(1); add_photo(2); add_photo(3);
    put_initial_queue();
    capture(60000, 4);                                  /* a shot a minute in, and another 30 s after */
    capture(90000, 5);
    op_count = 0; cut_at = k; cut_torn = torn; cut_armed = k != 0;
    int cut = 0;
    if (setjmp(cut_jb) == 0) {
        tf_dark_boot();
        run_until(settled, 4000);
    } else {
        cut = 1;
        power_loss();
        fake_us += 20u * 1000u * 1000u;                 /* the user switches the camera back on */
        cut_at = 0;
        int boot_ops = op_count;
        (void)boot_ops;
        tf_dark_boot();
        run_until(settled, 4000);
    }
    if (ops_out) *ops_out = op_count;
    return cut;
}

static int big_intact(void) { int i = find(src_path(1)); return i >= 0 && fs[i].n == biglen && !memcmp(fs[i].d, bigimg, biglen); }
static int sources_intact(void)
{
    for (int n = 1; n < NPH; n++) {
        int i = find(src_path(n));
        if (i >= 0 && (fs[i].n != imglen[n] || memcmp(fs[i].d, img[n], imglen[n]))) return 0;
    }
    return 1;
}

static int no_leftovers(void)
{
    for (int i = 0; i < NF; i++) {
        if (!fs[i].used) continue;
        if (has_suffix(fs[i].path, ".PRT") || has_suffix(fs[i].path, ".TMP") || has_suffix(fs[i].path, ".BAD")) return 0;
        if (!strncmp(fs[i].path, "B:/DCIM/", 8) && !strstr(fs[i].path, "/IMG_")) return 0;       /* nothing of ours in DCIM */
    }
    return 1;
}

/* every file in DEV is the host tool's output for its photo, and every photo in `want` has one */
static int outputs_ok(const int *want, int nwant)
{
    for (int n = 1; n < NPH; n++) {
        int w = 0; for (int k = 0; k < nwant; k++) w |= want[k] == n;
        int i = find(out_path(n));
        if (w && i < 0) return 0;
        if (i >= 0 && (fs[i].n != expectlen[n] || memcmp(fs[i].d, expect[n], expectlen[n]))) return 0;
    }
    for (int i = 0; i < NF; i++)
        if (fs[i].used && !strncmp(fs[i].path, "B:/T3IFILM/DEV/", 15) && !has_suffix(fs[i].path, ".JPG")) return 0;
    return 1;
}

static const int ALL5[] = { 1, 2, 3, 4, 5 };

static void the_whole_run_finishes_with_byte_identical_files(void)
{
    int ops = 0;
    CHECK_EQ(scenario(0, 0, &ops), 0);
    CHECK(settled());
    CHECK(sources_intact() && no_leftovers() && outputs_ok(ALL5, 5));
    static struct dq cq;
    CHECK_EQ(queue_on_card(&cq), 0);
    CHECK_EQ(cq.n, 0); CHECK_EQ(cq.done, 5); CHECK_EQ(cq.ns, 0);
    CHECK(!strcmp(cq.mark_folder, "100CANON") && cq.mark_num == 5);
    CHECK_EQ(atomic_violations, 0); CHECK(atomic_writes >= 10);
    CHECK(logged("queue rewrite") && logged("developed IMG_0005.JPG") && logged("scan: queued 3") && logged("scan: queued 1"));
    CHECK(ops > 40);
    printf("    (a clean run has %d mutating card operations)\n", ops);
}

static void a_power_cut_at_every_card_operation_loses_nothing(void)
{
    int total = 0;
    scenario(0, 0, &total);
    int cuts = 0, bad = 0;
    for (int mode = 0; mode <= 1; mode++)                  /* 0: the operation never happens; 1: a write lands half way */
        for (int k = 1; k <= total + 2; k++) {
            int cut = scenario(k, mode, 0);
            cuts += cut;
            int ok = settled() && sources_intact() && no_leftovers() && outputs_ok(ALL5, 5) && atomic_violations == 0;
            static struct dq cq;
            ok = ok && queue_on_card(&cq) == 0 && cq.n == 0 && cq.done == 5 && cq.ns == 0 && cq.mark_num == 5;
            if (!ok && bad++ < 3) fprintf(stderr, "  cut %d (mode %d, cut=%d) left a bad card\n", k, mode, cut);
        }
    CHECK_EQ(bad, 0);
    CHECK(cuts >= 2 * total - 2);                           /* nearly every point was a real cut (the last two are past the end) */
    printf("    (%d cuts over %d operations, two kinds)\n", cuts, total);
}

/* a develop that is cut leaves a .PRT: the boot sweep removes it and the photo is redone (the attempt was counted) */
static void a_cut_mid_develop_is_swept_and_redone(void)
{
    int total = 0;
    scenario(0, 0, &total);
    int found = 0;
    for (int k = 1; k <= total; k++) {
        scenario(k, 1, 0);
        found += logged("boot: swept 1 stale .PRT");
    }
    CHECK(found >= 3);
}

static int all_five_done(void) { return q->n == 0 && !dirty && !scan_due && lq_tail == lq_head && clk_ms >= boot_until; }

/* ---- pause: the same bytes, whatever the moment ---- */
static int half_release_after, half_sleeps;
static void release_half_hook(int ms) { (void)ms; if (g_half && ++half_sleeps >= half_release_after) { g_half = 0; half_sleeps = 0; } }

static void a_pause_at_any_read_gives_the_same_bytes(void)
{
    int total_reads = 0;
    for (int at = 0; at <= 40; at++) {
        world();
        put_file(src_path(1), bigimg, biglen);               /* 20x5 MCUs: the MCU gate asks too */
        static struct dq x; dq_init(&x); dq_first_enable(&x, "100CANON", 0); put_queue(&x);
        reference(bigimg, biglen, 1);
        sleep_hook = release_half_hook; half_release_after = 3; half_sleeps = 0;
        read_script_at = at; read_script_kind = 1;         /* half-press at the Nth read */
        tf_dark_boot();
        run_until(settled, 3000);
        if (at == 0) total_reads = read_calls;
        int i = find(out_path(1));
        CHECK(settled() && i >= 0 && fs[i].n == refout.n && !memcmp(fs[i].d, refout.b, refout.n));
        CHECK(no_leftovers() && big_intact());
        if (at > 0 && at <= total_reads - 2) {
            CHECK(logged("gate pause (half-press)"));
            CHECK(logged("worker quiet within"));
            CHECK(logged("gate resumed after"));
        }
        CHECK_EQ(atomic_violations, 0);
    }
    CHECK(total_reads >= 8);
}

/* ---- abort: PLAY or MENU opens mid-develop ---- */
static int back_after_steps, play_steps;
static void leave_play_hook(int ms) { (void)ms; if (g_mode == TF_DARK_GM_PLAY && ++play_steps >= back_after_steps) { g_mode = 0; play_steps = 0; } }

static void play_mid_develop_aborts_leaves_nothing_and_does_not_cost_an_attempt(void)
{
    int total_reads = 0, aborted = 0;
    for (int at = 0; at <= 40; at++) {
        world();
        put_file(src_path(1), bigimg, biglen);
        static struct dq x; dq_init(&x); dq_first_enable(&x, "100CANON", 0); put_queue(&x);
        reference(bigimg, biglen, 1);
        sleep_hook = leave_play_hook; back_after_steps = 20; play_steps = 0;
        read_script_at = at; read_script_kind = 2;
        tf_dark_boot();
        int opened_play_seen = 0;
        for (int i = 0; i < 3000 && !settled(); i++) {
            if (tf_dark_step()) plat_sleep(20); else plat_sleep(250);
            if (g_mode == TF_DARK_GM_PLAY && !opened_play_seen && !in_dev && logged("aborted IMG_0001.JPG")) {
                opened_play_seen = 1;
                CHECK_EQ(find(out_path(1)), -1);             /* nothing developed, no .PRT, every handle closed */
                CHECK(no_leftovers());
                int open = 0; for (int h = 0; h < 8; h++) open += hd[h].f != 0;
                CHECK_EQ(open, 0);
                CHECK_EQ(q->p[0].attempts, 0);                 /* the attempt was given back in RAM */
            }
        }
        if (at == 0) total_reads = read_calls;
        int i = find(out_path(1));
        CHECK(settled() && i >= 0 && fs[i].n == refout.n && !memcmp(fs[i].d, refout.b, refout.n));
        CHECK(no_leftovers() && atomic_violations == 0);
        if (at > 0 && at <= total_reads - 2) {
            aborted++;
            CHECK(logged("aborted IMG_0001.JPG (Canon playback or menu)"));
            CHECK(logged("develop IMG_0001.JPG (attempt 1)"));
            CHECK(!logged("(attempt 2)"));                       /* the retry is still the first counted attempt */
            CHECK(!logged("failed") && !logged("skipped IMG"));
            static struct dq cq; CHECK_EQ(queue_on_card(&cq), 0); CHECK(cq.done == 1 && cq.n == 0 && cq.ns == 0);
        }
    }
    CHECK(aborted >= 6);
    printf("    (%d abort points over %d reads)\n", aborted, total_reads);
}

static int review_sleeps;
static void review_hook(int ms) { (void)ms; if (g_mode == 0x10 && ++review_sleeps > 8) g_mode = 0; }

static void a_review_screen_pauses_but_never_aborts(void)
{
    world();
    put_file(src_path(1), bigimg, biglen);
    static struct dq x; dq_init(&x); dq_first_enable(&x, "100CANON", 0); put_queue(&x);
    reference(bigimg, biglen, 1);
    sleep_hook = review_hook;                               /* gui_mode 0x10 from the 6th read on, gone after 8 sleeps */
    read_script_at = 6; read_script_kind = 3;
    review_sleeps = 0;
    tf_dark_boot();
    run_until(settled, 3000);
    int i = find(out_path(1));
    CHECK(settled() && i >= 0 && fs[i].n == refout.n && !memcmp(fs[i].d, refout.b, refout.n));
    CHECK(!logged("aborted") && logged("gate pause (Canon screen)"));
}

/* ---- failures of single photos ---- */
static void a_photo_deleted_before_its_turn_is_skipped_as_gone(void)
{
    world();
    for (int n = 1; n <= 3; n++) add_photo(n);
    static struct dq x; dq_init(&x); dq_first_enable(&x, "100CANON", 0); put_queue(&x);
    tf_dark_boot();
    for (int i = 0; i < 400 && !(q->n == 3); i++) { if (tf_dark_step()) plat_sleep(20); else plat_sleep(250); if (q->n == 3 && !dirty) break; }
    CHECK_EQ(q->n, 3);
    del(find(src_path(2)));                                  /* deleted from PLAY before the worker got to it */
    run_until(settled, 3000);
    int want[] = { 1, 3 };
    CHECK(outputs_ok(want, 2) && find(out_path(2)) == -1);
    static struct dq cq; CHECK_EQ(queue_on_card(&cq), 0);
    CHECK(cq.done == 2 && cq.n == 0 && cq.ns == 1 && cq.s[0].reason == DQ_R_GONE && cq.s[0].num == 2);
    CHECK(!logged("failed, will retry"));
}

static void a_damaged_source_is_tried_twice_then_skipped_as_damaged(void)
{
    world();
    add_photo(1);
    put_file(src_path(2), img[2], imglen[2] / 2);            /* cut short */
    add_photo(3);
    static struct dq x; dq_init(&x); dq_first_enable(&x, "100CANON", 0); put_queue(&x);
    tf_dark_boot();
    run_until(settled, 4000);
    int want[] = { 1, 3 };
    CHECK(outputs_ok(want, 2) && find(out_path(2)) == -1 && no_leftovers());
    static struct dq cq; CHECK_EQ(queue_on_card(&cq), 0);
    CHECK(cq.done == 2 && cq.n == 0 && cq.ns == 1 && cq.s[0].reason == DQ_R_DAMAGED && cq.s[0].attempts == 2);
    CHECK(logged("failed, will retry IMG_0002.JPG") && logged("skipped IMG_0002.JPG"));
    CHECK(files_named("B:/DCIM/100CANON/") == 3);
}

static void a_full_card_for_one_photo_is_retried_then_skipped_as_failed(void)
{
    world();
    add_photo(1); add_photo(2); add_photo(3);
    static struct dq x; dq_init(&x); dq_first_enable(&x, "100CANON", 0); put_queue(&x);
    write_limit_on = 1; write_limit_for = 2;                 /* IMG_0002's output cannot be written */
    tf_dark_boot();
    run_until(settled, 6000);
    int want[] = { 1, 3 };
    CHECK(outputs_ok(want, 2) && find(out_path(2)) == -1 && find("B:/T3IFILM/DEV/100CANON/T3I_0002.PRT") == -1);
    static struct dq cq; CHECK_EQ(queue_on_card(&cq), 0);
    CHECK(cq.done == 2 && cq.ns == 1 && cq.s[0].reason == DQ_R_FAILED && cq.s[0].attempts == DQ_TRIES);
    CHECK_EQ(logged_count("develop IMG_0002.JPG (attempt"), DQ_TRIES);
    CHECK(sources_intact());
}

static void a_refused_rename_leaves_a_part_file_for_the_boot_sweep(void)
{
    world();
    add_photo(1);
    static struct dq x; dq_init(&x); dq_first_enable(&x, "100CANON", 0); put_queue(&x);
    rename_fail_n = 1;                                       /* the first rename of the result fails, the retry works */
    tf_dark_boot();
    run_until(settled, 3000);
    int want[] = { 1 };
    CHECK(outputs_ok(want, 1) && find("B:/T3IFILM/DEV/100CANON/T3I_0001.PRT") == -1 && logged("failed, will retry IMG_0001.JPG"));
    rename_fail_n = 100;
    add_photo(2);
    static struct dq y; dq_init(&y); dq_first_enable(&y, "100CANON", 1); put_queue(&y);
    power_loss();
    tf_dark_boot();
    run_until(settled, 6000);
    int stale = find("B:/T3IFILM/DEV/100CANON/T3I_0002.PRT") >= 0;
    CHECK(stale);                                            /* the last failed try left its result as .PRT ... */
    rename_fail_n = 0;
    power_loss();
    tf_dark_boot();
    CHECK_EQ(find("B:/T3IFILM/DEV/100CANON/T3I_0002.PRT"), -1);   /* ... and the next boot sweeps it */
    CHECK(logged("boot: swept 1 stale .PRT"));
}

static void a_stale_part_file_at_boot_is_swept_and_the_photo_still_develops(void)
{
    world();
    add_photo(1);
    put_file("B:/T3IFILM/DEV/100CANON/T3I_0001.PRT", (const uint8_t *)"junk", 4);
    put_file("B:/T3IFILM/DEV/T3I_0777.PRT", (const uint8_t *)"junk", 4);
    static struct dq x; dq_init(&x); dq_first_enable(&x, "100CANON", 0); put_queue(&x);
    tf_dark_boot();
    CHECK(logged("boot: swept 2 stale .PRT"));
    run_until(settled, 3000);
    int want[] = { 1 };
    CHECK(outputs_ok(want, 1) && no_leftovers());
}

/* ---- the queue file at boot ---- */
static void a_damaged_queue_is_kept_as_bad_and_first_enable_starts_over(void)
{
    world();
    add_photo(1); add_photo(2); add_photo(3);
    put_file("B:/T3IFILM/QUEUE.DAT", (const uint8_t *)"T3IQ 1\nMODE A\nEND 00000000\n", 27);     /* bad checksum */
    tf_dark_boot();
    CHECK(logged("QUEUE.DAT damaged, kept as QUEUE.BAD"));
    CHECK(find("B:/T3IFILM/QUEUE.BAD") >= 0 && find("B:/T3IFILM/QUEUE.DAT") < 0);
    run_until(settled, 3000);
    CHECK(logged("first enable: mark 100CANON 3, nothing queued"));
    static struct dq cq; CHECK_EQ(queue_on_card(&cq), 0);
    CHECK(cq.n == 0 && !strcmp(cq.mark_folder, "100CANON") && cq.mark_num == 3 && cq.done == 0);
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);              /* the old photos are not backfilled */
    CHECK(find("B:/T3IFILM/QUEUE.BAD") >= 0);
    /* a second bad file replaces the first BAD (one is kept) */
    put_file("B:/T3IFILM/QUEUE.DAT", (const uint8_t *)"garbage", 7);
    tf_dark_boot();
    CHECK(find("B:/T3IFILM/QUEUE.BAD") >= 0 && fs[find("B:/T3IFILM/QUEUE.BAD")].n == 7);
}

static void a_queue_tmp_without_a_queue_is_recovered(void)
{
    world();
    add_photo(1); add_photo(2);
    static struct dq x; dq_init(&x); dq_first_enable(&x, "100CANON", 0);
    dq_enqueue(&x, "100CANON", 'I', 1, (unsigned)imglen[1], &(struct dq_look)DQ_LOOK_M4);
    dq_enqueue(&x, "100CANON", 'I', 2, (unsigned)imglen[2], &(struct dq_look)DQ_LOOK_M4);
    x.mark_num = 2;
    int n = dq_encode(&x, qfile, sizeof qfile);
    put_file("B:/T3IFILM/QUEUE.TMP", (const uint8_t *)qfile, (unsigned)n);   /* cut after the old one was removed */
    tf_dark_boot();
    CHECK(find("B:/T3IFILM/QUEUE.DAT") >= 0 && find("B:/T3IFILM/QUEUE.TMP") < 0 && q->n == 2);
    run_until(settled, 3000);
    int want[] = { 1, 2 };
    CHECK(outputs_ok(want, 2));
    /* a half-written TMP next to a good queue is dropped */
    world();
    add_photo(1);
    put_initial_queue();
    put_file("B:/T3IFILM/QUEUE.TMP", (const uint8_t *)"T3IQ 1\nMODE A\nMA", 17);
    tf_dark_boot();
    CHECK(find("B:/T3IFILM/QUEUE.TMP") < 0 && find("B:/T3IFILM/QUEUE.DAT") >= 0 && !logged("damaged"));
}

/* ---- the trigger and the scan ---- */
static void a_scan_runs_after_a_capture_not_before_and_once_per_burst(void)
{
    world();
    add_photo(1);
    put_initial_queue();
    tf_dark_boot();
    run_until(settled, 3000);
    int base = dcim_listings;
    CHECK(base >= 1 && q->n == 0);                            /* the boot scan (one folder) */
    for (int i = 0; i < 200; i++) plat_sleep(250);           /* idle for 50 s: nothing is scanned, nothing touches the card */
    int calls0 = card_calls;
    for (int i = 0; i < 100; i++) { if (tf_dark_step()) plat_sleep(20); else plat_sleep(250); }
    CHECK_EQ(dcim_listings, base);
    CHECK_EQ(card_calls, calls0);                             /* an idle worker does no card I/O at all */
    /* a burst of three captures 1 s apart: job state wiggles, three files appear */
    unsigned t = fake_us / 1000 + 500;
    capture(t, 2); capture(t + 1000, 3); capture(t + 2000, 4);
    run_until(settled, 3000);
    CHECK_EQ(dcim_listings, base + 1);                        /* one scan for the whole burst (it settled 2 s after the last) */
    int want[] = { 1, 2, 3, 4 };
    for (int n = 2; n <= 4; n++) CHECK(find(out_path(n)) >= 0);
    (void)want;
    CHECK(logged("scan: queued 3"));
    /* a seq change while the job is still busy delays the scan until it has been 0 for 2 s */
    int s0 = dcim_listings;
    setp(PLAT_PROP_JOB_STATE, 0x0B);
    add_photo(5);
    for (int i = 0; i < 40; i++) { tf_dark_step(); plat_sleep(250); }       /* 10 s with job != 0 */
    CHECK_EQ(dcim_listings, s0);
    setp(PLAT_PROP_JOB_STATE, 0);
    run_until(settled, 3000);
    CHECK_EQ(dcim_listings, s0 + 1);
    CHECK(find(out_path(5)) >= 0);
}

static void the_scan_stops_early_when_canon_gets_busy(void)
{
    world();
    for (int i = 0; i < 40; i++) {
        char p[64]; snprintf(p, 64, "B:/DCIM/100CANON/IMG_%04d.JPG", 100 + i);
        put_file(p, img[1], imglen[1]);
    }
    put_initial_queue();
    tf_dark_boot();
    for (int i = 0; i < 4; i++) plat_sleep(250);             /* boot wait is 5 s: step into the scan itself */
    unsigned n0 = 0;
    (void)n0;
    sleep_hook = 0;
    g_half = 0;
    int stopped = 0;
    for (int i = 0; i < 60 && !stopped; i++) {
        /* press the half shutter the moment the scan starts reading the folder */
        if (scan_due && clk_ms >= boot_until + 2000) { g_half = 1; }
        tf_dark_step(); plat_sleep(250);
        stopped = logged("scan interrupted");
    }
    CHECK(stopped || g_half == 0);
    g_half = 0;
    run_until(settled, 4000);
    CHECK(q->n == 0 && !scan_due);
    CHECK(files_named("B:/T3IFILM/DEV/100CANON/") == 40);
}

/* ---- Manual mode, "Develop now" ---- */
static void manual_mode_queues_but_develops_only_when_forced(void)
{
    world();
    add_photo(1); add_photo(2);
    static struct dq x; dq_init(&x); dq_first_enable(&x, "100CANON", 0); dq_set_mode(&x, 'M'); put_queue(&x);
    tf_dark_boot();
    for (int i = 0; i < 80; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK_EQ(q->n, 2);                                         /* scanned and queued */
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);
    struct tf_dark_status s; tf_dark_status_get(&s);
    CHECK_EQ(s.code, TF_DS_MANUAL); CHECK_EQ(s.waiting, 2);
    tf_dark_force(1);
    CHECK(tf_dark_forced());
    run_until(settled, 3000);
    int want[] = { 1, 2 };
    CHECK(outputs_ok(want, 2));
    CHECK(!tf_dark_forced());                                  /* clears when the queue is empty */
    tf_dark_status_get(&s);
    CHECK_EQ(s.code, TF_DS_IDLE); CHECK_EQ(s.waiting, 0);
}

static void stop_shows_at_once_finishes_the_photo_and_logs_every_action(void)
{
    world();
    add_photo(1); add_photo(2); add_photo(3);
    static struct dq x; dq_init(&x); dq_first_enable(&x, "100CANON", 0); dq_set_mode(&x, 'M'); put_queue(&x);
    tf_dark_boot();
    for (int i = 0; i < 80; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK_EQ(q->n, 3);
    struct tf_dark_status s;
    tf_dark_menu_develop();                                    /* Develop now: the row follows before the worker runs */
    tf_dark_status_get(&s);
    CHECK(s.forced && !s.stopping);
    stop_seen = stop_text_ok = 0;
    read_calls = 0; read_script_at = 4; read_script_kind = 4;  /* Stop (twice) at the 4th read, inside the first photo */
    for (int i = 0; i < 400; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK(stop_seen && stop_text_ok);
    CHECK_EQ(q->n, 2);                                         /* the photo in progress finished, nothing after it */
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 1);
    tf_dark_status_get(&s);
    CHECK(!s.stopping && !s.forced && s.code == TF_DS_MANUAL);
    CHECK(logged("menu: develop now, 3 waiting") && logged("menu: stop requested, finishing IMG_0001.JPG"));
    CHECK(logged("menu: SET ignored: already stopping") && logged("menu: stop completed, 2 waiting"));
    /* the mode row shows the press at once, the worker saves it between photos */
    tf_dark_mode_toggle();
    tf_dark_status_get(&s);
    CHECK_EQ(s.mode, 'A');
    tf_dark_mode_toggle();
    tf_dark_status_get(&s);
    CHECK_EQ(s.mode, 'M');
    tf_dark_step();
    CHECK(logged("menu: mode -> Auto") && logged("menu: mode -> Manual"));
}

static void stop_in_auto_finishes_the_photo_then_holds_until_develop_now(void)
{
    world();
    add_photo(1); add_photo(2); add_photo(3); put_initial_queue();
    tf_dark_boot();
    stop_seen = stop_text_ok = 0;
    read_calls = 0; read_script_at = 4; read_script_kind = 4;  /* mode stays Auto: Stop (twice) inside the first photo */
    for (int i = 0; i < 400; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK(stop_seen && stop_text_ok);
    CHECK_EQ(q->mode, 'A');
    CHECK_EQ(q->n, 2);                                         /* one photo finished, then nothing, though Auto */
    struct tf_dark_status s; tf_dark_status_get(&s);
    CHECK(s.held && !s.stopping);
    char l[96]; tf_dark_status_line(&s, l, sizeof l); CHECK(!strcmp(l, "Darkroom: stopped, 2 waiting"));
    tf_dark_row_develop(&s, l, sizeof l); CHECK(!strcmp(l, "  Develop now (2 waiting)"));
    CHECK(logged("menu: stop completed, 2 waiting, held"));
    tf_dark_menu_develop();                                    /* Develop now releases the hold */
    for (int i = 0; i < 400; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK_EQ(q->n, 0);
    tf_dark_status_get(&s);
    CHECK(!s.held && !s.forced);
}

static void a_stop_in_auto_only_drops_the_override_and_nothing_running_is_logged(void)
{
    world();
    add_photo(1); put_initial_queue();
    tf_dark_boot();
    tf_dark_menu_develop();                                    /* nothing waiting yet (queue empty before the scan) */
    tf_dark_step();
    CHECK(logged("menu: develop now ignored: nothing waiting"));
    tf_dark_force(1);
    tf_dark_menu_develop();
    struct tf_dark_status s; tf_dark_status_get(&s);
    CHECK(!s.forced && !s.stopping);                           /* idle: nothing to wait for */
    tf_dark_step();
    CHECK(logged("menu: stop requested, nothing running"));
}

static void forced_runs_inside_the_quiet_window_but_not_in_live_view(void)
{
    world();
    add_photo(1);
    put_initial_queue();
    tf_dark_boot();
    for (int i = 0; i < 30; i++) { tf_dark_input(); tf_dark_step(); plat_sleep(250); }   /* a key every 250 ms: never quiet */
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);
    tf_dark_force(1);
    setp(PLAT_PROP_LV_ACTION, 0);                              /* live view on */
    for (int i = 0; i < 30; i++) { tf_dark_input(); tf_dark_step(); plat_sleep(250); }
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);
    setp(PLAT_PROP_LV_ACTION, 1);
    for (int i = 0; i < 200 && !settled(); i++) { tf_dark_input(); tf_dark_step(); plat_sleep(250); }
    CHECK(find(out_path(1)) >= 0);                             /* forced: the keys no longer hold it */
}

/* ---- the guards ---- */
static void the_card_guard_holds_the_queue_and_never_the_other_way(void)
{
    world();
    add_photo(1);
    put_initial_queue();
    setp(PLAT_PROP_FREE_SPACE, 16384);                         /* exactly 512 MB free: not enough for the floor plus 1.6 x the source */
    tf_dark_boot();
    for (int i = 0; i < 120; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);
    CHECK_EQ(q->n, 1);
    CHECK_EQ(q->p[0].attempts, 0);                             /* never started: no attempt counted */
    struct tf_dark_status s; tf_dark_status_get(&s);
    CHECK_EQ(s.code, TF_DS_PAUSED_CARD); CHECK(!strcmp(s.why, "card under 512 MB free"));
    CHECK(logged("guard: card under 512 MB free"));
    CHECK_EQ(logged_count("guard: card"), 1);                  /* logged once, not at every poll */
    setp(PLAT_PROP_FREE_SPACE, 880532);                        /* the user deletes photos: free space is delivered again */
    run_until(settled, 3000);
    CHECK(find(out_path(1)) >= 0);
    /* the limit is exact: floor + ceil(1.6 x source) */
    world();
    add_photo(1); put_initial_queue();
    unsigned need_kb = 512u * 1024u + ((imglen[1] + 1023u) / 1024u * 16u + 9u) / 10u;
    setp(PLAT_PROP_FREE_SPACE, (int)((need_kb - 1) / 32));        /* just under, in 32 KB clusters */
    tf_dark_boot();
    for (int i = 0; i < 60; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);
    setp(PLAT_PROP_FREE_SPACE, (int)(need_kb / 32 + 1));
    run_until(settled, 3000);
    CHECK(find(out_path(1)) >= 0);
}

static void an_unknown_card_size_closes_the_guard(void)
{
    world();
    add_photo(1); put_initial_queue();
    unsetp(PLAT_PROP_FREE_SPACE);
    tf_dark_boot();
    for (int i = 0; i < 80; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);
    struct tf_dark_status s; tf_dark_status_get(&s);
    CHECK_EQ(s.code, TF_DS_PAUSED_CARD); CHECK(!strcmp(s.why, "card space unknown"));
    unsetp(PLAT_PROP_CLUSTER_SIZE); setp(PLAT_PROP_FREE_SPACE, 880532);        /* free known, cluster size not: still closed */
    for (int i = 0; i < 20; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);
    setp(PLAT_PROP_CLUSTER_SIZE, 32768);
    run_until(settled, 3000);
    CHECK(find(out_path(1)) >= 0);
}

static void our_own_writes_count_until_canon_reports_free_space_again(void)
{
    world();
    for (int n = 1; n <= 3; n++) add_photo(n);
    static struct dq x; dq_init(&x); dq_first_enable(&x, "100CANON", 0); put_queue(&x);
    /* room for exactly the floor plus the first photo: our own output must close the guard for the second */
    unsigned need1 = 512u * 1024u + ((imglen[1] + 1023u) / 1024u * 16u + 9u) / 10u;
    setp(PLAT_PROP_FREE_SPACE, (int)(need1 / 32 + 1));
    tf_dark_boot();
    for (int i = 0; i < 300; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK(find(out_path(1)) >= 0 && find(out_path(2)) < 0);   /* the first fitted, our write used the room up */
    CHECK(own_kb > 0);
    struct tf_dark_status s; tf_dark_status_get(&s);
    CHECK_EQ(s.code, TF_DS_PAUSED_CARD);
    setp(PLAT_PROP_FREE_SPACE, (int)(need1 / 32 + 1));        /* Canon re-delivers a figure that ignores our writes */
    for (int i = 0; i < 40; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK(find(out_path(2)) < 0 && own_total_kb > 0);         /* still held back: the total is never reset */
    setp(PLAT_PROP_FREE_SPACE, 880000);                       /* plenty of room */
    run_until(settled, 3000);
    CHECK(find(out_path(2)) >= 0 && find(out_path(3)) >= 0);
    CHECK(logged("own writes since the last free-space delivery"));
    CHECK(logged("Canon's figure rose by"));                  /* free space jumped up: the delta is in the line */
}

static void the_battery_guard_pauses_at_low_runs_at_full_and_is_open_when_unknown(void)
{
    world();
    add_photo(1); put_initial_queue();
    setp(PLAT_PROP_BATTERY_POWER, 1);
    tf_dark_boot();
    for (int i = 0; i < 80; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);
    struct tf_dark_status s; tf_dark_status_get(&s);
    CHECK_EQ(s.code, TF_DS_PAUSED_BATT); CHECK(!strcmp(s.why, "battery low"));
    setp(PLAT_PROP_BATTERY_POWER, 0);
    for (int i = 0; i < 20; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);
    setp(PLAT_PROP_BATTERY_POWER, 2);
    run_until(settled, 3000);
    CHECK(find(out_path(1)) >= 0);
    /* never delivered: open, logged once */
    world();
    add_photo(1); put_initial_queue();
    unsetp(PLAT_PROP_BATTERY_POWER);
    tf_dark_boot();
    run_until(settled, 3000);
    CHECK(find(out_path(1)) >= 0);
    CHECK_EQ(logged_count("battery unknown: guard open"), 1);
}

/* ---- the gate signals ---- */
static void movie_live_view_and_half_press_hold_the_worker(void)
{
    struct { unsigned id; int v; } hold[] = {
        { PLAT_PROP_MVR_REC_START, 2 }, { PLAT_PROP_SHOOTING_MODE, 20 }, { PLAT_PROP_LV_ACTION, 0 }, { PLAT_PROP_JOB_STATE, 0x0B },
    };
    for (unsigned h = 0; h < sizeof hold / sizeof hold[0]; h++) {
        world();
        add_photo(1); put_initial_queue();
        int old = fp(hold[h].id)->val;
        setp(hold[h].id, hold[h].v);
        tf_dark_boot();
        for (int i = 0; i < 120; i++) { tf_dark_step(); plat_sleep(250); }
        CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);
        setp(hold[h].id, old);
        run_until(settled, 3000);
        CHECK(find(out_path(1)) >= 0);
    }
    world();
    add_photo(1); put_initial_queue();
    g_half = 1;
    tf_dark_boot();
    for (int i = 0; i < 120; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);
    g_half = 0;
    run_until(settled, 3000);
    CHECK(find(out_path(1)) >= 0);
    /* a state that is never delivered holds the worker as well */
    world();
    add_photo(1); put_initial_queue();
    unsetp(PLAT_PROP_JOB_STATE);
    tf_dark_boot();
    for (int i = 0; i < 120; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);
}

static void every_guard_property_delivery_is_logged_with_its_value(void)
{
    world();
    put_initial_queue();
    tf_dark_boot();
    run_until(settled, 3000);
    CHECK(logged("prop FREE_SPACE n=1 w0=880532") && logged("prop CLUSTER_SIZE n=1 w0=32768") && logged("prop BATTERY_POWER n=1 w0=2"));
    CHECK(logged("prop LV_ACTION n=1 w0=1") && logged("prop MVR_REC_START n=1 w0=0") && logged("prop AUTO_POWEROFF n=1 w0=240"));
    setp(PLAT_PROP_FREE_SPACE, 880283); setp(PLAT_PROP_FREE_SPACE, 880330); setp(PLAT_PROP_BATTERY_POWER, 1);   /* two deliveries between two polls */
    setp(PLAT_PROP_LV_ACTION, 0);
    for (int i = 0; i < 20; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK(logged("prop FREE_SPACE n=3 (+2) w0=880330") && logged("prop BATTERY_POWER n=2 w0=1") && logged("prop LV_ACTION n=2 w0=0"));
    CHECK(lq_tail == lq_head);                                 /* drained, not stuck in the ring */
}

static void log_lines_wait_in_the_ring_until_canon_is_idle(void)
{
    world();
    put_initial_queue();
    tf_dark_boot();
    run_until(settled, 3000);
    int n0 = nlog;
    g_half = 1;
    setp(PLAT_PROP_BATTERY_POWER, 1); setp(PLAT_PROP_FREE_SPACE, 880000);
    for (int i = 0; i < 20; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK_EQ(nlog, n0);                                        /* nothing written while Canon is busy */
    CHECK(lq_head > lq_tail);
    g_half = 0;
    for (int i = 0; i < 20; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK(nlog > n0 && lq_head == lq_tail);
}

static void no_memory_means_the_darkroom_is_off_and_says_so(void)
{
    world();
    add_photo(1); put_initial_queue();
    void *sq = q, *ss = sc, *sb = qbuf;
    q = 0; sc = 0; qbuf = 0;
    nallocs = 64;                                              /* the fake heap is exhausted */
    CHECK_EQ(tf_dark_boot(), -1);
    struct tf_dark_status s; tf_dark_status_get(&s);
    CHECK_EQ(s.code, TF_DS_OFF_MEM);
    for (int i = 0; i < 80; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK(logged("darkroom off: no memory"));
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);
    nallocs = 0;
    q = sq; sc = ss; qbuf = sb;
}

static void the_status_snapshot_follows_the_work(void)
{
    world();
    put_file(src_path(1), bigimg, biglen);
    static struct dq x; dq_init(&x); dq_first_enable(&x, "100CANON", 0); put_queue(&x);
    tf_dark_boot();
    struct tf_dark_status s; tf_dark_status_get(&s);
    CHECK_EQ(s.code, TF_DS_START);
    int saw_dev = 0, saw_wait = 0;
    for (int i = 0; i < 3000 && !settled(); i++) {
        if (tf_dark_step()) plat_sleep(20); else plat_sleep(250);
        tf_dark_status_get(&s);
        saw_wait |= s.code == TF_DS_WAITING && s.waiting == 1;
        saw_dev |= s.code == TF_DS_DEVELOP && !strcmp(s.name, "IMG_0001.JPG");
    }
    CHECK(saw_wait && saw_dev);
    tf_dark_status_get(&s);
    CHECK_EQ(s.code, TF_DS_IDLE); CHECK_EQ(s.waiting, 0);
}

static void first_button_and_mode_row_show_in_the_status(void)
{
    world();
    add_photo(1); put_initial_queue();
    setp(PLAT_PROP_GUI_STATE, 1);                              /* Canon's idle-until-first-button state */
    tf_dark_boot();
    struct tf_dark_status s;
    for (int i = 0; i < 40; i++) { tf_dark_step(); plat_sleep(250); }
    tf_dark_status_get(&s);
    CHECK_EQ(s.code, TF_DS_FIRST);
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);
    tf_dark_input(); setp(PLAT_PROP_GUI_STATE, 0);             /* the first button */
    tf_dark_step();
    tf_dark_status_get(&s);
    CHECK(s.code != TF_DS_FIRST);
    CHECK_EQ(s.mode, 'A');
    tf_dark_mode_toggle();                                     /* the menu's row: the worker rewrites the queue */
    tf_dark_step();
    tf_dark_status_get(&s);
    CHECK_EQ(s.mode, 'M');
    for (int i = 0; i < 40; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);               /* manual: queued, not developed */
    static struct dq cq; CHECK_EQ(queue_on_card(&cq), 0); CHECK_EQ(cq.mode, 'M');
    tf_dark_mode_toggle(); tf_dark_step();
    tf_dark_status_get(&s);
    CHECK_EQ(s.mode, 'A');
}

static void the_develop_test_row_and_the_worker_never_run_together(void)
{
    world();
    add_photo(1); put_initial_queue();
    dev_flag = 1;                                              /* the Trash menu's test row is developing */
    tf_dark_boot();
    for (int i = 0; i < 80; i++) { tf_dark_step(); plat_sleep(250); }
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);
    CHECK_EQ(q->n, 1);
    dev_flag = 0;
    run_until(settled, 3000);
    CHECK(find(out_path(1)) >= 0);
    static struct dq cq; CHECK_EQ(queue_on_card(&cq), 0); CHECK(cq.done == 1 && cq.ns == 0);
}

int main(void)
{
    make_photos();
    RUN(the_whole_run_finishes_with_byte_identical_files);
    RUN(a_power_cut_at_every_card_operation_loses_nothing);
    RUN(a_cut_mid_develop_is_swept_and_redone);
    RUN(a_pause_at_any_read_gives_the_same_bytes);
    RUN(play_mid_develop_aborts_leaves_nothing_and_does_not_cost_an_attempt);
    RUN(a_review_screen_pauses_but_never_aborts);
    RUN(a_photo_deleted_before_its_turn_is_skipped_as_gone);
    RUN(a_damaged_source_is_tried_twice_then_skipped_as_damaged);
    RUN(a_full_card_for_one_photo_is_retried_then_skipped_as_failed);
    RUN(a_refused_rename_leaves_a_part_file_for_the_boot_sweep);
    RUN(a_stale_part_file_at_boot_is_swept_and_the_photo_still_develops);
    RUN(a_damaged_queue_is_kept_as_bad_and_first_enable_starts_over);
    RUN(a_queue_tmp_without_a_queue_is_recovered);
    RUN(a_scan_runs_after_a_capture_not_before_and_once_per_burst);
    RUN(the_scan_stops_early_when_canon_gets_busy);
    RUN(manual_mode_queues_but_develops_only_when_forced);
    RUN(stop_shows_at_once_finishes_the_photo_and_logs_every_action);
    RUN(stop_in_auto_finishes_the_photo_then_holds_until_develop_now);
    RUN(a_stop_in_auto_only_drops_the_override_and_nothing_running_is_logged);
    RUN(forced_runs_inside_the_quiet_window_but_not_in_live_view);
    RUN(the_card_guard_holds_the_queue_and_never_the_other_way);
    RUN(an_unknown_card_size_closes_the_guard);
    RUN(our_own_writes_count_until_canon_reports_free_space_again);
    RUN(the_battery_guard_pauses_at_low_runs_at_full_and_is_open_when_unknown);
    RUN(movie_live_view_and_half_press_hold_the_worker);
    RUN(every_guard_property_delivery_is_logged_with_its_value);
    RUN(log_lines_wait_in_the_ring_until_canon_is_idle);
    RUN(no_memory_means_the_darkroom_is_off_and_says_so);
    RUN(the_status_snapshot_follows_the_work);
    RUN(first_button_and_mode_row_show_in_the_status);
    RUN(the_develop_test_row_and_the_worker_never_run_together);
    for (int i = 0; i < nallocs; i++) free(allocs[i]);
    for (int i = 0; i < NF; i++) if (fs[i].used) del(i);
    for (int n = 1; n < NPH; n++) free(expect[n]);
    return TEST_RESULT;
}
