/* Codec tests: bit I/O edge cases (byte stuffing, ZRL, restart markers, padding) on synthetic
 * images, error paths, and the real-file gate: decode -> re-encode must be byte-identical on real
 * camera JPEGs. Real files are never in the repo: set T3I_JPEG_DIRS to a colon-separated list of
 * folders; unset, that part is skipped. */
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include "t3i_test.h"
#include "../../src/codec/jpegc.c"
#include "../../src/codec/jc_mem.h"
#include "../../src/codec/grain.c"
#include "../../src/codec/halation.c"

/* Huffman tables as in Canon's files (Annex K standard): DC0, DC1, AC0, AC1 */
static const struct { uint8_t tc, bits[16], val[162]; } TAB[4] = {
    { 0x00, {0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0},
      {0,1,2,3,4,5,6,7,8,9,10,11} },
    { 0x01, {0,3,1,1,1,1,1,1,1,1,1,0,0,0,0,0},
      {0,1,2,3,4,5,6,7,8,9,10,11} },
    { 0x10, {0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,125},
      {1,2,3,0,4,17,5,18,33,49,65,6,19,81,97,7,34,113,20,50,129,145,161,8,35,66,177,193,21,82,209,240,36,51,98,114,130,9,10,22,23,24,25,26,37,38,39,40,41,42,52,53,54,55,56,57,58,67,68,69,70,71,72,73,74,83,84,85,86,87,88,89,90,99,100,101,102,103,104,105,106,115,116,117,118,119,120,121,122,131,132,133,134,135,136,137,138,146,147,148,149,150,151,152,153,154,162,163,164,165,166,167,168,169,170,178,179,180,181,182,183,184,185,186,194,195,196,197,198,199,200,201,202,210,211,212,213,214,215,216,217,218,225,226,227,228,229,230,231,232,233,234,241,242,243,244,245,246,247,248,249,250} },
    { 0x11, {0,2,1,2,4,4,3,4,7,5,4,4,0,1,2,119},
      {0,1,2,3,17,4,5,33,49,6,18,65,81,7,97,113,19,34,50,129,8,20,66,145,161,177,193,9,35,51,82,240,21,98,114,209,10,22,36,52,225,37,241,23,24,25,26,38,39,40,41,42,53,54,55,56,57,58,67,68,69,70,71,72,73,74,83,84,85,86,87,88,89,90,99,100,101,102,103,104,105,106,115,116,117,118,119,120,121,122,130,131,132,133,134,135,136,137,138,146,147,148,149,150,151,152,153,154,162,163,164,165,166,167,168,169,170,178,179,180,181,182,183,184,185,186,194,195,196,197,198,199,200,201,202,210,211,212,213,214,215,216,217,218,226,227,228,229,230,231,232,233,234,242,243,244,245,246,247,248,249,250} },
};

#define MAXOUT 200000
typedef struct { uint8_t b[MAXOUT]; size_t n; } mem_t;
static int mem_sink(void *c, const uint8_t *d, size_t n) { mem_t *m = c; if (m->n + n > MAXOUT) return 1; memcpy(m->b + m->n, d, n); m->n += n; return 0; }

static int fail_sink(void *c, const uint8_t *d, size_t n) { (void)c; (void)d; (void)n; return 1; }

static void put16(mem_t *m, unsigned v) { m->b[m->n++] = v >> 8; m->b[m->n++] = v & 255; }

