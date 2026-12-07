/* The develop hook (src/app/develop.c) on a fake card: it writes a new T3I_nnnn.JPG through .PRT, never touches the
 * original, and leaves the card as it found it on every failure path (busy, SAFE, no source, non-baseline,
 * out of memory, card full). The codec itself is tested in test_jpegc.c. */
#pragma GCC diagnostic ignored "-Wunused-function"
#include <stdlib.h>
#include <string.h>
#include "t3i_test.h"
#include "../../src/app/main.h"
#include "../../src/app/fmt.c"
#include "../../src/app/dq.c"
#include "../../src/codec/jpegc.c"
#include "../../src/codec/jc_mem.h"
#include "../../src/codec/grain.c"
#include "../../src/codec/halation.c"
#include "synth_jpeg.h"

/* ---- fake plat: a tiny card ---- */
#define NF 24
static struct { char path[64]; uint8_t *d; unsigned n; int used; } fs[NF];
static struct { int f, pos, w, nth; } hd[8];
static int src_opens, mkdirs, sleeps;
int plat_mkdir(const char *p) { (void)p; mkdirs++; return 0; }
static char logbuf[40][200]; static int nlog;
static int busy_rc, safe, alloc_ok, write_limit, rename_fail, read_fail_at, flush_fail, corrupt_once;
static unsigned fake_us;

static int find(const char *p) { for (int i = 0; i < NF; i++) if (fs[i].used && !strcmp(fs[i].path, p)) return i; return -1; }
static void put_file(const char *p, const uint8_t *d, unsigned n)
{
    int i = find(p); if (i < 0) { for (i = 0; fs[i].used; i++); }
    fs[i].used = 1; snprintf(fs[i].path, 64, "%s", p); free(fs[i].d); fs[i].d = malloc(n + 1); memcpy(fs[i].d, d, n); fs[i].n = n;
}
static void del(int i) { free(fs[i].d); memset(&fs[i], 0, sizeof fs[i]); }

void plat_sleep(int ms) { fake_us += (unsigned)ms * 1000; sleeps++; }
unsigned plat_us(void) { fake_us += 1000; return fake_us & 0xFFFFF; }
int plat_prop_busy(void) { return busy_rc; }
int plat_test_and_set(volatile int *f) { int o = *f; *f = 1; return o; }
int plat_file_exists(const char *p) { if (!strcmp(p, "B:/T3IFILM/SAFE")) return safe; return find(p) >= 0; }
int plat_log_append(const char *p, const char *l) { (void)p; if (nlog < 40) snprintf(logbuf[nlog], 200, "%s", l); nlog++; return 0; }
static void *allocs[16]; static int nallocs;      /* plat_alloc never frees; the test does at the end */
void *plat_alloc(unsigned n) { if (!alloc_ok || nallocs >= 16) return NULL; return allocs[nallocs++] = calloc(1, n); }
int plat_subdir_list(const char *dir, int (*cb)(const char *, void *), void *arg)
{
    char seen[16][16]; int ns = 0, n = 0; size_t l = strlen(dir);
    for (int k = 0; k < NF; k++) {
        if (!fs[k].used || strncmp(fs[k].path, dir, l) || fs[k].path[l] != '/') continue;
        const char *r = fs[k].path + l + 1, *e = strchr(r, '/');
        if (!e) continue;                                   /* a file directly in dir, not a sub-directory */
        char nm[16]; snprintf(nm, 16, "%.*s", (int)(e - r), r);
        int dup = 0; for (int i = 0; i < ns; i++) if (!strcmp(seen[i], nm)) dup = 1;
        if (dup || ns >= 16) continue;
        strcpy(seen[ns++], nm); n++;
        if (cb(nm, arg)) return n;
    }
    return n;
}
int plat_dir_list(const char *dir, int (*cb)(const char *, void *), void *arg)
{
    int n = 0; size_t l = strlen(dir);
    for (int k = 0; k < NF; k++)
        if (fs[k].used && !strncmp(fs[k].path, dir, l) && fs[k].path[l] == '/' && !strchr(fs[k].path + l + 1, '/')) { n++; if (cb(fs[k].path + l + 1, arg)) break; }
    return n;
}
void *plat_fopen_r(const char *p) { int i = find(p); if (i < 0) return NULL; for (int h = 0; h < 8; h++) if (!hd[h].f) { hd[h].f = i + 1; hd[h].pos = 0; hd[h].w = 0; hd[h].nth = strstr(p, "IMG_0007") ? ++src_opens : 0; return &hd[h]; } return NULL; }
void *plat_fopen_w(const char *p)
{
    if (find(p) >= 0) return NULL;                         /* Canon's create does not check; our code must remove first */
    put_file(p, (const uint8_t *)"", 0);
    return plat_fopen_r(p);
}
int plat_fread(void *h, void *b, unsigned n) { __typeof__(hd[0]) *x = h; if (read_fail_at >= 0 && (int)x->pos >= read_fail_at) return -1; unsigned a = fs[x->f - 1].n - x->pos; if (a > n) a = n; memcpy(b, fs[x->f - 1].d + x->pos, a);
    if (corrupt_once && x->nth == 3 && x->pos + a == fs[x->f - 1].n && a > 8) { ((uint8_t *)b)[a - 4] = 0; ((uint8_t *)b)[a - 3] = 0x12; corrupt_once = 0; }   /* pass 2 reads bad bytes at the end, once */
    x->pos += a; return (int)a; }
