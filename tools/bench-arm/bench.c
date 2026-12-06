/*
 * bench.c - instruction-count benchmark of the develop passes on an emulated ARM926 (qemu versatilepb, -icount shift=0:
 * one emulated instruction = 1 ns, read back through the SP804 timer at 1 MHz, so 1 timer tick = 1000 instructions).
 * Same passes, same settings and the same 16 KB chunked reads as src/app/develop.c; the card is replaced by memory.
 * It is a proxy for the body (no cache misses, no multi-cycle multiplies), good for comparing code versions.
 * Input JPEG at 0x01000000 (length word at 0x00FFFFF0), output sink at 0x04000000. See run.sh.
 */
#include <stdint.h>
#include <string.h>
#include "../../src/codec/jpegc.h"
#include "../../src/codec/grain.h"
#include "../../src/codec/halation.h"

#define UART (*(volatile uint32_t *)0x101F1000)
#define T1_LOAD (*(volatile uint32_t *)0x101E2000)
#define T1_VAL  (*(volatile uint32_t *)0x101E2004)
#define T1_CTL  (*(volatile uint32_t *)0x101E2008)
static unsigned ticks(void) { return 0xFFFFFFFFu - T1_VAL; }   /* 1 tick = 1000 instructions */

static void puts_(const char *s) { while (*s) UART = (uint8_t)*s++; }
static void putu(unsigned v) { char b[12]; int n = 0; do { b[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n) UART = (uint8_t)b[--n]; }
static void puth(unsigned v) { for (int i = 28; i >= 0; i -= 4) UART = (uint8_t)"0123456789abcdef"[v >> i & 15]; }

static const uint8_t *const in_base = (const uint8_t *)0x01000000;
static uint8_t *const out_base = (uint8_t *)0x04000000;
static unsigned in_pos, in_len, out_pos;

static int rd(void *c, uint8_t *buf, size_t n)
{
    (void)c;
    size_t a = in_len - in_pos;
    if (a > n) a = n;
    memcpy(buf, in_base + in_pos, a);       /* the camera copies out of the staging buffer the same way */
    in_pos += (unsigned)a;
    return (int)a;
}
static int wr(void *c, const uint8_t *d, size_t n) { (void)c; memcpy(out_base + out_pos, d, n); out_pos += (unsigned)n; return 0; }

typedef struct { hal_t *h; grain_t *g; } combo_t;
/* -DBENCH=n picks what pass 2 runs (default 0 = everything, as the camera does): 1 decode + encode only, 2 + halation,
 * 3 + grain; -DBENCH_SCAN replaces pass 1 by the bare decode-only walk. For finding where the instructions go. */
#ifndef BENCH
#define BENCH 0
#endif
static void combo_mcu(void *c, const jc_info *in, int mx, int my, int16_t blk[][64])
{
    combo_t *k = c;
    if (BENCH == 0 || BENCH == 2) hal_mcu(k->h, in, mx, my, blk);
    if (BENCH == 0 || BENCH == 3) grain_mcu(k->g, in, mx, my, blk);
}

static jc_work wk;
static uint8_t plane[700 * 500];
static hal_t hal;
static grain_t gr;

void bench_main(void)
{
    in_len = *(volatile uint32_t *)0x00FFFFF0;
    T1_CTL = 0; T1_LOAD = 0xFFFFFFFFu; T1_CTL = 0x82;     /* enabled, 32-bit, free running */
    unsigned num = 9832;
    int rc;
    in_pos = 0; rc = jc_parse_stream(&wk, rd, 0);
    if (rc) { puts_("parse failed\n"); return; }
    hal_init(&hal, &wk.info, plane, 0.6f, 200.f, 24.f, num);
    grain_init(&gr, &wk.info, num, 2.0f, 1.5f);
    unsigned t0 = ticks();
#ifdef BENCH_SCAN
    in_pos = 0; rc = jc_parse_stream(&wk, rd, 0); jc_dec_init(&wk.dec, &wk.info, &wk.in);
    for (int i = 0; i < wk.info.mcus_x * wk.info.mcus_y && !rc; i++) rc = jc_dec_mcu_scan(&wk.dec);
#else
    in_pos = 0; rc = hal_analyze(&hal, &wk, rd, 0);
#endif
    unsigned t1 = ticks();
    combo_t cb = { &hal, &gr }; jc_stats st;
    in_pos = 0; out_pos = 0; rc |= jc_process(&wk, rd, 0, BENCH == 1 ? 0 : combo_mcu, &cb, wr, 0, &st);
    unsigned t2 = ticks();
    unsigned h = 2166136261u;
    for (unsigned i = 0; i < out_pos; i++) h = (h ^ out_base[i]) * 16777619u;
    puts_("rc="); putu((unsigned)rc); puts_(" out="); putu(out_pos);
    puts_(" fnv="); puth(h);
    puts_(" pass1_kinsn="); putu(t1 - t0);
    puts_(" pass2_kinsn="); putu(t2 - t1);
    puts_("\nDONE\n");
}
