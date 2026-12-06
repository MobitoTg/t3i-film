/* Synthetic 4:2:2 baseline JPEGs for the codec and develop tests (standard Huffman tables as in Canon's files). */
#ifndef SYNTH_JPEG_H
#define SYNTH_JPEG_H
#include <stdint.h>
#include <string.h>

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

#endif