int plat_fwrite(void *h, const void *b, unsigned n)
{
    __typeof__(hd[0]) *x = h; int i = x->f - 1;
    if (write_limit >= 0 && (int)fs[i].n + (int)n > write_limit) { int a = write_limit - (int)fs[i].n; if (a < 0) a = 0; fs[i].d = realloc(fs[i].d, fs[i].n + a + 1); memcpy(fs[i].d + fs[i].n, b, a); fs[i].n += a; return a; }
    fs[i].d = realloc(fs[i].d, fs[i].n + n + 1); memcpy(fs[i].d + fs[i].n, b, n); fs[i].n += n; return (int)n;
}
int plat_fflush(void *h) { (void)h; return flush_fail ? -1 : 0; }   /* the real card buffers writes: the last one can fail here */
void plat_io_boost(void) {}
unsigned plat_io_buf_size(void) { return 65536; }
void plat_fclose(void *h) { ((__typeof__(hd[0]) *)h)->f = 0; }
int plat_file_remove(const char *p) { int i = find(p); if (i >= 0) del(i); return 0; }
int plat_file_rename(const char *a, const char *b) { int i = find(a); if (rename_fail || i < 0 || find(b) >= 0) return -1; snprintf(fs[i].path, 64, "%s", b); return 0; }

#include "../../src/app/develop.c"

#define SRC "B:/DCIM/100CANON/IMG_0007.JPG"
#define OUT "B:/T3IFILM/DEV/100CANON/T3I_0007.JPG"
#define PRT "B:/T3IFILM/DEV/100CANON/T3I_0007.PRT"

static uint8_t srcimg[100000]; static unsigned srclen;

static uint8_t bigimg[200000]; static unsigned biglen;      /* 20x10 MCUs: a few gate checks in pass 2 */
static void make_image_wh(uint8_t *dst, unsigned *len, int w, int h)
{
    static mem_t m; jc_info info; header(&m, w, h, 0); jc_parse_mem(&info, m.b, m.n);
    jc_enc e; jc_enc_init(&e, &info, mem_sink, &m);
    for (int i = 0; i < info.mcus_x * info.mcus_y; i++) { int16_t t[10][64]; for (int k = 0; k < 4; k++) { rand_block(t[k]); t[k][0] = (int16_t)(k < 2 ? 600 + (int)(rnd() % 300) : (int)(rnd() % 100) - 50); } jc_enc_mcu(&e, t); }
    jc_enc_finish(&e); m.b[m.n++] = 0xFF; m.b[m.n++] = 0xD9;
    memcpy(dst, m.b, m.n); *len = (unsigned)m.n;
}
static void make_image(void) { make_image_wh(srcimg, &srclen, 160, 48); make_image_wh(bigimg, &biglen, 320, 80); }

