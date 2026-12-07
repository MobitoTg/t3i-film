/* The develop hook (src/app/develop.c) on a fake card: it writes a new T3I_nnnn.JPG through .PRT, never touches the
 * original, and leaves the card as it found it on every failure path (busy, SAFE, no source, non-baseline,
 * out of memory, card full). The codec itself is tested in test_jpegc.c. */
#pragma GCC diagnostic ignored "-Wunused-function"
#include <stdlib.h>
#include <string.h>
#include "t3i_test.h"
#include "../../src/app/main.h"
#include "../../src/app/fmt.c"
#include "../../src/codec/jpegc.c"
#include "../../src/codec/jc_mem.h"
#include "../../src/codec/grain.c"
#include "../../src/codec/halation.c"
#include "synth_jpeg.h"

/* ---- fake plat: a tiny card ---- */
#define NF 12
static struct { char path[64]; uint8_t *d; unsigned n; int used; } fs[NF];
static struct { int f, pos, w, nth; } hd[8];
static int src_opens, mkdirs;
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

unsigned plat_us(void) { fake_us += 1000; return fake_us & 0xFFFFF; }
int plat_prop_busy(void) { return busy_rc; }
int plat_file_exists(const char *p) { if (!strcmp(p, "B:/T3IFILM/SAFE")) return safe; return find(p) >= 0; }
int plat_log_append(const char *p, const char *l) { (void)p; if (nlog < 40) snprintf(logbuf[nlog], 200, "%s", l); nlog++; return 0; }
static void *allocs[16]; static int nallocs;      /* plat_alloc never frees; the test does at the end */
void *plat_alloc(unsigned n) { if (!alloc_ok || nallocs >= 16) return NULL; return allocs[nallocs++] = calloc(1, n); }
int plat_subdir_list(const char *dir, int (*cb)(const char *, void *), void *arg)
{
    static const char *dirs[] = { "100CANON", "101CANON" }; int n = 0;
    (void)dir;
    for (int i = 0; i < 2; i++) { char pre[40]; snprintf(pre, 40, "B:/DCIM/%s/", dirs[i]);
        for (int k = 0; k < NF; k++) if (fs[k].used && !strncmp(fs[k].path, pre, strlen(pre))) { n++; if (cb(dirs[i], arg)) return n; break; } }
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
#define OUT "B:/T3IFILM/DEV/T3I_0007.JPG"
#define PRT "B:/T3IFILM/DEV/T3I_0007.PRT"

static uint8_t srcimg[100000]; static unsigned srclen;

static void make_image(void)
{
    static mem_t m; jc_info info; header(&m, 160, 48, 0); jc_parse_mem(&info, m.b, m.n);
    jc_enc e; jc_enc_init(&e, &info, mem_sink, &m);
    for (int i = 0; i < info.mcus_x * info.mcus_y; i++) { int16_t t[10][64]; for (int k = 0; k < 4; k++) { rand_block(t[k]); t[k][0] = (int16_t)(k < 2 ? 600 + (int)(rnd() % 300) : (int)(rnd() % 100) - 50); } jc_enc_mcu(&e, t); }
    jc_enc_finish(&e); m.b[m.n++] = 0xFF; m.b[m.n++] = 0xD9;
    memcpy(srcimg, m.b, m.n); srclen = (unsigned)m.n;
}

static void reset(void)
{
    for (int i = 0; i < NF; i++) if (fs[i].used) del(i);
    memset(hd, 0, sizeof hd); nlog = 0; busy_rc = safe = rename_fail = flush_fail = corrupt_once = src_opens = mkdirs = 0; read_fail_at = -1; read_fail_at = -1; alloc_ok = 1; write_limit = -1;
    put_file("B:/DCIM/100CANON/IMG_0003.JPG", srcimg, srclen);
    put_file(SRC, srcimg, srclen);
}

static int files_named(const char *prefix) { int n = 0; for (int i = 0; i < NF; i++) if (fs[i].used && !strncmp(fs[i].path, prefix, strlen(prefix))) n++; return n; }
static int original_intact(void) { int i = find(SRC); return i >= 0 && fs[i].n == srclen && !memcmp(fs[i].d, srcimg, srclen); }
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
    CHECK_EQ(files_named("B:/T3IFILM/DEV/"), 1); CHECK_EQ(mkdirs, 1);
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
    for (int i = 0; i < nallocs; i++) free(allocs[i]);
    for (int i = 0; i < NF; i++) if (fs[i].used) del(i);
    return TEST_RESULT;
}