/* Header of a 4:2:2 (2x1,1x1,1x1) w x h image; ri = restart interval (0 = none). */
static void header(mem_t *m, int w, int h, int ri)
{
    m->n = 0; put16(m, 0xFFD8);
    put16(m, 0xFFDB); put16(m, 67); m->b[m->n++] = 0; for (int i = 0; i < 64; i++) m->b[m->n++] = (uint8_t)(2 + i % 7);
    put16(m, 0xFFC0); put16(m, 17); m->b[m->n++] = 8; put16(m, h); put16(m, w); m->b[m->n++] = 3;
    const uint8_t c[9] = { 1, 0x21, 0, 2, 0x11, 0, 3, 0x11, 0 }; memcpy(m->b + m->n, c, 9); m->n += 9;
    for (int t = 0; t < 4; t++) {
        int nv = 0; for (int i = 0; i < 16; i++) nv += TAB[t].bits[i];
        put16(m, 0xFFC4); put16(m, 19 + nv); m->b[m->n++] = (uint8_t)(TAB[t].tc);
        memcpy(m->b + m->n, TAB[t].bits, 16); m->n += 16; memcpy(m->b + m->n, TAB[t].val, nv); m->n += nv;
    }
    if (ri) { put16(m, 0xFFDD); put16(m, 4); put16(m, ri); }
    put16(m, 0xFFDA); put16(m, 12); m->b[m->n++] = 3;
    const uint8_t s[9] = { 1, 0x00, 2, 0x11, 3, 0x11, 0, 63, 0 }; memcpy(m->b + m->n, s, 9); m->n += 9;
}

static uint32_t rs = 12345;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }

/* Random coefficients that stress the coder: long zero runs (ZRL), full-scale values (all-ones codes
 * -> 0xFF bytes), empty blocks, and last coefficient non-zero (no EOB). */
static void rand_block(int16_t *b)
{
    memset(b, 0, 128);
    b[0] = (int16_t)((int)(rnd() % 1500) - 750);
    switch (rnd() % 5) {
    case 0: break;
    case 1: for (int k = 1; k < 64; k++) if (rnd() % 3 == 0) b[k] = (int16_t)((int)(rnd() % 21) - 10); break;
    case 2: for (int k = 1; k < 64; k++) b[k] = rnd() & 1 ? 1023 : -1023; break;
    case 3: b[1] = 5; b[40] = -3; b[63] = 1023; break;        /* ZRL x2, then a value in the last slot */
    case 4: b[17] = -1; b[33] = 1; break;                      /* ZRL, then EOB */
    }
}

typedef struct { int16_t (*ref)[10][64]; int n; } cap_t;
static void check_cb(void *c, const jc_info *in, int mx, int my, int16_t blk[][64])
{
    cap_t *cp = c; int16_t (*r)[64] = cp->ref[my * in->mcus_x + mx];
    for (int b = 0; b < in->nblk; b++) if (memcmp(r[b], blk[b], 128)) cp->n++;
}

static void synth(int ri, int w, int h)
{
    static mem_t img, out; static int16_t ref[200][10][64];
    header(&img, w, h, ri);
    jc_info info; size_t hl = img.n;
    CHECK_EQ(jc_parse_mem(&info, img.b, img.n), 0);
    CHECK_EQ((long long)info.scan_off, (long long)hl);
    CHECK_EQ(info.nblk, 4);
    jc_enc e; jc_enc_init(&e, &info, mem_sink, &img);
    int nm = info.mcus_x * info.mcus_y;
    for (int m = 0; m < nm; m++) {
        for (int b = 0; b < 4; b++) rand_block(ref[m][b]);
        int16_t tmp[10][64]; memcpy(tmp, ref[m], sizeof tmp);
        CHECK_EQ(jc_enc_mcu(&e, tmp), 0);
    }
    CHECK_EQ(jc_enc_finish(&e), 0);
    img.b[img.n++] = 0xFF; img.b[img.n++] = 0xD9;
    int ff00 = 0, rst = 0;
    for (size_t i = hl; i + 1 < img.n - 2; i++) { if (img.b[i] == 0xFF && img.b[i + 1] == 0) ff00++; if (img.b[i] == 0xFF && (img.b[i + 1] & 0xF8) == 0xD0) rst++; }
    CHECK(ff00 > 0);                                   /* byte stuffing actually exercised */
    CHECK_EQ(rst > 0, ri != 0);
    /* decode must give back exactly what was encoded, and re-encode must be byte-identical */
    cap_t cp = { ref, 0 }; jc_stats st; out.n = 0;
    CHECK_EQ(jc_process_mem(img.b, img.n, check_cb, &cp, mem_sink, &out, &st), 0);
    CHECK_EQ(cp.n, 0);
    CHECK_EQ(st.flags, 0);
    CHECK(out.n == img.n && !memcmp(out.b, img.b, img.n));
    /* the same through a source that hands out 1, 3, 7 or 4096 bytes at a time: every window edge is hit */
    static const size_t chunks[] = { 1, 3, 7, 4096 };
    for (int i = 0; i < 4; i++) {
        jc_work *w = malloc(sizeof *w); jc_mem m = { img.b, img.n, 0, chunks[i] }; out.n = 0;
        CHECK_EQ(jc_process(w, jc_mem_read, &m, NULL, NULL, mem_sink, &out, &st), 0);
        CHECK(out.n == img.n && !memcmp(out.b, img.b, img.n));
        free(w);
    }
}