static void reset(void)
{
    for (int i = 0; i < NF; i++) if (fs[i].used) del(i);
    memset(hd, 0, sizeof hd); nlog = 0; busy_rc = safe = rename_fail = flush_fail = corrupt_once = src_opens = mkdirs = 0; read_fail_at = -1; read_fail_at = -1; alloc_ok = 1; write_limit = -1;
    put_file("B:/DCIM/100CANON/IMG_0003.JPG", srcimg, srclen);
    put_file(SRC, srcimg, srclen);
}

static int files_named(const char *prefix) { int n = 0; for (int i = 0; i < NF; i++) if (fs[i].used && !strncmp(fs[i].path, prefix, strlen(prefix))) n++; return n; }
static int original_intact(void) { int i = find(SRC); return i >= 0 && fs[i].n == srclen && !memcmp(fs[i].d, srcimg, srclen); }
static int original_intact_of(const uint8_t *img, unsigned n) { int i = find(SRC); return i >= 0 && fs[i].n == n && !memcmp(fs[i].d, img, n); }
static int logged(const char *s) { for (int i = 0; i < nlog && i < 40; i++) if (strstr(logbuf[i], s)) return 1; return 0; }

static void develops_the_newest_jpeg_into_a_new_file(void)
{
    reset();
    CHECK_EQ(tf_dev_run(), TF_DEV_OK);
    int o = find(OUT);
    CHECK(o >= 0);
    CHECK_EQ(find(PRT), -1);                                  /* the .PRT became the final name */
    CHECK(original_intact());
    CHECK(files_named("B:/DCIM/100CANON/") == 2);             /* IMG_0003, IMG_0007: DCIM is left exactly as it was */
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 1); CHECK_EQ(mkdirs, 2);
    if (o >= 0) {
        CHECK(fs[o].d[fs[o].n - 2] == 0xFF && fs[o].d[fs[o].n - 1] == 0xD9);
        CHECK(fs[o].n != srclen || memcmp(fs[o].d, srcimg, srclen));          /* it did change the picture */
        jc_info a, b; CHECK_EQ(jc_parse_mem(&a, srcimg, srclen), 0); CHECK_EQ(jc_parse_mem(&b, fs[o].d, fs[o].n), 0);
        CHECK_EQ(a.scan_off, b.scan_off);
        CHECK(!memcmp(srcimg, fs[o].d, a.scan_off));                          /* header (EXIF etc.) byte-identical */
        static mem_t out; out.n = 0;
        CHECK_EQ(jc_process_mem(fs[o].d, fs[o].n, NULL, NULL, mem_sink, &out, NULL), 0);   /* result decodes and re-encodes cleanly */
    }
    CHECK(logged("pass 1") && logged("pass 2") && logged("working memory") && logged(" ok: total "));
    CHECK(!strncmp(tf_dev_status(), "Developed", 9));
    /* again: our own earlier T3I file is replaced, the original still untouched */
    CHECK_EQ(tf_dev_run(), TF_DEV_OK);
    CHECK(original_intact() && find(OUT) >= 0 && find(PRT) == -1);
}

static void a_stale_part_file_is_dropped(void)
{
    reset(); put_file(PRT, (const uint8_t *)"junk", 4);
    CHECK_EQ(tf_dev_run(), TF_DEV_OK);
    CHECK_EQ(find(PRT), -1); CHECK(find(OUT) >= 0);
}

static void refusals_write_nothing(void)
{
    reset(); busy_rc = -3;
    CHECK_EQ(tf_dev_run(), TF_DEV_BUSY); CHECK_EQ(files_named("B:/DCIM/100CANON/"), 2);
    reset(); safe = 1;
    CHECK_EQ(tf_dev_run(), TF_DEV_SAFE); CHECK_EQ(files_named("B:/DCIM/100CANON/"), 2);
    reset(); del(find(SRC)); del(find("B:/DCIM/100CANON/IMG_0003.JPG"));
    CHECK_EQ(tf_dev_run(), TF_DEV_NO_SOURCE);
    reset(); alloc_ok = 0; wk = NULL;                          /* no working memory */
    CHECK_EQ(tf_dev_run(), TF_DEV_NO_MEM); CHECK_EQ(files_named("B:/DCIM/100CANON/"), 2); CHECK(original_intact());
}

