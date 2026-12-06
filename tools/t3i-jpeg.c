/* Host CLI for the coefficient-domain JPEG codec (src/codec).
 *   t3i-jpeg roundtrip FILE...                    decode + re-encode, compare bytes with the input
 *   t3i-jpeg grain IN OUT [--strength S] [--size Z] [--seed N]            (S=0: no grain)
 *     halation first, then grain: add [--halation S] [--hal-threshold T] [--hal-radius PX]
 * Memory and time per file are printed to stderr. Never writes anywhere but OUT. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/resource.h>
#include "../src/codec/jpegc.h"
#include "../src/codec/jc_mem.h"
#include "../src/codec/grain.h"
#include "../src/codec/halation.h"

static uint8_t *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)l + 1);
    if (b && fread(b, 1, (size_t)l, f) != (size_t)l) { free(b); b = NULL; }
    fclose(f); *n = (size_t)l; return b;
}

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static long maxrss_kb(void) { struct rusage r; getrusage(RUSAGE_SELF, &r); return r.ru_maxrss; }

typedef struct { const uint8_t *ref; size_t pos; int mismatch; size_t first; FILE *out; } sink_t;

static int cmp_sink(void *c, const uint8_t *d, size_t n)
{
    sink_t *s = c;
    if (!s->mismatch && memcmp(s->ref + s->pos, d, n)) {
        size_t i = 0; while (d[i] == s->ref[s->pos + i]) i++;
        s->mismatch = 1; s->first = s->pos + i;
    }
    s->pos += n; return 0;
}

static int file_sink(void *c, const uint8_t *d, size_t n) { sink_t *s = c; s->pos += n; return fwrite(d, 1, n, s->out) != n; }

static int cmd_roundtrip(int argc, char **argv)
{
    int bad = 0;
    for (int i = 0; i < argc; i++) {
        size_t n; uint8_t *b = slurp(argv[i], &n);
        if (!b) { fprintf(stderr, "%s: cannot read\n", argv[i]); bad++; continue; }
        sink_t s = { b, 0, 0, 0, NULL }; jc_stats st = {0};
        double t0 = now();
        int rc = jc_process_mem(b, n, NULL, NULL, cmp_sink, &s, &st);
        double dt = now() - t0;
        int ok = rc == 0 && !s.mismatch && s.pos == n;
        printf("%s %s  %zu bytes  %.3f s  flags=%u%s", ok ? "IDENTICAL" : "DIFFERENT", argv[i], n, dt, st.flags,
               rc ? "" : "\n");
        if (rc) printf("  rc=%d\n", rc);
        if (!ok) { bad++; if (s.mismatch) printf("  first byte difference at %zu\n", s.first);
                   if (!rc && s.pos != n) printf("  length %zu vs %zu\n", s.pos, n); }
        free(b);
    }
    fprintf(stderr, "peak RSS %ld KiB\n", maxrss_kb());
    return bad != 0;
}

typedef struct { hal_t *h; grain_t *g; } combo_t;
static void combo_mcu(void *c, const jc_info *in, int mx, int my, int16_t blk[][64])
{
    combo_t *k = c;
    if (k->h) hal_mcu(k->h, in, mx, my, blk);
    if (k->g) grain_mcu(k->g, in, mx, my, blk);
}

static int cmd_grain(int argc, char **argv)
{
    if (argc < 2) return 2;
    float strength = 4.f, size = 1.5f, hs = 0.f, ht = 200.f, hr = 24.f; uint32_t seed = 1;
    for (int i = 2; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--strength")) strength = (float)atof(argv[i + 1]);
        else if (!strcmp(argv[i], "--size")) size = (float)atof(argv[i + 1]);
        else if (!strcmp(argv[i], "--seed")) seed = (uint32_t)strtoul(argv[i + 1], NULL, 0);
        else if (!strcmp(argv[i], "--halation")) hs = (float)atof(argv[i + 1]);
        else if (!strcmp(argv[i], "--hal-threshold")) ht = (float)atof(argv[i + 1]);
        else if (!strcmp(argv[i], "--hal-radius")) hr = (float)atof(argv[i + 1]);
        else return 2;
    }
    size_t n; uint8_t *b = slurp(argv[0], &n);
    if (!b) { fprintf(stderr, "cannot read %s\n", argv[0]); return 1; }
    char tmp[4096]; snprintf(tmp, sizeof tmp, "%s.part", argv[1]);
    FILE *o = fopen(tmp, "wb"); if (!o) { perror(tmp); return 1; }
    jc_info info; int rc = jc_parse_mem(&info, b, n);
    if (rc) { fprintf(stderr, "parse failed %d\n", rc); fclose(o); remove(tmp); return 1; }
    grain_t g; grain_init(&g, &info, seed, strength, size);
    hal_t hal; uint16_t *pa = NULL, *pb = NULL; combo_t cmb = { NULL, strength > 0 ? &g : NULL };
    sink_t s = { b, 0, 0, 0, o };
    double t0 = now();
    if (hs > 0) {
        jc_work *wk = malloc(sizeof *wk); jc_mem mm = { b, n, 0, 0 };
        pa = malloc(hal_cells(&info) * 2); pb = malloc(hal_cells(&info) * 2);
        if (!pa || !pb || (rc = hal_init(&hal, &info, pa, pb, hs, ht, hr, seed)) || (rc = hal_analyze(&hal, wk, jc_mem_read, &mm)))
            { fprintf(stderr, "halation failed rc=%d\n", rc); fclose(o); remove(tmp); return 1; }
        free(wk); cmb.h = &hal;
    }
    double t1 = now();
    rc = jc_process_mem(b, n, combo_mcu, &cmb, file_sink, &s, NULL);
    double dt = now() - t0;
    if (fclose(o) || rc) { fprintf(stderr, "failed rc=%d\n", rc); remove(tmp); return 1; }
    if (rename(tmp, argv[1])) { perror("rename"); return 1; }
    fprintf(stderr, "grain %.1f/%.1f seed=%u halation %.2f/thr %.0f/r %.0fpx: %.3f s (halation pass 1: %.3f s), %zu -> %zu bytes, peak RSS %ld KiB\n",
            strength, size, seed, hs, ht, hr, dt, t1 - t0, n, s.pos, maxrss_kb());
    free(pa); free(pb); free(b); return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 3 && !strcmp(argv[1], "roundtrip")) return cmd_roundtrip(argc - 2, argv + 2);
    if (argc >= 4 && !strcmp(argv[1], "grain")) { int r = cmd_grain(argc - 2, argv + 2); if (r != 2) return r; }
    fprintf(stderr, "usage: t3i-jpeg roundtrip FILE...\n       t3i-jpeg grain IN OUT [--strength S] [--size Z] [--seed N]\n");
    return 2;
}
