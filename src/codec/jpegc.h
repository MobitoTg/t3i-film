/*
 * jpegc: baseline JPEG entropy codec working on quantized DCT coefficients, streamed one MCU at a
 * time. Portable C99 + libc string only: no malloc, no float, no libjpeg, so it can move to the
 * camera's ARM (DIGIC 4 has no FPU) unchanged. Memory is the jc_info (~3 KB), a decoder (~13 KB),
 * an encoder (~5 KB) and one MCU of coefficients (<= 10 blocks of 64 int16), whatever the image size.
 *
 * Scope: sequential baseline/extended 8-bit Huffman, one scan, 1 or 3 components, restart
 * intervals. Anything else (progressive, arithmetic, 12-bit, multi-scan) is rejected, not guessed.
 * Everything before the entropy data (EXIF, APPn incl. Canon markers, DQT, DHT, ...) and everything
 * after it (EOI, trailing data) is copied byte for byte.
 *
 * Coefficients are in zigzag order exactly as coded; blk[0] is the ABSOLUTE DC (the codec does the
 * differential coding), so a callback may edit any coefficient independently.
 */
#ifndef JPEGC_H
#define JPEGC_H
#include <stddef.h>
#include <stdint.h>

enum {
    JC_OK = 0,
    JC_ERR_IO = -5,         /* the source reader failed */
    JC_ERR_FORMAT = -1,     /* not a JPEG, or truncated headers */
    JC_ERR_UNSUPPORTED = -2,/* valid JPEG we deliberately don't handle */
    JC_ERR_DATA = -3,       /* corrupt entropy data (bad code, overrun, missing RSTn) */
    JC_ERR_SINK = -4        /* the output sink refused a write */
};

#define JC_MAX_BLK 10       /* JPEG limit: blocks per MCU */
#define JC_IN_BUF  16384    /* input chunk: the file is read through this window, never as a whole */
#define JC_OUT_BUF 16384    /* output chunk handed to the sink */

typedef int (*jc_sink)(void *ctx, const uint8_t *data, size_t n);   /* return 0 on success */
/* Source reader: up to n bytes into buf; returns the count, 0 at end of file, negative on error. */
typedef int (*jc_read)(void *ctx, uint8_t *buf, size_t n);

/* Buffered, forward-only view of the source. Header bytes consumed while `tee` is set are also sent to it. */
typedef struct {
    jc_read rd; void *rctx;
    uint8_t buf[JC_IN_BUF];
    size_t pos, len, teepos;    /* buf[pos..len) is unread; buf[teepos..pos) is consumed but not yet teed */
    size_t dropped;             /* bytes already shifted out of buf: absolute offset = dropped + pos */
    int eof, err;
    jc_sink tee; void *tctx;
} jc_in;

void jc_in_init(jc_in *in, jc_read rd, void *rctx);

typedef struct { uint8_t bits[17]; uint8_t val[256]; } jc_hdef;   /* bits[1..16] code counts */

typedef struct {
    uint16_t width, height;
    uint8_t ncomp;
    struct { uint8_t id, h, v, tq, td, ta; } comp[3];   /* td/ta: Huffman table ids from SOS */
    uint16_t dqt[4][64];    /* zigzag order, as stored in the file */
    uint8_t  dqt_set[4];
    jc_hdef  dc[4], ac[4];
    uint8_t  dc_set[4], ac_set[4];
    uint16_t restart_interval;  /* MCUs, 0 = none */
    size_t   scan_off;      /* offset of first entropy-coded byte == length of the header to copy */
    /* MCU layout, derived */
    uint16_t mcus_x, mcus_y;
    uint8_t  nblk;          /* blocks per MCU */
    uint8_t  blk_comp[JC_MAX_BLK], blk_dx[JC_MAX_BLK], blk_dy[JC_MAX_BLK];
    uint8_t  hmax, vmax;
    /* Written by the decoder for every MCU it returns and read by the callbacks (halation): for each luma block of
     * that MCU, the sum over its AC coefficients of (coefficient * quantizer)^2. Not part of the parsed file. */
    uint64_t e2[JC_MAX_BLK];
} jc_info;