static void a_non_baseline_jpeg_is_left_alone(void)
{
    reset();
    uint8_t prog[100000]; memcpy(prog, srcimg, srclen);
    for (unsigned i = 2; i + 1 < srclen; i++) if (prog[i] == 0xFF && prog[i + 1] == 0xC0) { prog[i + 1] = 0xC2; break; }
    put_file(SRC, prog, srclen);
    CHECK_EQ(tf_dev_run(), TF_DEV_NOT_BASELINE);
    CHECK_EQ(files_named("B:/DCIM/100CANON/"), 2);             /* no output, no .PRT */
    CHECK(fs[find(SRC)].n == srclen && !memcmp(fs[find(SRC)].d, prog, srclen));
}

static void a_full_card_leaves_no_partial_file(void)
{
    reset(); write_limit = (int)srclen / 2;
    CHECK_EQ(tf_dev_run(), TF_DEV_WRITE);
    CHECK_EQ(find(PRT), -1); CHECK_EQ(find(OUT), -1); CHECK(original_intact());
    reset(); write_limit = 0;                                  /* cannot even write the first byte */
    CHECK_EQ(tf_dev_run(), TF_DEV_WRITE); CHECK_EQ(files_named("B:/DCIM/100CANON/T3I_"), 0); CHECK(original_intact());
    reset(); rename_fail = 1;
    CHECK_EQ(tf_dev_run(), TF_DEV_WRITE); CHECK(original_intact());
    reset(); corrupt_once = 1;                                 /* pass 2 reads wrong bytes once: the check catches it, the retry works */
    CHECK_EQ(tf_dev_run(), TF_DEV_OK);
    CHECK(logged("retrying once")); CHECK(logged("flags=")); CHECK_EQ(corrupt_once, 0); CHECK_EQ(find(PRT), -1); CHECK(find(OUT) >= 0); CHECK(original_intact());
    reset(); flush_fail = 1;                                   /* the buffered tail is refused when it is flushed */
    CHECK_EQ(tf_dev_run(), TF_DEV_WRITE);
    CHECK_EQ(find(PRT), -1); CHECK_EQ(find(OUT), -1); CHECK(original_intact());
}

static void a_card_read_error_is_a_read_error_not_damage(void)
{
    int where[] = { 0, 200, 4000 };                          /* in the header, and mid-scan in pass 1 */
    for (int i = 0; i < 3; i++) {
        reset(); read_fail_at = where[i];
        CHECK_EQ(tf_dev_run(), TF_DEV_READ);
        CHECK_EQ(files_named("B:/DCIM/100CANON/T3I_"), 0); CHECK(original_intact());
        CHECK(logged("read error at offset"));
    }
}

static void a_damaged_source_is_left_alone(void)
{
    reset();
    uint8_t cut[100000]; memcpy(cut, srcimg, srclen);
    put_file(SRC, cut, srclen / 2);                            /* truncated mid-scan */
    CHECK_EQ(tf_dev_run(), TF_DEV_CODEC);
    CHECK_EQ(files_named("B:/DCIM/100CANON/T3I_"), 0);
}


/* ---- M5: tf_dev_job (queue entry in, gate, per-folder output) ---- */

/* The host tool's recipe (tools/t3i-jpeg.c grain IN OUT --strength S --size Z --halation H --hal-threshold T --hal-radius R --seed N)
 * written out again here with float literals, so it does not share look_f() with the code under test. */
typedef struct { hal_t *h; grain_t *g; } refcombo_t;
static void ref_mcu(void *c, const jc_info *in, int mx, int my, int16_t blk[][64])
{
    refcombo_t *k = c;
    hal_mcu(k->h, in, mx, my, blk);
    grain_mcu(k->g, in, mx, my, blk);
}
static mem_t refout;
static void reference(const uint8_t *b, unsigned n, unsigned seed, float hs, float ht, float hr, float gs, float gz)
{
    jc_info info; CHECK_EQ(jc_parse_mem(&info, b, n), 0);
    grain_t g; grain_init(&g, &info, seed, gs, gz);
    hal_t hal; uint8_t *pa = malloc(hal_cells(&info)); jc_work *w = malloc(sizeof *w); jc_mem mm = { b, n, 0, 0 };
    CHECK_EQ(hal_init(&hal, &info, pa, hs, ht, hr, seed), 0);
    CHECK_EQ(hal_analyze(&hal, w, jc_mem_read, &mm), 0);
    refcombo_t c = { &hal, &g };
    refout.n = 0;
    CHECK_EQ(jc_process_mem(b, n, ref_mcu, &c, mem_sink, &refout, NULL), 0);
    free(pa); free(w);
}
static int same_as_reference(const char *path)
{
    int i = find(path);
    return i >= 0 && fs[i].n == refout.n && !memcmp(fs[i].d, refout.b, refout.n);
}