static void test_stuffing_and_restarts(void)
{
    synth(0, 120, 56);
    synth(1, 120, 56);      /* restart after every MCU */
    synth(5, 120, 56);      /* 8+ intervals: RSTn wraps D7 -> D0 */
    synth(3, 17, 9);        /* partial edge MCUs */
}

static void test_errors(void)
{
    static mem_t img, out; jc_info info;
    header(&img, 48, 16, 2);
    size_t hl = img.n; jc_enc e;
    CHECK_EQ(jc_parse_mem(&info, img.b, img.n), 0);
    jc_enc_init(&e, &info, mem_sink, &img);
    for (int m = 0; m < info.mcus_x * info.mcus_y; m++) { int16_t t[10][64]; for (int b = 0; b < 4; b++) rand_block(t[b]); jc_enc_mcu(&e, t); }
    jc_enc_finish(&e); img.b[img.n++] = 0xFF; img.b[img.n++] = 0xD9;
    out.n = 0; CHECK_EQ(jc_process_mem(img.b, img.n, NULL, NULL, mem_sink, &out, NULL), 0);
    /* truncated entropy data: must error, not read out of bounds (ASan watches) */
    out.n = 0; CHECK(jc_process_mem(img.b, hl + 10, NULL, NULL, mem_sink, &out, NULL) != 0);
    /* wrong restart marker number */
    uint8_t save[MAXOUT / 4]; size_t i;
    for (i = hl; i + 1 < img.n; i++) if (img.b[i] == 0xFF && (img.b[i + 1] & 0xF8) == 0xD0) break;
    if (i + 1 < img.n) { memcpy(save, img.b, img.n < sizeof save ? img.n : sizeof save); img.b[i + 1] ^= 1; out.n = 0;
        CHECK_EQ(jc_process_mem(img.b, img.n, NULL, NULL, mem_sink, &out, NULL), JC_ERR_DATA); img.b[i + 1] ^= 1; }
    /* progressive and garbage are refused */
    uint8_t prog[MAXOUT / 4]; memcpy(prog, img.b, hl); for (i = 2; i < hl; i++) if (prog[i] == 0xFF && prog[i + 1] == 0xC0) { prog[i + 1] = 0xC2; break; }
    CHECK_EQ(jc_parse_mem(&info, prog, hl), JC_ERR_UNSUPPORTED);
    CHECK_EQ(jc_parse_mem(&info, (const uint8_t *)"not a jpeg", 10), JC_ERR_FORMAT);
    CHECK_EQ(jc_parse_mem(&info, img.b, 20), JC_ERR_FORMAT);
    /* sink failure propagates */
    CHECK_EQ(jc_process_mem(img.b, img.n, NULL, NULL, fail_sink, &out, NULL), JC_ERR_SINK);
}

