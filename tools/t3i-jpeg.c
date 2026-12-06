/* Host CLI for the coefficient-domain JPEG codec (src/codec).
 *   t3i-jpeg roundtrip FILE...                    decode + re-encode, compare bytes with the input
 *   t3i-jpeg grain IN OUT [--strength S] [--size Z] [--seed N]
 * Memory and time per file are printed to stderr. Never writes anywhere but OUT. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/resource.h>
#include "../src/codec/jpegc.h"
#include "../src/codec/grain.h"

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
        int rc = jc_process(b, n, NULL, NULL, cmp_sink, &s, &st);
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

static int cmd_grain(int argc, char **argv)
{
    if (argc < 2) return 2;
    float strength = 4.f, size = 1.5f; uint32_t seed = 1;
    for (int i = 2; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--strength")) strength = (float)atof(argv[i + 1]);
        else if (!strcmp(argv[i], "--size")) size = (float)atof(argv[i + 1]);
        else if (!strcmp(argv[i], "--seed")) seed = (uint32_t)strtoul(argv[i + 1], NULL, 0);
        else return 2;
    }
    size_t n; uint8_t *b = slurp(argv[0], &n);
    if (!b) { fprintf(stderr, "cannot read %s\n", argv[0]); return 1; }
    char tmp[4096]; snprintf(tmp, sizeof tmp, "%s.part", argv[1]);
    FILE *o = fopen(tmp, "wb"); if (!o) { perror(tmp); return 1; }
    jc_info info; int rc = jc_parse(&info, b, n);
    if (rc) { fprintf(stderr, "parse failed %d\n", rc); fclose(o); remove(tmp); return 1; }
    grain_t g; grain_init(&g, &info, seed, strength, size);
    sink_t s = { b, 0, 0, 0, o };
    double t0 = now();
    rc = jc_process(b, n, grain_mcu, &g, file_sink, &s, NULL);
    double dt = now() - t0;
    if (fclose(o) || rc) { fprintf(stderr, "failed rc=%d\n", rc); remove(tmp); return 1; }
    if (rename(tmp, argv[1])) { perror("rename"); return 1; }
    fprintf(stderr, "grain strength=%.1f size=%.1f seed=%u: %.3f s, %zu -> %zu bytes, peak RSS %ld KiB\n",
            strength, size, seed, dt, n, s.pos, maxrss_kb());
    free(b); return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 3 && !strcmp(argv[1], "roundtrip")) return cmd_roundtrip(argc - 2, argv + 2);
    if (argc >= 4 && !strcmp(argv[1], "grain")) { int r = cmd_grain(argc - 2, argv + 2); if (r != 2) return r; }
    fprintf(stderr, "usage: t3i-jpeg roundtrip FILE...\n       t3i-jpeg grain IN OUT [--strength S] [--size Z] [--seed N]\n");
    return 2;
}