static struct dq_job J7 = { "100CANON", 'I', 7, 0, 0, DQ_LOOK_M4 };
static int handles_open(void) { int n = 0; for (int i = 0; i < 8; i++) if (hd[i].f) n++; return n; }

static int gate_calls, gate_pause_every, gate_abort_at;
static int gate_script(void)
{
    int c = ++gate_calls;
    if (gate_abort_at && c >= gate_abort_at) return TF_GATE_ABORT;
    return TF_GATE_RUN;
}
/* a gate that pauses on a call, then runs on the next (so each pause is a short one) */
static int toggle;
static int gate_pause_toggle(void)
{
    gate_calls++;
    if (gate_pause_every && gate_calls % gate_pause_every == 0 && !toggle) { toggle = 1; return TF_GATE_PAUSE; }
    toggle = 0;
    return TF_GATE_RUN;
}

static void queue_job_writes_the_per_folder_file_byte_identical_to_the_host_tool(void)
{
    reset(); gate_calls = 0;
    reference(srcimg, srclen, 7, 0.6f, 200.f, 24.f, 2.0f, 1.5f);
    CHECK_EQ(tf_dev_job(&J7, NULL), TF_DEV_OK);
    CHECK(same_as_reference(OUT));
    CHECK(find(PRT) == -1 && original_intact() && files_named("B:/DCIM/100CANON/") == 2);
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 1);
    CHECK(!strncmp(tf_dev_status(), "Developed: T3I_0007.JPG", 23));
    CHECK_EQ(handles_open(), 0);
    /* the look comes from the entry: a different look gives the matching different file */
    reset();
    struct dq_job j = J7; j.look = (struct dq_look){ 100, 180, 16, 40, 20 };
    reference(srcimg, srclen, 7, 1.0f, 180.f, 16.f, 4.0f, 2.0f);
    CHECK_EQ(tf_dev_job(&j, NULL), TF_DEV_OK);
    CHECK(same_as_reference(OUT));
    /* _MG_ sources get T3I_ names too, and the same number in two folders is two outputs */
    reset();
    put_file("B:/DCIM/101CANON/_MG_0007.JPG", srcimg, srclen);
    struct dq_job m = { "101CANON", 'M', 7, 0, 0, DQ_LOOK_M4 };
    CHECK_EQ(tf_dev_job(&J7, NULL), TF_DEV_OK);
    CHECK_EQ(tf_dev_job(&m, NULL), TF_DEV_OK);
    reference(srcimg, srclen, 7, 0.6f, 200.f, 24.f, 2.0f, 1.5f);
    CHECK(same_as_reference(OUT) && same_as_reference("B:/T3IFILM/DEV/101CANON/T3I_0007.JPG"));
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 2);
}

static void the_queue_never_replaces_an_existing_output(void)
{
    reset();
    put_file(OUT, (const uint8_t *)"older developed file", 20);
    CHECK(tf_dev_out_exists(&J7));
    CHECK_EQ(tf_dev_job(&J7, NULL), TF_DEV_EXISTS);
    CHECK(fs[find(OUT)].n == 20 && !memcmp(fs[find(OUT)].d, "older developed file", 20));
    CHECK_EQ(files_named("B:/DCIM/100CANON/T3I_"), 0);
    reset();
    CHECK(!tf_dev_out_exists(&J7));
    CHECK_EQ(tf_dev_job(&J7, NULL), TF_DEV_OK);
    CHECK(tf_dev_out_exists(&J7));
}