static void test_grain_deterministic(void)
{
    static mem_t img, a, b; jc_info info;
    header(&img, 64, 16, 0);
    jc_parse_mem(&info, img.b, img.n);
    jc_enc e; jc_enc_init(&e, &info, mem_sink, &img);
    for (int m = 0; m < info.mcus_x * info.mcus_y; m++) { int16_t t[10][64]; for (int k = 0; k < 4; k++) rand_block(t[k]); jc_enc_mcu(&e, t); }
    jc_enc_finish(&e); img.b[img.n++] = 0xFF; img.b[img.n++] = 0xD9;
    grain_t g; grain_init(&g, &info, 7, 5.f, 1.5f);
    a.n = b.n = 0;
    CHECK_EQ(jc_process_mem(img.b, img.n, grain_mcu, &g, mem_sink, &a, NULL), 0);
    CHECK_EQ(jc_process_mem(img.b, img.n, grain_mcu, &g, mem_sink, &b, NULL), 0);
    CHECK(a.n == b.n && !memcmp(a.b, b.b, a.n));          /* same seed, same bytes */
    CHECK(a.n != img.n || memcmp(a.b, img.b, a.n));       /* and it did change something */
    grain_init(&g, &info, 8, 5.f, 1.5f); b.n = 0;
    CHECK_EQ(jc_process_mem(img.b, img.n, grain_mcu, &g, mem_sink, &b, NULL), 0);
    CHECK(b.n != a.n || memcmp(a.b, b.b, a.n));          /* other seed, other grain */
}

static void extreme_dc_cb(void *c, const jc_info *in, int mx, int my, int16_t blk[][64])
{
    (void)c; (void)in; for (int b = 0; b < 4; b++) blk[b][0] = (int16_t)(((mx + my + b) & 1) ? 2047 : -2047);
}

/* DC pushed to the extremes (consecutive differences beyond 11 bits) must still produce a valid stream. */
static void test_dc_saturation(void)
{
    static mem_t img, out; jc_info info;
    header(&img, 64, 16, 0); jc_parse_mem(&info, img.b, img.n);
    jc_enc e; jc_enc_init(&e, &info, mem_sink, &img);
    for (int m = 0; m < info.mcus_x * info.mcus_y; m++) { int16_t t[10][64]; for (int k = 0; k < 4; k++) rand_block(t[k]); jc_enc_mcu(&e, t); }
    jc_enc_finish(&e); img.b[img.n++] = 0xFF; img.b[img.n++] = 0xD9;
    out.n = 0; CHECK_EQ(jc_process_mem(img.b, img.n, extreme_dc_cb, NULL, mem_sink, &out, NULL), 0);
    out.n = 0; CHECK_EQ(jc_process_mem(img.b, img.n, NULL, NULL, mem_sink, &out, NULL), 0);
}

static int hal_analyze_mem(hal_t *h, const uint8_t *b, size_t n)
{
    jc_work *w = malloc(sizeof *w); jc_mem m = { b, n, 0, 0 };
    int rc = hal_analyze(h, w, jc_mem_read, &m);
    free(w); return rc;
}

static void test_halation(void)
{
    static mem_t img, a, b, c; static uint16_t pa[64], pb[64]; static uint16_t pa2[64], pb2[64];
    jc_info info; hal_t h;
    header(&img, 64, 16, 0); jc_parse_mem(&info, img.b, img.n);
    CHECK(hal_cells(&info) <= 64);
    jc_enc e; jc_enc_init(&e, &info, mem_sink, &img);
    for (int m = 0; m < info.mcus_x * info.mcus_y; m++) {
        int16_t t[10][64]; memset(t, 0, sizeof t);
        for (int k = 0; k < 2; k++) t[k][0] = (int16_t)(m < 4 ? 900 : -600);     /* bright half, dark half */
        jc_enc_mcu(&e, t);
    }
    jc_enc_finish(&e); img.b[img.n++] = 0xFF; img.b[img.n++] = 0xD9;
    CHECK_EQ(hal_init(&h, &info, pa, pb, 1.f, 150.f, 16.f, 3), 0);
    CHECK_EQ(hal_analyze_mem(&h, img.b, img.n), 0);
    a.n = 0; CHECK_EQ(jc_process_mem(img.b, img.n, hal_mcu, &h, mem_sink, &a, NULL), 0);
    CHECK(a.n != img.n || memcmp(a.b, img.b, a.n));                       /* it changed the picture */
    hal_t h2; hal_init(&h2, &info, pa2, pb2, 1.f, 150.f, 16.f, 3); hal_analyze_mem(&h2, img.b, img.n);
    b.n = 0; CHECK_EQ(jc_process_mem(img.b, img.n, hal_mcu, &h2, mem_sink, &b, NULL), 0);
    CHECK(a.n == b.n && !memcmp(a.b, b.b, a.n));                          /* deterministic */
    /* the changed file must decode with our own decoder and glow never darkens */
    jc_info i2; CHECK_EQ(jc_parse_mem(&i2, a.b, a.n), 0);
    jc_work *dw = malloc(sizeof *dw); jc_mem dm = { a.b, a.n, 0, 0 }; CHECK_EQ(jc_parse_stream(dw, jc_mem_read, &dm), 0);
    jc_dec *dd = &dw->dec; jc_dec_init(dd, &dw->info, &dw->in); int16_t (*blk)[64] = dw->blk; int ok = 1;
    for (int m = 0; m < i2.mcus_x * i2.mcus_y; m++) {
        if (jc_dec_mcu(dd, blk)) { ok = 0; break; }
        if (m == 0 && blk[0][0] < 900) ok = 0;            /* glow never darkens */
        if (m == 7 && blk[0][0] < -601) ok = 0;
    }
    CHECK(ok); free(dw);
    /* zero strength = identity */
    hal_init(&h, &info, pa, pb, 0.f, 150.f, 16.f, 3); hal_analyze_mem(&h, img.b, img.n);
    c.n = 0; CHECK_EQ(jc_process_mem(img.b, img.n, hal_mcu, &h, mem_sink, &c, NULL), 0);
    CHECK(c.n == img.n && !memcmp(c.b, img.b, c.n));
}