extern const uint8_t jc_zigzag[64];     /* zigzag index -> natural (row*8+col) index */

/* Reads the headers up to and including SOS (streaming, never more than one segment in RAM). If in->tee is
 * set, every header byte is copied to it. On success the input is positioned at the first entropy byte. */
int jc_parse(jc_info *info, jc_in *in);

/* ---- decoder ---- */
#define JC_LOOK_BITS 8   /* 97% of Canon's AC symbols are at most 8 bits; a small table also stays in the 8 KB data cache */
typedef struct { uint16_t look[1 << JC_LOOK_BITS]; int32_t maxcode[18]; int32_t valoff[17]; const uint8_t *val; uint8_t ok; } jc_dtab;

typedef struct {
    const jc_info *info;
    jc_in *in;
    uint32_t acc; int nb;       /* bit buffer, newest bit in bit 0 */
    int vz;                     /* virtual zero bits appended after a marker/end */
    int marker_hit;
    int pred[3];
    uint32_t mcu, rst_next;
    int32_t dcv[JC_MAX_BLK];    /* jc_dec_mcu_scan: absolute DC of each block of the MCU */
    jc_dtab dc[4], ac[4];
    const jc_dtab *dct[3], *act[3];     /* the tables of each component, resolved once */
    unsigned flags;
} jc_dec;

/* flags reported by jc_dec_finish; non-zero means a re-encode may not be byte-identical */
#define JC_F_PAD_NOT_ONES 1u    /* padding bits before a marker were not all 1 */
#define JC_F_EXTRA_BYTES  2u    /* whole bytes between the last MCU and the marker */

int jc_dec_init(jc_dec *d, const jc_info *info, jc_in *in);   /* in: positioned at the first entropy byte */
int jc_dec_mcu(jc_dec *d, int16_t blk[][64]);        /* next MCU in scan order */
/* Same walk, but only what an analysis pass needs: no coefficients are stored. Fills d->dcv[] (absolute DC of every
 * block) and info->e2[] (luma AC energy); chroma AC data is skipped, not decoded. Same errors as jc_dec_mcu. */
int jc_dec_mcu_scan(jc_dec *d);
/* After the last MCU: moves the input to the marker that ends the scan (start of the trailer). */
int jc_dec_finish(jc_dec *d);

/* ---- encoder ---- */
typedef struct {
    const jc_info *info;
    jc_sink sink; void *ctx;
    uint32_t acc; int nb;
    int pred[3];
    uint32_t mcu; uint8_t rst_n;
    uint16_t dccode[4][12]; uint8_t dclen[4][12];
    uint16_t accode[4][256]; uint8_t aclen[4][256];
    uint8_t buf[JC_OUT_BUF]; size_t n;
    int err;
} jc_enc;

int jc_enc_init(jc_enc *e, const jc_info *info, jc_sink sink, void *ctx);
int jc_enc_mcu(jc_enc *e, int16_t blk[][64]);
int jc_enc_finish(jc_enc *e);     /* pads and flushes; does NOT write EOI */

/* ---- whole-file pipeline ---- */
typedef void (*jc_mcu_cb)(void *ctx, const jc_info *info, int mx, int my, int16_t blk[][64]);
typedef struct { unsigned flags; size_t scan_in_len; } jc_stats;

/* All state of one run (about 50 KB). Callers allocate it (the camera task stack is too small for it). */
typedef struct { jc_info info; jc_in in; jc_dec dec; jc_enc enc; int16_t blk[JC_MAX_BLK][64] __attribute__((aligned(4))); } jc_work;

/* Headers only: fills w->info. For setting up the passes before the real run. */
int jc_parse_stream(jc_work *w, jc_read rd, void *rctx);

/* Source -> header copy, decoded MCUs through cb (may be NULL), re-encode, trailer copy -> sink.
 * The source is read once, front to back, in JC_IN_BUF pieces. */
int jc_process(jc_work *w, jc_read rd, void *rctx, jc_mcu_cb cb, void *cb_ctx, jc_sink sink, void *sink_ctx, jc_stats *st);

#endif