static void a_paused_gate_gives_the_same_bytes(void)
{
    uint8_t *img = bigimg; unsigned n = biglen;
    reset(); put_file(SRC, img, n);
    struct dq_job j = J7; j.size = n;
    gate_calls = 0; gate_pause_every = 0;
    CHECK_EQ(tf_dev_job(&j, gate_pause_toggle), TF_DEV_OK);
    int total = gate_calls;
    CHECK(total >= 8);                                          /* reads, writes and MCU checks all ask */
    reference(img, n, 7, 0.6f, 200.f, 24.f, 2.0f, 1.5f);
    CHECK(same_as_reference(OUT));
    for (int every = 1; every <= 7; every++) {                  /* pause at different, shifting places */
        reset(); put_file(SRC, img, n);
        gate_calls = 0; gate_pause_every = every; toggle = 0; sleeps = 0;
        CHECK_EQ(tf_dev_job(&j, gate_pause_toggle), TF_DEV_OK);
        CHECK(same_as_reference(OUT));
        CHECK(sleeps >= total / (every + 1) - 1 && sleeps > 0);
        CHECK(find(PRT) == -1 && original_intact_of(img, n) && handles_open() == 0);
        CHECK(logged("(paused "));
    }
}

static void an_abort_at_every_check_leaves_nothing_and_the_photo_still_develops(void)
{
    uint8_t *img = bigimg; unsigned n = biglen;
    struct dq_job j = J7; j.size = n;
    reset(); put_file(SRC, img, n);
    gate_calls = 0; gate_abort_at = 0; gate_pause_every = 0;
    CHECK_EQ(tf_dev_job(&j, gate_script), TF_DEV_OK);
    int total = gate_calls;
    reference(img, n, 7, 0.6f, 200.f, 24.f, 2.0f, 1.5f);
    int aborted = 0;
    for (int k = 1; k <= total; k++) {
        reset(); put_file(SRC, img, n);
        gate_calls = 0; gate_abort_at = k;
        int r = tf_dev_job(&j, gate_script);
        gate_abort_at = 0;
        CHECK_EQ(r, TF_DEV_ABORTED);
        aborted += r == TF_DEV_ABORTED;
        CHECK_EQ(find(OUT), -1); CHECK_EQ(find(PRT), -1);       /* no output, no .PRT */
        CHECK(original_intact_of(img, n));
        CHECK_EQ(handles_open(), 0);                            /* every file closed */
        CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);
        CHECK(!logged("failed") && !logged("error") && !logged("damaged"));   /* an abort is not an error */
        CHECK(!strncmp(tf_dev_status(), "Develop paused", 14));
        /* the retry of the same photo produces the very same file */
        CHECK_EQ(tf_dev_job(&j, NULL), TF_DEV_OK);
        CHECK(same_as_reference(OUT));
    }
    CHECK_EQ(aborted, total);
}