typedef struct { const uint8_t *ref; size_t pos; int bad; } cmp_t;
static int cmp_sink(void *c, const uint8_t *d, size_t n) { cmp_t *s = c; if (memcmp(s->ref + s->pos, d, n)) s->bad = 1; s->pos += n; return 0; }

static void test_real_files(void)
{
    const char *dirs = getenv("T3I_JPEG_DIRS");
    if (!dirs || !*dirs) { printf("  (T3I_JPEG_DIRS not set: real-file gate skipped)\n"); return; }
    char *copy = strdup(dirs); int files = 0;
    for (char *d = strtok(copy, ":"); d; d = strtok(NULL, ":")) {
        DIR *dir = opendir(d); if (!dir) continue;
        for (struct dirent *de; (de = readdir(dir));) {
            size_t l = strlen(de->d_name);
            if (l < 5 || strcasecmp(de->d_name + l - 4, ".jpg")) continue;
            char path[4096]; snprintf(path, sizeof path, "%s/%s", d, de->d_name);
            FILE *f = fopen(path, "rb"); if (!f) continue;
            fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
            uint8_t *buf = malloc((size_t)n); CHECK(fread(buf, 1, (size_t)n, f) == (size_t)n); fclose(f);
            cmp_t c = { buf, 0, 0 }; jc_stats st;
            int rc = jc_process_mem(buf, (size_t)n, NULL, NULL, cmp_sink, &c, &st);
            { jc_work *w = malloc(sizeof *w); jc_mem m = { buf, (size_t)n, 0, 4093 }; cmp_t c2 = { buf, 0, 0 }; jc_stats s2;   /* odd chunk size: the 16 KB window refills mid-code */
              int r2 = jc_process(w, jc_mem_read, &m, NULL, NULL, cmp_sink, &c2, &s2); free(w);
              CHECK_EQ(r2, 0); CHECK(!c2.bad); CHECK_EQ(c2.pos, n); }
            if (rc || c.bad || c.pos != (size_t)n || st.flags) fprintf(stderr, "  not identical: %s rc=%d\n", path, rc);
            CHECK_EQ(rc, 0); CHECK(!c.bad); CHECK_EQ(c.pos, n); CHECK_EQ(st.flags, 0);
            free(buf); files++;
        }
        closedir(dir);
    }
    free(copy);
    printf("  real files round-tripped byte-identical: %d\n", files);
    CHECK(files > 0);
}

int main(void)
{
    RUN(test_stuffing_and_restarts);
    RUN(test_errors);
    RUN(test_grain_deterministic);
    RUN(test_dc_saturation);
    RUN(test_halation);
    RUN(test_real_files);
    return TEST_RESULT;
}