static void a_restart_of_the_same_photo_reuses_the_halation_plane(void)
{
    uint8_t *img = bigimg; unsigned n = biglen;
    struct dq_job j = J7; j.size = n;
    reset(); put_file(SRC, img, n);
    reference(img, n, 7, 0.6f, 200.f, 24.f, 2.0f, 1.5f);
    gate_calls = 0; gate_abort_at = 0; gate_pause_every = 0;
    CHECK_EQ(tf_dev_job(&j, gate_script), TF_DEV_OK);
    int total = gate_calls;
    reset(); put_file(SRC, img, n);
    plane_of.valid = 0;
    gate_calls = 0; gate_abort_at = total - 3;                  /* abort inside pass 2: pass 1 is done and the plane is valid */
    CHECK_EQ(tf_dev_job(&j, gate_script), TF_DEV_ABORTED);
    gate_abort_at = 0;
    nlog = 0;
    CHECK_EQ(tf_dev_job(&j, NULL), TF_DEV_OK);
    CHECK(logged("pass 1 skipped") && same_as_reference(OUT));
    /* another photo, another look, a changed size: the plane is made again */
    reset(); put_file(SRC, img, n);
    CHECK_EQ(tf_dev_job(&j, NULL), TF_DEV_OK);
    CHECK(logged("pass 1 skipped"));                             /* same photo, finished earlier: still the plane in RAM */
    CHECK(same_as_reference(OUT));
    reset(); put_file(SRC, img, n);
    struct dq_job l = j; l.look.hal_str = 80;
    nlog = 0;
    CHECK_EQ(tf_dev_job(&l, NULL), TF_DEV_OK);
    CHECK(!logged("pass 1 skipped") && logged("pass 1 (halation"));
    reference(img, n, 7, 0.8f, 200.f, 24.f, 2.0f, 1.5f);
    CHECK(same_as_reference(OUT));
    reset(); put_file(SRC, img, n);
    struct dq_job z = l; z.size = n + 1;
    nlog = 0;
    CHECK_EQ(tf_dev_job(&z, NULL), TF_DEV_OK);
    CHECK(!logged("pass 1 skipped"));
    /* An abort in the middle of a pass 1 for another look overwrites the plane: the next run of the first photo must not
     * trust it. Whatever the abort point, the result is the file the host tool makes. */
    struct dq_job y = j; y.look.hal_str = 30;
    for (int k = 1; k <= 8; k++) {
        reset(); put_file(SRC, img, n);
        CHECK_EQ(tf_dev_job(&j, NULL), TF_DEV_OK);               /* the plane is now j's */
        del(find(OUT));
        gate_calls = 0; gate_abort_at = k;
        int r = tf_dev_job(&y, gate_script);
        gate_abort_at = 0;
        CHECK(r == TF_DEV_ABORTED || r == TF_DEV_OK);
        if (r == TF_DEV_OK) del(find(OUT));
        CHECK_EQ(tf_dev_job(&j, NULL), TF_DEV_OK);
        reference(img, n, 7, 0.6f, 200.f, 24.f, 2.0f, 1.5f);
        CHECK(same_as_reference(OUT));
    }
}

static void failures_of_a_queue_entry_leave_the_card_as_it_was(void)
{
    /* deleted before its turn */
    reset(); del(find(SRC));
    CHECK_EQ(tf_dev_job(&J7, NULL), TF_DEV_GONE);
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0); CHECK_EQ(handles_open(), 0);
    /* damaged: cut short */
    reset(); put_file(SRC, srcimg, srclen / 2);
    CHECK_EQ(tf_dev_job(&J7, NULL), TF_DEV_CODEC);
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0); CHECK_EQ(handles_open(), 0);
    /* card full at 50 % of the output */
    reset(); reference(srcimg, srclen, 7, 0.6f, 200.f, 24.f, 2.0f, 1.5f);
    write_limit = (int)refout.n / 2;
    CHECK_EQ(tf_dev_job(&J7, NULL), TF_DEV_WRITE);
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0); CHECK(original_intact()); CHECK_EQ(handles_open(), 0);
    /* rename refused: the finished file stays as .PRT only until the boot sweep, and the entry fails */
    reset(); rename_fail = 1;
    CHECK_EQ(tf_dev_job(&J7, NULL), TF_DEV_WRITE);
    CHECK(find(OUT) == -1 && original_intact());
    CHECK_EQ(tf_dev_sweep(), 1);                                 /* ... which the sweep removes */
    CHECK_EQ(find(PRT), -1);
    /* non-baseline */
    reset();
    uint8_t prog[100000]; memcpy(prog, srcimg, srclen);
    for (unsigned i = 2; i + 1 < srclen; i++) if (prog[i] == 0xFF && prog[i + 1] == 0xC0) { prog[i + 1] = 0xC2; break; }
    put_file(SRC, prog, srclen);
    CHECK_EQ(tf_dev_job(&J7, NULL), TF_DEV_NOT_BASELINE);
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 0);
    /* a card that reads wrong bytes once in pass 2: the retry inside the job fixes it (plane reused) */
    reset(); struct dq_job j = J7; j.size = srclen; corrupt_once = 1;
    CHECK_EQ(tf_dev_job(&j, NULL), TF_DEV_OK);
    CHECK(logged("retrying once") && find(PRT) == -1);
    reference(srcimg, srclen, 7, 0.6f, 200.f, 24.f, 2.0f, 1.5f);
    CHECK(same_as_reference(OUT));
}

static void the_boot_sweep_removes_only_our_partials(void)
{
    reset();
    put_file("B:/T3IFILM/DEV/T3I_0001.PRT", (const uint8_t *)"x", 1);               /* M4's flat layout */
    put_file("B:/T3IFILM/DEV/100CANON/T3I_0002.PRT", (const uint8_t *)"x", 1);
    put_file("B:/T3IFILM/DEV/100CANON/T3I_0003.PRT", (const uint8_t *)"x", 1);
    put_file("B:/T3IFILM/DEV/101CANON/T3I_0004.PRT", (const uint8_t *)"x", 1);
    put_file("B:/T3IFILM/DEV/100CANON/T3I_0005.JPG", (const uint8_t *)"keep", 4);   /* a finished file */
    put_file("B:/T3IFILM/DEV/T3I_0006.JPG", (const uint8_t *)"keep", 4);
    put_file("B:/T3IFILM/DEV/100CANON/NOTES.PRT", (const uint8_t *)"keep", 4);      /* not ours by name */
    put_file("B:/T3IFILM/DEV/100CANON/T3I_00007.PRT", (const uint8_t *)"keep", 4);  /* not our name shape */
    put_file("B:/T3IFILM/QUEUE.DAT", (const uint8_t *)"keep", 4);
    put_file("B:/DCIM/100CANON/T3I_0008.PRT", (const uint8_t *)"keep", 4);          /* never touches DCIM */
    nlog = 0;
    CHECK_EQ(tf_dev_sweep(), 4);
    CHECK_EQ(find("B:/T3IFILM/DEV/T3I_0001.PRT"), -1);
    CHECK_EQ(find("B:/T3IFILM/DEV/100CANON/T3I_0002.PRT"), -1);
    CHECK_EQ(find("B:/T3IFILM/DEV/100CANON/T3I_0003.PRT"), -1);
    CHECK_EQ(find("B:/T3IFILM/DEV/101CANON/T3I_0004.PRT"), -1);
    CHECK(find("B:/T3IFILM/DEV/100CANON/T3I_0005.JPG") >= 0 && find("B:/T3IFILM/DEV/T3I_0006.JPG") >= 0);
    CHECK(find("B:/T3IFILM/DEV/100CANON/NOTES.PRT") >= 0 && find("B:/T3IFILM/DEV/100CANON/T3I_00007.PRT") >= 0);
    CHECK(find("B:/T3IFILM/QUEUE.DAT") >= 0 && find("B:/DCIM/100CANON/T3I_0008.PRT") >= 0);
    CHECK(logged("swept stale partial B:/T3IFILM/DEV/100CANON/T3I_0002.PRT"));
    CHECK_EQ(tf_dev_sweep(), 0);                                                  /* idempotent */
    /* a stale .PRT of the photo itself is replaced by the job even without a sweep */
    reset(); put_file(PRT, (const uint8_t *)"junk", 4);
    CHECK_EQ(tf_dev_job(&J7, NULL), TF_DEV_OK);
    CHECK(find(PRT) == -1 && find(OUT) >= 0);
}

int main(void)
{
    make_image();
    RUN(develops_the_newest_jpeg_into_a_new_file);
    RUN(a_stale_part_file_is_dropped);
    RUN(refusals_write_nothing);
    RUN(a_non_baseline_jpeg_is_left_alone);
    RUN(a_full_card_leaves_no_partial_file);
    RUN(a_card_read_error_is_a_read_error_not_damage);
    RUN(a_damaged_source_is_left_alone);
    RUN(queue_job_writes_the_per_folder_file_byte_identical_to_the_host_tool);
    RUN(the_queue_never_replaces_an_existing_output);
    RUN(a_paused_gate_gives_the_same_bytes);
    RUN(an_abort_at_every_check_leaves_nothing_and_the_photo_still_develops);
    RUN(a_restart_of_the_same_photo_reuses_the_halation_plane);
    RUN(failures_of_a_queue_entry_leave_the_card_as_it_was);
    RUN(the_boot_sweep_removes_only_our_partials);
    for (int i = 0; i < nallocs; i++) free(allocs[i]);
    for (int i = 0; i < NF; i++) if (fs[i].used) del(i);
    return TEST_RESULT;
}
